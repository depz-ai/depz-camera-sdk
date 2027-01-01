// SPDX-License-Identifier: Apache-2.0
//
// depz_check: what is installed for the SDK on this computer, what is missing and what repairs it. The
// engines and the model cache are here, the cameras in check_cameras.cpp. The viewer's doctor gives the same
// lines under its own schema (depz.doctor/1).
#include "setup/check.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#if !defined(_WIN32)
#include <unistd.h>
#endif

#include "cameras/test_machine.hpp"
#include "common/abi.hpp"
#include "common/cache_root.hpp"
#include "common/context.hpp"
#include "common/u8path.hpp"
#include "engines/errors.hpp"
#include "engines/fetcher.hpp"
#include "engines/loader.hpp"

struct depz_check_report {
  depz::setup::Report report;
  std::string json;
};

namespace depz::setup {

namespace fs = std::filesystem;
using engines::Loader;
using nlohmann::json;

namespace {

constexpr double kMinFreeGb = 2.0;  // a model is 50 to 500 MB

const char *status_word(depz_check_status s) {
  switch (s) {
    case DEPZ_CHECK_OK: return "ok";
    case DEPZ_CHECK_INFO: return "info";
    case DEPZ_CHECK_WARN: return "warn";
    default: return "fail";
  }
}

struct EngineWord {
  const char *word, *slug;  // slug ending in '-': every engine that begins with it
};
constexpr EngineWord kWords[] = {
    {"cpu", "onnx-cpu"},     {"cpu", "openvino-CPU"}, {"openvino", "openvino-"}, {"rknn", "rknn-"},
    {"mnn", "mnn"},          {"tensorrt", "tensorrt-"}, {"cuda", "onnx-cuda"},   {"dml", "onnx-dml"},
    {"coreml", "onnx-coreml"}, {"migraphx", "onnx-migraphx"},
};

struct NpuRuntime {
  const char *file, *min_version;
};
#include "setup/npu_runtime.inc"

#if defined(__linux__)
std::string trimmed(std::string s) {
  const auto space = [](char c) { return c == ' ' || (c >= '\t' && c <= '\r') || c == '\0'; };
  while (!s.empty() && space(s.back())) s.pop_back();
  size_t i = 0;
  while (i < s.size() && space(s[i])) i++;
  return s.substr(i);
}

std::string read_text(const std::string &path) {
  std::ifstream in(u8::path(cameras::machine_path(path)), std::ios::binary);
  std::ostringstream text;
  if (in) text << in.rdbuf();
  return trimmed(text.str());
}

bool exists(const std::string &path) {
  std::error_code ec;
  return fs::exists(u8::path(cameras::machine_path(path)), ec);
}
#endif

std::string joined(const std::vector<std::string> &parts) {
  std::string out;
  for (const std::string &p : parts) out += (out.empty() ? "" : ", ") + p;
  return out;
}

struct Engine {
  std::string slug, reason;
  bool available = false, explicit_only = false, hidden = false;
  json details;  // of the SDK's own: "install", "device_missing"

