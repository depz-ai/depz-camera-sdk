// SPDX-License-Identifier: Apache-2.0
//
// The engines' internals (src/engines, src/net): the loader's search order and
// AT_SECURE rule, the plugin ABI refusal, the two availability levels and what
// they map, one ONNX Runtime per process, the fetcher over file:// (install,
// resume, the lock, prune, the glibc refusal, pack -> install --from, verify),
// and the HTTP stack without libcurl. Deterministic: counts and states, no
// timing. The stand-ins (tests/engines/) are built by tests/CMakeLists.txt.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
#include <miniz.h>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <random>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include <fcntl.h>
#include <link.h>
#include <map>
#include <optional>
#include <sys/file.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "heard.hpp"
#include "engines/archive.hpp"
#include "engines/cuda_search.hpp"
#include "engines/elf_version.hpp"
#include "engines/errors.hpp"
#include "engines/fetcher.hpp"
#include "engines/gpu_generations.hpp"
#include "engines/loader.hpp"
#include "engines/manifest.hpp"
#include "engines/plugin_abi.h"
#include "engines/plugin_name.hpp"
#include "engines/sha256.hpp"
#include "http_test_server.hpp"
#include "net/http.hpp"

namespace fs = std::filesystem;
using nlohmann::json;
using namespace depz::engines;

namespace {

const std::string kFake = DEPZ_FAKE_DIR;

std::string runtime_lib(const std::string &v) { return kFake + "/runtime-" + v + "/libonnxruntime.so." + v; }
std::string plugins(const std::string &variant) { return kFake + "/plugins-" + variant; }

// A fresh temporary folder per test.
struct TempDir {
  fs::path path;
  TempDir() {
    std::string tmpl = (fs::temp_directory_path() / "depz-engines-XXXXXX").string();
    REQUIRE(mkdtemp(tmpl.data()) != nullptr);
    path = tmpl;
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
  std::string str() const { return path.string(); }
};

std::string read_file(const fs::path &p) {
  std::ifstream in(p, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), {});
}

void write_file(const fs::path &p, const std::string &data) {
  fs::create_directories(p.parent_path());
  std::ofstream(p, std::ios::binary) << data;
}

// A stored (uncompressed) zip: the wheel stand-in (miniz here reads only). zip64_offsets: each
// local header offset given in a zip64 extra field, the 32-bit one the marker 0xFFFFFFFF (as
// NVIDIA's 4.3 GB tensorrt_cu12_libs wheel writes them, also below 4 GiB).
std::string make_zip(const std::vector<std::pair<std::string, std::string>> &members, bool zip64_offsets = false) {
  std::string out, central;
  auto u16 = [](std::string &s, uint32_t v) { s += char(v & 0xff), s += char((v >> 8) & 0xff); };
  auto u32 = [&](std::string &s, uint32_t v) { u16(s, v & 0xffff), u16(s, v >> 16); };
  for (const auto &[name, data] : members) {
    const uint32_t crc = static_cast<uint32_t>(mz_crc32(MZ_CRC32_INIT, reinterpret_cast<const unsigned char *>(data.data()), data.size()));
    const uint32_t offset = static_cast<uint32_t>(out.size());
    u32(out, 0x04034b50), u16(out, 20), u16(out, 0), u16(out, 0), u16(out, 0), u16(out, 0x21);
    u32(out, crc), u32(out, uint32_t(data.size())), u32(out, uint32_t(data.size()));
    u16(out, uint32_t(name.size())), u16(out, 0);
    out += name + data;
    u32(central, 0x02014b50), u16(central, 20), u16(central, 20), u16(central, 0), u16(central, 0), u16(central, 0);
    u16(central, 0x21), u32(central, crc), u32(central, uint32_t(data.size())), u32(central, uint32_t(data.size()));
    u16(central, uint32_t(name.size())), u16(central, zip64_offsets ? 12 : 0), u16(central, 0), u16(central, 0), u16(central, 0);
    u32(central, 0), u32(central, zip64_offsets ? 0xffffffffu : offset);
    central += name;
    if (zip64_offsets) u16(central, 0x0001), u16(central, 8), u32(central, offset), u32(central, 0);
  }
  const uint32_t cd_offset = static_cast<uint32_t>(out.size());
  out += central;
  u32(out, 0x06054b50), u16(out, 0), u16(out, 0), u16(out, uint32_t(members.size())), u16(out, uint32_t(members.size()));
  u32(out, uint32_t(central.size())), u32(out, cd_offset), u16(out, 0);
  return out;
}

// A wheel holding a fake runtime of version v, padded past one 64 KiB chunk.
struct Wheel {
  std::string name, path, sha;
  uint64_t size = 0;
};
Wheel make_wheel(const fs::path &dir, const std::string &v) {
  std::string pad(300000, '\0');
  std::mt19937 rng(7);
  for (auto &c : pad) c = static_cast<char>(rng());
  const std::string zip = make_zip({{"fakert/capi/libonnxruntime.so." + v, read_file(runtime_lib(v))},
                                    {"fakert/capi/unused.py", "print('not kept')\n"},
                                    {"fakert/data/padding.bin", pad}});
  Wheel w;
  w.name = "fakert-" + v + "-py3-none-any.whl";
  w.path = (dir / w.name).string();
  write_file(w.path, zip);
  w.sha = sha256_file(w.path, &w.size);
  return w;
}

// A manifest: a pack per (pack, component, rank, wheel), components served onnx engines.
struct PackSpec {
  std::string pack, component, version;
  int rank;
  std::vector<std::string> serves;
  const Wheel *wheel;
  std::string glibc_min = "2.17";
};
std::string manifest_json(const std::vector<PackSpec> &specs) {
  json m = {{"order", json::array()}, {"order_arm", json::array()}, {"explicit_only", json::array()},
            {"engines", {{{"kind", "onnx"}, {"precisions", {"fp32"}}}}}, {"packs", json::object()},
            {"components", json::object()}};
  for (const auto &s : specs) {
    std::vector<std::string> engines;
    for (const auto &e : s.serves)
      if (e != "onnx-cpu" || s.rank == 0) engines.push_back(e);
    m["packs"][s.pack] = {{"plugin", "onnx"}, {"engines", engines}, {"components", {s.component}}};
    m["components"][s.component] = {
        {"kind", "onnx"}, {"ort_flavour", s.pack}, {"flavour_rank", s.rank}, {"serves", s.serves},
        {"version", s.version}, {"version_definition", "VERS_"},
        {"runtime_versions", {{"min", "1.1.0"}, {"max_tested", "1.2.9"}}},
        {"licence", {{"id", "MIT"}, {"url", "https://example.invalid/LICENSE"}, {"acceptance", false}}},
        {"platforms",
         {{host_platform(),
           {{"url", "https://example.invalid/wheels/" + s.wheel->name}, {"sha256", s.wheel->sha}, {"size", s.wheel->size},
            {"disk_size", fs::file_size(runtime_lib(s.version))}, {"files", {"fakert/capi/libonnxruntime.so.*"}},
            {"strip", "fakert/capi/"}, {"library", "libonnxruntime.so." + s.version},
            {"preload", {"libonnxruntime.so." + s.version}}, {"arch", "x86_64"}, {"glibc_min", s.glibc_min}}}}}};
  }
  return m.dump();
}

FetcherConfig fetcher(const Manifest &m, const std::string &dir, const std::string &mirror, const std::string &ref = "sdk-a") {
  FetcherConfig c;
  c.manifest = &m;
  c.engines_dir = dir;
  c.index_mirror = mirror;
  c.ref_id = ref;
  c.retry_delays_ms = {};  // one try per install, unless a test asks for more
  return c;
}

LoaderConfig loader_config(const Manifest &m, std::vector<std::string> sdk_plugins, std::vector<std::string> extra = {}) {
  LoaderConfig c;
  c.manifest = &m;
  c.sdk_plugin_dirs = std::move(sdk_plugins);
  c.extra_plugin_dirs = std::move(extra);
  c.privileged = [] { return false; };
  c.getenv = [](const char *) -> const char * { return nullptr; };
  c.shared_dir_set = true;  // none: only the paths a test adds
  return c;
}

// ---- librknnrt-like components: a single file, its version in its bytes, system paths ----

std::string rknnrt_lib(const std::string &v) { return kFake + "/rknnrt-" + v + "/librknnrt.so"; }

const std::vector<std::string> kRknnPack = {"rknn"};  // named: no temporary vector (GCC 15)

// A manifest with the rknn pack whose component is the fake librknnrt `v` (the download is the
// library itself), found also at `system_path` ("": none).
std::string rknn_manifest_json(const std::string &v, const std::string &system_path,
                               const std::string &platform = host_platform()) {
  uint64_t size = 0;
  const std::string sha = sha256_file(rknnrt_lib(v), &size);
  json m = {{"order", {"rknn-npu"}}, {"order_arm", {"rknn-npu"}}, {"explicit_only", json::array()},
            {"engines", {{{"kind", "rknn"}, {"precisions", {"fp16"}}}}},
            {"packs", {{"rknn", {{"plugin", "rknn"}, {"engines", {"rknn-npu"}}, {"components", {"rknnrt"}}}}}},
            {"components", json::object()}};
  m["components"]["rknnrt"] = {
      {"kind", "rknn"}, {"serves", {"rknn-npu"}}, {"version", v}, {"version_marker", "librknnrt version: "},
      {"override_env", "DEPZ_RKNN_RUNTIME"},
      {"runtime_versions", {{"min", "2.5.0"}, {"max_tested", "2.5.0"}}},
      {"licence", {{"id", "rockchip"}, {"url", "https://example.invalid/LICENSE"}, {"acceptance", true}}},
      {"platforms",
       {{platform,
         {{"url", "https://example.invalid/rknn/librknnrt.so"}, {"sha256", sha}, {"size", size}, {"disk_size", size},
          {"format", "file"}, {"files", {"librknnrt.so"}}, {"library", "librknnrt.so"}, {"preload", {"librknnrt.so"}},
          {"system_paths", system_path.empty() ? json::array() : json::array({system_path})}, {"arch", "x86_64"}, {"glibc_min", "2.17"}}}}}};
  return m.dump();
}

// The files mapped into this process whose path contains `part` (/proc/self/maps).
std::set<std::string> mapped(const std::string &part) {
  std::set<std::string> out;
  std::ifstream maps("/proc/self/maps");
  std::string line;
  while (std::getline(maps, line)) {
    const size_t slash = line.find('/');
    if (slash != std::string::npos && line.find(part) != std::string::npos) out.insert(line.substr(slash));
  }
  return out;
}

std::set<std::string> all_mapped() { return mapped("/"); }

template <class F>
EngineError expect_error(F &&f) {
  try {
    f();
  } catch (const EngineError &e) {
    return e;
  }
  FAIL("no EngineError");
  return EngineError(DEPZ_OK, "");
}

// Runs f in a child process (a process of its own: what it loads stays there); its result.
template <class F>
int in_child(F &&f) {
  std::fflush(nullptr);
  const pid_t pid = fork();
  if (pid == 0) {
    int rc = 1;
    try {
      rc = f();
    } catch (const std::exception &e) {
      std::fprintf(stderr, "child: %s\n", e.what());
    }
    std::fflush(nullptr);
    _exit(rc);
  }
  int status = 0;
  waitpid(pid, &status, 0);
  return WIFEXITED(status) ? WEXITSTATUS(status) : 100;
}

}  // namespace

// ---- small pieces ---------------------------------------------------------------------

