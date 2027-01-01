// SPDX-License-Identifier: Apache-2.0
//
// Decoding through OpenCV, as the reference: see decode.hpp.
#include "sources/decode.hpp"
#include "sources/picture_mark.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <map>
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <optional>
#include <string>
#include <vector>

#include "common/abi.hpp"

namespace depz::sources {

namespace {

Bgr from_mat(const cv::Mat &m) {
  Bgr out;
  if (m.empty() || m.type() != CV_8UC3) return out;
  out.width = m.cols;
  out.height = m.rows;
  out.data.resize(static_cast<size_t>(m.cols) * static_cast<size_t>(m.rows) * 3);
  const size_t row = static_cast<size_t>(m.cols) * 3;
  for (int y = 0; y < m.rows; y++) std::memcpy(out.data.data() + row * static_cast<size_t>(y), m.ptr(y), row);
  return out;
}

cv::Mat turn_one(const cv::Mat &m, int32_t rotation) {
  if (rotation == 0) return m;
  cv::Mat out;
  cv::rotate(m, out, rotation == 90 ? cv::ROTATE_90_COUNTERCLOCKWISE : cv::ROTATE_90_CLOCKWISE);
  return out;
}

// rotate_eyes on a picture (any type): each eye from its half, turned
cv::Mat upright(const cv::Mat &m, const EyeLayout &eyes, bool stereo) {
  if (eyes.identity()) return m;
  check_eye_layout(eyes);
  if (!stereo) return turn_one(m, eyes.swapped ? eyes.rotations[1] : eyes.rotations[0]);
  const int half = m.cols / 2;
  const cv::Mat first = m(cv::Rect(0, 0, half, m.rows)), second = m(cv::Rect(half, 0, half, m.rows));
  const cv::Mat &left = eyes.swapped ? second : first, &right = eyes.swapped ? first : second;
  cv::Mat out;
  cv::hconcat(turn_one(left, eyes.rotations[0]), turn_one(right, eyes.rotations[1]), out);
  return out;
}

bool sensor_rotation(int32_t r) { return r == 0 || r == 90 || r == -90; }

// base._JpegScan: what a baseline JPEG with restart intervals (every DEPZ camera's) says of its
// picture data - where it starts, how many blocks (MCUs) it has and how many an interval, the code
// tables. A hole in the data (a lost USB packet) takes a restart mark with it, or lies inside an
// interval: then the decoder makes the blocks it has no data for gray, to the interval's end.
class JpegScan {
 public:
  // None: another kind of JPEG (no restart intervals, progressive, one component).
  static std::optional<JpegScan> of(std::string_view p) {
    JpegScan s;
    std::string_view frame;
    size_t i = 2;
    while (i + 4 <= p.size() && byte(p, i) == 0xFF) {
      const int mark = byte(p, i + 1);
      const size_t n = word(p, i + 2);
      std::string_view seg = n > 2 ? p.substr(i + 4, n - 2) : std::string_view();
      if (mark == 0xC0) s.height_at_ = i + 5;
      if (mark == 0xE1 && seg.size() > 6) s.exif_ = true;  // (every DEPZ camera sends one of 6 zero bytes)
      i += 2 + n;
      if (mark == 0xDD && seg.size() >= 2) {
        s.interval_ = word(seg, 0);
      } else if (mark == 0xC0) {
        frame = seg;
      } else if (mark == 0xC4) {
        while (seg.size() >= 17) {
          size_t size = 17;
          for (size_t k = 1; k < 17; k++) size += byte(seg, k);
          s.tables_[byte(seg, 0)] = seg.substr(1, size - 1);
          seg = size < seg.size() ? seg.substr(size) : std::string_view();
        }
      } else if (mark == 0xDA) {
        if (s.interval_ == 0 || frame.size() != 15 || byte(frame, 5) != 3 || seg.size() != 10 || byte(seg, 0) != 3)
          return std::nullopt;
        s.height_ = static_cast<int>(word(frame, 1));
        s.width_ = static_cast<int>(word(frame, 3));
        int across = 0, down = 0;
        for (const size_t k : {6, 9, 12}) {
          across = std::max(across, byte(frame, k + 1) >> 4);
          down = std::max(down, byte(frame, k + 1) & 15);
        }
        for (size_t c = 0; c < 3; c++) {
          int blocks = 0;
          for (const size_t k : {6, 9, 12})
            if (byte(frame, k) == byte(seg, 1 + 2 * c)) blocks = (byte(frame, k + 1) >> 4) * (byte(frame, k + 1) & 15);
          const int tables = byte(seg, 2 + 2 * c);
          s.parts_[c] = {blocks, tables >> 4, 0x10 | (tables & 15)};
          if (blocks == 0) return std::nullopt;
        }
        if (s.width_ == 0 || s.height_ == 0) return std::nullopt;
        s.mcu_w_ = 8 * across;
        s.mcu_h_ = 8 * down;
        s.across_ = static_cast<size_t>((s.width_ + s.mcu_w_ - 1) / s.mcu_w_);
        s.mcus_ = s.across_ * static_cast<size_t>((s.height_ + s.mcu_h_ - 1) / s.mcu_h_);
        s.start_ = i;
        s.read_marks(p);
        return s;
      }
    }
    return std::nullopt;
  }

