// SPDX-License-Identifier: Apache-2.0
//
// depz_prepare_model through the public C API: what is refused before a byte is fetched, a missing engine
// pack (installed from the pinned wheel in DEPZ_WHEEL_DIR; a licence is never accepted by the library), what
// a program is told, a cancel. No network: the model index is an empty folder.
// The process has a HOME of its own (main): no engines directory of the machine is seen.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <depz/depz.hpp>
#include <depz/inference.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>
#include <nlohmann/json.hpp>
#include <string>

#include <unistd.h>

#include "heard.hpp"

namespace fs = std::filesystem;
using depz::testing::Heard;
using nlohmann::json;

namespace {

fs::path g_home;

struct Context {
  depz_context *c = nullptr;
  std::string cache = (g_home / "cache").string(), index = "file://" + (g_home / "no-models").string();
  Context() {
    depz_config_t cfg;
    depz_config_init(&cfg);
    cfg.cache_dir = cache.c_str();
    REQUIRE(depz_context_create(&cfg, &c) == DEPZ_OK);
    depz_inference_config_t i;
    depz_inference_config_init(&i);
    i.model_index = index.c_str();
    REQUIRE(depz_inference_configure(c, &i) == DEPZ_OK);
  }
  ~Context() { depz_context_release(c); }
};

depz_prepare_options_t options() {
  depz_prepare_options_t o;
  depz_prepare_options_init(&o);
  return o;
}

depz_prepared_t prepared() {
  depz_prepared_t p{};
  p.struct_size = sizeof p;
  return p;
}

std::string message() {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  return e.message;
}

[[maybe_unused]] json details() {
  char buf[4096];
  size_t needed = 0;
  REQUIRE(depz_last_error_details(buf, sizeof buf, &needed) == DEPZ_OK);
  return json::parse(buf);
}

}  // namespace

// ---- the self-check ------------------------------------------------------------------