TEST_CASE("sha256: the FIPS 180-4 examples") {
  Sha256 a;
  a.update("abc", 3);
  CHECK(a.hex() == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  Sha256 b;
  CHECK(b.hex() == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  Sha256 c;
  const std::string m(1000000, 'a');
  c.update(m.data(), m.size());
  CHECK(c.hex() == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE("versions, globs, the host") {
  CHECK(compare_versions("1.26.0", "1.26") == 0);
  CHECK(compare_versions("1.26.0", "1.100.0") < 0);
  CHECK(compare_versions("2.28", "2.27") > 0);
  CHECK(glob_match("onnxruntime/capi/libonnxruntime.so.*", "onnxruntime/capi/libonnxruntime.so.1.26.0"));
  CHECK_FALSE(glob_match("onnxruntime/capi/*.so", "onnxruntime/capi/sub/x.so"));  // '*' stays in its folder
  CHECK(glob_match("a/?.dll", "a/b.dll"));
#if defined(__aarch64__)
  CHECK(host_platform() == "linux-aarch64");
#else
  CHECK(host_platform() == "linux-x86_64");
#endif
  CHECK_FALSE(running_glibc_version().empty());
}

TEST_CASE("the SDK's manifest: onnx-cuda is not offered on linux-aarch64, with the contract's reason") {
  // engines.json engine_platform_unoffered (F-arm-08); the reference reads the same row.
  const Manifest &m = Manifest::builtin();
  const std::string *why = m.platform_unoffered_reason("onnx-cuda", "linux-aarch64");
  REQUIRE(why != nullptr);
  CHECK(why->rfind("onnx-cuda is not offered on linux-aarch64: ", 0) == 0);
  CHECK(why->find("depz engines install") == std::string::npos);
  CHECK(m.platform_unoffered_reason("onnx-cuda", "linux-x86_64") == nullptr);
  CHECK(m.platform_unoffered_reason("onnx-cuda", "windows-amd64") == nullptr);
}

TEST_CASE("the SDK's manifest: the engines that cannot exist on Android have a row, and say it there") {
  // OpenVINO, TensorRT, DirectML and MIGraphX have no Android build (the viewer app showed
  // "OpenVINO · CPU: Not installed", 2026-12-07): describe says the contract's reason, flagged,
  // so depz_describe_engines marks the engine hidden; the reference reads the same rows.
  const Manifest &m = Manifest::builtin();
  for (const char *slug : {"openvino-GPU", "openvino-NPU", "openvino-CPU", "tensorrt-fp16", "tensorrt-fp32", "onnx-dml",
                           "onnx-migraphx"})
    for (const char *platform : {"android-arm64", "android-x86_64", "android-armv7"}) {
      CAPTURE(slug);
      CAPTURE(platform);
      const std::string *why = m.platform_unoffered_reason(slug, platform);
      REQUIRE(why != nullptr);
      CHECK(why->rfind(slug, 0) == 0);
      CHECK(why->find("Android") != std::string::npos);
      CHECK(m.platform_unoffered_reason(slug, "linux-x86_64") == nullptr);
    }
  for (const char *slug : {"onnx-cpu", "mnn", "rknn-npu"}) CHECK(m.platform_unoffered_reason(slug, "android-arm64") == nullptr);
  LoaderConfig c = loader_config(m, {plugins("good")});
  c.platform = "android-arm64";
  Loader l(c);
  const EngineState ov = l.describe("openvino-CPU");
  CHECK_FALSE(ov.installed);
  CHECK(ov.reason == *m.platform_unoffered_reason("openvino-CPU", "android-arm64"));
  CHECK(ov.details.value("engine_platform_unoffered", false) == true);
  CHECK_FALSE(ov.details.contains("install"));
}

TEST_CASE("the SDK's manifest: every engine kind's options, as engines.json lists them") {
  // depz_engine_info_t.options: what build_inference(engine_options=...) takes per kind; the
  // reference checks the list against its engine classes (test_engine_options.py).
  const Manifest &m = Manifest::builtin();
  const std::map<std::string, std::vector<std::string>> want = {
      {"onnx", {"num_threads", "max_concurrent_runs"}},
      {"openvino", {"num_threads", "max_concurrent_runs", "do_models_cache"}},
      {"tensorrt", {"builder_optimization_level"}},
      {"mnn", {"device", "cpus", "num_threads"}},
      {"rknn", {"max_concurrent_runs"}}};
  for (const auto &[kind, options] : want) {
    CAPTURE(kind);
    REQUIRE(m.options.count(kind) == 1);
    CHECK(m.options.at(kind) == options);
  }
}

TEST_CASE("EngineInfo.runtime_version is the runtime's major.minor.patch: the contract's vectors") {
  CHECK(runtime_version_form("10.3.0.30") == "10.3.0");
  CHECK(runtime_version_form("1.26.0") == "1.26.0");
#if defined(DEPZ_CONTRACTS_DIR)
  std::ifstream in(std::string(DEPZ_CONTRACTS_DIR) + "/engines/runtime_version_vectors.json");
  REQUIRE(in.good());
  const json vec = json::parse(in);
  REQUIRE_FALSE(vec.at("cases").empty());
  for (const auto &c : vec.at("cases")) {
    CAPTURE(c.dump());
    CHECK(runtime_version_form(c.at("version").get<std::string>()) == c.at("form").get<std::string>());
  }
#else
  MESSAGE("no contracts/: the vectors are not read");
#endif
}

TEST_CASE("an engine's precisions: a TensorRT engine its slug's own, any other its kind's (the reference's)") {
  // registry._precisions: tensorrt-fp16 computes in fp16 only, tensorrt-fp32 in fp32 only; the
  // other kinds list engines.json engines[].precisions.
  const Manifest &m = Manifest::builtin();
  CHECK(m.precisions_of("tensorrt", "tensorrt-fp16") == "fp16");
  CHECK(m.precisions_of("tensorrt", "tensorrt-fp32") == "fp32");
  CHECK(m.precisions_of("tensorrt", "tensorrt-FP16.1") == "fp16");  // a device number is the engine's
  CHECK(m.precisions_of("onnx", "onnx-cuda") == "fp32,tf32");
  CHECK(m.precisions_of("onnx", "onnx-cpu") == "fp32,tf32");
  CHECK(m.precisions_of("onnx", "onnx-coreml-npu") == "fp16");      // a row with precisions of its own
  CHECK(m.precisions_of("rknn", "rknn-npu") == "fp16");
  CHECK(m.precisions_of("custom", "my-engine").empty());
}

TEST_CASE("the SDK's manifest: the cpu pack, pinned for every platform it offers") {
  const Manifest &m = Manifest::builtin();
  const Pack *cpu = m.pack("cpu");
  REQUIRE(cpu != nullptr);
  CHECK(cpu->plugin == "onnx");
  // onnx-coreml, -npu: the same ONNX Runtime build (CoreML in the macOS wheels), usable where it has the provider
  CHECK(cpu->engines == std::vector<std::string>{"onnx-cpu", "onnx-coreml", "onnx-coreml-npu"});
  const Component *ort = m.component("ort-cpu");
  REQUIRE(ort != nullptr);
  CHECK(ort->version == "1.26.0");
  CHECK(ort->min_version == "1.19.0");
  CHECK(ort->platforms.size() == 8);
  CHECK(ort->for_platform("ios-arm64") != nullptr);  // a framework of the app
  // Android: the app bundles onnxruntime-android's library (a dependency of the SDK's AAR)
  for (const auto &[platform, abi] : {std::pair<const char *, const char *>{"android-arm64", "arm64-v8a"}, {"android-x86_64", "x86_64"}}) {
    const ComponentFile *a = ort->for_platform(platform);
    REQUIRE(a != nullptr);
    CHECK(a->url == "https://repo1.maven.org/maven2/com/microsoft/onnxruntime/onnxruntime-android/1.26.0/onnxruntime-android-1.26.0.aar");
    CHECK(a->sha256 == "09c0780ae8d734ef2774bdf498b624729a855e6f9a8e488a0e7398a4e7396032");
    CHECK(a->library == "libonnxruntime.so");
    CHECK(a->strip == std::string("jni/") + abi + "/");
    // arm64 ran on a real device (the viewer app on the Orange Pi 5B's Android 12, 2026-12-07)
    CHECK(a->untested == (std::string(platform) != "android-arm64"));
    CHECK_FALSE(a->bundled());
  }
  const ComponentFile *linux64 = ort->for_platform("linux-x86_64");
  REQUIRE(linux64 != nullptr);
  CHECK(linux64->sha256 == "9b6dd70599005bd1bf29779f04a91978b92b5e719c11a20068a8f8e535f725b6");
  CHECK(linux64->glibc_min == "2.27");
  // mnn: the plugin linked to MNN; Linux aarch64 our build, bundled; no x86 Linux, Windows or macOS (no plugin there).
  const Pack *mnn = m.pack("mnn");
  REQUIRE(mnn != nullptr);
  CHECK(mnn->plugin_links_runtime);
  const std::vector<std::string> mnn_engines{"mnn"}, mnn_preload{"libMNN.so"};
  CHECK(mnn->engines == mnn_engines);
  const Component *lib = m.component("mnn");
  REQUIRE(lib != nullptr);
  CHECK(lib->version == "3.6.2");
  CHECK(lib->for_platform("linux-x86_64") == nullptr);
  CHECK(lib->for_platform("windows-amd64") == nullptr);
  CHECK(lib->for_platform("macos-arm64") == nullptr);
  CHECK(lib->for_platform("macos-x86_64") == nullptr);
  const ComponentFile *arm = lib->for_platform("linux-aarch64");
  REQUIRE(arm != nullptr);
  CHECK(arm->bundled());
  CHECK_FALSE(arm->untested);
  CHECK(arm->url.empty());
  CHECK(arm->sha256 == "e6d194c8290dd26eb3404d81d565c5876438c160f38824334cca03c4626dd6ab");
  CHECK(arm->size == 3549840);
  CHECK(arm->preload == mnn_preload);
  CHECK(lib->bundled_dir(*arm) == "mnn-3.6.2");
  for (const char *p : {"android-arm64", "android-armv7", "ios-arm64"}) {
    const ComponentFile *f = lib->for_platform(p);
    REQUIRE(f != nullptr);
    CHECK_FALSE(f->bundled());
    CHECK(f->untested == (std::string(p) != "android-arm64"));  // arm64: run on a device (2026-12-07)
    CHECK(f->url.rfind("https://github.com/alibaba/MNN/releases/download/3.6.2/", 0) == 0);
  }
}

TEST_CASE("the version of a library is read from its file, nothing loaded") {
  const auto before = mapped("libonnxruntime");
  CHECK(elf_version_with_prefix(runtime_lib("1.2.3"), "VERS_") == "1.2.3");
  CHECK(elf_version_with_prefix(runtime_lib("1.3.0"), "VERS_") == "1.3.0");
  CHECK(elf_version_definitions(runtime_lib("1.2.3")).front() == "libonnxruntime.so.1");
  CHECK(elf_version_with_prefix("/no/such/file", "VERS_").empty());
  CHECK(mapped("libonnxruntime") == before);
}

TEST_CASE("the version of a runtime without version definitions: its build string, read from the file") {
  TempDir d;
  const std::string bs = std::string("\0", 1) + "2026.2.1-21919-ede283a88e3-releases/2026/2" + std::string("\0", 1);
  write_file(d.path / "start", "2026.2.1-21919-ede283a88e3" + std::string("\0tail", 5));
  write_file(d.path / "middle", std::string(5000, 'x') + bs + std::string(100, 'y'));
  // across the reader's 1 MiB chunks: the string starts just before the boundary
  write_file(d.path / "boundary", std::string((1 << 20) - 10, '\0') + bs.substr(1) + std::string(200, '\0'));
  // not a build string: inside other text, a two-digit year, no commit, a short commit
  write_file(d.path / "none", "x2026.2.1-21919-ede283a88e3" + std::string("\0", 1) + "26.2.1-1-abcdef01" +
                                  std::string("\0", 1) + "2026.2.1-21919" + std::string("\0", 1) + "2026.2.1-1-abc" +
                                  std::string("\0", 1));
  CHECK(embedded_build_version((d.path / "start").string()) == "2026.2.1");
  CHECK(embedded_build_version((d.path / "middle").string()) == "2026.2.1");
  CHECK(embedded_build_version((d.path / "boundary").string()) == "2026.2.1");
  CHECK(embedded_build_version((d.path / "none").string()).empty());
  CHECK(embedded_build_version((d.path / "missing").string()).empty());
  // a changed file is read again (size, mtime)
  write_file(d.path / "middle", std::string(5001, 'x') + std::string("\0", 1) + "2026.4.0-1-0123456789");
  CHECK(embedded_build_version((d.path / "middle").string()) == "2026.4.0");
}

TEST_CASE("the version in a dynamic symbol's name (TensorRT's tensorrt_version_10_16_1_11), read from the file") {
  const auto before = mapped("libonnxruntime");
  CHECK(elf_symbol_version(runtime_lib("1.2.3"), "fake_runtime_version_") == "1.2.3");
  CHECK(elf_symbol_version(runtime_lib("1.3.0"), "fake_runtime_version_") == "1.3.0");
  CHECK(elf_symbol_version(runtime_lib("1.3.0"), "tensorrt_version_").empty());
  CHECK(elf_symbol_version("/no/such/file", "fake_runtime_version_").empty());
  CHECK(is_elf_file(runtime_lib("1.0.0")));
  TempDir d;
  write_file(d.path / "not-elf.dll", "MZ not an ELF file");
  CHECK_FALSE(is_elf_file((d.path / "not-elf.dll").string()));
  CHECK(elf_symbol_version((d.path / "not-elf.dll").string(), "fake_runtime_version_").empty());
  CHECK(mapped("libonnxruntime") == before);
}

TEST_CASE("a runtime whose version is a symbol: a folder of another version is not the pinned one; below the minimum refused") {
  // A pip folder holding the library by its major-only name (libnvinfer.so.10 for every TensorRT 10).
  TempDir w, old_dir, new_dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  json mj = json::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  json &c = mj["components"]["ort-test"];
  c.erase("version_definition");
  c.erase("ort_flavour");  // a runtime of its own kind, not an ONNX Runtime flavour (resolved apart)
  c.erase("flavour_rank");
  c["version_symbol"] = "fake_runtime_version_";
  c["runtime_versions"] = {{"min", "1.2.0"}, {"max_tested", "1.2.3"}, {"below", "2"}};
  c["platforms"][host_platform()]["library"] = "libfakert.so.1";
  c["platforms"][host_platform()]["preload"] = {"libfakert.so.1"};
  const Manifest m = Manifest::parse(mj.dump());
  CHECK(m.component("ort-test")->version_symbol == "fake_runtime_version_");
  fs::copy_file(runtime_lib("1.0.0"), old_dir.path / "libfakert.so.1");
  fs::copy_file(runtime_lib("1.3.0"), new_dir.path / "libfakert.so.1");
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(old_dir.str());
    const ComponentLocation loc = l.find_component(*m.component("ort-test"));
    CHECK(loc.dir.empty());
    CHECK(loc.refused_version == "1.0.0");  // read from the symbol, not taken for the pinned 1.2.3
    const EngineState s = l.describe("onnx-cpu");
    CHECK_FALSE(s.installed);
    CHECK(s.reason.find("1.0.0 is not a version this SDK accepts (from 1.2.0, below 2)") != std::string::npos);
  }
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(new_dir.str());
    const ComponentLocation loc = l.find_component(*m.component("ort-test"));
    CHECK(loc.version == "1.3.0");
    CHECK_FALSE(loc.pinned);
    CHECK(loc.untested);  // above max_tested
  }
}

TEST_CASE("the SDK's manifest: the tensorrt12 pack - TensorRT 10.16.1.11 from 10.8, below 11, per-GPU builder resources") {
  const Manifest &m = Manifest::builtin();
  const Pack *p = m.pack("tensorrt12");
  REQUIRE(p != nullptr);
  CHECK(p->plugin == "tensorrt");
  const std::vector<std::string> engines{"tensorrt-fp16", "tensorrt-fp32"};
  CHECK(p->engines == engines);
  const Component *c = m.component("tensorrt-cu12");
  REQUIRE(c != nullptr);
  CHECK(c->version == "10.16.1.11");
  CHECK(c->min_version == "10.8.0");  // the headers the plugin is built against
  CHECK(c->below == "11");
  CHECK_FALSE(c->below_reason.empty());
  CHECK(c->version_symbol == "tensorrt_version_");
  CHECK(c->licence_id == "nvidia");
  CHECK(c->licence_acceptance);
  const ComponentFile *f = c->for_platform("linux-x86_64");
  REQUIRE(f != nullptr);
  CHECK(f->library == "libnvinfer.so.10");
  const std::vector<std::string> preload{"libnvinfer.so.10", "libnvinfer_plugin.so.10", "libnvonnxparser.so.10"};
  CHECK(f->preload == preload);
  CHECK(f->gpu_sm.size() == 7);
  CHECK(f->gpu_sm.count("sm120") == 1);
  uint64_t all = f->disk_size;
  for (const auto &[k, g] : f->gpu_sm) {
    CHECK(g.files.size() == 1);
    CHECK(g.disk_size > 100000000);
    all += g.disk_size;
  }
  CHECK(all > 2 * f->disk_size);  // most of what the wheel holds is the resources of other generations
  REQUIRE(c->for_platform("windows-amd64") != nullptr);
  // tested on a Windows GPU (the Windows GPU parity, tensorrt12: run 47478505239)
  CHECK_FALSE(c->for_platform("windows-amd64")->untested);
  // A Jetson: JetPack's own TensorRT (10.3 on JetPack 6), never downloaded, its own minimum.
  const ComponentFile *j = c->for_platform("linux-aarch64");
  REQUIRE(j != nullptr);
  CHECK(j->system());
  CHECK(j->url.empty());
  CHECK(j->system_package.find("JetPack") == 0);
  CHECK(c->min_for(j) == "10.3.0");
  CHECK(c->min_for(f) == "10.8.0");
  CHECK(j->preload == preload);
  CHECK(j->system_paths == std::vector<std::string>{"/usr/lib/aarch64-linux-gnu/libnvinfer.so.10"});
}

TEST_CASE("the SDK's manifest: the dml pack - onnxruntime-directml 1.24.4, Windows x86_64, DirectML preloaded first") {
  const Manifest &m = Manifest::builtin();
  const Pack *p = m.pack("dml");
  REQUIRE(p != nullptr);
  CHECK(p->plugin == "onnx");
  CHECK(p->engines == std::vector<std::string>{"onnx-dml"});
  CHECK(p->components == std::vector<std::string>{"ort-dml"});
  const Component *c = m.component("ort-dml");
  REQUIRE(c != nullptr);
  CHECK(c->kind == "onnx");
  CHECK(c->ort_flavour == "dml");
  CHECK(c->version == "1.24.4");
  // one ONNX Runtime per process: the DirectML build serves onnx-cpu too, below the CUDA 12 build
  CHECK(c->serves == std::vector<std::string>{"onnx-cpu", "onnx-dml"});
  const Component *cuda = m.component("ort-gpu-cuda12");
  REQUIRE(cuda != nullptr);
  CHECK(c->flavour_rank > m.component("ort-cpu")->flavour_rank);
  CHECK(c->flavour_rank < cuda->flavour_rank);
  CHECK(c->platforms.size() == 1);
  const ComponentFile *f = c->for_platform("windows-amd64");
  REQUIRE(f != nullptr);
  CHECK(f->library == "onnxruntime.dll");
  CHECK(f->preload == std::vector<std::string>{"DirectML.dll", "onnxruntime.dll"});
  // a pip folder is the dml build only with DirectML.dll there too (holds_all_files)
  CHECK(f->files.size() == 2);
  CHECK(f->sha256.size() == 64);
  CHECK(f->untested);  // until a run on a DirectX 12 GPU
}

TEST_CASE("fetcher: per-GPU-generation files - the host's kept; an unknown one keeps all; a new one added later") {
  TempDir w;
  const std::string lib = read_file(runtime_lib("1.2.3"));
  const std::string zip = make_zip({{"trt/libfake.so.1", lib},
                                    {"trt/res_ptx.so", "ptx resource"},
                                    {"trt/res_sm86.so", "sm86 resource"},
                                    {"trt/res_sm120.so", "sm120 resource, larger"},
                                    {"trt/win_res_sm120.so", "not kept"}});
  Wheel wheel;
  wheel.name = "faketrt-1.2.3-py3-none-any.whl";
  wheel.path = (w.path / wheel.name).string();
  write_file(wheel.path, zip);
  wheel.sha = sha256_file(wheel.path, &wheel.size);
  json mj = json::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  json &row = mj["components"]["ort-test"]["platforms"][host_platform()];
  row["files"] = {"trt/libfake.so.1", "trt/res_ptx.so"};
  row["strip"] = "trt/";
  row["library"] = "libfake.so.1";
  row["preload"] = {"libfake.so.1"};
  row["disk_size"] = lib.size() + 12;
  row["gpu_sm"] = {{"sm86", {{"files", {"trt/res_sm86.so"}}, {"disk_size", 13}}},
                   {"sm120", {{"files", {"trt/res_sm120.so"}}, {"disk_size", 22}}}};
  const Manifest m = Manifest::parse(mj.dump());
  const std::string comp = "ort-test-1.2.3-" + wheel.sha.substr(0, 16);
  auto kept = [&](const TempDir &d) {
    std::vector<std::string> out;
    for (const auto &e : fs::directory_iterator(d.path / "_runtimes" / comp)) out.push_back(e.path().filename().string());
    std::sort(out.begin(), out.end());
    return out;
  };
  // Named lists, not braced temporaries (GCC 15's -Wfree-nonheap-object false positive).
  // kVerifiedRecord: the install's record of what it unpacked (size, mtime, sha256 per file).
  std::vector<std::string> only_120{kComponentRecord, kVerifiedRecord, "libfake.so.1", "res_ptx.so", "res_sm120.so"};
  std::vector<std::string> both{kComponentRecord,     kVerifiedRecord, "libfake.so.1",
                                "res_ptx.so",         "res_sm120.so",  "res_sm86.so"};
  std::sort(only_120.begin(), only_120.end());
  std::sort(both.begin(), both.end());
  const std::vector<std::string> sm120{"sm120"}, sm120_86{"sm120", "sm86"}, sm86{"sm86"}, sm75{"sm75"}, sm120_75{"sm120", "sm75"};
  const std::vector<std::string> row_keys{"sm86", "sm120"};
  {  // this host: an sm120 GPU - the sm120 resource only; listed with its size
    TempDir dir;
    FetcherConfig fc = fetcher(m, dir.str(), w.str());
    fc.gpu_generations_overridden = true;
    fc.gpu_generations_override = sm120;
    Fetcher f(fc);
    const json before = f.list();  // kept: a range over a member of a temporary would dangle
    const json &listed = before.at("packs").at(0).at("components").at(0);
    CHECK(listed.at("disk_size") == lib.size() + 12 + 22);  // one generation's, the largest
    CHECK(listed.at("gpu_sm").at("sm86") == 13);
    f.install({"cpu"});
    CHECK(kept(dir) == only_120);
    const json rec = json::parse(read_file(dir.path / "_runtimes" / comp / kComponentRecord));
    CHECK(rec.at("gpu_sm") == json::array({"sm120"}));
    CHECK(rec.at("files").contains("res_sm120.so"));
    const json after = f.list();
    CHECK(after.at("packs").at(0).at("components").at(0).at("gpu_sm_installed") == json::array({"sm120"}));
    CHECK(f.verify() == 3);
    // A second GPU of another generation: install again adds its files, the rest stays.
    FetcherConfig fc2 = fc;
    fc2.gpu_generations_override = sm120_86;
    Fetcher g(fc2);
    g.install({"cpu"});
    CHECK(g.stats().components_installed == 1);
    CHECK(kept(dir) == both);
    CHECK(json::parse(read_file(dir.path / "_runtimes" / comp / kComponentRecord)).at("gpu_sm") == json::array({"sm120", "sm86"}));
    CHECK(g.verify() == 4);
    Fetcher h(fc2);
    h.install({"cpu"});
    CHECK(h.stats().components_present == 1);  // nothing more to add
    CHECK(h.stats().bytes_downloaded == 0);
  }
  const std::vector<std::optional<std::vector<std::string>>> hosts{std::nullopt, sm75, sm120_75};
  for (const auto &host : hosts) {
    // No answer from the driver, or a generation the row does not list: every generation kept.
    TempDir dir;
    FetcherConfig fc = fetcher(m, dir.str(), w.str());
    fc.gpu_generations_overridden = true;
    fc.gpu_generations_override = host;
    Fetcher(fc).install({"cpu"});
    CHECK(kept(dir) == both);
  }
  CHECK(gpu_generations_to_keep(row_keys, sm86) == sm86);
  CHECK(gpu_generations_to_keep(row_keys, std::nullopt) == row_keys);
}

TEST_CASE("the GPU's arch of a Jetson Orin comes from its processor, the driver is not started") {
  int asked = 0;
  const auto driver = [&asked] { return asked++, std::string("sm_86"); };
  using depz::engines::gpu_arch_of;
  CHECK(gpu_arch_of(std::string("nvidia,p3737-0000+p3701-0000\0nvidia,p3701-0000\0nvidia,tegra234\0", 63), driver) == "sm_87");
  CHECK(asked == 0);
  // another Jetson, another board, a PC without a device tree: the driver says
  CHECK(gpu_arch_of(std::string("nvidia,p3971-0000\0nvidia,tegra264\0", 34), driver) == "sm_86");
  CHECK(gpu_arch_of("nvidia,tegra2345", driver) == "sm_86");
  CHECK(gpu_arch_of("", driver) == "sm_86");
  CHECK(asked == 3);
}

TEST_CASE("a device number after an engine's slug is the engine's: openvino-GPU.1 is the openvino pack's") {
  CHECK(engine_base_slug("openvino-GPU.1") == "openvino-GPU");
  CHECK(engine_base_slug("openvino-GPU") == "openvino-GPU");
  CHECK(engine_base_slug("openvino-GPU.x") == "openvino-GPU.x");
  CHECK(engine_base_slug("a.1-b") == "a.1-b");
  const Manifest &m = Manifest::builtin();
  REQUIRE(m.pack_of_engine("openvino-GPU.1") != nullptr);
  CHECK(m.pack_of_engine("openvino-GPU.1")->name == "openvino");
  CHECK(m.pack_of_engine("openvino-CPU")->name == "openvino");
  CHECK(m.pack_of_engine("openvino-TPU") == nullptr);
}

TEST_CASE("the SDK's manifest: the openvino pack, the PyPI wheels of 2026.2.1, below 2026.3") {
  const Manifest &m = Manifest::builtin();
  const Pack *ov = m.pack("openvino");
  REQUIRE(ov != nullptr);
  CHECK(ov->plugin == "openvino");
  CHECK(ov->engines == std::vector<std::string>{"openvino-GPU", "openvino-NPU", "openvino-CPU"});
  const Component *c = m.component("openvino");
  REQUIRE(c != nullptr);
  CHECK(c->version == "2026.2.1");
  CHECK(c->version_tag == "2621");
  CHECK(c->min_version == "2026.2.1");
  CHECK(c->below == "2026.3");
  CHECK_FALSE(c->below_reason.empty());
  CHECK(c->licence_id == "Apache-2.0");
  CHECK(c->platforms.size() == 4);
  const ComponentFile *x86 = c->for_platform("linux-x86_64");
  REQUIRE(x86 != nullptr);
  CHECK_FALSE(x86->untested);
  CHECK(x86->sha256 == "efae5ceb94943aeab8a3be04241cbb89110070ce9bacfbfbe947d8d7ef691a82");
  CHECK(x86->library == "libopenvino_c.so.2621");
  CHECK(x86->version_file == "libopenvino.so.2621");
  CHECK(x86->preload == std::vector<std::string>{"libtbb.so.12", "libopenvino.so.2621", "libopenvino_c.so.2621"});
  for (const char *p : {"linux-aarch64", "macos-arm64", "windows-amd64"}) {
    INFO(p);
    REQUIRE(c->for_platform(p) != nullptr);
    CHECK(c->for_platform(p)->untested);  // pinned by hash; never run
  }
  // Pruned: no frontend but IR and ONNX, no AUTO / HETERO / BATCH plugin.
  for (const auto &[p, f] : c->platforms)
    for (const auto &g : f.files) {
      INFO(p << " " << g);
      CHECK(g.find("paddle") == std::string::npos);
      CHECK(g.find("tensorflow") == std::string::npos);
      CHECK(g.find("pytorch") == std::string::npos);
      CHECK(g.find("jax") == std::string::npos);
      CHECK(g.find("auto") == std::string::npos);
      CHECK(g.find("hetero") == std::string::npos);
    }
}

TEST_CASE("a pip folder of a runtime named by a tag (libopenvino_c.so.2621): found, its version from the build string") {
  json m = json::parse(R"({"order": [], "order_arm": [], "explicit_only": [],
    "engines": [{"kind": "openvino", "precisions": ["fp32"]}],
    "packs": {"ovt": {"plugin": "openvino", "engines": ["openvino-CPU"], "components": ["ov-test"]}},
    "components": {"ov-test": {"kind": "openvino", "version": "2026.2.1", "version_tag": "2621",
      "runtime_versions": {"min": "2026.2.1", "max_tested": "2026.2.1", "below": "2026.3", "below_reason": "the GPU cache"},
      "licence": {"id": "Apache-2.0", "url": "https://example.invalid/LICENSE", "acceptance": false},
      "platforms": {}}}})");
  m["components"]["ov-test"]["platforms"][host_platform()] = {
      {"url", "https://example.invalid/ov.whl"}, {"sha256", std::string(64, 'a')}, {"size", 1},
      {"files", {"openvino/libs/*"}}, {"strip", "openvino/libs/"}, {"library", "libopenvino_c.so.2621"},
      {"version_file", "libopenvino.so.2621"}, {"preload", {"libtbb.so.12", "libopenvino.so.2621", "libopenvino_c.so.2621"}}};
  const Manifest man = Manifest::parse(m.dump());
  auto folder = [](const fs::path &d, const std::string &tag, const std::string &version) {
    write_file(d / ("libopenvino_c.so." + tag), "c api");
    write_file(d / ("libopenvino.so." + tag), std::string("core\0", 5) + version + "-21919-ede283a88e3" + std::string("\0", 1));
    write_file(d / "libtbb.so.12", "tbb");
  };
  TempDir pinned, newer, refused, older;
  folder(pinned.path, "2621", "2026.2.1");
  folder(newer.path, "2624", "2026.2.4");
  folder(refused.path, "2630", "2026.3.0");
  folder(older.path, "2620", "2026.2.0");
  const Component &c = *man.component("ov-test");
  {
    Loader l(loader_config(man, {plugins("good")}));
    l.add_search_path(pinned.str());
    const auto loc = l.find_component(c);
    CHECK(loc.dir == pinned.str());
    CHECK(loc.version == "2026.2.1");
    CHECK(loc.pinned);
    CHECK(loc.preload.back() == (pinned.path / "libopenvino_c.so.2621").string());
  }
  {
    Loader l(loader_config(man, {plugins("good")}));
    l.add_search_path(newer.str());
    const auto loc = l.find_component(c);
    CHECK(loc.version == "2026.2.4");
    CHECK(loc.untested);
    CHECK(loc.preload[1] == (newer.path / "libopenvino.so.2624").string());
  }
  for (const auto *d : {&refused, &older}) {
    Loader l(loader_config(man, {plugins("good")}));
    l.add_search_path(d->str());
    const auto loc = l.find_component(c);
    CHECK(loc.dir.empty());
    CHECK(loc.refused_version == (d == &refused ? "2026.3.0" : "2026.2.0"));
  }
  // Refused and accepted in one search: the accepted one is found.
  Loader l(loader_config(man, {plugins("good")}));
  l.add_search_path(refused.str());
  l.add_search_path(pinned.str());
  CHECK(l.find_component(c).dir == pinned.str());
}

TEST_CASE("the SDK's manifest: the rknn pack, Rockchip's librknnrt 2.5.0 for Linux aarch64 and Android arm64") {
  const Manifest &m = Manifest::builtin();
  const Pack *rknn = m.pack("rknn");
  REQUIRE(rknn != nullptr);
  CHECK(rknn->plugin == "rknn");
  CHECK(rknn->engines == std::vector<std::string>{"rknn-npu"});
  const Component *rt = m.component("rknnrt");
  REQUIRE(rt != nullptr);
  CHECK(rt->version == "2.5.0");
  CHECK(rt->min_version == "2.5.0");
  CHECK(rt->version_marker == "librknnrt version: ");
  CHECK(rt->override_env == "DEPZ_RKNN_RUNTIME");
  CHECK(rt->licence_acceptance);
  CHECK(rt->licence_id == "rockchip");
  CHECK(rt->platforms.size() == 2);
  const ComponentFile *f = rt->for_platform("linux-aarch64");
  REQUIRE(f != nullptr);
  CHECK(f->format == "file");
  CHECK(f->sha256 == "4b6cc575bedf8952b13db4b1190fa3b3d2ac213f00be774ff6ccd19d651970c0");
  CHECK(f->size == 8189368);
  CHECK(f->system_paths.front() == "/usr/lib/librknnrt.so");
  // Android: Rockchip's Android build of the same version, delivered by the app (bundled only when
  // by default; DEPZ_BUNDLE_RKNNRT=0 leaves it out: engines.json rows_about)
  const ComponentFile *a = rt->for_platform("android-arm64");
  REQUIRE(a != nullptr);
  CHECK(a->format == "file");
  CHECK(a->sha256 == "7ec1f56dd3f19981283a225a348ece974664e3678c50d47b254b012e56bd5e21");
  CHECK(a->size == 8908848);
  CHECK(a->untested);
  CHECK(a->system_paths.empty());
  CHECK(rt->for_platform("android-x86_64") == nullptr);
}

TEST_CASE("a version written in a library's bytes (librknnrt) is read from its file, nothing loaded") {
  const auto before = mapped("librknnrt");
  CHECK(version_after_marker(rknnrt_lib("2.5.0"), "librknnrt version: ") == "2.5.0");
  CHECK(version_after_marker(rknnrt_lib("2.4.0"), "librknnrt version: ") == "2.4.0");
  CHECK(version_after_marker(rknnrt_lib("2.5.0"), "no such marker: ").empty());
  CHECK(version_after_marker("/no/such/file", "librknnrt version: ").empty());
  CHECK(mapped("librknnrt") == before);
  // Across the reader's 64 KiB chunks: the marker and the version cut at every place near a
  // boundary; a marker followed by no digit is skipped for a later one.
  TempDir d;
  for (size_t cut : {65536 - 25, 65536 - 19, 65536 - 18, 65536 - 17, 65536 - 2, 65536 + 3}) {
    std::string bytes(cut, 'x');
    bytes += "librknnrt version: abc librknnrt version: 2.5.10-rc1 (x)";
    bytes += std::string(1000, 'y');
    write_file(d.path / "lib.so", bytes);
    CHECK_MESSAGE(version_after_marker((d.path / "lib.so").string(), "librknnrt version: ") == "2.5.10-rc1", cut);
  }
}

TEST_CASE("rknn: describe maps no librknnrt (an engines directory, the system's copy); probe loads it once") {
  TempDir sys, w, dir;
  // The "system" copy (the board image's /usr/lib/librknnrt.so).
  fs::copy_file(rknnrt_lib("2.5.0"), sys.path / "librknnrt.so");
  const Manifest m = Manifest::parse(rknn_manifest_json("2.5.0", (sys.path / "librknnrt.so").string()));
  CHECK(in_child([&] {
          Loader l(loader_config(m, {plugins("rknn")}));
          const auto before = all_mapped();
          const EngineState s = l.describe("rknn-npu");
          if (!s.installed || s.usable != -1 || s.runtime_version != "2.5.0" || s.kind != "rknn") {
            std::fprintf(stderr, "describe: %s\n", s.reason.c_str());
            return 2;
          }
          for (int i = 0; i < 3; i++) l.describe("rknn-npu");  // asked again and again: still nothing
          int librknnrt = 0;
          for (const auto &p : all_mapped())
            if (!before.count(p) && p.find("librknnrt") != std::string::npos) librknnrt++;
          if (librknnrt != 0 || !mapped("librknnrt").empty()) return 3;
          const EngineState p = l.probe("rknn-npu");
          if (p.usable != 1 || p.runtime_version != "2.5.0") return 4;
          if (mapped("librknnrt").size() != 1 || mapped("librknnrt").count((sys.path / "librknnrt.so").string()) != 1)
            return 5;
          l.probe("rknn-npu");
          l.describe("rknn-npu");
          if (mapped("librknnrt").size() != 1) return 6;
          return 0;
        }) == 0);
  // Installed by the fetcher (the download is the library itself): found before the system's.
  {
    FetcherConfig c = fetcher(m, dir.str(), (fs::path(kFake) / "rknnrt-2.5.0").string());
    c.accepted_licences = {"rockchip"};
    Fetcher f(c);
    f.install(kRknnPack);
  }
  CHECK(in_child([&] {
          Loader l(loader_config(m, {plugins("rknn")}));
          l.add_search_path(dir.str());
          const auto loc = l.find_component(*m.component("rknnrt"));
          if (loc.dir.rfind(dir.str(), 0) != 0 || loc.version != "2.5.0") return 2;
          if (l.describe("rknn-npu").installed != true || !mapped("librknnrt").empty()) return 3;
          if (l.probe("rknn-npu").usable != 1 || mapped("librknnrt").size() != 1) return 4;
          if (mapped("librknnrt").begin()->rfind(dir.str(), 0) != 0) return 5;
          return 0;
        }) == 0);
}

TEST_CASE("rknn: a system copy older than min is not taken; DEPZ_RKNN_RUNTIME names the one file, unless privileged") {
  TempDir sys;
  fs::copy_file(rknnrt_lib("2.4.0"), sys.path / "librknnrt.so");
  const Manifest m = Manifest::parse(rknn_manifest_json("2.5.0", (sys.path / "librknnrt.so").string()));
  {
    Loader l(loader_config(m, {plugins("rknn")}));
    const EngineState s = l.describe("rknn-npu");
    CHECK_FALSE(s.installed);
    CHECK(s.reason ==
          "the installed rknnrt 2.4.0 is not a version this SDK accepts (from 2.5.0): depz engines install rknn");
    CHECK(s.details.at("found_version") == "2.4.0");
  }
  bool privileged = false;
  std::string env = rknnrt_lib("2.5.0");
  LoaderConfig c = loader_config(m, {plugins("rknn")});
  c.privileged = [&] { return privileged; };
  c.getenv = [&](const char *n) -> const char * { return std::string(n) == "DEPZ_RKNN_RUNTIME" ? env.c_str() : nullptr; };
  Loader l(c);
  auto loc = l.find_component(*m.component("rknnrt"));
  CHECK(loc.library == rknnrt_lib("2.5.0"));
  CHECK(loc.version == "2.5.0");
  CHECK(loc.preload == std::vector<std::string>{rknnrt_lib("2.5.0")});
  env = rknnrt_lib("2.4.0");  // the named file only: too old is refused, no other is looked for
  loc = l.find_component(*m.component("rknnrt"));
  CHECK(loc.dir.empty());
  CHECK(loc.refused_version == "2.4.0");
  CHECK(loc.refused_library == fs::absolute(rknnrt_lib("2.4.0")).lexically_normal().string());
  env = "/no/such/librknnrt.so";
  CHECK(l.find_component(*m.component("rknnrt")).dir.empty());
  env = rknnrt_lib("2.5.0");  // (one that would be taken)
  privileged = true;  // ignored: the search, here the (too old) system copy only
  loc = l.find_component(*m.component("rknnrt"));
  CHECK(loc.dir.empty());
  CHECK(loc.refused_version == "2.4.0");
}

// A system runtime (JetPack's TensorRT on a Jetson): the rknn stand-in's row made
// 'source': 'system', its own minimum below the component's, two files preloaded.
std::string system_manifest_json(const std::string &system_path) {
  json m = json::parse(rknn_manifest_json("2.5.0", system_path));
  json &row = m["components"]["rknnrt"]["platforms"][host_platform()];
  for (const char *k : {"url", "sha256", "size", "disk_size", "format", "files"}) row.erase(k);
  row["source"] = "system";
  row["system_package"] = "the board image (librknnrt)";
  row["runtime_min"] = "2.4.0";
  row["preload"] = {"librknnrt.so", "libextra.so"};
  return m.dump();
}

TEST_CASE("a system runtime: only its system paths, its own minimum, its preload files beside it; install names the system's package") {
  TempDir sys, dir;
  const fs::path lib = sys.path / "librknnrt.so";
  const Manifest m = Manifest::parse(system_manifest_json(lib.string()));
  const Component *c = m.component("rknnrt");
  const ComponentFile *row = c->for_platform(host_platform());
  REQUIRE(row != nullptr);
  CHECK(row->system());
  CHECK(row->url.empty());
  CHECK(row->system_package == "the board image (librknnrt)");
  CHECK(c->min_for(row) == "2.4.0");
  CHECK(c->min_for(nullptr) == "2.5.0");
  {  // a system row pins no hash or size, and names its library and system paths
    json bad = json::parse(system_manifest_json(lib.string()));
    bad["components"]["rknnrt"]["platforms"][host_platform()]["sha256"] = std::string(64, '0');
    CHECK(expect_error([&] { Manifest::parse(bad.dump()); }).code() == DEPZ_E_INVALID_ARGUMENT);
    bad = json::parse(system_manifest_json(lib.string()));
    bad["components"]["rknnrt"]["platforms"][host_platform()]["system_paths"] = json::array();
    CHECK(expect_error([&] { Manifest::parse(bad.dump()); }).code() == DEPZ_E_INVALID_ARGUMENT);
    bad = json::parse(system_manifest_json(lib.string()));
    bad["components"]["rknnrt"]["platforms"][host_platform()]["url"] = "https://example.invalid/x";
    CHECK(expect_error([&] { Manifest::parse(bad.dump()); }).code() == DEPZ_E_INVALID_ARGUMENT);
  }
  // Not on the system: an engines directory holding it is not searched; the reason names the package.
  fs::copy_file(rknnrt_lib("2.5.0"), dir.path / "librknnrt.so");
  {
    Loader l(loader_config(m, {plugins("rknn")}));
    l.add_search_path(dir.str());
    CHECK(l.find_component(*c).dir.empty());
    const EngineState s = l.describe("rknn-npu");
    CHECK_FALSE(s.installed);
    CHECK(s.reason == "the rknn engine's runtime comes with the board image (librknnrt), not found here");
    CHECK(s.details.at("looked_in") == json::array({lib.string()}));
    if (host_platform().rfind("linux-", 0) == 0) {  // no such processor here either: that is the reason
      Manifest needs = m;
      needs.needs_device = Manifest::builtin().needs_device;
      TempDir board;
      LoaderConfig nothing = loader_config(needs, {plugins("rknn")});
      nothing.host_root = board.str();
      const EngineState none = Loader(nothing).describe("rknn-npu");
      CHECK(none.reason.rfind("rknn-npu needs a Rockchip processor", 0) == 0);
      CHECK_FALSE(none.details.contains("looked_in"));
    }
    Fetcher f(fetcher(m, dir.str(), ""));
    const EngineError e = expect_error([&] { f.install(kRknnPack); });
    CHECK(e.code() == DEPZ_E_NOT_FOUND);
    CHECK(std::string(e.what()) ==
          "the rknn engine's runtime comes with the board image (librknnrt): install it with the system's package manager");
    const json listed = f.list().at("packs").at(0);
    CHECK(listed.at("installed") == false);
    CHECK(listed.at("components").at(0).at("source") == "system");
  }
  // There, 2.4.0 (below the component's 2.5.0, the row's own minimum): its preload files must all be beside it.
  fs::copy_file(rknnrt_lib("2.4.0"), lib);
  {
    Loader l(loader_config(m, {plugins("rknn")}));
    CHECK(l.find_component(*c).dir.empty());  // libextra.so missing
    CHECK(Fetcher(fetcher(m, dir.str(), "")).list().at("packs").at(0).at("installed") == false);
  }
  fs::copy_file(rknnrt_lib("2.4.0"), sys.path / "libextra.so");
  {
    Loader l(loader_config(m, {plugins("rknn")}));
    const auto loc = l.find_component(*c);
    CHECK(loc.dir == sys.str());
    CHECK(loc.version == "2.4.0");
    CHECK(loc.preload == std::vector<std::string>{lib.string(), (sys.path / "libextra.so").string()});
    const EngineState s = l.describe("rknn-npu");
    CHECK(s.installed);
    CHECK(s.runtime_version == "2.4.0");
    Fetcher f(fetcher(m, dir.str(), ""));
    f.install(kRknnPack);  // nothing to do
    CHECK(f.stats().bytes_downloaded == 0);
    const json comp = f.list().at("packs").at(0).at("components").at(0);
    CHECK(comp.at("installed") == true);
    CHECK(comp.at("version") == "2.4.0");
    CHECK(comp.at("library") == lib.string());
  }
}

// One system runtime line per row (a Jetson: JetPack 6's TensorRT 10.3 on CUDA 12, JetPack 7's
// 10.16 on CUDA 13): the row's runtime_below refuses the newer line's, which another pack's row takes.
TEST_CASE("a system row's own runtime_below: the system's runtime of another line is refused, with the row's bound") {
  TempDir sys;
  const fs::path lib = sys.path / "librknnrt.so";
  json mj = json::parse(system_manifest_json(lib.string()));
  mj["components"]["rknnrt"]["platforms"][host_platform()]["runtime_below"] = "2.5.0";
  mj["components"]["rknnrt"]["platforms"][host_platform()]["preload"] = {"librknnrt.so"};
  const Manifest m = Manifest::parse(mj.dump());
  const Component *c = m.component("rknnrt");
  const ComponentFile *row = c->for_platform(host_platform());
  REQUIRE(row != nullptr);
  CHECK(c->below_for(row) == "2.5.0");
  CHECK(c->below_for(nullptr) == c->below);
  fs::copy_file(rknnrt_lib("2.5.0"), lib);  // the next line's: at the row's bound, refused
  {
    Loader l(loader_config(m, {plugins("rknn")}));
    const auto loc = l.find_component(*c);
    CHECK(loc.dir.empty());
    CHECK(loc.refused_version == "2.5.0");
    const EngineState s = l.describe("rknn-npu");
    CHECK_FALSE(s.installed);
    CHECK(s.reason.find("2.5.0 is not a version this SDK accepts (from 2.4.0, below 2.5.0)") != std::string::npos);
    CHECK(s.details.at("accepted") == json({{"min", "2.4.0"}, {"below", "2.5.0"}}));
    // The list of the packs says the same (JetPack 6: tensorrt13 was "installed", by the file's name alone).
    TempDir dir;
    Fetcher f(fetcher(m, dir.str(), ""));
    const json pack = f.list().at("packs").at(0);
    CHECK(pack.at("installed") == false);
    CHECK(pack.at("components").at(0).at("installed") == false);
    CHECK(pack.at("components").at(0).at("version") == "2.5.0");
    CHECK(pack.at("components").at(0).at("library") == lib.string());
    const EngineError e = expect_error([&] { f.install(kRknnPack); });
    CHECK(e.code() == DEPZ_E_NOT_FOUND);
    CHECK(std::string(e.what()).find("; this system's is version 2.5.0: install it") != std::string::npos);
  }
  fs::remove(lib);
  fs::copy_file(rknnrt_lib("2.4.0"), lib);  // the row's own line: taken
  {
    Loader l(loader_config(m, {plugins("rknn")}));
    CHECK(l.find_component(*c).version == "2.4.0");
    CHECK(l.describe("rknn-npu").installed);
    TempDir dir;
    CHECK(Fetcher(fetcher(m, dir.str(), "")).list().at("packs").at(0).at("installed") == true);
  }
}

TEST_CASE("a pack without a runtime for this platform says so, not 'not installed'") {
  const Manifest m = Manifest::parse(rknn_manifest_json("2.5.0", "", "linux-elsewhere"));
  Loader l(loader_config(m, {plugins("rknn")}));
  const EngineState s = l.describe("rknn-npu");
  CHECK_FALSE(s.installed);
  CHECK(s.reason == "the rknn pack has no runtime for this platform (" + host_platform() + ")");
  CHECK(s.details.at("platforms") == json::array({"linux-elsewhere"}));
}

TEST_CASE("fetcher: a single-file component (librknnrt) needs its licence accepted; pack -> install --from") {
  TempDir dir, dir2, out;
  const Manifest m = Manifest::parse(rknn_manifest_json("2.5.0", ""));
  const std::string mirror = (fs::path(kFake) / "rknnrt-2.5.0").string();
  {
    Fetcher f(fetcher(m, dir.str(), mirror));
    const EngineError e = expect_error([&] { f.install(kRknnPack); });
    CHECK(e.code() == DEPZ_E_INVALID_ARGUMENT);
    CHECK(e.details().at("licence") == "rockchip");
    CHECK_FALSE(fs::exists(dir.path / "_downloads"));  // refused before any download
  }
  FetcherConfig c = fetcher(m, dir.str(), mirror);
  c.accepted_licences = {"rockchip"};
  Fetcher f(c);
  f.install(kRknnPack);
  const std::string sha = sha256_file(rknnrt_lib("2.5.0"));
  const fs::path cdir = dir.path / "_runtimes" / ("rknnrt-2.5.0-" + sha.substr(0, 16));
  CHECK(read_file(cdir / "librknnrt.so") == read_file(rknnrt_lib("2.5.0")));
  const json rec = json::parse(read_file(cdir / kComponentRecord));
  CHECK(rec.at("files") == json{{"librknnrt.so", sha}});
  CHECK(f.verify() == 1);
  // Offline: pack, then install --from into an empty directory: the same component.
  const std::string archive = (out.path / "engines.tar").string();
  f.pack(kRknnPack, archive);
  FetcherConfig c2 = fetcher(m, dir2.str(), "/nonexistent-mirror");
  c2.accepted_licences = {"rockchip"};
  Fetcher f2(c2);
  f2.install_from(archive);
  CHECK(read_file(dir2.path / "_runtimes" / ("rknnrt-2.5.0-" + sha.substr(0, 16)) / "librknnrt.so") ==
        read_file(rknnrt_lib("2.5.0")));
}

// ---- one ONNX Runtime per process -----------------------------------------------------

TEST_CASE("one ONNX Runtime per process: the resolver") {
  const std::vector<OrtCandidate> cpu_only = {{"ort-cpu", 0, {"onnx-cpu"}}};
  const std::vector<OrtCandidate> both = {{"ort-cpu", 0, {"onnx-cpu"}},
                                          {"ort-gpu-cuda12", 2, {"onnx-cpu", "onnx-cuda", "onnx-tensorrt"}}};
  std::string why;
  CHECK(resolve_ort_flavour(cpu_only, "", "onnx-cpu", &why) == "ort-cpu");
  CHECK(resolve_ort_flavour({}, "", "onnx-cpu", &why).empty());
  CHECK(why.empty());  // none installed: the caller says "engine pack not installed"
  // No installed build offers it (the CPU build and onnx-cuda): the reference's reason, loaded or not.
  CHECK(resolve_ort_flavour(cpu_only, "", "onnx-cuda", &why).empty());
  CHECK(why == "ONNX Runtime is installed but does not offer onnx-cuda on this host");
  CHECK(resolve_ort_flavour(cpu_only, "ort-cpu", "onnx-cuda", &why).empty());
  CHECK(why == "ONNX Runtime is installed but does not offer onnx-cuda on this host");
  // The GPU build serves onnx-cpu too: cpu + cuda12 resolve to the one ORT-GPU component.
  CHECK(resolve_ort_flavour(both, "", "onnx-cpu", &why) == "ort-gpu-cuda12");
  CHECK(resolve_ort_flavour(both, "", "onnx-cuda", &why) == "ort-gpu-cuda12");
  // Once one is loaded it stays the process's.
  CHECK(resolve_ort_flavour(both, "ort-cpu", "onnx-cpu", &why) == "ort-cpu");
  CHECK(resolve_ort_flavour(both, "ort-cpu", "onnx-cuda", &why).empty());
  CHECK(why == "unavailable in this process: another ONNX Runtime build is loaded (ort-cpu)");
}

TEST_CASE("the SDK's manifest: the migraphx pack - onnxruntime-migraphx 1.25.0 for Linux x86-64, glibc 2.38") {
  // AMD GPUs on Linux (engines.json packs.migraphx, components.ort-migraphx): the PyPI wheel, whose
  // provider needs the system's ROCm 7 and MIGraphX; its files need GLIBC 2.38 (readelf -V), more
  // than the wheel's manylinux_2_34 tag says.
  const Manifest &m = Manifest::builtin();
  const Pack *p = m.pack("migraphx");
  REQUIRE(p != nullptr);
  CHECK(p->plugin == "onnx");
  CHECK(p->engines == std::vector<std::string>{"onnx-migraphx"});
  CHECK(p->components == std::vector<std::string>{"ort-migraphx"});
  const Component *ort = m.component("ort-migraphx");
  REQUIRE(ort != nullptr);
  CHECK(ort->kind == "onnx");
  CHECK(ort->ort_flavour == "migraphx");
  CHECK(ort->version == "1.25.0");
  CHECK(ort->min_version == "1.19.0");
  CHECK(ort->serves == std::vector<std::string>{"onnx-cpu", "onnx-migraphx"});
  // more capable than the CPU build, below the CUDA 12 one (one ONNX Runtime per process)
  CHECK(ort->flavour_rank > m.component("ort-cpu")->flavour_rank);
  CHECK(ort->flavour_rank < m.component("ort-gpu-cuda12")->flavour_rank);
  CHECK(ort->platforms.size() == 1);
  const ComponentFile *row = ort->for_platform("linux-x86_64");
  REQUIRE(row != nullptr);
  CHECK(row->sha256 == "5c1dac156f98a9a20556bbc1e1c69d5ca1f78bad14d4953aa2b3cb2711507166");
  CHECK(row->glibc_min == "2.38");
  CHECK(row->library == "libonnxruntime.so.1.25.0");
  // the build's own file: a pip folder holding only libonnxruntime is not this build
  CHECK(std::find(row->files.begin(), row->files.end(), "onnxruntime/capi/libonnxruntime_providers_migraphx.so") !=
        row->files.end());
  CHECK(ort->for_platform("windows-amd64") == nullptr);
  CHECK(ort->for_platform("linux-aarch64") == nullptr);
  // a host of an older glibc (Ubuntu 22.04: 2.35) is refused with the reason; 24.04 (2.39) is not
  CHECK(host_refusal(*row, "linux-x86_64", "2.35") ==
        "the component needs glibc 2.38 or newer; this host has glibc 2.35");
  CHECK(host_refusal(*row, "linux-x86_64", "2.39").empty());
  // the engine is listed before the CPU engines in the order (describe_engines), as in the reference
  const auto at = [&](const char *slug) { return std::find(m.order.begin(), m.order.end(), slug) - m.order.begin(); };
  CHECK(at("onnx-migraphx") < at("openvino-CPU"));
  CHECK(at("onnx-migraphx") < at("onnx-cpu"));
  // onnx-rocm is no engine of the SDK (owner, 2026-12-05): in no list, no pack
  CHECK(std::find(m.order.begin(), m.order.end(), "onnx-rocm") == m.order.end());
  CHECK(std::find(m.order_arm.begin(), m.order_arm.end(), "onnx-rocm") == m.order_arm.end());
  CHECK(m.packs_of_engine("onnx-rocm").empty());
}

TEST_CASE("one ONNX Runtime per process: an AMD host - the MIGraphX build serves onnx-migraphx and onnx-cpu") {
  const Manifest &m = Manifest::builtin();
  const auto cand = [&](const char *name) {
    const Component *c = m.component(name);
    REQUIRE(c != nullptr);
    return OrtCandidate{c->name, c->flavour_rank, c->serves};
  };
  std::string why;
  const std::vector<OrtCandidate> amd = {cand("ort-cpu"), cand("ort-migraphx")};
  CHECK(resolve_ort_flavour(amd, "", "onnx-migraphx", &why) == "ort-migraphx");
  CHECK(resolve_ort_flavour(amd, "", "onnx-cpu", &why) == "ort-migraphx");  // the most capable serves the CPU too
  // only the CPU build: the reference's reason
  CHECK(resolve_ort_flavour({cand("ort-cpu")}, "", "onnx-migraphx", &why).empty());
  CHECK(why == "ONNX Runtime is installed but does not offer onnx-migraphx on this host");
  // the CUDA 12 build installed too: it is the process's, and it offers no MIGraphX
  CHECK(resolve_ort_flavour({cand("ort-cpu"), cand("ort-migraphx"), cand("ort-gpu-cuda12")}, "", "onnx-migraphx", &why)
            .empty());
  CHECK(why == "ONNX Runtime is installed but does not offer onnx-migraphx on this host");
}

TEST_CASE("a pip folder is the MIGraphX build only with its provider library: onnxruntime's CPU wheel is not") {
  TempDir w, pip;
  const Wheel wa = make_wheel(w.path, "1.2.3");
  json j = json::parse(manifest_json({{"cpu", "ort-a", "1.2.3", 0, {"onnx-cpu"}, &wa},
                                      {"migraphx", "ort-mx", "1.2.3", 7, {"onnx-cpu", "onnx-migraphx"}, &wa}}));
  j["components"]["ort-mx"]["platforms"][host_platform()]["files"] = {
      "fakert/capi/libonnxruntime.so.*", "fakert/capi/libonnxruntime_providers_migraphx.so"};
  const Manifest m = Manifest::parse(j.dump());
  fs::copy_file(runtime_lib("1.2.3"), pip.path / "libonnxruntime.so.1.2.3");
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(pip.str());
    CHECK(l.find_component(*m.component("ort-mx")).dir.empty());
    const EngineState mx = l.describe("onnx-migraphx");
    CHECK(mx.installed);
    CHECK(mx.reason == "ONNX Runtime is installed but does not offer onnx-migraphx on this host");
    CHECK(mx.details.at("install") == "depz engines install migraphx");
  }
  write_file((pip.path / "libonnxruntime_providers_migraphx.so").string(), "");
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(pip.str());
    CHECK(l.find_component(*m.component("ort-mx")).dir == pip.str());
    const EngineState mx = l.describe("onnx-migraphx");
    CHECK(mx.installed);
    CHECK(mx.reason.empty());
  }
}

