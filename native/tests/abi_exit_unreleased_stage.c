/* SPDX-License-Identifier: Apache-2.0 */
/* A program that ends with a depth stage it never released (a C program that forgets one
 * release; a binding whose garbage collector never finalises the stage): the process ends
 * cleanly and at once. The stage holds the model, the model's run threads may still be
 * inside a run of the engine when main returns (stop drops the frames in flight, their runs
 * go on): the SDK lets them end before the engine's runtime is torn down. On an RK3588 a run
 * left inside librknnrt at exit hung the NPU (rknpu "job timeout", an IOMMU page fault, the
 * exit held about 40 s, then SIGSEGV in a .NET program).
 *
 *   abi_exit_unreleased_stage RECORDING [ENGINE [MODEL [VARIANT [FRAMES]]]]
 *
 * Defaults: rknn-npu, lite-any-stereo v2-s-320x192, 60 frames (ctest: onnx-cpu too).
 * Where the engine does not run (not a Rockchip board with its NPU, no rknn pack) it is
 * skipped (exit 77) before anything else. Otherwise the same program runs as a child
 * (--child): the model through the depth stage on the recording, FRAMES frames read, then
 * the pipeline, the source, the inference and the context released - not the stage - and
 * main returns. Passes when the child exits 0 within kExitLimitS of its last release (a
 * hang ends in the driver's job timeout, about 40 s on an RK3588). POSIX only
 * (posix_spawn). The model is downloaded on first use; where it cannot be (offline, a test
 * kept to loopback) it is skipped too. */
#define _POSIX_C_SOURCE 200809L /* posix_spawn, clock_gettime, fdopen under -std=c99 */
#include <errno.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <depz/depth.h> /* with inference.h and depz.h */

extern char **environ;

/* The stage (its model, its inference) is left to the exit on purpose: a sanitizer build
 * (make test-native-san) does not report that as a leak. Read by LeakSanitizer only; unused
 * in other builds. */
const char *__lsan_default_suppressions(void);
const char *__lsan_default_suppressions(void) { return "leak:depz_depth_stage_create\nleak:depz_inference_create\n"; }
/* LeakSanitizer's own call, when it is there (a sanitizer build): the stage, and all it holds,
 * left on purpose is not a leak. The default suppressions above are not read where the
 * runtime is a shared library that does not see this program's symbol. */
#if defined(__linux__) /* a weak undefined symbol: ELF only */
void __lsan_ignore_object(const void *p) __attribute__((weak));
#define DEPZ_LSAN_IGNORE(p) \
  do {                       \
    if (__lsan_ignore_object) __lsan_ignore_object(p); \
  } while (0)
#else
#define DEPZ_LSAN_IGNORE(p) ((void)(p))
#endif

enum { kSkip = 77 };
static const double kExitLimitS = 15.0;

static int fail(const char *what) {
  depz_error_t e;
  memset(&e, 0, sizeof e);
  e.struct_size = (uint32_t)sizeof e;
  depz_last_error(&e);
  fprintf(stderr, "child: %s: %s (%s)\n", what, depz_status_name(e.code), e.message);
  return 3;
}