  // every restart mark there, in order, and the end mark
  bool is_whole() const { return whole_; }

  int width() const { return width_; }
  int height() const { return height_; }

  // Picture rows [y, y + rows) and their coded bytes [begin, end): a JPEG of its own behind the same header.
  struct Strip {
    int y = 0, rows = 0;
    size_t begin = 0, end = 0;
  };

  // The whole picture in up to `most` strips that decode to its very rows, each on its own: no block
  // of colour reaches into the next block row (4:2:2, 4:4:4), a strip begins with a block row and an interval,
  // and its restart marks count from 0. Fewer than two: the picture is decoded in one piece.
  std::vector<Strip> strips(int most) const {
    std::vector<Strip> out;
    if (!whole_ || mcu_h_ != 8 || exif_) return out;
    const size_t rows = mcus_ / across_;
    size_t unit = 1;  // block rows between two places a strip can begin at
    while (unit <= rows && unit * across_ % (8 * interval_) != 0) unit++;
    const size_t n = std::min(static_cast<size_t>(std::max(most, 0)), rows / unit);
    if (n < 2) return out;
    for (size_t k = 0; k < n; k++) {
      const size_t from = k * (rows / unit) / n * unit, to = k + 1 == n ? rows : (k + 1) * (rows / unit) / n * unit;
      const size_t first = from * across_ / interval_, last = k + 1 == n ? ends_.size() - 1 : to * across_ / interval_ - 1;
      out.push_back({static_cast<int>(8 * from), std::min(static_cast<int>(8 * to), height_) - static_cast<int>(8 * from),
                     first == 0 ? start_ : ends_[first - 1] + 2, ends_[last]});
    }
    return out;
  }

  // The JPEG of one strip.
  void write_strip(std::string_view p, const Strip &s, std::vector<unsigned char> &jpeg) const {
    jpeg.assign(p.begin(), p.begin() + static_cast<std::ptrdiff_t>(start_));
    jpeg[height_at_] = static_cast<unsigned char>(s.rows >> 8);
    jpeg[height_at_ + 1] = static_cast<unsigned char>(s.rows & 0xFF);
    jpeg.insert(jpeg.end(), p.begin() + static_cast<std::ptrdiff_t>(s.begin), p.begin() + static_cast<std::ptrdiff_t>(s.end));
    jpeg.push_back(0xFF);
    jpeg.push_back(0xD9);
  }

