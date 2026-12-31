// SPDX-License-Identifier: Apache-2.0
#include "cameras/frame_block.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "common/pynum.hpp"

namespace depz::cameras::frame_block {

namespace {

constexpr uint16_t kNotKnown = 0xFFFF;

uint16_t u16(const uint8_t *p) noexcept { return static_cast<uint16_t>(p[0] << 8 | p[1]); }
uint32_t u32(const uint8_t *p) noexcept { return uint32_t{u16(p)} << 16 | u16(p + 2); }

std::optional<EyeBlock> eye_at(const uint8_t *p) noexcept {
  const EyeBlock e{u16(p), u16(p + 2), u16(p + 4)};
  // 0 lines: nothing was written to the sensor yet
  if (e.exposure_lines == 0 || e.exposure_lines == kNotKnown || e.gain_register == kNotKnown) return std::nullopt;
  return e;
}

// none: the registers say nothing
std::optional<double> line_time_ns(const FrameBlock &b, const Family &f) noexcept {
  if (b.line_length == 0 || b.line_length == kNotKnown || b.multiplier == 0 || b.multiplier == 0xFF) return std::nullopt;
  return static_cast<double>(b.line_length * f.line_num) / static_cast<double>(f.line_den * b.multiplier);
}

}  // namespace

const Family *family_of(std::string_view camera_family, bool turned_eyes, std::optional<int64_t> firmware) noexcept {
  if (!firmware) return nullptr;
  for (const Family &f : kFamilies)
    if (camera_family == f.name) {
      const std::optional<int64_t> &from = turned_eyes ? f.from_firmware_turned_eyes : f.from_firmware;
      return from && *firmware >= *from ? &f : nullptr;
    }
  return nullptr;
}

std::optional<FrameBlock> parse_block(const uint8_t *d, size_t n) noexcept {
  if (d == nullptr || n != static_cast<size_t>(kBlockBytes) || d[0] != kVersion || d[1] != kBlockBytes)
    return std::nullopt;
  auto sum = static_cast<uint32_t>(kCheckSeed);
  for (size_t i = 0; i + 2 < n; i += 2) sum = ((sum << 1 | sum >> 15) + u16(d + i)) & 0xFFFF;
  if (sum != u16(d + n - 2)) return std::nullopt;
  FrameBlock b;
  b.stream = d[2];
  b.number = u32(d + 4);
  b.stc = u32(d + 12);
  b.eyes = {eye_at(d + 16), eye_at(d + 22)};
  b.line_length = u16(d + 28);
  b.multiplier = d[30];
  return b;
}

std::optional<FrameBlock> of_jpeg(std::string_view picture) noexcept {
  const auto *d = reinterpret_cast<const uint8_t *>(picture.data());
  const size_t n = picture.size();
  if (n < 4 || d[0] != 0xFF || d[1] != 0xD8) return std::nullopt;
  for (size_t at = 2; n - at >= 4 && d[at] == 0xFF && d[at + 1] != 0xDA;) {  // (at <= n holds)
    const size_t size = u16(d + at + 2);
    if (size < 2 || size > n - at - 2) return std::nullopt;
    if (d[at + 1] == kJpegMarker && size >= 2 + sizeof kJpegName + static_cast<size_t>(kBlockBytes) &&
        std::memcmp(d + at + 4, kJpegName, sizeof kJpegName) == 0)
      return parse_block(d + at + 4 + sizeof kJpegName, static_cast<size_t>(kBlockBytes));
    at += 2 + size;
  }
  return std::nullopt;
}

std::optional<double> gain_value(int64_t reg, const Family &f) noexcept {
  for (size_t i = 1; i < f.n_gains; i++) {
    const GainPoint &a = f.gains[i - 1], &b = f.gains[i];
    if (reg < a.reg || reg > b.reg) continue;
    const int64_t up = (reg - a.reg) * (b.value - a.value), step = b.reg - a.reg;
    return up % step == 0 ? std::optional<double>(static_cast<double>(a.value + up / step)) : std::nullopt;
  }
  return std::nullopt;
}

std::optional<timing::OwnExposure> exposure_of(const FrameBlock &b, const Family &f, bool stereo,
                                               const timing::TimingModel &m, int64_t frame) noexcept {
  const std::optional<double> line = line_time_ns(b, f);
  if (!line || !(std::fabs(*line - m.sensor_row_ns) <= kLineTimeTolerance * m.sensor_row_ns)) return std::nullopt;
  if (b.eyes[0].has_value() + b.eyes[1].has_value() != (stereo ? 2 : 1)) return std::nullopt;
  const EyeBlock &x = b.eyes[0] ? *b.eyes[0] : *b.eyes[1], &y = b.eyes[1] ? *b.eyes[1] : *b.eyes[0];
  const double low = std::min(x.exposure_lines, y.exposure_lines), high = std::max(x.exposure_lines, y.exposure_lines);
  const double e = (low + high) / 2 * *line;
  timing::OwnExposure out;
  out.exposure_ns = py::round_int(e);
  out.uncertainty_ns = py::round_int(e * m.row_time_uncertainty_ns / m.row_time_ns + (high - low + 1) / 2 * *line);
  if (x.gain_register == y.gain_register) out.gain = gain_value(x.gain_register, f);
  if (x == y) out.record = timing::CameraFrameRecord{frame, b.number, x.exposure_lines, x.frame_length_lines};
  return out;
}

PictureBlocks::Taken PictureBlocks::take(int64_t steps, const std::optional<FrameBlock> &block) noexcept {
  steps = std::max<int64_t>(1, steps);
  since_ += steps;
  doubt_ = std::max<int64_t>(0, doubt_ - steps);
  Taken out;
  if (!block) return out;
  if (last_ && last_->stream == block->stream) {
    const int64_t went = static_cast<uint32_t>(block->number - last_->number), more = went - since_;
    if (went > kMaxNumberStep) {  // not this stream's count
      behind_ = 0;
    } else if (more < 0) {  // an event was missed: this may be the picture before's block
      behind_ -= more;
      doubt_ = kSettleFrames + 1;  // this one and those after it
    } else {
      out.missing = std::max<int64_t>(0, more - behind_);
      behind_ = std::max<int64_t>(0, behind_ - more);
    }
  } else {
    behind_ = 0;
  }
  last_ = block;
  since_ = 0;
  out.believed = doubt_ == 0;
  return out;
}

}  // namespace depz::cameras::frame_block
