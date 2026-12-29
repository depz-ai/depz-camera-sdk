// SPDX-License-Identifier: Apache-2.0
#include "sources/start_pictures.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <opencv2/imgcodecs.hpp>
#include <string>
#include <utility>

namespace depz::sources {

namespace {

// Width and height of a cell. The first kind of a width is what a camera draws there (3840: also the second, for a
// long record); every kind is looked for at every width, and the marker says which one a strip has.
struct Cell {
  int32_t width, height;
};
std::array<Cell, 3> cells(int32_t width) {
  if (width >= 3840) return {{{8, 4}, {8, 2}, {4, 4}}};
  return {{{4, 4}, {8, 4}, {8, 2}}};
}

// Width and height of the strip in pixels.
std::pair<int32_t, int32_t> strip_size(int32_t width, int32_t height) {
  const int32_t w = std::min(width, 1280);
  return {w, std::min(38400 / std::max(w, 1), height) / 8 * 8};
}

// At least the `wanted` first lines of a JPEG in grayscale: its height made small and its data cut at a restart
// mark (every DEPZ camera sends them); without restart marks the whole picture. Empty: not readable.
cv::Mat first_lines(std::string_view jpeg, int32_t wanted, bool broken) {
  auto byte = [&](size_t i) { return static_cast<int32_t>(static_cast<unsigned char>(jpeg[i])); };
  auto word = [&](size_t i) { return byte(i) << 8 | byte(i + 1); };
  size_t at = 2, place = 0;
  int32_t interval = 0, height = 0, width = 0, sampling = 0;
  while (at + 12 <= jpeg.size() && byte(at) == 0xFF) {
    const int32_t kind = byte(at + 1);
    if (kind == 0xDD) {
      interval = word(at + 4);
    } else if (kind == 0xC0) {
      place = at + 5;
      height = word(at + 5);
      width = word(at + 7);
      sampling = byte(at + 11);
    }
    at += 2 + static_cast<size_t>(word(at + 2));
    if (kind == 0xDA) break;
  }
  if (place == 0) return {};
  std::string small;
  const int32_t block_w = 8 * (sampling >> 4), block_h = 8 * (sampling & 15);
  if (interval > 0 && block_w > 0 && block_h > 0 && width > 0) {
    const int32_t row = (width + block_w - 1) / block_w;
    int32_t blocks = (wanted + block_h - 1) / block_h * row;
    while (blocks % interval != 0) blocks += row;
    const int32_t lines = blocks / row * block_h;
    if (lines < height) {
      size_t there = 0;  // behind the last mark that ends a row of blocks
      int32_t found = 0;
      for (int32_t k = interval; k <= blocks; k += interval) {
        while (at + 1 < jpeg.size() && !(byte(at) == 0xFF && byte(at + 1) >= 0xD0 && byte(at + 1) <= 0xD7)) at++;
        if (at + 1 >= jpeg.size()) {  // a part is missing
          if (!broken) return {};
          break;
        }
        at += 2;
        if (k % row == 0) {
          there = at;
          found = k / row * block_h;
        }
      }
      if (found == 0) return {};
      small.assign(jpeg.substr(0, there - 2));
      small[place] = static_cast<char>(found >> 8);
      small[place + 1] = static_cast<char>(found & 0xFF);
      small += "\xff\xd9";
      jpeg = small;
    }
  }
  try {
    return cv::imdecode(cv::Mat(1, static_cast<int>(jpeg.size()), CV_8UC1, const_cast<char *>(jpeg.data())),
                        cv::IMREAD_GRAYSCALE);
  } catch (const cv::Exception &) {
    return {};
  }
}

}  // namespace

namespace {

// The strips of two rounds of the longest message and two more; 0: no room for a strip.
int32_t strips_of_longest(int32_t width, int32_t height, Cell cell) {
  const auto [w, lines] = strip_size(width, height);
  const int32_t data = (w / cell.width) * (lines / cell.height) / 8 - 10;
  return data > 0 ? 2 * ((kLongestMessage + data - 1) / data) + 2 : 0;
}

}  // namespace

int32_t longest_look(int32_t width, int32_t height) {
  const int32_t strips = strips_of_longest(width, height, cells(width)[0]);
  return strips > 0 ? 3 * strips : kCleanToEnd;
}

int32_t most_left_out(int32_t width, int32_t height) {
  return strips_of_longest(width, height, cells(width)[width >= 3840 ? 1 : 0]);  // (a long record's cells)
}

namespace {

// The first `lines` lines of a picture's brightness (broken: fewer, in whole blocks of 8, when a part is missing).
struct Luma {
  cv::Mat decoded;  // holds a JPEG's
  const unsigned char *data = nullptr;
  size_t stride = 0, step = 1;
  int32_t lines = 0;
  int32_t at(int32_t x, int32_t y) const {
    return data[static_cast<size_t>(y) * stride + static_cast<size_t>(x) * step];
  }
};

std::optional<Luma> luma_of(std::string_view payload, std::string_view fourcc, int32_t width, int32_t lines,
                            bool broken = false) {
  Luma l;
  if (fourcc == "YUYV" || fourcc == "NV12") {
    l.step = fourcc == "YUYV" ? 2 : 1;
    l.stride = static_cast<size_t>(width) * l.step;
    if (broken)
      lines = static_cast<int32_t>(std::min(static_cast<size_t>(lines), payload.size() / l.stride / 8 * 8));
    if (lines == 0 || payload.size() < l.stride * static_cast<size_t>(lines)) return std::nullopt;
    l.lines = lines;
    l.data = reinterpret_cast<const unsigned char *>(payload.data());
    return l;
  }
  l.decoded = first_lines(payload, lines, broken);
  if (broken) lines = std::min(lines, l.decoded.rows / 8 * 8);
  l.lines = lines;
  if (l.decoded.empty() || lines == 0 || l.decoded.type() != CV_8UC1 || l.decoded.rows < lines || l.decoded.cols < width)
    return std::nullopt;
  l.data = l.decoded.data;
  l.stride = l.decoded.step[0];
  return l;
}

// A strip that came out empty: one flat level, which no sensor gives, over another picture.
bool is_empty_strip(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height) {
  const auto [w, lines] = strip_size(width, height);
  if (lines == 0 || height < lines + 8) return false;
  const std::optional<Luma> l = luma_of(payload, fourcc, width, lines + 8);
  if (!l) return false;
  int32_t darkest = 255, lightest = 0;
  for (int32_t y = 0; y < lines; y++)
    for (int32_t x = 0; x < w; x++) {
      darkest = std::min(darkest, l->at(x, y));
      lightest = std::max(lightest, l->at(x, y));
    }
  if (lightest - darkest > kStripFlat) return false;
  int32_t differ = 0;
  for (int32_t x = 0; x < w; x++) {
    int32_t d = 0;
    for (int32_t y = 0; y < 8; y++) d += l->at(x, lines + y) - l->at(x, lines - 8 + y);
    if (std::abs(d) >= 8 * kStripUnder) differ++;
  }
  return 2 * differ >= w;
}

// The sum of four points around the middle of a cell.
int32_t cell_sum(const Luma &l, Cell cell, int32_t column, int32_t row) {
  int32_t sum = 0;
  for (const int32_t y : {cell.height * 3 / 8, cell.height * 5 / 8})
    for (const int32_t x : {cell.width * 3 / 8, cell.width * 5 / 8})
      sum += l.at(column * cell.width + x, row * cell.height + y);
  return sum;
}

// The first 16 cells: their lowest and highest sum, and when they are the marker 16 times the level between
// black and white (it has 8 of each).
struct Marker {
  std::optional<int32_t> level;
  int32_t lowest = 4 * 255, highest = 0;
};
Marker marker_of(const Luma &l, Cell cell) {
  Marker m;
  int32_t darkest_white = 4 * 255, brightest_black = 0, all = 0;
  for (int32_t k = 0; k < 16; k++) {
    const int32_t sum = cell_sum(l, cell, k, 0);
    if (kStripMarker >> (15 - k) & 1) darkest_white = std::min(darkest_white, sum);
    else brightest_black = std::max(brightest_black, sum);
    m.lowest = std::min(m.lowest, sum);
    m.highest = std::max(m.highest, sum);
    all += sum;
  }
  if (darkest_white - brightest_black >= 4 * kStripMinContrast) m.level = all;
  return m;
}

}  // namespace

std::optional<bool> has_strip(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height,
                              bool empty) {
  const auto kinds = cells(width);
  if (width < 16 * kinds[0].width || height < kinds[0].height) return false;
  const std::optional<Luma> l = luma_of(payload, fourcc, width, kinds[0].height);
  if (!l) return std::nullopt;
  bool flat = false;
  for (size_t i = 0; i < kinds.size(); i++) {
    const Cell cell = kinds[i];
    if (width < 16 * cell.width) continue;
    const Marker m = marker_of(*l, cell);
    if (m.level) return true;
    if (i == 0) flat = m.highest - m.lowest <= 4 * kStripFlat;
  }
  return empty && flat && is_empty_strip(payload, fourcc, width, height);
}

std::vector<std::string> strip_bytes(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height) {
  std::vector<std::string> out;
  const auto [w, lines] = strip_size(width, height);
  if (lines == 0) return out;
  const std::optional<Luma> l = luma_of(payload, fourcc, width, lines);
  if (!l) return out;
  for (const Cell cell : cells(width)) {
    if (w < 16 * cell.width) continue;
    const std::optional<int32_t> level = marker_of(*l, cell).level;
    if (!level) continue;
    const int32_t columns = w / cell.width, n = columns * (lines / cell.height) / 8;
    std::string bytes(static_cast<size_t>(n), '\0');
    for (int32_t k = 0; k < 8 * n; k++)
      if (16 * cell_sum(*l, cell, k % columns, k / columns) > *level)
        bytes[static_cast<size_t>(k / 8)] = static_cast<char>(bytes[static_cast<size_t>(k / 8)] | 0x80 >> k % 8);
    out.push_back(std::move(bytes));
  }
  return out;
}

bool may_be_strip(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height) {
  const int32_t cell = cells(width)[0].width;
  auto [w, lines] = strip_size(width, height);
  if (w < 64 || lines == 0) return false;
  const std::optional<Luma> l = luma_of(payload, fourcc, width, height >= lines + 8 ? lines + 8 : lines, true);
  if (!l) return false;
  if (l->lines > lines) {
    // (against a step inside the picture: a picture of noise has them everywhere)
    int32_t edge = 0, inside = 0;
    for (int32_t x = 0; x < w; x++) {
      if (std::abs(l->at(x, lines) - l->at(x, lines - 1)) >= kStripUnder) edge++;
      if (std::abs(l->at(x, lines + 4) - l->at(x, lines + 3)) >= kStripUnder) inside++;
    }
    if (kStripEdge * edge >= w && edge >= 2 * inside) return true;
  }
  lines = std::min(lines, l->lines);
  int32_t tiles = 0, found = 0;
  for (int32_t top = 0; top < lines; top += 8)
    for (int32_t left = 0; left + 64 <= w; left += 64) {
      int32_t at_borders = 0, inside_cells = 0;
      for (int32_t y = top; y < top + 8; y++)
        for (int32_t x = std::max(left, 1); x < left + 64; x++) {
          const int32_t step = std::abs(l->at(x, y) - l->at(x - 1, y));
          // cells of 4: only the borders that are not a JPEG block's
          if (x % 8 == (cell == 4 ? 4 : 0)) at_borders += step;
          else if (x % cell != 0) inside_cells += step;
        }
      tiles++;
      if (at_borders >= 64 * kStripTileStep &&
          at_borders * 8 * (64 - 64 / cell) >= kStripTileRatio * 64 * inside_cells)
        found++;
    }
  return kStripTiles * found >= tiles;
}

bool StartPictures::note(std::optional<bool> strip, bool doubtful) {
  if (!looking_) return false;
  bool marked = strip.value_or(false);
  seen_++;
  if (marked) {
    if (sends_) doubts_++;
    pattern_ = true;
  } else if (doubtful && doubts_ > 0 && !clean_to_end()) {
    doubts_--;
    marked = true;
  }
  if (marked && skipped_ >= most_) {
    looking_ = false;
    gave_up_ = true;
    return false;
  }
  if (marked) {
    clean_ = 0;
    skipped_++;
  } else if (strip) {
    clean_++;
  }
  if (clean_to_end() && !pattern_) {
    looking_ = false;
  } else if (seen_ >= longest_) {
    looking_ = false;
    gave_up_ = marked;
  }
  return marked;
}

}  // namespace depz::sources
