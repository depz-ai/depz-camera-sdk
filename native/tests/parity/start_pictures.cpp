// SPDX-License-Identifier: Apache-2.0
//
// The family `start-pictures` (contracts/first-frames/vectors.json): which pictures carry the
// calibration strip, and which pictures of a stream's start are given out; and every strip of
// contracts/first-frames/strip_vectors.json is found and read (sources/strip_reader.hpp): the pieces, the
// streams, a camera opened for its calibration. Whether a record verifies is the closed part's
// (parity_closed.cpp runs the same streams with it).
#include <miniz.h>

#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "parity.hpp"
#include "recording/mkv.hpp"
#include "sources/start_pictures.hpp"
#include "sources/strip_reader.hpp"
#include "strip_streams.hpp"

namespace depz::parity {

namespace {

// The piece the vectors have, or null.
void same_piece(Check &c, const std::optional<sources::StripPiece> &got, const json &want) {
  c.equal("a piece", got.has_value(), !want.is_null());
  if (!got || want.is_null()) return;
  c.equal("tag", got->tag, want.at("tag").get<int32_t>());
  c.equal("length", got->length, want.at("length").get<int32_t>());
  c.equal("number", got->number, want.at("number").get<int32_t>());
  c.truth("data", got->data == strips::bytes64(want.at("data")));
}

}  // namespace

Result run_start_pictures(const std::filesystem::path &contracts) {
  Result r;
  const json doc = load(contracts / "first-frames" / "vectors.json");
  {
    Check c(r, "numbers");
    c.equal("marker", sources::kStripMarker, doc.at("marker").get<int32_t>());
    c.equal("min_contrast", sources::kStripMinContrast, doc.at("min_contrast").get<int32_t>());
    c.equal("flat", sources::kStripFlat, doc.at("flat").get<int32_t>());
    c.equal("under", sources::kStripUnder, doc.at("under").get<int32_t>());
    c.equal("tile_step", sources::kStripTileStep, doc.at("tile_step").get<int32_t>());
    c.equal("tile_ratio", sources::kStripTileRatio, doc.at("tile_ratio").get<int32_t>());
    c.equal("tiles", sources::kStripTiles, doc.at("tiles").get<int32_t>());
    c.equal("edge", sources::kStripEdge, doc.at("edge").get<int32_t>());
    c.equal("doubtful_more", sources::kDoubtfulMore, doc.at("doubtful_more").get<int32_t>());
    c.equal("clean_to_end", sources::kCleanToEnd, doc.at("clean_to_end").get<int32_t>());
    c.equal("longest_message", sources::kLongestMessage, doc.at("longest_message").get<int32_t>());
    for (const json &l : doc.at("longest_look")) {
      const int32_t w = l.at("width"), h = l.at("height");
      c.equal("longest_look " + std::to_string(w) + "x" + std::to_string(h), sources::longest_look(w, h),
              l.at("pictures").get<int32_t>());
    }
    for (const json &l : doc.at("most_left_out"))
      c.equal("most_left_out " + l.at("width").dump(), sources::most_left_out(l.at("width"), l.at("height")),
              l.at("pictures").get<int32_t>());
  }
  auto value = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
  std::map<std::string, std::string> drawn;
  for (const json &cs : doc.at("pictures")) {
    Check c(r, cs.at("what").get<std::string>());
    const std::string hex = cs.at("hex");
    std::string bytes;
    for (size_t i = 0; i + 1 < hex.size(); i += 2)
      bytes.push_back(static_cast<char>((value(hex[i]) << 4) | value(hex[i + 1])));
    drawn[cs.at("what").get<std::string>()] = bytes;
    const json &strip = cs.at("strip");
    const std::optional<bool> got =
        sources::has_strip(bytes, cs.at("fourcc").get<std::string>(), cs.at("width"), cs.at("height"));
    c.equal("doubtful", sources::may_be_strip(bytes, cs.at("fourcc").get<std::string>(), cs.at("width"), cs.at("height")),
            cs.at("doubtful").get<bool>());
    c.equal("readable", got.has_value(), !strip.is_null());
    const auto marker =
        sources::has_strip(bytes, cs.at("fourcc").get<std::string>(), cs.at("width"), cs.at("height"), false);
    c.truth("marker", cs.at("marker") == (marker ? json(*marker) : json(nullptr)));
    if (got && !strip.is_null()) c.equal("strip", *got, strip.get<bool>());
  }
  for (const json &cs : doc.at("scenes")) {  // whole starts of drawn pictures, in turn
    Check c(r, "a start of " + cs.at("pictures").dump() + (cs.at("sends").get<bool>() ? ", sends" : ""));
    sources::StartPictures start(cs.at("width"), cs.at("height"), cs.at("sends"));
    const auto turn = cs.at("pictures").get<std::vector<std::string>>();
    for (size_t i = 0; i < cs.at("of").get<size_t>(); i++) start.leave_out(drawn.at(turn[i % turn.size()]), "MJPG");
    c.equal("left out", start.skipped(), cs.at("left_out").get<int64_t>());
  }
  for (const json &cs : doc.at("streams")) {
    Check c(r, cs.at("what").get<std::string>());
    sources::StartPictures start(cs.at("width"), cs.at("height"), cs.at("sends"));
    const std::string seen = cs.at("pictures");
    std::vector<int64_t> given;
    int64_t ended = -1;
    for (size_t i = 0; i < seen.size(); i++) {
      const std::optional<bool> strip = seen[i] == 'x' ? std::nullopt : std::optional<bool>(seen[i] == 's');
      if (!start.note(strip, seen[i] == 'd')) given.push_back(static_cast<int64_t>(i));
      if (ended < 0 && !start.looking()) ended = static_cast<int64_t>(i);
    }
    c.truth("the pictures given", given == cs.at("given").get<std::vector<int64_t>>());
    c.equal("skipped", start.skipped(), cs.at("skipped").get<int64_t>());
    c.equal("last_looked_at", ended, cs.at("last_looked_at").is_null() ? -1 : cs.at("last_looked_at").get<int64_t>());
    c.equal("gave_up", start.gave_up(), cs.at("gave_up").get<bool>());
  }
  for (const json &cs : doc.at("recordings")) {  // cameras that send no strip: what is left out wrongly
    const std::string file = cs.at("file");
    Check c(r, file);
    const recording::MkvReader mkv((contracts.parent_path() / file).string());
    const auto blocks = mkv.blocks(*mkv.video_track());
    sources::StartPictures start(cs.at("width"), cs.at("height"), cs.at("sends"));
    std::vector<int64_t> left;
    const size_t n = cs.at("pictures").get<size_t>();
    for (size_t i = 0; i < n && i < blocks.size(); i++)
      if (start.leave_out(mkv.read(blocks[i]), "MJPG")) left.push_back(static_cast<int64_t>(i));
    c.truth("pictures", blocks.size() >= n);
    c.truth("left out", left == cs.at("left_out").get<std::vector<int64_t>>());
  }
  const json vectors = load(contracts / "first-frames" / "strip_vectors.json");
  {
    Check c(r, "strips: numbers");
    c.equal("marker", sources::kStripMarker, vectors.at("marker").get<int32_t>());
    c.equal("min_contrast", sources::kStripMinContrast, vectors.at("min_contrast").get<int32_t>());
    c.equal("clean_to_end", sources::kCleanToEnd, vectors.at("clean_to_end").get<int32_t>());
    c.equal("version", sources::kStripVersion, vectors.at("version").get<int32_t>());
    c.equal("head", sources::kStripHead, vectors.at("head").get<int32_t>());
    c.equal("tagged", sources::kStripTagged, vectors.at("tagged").get<int32_t>());
    const json &l = vectors.at("limits");
    c.equal("limit_s", sources::kStripLimitMs / 1000.0, l.at("limit_s").get<double>());
    c.equal("first_picture_s", sources::kFirstPictureMs / 1000.0, l.at("first_picture_s").get<double>());
    c.equal("stall_s", sources::kStallMs / 1000.0, l.at("stall_s").get<double>());
    c.equal("starts", sources::kStripStarts, l.at("starts").get<int32_t>());
  }
  for (const json &cs : vectors.at("pieces")) {
    Check c(r, "strips, a piece: " + cs.at("what").get<std::string>());
    same_piece(c, sources::parse_piece(strips::bytes64(cs.at("bytes"))), cs.at("piece"));
  }
  strips::run(r, vectors, [](const json &, const std::string &whole) {
    return [whole](const std::string &record) { return !whole.empty() && record == whole; };
  });
  for (const std::string fourcc : {"MJPG", "YUYV"}) {  // a start as a camera sends it: colour, 4:2:2, restart marks
    Check c(r, "strips, a start in " + fourcc);
    const json none = json::array();
    const strips::Camera camera{none, strips::bytes64(vectors.at("messages").at("own"))};
    const int32_t w = strips::Camera::kWidth;
    sources::StripReader reader(w, strips::Camera::kHeight, [&](const std::string &record) { return record == camera.message; });
    for (const char *word : {"0", "clean", "1"}) {
      c.truth(std::string("read before ") + word, reader.result() == sources::StripResult::kReading);
      const std::string luma = camera.picture(word);
      std::string bytes;
      if (fourcc == "YUYV") {
        for (const char y : luma) bytes += {y, '\x80'};
      } else {
        const cv::Mat gray(static_cast<int>(luma.size()) / w, w, CV_8UC1, const_cast<char *>(luma.data()));
        cv::Mat colour;
        cv::merge(std::vector<cv::Mat>{gray, gray, gray}, colour);
        std::vector<unsigned char> jpeg;
        c.truth("encoded", cv::imencode(".jpg", colour, jpeg,
                                        {cv::IMWRITE_JPEG_QUALITY, 80, cv::IMWRITE_JPEG_RST_INTERVAL, 80,
                                         cv::IMWRITE_JPEG_SAMPLING_FACTOR, cv::IMWRITE_JPEG_SAMPLING_FACTOR_422}));
        bytes.assign(jpeg.begin(), jpeg.end());
      }
      reader.look(bytes, fourcc);
    }
    c.truth("whole", reader.result() == sources::StripResult::kWhole);
    c.truth("record", reader.record() == camera.message);
  }
  for (const json &cs : vectors.at("pictures")) {
    if (cs.contains("tiles")) continue;  // the mode for a browser: this SDK never opens it
    Check c(r, "strips: " + cs.at("what").get<std::string>());
    const int32_t w = cs.at("width"), h = cs.at("height");
    const std::vector<uint8_t> packed = base64(cs.at("luma"));
    std::string lines(static_cast<size_t>(w) * cs.at("lines").get<size_t>(), '\0');
    const size_t n = tinfl_decompress_mem_to_mem(lines.data(), lines.size(), packed.data(), packed.size(),
                                                 TINFL_FLAG_PARSE_ZLIB_HEADER);
    c.truth("the picture", n == lines.size());
    const std::string is = cs.at("is");
    c.equal("strip", sources::has_strip(lines, "NV12", w, h).value_or(false), is == "piece" || is == "strip");
    same_piece(c, sources::read_piece(lines, "NV12", w, h), cs.at("piece"));
    if (is == "doubtful" || is == "clean")
      c.equal("doubtful", sources::may_be_strip(lines, "NV12", w, h), is == "doubtful");
  }
  return r;
}

}  // namespace depz::parity
