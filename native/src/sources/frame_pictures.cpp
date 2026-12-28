// SPDX-License-Identifier: Apache-2.0
#include "sources/frame_pictures.hpp"

#include <chrono>
#include <cstring>
#include <utility>

#include "common/abi.hpp"

namespace depz::sources {

FramePictures::FramePictures(Geometry geometry, bool split, Hooks hooks)
    : geometry_(std::move(geometry)), split_(split), hooks_(std::move(hooks)) {}

FramePictures::FramePictures(Bgr picture, bool split)
    : state_(State::decoded), split_(split), picture_(std::move(picture)) {}

bool FramePictures::ready(std::string_view payload) {
  if (state_ == State::bytes) {
    const auto t0 = std::chrono::steady_clock::now();
    work_.decodes++;
    picture_ = decode_to_bgr(payload, geometry_.fourcc, geometry_.width, geometry_.height, geometry_.eyes,
                             geometry_.stereo, geometry_.out_width, geometry_.out_height);
    decode_us_ =
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
    state_ = picture_.empty() ? State::damaged : State::decoded;
    const Hooks hooks = std::exchange(hooks_, {});
    if (state_ == State::damaged) {
      if (hooks.damaged) hooks.damaged();
    } else if (hooks.decoded) {
      hooks.decoded(picture_);
    }
  }
  if (state_ == State::damaged) return false;
  if (split_ && picture_.width % 2 != 0)
    throw detail::DepzError(DEPZ_E_INVALID_ARGUMENT, "a stereo picture of odd width");
  return true;
}

PictureView FramePictures::part(int eye) const {
  const int32_t width = split_ ? picture_.width / 2 : picture_.width;
  return {picture_.data.data() + static_cast<size_t>(eye) * static_cast<size_t>(width) * 3, width, picture_.height,
          picture_.width * 3};
}

std::optional<PictureView> FramePictures::whole(std::string_view payload) {
  const std::lock_guard<std::mutex> lock(mu_);
  if (!ready(payload)) return std::nullopt;
  return PictureView{picture_.data.data(), picture_.width, picture_.height, picture_.width * 3};
}

std::optional<PictureView> FramePictures::eye_part(int eye, std::string_view payload) {
  const std::lock_guard<std::mutex> lock(mu_);
  if (!ready(payload) || (eye == 1 && !split_)) return std::nullopt;
  return part(eye);
}

std::optional<PictureView> FramePictures::eye(int eye, std::string_view payload) {
  const std::lock_guard<std::mutex> lock(mu_);
  if (!ready(payload) || (eye == 1 && !split_)) return std::nullopt;
  const PictureView from = part(eye);
  if (!split_) return from;
  std::vector<unsigned char> &to = eyes_[eye];
  const size_t row = static_cast<size_t>(from.width) * 3;
  if (to.empty()) {
    std::vector<unsigned char> copy(row * static_cast<size_t>(from.height));
    for (int32_t y = 0; y < from.height; y++)
      std::memcpy(copy.data() + row * static_cast<size_t>(y),
                  from.data + static_cast<size_t>(from.stride) * static_cast<size_t>(y), row);
    to = std::move(copy);
    work_.eye_copies++;
  }
  return PictureView{to.data(), from.width, from.height, from.width * 3};
}

int64_t FramePictures::decode_us() const {
  const std::lock_guard<std::mutex> lock(mu_);
  return decode_us_;
}

}  // namespace depz::sources
