// SPDX-License-Identifier: Apache-2.0
//
// A stand-in engine plugin (tests/unit_engines.cpp): built several times, with
// another plugin ABI or SDK version (FAKE_ABI, FAKE_SDK) for the refusal tests.
// Its init loads the runtime the host names (by absolute path) and calls it (FAKE_LINKED:
// linked to the runtime instead, as a C++-API plugin is);
// its engines (onnx-cpu, onnx-cuda) copy their one input to their one output.
#include <cstring>

#include <dlfcn.h>

#include "engines/plugin_abi.h"

extern "C" {
const int32_t depz_engine_plugin_abi = FAKE_ABI;
const char depz_engine_plugin_sdk_version[] = FAKE_SDK;
}

namespace {

struct Echo {
  int64_t n = 4;
};

depz_status open_echo(void *, const char *, void **session) {
  *session = new Echo();
  return DEPZ_OK;
}
size_t count(void *) { return 1; }
depz_status input_at(void *, size_t, depz_tensor_t *t) {
  t->type = DEPZ_TENSOR_F32;
  t->rank = 1;
  t->shape[0] = 4;
  return DEPZ_OK;
}
depz_status run(void *, const depz_tensor_t *in, size_t, depz_tensor_t *out, size_t) {
  std::memcpy(out[0].data, in[0].data, in[0].size_bytes);
  return DEPZ_OK;
}
void close_echo(void *s) { delete static_cast<Echo *>(s); }

}  // namespace

extern "C" {

#if defined(FAKE_LINKED)
// The plugin of a C++-API runtime (MNN): linked to it (DT_NEEDED), so loadable only once
// the runtime is in the process.
const char *fake_runtime_version();
#endif

DEPZ_ENGINE_PLUGIN_API depz_status depz_engine_plugin_init(const depz_engine_plugin_host_t *host, char *version,
                                                           size_t cap) {
#if defined(FAKE_LINKED)
  (void)host;
  const char *(*fn)() = fake_runtime_version;
#else
  void *lib = dlopen(host->runtime_library, RTLD_NOW | RTLD_LOCAL);
  auto *fn = lib ? reinterpret_cast<const char *(*)()>(dlsym(lib, "fake_runtime_version")) : nullptr;
#endif
  if (fn == nullptr) {
    depz_error_set(DEPZ_E_UNAVAILABLE, "the fake runtime has no version function", "{}");
    return DEPZ_E_UNAVAILABLE;
  }
  const char *v = fn();
  std::strncpy(version, v, cap - 1);
  version[cap - 1] = '\0';
  return DEPZ_OK;
}

DEPZ_ENGINE_PLUGIN_API depz_status depz_engine_plugin_engine(const char *slug, depz_engine_vtable_t *vt) {
  depz_engine_vtable_t v{};
  v.struct_size = sizeof v;
  v.slug = slug;
  v.kind = "onnx";
  v.open = open_echo;
  v.input_count = count;
  v.input_at = input_at;
  v.run = run;
  v.close = close_echo;
  std::memcpy(vt, &v, vt->struct_size < sizeof v ? vt->struct_size : sizeof v);
  return DEPZ_OK;
}

}  // extern "C"
