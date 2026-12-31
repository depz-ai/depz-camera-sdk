// SPDX-License-Identifier: Apache-2.0
//
// The engines through the public C API (libdepz_inference): what a program sees.
//   - No pack: depz_describe_engines lists onnx-cpu as not installed, naming the
//     command; it loads no ONNX Runtime. A program's own engine registers, is
//     listed and runs (bound buffers too) with no pack; run_outputs hands back outputs the
//     library allocates, of the run's shape (an engine's run_outputs) or the declared one.
//   - With the closed part (the onnx plugin) and the pinned cpu wheel in
//     DEPZ_WHEEL_DIR: the cpu pack installed by depz_engines_install over file://
//     into a temporary engines directory; describe (installed, nothing loaded),
//     probe (one libonnxruntime mapped), and the models of contracts/engines/onnx_cpu/
//     run (their outputs against the reference's: the parity family engines-onnx-cpu); a session
//     run plain and through bound slots. An output whose dimension comes from the data
//     (contracts/engines/dynamic_output/, tools/native/make_dynamic_output_vectors.py) on
//     onnx-cpu and openvino-CPU: the run's shape, an empty one internal as the reference's.
//   - With the openvino plugin and the pinned openvino wheel (Linux): in a fresh process
//     with an alternate signal stack of its own and a SIGTERM handler on it, engines
//     opened and released (two at once, released in opening order, released on another
//     thread, opened on a thread with a stack of its own) leave every thread its own
//     stack, and the signal reaches the handler (the reference's
//     test_openvino_signal_stack.py).
//   - The openvino session's refusals: a file OpenVINO cannot read and a model its CPU
//     plugin cannot compile are unavailable with the engine, device, model and OpenVINO's
//     first line (the reference's test_openvino_failures_carry_codes_and_facts).
//   - With the mnn plugin (DEPZ_WITH_MNN; tests/engines/mnn_component.hpp puts its
//     component in place): in a fresh process, depz_describe_engines and the
//     installed level map no vendor library at all (counted in /proc/self/maps:
//     MNN, ONNX Runtime, librknnrt, OpenVINO, TensorRT, CUDA) and not the mnn plugin
//     either (it is linked to libMNN); the probe maps exactly one libMNN, the
//     component's, and the plugin; the engine opens the prebuilt model and runs.
// The process starts with HOME and DEPZ_ENGINE_PATH of its own (main, below): no
// engines directory of the machine is seen.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>
#include <depz/inference.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <set>
#include <utility>
#include <sstream>
#include <string>
#include <vector>

#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#include "engines/plugin_name.hpp"
#include "engines/mnn_component.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

fs::path g_home;  // this process's HOME: an empty temporary folder
// The pinned wheels of this host's platform (contracts/models/engines.json).
#if defined(__APPLE__)
[[maybe_unused]] const char *kWheel = "onnxruntime-1.26.0-cp312-cp312-macosx_14_0_arm64.whl";
[[maybe_unused]] constexpr long long kWheelSize = 18016624;
#elif defined(__aarch64__)
[[maybe_unused]] const char *kWheel = "onnxruntime-1.26.0-cp312-cp312-manylinux_2_27_aarch64.manylinux_2_28_aarch64.whl";
[[maybe_unused]] constexpr long long kWheelSize = 16052692;
#else
[[maybe_unused]] const char *kWheel = "onnxruntime-1.26.0-cp312-cp312-manylinux_2_27_x86_64.manylinux_2_28_x86_64.whl";
[[maybe_unused]] constexpr long long kWheelSize = 18185439;
#endif
// Under AddressSanitizer the openvino pack cannot load: oneTBB dlopens libtbbbind with
// RTLD_DEEPBIND, which the sanitizer runtime refuses (google/sanitizers#611). Its runs are
// skipped there with this reason; the plain build and CI's plain job run them.
#if defined(__SANITIZE_ADDRESS__)
#define DEPZ_UNDER_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define DEPZ_UNDER_ASAN 1
#endif
#endif
#ifndef DEPZ_UNDER_ASAN
#define DEPZ_UNDER_ASAN 0
#endif
[[maybe_unused]] constexpr const char *kOpenvinoUnderAsan =
    "OpenVINO's oneTBB dlopens libtbbbind with RTLD_DEEPBIND, which AddressSanitizer refuses";
#if defined(__aarch64__)
[[maybe_unused]] const char *kOvWheel = "openvino-2026.2.1-21919-cp312-cp312-manylinux_2_35_aarch64.whl";
#else
[[maybe_unused]] const char *kOvWheel = "openvino-2026.2.1-21919-cp312-cp312-manylinux_2_28_x86_64.whl";
#endif

// The vendor libraries of the openvino pack: none may be mapped by describe.
std::set<std::string> openvino_mapped();

#if DEPZ_TEST_WITH_PRIVATE
std::string last_message() {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  return e.message;
}

#endif

// contracts/: the build's, or DEPZ_TEST_CONTRACTS (a copy, on a board the tests are carried to).
[[maybe_unused]] fs::path contracts_dir() {  // unused in the open build (no private plugins)
  const char *env = std::getenv("DEPZ_TEST_CONTRACTS");
  return env && *env ? fs::path(env) : fs::path(DEPZ_CONTRACTS);
}

// The files of this process's mapped images whose path has part (Linux: /proc/self/maps;
// macOS: dyld's image list, which /proc does not exist for, so a check against an empty set
// failed there - engines.api on the Mac with the pinned wheel in the mirror, 2026-12-04).
std::set<std::string> mapped(const std::string &part) {
  std::set<std::string> out;
#if defined(__APPLE__)
  for (uint32_t i = 0, n = _dyld_image_count(); i < n; i++) {
    const char *name = _dyld_get_image_name(i);
    if (name != nullptr && std::strstr(name, part.c_str()) != nullptr) out.insert(name);
  }
  return out;
#endif
  std::ifstream maps("/proc/self/maps");
  std::string line;
  while (std::getline(maps, line)) {
    const size_t slash = line.find('/');
    if (slash != std::string::npos && line.find(part) != std::string::npos) out.insert(line.substr(slash));
  }
  return out;
}

std::set<std::string> openvino_mapped() {
  std::set<std::string> out;
  for (const char *part : {"libopenvino", "libtbb", "libhwloc"})
    for (const auto &p : mapped(part)) out.insert(p);
  return out;
}

// This program's own file, to run it again in a child (fork + exec).
[[maybe_unused]] std::string self_exe() {
#if defined(__APPLE__)
  uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::string path(size, '\0');
  if (_NSGetExecutablePath(path.data(), &size) != 0) return "";
  path.resize(std::strlen(path.c_str()));
  return path;
#else
  return "/proc/self/exe";
#endif
}

// The slugs list_engines("available") gives: available and not hidden (the reference's registry.list_engines).
[[maybe_unused]] std::set<std::string> available_slugs() {  // used where the onnx pack's tests run (not the open-only build)
  depz_context *ctx = nullptr;
  depz_config_t cfg;
  depz_config_init(&cfg);
  REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  depz_engine_list *l = nullptr;
  REQUIRE(depz_describe_engines(ctx, &l) == DEPZ_OK);
  size_t n = 0;
  depz_engine_list_count(l, &n);
  std::set<std::string> out;
  for (size_t i = 0; i < n; i++) {
    depz_engine_info_t info{};
    info.struct_size = sizeof info;
    depz_engine_list_at(l, i, &info);
    if (info.available && !info.hidden) out.insert(info.slug);
  }
  depz_engine_list_release(l);
  depz_context_release(ctx);
  return out;
}

depz_engine_info_t find_engine(const char *slug) {
  depz_context *ctx = nullptr;
  depz_config_t cfg;
  depz_config_init(&cfg);
  REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  depz_engine_list *l = nullptr;
  REQUIRE(depz_describe_engines(ctx, &l) == DEPZ_OK);
  size_t n = 0;
  depz_engine_list_count(l, &n);
  depz_engine_info_t found{};
  for (size_t i = 0; i < n; i++) {
    depz_engine_info_t info{};
    info.struct_size = sizeof info;
    depz_engine_list_at(l, i, &info);
    if (std::strcmp(info.slug, slug) == 0) found = info;
  }
  depz_engine_list_release(l);
  depz_context_release(ctx);
  return found;
}


// ---- a program's own engine ---------------------------------------------------------------

depz_status echo_open(void *, const char *, void **s) {
  *s = new int(0);
  return DEPZ_OK;
}
size_t echo_count(void *) { return 1; }
depz_status echo_input(void *, size_t, depz_tensor_t *t) {
  t->type = DEPZ_TENSOR_F32;
  t->rank = 1;
  t->shape[0] = 4;
  return DEPZ_OK;
}
depz_status echo_run(void *s, const depz_tensor_t *in, size_t, depz_tensor_t *out, size_t) {
  ++*static_cast<int *>(s);
  std::memcpy(out[0].data, in[0].data, in[0].size_bytes);
  return DEPZ_OK;
}
void echo_close(void *s) { delete static_cast<int *>(s); }
depz_status echo_output(void *, size_t i, depz_tensor_t *t) {
  if (i != 0) {
    depz_error_set(DEPZ_E_INVALID_ARGUMENT, "no output of this index", nullptr);
    return DEPZ_E_INVALID_ARGUMENT;
  }
  t->type = DEPZ_TENSOR_F32;
  t->rank = 1;
  t->shape[0] = -1;
  return DEPZ_OK;
}

#if DEPZ_TEST_WITH_PRIVATE
// The cpu pack's wheel, when this machine has it (sha256-checked by the fetcher too).
bool have_wheel(std::string *why) {
  const fs::path p = fs::path(DEPZ_WHEEL_DIR) / kWheel;
  if (!fs::exists(p)) {
    *why = "the pinned cpu wheel is not in " + std::string(DEPZ_WHEEL_DIR) + " (" + kWheel + ")";
    return false;
  }
  return true;
}


bool have_ov_wheel(std::string *why) {
  const fs::path p = fs::path(DEPZ_WHEEL_DIR) / kOvWheel;
  if (!fs::exists(p)) {
    *why = "the pinned openvino wheel is not in " + std::string(DEPZ_WHEEL_DIR) + " (" + kOvWheel + ")";
    return false;
  }
  return true;
}

bool intel_render_node() {
  std::error_code ec;
  for (const auto &e : fs::directory_iterator("/sys/class/drm", ec)) {
    if (e.path().filename().string().rfind("renderD", 0) != 0) continue;
    std::ifstream in(e.path() / "device" / "vendor");
    std::string v;
    if (in >> v && v == "0x8086") return true;
  }
  return false;
}
#endif

}  // namespace

TEST_CASE("the plugins are built under the names the loader looks for") {
  // cmake/Engines.cmake's DEPZ_ENGINE_PLUGIN_PREFIX / _SUFFIX against the loader's plugin_file_name.
  CHECK(std::string(DEPZ_BUILT_FAKE_PLUGIN) == depz::engines::plugin_file_name("onnx"));
#if DEPZ_TEST_WITH_PRIVATE
  CHECK(std::string(DEPZ_BUILT_ONNX_PLUGIN) == depz::engines::plugin_file_name("onnx"));
#endif
}

TEST_CASE("no pack: onnx-cpu is listed, not installed, the reason names the command; nothing loaded") {
  const auto before = mapped("libonnxruntime");
  const depz_engine_info_t info = find_engine("onnx-cpu");
  REQUIRE(std::string(info.slug) == "onnx-cpu");
  CHECK(std::string(info.kind) == "onnx");
  CHECK(std::string(info.device) == "cpu");
  CHECK(info.available == 0);
  CHECK(info.installed == 0);
  CHECK(info.usable == -1);
  CHECK(info.unavailable_code == DEPZ_E_UNAVAILABLE);
#if DEPZ_TEST_WITH_PRIVATE
  CHECK(std::string(info.unavailable_reason) == "engine pack not installed: depz engines install cpu");
#else
  CHECK(std::string(info.unavailable_reason) == "the onnx engine plugin is not part of this SDK build");
#endif
  CHECK(mapped("libonnxruntime") == before);
  depz_engine_session *s = nullptr;
  CHECK(depz_engine_open("onnx-cpu", "model.onnx", &s) == DEPZ_E_UNAVAILABLE);
  CHECK(s == nullptr);
}

TEST_CASE("no pack: the openvino engines are listed, not installed, the reason names the command; nothing loaded") {
  const auto before = openvino_mapped();
  for (const char *slug : {"openvino-GPU", "openvino-NPU", "openvino-CPU"}) {
    const depz_engine_info_t info = find_engine(slug);
    INFO(slug);
    REQUIRE(std::string(info.slug) == slug);
    CHECK(std::string(info.kind) == "openvino");
    CHECK(info.installed == 0);
    CHECK(info.available == 0);
#if DEPZ_TEST_WITH_PRIVATE
    // on a computer without the engine's hardware that is the reason (unit_engines states both computers)
    const std::string why = info.unavailable_reason;
    if (why.rfind(std::string(slug) + " needs an Intel ", 0) != 0 || std::string(slug) == "openvino-CPU")
      CHECK(why == "engine pack not installed: depz engines install openvino");
#else
    CHECK(std::string(info.unavailable_reason) == "the openvino engine plugin is not part of this SDK build");
#endif
  }
  CHECK(openvino_mapped() == before);
  CHECK(before.empty());
}

TEST_CASE("onnx-cuda with no pack: listed before onnx-cpu, not installed, the reason names the command; nothing loaded") {
  const char *vendor[] = {"libonnxruntime", "libcudart", "libcublas", "libcudnn", "libcuda.so", "libnvinfer"};
  std::vector<std::set<std::string>> before;
  for (const char *v : vendor) before.push_back(mapped(v));
  for (int i = 0; i < 3; i++) {
    const depz_engine_info_t info = find_engine("onnx-cuda");
    REQUIRE(std::string(info.slug) == "onnx-cuda");
    CHECK(std::string(info.kind) == "onnx");
    CHECK(std::string(info.device) == "cuda");
    CHECK(info.installed == 0);
    CHECK(info.usable == -1);
#if defined(__linux__) && defined(__aarch64__)
    CHECK(std::string(info.unavailable_reason).rfind("onnx-cuda is not offered on linux-aarch64: ", 0) == 0);
#elif !DEPZ_TEST_WITH_PRIVATE
    CHECK(std::string(info.unavailable_reason) == "the onnx engine plugin is not part of this SDK build");
#elif defined(__linux__) && defined(__x86_64__)
    const std::string why = info.unavailable_reason;
    if (why.rfind("onnx-cuda needs an NVIDIA GPU with its driver", 0) != 0)
      CHECK(why == "engine pack not installed: depz engines install cuda12-bundled");
#endif
  }
  for (size_t i = 0; i < std::size(vendor); i++) CHECK(mapped(vendor[i]) == before[i]);
  // The order of the contract: onnx-cuda before onnx-cpu.
  depz_context *ctx = nullptr;
  depz_config_t cfg;
  depz_config_init(&cfg);
  REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  depz_engine_list *l = nullptr;
  REQUIRE(depz_describe_engines(ctx, &l) == DEPZ_OK);
  size_t n = 0, cuda_at = SIZE_MAX, cpu_at = SIZE_MAX;
  depz_engine_list_count(l, &n);
  for (size_t i = 0; i < n; i++) {
    depz_engine_info_t info{};
    info.struct_size = sizeof info;
    depz_engine_list_at(l, i, &info);
    if (std::strcmp(info.slug, "onnx-cuda") == 0) cuda_at = i;
    if (std::strcmp(info.slug, "onnx-cpu") == 0) cpu_at = i;
  }
  depz_engine_list_release(l);
  depz_context_release(ctx);
  CHECK(cuda_at < cpu_at);
}

