// SPDX-License-Identifier: Apache-2.0
#include "sources/strip_reader.hpp"

#include <algorithm>
#include <chrono>

#include "common/abi.hpp"

namespace depz::sources {

namespace {

int32_t big_endian(std::string_view s, size_t at) {
  return static_cast<int32_t>(static_cast<unsigned char>(s[at])) << 8 | static_cast<unsigned char>(s[at + 1]);
}

// CRC-16/CCITT-FALSE.
int32_t crc16(std::string_view data) {
  uint32_t crc = 0xFFFF;
  for (const char c : data) {
    crc ^= static_cast<uint32_t>(static_cast<unsigned char>(c)) << 8;
    for (int bit = 0; bit < 8; bit++) crc = (crc << 1 ^ (crc & 0x8000 ? 0x1021U : 0U)) & 0xFFFF;
  }
  return static_cast<int32_t>(crc);
}

int64_t steady_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

StripReader read_stream(platform::CaptureStream &stream, const StripReader::Verify &verify, int64_t until,
                        const std::function<int64_t()> &now_ms) {
  StripReader reader(stream.width(), stream.height(), verify);
  const std::string fourcc = stream.fourcc();
  int64_t wait_until = std::min(until, now_ms() + kFirstPictureMs);
  while (reader.result() == StripResult::kReading) {
    const int64_t left = wait_until - now_ms();
    std::optional<platform::StreamFrame> frame;
    if (left > 0) frame = stream.next(static_cast<int32_t>(left));
    if (!frame) {
      reader.stop();
      break;
    }
    const int64_t before = reader.new_pieces();
    reader.look(stream.trim_payload(std::move(frame->payload)), fourcc);
    if (reader.pictures() == 1 || reader.new_pieces() > before) wait_until = std::min(until, now_ms() + kStallMs);
  }
  return reader;
}

}  // namespace

std::optional<StripPiece> parse_piece(std::string_view data) {
  if (data.size() <= kStripHead + 2 || crc16(data.substr(0, data.size() - 2)) != big_endian(data, data.size() - 2))
    return std::nullopt;
  if (big_endian(data, 0) != kStripMarker || data[2] != kStripVersion) return std::nullopt;
  StripPiece p;
  p.tag = static_cast<unsigned char>(data[3]);
  p.length = big_endian(data, 4);
  p.number = big_endian(data, 6);
  p.data = data.substr(kStripHead, data.size() - kStripHead - 2);
  if (static_cast<int64_t>(p.number) * static_cast<int64_t>(p.data.size()) >= p.length) return std::nullopt;
  return p;
}

std::optional<StripPiece> read_piece(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height) {
  for (const std::string &bytes : strip_bytes(payload, fourcc, width, height))
    if (auto piece = parse_piece(bytes)) return piece;
  return std::nullopt;
}

const char *strip_result_name(StripResult r) noexcept {
  switch (r) {
    case StripResult::kWhole: return "whole";
    case StripResult::kDamaged: return "damaged";
    case StripResult::kNone: return "none";
    case StripResult::kUnfinished: return "unfinished";
    case StripResult::kReading: break;
  }
  return "";
}

StripResult StripReader::look(std::string_view payload, std::string_view fourcc) {
  if (result_ != StripResult::kReading) return result_;
  const std::optional<bool> strip = has_strip(payload, fourcc, width_, height_);
  if (strip.value_or(false)) {
    const std::optional<StripPiece> piece = read_piece(payload, fourcc, width_, height_);
    return note(Seen::kStrip, piece ? &*piece : nullptr);
  }
  if (may_be_strip(payload, fourcc, width_, height_)) return note(Seen::kDoubtful);
  return note(strip ? Seen::kClean : Seen::kUnreadable);
}

StripResult StripReader::note(Seen seen, const StripPiece *piece) {
  if (result_ != StripResult::kReading) return result_;
  pictures_++;
  const bool strip = seen == Seen::kStrip;
  start_.note(seen == Seen::kUnreadable ? std::nullopt : std::optional<bool>(strip), seen == Seen::kDoubtful);
  sends_ = sends_ || strip;
  if (strip && piece != nullptr && add(*piece)) result_ = StripResult::kWhole;
  else if (start_.clean_to_end() || !start_.looking()) stop();
  return result_;
}

StripResult StripReader::stop() {
  if (result_ == StripResult::kReading)
    result_ = sends_ ? StripResult::kDamaged : start_.clean_to_end() ? StripResult::kNone : StripResult::kUnfinished;
  return result_;
}

bool StripReader::add(const StripPiece &piece) {
  const std::tuple<int32_t, int32_t, size_t> of{piece.tag, piece.length, piece.data.size()};
  if (of != of_) {  // another record: from the start
    of_ = of;
    pieces_.clear();
  }
  if (pieces_.insert_or_assign(piece.number, piece.data).second) new_pieces_++;
  const size_t length = static_cast<size_t>(piece.length), each = piece.data.size();
  if (pieces_.size() < (length + each - 1) / each) return false;
  std::string record;
  for (const auto &[number, data] : pieces_) record += data;  // (no number is behind the last: parse_piece)
  record.resize(length);
  if ((crc16(std::string_view(record).substr(0, kStripTagged)) & 0xFF) == piece.tag && verify_(record)) {
    record_ = std::move(record);
    return true;
  }
  pieces_.clear();
  return false;
}

StripReader read_strips(const OpenStrips &open_stream, const StripReader::Verify &verify,
                        const std::function<int64_t()> &now_ms) {
  using depz::detail::DepzError;
  const std::function<int64_t()> clock = now_ms ? now_ms : steady_ms;
  const int64_t until = clock() + kStripLimitMs;
  std::optional<StripReader> best;
  std::optional<DepzError> failed;
  for (int32_t start = 0; start < kStripStarts; start++) {
    const int64_t left = until - clock();
    if (left <= 0) break;
    try {
      const std::unique_ptr<platform::CaptureStream> stream = open_stream(left);
      struct Closed {
        platform::CaptureStream &s;
        ~Closed() {
          try {
            s.close();
          } catch (...) {  // a camera that is gone
          }
        }
      } closed{*stream};
      StripReader reader = read_stream(*stream, verify, until, clock);
      const StripResult r = reader.result();
      if (!best || r == StripResult::kWhole || r == StripResult::kDamaged) best.emplace(std::move(reader));
      if (r == StripResult::kWhole) break;
    } catch (const DepzError &e) {
      failed.emplace(e);
    }
  }
  if (!best) throw DepzError(*failed);  // (the first start is always made)
  return std::move(*best);
}

}  // namespace depz::sources
