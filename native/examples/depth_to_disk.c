/* SPDX-License-Identifier: Apache-2.0 */
/* Depth to disk (C): a pipeline with the depth stage on a camera or a
 * recording, each frame's depth written as a PFM file (float32, metres, 0 =
 * no depth). Without a calibration that gives depth the disparity is written
 * instead (pixels of the model's canvas). Python: Pipeline(source,
 * stages=[DepthStage(model)]).
 *
 *   depth_to_disk OUT_DIR [SOURCE [FRAMES [MODEL [VARIANT [ENGINE]]]]]
 *
 *   OUT_DIR  the folder for the files; made when it does not exist (its
 *            parent must)
 *   SOURCE   a recording (*.mkv), a camera serial, or "-" for the first usable
 *            camera (the default)
 *   FRAMES   at most this many frames (default 10); a recording may end first
 *   MODEL    a model of the catalog; none or "": on a stereo source "sgbm"
 *            360x640, the classical matcher (no download, no engine pack), on a
 *            mono source (one eye: an Odin) the catalog's mono model
 *            (depz_model_default_mono) at its default variant; VARIANT the
 *            variant (default "360x640"); ENGINE the engine (default: the
 *            SDK's choice); "" for any of them: its default
 *
 * A neural model is downloaded on first use; its engine needs its pack
 * (`depz engines install cpu`). Prints the model first, "<n> file(s) written"
 * last, and fails when it wrote none.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* mkdir under -std=c99 */
#endif
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <direct.h>
#define make_dir(path) _mkdir(path)
#else
#include <sys/stat.h>
#define make_dir(path) mkdir((path), 0777)
#endif

#include <depz/depth.h> /* with inference.h and depz.h */

static int fail(const char *what) {
  depz_error_t e;
  memset(&e, 0, sizeof e);
  e.struct_size = (uint32_t)sizeof e;
  depz_last_error(&e);
  fprintf(stderr, "%s: %s (%s)\n", what, depz_status_name(e.code), e.message);
  return 1;
}

static int ends_with(const char *s, const char *tail) {
  size_t n = strlen(s), m = strlen(tail);
  return n >= m && strcmp(s + n - m, tail) == 0;
}

/* PFM: "Pf", width height, -1 (little endian), then the rows bottom up. */
static int write_pfm(const char *path, const depz_image_t *img) {
  FILE *f = fopen(path, "wb");
  int32_t y;
  if (f == NULL) return 0;
  fprintf(f, "Pf\n%d %d\n-1.0\n", (int)img->width, (int)img->height);
  for (y = img->height - 1; y >= 0; y--) {
    const char *row = (const char *)img->data + (size_t)y * (size_t)img->stride_bytes;
    if (fwrite(row, sizeof(float), (size_t)img->width, f) != (size_t)img->width) {
      fclose(f);
      return 0;
    }
  }
  return fclose(f) == 0;
}

