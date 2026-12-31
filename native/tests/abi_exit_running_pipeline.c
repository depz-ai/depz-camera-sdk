/* SPDX-License-Identifier: Apache-2.0 */
/* A program that ends while a pipeline still decodes: nothing the decoder needs may be gone before its threads are.
 * OpenCV's list of picture formats was (cmake/opencv_lasting_codecs.cmake).
 *
 *   abi_exit_running_pipeline RECORDING returns   main returns, nothing is stopped (check_exit_repeats.cmake: again
 *                                                 and again, one run in five crashed)
 *   abi_exit_running_pipeline RECORDING handler   an exit handler older than the context reads on, then stops: it runs
 *                                                 after everything of the library has been destroyed (every run
 *                                                 crashed) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <depz/depz.h>

static depz_context *ctx;
static depz_source *src;
static depz_pipeline *pipe_;

static void must(depz_status status, const char *what) {
  if (status == DEPZ_OK) return;
  fprintf(stderr, "FAIL: %s: %s\n", what, depz_status_name(status));
  fflush(stderr);
  _Exit(1);
}

static void frames(int count, const char *when) {
  for (int n = 0; n < count; ++n) {
    depz_frame *f = NULL;
    must(depz_pipeline_get(pipe_, 10000, &f), when);
    depz_frame_release(f);
  }
}

static void at_exit(void) {
  frames(30, "a frame in the exit handler");
  depz_pipeline_release(pipe_);
  depz_source_release(src);
  depz_context_release(ctx);
  puts("PASS: stopped in the exit handler");
}

int main(int argc, char **argv) {
  if (argc != 3) return 2;
  if (strcmp(argv[2], "handler") == 0 && atexit(at_exit) != 0) return 2;
  depz_config_t config;
  depz_config_init(&config);
  config.recalibration = DEPZ_RECAL_OFF;
  config.correction_store = config.calibration_web = config.calibration_cache = config.correction_local_copy =
      DEPZ_SWITCH_OFF;
  must(depz_context_create(&config, &ctx), "context");
  depz_replay_options_t replay;
  depz_replay_options_init(&replay);
  replay.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
  replay.pace_playback = DEPZ_SWITCH_OFF;
  replay.loop = DEPZ_SWITCH_ON;
  must(depz_source_create_recording(ctx, argv[1], &replay, &src), "recording");
  must(depz_pipeline_create(src, NULL, 0, NULL, &pipe_), "pipeline");
  must(depz_pipeline_start(pipe_, NULL, NULL), "start");
  frames(5, "a frame");
  return 0;
}