// engines.json engine_class, by the frozen ids of engine_classes (0 unknown, never renumbered).
static_assert(DEPZ_ENGINE_CLASS_UNKNOWN == 0 && DEPZ_ENGINE_CLASS_CPU == 1 && DEPZ_ENGINE_CLASS_IGPU == 2 &&
              DEPZ_ENGINE_CLASS_NVIDIA == 3);
static_assert(offsetof(depz_engine_info_t, engine_class) + sizeof(depz_engine_class_t) <= sizeof(depz_engine_info_t));

TEST_CASE("engine_class: each engine's class of the contract, an OpenVINO device by its engine's") {
  CHECK(find_engine("onnx-cuda").engine_class == DEPZ_ENGINE_CLASS_NVIDIA);
  CHECK(find_engine("onnx-cpu").engine_class == DEPZ_ENGINE_CLASS_CPU);
  CHECK(find_engine("rknn-npu").engine_class == DEPZ_ENGINE_CLASS_IGPU);
  for (const auto &[slug, klass] : {std::pair<const char *, int32_t>{"tensorrt-fp16", DEPZ_ENGINE_CLASS_NVIDIA},
                                    {"mnn", DEPZ_ENGINE_CLASS_CPU},
                                    {"openvino-GPU", DEPZ_ENGINE_CLASS_IGPU},
                                    {"openvino-GPU.0", DEPZ_ENGINE_CLASS_IGPU}}) {
    const depz_engine_info_t info = find_engine(slug);  // listed where this build has the engine
    if (info.slug[0] != '\0') CHECK(info.engine_class == klass);
    else MESSAGE(slug << ": not listed here, its class not checked");
  }
}

TEST_CASE("engine_class: a caller built before it gets every older field and nothing past its struct_size") {
  depz_context *ctx = nullptr;
  depz_config_t cfg;
  depz_config_init(&cfg);
  REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  depz_engine_list *l = nullptr;
  REQUIRE(depz_describe_engines(ctx, &l) == DEPZ_OK);
  size_t n = 0;
  depz_engine_list_count(l, &n);
  REQUIRE(n > 0);
  for (size_t i = 0; i < n; i++) {
    depz_engine_info_t full{};
    full.struct_size = sizeof full;
    REQUIRE(depz_engine_list_at(l, i, &full) == DEPZ_OK);
    CHECK(full.engine_class >= DEPZ_ENGINE_CLASS_CPU);
    CHECK(full.engine_class <= DEPZ_ENGINE_CLASS_NVIDIA);
    // the older struct ends where engine_class starts; guard bytes fill the rest
    union {
      depz_engine_info_t info;
      unsigned char bytes[sizeof(depz_engine_info_t) + 16];
    } old;
    std::memset(old.bytes, 0xA5, sizeof old.bytes);
    old.info.struct_size = static_cast<uint32_t>(offsetof(depz_engine_info_t, engine_class));
    REQUIRE(depz_engine_list_at(l, i, &old.info) == DEPZ_OK);
    CHECK(old.info.struct_size == offsetof(depz_engine_info_t, engine_class));
    CHECK(std::memcmp(reinterpret_cast<const char *>(&old.info) + sizeof(uint32_t),
                      reinterpret_cast<const char *>(&full) + sizeof(uint32_t),
                      offsetof(depz_engine_info_t, engine_class) - sizeof(uint32_t)) == 0);
    for (size_t b = offsetof(depz_engine_info_t, engine_class); b < sizeof old.bytes; b++)
      CHECK(old.bytes[b] == 0xA5);
  }
  depz_engine_list_release(l);
  depz_context_release(ctx);
}

TEST_CASE("rknn-npu: describing it maps no librknnrt; off a Linux aarch64 host it says the platform") {
  const auto before = mapped("librknnrt");
  for (int i = 0; i < 3; i++) {
    const depz_engine_info_t info = find_engine("rknn-npu");
    REQUIRE(std::string(info.slug) == "rknn-npu");
    CHECK(std::string(info.kind) == "rknn");
    CHECK(std::string(info.device) == "npu");
    CHECK(info.usable == -1);
#if !DEPZ_TEST_WITH_PRIVATE || !defined(__linux__)
    // The rknn plugin is built on Linux only (the closed part's CMakeLists.txt).
    CHECK(std::string(info.unavailable_reason) == "the rknn engine plugin is not part of this SDK build");
#elif !defined(__aarch64__)
    CHECK(info.installed == 0);
    CHECK(info.available == 0);
    CHECK(std::string(info.unavailable_reason).rfind("the rknn pack has no runtime for this platform (", 0) == 0);
#else
    // A board: the image's /usr/lib/librknnrt.so (or nothing); its version read from the file.
    if (info.installed) CHECK(std::string(info.runtime_version).size() > 0);
#endif
  }
  CHECK(mapped("librknnrt") == before);  // nothing of Rockchip's runtime loaded by describing it
#if DEPZ_TEST_WITH_PRIVATE && defined(__linux__) && defined(__aarch64__)
  // The usable level loads it, once: on a supported Rockchip board with the driver it runs.
  depz_engine_info_t p{};
  p.struct_size = sizeof p;
  REQUIRE(depz_engine_probe("rknn-npu", &p) == DEPZ_OK);
  MESSAGE("rknn-npu probe: usable ", p.usable, " ", p.unavailable_reason, " runtime ", p.runtime_version);
  if (p.usable == 1) CHECK(mapped("librknnrt").size() == 1);
  depz_engine_probe("rknn-npu", &p);  // cached: nothing loaded again
  CHECK(mapped("librknnrt").size() <= 1);
#endif
}

TEST_CASE("litert-gpu: describing it maps no LiteRT; off a Linux aarch64 host it says the platform") {
  const auto before = mapped("libLiteRt");
  const depz_engine_info_t info = find_engine("litert-gpu");
  REQUIRE(std::string(info.slug) == "litert-gpu");
  CHECK(std::string(info.kind) == "litert");
  CHECK(info.usable == -1);
#if !DEPZ_TEST_WITH_PRIVATE || !defined(__linux__)
  // The litert plugin is built on Linux and Android arm64 only (the closed part's CMakeLists.txt); elsewhere the
  // platform's own reason may come first (engine_platform_unoffered).
  CHECK(info.available == 0);
#elif !defined(__aarch64__)
  // engines.json engine_platform_unoffered: the platform's reason, not the pack's
  CHECK(info.installed == 0);
  CHECK(info.available == 0);
  CHECK(std::string(info.unavailable_reason).rfind("litert-gpu is offered on linux-aarch64 (", 0) == 0);
#else
  // A board: installed when the litert pack (runtime + accelerator) is.
  if (info.installed) CHECK(std::string(info.runtime_version).size() > 0);
#endif
  CHECK(mapped("libLiteRt") == before);  // nothing of LiteRT loaded by describing it
#if DEPZ_TEST_WITH_PRIVATE && defined(__linux__) && defined(__aarch64__)
  depz_engine_info_t p{};
  p.struct_size = sizeof p;
  REQUIRE(depz_engine_probe("litert-gpu", &p) == DEPZ_OK);
  MESSAGE("litert-gpu probe: usable ", p.usable, " ", p.unavailable_reason, " runtime ", p.runtime_version);
  if (p.usable == 1) {
    CHECK(mapped("libLiteRt.so").size() == 1);
    CHECK(mapped("libLiteRtGpuAccelerator.so").size() == 1);
  }
#endif
}

// input_count and output_count have no status: a listing that fails says so with depz_error_set.
TEST_CASE("a program's own engine that cannot list its inputs or outputs fails with its error") {
  static int listed;  // the runs that got as far as the engine
  listed = 0;
  depz_engine_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.slug = "program-listless";
  vt.open = echo_open;
  vt.input_count = [](void *) -> size_t {
    depz_error_set(DEPZ_E_INVALID_DATA, "no inputs today", "{\"why\": \"in\"}");
    return 0;
  };
  vt.input_at = echo_input;
  vt.output_count = [](void *) -> size_t {
    depz_error_set(DEPZ_E_INVALID_DATA, "no outputs today", nullptr);
    return 0;
  };
  vt.output_at = echo_input;
  vt.run = [](void *, const depz_tensor_t *, size_t, depz_tensor_t *, size_t) -> depz_status {
    listed++;
    return DEPZ_OK;
  };
  vt.close = echo_close;
  const auto message = [] {
    depz_error_t e{};
    e.struct_size = sizeof e;
    depz_last_error(&e);
    return std::string(e.message);
  };
  REQUIRE(depz_engine_register(&vt) == DEPZ_OK);
  depz_engine_session *s = nullptr;
  REQUIRE(depz_engine_open("program-listless", "any", &s) == DEPZ_OK);
  size_t n = 9;
  CHECK(depz_engine_session_input_count(s, &n) == DEPZ_E_INVALID_DATA);
  CHECK(message() == "no inputs today");
  CHECK(n == 0);
  n = 9;
  CHECK(depz_engine_session_output_count(s, &n) == DEPZ_E_INVALID_DATA);
  CHECK(message() == "no outputs today");
  CHECK(n == 0);
  depz_engine_outputs *o = nullptr;
  CHECK(depz_engine_session_run_outputs(s, nullptr, 0, &o) == DEPZ_E_INVALID_DATA);
  CHECK(message() == "no outputs today");
  CHECK(o == nullptr);
  CHECK(listed == 0);
  depz_engine_session_release(s);
  CHECK(depz_engine_unregister("program-listless") == DEPZ_OK);
}

// A shape whose bytes do not fit 64 bits: their product wraps to a small number, so an engine
// that compares it with size_bytes would take the tensor. Refused before any engine sees it.
TEST_CASE("a tensor larger than memory is refused before the engine") {
  static int runs;
  runs = 0;
  depz_engine_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.slug = "program-sizes";
  vt.open = echo_open;
  vt.run = [](void *, const depz_tensor_t *, size_t, depz_tensor_t *, size_t) -> depz_status {
    runs++;
    return DEPZ_OK;
  };
  vt.close = echo_close;
  REQUIRE(depz_engine_register(&vt) == DEPZ_OK);
  depz_engine_session *s = nullptr;
  REQUIRE(depz_engine_open("program-sizes", "any", &s) == DEPZ_OK);
  float bytes[4] = {};
  depz_tensor_t good{};
  good.struct_size = sizeof good;
  good.type = DEPZ_TENSOR_F32;
  good.rank = 1;
  good.shape[0] = 4;
  good.data = bytes;
  good.size_bytes = sizeof bytes;
  depz_tensor_t wraps = good;  // 2^62 floats: 2^64 bytes, 0 in 64 bits
  wraps.rank = 2;
  wraps.shape[0] = wraps.shape[1] = int64_t{1} << 31;
  depz_engine_outputs *o = nullptr;
  CHECK(depz_engine_session_run(s, &wraps, 1, &good, 1) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_session_run(s, &good, 1, &wraps, 1) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_session_bind(s, 0, &wraps, 1, &good, 1) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_session_bind(s, 0, &good, 1, &wraps, 1) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_session_run_bound(s, 0) == DEPZ_E_INVALID_STATE);  // nothing was bound
  CHECK(depz_engine_session_run_outputs(s, &wraps, 1, &o) == DEPZ_E_INVALID_ARGUMENT);
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  CHECK(std::string(e.message) == "a tensor larger than memory");
  CHECK(runs == 0);
  // as large as the check lets through; an empty one, whatever its other dimensions
  wraps.shape[1] = 1;
  CHECK(depz_engine_session_run(s, &wraps, 1, &good, 1) == DEPZ_OK);
  wraps.rank = 3;
  wraps.shape[1] = wraps.shape[0];
  wraps.shape[2] = 0;
  CHECK(depz_engine_session_run(s, &wraps, 1, &good, 1) == DEPZ_OK);
  CHECK(runs == 2);
  depz_engine_session_release(s);
  CHECK(depz_engine_unregister("program-sizes") == DEPZ_OK);
}

