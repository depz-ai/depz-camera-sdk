// SPDX-License-Identifier: Apache-2.0
#include "timing/uvc_meta.hpp"

#include "common/pynum.hpp"
#include "timing/timing_data.hpp"

namespace depz::timing {

namespace {

uint32_t u32le(const uint8_t *p) noexcept {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
         (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t u64le(const uint8_t *p) noexcept {
  return static_cast<uint64_t>(u32le(p)) | (static_cast<uint64_t>(u32le(p + 4)) << 32);
}

}  // namespace

std::vector<UvcHeader> parse_meta_buffer(const uint8_t *data, size_t n) {
  // struct uvc_meta_buf: u64 ns, u16 sof, u8 length, u8 flags, u8 rest[length - 2]
  constexpr size_t kRec = 12;
  std::vector<UvcHeader> out;
  size_t o = 0;
  while (o + kRec <= n) {
    const uint64_t host_ns = u64le(data + o);
    const size_t length = data[o + 10];
    const uint8_t flags = data[o + 11];
    if (length < 2 || o + 10 + length > n) break;
    size_t p = o + kRec;
    UvcHeader h;
    h.host_ns = static_cast<int64_t>(host_ns);
    h.flags = flags;
    if ((flags & kUvcPts) && length >= 6) {
      h.pts = u32le(data + p);
      p += 4;
    }
    if ((flags & kUvcScr) && p + 6 <= o + 10 + length) h.stc = u32le(data + p);
    out.push_back(h);
    o += 10 + length;
  }
  return out;
}

UvcFrameTime frame_time(const std::vector<UvcHeader> &headers, int64_t sequence, int64_t buffer_ns, int64_t clock_hz,
                        bool overflow) {
  constexpr int64_t kU32 = int64_t{1} << 32;
  std::optional<uint32_t> pts;
  for (const UvcHeader &h : headers)
    if (h.pts) pts = h.pts;
  UvcFrameTime out;
  out.sequence = sequence;
  out.buffer_ns = buffer_ns;
  out.headers = static_cast<int64_t>(headers.size());
  out.pts = pts;
  std::optional<int64_t> best;
  std::optional<uint32_t> stc0;
  bool other_pts = false;
  bool any_eof = false;
  for (const UvcHeader &h : headers) {
    if (h.pts && h.pts != pts) {
      other_pts = true;
    } else if (!out.first_data_stc && other_pts && pts && h.pts == pts && h.stc) {
      out.first_data_stc = h.stc;
    }
    if ((h.flags & kUvcEof) && h.stc) out.eof_stc = h.stc;
    if (h.flags & kUvcEof) any_eof = true;
    if (h.stc) {
      if (!stc0) stc0 = h.stc;
      // (host - camera) of this header, relative to the first one
      const int64_t ticks = py::mod(static_cast<int64_t>(*h.stc) - static_cast<int64_t>(*stc0), kU32);
      const int64_t late =
          h.host_ns - static_cast<int64_t>(py::floordiv(static_cast<py::i128>(ticks) * 1000000000, static_cast<py::i128>(clock_hz)));
      if (!best || late < *best) {
        best = late;
        out.sync_stc = h.stc;
        out.sync_host_ns = h.host_ns;
      }
    }
  }
  out.complete = !overflow && any_eof;
  return out;
}

int64_t first_picture_ns(int64_t stamp_ns, int64_t end_ns, std::optional<int64_t> period_ns) {
  if (!period_ns || *period_ns <= 0) return stamp_ns;
  const int64_t early = end_ns - stamp_ns;
  if (early <= kFirstPicture.min_early_periods * *period_ns || early > kFirstPicture.max_early_ns) return stamp_ns;
  return end_ns - *period_ns;
}

}  // namespace depz::timing
