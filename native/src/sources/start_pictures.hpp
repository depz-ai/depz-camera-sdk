// SPDX-License-Identifier: Apache-2.0
//
// The pictures of a stream's start that carry the camera's calibration as a strip of
// black and white cells over the first lines (contracts/first-frames): found here and
// left out by the capture before anyone gets them. A clean picture between two of them
// is given at once. Only for a camera whose firmware is known to send a strip a second, looser
// test finds one whose marker is damaged; it may leave out a clean picture.
// Python: depz_camera_sdk.sources.start_pictures.
//
// Internal: never installed.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace depz::sources {

inline constexpr int32_t kStripMarker = 0xD52C;  // the first 16 cells, the highest bit at the left, white = 1
inline constexpr int32_t kStripMinContrast = 40;
inline constexpr int32_t kStripFlat = 2;    // an empty strip: its lightest and darkest pixel are no further apart,
inline constexpr int32_t kStripUnder = 20;  // and in half of its columns or more the picture under it differs by so much
// The looser test: a tile of 64 x 8 pixels with the strip's cells (the mean step at their borders, and so many
// times the mean step inside them; one tile in so many is enough), or a sharp edge under the strip in one column of
// so many. So many more pictures than the strips seen are left out on it alone: beyond, the scene looks so.
inline constexpr int32_t kStripTileStep = 16;
inline constexpr int32_t kStripTileRatio = 4;
inline constexpr int32_t kStripTiles = 20;
inline constexpr int32_t kStripEdge = 4;
inline constexpr int32_t kDoubtfulMore = 3;
// So many pictures running without a strip end the looking at a camera that has shown none and is not known to. At any
// other they end only the looser test: a change of the exposure holds the pattern, so more strips can follow.
inline constexpr int32_t kCleanToEnd = 6;
inline constexpr int32_t kLongestMessage = 12543;  // the longest calibration a camera draws, in bytes

// After so many pictures of a stream the looking ends in any case.
int32_t longest_look(int32_t width, int32_t height);

// No more pictures of a stream are left out: the strips a camera draws for kLongestMessage (two rounds and two more).
int32_t most_left_out(int32_t width, int32_t height);

// Whether the picture, as the camera sent it, carries the strip; none when it cannot be read.
// empty: an empty strip counts too, else the marker alone.
std::optional<bool> has_strip(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height,
                              bool empty = true);

// The looser test, on the strip's place only; also for a picture with a part missing.
bool may_be_strip(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height);

// The bytes of the picture's strip (white = 1, the highest bit first), once for each kind of cell its marker is
// read with; none: no strip, or a part of its lines is missing. sources/strip_reader.hpp reads them.
std::vector<std::string> strip_bytes(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height);

// Which pictures of one stream are left out at its start. A new one for every stream.
class StartPictures {
 public:
  StartPictures() = default;  // looks at nothing
  // sends: the camera's firmware is known to send the strip; else the marker alone counts.
  StartPictures(int32_t width, int32_t height, bool sends)
      : width_(width),
        height_(height),
        longest_(longest_look(width, height)),
        most_(most_left_out(width, height)),
        doubts_(sends ? kDoubtfulMore : 0),
        sends_(sends),
        pattern_(sends),
        looking_(true) {}
  // The stream's next picture: true when nobody may get it.
  bool leave_out(std::string_view payload, std::string_view fourcc) {
    if (!looking_) return false;
    const std::optional<bool> strip = has_strip(payload, fourcc, width_, height_, false);
    return note(strip, !strip.value_or(false) && doubts_ > 0 && !clean_to_end() &&
                           may_be_strip(payload, fourcc, width_, height_));
  }
  // leave_out of a picture looked at already (none: not readable, neither clean nor marked;
  // doubtful: the looser test's answer)
  bool note(std::optional<bool> strip, bool doubtful = false);
  bool looking() const noexcept { return looking_; }  // false once the pattern is over
  bool gave_up() const noexcept { return gave_up_; }  // over by its longest time, or one strip too many
  int64_t skipped() const noexcept { return skipped_; }
  bool clean_to_end() const noexcept { return clean_ >= kCleanToEnd; }  // the last kCleanToEnd readable ones were clean

 private:
  int32_t width_ = 0, height_ = 0, longest_ = 0, most_ = 0, seen_ = 0, clean_ = 0;
  int32_t doubts_ = 0;  // doubtful pictures that may still be left out
  bool sends_ = false;
  bool pattern_ = false;  // the camera sends strips: known, or seen
  bool looking_ = false, gave_up_ = false;
  int64_t skipped_ = 0;
};

}  // namespace depz::sources
