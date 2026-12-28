// SPDX-License-Identifier: Apache-2.0
//
// The calibration in the pictures of a stream's start: what the strips say (contracts/first-frames,
// STRIP.md). start_pictures.hpp finds the pictures with a strip and keeps them from everyone; this reads
// them: the pieces of one record, each with its own check sum, put together over a stream, and over a second
// one when nothing whole came, inside a time limit. What a record says is the closed part's (`verify`).
// Python: depz_camera_sdk.sources.strip_reader.
//
// Internal: never installed.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

#include "platform/capture_stream.hpp"
#include "sources/start_pictures.hpp"

namespace depz::sources {

inline constexpr int32_t kStripVersion = 2;      // of the strip's content this reader knows
inline constexpr int32_t kStripHead = 8;         // bytes of a piece before its data
inline constexpr int32_t kStripTagged = 40;      // the first bytes of a record, of which a piece's tag is made
inline constexpr int32_t kStripLimitMs = 4000;   // the whole reading, from the request on
inline constexpr int32_t kFirstPictureMs = 2000;  // a stream without a picture for so long is given up
inline constexpr int32_t kStallMs = 1000;        // so long after the first picture or the last new piece a stream ends
inline constexpr int32_t kStripStarts = 2;       // the stream is started so many times at most

// A strip's content, its check sum verified.
struct StripPiece {
  int32_t tag = 0, length = 0, number = 0;  // length: of the whole record, in bytes
  std::string data;
};

// The piece a strip's bytes are; none: damaged, of another version, or not possible.
std::optional<StripPiece> parse_piece(std::string_view data);
// The piece in a picture as the camera sent it; none: no strip, or one that cannot be read.
std::optional<StripPiece> read_piece(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height);

enum class StripResult {
  kReading,     // goes on
  kWhole,       // the record came out, verified
  kDamaged,     // the camera sends its calibration and it did not come out
  kNone,        // no strip, and the pictures were clean long enough to say so
  kUnfinished,  // no strip, and too few clean pictures
};
const char *strip_result_name(StripResult r) noexcept;  // the reference's word; "" for kReading

// The calibration out of one stream's first pictures. A new one for every stream.
class StripReader {
 public:
  // Whether these bytes are a whole record that verifies, of this camera.
  using Verify = std::function<bool(const std::string &record)>;
  // What a picture is (none of them: it cannot be read).
  enum class Seen { kUnreadable, kClean, kDoubtful, kStrip };

  StripReader(int32_t width, int32_t height, Verify verify)
      : width_(width), height_(height), verify_(std::move(verify)), start_(width, height, true) {}
  StripResult look(std::string_view payload, std::string_view fourcc);  // the stream's next picture
  // look of a picture looked at already; piece: kStrip's, when it could be read.
  StripResult note(Seen seen, const StripPiece *piece = nullptr);
  // No more pictures: the result, never kReading from here on.
  StripResult stop();

  StripResult result() const noexcept { return result_; }
  const std::string &record() const noexcept { return record_; }  // kWhole's
  int64_t pictures() const noexcept { return pictures_; }         // looked at, readable or not
  int64_t new_pieces() const noexcept { return new_pieces_; }     // that were not there before

 private:
  bool add(const StripPiece &piece);

  int32_t width_, height_;
  Verify verify_;
  StartPictures start_;
  std::tuple<int32_t, int32_t, size_t> of_{-1, 0, 0};  // the record whose pieces are being collected
  std::map<int32_t, std::string> pieces_;
  bool sends_ = false;
  int64_t pictures_ = 0, new_pieces_ = 0;
  std::string record_;
  StripResult result_ = StripResult::kReading;
};

// Starts a stream (the time left, in ms); throws the stream's refusal.
using OpenStrips = std::function<std::unique_ptr<platform::CaptureStream>(int64_t left_ms)>;

// The calibration out of the first pictures of a camera that sends it: the reader with the best result of
// at most kStripStarts streams, all within kStripLimitMs. Throws the last stream's DepzError when none
// could be read at all. `now_ms`: a steady clock (the tests give their own). `open_stream` keeps to
// its time itself (stream_thread.hpp).
StripReader read_strips(const OpenStrips &open_stream, const StripReader::Verify &verify,
                        const std::function<int64_t()> &now_ms = {});

}  // namespace depz::sources
