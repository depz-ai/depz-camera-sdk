/* SPDX-License-Identifier: Apache-2.0 */
/* A synthetic stereo source for the examples: frames of 2 x 64 x 48 BGR8 (the
 * two eyes side by side); the right eye is the left one moved 4 px to the left,
 * so a stereo matcher would find a disparity of 4 everywhere. Gives `count`
 * frames, then DEPZ_E_END_OF_STREAM (the end). It is an own frame source of the C
 * API (depz_source_create_custom): open, grab, close, release. */
#ifndef DEPZ_EXAMPLES_SYNTHETIC_SOURCE_H
#define DEPZ_EXAMPLES_SYNTHETIC_SOURCE_H

#include <stdlib.h>
#include <string.h>

#include <depz/depz.h>

#define SYNTH_EYE_W 64
#define SYNTH_EYE_H 48
#define SYNTH_SHIFT 4

typedef struct {
  int count, next;
  unsigned char pixels[SYNTH_EYE_H][2 * SYNTH_EYE_W][3];
} synth_source;

static depz_status synth_open(void *user, depz_source_info_t *info) {
  synth_source *s = (synth_source *)user;
  s->next = 0;
  memcpy(info->name, "synthetic", sizeof "synthetic"); /* strcpy is deprecated by MSVC (C4996) */
  info->width = 2 * SYNTH_EYE_W;
  info->height = SYNTH_EYE_H;
  info->fps = 30.0;
  info->is_live = 1;
  info->is_stereo = 1;
  return DEPZ_OK;
}

static depz_status synth_grab(void *user, int32_t timeout_ms, depz_image_t *image, int64_t *pts_us) {
  synth_source *s = (synth_source *)user;
  (void)timeout_ms;
  if (s->next >= s->count) {
    depz_error_set(DEPZ_E_END_OF_STREAM, "the synthetic source has no more frames", NULL);
    return DEPZ_E_END_OF_STREAM;
  }
  for (int y = 0; y < SYNTH_EYE_H; y++)
    for (int x = 0; x < SYNTH_EYE_W; x++) {
      unsigned char v = (unsigned char)((x * 4 + y + s->next * 16) & 0xFF);
      int xr = x - SYNTH_SHIFT; /* the right eye sees the scene moved left */
      for (int c = 0; c < 3; c++) {
        s->pixels[y][x][c] = v;
        if (xr >= 0) s->pixels[y][SYNTH_EYE_W + xr][c] = v;
      }
    }
  image->data = s->pixels;
  image->width = 2 * SYNTH_EYE_W;
  image->height = SYNTH_EYE_H;
  image->stride_bytes = 2 * SYNTH_EYE_W * 3;
  image->format = DEPZ_PIX_BGR8;
  *pts_us = (int64_t)s->next * 33333;
  s->next++;
  return DEPZ_OK;
}

static void synth_release(void *user) { free(user); }

/* A new synthetic source of `count` frames. */
static depz_status synth_source_create(depz_context *ctx, int count, depz_source **out) {
  synth_source *s = (synth_source *)calloc(1, sizeof *s);
  if (s == NULL) return DEPZ_E_INTERNAL;
  s->count = count;
  depz_source_vtable_t vt;
  memset(&vt, 0, sizeof vt);
  vt.struct_size = sizeof vt;
  vt.user = s;
  vt.open = synth_open;
  vt.grab = synth_grab;
  vt.release = synth_release;
  depz_status st = depz_source_create_custom(ctx, &vt, out);
  if (st != DEPZ_OK) free(s); /* a create that fails does not release */
  return st;
}

#endif
