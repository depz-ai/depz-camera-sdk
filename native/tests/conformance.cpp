// SPDX-License-Identifier: Apache-2.0
//
// The conformance suite (contracts/sdk/conformance/, its README.md) run through the C ABI: the
// consumers "c" (this file as it is: every call a depz_* function) and "cpp" (built with
// DEPZ_CONFORMANCE_CPP=1: the calls through depz.hpp's C++ wrappers - RAII handles, DepzError
// assembled from the thread's last error, the text buffers grown - for every call). The suite files, one test case each: calibration.json, errors.json, golden.json,
// model_support.json, pipeline_config.json, recording.json (MANIFEST.json "files").
//
// Every scenario whose `needs` this host meets runs; the IDs whose every step passed are
// appended to the file named by $DEPZ_VECTOR_SEEN (tools/conformance/check_coverage.py). A
// failing scenario fails its suite's test case, after the others ran, unless
// COVERAGE_EXCEPTIONS.json lists it for this consumer (a known native gap: reported as such;
// the coverage gate fails once it passes). DEPZ_CONTRACTS_DIR: the
// repository's contracts/ (ctest sets it).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <depz/depth.h>
#include <depz/depz.h>
#include <depz/inference.h>
#if DEPZ_CONFORMANCE_CPP
#include <depz/depz.hpp>
#endif
#include <miniz.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#ifdef __APPLE__
#include <TargetConditionals.h>
#endif
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

