/* SPDX-License-Identifier: Apache-2.0 */
/* The attached DEPZ cameras (C): each one's serial, name and state, and for a
 * usable one its family and capture modes. Python:
 * depz_camera_sdk.scan_cameras().
 *
 *   list_cameras
 *
 * Prints "<n> camera(s)" last; with no camera attached that is "0 camera(s)",
 * and the program still succeeds.
 */
#include <stdio.h>

#include <depz/depz.h>

static int fail(const char *what) {
  depz_error_t e;
  memset(&e, 0, sizeof e);
  e.struct_size = (uint32_t)sizeof e;
  depz_last_error(&e);
  fprintf(stderr, "%s: %s (%s)\n", what, depz_status_name(e.code), e.message);
  return 1;
}

static void print_camera(depz_camera *cam) {
  depz_camera_info_t info;
  size_t modes = 0;
  size_t m;
  memset(&info, 0, sizeof info);
  info.struct_size = (uint32_t)sizeof info;
  if (depz_camera_info(cam, &info) == DEPZ_OK)
    printf("    family %s, %s, eyes turned %d / %d deg%s\n", info.camera_family, info.is_stereo ? "stereo" : "mono",
           (int)info.eye_rotations_deg[0], (int)info.eye_rotations_deg[1], info.eyes_swapped ? ", swapped" : "");
  if (depz_camera_mode_count(cam, &modes) != DEPZ_OK) return;
  for (m = 0; m < modes; m++) {
    depz_mode_t mode;
    memset(&mode, 0, sizeof mode);
    mode.struct_size = (uint32_t)sizeof mode;
    if (depz_camera_mode_at(cam, m, &mode) == DEPZ_OK)
      printf("    mode %s%s\n", mode.slug, mode.is_default ? " (default)" : "");
  }
}

int main(void) {
  depz_context *ctx = NULL;
  depz_camera_list *cams = NULL;
  size_t n = 0;
  size_t i;

  printf("DEPZ SDK %s\n", depz_version());
  /* The DEPZ_* variables (DEPZ_RECALIBRATION, DEPZ_CORRECTION_STORE, DEPZ_CALIBRATION_API,
   * ...) as Python and C# take them: a NULL config ignores the environment. */
  depz_config_t settings;
  depz_config_init(&settings);
  if (depz_config_from_env(&settings) != DEPZ_OK) return fail("the DEPZ_* settings");
  if (depz_context_create(&settings, &ctx) != DEPZ_OK) return fail("context");
  if (depz_scan_cameras(ctx, &cams) != DEPZ_OK) {
    depz_context_release(ctx);
    return fail("scan");
  }
  depz_camera_list_count(cams, &n);
  for (i = 0; i < n; i++) {
    depz_camera_status_t st;
    memset(&st, 0, sizeof st);
    st.struct_size = (uint32_t)sizeof st;
    if (depz_camera_list_status(cams, i, &st) != DEPZ_OK) continue;
    printf("%s  %s  %s\n", st.serial[0] ? st.serial : "-", st.name[0] ? st.name : "-",
           st.state == DEPZ_CAMERA_USABLE         ? "usable"
           : st.state == DEPZ_CAMERA_NEEDS_UPDATE ? "needs a firmware update"
                                                  : depz_status_name(st.code));
    if (st.state == DEPZ_CAMERA_USABLE) {
      depz_camera *cam = NULL;
      if (depz_camera_list_camera(cams, i, &cam) == DEPZ_OK) {
        print_camera(cam);
        depz_camera_release(cam);
      }
    }
  }
  printf("%u camera(s)\n", (unsigned)n);
  /* flush before exit: on Windows a pipe-captured stdout can be lost at process exit (see winhw-flk1) */
  fflush(stdout);
  depz_camera_list_release(cams);
  depz_context_release(ctx);
  return 0;
}
