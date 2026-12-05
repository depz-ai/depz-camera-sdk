/* SPDX-License-Identifier: Apache-2.0 */
/* An own frame source (C): a synthetic stereo camera (synthetic_source.h),
 * read directly, then under a pipeline with no stage.
 *
 *   custom_source
 *
 * What it shows: depz_source_create_custom with a vtable (open, grab, release),
 * frames that carry the picture and both eyes, and a pipeline over the source. */
#include <stdio.h>

#include <depz/depz.h>

#include "synthetic_source.h"

static int fail(const char *what) {
  depz_error_t e = {.struct_size = sizeof e};
  depz_last_error(&e);
  fprintf(stderr, "%s: %s (%s)\n", what, depz_status_name(e.code), e.message);
  return 1;
}

int main(void) {
  printf("depz %s\n", depz_version());
  depz_context *ctx;
  /* The DEPZ_* variables (DEPZ_RECALIBRATION, DEPZ_CORRECTION_STORE, DEPZ_CALIBRATION_API,
   * ...) as Python and C# take them: a NULL config ignores the environment. */
  depz_config_t settings;
  depz_config_init(&settings);
  if (depz_config_from_env(&settings) != DEPZ_OK) return fail("the DEPZ_* settings");
  if (depz_context_create(&settings, &ctx) != DEPZ_OK) return fail("context");

  depz_source *src;
  if (synth_source_create(ctx, 5, &src) != DEPZ_OK) return fail("source");
  if (depz_source_open(src) != DEPZ_OK) return fail("open");
  depz_source_info_t si = {.struct_size = sizeof si};
  depz_source_info(src, &si);
  printf("source %s %dx%d stereo=%d\n", si.name, (int)si.width, (int)si.height, (int)si.is_stereo);

  for (int i = 0; i < 2; i++) {
    depz_frame *f;
    if (depz_source_grab(src, 1000, &f) != DEPZ_OK) return fail("grab");
    depz_frame_info_t fi = {.struct_size = sizeof fi};
    depz_frame_info(f, &fi);
    depz_image_t raw = {.struct_size = sizeof raw}, left = {.struct_size = sizeof left};
    depz_frame_image(f, DEPZ_IMAGE_RAW, &raw);
    depz_frame_image(f, DEPZ_IMAGE_LEFT, &left);
    printf("grab %lld pts=%lld us raw %dx%d left %dx%d\n", (long long)fi.sequence, (long long)fi.pts_us,
           (int)raw.width, (int)raw.height, (int)left.width, (int)left.height);
    depz_frame_release(f);
  }
  depz_source_close(src);

  /* The same source under a pipeline with no stage: frames as captured. The
   * pipeline's worker reads ahead; DEPZ_DROP_BLOCK makes it wait for this
   * program instead of dropping the oldest frames (the default, for a live camera). */
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  depz_pipeline *p;
  if (depz_pipeline_create(src, NULL, 0, &cfg, &p) != DEPZ_OK) return fail("pipeline");
  if (depz_pipeline_start(p, NULL, NULL) != DEPZ_OK) return fail("start");
  depz_frame *f;
  if (depz_source_grab(src, 0, &f) == DEPZ_E_BUSY) printf("grab while the pipeline runs: busy\n");
  int got = 0;
  while (depz_pipeline_get(p, 1000, &f) == DEPZ_OK) {
    depz_frame_info_t fi = {.struct_size = sizeof fi};
    depz_frame_info(f, &fi);
    printf("pipeline frame %lld\n", (long long)fi.frame_number);
    depz_frame_release(f);
    got++;
  }
  depz_error_t e = {.struct_size = sizeof e};
  depz_last_error(&e);
  printf("end of the source: %s, %d frames\n", depz_status_name(e.code), got);
  /* flush before exit: on Windows a pipe-captured stdout can be lost at process exit (see winhw-flk1) */
  fflush(stdout);
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
  depz_source_release(src);
  depz_context_release(ctx);
  return got == 5 ? 0 : 1;
}
