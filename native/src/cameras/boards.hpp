// SPDX-License-Identifier: Apache-2.0
//
// The single-board computers of contracts/boards.json (generated into boards.inc by
// scripts/export_contracts.py) and the rule that tells which one a host is: the
// first entry whose match hits - one of its files exists (Linux only), one of its
// model texts is in /proc/device-tree/model (NULs read as spaces), one of its
// compatible texts is in /proc/device-tree/compatible; both texts in lower case.
// Python: depz_camera_sdk.system.board_entry, board_recalibration_profile.
//
// Internal C++ (not the C ABI; depz_board_info is its C form).
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace depz::cameras {

struct BoardData {
  std::string id;
  std::vector<std::string> files, model, compatible;
  std::string recalibration_profile;  // "" when the entry names none (normal)
  int opencv_threads = 0;             // the threads of the SDK's OpenCV; 0: OpenCV's own, one a core
};

// Every entry, in the contract's order.
const std::vector<BoardData> &boards();

// The entry the device-tree texts and the files that exist name, or nullptr.
// exists: whether a path exists (the caller's Linux check: always false elsewhere); empty: no
// file is looked at. The files are this computer's: only this_board passes a real check, texts
// that describe another board go through board_by_texts (the reference's board_entry with texts given).
const BoardData *board_entry(const std::string &model, const std::string &compatible,
                             const std::function<bool(const std::string &)> &exists);

// The board the device-tree texts describe, by the texts alone (no file of this computer looked
// at: on a Jetson the texts of a Raspberry Pi 4 are a Pi 4). system.board_entry(model, compatible).
const BoardData *board_by_texts(const std::string &model, const std::string &compatible);

// The board's profile, "normal" without a board or without a profile.
std::string board_recalibration_profile(const BoardData *board);

// This host's entry (the device tree read now), or nullptr.
const BoardData *this_board();

}  // namespace depz::cameras