  // Data gone inside an interval. One whose last block is that gray is read once more, by its codes
  // only (up to kSuspects of them: a gray wall can look so).
  bool has_gap(std::string_view p, const cv::Mat &bgr) const {
    if (bgr.cols != width_ || bgr.rows != height_ || bgr.type() != CV_8UC3) return false;
    int suspects = 0;
    std::map<int, std::vector<uint16_t>> codes;
    for (size_t k = 0; k < ends_.size() && suspects < kSuspects; k++) {
      const size_t last = std::min((k + 1) * interval_, mcus_) - 1;
      if (!gray(bgr, last)) continue;
      suspects++;
      if (codes.empty()) {
        for (const auto &[id, t] : tables_) codes[id] = lookup(t);
        for (const Part &c : parts_)
          if (!codes.count(c.dc) || !codes.count(c.ac)) return false;
      }
      const size_t start = k == 0 ? start_ : ends_[k - 1] + 2;
      if (!holds(p.substr(start, ends_[k] - start), codes, std::min(interval_, mcus_ - k * interval_))) return true;
    }
    return false;
  }

 private:
  struct Part {
    int blocks, dc, ac;
  };
  static constexpr int kSuspects = 8;
  static int byte(std::string_view p, size_t i) { return static_cast<unsigned char>(p[i]); }
  static size_t word(std::string_view p, size_t i) { return static_cast<size_t>(byte(p, i) << 8 | byte(p, i + 1)); }

  void read_marks(std::string_view p) {
    const size_t want = (mcus_ + interval_ - 1) / interval_ - 1;
    for (size_t i = start_; i + 1 < p.size(); i++) {
      const void *at = std::memchr(p.data() + i, 0xFF, p.size() - 1 - i);
      if (at == nullptr) return;
      i = static_cast<size_t>(static_cast<const char *>(at) - p.data());
      const int mark = byte(p, i + 1);
      if (mark == 0xD9) {
        whole_ = ends_.size() == want;
        ends_.push_back(i);
        return;
      }
      if ((mark & 0xF8) != 0xD0) continue;
      if (ends_.size() >= want || static_cast<size_t>(mark - 0xD0) != ends_.size() % 8) return;
      ends_.push_back(i);
    }
  }

  bool gray(const cv::Mat &bgr, size_t mcu) const {
    const int x = std::min(static_cast<int>(mcu % across_) * mcu_w_ + mcu_w_ / 2, width_ - 1);
    const int y0 = static_cast<int>(mcu / across_) * mcu_h_;
    for (int k = 2; k < mcu_h_ - 2; k++) {
      const cv::Vec3b &v = bgr.at<cv::Vec3b>(std::min(y0 + k, height_ - 1), x);
      if (v[0] != 128 || v[1] != 128 || v[2] != 128) return false;
    }
    return true;
  }

  // length << 8 | symbol by the next 16 bits; 0: no code
  static std::vector<uint16_t> lookup(std::string_view table) {
    std::vector<uint16_t> out(0x10000, 0);
    size_t at = 0, k = 16;
    for (int length = 1; length <= 16; length++)
      for (int n = byte(table, static_cast<size_t>(length - 1)); n > 0 && k < table.size(); n--, k++)
        for (size_t left = size_t{1} << (16 - length); left > 0 && at < out.size(); left--)
          out[at++] = static_cast<uint16_t>(length << 8 | byte(table, k));
    return out;
  }

  // Whether the coded bytes of one interval hold `mcus` blocks.
  bool holds(std::string_view coded, const std::map<int, std::vector<uint16_t>> &codes, size_t mcus) const {
    std::vector<unsigned char> data;
    data.reserve(coded.size() + 4);
    for (size_t i = 0; i < coded.size(); i++) {
      data.push_back(static_cast<unsigned char>(coded[i]));
      if (byte(coded, i) == 0xFF && i + 1 < coded.size() && coded[i + 1] == 0) i++;  // stuffing
    }
    const size_t bits = 8 * data.size();
    data.resize(data.size() + 4, 0);
    size_t at = 0;
    const auto code = [&](const std::vector<uint16_t> &t) {
      const size_t i = at >> 3;
      return t[((static_cast<uint32_t>(data[i]) << 16 | static_cast<uint32_t>(data[i + 1]) << 8 | data[i + 2]) >>
                (8 - (at & 7))) & 0xFFFF];
    };
    for (size_t m = 0; m < mcus; m++)
      for (const Part &c : parts_) {
        const std::vector<uint16_t> &dc = codes.at(c.dc), &ac = codes.at(c.ac);
        for (int b = 0; b < c.blocks; b++) {
          uint16_t v = code(dc);
          at += static_cast<size_t>(v >> 8) + (v & 0xFF);
          for (int k = 1; v != 0 && k < 64 && at <= bits;) {
            v = code(ac);
            at += static_cast<size_t>(v >> 8) + (v & 15);
            if ((v & 15) == 0 && (v & 0xFF) != 0xF0) break;
            k += ((v >> 4) & 15) + 1;
          }
          if (v == 0 || at > bits) return false;
        }
      }
    return true;
  }

