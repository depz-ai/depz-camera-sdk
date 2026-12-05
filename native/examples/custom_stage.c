/* SPDX-License-Identifier: Apache-2.0 */
/* An own pipeline stage (C): "invert" adds the left eye with its colours
 * inverted as the rectified left image, and counts its frames. The C form of
 * custom_stage.cpp. Python: a Stage with name, streams, prepare(geometry),
 * process(frame), info().
 *
 *   custom_stage_c
 */
#include <stdio.h>
#include <stdlib.h>

#include <depz/depz.h>

#include "synthetic_source.h"

typedef struct {
  int frames;
  unsigned char *buf; /* the inverted image, reused frame after frame */
  size_t cap;
} invert_t;

static depz_status invert_prepare(void *user, const depz_stage_geometry_t *g) {
  (void)user;
  printf("prepare: canvas %dx%d stereo=%d\n", (int)g->canvas_width, (int)g->canvas_height, (int)g->is_stereo);
  return DEPZ_OK;
}

static depz_status invert_process(void *user, depz_frame *f) {
  invert_t *st = (invert_t *)user;
  depz_image_t left, out;
  size_t size;
  int32_t y, x;
  memset(&left, 0, sizeof left);
  left.struct_size = (uint32_t)sizeof left;
  if (depz_frame_image(f, DEPZ_IMAGE_LEFT, &left) != DEPZ_OK) return DEPZ_E_INTERNAL;
  size = (size_t)left.width * 3u * (size_t)left.height;
  if (size > st->cap) {
    unsigned char *b = (unsigned char *)realloc(st->buf, size);
    if (b == NULL) {
      depz_error_set(DEPZ_E_INTERNAL, "out of memory", NULL);
      return DEPZ_E_INTERNAL;
    }
    st->buf = b;
    st->cap = size;
  }
  for (y = 0; y < left.height; y++) {
    const unsigned char *src = (const unsigned char *)left.data + (size_t)y * (size_t)left.stride_bytes;
    unsigned char *dst = st->buf + (size_t)y * (size_t)left.width * 3u;
    for (x = 0; x < left.width * 3; x++) dst[x] = (unsigned char)(255 - src[x]);
  }
  out = left;
  out.data = st->buf;
  out.stride_bytes = left.width * 3;
  st->frames++;
  return depz_frame_put_image(f, DEPZ_IMAGE_RECTIFIED_LEFT, &out); /* copied */
}

static depz_status invert_info(void *user, char *buf, size_t cap, size_t *needed) {
  const invert_t *st = (const invert_t *)user;
  char text[96];
  size_t n;
  snprintf(text, sizeof text, "{\"name\": \"invert\", \"frames\": %d}", st->frames);
  n = strlen(text) + 1;
  if (needed != NULL) *needed = n;
  if (buf == NULL || cap < n) return DEPZ_E_INVALID_ARGUMENT;
  memcpy(buf, text, n);
  return DEPZ_OK;
}

static void invert_release(void *user) {
  invert_t *st = (invert_t *)user;
  free(st->buf);
  free(st);
}

static int fail(const char *what) {
  depz_error_t e;
  memset(&e, 0, sizeof e);
  e.struct_size = (uint32_t)sizeof e;
  depz_last_error(&e);
  fprintf(stderr, "%s: %s (%s)\n", what, depz_status_name(e.code), e.message);
  return 1;
}

int main(void) {
  depz_context *ctx = NULL;
  depz_source *src = NULL;
  depz_stage *stage = NULL;
  depz_pipeline *p = NULL;
  depz_pipeline_config_t pc;
  depz_stage_vtable_t vt;
  invert_t *st = (invert_t *)calloc(1, sizeof *st);
  char info[128];
  int i, ok = 1;

  if (st == NULL) return 1;
  memset(&vt, 0, sizeof vt);
  vt.struct_size = (uint32_t)sizeof vt;
  vt.name = "invert";
  vt.streams = DEPZ_STREAM_RECTIFIED;
  vt.user = st;
  vt.prepare = invert_prepare;
  vt.process = invert_process;
  vt.info = invert_info;
  vt.release = invert_release;

  /* The DEPZ_* variables (DEPZ_RECALIBRATION, DEPZ_CORRECTION_STORE, DEPZ_CALIBRATION_API,
   * ...) as Python and C# take them: a NULL config ignores the environment. */
  depz_config_t settings;
  depz_config_init(&settings);
  if (depz_config_from_env(&settings) != DEPZ_OK) return fail("the DEPZ_* settings");
  if (depz_context_create(&settings, &ctx) != DEPZ_OK) return fail("context");
  if (synth_source_create(ctx, 3, &src) != DEPZ_OK) return fail("source");
  if (depz_stage_create(&vt, &stage) != DEPZ_OK) {
    invert_release(st); /* a create that fails leaves user to the program */
    return fail("stage");
  }
  depz_pipeline_config_init(&pc);
  pc.streams = DEPZ_STREAM_RECTIFIED;
  if (depz_pipeline_create(src, &stage, 1, &pc, &p) != DEPZ_OK) return fail("pipeline");
  if (depz_pipeline_start(p, NULL, NULL) != DEPZ_OK) return fail("start");
  for (i = 0; i < 3 && ok; i++) {
    depz_frame *f = NULL;
    depz_image_t left, rect;
    int32_t y, x;
    if (depz_pipeline_get(p, 1000, &f) != DEPZ_OK) return fail("frame");
    memset(&left, 0, sizeof left);
    left.struct_size = (uint32_t)sizeof left;
    rect = left;
    depz_frame_image(f, DEPZ_IMAGE_LEFT, &left);
    if (depz_frame_image(f, DEPZ_IMAGE_RECTIFIED_LEFT, &rect) != DEPZ_OK) return fail("rectified left");
    ok = rect.width == left.width && rect.height == left.height;
    for (y = 0; ok && y < left.height; y++) {
      const unsigned char *a = (const unsigned char *)left.data + (size_t)y * (size_t)left.stride_bytes;
      const unsigned char *b = (const unsigned char *)rect.data + (size_t)y * (size_t)rect.stride_bytes;
      for (x = 0; ok && x < left.width * 3; x++) ok = b[x] == (unsigned char)(255 - a[x]);
    }
    printf("frame %d: the left eye inverted: %s\n", i, ok ? "yes" : "no");
    depz_frame_release(f);
  }
  if (depz_stage_info(stage, info, sizeof info, NULL) == DEPZ_OK) printf("stage info: %s\n", info);
  /* flush before exit: on Windows a pipe-captured stdout can be lost at process exit (see winhw-flk1) */
  fflush(stdout);
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
  depz_stage_release(stage);
  depz_source_release(src);
  depz_context_release(ctx);
  return ok ? 0 : 1;
}