int main(int argc, char **argv) {
  const char *out_dir, *source_arg, *model, *variant, *engine;
  depz_model_default_t mono_default;
  depz_source_info_t si;
  int frames, written = 0, i;
  depz_context *ctx = NULL;
  depz_source *src = NULL;
  depz_inference *inf = NULL;
  depz_stage *depth = NULL;
  depz_pipeline *p = NULL;
  depz_pipeline_config_t pc;
  int rc = 1;

  if (argc < 2) {
    fprintf(stderr, "usage: %s OUT_DIR [SOURCE [FRAMES [MODEL [VARIANT [ENGINE]]]]]\n", argv[0]);
    return 2;
  }
  out_dir = argv[1];
  if (make_dir(out_dir) != 0 && errno != EEXIST) {
    perror(out_dir);
    return 1;
  }
  source_arg = argc > 2 ? argv[2] : "-";
  frames = argc > 3 ? atoi(argv[3]) : 10;
  model = argc > 4 && argv[4][0] != '\0' ? argv[4] : NULL; /* NULL: by the source, below */
  variant = argc > 5 && argv[5][0] != '\0' ? argv[5] : NULL;
  engine = argc > 6 && argv[6][0] != '\0' ? argv[6] : NULL;

  /* The DEPZ_* variables (DEPZ_RECALIBRATION, DEPZ_CORRECTION_STORE, DEPZ_CALIBRATION_API,
   * ...) as Python and C# take them: a NULL config ignores the environment. */
  depz_config_t settings;
  depz_config_init(&settings);
  if (depz_config_from_env(&settings) != DEPZ_OK) return fail("the DEPZ_* settings");
  if (depz_context_create(&settings, &ctx) != DEPZ_OK) return fail("context");
  depz_inference_config_t inference_settings; /* DEPZ_MODEL_INDEX, DEPZ_TENSORRT_OPT_LEVEL */
  depz_inference_config_init(&inference_settings);
  if (depz_inference_config_from_env(&inference_settings) != DEPZ_OK ||
      depz_inference_configure(ctx, &inference_settings) != DEPZ_OK)
    return fail("the DEPZ_* inference settings");

  if (ends_with(source_arg, ".mkv")) {
    depz_replay_options_t ro;
    depz_replay_options_init(&ro);
    ro.replay_mode = DEPZ_REPLAY_EVERY_FRAME; /* every frame, as fast as it is computed */
    ro.pace_playback = DEPZ_SWITCH_OFF;
    if (depz_source_create_recording(ctx, source_arg, &ro, &src) != DEPZ_OK) {
      rc = fail("recording");
      goto done;
    }
  } else {
    depz_camera *cam = NULL;
    if (depz_find_camera(ctx, strcmp(source_arg, "-") == 0 ? NULL : source_arg, &cam) != DEPZ_OK) {
      rc = fail("camera");
      goto done;
    }
    if (depz_source_create_camera(cam, NULL, 0, 0, &src) != DEPZ_OK) {
      depz_camera_release(cam);
      rc = fail("camera source");
      goto done;
    }
    depz_camera_release(cam); /* the source keeps what it needs */
  }

  /* No model given: one for the source's eyes. Open the source to know them (the pipeline's
   * start keeps it open): two eyes take the classical matcher, one eye (a mono camera, an
   * Odin; a recording of one) the catalog's mono model - a stereo matcher refuses one eye
   * (model_needs_stereo). */
  if (model == NULL) {
    if (depz_source_open(src) != DEPZ_OK) {
      rc = fail("open");
      goto done;
    }
    memset(&si, 0, sizeof si);
    si.struct_size = (uint32_t)sizeof si;
    if (depz_source_info(src, &si) != DEPZ_OK) {
      rc = fail("source info");
      goto done;
    }
    if (si.is_stereo) {
      model = "sgbm";
      if (variant == NULL) variant = "360x640";
    } else {
      memset(&mono_default, 0, sizeof mono_default);
      mono_default.struct_size = (uint32_t)sizeof mono_default;
      if (depz_model_default_mono(ctx, &mono_default) != DEPZ_OK) {
        rc = fail("mono model");
        goto done;
      }
      if (!mono_default.has_default) {
        fprintf(stderr, "no mono model in the catalog: give MODEL\n");
        goto done;
      }
      model = mono_default.family;
      if (variant == NULL) variant = mono_default.variant;
    }
  }
  if (variant == NULL) variant = "360x640";
  printf("model %s %s on %s\n", model, variant, engine != NULL ? engine : "-");
  if (depz_inference_create(ctx, model, variant, engine, 0, 0, NULL, NULL, &inf) != DEPZ_OK) {
    rc = fail("model");
    goto done;
  }
  if (depz_depth_stage_create(inf, &depth) != DEPZ_OK) {
    rc = fail("depth stage");
    goto done;
  }
  depz_pipeline_config_init(&pc);
  pc.streams = DEPZ_STREAM_DISPARITY | DEPZ_STREAM_DEPTH;
  pc.output_drop_policy = DEPZ_DROP_BLOCK; /* every frame reaches the disk */
  if (depz_pipeline_create(src, &depth, 1, &pc, &p) != DEPZ_OK) {
    rc = fail("pipeline");
    goto done;
  }
  if (depz_pipeline_start(p, NULL, NULL) != DEPZ_OK) {
    rc = fail("start");
    goto done;
  }

  for (i = 0; i < frames; i++) {
    depz_frame *f = NULL;
    depz_frame_info_t fi;
    depz_image_t img;
    const char *what = "depth";
    char path[4096];
    /* 60 s: a neural model's first frame carries its start (the engine's session built, the
       network's first run), which takes long on a small or busy CPU */
    depz_status s = depz_pipeline_get(p, 60000, &f);
    if (s == DEPZ_E_END_OF_STREAM) break;
    if (s != DEPZ_OK) {
      fail("frame");
      break;
    }
    memset(&fi, 0, sizeof fi);
    fi.struct_size = (uint32_t)sizeof fi;
    depz_frame_info(f, &fi);
    memset(&img, 0, sizeof img);
    img.struct_size = (uint32_t)sizeof img;
    if (depz_frame_image(f, DEPZ_IMAGE_DEPTH, &img) != DEPZ_OK) {
      what = "disparity"; /* no calibration that gives depth */
      if (depz_frame_image(f, DEPZ_IMAGE_DISPARITY, &img) != DEPZ_OK) {
        depz_frame_release(f);
        fail("disparity");
        break;
      }
    }
    snprintf(path, sizeof path, "%s/%s_%06lld.pfm", out_dir, what, (long long)fi.frame_number);
    if (!write_pfm(path, &img)) {
      fprintf(stderr, "cannot write %s\n", path);
      depz_frame_release(f);
      break;
    }
    printf("%s %dx%d\n", path, (int)img.width, (int)img.height);
    written++;
    depz_frame_release(f); /* img.data is invalid from here */
  }
  if (written == 0) { /* why: the pipeline's own last problem (a stage that failed, no frames) */
    depz_error_t pe;
    memset(&pe, 0, sizeof pe);
    pe.struct_size = (uint32_t)sizeof pe;
    if (depz_pipeline_last_error(p, &pe) == DEPZ_OK && pe.code != DEPZ_OK)
      fprintf(stderr, "pipeline: %s (%s)\n", depz_status_name(pe.code), pe.message);
  }
  depz_pipeline_stop(p);
  printf("%d file(s) written\n", written);
  /* flush before exit: on Windows a pipe-captured stdout can be lost at process exit (see winhw-flk1) */
  fflush(stdout);
  rc = written > 0 ? 0 : 1;

done:
  depz_pipeline_release(p);
  depz_stage_release(depth);
  depz_inference_release(inf);
  depz_source_release(src);
  depz_context_release(ctx);
  return rc;
}