  int width_ = 0, height_ = 0, mcu_w_ = 0, mcu_h_ = 0;
  size_t interval_ = 0, start_ = 0, across_ = 0, mcus_ = 0, height_at_ = 0;
  bool exif_ = false;  // (an orientation would turn each strip on its own)
  std::array<Part, 3> parts_{};
  std::map<int, std::string_view> tables_;  // DHT's class and number -> its 16 counts and symbols
  std::vector<size_t> ends_;                // where the restart marks and the end mark stand
  bool whole_ = false;
};

bool is_whole(std::string_view payload, const std::optional<JpegScan> &scan) {
  using namespace std::string_view_literals;
  constexpr std::string_view kStart = "\xff\xd8"sv, kEnd = "\xff\xd9"sv;
  if (payload.substr(0, 2) != kStart) return false;
  if (scan) return scan->is_whole();
  return payload.substr(payload.size() - 2) == kEnd || payload.rfind(kEnd) != std::string_view::npos;
}

// cv::imdecode of `jpeg` into `place` (its size and type already); a picture of another shape (turned by
// its orientation) comes in memory of its own; empty: none.
cv::Mat imdecode_into(const void *jpeg, size_t size, cv::Mat place) {
  const cv::Mat buf(1, static_cast<int>(size), CV_8UC1, const_cast<void *>(jpeg));
  try {
    return cv::imdecode(buf, cv::IMREAD_COLOR, &place);
  } catch (const cv::Exception &) {
    return {};
  }
}

constexpr int64_t kMostPixels = int64_t{1} << 30;  // cv::imdecode's own limit

// Fewer coded bytes are decoded before other threads have woken up for them.
constexpr size_t kStripsFromBytes = 64 * 1024;
constexpr int kMostStrips = 4;

// The strips it is decoded in now; none: in one piece.
std::vector<JpegScan::Strip> strips_of(std::string_view payload, const JpegScan &scan) {
  const int threads = std::min(cv::getNumThreads(), kMostStrips);
  if (threads < 2 || payload.size() < kStripsFromBytes) return {};
  return scan.strips(threads);
}

// A camera's whole JPEG into `place`, its strips side by side on OpenCV's threads: the same bytes as in
// one piece (the entropy coder starts anew at each restart mark). False: not decoded so.
bool decode_strips(std::string_view payload, const JpegScan &scan, const cv::Mat &place) {
  const std::vector<JpegScan::Strip> strips = strips_of(payload, scan);
  if (strips.empty()) return false;
  std::atomic<bool> good{true};
  const int n = static_cast<int>(strips.size());
  cv::parallel_for_(
      cv::Range(0, n),
      [&](const cv::Range &r) {
        thread_local std::vector<unsigned char> jpeg;  // kept: no allocation per picture
        for (int k = r.start; k < r.end; k++) {
          const JpegScan::Strip &s = strips[static_cast<size_t>(k)];
          scan.write_strip(payload, s, jpeg);
          const cv::Mat rows = place.rowRange(s.y, s.y + s.rows);
          if (imdecode_into(jpeg.data(), jpeg.size(), rows).data != rows.data) good.store(false);
        }
      },
      n);
  return good.load();
}

}  // namespace

bool jpeg_is_whole(std::string_view payload) { return is_whole(payload, JpegScan::of(payload)); }

int jpeg_strips(std::string_view payload) {
  const std::optional<JpegScan> scan = JpegScan::of(payload);
  return scan ? static_cast<int>(strips_of(payload, *scan).size()) : 0;
}

bool nv12_fits(std::string_view payload, int32_t width, int32_t height) {
  if (width <= 0 || height <= 0 || width % 2 != 0 || height % 2 != 0) return false;
  return static_cast<int64_t>(payload.size()) >= static_cast<int64_t>(width) * height * 3 / 2;
}

std::string nv12_to_jpeg(std::string_view payload, int32_t width, int32_t height, int quality) {
  if (!nv12_fits(payload, width, height)) return std::string();
  cv::Mat bgr;
  cv::Mat yuv(height * 3 / 2, width, CV_8UC1, const_cast<char *>(payload.data()));
  cv::cvtColor(yuv, bgr, cv::COLOR_YUV2BGR_NV12);
  std::vector<unsigned char> buf;
  if (!cv::imencode(".jpg", bgr, buf, {cv::IMWRITE_JPEG_QUALITY, quality})) return std::string();
  return std::string(buf.begin(), buf.end());
}

void check_eye_layout(const EyeLayout &eyes) {
  const int32_t l = eyes.rotations[0], r = eyes.rotations[1];
  if (sensor_rotation(l) && sensor_rotation(r) && (l != 0) == (r != 0)) return;
  const std::string got = "(" + std::to_string(l) + ", " + std::to_string(r) + ")";
  throw detail::DepzError(DEPZ_E_INVALID_ARGUMENT,
                          "eye rotations must be two of (0, 90, -90), both 0 or both turned, got " + got);
}

std::pair<int32_t, int32_t> rotated_size(int32_t width, int32_t height, const EyeLayout &eyes, bool stereo) {
  if (!eyes.turned()) return {width, height};
  return stereo ? std::make_pair(2 * height, width / 2) : std::make_pair(height, width);
}

Bgr decode_to_bgr(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height,
                  const EyeLayout &eyes, bool stereo, int32_t out_width, int32_t out_height) {
  Bgr out;
  cv::Mat bgr;
  if (fourcc == "YUYV") {
    const int64_t expected = static_cast<int64_t>(width) * height * 2;
    if (expected <= 0 || static_cast<int64_t>(payload.size()) < expected) return {};
    cv::Mat yuyv(height, width, CV_8UC2, const_cast<char *>(payload.data()));
    cv::cvtColor(yuyv, bgr, cv::COLOR_YUV2BGR_YUYV);
  } else if (fourcc == "NV12") {  // macOS: the MJPEG the system decoded (Y plane, then CbCr)
    if (!nv12_fits(payload, width, height)) return {};
    cv::Mat nv12(height * 3 / 2, width, CV_8UC1, const_cast<char *>(payload.data()));
    cv::cvtColor(nv12, bgr, cv::COLOR_YUV2BGR_NV12);
  } else if (fourcc == "RGBA") {  // a browser: the picture it decoded (depz-camera-sdk-web)
    const int64_t expected = static_cast<int64_t>(width) * height * 4;
    if (expected <= 0 || static_cast<int64_t>(payload.size()) < expected) return {};
    cv::cvtColor(cv::Mat(height, width, CV_8UC4, const_cast<char *>(payload.data())), bgr, cv::COLOR_RGBA2BGR);
  } else {
    const std::optional<JpegScan> scan = JpegScan::of(payload);
    if (!is_whole(payload, scan)) return {};
    if (scan && static_cast<int64_t>(scan->width()) * scan->height() > kMostPixels) return {};
    if (scan) {  // its size is known: decoded into the picture handed over, no copy
      out.width = scan->width();
      out.height = scan->height();
      out.data.resize(static_cast<size_t>(out.width) * static_cast<size_t>(out.height) * 3);
      const cv::Mat place(out.height, out.width, CV_8UC3, out.data.data());
      bgr = decode_strips(payload, *scan, place) ? place : imdecode_into(payload.data(), payload.size(), place);
      if (scan->has_gap(payload, bgr)) return {};
    } else {
      cv::Mat buf(1, static_cast<int>(payload.size()), CV_8UC1, const_cast<char *>(payload.data()));
      try {
        bgr = cv::imdecode(buf, cv::IMREAD_COLOR);
      } catch (const cv::Exception &) {
        return {};
      }
    }
  }
  if (bgr.empty()) return {};
  // rows the camera only fills up (picture_mark.hpp) are no picture: black, as what no lens sees
  if (const int32_t rows = fourcc == "MJPG" ? marked_rows(payload) : 0; rows > 0 && rows < bgr.rows)
    bgr.rowRange(rows, bgr.rows).setTo(cv::Scalar::all(0));
  if (out_width > 0 && out_height > 0 && (out_width != bgr.cols || out_height != bgr.rows)) {
    cv::Mat scaled;  // INTER_AREA: the kernel for a downscale (no aliasing)
    cv::resize(bgr, scaled, cv::Size(out_width, out_height), 0, 0, cv::INTER_AREA);
    bgr = scaled;
  }
  bgr = upright(bgr, eyes, stereo);
  if (bgr.data == out.data.data()) return out;
  return from_mat(bgr);
}

Gray decode_to_gray(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height,
                    const EyeLayout &eyes, bool stereo, int reduce) {
  if (reduce != 1 && reduce != 2 && reduce != 4 && reduce != 8)
    throw detail::DepzError(DEPZ_E_INVALID_ARGUMENT, "reduce must be 1, 2, 4 or 8, got " + std::to_string(reduce),
                            "{\"reduce\": " + std::to_string(reduce) + "}");
  cv::Mat gray;
  if (fourcc == "YUYV") {
    const int64_t expected = static_cast<int64_t>(width) * height * 2;
    if (expected <= 0 || static_cast<int64_t>(payload.size()) < expected) return {};
    cv::Mat yuyv(height, width, CV_8UC2, const_cast<char *>(payload.data()));
    cv::extractChannel(yuyv, gray, 0);
    if (reduce > 1) {
      cv::Mat small;
      cv::resize(gray, small, cv::Size(width / reduce, height / reduce), 0, 0, cv::INTER_AREA);
      gray = small;
    }
  } else if (fourcc == "NV12") {  // the Y plane is the gray picture
    if (!nv12_fits(payload, width, height)) return {};
    cv::Mat y(height, width, CV_8UC1, const_cast<char *>(payload.data()));
    if (reduce > 1)
      cv::resize(y, gray, cv::Size(width / reduce, height / reduce), 0, 0, cv::INTER_AREA);
    else
      gray = y.clone();
  } else {
    if (!jpeg_is_whole(payload)) return {};
    const int flag = reduce == 2   ? cv::IMREAD_REDUCED_GRAYSCALE_2
                     : reduce == 4 ? cv::IMREAD_REDUCED_GRAYSCALE_4
                     : reduce == 8 ? cv::IMREAD_REDUCED_GRAYSCALE_8
                                   : cv::IMREAD_GRAYSCALE;
    cv::Mat buf(1, static_cast<int>(payload.size()), CV_8UC1, const_cast<char *>(payload.data()));
    try {
      gray = cv::imdecode(buf, flag);
    } catch (const cv::Exception &) {
      return {};
    }
  }
  if (gray.empty() || gray.type() != CV_8UC1) return {};
  gray = upright(gray, eyes, stereo);
  Gray out;
  out.width = gray.cols;
  out.height = gray.rows;
  out.data.resize(static_cast<size_t>(gray.cols) * static_cast<size_t>(gray.rows));
  for (int y = 0; y < gray.rows; y++)
    std::memcpy(out.data.data() + static_cast<size_t>(gray.cols) * static_cast<size_t>(y), gray.ptr(y),
                static_cast<size_t>(gray.cols));
  return out;
}

}  // namespace depz::sources
