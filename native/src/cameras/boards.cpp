// SPDX-License-Identifier: Apache-2.0
//
// The single-board computers and the board rule: see boards.hpp.
#include "cameras/boards.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iterator>

#include "cameras/test_machine.hpp"
#include "common/u8path.hpp"

namespace depz::cameras {

namespace {

// ASCII lower case: the device tree's texts are ASCII (Python's lower() folds any letter).
std::string lower(std::string s) {
  for (char &c : s)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return s;
}

bool contains_any(const std::string &text, const std::vector<std::string> &needles) {
  return std::any_of(needles.begin(), needles.end(),
                     [&](const std::string &n) { return text.find(n) != std::string::npos; });
}

// Whether this computer has the files that name a board: Linux, or a test's folder.
bool names_boards() {
#ifdef __linux__
  return true;
#else
  return test_machine_root().has_value();
#endif
}

// A device-tree text; "" off Linux or when it cannot be read (system.read_device_tree).
std::string read_device_tree(const char *path) {
  if (!names_boards()) return {};
  std::ifstream in(u8::path(machine_path(path)), std::ios::binary);
  std::ostringstream text;
  if (in) text << in.rdbuf();  // a folder in its place reads as "" (an istreambuf_iterator throws)
  return text.str();
}

}  // namespace

const std::vector<BoardData> &boards() {
  static const std::vector<BoardData> all = {
#include "cameras/boards.inc"
  };
  return all;
}

const BoardData *board_entry(const std::string &model, const std::string &compatible,
                             const std::function<bool(const std::string &)> &exists) {
  std::string model_text = model;
  std::replace(model_text.begin(), model_text.end(), '\0', ' ');
  model_text = lower(model_text);
  const std::string compat_text = lower(compatible);
  for (const BoardData &b : boards()) {
    const bool file_hit = exists && std::any_of(b.files.begin(), b.files.end(), exists);
    if (file_hit || contains_any(model_text, b.model) || contains_any(compat_text, b.compatible)) return &b;
  }
  return nullptr;
}

const BoardData *board_by_texts(const std::string &model, const std::string &compatible) {
  return board_entry(model, compatible, nullptr);
}

std::string board_recalibration_profile(const BoardData *board) {
  if (board == nullptr || board->recalibration_profile.empty()) return "normal";
  return board->recalibration_profile;
}

const BoardData *this_board() {
  const std::function<bool(const std::string &)> exists = [](const std::string &path) {
    std::error_code ec;
    return names_boards() && std::filesystem::exists(u8::path(machine_path(path)), ec);
  };
  return board_entry(read_device_tree("/proc/device-tree/model"),
                     read_device_tree("/proc/device-tree/compatible"), exists);
}

}  // namespace depz::cameras
