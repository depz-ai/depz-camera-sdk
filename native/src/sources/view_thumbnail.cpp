// SPDX-License-Identifier: Apache-2.0
#include "sources/view_thumbnail.hpp"

#include <opencv2/imgproc.hpp>

#include "common/abi.hpp"

namespace depz::sources {

ViewThumbnail view_thumbnail(const uint8_t *gray, int32_t width, int32_t height, int64_t stride) {
  if (gray == nullptr || width <= 0 || height <= 0 || stride < width)
    throw detail::DepzError(DEPZ_E_INVALID_ARGUMENT, "the view thumbnail needs a gray image");
  // cv::Mat over the caller's bytes, not copied (resize only reads them)
  const cv::Mat src(height, width, CV_8UC1, const_cast<uint8_t *>(gray), static_cast<size_t>(stride));
  ViewThumbnail out{};
  cv::Mat dst(kThumbHeight, kThumbWidth, CV_8UC1, out.data());
  cv::resize(src, dst, cv::Size(kThumbWidth, kThumbHeight), 0, 0, cv::INTER_AREA);
  return out;
}

}  // namespace depz::sources
