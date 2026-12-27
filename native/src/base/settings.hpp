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

#include <cstdint>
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

// Settings.from_env: the fields of c whose variable is set are overwritten; c's
// strings point into the environment or into this thread's storage (valid until
// the next call on this thread). A DEPZ_RECALIBRATION that names no mode is
// invalid_argument (the reference's ValueError), and c is left as it was.
template <class GetEnv>
depz_status from_env(depz_config_t &c, GetEnv getenv) {
  thread_local std::string web;
  depz_config_t out = c;
  if (const char *v = getenv("DEPZ_CALIBRATION_API")) {
    const std::string_view url = strip(v);
    web = url.empty() || switched_off(url) ? std::string() : std::string(url);
    out.calibration_web = web.c_str();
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
