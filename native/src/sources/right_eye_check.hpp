// SPDX-License-Identifier: Apache-2.0
//
// A DEPZ Clarity at 60 pictures a second can start with a right eye that sends no row: the camera then
// repeats one row of its line memory all the way down, in every picture until the stream is stopped
// (contracts/cameras.json right_eye_check: the modes). Whether a stream started so is told from its first
// pictures; whoever opens the camera starts it again (camera_capture.hpp open_capture). Internal.
#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "sources/decode.hpp"

namespace depz::sources {

// So many times the stream is started again before the open fails.
inline constexpr int kRightEyeRestarts = 5;
// A verdict is given after so many pictures at the latest: unknown then, and the stream is taken as it is.
inline constexpr int kRightEyePictures = 12;
// Two differences between pictures that follow each other: one could be a picture sent twice.
inline constexpr int kRightEyeStill = 2;

// What one picture's right half shows, in grey levels; its first and last 16 rows are left out.
struct RowsOfEye {
  double along = 0;  // how much the mean row varies along its length (standard deviation)
  double apart = 0;  // how far the middle one of the rows is from the mean row (mean absolute difference)
};
RowsOfEye rows_of_right_eye(const Gray &pair);

// The verdict on one stream. A new one for every stream.
//
// dead needs all three, in pictures that follow each other: the rows are one row (along at least 10 times
// apart), the row shows something (along at least 3), and the pictures do not change (less than 0.1 between
// two, where they are neither black nor white). On the one bad start kept: 36, 28 and 0.0001; on 1,330 good eyes, dark ones with them: at most 3.5,
// and never less than 0.47 between two pictures of an eye that shows something. A covered lens, black or
// white all over, shows nothing along its rows: never dead. good: one picture with a row of its own is enough, as
// a dead eye never has one.
//
// Not found: a dead eye whose repeated row is black or even (the stream before it ended in the dark). It shows nothing,
// so the verdict is unknown, as for a covered lens, and the stream goes on with it.
class RightEyeCheck {
 public:
  enum class Verdict { open, good, dead, unknown };

  // The stream's next picture as the camera sent it; one that does not decode counts for nothing but the number.
  Verdict look(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height);
  Verdict look(const Gray &pair);
  Verdict verdict() const noexcept { return verdict_; }
  int pictures() const noexcept { return pictures_; }

 private:
  Verdict verdict_ = Verdict::open;
  int pictures_ = 0, still_ = 0;
  std::vector<unsigned char> before_;  // the right half of the picture before, while it is one row
};

}  // namespace depz::sources