  bool offered() const { return available && !explicit_only; }
  bool installable() const { return !available && details.is_object() && details.contains("install"); }
};

std::vector<Engine> engines_here(depz_context *ctx) {
  depz_engine_list *list = nullptr;
  if (const depz_status s = depz_describe_engines(ctx, &list); s != DEPZ_OK) {
    depz_error_t e{};
    e.struct_size = sizeof e;
    depz_last_error(&e);
    throw detail::DepzError(s, e.message);
  }
  std::vector<Engine> out;
  size_t n = 0;
  depz_engine_list_count(list, &n);
  for (size_t i = 0; i < n; i++) {
    depz_engine_info_t e{};
    e.struct_size = sizeof e;
    if (depz_engine_list_at(list, i, &e) != DEPZ_OK) continue;
    Engine one{e.slug, e.unavailable_reason, e.available != 0, e.explicit_only != 0, e.hidden != 0, json::object()};
    if (!one.available && Loader::process().is_sdk_engine(one.slug)) {
      const engines::EngineState s = Loader::process().describe(one.slug);
      one.details = s.details;
      if (const std::string device = Loader::process().missing_device(one.slug); !device.empty()) {
        one.reason = device;  // also where another engine's runtime is installed
        one.details = {{"device_missing", true}};
        out.push_back(std::move(one));
        continue;
      }
      if (!s.reason.empty()) one.reason = s.reason;  // whole: the C struct cuts it
    }
    out.push_back(std::move(one));
  }
  depz_engine_list_release(list);
  return out;
}

// The Rockchip NPU: its runtime library and the kernel's driver.
void check_npu(const Loader &loader, Report &report) {
  const char *const kPrepare = "depz-camera prepare --engine rknn-npu";
  const engines::Component *c = loader.manifest().component("rknnrt");
  const engines::ComponentLocation at = c != nullptr ? loader.find_component(*c) : engines::ComponentLocation{};
  const std::string need = kNpuRuntime.min_version;
  if (at.dir.empty() && !at.refused_version.empty())
    report.add(DEPZ_CHECK_FAIL, "npu_runtime", "too_old",
               at.refused_library + " is version " + at.refused_version + "; " + need + "+ is needed", kPrepare);
  else if (at.dir.empty())
    report.add(DEPZ_CHECK_FAIL, "npu_runtime", "missing", std::string(kNpuRuntime.file) + " not found", kPrepare);
  else
    report.add(DEPZ_CHECK_OK, "npu_runtime", "",
               "librknnrt " + engines::runtime_version_form(at.version) + " (" + at.library + ")");
#if defined(__linux__)
  if (!exists("/sys/module/rknpu")) {
    report.add(DEPZ_CHECK_FAIL, "npu_driver", "missing", "the kernel has no rknpu driver",
               "use the board vendor's (BSP) kernel image, which has it");
    return;
  }
  const std::string version = read_text("/sys/module/rknpu/version");
  std::string node;  // a DRM node whose device's driver is RKNPU, or /dev/rknpu
  std::vector<std::string> names;
  std::error_code ec;
  for (fs::directory_iterator d(u8::path(cameras::machine_path("/sys/class/drm")), ec), end; !ec && d != end; d.increment(ec))
    names.push_back(u8::str(d->path().filename()));
  std::sort(names.begin(), names.end());
  for (const std::string &n : names) {
    std::error_code link;
    std::string driver =
        u8::str(fs::read_symlink(u8::path(cameras::machine_path("/sys/class/drm/" + n + "/device/driver")), link).filename());
    for (char &ch : driver)
      if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    if (!link && driver == "rknpu") {
      node = "/dev/dri/" + n;
      break;
    }
  }
  if (node.empty() && exists("/dev/rknpu")) node = "/dev/rknpu";
  const std::string driver = trimmed("kernel driver rknpu " + version);
#if !defined(__ANDROID__)
  if (node.empty()) {
    report.add(DEPZ_CHECK_FAIL, "npu_driver", "no_device",
               driver + " is loaded but has no NPU device: its start failed (dmesg | grep -i rknpu) - the board's boot "
                        "firmware or device tree does not start the NPU",
               "use the board vendor's OS image (its boot firmware starts the NPU: Radxa OS on Radxa boards, Orange "
               "Pi's images on Orange Pi boards) or a build whose U-Boot carries Rockchip's own BL31; depth runs on "
               "the CPU meanwhile");
    return;
  }
#endif
  report.add(DEPZ_CHECK_OK, "npu_driver", "", driver + (node.empty() ? "" : ", NPU device " + node));
#endif
}

std::string home_folder() {
  std::string home = cache::detail::home(cache::inputs_now()).value_or("");
  while (home.size() > 1 && (home.back() == '/' || home.back() == '\\')) home.pop_back();
  return home;
}

// What brings the engine a word names: the command that installs it, else what its reason asks for.
std::string engine_fix(const std::string &word, const std::vector<Engine> &engines) {
  for (const Engine &e : engines)
    if (serves(word, e.slug) && e.installable()) return "depz-camera prepare --engine " + e.slug;
#if defined(__linux__) && defined(__aarch64__)
  if (word == "tensorrt") return "sudo apt install python3-libnvinfer";
#endif
  if (word == "cuda" || word == "tensorrt") return "update the NVIDIA driver (580 or newer)";
  return "depz-camera prepare  (takes an engine this computer has)";
}

// An NVIDIA GPU whose driver is here while no engine uses it: depth runs, on the processor.
void check_gpu(const std::vector<Engine> &engines, Report &report) {
  const Engine *best = nullptr;
  for (const Engine &e : engines) {
    if (!serves("cuda", e.slug) && !serves("tensorrt", e.slug)) continue;
    if (e.available) return;
    if (best == nullptr && !e.hidden && e.installable()) best = &e;
  }
  if (best == nullptr) return;
#if defined(__linux__) && !defined(__aarch64__)
  if (!exists("/proc/driver/nvidia/version") && !exists("/dev/dxg")) return;  // the library alone is no GPU
#endif
  report.add(DEPZ_CHECK_WARN, "gpu_engine", "",
             "this computer has an NVIDIA GPU, but nothing that lets the SDK use it: depth is much slower without",
             "depz-camera prepare --engine " + best->slug);
}

}  // namespace

std::string home_as_tilde(std::string text, const std::string &home) {
  if (home.size() < 2) return text;  // none, or "/"
  const auto of_a_name = [](char c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == '-' || c == '.' ||
           static_cast<unsigned char>(c) >= 0x80;
  };
  for (size_t at = 0; (at = text.find(home, at)) != std::string::npos;) {
    const size_t end = at + home.size();
    if ((at > 0 && (of_a_name(text[at - 1]) || text[at - 1] == '/')) || (end < text.size() && of_a_name(text[end]))) {
      at = end;  // a part of another path
      continue;
    }
    text.replace(at, home.size(), "~");
    at++;
  }
  return text;
}

std::string shell_word(const std::string &path) {
  const bool home = path == "~" || path.rfind("~/", 0) == 0;
  const std::string rest = home ? path.substr(std::min<size_t>(2, path.size())) : path;
  const bool simple = std::all_of(rest.begin(), rest.end(), [](char c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || std::string("/._-+,:@%=").find(c) != std::string::npos;
  });
  const std::string front = home ? path.substr(0, 2) : "";
  if (simple && !path.empty()) return front + rest;
  std::string quoted = "'";
  for (const char c : rest) quoted += c == '\'' ? "'\\''" : std::string(1, c);
  return front + quoted + "'";
}

void Report::hide_home() {
  const std::string home = home_folder();
  for (Item &i : items) {
    i.message = home_as_tilde(std::move(i.message), home);
    i.fix = home_as_tilde(std::move(i.fix), home);
  }
  const auto walk = [&home](const auto &self, nlohmann::json &j) -> void {
    if (j.is_string()) j = home_as_tilde(j.get<std::string>(), home);
    else if (j.is_structured())
      for (auto &one : j) self(self, one);
  };
  walk(walk, facts);
}

bool Report::ok() const {
  return std::none_of(items.begin(), items.end(), [](const Item &i) { return i.status == DEPZ_CHECK_FAIL; });
}

json Report::json() const {
  nlohmann::json out = facts;
  out["schema"] = "depz.check/1";
  out["ok"] = ok();
  out["checks"] = nlohmann::json::array();
  for (const Item &i : items) {
    nlohmann::json one = {{"id", i.id}, {"status", status_word(i.status)}, {"message", i.message}};
    if (!i.fix.empty()) one["fix"] = i.fix;
    if (!i.code.empty()) one["code"] = i.code;
    out["checks"].push_back(std::move(one));
  }
  return out;
}

const std::vector<BoardCheck> &board_checks() {
  static const std::vector<BoardCheck> all = {
#include "setup/board_checks.inc"
  };
  return all;
}

bool is_engine_word(const std::string &word) {
  return std::any_of(std::begin(kWords), std::end(kWords), [&](const EngineWord &w) { return word == w.word; });
}

bool serves(const std::string &word, const std::string &slug) {
  if (word == slug) return true;
  for (const EngineWord &w : kWords) {
    if (word != w.word) continue;
    const std::string s = w.slug;
    if (s.back() == '-' || s == "openvino-CPU" ? slug.rfind(s, 0) == 0 : slug == s) return true;
  }
  return false;
}

void check_engines(depz_context *ctx, const std::string &expect, const BoardCheck *board, Report &report) {
  const std::vector<Engine> engines = engines_here(ctx);
  std::vector<std::string> available, named_only;
  json unavailable = json::object();
  for (const Engine &e : engines) {
    if (e.available) (e.explicit_only ? named_only : available).push_back(e.slug);
    else unavailable[e.slug] = e.reason.empty() ? json(nullptr) : json(e.reason);
  }
  report.facts["engines"] = {{"available", available}, {"explicit_only", named_only}, {"unavailable", unavailable}};
  // An engine the package brings (MNN on ARM Linux) that is not whole: no download repairs that.
  const auto broken = std::find_if(engines.begin(), engines.end(), [](const Engine &e) {
    return !e.available && Loader::process().brought_by_package(e.slug);
  });
  if (available.empty() && broken != engines.end())
    report.add(DEPZ_CHECK_FAIL, "engines", "package_damaged", broken->reason,
               "remove the DEPZ camera SDK, then install it again the same way (installed over the old one, nothing may change)");
  else if (available.empty())
    report.add(DEPZ_CHECK_FAIL, "engines", "none", "no inference engine can run here", "depz-camera prepare");
  else
    report.add(DEPZ_CHECK_OK, "engines", "",
               joined(available) + (named_only.empty() ? "" : " (only when named: " + joined(named_only) + ")"));
  std::vector<std::string> wanted;
  if (!expect.empty()) wanted.push_back(expect);
  if (board != nullptr && !board->check.empty() && board->check != expect) wanted.push_back(board->check);
  bool gpu_told = false;
  for (const std::string &w : wanted) {
    if (std::any_of(engines.begin(), engines.end(), [&](const Engine &e) { return e.offered() && serves(w, e.slug); })) continue;
    std::string why;
    for (const Engine &e : engines)
      if (!e.available && serves(w, e.slug) && !e.reason.empty()) {
        why = " (" + e.reason + ")";
        break;
      }
    report.add(DEPZ_CHECK_FAIL, "engine_expected", w, "the " + w + " engine this install is for is not available" + why,
               engine_fix(w, engines));
    gpu_told = gpu_told || w == "cuda" || w == "tensorrt";
  }
  if (!gpu_told) check_gpu(engines, report);
  if ((board != nullptr && board->check == "rknn") || expect == "rknn") check_npu(Loader::process(), report);
}

void check_cache(depz_context *ctx, Report &report) {
  size_t needed = 0;
  depz_context_cache_dir(ctx, nullptr, 0, &needed);
  std::string root(needed, '\0');
  if (needed == 0 || depz_context_cache_dir(ctx, root.data(), root.size(), &needed) != DEPZ_OK) return;
  root.resize(needed - 1);
  const fs::path dir = u8::path(root);
  std::error_code ec;
  const bool there = fs::exists(dir, ec);
  fs::path probe = dir;  // the nearest folder that is there
  while (!fs::exists(probe, ec) && probe.has_parent_path() && probe.parent_path() != probe) probe = probe.parent_path();
  uint64_t bytes = 0;
  int64_t files = 0;
  if (there) {
    static const char *const kModel[] = {".onnx", ".mnn", ".rknn", ".xml", ".engine", ".plan", ".bin"};
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
      std::error_code one;
      if (!it->is_regular_file(one)) continue;
      const uint64_t size = it->file_size(one);
      if (!one) bytes += size;
      const std::string ext = u8::str(it->path().extension());
      if (std::any_of(std::begin(kModel), std::end(kModel), [&](const char *e) { return ext == e; })) files++;
    }
  }
  std::error_code no_space;
  const fs::space_info space = fs::space(probe, no_space);
  const double free_gb = static_cast<double>(space.available) / 1e9;
  const auto mb = static_cast<int64_t>(std::llround(static_cast<double>(bytes) / 1e6));
  report.facts["model_cache"] = {{"path", root}, {"exists", there}, {"size_mb", mb}, {"model_files", files},
                                 {"free_gb", no_space ? json(nullptr) : json(std::round(free_gb * 10) / 10)}};
#if defined(_WIN32)
  const bool writable = true;  // an access list, not a mode: known when a file is made
#else
  const bool writable = access(probe.c_str(), W_OK) == 0;
#endif
  if (!writable) {
    // the folder is there and another user's, or the one it is made in is: that one is not this user's to take
    const std::string word = shell_word(home_as_tilde(root, home_folder()));
    report.add(DEPZ_CHECK_FAIL, "model_cache", "not_writable", root + " is not writable for this user",
               there ? "sudo chown -R \"$USER\" " + word : "sudo install -d -o \"$USER\" " + word);
  } else if (there)
    report.add(DEPZ_CHECK_OK, "model_cache", "",
               root + ": " + std::to_string(files) + " model file(s), " + std::to_string(mb) + " MB");
  else
    report.add(DEPZ_CHECK_OK, "model_cache", "empty", root + " (empty; models download on first use)");
  if (!no_space && free_gb < kMinFreeGb) {
    char text[64];
    std::snprintf(text, sizeof text, "only %.1f GB free for models", free_gb);
    report.add(DEPZ_CHECK_WARN, "disk", "", text, "free some disk space (a model is 50-500 MB)");
  }
}

}  // namespace depz::setup

