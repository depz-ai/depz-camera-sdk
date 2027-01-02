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

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include "common/abi.hpp"
#include "common/progress.hpp"

namespace depz::detail {
// A context's place in the process's camera events (depz_camera_event_wait). Read and written by
// platform/app_devices alone, under its lock.
struct CameraEventReader {
  bool started = false;  // its context has waited
  uint64_t next = 0;     // the number of the event it gets next
};
}  // namespace depz::detail

struct depz_context : depz::detail::Object {
  depz_config_t config{};  // its strings point into the members below
  std::string cache_dir, data_dir, calibration_web_url;
  std::string cache_root;  // cache_dir resolved when made (common/cache_root.hpp; depz_context_cache_dir)
  std::string data_root;   // data_dir the same way; "": no home folder
  // The calibration website's address, "" when it is switched off (config.calibration_web).
  std::string calibration_web() const {
    return config.calibration_web == DEPZ_SWITCH_OFF ? std::string() : calibration_web_url;
  }
  // The folders kept only while their switch is on: "" when off, or without a root. Both are
  // under the data root: emptying the cache takes neither away.
  std::string calibrations_folder() const {
    return config.calibration_cache == DEPZ_SWITCH_OFF || data_root.empty() ? std::string() : data_root + "/calibrations";
  }
  std::string corrections_folder() const {
    return config.correction_local_copy == DEPZ_SWITCH_OFF || data_root.empty() ? std::string() : data_root + "/corrections";
  }

  // libdepz_inference's settings (depz_inference_configure), under inference_mutex;
  // inference.model_index points into model_index (or is NULL).
  mutable std::mutex inference_mutex;
  depz_inference_config_t inference{};
  std::string model_index;

  depz::detail::CameraEventReader camera_events;

  // How often depz_progress_print was called with this context: a start sees whether the function it was given
  // handed the events on to it.
  mutable std::atomic<uint32_t> printed{0};

  // Who hears of a blocking call that was given no function (depz_context_set_progress).
  depz::progress::Listener progress_listener() const {
    std::lock_guard<std::mutex> lock(progress_mutex);
    return progress_;
  }
  void listen(depz::progress::Listener to) {
    std::lock_guard<std::mutex> lock(progress_mutex);
    progress_ = to;
  }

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

 private:
  mutable std::mutex progress_mutex;
  depz::progress::Listener progress_;
};