#ifndef DEPZ_TEST_WITH_PRIVATE
#define DEPZ_TEST_WITH_PRIVATE 0
#endif
#ifndef DEPZ_CONFORMANCE_CPP
#define DEPZ_CONFORMANCE_CPP 0
#endif

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {

#if DEPZ_CONFORMANCE_CPP
constexpr const char *kConsumer = "cpp";
#else
constexpr const char *kConsumer = "c";
#endif

// ---- outcomes ------------------------------------------------------------------------------

// A call that failed with a DepzError (C: a status other than DEPZ_OK).
struct Refusal {
  std::string code, message;
  json details;
};

// A step this runner cannot take here (a need, an input the C ABI cannot give): not seen.
struct Unmet {
  std::string why;
};

// A step whose outcome is not the expected one.
struct Mismatch {
  std::string what;
};

[[noreturn]] void refuse(depz_status s) {
  depz_error_t e{};
  e.struct_size = sizeof e;
  std::string message, details = "{}";
  if (depz_last_error(&e) == DEPZ_OK && e.code == s) {
    message = e.message;
    size_t needed = 0;
    if (depz_last_error_details(nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT && needed > 0) {
      std::string buf(needed, '\0');
      if (depz_last_error_details(&buf[0], buf.size(), &needed) == DEPZ_OK) details = buf.c_str();
    }
  }
  throw Refusal{depz_status_name(s), message, json::parse(details)};
}

void ck(depz_status s) {
  if (s != DEPZ_OK) refuse(s);
}

// A text the C API writes with the (buf, cap, &needed) rule.
template <class F>
std::string c_text(F &&f) {
  size_t needed = 0;
  std::string buf(1024, '\0');
  depz_status s = f(&buf[0], buf.size(), &needed);
  if (s == DEPZ_E_INVALID_ARGUMENT && needed > buf.size()) {
    buf.assign(needed, '\0');
    s = f(&buf[0], buf.size(), &needed);
  }
  ck(s);
  return buf.c_str();
}

// ---- the host --------------------------------------------------------------------------------

fs::path g_contracts;

fs::path contracts() {
  if (g_contracts.empty()) {
    const char *env = std::getenv("DEPZ_CONTRACTS_DIR");
    REQUIRE_MESSAGE(env != nullptr, "DEPZ_CONTRACTS_DIR: the repository's contracts/");
    g_contracts = fs::path(env);
  }
  return g_contracts;
}

json load(const fs::path &p) {
  std::ifstream f(p, std::ios::binary);
  REQUIRE_MESSAGE(f.good(), p.string());
  return json::parse(f);
}

depz_config_t base_config() {
  depz_config_t cfg;
  depz_config_init(&cfg);
  depz_config_from_env(&cfg);
  cfg.calibration_web = cfg.calibration_cache = cfg.correction_local_copy = DEPZ_SWITCH_OFF;    // no test reaches a site
  cfg.correction_store = DEPZ_SWITCH_OFF;
  cfg.recalibration = DEPZ_RECAL_OFF;
  return cfg;
}

#if DEPZ_CONFORMANCE_CPP
depz::Context &cpp_ctx() {
  static depz::Context c = [] {
    const depz_config_t cfg = base_config();
    return depz::Context::create(&cfg);
  }();
  return c;
}
depz_context *ctx() { return cpp_ctx().get(); }
#else
depz_context *ctx() {
  static depz_context *c = [] {
    const depz_config_t cfg = base_config();
    depz_context *made = nullptr;
    REQUIRE(depz_context_create(&cfg, &made) == DEPZ_OK);
    return made;
  }();
  return c;
}
#endif

// The device tree's compatible text in lower case; "" without one.
std::string compatible() {
  std::ifstream f("/proc/device-tree/compatible", std::ios::binary);
  if (!f) return "";
  std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  std::transform(text.begin(), text.end(), text.begin(), [](char c) { return char(std::tolower(c)); });
  return text;
}

std::string platform() {
  const std::string text = compatible();
  for (const char *n : {"rk3588", "rk3576", "rk3568", "rk3562"})
    if (text.find(n) != std::string::npos) return n;
  if (text.find("rk3582") != std::string::npos) return "rk3588";
  if (text.find("rk3566") != std::string::npos) return "rk3568";
  return "none";
}

// The operating system this runner was built for. The need os:<name> (README "needs").
std::string os_name() {
#if defined(__ANDROID__)
  return "android";
#elif defined(_WIN32)
  return "windows";
#elif defined(__APPLE__)
#if TARGET_OS_OSX
  return "macos";
#else
  return "ios";
#endif
#else
  return "linux";
#endif
}

// The GPU of this device as compat.json precision_by_gpu names it, known by its processor
// (contracts/models/devices.json: a supported Rockchip board's "gpu", an Android device's by
// ro.soc.model); "none" for any other. The need gpu_model:<name>.
std::string gpu_model() {
  const json devices = load(contracts() / "models" / "devices.json");
  const std::string text = compatible();
  if (text.find("rockchip") != std::string::npos)
    for (const auto &d : devices.at("rockchip"))
      for (const auto &m : d.at("match"))
        if (text.find(m.get<std::string>()) != std::string::npos)
          return d.value("supported", false) ? d.value("gpu", std::string("none")) : std::string("none");
#if defined(__ANDROID__)
  char value[PROP_VALUE_MAX] = {};
  __system_property_get("ro.soc.model", value);
  std::string soc = value;
  std::transform(soc.begin(), soc.end(), soc.begin(), [](char c) { return char(std::tolower(c)); });
  for (const auto &d : devices.at("android_gpus"))
    for (const auto &m : d.at("soc_model"))
      if (soc == m.get<std::string>()) return d.at("gpu").get<std::string>();
#endif
  return "none";
}

// GPU 0's compute capability as the reference reads it from the NVIDIA driver (libcuda.so.1 /
// nvcuda.dll: cuInit, cuDeviceGet, cuDeviceGetAttribute 75 / 76): "sm_87"; "none" when no driver or
// GPU answers. The need gpu_arch:<arch> (README "needs"): the C ABI does not say it.
std::string gpu_arch() {
  using init_fn = int (*)(unsigned);
  using get_fn = int (*)(int *, int);
  using attr_fn = int (*)(int *, int, int);
#ifdef _WIN32
  HMODULE lib = LoadLibraryA("nvcuda.dll");
  auto sym = [&](const char *n) { return lib ? reinterpret_cast<void *>(GetProcAddress(lib, n)) : nullptr; };
#else
  void *lib = dlopen("libcuda.so.1", RTLD_NOW | RTLD_LOCAL);
  auto sym = [&](const char *n) { return lib ? dlsym(lib, n) : nullptr; };
#endif
  auto init = reinterpret_cast<init_fn>(sym("cuInit"));
  auto get = reinterpret_cast<get_fn>(sym("cuDeviceGet"));
  auto attr = reinterpret_cast<attr_fn>(sym("cuDeviceGetAttribute"));
  int dev = 0, major = 0, minor = 0;
  if (!init || !get || !attr || init(0) != 0 || get(&dev, 0) != 0 || attr(&major, 75, dev) != 0 ||
      attr(&minor, 76, dev) != 0 || major <= 0)
    return "none";   // the library stays loaded, as the SDK's own reading leaves it
  return "sm_" + std::to_string(major) + std::to_string(minor);
}

// The installed TensorRT's major version as the SDK reports it (README "needs"): the runtime_version
// of an INSTALLED tensorrt-* engine of depz_describe_engines ("11.4.1": "11"; installed decides which
// file tensorrt-fp16 answers, whether or not a GPU runs it); "none" without one; "unknown" when its
// version does not read. The need tensorrt:<major>.
std::string tensorrt_major_of(const std::string &slug, int32_t installed, const std::string &version) {
  if (slug.rfind("tensorrt-", 0) != 0 || !installed) return "none";
  const std::string head = version.substr(0, version.find('.'));
  if (head.empty() || head.find_first_not_of("0123456789") != std::string::npos || std::stoi(head) <= 0)
    return "unknown";
  return head;
}

std::string tensorrt_major() {
  depz_engine_list *l = nullptr;
  if (depz_describe_engines(ctx(), &l) != DEPZ_OK) return "unknown";
  size_t n = 0;
  depz_engine_list_count(l, &n);
  std::string major = "none";
  for (size_t i = 0; i < n && major == "none"; i++) {
    depz_engine_info_t e{};
    e.struct_size = sizeof e;
    if (depz_engine_list_at(l, i, &e) == DEPZ_OK) major = tensorrt_major_of(e.slug, e.installed, e.runtime_version);
  }
  depz_engine_list_release(l);
  return major;
}

// compat.json's version rule: the leading numbers of each dot part ("1.26.0.dev1" -> 1,26,0;
// "1.26.9rc1" -> 1,26,9); a version with no leading number is empty, and an empty one is not below.
std::vector<long> version_numbers(const std::string &v) {
  std::vector<long> out;
  std::stringstream parts(v);
  for (std::string p; std::getline(parts, p, '.');) {
    size_t i = 0;
    while (i < p.size() && p[i] >= '0' && p[i] <= '9') i++;
    if (i == 0) break;
    out.push_back(std::stol(p.substr(0, i)));
    if (i < p.size()) break;
  }
  return out;
}

bool runtime_below(const std::string &have, const std::string &limit) {
  std::vector<long> a = version_numbers(have), b = version_numbers(limit);
  if (a.empty()) return false;
  const size_t n = std::max(a.size(), b.size());
  a.resize(n, 0);
  b.resize(n, 0);
  return a < b;
}

// The runtime version of the host's available engine `slug`; "" when it is not available or did not say.
std::string runtime_version(const std::string &slug) {
  depz_engine_list *l = nullptr;
  if (depz_describe_engines(ctx(), &l) != DEPZ_OK) return "";
  size_t n = 0;
  depz_engine_list_count(l, &n);
  std::string version;
  for (size_t i = 0; i < n; i++) {
    depz_engine_info_t e{};
    e.struct_size = sizeof e;
    if (depz_engine_list_at(l, i, &e) == DEPZ_OK && slug == e.slug && e.available)
      version = e.runtime_version;
  }
  depz_engine_list_release(l);
  return version;
}

// "runtime:<slug><<ver>": the host's engine is available below ver; "runtime:<slug>!<<ver>": it is not.
bool runtime_need_met(const std::string &want) {
  const size_t neg = want.find("!<");
  const size_t at = neg != std::string::npos ? neg : want.find('<');
  if (at == std::string::npos) return false;
  const std::string slug = want.substr(0, at), limit = want.substr(at + (neg != std::string::npos ? 2 : 1));
  const bool below = runtime_below(runtime_version(slug), limit);
  return neg != std::string::npos ? !below : below;
}

// A host value against a need's: "none" / "sm_87" that value, "!a,b" none of those (README "needs");
// a value this runner could not read ("unknown") meets none, a negated one included.
bool host_value_meets(const std::string &have, const std::string &want) {
  if (have == "unknown") return false;
  if (want.empty() || want[0] != '!') return have == want;
  std::stringstream list(want.substr(1));
  for (std::string item; std::getline(list, item, ',');)
    if (item == have) return false;
  return true;
}

bool met(const std::string &need) {
  if (need == "closed") return DEPZ_TEST_WITH_PRIVATE != 0;
  if (need.rfind("platform:", 0) == 0) return platform() == need.substr(9);
  if (need.rfind("board:", 0) == 0) {
    depz_board_info_t b{};
    b.struct_size = sizeof b;
    if (depz_board_info(&b) != DEPZ_OK) return false;
    return host_value_meets(b.board[0] == '\0' ? std::string("none") : std::string(b.board), need.substr(6));
  }
  if (need.rfind("gpu_arch:", 0) == 0) {
    static const std::string arch = gpu_arch();
    return host_value_meets(arch, need.substr(9));
  }
  if (need.rfind("os:", 0) == 0) return host_value_meets(os_name(), need.substr(3));
  if (need.rfind("gpu_model:", 0) == 0) {
    static const std::string gpu = gpu_model();
    return host_value_meets(gpu, need.substr(10));
  }
  if (need.rfind("tensorrt:", 0) == 0) {
    static const std::string major = tensorrt_major();
    return host_value_meets(major, need.substr(9));
  }
  if (need.rfind("runtime:", 0) == 0) return runtime_need_met(need.substr(8));
  if (need.rfind("engine:", 0) == 0) {
    const std::string kind = need.substr(7);
    depz_engine_list *l = nullptr;
    if (depz_describe_engines(ctx(), &l) != DEPZ_OK) return false;
    size_t n = 0;
    bool found = false;
    depz_engine_list_count(l, &n);
    for (size_t i = 0; i < n; i++) {
      depz_engine_info_t e{};
      e.struct_size = sizeof e;
      if (depz_engine_list_at(l, i, &e) == DEPZ_OK && kind == e.slug && e.available) found = true;
    }
    depz_engine_list_release(l);
    return found;
  }
  if (need.rfind("model:", 0) == 0) {
    const std::string sv = need.substr(6);
    const size_t slash = sv.find('/');
    const std::string slug = sv.substr(0, slash), variant = sv.substr(slash + 1);
    int32_t cached = 0;
    return depz_model_is_cached(ctx(), slug.c_str(), variant.c_str(), nullptr, 0, 0, &cached) == DEPZ_OK &&
           cached != 0;
  }
  FAIL("a need this runner does not know: " << need);
  return false;
}

// ---- values ----------------------------------------------------------------------------------

struct Scratch {
  std::map<std::string, fs::path> dirs;
  ~Scratch() {
    for (const auto &kv : dirs) {
      std::error_code ec;
      fs::remove_all(kv.second, ec);
    }
  }
  fs::path get(const std::string &name) {
    auto it = dirs.find(name);
    if (it != dirs.end()) return it->second;
    static unsigned counter = 0;
    const fs::path base = fs::temp_directory_path();
    for (;;) {
      fs::path p = base / ("depz-conformance-" + std::string(kConsumer) + "-" + std::to_string(std::rand()) + "-" +
                           std::to_string(++counter));
      std::error_code ec;
      if (fs::create_directory(p, ec)) return dirs[name] = p;
    }
  }
};

json decode(const json &v, Scratch &tmp) {
  if (v.is_object()) {
    if (v.size() == 1) {
      const std::string k = v.begin().key();
      const json x = v.begin().value();  // a copy: GCC 13 takes a reference here for a dangling one
      if (k == "$float") {
        const std::string s = x.get<std::string>();
        if (s == "nan") return json(std::numeric_limits<double>::quiet_NaN());
        if (s == "inf") return json(std::numeric_limits<double>::infinity());
        if (s == "-inf") return json(-std::numeric_limits<double>::infinity());
        FAIL("$float " << s);
      }
      if (k == "$contracts") return (contracts() / x.get<std::string>()).string();
      if (k == "$json_of") {
        const std::string ref = x.get<std::string>();
        const size_t hash = ref.find('#');
        const json doc = load(contracts() / ref.substr(0, hash));
        return doc.at(json::json_pointer(ref.substr(hash + 1))).dump();
      }
      if (k == "$tmp") return tmp.get(x.get<std::string>()).string();
    }
    json out = json::object();
    for (const auto &[k, x] : v.items()) out[k] = decode(x, tmp);
    return out;
  }
  if (v.is_array()) {
    json out = json::array();
    for (const json &x : v) out.push_back(decode(x, tmp));
    return out;
  }
  return v;
}

// expect "close": numbers within the tolerance, everything else exactly (the reference's close()).
void close_to(const json &got, const json &want, const json &tol, const std::string &path,
              std::vector<std::string> &bad) {
  if (want.is_object() && got.is_object()) {
    std::set<std::string> a, b;
    for (const auto &kv : got.items()) a.insert(kv.key());
    for (const auto &kv : want.items()) b.insert(kv.key());
    if (a != b) {
      bad.push_back(path + ": keys " + json(a).dump() + " != " + json(b).dump());
      return;
    }
    for (const auto &kv : want.items()) close_to(got.at(kv.key()), kv.value(), tol, path + "." + kv.key(), bad);
    return;
  }
  if (want.is_array() && got.is_array()) {
    if (got.size() != want.size()) {
      bad.push_back(path + ": length " + std::to_string(got.size()) + " != " + std::to_string(want.size()));
      return;
    }
    for (size_t i = 0; i < want.size(); i++) close_to(got[i], want[i], tol, path + "[" + std::to_string(i) + "]", bad);
    return;
  }
  if (!want.is_number() || !got.is_number()) {
    if (got != want) bad.push_back(path + ": " + got.dump() + " != " + want.dump());
    return;
  }
  if (want.is_number_integer() && got.is_number_integer()) {
    if (got != want) bad.push_back(path + ": " + got.dump() + " != " + want.dump());
    return;
  }
  const double g = got.get<double>(), w = want.get<double>();
  if (!std::isfinite(w) || !std::isfinite(g)) {
    if (!((std::isnan(w) && std::isnan(g)) || g == w)) bad.push_back(path + ": " + got.dump() + " != " + want.dump());
    return;
  }
  const bool rel = tol.contains("rel");
  const double limit = rel ? tol.at("rel").get<double>() : tol.value("abs", 0.0);
  const double err = std::fabs(g - w) / (rel ? std::max(1.0, std::fabs(w)) : 1.0);
  if (err > limit) {
    std::ostringstream m;
    m.precision(17);
    m << path << ": " << g << " != " << w;
    bad.push_back(m.str());
  }
}

// ---- golden (contracts/golden/README.md: golden_compare) ------------------------------------

struct Array {
  bool f32 = false;
  std::vector<int64_t> shape;
  std::vector<double> v;  // the values, C order
  std::string describe() const {
    std::string s = f32 ? "float32 [" : "uint8 [";
    for (size_t i = 0; i < shape.size(); i++) s += (i ? ", " : "") + std::to_string(shape[i]);
    return s + "]";
  }
};

Array parse_npy(const std::string &name, const std::string &b) {
  if (b.size() < 10 || b.compare(0, 6, "\x93NUMPY") != 0) throw Mismatch{name + ": not an .npy"};
  size_t hlen = 0, at = 0;
  auto byte = [&](size_t i) { return size_t(static_cast<unsigned char>(b[i])); };
  if (byte(6) == 1) {
    hlen = byte(8) | byte(9) << 8;
    at = 10;
  } else {
    hlen = byte(8) | byte(9) << 8 | byte(10) << 16 | byte(11) << 24;
    at = 12;
  }
  const std::string h = b.substr(at, hlen);
  at += hlen;
  Array a;
  if (h.find("'<f4'") != std::string::npos) a.f32 = true;
  else if (h.find("'|u1'") == std::string::npos) throw Mismatch{name + ": a dtype the golden vectors do not use: " + h};
  if (h.find("'fortran_order': False") == std::string::npos) throw Mismatch{name + ": not C order"};
  const size_t s = h.find("'shape': ("), e = h.find(')', s);
  std::stringstream dims(h.substr(s + 10, e - s - 10));
  std::string d;
  size_t n = 1;
  while (std::getline(dims, d, ','))
    if (d.find_first_not_of(' ') != std::string::npos) {
      a.shape.push_back(std::stoll(d));
      n *= size_t(a.shape.back());
    }
  if (b.size() - at != n * (a.f32 ? 4 : 1)) throw Mismatch{name + ": the data is not its shape's size"};
  a.v.resize(n);
  for (size_t i = 0; i < n; i++) {
    if (a.f32) {
      float x;
      std::memcpy(&x, b.data() + at + 4 * i, 4);
      a.v[i] = double(x);
    } else {
      a.v[i] = double(static_cast<unsigned char>(b[at + i]));
    }
  }
  return a;
}

std::map<std::string, Array> load_npz(const fs::path &p) {
  std::ifstream f(p, std::ios::binary);
  const std::string bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  mz_zip_archive z{};
  if (!mz_zip_reader_init_mem(&z, bytes.data(), bytes.size(), 0)) throw Mismatch{p.string() + ": not a zip"};
  std::map<std::string, Array> out;
  for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&z); i++) {
    char name[256];
    mz_zip_reader_get_filename(&z, i, name, sizeof name);
    size_t n = 0;
    void *data = mz_zip_reader_extract_to_heap(&z, i, &n, 0);
    if (data == nullptr) {
      mz_zip_reader_end(&z);
      throw Mismatch{p.string() + ": cannot inflate " + name};
    }
    std::string key = name;
    if (key.size() > 4 && key.compare(key.size() - 4, 4, ".npy") == 0) key.resize(key.size() - 4);
    const std::string blob(static_cast<const char *>(data), n);
    mz_free(data);
    out[key] = parse_npy(key, blob);
  }
  mz_zip_reader_end(&z);
  return out;
}

