// SPDX-License-Identifier: Apache-2.0
//
// The self-check behind depz_check (`depz-camera check`): its parts, each adding its lines and its facts.
// Internal C++ (not the C ABI).
#pragma once

#include <depz/inference.h>

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace depz::setup {

struct Item {
  depz_check_status status;
  std::string id, code, message, fix;  // code, fix "": none
};

// text with the user's home folder as ~: a report is sent to others, and that folder has the user's name.
std::string home_as_tilde(std::string text, const std::string &home);
// path as one word of a POSIX shell's command; a leading ~/ stays the home folder's.
std::string shell_word(const std::string &path);

struct Report {
  std::vector<Item> items;
  nlohmann::json facts = nlohmann::json::object();  // "versions", "host", "device", "engines", "cameras", "model_cache"

  void add(depz_check_status status, std::string id, std::string code, std::string message, std::string fix = "") {
    items.push_back({status, std::move(id), std::move(code), std::move(message), std::move(fix)});
  }
  bool ok() const;
  void hide_home();  // in every text of it
  nlohmann::json json() const;  // depz.check/1
};

// A board as contracts/models/devices.json has it (board_checks.inc): the engine it is supported with.
struct BoardCheck {
  std::string id, name, status, engine;
  std::string check;  // the engine word an installation there must have ("mnn", "rknn", "tensorrt")
};
const std::vector<BoardCheck> &board_checks();

// "x is available" of an engine word ("cuda", "openvino", ...) for an engine's slug; a word that is a slug
// is that engine.
bool serves(const std::string &word, const std::string &slug);
bool is_engine_word(const std::string &word);

// check.cpp: the engines of ctx's process (expect "": the board's own word), the model cache.
void check_engines(depz_context *ctx, const std::string &expect, const BoardCheck *board, Report &report);
void check_cache(depz_context *ctx, Report &report);

// check_cameras.cpp: the attached cameras, whether this user may open them, and (scan) what each is.
// Reads the identity a camera shows and its calibration record; opens no stream, writes nothing into it.
void check_cameras(depz_context *ctx, bool scan, Report &report);

}  // namespace depz::setup