TEST_CASE("fetcher: the migraphx pack on a host of glibc 2.35 is refused before any download") {
  if (host_platform() != "linux-x86_64") {
    MESSAGE("skipped: the migraphx pack has a row for linux-x86_64 only");
    return;
  }
  TempDir dir;
  FetcherConfig c = fetcher(Manifest::builtin(), dir.str(), "");
  c.glibc_override = "2.35";  // Ubuntu 22.04
  c.glibc_overridden = true;
  Fetcher f(c);
  const EngineError e = expect_error([&] { f.install({"migraphx"}); });
  CHECK(e.code() == DEPZ_E_UNSUPPORTED_PLATFORM);
  CHECK(std::string(e.what()) == "the component needs glibc 2.38 or newer; this host has glibc 2.35");
  CHECK(e.details().at("component") == "ort-migraphx");
  CHECK(f.stats().bytes_downloaded == 0);
}

// ---- the loader --------------------------------------------------------------------------

TEST_CASE("search order: added paths, DEPZ_ENGINE_PATH, the shared directory; DEPZ_ENGINE_PATH ignored when privileged") {
  const Manifest &m = Manifest::builtin();
  bool privileged = false;
  LoaderConfig c;
  c.manifest = &m;
  c.sdk_plugin_dirs = {"/nonexistent/plugins"};
  c.privileged = [&] { return privileged; };
  c.getenv = [](const char *n) -> const char * {
    return std::string(n) == "DEPZ_ENGINE_PATH" ? "/env/one:/env/two" : nullptr;
  };
  c.shared_dir = "/shared/engines";
  c.shared_dir_set = true;
  Loader l(c);
  l.add_search_path("/added/first");
  l.add_search_path("/added/second");
  CHECK(l.search_dirs() == std::vector<std::string>{"/added/first", "/added/second", "/env/one", "/env/two", "/shared/engines"});
  // AT_SECURE / setuid (simulated through the seam; a real setuid run needs root and is not
  // made): the environment's path is not trusted, as glibc ignores LD_LIBRARY_PATH.
  privileged = true;
  CHECK(l.search_dirs() == std::vector<std::string>{"/added/first", "/added/second", "/shared/engines"});
  CHECK(process_is_privileged() == false);  // this test process is not
}

TEST_CASE("Android: an APK's flat library folder holds the plugins and the app's runtime; iOS: the app's frameworks; others unchanged") {
  // engines.json rows_about: the plugins from <libdir>/depz-engines/, then <libdir> itself; the
  // app's runtime (delivery "app") in <libdir> after the added paths and DEPZ_ENGINE_PATH.
  const std::string libdir = "/data/app/ai.depz.sample/lib/x86_64";
  const std::string plugdir = libdir + "/depz-engines";
  CHECK(default_plugin_dirs("android-x86_64", plugdir) == std::vector<std::string>{plugdir, libdir});
  CHECK(default_plugin_dirs("android-arm64", plugdir) == std::vector<std::string>{plugdir, libdir});
  CHECK(default_app_lib_dirs("android-arm64", plugdir) == std::vector<std::string>{libdir});
  for (const char *p : {"linux-x86_64", "linux-aarch64", "macos-arm64", "windows-amd64"}) {
    CHECK(default_plugin_dirs(p, plugdir) == std::vector<std::string>{plugdir});
    CHECK(default_app_lib_dirs(p, plugdir).empty());
  }
  CHECK(default_app_lib_dirs("android-arm64", "").empty());
  // iOS: an app holds code only as frameworks, side by side in <App>/Frameworks
  const std::string in_framework = "/a/My.app/Frameworks/DepzInference.framework/depz-engines";
  CHECK(default_plugin_dirs("ios-arm64", in_framework) == std::vector<std::string>{"/a/My.app/Frameworks"});
  CHECK(default_app_lib_dirs("ios-arm64", in_framework) ==
        std::vector<std::string>{"/a/My.app/Frameworks/onnxruntime.framework"});
  CHECK(default_plugin_dirs("ios-arm64", "").empty());
  CHECK(default_app_lib_dirs("ios-arm64", "").empty());

  // The search order on Android: added paths, DEPZ_ENGINE_PATH, the app's folder, the shared one.
  {
    LoaderConfig c = loader_config(Manifest::builtin(), {});
    c.platform = "android-x86_64";
    c.getenv = [](const char *n) -> const char * { return std::string(n) == "DEPZ_ENGINE_PATH" ? "/env/one" : nullptr; };
    c.app_lib_dirs = {libdir};
    c.app_lib_dirs_set = true;
    c.shared_dir = "/shared/engines";
    Loader l(c);
    l.add_search_path("/added/first");
    CHECK(l.search_dirs() == std::vector<std::string>{"/added/first", "/env/one", libdir, "/shared/engines"});
  }

  // A real flat folder: the onnx plugin and the runtime side by side, as an APK installs them.
  TempDir flat, w;
  for (const auto &e : fs::directory_iterator(plugins("good"))) fs::copy_file(e.path(), flat.path / e.path().filename());
  fs::copy_file(runtime_lib("1.2.3"), flat.path / "libonnxruntime.so.1.2.3");
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  json mj = json::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  json &rows = mj["components"]["ort-test"]["platforms"];
  rows["android-x86_64"] = rows[host_platform()];
  rows["android-x86_64"]["delivery"] = "app";
  const Manifest m = Manifest::parse(mj.dump());
  const std::string plug = (flat.path / "depz-engines").string();
  CHECK(in_child([&] {
          LoaderConfig c = loader_config(m, default_plugin_dirs("android-x86_64", plug));
          c.platform = "android-x86_64";
          c.app_lib_dirs = default_app_lib_dirs("android-x86_64", plug);
          c.app_lib_dirs_set = true;
          Loader l(c);
          const EngineState s = l.describe("onnx-cpu");
          if (!s.installed || s.runtime_version != "1.2.3") {
            std::fprintf(stderr, "android describe: installed %d, runtime %s, reason %s\n", s.installed, s.runtime_version.c_str(),
                         s.reason.c_str());
            return 2;
          }
          const EngineState p = l.probe("onnx-cpu");
          if (p.usable != 1) {
            std::fprintf(stderr, "android probe: %s\n", p.reason.c_str());
            return 3;
          }
          if (mapped(flat.str() + "/libonnxruntime.so.1.2.3").size() != 1) return 4;
          return 0;
        }) == 0);
  // The same folder on a desktop platform: the plugin beside the libraries is not ours.
  CHECK(in_child([&] {
          json mh = json::parse(mj.dump());
          mh["components"]["ort-test"]["platforms"].erase("android-x86_64");
          const Manifest mhost = Manifest::parse(mh.dump());
          Loader l(loader_config(mhost, default_plugin_dirs(host_platform(), plug)));
          l.add_search_path(flat.str());  // the runtime found there; the plugin still not ours
          const EngineState s = l.describe("onnx-cpu");
          if (s.reason == "the onnx engine plugin is not part of this SDK build") return 0;
          std::fprintf(stderr, "desktop describe: installed %d, reason %s\n", s.installed, s.reason.c_str());
          return 2;
        }) == 0);
}