Array copy_image(const depz_image_t &im) {
  Array a;
  const int64_t ch = im.format == DEPZ_PIX_F32 ? 1 : 3;
  a.f32 = im.format != DEPZ_PIX_BGR8;
  a.shape = {im.height, im.width};
  if (ch == 3) a.shape.push_back(3);
  const size_t row = size_t(im.width) * size_t(ch);
  a.v.resize(row * size_t(im.height));
  for (int32_t y = 0; y < im.height; y++) {
    const char *src = static_cast<const char *>(im.data) + std::ptrdiff_t(y) * im.stride_bytes;
    for (size_t i = 0; i < row; i++) {
      if (a.f32) {
        float x;
        std::memcpy(&x, src + 4 * i, 4);
        a.v[size_t(y) * row + i] = double(x);
      } else {
        a.v[size_t(y) * row + i] = double(static_cast<unsigned char>(src[i]));
      }
    }
  }
  return a;
}

// The valid region of the canvas (the manifest's canvas_layout) when the candidate is the
// whole canvas and the reference its valid region.
Array crop(const Array &a, const Array &ref, const json &cs) {
  if (a.shape == ref.shape || !cs.contains("canvas_layout") || !cs.at("canvas_layout").is_object() ||
      a.shape.size() < 2 || ref.shape.size() != a.shape.size())
    return a;
  const json &l = cs.at("canvas_layout");
  const int64_t x0 = l.value("pad_x", int64_t(0)) + l.value("frame_x", int64_t(0));
  const int64_t y0 = l.value("pad_y", int64_t(0)) + l.value("frame_y", int64_t(0));
  const int64_t h = ref.shape[0], w = ref.shape[1], ch = a.shape.size() == 3 ? a.shape[2] : 1;
  if (y0 + h > a.shape[0] || x0 + w > a.shape[1]) return a;
  Array out = a;
  out.shape[0] = h;
  out.shape[1] = w;
  out.v.assign(size_t(h * w * ch), 0.0);
  for (int64_t y = 0; y < h; y++)
    for (int64_t i = 0; i < w * ch; i++)
      out.v[size_t(y * w * ch + i)] = a.v[size_t(((y0 + y) * a.shape[1] + x0) * ch + i)];
  return out;
}

