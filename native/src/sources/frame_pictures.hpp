// SPDX-License-Identifier: Apache-2.0
//
// The pictures of a grabbed frame: decoded from its bytes when first asked for, once
// (contracts/sdk/porting.md, "The grab hands over the bytes"). Python: RawFrame's payload
// and FrameSource.decode_to_bgr.
//
// Internal: never installed.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "sources/decode.hpp"

namespace depz::sources {

// BGR8 pixels inside a frame, valid while the frame lives.
struct PictureView {
  const unsigned char *data = nullptr;
  int32_t width = 0, height = 0, stride = 0;
};

class FramePictures {
 public:
  // What the decode needs, as it was at the grab: the source may be closed since.
  struct Geometry {
    std::string fourcc;
    int32_t width = 0, height = 0;          // the capture size
    int32_t out_width = 0, out_height = 0;  // both eyes scaled to it; 0: as decoded
    EyeLayout eyes;
    bool stereo = true;
    bool right_alone = false;  // not split: the one eye is the right one
  };
  // Called by the thread that decodes, under this object's lock: they ask for no picture of the frame.
  struct Hooks {
    std::function<void(const Bgr &)> decoded;
    std::function<void()> damaged;
  };
  // split: the picture is two eyes side by side.
  FramePictures(Geometry geometry, bool split, Hooks hooks);
  // Given decoded (a program's own source).
  FramePictures(Bgr picture, bool split);

  // The whole picture / an eye (0 left, 1 right) as a part of it, without a copy. None: the bytes do
  // not decode, or a one-eye frame's other eye. `payload`: the frame's bytes, the same at every call.
  // Any thread. Throws DepzError invalid_argument for two eyes in a picture of odd width.
  std::optional<PictureView> whole(std::string_view payload);
  std::optional<PictureView> eye_part(int eye, std::string_view payload);
  // An eye with its rows packed: copied once, a one-eye frame's is the whole picture.
  std::optional<PictureView> eye(int eye, std::string_view payload);

  int64_t decode_us() const;  // 0: not decoded, or given so

  struct Work {
    int decodes = 0, eye_copies = 0;
  };
  Work work() const {
    const std::lock_guard<std::mutex> lock(mu_);
    return work_;
  }

 private:
  enum class State { bytes, decoded, damaged };
  bool ready(std::string_view payload);  // under mu_
  PictureView part(int eye) const;       // under mu_, decoded
  bool holds(int eye) const { return split_ || (eye == 1) == geometry_.right_alone; }

  mutable std::mutex mu_;
  State state_ = State::bytes;
  const Geometry geometry_;
  const bool split_;
  Hooks hooks_;
  Bgr picture_;
  std::vector<unsigned char> eyes_[2];
  int64_t decode_us_ = 0;
  Work work_;
};

}  // namespace depz::sources