TEST_CASE("a component is found in the first directory that has it; the pinned version first") {
  TempDir a, b;
  // b holds the pinned 1.2.3 flat (as a pip folder), a holds 1.2.3 too: a wins (earlier).
  fs::copy_file(runtime_lib("1.2.3"), b.path / "libonnxruntime.so.1.2.3");
  fs::copy_file(runtime_lib("1.2.3"), a.path / "libonnxruntime.so.1.2.3");
  fs::copy_file(runtime_lib("1.3.0"), a.path / "libonnxruntime.so.1.3.0");  // above max_tested
  TempDir w;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  Loader l(loader_config(m, {plugins("good")}));
  l.add_search_path(a.str());
  l.add_search_path(b.str());
  auto loc = l.find_component(*m.component("ort-test"));
  CHECK(loc.dir == a.str());
  CHECK(loc.version == "1.2.3");
  CHECK(loc.pinned);
  // Only a newer one: taken, marked untested; one below min: never.
  TempDir c;
  fs::copy_file(runtime_lib("1.3.0"), c.path / "libonnxruntime.so.1.3.0");
  fs::copy_file(runtime_lib("1.0.0"), c.path / "libonnxruntime.so.1.0.0");
  Loader l2(loader_config(m, {plugins("good")}));
  l2.add_search_path(c.str());
  loc = l2.find_component(*m.component("ort-test"));
  CHECK(loc.version == "1.3.0");
  CHECK(loc.untested);
}

TEST_CASE("a pip folder is the ONNX Runtime build whose files are all there: a CPU wheel is not the CUDA build") {
  // onnxruntime's CPU wheel and onnxruntime-gpu's both hold libonnxruntime; only the GPU one
  // holds the CUDA provider. The reference asks ONNX Runtime for its providers: the CPU wheel's
  // folder offers no onnx-cuda, and the CPU build (not the CUDA one) serves onnx-cpu.
  TempDir w, pip;
  const Wheel wa = make_wheel(w.path, "1.2.3");
  json j = json::parse(manifest_json({{"cpu", "ort-a", "1.2.3", 0, {"onnx-cpu"}, &wa},
                                      {"gpu", "ort-b", "1.2.3", 1, {"onnx-cpu", "onnx-cuda"}, &wa}}));
  j["components"]["ort-b"]["platforms"][host_platform()]["files"] = {
      "fakert/capi/libonnxruntime.so.*", "fakert/capi/libonnxruntime_providers_cuda.so"};
  const Manifest m = Manifest::parse(j.dump());
  fs::copy_file(runtime_lib("1.2.3"), pip.path / "libonnxruntime.so.1.2.3");
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(pip.str());
    CHECK(l.find_component(*m.component("ort-a")).dir == pip.str());
    CHECK(l.find_component(*m.component("ort-b")).dir.empty());
    // the reference: ONNX Runtime installed, its providers lack CUDA
    const EngineState cuda = l.describe("onnx-cuda");
    CHECK(cuda.installed);
    CHECK(cuda.reason == "ONNX Runtime is installed but does not offer onnx-cuda on this host");
    CHECK(cuda.runtime_version == "1.2.3");
    CHECK(cuda.details.at("install") == "depz engines install gpu");
    const EngineState cpu = l.describe("onnx-cpu");
    CHECK(cpu.installed);
    CHECK(cpu.reason.empty());
  }
  // The provider library there too (onnxruntime-gpu's folder): the CUDA build, the most capable.
  write_file((pip.path / "libonnxruntime_providers_cuda.so").string(), "");
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(pip.str());
    CHECK(l.find_component(*m.component("ort-b")).dir == pip.str());
    CHECK(l.describe("onnx-cuda").installed);
  }
}

TEST_CASE("a pip folder's build is the wheel whose RECORD has its core library: a CPU wheel over a GPU one") {
  // onnxruntime installed over onnxruntime-gpu: the GPU wheel's provider libraries stay beside the
  // CPU wheel's libonnxruntime, whose providers have no CUDA (the reference's
  // get_available_providers: Azure, CPU). Both dist-infos list the core library; only the CPU
  // one's RECORD has the hash of the file there now, so the folder is the CPU build.
  TempDir w, site;
  const Wheel wa = make_wheel(w.path, "1.2.3");
  json j = json::parse(manifest_json({{"cpu", "ort-a", "1.2.3", 0, {"onnx-cpu"}, &wa},
                                      {"gpu", "ort-b", "1.2.3", 1, {"onnx-cpu", "onnx-cuda"}, &wa}}));
  const std::string plat = host_platform();
  j["components"]["ort-a"]["platforms"][plat]["url"] = "https://example.invalid/onnxruntime-1.2.3-cp312-none-any.whl";
  j["components"]["ort-b"]["platforms"][plat]["url"] = "https://example.invalid/onnxruntime_gpu-1.2.3-cp312-none-any.whl";
  j["components"]["ort-b"]["platforms"][plat]["files"] = {
      "fakert/capi/libonnxruntime.so.*", "fakert/capi/libonnxruntime_providers_cuda.so"};
  const Manifest m = Manifest::parse(j.dump());
  const fs::path capi = site.path / "onnxruntime" / "capi";
  fs::create_directories(capi);
  fs::copy_file(runtime_lib("1.2.3"), capi / "libonnxruntime.so.1.2.3");
  write_file((capi / "libonnxruntime_providers_cuda.so").string(), "left by onnxruntime-gpu");
  const std::string hex = sha256_file((capi / "libonnxruntime.so.1.2.3").string());
  std::string b64;  // RECORD's urlsafe base64 without padding
  {
    static const char k[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::vector<int> v;
    for (size_t i = 0; i < hex.size(); i += 2) v.push_back(std::stoi(hex.substr(i, 2), nullptr, 16));
    for (size_t i = 0; i < v.size(); i += 3) {
      const int n = (v[i] << 16) | (i + 1 < v.size() ? v[i + 1] << 8 : 0) | (i + 2 < v.size() ? v[i + 2] : 0);
      b64 += k[(n >> 18) & 63];
      b64 += k[(n >> 12) & 63];
      if (i + 1 < v.size()) b64 += k[(n >> 6) & 63];
      if (i + 2 < v.size()) b64 += k[n & 63];
    }
  }
  auto record = [&](const std::string &dist, const std::string &hash) {
    fs::create_directories(site.path / (dist + "-1.2.3.dist-info"));
    write_file((site.path / (dist + "-1.2.3.dist-info") / "RECORD").string(),
               "onnxruntime/__init__.py,sha256=abc,10\nonnxruntime/capi/libonnxruntime.so.1.2.3,sha256=" + hash +
                   ",123\n");
  };
  record("onnxruntime_gpu", "notthehashofthefileherenow");  // the GPU wheel's core library, overwritten
  record("onnxruntime", b64);                                // the CPU wheel's: the file there now
  CHECK(pip_distribution_of((capi / "libonnxruntime.so.1.2.3").string()) == "onnxruntime");
  // names compared as PEP 503 does: case and '-' / '.' / '_' do not matter
  CHECK(canonical_distribution_name("ONNXRuntime_GPU") == canonical_distribution_name("onnxruntime-gpu"));
  CHECK(canonical_distribution_name("onnxruntime.gpu") == "onnxruntime_gpu");
  CHECK(canonical_distribution_name("onnxruntime--_gpu") == "onnxruntime_gpu");
  CHECK(canonical_distribution_name("onnxruntime") != canonical_distribution_name("onnxruntime_gpu"));
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(capi.string());
    CHECK(l.find_component(*m.component("ort-b")).dir.empty());  // not the CUDA build
    CHECK(l.find_component(*m.component("ort-a")).dir == capi.string());
    const EngineState cuda = l.describe("onnx-cuda");
    CHECK(cuda.installed);
    // the CPU wheel replaced the GPU wheel's core library: the reason names both
    CHECK(cuda.reason ==
          "ONNX Runtime is installed but does not offer onnx-cuda on this host (installed by onnxruntime over onnxruntime-gpu)");
    CHECK(l.describe("onnx-cpu").reason.empty());
  }
  // The GPU wheel installed over the CPU one: its RECORD has the file's hash - the CUDA build.
  record("onnxruntime_gpu", b64);
  record("onnxruntime", "notthehashofthefileherenow");
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(capi.string());
    CHECK(l.find_component(*m.component("ort-b")).dir == capi.string());
  }
  // onnxruntime-directml installed over onnxruntime-gpu (pip of [cuda12-bundled,dml] at once, the
  // Windows walk): the core library is DirectML's, so the folder is not the CUDA build and
  // onnx-cuda says so, whatever provider libraries the GPU wheel left beside it.
  record("onnxruntime_gpu", "notthehashofthefileherenow");
  record("onnxruntime", "notthehashofthefileherenow");
  record("onnxruntime_directml", b64);
  CHECK(pip_distribution_of((capi / "libonnxruntime.so.1.2.3").string()) == "onnxruntime_directml");
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(capi.string());
    CHECK(l.find_component(*m.component("ort-b")).dir.empty());
    // not available, with a reason (here no build of this manifest owns the library)
    const EngineState cuda = l.describe("onnx-cuda");
    CHECK_FALSE(cuda.reason.empty());
    const bool says_why = cuda.reason.find("onnx-cuda") != std::string::npos || cuda.reason.find("not installed") != std::string::npos;
    CHECK(says_why);
  }
  fs::remove_all(site.path / "onnxruntime_directml-1.2.3.dist-info");
  record("onnxruntime_gpu", b64);
  // No dist-info: the files decide, as before.
  fs::remove_all(site.path / "onnxruntime_gpu-1.2.3.dist-info");
  fs::remove_all(site.path / "onnxruntime-1.2.3.dist-info");
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(capi.string());
    CHECK(l.find_component(*m.component("ort-b")).dir == capi.string());
  }
}

// A file's SHA-256 as RECORD writes it: urlsafe base64 without padding.
std::string record_hash_of(const fs::path &file) {
  static const char k[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  const std::string hex = sha256_file(file.string());
  std::vector<int> v;
  for (size_t i = 0; i < hex.size(); i += 2) v.push_back(std::stoi(hex.substr(i, 2), nullptr, 16));
  std::string out;
  for (size_t i = 0; i < v.size(); i += 3) {
    const int n = (v[i] << 16) | (i + 1 < v.size() ? v[i + 1] << 8 : 0) | (i + 2 < v.size() ? v[i + 2] : 0);
    out += k[(n >> 18) & 63];
    out += k[(n >> 12) & 63];
    if (i + 1 < v.size()) out += k[(n >> 6) & 63];
    if (i + 2 < v.size()) out += k[n & 63];
  }
  return out;
}

TEST_CASE("onnx-cuda's reason names the build that replaced the CUDA build's files in a pip folder") {
  // pip of [cuda12-bundled,dml] at once (the Windows walk): onnxruntime-directml installed over
  // onnxruntime-gpu. The folder is the DirectML build; onnx-cuda says which wheel owns the core
  // library and whose files it replaced (the reference's registry.ort_distributions).
  TempDir w, site;
  const Wheel wa = make_wheel(w.path, "1.2.3");
  json j = json::parse(manifest_json({{"cpu", "ort-a", "1.2.3", 0, {"onnx-cpu"}, &wa},
                                      {"dml", "ort-c", "1.2.3", 1, {"onnx-cpu", "onnx-dml"}, &wa},
                                      {"gpu", "ort-b", "1.2.3", 2, {"onnx-cpu", "onnx-cuda"}, &wa}}));
  const std::string plat = host_platform();
  j["components"]["ort-a"]["platforms"][plat]["url"] = "https://example.invalid/onnxruntime-1.2.3-cp312-none-any.whl";
  j["components"]["ort-b"]["platforms"][plat]["url"] = "https://example.invalid/onnxruntime_gpu-1.2.3-cp312-none-any.whl";
  j["components"]["ort-c"]["platforms"][plat]["url"] = "https://example.invalid/onnxruntime_directml-1.2.3-cp312-none-any.whl";
  const Manifest m = Manifest::parse(j.dump());
  const fs::path capi = site.path / "onnxruntime" / "capi";
  fs::create_directories(capi);
  const fs::path core = capi / "libonnxruntime.so.1.2.3";
  fs::copy_file(runtime_lib("1.2.3"), core);
  const std::string good = record_hash_of(core);
  auto record = [&](const std::string &dist, const std::string &hash) {
    fs::create_directories(site.path / (dist + "-1.2.3.dist-info"));
    write_file((site.path / (dist + "-1.2.3.dist-info") / "RECORD").string(),
               "onnxruntime/__init__.py,sha256=abc,10\nonnxruntime/capi/libonnxruntime.so.1.2.3,sha256=" + hash + ",123\n");
  };
  record("onnxruntime_gpu", "notthehashofthefileherenow");
  record("onnxruntime_directml", good);
  fs::create_directories(site.path / "onnxruntime_extensions-1.2.3.dist-info");  // lists no core library
  write_file((site.path / "onnxruntime_extensions-1.2.3.dist-info" / "RECORD").string(), "onnxruntime_extensions/x.py,sha256=a,1\n");
  std::vector<std::string> replaced;
  CHECK(pip_distribution_of(core.string(), nullptr, "onnxruntime", &replaced) == "onnxruntime_directml");
  CHECK(replaced == std::vector<std::string>{"onnxruntime_gpu"});
  CHECK(ort_replaced_note(core.string()) == " (installed by onnxruntime-directml over onnxruntime-gpu)");
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(capi.string());
    CHECK(l.find_component(*m.component("ort-c")).dir == capi.string());
    CHECK(l.find_component(*m.component("ort-b")).dir.empty());
    const EngineState cuda = l.describe("onnx-cuda");
    CHECK(cuda.installed);
    CHECK(cuda.reason ==
          "ONNX Runtime is installed but does not offer onnx-cuda on this host (installed by onnxruntime-directml over onnxruntime-gpu)");
    CHECK(l.describe("onnx-dml").reason.empty());
  }
  // The CPU wheel over both: it owns the file, both others are named, sorted.
  record("onnxruntime_directml", "notthehashofthefileherenow");
  record("onnxruntime", good);
  CHECK(ort_replaced_note(core.string()) == " (installed by onnxruntime over onnxruntime-directml, onnxruntime-gpu)");
  // One build alone: nothing was replaced, the reason as before.
  fs::remove_all(site.path / "onnxruntime_gpu-1.2.3.dist-info");
  fs::remove_all(site.path / "onnxruntime_directml-1.2.3.dist-info");
  CHECK(pip_distribution_of(core.string(), nullptr, "onnxruntime", &replaced) == "onnxruntime");
  CHECK(replaced.empty());
  CHECK(ort_replaced_note(core.string()).empty());
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(capi.string());
    CHECK(l.describe("onnx-cuda").reason == "ONNX Runtime is installed but does not offer onnx-cuda on this host");
  }
  // No RECORD owns the file (a changed file): no owner, no note.
  record("onnxruntime", "notthehashofthefileherenow");
  CHECK(ort_replaced_note(core.string()).empty());
  CHECK(ort_replaced_note("").empty());
}

TEST_CASE("a pip folder's ONNX Runtime of another version: taken within the range, by its own version; outside it, named") {
  // Python 3.10 resolves onnxruntime 1.23.2 (no newer cp310 wheels): the SDK pins 1.26.0 and
  // accepts from 1.19.0. The pip folder's runtime is taken by its own version within the range;
  // one outside it is named with its version, never "engine pack not installed".
  TempDir w, newer, older;
  const Wheel wa = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-a", "1.2.3", 0, {"onnx-cpu"}, &wa}}));
  fs::copy_file(runtime_lib("1.3.0"), newer.path / "libonnxruntime.so.1.3.0");
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(newer.str());
    const EngineState s = l.describe("onnx-cpu");
    CHECK(s.installed);
    CHECK(s.reason.empty());
    CHECK(s.runtime_version == "1.3.0");
    CHECK(s.untested);  // above max_tested 1.2.9
  }
  fs::copy_file(runtime_lib("1.0.0"), older.path / "libonnxruntime.so.1.0.0");
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(older.str());
    const EngineState s = l.describe("onnx-cpu");
    CHECK(s.installed);
    CHECK(s.reason.rfind("ONNX Runtime 1.0.0 is older than this SDK supports (1.1.0 or newer)", 0) == 0);
    CHECK(s.details.at("found_version") == "1.0.0");
    CHECK(s.runtime_version == "1.0.0");
  }
}

TEST_CASE("an engine that needs a newer runtime (engine_runtime_min): not available below it, the reference's reason") {
  // F-mac-07: Python 3.10's onnxruntime 1.23.2 runs part of a model on the CPU under CoreML;
  // onnx-coreml is described not available there (onnx-cpu of the same runtime is).
  TempDir w, older, newer;
  const Wheel wa = make_wheel(w.path, "1.2.3");
  json j = json::parse(manifest_json({{"cpu", "ort-a", "1.2.3", 0, {"onnx-cpu", "onnx-coreml"}, &wa}}));
  j["engine_runtime_min"] = {{"onnx-coreml", {{"kind", "onnx"}, {"version", "1.3.0"}, {"reason", "runs only part of a model on CoreML"}}}};
  const Manifest m = Manifest::parse(j.dump());
  CHECK(m.runtime_min.at("onnx-coreml").version == "1.3.0");
  fs::copy_file(runtime_lib("1.2.3"), older.path / "libonnxruntime.so.1.2.3");
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(older.str());
    const EngineState c = l.describe("onnx-coreml");
    CHECK(c.installed);
    CHECK(c.reason == "ONNX Runtime 1.2.3 runs only part of a model on CoreML");
    CHECK(c.details.at("needs") == "1.3.0");
    CHECK(c.details.at("found_version") == "1.2.3");
    CHECK(l.describe("onnx-cpu").reason.empty());
  }
  fs::copy_file(runtime_lib("1.3.0"), newer.path / "libonnxruntime.so.1.3.0");
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(newer.str());
    CHECK(l.describe("onnx-coreml").reason.empty());
  }
}

// /etc/ld.so.cache in glibc's "glibc-ld.so.cache1.1" format under `root`: (name, path, flags).
void write_ld_cache(const fs::path &root, const std::vector<std::tuple<std::string, std::string, int>> &entries) {
  std::string strings;
  std::vector<std::pair<uint32_t, uint32_t>> offsets;
  const size_t head = 48 + 24 * entries.size();
  for (const auto &[name, path, flags] : entries) {
    const auto k = static_cast<uint32_t>(head + strings.size());
    strings += name + '\0';
    const auto v = static_cast<uint32_t>(head + strings.size());
    strings += path + '\0';
    offsets.push_back({k, v});
  }
  auto u32 = [](std::string &out, uint32_t x) { out.append(reinterpret_cast<const char *>(&x), 4); };
  std::string data = "glibc-ld.so.cache1.1";
  u32(data, static_cast<uint32_t>(entries.size()));
  u32(data, static_cast<uint32_t>(strings.size()));
  data.append(8, '\0');   // flags, padding, extension offset
  data.append(12, '\0');  // unused
  for (size_t i = 0; i < entries.size(); i++) {
    u32(data, static_cast<uint32_t>(std::get<2>(entries[i])));
    u32(data, offsets[i].first);
    u32(data, offsets[i].second);
    data.append(12, '\0');  // osversion, hwcap
  }
  write_file(root / "etc" / "ld.so.cache", data + strings);
}

int arch_flags() {
#if defined(__x86_64__)
  return 0x0303;
#elif defined(__aarch64__)
  return 0x0a03;
#else
  return 0x0003;
#endif
}

// A library file at `path` under `root`; with `target` a link to that file name beside it.
void fake_lib(const fs::path &root, const std::string &path, const std::string &target = "") {
  const fs::path p = root / fs::path(path).relative_path();
  if (target.empty()) {
    write_file(p, "\x7f" "ELF");
  } else {
    write_file(p.parent_path() / target, "\x7f" "ELF");
    fs::create_symlink(target, p);
  }
}

TEST_CASE("a CUDA pack's engine: not available without the NVIDIA driver, nor a lean pack without the line's libraries") {
  // F-win-17 / F-cloud-02 / F-cloud-06: onnx-cuda was described available on a host without a
  // driver, with a driver older than its CUDA line, or with a lean cudaNN pack and no system
  // cuBLAS / cuDNN, and refused when made. Describe finds them from files and loads nothing
  // (a fake host root here); the reference's words (cuda_libs.installed_cuda_refusal).
  TempDir w, site, root;
  const Wheel wa = make_wheel(w.path, "1.2.3");
  json j = json::parse(manifest_json({{"cuda12", "ort-a", "1.2.3", 0, {"onnx-cpu", "onnx-cuda"}, &wa}}));
  j["packs"]["cuda12"]["cuda"] = 12;
  j["cuda_lines"] = {{"lines", {{{"major", 12},
                                 {"probe_libs", {{"linux", {"libdepz-no-such-cublasLt.so.12"}},
                                                 {"windows", {"depz-no-such-cublasLt64_12.dll"}}}},
                                  {"min_driver", {{"linux", {525, 60}}, {"windows", {580, 0}}}}}}}};
  j["cuda_lines"]["default"] = 12;
  const Manifest m = Manifest::parse(j.dump());
  CHECK(m.cuda_probe_libs.at(12).at("linux").size() == 1);
  CHECK(m.cuda_min_driver.at(12).at("linux") == "525.60");
  CHECK(m.cuda_min_driver.at(12).at("windows") == "580.00");
  CHECK(m.cuda_default == 12);
  fs::copy_file(runtime_lib("1.2.3"), site.path / "libonnxruntime.so.1.2.3");
  auto describe = [&] {
    LoaderConfig c = loader_config(m, {plugins("good")});
    c.host_root = root.str();
    Loader l(c);
    l.add_search_path(site.str());
    return l.describe("onnx-cuda");
  };
  {
    const EngineState s = describe();  // nothing in the root
    CHECK(s.reason == "no NVIDIA driver: libcuda.so.1 not found");
    CHECK(s.details.at("driver") == "libcuda.so.1");
  }
  // a driver older than the line, its version in the library's name
  write_ld_cache(root.path, {{"libcuda.so.1", "/usr/lib/x86_64-linux-gnu/libcuda.so.1", arch_flags()}});
  fake_lib(root.path, "/usr/lib/x86_64-linux-gnu/libcuda.so.1", "libcuda.so.520.61.05");
  {
    const EngineState s = describe();
    CHECK(s.reason == "the NVIDIA driver is 520.61.05; CUDA 12 needs driver 525.60 or newer");
    CHECK(s.details.at("driver_version") == "520.61.05");
    CHECK(s.details.at("driver_min") == "525.60");
  }
  // /proc says a newer one: the lean pack's libraries are looked for next
  write_file(root.path / "proc" / "driver" / "nvidia" / "version",
             "NVRM version: NVIDIA UNIX Open Kernel Module for x86_64  580.65.06  Release Build  (dvs-builder@U22)\n");
  {
    const EngineState s = describe();
    // the build's words (F-win-26): what brings them and NVIDIA's installers as the other way
    CHECK(s.reason == "CUDA 12 runtime libraries not loadable: libdepz-no-such-cublasLt.so.12; install them with "
                      "depz engines install cuda12-bundled, or install NVIDIA's CUDA 12 Toolkit and cuDNN 9 for "
                      "CUDA 12 with their library folders on the loader's path (ldconfig or LD_LIBRARY_PATH)");
    CHECK(s.reason == missing_runtime_message(12, {"libdepz-no-such-cublasLt.so.12"}, false,
                                              "depz engines install cuda12-bundled", {}));
    CHECK(s.details.at("missing") == json::array({"libdepz-no-such-cublasLt.so.12"}));
    CHECK(s.details.at("install") == "depz engines install cuda12-bundled");
    CHECK(s.details.at("unlisted") == json::array());
  }
  // already mapped: there
  write_file(root.path / "proc" / "self" / "maps",
             "7f00-7f10 r-xp 00000000 08:01 42 /site/nvidia/cublas/lib/libdepz-no-such-cublasLt.so.12.8.4.1\n");
  CHECK(describe().reason.empty());
}

TEST_CASE("a CUDA pack's engine is checked on the CUDA line of the runtime found, not the pack's") {
  // F-cloud-08: pip's onnxruntime-gpu 1.32 (a CUDA 13 build) is accepted by the lean cuda12
  // pack's component (min 1.19, no below), and was checked as CUDA 12: "CUDA 12 runtime libraries
  // not found" on a CUDA 13 host, available on a driver too old for CUDA 13. The onnx plugin
  // takes the line from the version (cuda_line_of: first_ort_minor); describe does the same.
  // Here the fake runtime 1.2.3 is "a CUDA 13 build" (line 13's first minor is 2).
  TempDir w, site, root;
  const Wheel wa = make_wheel(w.path, "1.2.3");
  json j = json::parse(manifest_json({{"cuda12", "ort-a", "1.2.3", 0, {"onnx-cpu", "onnx-cuda"}, &wa}}));
  j["packs"]["cuda12"]["cuda"] = 12;
  // the lean pack of line 13 (NHC3 recheck nit: details "pack" names it, not cuda12)
  j["packs"]["cuda13"] = j["packs"]["cuda12"];
  j["packs"]["cuda13"]["cuda"] = 13;
  j["packs"]["cuda13"]["engines"] = {"onnx-cpu"};
  j["cuda_lines"] = {{"lines", {{{"major", 12}, {"first_ort_minor", 0},
                                 {"probe_libs", {{"linux", {"libdepz-no-such-cublasLt.so.12"}},
                                                 {"windows", {"depz-no-such-cublasLt64_12.dll"}}}},
                                 {"min_driver", {{"linux", {525, 60}}, {"windows", {528, 33}}}}},
                                {{"major", 13}, {"first_ort_minor", 2},
                                 {"probe_libs", {{"linux", {"libdepz-no-such-cublasLt.so.13"}},
                                                 {"windows", {"depz-no-such-cublasLt64_13.dll"}}}},
                                 {"min_driver", {{"linux", {580, 65}}, {"windows", {580, 0}}}}}}}};
  j["cuda_lines"]["default"] = 12;
  const Manifest m = Manifest::parse(j.dump());
  CHECK(m.cuda_first_ort_minor == std::map<int, int>{{12, 0}, {13, 2}});
  fs::copy_file(runtime_lib("1.2.3"), site.path / "libonnxruntime.so.1.2.3");
  auto describe = [&] {
    LoaderConfig c = loader_config(m, {plugins("good")});
    c.host_root = root.str();
    Loader l(c);
    l.add_search_path(site.str());
    return l.describe("onnx-cuda");
  };
  write_ld_cache(root.path, {{"libcuda.so.1", "/usr/lib/x86_64-linux-gnu/libcuda.so.1", arch_flags()}});
  fake_lib(root.path, "/usr/lib/x86_64-linux-gnu/libcuda.so.1", "libcuda.so.575.57.08");
  {
    // new enough for CUDA 12, not for the runtime's CUDA 13
    const EngineState s = describe();
    CHECK(s.reason == "the NVIDIA driver is 575.57.08; CUDA 13 needs driver 580.65 or newer");
    CHECK(s.details.at("cuda") == 13);
    CHECK(s.details.at("driver_min") == "580.65");
    CHECK(s.details.at("pack") == "cuda13");
  }
  write_file(root.path / "proc" / "driver" / "nvidia" / "version",
             "NVRM version: NVIDIA UNIX Open Kernel Module for x86_64  580.65.06  Release Build  (dvs-builder@U22)\n");
  {
    const EngineState s = describe();
    CHECK(s.reason == missing_runtime_message(13, {"libdepz-no-such-cublasLt.so.13"}, false,
                                              "depz engines install cuda13-bundled", {}));
    CHECK(s.details.at("install") == "depz engines install cuda13-bundled");
    CHECK(s.details.at("cuda") == 13);
    CHECK(s.details.at("pack") == "cuda13");
  }
  write_file(root.path / "proc" / "self" / "maps",
             "7f00-7f10 r-xp 00000000 08:01 42 /site/nvidia/cu13/lib/libdepz-no-such-cublasLt.so.13.0.2\n");
  CHECK(describe().reason.empty());
}