std::string compare_array(const std::string &stage, const Array &ref, const Array &got, const json &tol) {
  if (ref.f32 != got.f32 || ref.shape != got.shape) return got.describe() + ", the reference is " + ref.describe();
  for (const Array *a : {&got, &ref})
    for (double x : a->v)
      if (!std::isfinite(x) && !(stage == "disparity" && std::isnan(x)))
        return std::string(a == &got ? "the candidate" : "the reference") + " has a non-finite value";
  const int64_t ch = ref.shape.size() == 3 ? ref.shape[2] : 1;
  const size_t px = ref.v.size() / size_t(ch);
  const bool masked = stage != "raw" && stage != "rectified";
  auto valid = [&](const Array &a, size_t i) {
    if (!masked) return true;
    if (stage == "cloud") {
      for (int64_t c = 0; c < ch; c++)
        if (!std::isfinite(a.v[i * size_t(ch) + size_t(c)])) return false;
      return a.v[i * size_t(ch) + 2] > 0;
    }
    const double x = a.v[i];
    return std::isfinite(x) && x > (stage == "disparity" ? 0.1 : 0.0);
  };
  size_t uni = 0, inter = 0, n = 0, bad = 0;
  const bool rel = tol.contains("max_rel");
  const double limit = rel ? tol.at("max_rel").get<double>() : tol.at("max_abs").get<double>();
  for (size_t i = 0; i < px; i++) {
    const bool vr = valid(ref, i), vg = valid(got, i);
    uni += (vr || vg);
    inter += (vr && vg);
    if (masked && !(vr && vg)) continue;
    double e = 0;
    for (int64_t c = 0; c < ch; c++) {
      const size_t k = i * size_t(ch) + size_t(c);
      const double d = std::fabs(got.v[k] - ref.v[k]);
      e = std::max(e, rel ? d / std::fabs(ref.v[k]) : d);
    }
    n++;
    bad += e > limit;
  }
  if (masked && tol.contains("valid_iou")) {
    const double iou = uni == 0 ? 1.0 : double(inter) / double(uni);
    if (iou < tol.at("valid_iou").get<double>()) return "valid masks overlap " + std::to_string(iou);
  }
  const double frac = n ? double(bad) / double(n) : 0.0;
  if (frac > tol.at("bad_fraction").get<double>())
    return std::to_string(bad) + " of " + std::to_string(n) + " pixels beyond " + std::to_string(limit);
  return "";
}

