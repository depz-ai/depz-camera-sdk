/* SPDX-License-Identifier: Apache-2.0 */
/* An own engine (C): "echo", whose model gives back its input. Registered in
 * the process's engine registry, listed by depz_describe_engines, a model file
 * opened on it and run. Python: an InferenceEngine (input_shapes, submit).
 *
 *   custom_engine */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <depz/inference.h>

typedef struct {
  int64_t n; /* floats per run */
} echo_session;

static depz_status echo_open(void *user, const char *model_path, void **session) {
  (void)user;
  echo_session *s = (echo_session *)calloc(1, sizeof *s);
  if (s == NULL) return DEPZ_E_INTERNAL;
  s->n = 4; /* a real engine would read the model file */
  printf("echo: open %s\n", model_path);
  *session = s;
  return DEPZ_OK;
}

static size_t echo_input_count(void *session) {
  (void)session;
  return 1;
}

static depz_status echo_input_at(void *session, size_t i, depz_tensor_t *out) {
  echo_session *s = (echo_session *)session;
  if (i != 0) return DEPZ_E_INVALID_ARGUMENT;
  out->type = DEPZ_TENSOR_F32;
  out->rank = 2;
  out->shape[0] = 1;
  out->shape[1] = s->n;
  return DEPZ_OK;
}

static depz_status echo_run(void *session, const depz_tensor_t *in, size_t n_in, depz_tensor_t *out,
                            size_t n_out) {
  (void)session;
  if (n_in != 1 || n_out != 1 || out[0].size_bytes < in[0].size_bytes) {
    depz_error_set(DEPZ_E_INVALID_ARGUMENT, "echo takes one input and one output of its size", NULL);
    return DEPZ_E_INVALID_ARGUMENT;
  }
  memcpy(out[0].data, in[0].data, in[0].size_bytes);
  return DEPZ_OK;
}

static void echo_close(void *session) { free(session); }

static int fail(const char *what) {
  depz_error_t e = {.struct_size = sizeof e};
  depz_last_error(&e);
  fprintf(stderr, "%s: %s (%s)\n", what, depz_status_name(e.code), e.message);
  return 1;
}

int main(void) {
  depz_engine_vtable_t vt;
  memset(&vt, 0, sizeof vt);
  vt.struct_size = sizeof vt;
  vt.slug = "echo";
  vt.open = echo_open;
  vt.input_count = echo_input_count;
  vt.input_at = echo_input_at;
  vt.run = echo_run;
  vt.close = echo_close;
  if (depz_engine_register(&vt) != DEPZ_OK) return fail("register");

  depz_context *ctx;
  /* The DEPZ_* variables (DEPZ_RECALIBRATION, DEPZ_CORRECTION_STORE, DEPZ_CALIBRATION_API,
   * ...) as Python and C# take them: a NULL config ignores the environment. */
  depz_config_t settings;
  depz_config_init(&settings);
  if (depz_config_from_env(&settings) != DEPZ_OK) return fail("the DEPZ_* settings");
  if (depz_context_create(&settings, &ctx) != DEPZ_OK) return fail("context");
  depz_engine_list *engines;
  if (depz_describe_engines(ctx, &engines) != DEPZ_OK) return fail("describe");
  size_t n = 0;
  depz_engine_list_count(engines, &n);
  for (size_t i = 0; i < n; i++) {
    depz_engine_info_t ei = {.struct_size = sizeof ei};
    depz_engine_list_at(engines, i, &ei);
    printf("engine %s kind=%s available=%d precisions=%s\n", ei.slug, ei.kind, (int)ei.available, ei.precisions);
  }
  depz_engine_list_release(engines);

  depz_engine_session *s;
  if (depz_engine_open("echo", "models/echo.bin", &s) != DEPZ_OK) return fail("open");
  depz_tensor_t shape = {.struct_size = sizeof shape};
  depz_engine_session_input(s, 0, &shape);
  printf("input 0: rank %d shape %lldx%lld\n", (int)shape.rank, (long long)shape.shape[0],
         (long long)shape.shape[1]);

  float x[4] = {1.5f, -2.0f, 3.25f, 0.0f}, y[4] = {0};
  depz_tensor_t in = {.struct_size = sizeof in, .type = DEPZ_TENSOR_F32, .rank = 2, .shape = {1, 4},
                      .data = x, .size_bytes = sizeof x};
  depz_tensor_t out = {.struct_size = sizeof out, .type = DEPZ_TENSOR_F32, .rank = 2, .shape = {1, 4},
                       .data = y, .size_bytes = sizeof y};
  if (depz_engine_session_run(s, &in, 1, &out, 1) != DEPZ_OK) return fail("run");
  printf("echo: %g %g %g %g\n", y[0], y[1], y[2], y[3]);
  /* flush before exit: on Windows a pipe-captured stdout can be lost at process exit (see winhw-flk1) */
  fflush(stdout);
  int same = memcmp(x, y, sizeof x) == 0;

  depz_engine_session_release(s);
  depz_engine_unregister("echo");
  depz_context_release(ctx);
  return same ? 0 : 1;
}
