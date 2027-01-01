// SPDX-License-Identifier: Apache-2.0
//
// The settings from the environment: the reference's Settings.from_env
// (depz_camera_sdk/_settings.py; contracts/settings.json "settings", its from_env
// vectors) on depz_config_t, and InferenceSettings.from_env
// (depz_camera_sdk_inference/_settings.py; "inference_settings", the
// inference_from_env vectors) on depz_inference_config_t. Internal:
// depz_config_from_env (libdepz) and depz_inference_config_from_env
// (libdepz_inference) are their C forms.
#pragma once

#include <depz/depz.h>
#include <depz/inference.h>

#include <cmath>
#include <cstdint>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

#include "common/abi.hpp"

namespace depz::settings {

// Python's str.strip() for the ASCII range: space, \t \n \v \f \r and \x1c-\x1f.
inline bool py_space(char c) noexcept {
  return c == ' ' || (c >= '\t' && c <= '\r') || (c >= '\x1c' && c <= '\x1f');
}

inline std::string_view strip(std::string_view s) noexcept {
  while (!s.empty() && py_space(s.front())) s.remove_prefix(1);
  while (!s.empty() && py_space(s.back())) s.remove_suffix(1);
  return s;
}

inline std::string lower(std::string_view s) {
  std::string out(s);
  for (char &c : out)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return out;
}

// _switched_off: "off", "none", "0" in any letter case, with whitespace around.
inline bool switched_off(std::string_view s) {
  const std::string v = lower(strip(s));
  return v == "off" || v == "none" || v == "0";
}

// Python's int(text) for ASCII text: whitespace around, a sign, digits with single
// underscores between them. false: not a number (ValueError). A value beyond
// int64 is clamped to its end (the caller clamps to 0-5 anyway).
inline bool py_int(std::string_view text, int64_t &out) noexcept {
  std::string_view t = strip(text);
  bool neg = false;
  if (!t.empty() && (t.front() == '+' || t.front() == '-')) {
    neg = t.front() == '-';
    t.remove_prefix(1);
  }
  if (t.empty() || t.front() == '_' || t.back() == '_') return false;
  int64_t v = 0;
  bool big = false;
  char prev = '\0';
  for (char c : t) {
    if (c == '_') {
      if (prev == '_') return false;
    } else if (c >= '0' && c <= '9') {
      if (!big) {
        if (v > (INT64_MAX - (c - '0')) / 10) big = true;
        else v = v * 10 + (c - '0');
      }
    } else {
      return false;
    }
    prev = c;
  }
  out = big ? (neg ? INT64_MIN : INT64_MAX) : (neg ? -v : v);
  return true;
}

// Settings.calibration_web_url's check (the reference's _web_address): http(s)://host[:port][/path],
// nothing after it. text: without whitespace around.
inline bool is_web_address(std::string_view text) {
  for (const char c : text)
    if (static_cast<unsigned char>(c) <= ' ' || c == '\x7f' || c == '?' || c == '#' || c == '\\') return false;
  const size_t colon = text.find("://");
  if (colon == std::string_view::npos) return false;
  const std::string scheme = lower(text.substr(0, colon));
  if (scheme != "http" && scheme != "https") return false;
  std::string_view host = text.substr(colon + 3);
  host = host.substr(0, host.find('/'));
  if (const size_t at = host.rfind('@'); at != std::string_view::npos) host.remove_prefix(at + 1);
  std::string_view port;
  if (!host.empty() && host.front() == '[') {
    const size_t end = host.find(']');
    if (end == std::string_view::npos || end == 1) return false;
    std::string_view inside = host.substr(1, end - 1), rest = host.substr(end + 1);
    if (inside.find(':') == std::string_view::npos) return false;
    for (const char c : inside)
      if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F') || c == ':' || c == '.')) return false;
    if (!rest.empty() && rest.front() != ':') return false;
    port = rest.empty() ? rest : rest.substr(1);
  } else {
    if (host.find_first_of("[]") != std::string_view::npos) return false;
    const size_t at = host.find(':');
    port = at == std::string_view::npos ? std::string_view() : host.substr(at + 1);
    if (host.substr(0, at).empty()) return false;
  }
  if (port.empty()) return true;
  int number = 0;
  for (const char c : port) {
    if (c < '0' || c > '9') return false;
    number = number * 10 + (c - '0');
    if (number > 65535) return false;
  }
  return number != 0;
}

inline bool is_web_timeout(double s) noexcept { return std::isfinite(s) && s > 0; }

// Python's float(text) for ASCII text; none: not a finite number (nan and inf are refused anyway).
inline std::optional<double> py_float(std::string_view text) {
  const std::string_view t = strip(text);
  std::string digits;
  char prev = '\0';
  for (size_t i = 0; i < t.size(); i++) {
    const char c = t[i];
    const bool digit = c >= '0' && c <= '9';
    if (c == '_') {  // only between two digits
      if (!(prev >= '0' && prev <= '9') || i + 1 >= t.size() || t[i + 1] < '0' || t[i + 1] > '9') return std::nullopt;
    } else if (digit || c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-') {
      digits += c;
    } else {
      return std::nullopt;
    }
    prev = c;
  }
  std::istringstream in(digits);
  in.imbue(std::locale::classic());  // "." is the point, whatever the program's locale
  double v = 0;
  if (!(in >> v) || in.peek() != std::istringstream::traits_type::eof()) return std::nullopt;
  return v;
}

inline depz_status refuse_web_address(const std::string &given) {
  return detail::fail(DEPZ_E_INVALID_ARGUMENT,
                      ("calibration_web_url must be an http(s) address, got " + detail::json_string(given)).c_str());
}

inline depz_status refuse_web_timeout(const std::string &given) {
  return detail::fail(DEPZ_E_INVALID_ARGUMENT,
                      ("calibration_web_timeout_s must be a number of seconds above 0, got " + given).c_str());
}

// Settings.from_env: the fields of c whose variable is set are overwritten; c's
// strings point into the environment or into this thread's storage (valid until
// the next call on this thread). A DEPZ_RECALIBRATION that names no mode is
// invalid_argument (the reference's ValueError), and c is left as it was.
template <class GetEnv>
depz_status from_env(depz_config_t &c, GetEnv getenv) {
  thread_local std::string web;
  depz_config_t out = c;
  // It was the website's switch and address in one: whoever switched the website off with it
  // must not go online unnoticed.
  if (getenv("DEPZ_CALIBRATION_API") != nullptr)
    return detail::fail(DEPZ_E_INVALID_ARGUMENT,
                        "DEPZ_CALIBRATION_API is no longer read; use DEPZ_CALIBRATION_WEB (on or off), "
                        "DEPZ_CALIBRATION_WEB_URL and DEPZ_CALIBRATION_WEB_TIMEOUT_S",
                        "{\"variable\": \"DEPZ_CALIBRATION_API\"}");
  const auto read_switch = [&](const char *name, depz_switch &field) {
    if (const char *v = getenv(name)) field = switched_off(v) ? DEPZ_SWITCH_OFF : DEPZ_SWITCH_ON;
  };
  read_switch("DEPZ_CALIBRATION_WEB", out.calibration_web);
  read_switch("DEPZ_CALIBRATION_CACHE", out.calibration_cache);
  read_switch("DEPZ_CORRECTION_LOCAL_COPY", out.correction_local_copy);
  if (const char *v = getenv("DEPZ_CALIBRATION_WEB_URL")) {
    if (!is_web_address(strip(v))) return refuse_web_address(v);
    web = std::string(strip(v));
    out.calibration_web_url = web.c_str();
  }
  if (const char *v = getenv("DEPZ_CALIBRATION_WEB_TIMEOUT_S")) {
    const std::optional<double> s = py_float(v);
    if (!s || !is_web_timeout(*s)) return refuse_web_timeout(detail::json_string(v));
    out.calibration_web_timeout_s = *s;
  }
  if (const char *v = getenv("DEPZ_CORRECTION_STORE")) {
    out.correction_store = switched_off(v) ? DEPZ_SWITCH_OFF : DEPZ_SWITCH_ON;
  }
  if (const char *v = getenv("DEPZ_RECALIBRATION")) {
    const std::string mode = lower(strip(v));
    if (!mode.empty() && mode != "auto") {
      if (mode == "continuous") out.recalibration = DEPZ_RECAL_CONTINUOUS;
      else if (mode == "manual") out.recalibration = DEPZ_RECAL_MANUAL;
      else if (mode == "off") out.recalibration = DEPZ_RECAL_OFF;
      else
        return detail::fail(DEPZ_E_INVALID_ARGUMENT,
                            "DEPZ_RECALIBRATION must name a mode (auto, continuous, manual, off)",
                            "{\"variable\": \"DEPZ_RECALIBRATION\", \"value\": " + detail::json_string(mode) + "}");
    } else {
      out.recalibration = DEPZ_RECAL_AUTO;
    }
  }
  if (const char *v = getenv("DEPZ_RECALIBRATION_TERMS")) {
    // The variable names the terms auto-recalibration MAY change; the field holds the rest.
    uint32_t allowed = 0;
    const std::string_view raw = v;
    if (!strip(raw).empty() && !switched_off(raw)) {
      size_t at = 0;
      while (at <= raw.size()) {
        size_t comma = raw.find(',', at);
        if (comma == std::string_view::npos) comma = raw.size();
        const std::string term = lower(strip(raw.substr(at, comma - at)));
        if (term == "pitch") allowed |= DEPZ_TERM_PITCH;
        else if (term == "roll") allowed |= DEPZ_TERM_ROLL;
        else if (term == "yaw") allowed |= DEPZ_TERM_YAW;
        else if (term == "ty") allowed |= DEPZ_TERM_TY;
        at = comma + 1;
      }
    }
    out.recalibration_held_terms = (DEPZ_TERM_PITCH | DEPZ_TERM_ROLL | DEPZ_TERM_YAW | DEPZ_TERM_TY) & ~allowed;
  }
  if (const char *v = getenv("DEPZ_LINUX_BACKEND")) {
    // any letter case; empty: unchanged (the reference's from_env sets it only when given)
    const std::string backend = lower(strip(v));
    if (backend == "v4l2") out.linux_backend = DEPZ_LINUX_BACKEND_V4L2;
    else if (backend == "usbfs") out.linux_backend = DEPZ_LINUX_BACKEND_USBFS;
    else if (!backend.empty())
      return detail::fail(DEPZ_E_INVALID_ARGUMENT, "DEPZ_LINUX_BACKEND must name a backend (v4l2, usbfs)",
                          "{\"variable\": \"DEPZ_LINUX_BACKEND\", \"value\": " + detail::json_string(backend) + "}");
  }
  if (const char *v = getenv("DEPZ_CAMERA_CLOCK"); v != nullptr && !strip(v).empty()) {
    out.camera_clock = switched_off(v) ? DEPZ_SWITCH_OFF : DEPZ_SWITCH_ON;
  }
  if (const char *v = getenv("DEPZ_PROGRESS")) {
    const std::string mode = lower(strip(v));
    if (mode.empty() || mode == "auto") out.progress = DEPZ_PROGRESS_MODE_AUTO;
    else if (switched_off(mode)) out.progress = DEPZ_PROGRESS_MODE_OFF;
    else if (mode == "plain") out.progress = DEPZ_PROGRESS_MODE_PLAIN;
    else if (mode == "json") out.progress = DEPZ_PROGRESS_MODE_JSON;
    else
      return detail::fail(DEPZ_E_INVALID_ARGUMENT, "DEPZ_PROGRESS must name a way to show it (auto, off, plain, json)",
                          "{\"variable\": \"DEPZ_PROGRESS\", \"value\": " + detail::json_string(mode) + "}");
  }
  c = out;
  return DEPZ_OK;
}

// InferenceSettings.from_env, the fields with a C form ("c": true): the fields of c
// whose variable is set are overwritten; model_index points into the environment or
// into this thread's storage (valid until the next call on this thread).
// DEPZ_RKNN_RUNTIME has none (process-wide: the rknn engine reads it itself).
template <class GetEnv>
depz_status inference_from_env(depz_inference_config_t &c, GetEnv getenv) {
  thread_local std::string model_index;
  if (const char *v = getenv("DEPZ_MODEL_INDEX"); v && !strip(v).empty()) {
    model_index = std::string(strip(v));
    c.model_index = model_index.c_str();
  }
  if (const char *v = getenv("DEPZ_TENSORRT_OPT_LEVEL")) {
    int64_t level = 0;
    if (!py_int(v, level)) level = 1;  // not a number: the default
    c.tensorrt_opt_level = static_cast<int32_t>(level < 0 ? 0 : level > 5 ? 5 : level);
  }
  return DEPZ_OK;
}

}  // namespace depz::settings
