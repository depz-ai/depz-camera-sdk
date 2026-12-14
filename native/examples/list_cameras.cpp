// SPDX-License-Identifier: Apache-2.0
//
// The attached DEPZ cameras (C++, depz/depz.hpp): each one's serial, name and
// state, and for a usable one its family and capture modes. Python:
// depz_camera_sdk.scan_cameras().
//
//   list_cameras_cpp
//
// Prints "<n> camera(s)" last; with no camera attached that is "0 camera(s)".
#include <depz/depz.hpp>

#include <array>
#include <cstdio>

int main() {
  try {
    std::printf("DEPZ SDK %s\n", depz::version());
    // The DEPZ_* variables (DEPZ_RECALIBRATION, DEPZ_CORRECTION_STORE, DEPZ_CALIBRATION_API,
    // ...) as Python and C# take them: a NULL config ignores the environment.
    depz_config_t settings;
    depz_config_init(&settings);
    if (const depz_status s = depz_config_from_env(&settings)) throw depz::DepzError::last(s);
    depz::Context ctx = depz::Context::create(&settings);
    const std::vector<depz::CameraStatus> cameras = depz::scan_cameras(ctx);
    for (const depz::CameraStatus &st : cameras) {
      const char *state = st.usable() ? "usable"
                          : st.state == DEPZ_CAMERA_NEEDS_UPDATE ? "needs a firmware update"
                                                                 : st.message.c_str();
      std::printf("%s  %s  %s\n", st.serial.empty() ? "-" : st.serial.c_str(),
                  st.name.empty() ? "-" : st.name.c_str(), state);
      if (!st.camera) continue;
      const depz::CameraInfo &cam = *st.camera;
      const std::array<int32_t, 2> turns = cam.eye_rotations_deg();
      std::printf("    family %s, %s, eyes turned %d / %d deg%s\n", cam.camera_family().c_str(),
                  cam.is_stereo() ? "stereo" : "mono", static_cast<int>(turns[0]), static_cast<int>(turns[1]),
                  cam.eyes_swapped() ? ", swapped" : "");
      for (const depz::CaptureMode &mode : cam.modes())
        std::printf("    mode %s%s\n", mode.slug, mode.is_default ? " (default)" : "");
    }
    std::printf("%u camera(s)\n", static_cast<unsigned>(cameras.size()));
    // flush before exit: on Windows a pipe-captured stdout can be lost at process exit (see winhw-flk1)
    std::fflush(stdout);
    return 0;
  } catch (const depz::DepzError &e) {
    std::fprintf(stderr, "failed: %s (%s)\n", depz::code_name(e.code()), e.what());
    return 1;
  }
}