TEST_CASE("the CUDA line of a runtime found: ONNX Runtime's version, TensorRT's folder or pip dist-info") {
  const std::map<int, int> first{{12, 19}, {13, 27}};
  auto onnx = [&](const std::string &version) {
    ComponentLocation l;
    l.version = version;
    return runtime_cuda_line("onnx", l, first);
  };
  CHECK(onnx("1.22.0") == 12);
  CHECK(onnx("1.26.9") == 12);
  CHECK(onnx("1.27.0") == 13);
  CHECK(onnx("1.32.0") == 13);
  CHECK(onnx("1.18.1") == 0);  // older than every line: the pack's
  CHECK(onnx("2.0.0") == 0);
  CHECK(onnx("") == 0);
  TempDir site, engines;
  auto trt = [&](const fs::path &dir) {
    ComponentLocation l;
    l.dir = dir.string();
    l.version = "10.16.1.11";
    return runtime_cuda_line("tensorrt", l, first);
  };
  // a pack's component folder
  fs::create_directories(engines.path / "_runtimes" / "tensorrt-cu13-10.16.1.11-0123456789abcdef");
  CHECK(trt(engines.path / "_runtimes" / "tensorrt-cu13-10.16.1.11-0123456789abcdef") == 13);
  CHECK(trt(engines.path / "_runtimes" / "tensorrt-cu13-10.16.1.11-0123456789abcdef" / "") == 13);
  fs::create_directories(engines.path / "_runtimes" / "tensorrt-cu12-10.16.1.11-0123456789abcdef");
  CHECK(trt(engines.path / "_runtimes" / "tensorrt-cu12-10.16.1.11-0123456789abcdef") == 12);
  // pip: site-packages/tensorrt_libs, the line from the one tensorrt_cuNN_libs dist-info beside it
  fs::create_directories(site.path / "tensorrt_libs");
  CHECK(trt(site.path / "tensorrt_libs") == 0);
  fs::create_directories(site.path / "tensorrt_cu13_bindings-10.16.1.11.dist-info");
  CHECK(trt(site.path / "tensorrt_libs") == 0);  // the bindings do not hold the library
  fs::create_directories(site.path / "tensorrt_cu13_libs-10.16.1.11.dist-info");
  CHECK(trt(site.path / "tensorrt_libs") == 13);
  fs::create_directories(site.path / "tensorrt_cu12_libs-10.16.1.11.dist-info");
  CHECK(trt(site.path / "tensorrt_libs") == 0);  // two lines: it does not say
  // another kind, or no folder
  ComponentLocation none;
  CHECK(runtime_cuda_line("tensorrt", none, first) == 0);
  CHECK(runtime_cuda_line("openvino", none, first) == 0);
}

TEST_CASE("the installed level's NVIDIA files: ld.so.cache, /proc, the library's name, the default folders") {
  TempDir root;
  const std::string r = root.str();
  CHECK(library_file("libcuda.so.1", r, "").empty());
  CHECK(nvidia_driver_version("libcuda.so.1", r).empty());
  // a cache that cannot be read: nothing, no throw
  write_file(root.path / "etc" / "ld.so.cache", "not a cache");
  CHECK(ld_cache_paths("libcuda.so.1", r).empty());
  // a Jetson: tegra/ in the cache (ld.so.conf.d), libcuda.so.1 -> libcuda.so.1.1, no /proc;
  // WSL alike (a plain file in /usr/lib/wsl/lib): found, version unknown, never refused
  write_ld_cache(root.path, {{"libcuda.so.1", "/usr/lib/i386-linux-gnu/libcuda.so.1", 0x0003},
                             {"libcuda.so.1", "/usr/lib/aarch64-linux-gnu/tegra/libcuda.so.1", arch_flags()},
                             {"libcuda.so.1", "/usr/lib/wsl/lib/libcuda.so.1", arch_flags()}});
  CHECK(ld_cache_paths("libcuda.so.1", r) ==
        std::vector<std::string>{"/usr/lib/aarch64-linux-gnu/tegra/libcuda.so.1", "/usr/lib/wsl/lib/libcuda.so.1"});
  fake_lib(root.path, "/usr/lib/aarch64-linux-gnu/tegra/libcuda.so.1", "libcuda.so.1.1");
  CHECK(library_file("libcuda.so.1", r, "") == "/usr/lib/aarch64-linux-gnu/tegra/libcuda.so.1");
  CHECK(nvidia_driver_version("/usr/lib/aarch64-linux-gnu/tegra/libcuda.so.1", r).empty());
  fs::remove(root.path / "usr/lib/aarch64-linux-gnu/tegra/libcuda.so.1");
  fake_lib(root.path, "/usr/lib/wsl/lib/libcuda.so.1");
  CHECK(library_file("libcuda.so.1", r, "") == "/usr/lib/wsl/lib/libcuda.so.1");
  CHECK(nvidia_driver_version("/usr/lib/wsl/lib/libcuda.so.1", r).empty());
  CHECK(cuda_driver_version_refusal("", 13, "580.65").empty());
  // the version from the library's name, then /proc over it
  fake_lib(root.path, "/opt/drv/libcuda.so.1", "libcuda.so.575.57.08");
  CHECK(nvidia_driver_version("/opt/drv/libcuda.so.1", r) == "575.57.08");
  // a field too long for a version: unknown, never an exception out of describe
  fake_lib(root.path, "/opt/drv2/libcuda.so.1", "libcuda.so.99999999999.1");
  CHECK(nvidia_driver_version("/opt/drv2/libcuda.so.1", r).empty());
  write_file(root.path / "proc" / "driver" / "nvidia" / "version",
             "NVRM version: NVIDIA UNIX x86_64 Kernel Module  580.65.06  Sun Jul 27 07:09:00 UTC 2025\nGCC version: 12\n");
  CHECK(nvidia_driver_version("/opt/drv/libcuda.so.1", r) == "580.65.06");
  // LD_LIBRARY_PATH first, then the default folders
  fake_lib(root.path, "/usr/lib/libcudnn.so.9");
  CHECK(library_file("libcudnn.so.9", r, "") == "/usr/lib/libcudnn.so.9");
  fake_lib(root.path, "/opt/cuda/lib64/libcudnn.so.9");
  CHECK(library_file("libcudnn.so.9", r, "/nowhere:/opt/cuda/lib64") == "/opt/cuda/lib64/libcudnn.so.9");
  // already mapped (a longer version of the name)
  write_file(root.path / "proc" / "self" / "maps",
             "7f00-7f10 r-xp 00000000 08:01 42 /site/nvidia/cublas/lib/libcublasLt.so.12.8.4.1\n7f10-7f20 rw-p 00000000 00:00 0\n");
  CHECK(mapped_library("libcublasLt.so.12", r) == "/site/nvidia/cublas/lib/libcublasLt.so.12.8.4.1");
  CHECK(library_file("libcublasLt.so.12", r, "") == "/site/nvidia/cublas/lib/libcublasLt.so.12.8.4.1");
  CHECK(mapped_library("libcublas.so.12", r).empty());
  // the line's floor
  CHECK(cuda_driver_version_refusal("575.57.08", 13, "580.65") ==
        "the NVIDIA driver is 575.57.08; CUDA 13 needs driver 580.65 or newer");
  CHECK(cuda_driver_version_refusal("580.65.06", 13, "580.65").empty());
  CHECK(cuda_driver_version_refusal("590.44.01", 13, "580.65").empty());
  CHECK(cuda_driver_version_refusal("575.57.08", 13, "").empty());
  // nvcuda.dll's file version
  CHECK(windows_driver_version("32.0.15.7652") == "576.52");
  CHECK(windows_driver_version("32.0.15.8088") == "580.88");
  CHECK(windows_driver_version("31.0.15.5222") == "552.22");
  CHECK(windows_driver_version("32.0.15").empty());
  CHECK(windows_driver_version("32.0.x.7652").empty());
  CHECK(windows_driver_version("6.14.10.9999").empty());
  CHECK(windows_driver_version("").empty());
}

