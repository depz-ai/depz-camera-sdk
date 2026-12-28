// SPDX-License-Identifier: Apache-2.0
//
// A frame's bytes as the camera sent them -> BGR, as the reference decodes them:
// MJPG with cv2.imdecode (OpenCV's libjpeg-turbo), YUYV with
// cv2.cvtColor(COLOR_YUV2BGR_YUYV), then each eye taken from its half and turned by
// the camera model's eye layout (eye_rotations_deg, eyes_swapped; cv2.rotate).
// Python: depz_camera_sdk.sources.base
// (decode_yuyv, rotate_eyes, rotated_size, FrameSource.decode_to_bgr).
//
// Internal: never installed.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace depz::sources {

// A camera's eye layout (Python: CameraModel.eye_rotations_deg, eyes_swapped): the
// turn of the left and of the right eye (0, 90, -90; + = counter-clockwise; both 0 or
// both turned) and whether the left eye arrives in the frame's right half.
struct EyeLayout {
  std::array<int32_t, 2> rotations{0, 0};
  bool swapped = false;
  bool turned() const noexcept { return rotations[0] != 0 || rotations[1] != 0; }
  // no turn and no swap: a decode hands the picture over as it is
  bool identity() const noexcept { return !turned() && !swapped; }
  bool operator==(const EyeLayout &o) const noexcept { return rotations == o.rotations && swapped == o.swapped; }
  bool operator!=(const EyeLayout &o) const noexcept { return !(*this == o); }
};

// DepzError invalid_argument (the reference's _check_eye_layout message) for a turn not
// 0, 90 or -90, or one eye turned and the other not.
void check_eye_layout(const EyeLayout &eyes);

// A JPEG payload with its start mark, its end mark (FF D9; what follows it, a buffer's slack, does
// not matter) and, when it has restart intervals (every DEPZ camera's), all of their marks in order:
// a lost USB packet takes one with it. A camera can cut the end off a large picture: picture data is gone with the mark, so
// such a frame is never decoded, no mark is added and no hole filled; the capture drops it and
// counts it as lost (contracts/imaging/jpeg_end.json; Python: sources.base._jpeg_is_whole). A look
// over the bytes, no decode; a hole inside one interval is found by decode_to_bgr (no picture).
bool jpeg_is_whole(std::string_view payload);

// In how many strips, side by side, decode_to_bgr decodes it with OpenCV's threads as they are; 0: in
// one piece. For the tests: the picture does not show it.
int jpeg_strips(std::string_view payload);

struct Bgr {
  int32_t width = 0, height = 0;
  std::vector<unsigned char> data;  // height x width x 3, rows packed
  bool empty() const noexcept { return data.empty(); }
};

// The frame decoded, its eyes turned; empty when it does not decode (a corrupt JPEG,
// a short YUYV payload: an ordinary dropped frame). width / height: the YUYV frame's
// (MJPG reads them from the JPEG). eyes: the eye layout (rotate_eyes); an invalid one
// throws DepzError invalid_argument once the bytes decode.
// out_width x out_height: the frame resized to it (cv::INTER_AREA) before the
// turn, a live camera's output_eye (CameraSource.decode_to_bgr); 0: as decoded.
// fourcc "NV12": cv::COLOR_YUV2BGR_NV12 of a packed W x H x 3/2 payload.
// fourcc "RGBA": W x H x 4, a browser's picture (the web SDK).
Bgr decode_to_bgr(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height,
                  const EyeLayout &eyes, bool stereo, int32_t out_width = 0, int32_t out_height = 0);

// One channel of 8 bits (a frame decoded to grayscale).
struct Gray {
  int32_t width = 0, height = 0;
  std::vector<unsigned char> data;  // height x width, rows packed
  bool empty() const noexcept { return data.empty(); }
};

// The frame as the camera sent it in grayscale at its capture size divided by
// reduce (1, 2, 4 or 8), its eyes turned; empty when it does not decode.
// FrameSource.decode_to_gray: MJPG by cv2.imdecode(IMREAD_REDUCED_GRAYSCALE_n),
// YUYV its luma plane shrunk by cv2.resize INTER_AREA, NV12 (macOS: the MJPEG
// the system decoded, W x H x 3/2 bytes) its Y plane likewise. Another reduce is refused with
// DepzError invalid_argument (the reference's ValueError). contracts/imaging/decode_gray.json.
Gray decode_to_gray(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height,
                    const EyeLayout &eyes, bool stereo, int reduce);

// NV12 (macOS: the MJPEG the system decoded): a packed W x H*3/2 payload (the Y
// plane, then CbCr) of an even width and height; anything else decodes to
// nothing (Python: decode_nv12 / decode_nv12_gray returning None).
bool nv12_fits(std::string_view payload, int32_t width, int32_t height);
// The recorder's frame of an NV12 payload: cvtColor COLOR_YUV2BGR_NV12, then
// imencode(".jpg", quality); empty when it does not fit or encode
// (contracts/imaging/decode_nv12.json "jpeg").
std::string nv12_to_jpeg(std::string_view payload, int32_t width, int32_t height, int quality);

// The size of a width x height frame with its eyes put upright (Python rotate_eyes): a stereo frame's left
// eye is its left half (the right half when swapped) turned by rotations[0], its right
// eye the other half turned by rotations[1], side by side again (2W x H -> 2H x W); a
// one-eye frame is the left half's sensor (turned by rotations[1] when swapped, else
// rotations[0]). No turn and no swap: the image itself.
std::pair<int32_t, int32_t> rotated_size(int32_t width, int32_t height, const EyeLayout &eyes, bool stereo);

}  // namespace depz::sources