// One case of contracts/golden/manifest.json through the pipeline: the arrays of its frames,
// each compared with golden_compare; a Mismatch names what differs.
void golden_run(const std::string &name) {
  const fs::path dir = contracts() / "golden";
  const json man = load(dir / "manifest.json");
  const json &cs = man.at("cases").at(name);
  const json &src = cs.at("source");
  const fs::path repo = contracts().parent_path();
  const fs::path clip = repo / (src.contains("sha256") ? src.at("clip") : man.at("clip")).get<std::string>();
  const json &inf = cs.at("inference");
  const std::string slug = inf.at("slug"), variant = inf.at("variant");
  const bool rectify_only = slug == "rectify-only";
  const std::string engine_s = inf.contains("engine") && !inf.at("engine").is_null() ? inf.at("engine").get<std::string>() : "";
  const char *engine = engine_s.empty() ? nullptr : engine_s.c_str();
  const std::map<std::string, Array> ref = load_npz(dir / cs.at("file").get<std::string>());

  std::set<std::string> stages;
  for (const json &s : cs.at("stages")) stages.insert(s.get<std::string>());
  depz_recal_config_t rc;
  depz_recal_config_init(&rc);
  rc.mode = DEPZ_RECAL_OFF;
  rc.persist = DEPZ_SWITCH_OFF;
  rc.web_copy = DEPZ_SWITCH_OFF;
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.recalibration = &rc;
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.no_frames_after_s = -1;
  auto bit = [&](bool on, uint32_t b) { return on ? b : 0u; };
  cfg.streams = bit(stages.count("raw") > 0, DEPZ_STREAM_RAW) | bit(stages.count("rectified") > 0, DEPZ_STREAM_RECTIFIED) |
                bit(stages.count("disparity") > 0, DEPZ_STREAM_DISPARITY) |
                bit(stages.count("depth") > 0 || stages.count("cloud") > 0, DEPZ_STREAM_DEPTH) |
                bit(stages.count("cloud") > 0, DEPZ_STREAM_CLOUD);
  if (rectify_only) {  // "HxW": the canvas of a pipeline without stages
    const size_t x = variant.find('x');
    cfg.canvas_height = std::stoi(variant.substr(0, x));
    cfg.canvas_width = std::stoi(variant.substr(x + 1));
  }
  depz_roi_t roi{};
  roi.struct_size = sizeof roi;
  const json &pl = cs.at("pipeline");
  if (pl.contains("roi")) {
    const json &q = pl.at("roi");
    roi.x = q.at("x");
    roi.y = q.at("y");
    roi.w = q.at("w");
    roi.h = q.at("h");
    roi.frame_width = q.value("frame_width", 0);
    cfg.roi = &roi;
  }
  cfg.disparity_offset_px = pl.value("disparity_offset_px", 0);
  if (pl.value("mono_eye", std::string("left")) == "right") cfg.mono_eye = DEPZ_EYE_RIGHT;
  depz_replay_options_t ro;
  depz_replay_options_init(&ro);
  ro.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
  ro.pace_playback = DEPZ_SWITCH_OFF;

  std::map<int64_t, int64_t> want;  // frame -> pts_us
  for (const auto &[k, v] : cs.at("frames").items()) want[std::stoll(k)] = v.at("pts_us").get<int64_t>();
  std::map<std::string, Array> got;
  std::vector<std::string> problems;
  // one frame: its arrays into got
  auto take = [&](int64_t idx, int64_t pts_us, auto &&image_of) {
    char prefix[16];
    std::snprintf(prefix, sizeof prefix, "f%03lld_", static_cast<long long>(idx));
    if (pts_us != want.at(idx))
      problems.push_back(std::string(prefix) + "pts_us " + std::to_string(pts_us) + " != " + std::to_string(want.at(idx)));
    depz_image_t im{};
    auto put = [&](const std::string &key, depz_image_kind kind) {
      if (image_of(kind, im)) got[prefix + key] = copy_image(im);
    };
    if (stages.count("raw")) {  // a mono source: its whole picture is the left, no right
      put("raw_left", DEPZ_IMAGE_LEFT);
      put("raw_right", DEPZ_IMAGE_RIGHT);
    }
    if (stages.count("rectified")) {
      put("rectified_left", DEPZ_IMAGE_RECTIFIED_LEFT);
      put("rectified_right", DEPZ_IMAGE_RECTIFIED_RIGHT);
    }
    if (stages.count("disparity")) put("disparity", DEPZ_IMAGE_DISPARITY);
    if (stages.count("depth")) put("depth", DEPZ_IMAGE_DEPTH);
    if (stages.count("cloud")) put("cloud", DEPZ_IMAGE_POINT_CLOUD);
  };
  // the last stage asked for: a frame without it is a preview the stages did not run on
  depz_image_kind last = DEPZ_IMAGE_POINT_CLOUD;
  {
    const std::string l = cs.at("stages").back();
    last = l == "raw" ? DEPZ_IMAGE_LEFT : l == "rectified" ? DEPZ_IMAGE_RECTIFIED_LEFT : l == "disparity" ? DEPZ_IMAGE_DISPARITY
           : l == "depth" ? DEPZ_IMAGE_DEPTH : DEPZ_IMAGE_POINT_CLOUD;
  }
  std::set<int64_t> left;
  for (const auto &kv : want) left.insert(kv.first);
  std::string ended;
  // a wide-angle case's view window (Python: pipeline.view.set_many), before the start
  auto set_view = [&](depz_pipeline *pp) {
    if (!pl.contains("view")) return;
    char refused[256] = "";
    size_t needed = 0;
    ck(depz_controls_set_many_json(pp, DEPZ_SCOPE_VIEW, nullptr, pl.at("view").dump().c_str(), refused,
                                   sizeof refused, &needed));
    if (std::string(refused) != "[]") throw Mismatch{name + ": the view controls refused " + refused};
  };

#if DEPZ_CONFORMANCE_CPP
  try {
    std::optional<depz::Inference> model;
    std::optional<depz::StageHandle> stage;
    std::vector<const depz::StageHandle *> st;
    if (!rectify_only) {
      model.emplace(depz::Inference::create(cpp_ctx(), slug.c_str(), variant.c_str(), engine));
      stage.emplace(depz::make_depth_stage(*model));
      st.push_back(&*stage);
    }
    depz::Source source = depz::mkv_source(cpp_ctx(), clip.string(), &ro);
    depz::Pipeline p = depz::Pipeline::create(source, st, &cfg);
    for (const auto &[k, v] : cs.at("controls").items())
      ck(depz_control_set_number(p.get(), DEPZ_SCOPE_INFERENCE, nullptr, k.c_str(),
                                 v.is_boolean() ? (v.get<bool>() ? 1.0 : 0.0) : v.get<double>()));
    set_view(p.get());
    p.start();
    while (!left.empty()) {
      depz::Frame f;
      try {
        f = p.next(60000);
      } catch (const depz::DepzError &e) {
        ended = depz::code_name(e.code());
        break;
      }
      const depz_frame_info_t fi = f.info();
      if (!left.count(fi.source_frame_index)) continue;
      if (!f.has_image(last)) continue;
      left.erase(fi.source_frame_index);
      take(fi.source_frame_index, fi.pts_us, [&](depz_image_kind kind, depz_image_t &im) {
        if (!f.has_image(kind)) return false;
        im = f.image(kind);
        return true;
      });
    }
    p.stop();
  } catch (const depz::DepzError &e) {
    throw Refusal{depz::code_name(e.code()), e.message(), json::parse(e.details())};
  }
#else
  depz_inference *model = nullptr;
  depz_stage *stage = nullptr;
  depz_source *source = nullptr;
  depz_pipeline *p = nullptr;
  struct Release {
    depz_inference *&m;
    depz_stage *&s;
    depz_source *&src;
    depz_pipeline *&pp;
    ~Release() {
      if (pp) depz_pipeline_stop(pp);
      depz_pipeline_release(pp);
      depz_source_release(src);
      depz_stage_release(s);
      depz_inference_release(m);
    }
  } release{model, stage, source, p};
  if (!rectify_only) {
    ck(depz_inference_create(ctx(), slug.c_str(), variant.c_str(), engine, 0, 0, nullptr, nullptr, &model));
    ck(depz_depth_stage_create(model, &stage));
  }
  ck(depz_source_create_recording(ctx(), clip.string().c_str(), &ro, &source));
  ck(depz_pipeline_create(source, rectify_only ? nullptr : &stage, rectify_only ? 0 : 1, &cfg, &p));
  for (const auto &[k, v] : cs.at("controls").items())
    ck(depz_control_set_number(p, DEPZ_SCOPE_INFERENCE, nullptr, k.c_str(),
                               v.is_boolean() ? (v.get<bool>() ? 1.0 : 0.0) : v.get<double>()));
  set_view(p);
  ck(depz_pipeline_start(p, nullptr, nullptr));
  while (!left.empty()) {
    depz_frame *f = nullptr;
    const depz_status s = depz_pipeline_get(p, 60000, &f);
    if (s != DEPZ_OK) {
      ended = depz_status_name(s);
      break;
    }
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    ck(depz_frame_info(f, &fi));
    auto image_of = [&](depz_image_kind kind, depz_image_t &im) {
      im = depz_image_t{};
      im.struct_size = sizeof im;
      return depz_frame_image(f, kind, &im) == DEPZ_OK;
    };
    depz_image_t probe{};
    const bool has_last = image_of(last, probe);
    if (left.count(fi.source_frame_index) && has_last) {
      left.erase(fi.source_frame_index);
      take(fi.source_frame_index, fi.pts_us, image_of);
    }
    depz_frame_release(f);
  }
#endif
  if (!left.empty())
    problems.push_back("frames never given: " + std::to_string(left.size()) + " (last get: " + ended + ")");
  std::set<std::string> keys;
  for (const auto &kv : ref) keys.insert(kv.first);
  for (const auto &kv : got) keys.insert(kv.first);
  for (const std::string &k : keys) {
    if (!got.count(k)) {
      problems.push_back(k + ": missing");
      continue;
    }
    if (!ref.count(k)) {
      problems.push_back(k + ": not in the reference");
      continue;
    }
    const size_t a = k.find('_'), b = k.find('_', a + 1);
    const std::string stage_name = k.substr(a + 1, b == std::string::npos ? std::string::npos : b - a - 1);
    const std::string problem =
        compare_array(stage_name, ref.at(k), crop(got.at(k), ref.at(k), cs), man.at("tolerance").at(stage_name));
    if (!problem.empty()) problems.push_back(k + ": " + problem);
  }
  if (!problems.empty()) {
    std::string all;
    for (const std::string &m : problems) all += (all.empty() ? "" : "; ") + m;
    throw Mismatch{all};
  }
}

// ---- calls -----------------------------------------------------------------------------------

// A handle bound with `as`: the C pointer (consumer c) or depz.hpp's object (cpp).
struct Handle {
  std::string kind;
  std::shared_ptr<void> p;
};

template <class T>
T *get_as(const Handle &h, const char *kind) {
  if (h.kind != kind) throw Mismatch{std::string("bound ") + h.kind + ", the call wants a " + kind};
  return static_cast<T *>(h.p.get());
}

#if DEPZ_CONFORMANCE_CPP
using CalibrationT = depz::Calibration;
using SourceT = depz::Source;
template <class T>
Handle hold(const char *kind, T &&v) {
  return Handle{kind, std::shared_ptr<void>(new T(std::move(v)), [](void *x) { delete static_cast<T *>(x); })};
}
#else
using CalibrationT = depz_calibration;
using SourceT = depz_source;
template <class T>
Handle hold(const char *kind, T *v, void (*release)(T *)) {
  return Handle{kind, std::shared_ptr<void>(v, [release](void *x) { release(static_cast<T *>(x)); })};
}
#endif

struct Got {
  json value;
  bool is_handle = false;
  Handle handle;
  Got() = default;
  Got(json v) : value(std::move(v)) {}  // NOLINT: a result value converts implicitly
  Got(std::nullptr_t, bool h, Handle hd) : is_handle(h), handle(std::move(hd)) {}
};

const char *opt_str(const json &v, std::string &keep) {
  if (v.is_null()) return nullptr;
  keep = v.get<std::string>();
  return keep.c_str();
}

json str_or_null(const char *s) { return s[0] ? json(s) : json(nullptr); }

json sizes_json(const int32_t (*sizes)[2], int32_t n) {
  json out = json::array();
  for (int32_t i = 0; i < n; i++) out.push_back({sizes[i][0], sizes[i][1]});
  return out;
}

json calibration_info_json(const depz_calibration_info_t &i) {
  return {{"lens_model", i.lens_model},
          {"is_stereo", i.is_stereo != 0},
          {"image_size", {i.image_width, i.image_height}},
          {"baseline_m", i.baseline_m},
          {"focal_native_px", i.focal_native_px}};
}