namespace {

// A computer of a test's own: files under a folder that DEPZ_TEST_MACHINE_ROOT names while this lives.
struct Machine {
  fs::path root;
  explicit Machine(const std::string &name) : root(g_home / name) {
    fs::create_directories(root);
    setenv("DEPZ_TEST_MACHINE_ROOT", root.c_str(), 1);
  }
  ~Machine() { unsetenv("DEPZ_TEST_MACHINE_ROOT"); }
  void file(const std::string &path, const std::string &text) const {
    fs::create_directories((root / path).parent_path());
    std::ofstream(root / path, std::ios::binary) << text;
  }
};

json check(depz_context *c, const char *expect = nullptr, bool scan = true) {
  depz_check_options_t o;
  depz_check_options_init(&o);
  o.expect_engine = expect;
  if (!scan) o.camera_scan = DEPZ_SWITCH_OFF;
  depz_check_report *r = nullptr;
  REQUIRE_MESSAGE(depz_check(c, &o, &r) == DEPZ_OK, message());
  size_t needed = 0;
  CHECK(depz_check_report_json(r, nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT);
  std::string text(needed, '\0');
  REQUIRE(depz_check_report_json(r, text.data(), text.size(), &needed) == DEPZ_OK);
  const json j = json::parse(text.c_str());
  // the lines and the document are the same
  static const char *const kWords[] = {"ok", "info", "warn", "fail"};
  size_t n = 0;
  REQUIRE(depz_check_report_count(r, &n) == DEPZ_OK);
  REQUIRE(j.at("checks").size() == n);
  bool failed = false;
  for (size_t i = 0; i < n; i++) {
    depz_check_item_t one{};
    one.struct_size = sizeof one;
    REQUIRE(depz_check_report_at(r, i, &one) == DEPZ_OK);
    const json &c1 = j.at("checks")[i];
    CHECK(c1.at("id") == one.id);
    CHECK(c1.at("status") == kWords[one.status]);
    CHECK(c1.at("message") == one.message);
    CHECK(c1.value("fix", "") == one.fix);
    CHECK(c1.value("code", "") == one.code);
    CHECK_MESSAGE((one.status < DEPZ_CHECK_WARN || one.fix[0] != '\0' || std::string(one.code) == "not_openable"), one.message);
    failed = failed || one.status == DEPZ_CHECK_FAIL;
  }
  depz_check_item_t past{};
  past.struct_size = sizeof past;
  CHECK(depz_check_report_at(r, n, &past) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(j.at("ok") == !failed);
  CHECK(j.at("schema") == "depz.check/1");
  depz_check_report_release(r);
  return j;
}

const json *line(const json &report, const std::string &id) {
  for (const json &c : report.at("checks"))
    if (c.at("id") == id) return &c;
  return nullptr;
}

std::set<std::string> everything_in(const fs::path &dir) {
  std::set<std::string> out;
  std::error_code ec;
  for (const auto &e : fs::recursive_directory_iterator(dir, ec)) out.insert(e.path().string());
  return out;
}

}  // namespace

// First: a pack that a later case installs stays known to the process.
TEST_CASE("check: a computer without an engine: what is missing and the one command; nothing is written") {
  Context ctx;
  const auto before = everything_in(g_home);
  const json r = check(ctx.c);
  CHECK(everything_in(g_home) == before);
  const json *e = line(r, "engines");
  REQUIRE(e != nullptr);
#if defined(__aarch64__) && defined(__linux__)
  // The SDK brings MNN there. A build without its file is a damaged package: `prepare` could not repair it.
  if (e->at("status") == "fail") {
    CHECK(e->at("code") == "package_damaged");
    CHECK(e->at("fix").get<std::string>().find("remove the DEPZ camera SDK, then install it again") == 0);
  }
#else
  CHECK(e->at("status") == "fail");
  CHECK(e->at("fix") == "depz-camera prepare");
#endif
  REQUIRE(line(r, "model_cache") != nullptr);
  CHECK(r.at("model_cache").at("exists") == false);
  CHECK(r.at("model_cache").at("path") == "~/cache");  // the report is sent to others: no user's name in it
  CHECK(r.dump().find(g_home.string()) == std::string::npos);
  CHECK(r.at("versions").at("depz-camera-sdk").get<std::string>() == depz_version());
  depz_check_options_t o;
  depz_check_options_init(&o);
  o.expect_engine = "abacus";
  depz_check_report *none = nullptr;
  CHECK(depz_check(ctx.c, &o, &none) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(none == nullptr);
  CHECK(depz_check(nullptr, nullptr, &none) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_check(ctx.c, nullptr, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  depz_check_report_release(nullptr);
}

TEST_CASE("the C++ forms: the report and the refusal") {
  const std::string cache = (g_home / "cache").string();
  depz::Settings settings = depz::settings();
  settings.cache_dir = cache.c_str();
  const depz::Context ctx = depz::Context::create(&settings);
  const depz::CheckReport r = depz::check_computer(ctx, "", false);
  CHECK(r.ok() == json::parse(r.json()).at("ok").get<bool>());
  CHECK(r.items().at(0).id == "host");
  depz::PrepareOptions o = depz::prepare_options();
  o.model = "no-such-model";
  try {
    (void)depz::prepare_model(ctx, &o);
    FAIL("an unknown model was prepared");
  } catch (const depz::DepzError &e) {
    CHECK(e.code() == depz::ErrorCode::NOT_FOUND);
  }
}

TEST_CASE("prepare: what is wrong with the request is said before anything is fetched") {
  Context ctx;
  Heard heard;
  depz_prepare_options_t o = options();
  depz_prepared_t p = prepared();
  CHECK(depz_prepare_model(nullptr, &o, nullptr, nullptr, &p) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_prepare_model(ctx.c, &o, nullptr, nullptr, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  o.model = "no-such-model";
  CHECK(depz_prepare_model(ctx.c, &o, Heard::fn, &heard, &p) == DEPZ_E_NOT_FOUND);
  CHECK(message().find("lite-any-stereo") != std::string::npos);  // it names those there are
  o.model = nullptr;
  o.variant = "v2-s-640x384";
  CHECK(depz_prepare_model(ctx.c, &o, Heard::fn, &heard, &p) == DEPZ_E_INVALID_ARGUMENT);
  o.model = "sgbm";
  o.variant = nullptr;  // several, none recommended
  CHECK(depz_prepare_model(ctx.c, &o, Heard::fn, &heard, &p) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(message().find("360x640") != std::string::npos);
  CHECK(heard.calls == 0);
}

#if DEPZ_TEST_WITH_PRIVATE
TEST_CASE("prepare: a classical matcher needs no engine and no file") {
  Context ctx;
  Heard heard;
  depz_prepare_options_t o = options();
  o.model = "sgbm";
  o.variant = "360x640";
  depz_prepared_t p = prepared();
  REQUIRE_MESSAGE(depz_prepare_model(ctx.c, &o, Heard::fn, &heard, &p) == DEPZ_OK, message());
  CHECK(std::string(p.model) == "sgbm");
  CHECK(std::string(p.variant) == "360x640");
  CHECK(std::string(p.engine).empty());
  CHECK(std::string(p.installed_pack).empty());
  CHECK(std::string(p.licence) == "Apache-2.0");
  CHECK(std::string(p.licence_url).rfind("https://", 0) == 0);
  CHECK(heard.calls == 0);
}

#if defined(__linux__) && defined(__x86_64__)
TEST_CASE("prepare: a pack whose licence nobody accepted is refused with the licence, nothing fetched") {
  Context ctx;
  Heard heard;
  depz_prepare_options_t o = options();
  o.engine = "onnx-cuda";
  depz_prepared_t p = prepared();
  if (check(ctx.c).at("engines").at("unavailable").at("onnx-cuda").get<std::string>().find("no NVIDIA driver") !=
      std::string::npos) {
    CHECK(depz_prepare_model(ctx.c, &o, Heard::fn, &heard, &p) == DEPZ_E_UNAVAILABLE);  // no pack helps there
    CHECK(heard.calls == 0);
  }
  // an NVIDIA driver's library, as far as a look at files goes
  const fs::path driver = g_home / "driver";
  fs::create_directories(driver);
  std::ofstream(driver / "libcuda.so.1") << "a test's";
  setenv("LD_LIBRARY_PATH", driver.c_str(), 1);
  REQUIRE(depz_prepare_model(ctx.c, &o, Heard::fn, &heard, &p) == DEPZ_E_INVALID_ARGUMENT);
  const json d = details();
  CHECK(d.at("licence") == "nvidia");
  CHECK(d.at("url").get<std::string>().rfind("https://", 0) == 0);
  CHECK(heard.calls == 0);
  CHECK(!fs::exists(g_home / ".local"));
  unsetenv("LD_LIBRARY_PATH");
}
#endif

// An onnxruntime wheel is in DEPZ_WHEEL_DIR. (On ARM Linux the SDK brings MNN: no pack is missing.)
static bool pack_to_install() {
#if defined(__aarch64__) && defined(__linux__)
  return false;
#else
  std::error_code ec;
  for (const auto &e : fs::directory_iterator(DEPZ_WHEEL_DIR, ec))
    if (e.path().filename().string().rfind("onnxruntime-1.", 0) == 0) return true;
  return false;
#endif
}

TEST_CASE("prepare: nothing named and no engine here: the pack comes first, then the model; a cancel ends it" *
          doctest::skip(!pack_to_install())) {
  Context ctx;
  const std::string engines = (g_home / "engines").string();
  depz_prepare_options_t o = options();
  o.engines_dir = engines.c_str();
  o.index_mirror = DEPZ_WHEEL_DIR;
  depz_prepared_t p = prepared();
  SUBCASE("cancelled while the pack comes") {
    const std::string other = (g_home / "engines-cancelled").string();
    o.engines_dir = other.c_str();
    Heard heard;
    heard.cancel = [](const depz_progress_event_t &) { return true; };
    CHECK(depz_prepare_model(ctx.c, &o, Heard::fn, &heard, &p) == DEPZ_E_ABORTED);
    CHECK(heard.calls == 1);
    CHECK(!fs::exists(fs::path(other) / "_runtimes"));
  }
  SUBCASE("the context's function hears both steps") {
    Heard heard;
    REQUIRE(depz_context_set_progress(ctx.c, Heard::fn, &heard) == DEPZ_OK);
    // no model index: the download is where it ends here
    CHECK_MESSAGE(depz_prepare_model(ctx.c, &o, nullptr, nullptr, &p) == DEPZ_E_DOWNLOAD_FAILED, message());
    CHECK(heard.steps.front() == "engines begin");
    CHECK(heard.has("engines end"));
    CHECK(heard.has("download begin"));
    CHECK(heard.steps.back() == "download stopped");
    CHECK(heard.one_thread);
    CHECK(fs::exists(fs::path(engines) / "_runtimes"));
#if defined(__linux__)
    // ONNX Runtime is here now: an engine whose hardware is not is still refused for that, no licence asked
    if (fs::exists("/proc/driver/nvidia/version") || fs::exists("/dev/dxg")) return;
    o.engine = "onnx-cuda";
    CHECK(depz_prepare_model(ctx.c, &o, nullptr, nullptr, &p) == DEPZ_E_UNAVAILABLE);
    CHECK(details().value("device_missing", false));
    const json r = check(ctx.c, "cuda");
    CHECK(line(r, "engine_expected")->at("message").get<std::string>().find("NVIDIA") != std::string::npos);
    CHECK(line(r, "engine_expected")->at("fix").get<std::string>().find("prepare") == std::string::npos);
    CHECK(line(r, "gpu_engine") == nullptr);
#endif
  }
}
#endif

#ifdef __linux__
TEST_CASE("check: a board asks for its own engine, the Rockchip one for its NPU too") {
  Context ctx;
  Machine m("rock");
  // this computer may be such a board, with its runtime in /usr/lib: none for this case
  setenv("DEPZ_RKNN_RUNTIME", (m.root / "no-runtime.so").c_str(), 1);
  m.file("proc/device-tree/model", std::string("Radxa ROCK 5C\0", 14));
  m.file("proc/device-tree/compatible", std::string("radxa,rock-5c\0rockchip,rk3588s\0", 32));
  json r = check(ctx.c);
  CHECK(r.at("device").at("id") == "rk3588");
  CHECK(line(r, "host")->at("message").get<std::string>().find("board rk3588") != std::string::npos);
  REQUIRE(line(r, "engine_expected") != nullptr);
  CHECK(line(r, "engine_expected")->at("code") == "rknn");
  REQUIRE(line(r, "npu_driver") != nullptr);
  CHECK(line(r, "npu_driver")->at("code") == "missing");
  m.file("sys/module/rknpu/version", "0.9.8\n");
  CHECK(line(check(ctx.c), "npu_driver")->at("code") == "no_device");
  m.file("dev/rknpu", "");
  r = check(ctx.c);
  CHECK(line(r, "npu_driver")->at("status") == "ok");
  CHECK(line(r, "npu_driver")->at("message") == "kernel driver rknpu 0.9.8, NPU device /dev/rknpu");
  unsetenv("DEPZ_RKNN_RUNTIME");
}

TEST_CASE("check: a DEPZ USB device the list does not have: the reason and what to do") {
  Context ctx;
  Machine m("usb");
  const std::string dev = "sys/bus/usb/devices/1-2/";
  m.file(dev + "idVendor", "1bcf\n");
  m.file(dev + "idProduct", "ffff\n");
  m.file(dev + "product", "USB 2.0 Camera\n");
  json r = check(ctx.c);
  REQUIRE(line(r, "camera_identity") != nullptr);
  CHECK(line(r, "camera_identity")->at("status") == "warn");
  CHECK(r.at("cameras").at("unrecognised_usb").size() == 1);
  CHECK(r.at("cameras").at("unrecognised_usb")[0].at("port") == "1-2");
  CHECK(line(r, "cameras")->at("message") == "no DEPZ camera attached");
}

TEST_CASE("check: a listed camera whose video device is not here is no permission problem, and not called usable") {
  Context ctx;
  Machine m("container");
  const std::string serial = "AN8OTLFRM4", label = "DEPZ Minima " + serial + "-1-2-81-fef2";
  const std::string usb = "sys/devices/usb1/1-3/", node = "sys/class/video4linux/video96/";
  m.file(usb + "idVendor", "1bcf\n");
  m.file(usb + "idProduct", "e00b\n");
  m.file(usb + "product", label + "\n");
  m.file(usb + "serial", serial + "-1-2-81-fef2\n");
  fs::create_directories(m.root / (usb + "1-3:1.0"));
  m.file(node + "index", "0\n");
  m.file(node + "name", label + "\n");
  fs::create_directory_symlink(m.root / (usb + "1-3:1.0"), m.root / (node + "device"));
  setenv("DEPZ_TEST_SYSFS_ROOT", (m.root / "sys").c_str(), 1);
  const json r = check(ctx.c);
  unsetenv("DEPZ_TEST_SYSFS_ROOT");
  REQUIRE(line(r, "camera_access") != nullptr);
  CHECK(line(r, "camera_access")->at("code") == "not_visible_here");
  CHECK(line(r, "camera_access")->at("status") == "fail");
  CHECK(r.at("cameras").at("attached")[0].at("accessible") == false);
  REQUIRE(line(r, "camera_scan") != nullptr);
  CHECK(line(r, "camera_scan")->at("status") == "warn");
  CHECK(line(r, "cameras") == nullptr);
}

TEST_CASE("check: two stereo cameras on one USB bus, and what helps on this board") {
  Context ctx;
  static int nth = 0;  // (a tree of its own for each case below)
  Machine m(("bus" + std::to_string(nth++)).c_str());
  m.file("proc/device-tree/model", std::string("Raspberry Pi 4 Model B Rev 1.4\0", 31));
  const auto camera = [&](const std::string &port, const std::string &serial, const std::string &pid, int video) {
    const std::string usb = "sys/devices/usb1/" + port + "/", node = "sys/class/video4linux/video" + std::to_string(video) + "/";
    const std::string label = (serial[0] == 'Q' ? "DEPZ Odin " : "DEPZ Varius ") + serial + "-1-2-81-fef2";
    m.file(usb + "idVendor", "1bcf\n");
    m.file(usb + "idProduct", pid + "\n");
    m.file(usb + "product", label + "\n");
    m.file(usb + "serial", serial + "-1-2-81-fef2\n");
    fs::create_directories(m.root / (usb + port + ":1.0"));
    m.file(node + "index", "0\n");
    m.file(node + "name", label + "\n");
    fs::create_directory_symlink(m.root / (usb + port + ":1.0"), m.root / (node + "device"));
  };
  camera("1-1.1", "RNIVBOJTEV", "e026", 90);
  bool shared = false;
  SUBCASE("behind one port of the computer") {
    camera("1-1.2", "RNAB12CD34", "e026", 92);
    shared = true;
  }
  SUBCASE("at another one") { camera("1-2", "RNAB12CD34", "e026", 92); }
  SUBCASE("a mono camera beside it") { camera("1-1.2", "QRAB12CD34", "e05e", 92); }
  setenv("DEPZ_TEST_SYSFS_ROOT", (m.root / "sys").c_str(), 1);
  const json r = check(ctx.c);
  unsetenv("DEPZ_TEST_SYSFS_ROOT");
  REQUIRE(r.at("cameras").at("attached").size() == 2);
  const auto *bus = line(r, "camera_bus");
  REQUIRE((bus != nullptr) == shared);
  if (!shared) return;
  CHECK(bus->at("message").get<std::string>().find("RNIVBOJTEV, RNAB12CD34 share one USB bus") == 0);
  CHECK(bus->at("fix").get<std::string>().find("Raspberry Pi 4") != std::string::npos);
}
#endif

int main(int argc, char **argv) {
  std::string tmpl = (fs::temp_directory_path() / "depz-setup-api-XXXXXX").string();
  if (mkdtemp(tmpl.data()) == nullptr) return 2;
  g_home = tmpl;
  setenv("HOME", tmpl.c_str(), 1);
  unsetenv("XDG_DATA_HOME");
  unsetenv("DEPZ_ENGINE_PATH");
  unsetenv("DEPZ_ENGINE_INDEX");
  setenv("DEPZ_TEST_NO_DEVICES", "1", 0);
  doctest::Context ctx(argc, argv);
  const int rc = ctx.run();
  std::error_code ec;
  fs::remove_all(g_home, ec);
  return rc;
}
