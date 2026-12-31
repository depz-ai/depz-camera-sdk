// SPDX-License-Identifier: Apache-2.0
//
// The frame block (contracts/frame-block/README.md): what a camera's firmware writes about each frame into the header of
// its JPEG picture - the frame's number, the camera clock, the exposure, gain and frame length of each eye. A block that
// is missing, damaged or of another version gives nothing; it never costs a picture. No copy of the picture is made.
//
// Internal: never installed.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "timing/types.hpp"

namespace depz::cameras::frame_block {

struct GainPoint {
  int64_t value, reg;  // the `gain` control's value, the sensor's gain register
};
// A camera family of the contract. from_firmware none: no released firmware of it writes the block.
struct Family {
  std::string_view name;
  std::optional<int64_t> from_firmware, from_firmware_turned_eyes;
  int64_t line_num, line_den;  // line time in ns = line length * line_num / (line_den * multiplier)
  const GainPoint *gains;
  size_t n_gains;
};
#include "cameras/frame_block.inc"

// The family's numbers when a camera of it writes the block on this firmware number, else null (also for a firmware
// that is not known). turned_eyes: a model with turned sensors (a Varius V), which counts its own firmware.
const Family *family_of(std::string_view camera_family, bool turned_eyes, std::optional<int64_t> firmware) noexcept;

struct EyeBlock {
  uint16_t exposure_lines = 0, gain_register = 0, frame_length_lines = 0;
  bool operator==(const EyeBlock &) const = default;
};
struct FrameBlock {
  uint8_t stream = 0;   // another one at every start of a stream
  uint32_t number = 0;  // frames since the camera started
  uint32_t stc = 0;     // the camera clock at the block's event
  std::array<std::optional<EyeBlock>, 2> eyes;  // left, right; none: it does not stream, or is not known
  uint16_t line_length = 0;
  uint8_t multiplier = 0;
};

// The block in n bytes; none: not kBlockBytes of them, another version or length, a wrong check.
std::optional<FrameBlock> parse_block(const uint8_t *data, size_t n) noexcept;
// The block in the header of a JPEG picture; none: no such segment before the picture's data, or one that does not
// hold a whole block that parses. Reads the segments' heads only.
std::optional<FrameBlock> of_jpeg(std::string_view picture) noexcept;

// What the block of the stream's frame `frame` says of its light: the middle of the two eyes, an uncertainty that covers
// both, the `gain` control's value when the eyes agree and it is one, the record when the eyes are the same. none: an eye
// that streams says nothing, or the block's line time is not the mode's (within kLineTimeTolerance).
std::optional<timing::OwnExposure> exposure_of(const FrameBlock &block, const Family &family, bool stereo,
                                               const timing::TimingModel &model, int64_t frame) noexcept;
// The `gain` control's value that makes this register; none: no whole value does.
std::optional<double> gain_value(int64_t reg, const Family &family) noexcept;

// The blocks of a stream's pictures in a row (README.md section "A missed event"). The firmware can miss a frame's
// event: that picture carries the block of the one before, its number stands still. Such a block is not believed, nor
// are those of the next kSettleFrames pictures.
class PictureBlocks {
 public:
  struct Taken {
    bool believed = false;
    int64_t missing = 0;  // pictures the camera made since the last one with a block that `steps` does not count
  };
  // The next picture, `steps` (1 or more) after the last one given here by the count of whoever received them; block
  // none: it has none.
  Taken take(int64_t steps, const std::optional<FrameBlock> &block) noexcept;

 private:
  std::optional<FrameBlock> last_;
  int64_t since_ = 0;   // pictures since last_
  int64_t doubt_ = 0;   // the pictures from here on whose blocks are not believed
  int64_t behind_ = 0;  // by how many pictures missed events left the numbers behind: they may catch up
};

}  // namespace depz::cameras::frame_block