depz_model_support_t support(const json &a, int32_t in_w, int32_t in_h) {
  std::string fam, var, eng;
  const char *pf = opt_str(a.at("family"), fam), *pv = opt_str(a.at("variant"), var), *pe = opt_str(a.at("engine"), eng);
#if DEPZ_CONFORMANCE_CPP
  return depz::model_support(cpp_ctx(), pf, pv, pe, in_w, in_h);
#else
  depz_model_support_t s{};
  s.struct_size = sizeof s;
  ck(depz_model_support(ctx(), pf, pv, pe, in_w, in_h, &s));
  return s;
#endif
}

Got call(const std::string &name, const Handle *on, const json &a, const std::map<std::string, Handle> &bound) {
  if (name == "status.name") {
    const auto v = a.at("value").get<depz_status>();
#if DEPZ_CONFORMANCE_CPP
    return {depz::code_name(static_cast<depz::ErrorCode>(v))};
#else
    return {depz_status_name(v)};
#endif
  }
  if (name == "calibration.from_json") {
    const std::string text = a.at("json");
#if DEPZ_CONFORMANCE_CPP
    return {nullptr, true, hold("calibration", depz::Calibration::from_json(text))};
#else
    depz_calibration *c = nullptr;
    ck(depz_calibration_from_json(text.c_str(), &c));
    return {nullptr, true, hold("calibration", c, depz_calibration_release)};
#endif
  }
  if (name == "calibration.info") {
    auto *c = get_as<CalibrationT>(*on, "calibration");
#if DEPZ_CONFORMANCE_CPP
    return {calibration_info_json(c->info())};
#else
    depz_calibration_info_t i{};
    i.struct_size = sizeof i;
    ck(depz_calibration_info(c, &i));
    return {calibration_info_json(i)};
#endif
  }
  if (name == "calibration.to_json") {
    auto *c = get_as<CalibrationT>(*on, "calibration");
#if DEPZ_CONFORMANCE_CPP
    return {json::parse(c->to_json())};
#else
    return {json::parse(c_text([&](char *b, size_t n, size_t *need) { return depz_calibration_to_json(c, b, n, need); }))};
#endif
  }
  if (name == "calibration.rescaled") {
    auto *c = get_as<CalibrationT>(*on, "calibration");
    const auto w = a.at("width").get<int32_t>(), h = a.at("height").get<int32_t>();
#if DEPZ_CONFORMANCE_CPP
    return {nullptr, true, hold("calibration", c->rescaled(w, h))};
#else
    depz_calibration *r = nullptr;
    ck(depz_calibration_rescaled(c, w, h, &r));
    return {nullptr, true, hold("calibration", r, depz_calibration_release)};
#endif
  }
  if (name == "source.recording") {
    depz_replay_options_t o;
    depz_replay_options_init(&o);
    o.replay_mode = a.at("replay_mode").get<depz_replay_mode>();
    o.loop = a.at("loop").get<bool>() ? DEPZ_SWITCH_ON : DEPZ_SWITCH_OFF;
    o.pace_playback = a.at("pace_playback").get<bool>() ? DEPZ_SWITCH_ON : DEPZ_SWITCH_OFF;
    const std::string path = a.at("path");
#if DEPZ_CONFORMANCE_CPP
    return {nullptr, true, hold("source", depz::mkv_source(cpp_ctx(), path, &o))};
#else
    depz_source *s = nullptr;
    ck(depz_source_create_recording(ctx(), path.c_str(), &o, &s));
    return {nullptr, true, hold("source", s, depz_source_release)};
#endif
  }
  if (name.rfind("source.", 0) == 0) {
    auto *s = get_as<SourceT>(*on, "source");
#if DEPZ_CONFORMANCE_CPP
    if (name == "source.open") {
      s->open();
      const depz::SourceInfo i = s->info();
      return {{{"width", i.width}, {"height", i.height}, {"is_live", i.is_live != 0}, {"is_stereo", i.is_stereo != 0}}};
    }
    if (name == "source.grab") {
      try {
        const depz::Frame f = s->grab(a.at("timeout_ms").get<int32_t>());
        return {{{"source_frame_idx", f.info().source_frame_index}}};
      } catch (const depz::DepzError &e) {
        if (e.code() == depz::ErrorCode::TIMEOUT || e.code() == depz::ErrorCode::END_OF_STREAM) return {nullptr};
        throw;
      }
    }
    if (name == "source.pause") return s->pause(), Got{nullptr};
    if (name == "source.resume") return s->resume(), Got{nullptr};
    if (name == "source.step") return s->step(a.at("direction").get<int32_t>()), Got{nullptr};
    if (name == "source.seek_us") return s->seek_us(a.at("pts_us").get<int64_t>()), Got{nullptr};
    if (name == "source.seek_frame") return s->seek_frame(a.at("frame").get<int64_t>()), Got{nullptr};
    if (name == "source.set_loop") return s->set_loop(a.at("loop").get<bool>()), Got{nullptr};
    if (name == "source.replay_info") {
      const depz_replay_info_t r = s->replay_info();
      return {{{"frame_count", r.frame_count}, {"is_paused", r.is_paused != 0}, {"at_eof", r.at_eof != 0}}};
    }
#else
    if (name == "source.open") {
      ck(depz_source_open(s));
      depz_source_info_t i{};
      i.struct_size = sizeof i;
      ck(depz_source_info(s, &i));
      return {{{"width", i.width}, {"height", i.height}, {"is_live", i.is_live != 0}, {"is_stereo", i.is_stereo != 0}}};
    }
    if (name == "source.grab") {
      depz_frame *f = nullptr;
      const depz_status st = depz_source_grab(s, a.at("timeout_ms").get<int32_t>(), &f);
      if (st == DEPZ_E_TIMEOUT || st == DEPZ_E_END_OF_STREAM) return {nullptr};
      ck(st);
      depz_frame_info_t fi{};
      fi.struct_size = sizeof fi;
      const depz_status si = depz_frame_info(f, &fi);
      depz_frame_release(f);
      ck(si);
      return {{{"source_frame_idx", fi.source_frame_index}}};
    }
    if (name == "source.pause") return ck(depz_source_replay_pause(s)), Got{nullptr};
    if (name == "source.resume") return ck(depz_source_replay_resume(s)), Got{nullptr};
    if (name == "source.step") return ck(depz_source_replay_step(s, a.at("direction").get<int32_t>())), Got{nullptr};
    if (name == "source.seek_us") return ck(depz_source_replay_seek_us(s, a.at("pts_us").get<int64_t>())), Got{nullptr};
    if (name == "source.seek_frame")
      return ck(depz_source_replay_seek_frame(s, a.at("frame").get<int64_t>())), Got{nullptr};
    if (name == "source.set_loop")
      return ck(depz_source_replay_set_loop(s, a.at("loop").get<bool>() ? 1 : 0)), Got{nullptr};
    if (name == "source.replay_info") {
      depz_replay_info_t r{};
      r.struct_size = sizeof r;
      ck(depz_source_replay_info(s, &r));
      return {{{"frame_count", r.frame_count}, {"is_paused", r.is_paused != 0}, {"at_eof", r.at_eof != 0}}};
    }
#endif
  }
  if (name == "pipeline.create") {
    const Handle &src = bound.at(a.at("source").get<std::string>());
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    depz_roi_t roi{};
    roi.struct_size = sizeof roi;
    depz_recal_config_t rc;
    for (const auto &[k, v] : a.at("config").items()) {
      if (k == "streams") cfg.streams = v.get<uint32_t>();
      else if (k == "max_output_queue") cfg.max_output_queue = v.get<int32_t>();
      else if (k == "pipeline_depth") cfg.pipeline_depth = v.get<int32_t>();
      else if (k == "output_drop_policy") cfg.output_drop_policy = v.get<depz_drop_policy>();
      else if (k == "photo_mode") cfg.photo_mode = v.get<depz_switch>();
      else if (k == "disparity_offset_px") cfg.disparity_offset_px = v.get<int32_t>();
      else if (k == "mono_eye") cfg.mono_eye = v.get<depz_eye>();
      else if (k == "no_frames_after_s") cfg.no_frames_after_s = v.get<double>();
      else if (k == "canvas_size") {
        cfg.canvas_height = v.at(0).get<int32_t>();
        cfg.canvas_width = v.at(1).get<int32_t>();
      } else if (k == "recalibration") {
        depz_recal_config_init(&rc);
        for (const auto &[rk, rv] : v.items()) {
          if (rk == "mode") rc.mode = rv.get<depz_recal_mode>();
          else throw Mismatch{"a recalibration key this runner does not know: " + rk};
        }
        cfg.recalibration = &rc;
      } else if (k == "roi") {
        roi.x = v.at("x").get<double>();
        roi.y = v.at("y").get<double>();
        roi.w = v.at("w").get<double>();
        roi.h = v.at("h").get<double>();
        roi.frame_width = v.at("frame_width").get<int32_t>();
        cfg.roi = &roi;
      } else {
        throw Mismatch{"a config key this runner does not know: " + k};
      }
    }
#if DEPZ_CONFORMANCE_CPP
    return {nullptr, true, hold("pipeline", depz::Pipeline::create(*get_as<SourceT>(src, "source"), {}, &cfg))};
#else
    depz_pipeline *p = nullptr;
    ck(depz_pipeline_create(get_as<SourceT>(src, "source"), nullptr, 0, &cfg, &p));
    return {nullptr, true, hold("pipeline", p, depz_pipeline_release)};
#endif
  }
  if (name == "recalibration.reset") {
#if DEPZ_CONFORMANCE_CPP
    get_as<depz::Pipeline>(*on, "pipeline")->recalibration().reset_correction(a.at("timeout_ms").get<int32_t>());
#else
    ck(depz_recal_reset(get_as<depz_pipeline>(*on, "pipeline"), a.at("timeout_ms").get<int32_t>()));
#endif
    return Got{nullptr};
  }
  if (name == "inference.build") {
    std::string slug, var, eng;
    const char *ps = opt_str(a.at("slug"), slug), *pv = opt_str(a.at("variant"), var), *pe = opt_str(a.at("engine"), eng);
#if DEPZ_CONFORMANCE_CPP
    return {nullptr, true, hold("inference", depz::Inference::create(cpp_ctx(), ps, pv, pe))};
#else
    depz_inference *m = nullptr;
    ck(depz_inference_create(ctx(), ps, pv, pe, 0, 0, nullptr, nullptr, &m));
    return {nullptr, true, hold("inference", m, depz_inference_release)};
#endif
  }
  if (name == "model.support") {
    const json &size = a.at("input_size");
    const depz_model_support_t s =
        support(a, size.is_null() ? 0 : size.at(1).get<int32_t>(), size.is_null() ? 0 : size.at(0).get<int32_t>());
    return {{{"ok", s.ok != 0},
             {"code", str_or_null(s.code)},
             {"reason", str_or_null(s.reason)},
             {"precision", str_or_null(s.precision)},
             {"verified", s.verified != 0}}};
  }
  if (name == "model.region_sizes") {
    const depz_model_support_t s = support(a, 0, 0);
    const bool floor = s.min_input_height != 0 || s.min_input_width != 0;
    return {{{"kind", s.region_kind == DEPZ_INPUT_SIZE_ANY ? "any" : "listed"},
             {"sizes", sizes_json(s.region_sizes, s.region_size_count)},
             {"min_input", floor ? json{s.min_input_height, s.min_input_width} : json(nullptr)}}};
  }
  if (name == "model.input_sizes") {
    std::string slug, eng;
#if DEPZ_CONFORMANCE_CPP
    const depz::InputSizes s = depz::model_input_sizes(cpp_ctx(), opt_str(a.at("slug"), slug), opt_str(a.at("engine"), eng));
#else
    depz_input_sizes_t s{};
    s.struct_size = sizeof s;
    ck(depz_model_input_sizes(ctx(), opt_str(a.at("slug"), slug), opt_str(a.at("engine"), eng), &s));
#endif
    return {{{"kind", s.kind == DEPZ_INPUT_SIZE_ANY ? "any" : "listed"}, {"sizes", sizes_json(s.sizes, s.count)}}};
  }
  if (name == "model.files") {
    const std::string cache = a.at("cache_dir");
    depz_config_t cfg = base_config();
    cfg.cache_dir = cache.c_str();
#if DEPZ_CONFORMANCE_CPP
    const depz::Context c = depz::Context::create(&cfg);
    std::string slug, var, eng;
    const char *ps = opt_str(a.at("slug"), slug), *pv = opt_str(a.at("variant"), var), *pe = opt_str(a.at("engine"), eng);
    const json &size = a.at("input_size");
    const int32_t w = size.is_null() ? 0 : size.at(1).get<int32_t>(), h = size.is_null() ? 0 : size.at(0).get<int32_t>();
    const json paths = depz::model_files(c, ps, pv, pe, w, h);
#else
    depz_context *c = nullptr;
    ck(depz_context_create(&cfg, &c));
    std::unique_ptr<depz_context, void (*)(depz_context *)> own(c, depz_context_release);
    std::string slug, var, eng;
    const char *ps = opt_str(a.at("slug"), slug), *pv = opt_str(a.at("variant"), var), *pe = opt_str(a.at("engine"), eng);
    const json &size = a.at("input_size");
    const int32_t w = size.is_null() ? 0 : size.at(1).get<int32_t>(), h = size.is_null() ? 0 : size.at(0).get<int32_t>();
    const json paths = json::parse(
        c_text([&](char *b, size_t n, size_t *need) { return depz_model_files(c, ps, pv, pe, w, h, b, n, need); }));
#endif
    json out = json::array();
    for (const json &p : paths) out.push_back(fs::path(p.get<std::string>()).lexically_relative(cache).generic_string());
    return {out};
  }
  if (name == "model.default") {
    std::string eng;
#if DEPZ_CONFORMANCE_CPP
    const depz::ModelDefault d = depz::model_default(cpp_ctx(), opt_str(a.at("engine"), eng));
#else
    depz_model_default_t d{};
    d.struct_size = sizeof d;
    ck(depz_model_default(ctx(), opt_str(a.at("engine"), eng), &d));
#endif
    return {d.has_default ? json{d.family, d.variant} : json(nullptr)};
  }
  if (name == "engine.parse_slug") {
    std::string slug;
    const char *ps = opt_str(a.at("slug"), slug);
#if DEPZ_CONFORMANCE_CPP
    const depz::EngineSlug e = depz::parse_engine_slug(ps);
    return {{{"kind", e.kind}, {"device_or_ep", e.device_or_ep}}};
#else
    return {json::parse(c_text([&](char *b, size_t n, size_t *need) { return depz_engine_parse_slug(ps, b, n, need); }))};
#endif
  }
  if (name == "golden.run") {
    golden_run(a.at("case").get<std::string>());
    return {nullptr};
  }
  throw Mismatch{"a call this runner does not know: " + name};
}

