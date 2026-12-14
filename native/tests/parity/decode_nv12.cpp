// SPDX-License-Identifier: Apache-2.0
//
// The family `decode-nv12` (contracts/imaging/decode_nv12.json): macOS's NV12 frames
// (the MJPEG the system decoded) as the reference decodes them. For each payload,
// eye layout and reduce: the gray (FrameSource.decode_to_gray: the Y plane) and, at
// reduce 1, the BGR (decode_to_bgr: COLOR_YUV2BGR_NV12) - size, sha256 of the rows
// (exact) and mean - and, with no turn and no swap, the recorder's frame (nv12_to_jpeg) decoded
// again, its mean within mean_tolerance; the image buffer's slack cut by the trim
// (trim_to_nv12_size); payloads that decode to nothing (short, empty, odd sizes);
// a reduce other than 1, 2, 4 or 8 refused with invalid_argument.
#include <array>
#include <map>
#include <string>
#include <vector>

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>

#include "common/abi.hpp"
#include "parity.hpp"
#include "platform/capture_stream.hpp"
#include "sha256.hpp"
#include "sources/decode.hpp"

namespace fs = std::filesystem;

namespace depz::parity {

namespace {

std::string unhex(const std::string &text) {
  std::string out;
  out.reserve(text.size() / 2);
  auto value = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
  for (size_t i = 0; i + 1 < text.size(); i += 2)
    out.push_back(static_cast<char>((value(text[i]) << 4) | value(text[i + 1])));
  return out;
}

struct Payload {
  std::string bytes;
  int32_t width = 0, height = 0;
  bool stereo = true;
};

template <class Image>
void compare(Check &c, const std::string &what, const Image &got, size_t channels, const json &want, double tolerance) {
  if (want.is_null()) {
    c.truth(what + " decodes to nothing", got.data.empty());
    return;
  }
  if (!c.truth(what + " decodes", !got.data.empty())) return;
  json shape = json::array({got.height, got.width});
  if (channels == 3) shape.push_back(3);
  c.equal(what + " shape", shape, want.at("shape"));
  const std::string_view rows(reinterpret_cast<const char *>(got.data.data()), got.data.size());
  c.equal(what + " sha256", sha256_hex(rows), want.at("sha256").get<std::string>());
  double sum = 0;
  for (unsigned char v : got.data) sum += v;
  c.close(what + " mean", sum / static_cast<double>(got.data.size()), want.at("mean").get<double>(), tolerance, false,
          "mean (levels)");
}

}  // namespace

Result run_decode_nv12(const fs::path &contracts) {
  Result r;
  const json doc = load(contracts / "imaging" / "decode_nv12.json");
  const double tolerance = doc.at("mean_tolerance");
  std::map<std::string, Payload> payloads;
  for (const json &p : doc.at("payloads"))
    payloads[p.at("name")] = {unhex(p.at("hex")), p.at("width"), p.at("height"), p.at("stereo")};
  for (const json &cs : doc.at("cases")) {
    const Payload &p = payloads.at(cs.at("payload"));
    const sources::EyeLayout eyes{cs.at("eye_rotations_deg").get<std::array<int32_t, 2>>(), cs.at("eyes_swapped")};
    const int reduce = cs.at("reduce");
    Check c(r, cs.at("payload").get<std::string>() + " eyes " + cs.at("eye_rotations_deg").dump() +
                   (eyes.swapped ? " swapped" : "") + " reduce " + std::to_string(reduce));
    compare(c, "gray", sources::decode_to_gray(p.bytes, "NV12", p.width, p.height, eyes, p.stereo, reduce), 1,
            cs.at("gray"), tolerance);
    if (cs.contains("bgr"))
      compare(c, "bgr", sources::decode_to_bgr(p.bytes, "NV12", p.width, p.height, eyes, p.stereo, 0, 0), 3,
              cs.at("bgr"), tolerance);
    if (cs.contains("jpeg")) {
      const std::string jpeg = sources::nv12_to_jpeg(p.bytes, p.width, p.height, cs.at("jpeg").at("quality"));
      if (c.truth("jpeg encodes", !jpeg.empty())) {
        const std::vector<unsigned char> buf(jpeg.begin(), jpeg.end());
        const cv::Mat img = cv::imdecode(buf, cv::IMREAD_COLOR);
        if (c.truth("jpeg decodes", !img.empty()))
          c.close("jpeg decoded mean", cv::mean(img.reshape(1))[0], cs.at("jpeg").at("decoded_mean").get<double>(),
                  tolerance, false, "mean (levels)");
      }
    }
  }
  {
    const json &t = doc.at("trimmed");
    const Payload &p = payloads.at(t.at("payload"));
    Check c(r, "trimmed: " + t.at("payload").get<std::string>() + " slack " + std::to_string(t.at("slack").get<int>()));
    const std::string packet = p.bytes + std::string(t.at("slack").get<size_t>(), '\0');
    c.equal("packet length", static_cast<int64_t>(packet.size()), t.at("packet_length").get<int64_t>());
    const std::string trimmed = platform::trim_to_nv12_size(packet, p.width, p.height);
    c.equal("trimmed length", static_cast<int64_t>(trimmed.size()), t.at("trimmed_length").get<int64_t>());
    c.truth("trimmed is the frame", trimmed == p.bytes);
  }
  for (const json &cs : doc.at("nothing")) {
    Check c(r,
            "nothing: " + cs.at("what").get<std::string>() + " reduce " + std::to_string(cs.at("reduce").get<int>()));
    const std::string bytes = unhex(cs.at("hex"));
    compare(
        c, "gray",
        sources::decode_to_gray(bytes, "NV12", cs.at("width"), cs.at("height"), {}, cs.at("stereo"), cs.at("reduce")), 1,
        cs.at("gray"), tolerance);
    if (cs.at("reduce").get<int>() == 1)
      compare(c, "bgr",
              sources::decode_to_bgr(bytes, "NV12", cs.at("width"), cs.at("height"), {}, cs.at("stereo"), 0, 0), 3,
              cs.at("bgr"), tolerance);
  }
  const Payload &first = payloads.begin()->second;
  for (const json &cs : doc.at("refused")) {
    const int reduce = cs.at("reduce");
    Check c(r, "refused: reduce " + std::to_string(reduce));
    try {
      (void)sources::decode_to_gray(first.bytes, "NV12", first.width, first.height, {}, first.stereo, reduce);
      c.fail("taken");
    } catch (const detail::DepzError &e) {
      c.equal("code", std::string(depz_status_name(e.code())), cs.at("error").get<std::string>());
    }
  }
  return r;
}

}  // namespace depz::parity