namespace {

using depz::setup::BoardCheck;
using depz::setup::Report;

const BoardCheck *this_board(std::string &id) {
  depz_board_info_t b{};
  b.struct_size = sizeof b;
  if (depz_board_info(&b) != DEPZ_OK) return nullptr;
  id = b.board;
  for (const BoardCheck &c : depz::setup::board_checks())
    if (c.id == id) return &c;
  return nullptr;
}

depz_status look(depz_context *ctx, const depz_check_options_t &o, Report &report) {
  const std::string expect = o.expect_engine != nullptr ? o.expect_engine : "";
  if (!expect.empty() && !depz::setup::is_engine_word(expect) &&
      !depz::engines::Loader::process().is_sdk_engine(expect))
    return depz::detail::fail(DEPZ_E_INVALID_ARGUMENT, ("unknown engine '" + expect + "'").c_str(),
                              nlohmann::json{{"argument", "expect_engine"}, {"value", expect}}.dump());
  std::string board_id;
  const BoardCheck *board = this_board(board_id);
  const std::string platform = depz::engines::host_platform();
  const size_t dash = platform.find('-');
  report.facts["versions"] = {{"depz-camera-sdk", DEPZ_VERSION_STRING}};
  report.facts["host"] = {{"os", platform.substr(0, dash)},
                          {"arch", dash == std::string::npos ? "" : platform.substr(dash + 1)}};
  report.facts["device"] = {{"id", board_id.empty() ? "generic" : board_id}, {"name", board ? board->name : ""},
                            {"status", board ? board->status : ""}, {"engine", board ? board->engine : ""}};
  report.add(DEPZ_CHECK_INFO, "host", "",
             platform + (board ? ", board " + board->id + " (" + board->name + ")" : ""));
  depz::setup::check_engines(ctx, expect, board, report);
  depz::setup::check_cameras(ctx, o.camera_scan != DEPZ_SWITCH_OFF, report);
  depz::setup::check_cache(ctx, report);
  return DEPZ_OK;
}

}  // namespace