// One step's call, its failure as a Refusal whichever way it came.
Got call_step(const std::string &name, const Handle *on, const json &a, const std::map<std::string, Handle> &bound) {
#if DEPZ_CONFORMANCE_CPP
  try {
    return call(name, on, a, bound);
  } catch (const depz::DepzError &e) {
    throw Refusal{depz::code_name(e.code()), e.message(), json::parse(e.details())};
  }
#else
  return call(name, on, a, bound);
#endif
}

void run(const json &scenario) {
  std::map<std::string, Handle> bound;
  Scratch tmp;
  const std::string id = scenario.at("id");
  size_t i = 0;
  for (const json &step : scenario.at("steps")) {
    const std::string name = step.at("call");
    const std::string where = id + " step " + std::to_string(i++) + " (" + name + ")";
    const Handle *on = step.contains("on") ? &bound.at(step.at("on").get<std::string>()) : nullptr;
    const json args = decode(step.value("args", json::object()), tmp);
    const json &expect = step.at("expect");
    Got got;
    try {
      got = call_step(name, on, args, bound);
    } catch (const Refusal &r) {
      const json outcome = {{"code", r.code}, {"message", r.message}, {"details", r.details}};
      if (expect.contains("error")) {
        if (outcome != expect.at("error")) throw Mismatch{where + ": " + outcome.dump() + " != " + expect.at("error").dump()};
      } else if (expect.contains("error_code")) {
        if (r.code != expect.at("error_code").get<std::string>()) throw Mismatch{where + ": " + r.code + " != " + expect.at("error_code").dump()};
        // a details subset: those keys must have those values, the others are not compared
        if (expect.contains("details"))
          for (const auto &[k, v] : expect.at("details").items())
            if (!r.details.is_object() || !r.details.contains(k) || r.details.at(k) != v)
              throw Mismatch{where + ": details " + r.details.dump() + " lack " + k + "=" + v.dump()};
      } else if (!expect.contains("refused")) {
        throw Mismatch{where + ": " + outcome.dump() + ", expected " + expect.dump()};
      }
      continue;
    } catch (const Mismatch &m) {
      throw Mismatch{where + ": " + m.what};
    }
    for (const char *k : {"error", "error_code", "refused"})
      if (expect.contains(k)) throw Mismatch{where + ": no error, expected " + expect.dump()};
    if (step.contains("as")) {
      if (!got.is_handle) throw Mismatch{where + ": `as` on a call that gives no handle"};
      bound[step.at("as").get<std::string>()] = got.handle;
    }
    if (expect.contains("value")) {
      if (got.value != expect.at("value")) throw Mismatch{where + ": " + got.value.dump() + " != " + expect.at("value").dump()};
    } else if (expect.contains("close")) {
      std::vector<std::string> bad;
      close_to(got.value, expect.at("close"), expect.at("tolerance"), "$", bad);
      if (!bad.empty()) {
        std::string all;
        for (size_t k = 0; k < bad.size() && k < 10; k++) all += (k ? "; " : "") + bad[k];
        throw Mismatch{where + ": " + all};
      }
    }
  }
}