TEST_CASE("a program's own engine runs with no pack installed, plainly and through a bound slot") {
  depz_engine_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.slug = "program-echo";
  vt.open = echo_open;
  vt.input_count = echo_count;
  vt.input_at = echo_input;
  vt.run = echo_run;
  vt.close = echo_close;
  REQUIRE(depz_engine_register(&vt) == DEPZ_OK);
  const depz_engine_info_t info = find_engine("program-echo");
  CHECK(info.available == 1);
  CHECK(info.installed == 1);
  CHECK(info.engine_class == DEPZ_ENGINE_CLASS_CPU);  // a slug the contract does not name
  depz_engine_session *s = nullptr;
  REQUIRE(depz_engine_open("program-echo", "any", &s) == DEPZ_OK);
  int32_t slots = 0;
  CHECK(depz_engine_session_parallel_runs(s, &slots) == DEPZ_OK);
  CHECK(slots == 1);
  float in[4] = {1, 2, 3, 4}, out[4] = {};
  depz_tensor_t ti{}, to{};
  ti.struct_size = to.struct_size = sizeof ti;
  ti.type = to.type = DEPZ_TENSOR_F32;
  ti.rank = to.rank = 1;
  ti.shape[0] = to.shape[0] = 4;
  ti.data = in, ti.size_bytes = sizeof in;
  to.data = out, to.size_bytes = sizeof out;
  CHECK(depz_engine_session_run(s, &ti, 1, &to, 1) == DEPZ_OK);
  CHECK(out[2] == 3.0f);
  CHECK(depz_engine_session_run_bound(s, 0) == DEPZ_E_INVALID_STATE);
  CHECK(depz_engine_session_bind(s, 0, &ti, 1, &to, 1) == DEPZ_OK);
  in[0] = 9;
  CHECK(depz_engine_session_run_bound(s, 0) == DEPZ_OK);
  CHECK(out[0] == 9.0f);
  CHECK(depz_engine_session_bind(s, 1, &ti, 1, &to, 1) == DEPZ_E_INVALID_ARGUMENT);
  // An engine that lists no outputs (no output_at): none, and asking for one is refused.
  size_t n_out = 9;
  CHECK(depz_engine_session_output_count(s, &n_out) == DEPZ_OK);
  CHECK(n_out == 0);
  depz_tensor_t o{};
  o.struct_size = sizeof o;
  CHECK(depz_engine_session_output(s, 0, &o) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_session_output_count(nullptr, &n_out) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_session_output_count(s, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_session_output(nullptr, 0, &o) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_session_output(s, 0, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  depz_engine_session_release(s);
  // A vtable of the size before output_count / output_at (struct_size append rule): it opens and runs.
  CHECK(depz_engine_unregister("program-echo") == DEPZ_OK);
  vt.struct_size = offsetof(depz_engine_vtable_t, output_count);
  vt.output_count = [](void *) -> size_t { return 7; };  // beyond struct_size: never read
  REQUIRE(depz_engine_register(&vt) == DEPZ_OK);
  REQUIRE(depz_engine_open("program-echo", "any", &s) == DEPZ_OK);
  CHECK(depz_engine_session_output_count(s, &n_out) == DEPZ_OK);
  CHECK(n_out == 0);
  CHECK(depz_engine_session_run(s, &ti, 1, &to, 1) == DEPZ_OK);
  depz_engine_session_release(s);
  CHECK(depz_engine_unregister("program-echo") == DEPZ_OK);
  // With them: the outputs as the engine lists them; data never handed out.
  vt.struct_size = sizeof vt;
  vt.output_count = echo_count;
  vt.output_at = echo_output;
  REQUIRE(depz_engine_register(&vt) == DEPZ_OK);
  REQUIRE(depz_engine_open("program-echo", "any", &s) == DEPZ_OK);
  CHECK(depz_engine_session_output_count(s, &n_out) == DEPZ_OK);
  CHECK(n_out == 1);
  o.data = in;
  REQUIRE(depz_engine_session_output(s, 0, &o) == DEPZ_OK);
  CHECK(o.type == DEPZ_TENSOR_F32);
  CHECK(o.rank == 1);
  CHECK(o.shape[0] == -1);
  CHECK(o.data == nullptr);
  CHECK(o.size_bytes == 0);
  CHECK(depz_engine_session_output(s, 1, &o) == DEPZ_E_INVALID_ARGUMENT);
  depz_engine_session_release(s);
  // The slugs of the SDK's engines are not a program's to take.
  vt.slug = "onnx-cpu";
  CHECK(depz_engine_register(&vt) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_unregister("program-echo") == DEPZ_OK);
}

// ---- outputs the library allocates (depz_engine_session_run_outputs) ------------------------

// The thread's last error's details, parsed (an empty object when it has none).
json last_details() {
  size_t needed = 0;
  depz_last_error_details(nullptr, 0, &needed);
  std::string buf(needed + 1, '\0');
  if (needed == 0 || depz_last_error_details(buf.data(), buf.size(), &needed) != DEPZ_OK) return json::object();
  return json::parse(buf.c_str(), nullptr, false);
}

depz_tensor_t f32_tensor(float *d, size_t n, std::vector<int64_t> dims) {
  depz_tensor_t t{};
  t.struct_size = sizeof t;
  t.type = DEPZ_TENSOR_F32;
  t.rank = static_cast<int32_t>(dims.size());
  for (size_t i = 0; i < dims.size(); i++) t.shape[i] = dims[i];
  t.data = d;
  t.size_bytes = n * sizeof(float);
  return t;
}

std::vector<int64_t> shape_of(const depz_tensor_t &t) { return std::vector<int64_t>(t.shape, t.shape + t.rank); }

// A program's engine that sizes its output by the data: out = the first round(in[0]) values of
// its input (rank 1, of 4), as the reference's data-sized model; how it asks for its buffers
// is the test's (g_sizing_mode).
int g_sizing_mode = 0;  // 0: as the contract says; 1: asks for output 1 first; 2: asks for none
depz_status sizing_output(void *, size_t i, depz_tensor_t *t) {
  if (i != 0) {
    depz_error_set(DEPZ_E_INVALID_ARGUMENT, "no output of this index", nullptr);
    return DEPZ_E_INVALID_ARGUMENT;
  }
  t->type = DEPZ_TENSOR_F32;
  t->rank = 1;
  t->shape[0] = -1;
  return DEPZ_OK;
}
depz_status sizing_run_outputs(void *, const depz_tensor_t *in, size_t, depz_output_alloc_fn alloc, void *user) {
  if (g_sizing_mode == 2) return DEPZ_OK;
  const auto *x = static_cast<const float *>(in[0].data);
  depz_tensor_t o{};
  o.struct_size = sizeof o;
  o.type = DEPZ_TENSOR_F32;
  o.rank = 1;
  o.shape[0] = static_cast<int64_t>(std::lround(x[0]));
  void *dst = alloc(user, g_sizing_mode == 1 ? 1 : 0, &o);
  if (dst == nullptr) {
    depz_error_t e{};
    e.struct_size = sizeof e;
    depz_last_error(&e);
    return e.code;
  }
  std::memcpy(dst, x, static_cast<size_t>(o.shape[0]) * sizeof(float));
  return DEPZ_OK;
}

TEST_CASE("run_outputs: outputs the library allocates, of the run's shape; of the declared one without the callback") {
  float in[4] = {3, 2, 1, 0};
  const depz_tensor_t ti = f32_tensor(in, 4, {4});
  depz_engine_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.slug = "program-sizing";
  vt.open = echo_open;
  vt.input_count = echo_count;
  vt.input_at = echo_input;
  vt.run = echo_run;
  vt.close = echo_close;
  vt.output_count = echo_count;
  vt.output_at = sizing_output;
  vt.run_outputs = sizing_run_outputs;
  REQUIRE(depz_engine_register(&vt) == DEPZ_OK);
  depz_engine_session *s = nullptr;
  REQUIRE(depz_engine_open("program-sizing", "any", &s) == DEPZ_OK);
  depz_engine_outputs *o = nullptr;
  REQUIRE(depz_engine_session_run_outputs(s, &ti, 1, &o) == DEPZ_OK);
  size_t n = 0;
  CHECK(depz_engine_outputs_count(o, &n) == DEPZ_OK);
  CHECK(n == 1);
  depz_tensor_t t{};
  t.struct_size = sizeof t;
  REQUIRE(depz_engine_outputs_at(o, 0, &t) == DEPZ_OK);
  CHECK(t.type == DEPZ_TENSOR_F32);
  CHECK(shape_of(t) == std::vector<int64_t>{3});
  CHECK(t.size_bytes == 3 * sizeof(float));
  REQUIRE(t.data != nullptr);
  CHECK(std::memcmp(t.data, in, 3 * sizeof(float)) == 0);
  CHECK(depz_engine_outputs_at(o, 1, &t) == DEPZ_E_INVALID_ARGUMENT);
  depz_engine_outputs_release(o);
  // An empty output is the engine's to refuse (the contract); the library hands it out as asked.
  in[0] = 0;
  REQUIRE(depz_engine_session_run_outputs(s, &ti, 1, &o) == DEPZ_OK);
  REQUIRE(depz_engine_outputs_at(o, 0, &t) == DEPZ_OK);
  CHECK(shape_of(t) == std::vector<int64_t>{0});
  CHECK(t.size_bytes == 0);
  depz_engine_outputs_release(o);
  in[0] = 3;
  // An engine that asks out of order, or for fewer outputs than it lists: refused.
  g_sizing_mode = 1;
  o = reinterpret_cast<depz_engine_outputs *>(&n);
  CHECK(depz_engine_session_run_outputs(s, &ti, 1, &o) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(o == nullptr);
  CHECK(last_details().value("output", -1) == 1);
  g_sizing_mode = 2;
  CHECK(depz_engine_session_run_outputs(s, &ti, 1, &o) == DEPZ_E_INTERNAL);
  CHECK(last_details().value("given", -1) == 0);
  g_sizing_mode = 0;
  // NULL arguments.
  CHECK(depz_engine_session_run_outputs(s, &ti, 1, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_session_run_outputs(nullptr, &ti, 1, &o) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_session_run_outputs(s, nullptr, 1, &o) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_outputs_count(nullptr, &n) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_outputs_at(nullptr, 0, &t) == DEPZ_E_INVALID_ARGUMENT);
  depz_engine_outputs_release(nullptr);
  depz_engine_session_release(s);
  CHECK(depz_engine_unregister("program-sizing") == DEPZ_OK);

  // Without run_outputs: buffers of the declared shapes, then run - an output of a free
  // dimension cannot have one (not_implemented), nor can an engine that lists no outputs.
  vt.slug = "program-echo-static";
  vt.run_outputs = nullptr;
  vt.output_at = echo_output;  // [-1]
  REQUIRE(depz_engine_register(&vt) == DEPZ_OK);
  REQUIRE(depz_engine_open("program-echo-static", "any", &s) == DEPZ_OK);
  CHECK(depz_engine_session_run_outputs(s, &ti, 1, &o) == DEPZ_E_NOT_IMPLEMENTED);
  depz_engine_session_release(s);
  CHECK(depz_engine_unregister("program-echo-static") == DEPZ_OK);
  vt.output_at = echo_input;  // [4]
  REQUIRE(depz_engine_register(&vt) == DEPZ_OK);
  REQUIRE(depz_engine_open("program-echo-static", "any", &s) == DEPZ_OK);
  REQUIRE(depz_engine_session_run_outputs(s, &ti, 1, &o) == DEPZ_OK);
  REQUIRE(depz_engine_outputs_at(o, 0, &t) == DEPZ_OK);
  CHECK(shape_of(t) == std::vector<int64_t>{4});
  CHECK(std::memcmp(t.data, in, sizeof in) == 0);
  // a caller of an older depz_tensor_t gets the fields its struct_size covers
  depz_tensor_t older{};
  older.struct_size = static_cast<uint32_t>(offsetof(depz_tensor_t, data));
  older.data = in;
  REQUIRE(depz_engine_outputs_at(o, 0, &older) == DEPZ_OK);
  CHECK(older.data == in);
  CHECK(older.rank == 1);
  depz_engine_outputs_release(o);
  depz_engine_session_release(s);
  CHECK(depz_engine_unregister("program-echo-static") == DEPZ_OK);
  // A vtable of the size before run_outputs (struct_size append rule): the field is never read.
  vt.struct_size = offsetof(depz_engine_vtable_t, run_outputs);
  vt.run_outputs = sizing_run_outputs;
  REQUIRE(depz_engine_register(&vt) == DEPZ_OK);
  REQUIRE(depz_engine_open("program-echo-static", "any", &s) == DEPZ_OK);
  REQUIRE(depz_engine_session_run_outputs(s, &ti, 1, &o) == DEPZ_OK);
  REQUIRE(depz_engine_outputs_at(o, 0, &t) == DEPZ_OK);
  CHECK(shape_of(t) == std::vector<int64_t>{4});  // run's, not sizing_run_outputs' [3]
  depz_engine_outputs_release(o);
  depz_engine_session_release(s);
  CHECK(depz_engine_unregister("program-echo-static") == DEPZ_OK);
  vt.struct_size = sizeof vt;
  vt.output_count = nullptr;
  vt.output_at = nullptr;
  vt.run_outputs = nullptr;
  REQUIRE(depz_engine_register(&vt) == DEPZ_OK);
  REQUIRE(depz_engine_open("program-echo-static", "any", &s) == DEPZ_OK);
  CHECK(depz_engine_session_run_outputs(s, &ti, 1, &o) == DEPZ_E_NOT_IMPLEMENTED);
  depz_engine_session_release(s);
  CHECK(depz_engine_unregister("program-echo-static") == DEPZ_OK);
}

#if DEPZ_TEST_WITH_PRIVATE
// contracts/engines/dynamic_output/ (tools/native/make_dynamic_output_vectors.py) on an SDK
// engine: the declared [1, 3, 8, -1]; the run's [1, 3, 8, 3] as the reference's; an empty output
// is internal with the shapes in the details; the session goes on.
void check_dynamic_output(const char *engine, const char *options) {
  INFO(engine);
  const fs::path dir = contracts_dir() / "engines" / "dynamic_output";
  const json doc = json::parse(std::ifstream(dir / "vectors.json"));
  auto read_f32 = [&](const std::string &file) {
    std::ifstream f(dir / file, std::ios::binary);
    std::vector<char> b((std::istreambuf_iterator<char>(f)), {});
    std::vector<float> v(b.size() / 4);
    std::memcpy(v.data(), b.data(), v.size() * 4);
    return v;
  };
  const std::string model = (dir / "model.onnx").string();
  depz_engine_session *s = nullptr;
  REQUIRE_MESSAGE(depz_engine_open_with_options(engine, model.c_str(), options, &s) == DEPZ_OK, last_message());
  depz_tensor_t decl{};
  decl.struct_size = sizeof decl;
  REQUIRE(depz_engine_session_output(s, 0, &decl) == DEPZ_OK);
  CHECK(json(shape_of(decl)) == doc.at("model").at("declared"));
  std::vector<float> sized = read_f32("sized.f32"), zeros = read_f32("zeros.f32");
  const depz_tensor_t in_sized = f32_tensor(sized.data(), sized.size(), {1, 3, 8, 8});
  const depz_tensor_t in_zeros = f32_tensor(zeros.data(), zeros.size(), {1, 3, 8, 8});
  const json &ref = doc.at("runs").at(engine);
  for (int pass = 0; pass < 2; pass++) {  // the session goes on after the empty output
    depz_engine_outputs *o = nullptr;
    REQUIRE_MESSAGE(depz_engine_session_run_outputs(s, &in_sized, 1, &o) == DEPZ_OK, last_message());
    depz_tensor_t t{};
    t.struct_size = sizeof t;
    REQUIRE(depz_engine_outputs_at(o, 0, &t) == DEPZ_OK);
    CHECK(json(shape_of(t)) == ref.at("sized").at("shape"));
    const std::vector<float> want = read_f32(ref.at("sized").at("file").get<std::string>());
    REQUIRE(t.size_bytes == want.size() * 4);
    CHECK(std::memcmp(t.data, want.data(), t.size_bytes) == 0);
    depz_engine_outputs_release(o);
    if (pass == 1) break;
    o = nullptr;
    CHECK(depz_engine_session_run_outputs(s, &in_zeros, 1, &o) == DEPZ_E_INTERNAL);
    CHECK(o == nullptr);
    CHECK(std::string(last_message()).find("empty") != std::string::npos);
    const json d = last_details();
    const json &err = ref.at("zeros").at("error");
    CHECK(err.at("code") == "internal");
    CHECK(d.at("shape") == err.at("details").at("shape"));
    CHECK(d.at("declared") == err.at("details").at("declared"));
    CHECK(d.at("shape") == json({1, 3, 8, 0}));
    CHECK(d.at("declared") == json({1, 3, 8, -1}));
  }
  depz_engine_session_release(s);
}
#endif

TEST_CASE("an unknown engine slug: the contract's code (error_cases make_engine_unknown), nothing opened") {
  // the contract's case; a build of the open tree alone has no contracts/: the case as it is there
  std::string slug = "nosuch-cpu", code = "invalid_argument";
  const char *env = std::getenv("DEPZ_CONTRACTS_DIR");
  const fs::path dir = env && *env ? fs::path(env) : contracts_dir();
  if (std::ifstream in(dir / "sdk" / "error_cases.json"); in.good()) {
    const json doc = json::parse(in);
    const json *c = nullptr;
    for (const json &k : doc.at("cases"))
      if (k.at("id") == "make_engine_unknown") c = &k;
    REQUIRE(c != nullptr);
    slug = c->at("args").at(0).get<std::string>();
    code = c->at("code").get<std::string>();
  } else {
    MESSAGE("no contracts/ here: the case make_engine_unknown as written in error_cases.json");
  }
  depz_engine_session *s = reinterpret_cast<depz_engine_session *>(&s);  // must come back NULL
  const depz_status st = depz_engine_open(slug.c_str(), "model.onnx", &s);
  CHECK(std::string(depz_status_name(st)) == code);
  CHECK(s == nullptr);
  CHECK(depz_engine_open_with_options(slug.c_str(), "model.onnx", "{}", &s) == st);
  CHECK(s == nullptr);
}

TEST_CASE("the fetcher's C functions: list, and an unknown pack") {
  const fs::path dir = g_home / "engines-list";
  depz_engines_options_t o;
  depz_engines_options_init(&o);
  const std::string d = dir.string();
  o.engines_dir = d.c_str();
  size_t needed = 0;
  CHECK(depz_engines_list(&o, nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT);
  std::string buf(needed, '\0');
  REQUIRE(depz_engines_list(&o, buf.data(), buf.size(), &needed) == DEPZ_OK);
  const json j = json::parse(buf.c_str());
  CHECK(j.at("packs").at(0).at("name") == "cpu");
  CHECK(j.at("packs").at(0).at("installed") == false);
  CHECK(j.at("packs").at(0).at("download_size") == kWheelSize);
#if defined(__linux__) && defined(__x86_64__)
  // The CUDA 12 packs: onnxruntime-gpu alone (the system's CUDA), or with NVIDIA's CUDA 12 and
  // cuDNN 9 wheels, whose licence must be accepted first (checked before any download).
  REQUIRE(j.at("packs").size() >= 3);
  CHECK(j.at("packs").at(1).at("name") == "cuda12");
  CHECK(j.at("packs").at(1).at("download_size") == 276971796);
  CHECK(j.at("packs").at(2).at("name") == "cuda12-bundled");
  CHECK(j.at("packs").at(2).at("download_size") == 1976751468);
  CHECK(depz_engines_install(&o, "cuda12-bundled", nullptr, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  const bool nothing_downloaded = !fs::exists(dir / "_downloads") || fs::is_empty(dir / "_downloads");
  CHECK(nothing_downloaded);
#endif
  // The rknn pack: Rockchip's librknnrt for Linux aarch64 only, its licence to be accepted.
  json rknn;
  for (const auto &p : j.at("packs"))
    if (p.at("name") == "rknn") rknn = p;
  REQUIRE(rknn.is_object());
#if defined(__linux__) && defined(__aarch64__)
  CHECK(rknn.at("offered") == true);
  CHECK(rknn.at("download_size") == 8189368);
  CHECK(rknn.at("components").at(0).at("licence_acceptance") == true);
#else
  CHECK(rknn.at("offered") == false);
#endif
  CHECK(depz_engines_install(&o, "rknn", nullptr, nullptr) != DEPZ_OK);  // not here, or the licence not accepted
  // mnn: listed; on Linux aarch64 bundled with the SDK (nothing to download), not
  // offered on x86-64 and macOS (no plugin there)
  json mnn;
  for (const auto &p : j.at("packs"))
    if (p.at("name") == "mnn") mnn = p;
  REQUIRE(mnn.is_object());
#if defined(__aarch64__) && defined(__linux__)
  CHECK(mnn.at("offered") == true);
  CHECK(mnn.at("components").at(0).at("source") == "bundled");
  CHECK(mnn.at("download_size") == 0);
#else
  CHECK(mnn.at("offered") == false);
#endif
  CHECK(depz_engines_install(&o, "no-such-pack", nullptr, nullptr) == DEPZ_E_NOT_FOUND);
}

#if DEPZ_TEST_WITH_PRIVATE
TEST_CASE("onnx-cpu: the cpu pack installed, described (nothing loaded), probed (one runtime), run") {
  std::string why;
  if (!have_wheel(&why)) {
    MESSAGE("skipped: " << why);
    return;
  }
  const fs::path contracts = contracts_dir() / "engines" / "onnx_cpu";
  if (!fs::exists(contracts / "model.onnx")) {
    MESSAGE("skipped: contracts not found (" << contracts.string() << ")");
    return;
  }
  const fs::path engines = g_home / "engines-cpu";
  const std::string e = engines.string();
  depz_engines_options_t o;
  depz_engines_options_init(&o);
  o.engines_dir = e.c_str();
  o.index_mirror = DEPZ_WHEEL_DIR;
  // verify counts the runtimes the SDK brings itself too (Linux aarch64: MNN): the pack adds one file to them
  size_t bundled = 0, checked = 0;
  CHECK(depz_engines_verify(&o, &bundled) == DEPZ_OK);
  REQUIRE_MESSAGE(depz_engines_install(&o, "cpu", nullptr, nullptr) == DEPZ_OK, last_message());
  CHECK(depz_engines_verify(&o, &checked) == DEPZ_OK);
  CHECK(checked == bundled + 1);
  REQUIRE(depz_engine_add_search_path(e.c_str()) == DEPZ_OK);

  // Installed: the version read from the file; no ONNX Runtime mapped.
  depz_engine_info_t info = find_engine("onnx-cpu");
  CHECK(info.installed == 1);
  CHECK(info.usable == -1);
  CHECK(info.available == 1);
  CHECK(std::string(info.runtime_version) == "1.26.0");
  CHECK(mapped("libonnxruntime").empty());
  // Usable: loaded once, by its absolute path in the engines directory.
  info.struct_size = sizeof info;
  REQUIRE(depz_engine_probe("onnx-cpu", &info) == DEPZ_OK);
  CHECK_MESSAGE(info.usable == 1, info.unavailable_reason);
  CHECK(std::string(info.runtime_version) == "1.26.0");
  CHECK(info.untested == 0);
  const auto ort = mapped("libonnxruntime");
  REQUIRE(ort.size() == 1);
  // canonical: macOS's temporary folder /var/... is /private/var/... in dyld's list
  CHECK(fs::weakly_canonical(*ort.begin()).string().rfind(fs::weakly_canonical(e).string(), 0) == 0);

  // The parity of its outputs is the parity harness's (engines-onnx-cpu); here: it runs.
  const std::string model = (contracts / "model.onnx").string();
  depz_engine_session *s = nullptr;
  REQUIRE_MESSAGE(depz_engine_open("onnx-cpu", model.c_str(), &s) == DEPZ_OK, last_message());
  size_t n_in = 0;
  depz_engine_session_input_count(s, &n_in);
  CHECK(n_in == 2);
  depz_tensor_t shape{};
  shape.struct_size = sizeof shape;
  REQUIRE(depz_engine_session_input(s, 1, &shape) == DEPZ_OK);
  CHECK(shape.type == DEPZ_TENSOR_F32);
  CHECK(shape.rank == 4);
  CHECK(shape.shape[1] == 3);
  CHECK(shape.shape[3] == 48);
  std::vector<float> left(3 * 32 * 48, 0.5f), right(3 * 32 * 48, 0.25f), disp(32 * 48, NAN), logits(10, NAN);
  auto t4 = [](float *d, size_t n, std::vector<int64_t> dims) {
    depz_tensor_t t{};
    t.struct_size = sizeof t;
    t.type = DEPZ_TENSOR_F32;
    t.rank = static_cast<int32_t>(dims.size());
    for (size_t i = 0; i < dims.size(); i++) t.shape[i] = dims[i];
    t.data = d;
    t.size_bytes = n * 4;
    return t;
  };
  depz_tensor_t in[2] = {t4(left.data(), left.size(), {1, 3, 32, 48}), t4(right.data(), right.size(), {1, 3, 32, 48})};
  depz_tensor_t out[2] = {t4(disp.data(), disp.size(), {1, 1, 32, 48}), t4(logits.data(), logits.size(), {1, 10})};
  REQUIRE_MESSAGE(depz_engine_session_run(s, in, 2, out, 2) == DEPZ_OK, last_message());
  double sum = 0;
  for (float v : logits) sum += v;
  CHECK(std::fabs(sum - 1.0) < 1e-5);  // a softmax
  for (float v : disp) CHECK(std::isfinite(v));
  // A buffer smaller than the shape is refused, not written past.
  out[1].size_bytes = 8;
  CHECK(depz_engine_session_run(s, in, 2, out, 2) == DEPZ_E_INVALID_ARGUMENT);
  out[1].size_bytes = logits.size() * 4;
  // The outputs, in declared order.
  size_t n_out = 0;
  depz_engine_session_output_count(s, &n_out);
  CHECK(n_out == 2);
  REQUIRE(depz_engine_session_output(s, 1, &shape) == DEPZ_OK);
  CHECK(shape.rank == 2);
  CHECK(shape.shape[1] == 10);
  CHECK(depz_engine_session_output(s, 2, &shape) == DEPZ_E_INVALID_ARGUMENT);
  const std::vector<float> all_logits = logits;
  depz_engine_session_release(s);
  // output_name: the session has that one output, the same values (the reference's OnnxEngine).
  REQUIRE_MESSAGE(depz_engine_open_with_options("onnx-cpu", model.c_str(), "{\"output_name\": \"logits\"}", &s) ==
                      DEPZ_OK,
                  last_message());
  depz_engine_session_output_count(s, &n_out);
  CHECK(n_out == 1);
  REQUIRE(depz_engine_session_output(s, 0, &shape) == DEPZ_OK);
  CHECK(shape.shape[1] == 10);
  std::fill(logits.begin(), logits.end(), NAN);
  REQUIRE_MESSAGE(depz_engine_session_run(s, in, 2, &out[1], 1) == DEPZ_OK, last_message());
  CHECK(logits == all_logits);
  CHECK(depz_engine_session_run(s, in, 2, out, 2) == DEPZ_E_INVALID_ARGUMENT);
  depz_engine_session_release(s);
  // A wrong option is refused; an output the model does not have is not_found.
  depz_engine_session *bad = nullptr;
  CHECK(depz_engine_open_with_options("onnx-cpu", model.c_str(), "{\"threads\": 3}", &bad) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_open_with_options("onnx-cpu", model.c_str(), "{\"output_name\": \"depth\"}", &bad) ==
        DEPZ_E_NOT_FOUND);
  CHECK(depz_engine_open_with_options("onnx-cpu", model.c_str(), "{\"input_shape\": [1, 3]}", &bad) ==
        DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_open_with_options("onnx-cpu", model.c_str(), "{\"input_shape\": [1, 3, 0, 48]}", &bad) ==
        DEPZ_E_INVALID_ARGUMENT);
  // An output whose last dimension comes from the data (ONNX Runtime allocates it).
  check_dynamic_output("onnx-cpu", "{}");
  CHECK(mapped("libonnxruntime").size() == 1);

  // onnx-coreml (engines.json provider_options): the same pack and runtime; usable only where the
  // build has CoreML - the macOS wheels the cpu pack pins - else unavailable with the reason.
  depz_engine_info_t coreml = find_engine("onnx-coreml");
  CHECK(coreml.installed == 1);
#if !defined(__APPLE__)
  CHECK(coreml.available == 0);  // known before any probe: the default rule never takes it here
  CHECK(coreml.usable == -1);
  // the reference's describe_engines text already at the describe level (registry._unavailable_reason)
  CHECK(std::string(coreml.unavailable_reason) == "ONNX Runtime is installed but does not offer onnx-coreml on this host");
  // and the reference's list_engines() (available, not hidden) leaves it out: what a client lists
  CHECK(available_slugs().count("onnx-coreml") == 0);
  CHECK(available_slugs().count("onnx-cpu") == 1);
#endif
  coreml.struct_size = sizeof coreml;
  REQUIRE(depz_engine_probe("onnx-coreml", &coreml) == DEPZ_OK);
#if defined(__APPLE__)
  CHECK_MESSAGE(coreml.usable == 1, coreml.unavailable_reason);
  // The toy model is not CoreML's whole (ONNX Runtime 1.24+, the only ones onnx-coreml takes:
  // F-mac-07): the placement rule refuses the open, with ONNX Runtime's node-level words - no
  // silent fallback to the CPU (the reference's test_engine_list_host accepts the same refusal).
  s = nullptr;
  CHECK(depz_engine_open("onnx-coreml", model.c_str(), &s) == DEPZ_E_ENGINE_WRONG_DEVICE);
  CHECK(s == nullptr);  // no session
  const std::string refused = last_message();
  CHECK_MESSAGE(refused.find("CoreMLExecutionProvider does not run the whole model") != std::string::npos, refused);
  CHECK_MESSAGE(refused.find("assigned to the default CPU EP") != std::string::npos, refused);
  // A model CoreML runs whole (contracts/engines/onnx_coreml/, tools/native/make_engine_vectors_coreml.py:
  // convolutions only): onnx-coreml opens it and computes onnx-cpu's output - the reference's in
  // the vectors and this run's own - within tolerance.coreml (the golden REPRODUCTION).
  {
    const fs::path whole = contracts_dir() / "engines" / "onnx_coreml";
    const json vec = json::parse(std::ifstream(whole / "vectors.json"));
    const std::string whole_model = (whole / vec.at("model").at("file").get<std::string>()).string();
    auto f32 = [&](const json &port) {
      std::ifstream in(whole / port.at("file").get<std::string>(), std::ios::binary);
      const std::string b((std::istreambuf_iterator<char>(in)), {});
      std::vector<float> v(b.size() / 4);
      std::memcpy(v.data(), b.data(), v.size() * 4);
      return v;
    };
    const json &port = vec.at("outputs").at(0);
    std::vector<float> wl = f32(vec.at("inputs").at(0)), wr = f32(vec.at("inputs").at(1));
    const std::vector<float> want = f32(port);
    REQUIRE(want.size() == 32 * 48);
    REQUIRE(wl.size() == 3 * 32 * 48);
    depz_tensor_t win[2] = {t4(wl.data(), wl.size(), {1, 3, 32, 48}), t4(wr.data(), wr.size(), {1, 3, 32, 48})};
    auto run_whole = [&](const char *slug) {
      std::vector<float> got(want.size(), NAN);
      depz_engine_session *ws = nullptr;
      REQUIRE_MESSAGE(depz_engine_open(slug, whole_model.c_str(), &ws) == DEPZ_OK, (std::string(slug) + ": " + last_message()));
      depz_tensor_t wout = t4(got.data(), got.size(), {1, 1, 32, 48});
      CHECK_MESSAGE(depz_engine_session_run(ws, win, 2, &wout, 1) == DEPZ_OK, (std::string(slug) + ": " + last_message()));
      depz_engine_session_release(ws);
      return got;
    };
    const std::vector<float> on_coreml = run_whole("onnx-coreml"), on_cpu = run_whole("onnx-cpu");
    const double rtol = vec.at("tolerance").at("coreml").at("rtol"), atol = vec.at("tolerance").at("coreml").at("atol");
    double to_ref = 0, to_cpu = 0, spread = 0;
    size_t off = 0;
    for (size_t i = 0; i < want.size(); i++) {
      const double c = on_coreml[i], w = want[i], p = on_cpu[i];
      const bool finite = std::isfinite(c) && std::isfinite(p);
      if (!finite || std::fabs(c - w) > atol + rtol * std::fabs(w) || std::fabs(c - p) > atol + rtol * std::fabs(p)) off++;
      if (finite) {
        to_ref = std::max(to_ref, std::fabs(c - w));
        to_cpu = std::max(to_cpu, std::fabs(c - p));
      }
      spread = std::max(spread, std::fabs(w - static_cast<double>(want[0])));
    }
    CHECK(spread > 0.01);  // the vectors are not a constant
    std::ostringstream diff;
    diff << off << " elements outside rtol = atol = " << atol << "; max |diff| to the reference " << to_ref
         << ", to onnx-cpu " << to_cpu;
    CHECK_MESSAGE(off == 0, diff.str());
    MESSAGE("onnx-coreml on the whole-CoreML model: max |diff| to the reference " << to_ref << ", to onnx-cpu " << to_cpu);
  }
#else
  CHECK(coreml.usable == 0);
  // the reference's text (its describe_engines: registry._unavailable_reason)
  CHECK(std::string(coreml.unavailable_reason) == "ONNX Runtime is installed but does not offer onnx-coreml on this host");
  CHECK(depz_engine_open("onnx-coreml", model.c_str(), &bad) == DEPZ_E_UNAVAILABLE);
#endif
  CHECK(mapped("libonnxruntime").size() == 1);  // one runtime for both engines
}

TEST_CASE("openvino: the pack installed, described with no vendor library mapped, probed, run; non-Intel GPUs refused") {
  if (DEPZ_UNDER_ASAN) {
    MESSAGE("skipped: " << kOpenvinoUnderAsan);
    return;
  }
  std::string why;
  if (!have_ov_wheel(&why)) {
    MESSAGE("skipped: " << why);
    return;
  }
  const fs::path contracts = contracts_dir() / "engines" / "openvino";
  const fs::path engines = g_home / "engines-openvino";
  const std::string e = engines.string();
  depz_engines_options_t o;
  depz_engines_options_init(&o);
  o.engines_dir = e.c_str();
  o.index_mirror = DEPZ_WHEEL_DIR;
  REQUIRE_MESSAGE(depz_engines_install(&o, "openvino", nullptr, nullptr) == DEPZ_OK, last_message());
  // Only the pruned set: the IR and ONNX frontends, no paddle / tensorflow / pytorch / jax, no AUTO / HETERO.
  size_t files = 0;
  for (const auto &f : fs::recursive_directory_iterator(engines / "_runtimes")) {
    const std::string n = f.path().filename().string();
    if (n.rfind("libopenvino", 0) != 0) continue;
    files++;
    CHECK_MESSAGE((n.find("frontend") == std::string::npos || n.find("_ir_") != std::string::npos ||
                   n.find("_onnx_") != std::string::npos), n);
    CHECK_MESSAGE(n.find("auto") == std::string::npos, n);
    CHECK_MESSAGE(n.find("hetero") == std::string::npos, n);
  }
#if defined(__aarch64__)
  CHECK(files == 5);  // core, c, the arm cpu plugin, ir and onnx frontends (no GPU / NPU plugin)
#else
  CHECK(files == 7);  // core, c, cpu / gpu / npu plugins, ir and onnx frontends
#endif
  REQUIRE(depz_engine_add_search_path(e.c_str()) == DEPZ_OK);

  // The counting test: describe (each engine, and the whole list) maps no vendor library;
  // the version comes from libopenvino's file.
  REQUIRE(openvino_mapped().empty());
  for (const char *slug : {"openvino-GPU", "openvino-NPU", "openvino-CPU"}) {
    INFO(slug);
    depz_engine_info_t info = find_engine(slug);
    CHECK(info.installed == 1);
    CHECK(info.usable == -1);
    CHECK(std::string(info.runtime_version) == "2026.2.1");
    // linux-aarch64 is marked untested in the manifest (engines.json)
    CHECK(info.untested == (std::string(kOvWheel).find("aarch64") != std::string::npos ? 1 : 0));
    CHECK(openvino_mapped().size() == 0);
  }
  const depz_engine_info_t cpu = find_engine("openvino-CPU");
  CHECK(cpu.available == 1);
  const depz_engine_info_t gpu = find_engine("openvino-GPU");
  if (!intel_render_node()) {
    CHECK(gpu.available == 0);
    CHECK(std::string(gpu.unavailable_reason).find("no Intel GPU") != std::string::npos);
  }
  CHECK(openvino_mapped().empty());
  // An Intel GPU without its OpenCL driver (the ICD loader's folder of vendors empty): the
  // reason names the driver, still from files only.
  if (intel_render_node()) {
    const fs::path no_icd = g_home / "no-icd";
    fs::create_directories(no_icd);
    setenv("OCL_ICD_VENDORS", no_icd.c_str(), 1);
    const depz_engine_info_t g = find_engine("openvino-GPU");
    unsetenv("OCL_ICD_VENDORS");
    CHECK(g.installed == 1);
    CHECK(g.available == 0);
    CHECK(std::string(g.unavailable_reason).find("OpenCL driver") != std::string::npos);
    CHECK(std::string(g.unavailable_reason).find("intel-opencl-icd") != std::string::npos);
    CHECK(openvino_mapped().empty());
  }

  // Usable: loaded once, from the engines directory.
  depz_engine_info_t info{};
  info.struct_size = sizeof info;
  REQUIRE(depz_engine_probe("openvino-CPU", &info) == DEPZ_OK);
  REQUIRE_MESSAGE(info.usable == 1, info.unavailable_reason);
  CHECK(std::string(info.runtime_version) == "2026.2.1");
  for (const char *lib : {"libopenvino.so.2621", "libopenvino_c.so.2621", "libtbb.so.12"}) {
    const auto m = mapped(lib);
    INFO(lib);
    REQUIRE(m.size() == 1);
    CHECK(fs::weakly_canonical(*m.begin()).string().rfind(fs::weakly_canonical(e).string(), 0) == 0);
  }
  // Every OpenVINO GPU: usable, or refused with a reason (a GPU that is not Intel's: never offered).
  for (const char *slug : {"openvino-GPU", "openvino-GPU.0", "openvino-GPU.1", "openvino-GPU.2", "openvino-NPU"}) {
    depz_engine_info_t g{};
    g.struct_size = sizeof g;
    REQUIRE(depz_engine_probe(slug, &g) == DEPZ_OK);
    MESSAGE(std::string(slug) << ": usable " << g.usable << " " << g.unavailable_reason);
    CHECK((g.usable == 1 || std::string(g.unavailable_reason).size() > 0));
    if (g.usable == 0) CHECK(g.available == 0);
  }

  // A session: the inputs' shapes; a wrong option and a wrong buffer refused.
  const std::string model = (contracts / "model.onnx").string();
  depz_engine_session *bad = nullptr;
  CHECK(depz_engine_open_with_options("openvino-CPU", model.c_str(), "{\"threads\": 3}", &bad) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_open_with_options("openvino-CPU", model.c_str(), "{\"precision\": \"int8\"}", &bad) ==
        DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_engine_open_with_options("openvino-CPU", "/no/such/model.onnx", "{}", &bad) == DEPZ_E_NOT_FOUND);
  CHECK(depz_engine_open_with_options("openvino-CPU", model.c_str(), "{\"input_shape\": [1, 3]}", &bad) ==
        DEPZ_E_INVALID_ARGUMENT);
  depz_engine_session *s = nullptr;
  REQUIRE_MESSAGE(depz_engine_open_with_options("openvino-CPU", model.c_str(), "{\"precision\": \"fp32\", \"max_concurrent_runs\": 3}", &s) ==
                      DEPZ_OK,
                  last_message());
  int32_t slots = 0;
  depz_engine_session_parallel_runs(s, &slots);
  CHECK(slots == 3);
  size_t n_in = 0;
  depz_engine_session_input_count(s, &n_in);
  CHECK(n_in == 2);
  depz_tensor_t shape{};
  shape.struct_size = sizeof shape;
  REQUIRE(depz_engine_session_input(s, 0, &shape) == DEPZ_OK);
  CHECK(shape.type == DEPZ_TENSOR_F32);
  CHECK(shape.rank == 4);
  CHECK(shape.shape[2] == 32);
  CHECK(shape.shape[3] == 48);
  std::vector<float> left(3 * 32 * 48, 0.5f), right(3 * 32 * 48, 0.25f), disp(32 * 48, NAN), logits(10, NAN);
  auto t4 = [](float *d, size_t n, std::vector<int64_t> dims) {
    depz_tensor_t t{};
    t.struct_size = sizeof t;
    t.type = DEPZ_TENSOR_F32;
    t.rank = static_cast<int32_t>(dims.size());
    for (size_t i = 0; i < dims.size(); i++) t.shape[i] = dims[i];
    t.data = d;
    t.size_bytes = n * 4;
    return t;
  };
  depz_tensor_t in[2] = {t4(left.data(), left.size(), {1, 3, 32, 48}), t4(right.data(), right.size(), {1, 3, 32, 48})};
  depz_tensor_t out[2] = {t4(disp.data(), disp.size(), {1, 1, 32, 48}), t4(logits.data(), logits.size(), {1, 10})};
  REQUIRE_MESSAGE(depz_engine_session_run(s, in, 2, out, 2) == DEPZ_OK, last_message());
  double sum = 0;
  for (float v : logits) sum += v;
  CHECK(std::fabs(sum - 1.0) < 1e-5);
  for (float v : disp) CHECK(std::isfinite(v));
  out[1].size_bytes = 8;
  CHECK(depz_engine_session_run(s, in, 2, out, 2) == DEPZ_E_INVALID_ARGUMENT);
  out[1].size_bytes = logits.size() * 4;
  out[0].shape[3] = 47;
  CHECK(depz_engine_session_run(s, in, 2, out, 2) == DEPZ_E_INVALID_ARGUMENT);
  out[0].shape[3] = 48;
  size_t n_out = 0;
  depz_engine_session_output_count(s, &n_out);
  CHECK(n_out == 2);
  REQUIRE(depz_engine_session_output(s, 0, &shape) == DEPZ_OK);
  CHECK(shape.rank == 4);
  CHECK(shape.shape[3] == 48);
  const std::vector<float> all_disp = disp;
  depz_engine_session_release(s);
  // output_name: that one output (the second of the file here), set by its own port index.
  REQUIRE_MESSAGE(depz_engine_open_with_options("openvino-CPU", model.c_str(),
                                                "{\"precision\": \"fp32\", \"output_name\": \"logits\"}", &s) == DEPZ_OK,
                  last_message());
  depz_engine_session_output_count(s, &n_out);
  CHECK(n_out == 1);
  std::fill(logits.begin(), logits.end(), NAN);
  REQUIRE_MESSAGE(depz_engine_session_run(s, in, 2, &out[1], 1) == DEPZ_OK, last_message());
  sum = 0;
  for (float v : logits) sum += v;
  CHECK(std::fabs(sum - 1.0) < 1e-5);
  depz_engine_session_release(s);
  // fp32 as the run above: the CPU's default precision is bf16 on a processor with AMX / AVX-512 BF16
  REQUIRE(depz_engine_open_with_options("openvino-CPU", model.c_str(),
                                        "{\"precision\": \"fp32\", \"output_name\": \"disparity\"}", &s) == DEPZ_OK);
  std::fill(disp.begin(), disp.end(), NAN);
  REQUIRE(depz_engine_session_bind(s, 0, in, 2, &out[0], 1) == DEPZ_OK);
  REQUIRE(depz_engine_session_run_bound(s, 0) == DEPZ_OK);
  CHECK(disp == all_disp);
  depz_engine_session_release(s);
  CHECK(depz_engine_open_with_options("openvino-CPU", model.c_str(), "{\"output_name\": \"depth\"}", &bad) ==
        DEPZ_E_NOT_FOUND);
  // Pinned to another size (input_shape): the compiled shapes follow.
  REQUIRE_MESSAGE(depz_engine_open_with_options("openvino-CPU", model.c_str(), "{\"input_shape\": [1, 3, 64, 96]}", &s) ==
                      DEPZ_OK,
                  last_message());
  REQUIRE(depz_engine_session_input(s, 1, &shape) == DEPZ_OK);
  CHECK(shape.shape[2] == 64);
  CHECK(shape.shape[3] == 96);
  depz_engine_session_release(s);

  // A file OpenVINO cannot read, a model its CPU plugin cannot compile (a u1 input: "Input
  // image format u1 is not supported yet"): unavailable, with the facts - the engine, the
  // device, the model, OpenVINO's first line (the reference's
  // test_openvino_failures_carry_codes_and_facts; porting.md "The session is the reference's").
  const fs::path broken = g_home / "ov-broken";
  fs::create_directories(broken);
  { std::ofstream(broken / "model.onnx", std::ios::binary) << "x"; }
  { std::ofstream(broken / "u1.xml", std::ios::binary) << R"(<?xml version="1.0"?>
<net name="u1" version="11">
 <layers>
  <layer id="0" name="x" type="Parameter" version="opset1">
   <data shape="1,3,8,8" element_type="u1" />
   <output><port id="0" precision="BIN" names="x"><dim>1</dim><dim>3</dim><dim>8</dim><dim>8</dim></port></output>
  </layer>
  <layer id="1" name="Convert_2" type="Convert" version="opset1">
   <data destination_type="f32" />
   <input><port id="0" precision="BIN"><dim>1</dim><dim>3</dim><dim>8</dim><dim>8</dim></port></input>
   <output><port id="1" precision="FP32" names="out"><dim>1</dim><dim>3</dim><dim>8</dim><dim>8</dim></port></output>
  </layer>
  <layer id="2" name="Result_3" type="Result" version="opset1" output_names="out">
   <input><port id="0" precision="FP32"><dim>1</dim><dim>3</dim><dim>8</dim><dim>8</dim></port></input>
  </layer>
 </layers>
 <edges>
  <edge from-layer="0" from-port="0" to-layer="1" to-port="0" />
  <edge from-layer="1" from-port="1" to-layer="2" to-port="0" />
 </edges>
</net>
)"; }
  { std::ofstream(broken / "u1.bin", std::ios::binary); }
  for (const auto &[file, what] : {std::pair<const char *, const char *>{"model.onnx", "read"}, {"u1.xml", "compile"}}) {
    INFO(file);
    const std::string path = (broken / file).string();
    bad = nullptr;
    REQUIRE(depz_engine_open_with_options("openvino-CPU", path.c_str(), "{\"precision\": \"fp32\", \"do_models_cache\": false}",
                                          &bad) == DEPZ_E_UNAVAILABLE);
    CHECK(bad == nullptr);
    const std::string msg = last_message();
    CHECK(msg == std::string("OpenVINO could not ") + what + " " + file + " for CPU");
    const json d = last_details();
    CHECK(d.value("engine", "") == "openvino-CPU");
    CHECK(d.value("device", "") == "CPU");
    CHECK(d.value("model", "") == path);
    const std::string runtime = d.value("runtime_message", "");
    CHECK_MESSAGE(runtime.rfind("Exception from", 0) == 0, runtime);
    CHECK(runtime.find('\n') == std::string::npos);
    if (std::string(what) == "compile") CHECK(d.value("precision", "") == "fp32");
  }
  // run_outputs of the static model: the plain run's outputs, in the library's buffers.
  REQUIRE(depz_engine_open_with_options("openvino-CPU", model.c_str(), "{\"precision\": \"fp32\"}", &s) == DEPZ_OK);
  {
    depz_engine_outputs *outs = nullptr;
    REQUIRE_MESSAGE(depz_engine_session_run_outputs(s, in, 2, &outs) == DEPZ_OK, last_message());
    size_t n = 0;
    depz_engine_outputs_count(outs, &n);
    CHECK(n == 2);
    depz_tensor_t t{};
    t.struct_size = sizeof t;
    REQUIRE(depz_engine_outputs_at(outs, 0, &t) == DEPZ_OK);
    CHECK(shape_of(t) == std::vector<int64_t>{1, 1, 32, 48});
    REQUIRE(t.size_bytes == all_disp.size() * 4);
    CHECK(std::memcmp(t.data, all_disp.data(), t.size_bytes) == 0);
    depz_engine_outputs_release(outs);
  }
  depz_engine_session_release(s);
  // An output whose last dimension comes from the data: the partial shape (-1); no caller buffer
  // takes it (run and bind refuse one), run_outputs gives the run's shape.
  // fp32: OpenVINO's own default on an ARM processor is FP16 (contracts/models/compat.json).
  check_dynamic_output("openvino-CPU", "{\"do_models_cache\": false, \"precision\": \"fp32\"}");
  {
    const fs::path dyn = contracts_dir() / "engines" / "dynamic_output";
    REQUIRE(depz_engine_open_with_options("openvino-CPU", (dyn / "model.onnx").string().c_str(), "{}", &s) == DEPZ_OK);
    std::vector<float> x(3 * 8 * 8, 1.0f), y(3 * 8 * 1, NAN);
    const depz_tensor_t tx = f32_tensor(x.data(), x.size(), {1, 3, 8, 8});
    depz_tensor_t ty = f32_tensor(y.data(), y.size(), {1, 3, 8, 1});
    CHECK(depz_engine_session_run(s, &tx, 1, &ty, 1) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(std::string(last_message()).find("depz_engine_session_run_outputs") != std::string::npos);
    CHECK(depz_engine_session_bind(s, 0, &tx, 1, &ty, 1) == DEPZ_E_INVALID_ARGUMENT);
    depz_engine_session_release(s);
  }
  CHECK(mapped("libopenvino.so.2621").size() == 1);
}

#if defined(__linux__)
// The calling thread's alternate signal stack (its ss_sp; nullptr: none).
void *signal_stack_now() {
  stack_t s{};
  if (sigaltstack(nullptr, &s) != 0 || (s.ss_flags & SS_DISABLE)) return nullptr;
  return s.ss_sp;
}

// An alternate signal stack of the calling thread's own (as CPython's faulthandler gives the
// main thread); the memory stays for the process.
void *own_signal_stack() {
  const size_t size = std::max<size_t>(1 << 16, static_cast<size_t>(SIGSTKSZ));
  void *p = std::malloc(size);
  stack_t ss{};
  ss.ss_sp = p;
  ss.ss_size = size;
  ss.ss_flags = 0;
  return sigaltstack(&ss, nullptr) == 0 ? p : nullptr;
}

volatile sig_atomic_t g_sigterm_handled = 0;
void on_sigterm(int) { g_sigterm_handled = 1; }

// The child of "openvino: a program still handles its signals": exit 0 when every case kept
// the threads' own stacks and the SIGTERM reached its handler (a stack left freed or not the
// program's: exit status 1, or the process ends with SIGSEGV).
int ov_signal_child(const char *engines_dir) {
  void *mine = own_signal_stack();
  if (mine == nullptr) return 2;
  struct sigaction sa{};
  sa.sa_handler = on_sigterm;
  sa.sa_flags = SA_ONSTACK;  // as CPython installs its handlers
  sigemptyset(&sa.sa_mask);
  if (sigaction(SIGTERM, &sa, nullptr) != 0) return 2;
  if (depz_engine_add_search_path(engines_dir) != DEPZ_OK) return 2;
  const std::string model = (contracts_dir() / "engines" / "openvino" / "model.onnx").string();
  int bad = 0;
  auto expect = [&](bool ok, const char *what) {
    if (!ok) {
      std::fprintf(stderr, "ov_signal_child: %s\n", what);
      bad = 1;
    }
  };
  auto open = [&]() {
    depz_engine_session *s = nullptr;
    if (depz_engine_open_with_options("openvino-CPU", model.c_str(), "{\"do_models_cache\": false}", &s) != DEPZ_OK) {
      std::fprintf(stderr, "ov_signal_child: open: %s\n", last_message().c_str());
      std::exit(2);
    }
    return s;
  };
  // two engines, the first released first
  depz_engine_session *a = open();
  depz_engine_session *b = open();
  expect(signal_stack_now() == mine, "a compile left OpenVINO's stack on the thread");
  depz_engine_session_release(a);
  depz_engine_session_release(b);
  expect(signal_stack_now() == mine, "two engines released: the main thread's stack is not its own");
  // shut down on another thread
  depz_engine_session *c = open();
  std::thread([c] { depz_engine_session_release(c); }).join();
  expect(signal_stack_now() == mine, "an engine released on another thread: the main thread's stack is not its own");
  // opened on a thread with a stack of its own, released on the main thread
  depz_engine_session *d = nullptr;
  bool kept = false;
  std::thread([&] {
    void *its = own_signal_stack();
    depz_engine_session *s = nullptr;
    if (depz_engine_open_with_options("openvino-CPU", model.c_str(), "{\"do_models_cache\": false}", &s) == DEPZ_OK)
      d = s;
    kept = its != nullptr && signal_stack_now() == its;
  }).join();
  expect(d != nullptr, "an engine opened on another thread");
  expect(kept, "an engine opened on another thread: that thread's stack is not its own");
  if (d) depz_engine_session_release(d);
  expect(signal_stack_now() == mine, "the main thread's signal stack is not its own any more");
  raise(SIGTERM);  // to this thread (OpenVINO's threads could take a process signal): handled before raise returns
  expect(g_sigterm_handled == 1, "the SIGTERM did not reach its handler");
  return bad;
}

TEST_CASE("openvino: a program still handles its signals after engines were opened and released") {
  if (DEPZ_UNDER_ASAN) {
    MESSAGE("skipped: " << kOpenvinoUnderAsan);
    return;
  }
  std::string why;
  if (!have_ov_wheel(&why)) {
    MESSAGE("skipped: " << why);
    return;
  }
  const fs::path engines = g_home / "engines-openvino-signal";
  const std::string e = engines.string();
  depz_engines_options_t o;
  depz_engines_options_init(&o);
  o.engines_dir = e.c_str();
  o.index_mirror = DEPZ_WHEEL_DIR;
  REQUIRE_MESSAGE(depz_engines_install(&o, "openvino", nullptr, nullptr) == DEPZ_OK, last_message());
  std::fflush(nullptr);
  const pid_t pid = fork();
  if (pid == 0) {
    setenv("DEPZ_TEST_OV_SIGNAL", e.c_str(), 1);
    execl(self_exe().c_str(), "engines_api_tests", static_cast<char *>(nullptr));
    _exit(127);
  }
  int status = 0;
  waitpid(pid, &status, 0);
  INFO("status " << status << (WIFSIGNALED(status) ? " (signal " + std::to_string(WTERMSIG(status)) + ")" : ""));
  CHECK(WIFEXITED(status));
  CHECK(WEXITSTATUS(status) == 0);
}
#endif  // __linux__

#if defined(__linux__)
// Linux only for now: it finds libdepz in /proc/self/maps and names the copy with Linux's pinned
// file name; the portable form (dladdr, the platform's pinned name) comes with
// n/engines-portable-tests (0.3.1).
// Run in a fresh process (exec of this program, DEPZ_TEST_NOT_ORT set): a process with no
// ONNX Runtime loaded yet and no engines directory but the one made here.
int not_ort_child(const fs::path &dir) {
  fs::create_directories(dir);
  // The pinned file's name over a library that is not ONNX Runtime (libdepz itself): its
  // version comes from the name (no VERS_ definition), the plugin then finds no OrtGetApiBase.
  std::string self;
  for (const auto &p : mapped("libdepz.so")) self = p;
  fs::copy_file(self, dir / "libonnxruntime.so.1.26.0", fs::copy_options::overwrite_existing);
  depz_engine_add_search_path(dir.string().c_str());
  depz_engine_info_t info{};
  info.struct_size = sizeof info;
  depz_engine_probe("onnx-cpu", &info);
  const bool ok = info.installed == 1 && info.usable == 0 &&
                  std::string(info.unavailable_reason).find("OrtGetApiBase") != std::string::npos;
  if (!ok) std::fprintf(stderr, "installed %d usable %d reason %s\n", info.installed, info.usable, info.unavailable_reason);
  return ok ? 0 : 1;
}

TEST_CASE("onnx-cpu: a runtime that is not ONNX Runtime is installed but not usable, with the reason") {
  std::fflush(nullptr);
  const pid_t pid = fork();
  if (pid == 0) {
    setenv("DEPZ_TEST_NOT_ORT", (g_home / "not-ort").c_str(), 1);
    execl(self_exe().c_str(), "engines_api_tests", static_cast<char *>(nullptr));
    _exit(127);
  }
  int status = 0;
  waitpid(pid, &status, 0);
  CHECK(WIFEXITED(status));
  CHECK(WEXITSTATUS(status) == 0);
}

// One engine's description through a context's describe_engines, without doctest's
// assertions (a child process runs outside a test case).
depz_engine_info_t describe_slug(const char *slug) {
  depz_engine_info_t found{};
  depz_context *ctx = nullptr;
  depz_config_t cfg;
  depz_config_init(&cfg);
  if (depz_context_create(&cfg, &ctx) != DEPZ_OK) return found;
  depz_engine_list *l = nullptr;
  if (depz_describe_engines(ctx, &l) == DEPZ_OK) {
    size_t n = 0;
    depz_engine_list_count(l, &n);
    for (size_t i = 0; i < n; i++) {
      depz_engine_info_t info{};
      info.struct_size = sizeof info;
      depz_engine_list_at(l, i, &info);
      if (std::strcmp(info.slug, slug) == 0) found = info;
    }
    depz_engine_list_release(l);
  }
  depz_context_release(ctx);
  return found;
}

// The installed ONNX Runtime library of the cpu pack in `dir` (its record's "library") and its
// component folder (the one with the install's record, component ort-cpu).
std::string read_all(const fs::path &p);
std::pair<fs::path, fs::path> installed_ort(const fs::path &dir) {
  std::error_code ec;
  for (const auto &d : fs::directory_iterator(dir / "_runtimes", ec)) {
    const json rec = json::parse(read_all(d.path() / ".depz-component.json"), nullptr, false);
    if (!rec.is_discarded() && rec.is_object() && rec.value("name", "") == "ort-cpu" && rec.contains("library"))
      return {d.path() / rec.at("library").get<std::string>(), d.path()};
  }
  return {};
}

std::string read_all(const fs::path &p) {
  std::ifstream in(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), {});
}

// Writes `bytes` over `p` and gives it the modification time `t`.
void overwrite(const fs::path &p, const std::string &bytes, fs::file_time_type t) {
  {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  }
  fs::last_write_time(p, t);
}

// F-arm-pi5-01. Run in a fresh process (exec of this program, DEPZ_TEST_DAMAGED_RUNTIME set to
// "<dir>:<how>") on the cpu pack installed in <dir>:
//   "cut"   its ONNX Runtime cut to 4 KiB (dlopen of it died with SIGBUS),
//   "wrong" another file of the same size under its name (a copy made later: a new mtime).
// Described and opened it is unavailable, "runtime damaged" with the install that repairs it, and
// nothing is mapped; the install makes it again (available, its sha256 the record's).
// The hash is computed once per (size, mtime), also across processes (the folder's
// .depz-verified.json, which the install writes for what it unpacked), shown by a replacement
// that keeps both - the cache's key:
//   "cache-write" installs (the record written, its stamps and sha256), describes it, then puts
//                 other bytes of the same size and the same mtime in its place;
//   "cache-hit"   (the next process) describes it installed: the record served, no rehash;
//   "cache-gone"  (the next) without the record: hashed again, "runtime damaged"; then repaired.
int damaged_runtime_child(const std::string &arg) {
  const fs::path dir = arg.substr(0, arg.rfind(':'));
  const std::string how = arg.substr(arg.rfind(':') + 1);
  auto fail = [](const std::string &what) {
    std::fprintf(stderr, "damaged runtime: %s\n", what.c_str());
    return 1;
  };
  const std::string e = dir.string();
  depz_engines_options_t o;
  depz_engines_options_init(&o);
  o.engines_dir = e.c_str();
  o.index_mirror = DEPZ_WHEEL_DIR;
  if (how != "cache-hit" && how != "cache-gone" && depz_engines_install(&o, "cpu", nullptr, nullptr) != DEPZ_OK)
    return fail("install: " + last_message());
  const std::pair<fs::path, fs::path> found = installed_ort(dir);
  const fs::path lib = found.first, comp = found.second;
  if (lib.empty() || comp.empty()) return fail("no libonnxruntime under _runtimes");
  const fs::path sidecar = comp / ".depz-verified.json";
  if (depz_engine_add_search_path(e.c_str()) != DEPZ_OK) return fail("add_search_path");
  auto is_damaged = [](const depz_engine_info_t &info) {
    const std::string reason = info.unavailable_reason;
    return info.available == 0 && info.installed == 0 &&
           reason.rfind("runtime damaged (cut short or replaced since its install): depz engines install cpu "
                        "installs it again - libonnxruntime", 0) == 0;
  };
  auto repaired = [&]() {
    if (depz_engines_install(&o, "cpu", nullptr, nullptr) != DEPZ_OK) return fail("reinstall: " + last_message());
    if (fs::file_size(lib) < 65536) return fail("not repaired");
    const depz_engine_info_t again = describe_slug("onnx-cpu");
    if (again.available != 1) return fail(std::string("repaired not available: ") + again.unavailable_reason);
    size_t checked = 0;
    if (depz_engines_verify(&o, &checked) != DEPZ_OK) return fail("verify after the repair");  // the record's sha256
    return 0;
  };
  if (how == "cache-hit") {
    const depz_engine_info_t info = describe_slug("onnx-cpu");
    if (info.installed != 1 || std::string(info.unavailable_reason).find("runtime damaged") != std::string::npos)
      return fail(std::string("rehashed: ") + info.unavailable_reason);
    return 0;
  }
  if (how == "cache-gone") {
    std::error_code ec;
    if (!fs::remove(sidecar, ec)) return fail("no .depz-verified.json to remove");
    if (!is_damaged(describe_slug("onnx-cpu"))) return fail("not hashed again without the record");
    return repaired();
  }
  const std::string good = read_all(lib);
  const auto t0 = fs::last_write_time(lib);
  {  // the install recorded what it unpacked: its size, mtime (ns since the Unix epoch) and sha256
    const json side = json::parse(read_all(sidecar), nullptr, false);
    const json rec = json::parse(read_all(comp / ".depz-component.json"), nullptr, false);
    const std::string rel = fs::relative(lib, comp).generic_string();
    if (side.is_discarded() || rec.is_discarded() || !side.contains(rel) ||
        side.at(rel).value("size", uintmax_t{0}) != good.size() ||
        side.at(rel).value("sha256", std::string()) != rec.at("files").value(rel, std::string("?")))
      return fail("no .depz-verified.json entry for " + rel + ": " + read_all(sidecar));
    struct stat st{};
    if (::stat(lib.c_str(), &st) != 0 ||
        side.at(rel).value("mtime_ns", int64_t{0}) != int64_t{st.st_mtim.tv_sec} * 1000000000LL + st.st_mtim.tv_nsec)
      return fail("the record's mtime_ns is not the file's: " + read_all(sidecar));
  }
  {  // intact: described available (the record served, nothing loaded)
    const depz_engine_info_t info = describe_slug("onnx-cpu");
    if (info.available != 1) return fail(std::string("intact not available: ") + info.unavailable_reason);
  }
  std::string other(good.rbegin(), good.rend());  // the same size, other bytes
  if (how == "cache-write") {
    overwrite(lib, other, t0);  // and the same mtime
    return 0;
  }
  if (how == "cut") {
    overwrite(lib, good.substr(0, 4096), t0 + std::chrono::seconds(1));
  } else {
    overwrite(lib, other, t0 + std::chrono::seconds(1));
  }
  const depz_engine_info_t info = describe_slug("onnx-cpu");
  if (!is_damaged(info))
    return fail("described: available " + std::to_string(info.available) + " installed " +
                std::to_string(info.installed) + " reason " + info.unavailable_reason);
  depz_engine_info_t probed{};
  probed.struct_size = sizeof probed;
  if (depz_engine_probe("onnx-cpu", &probed) != DEPZ_OK || probed.usable != 0) return fail("probe: usable");
  const fs::path model = contracts_dir() / "engines" / "onnx_cpu" / "model.onnx";
  depz_engine_session *s = nullptr;
  if (depz_engine_open("onnx-cpu", model.string().c_str(), &s) != DEPZ_E_UNAVAILABLE) return fail("open not unavailable");
  const json d = last_details();
  if (d.value("reason", "") != "runtime damaged" || d.value("install", "") != "depz engines install cpu" ||
      d.value("engine", "") != "onnx-cpu" || !d.contains("files"))
    return fail("open details " + d.dump());
  if (!mapped("libonnxruntime").empty()) return fail("a damaged runtime was mapped");
  return repaired();
}

int run_damaged_child(const fs::path &dir, const std::string &how) {
  std::fflush(nullptr);
  const std::string arg = dir.string() + ":" + how;
  const pid_t pid = fork();
  if (pid == 0) {
    setenv("DEPZ_TEST_DAMAGED_RUNTIME", arg.c_str(), 1);
    execl(self_exe().c_str(), "engines_api_tests", static_cast<char *>(nullptr));
    _exit(127);
  }
  int status = 0;
  waitpid(pid, &status, 0);
  return status;
}

TEST_CASE("onnx-cpu: a damaged runtime (cut short, another file of its size) is unavailable, never loaded; the install repairs it") {
  std::string why;
  if (!have_wheel(&why)) {
    MESSAGE("skipped: " << why);
    return;
  }
  for (const char *how : {"cut", "wrong"}) {
    CAPTURE(std::string(how));
    const int status = run_damaged_child(g_home / (std::string("damaged-") + how), how);
    INFO("status " << status << (WIFSIGNALED(status) ? " (signal " + std::to_string(WTERMSIG(status)) + ")" : ""));
    CHECK(WIFEXITED(status));
    CHECK(WEXITSTATUS(status) == 0);
  }
}

TEST_CASE("onnx-cpu: a runtime's hash is computed once per size and mtime, also by the next process") {
  std::string why;
  if (!have_wheel(&why)) {
    MESSAGE("skipped: " << why);
    return;
  }
  const fs::path dir = g_home / "damaged-cache";
  for (const char *how : {"cache-write", "cache-hit", "cache-gone"}) {
    CAPTURE(std::string(how));
    const int status = run_damaged_child(dir, how);
    INFO("status " << status << (WIFSIGNALED(status) ? " (signal " + std::to_string(WTERMSIG(status)) + ")" : ""));
    REQUIRE(WIFEXITED(status));
    REQUIRE(WEXITSTATUS(status) == 0);
  }
}
#endif  // __linux__
#endif

#if DEPZ_TEST_WITH_MNN
// Every vendor library an engine could map: none may be mapped by describe.
size_t vendor_libraries_mapped(std::string *which) {
  size_t n = 0;
  for (const char *lib : {"libMNN", "libonnxruntime", "librknnrt", "libopenvino", "libnvinfer", "libcudart",
                          "libcublas", "libcudnn", "libtbb"}) {
    for (const auto &p : mapped(lib)) {
      n++;
      *which += p + " ";
    }
  }
  return n;
}

// find_engine without doctest's assertions (the child runs outside a test case).
depz_engine_info_t describe_one(const char *slug) {
  depz_engine_info_t found{};
  depz_context *ctx = nullptr;
  depz_config_t cfg;
  depz_config_init(&cfg);
  if (depz_context_create(&cfg, &ctx) != DEPZ_OK) return found;
  depz_engine_list *l = nullptr;
  if (depz_describe_engines(ctx, &l) == DEPZ_OK) {
    size_t n = 0;
    depz_engine_list_count(l, &n);
    for (size_t i = 0; i < n; i++) {
      depz_engine_info_t info{};
      info.struct_size = sizeof info;
      depz_engine_list_at(l, i, &info);
      if (std::strcmp(info.slug, slug) == 0) found = info;
    }
    depz_engine_list_release(l);
  }
  depz_context_release(ctx);
  return found;
}

// Run in a fresh process (exec of this program, DEPZ_TEST_MNN set): nothing of an engine
// is loaded yet; the engines directory is the one made here.
int mnn_child(const fs::path &dir) {
  auto check = [](bool ok, const std::string &what) {
    if (!ok) std::fprintf(stderr, "mnn: %s\n", what.c_str());
    return ok;
  };
  bool ok = true;
  std::string which;
  depz_engine_info_t info = describe_one("mnn");
  ok &= check(std::strcmp(info.slug, "mnn") == 0, "mnn is not listed");
#if !defined(__aarch64__)
  // No component here (no mnn pack for this platform): not installed, the reason says so.
  ok &= check(info.installed == 0 && info.available == 0, "installed without a component");
  ok &= check(std::string(info.unavailable_reason).rfind("the mnn pack has no runtime for this platform (", 0) == 0,
              std::string("reason: ") + info.unavailable_reason);
#endif
  // Described, nothing of it loaded (on aarch64 the bundled runtime is described as installed).
  const size_t at_describe = vendor_libraries_mapped(&which);
  ok &= check(at_describe == 0 && mapped("libdepz_engine_mnn").empty(), "mapped: " + which);

  std::string skip, error;
  if (!depz_test::put_mnn_component(dir, &skip, &error)) {
    if (!skip.empty()) {
      std::printf("skipped: %s\n", skip.c_str());
      return ok ? 77 : 1;
    }
    std::fprintf(stderr, "mnn: %s\n", error.c_str());
    return 1;
  }
  depz_engine_add_search_path(dir.string().c_str());
#if defined(__linux__)
  if (const char *threads = std::getenv("DEPZ_TEST_MNN_THREADS")) {  // the threads this many start
    auto tasks = [] {
      return static_cast<long>(std::distance(fs::directory_iterator("/proc/self/task"), fs::directory_iterator()));
    };
    info.struct_size = sizeof info;
    if (!check(depz_engine_probe("mnn", &info) == DEPZ_OK, "probe: " + depz_test::mnn_last_error())) return 1;
    const long before = tasks();
    depz_engine_session *t = nullptr;
    const std::string options = std::string("{\"cpus\": \"all\", \"num_threads\": ") + threads + "}";
    const std::string file = (contracts_dir() / "engines" / "mnn" / "model.mnn").string();
    if (!check(depz_engine_open_with_options("mnn", file.c_str(), options.c_str(), &t) == DEPZ_OK,
               "open: " + depz_test::mnn_last_error()))
      return 1;
    std::printf("%ld\n", tasks() - before);
    depz_engine_session_release(t);
    return ok ? 0 : 1;
  }
#endif
  // Installed: described, its version read from the record; still nothing of it loaded.
  info = describe_one("mnn");
  ok &= check(info.installed == 1 && info.usable == -1 && info.available == 1,
              std::string("describe: ") + info.unavailable_reason);
  ok &= check(std::string(info.runtime_version) == "3.6.2", std::string("version ") + info.runtime_version);
  which.clear();
  const size_t described = vendor_libraries_mapped(&which);
  ok &= check(described == 0, "describe mapped: " + which);
  ok &= check(mapped("libdepz_engine_mnn").empty(), "describe loaded the mnn plugin");
  // Usable: one libMNN, the component's, then the plugin.
  // (each call before its message: the order of a function's arguments is unspecified)
  info.struct_size = sizeof info;
  const depz_status probed = depz_engine_probe("mnn", &info);
  ok &= check(probed == DEPZ_OK && info.usable == 1, std::string("probe: ") + info.unavailable_reason);
  ok &= check(info.usable == 1 || info.unavailable_reason[0] != '\0', "probe: not usable, and no reason");
  ok &= check(std::string(info.runtime_version) == "3.6.2", std::string("probe version ") + info.runtime_version);
  const auto mnn = mapped("libMNN");
#if defined(__aarch64__)
  // the bundled one, beside the plugins: <plugins>/mnn-3.6.2/libMNN.so
  const bool from_component = mnn.size() == 1 && mnn.begin()->find("/depz-engines/mnn-3.6.2/libMNN.so") != std::string::npos;
#else
  const bool from_component = mnn.size() == 1 && mnn.begin()->rfind(dir.string(), 0) == 0;
#endif
  ok &= check(from_component, "libMNN mapped " + std::to_string(mnn.size()) + (mnn.empty() ? "" : ": " + *mnn.begin()));
  ok &= check(mapped("libdepz_engine_mnn").size() == 1, "the plugin is not loaded after the probe");
  which.clear();
  const size_t after_probe = vendor_libraries_mapped(&which);
  ok &= check(after_probe == 1, "probe mapped: " + which);
  // It runs the prebuilt model (the parity is the harness's: engines-mnn).
  const std::string model = (contracts_dir() / "engines" / "mnn" / "model.mnn").string();
  depz_engine_session *s = nullptr;
  const depz_status opened = depz_engine_open_with_options("mnn", model.c_str(), "{\"num_threads\": 2}", &s);
  if (!check(opened == DEPZ_OK, "open: " + depz_test::mnn_last_error())) return 1;
  size_t n_in = 0;
  depz_engine_session_input_count(s, &n_in);
  depz_tensor_t shape{};
  shape.struct_size = sizeof shape;
  depz_engine_session_input(s, 0, &shape);
  ok &= check(n_in == 2 && shape.rank == 4 && shape.shape[1] == 3 && shape.shape[2] == -1 && shape.shape[3] == -1,
              "the free-size inputs");
  std::vector<float> left(3 * 32 * 48, 0.5f), right(3 * 32 * 48, 0.25f), disp(32 * 48, NAN), logits(10, NAN);
  auto t4 = [](float *d, size_t n, std::vector<int64_t> dims) {
    depz_tensor_t t{};
    t.struct_size = sizeof t;
    t.type = DEPZ_TENSOR_F32;
    t.rank = static_cast<int32_t>(dims.size());
    for (size_t i = 0; i < dims.size(); i++) t.shape[i] = dims[i];
    t.data = d;
    t.size_bytes = n * 4;
    return t;
  };
  depz_tensor_t in[2] = {t4(left.data(), left.size(), {1, 3, 32, 48}), t4(right.data(), right.size(), {1, 3, 32, 48})};
  depz_tensor_t out[2] = {t4(disp.data(), disp.size(), {1, 1, 32, 48}), t4(logits.data(), logits.size(), {1, 10})};
  const depz_status ran = depz_engine_session_run(s, in, 2, out, 2);
  ok &= check(ran == DEPZ_OK, "run: " + depz_test::mnn_last_error());
  double sum = 0;
  for (float v : logits) sum += v;
  ok &= check(std::fabs(sum - 1.0) < 1e-5, "logits are not a softmax");
  // A buffer smaller than the shape, a wrong option, an ONNX file: refused.
  out[1].size_bytes = 8;
  ok &= check(depz_engine_session_run(s, in, 2, out, 2) == DEPZ_E_INVALID_ARGUMENT, "a short buffer was taken");
  out[1].size_bytes = logits.size() * 4;
  // The outputs: two, float32, their shape known only after a run (rank 0).
  size_t n_out = 0;
  depz_engine_session_output_count(s, &n_out);
  depz_tensor_t oshape{};
  oshape.struct_size = sizeof oshape;
  ok &= check(n_out == 2 && depz_engine_session_output(s, 1, &oshape) == DEPZ_OK && oshape.rank == 0 &&
                  oshape.type == DEPZ_TENSOR_F32,
              "the outputs");
  const std::vector<float> all_logits = logits;
  // run_outputs: every mnn output's shape is the run's (rank 0 declared); the library's buffers
  // get the plain run's shapes and values.
  {
    depz_engine_outputs *o = nullptr;
    const depz_status st = depz_engine_session_run_outputs(s, in, 2, &o);
    ok &= check(st == DEPZ_OK, "run_outputs: " + depz_test::mnn_last_error());
    size_t n = 0;
    if (st == DEPZ_OK) depz_engine_outputs_count(o, &n);
    ok &= check(n == 2, "run_outputs: " + std::to_string(n) + " outputs");
    if (n == 2) {
      depz_tensor_t d{}, l{};
      d.struct_size = l.struct_size = sizeof d;
      depz_engine_outputs_at(o, 0, &d);
      depz_engine_outputs_at(o, 1, &l);
      ok &= check(d.rank == 4 && d.shape[0] == 1 && d.shape[1] == 1 && d.shape[2] == 32 && d.shape[3] == 48 &&
                      d.size_bytes == disp.size() * 4 && std::memcmp(d.data, disp.data(), d.size_bytes) == 0,
                  "run_outputs: the disparity");
      ok &= check(l.rank == 2 && l.shape[1] == 10 && l.size_bytes == logits.size() * 4 &&
                      std::memcmp(l.data, logits.data(), l.size_bytes) == 0,
                  "run_outputs: the logits");
    }
    depz_engine_outputs_release(o);
  }
  depz_engine_session_release(s);
  depz_engine_session *bad = nullptr;
  // output_name: that one output, the same values.
  ok &= check(depz_engine_open_with_options("mnn", model.c_str(), "{\"output_name\": \"logits\"}", &s) == DEPZ_OK,
              "open with output_name: " + depz_test::mnn_last_error());
  if (s != nullptr) {
    depz_engine_session_output_count(s, &n_out);
    std::fill(logits.begin(), logits.end(), NAN);
    ok &= check(n_out == 1 && depz_engine_session_run(s, in, 2, &out[1], 1) == DEPZ_OK && logits == all_logits,
                "the named output");
    depz_engine_session_release(s);
  }
  ok &= check(depz_engine_open_with_options("mnn", model.c_str(), "{\"output_name\": \"depth\"}", &bad) ==
                  DEPZ_E_NOT_FOUND,
              "an output the model does not have was taken");
  ok &= check(depz_engine_open_with_options("mnn", model.c_str(), "{\"cpus\": \"fast\"}", &bad) ==
                  DEPZ_E_INVALID_ARGUMENT,
              "a wrong cpus was taken");
  ok &= check(depz_engine_open_with_options("mnn", model.c_str(), "{\"max_concurrent_runs\": 1}", &bad) ==
                  DEPZ_E_INVALID_ARGUMENT,
              "an onnx option was taken");
  // device: "cpu" only (engines.json options of mnn; the GPU is a later value)
  s = nullptr;
  ok &= check(depz_engine_open_with_options("mnn", model.c_str(), "{\"device\": \"cpu\"}", &s) == DEPZ_OK,
              "open with device cpu: " + depz_test::mnn_last_error());
  if (s != nullptr) depz_engine_session_release(s);
  for (const char *opt : {"{\"device\": \"gpu\"}", "{\"device\": \"CPU\"}", "{\"device\": 1}"})
    ok &= check(depz_engine_open_with_options("mnn", model.c_str(), opt, &bad) == DEPZ_E_INVALID_ARGUMENT,
                std::string("a wrong device was taken: ") + opt);
  // the former name is no engine
  ok &= check(depz_engine_open_with_options("mnn-cpu", model.c_str(), "{}", &bad) != DEPZ_OK,
              "mnn-cpu opened an engine");
  const std::string onnx = (contracts_dir() / "engines" / "mnn" / "model.onnx").string();
  ok &= check(depz_engine_open("mnn", onnx.c_str(), &bad) == DEPZ_E_UNAVAILABLE, "an ONNX file was taken");
  ok &= check(mapped("libMNN").size() == 1, "a second libMNN");
  return ok ? 0 : 1;
}

// This program run again as a fresh process with DEPZ_TEST_MNN (and the variable given): its exit
// status, and all it wrote to its stdout.
int run_mnn_child(const fs::path &dir, const char *threads, std::string *output) {
  const fs::path file = g_home / "mnn-stdout.txt";
  std::fflush(nullptr);
  const pid_t pid = fork();
  if (pid == 0) {
    setenv("DEPZ_TEST_MNN", dir.c_str(), 1);
    if (threads != nullptr) setenv("DEPZ_TEST_MNN_THREADS", threads, 1);
    if (std::freopen(file.c_str(), "w", stdout) == nullptr) _exit(126);
    execl(self_exe().c_str(), "engines_api_tests", static_cast<char *>(nullptr));
    _exit(127);
  }
  int status = 0;
  waitpid(pid, &status, 0);
  std::ostringstream text;
  text << std::ifstream(file).rdbuf();
  *output = text.str();
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

TEST_CASE("mnn: describe maps no vendor library and not the plugin; the probe maps one libMNN; it runs") {
  std::string output;
  const int code = run_mnn_child(g_home / "engines-mnn", nullptr, &output);
  if (code == 77) {
    MESSAGE("the mnn component is not available here: " << output);
    return;
  }
  CHECK(code == 0);
  // MNN writes to stdout when it makes a runtime: none of it reaches the program's (a program
  // whose stdout is data keeps it whole).
  CHECK(output == "");
}

#if defined(__linux__)
TEST_CASE("mnn: more than four threads are honoured: 8 start six more than 2, each in a process of its own") {
  // MNN's pool is the process's, sized by the first runtime made; a default one has four threads.
  long tasks[2] = {0, 0};
  const char *threads[2] = {"2", "8"};
  for (int i = 0; i < 2; i++) {
    std::string output;
    const int code = run_mnn_child(g_home / (std::string("engines-mnn-") + threads[i]), threads[i], &output);
    if (code == 77) {
      MESSAGE("the mnn component is not available here: " << output);
      return;
    }
    REQUIRE(code == 0);
    tasks[i] = std::stol(output);
  }
  CHECK(tasks[1] - tasks[0] == 6);
}
#endif
#endif

// Last (doctest runs in file order: after the cases above installed their packs into this process):
// the listing and a create take one availability path. An engine listed usable opens (its
// contract model); one its probe refuses (a device, a driver - never "not installed") is listed
// as not usable with that reason, and is not opened.
// The client's mismatch it rules out: listed available, then the create said "engine pack not
// installed" (lead, rc2).
TEST_CASE("listed usable => created; refused by its probe => listed not usable, with the reason") {
  auto message = [] {
    depz_error_t e{};
    e.struct_size = sizeof e;
    depz_last_error(&e);
    return std::string(e.message);
  };
  // the contract model each runtime opens (contracts/engines/<dir>/)
  auto model_of = [](const std::string &kind) -> std::string {
    const fs::path base = contracts_dir() / "engines";
    if (kind == "onnx") return (base / "onnx_cpu" / "model.onnx").string();
    if (kind == "openvino") return (base / "openvino" / "model.onnx").string();
    if (kind == "mnn") return (base / "mnn" / "model.mnn").string();
    // (model.rknn has a layer on the CPU: the one the engine must refuse, vectors.json "refused")
    if (kind == "rknn") return (base / "rknn_npu" / "model_npu.rknn").string();
    return {};
  };
  auto describe = [] {
    depz_context *ctx = nullptr;
    depz_config_t cfg;
    depz_config_init(&cfg);
    REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
    depz_engine_list *l = nullptr;
    REQUIRE(depz_describe_engines(ctx, &l) == DEPZ_OK);
    size_t n = 0;
    depz_engine_list_count(l, &n);
    std::vector<depz_engine_info_t> rows;
    for (size_t i = 0; i < n; i++) {
      depz_engine_info_t info{};
      info.struct_size = sizeof info;
      REQUIRE(depz_engine_list_at(l, i, &info) == DEPZ_OK);
      rows.push_back(info);
    }
    depz_engine_list_release(l);
    depz_context_release(ctx);
    return rows;
  };
  std::vector<depz_engine_info_t> listed;
  for (const auto &info : describe())
    if (info.available == 1) listed.push_back(info);
  size_t opened = 0;
  for (const auto &info : listed) {
    const std::string slug = info.slug;
    INFO("engine " << slug << " (" << info.kind << ")");
    CHECK(info.installed == 1);
    depz_engine_info_t probed{};
    probed.struct_size = sizeof probed;
    REQUIRE(depz_engine_probe(slug.c_str(), &probed) == DEPZ_OK);
    const std::string reason = probed.unavailable_reason;
    CHECK_MESSAGE(reason.find("not installed") == std::string::npos, reason);
    // after the probe the listing says what the probe found: refused = not usable, not available,
    // with the probe's reason (so a program never sees "usable" for an engine a create refuses)
    depz_engine_info_t again{};
    for (const auto &row : describe())
      if (slug == row.slug) again = row;
    CHECK(again.usable == probed.usable);
    if (probed.usable != 1) {
      CHECK(again.available == 0);
      CHECK(std::string(again.unavailable_reason) == reason);
      MESSAGE(slug << ": the probe refuses it here, and the listing says so: " << reason);
      continue;
    }
    CHECK(again.available == 1);
    const std::string kind = info.kind;
    const std::string model = model_of(kind);
    if (kind == "tensorrt") {  // a create builds a plan (minutes): parity engines-tensorrt opens it
      MESSAGE(slug << ": listed usable; its create is parity engines-tensorrt's");
      continue;
    }
    REQUIRE_MESSAGE(!model.empty(), slug << ": listed usable, no contract model for its kind " << kind);
    REQUIRE_MESSAGE(fs::exists(model), model);
    depz_engine_session *s = nullptr;
    const depz_status st = depz_engine_open(slug.c_str(), model.c_str(), &s);
#if defined(__APPLE__)
    // onnx-coreml (and onnx-coreml-npu) is usable here, but the toy model is not CoreML's whole: the placement rule
    // refuses this model, with ONNX Runtime's node-level words (as the onnx-cpu case above)
    if ((slug == "onnx-coreml" || slug == "onnx-coreml-npu") && st == DEPZ_E_ENGINE_WRONG_DEVICE) {
      const std::string refused = message();
      CHECK_MESSAGE(refused.find("does not run the whole model") != std::string::npos, refused);
      CHECK_MESSAGE(refused.find("assigned to the default CPU EP") != std::string::npos, refused);
      MESSAGE(slug << ": usable, the toy model refused by the placement rule: " << refused);
      continue;
    }
#endif
    CHECK_MESSAGE(st == DEPZ_OK, slug << ": listed available and probed usable, the create refused: " << message());
    if (st == DEPZ_OK) {
      opened++;
      depz_engine_session_release(s);
    }
  }
  if (listed.empty()) MESSAGE("skipped: no engine is available here");
  else MESSAGE(listed.size() << " engines listed available, " << opened << " opened");
}

int main(int argc, char **argv) {
#if DEPZ_TEST_WITH_PRIVATE && defined(__linux__)
  if (const char *dir = std::getenv("DEPZ_TEST_NOT_ORT")) return not_ort_child(dir);
  if (const char *arg = std::getenv("DEPZ_TEST_DAMAGED_RUNTIME")) return damaged_runtime_child(arg);
  if (const char *dir = std::getenv("DEPZ_TEST_OV_SIGNAL")) return ov_signal_child(dir);
#endif
#if DEPZ_TEST_WITH_MNN
  if (const char *dir = std::getenv("DEPZ_TEST_MNN")) {
    fs::create_directories(dir);
    return mnn_child(dir);
  }
#endif
  // A HOME of its own: the shared engines directory is empty; no DEPZ_ENGINE_PATH.
  std::string tmpl = (fs::temp_directory_path() / "depz-engines-api-XXXXXX").string();
  if (mkdtemp(tmpl.data()) == nullptr) return 2;
  g_home = tmpl;
  setenv("HOME", tmpl.c_str(), 1);
  unsetenv("XDG_DATA_HOME");
  unsetenv("DEPZ_ENGINE_PATH");
  unsetenv("DEPZ_ENGINE_INDEX");
  doctest::Context ctx(argc, argv);
  const int rc = ctx.run();
  std::error_code ec;
  fs::remove_all(g_home, ec);
  return rc;
}