extern "C" {

DEPZ_INFERENCE_API depz_status depz_check(depz_context *ctx, const depz_check_options_t *options,
                                          depz_check_report **out) {
  return depz::engines::engines_guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    const depz_check_options_t o = depz::detail::read_in(options, depz_check_options_init);
    const depz::engines::KeepsNoRecord writes_nothing;
    auto r = std::make_unique<depz_check_report>();
    if (depz_status bad = look(ctx, o, r->report)) return bad;
    r->report.hide_home();
    r->json = r->report.json().dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    *out = r.release();
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_check_report_count(const depz_check_report *r, size_t *n) {
  return depz::engines::engines_guarded([&]() -> depz_status {
    if (r == nullptr) return depz::detail::null_argument("r");
    if (n == nullptr) return depz::detail::null_argument("n");
    *n = r->report.items.size();
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_check_report_at(const depz_check_report *r, size_t i, depz_check_item_t *out) {
  return depz::engines::engines_guarded([&]() -> depz_status {
    if (r == nullptr) return depz::detail::null_argument("r");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    if (i >= r->report.items.size())
      return depz::detail::fail(DEPZ_E_INVALID_ARGUMENT, "the report has no such item",
                                nlohmann::json{{"i", i}, {"count", r->report.items.size()}}.dump());
    const depz::setup::Item &item = r->report.items[i];
    const depz_check_item_t one{sizeof(depz_check_item_t), item.status,          item.id.c_str(),
                                item.code.c_str(),         item.message.c_str(), item.fix.c_str()};
    depz::detail::write_out(out, one);
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_check_report_json(const depz_check_report *r, char *buf, size_t cap,
                                                      size_t *needed) {
  return depz::engines::engines_guarded([&]() -> depz_status {
    if (r == nullptr) return depz::detail::null_argument("r");
    return depz::detail::write_text(r->json, buf, cap, needed);
  });
}

DEPZ_INFERENCE_API void depz_check_report_release(depz_check_report *r) {
  depz::detail::guarded_void([&] { delete r; });
}

}  // extern "C"