TEST_CASE("a pip folder's library whose bytes give no version: the version of the wheel whose RECORD has it") {
  // A Mach-O dylib or a DLL has no ELF version: the dist-info that lists the file with its hash
  // says the version (onnxruntime-1.2.5.dist-info), not the pinned one assumed from its name.
  TempDir w, site;
  const Wheel wa = make_wheel(w.path, "1.2.3");
  json j = json::parse(manifest_json({{"cpu", "ort-a", "1.2.3", 0, {"onnx-cpu"}, &wa}}));
  j["components"]["ort-a"]["platforms"][host_platform()]["url"] = "https://example.invalid/onnxruntime-1.2.3-cp312-none-any.whl";
  const Manifest m = Manifest::parse(j.dump());
  const fs::path capi = site.path / "onnxruntime" / "capi";
  fs::create_directories(capi);
  write_file((capi / "libonnxruntime.so.1.2.3").string(), "not an ELF file: no version in its bytes");
  const std::string hex = sha256_file((capi / "libonnxruntime.so.1.2.3").string());
  std::string b64;
  {
    static const char k[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::vector<int> v;
    for (size_t i = 0; i < hex.size(); i += 2) v.push_back(std::stoi(hex.substr(i, 2), nullptr, 16));
    for (size_t i = 0; i < v.size(); i += 3) {
      const int n = (v[i] << 16) | (i + 1 < v.size() ? v[i + 1] << 8 : 0) | (i + 2 < v.size() ? v[i + 2] : 0);
      b64 += k[(n >> 18) & 63];
      b64 += k[(n >> 12) & 63];
      if (i + 1 < v.size()) b64 += k[(n >> 6) & 63];
      if (i + 2 < v.size()) b64 += k[n & 63];
    }
  }
  fs::create_directories(site.path / "onnxruntime-1.2.5.dist-info");
  write_file((site.path / "onnxruntime-1.2.5.dist-info" / "RECORD").string(),
             "onnxruntime/capi/libonnxruntime.so.1.2.3,sha256=" + b64 + ",40\n");
  std::string version;
  CHECK(pip_distribution_of((capi / "libonnxruntime.so.1.2.3").string(), &version) == "onnxruntime");
  CHECK(version == "1.2.5");
  Loader l(loader_config(m, {plugins("good")}));
  l.add_search_path(capi.string());
  CHECK(l.find_component(*m.component("ort-a")).version == "1.2.5");
}

TEST_CASE("a platform row's serves: an engine the build of this platform does not offer is installed, unavailable") {
  // ONNX Runtime has CoreML only in its Apple builds: the cpu pack lists onnx-coreml, the cpu
  // build serves it only where its platform row says so (engines.json: macos-arm64).
  TempDir w, pip;
  const Wheel wa = make_wheel(w.path, "1.2.3");
  json j = json::parse(manifest_json({{"cpu", "ort-a", "1.2.3", 0, {"onnx-cpu"}, &wa}}));
  j["packs"]["cpu"]["engines"] = {"onnx-cpu", "onnx-coreml"};
  {
    // No ONNX Runtime at all: the reference's "ONNX Runtime is not installed" for onnx-coreml, no
    // install hint (this platform's cpu build would not offer it); onnx-cpu names its pack.
    const Manifest m = Manifest::parse(j.dump());
    Loader l(loader_config(m, {plugins("good")}));
    const EngineState coreml = l.describe("onnx-coreml");
    CHECK_FALSE(coreml.installed);
    CHECK(coreml.reason == "ONNX Runtime is not installed");
    CHECK_FALSE(coreml.details.contains("install"));
    CHECK(coreml.details.at("offered_here") == false);
    const EngineState cpu = l.describe("onnx-cpu");
    CHECK_FALSE(cpu.installed);
    CHECK(cpu.reason == "engine pack not installed: depz engines install cpu");
  }
  fs::copy_file(runtime_lib("1.2.3"), pip.path / "libonnxruntime.so.1.2.3");
  {
    const Manifest m = Manifest::parse(j.dump());
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(pip.str());
    const EngineState coreml = l.describe("onnx-coreml");
    CHECK(coreml.installed);
    CHECK(coreml.reason == "ONNX Runtime is installed but does not offer onnx-coreml on this host");
    CHECK_FALSE(coreml.details.contains("install"));  // no pack of this platform offers it
    CHECK(l.describe("onnx-cpu").reason.empty());
  }
  {
    j["components"]["ort-a"]["platforms"][host_platform()]["serves"] = {"onnx-cpu", "onnx-coreml"};
    const Manifest m = Manifest::parse(j.dump());
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(pip.str());
    const EngineState coreml = l.describe("onnx-coreml");
    CHECK(coreml.installed);
    CHECK(coreml.reason.empty());
  }
}

TEST_CASE("an engine left out on purpose (native_unpacked): described, unavailable with its reason, never opened") {
  TempDir w, pip;
  const Wheel wa = make_wheel(w.path, "1.2.3");
  json j = json::parse(manifest_json({{"cpu", "ort-a", "1.2.3", 0, {"onnx-cpu"}, &wa}}));
  j["order"] = {"onnx-tensorrt", "onnx-cpu"};
  j["order_arm"] = j["order"];  // the order an ARM host lists (Loader::engines): this test ran only on x86 before
  j["native_unpacked"] = {{"onnx-tensorrt", "left out: tensorrt"}, {"onnx-azure", "left out: azure"}};
  const Manifest m = Manifest::parse(j.dump());
  CHECK(*m.unpacked_reason("onnx-azure") == "left out: azure");
  CHECK(m.unpacked_reason("onnx-cpu") == nullptr);
  {
    Loader l(loader_config(m, {plugins("good")}));
    // in the order where it names them, the others after the packs' engines
    CHECK(l.engines() == std::vector<std::string>{"onnx-tensorrt", "onnx-cpu", "onnx-azure"});
    CHECK(l.is_sdk_engine("onnx-azure"));
    CHECK_FALSE(l.is_sdk_engine("onnx-nosuch"));
    const EngineState s = l.describe("onnx-tensorrt");
    CHECK_FALSE(s.installed);  // no ONNX Runtime here
    CHECK(s.kind == "onnx");
    CHECK(s.reason == "left out: tensorrt");
  }
  fs::copy_file(runtime_lib("1.2.3"), pip.path / "libonnxruntime.so.1.2.3");
  CHECK(in_child([&] {
          Loader l(loader_config(m, {plugins("good")}));
          l.add_search_path(pip.str());
          const EngineState s = l.describe("onnx-azure");  // installed: an ONNX Runtime is
          if (!s.installed || s.reason != "left out: azure" || s.runtime_version != "1.2.3") return 2;
          const EngineState p = l.probe("onnx-azure");
          if (p.usable != 0 || p.reason != "left out: azure") return 3;
          try {
            l.engine("onnx-azure");
            return 4;
          } catch (const EngineError &e) {
            if (e.code() != DEPZ_E_UNAVAILABLE || std::string(e.what()) != "left out: azure") return 5;
          }
          if (!mapped("libonnxruntime").empty()) return 6;  // nothing loaded for it
          return 0;
        }) == 0);
  // A slug a pack serves cannot be left out too.
  j["native_unpacked"]["onnx-cpu"] = "no";
  CHECK_THROWS_AS(Manifest::parse(j.dump()), EngineError);
}

TEST_CASE("a left-out engine's reason names the packs of the platform (F-arm-15)") {
  const Manifest &m = Manifest::builtin();
  const std::string aarch64 = m.unpacked_reason_on("onnx-tensorrt", "linux-aarch64");
  CHECK(aarch64.find("TensorRT runs as tensorrt-fp16 (the tensorrt11, tensorrt12 or tensorrt13 pack)") != std::string::npos);
  const std::string x86 = m.unpacked_reason_on("onnx-tensorrt", "linux-x86_64");
  CHECK(x86.find("(the tensorrt12 or tensorrt13 pack)") != std::string::npos);
  CHECK(x86.find("tensorrt11") == std::string::npos);
  CHECK(m.unpacked_reason_on("onnx-tensorrt", "windows-amd64").find("(the tensorrt12 or tensorrt13 pack)") != std::string::npos);
  CHECK(m.unpacked_reason_on("onnx-tensorrt", "windows-arm64").find("(no pack for this platform)") != std::string::npos);
  CHECK(m.unpacked_reason_on("onnx-tensorrt", "macos-arm64").find("(no pack for this platform)") != std::string::npos);
  CHECK(m.unpacked_reason_on("onnx-cpu", "linux-x86_64").empty());
  CHECK(m.unpacked_reason_on("onnx-azure", "linux-aarch64") == *m.unpacked_reason("onnx-azure"));  // no packs named
  CHECK(m.packs_on("tensorrt-fp16", "linux-aarch64") == std::vector<std::string>{"tensorrt11", "tensorrt12", "tensorrt13"});
  for (const char *platform : {"linux-aarch64", "linux-x86_64", "windows-amd64", "macos-arm64"}) {  // the loader describes it for its platform
    LoaderConfig c = loader_config(m, {});
    c.platform = platform;
    Loader l(c);
    CHECK(l.describe("onnx-tensorrt").reason == m.unpacked_reason_on("onnx-tensorrt", platform));
  }
  // a reason naming the packs of an engine no pack serves is refused
  TempDir w;
  const Wheel wa = make_wheel(w.path, "1.2.3");
  json j = json::parse(manifest_json({{"cpu", "ort-a", "1.2.3", 0, {"onnx-cpu"}, &wa}}));
  j["native_unpacked"] = {{"onnx-tensorrt", "left out ({packs:onnx-cpu})"}};
  CHECK(Manifest::parse(j.dump()).unpacked_reason_on("onnx-tensorrt", host_platform()) == "left out (the cpu pack)");
  j["native_unpacked"] = {{"onnx-tensorrt", "left out ({packs:tensorrt-fp16})"}};
  CHECK_THROWS_AS(Manifest::parse(j.dump()), EngineError);
}

TEST_CASE("plugin ABI: a plugin of another ABI or SDK version is refused, with both versions") {
  TempDir w;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  {
    Loader l(loader_config(m, {plugins("bad_abi")}));
    const EngineState s = l.describe("onnx-cpu");
    CHECK_FALSE(s.installed);
    CHECK(s.reason == "the onnx engine plugin does not match this SDK (plugin ABI 99, this SDK's " +
                          std::to_string(DEPZ_ENGINE_PLUGIN_ABI) + ")");
    const auto &r = s.details.at("refused_plugins").at(0);
    CHECK(r.at("plugin_abi") == 99);
    CHECK(r.at("wanted_plugin_abi") == DEPZ_ENGINE_PLUGIN_ABI);
  }
  {
    // A plugin of a 0.3 engine pack (ABI 1: take_warning, no take_log) is refused before any of
    // its functions is called: unavailable, the reason and the details naming both versions.
    CHECK(DEPZ_ENGINE_PLUGIN_ABI == 2);
    Loader l(loader_config(m, {plugins("old_abi")}));
    const EngineState s = l.describe("onnx-cpu");
    CHECK_FALSE(s.installed);
    CHECK(s.reason == "the onnx engine plugin does not match this SDK (plugin ABI 1, this SDK's 2)");
    const auto &r = s.details.at("refused_plugins").at(0);
    CHECK(r.at("plugin_abi") == 1);
    CHECK(r.at("wanted_plugin_abi") == 2);
    const EngineError e = expect_error([&] { l.engine("onnx-cpu"); });
    CHECK(e.code() == DEPZ_E_UNAVAILABLE);
    CHECK(std::string(e.what()) == "the onnx engine plugin does not match this SDK (plugin ABI 1, this SDK's 2)");
    CHECK(e.details().at("refused_plugins").at(0).at("plugin_abi") == 1);
  }
  {
    Loader l(loader_config(m, {plugins("bad_sdk")}));
    const EngineState s = l.describe("onnx-cpu");
    CHECK_FALSE(s.installed);
    CHECK(s.reason == std::string("the onnx engine plugin does not match this SDK (built for SDK 0.0.0-other, "
                                  "this SDK is ") + DEPZ_SDK_VERSION + ")");
    const auto &r = s.details.at("refused_plugins").at(0);
    CHECK(r.at("sdk_version") == "0.0.0-other");
    CHECK(r.at("wanted_sdk_version") == DEPZ_SDK_VERSION);
  }
  {
    // Our own valid plugin wins over a plugin folder added for tests; a mismatched one added
    // never overrides ours, and one of ours that does not match lets a valid added one serve,
    // naming what was refused.
    Loader ours(loader_config(m, {plugins("good")}, {plugins("bad_abi")}));
    CHECK(ours.describe("onnx-cpu").reason.find("plugin") == std::string::npos);
    Loader added(loader_config(m, {plugins("bad_sdk")}, {plugins("good")}));
    const EngineState s = added.describe("onnx-cpu");
    CHECK(s.reason.find("plugin") == std::string::npos);
    CHECK(s.details.at("refused_plugins").size() == 1);
  }
  {
    Loader none(loader_config(m, {"/nonexistent"}));
    CHECK(none.describe("onnx-cpu").reason == "the onnx engine plugin is not part of this SDK build");
  }
  {
    // A plugin file the system loader refuses (here not a library at all; a DLL whose dependency
    // is missing, a .so of another architecture), alone: unavailable with the loader's error,
    // never "does not match this SDK" and never a JSON error out of the lookup.
    TempDir junk;
    write_file(junk.path / depz::engines::plugin_file_name("onnx"), "not a shared library\n");
    Loader l(loader_config(m, {junk.path.string()}));
    const EngineState s = l.describe("onnx-cpu");
    CHECK_FALSE(s.installed);
    const auto &r = s.details.at("refused_plugins").at(0);
    CHECK_FALSE(r.contains("why"));
    const std::string err = r.at("loader_error").get<std::string>();
    CHECK_FALSE(err.empty());
    CHECK(s.reason == "the onnx engine plugin could not be loaded (" + err + ")");
    const EngineError e = expect_error([&] { l.engine("onnx-cpu"); });
    CHECK(e.code() == DEPZ_E_UNAVAILABLE);
    CHECK(std::string(e.what()) == s.reason);
    // with a mismatched plugin after it, the mismatch is named (the versions say more)
    Loader both(loader_config(m, {junk.path.string()}, {plugins("old_abi")}));
    CHECK(both.describe("onnx-cpu").reason ==
          "the onnx engine plugin does not match this SDK (plugin ABI 1, this SDK's 2)");
  }
}

TEST_CASE("a missing component: 'engine pack not installed' with the command, never a loader error") {
  TempDir w, empty;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  Loader l(loader_config(m, {plugins("good")}));
  l.add_search_path(empty.str());
  for (const EngineState &s : {l.describe("onnx-cpu"), l.probe("onnx-cpu")}) {
    CHECK_FALSE(s.installed);
    CHECK(s.reason == "engine pack not installed: depz engines install cpu");
    CHECK(s.details.at("install") == "depz engines install cpu");
    const std::string all = s.reason + s.details.dump();
    CHECK(all.find("cannot open shared object") == std::string::npos);
    CHECK(all.find("dlopen") == std::string::npos);
  }
  const EngineError e = expect_error([&] { l.engine("onnx-cpu"); });
  CHECK(e.code() == DEPZ_E_UNAVAILABLE);
  CHECK(std::string(e.what()) == "engine pack not installed: depz engines install cpu");
}

TEST_CASE("an engine whose hardware is not in this computer: that is the reason, no install hint") {
  if (host_platform().rfind("linux-", 0) != 0) return;
  TempDir w, empty;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  // the shipped rows, on packs of the test's own that this platform has
  const auto &rows = Manifest::builtin().needs_device;
  CHECK(rows.size() == 7);
  json j = json::parse(manifest_json({{"p", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  json engines = json::array({"onnx-cpu"});
  for (const auto &kv : rows) engines.push_back(kv.first);
  j["packs"]["p"]["engines"] = engines;
  j["components"]["ort-test"]["serves"] = engines;
  Manifest m = Manifest::parse(j.dump());
  m.needs_device = rows;
  const std::string pack = "engine pack not installed: depz engines install p";
  auto describe = [&](const fs::path &root, const std::string &slug) {
    LoaderConfig c = loader_config(m, {plugins("good")});
    c.host_root = root.string();
    c.getenv = [](const char *) -> const char * { return nullptr; };
    Loader l(c);
    l.add_search_path(empty.str());
    return l.describe(slug);
  };
  auto put = [](const fs::path &p, const std::string &text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
  };
  auto pci = [&](const fs::path &root, const char *vendor, const char *cls) {
    put(root / "sys/bus/pci/devices/0000:00:02.0/vendor", std::string(vendor) + "\n");
    put(root / "sys/bus/pci/devices/0000:00:02.0/class", std::string(cls) + "\n");
  };
  {
    TempDir none;  // a computer with nothing
    CHECK(describe(none.path, "onnx-cpu").reason == pack);
    for (const auto &[slug, row] : rows) {
      CAPTURE(slug);
      const EngineState s = describe(none.path, slug);
      CHECK_FALSE(s.installed);
      CHECK(s.reason == row.reason);
      CHECK_FALSE(s.details.contains("install"));
    }
  }
  {
    TempDir jetson, rock;
    put(jetson.path / "proc/device-tree/compatible", std::string("nvidia,p3768-0000\0nvidia,tegra234\0", 35));
    put(rock.path / "proc/device-tree/compatible", std::string("xunlong,orangepi-5\0rockchip,rk3588s\0", 37));
    CHECK(describe(jetson.path, "rknn-npu").reason.rfind("rknn-npu needs a Rockchip processor", 0) == 0);
    CHECK(describe(rock.path, "rknn-npu").reason == pack);
    CHECK(describe(rock.path, "rknn-npu").details.at("install") == "depz engines install p");
  }
  {
    TempDir intel, amd, wsl;
    pci(intel.path, "0x8086", "0x030000");
    pci(amd.path, "0x1002", "0x030000");
    put(wsl.path / "dev/dxg", "");
    CHECK(describe(intel.path, "openvino-GPU").reason == pack);
    CHECK(describe(intel.path, "openvino-NPU").reason.rfind("openvino-NPU needs an Intel NPU", 0) == 0);
    CHECK(describe(intel.path, "onnx-migraphx").reason.rfind("onnx-migraphx needs an AMD GPU", 0) == 0);
    CHECK(describe(amd.path, "onnx-migraphx").reason == pack);
    CHECK(describe(amd.path, "openvino-GPU").reason.rfind("openvino-GPU needs an Intel GPU", 0) == 0);
    CHECK(describe(wsl.path, "openvino-GPU").reason == pack);
  }
  {
    TempDir nvidia;
    write_ld_cache(nvidia.path, {{"libcuda.so.1", "/usr/lib/libcuda.so.1", arch_flags()}});
    put(nvidia.path / "usr/lib/libcuda.so.1", "");
    CHECK(describe(nvidia.path, "onnx-cuda").reason == pack);
  }
}

// The loader never caches "not installed" (Loader::probe: an install later in this process is
// seen); the C bindings' install calls (C# DepzInference.InstallEngines) rely on it.
TEST_CASE("a pack installed after a probe said 'not installed' serves in the same process") {
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  CHECK(in_child([&] {
          Loader l(loader_config(m, {plugins("good")}));
          l.add_search_path(dir.str());
          if (l.probe("onnx-cpu").installed) return 2;
          try {
            l.engine("onnx-cpu");
            return 3;
          } catch (const EngineError &e) {
            if (e.code() != DEPZ_E_UNAVAILABLE) return 4;
          }
          {
            Fetcher f(fetcher(m, dir.str(), w.str()));
            f.install({"cpu"});
          }
          const EngineState p = l.probe("onnx-cpu");
          if (!p.installed || p.usable != 1) return 5;
          return l.engine("onnx-cpu") ? 0 : 6;
        }) == 0);
}

TEST_CASE("describe loads no runtime and maps nothing but the plugin; probe loads it, once") {
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  {
    Fetcher f(fetcher(m, dir.str(), w.str()));
    f.install({"cpu"});
  }
  CHECK(in_child([&] {
          Loader l(loader_config(m, {plugins("good")}));
          l.add_search_path(dir.str());
          const auto before = all_mapped();
          const EngineState s = l.describe("onnx-cpu");
          if (!s.installed || s.usable != -1 || s.runtime_version != "1.2.3") return 2;
          std::set<std::string> added;
          for (const auto &p : all_mapped())
            if (!before.count(p)) added.insert(p);
          // Nothing new but our plugin (mapped already when an earlier test of this process loaded it).
          bool only_plugin = mapped(plugins("good")).size() == 1;
          for (const auto &p : added) only_plugin = only_plugin && p.find(plugins("good")) == 0;
          if (!only_plugin) {
            for (const auto &p : added) std::fprintf(stderr, "new mapping: %s\n", p.c_str());
            return 3;
          }
          if (!mapped("libonnxruntime").empty()) return 4;
          const EngineState p = l.probe("onnx-cpu");
          if (p.usable != 1 || p.runtime_version != "1.2.3") return 5;
          if (mapped("libonnxruntime").size() != 1) return 6;
          l.probe("onnx-cpu");  // cached: nothing loaded again
          if (mapped("libonnxruntime").size() != 1) return 7;
          // The engine runs.
          auto e = l.engine("onnx-cpu");
          void *session = nullptr;
          if (e->vt.open(e->vt.user, "model", &session) != DEPZ_OK) return 8;
          float in[4] = {1, 2, 3, 4}, out[4] = {};
          depz_tensor_t ti{}, to{};
          ti.struct_size = to.struct_size = sizeof ti;
          ti.data = in, ti.size_bytes = sizeof in;
          to.data = out, to.size_bytes = sizeof out;
          if (e->vt.run(session, &ti, 1, &to, 1) != DEPZ_OK || out[3] != 4.0f) return 9;
          e->vt.close(session);
          return 0;
        }) == 0);
}

// A plugin's records (depz_engine_plugin_take_log) reach the host with their levels, in order,
// once each; the openvino plugin's DEBUG record of the devices it compiled for travels so.
TEST_CASE("a plugin's records reach the host with their levels, once") {
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  {
    Fetcher f(fetcher(m, dir.str(), w.str()));
    f.install({"cpu"});
  }
  CHECK(in_child([&] {
          Loader l(loader_config(m, {plugins("good")}));
          l.add_search_path(dir.str());
          auto e = l.engine("onnx-cpu");
          if (!l.take_logs("onnx").empty()) return 2;  // nothing before an open
          void *session = nullptr;
          if (e->vt.open(e->vt.user, "model.onnx", &session) != DEPZ_OK) return 3;
          const auto logs = l.take_logs("onnx");
          if (logs.size() != 2) return 4;
          if (logs[0].first != DEPZ_LOG_DEBUG || logs[0].second != "fake compiled model.onnx for CPU") return 5;
          if (logs[1].first != DEPZ_LOG_WARNING || logs[1].second != "fake opened model.onnx without its cache") return 6;
          if (!l.take_logs("onnx").empty()) return 7;  // taken once
          if (!l.take_logs("tensorrt").empty()) return 8;  // another kind: none
          e->vt.close(session);
          return 0;
        }) == 0);
}

// The host hears of a long build before it starts, and may cancel it.
TEST_CASE("a plugin asks the host before it builds a model") {
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  {
    Fetcher f(fetcher(m, dir.str(), w.str()));
    f.install({"cpu"});
  }
  CHECK(in_child([&] {
          Loader l(loader_config(m, {plugins("good")}));
          l.add_search_path(dir.str());
          auto e = l.engine("onnx-cpu");
          struct Host {
            int asked = 0;
            int32_t answer = 0;
          } host;
          const depz_engine_plugin_build_fn fn = [](void *u) {
            static_cast<Host *>(u)->asked++;
            return static_cast<Host *>(u)->answer;
          };
          void *session = nullptr;
          auto open = [&](const char *model) {
            const depz_status s = e->vt.open(e->vt.user, model, &session);
            if (s == DEPZ_OK) e->vt.close(session);
            return s;
          };
          l.on_build("onnx", fn, &host);
          l.on_build("tensorrt", fn, &host);  // no such plugin loaded: nothing
          if (open("cached.onnx") != DEPZ_OK || host.asked != 0) return 2;
          if (open("new.onnx") != DEPZ_OK || host.asked != 1) return 3;
          host.answer = 1;
          if (open("new.onnx") != DEPZ_E_ABORTED || host.asked != 2) return 4;
          l.on_build("onnx", nullptr, nullptr);
          if (open("new.onnx") != DEPZ_OK || host.asked != 2) return 5;
          return 0;
        }) == 0);
}

// The manifest of manifest_json with the pack's plugin linked to its runtime (a C++ API: MNN).
std::string linked_manifest(const Wheel &wheel) {
  json m = json::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  m["packs"]["cpu"]["plugin_links_runtime"] = true;
  return m.dump();
}

TEST_CASE("a plugin linked to its runtime: describe loads neither; probe preloads the runtime, then the plugin") {
  const std::vector<std::string> cpu_pack{"cpu"};  // no temporary vector from a braced list (GCC 15)
  TempDir w, dir, empty;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(linked_manifest(wheel));
  REQUIRE(m.pack("cpu")->plugin_links_runtime);
  {
    Fetcher f(fetcher(m, dir.str(), w.str()));
    f.install(cpu_pack);
  }
  CHECK(in_child([&] {
          // No component: not installed, the command named, no loader text; nothing loaded.
          Loader none(loader_config(m, {plugins("linked")}));
          none.add_search_path(empty.str());
          for (const EngineState &s : {none.describe("onnx-cpu"), none.probe("onnx-cpu")}) {
            if (s.installed || s.reason != "engine pack not installed: depz engines install cpu") return 2;
            const std::string all = s.reason + s.details.dump();
            if (all.find("cannot open shared object") != std::string::npos || all.find("dlopen") != std::string::npos)
              return 3;
          }
          if (!mapped(plugins("linked")).empty() || !mapped("libonnxruntime").empty()) return 4;
          // Installed: described with the version read from the file; still nothing loaded.
          Loader l(loader_config(m, {plugins("linked")}));
          l.add_search_path(dir.str());
          const EngineState s = l.describe("onnx-cpu");
          if (!s.installed || s.usable != -1 || s.runtime_version != "1.2.3") return 5;
          if (!mapped(plugins("linked")).empty() || !mapped("libonnxruntime").empty()) return 6;
          // Probe: the component's runtime (its absolute path), then the plugin bound to it.
          const EngineState p = l.probe("onnx-cpu");
          if (p.usable != 1 || p.runtime_version != "1.2.3") {
            std::fprintf(stderr, "probe: %s %s\n", p.reason.c_str(), p.details.dump().c_str());
            return 7;
          }
          const auto rt = mapped("libonnxruntime");
          if (rt.size() != 1 || rt.begin()->rfind(dir.str(), 0) != 0) return 8;
          if (mapped(plugins("linked")).size() != 1) return 9;
          if (!l.describe("onnx-cpu").installed) return 10;  // described again: the loaded plugin's state
          auto e = l.engine("onnx-cpu");
          void *session = nullptr;
          if (e->vt.open(e->vt.user, "model", &session) != DEPZ_OK) return 11;
          e->vt.close(session);
          return 0;
        }) == 0);
}

TEST_CASE("component rows: untested marks the engine; no row for this platform says so") {
  const std::vector<std::string> cpu_pack{"cpu"};  // no temporary vector from a braced list (GCC 15)
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  json j = json::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  j["components"]["ort-test"]["platforms"][host_platform()]["untested"] = true;
  const Manifest m = Manifest::parse(j.dump());
  CHECK(m.component("ort-test")->for_platform(host_platform())->untested);
  {
    Fetcher f(fetcher(m, dir.str(), w.str()));
    f.install(cpu_pack);
  }
  CHECK(in_child([&] {
          Loader l(loader_config(m, {plugins("good")}));
          l.add_search_path(dir.str());
          if (!l.describe("onnx-cpu").untested) return 2;
          const EngineState p = l.probe("onnx-cpu");
          return p.usable == 1 && p.untested ? 0 : 3;
        }) == 0);
  // A component with no file for this platform: the reason says so (no command to run).
  json k = json::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  json rows = k["components"]["ort-test"]["platforms"];
  k["components"]["ort-test"]["platforms"] = {{"plan9-mips", rows[host_platform()]}};
  const Manifest other = Manifest::parse(k.dump());
  Loader l(loader_config(other, {plugins("good")}));
  const EngineState s = l.describe("onnx-cpu");
  CHECK_FALSE(s.installed);
  CHECK(s.reason == "the cpu engine pack does not exist for " + host_platform());
  CHECK(s.details.at("platforms") == json::array({"plan9-mips"}));
}

// The manifest of manifest_json with this platform's row bundled (the runtime ships with the SDK,
// in <plugins>/<name>-<version>/) and the plugin linked to it (as mnn on Linux aarch64).
std::string bundled_manifest(const Wheel &wheel) {
  json j = json::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  j["packs"]["cpu"]["plugin_links_runtime"] = true;
  json &row = j["components"]["ort-test"]["platforms"][host_platform()];
  uint64_t size = 0;
  const std::string sha = sha256_file(runtime_lib("1.2.3"), &size);
  row.erase("url");
  row.erase("strip");
  row["source"] = "bundled";
  row["sha256"] = sha;
  row["size"] = size;
  row["files"] = {"libonnxruntime.so.1.2.3"};
  return j.dump();
}

TEST_CASE("a bundled runtime: found only beside the SDK's plugins; install has nothing to do; pack adds nothing; verify hashes it") {
  const std::vector<std::string> cpu_pack{"cpu"};  // no temporary vector from a braced list (GCC 15)
  TempDir w, sdk, dir, out;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(bundled_manifest(wheel));
  const ComponentFile *row = m.component("ort-test")->for_platform(host_platform());
  REQUIRE(row->bundled());
  CHECK(row->url.empty());
  {  // a bundled row with a url is malformed; so is an unknown source
    json bad = json::parse(bundled_manifest(wheel));
    bad["components"]["ort-test"]["platforms"][host_platform()]["url"] = "https://example.invalid/x.whl";
    CHECK(expect_error([&] { Manifest::parse(bad.dump()); }).code() == DEPZ_E_INVALID_ARGUMENT);
    bad["components"]["ort-test"]["platforms"][host_platform()].erase("url");
    bad["components"]["ort-test"]["platforms"][host_platform()]["source"] = "mirror";
    CHECK(expect_error([&] { Manifest::parse(bad.dump()); }).code() == DEPZ_E_INVALID_ARGUMENT);
  }
  auto fcfg = [&] {
    FetcherConfig c = fetcher(m, dir.str(), "");
    c.bundled_dirs = {sdk.str()};
    return c;
  };
  // Not there yet: listed not installed; install refuses (the SDK is incomplete); the loader says so.
  {
    Fetcher f(fcfg());
    const json l = f.list();
    CHECK(l.at("packs").at(0).at("installed") == false);
    CHECK(l.at("packs").at(0).at("components").at(0).at("source") == "bundled");
    const EngineError e = expect_error([&] { f.install(cpu_pack); });
    CHECK(e.code() == DEPZ_E_NOT_FOUND);
    CHECK(std::string(e.what()).find("comes with this SDK") != std::string::npos);
  }
  {
    Loader l(loader_config(m, {plugins("linked"), sdk.str()}));
    const EngineState s = l.describe("onnx-cpu");
    CHECK_FALSE(s.installed);
    CHECK(s.reason == "the cpu engine's runtime comes with this SDK, but its file is missing: reinstall the SDK");
  }
  // Bundled: <sdk>/ort-test-1.2.3/
  const fs::path b = sdk.path / "ort-test-1.2.3";
  fs::create_directories(b);
  fs::copy_file(runtime_lib("1.2.3"), b / "libonnxruntime.so.1.2.3");
  {
    Fetcher f(fcfg());
    const json l = f.list();
    CHECK(l.at("packs").at(0).at("installed") == true);
    CHECK(l.at("packs").at(0).at("download_size") == 0);
    f.install(cpu_pack);  // nothing to do
    CHECK(f.stats().components_installed == 0);
    CHECK(f.stats().bytes_downloaded == 0);
    CHECK_FALSE(fs::exists(dir.path / "_runtimes"));
    CHECK_FALSE(fs::exists(dir.path / "_refs"));
    f.pack(cpu_pack, (out.path / "a.tar").string());  // nothing of it in the archive
    TempDir look;
    tar_extract((out.path / "a.tar").string(), look.str());
    CHECK_FALSE(fs::exists(look.path / "files"));
    // nothing in the engines folder: verify hashes the bundled runtime alone, as many as the list
    // shows bundled and installed (the bindings' tests take their baseline from the list so)
    size_t bundled_installed = 0;
    for (const auto &pk : l.at("packs"))
      for (const auto &c : pk.at("components"))
        if (c.value("source", "") == "bundled" && c.value("installed", false)) bundled_installed++;
    CHECK(bundled_installed == 1);
    CHECK(f.verify() == bundled_installed);
  }
  CHECK(in_child([&] {
          // An installed copy elsewhere is not used: only the bundled one.
          Loader l(loader_config(m, {plugins("linked"), sdk.str()}));
          l.add_search_path(dir.str());
          const EngineState s = l.describe("onnx-cpu");
          if (!s.installed || s.runtime_version != "1.2.3") return 2;
          if (!mapped(plugins("linked")).empty() || !mapped("libonnxruntime").empty()) return 3;
          const EngineState p = l.probe("onnx-cpu");
          if (p.usable != 1) {
            std::fprintf(stderr, "probe: %s %s\n", p.reason.c_str(), p.details.dump().c_str());
            return 4;
          }
          const auto rt = mapped("libonnxruntime");
          return rt.size() == 1 && rt.begin()->rfind(b.string(), 0) == 0 ? 0 : 5;
        }) == 0);
  // A changed bundled file: verify names it.
  {
    std::ofstream(b / "libonnxruntime.so.1.2.3", std::ios::app) << "x";
    Fetcher f(fcfg());
    const EngineError e = expect_error([&] { f.verify(); });
    CHECK(e.code() == DEPZ_E_IO_ERROR);
    CHECK(e.details().at("mismatched").at(0) == (b / "libonnxruntime.so.1.2.3").string());
  }
}

TEST_CASE("a runtime that cannot be loaded: the probe says why, with the loader's words; not usable") {
  TempDir w, sdk;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(bundled_manifest(wheel));
  const fs::path b = sdk.path / "ort-test-1.2.3";
  fs::create_directories(b);
  std::ofstream(b / "libonnxruntime.so.1.2.3") << "not a shared object\n";  // described as there
  CHECK(in_child([&] {
          Loader l(loader_config(m, {plugins("linked"), sdk.str()}));
          if (!l.describe("onnx-cpu").installed) return 2;
          const EngineState p = l.probe("onnx-cpu");
          const std::string prefix = "the engine's runtime cannot be loaded: ";
          if (p.usable != 0 || p.reason.rfind(prefix, 0) != 0 || p.reason.size() <= prefix.size()) {
            std::fprintf(stderr, "probe: %d '%s'\n", p.usable, p.reason.c_str());
            return 3;
          }
          if (!p.details.contains("loader_error") || p.details.at("loader_error").get<std::string>().empty()) return 4;
          if (!mapped(plugins("linked")).empty()) return 5;  // the plugin is never loaded without its runtime
          // and the engine is refused with the same reason
          const EngineError e = expect_error([&] { l.engine("onnx-cpu"); });
          return e.code() == DEPZ_E_UNAVAILABLE && std::string(e.what()) == p.reason ? 0 : 6;
        }) == 0);
}

TEST_CASE("two ONNX Runtime packs installed: exactly one runtime mapped; the other flavour's engine is refused") {
  TempDir w, dir;
  const Wheel wa = make_wheel(w.path, "1.2.3"), wb = make_wheel(w.path, "1.3.0");
  // ort-a (rank 0) serves onnx-cpu; ort-b (rank 1, a "GPU" build) serves onnx-cpu and onnx-cuda.
  const std::string mj = manifest_json({{"cpu", "ort-a", "1.2.3", 0, {"onnx-cpu"}, &wa},
                                        {"gpu", "ort-b", "1.3.0", 1, {"onnx-cpu", "onnx-cuda"}, &wb}});
  const Manifest m = Manifest::parse(mj);
  {
    Fetcher f(fetcher(m, dir.str(), w.str()));
    f.install({"cpu", "gpu"});
  }
  CHECK(in_child([&] {
          Loader l(loader_config(m, {plugins("good")}));
          l.add_search_path(dir.str());
          // Both onnx engines resolve to the most capable build (ort-b, untested: above max_tested).
          const EngineState cpu = l.probe("onnx-cpu"), cuda = l.probe("onnx-cuda");
          if (cpu.usable != 1 || cuda.usable != 1) return 2;
          if (cpu.runtime_version != "1.3.0" || cuda.runtime_version != "1.3.0") return 3;
          if (mapped("libonnxruntime").size() != 1) return 4;
          if (l.loaded_components().size() != 1 || !l.loaded_components().count("ort-b")) return 5;
          return 0;
        }) == 0);
  CHECK(in_child([&] {
          // The CPU build loaded first (only it installed then); the GPU build installed later in
          // the same process: its engine is refused, the process keeps one runtime.
          TempDir only_a;
          Fetcher f(fetcher(m, only_a.str(), w.str()));
          f.install({"cpu"});
          Loader l(loader_config(m, {plugins("good")}));
          l.add_search_path(only_a.str());
          if (l.probe("onnx-cpu").usable != 1) return 2;
          Fetcher f2(fetcher(m, only_a.str(), w.str()));
          f2.install({"gpu"});
          const EngineState cuda = l.describe("onnx-cuda");
          if (cuda.installed || cuda.reason != "unavailable in this process: another ONNX Runtime build is loaded (ort-a)") {
            std::fprintf(stderr, "%s\n", cuda.reason.c_str());
            return 3;
          }
          if (l.probe("onnx-cuda").usable != 0) return 4;
          if (mapped("libonnxruntime").size() != 1) return 5;
          return 0;
        }) == 0);
}

TEST_CASE("an ONNX Runtime build with no file for this platform: its engine says so, not that another build is loaded") {
  // A Jetson (linux-aarch64): the cpu pack's build installed and loaded, the CUDA builds have no
  // row for the platform. onnx-cuda's reason is the platform's (the reference: ONNX Runtime does
  // not offer onnx-cuda there), not "another ONNX Runtime build is loaded".
  TempDir w, dir;
  const Wheel wa = make_wheel(w.path, "1.2.3"), wb = make_wheel(w.path, "1.3.0");
  json j = json::parse(manifest_json({{"cpu", "ort-a", "1.2.3", 0, {"onnx-cpu"}, &wa},
                                      {"gpu", "ort-b", "1.3.0", 1, {"onnx-cpu", "onnx-cuda"}, &wb}}));
  json rows = j["components"]["ort-b"]["platforms"];
  j["components"]["ort-b"]["platforms"] = {{"plan9-mips", rows[host_platform()]}};
  const Manifest m = Manifest::parse(j.dump());
  {
    Fetcher f(fetcher(m, dir.str(), w.str()));
    f.install({"cpu"});
  }
  CHECK(in_child([&] {
          Loader l(loader_config(m, {plugins("good")}));
          l.add_search_path(dir.str());
          for (int loaded = 0; loaded < 2; loaded++) {  // before and after the CPU build is loaded
            const EngineState cuda = l.describe("onnx-cuda");
            if (cuda.installed || cuda.reason != "the gpu engine pack does not exist for " + host_platform()) {
              std::fprintf(stderr, "%s\n", cuda.reason.c_str());
              return 2 + loaded;
            }
            if (loaded == 0 && l.probe("onnx-cpu").usable != 1) return 4;
          }
          return l.probe("onnx-cuda").usable == 0 ? 0 : 5;
        }) == 0);
}

TEST_CASE("a CUDA pack without a file for the platform: CUDA engines are not offered here") {
  // F-arm-08: on linux-aarch64 the reason named a pack ("cuda12-bundled") instead of saying
  // that CUDA engines do not exist for the platform.
  TempDir dir, w;
  const Wheel wa = make_wheel(w.path, "1.2.3"), wb = make_wheel(w.path, "1.3.0");
  json j = json::parse(manifest_json({{"cpu", "ort-a", "1.2.3", 0, {"onnx-cpu"}, &wa},
                                      {"gpu", "ort-b", "1.3.0", 1, {"onnx-cpu", "onnx-cuda"}, &wb}}));
  j["packs"]["gpu"]["cuda"] = 12;
  json rows = j["components"]["ort-b"]["platforms"];
  j["components"]["ort-b"]["platforms"] = {{"plan9-mips", rows[host_platform()]}};
  const Manifest m = Manifest::parse(j.dump());
  for (const std::string &platform : {host_platform(), std::string("linux-aarch64")}) {
    LoaderConfig c = loader_config(m, {plugins("good")});
    c.platform = platform;
    Loader l(c);
    const EngineState cuda = l.describe("onnx-cuda");
    CHECK_FALSE(cuda.installed);
    // (a manifest without engine_platform_unoffered: on linux-aarch64 the real one's row says
    // the contract's reason instead, the TEST_CASE below)
    CHECK(cuda.reason == "CUDA engines are not offered on " + platform);
  }
}

TEST_CASE("an engine not offered on this platform (engine_platform_unoffered): the contract's reason, no install hint") {
  // onnx-cuda on linux-aarch64 (F-arm-08): the CUDA packs have no file there; describe, probe and
  // open say the contract's reason (the reference's describe_engines says the same), flagged, with
  // no command to run. On a platform it does not name, the pack's own reason stays.
  TempDir w, dir;
  const Wheel wa = make_wheel(w.path, "1.2.3"), wb = make_wheel(w.path, "1.3.0");
  json j = json::parse(manifest_json({{"cpu", "ort-a", "1.2.3", 0, {"onnx-cpu"}, &wa},
                                      {"gpu", "ort-b", "1.3.0", 1, {"onnx-cpu", "onnx-cuda"}, &wb}}));
  json rows = j["components"]["ort-b"]["platforms"];
  j["components"]["ort-b"]["platforms"] = {{"plan9-mips", rows[host_platform()]}};
  const std::string why = "onnx-cuda is not offered here: test";
  j["engine_platform_unoffered"] = {{"onnx-cuda", {{"platforms", {host_platform()}}, {"reason", why}}}};
  const Manifest m = Manifest::parse(j.dump());
  CHECK(*m.platform_unoffered_reason("onnx-cuda", host_platform()) == why);
  CHECK(m.platform_unoffered_reason("onnx-cuda", "plan9-mips") == nullptr);
  CHECK(m.platform_unoffered_reason("onnx-cpu", host_platform()) == nullptr);
  {
    Loader l(loader_config(m, {plugins("good")}));  // no ONNX Runtime installed
    const EngineState s = l.describe("onnx-cuda");
    CHECK_FALSE(s.installed);
    CHECK(s.reason == why);
    CHECK(s.details.at("engine_platform_unoffered") == true);
    CHECK(s.details.at("platform") == host_platform());
    CHECK_FALSE(s.details.contains("install"));
    CHECK(l.describe("onnx-cpu").reason != why);
  }
  {
    Fetcher f(fetcher(m, dir.str(), w.str()));
    f.install({"cpu"});
  }
  CHECK(in_child([&] {
          Loader l(loader_config(m, {plugins("good")}));
          l.add_search_path(dir.str());
          for (int loaded = 0; loaded < 2; loaded++) {  // before and after the CPU build is loaded
            const EngineState cuda = l.describe("onnx-cuda");
            if (cuda.reason != why || cuda.details.value("engine_platform_unoffered", false) != true) {
              std::fprintf(stderr, "%s\n", cuda.reason.c_str());
              return 2 + loaded;
            }
            if (loaded == 0 && l.probe("onnx-cpu").usable != 1) return 4;
          }
          const EngineState p = l.probe("onnx-cuda");
          if (p.usable != 0 || p.reason != why) return 5;
          try {
            l.engine("onnx-cuda");
            return 6;
          } catch (const EngineError &e) {
            if (e.code() != DEPZ_E_UNAVAILABLE || std::string(e.what()) != why) return 7;
          }
          return 0;
        }) == 0);
  {  // a platform the key does not name: the pack's reason
    json k = j;
    k["engine_platform_unoffered"]["onnx-cuda"]["platforms"] = {"plan9-arm"};
    const Manifest elsewhere = Manifest::parse(k.dump());  // the loader keeps a reference to it
    Loader l(loader_config(elsewhere, {plugins("good")}));
    CHECK(l.describe("onnx-cuda").reason == "the gpu engine pack does not exist for " + host_platform());
  }
  // A platform where a pack serving the engine has every file cannot be named: that pack exists.
  j["engine_platform_unoffered"]["onnx-cuda"]["platforms"] = {"plan9-mips"};
  CHECK_THROWS_AS(Manifest::parse(j.dump()), EngineError);
}

// ---- a runtime's libraries as components of their own (CUDA, cuDNN) ------------------------

namespace {

// A wheel holding one library (a copy of a stand-in runtime) under fakecuda/<name>/lib/.
Wheel make_lib_wheel(const fs::path &dir, const std::string &name, const std::string &file) {
  const std::string zip = make_zip({{"fakecuda/" + name + "/lib/" + file, read_file(runtime_lib("1.0.0"))},
                                    {"fakecuda/" + name + "/lib/libunused.so", "not kept"}});
  Wheel w;
  w.name = "fake_" + name + "-12.9-py3-none-any.whl";
  w.path = (dir / w.name).string();
  write_file(w.path, zip);
  w.sha = sha256_file(w.path, &w.size);
  return w;
}

// Named lists, not braced temporaries (GCC 15's -Wfree-nonheap-object false positive).
const std::vector<std::string> kBundled{"gpu-bundled"}, kLean{"gpu"}, kNvidia{"nvidia"};

// The onnx runtime ort-b (a "GPU build": onnx-cpu and onnx-cuda) and two libraries it needs
// (kind "cuda"); the pack "gpu" (the runtime only: its libraries the system's) and the pack
// "gpu-bundled" (the runtime and its libraries, in their load order).
std::string cuda_manifest(const Wheel &ort, const Wheel &cudart, const Wheel &cudnn) {
  json m = json::parse(manifest_json({{"gpu", "ort-b", "1.3.0", 1, {"onnx-cpu", "onnx-cuda"}, &ort}}));
  m["packs"]["gpu"]["engines"] = {"onnx-cuda"};
  m["packs"]["gpu-bundled"] = {{"plugin", "onnx"},
                               {"engines", {"onnx-cuda"}},
                               {"components", {"ort-b", "fake-cudart", "fake-cudnn"}}};
  auto lib = [](const Wheel &w, const std::string &name, const std::string &file) {
    return json{{"kind", "cuda"},
                {"version", "12.9.79"},
                {"runtime_versions", {{"min", "12.0.0"}, {"max_tested", "12.9.79"}}},
                {"licence", {{"id", "nvidia"}, {"url", "https://example.invalid/EULA"}, {"acceptance", true}}},
                {"platforms",
                 {{host_platform(),
                   {{"url", "https://example.invalid/wheels/" + w.name}, {"sha256", w.sha}, {"size", w.size},
                    {"disk_size", fs::file_size(runtime_lib("1.0.0"))}, {"files", {"fakecuda/" + name + "/lib/" + file}},
                    {"strip", "fakecuda/" + name + "/lib/"}, {"library", file}, {"preload", {file}},
                    {"arch", "x86_64"}, {"glibc_min", "2.17"}}}}}};
  };
  m["components"]["fake-cudart"] = lib(cudart, "cuda_runtime", "libfakecudart.so.12");
  m["components"]["fake-cudnn"] = lib(cudnn, "cudnn", "libfakecudnn.so.9");
  return m.dump();
}

}  // namespace

TEST_CASE("a pack's CUDA libraries: describing maps none; the probe preloads them once, in order, before the runtime") {
  TempDir w, dir;
  const Wheel ort = make_wheel(w.path, "1.3.0");
  const Wheel cudart = make_lib_wheel(w.path, "cuda_runtime", "libfakecudart.so.12");
  const Wheel cudnn = make_lib_wheel(w.path, "cudnn", "libfakecudnn.so.9");
  const Manifest m = Manifest::parse(cuda_manifest(ort, cudart, cudnn));
  {
    FetcherConfig fc = fetcher(m, dir.str(), w.str());
    // NVIDIA's licence must be accepted before anything of the bundled pack is fetched.
    CHECK(expect_error([&] { Fetcher(fc).install(kBundled); }).code() == DEPZ_E_INVALID_ARGUMENT);
    fc.accepted_licences = kNvidia;
    Fetcher(fc).install(kBundled);
  }
  CHECK(in_child([&] {
          Loader l(loader_config(m, {plugins("good")}));
          l.add_search_path(dir.str());
          const EngineState s = l.describe("onnx-cuda");
          if (!s.installed || s.pack != "gpu-bundled" || s.usable != -1) return 2;
          // Describing loads no vendor library: not the runtime, not its libraries.
          if (!mapped("libfakecud").empty() || !mapped("libonnxruntime").empty()) return 3;
          const EngineState p = l.probe("onnx-cuda");
          if (p.usable != 1) {
            std::fprintf(stderr, "%s\n", p.reason.c_str());
            return 4;
          }
          // Each once, from the engines directory.
          for (const char *lib : {"libfakecudart.so.12", "libfakecudnn.so.9", "libonnxruntime"}) {
            const auto mp = mapped(lib);
            if (mp.size() != 1 || mp.begin()->rfind(dir.str(), 0) != 0) return 5;
          }
          // In the pack's order: the libraries first, then the runtime.
          std::pair<std::string, std::vector<std::string>> order{dir.str(), {}};
          dl_iterate_phdr(
              [](dl_phdr_info *info, size_t, void *data) {
                auto *v = static_cast<std::pair<std::string, std::vector<std::string>> *>(data);
                if (info->dlpi_name && std::string(info->dlpi_name).rfind(v->first, 0) == 0)
                  v->second.push_back(info->dlpi_name);
                return 0;
              },
              &order);
          if (order.second.size() != 3 || order.second[0].find("libfakecudart") == std::string::npos ||
              order.second[1].find("libfakecudnn") == std::string::npos ||
              order.second[2].find("libonnxruntime") == std::string::npos)
            return 6;
          // onnx-cpu (served by the same runtime) and the probe again load nothing more.
          l.probe("onnx-cuda");
          for (const char *lib : {"libfakecudart.so.12", "libfakecudnn.so.9", "libonnxruntime"})
            if (mapped(lib).size() != 1) return 7;
          const auto loaded = l.loaded_components();
          if (loaded.size() != 3 || !loaded.count("fake-cudart") || !loaded.count("fake-cudnn")) return 8;
          return 0;
        }) == 0);
}

TEST_CASE("two packs serve onnx-cuda: the installed one carrying the most components; none: the reason names the bundled one") {
  TempDir w, dir;
  const Wheel ort = make_wheel(w.path, "1.3.0");
  const Wheel cudart = make_lib_wheel(w.path, "cuda_runtime", "libfakecudart.so.12");
  const Wheel cudnn = make_lib_wheel(w.path, "cudnn", "libfakecudnn.so.9");
  const Manifest m = Manifest::parse(cuda_manifest(ort, cudart, cudnn));
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(dir.str());
    const EngineState s = l.describe("onnx-cuda");
    CHECK_FALSE(s.installed);
    CHECK(s.reason == "engine pack not installed: depz engines install gpu-bundled");
    CHECK(s.details.at("packs") == json({"gpu-bundled", "gpu"}));
  }
  FetcherConfig fc = fetcher(m, dir.str(), w.str());
  fc.accepted_licences = kNvidia;
  Fetcher(fc).install(kLean);
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(dir.str());
    const EngineState s = l.describe("onnx-cuda");
    CHECK(s.installed);
    CHECK(s.pack == "gpu");  // the runtime only: its CUDA libraries are the system's
  }
  Fetcher(fc).install(kBundled);
  {
    Loader l(loader_config(m, {plugins("good")}));
    l.add_search_path(dir.str());
    CHECK(l.describe("onnx-cuda").pack == "gpu-bundled");
  }
}

TEST_CASE("packs of one engine, none installed: the reason is a pack with a runtime for this platform, before one without") {
  // tensorrt11 (JetPack 7.2.2's system TensorRT only) sorts first by name; on another host its
  // "no runtime for this platform" must not be the reason tensorrt-fp16 gives.
  TempDir w, dir;
  const Wheel wa = make_wheel(w.path, "1.2.3");
  json j = json::parse(manifest_json({{"zz-here", "ort-here", "1.2.3", 0, {"onnx-cpu"}, &wa}}));
  j["packs"]["aa-elsewhere"] = {{"plugin", "onnx"}, {"engines", {"onnx-cpu"}}, {"components", {"ort-elsewhere"}}};
  json other = j["components"]["ort-here"];
  other["ort_flavour"] = "aa-elsewhere";
  json row = other["platforms"][host_platform()];
  other["platforms"] = {{host_platform() == "linux-aarch64" ? "windows-amd64" : "linux-aarch64", row}};
  j["components"]["ort-elsewhere"] = other;
  const Manifest m = Manifest::parse(j.dump());
  Loader l(loader_config(m, {plugins("good")}));
  l.add_search_path(dir.str());
  const EngineState s = l.describe("onnx-cpu");
  CHECK_FALSE(s.installed);
  CHECK(s.reason == "engine pack not installed: depz engines install zz-here");
  CHECK(s.details.at("packs") == json({"zz-here", "aa-elsewhere"}));
}

TEST_CASE("a platform row's own version: its directory, its record and the listing; the loader takes it as pinned") {
  TempDir w, dir;
  const Wheel ort = make_wheel(w.path, "1.3.0");
  const Wheel cudart = make_lib_wheel(w.path, "cuda_runtime", "libfakecudart.so.12");
  const Wheel cudnn = make_lib_wheel(w.path, "cudnn", "libfakecudnn.so.9");
  json mj = json::parse(cuda_manifest(ort, cudart, cudnn));
  // NVIDIA publishes some libraries for one platform at another patch version (cuBLAS 12.9.2.10
  // on Windows, 12.9.3.13 on Linux): the row says so.
  mj["components"]["fake-cudnn"]["platforms"][host_platform()]["version"] = "12.9.2.10";
  const Manifest m = Manifest::parse(mj.dump());
  const Component *c = m.component("fake-cudnn");
  REQUIRE(c != nullptr);
  CHECK(c->version == "12.9.79");
  CHECK(c->version_of(c->for_platform(host_platform())) == "12.9.2.10");
  CHECK(c->version_of(nullptr) == "12.9.79");
  CHECK(m.component("fake-cudart")->version_of(m.component("fake-cudart")->for_platform(host_platform())) == "12.9.79");
  FetcherConfig fc = fetcher(m, dir.str(), w.str());
  fc.accepted_licences = kNvidia;
  Fetcher f(fc);
  f.install(kBundled);
  const std::string name = "fake-cudnn-12.9.2.10-" + cudnn.sha.substr(0, 16);
  REQUIRE(fs::exists(dir.path / "_runtimes" / name / kComponentRecord));
  CHECK(json::parse(read_file(dir.path / "_runtimes" / name / kComponentRecord)).at("version") == "12.9.2.10");
  bool listed = false;
  const json listing = f.list();  // kept: a range over a member of a temporary would dangle
  for (const auto &p : listing.at("packs"))
    if (p.at("name") == "gpu-bundled")
      for (const auto &comp : p.at("components"))
        if (comp.at("name") == "fake-cudnn") {
          listed = true;
          CHECK(comp.at("version") == "12.9.2.10");
          CHECK(comp.at("dir") == name);
          CHECK(comp.at("installed") == true);
        }
  CHECK(listed);
  Loader l(loader_config(m, {plugins("good")}));
  l.add_search_path(dir.str());
  const ComponentLocation loc = l.find_component(*c);
  CHECK(loc.version == "12.9.2.10");
  CHECK(loc.pinned);
  CHECK_FALSE(loc.untested);
  CHECK(l.describe("onnx-cuda").pack == "gpu-bundled");
}

// ---- the fetcher ---------------------------------------------------------------------------

TEST_CASE("fetcher: install over file://, the component and the ref, idempotent") {
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  Fetcher f(fetcher(m, dir.str(), w.str()));
  CHECK(f.list().at("packs").at(0).at("installed") == false);
  f.install({"cpu"});
  const std::string comp = "ort-test-1.2.3-" + wheel.sha.substr(0, 16);
  const fs::path cdir = dir.path / "_runtimes" / comp;
  CHECK(fs::exists(cdir / "libonnxruntime.so.1.2.3"));
  CHECK_FALSE(fs::exists(cdir / "unused.py"));  // only the manifest's globs
  const json rec = json::parse(read_file(cdir / kComponentRecord));
  CHECK(rec.at("files").size() == 1);
  CHECK(rec.at("files").at("libonnxruntime.so.1.2.3") == sha256_file(runtime_lib("1.2.3")));
  const json ref = json::parse(read_file(dir.path / "_refs" / "sdk-a.json"));
  CHECK(ref.at("components") == json::array({comp}));
  CHECK(f.stats().bytes_downloaded == wheel.size);
  CHECK(f.list().at("packs").at(0).at("installed") == true);
  CHECK(f.verify() == 1);
  // Again: nothing downloaded.
  Fetcher again(fetcher(m, dir.str(), w.str()));
  again.install({"cpu"});
  CHECK(again.stats().bytes_downloaded == 0);
  CHECK(again.stats().components_present == 1);
  // An unknown pack, a manifest URL that is not the mirror's.
  CHECK(expect_error([&] { again.install({"nope"}); }).code() == DEPZ_E_NOT_FOUND);
}

TEST_CASE("fetcher: an interrupted download resumes from what is there, and only the rest is fetched") {
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  FetcherConfig c = fetcher(m, dir.str(), w.str());
  depz::testing::Heard heard;  // stop at the first bytes
  heard.cancel = [](const depz_progress_event_t &e) { return e.done > 0; };
  c.listener = {&depz::testing::Heard::fn, &heard};
  Fetcher first(c);
  CHECK(expect_error([&] { first.install({"cpu"}); }).code() == DEPZ_E_ABORTED);
  const fs::path part = dir.path / "_downloads" / (wheel.sha + ".part");
  REQUIRE(fs::exists(part));
  CHECK(fs::file_size(part) == first.stats().bytes_downloaded);
  CHECK(fs::file_size(part) > 0);
  const uint64_t have = wheel.size / 2;  // (a file:// this small is all there at the first news)
  fs::resize_file(part, have);
  CHECK_FALSE(fs::exists(dir.path / "_runtimes"));  // no half component
  Fetcher second(fetcher(m, dir.str(), w.str()));
  second.install({"cpu"});
  CHECK(second.stats().resumed_from == have);
  CHECK(second.stats().bytes_downloaded == wheel.size - have);
  CHECK(second.verify() == 1);
  CHECK_FALSE(fs::exists(part));
}

TEST_CASE("fetcher over http: a transfer cut short leaves its .part; the next install resumes it with a Range") {
  std::string why;
  if (depz::net::libcurl_version(&why).empty()) {
    MESSAGE("skipped: no libcurl here (" << why << ")");
    return;
  }
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  depz::testing::HttpTestServer server;
  depz::testing::Route r{read_file(wheel.path)};
  r.cut_after = 120000;  // the first answer ends early
  server.set("/w/" + wheel.name, r);
  Fetcher first(fetcher(m, dir.str(), server.url("/w/")));
  CHECK(expect_error([&] { first.install({"cpu"}); }).code() == DEPZ_E_DOWNLOAD_FAILED);
  const fs::path part = dir.path / "_downloads" / (wheel.sha + ".part");
  REQUIRE(fs::exists(part));
  const uint64_t have = fs::file_size(part);
  CHECK(have > 0);
  CHECK(have <= 120000);
  Fetcher second(fetcher(m, dir.str(), server.url("/w/")));
  second.install({"cpu"});
  CHECK(second.stats().resumed_from == have);
  CHECK(second.stats().bytes_downloaded == wheel.size - have);
  CHECK(second.verify() == 1);
  const auto reqs = server.requests();
  REQUIRE(reqs.size() == 2);
  CHECK(reqs[1].second == "bytes=" + std::to_string(have) + "-");
  // a mirror that serves another file: refused by its sha256, its .part removed
  TempDir dir2;
  server.set("/w/" + wheel.name, depz::testing::Route{std::string(static_cast<size_t>(wheel.size), 'x')});
  Fetcher wrong(fetcher(m, dir2.str(), server.url("/w/")));
  const EngineError e = expect_error([&] { wrong.install({"cpu"}); });
  CHECK(e.code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(std::string(e.what()) == "the downloaded file is not the pinned one");
  CHECK(fs::is_empty(dir2.path / "_downloads"));
}

TEST_CASE("fetcher over http: a transfer cut short is tried again from where it stopped, within the install") {
  std::string why;
  if (depz::net::libcurl_version(&why).empty()) {
    MESSAGE("skipped: no libcurl here (" << why << ")");
    return;
  }
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  depz::testing::HttpTestServer server;
  depz::testing::Route r{read_file(wheel.path)};
  r.cut_after = 50000;
  r.cut_times = 2;  // two cut answers, then a whole one
  server.set("/w/" + wheel.name, r);
  FetcherConfig cfg = fetcher(m, dir.str(), server.url("/w/"));
  cfg.retry_delays_ms = {0, 0, 0};
  Fetcher f(cfg);
  f.install({"cpu"});
  CHECK(f.stats().download_retries == 2);
  CHECK(f.stats().bytes_downloaded == wheel.size);  // every byte once: each try resumed
  CHECK(f.verify() == 1);
  const auto reqs = server.requests();
  REQUIRE(reqs.size() == 3);
  CHECK(reqs[0].second.empty());
  CHECK(reqs[1].second.rfind("bytes=", 0) == 0);
  CHECK(reqs[2].second.rfind("bytes=", 0) == 0);
  CHECK(reqs[1].second != reqs[2].second);
}

TEST_CASE("fetcher over http: when every try fails, download_failed says so and the .part waits for the next install") {
  std::string why;
  if (depz::net::libcurl_version(&why).empty()) {
    MESSAGE("skipped: no libcurl here (" << why << ")");
    return;
  }
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  depz::testing::HttpTestServer server;
  depz::testing::Route r{read_file(wheel.path)};
  r.cut_after = 20000;
  r.cut_times = 100;
  server.set("/w/" + wheel.name, r);
  FetcherConfig cfg = fetcher(m, dir.str(), server.url("/w/"));
  cfg.retry_delays_ms = {0, 0};
  Fetcher f(cfg);
  const EngineError e = expect_error([&] { f.install({"cpu"}); });
  CHECK(e.code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(e.details()["tries"] == 3);
  CHECK(e.details()["size"] == wheel.size);
  const uint64_t have = e.details()["have"].get<uint64_t>();
  CHECK(have > 0);
  CHECK(have < wheel.size);
  CHECK(std::string(e.what()).find("failed 3 times") != std::string::npos);
  CHECK(server.requests().size() == 3);
  const fs::path part = dir.path / "_downloads" / (wheel.sha + ".part");
  REQUIRE(fs::exists(part));
  CHECK(fs::file_size(part) == have);
  // the server recovers: the next install resumes from what the tries kept
  server.set("/w/" + wheel.name, depz::testing::Route{read_file(wheel.path)});
  Fetcher next(fetcher(m, dir.str(), server.url("/w/")));
  next.install({"cpu"});
  CHECK(next.stats().resumed_from == have);
  CHECK(next.verify() == 1);
}

TEST_CASE("fetcher over http: a refused request is not tried again, a server error is") {
  std::string why;
  if (depz::net::libcurl_version(&why).empty()) {
    MESSAGE("skipped: no libcurl here (" << why << ")");
    return;
  }
  TempDir w, dir, dir2;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  depz::testing::HttpTestServer server;
  depz::testing::Route gone{"no"};
  gone.status = 404;
  server.set("/w/" + wheel.name, gone);
  FetcherConfig cfg = fetcher(m, dir.str(), server.url("/w/"));
  cfg.retry_delays_ms = {0, 0};
  Fetcher f(cfg);
  CHECK(expect_error([&] { f.install({"cpu"}); }).code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(server.requests().size() == 1);
  CHECK(f.stats().download_retries == 0);
  depz::testing::Route busy{"busy"};
  busy.status = 503;
  server.set("/w/" + wheel.name, busy);
  FetcherConfig cfg2 = fetcher(m, dir2.str(), server.url("/w/"));
  cfg2.retry_delays_ms = {0, 0};
  Fetcher g(cfg2);
  const EngineError e = expect_error([&] { g.install({"cpu"}); });
  CHECK(e.code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(e.details()["tries"] == 3);
  CHECK(server.requests().size() == 1 + 3);
}

TEST_CASE("fetcher over http: a cancel during the wait before the next try stops at once; the .part stays") {
  std::string why;
  if (depz::net::libcurl_version(&why).empty()) {
    MESSAGE("skipped: no libcurl here (" << why << ")");
    return;
  }
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  depz::testing::HttpTestServer server;
  depz::testing::Route busy{"busy"};
  busy.status = 503;
  server.set("/w/" + wheel.name, busy);
  FetcherConfig cfg = fetcher(m, dir.str(), server.url("/w/"));
  cfg.retry_delays_ms = {30000};  // a long wait: only a cancel ends it early
  const auto t0 = std::chrono::steady_clock::now();
  int asked_in_wait = 0;
  depz::testing::Heard heard;
  heard.cancel = [&](const depz_progress_event_t &) {
    // the first try is over (one request, 503) when the server has seen it: from then on, stop
    return !server.requests().empty() && ++asked_in_wait >= 3;
  };
  cfg.listener = {&depz::testing::Heard::fn, &heard};
  Fetcher f(cfg);
  const EngineError e = expect_error([&] { f.install({"cpu"}); });
  const auto took = std::chrono::steady_clock::now() - t0;
  CHECK(e.code() == DEPZ_E_ABORTED);
  CHECK(took < std::chrono::seconds(5));
  CHECK(asked_in_wait == 3);  // asked in slices, not once at the end
  CHECK(server.requests().size() == 1);
  CHECK(fs::exists(dir.path / "_downloads" / (wheel.sha + ".part")));
  CHECK(f.stats().download_retries == 0);
}

TEST_CASE("fetcher: DEPZ_ENGINE_INDEX is the mirror when the options name none; the options' own wins") {
  TempDir w, dir, dir2, empty;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  // a folder serving the pinned files by name; the earlier value back at scope exit, also when
  // a CHECK below throws
  struct IndexVar {
    std::optional<std::string> old;
    explicit IndexVar(const std::string &v) {
      if (const char *o = std::getenv("DEPZ_ENGINE_INDEX")) old = o;
      put(v.c_str());
    }
    ~IndexVar() { put(old ? old->c_str() : nullptr); }
    static void put(const char *v) {
#if defined(_WIN32)
      _putenv_s("DEPZ_ENGINE_INDEX", v ? v : "");
#else
      if (v) setenv("DEPZ_ENGINE_INDEX", v, 1);
      else unsetenv("DEPZ_ENGINE_INDEX");
#endif
    }
  } index_var(w.str());
  {
    Fetcher f(fetcher(m, dir.str(), ""));
    f.install({"cpu"});
    CHECK(f.verify() == 1);
  }
  {
    // an index_mirror of the options is used, not the variable: an empty folder has no file
    Fetcher g(fetcher(m, dir2.str(), empty.str()));
    CHECK(expect_error([&] { g.install({"cpu"}); }).code() == DEPZ_E_NOT_FOUND);  // the file is not there
  }
}

TEST_CASE("download_retryable: the network and the server's state, never the request, the Range or a file://") {
  CHECK(download_retryable("https://x/y", json{{"http_status", 0}}, "the download failed"));
  CHECK(download_retryable("https://x/y", json{{"http_status", 206}}, "the download failed"));  // a cut transfer
  CHECK(download_retryable("http://x/y", json{{"http_status", 503}}, "the download failed"));
  CHECK(download_retryable("https://x/y", json{{"http_status", 429}}, "the download failed"));
  CHECK(download_retryable("https://x/y", json{{"http_status", 408}}, "the download failed"));
  CHECK(download_retryable("https://x/y", json::object(), "the download failed"));
  CHECK_FALSE(download_retryable("https://x/y", json{{"http_status", 404}}, "the download failed"));
  CHECK_FALSE(download_retryable("https://x/y", json{{"http_status", 403}}, "the download failed"));
  CHECK_FALSE(download_retryable("https://x/y", json{{"http_status", 200}}, "the server does not resume downloads"));
  CHECK_FALSE(download_retryable("file:///x/y", json{{"http_status", 0}}, "the download failed"));
  CHECK(kDownloadRetryDelaysMs.size() == 5);  // 6 tries per download by default
}

TEST_CASE("fetcher: a wrong file is refused and never resumed") {
  TempDir w, dir;
  Wheel wheel = make_wheel(w.path, "1.2.3");
  wheel.sha = std::string(64, 'a');  // the manifest pins another file
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  Fetcher f(fetcher(m, dir.str(), w.str()));
  const EngineError e = expect_error([&] { f.install({"cpu"}); });
  CHECK(e.code() == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(std::string(e.what()) == "the downloaded file is not the pinned one");
  CHECK(fs::is_empty(dir.path / "_downloads"));
}

TEST_CASE("fetcher: the lock - an install while another process holds it is busy, then goes through") {
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  fs::create_directories(dir.path);
  int to_child[2], from_child[2];
  REQUIRE(pipe(to_child) == 0);
  REQUIRE(pipe(from_child) == 0);
  const pid_t pid = fork();
  if (pid == 0) {  // holds the lock until told to go
    const int fd = ::open((dir.path / ".lock").c_str(), O_RDWR | O_CREAT, 0644);
    ::flock(fd, LOCK_EX);
    char ch = 'L';
    (void)!write(from_child[1], &ch, 1);
    (void)!read(to_child[0], &ch, 1);
    _exit(0);
  }
  char ch;
  REQUIRE(read(from_child[0], &ch, 1) == 1);
  FetcherConfig c = fetcher(m, dir.str(), w.str());
  c.wait_for_lock = false;
  Fetcher f(c);
  const EngineError e = expect_error([&] { f.install({"cpu"}); });
  CHECK(e.code() == DEPZ_E_BUSY);
  CHECK(f.stats().bytes_downloaded == 0);
  (void)!write(to_child[1], "x", 1);
  int status = 0;
  waitpid(pid, &status, 0);
  f.install({"cpu"});
  CHECK(f.stats().components_installed == 1);
}

TEST_CASE("fetcher: a component this host cannot run is refused before any download, with the reason") {
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  PackSpec spec{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel};
  spec.glibc_min = "2.27";
  const Manifest m = Manifest::parse(manifest_json({spec}));
  FetcherConfig c = fetcher(m, dir.str(), w.str());
  c.glibc_override = "2.17";  // an old host
  c.glibc_overridden = true;
  Fetcher f(c);
  const EngineError e = expect_error([&] { f.install({"cpu"}); });
  CHECK(e.code() == DEPZ_E_UNSUPPORTED_PLATFORM);
  CHECK(std::string(e.what()) == "the component needs glibc 2.27 or newer; this host has glibc 2.17");
  CHECK(e.details().at("component") == "ort-test");
  CHECK(f.stats().bytes_downloaded == 0);
  CHECK_FALSE(fs::exists(dir.path / "_downloads"));
}

TEST_CASE("fetcher: prune removes only what no ref names, only when asked") {
  TempDir w, dir;
  const Wheel wa = make_wheel(w.path, "1.2.3"), wb = make_wheel(w.path, "1.3.0");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-a", "1.2.3", 0, {"onnx-cpu"}, &wa},
                                                    {"gpu", "ort-b", "1.3.0", 1, {"onnx-cpu", "onnx-cuda"}, &wb}}));
  Fetcher(fetcher(m, dir.str(), w.str(), "sdk-a")).install({"cpu"});
  Fetcher(fetcher(m, dir.str(), w.str(), "sdk-b")).install({"gpu"});  // another SDK install
  const std::string a = "ort-a-1.2.3-" + wa.sha.substr(0, 16), b = "ort-b-1.3.0-" + wb.sha.substr(0, 16);
  Fetcher f(fetcher(m, dir.str(), w.str()));
  write_file(dir.path / "_tmp" / "ort-a.4242" / "half.so", "half");  // a killed install's
  CHECK(f.prune() == 0);  // both referenced
  CHECK_FALSE(fs::exists(dir.path / "_tmp"));
  fs::remove(dir.path / "_refs" / "sdk-b.json");  // that SDK went away
  CHECK(fs::exists(dir.path / "_runtimes" / b));  // nothing removed until prune runs
  CHECK(f.prune() == 1);
  CHECK(fs::exists(dir.path / "_runtimes" / a));
  CHECK_FALSE(fs::exists(dir.path / "_runtimes" / b));
  // Completed downloads (a pack's cache) go; an unfinished one stays, to resume.
  Fetcher(fetcher(m, dir.str(), w.str())).pack({"cpu"}, (dir.path / "_tmp" / "p.tar").string());
  REQUIRE(fs::exists(dir.path / "_downloads" / (wa.sha + ".download")));
  write_file(dir.path / "_downloads" / (wb.sha + ".part"), "half");
  Fetcher g(fetcher(m, dir.str(), w.str()));
  CHECK(g.prune() == 0);
  CHECK(g.stats().downloads_removed == 1);
  CHECK_FALSE(fs::exists(dir.path / "_downloads" / (wa.sha + ".download")));
  CHECK(fs::exists(dir.path / "_downloads" / (wb.sha + ".part")));
}

TEST_CASE("fetcher: verify finds a changed file") {
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  Fetcher f(fetcher(m, dir.str(), w.str()));
  f.install({"cpu"});
  const fs::path lib = dir.path / "_runtimes" / ("ort-test-1.2.3-" + wheel.sha.substr(0, 16)) / "libonnxruntime.so.1.2.3";
  {
    std::fstream io(lib, std::ios::in | std::ios::out | std::ios::binary);
    io.seekp(100);
    io.put('\x5a');
  }
  const EngineError e = expect_error([&] { f.verify(); });
  CHECK(e.code() == DEPZ_E_IO_ERROR);
  CHECK(e.details().at("mismatched").at(0).get<std::string>().find("libonnxruntime.so.1.2.3") != std::string::npos);
}

// F-arm-pi5-01: an installed ONNX Runtime cut short (an interrupted copy, a disk error) made
// glibc's dlopen die with SIGBUS, while describe listed it as available. Now it is never opened,
// by two guards: the files' SHA-256 its install recorded ("runtime damaged", the reference's
// words; engines_api_tests checks them in full), and for a runtime whose record lists no hashes
// (or one found outside _runtimes) an ELF whose segments or headers lie past its end
// (elf_cut_short: "the installed <component> runtime is damaged (...)"). Either way the engine is
// refused with a DepzError, nothing is mapped, and install puts the runtime back.
TEST_CASE("an installed runtime cut short: never loaded, described as damaged, refused; install puts it back") {
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  Fetcher f(fetcher(m, dir.str(), w.str()));
  f.install({"cpu"});
  const fs::path cdir = dir.path / "_runtimes" / ("ort-test-1.2.3-" + wheel.sha.substr(0, 16));
  const fs::path lib = cdir / "libonnxruntime.so.1.2.3";
  CHECK(elf_cut_short(lib.string()).empty());  // whole as installed
  const std::string bytes = read_file(lib);
  REQUIRE(bytes.size() > 4096);
  fs::resize_file(lib, 4096);
  CHECK(elf_cut_short(lib.string()).find("the file has 4096 bytes") != std::string::npos);
  CHECK(elf_cut_short(runtime_lib("1.2.3")).empty());
  // the record without its hashes (an older install): the ELF guard
  const std::string record = read_file(cdir / kComponentRecord);
  json bare = json::parse(record);
  REQUIRE(bare.contains("files"));
  bare.erase("files");
  write_file(cdir / kComponentRecord, bare.dump(1));
  CHECK(in_child([&] {
          Loader l(loader_config(m, {plugins("good")}));
          l.add_search_path(dir.str());
          for (const EngineState &s : {l.describe("onnx-cpu"), l.probe("onnx-cpu")}) {
            if (!s.installed || s.usable == 1) return 2;
            if (s.reason.rfind("the installed ort-test runtime is damaged (libonnxruntime.so.1.2.3: ", 0) != 0 ||
                s.reason.find("): depz engines install cpu") == std::string::npos) {
              std::fprintf(stderr, "reason: '%s'\n", s.reason.c_str());
              return 3;
            }
            if (s.details.at("damaged_file") != lib.string() || s.details.at("install") != "depz engines install cpu") return 4;
          }
          const EngineError e = expect_error([&] { l.engine("onnx-cpu"); });
          if (e.code() != DEPZ_E_UNAVAILABLE || std::string(e.what()).find("is damaged") == std::string::npos) return 5;
          return mapped("libonnxruntime").empty() ? 0 : 6;  // never opened
        }) == 0);
  // the record as installed: its hashes find the file first
  write_file(cdir / kComponentRecord, record);
  CHECK(in_child([&] {
          Loader l(loader_config(m, {plugins("good")}));
          l.add_search_path(dir.str());
          for (const EngineState &s : {l.describe("onnx-cpu"), l.probe("onnx-cpu")}) {
            if (s.usable == 1) return 2;
            if (s.reason.rfind("runtime damaged (cut short or replaced since its install): depz engines install cpu", 0) != 0) {
              std::fprintf(stderr, "reason: '%s'\n", s.reason.c_str());
              return 3;
            }
            if (s.details.value("reason", "") != "runtime damaged" || s.details.value("install", "") != "depz engines install cpu")
              return 4;
          }
          const EngineError e = expect_error([&] { l.engine("onnx-cpu"); });
          if (e.code() != DEPZ_E_UNAVAILABLE || std::string(e.what()).find("runtime damaged") == std::string::npos) return 5;
          return mapped("libonnxruntime").empty() ? 0 : 6;  // never opened
        }) == 0);
  // install again: the damaged folder is put back, the file whole as the wheel's
  Fetcher again(fetcher(m, dir.str(), w.str()));
  again.install({"cpu"});
  CHECK(again.stats().components_installed == 1);
  CHECK(again.stats().components_present == 0);
  CHECK(read_file(lib) == bytes);
  Loader l(loader_config(m, {plugins("good")}));
  l.add_search_path(dir.str());
  const EngineState s = l.describe("onnx-cpu");
  CHECK(s.installed);
  CHECK(s.reason.find("damaged") == std::string::npos);
  CHECK_FALSE(s.details.contains("damaged_file"));
}

TEST_CASE("fetcher: an installed component without a readable record is not installed, and is made again") {
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  Fetcher(fetcher(m, dir.str(), w.str())).install({"cpu"});
  const fs::path record =
      dir.path / "_runtimes" / ("ort-test-1.2.3-" + wheel.sha.substr(0, 16)) / kComponentRecord;
  const std::string whole = read_file(record);
  for (const std::string damage : {"", "{cut", "[]", "missing"}) {
    CAPTURE(damage);
    if (damage == "missing") fs::remove(record);
    else write_file(record, damage);
    Fetcher f(fetcher(m, dir.str(), w.str()));
    CHECK(f.list().at("packs").at(0).at("installed") == false);
    CHECK(f.list().at("packs").at(0).at("components").at(0).at("installed") == false);
    const EngineError e = expect_error([&] { f.verify(); });
    CHECK(e.details().at("mismatched") ==
          json::array({record.parent_path().filename().string() + "/" + kComponentRecord}));
    LoaderConfig c = loader_config(m, {});
    c.shared_dir = dir.str();
    CHECK(Loader(c).find_component(*m.component("ort-test")).dir.empty());
    f.install({"cpu"});
    CHECK(f.stats().components_installed == 1);
    REQUIRE(fs::exists(record));
    CHECK(read_file(record) == whole);
    CHECK(f.list().at("packs").at(0).at("installed") == true);
  }
}

TEST_CASE("fetcher: a disk that takes no more bytes is io_error with the file, not the program's cancel") {
  TempDir w, dir;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  CHECK(in_child([&] {
          std::signal(SIGXFSZ, SIG_IGN);  // a file past the limit: the write fails (EFBIG)
          const rlimit limit{50000, 50000};
          if (setrlimit(RLIMIT_FSIZE, &limit) != 0) return 2;
          Fetcher f(fetcher(m, dir.str(), w.str()));
          const EngineError e = expect_error([&] { f.install({"cpu"}); });
          if (e.code() != DEPZ_E_IO_ERROR) return 3;
          return e.details().value("path", "").find(wheel.sha + ".part") != std::string::npos ? 0 : 4;
        }) == 0);
}

TEST_CASE("fetcher: an archive that cannot be written is an io_error, and nothing of it stays") {
  TempDir w, dir, tars;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  const std::string archive = (tars.path / "engines.tar").string();
  CHECK(in_child([&] {
          std::signal(SIGXFSZ, SIG_IGN);  // a file past the limit: the write fails (EFBIG)
          const rlimit limit{wheel.size + 600, wheel.size + 600};  // the vendor's file fits, the tar does not
          if (setrlimit(RLIMIT_FSIZE, &limit) != 0) return 2;
          Fetcher f(fetcher(m, dir.str(), w.str()));
          return expect_error([&] { f.pack({"cpu"}, archive); }).code() == DEPZ_E_IO_ERROR ? 0 : 3;
        }) == 0);
  CHECK(fs::is_empty(tars.path));
  CHECK(fs::is_empty(dir.path / "_tmp"));
}

TEST_CASE("fetcher: a mirror folder with a percent sign in its name") {
  TempDir w, dir;
  for (const char *name : {"a%20b", "100%set"}) {
    const fs::path mirror = w.path / name;
    fs::create_directories(mirror);
    const Wheel wheel = make_wheel(mirror, "1.2.3");
    const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
    Fetcher f(fetcher(m, (dir.path / name).string(), mirror.string()));
    f.install({"cpu"});
    CHECK(f.stats().components_installed == 1);
    // the same as a URL the user wrote with a bare % in it
    std::string got;
    depz::net::FetchRequest r;
    r.url = "file://" + (w.path / "100%set.bin").string();
    write_file(w.path / "100%set.bin", "x");
    r.sink = [&](const void *d, size_t n) {
      got.append(static_cast<const char *>(d), n);
      return true;
    };
    depz::net::fetch(r);
    CHECK(got == "x");
  }
}

TEST_CASE("fetcher: pack, then install --from into an empty directory, is the tree of a direct install") {
  TempDir w, direct, packed, from, tars;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  Fetcher(fetcher(m, direct.str(), w.str())).install({"cpu"});
  const std::string archive = (tars.path / "engines.tar").string();
  Fetcher(fetcher(m, packed.str(), w.str())).pack({"cpu"}, archive);
  // Offline: no mirror, no URL is reachable.
  FetcherConfig offline = fetcher(m, from.str(), "file:///nonexistent");
  Fetcher f(offline);
  f.install_from(archive);
  CHECK(f.stats().bytes_downloaded == 0);
  auto tree = [](const fs::path &root) {
    std::map<std::string, std::string> t;
    // The verified record holds this machine's mtimes: it differs between two installs by design
    // (checked on its own below).
    for (const auto &e : fs::recursive_directory_iterator(root / "_runtimes"))
      if (e.is_regular_file() && e.path().filename() != kVerifiedRecord)
        t[fs::relative(e.path(), root).generic_string()] = sha256_file(e.path().string());
    t["_refs/sdk-a.json"] = read_file(root / "_refs" / "sdk-a.json");
    return t;
  };
  CHECK(tree(from.path) == tree(direct.path));
  // Both installs wrote a verified record of every file they unpacked, matching the files as they are.
  for (const fs::path &root : {direct.path, from.path}) {
    size_t components = 0;
    for (const auto &c : fs::directory_iterator(root / "_runtimes")) {
      if (!c.is_directory()) continue;
      components++;
      const json rec = json::parse(read_file(c.path() / kComponentRecord));
      REQUIRE_MESSAGE(fs::exists(c.path() / kVerifiedRecord), c.path().string());
      const json ver = json::parse(read_file(c.path() / kVerifiedRecord));
      CHECK(ver.size() == rec.at("files").size());
      for (const auto &[rel, sha] : rec.at("files").items()) {
        INFO(c.path().string(), " ", rel);
        REQUIRE(ver.contains(rel));
        const fs::path file = c.path() / rel;
        struct stat st {};
        REQUIRE(::stat(file.c_str(), &st) == 0);
        CHECK(ver.at(rel).at("sha256").get<std::string>() == sha.get<std::string>());
        CHECK(ver.at(rel).at("size").get<std::uint64_t>() == static_cast<std::uint64_t>(st.st_size));
        CHECK(ver.at(rel).at("mtime_ns").get<std::int64_t>() ==
              static_cast<std::int64_t>(st.st_mtim.tv_sec) * 1000000000LL + st.st_mtim.tv_nsec);
      }
    }
    CHECK(components == 1);
  }
  // The same files give the same archive (sorted, mtime 0, uid 0).
  const std::string again = (tars.path / "again.tar").string();
  Fetcher(fetcher(m, packed.str(), w.str())).pack({"cpu"}, again);
  CHECK(sha256_file(again) == sha256_file(archive));
  // The archive holds the pinned file itself, not an extracted tree.
  TempDir look;
  const auto members = tar_extract(archive, look.str());
  CHECK(members == std::vector<std::string>{"depz-engines-pack.json", "files/" + wheel.name});
  CHECK(sha256_file((look.path / "files" / wheel.name).string()) == wheel.sha);
}

// Unpacks an archive of `pack`, lets f change the folder, packs it again (as an attacker could).
template <class F>
std::string tampered(const std::string &archive, const fs::path &work, F &&f) {
  const fs::path dir = work / "unpacked";
  tar_extract(archive, dir.string());
  f(dir);
  std::vector<std::string> members;
  for (const auto &e : fs::recursive_directory_iterator(dir))
    if (e.is_regular_file()) members.push_back(fs::relative(e.path(), dir).generic_string());
  std::sort(members.begin(), members.end());
  const std::string out = (work / "tampered.tar").string();
  tar_write(out, dir.string(), members);
  std::error_code ec;
  fs::remove_all(dir, ec);
  return out;
}

TEST_CASE("fetcher: install --from trusts the SDK's manifest, not the archive") {
  TempDir w, packed, tars;
  const Wheel wheel = make_wheel(w.path, "1.2.3");
  const Manifest m = Manifest::parse(manifest_json({{"cpu", "ort-test", "1.2.3", 0, {"onnx-cpu"}, &wheel}}));
  const std::string archive = (tars.path / "engines.tar").string();
  Fetcher(fetcher(m, packed.str(), w.str())).pack({"cpu"}, archive);
  auto refused = [&](const std::string &bad) {
    TempDir into;
    Fetcher f(fetcher(m, into.str(), "file:///nonexistent"));
    const EngineError e = expect_error([&] { f.install_from(bad); });
    CHECK_FALSE(fs::exists(into.path / "_runtimes"));  // nothing installed
    CHECK_FALSE(fs::exists(into.path / "_refs"));
    return e;
  };
  SUBCASE("a changed wheel (its hash in the archive's own json changed too)") {
    const std::string bad = tampered(archive, tars.path, [&](const fs::path &d) {
      const fs::path whl = d / "files" / wheel.name;
      std::string bytes = read_file(whl);
      bytes[bytes.size() / 2] ^= 0x5a;
      write_file(whl, bytes);
      json about = json::parse(read_file(d / "depz-engines-pack.json"));
      about["files"][0]["sha256"] = sha256_file(whl.string());
      write_file(d / "depz-engines-pack.json", about.dump());
    });
    const EngineError e = refused(bad);
    CHECK(e.code() == DEPZ_E_IO_ERROR);
    CHECK(std::string(e.what()) == "a file of the archive is not the pinned one");
    CHECK(e.details().at("expected_sha256") == wheel.sha);
  }
  SUBCASE("a component the manifest does not list") {
    const std::string bad = tampered(archive, tars.path, [&](const fs::path &d) {
      write_file(d / "files" / "evil.whl", "x");
      json about = json::parse(read_file(d / "depz-engines-pack.json"));
      about["files"].push_back({{"component", "ort-evil"}, {"file", "files/evil.whl"}, {"sha256", sha256_file((d / "files" / "evil.whl").string())}, {"size", 1}});
      write_file(d / "depz-engines-pack.json", about.dump());
    });
    const EngineError e = refused(bad);
    CHECK(e.code() == DEPZ_E_INVALID_ARGUMENT);
    CHECK(e.details().at("component") == "ort-evil");
  }
  SUBCASE("a file the manifest does not pin") {
    const std::string bad = tampered(archive, tars.path, [&](const fs::path &d) { write_file(d / "files" / "extra.so", "x"); });
    const EngineError e = refused(bad);
    CHECK(std::string(e.what()) == "the archive holds a file this SDK's manifest does not pin");
  }
  SUBCASE("a pack the manifest does not have") {
    const std::string bad = tampered(archive, tars.path, [&](const fs::path &d) {
      json about = json::parse(read_file(d / "depz-engines-pack.json"));
      about["packs"] = {"evil"};
      write_file(d / "depz-engines-pack.json", about.dump());
    });
    CHECK(refused(bad).code() == DEPZ_E_NOT_FOUND);
  }
  SUBCASE("the pinned file missing") {
    const std::string bad = tampered(archive, tars.path, [&](const fs::path &d) { fs::remove(d / "files" / wheel.name); });
    CHECK(refused(bad).code() == DEPZ_E_NOT_FOUND);
  }
  SUBCASE("an archive for another platform") {
    const std::string bad = tampered(archive, tars.path, [&](const fs::path &d) {
      json about = json::parse(read_file(d / "depz-engines-pack.json"));
      about["platform"] = host_platform() == "linux-aarch64" ? "linux-x86_64" : "linux-aarch64";
      write_file(d / "depz-engines-pack.json", about.dump());
    });
    CHECK(refused(bad).code() == DEPZ_E_UNSUPPORTED_PLATFORM);
  }
}

TEST_CASE("a zip whose local header offsets are in zip64 extra fields (NVIDIA's large wheels) is read") {
  TempDir t, out;
  const fs::path zip = t.path / "zip64.whl";
  write_file(zip, make_zip({{"pkg/a.txt", "first"}, {"pkg/lib/b.so", "second member"}}, true));
  const auto members = zip_members(zip.string());
  CHECK(members.size() == 2);
  const auto written = zip_extract(zip.string(), {"pkg/lib/*"}, "pkg/lib/", out.str());
  REQUIRE(written.size() == 1);
  CHECK(read_file(out.path / "b.so") == "second member");
}

TEST_CASE("fetcher: an archive member that would leave the folder is refused") {
  TempDir t, out;
  const fs::path zip = t.path / "evil.whl";
  write_file(zip, make_zip({{"pkg/../../evil.so", "x"}}));
  const EngineError e = expect_error([&] { zip_extract(zip.string(), {"pkg/../../evil.so"}, "", out.str()); });
  CHECK(e.code() == DEPZ_E_IO_ERROR);
}

// ---- HTTP -----------------------------------------------------------------------------------

TEST_CASE("http: file:// with an offset; no libcurl gives unavailable naming the package and the offline path") {
  TempDir t;
  write_file(t.path / "f.bin", "0123456789");
  std::string got;
  depz::net::FetchRequest r;
  r.url = "file://" + (t.path / "f.bin").string();
  r.offset = 4;
  r.sink = [&](const void *d, size_t n) {
    got.append(static_cast<const char *>(d), n);
    return true;
  };
  depz::net::fetch(r);
  CHECK(got == "456789");
  r.url = "ftp://example.invalid/x";
  CHECK(expect_error([&] { depz::net::fetch(r); }).code() == DEPZ_E_INVALID_ARGUMENT);

  depz::net::set_libcurl_soname_for_tests("libcurl-depz-test-absent.so.4");
  // a loopback URL: the diagnostic is about the missing library, not the host (a site would be
  // refused first under DEPZ_TEST_LOOPBACK_ONLY=1, every test's environment; port 9: nothing
  // listens, and nothing is asked anyway - the library is not there)
  r.url = "http://127.0.0.1:9/x.whl";
  r.offset = 0;
  const EngineError e = expect_error([&] { depz::net::fetch(r); });
  CHECK(e.code() == DEPZ_E_UNAVAILABLE);
  const std::string msg = e.what();
  CHECK(msg.find("libcurl4") != std::string::npos);
  CHECK(msg.find("depz engines install --from <archive>") != std::string::npos);
  CHECK(e.details().at("url") == "http://127.0.0.1:9/x.whl");
  depz::net::set_libcurl_soname_for_tests("");
  // This host's libcurl (when it has one) is new enough; nothing is fetched.
  std::string why;
  const std::string v = depz::net::libcurl_version(&why);
  if (!v.empty()) CHECK(compare_versions(v, "7.32.0") >= 0);
}
