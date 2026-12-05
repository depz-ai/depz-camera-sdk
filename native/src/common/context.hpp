// SPDX-License-Identifier: Apache-2.0
//
// The object behind depz_context: made and released by libdepz
// (depz_context_create), read by the other module libraries of the same build
// (libdepz_inference: its settings, depz_inference_configure; the cache root).
// One definition for all of them, so that no library exports anything but the
// C functions of its header. Internal.
#pragma once

#include <depz/depz.h>
#include <depz/inference.h>

#include <mutex>
#include <string>

#include "common/abi.hpp"

struct depz_context : depz::detail::Object {
  depz_config_t config{};  // its strings point into the members below
  std::string cache_dir, calibration_web;
  std::string cache_root;  // cache_dir resolved when made (common/cache_root.hpp; depz_context_cache_dir)
  bool has_calibration_web = false;

  // libdepz_inference's settings (depz_inference_configure), under inference_mutex;
  // inference.model_index points into model_index (or is NULL).
  mutable std::mutex inference_mutex;
  depz_inference_config_t inference{};
  std::string model_index;

  depz_context() { depz_inference_config_init(&inference); }

  // The numbers (its model_index pointer is not for use outside the lock: model_mirror()).
  depz_inference_config_t inference_config() const {
    std::lock_guard<std::mutex> lock(inference_mutex);
    depz_inference_config_t c = inference;
    c.model_index = nullptr;
    return c;
  }
  // The model files' mirror ("": the resolver).
  std::string model_mirror() const {
    std::lock_guard<std::mutex> lock(inference_mutex);
    return inference.model_index ? model_index : std::string();
  }
};