static double now_s(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static int child(const char *recording, const char *engine, const char *model, const char *variant, int frames) {
  depz_context *ctx = NULL;
  depz_source *src = NULL;
  depz_inference *inf = NULL;
  depz_stage *depth = NULL;
  depz_pipeline *p = NULL;
  depz_config_t settings;
  depz_replay_options_t ro;
  depz_pipeline_config_t pc;
  depz_status made;
  int got = 0, i, rc;

  depz_config_init(&settings);
  settings.recalibration = DEPZ_RECAL_OFF; /* a recording: nothing measured, nothing written */
  settings.correction_store = DEPZ_SWITCH_OFF;
  settings.calibration_web = settings.calibration_cache = settings.correction_local_copy = DEPZ_SWITCH_OFF; /* never asks the web */
  if (depz_context_create(&settings, &ctx) != DEPZ_OK) return fail("context");
  depz_replay_options_init(&ro);
  ro.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
  ro.pace_playback = DEPZ_SWITCH_OFF;
  ro.loop = DEPZ_SWITCH_ON; /* FRAMES frames whatever the clip's length */
  if (depz_source_create_recording(ctx, recording, &ro, &src) != DEPZ_OK) {
    rc = fail("recording");
    goto early;
  }
  made = depz_inference_create(ctx, model, variant, engine, 0, 0, NULL, NULL, &inf);
  if (made != DEPZ_OK) {
    rc = fail("model");
    if (made == DEPZ_E_DOWNLOAD_FAILED) rc = kSkip; /* offline: not what this test is about */
    goto early;
  }
  if (depz_depth_stage_create(inf, &depth) != DEPZ_OK) {
    rc = fail("depth stage");
    goto early;
  }
  DEPZ_LSAN_IGNORE(depth);
  depz_pipeline_config_init(&pc);
  pc.streams = DEPZ_STREAM_DISPARITY | DEPZ_STREAM_DEPTH;
  pc.output_drop_policy = DEPZ_DROP_BLOCK; /* the model's runs stay busy to the end */
  if (depz_pipeline_create(src, &depth, 1, &pc, &p) != DEPZ_OK) {
    rc = fail("pipeline");
    goto early;
  }
  if (depz_pipeline_start(p, NULL, NULL) != DEPZ_OK) {
    rc = fail("start");
    goto early;
  }
  for (i = 0; i < frames; i++) {
    depz_frame *f = NULL;
    const depz_status s = depz_pipeline_get(p, 30000, &f);
    if (s != DEPZ_OK) {
      fail("get");
      break;
    }
    got++;
    depz_frame_release(f);
  }
  printf("child: %d frame(s)\n", got);
  /* Everything but the stage, in a binding's finalisation order: the pipeline (stopping it
   * drops the frames in flight; their runs go on in the model), the source, the inference. */
  depz_pipeline_release(p);
  depz_source_release(src);
  depz_inference_release(inf);
  depz_context_release(ctx);
  printf("released\n"); /* the parent's clock starts here */
  fflush(stdout);
  return got == frames ? 0 : 4;

early: /* not got to the test: everything released, the stage too */
  depz_pipeline_release(p);
  depz_stage_release(depth);
  depz_inference_release(inf);
  depz_source_release(src);
  depz_context_release(ctx);
  return rc;
}

int main(int argc, char **argv) {
  const char *recording, *engine, *model, *variant;
  int frames, fds[2], status = 0;
  depz_engine_info_t info;
  pid_t pid = 0;
  posix_spawn_file_actions_t fa;
  FILE *in;
  char line[1024];
  double released_at = 0.0, ended_at;
  char *args[8];

  if (argc >= 2 && strcmp(argv[1], "--child") == 0) {
    if (argc < 7) return 2;
    return child(argv[2], argv[3], argv[4], argv[5], atoi(argv[6]));
  }
  if (argc < 2) {
    fprintf(stderr, "usage: %s RECORDING [ENGINE [MODEL [VARIANT [FRAMES]]]]\n", argv[0]);
    return 2;
  }
  recording = argv[1];
  engine = argc > 2 ? argv[2] : "rknn-npu";
  model = argc > 3 ? argv[3] : "lite-any-stereo";
  variant = argc > 4 ? argv[4] : "v2-s-320x192";
  frames = argc > 5 ? atoi(argv[5]) : 60;

  memset(&info, 0, sizeof info);
  info.struct_size = (uint32_t)sizeof info;
  if (depz_engine_probe(engine, &info) != DEPZ_OK || info.usable != 1) {
    printf("SKIP: %s does not run here (%s)\n", engine, info.unavailable_reason);
    return kSkip;
  }

  if (pipe(fds) != 0) return 2;
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_adddup2(&fa, fds[1], 1);
  posix_spawn_file_actions_addclose(&fa, fds[0]);
  posix_spawn_file_actions_addclose(&fa, fds[1]);
  {
    char n[16];
    snprintf(n, sizeof n, "%d", frames);
    args[0] = argv[0];
    args[1] = (char *)"--child";
    args[2] = (char *)recording;
    args[3] = (char *)engine;
    args[4] = (char *)model;
    args[5] = (char *)variant;
    args[6] = n;
    args[7] = NULL;
    if (posix_spawn(&pid, "/proc/self/exe", &fa, NULL, args, environ) != 0 &&
        posix_spawn(&pid, argv[0], &fa, NULL, args, environ) != 0) {
      fprintf(stderr, "cannot start the child: %s\n", strerror(errno));
      return 2;
    }
  }
  posix_spawn_file_actions_destroy(&fa);
  close(fds[1]);
  in = fdopen(fds[0], "r");
  while (in != NULL && fgets(line, sizeof line, in) != NULL) {
    fputs(line, stdout);
    if (strcmp(line, "released\n") == 0) released_at = now_s();
  }
  if (in != NULL) fclose(in); /* end of file: the child's stdout closed, at its exit */
  while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  ended_at = now_s();
  fflush(stdout);
  if (released_at == 0.0 && WIFEXITED(status) && WEXITSTATUS(status) == kSkip) {
    printf("SKIP: the model cannot be downloaded here\n");
    return kSkip;
  }
  if (released_at == 0.0) {
    fprintf(stderr, "FAIL: the child did not get to its releases (status %d)\n", status);
    return 1;
  }
  if (WIFSIGNALED(status)) {
    fprintf(stderr, "FAIL: the child ended by signal %d, %.1f s after its releases\n", WTERMSIG(status),
            ended_at - released_at);
    return 1;
  }
  if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
    fprintf(stderr, "FAIL: the child exited %d\n", WIFEXITED(status) ? WEXITSTATUS(status) : -1);
    return 1;
  }
  if (ended_at - released_at > kExitLimitS) {
    fprintf(stderr, "FAIL: the child took %.1f s to exit after its releases (limit %.0f s)\n", ended_at - released_at,
            kExitLimitS);
    return 1;
  }
  printf("PASS: %s, the stage left unreleased: exit 0, %.2f s after the releases\n", engine, ended_at - released_at);
  return 0;
}