// fnmatch's * and ? (COVERAGE_EXCEPTIONS.json's patterns).
bool glob(const char *p, const char *t) {
  if (*p == '\0') return *t == '\0';
  if (*p == '*') return glob(p + 1, t) || (*t != '\0' && glob(p, t + 1));
  return *t != '\0' && (*p == '?' || *p == *t) && glob(p + 1, t + 1);
}

// This consumer's entries of COVERAGE_EXCEPTIONS.json (its own and "*"): a scenario that fails
// and is listed there is a known difference (a native gap): reported, not a failure of the
// run; check_coverage.py fails once it passes (the entry is then no longer needed).
std::string excepted(const std::string &id) {
  static const json ex = load(contracts() / "sdk" / "conformance" / "COVERAGE_EXCEPTIONS.json");
  for (const char *who : {kConsumer, "*"})
    if (ex.contains(who))
      for (const auto &[pattern, why] : ex.at(who).items())
        if (glob(pattern.c_str(), id.c_str())) return why.get<std::string>();
  return "";
}

void run_suite(const std::string &file) {
  const fs::path dir = contracts() / "sdk" / "conformance";
  const json manifest = load(dir / "MANIFEST.json");
  REQUIRE_MESSAGE(std::find(manifest.at("files").begin(), manifest.at("files").end(), file) != manifest.at("files").end(),
                  file << " is not in MANIFEST.json");
  const json suite = load(dir / file);
  REQUIRE(suite.at("schema") == "depz.conformance/1");
  std::vector<std::string> seen, failures, known;
  std::map<std::string, size_t> unmet;  // why -> scenarios
  for (const json &s : suite.at("scenarios")) {
    bool ok = true;
    for (const json &n : s.value("needs", json::array()))
      if (!met(n.get<std::string>())) {
        unmet["needs " + n.get<std::string>()]++;
        ok = false;
        break;
      }
    if (!ok) continue;
    try {
      run(s);
      seen.push_back(s.at("id"));
    } catch (const Unmet &u) {
      unmet[u.why]++;
    } catch (const Mismatch &m) {
      const std::string why = excepted(s.at("id"));
      (why.empty() ? failures : known).push_back(m.what + (why.empty() ? "" : " [excepted: " + why + "]"));
    } catch (const Refusal &r) {
      failures.push_back(s.at("id").get<std::string>() + ": " + r.code + ": " + r.message);
    } catch (const std::exception &e) {
      failures.push_back(s.at("id").get<std::string>() + ": " + e.what());
    }
  }
  if (const char *path = std::getenv("DEPZ_VECTOR_SEEN"); path != nullptr && *path) {
    std::ofstream f(path, std::ios::app);
    for (const std::string &id : seen) f << id << "\n";
  }
  std::printf("[conformance %s] %s: %zu scenarios, %zu asserted, %zu failed, %zu failed as excepted, %zu not run here\n",
              kConsumer, file.c_str(), suite.at("scenarios").size(), seen.size(), failures.size(), known.size(),
              suite.at("scenarios").size() - seen.size() - failures.size() - known.size());
  for (const auto &[why, n] : unmet) std::printf("  not run (%zu): %s\n", n, why.c_str());
  for (size_t k = 0; k < known.size() && k < 40; k++) std::printf("  known %s\n", known[k].c_str());
  for (size_t k = 0; k < failures.size() && k < 40; k++) std::printf("  FAILED %s\n", failures[k].c_str());
  std::fflush(stdout);
  CHECK_MESSAGE(failures.empty(), failures.size() << " of " << suite.at("scenarios").size() << " failed in " << file);
}

}  // namespace

TEST_CASE("conformance: a host value that did not read meets no need; the TensorRT major") {
  for (const char *want : {"sm_87", "!sm_87", "!sm_120,sm_87", "11", "!11", "none"})
    CHECK_MESSAGE(!host_value_meets("unknown", want), want);
  CHECK(host_value_meets("10", "!11"));
  CHECK(!host_value_meets("11", "!11"));
  CHECK(host_value_meets("none", "!11"));
  CHECK(tensorrt_major_of("tensorrt-fp16", 1, "11.4.1") == "11");
  CHECK(tensorrt_major_of("tensorrt-fp16", 0, "") == "none");
  CHECK(tensorrt_major_of("onnx-cpu", 1, "1.22.0") == "none");
  CHECK(tensorrt_major_of("tensorrt-fp16", 1, "") == "unknown");
  CHECK(tensorrt_major_of("tensorrt-fp16", 1, "JetPack") == "unknown");
}

TEST_CASE("conformance: runtime_below is compat.json's rule") {
  CHECK(runtime_below("1.26.0", "1.28.0"));
  CHECK(runtime_below("1.27.9rc1", "1.28.0"));
  CHECK(runtime_below("1.26.0.dev1", "1.28.0"));
  CHECK(!runtime_below("1.28.0", "1.28.0"));
  CHECK(!runtime_below("", "1.28.0"));
  CHECK(!runtime_below("garbage", "1.28.0"));
  CHECK(!runtime_below("2.0", "1.28.0"));
  CHECK(!runtime_below("1.28", "1.28.0"));
  CHECK(runtime_below("1.27", "1.28.0"));
}

TEST_CASE("conformance: calibration.json") { run_suite("calibration.json"); }
TEST_CASE("conformance: errors.json") { run_suite("errors.json"); }
TEST_CASE("conformance: golden.json") { run_suite("golden.json"); }
TEST_CASE("conformance: model_support.json") { run_suite("model_support.json"); }
TEST_CASE("conformance: pipeline_config.json") { run_suite("pipeline_config.json"); }
TEST_CASE("conformance: recording.json") { run_suite("recording.json"); }
