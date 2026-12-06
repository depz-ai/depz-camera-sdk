// SPDX-License-Identifier: Apache-2.0
#include "engines/loader.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <tuple>

#include "engines/archive.hpp"
#include "engines/elf_version.hpp"
#include "engines/errors.hpp"
#include "engines/fetcher.hpp"
#include "engines/plugin_abi.h"
#include "engines/dll_path.hpp"
#include "engines/sha256.hpp"
#include "engines/vc_runtime.hpp"
#include "common/u8path.hpp"

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#include <unistd.h>
#endif
#if defined(__linux__)
#include <sys/auxv.h>
#endif

namespace fs = std::filesystem;
using nlohmann::json;

#ifndef DEPZ_VERSION_STRING
#define DEPZ_VERSION_STRING "0.0.0"
#endif

namespace depz::engines {

// ---- one ONNX Runtime per process ------------------------------------------------

std::string runtime_version_form(const std::string &version) {
  // the reference's registry.runtime_version_form: \d+(\.\d+){0,2} at the start, spaces around ignored
  const size_t first = version.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return version;
  std::string out;
  size_t i = first;
  for (int part = 0; part < 3; part++) {
    size_t j = i;
    if (part > 0) {
      if (j >= version.size() || version[j] != '.') break;
      j++;
    }
    size_t k = j;
    while (k < version.size() && std::isdigit(static_cast<unsigned char>(version[k]))) k++;
    if (k == j) break;  // no digit: this part is not there
    out += version.substr(i, k - i);
    i = k;
  }
  return out.empty() ? version : out;
}

std::string ort_does_not_offer(const std::string &slug) {
  return "ONNX Runtime is installed but does not offer " + slug + " on this host";
}

std::string ort_replaced_note(const std::string &library) {
  if (library.empty()) return "";
  std::vector<std::string> replaced;
  const std::string owner = pip_distribution_of(library, nullptr, "onnxruntime", &replaced);
  if (owner.empty() || replaced.empty()) return "";
  // the names as the reference gives them (PEP 503, '-'): onnxruntime_directml -> onnxruntime-directml
  auto dashed = [](std::string n) {
    std::replace(n.begin(), n.end(), '_', '-');
    return n;
  };
  std::string note = " (installed by " + dashed(owner) + " over ";
  for (size_t i = 0; i < replaced.size(); i++) note += (i ? ", " : "") + dashed(replaced[i]);
  return note + ")";
}

std::string resolve_ort_flavour(const std::vector<OrtCandidate> &installed, const std::string &loaded,
                                const std::string &slug, std::string *why) {
  auto serves = [&](const OrtCandidate &c) { return std::find(c.serves.begin(), c.serves.end(), slug) != c.serves.end(); };
  if (why) *why = "";
  if (installed.empty()) return "";  // the caller says "engine pack not installed"
  // No installed build offers it here (CoreML off macOS, CUDA with only the CPU build): the
  // reference's answer, whatever is loaded.
  if (std::none_of(installed.begin(), installed.end(), serves)) {
    if (why) *why = ort_does_not_offer(slug);
    return "";
  }
  if (!loaded.empty()) {
    for (const auto &c : installed)
      if (c.component == loaded && serves(c)) return loaded;
    if (why) *why = "unavailable in this process: another ONNX Runtime build is loaded (" + loaded + ")";
    return "";
  }
  const OrtCandidate *best = nullptr;
  for (const auto &c : installed)
    if (!best || c.rank > best->rank) best = &c;
  if (serves(*best)) return best->component;
  // The most capable installed build is the process's; it does not offer this engine.
  if (why) *why = ort_does_not_offer(slug);
  return "";
}

// ---- the process ----------------------------------------------------------------

bool process_is_privileged() {
#if defined(__linux__)
  if (getauxval(AT_SECURE) != 0) return true;
  return getuid() != geteuid() || getgid() != getegid();
#elif defined(__APPLE__)
  return issetugid() != 0;
#else
  return false;
#endif
}

namespace {

#if defined(_WIN32)
constexpr char kPathSep = ';';
#else
constexpr char kPathSep = ':';
#endif

void *open_library(const std::string &path, std::string *error) {
#if defined(_WIN32)
  // The path is UTF-8: to UTF-16 (a char-by-char widening would garble any non-ASCII name)
  const int nw = MultiByteToWideChar(CP_UTF8, 0, path.data(), static_cast<int>(path.size()), nullptr, 0);
  std::wstring w(static_cast<size_t>(nw > 0 ? nw : 0), L'\0');
  if (nw > 0) MultiByteToWideChar(CP_UTF8, 0, path.data(), static_cast<int>(path.size()), w.data(), nw);
  HMODULE h = LoadLibraryExW(w.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
  if (!h && error) {
    const DWORD code = GetLastError();  // before anything else can reset it
    *error = windows_load_error(code, code == 126 || code == 1114 ? vc_runtime_now() : VcRuntime{});
  }
  return reinterpret_cast<void *>(h);
#else
  void *h = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
  if (!h && error) {
    const char *e = dlerror();
    *error = e ? e : "dlopen failed";
  }
  return h;
#endif
}

void *symbol(void *lib, const char *name) {
#if defined(_WIN32)
  return reinterpret_cast<void *>(GetProcAddress(reinterpret_cast<HMODULE>(lib), name));
#else
  return dlsym(lib, name);
#endif
}

void close_library(void *lib) {
#if defined(_WIN32)
  FreeLibrary(reinterpret_cast<HMODULE>(lib));
#else
  dlclose(lib);
#endif
}

std::string replace_all(std::string s, const std::string &from, const std::string &to) {
  if (from.empty()) return s;
  for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
  return s;
}

// Whether `dir` (a folder holding a runtime's files directly: a pip package's) has a file for
// every one of the row's `files` globs, their `strip` prefix taken off and the version token
// read as the folder's own (`here`).
bool holds_all_files(const fs::path &dir, const ComponentFile &row, const std::string &token, const std::string &here) {
  std::vector<std::string> names;
  std::error_code ec;
  for (const auto &e : fs::directory_iterator(dir, ec))
    if (e.is_regular_file(ec)) names.push_back(u8::str(e.path().filename()));
  for (const auto &glob : row.files) {
    std::string g = glob;
    if (!row.strip.empty() && g.rfind(row.strip, 0) == 0) g = g.substr(row.strip.size());
    g = replace_all(g, token, here);
    if (std::none_of(names.begin(), names.end(), [&](const std::string &n) { return glob_match(g, n); })) return false;
  }
  return true;
}

// RECORD's hash form of a hex SHA-256: "sha256=" + urlsafe base64 without padding (PEP 376/627).
std::string record_hash(const std::string &hex) {
  static const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  std::vector<uint8_t> bytes;
  for (size_t i = 0; i + 1 < hex.size(); i += 2) bytes.push_back(static_cast<uint8_t>(std::stoi(hex.substr(i, 2), nullptr, 16)));
  std::string out = "sha256=";
  for (size_t i = 0; i < bytes.size(); i += 3) {
    const uint32_t n = (uint32_t(bytes[i]) << 16) | (i + 1 < bytes.size() ? uint32_t(bytes[i + 1]) << 8 : 0) |
                       (i + 2 < bytes.size() ? uint32_t(bytes[i + 2]) : 0);
    out += kB64[(n >> 18) & 63];
    out += kB64[(n >> 12) & 63];
    if (i + 1 < bytes.size()) out += kB64[(n >> 6) & 63];
    if (i + 2 < bytes.size()) out += kB64[n & 63];
  }
  return out;
}

}  // namespace

// The pip distribution whose files a library in a pip folder is: the *.dist-info (of the
// site-packages folder up to three levels above it) whose RECORD lists the library's path with
// the hash of the file there now, its name as the wheel names it ("onnxruntime_gpu"); "" when
// no RECORD says (no dist-info, no hash, a file changed since). Two ONNX Runtime wheels share the
// folder onnxruntime/capi: one installed over the other leaves the first one's provider libraries
// beside the second's core library, which decides the build (its providers, the reference's
// get_available_providers). The file's hash is computed once per path, size and time.
std::string canonical_distribution_name(const std::string &name) {
  // PEP 503 / packaging.utils.canonicalize_name, with '_' as the one separator (dist-info and
  // wheel file names escape '-' to '_'): lower case, every run of '-', '_', '.' one '_'
  std::string out;
  bool sep = false;
  for (char ch : name) {
    if (ch == '-' || ch == '_' || ch == '.') {
      sep = true;
      continue;
    }
    if (sep && !out.empty()) out += '_';
    sep = false;
    out += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return out;
}

std::string pip_distribution_of(const std::string &library, std::string *version, const std::string &prefix,
                                std::vector<std::string> *replaced) {
  if (replaced) replaced->clear();
  std::error_code ec;
  const fs::path lib = u8::path(library);
  const auto size = fs::file_size(lib, ec);
  if (ec) return "";
  const int64_t mtime = static_cast<int64_t>(fs::last_write_time(lib, ec).time_since_epoch().count());
  if (ec) return "";
  // The file's hash, once per path, size and time (20-30 MB for an ONNX Runtime core library).
  static std::mutex mutex;
  static std::map<std::string, std::tuple<uint64_t, int64_t, std::string>> hashes;
  std::string hash;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (auto it = hashes.find(library);
        it != hashes.end() && std::get<0>(it->second) == size && std::get<1>(it->second) == mtime)
      hash = std::get<2>(it->second);
  }
  const std::string want = canonical_distribution_name(prefix);
  fs::path root = lib.parent_path();
  for (int up = 0; up < 3; up++) {
    root = root.parent_path();
    if (root.empty()) break;
    std::string rel = u8::str(fs::relative(lib, root, ec));
    if (ec || rel.empty()) continue;
    std::replace(rel.begin(), rel.end(), '\\', '/');  // RECORD's paths use '/'
    std::string owner, owner_version;
    std::vector<std::string> others;  // the RECORDs here that list the file with another hash
    for (const auto &d : fs::directory_iterator(root, ec)) {
      const std::string name = u8::str(d.path().filename());
      if (name.size() < 11 || name.compare(name.size() - 10, 10, ".dist-info") != 0) continue;
      const size_t dash = name.find('-');
      const std::string dist = canonical_distribution_name(name.substr(0, dash));
      // only the distributions named like the prefix ("onnxruntime*"): a site-packages folder
      // holds hundreds of RECORDs, none of the others can own the file
      if (dist.rfind(want, 0) != 0) continue;
      std::ifstream record(d.path() / "RECORD");
      std::string line;
      while (std::getline(record, line)) {
        // A path with a comma is quoted in RECORD and does not match: no owner, the files rule
        // decides (fails open; ONNX Runtime's paths have none).
        if (line.rfind(rel + ",", 0) != 0) continue;
        if (hash.empty()) {
          try {
            hash = record_hash(sha256_file(library));
          } catch (...) {
            return "";
          }
          std::lock_guard<std::mutex> lock(mutex);
          hashes[library] = {size, mtime, hash};
        }
        const size_t c1 = line.find(',');
        const size_t c2 = line.find(',', c1 + 1);
        if (line.substr(c1 + 1, c2 == std::string::npos ? std::string::npos : c2 - c1 - 1) == hash) {
          // "onnxruntime_gpu-1.26.0.dist-info" -> "onnxruntime_gpu", version "1.26.0"
          if (owner.empty()) {
            owner = dist;
            owner_version = dash == std::string::npos ? "" : name.substr(dash + 1, name.size() - 10 - dash - 1);
          }
        } else {
          others.push_back(dist);  // this RECORD lists the file with another hash: not its owner
        }
        break;
      }
    }
    if (!owner.empty()) {
      if (version) *version = owner_version;
      if (replaced) {
        for (const auto &o : others)
          if (o != owner && std::find(replaced->begin(), replaced->end(), o) == replaced->end()) replaced->push_back(o);
        std::sort(replaced->begin(), replaced->end());
      }
      return owner;
    }
  }
  return "";
}

namespace {

// The distribution a component's pip wheel is ("onnxruntime_gpu"): its URL's file name up to the
// first '-' (a wheel's name); "" without a URL.
std::string wheel_distribution(const ComponentFile &row) {
  const std::string file = row.url.substr(row.url.rfind('/') + 1);
  if (file.size() < 5 || file.compare(file.size() - 4, 4, ".whl") != 0) return "";
  return canonical_distribution_name(file.substr(0, file.find('-')));
}

std::string last_error_message(json *details) {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  size_t needed = 0;
  if (details && depz_last_error_details(nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT && needed > 0) {
    std::string d(needed, '\0');
    if (depz_last_error_details(d.data(), d.size(), &needed) == DEPZ_OK) {
      d.resize(needed > 0 ? needed - 1 : 0);
      *details = json::parse(d, nullptr, false);
      if (details->is_discarded() || !details->is_object()) *details = json::object();
    }
  }
  return e.message;
}

}  // namespace

// The version a runtime's file names, read without loading it: its ELF version
// definition, or the text after the manifest's marker; "" when neither says.
std::string file_version(const Component &c, const std::string &library) {
  if (!c.version_definition.empty()) return elf_version_with_prefix(library, c.version_definition);
  if (!c.version_marker.empty()) return version_after_marker(library, c.version_marker);
  if (!c.version_symbol.empty()) return elf_symbol_version(library, c.version_symbol);
  return "";
}

std::string sdk_plugin_dir() {
#if defined(_WIN32)
  HMODULE self = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&sdk_plugin_dir), &self))
    return "";
  wchar_t buf[MAX_PATH];
  const DWORD n = GetModuleFileNameW(self, buf, MAX_PATH);
  return u8::str(fs::path(std::wstring(buf, n)).parent_path() / "depz-engines");
#else
  Dl_info info{};
  if (dladdr(reinterpret_cast<void *>(&sdk_plugin_dir), &info) == 0 || info.dli_fname == nullptr) return "";
  return u8::str(fs::absolute(u8::path(info.dli_fname)).parent_path() / "depz-engines");
#endif
}

namespace {
bool is_android(const std::string &platform) { return platform.rfind("android-", 0) == 0; }
std::string parent_dir(const std::string &dir) { return dir.empty() ? "" : u8::str(u8::path(dir).parent_path()); }
}  // namespace

std::vector<std::string> default_plugin_dirs(const std::string &platform, const std::string &plugin_dir) {
  std::vector<std::string> dirs{plugin_dir};
  if (is_android(platform) && !parent_dir(plugin_dir).empty()) dirs.push_back(parent_dir(plugin_dir));
  return dirs;
}

std::vector<std::string> default_app_lib_dirs(const std::string &platform, const std::string &plugin_dir) {
  if (!is_android(platform) || parent_dir(plugin_dir).empty()) return {};
  return {parent_dir(plugin_dir)};
}

Loader::Loader(LoaderConfig cfg) : cfg_(std::move(cfg)), m_(cfg_.manifest ? *cfg_.manifest : Manifest::builtin()) {
  platform_ = cfg_.platform.empty() ? host_platform() : cfg_.platform;
  if (cfg_.sdk_plugin_dirs.empty()) cfg_.sdk_plugin_dirs = default_plugin_dirs(platform_, sdk_plugin_dir());
  if (!cfg_.app_lib_dirs_set) cfg_.app_lib_dirs = default_app_lib_dirs(platform_, sdk_plugin_dir());
  if (!cfg_.privileged) cfg_.privileged = process_is_privileged;
  if (!cfg_.getenv) cfg_.getenv = [](const char *n) -> const char * { return u8::getenv(n); };
  if (!cfg_.shared_dir_set) cfg_.shared_dir = shared_engines_dir();
}

Loader &Loader::process() {
  static Loader *l = new Loader(LoaderConfig{});  // never destroyed: the plugins stay loaded
  return *l;
}

void Loader::add_search_path(const std::string &dir) {
  if (dir.empty()) throw EngineError(DEPZ_E_INVALID_ARGUMENT, "an empty search path");
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  added_.push_back(u8::str(fs::absolute(u8::path(dir)).lexically_normal()));
}

std::vector<std::string> Loader::search_dirs() const {
  std::vector<std::string> dirs;
  {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    dirs = added_;
  }
  if (!cfg_.privileged()) {
    if (const char *env = cfg_.getenv("DEPZ_ENGINE_PATH"); env && *env)
      for (const auto &d : split_list(env, kPathSep)) dirs.push_back(u8::str(fs::absolute(u8::path(d)).lexically_normal()));
  }
  for (const auto &d : cfg_.app_lib_dirs)
    if (!d.empty()) dirs.push_back(d);
  if (!cfg_.shared_dir.empty()) dirs.push_back(cfg_.shared_dir);
  return dirs;
}

std::vector<std::string> Loader::engines() const {
#if defined(__aarch64__) || defined(_M_ARM64) || defined(__arm__)
  const auto &order = m_.order_arm;
#else
  const auto &order = m_.order;
#endif
  std::vector<std::string> out;
  for (const auto &slug : order)
    if (m_.pack_of_engine(slug) || m_.unpacked_reason(slug)) out.push_back(slug);
  for (const auto &p : m_.packs)  // an engine of a pack that the order does not name: after it
    for (const auto &e : p.engines)
      if (std::find(out.begin(), out.end(), e) == out.end()) out.push_back(e);
  for (const auto &[e, why] : m_.unpacked)  // and one left out that it does not name (onnx-azure)
    if (std::find(out.begin(), out.end(), e) == out.end()) out.push_back(e);
  return out;
}

ComponentLocation Loader::find_component(const Component &c) const {
  const ComponentFile *pf = c.for_platform(platform_);
  auto rank = [&](const ComponentLocation &l) {  // pinned > in range (newer first) > above max_tested
    if (l.pinned) return 3;
    return l.untested ? 1 : 2;
  };
  ComponentLocation refused;
  auto accept = [&](ComponentLocation &l) {
    if (l.version.empty()) return false;
    if (compare_versions(l.version, c.min_for(pf)) < 0 || (!c.below_for(pf).empty() && compare_versions(l.version, c.below_for(pf)) >= 0)) {
      if (refused.refused_version.empty()) {
        refused.refused_version = l.version;
        refused.refused_library = l.library;
      }
      return false;
    }
    l.pinned = l.version == c.version_of(pf);
    l.untested = compare_versions(l.version, c.max_tested) > 0 || (pf && pf->untested);
    return true;
  };
  // A single file the process names (DEPZ_RKNN_RUNTIME): that one, or nothing (the reference's rule).
  if (const std::string file = override_file(c); !file.empty()) {
    ComponentLocation l;
    std::error_code ec;
    if (!fs::is_regular_file(u8::path(file), ec)) return l;
    l.library = u8::str(fs::absolute(u8::path(file)).lexically_normal());
    l.version = file_version(c, l.library);
    if (!accept(l)) return refused;
    l.dir = u8::str(u8::path(l.library).parent_path());
    l.preload = {l.library};
    return l;
  }
  if (pf && pf->bundled()) {
    // Shipped inside the SDK package: <plugins>/<name>-<version>/, beside our plugins, and
    // nowhere else (no engines directory, no search path; the pinned version is the file's).
    ComponentLocation missing;
    for (const auto &plugins : cfg_.sdk_plugin_dirs) {
      std::error_code ec;
      const fs::path d = u8::path(plugins) / c.bundled_dir(*pf);
      ComponentLocation l;
      l.dir = u8::str(d);
      l.library = u8::str(d / pf->library);
      bool complete = fs::is_regular_file(u8::path(l.library), ec);
      for (const auto &p : pf->preload) {
        const fs::path pp = d / p;
        complete = complete && fs::is_regular_file(pp, ec);
        l.preload.push_back(u8::str(pp));
      }
      if (!complete) {
        if (missing.bundled_missing.empty()) missing.bundled_missing = l.library;
        continue;
      }
      l.version = c.version_of(pf);
      if (accept(l)) return l;
    }
    return missing;
  }
  // The operating system's runtime (JetPack's TensorRT): its system_paths only, below.
  const bool system_only = pf != nullptr && pf->system();
  // The token by which the version appears in the files' names.
  const std::string token = c.version_tag.empty() ? c.version_of(pf) : c.version_tag;
  for (const auto &dir : system_only ? std::vector<std::string>{} : search_dirs()) {
    std::vector<ComponentLocation> found;
    std::error_code ec;
    // (a) <dir>/_runtimes/<name>-<version>-<hash>/ with its record
    const fs::path runtimes = u8::path(dir) / "_runtimes";
    if (fs::is_directory(runtimes, ec)) {
      for (const auto &e : fs::directory_iterator(runtimes, ec)) {
        const std::string n = u8::str(e.path().filename());
        if (n.rfind(c.name + "-", 0) != 0 || !e.is_directory(ec)) continue;
        std::ifstream in(e.path() / kComponentRecord);
        if (!in) continue;
        const json rec = json::parse(in, nullptr, false);
        if (rec.is_discarded() || rec.value("name", "") != c.name || rec.value("platform", "") != platform_) continue;
        ComponentLocation l;
        l.dir = u8::str(e.path());
        l.library = u8::str(e.path() / rec.value("library", ""));
        if (!fs::is_regular_file(u8::path(l.library), ec)) continue;
        bool complete = true;
        for (const auto &p : rec.value("preload", json::array())) {
          const fs::path pp = e.path() / p.get<std::string>();
          complete = complete && fs::is_regular_file(pp, ec);
          l.preload.push_back(u8::str(pp));
        }
        if (!complete) continue;
        l.version = file_version(c, l.library);
        if (const std::string vf = rec.value("version_file", ""); l.version.empty() && !vf.empty())
          l.version = embedded_build_version(u8::str(e.path() / vf));
        if (l.version.empty()) l.version = rec.value("version", "");
        if (accept(l)) found.push_back(l);
      }
    }
    // (b) the runtime's files directly in <dir> (a pip package's library folder)
    if (pf && !pf->library.empty() && fs::is_directory(u8::path(dir), ec)) {
      const std::string pattern = replace_all(pf->library, token, "*");
      const size_t star = pattern.find('*');
      for (const auto &e : fs::directory_iterator(u8::path(dir), ec)) {
        const std::string n = u8::str(e.path().filename());
        if (!glob_match(pattern, n) || !e.is_regular_file(ec)) continue;
        // What the '*' stands for in this folder ("1.26.0", "2621"); the pattern has one.
        const std::string here = star == std::string::npos ? token : n.substr(star, n.size() - (pattern.size() - 1));
        ComponentLocation l;
        l.dir = dir;
        l.library = u8::str(e.path());
        l.version = file_version(c, l.library);
        if (l.version.empty() && !pf->version_file.empty())
          l.version = embedded_build_version(u8::str(u8::path(dir) / replace_all(pf->version_file, token, here)));
        // A pip wheel's library whose bytes do not say (a Mach-O dylib, a DLL): the version of the
        // wheel whose RECORD has it (onnxruntime-1.23.2.dist-info), never the pinned one assumed.
        if (l.version.empty() && !c.ort_flavour.empty()) {
          std::string pip_version;
          if (!pip_distribution_of(l.library, &pip_version, "onnxruntime").empty()) l.version = pip_version;
        }
        // A file named as the pinned one holds it - unless its version is in its bytes and they
        // say nothing (a marker; an ELF symbol: libnvinfer.so.10 names only the major, a folder
        // of another TensorRT 10).
        if (l.version.empty() && n == pf->library && c.version_marker.empty() &&
            (c.version_symbol.empty() || !is_elf_file(l.library)))
          l.version = c.version_of(pf);
        if (!accept(l)) continue;
        bool complete = true;
        for (const auto &p : pf->preload) {
          const fs::path pp = u8::path(dir) / replace_all(p, token, here);
          complete = complete && fs::is_regular_file(pp, ec);
          l.preload.push_back(u8::str(pp));
        }
        // An ONNX Runtime build is the one whose files are all here: every build's wheel holds
        // libonnxruntime, only the CUDA builds' their provider libraries (the reference asks
        // ONNX Runtime for its providers; a CPU wheel's folder is not the CUDA build).
        if (complete && !c.ort_flavour.empty()) complete = holds_all_files(u8::path(dir), *pf, token, here);
        // ... and whose core library is that build's: the wheel whose RECORD has its hash (a CPU
        // wheel installed over a GPU one leaves the GPU one's provider libraries beside the CPU
        // core library, which has no CUDA provider). No RECORD saying: the files decide.
        if (complete && !c.ort_flavour.empty()) {
          const std::string owner = pip_distribution_of(l.library, nullptr, "onnxruntime"), wheel = wheel_distribution(*pf);
          if (!owner.empty() && !wheel.empty() && owner != wheel) complete = false;
        }
        if (complete) found.push_back(l);
      }
    }
    if (!found.empty()) {
      std::sort(found.begin(), found.end(), [&](const ComponentLocation &a, const ComponentLocation &b) {
        if (rank(a) != rank(b)) return rank(a) > rank(b);
        return compare_versions(a.version, b.version) > 0;
      });
      return found.front();
    }
  }
  // (c) the system, last, for a runtime that is a system library (the board image's librknnrt):
  // the manifest's absolute paths, in order; the first in range.
  if (pf)
    for (const auto &path : pf->system_paths) {
      std::error_code ec;
      if (!fs::is_regular_file(u8::path(path), ec)) continue;
      ComponentLocation l;
      l.library = path;
      l.dir = u8::str(u8::path(path).parent_path());
      l.version = file_version(c, path);
      if (!accept(l)) continue;
      // The row's preload files beside it, in order (TensorRT: libnvinfer, its plugins, the
      // ONNX parser); a row that names none: the library alone (librknnrt).
      bool complete = true;
      for (const auto &p : pf->preload) {
        const fs::path pp = u8::path(l.dir) / p;
        complete = complete && fs::is_regular_file(pp, ec);
        l.preload.push_back(u8::str(pp));
      }
      if (pf->preload.empty()) l.preload = {path};
      if (!complete) continue;
      return l;
    }
  return refused;
}

std::string Loader::override_file(const Component &c) const {
  if (c.override_env.empty() || cfg_.privileged()) return "";
  const char *v = cfg_.getenv(c.override_env.c_str());
  return v && *v ? std::string(v) : std::string();
}

Loader::Plugin &Loader::plugin_locked(const std::string &kind) {
  Plugin &p = plugins_[kind];
  if (p.looked) return p;
  p.looked = true;
  const std::string file = plugin_file_name(kind);
  json refused = json::array();
  std::vector<std::string> dirs = cfg_.sdk_plugin_dirs;  // ours first: a valid one of ours wins
  dirs.insert(dirs.end(), cfg_.extra_plugin_dirs.begin(), cfg_.extra_plugin_dirs.end());
  for (const auto &dir : dirs) {
    if (dir.empty()) continue;
    const fs::path path = u8::path(dir) / file;
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) continue;
    std::string err;
    void *h = open_library(u8::str(path), &err);
    if (!h) {
      refused.push_back({{"path", u8::str(path)}, {"loader_error", err}});
      continue;
    }
    const auto *abi = static_cast<const int32_t *>(symbol(h, "depz_engine_plugin_abi"));
    const auto *sdk = static_cast<const char *>(symbol(h, "depz_engine_plugin_sdk_version"));
    void *init = symbol(h, "depz_engine_plugin_init");
    void *eng = symbol(h, "depz_engine_plugin_engine");
    json r = {{"path", u8::str(path)},
              {"plugin_abi", abi ? json(*abi) : json(nullptr)},
              {"wanted_plugin_abi", DEPZ_ENGINE_PLUGIN_ABI},
              {"sdk_version", sdk ? json(std::string(sdk)) : json(nullptr)},
              {"wanted_sdk_version", DEPZ_VERSION_STRING}};
    if (!abi || !sdk || !init || !eng || *abi != DEPZ_ENGINE_PLUGIN_ABI || std::string(sdk) != DEPZ_VERSION_STRING) {
      close_library(h);
      refused.push_back(r);
      continue;
    }
    p.valid = true;
    p.path = u8::str(path);
    p.handle = h;
    p.init = init;
    p.engine = eng;
    p.host_check = symbol(h, "depz_engine_plugin_host_check");
    p.take_warning = symbol(h, "depz_engine_plugin_take_warning");
    if (!refused.empty()) p.details["refused_plugins"] = refused;
    return p;
  }
  if (refused.empty()) {
    p.reason = "the " + kind + " engine plugin is not part of this SDK build";
    p.details = {{"plugin", file}, {"searched", dirs}};
    // Android: an APK that keeps its native libraries inside itself (uncompressed, the default
    // since Android 6) has no folder of them to search: the libraries are paths in the APK.
    for (const auto &d : dirs)
      if (d.find(".apk!/") != std::string::npos) {
        p.details["hint"] =
            "the app keeps its native libraries inside the APK; the engines need them installed as files: "
            "packaging.jniLibs.useLegacyPackaging = true in the app's build.gradle";
        break;
      }
  } else {
    p.reason = "the " + kind + " engine plugin does not match this SDK";
    p.details = {{"plugin", file}, {"refused_plugins", refused}};
  }
  return p;
}

std::string Loader::plugin_file_locked(const std::string &kind, std::string *why, json *details) const {
  const std::string file = plugin_file_name(kind);
  std::vector<std::string> dirs = cfg_.sdk_plugin_dirs;
  dirs.insert(dirs.end(), cfg_.extra_plugin_dirs.begin(), cfg_.extra_plugin_dirs.end());
  for (const auto &dir : dirs) {
    if (dir.empty()) continue;
    const fs::path path = u8::path(dir) / file;
    std::error_code ec;
    if (fs::is_regular_file(path, ec)) return u8::str(path);
  }
  if (why) *why = "the " + kind + " engine plugin is not part of this SDK build";
  if (details) *details = {{"plugin", file}, {"searched", dirs}};
  return "";
}

std::vector<OrtCandidate> Loader::installed_orts_locked() const {
  std::vector<OrtCandidate> out;
  for (const auto &c : m_.components) {
    if (c.ort_flavour.empty()) continue;
    if (!loaded_.count(c.name) && find_component(c).dir.empty()) continue;
    out.push_back({c.name, c.flavour_rank, c.serves_on(c.for_platform(platform_))});
  }
  return out;
}

std::string Loader::runtime_version_of_locked(const std::string &component) const {
  if (auto it = loaded_.find(component); it != loaded_.end()) return it->second.version;
  return find_component(*m_.component(component)).version;
}

EngineState Loader::describe_locked(const std::string &slug, const Pack *&pack, const Component *&comp,
                                    ComponentLocation &loc, std::vector<Dependency> *deps) {
  const std::vector<const Pack *> packs = m_.packs_of_engine(slug);
  if (packs.empty()) {
    EngineState s;
    s.slug = slug;
    s.reason = "not an engine of the SDK's packs";
    pack = nullptr;
    comp = nullptr;
    if (const std::string *why = m_.unpacked_reason(slug)) {
      // Left out on purpose (native_unpacked): the contract's reason; installed when its
      // runtime is (an ONNX Runtime, as the reference's describe_engines says).
      s.kind = slug.substr(0, slug.find('-'));
      s.reason = *why;
      s.details = {{"engine", slug}, {"native_unpacked", true}};
      if (s.kind == "onnx") {
        const std::vector<OrtCandidate> orts = installed_orts_locked();
        if (!orts.empty()) {
          const auto best = std::max_element(orts.begin(), orts.end(),
                                             [](const OrtCandidate &a, const OrtCandidate &b) { return a.rank < b.rank; });
          const std::string runtime = ort_loaded_.empty() ? best->component : ort_loaded_;
          s.installed = true;
          s.runtime_version = runtime_version_form(runtime_version_of_locked(runtime));
        }
      }
    }
    return s;
  }
  // Several packs may serve an engine (cuda12: the CUDA libraries of the system; cuda12-bundled:
  // its own): the installed one carrying the most components wins; none installed, the reason
  // names the one carrying the most (the self-contained one), the others in the details.
  std::vector<const Pack *> order(packs);
  // Packs with a runtime for this platform first (the tensorrt11 pack is JetPack 7.2.2's only: on
  // another host the reason is the pack it could install), then the one carrying the most.
  auto here = [&](const Pack *p) {
    for (const auto &cn : p->components)
      if (const Component *c = m_.component(cn); c == nullptr || c->for_platform(platform_) == nullptr) return false;
    return true;
  };
  std::stable_sort(order.begin(), order.end(), [&](const Pack *a, const Pack *b) {
    if (here(a) != here(b)) return here(a);
    return a->components.size() > b->components.size();
  });
  EngineState first;
  const Pack *first_pack = nullptr;
  for (const Pack *candidate : order) {
    const Component *c = nullptr;
    ComponentLocation l;
    std::vector<Dependency> d;
    EngineState s = describe_pack_locked(slug, candidate, c, l, d);
    if (s.installed || order.size() == 1) {
      pack = candidate, comp = c, loc = l;
      if (deps) *deps = std::move(d);
      return s;
    }
    if (!first_pack) first = s, first_pack = candidate;
  }
  json names = json::array();
  for (const Pack *p : order) names.push_back(p->name);
  first.details["packs"] = names;
  pack = first_pack;
  comp = nullptr;
  return first;
}

EngineState Loader::describe_pack_locked(const std::string &slug, const Pack *pack, const Component *&comp,
                                         ComponentLocation &loc, std::vector<Dependency> &deps) {
  EngineState s;
  s.slug = slug;
  comp = nullptr;
  s.kind = pack->plugin;
  s.pack = pack->name;
  s.details = {{"engine", slug}, {"pack", pack->name}};
  Plugin *loaded_plugin = nullptr;  // the plugin, when describe may load it (not one linked to its runtime)
  if (pack->plugin_links_runtime && !plugins_[pack->plugin_file()].looked) {
    // A plugin linked to its runtime (C++ API) is loaded only once the runtime is
    // preloaded (probe): here its file is looked for, nothing is loaded.
    std::string why;
    json d;
    if (plugin_file_locked(pack->plugin_file(), &why, &d).empty()) {
      s.reason = why;
      s.details.update(d);
      return s;
    }
  } else {
    loaded_plugin = &plugin_locked(pack->plugin_file());
    s.details.update(loaded_plugin->details);  // a valid plugin: the refused ones it was chosen over, if any
    if (!loaded_plugin->valid) {
      s.reason = loaded_plugin->reason;
      return s;
    }
  }
  // The components: an ONNX Runtime flavour is chosen once per process; any other must be there.
  for (const auto &cn : pack->components) {
    const Component *c = m_.component(cn);
    if (!c->ort_flavour.empty()) {
      std::string why;
      const std::string chosen = resolve_ort_flavour(installed_orts_locked(), ort_loaded_, slug, &why);
      if (chosen.empty()) {
        // A pack whose ONNX Runtime build has no file for this platform (the CUDA builds on
        // linux-aarch64, a Jetson) says so first: that, not the build another engine loaded,
        // is why its engine cannot run here (the reference: ONNX Runtime does not offer it).
        if (const ComponentFile *row = c->for_platform(platform_); why.empty() && row != nullptr && row->bundled()) {
          s.reason = "the " + pack->name + " engine's runtime comes with this SDK, but its file is missing: reinstall the SDK";
          s.details["component"] = cn;
          s.details["bundled"] = find_component(*c).bundled_missing;
        } else if (c->for_platform(platform_) == nullptr) {
          s.reason = "the " + pack->name + " engine pack does not exist for " + platform_;
          s.details["component"] = cn;
          s.details["platform"] = platform_;
          json have = json::array();
          for (const auto &[p, f] : c->platforms) have.push_back(p);
          s.details["platforms"] = have;
        } else if (const ComponentLocation found = find_component(*c);
                   why.empty() && found.dir.empty() && !found.refused_version.empty()) {
          // An ONNX Runtime is installed, of a version outside what the SDK accepts: say which.
          const std::string &min = c->min_for(c->for_platform(platform_));
          const bool older = compare_versions(found.refused_version, min) < 0;
          s.reason = "ONNX Runtime " + found.refused_version + " is " +
                     (older ? "older than this SDK supports (" + min + " or newer)"
                            : "newer than this SDK supports (below " + c->below + ")") +
                     ": pip install -U \"onnxruntime>=" + min + "\" or depz engines install " + pack->name;
          s.installed = true;
          s.runtime_version = runtime_version_form(found.refused_version);
          s.details["component"] = cn;
          s.details["found_version"] = found.refused_version;
          s.details["library"] = found.refused_library;
          s.details["accepted"] = {{"min", min}, {"below", c->below}};
          s.details["install"] = "depz engines install " + pack->name;
        } else if (const auto &offered_here = c->serves_on(c->for_platform(platform_));
                   why.empty() && std::find(offered_here.begin(), offered_here.end(), slug) == offered_here.end()) {
          // No ONNX Runtime installed, and this pack's build for this platform would not offer
          // the engine either (onnx-coreml off macOS): installing the pack would not help. The
          // reference's words for an engine whose runtime is not installed, no install hint.
          s.reason = "ONNX Runtime is not installed";
          s.details["component"] = cn;
          s.details["offered_here"] = false;
        } else if (why.empty()) {
          s.reason = "engine pack not installed: depz engines install " + pack->name;
          s.details["component"] = cn;
          s.details["install"] = "depz engines install " + pack->name;
          s.details["searched"] = search_dirs();
        } else if (why == ort_does_not_offer(slug)) {
          // ONNX Runtime is installed, its build here has no provider for the engine (the
          // reference: installed, not available; its providers lack it). A pip folder whose
          // build replaced another's files (onnxruntime-directml over onnxruntime-gpu): the
          // reason names both, as the reference does.
          s.installed = true;
          s.details["component"] = cn;
          const std::vector<OrtCandidate> orts = installed_orts_locked();
          const auto best = std::max_element(orts.begin(), orts.end(),
                                             [](const OrtCandidate &a, const OrtCandidate &b) { return a.rank < b.rank; });
          const std::string runtime = ort_loaded_.empty() ? best->component : ort_loaded_;
          s.reason = why + ort_replaced_note(find_component(*m_.component(runtime)).library);
          s.details["runtime"] = runtime;
          s.runtime_version = runtime_version_form(runtime_version_of_locked(runtime));
          // This pack's own build would offer it here: how to get it.
          const auto &offers = c->serves_on(c->for_platform(platform_));
          if (std::find(offers.begin(), offers.end(), slug) != offers.end())
            s.details["install"] = "depz engines install " + pack->name;
        } else {
          s.reason = why;
          s.details["loaded_runtime"] = ort_loaded_;
        }
        return s;
      }
      c = m_.component(chosen);
    }
    ComponentLocation l;
    if (auto it = loaded_.find(c->name); it != loaded_.end()) {
      l = find_component(*c);
      if (l.dir != it->second.dir) {  // what is loaded stays the process's
        l = ComponentLocation{};
        l.dir = it->second.dir;
        l.version = it->second.version;
      }
    } else {
      l = find_component(*c);
    }
    if (l.dir.empty() && !c->for_platform(platform_)) {
      s.reason = "the " + pack->name + " pack has no runtime for this platform (" + platform_ + ")";
      s.details["component"] = c->name;
      s.details["platform"] = platform_;
      json offered = json::array();
      for (const auto &kv : c->platforms) offered.push_back(kv.first);
      s.details["platforms"] = offered;
      return s;
    }
    const ComponentFile *row = c->for_platform(platform_);
    const std::string &min = c->min_for(row);
    if (l.dir.empty() && !l.refused_version.empty()) {
      s.reason = "the installed " + c->name + " " + l.refused_version + " is not a version this SDK accepts (from " +
                 min + (c->below_for(row).empty() ? std::string(")") : ", below " + c->below_for(row) + ")") +
                 (row != nullptr && row->system() ? std::string(": update ") + (row->system_package.empty() ? "the system's" : row->system_package)
                                                  : ": depz engines install " + pack->name);
      s.details["component"] = c->name;
      s.details["found_version"] = l.refused_version;
      s.details["library"] = l.refused_library;
      s.details["accepted"] = {{"min", min}, {"below", c->below_for(row)}};
      if (!c->below_reason.empty()) s.details["below_reason"] = c->below_reason;
      s.details["install"] = "depz engines install " + pack->name;
      return s;
    }
    if (l.dir.empty() && !l.bundled_missing.empty()) {
      s.reason = "the " + pack->name + " engine's runtime comes with this SDK, but its file is missing: reinstall the SDK";
      s.details["component"] = c->name;
      s.details["bundled"] = l.bundled_missing;
      return s;
    }
    if (l.dir.empty() && row != nullptr && row->system()) {
      // The operating system's runtime (JetPack's TensorRT), not on this system.
      s.reason = "the " + pack->name + " engine's runtime comes with " +
                 (row->system_package.empty() ? std::string("the system") : row->system_package) + ", not found here";
      s.details["component"] = c->name;
      s.details["looked_in"] = row->system_paths;
      // Another major of the same library here (JetPack 7.2.2's TensorRT 11 where this row
      // looks for 10): the system is not missing its runtime, this pack's line is not its
      // own - say which pack's it is.
      for (const auto &other : m_.packs) {
        if (&other == pack || other.plugin != pack->plugin) continue;
        for (const auto &ocn : other.components) {
          const Component *oc = m_.component(ocn);
          const ComponentFile *orow = oc ? oc->for_platform(platform_) : nullptr;
          if (orow == nullptr || !orow->system() || oc->kind != c->kind) continue;
          // the other pack's runtime as its own row accepts it (its version bounds: JetPack 7.2's
          // TensorRT 10.16 is tensorrt13's, not tensorrt12's)
          const ComponentLocation other_loc = find_component(*oc);
          if (other_loc.dir.empty()) continue;
          for (const auto &p : orow->system_paths) {
            std::error_code ec;
            if (std::find(row->system_paths.begin(), row->system_paths.end(), p) != row->system_paths.end() ||
                !fs::is_regular_file(u8::path(p), ec))
              continue;
            s.reason = "the " + pack->name + " engine's runtime comes with " +
                       (row->system_package.empty() ? std::string("the system") : row->system_package) + "; this system has " +
                       u8::str(u8::path(p).filename()) + " instead, the runtime of the " + other.name + " pack";
            s.details["other_runtime"] = p;
            s.details["other_pack"] = other.name;
            return s;
          }
        }
      }
      return s;
    }
    if (l.dir.empty()) {
      s.reason = "engine pack not installed: depz engines install " + pack->name;
      s.details["component"] = c->name;
      s.details["install"] = "depz engines install " + pack->name;
      s.details["searched"] = search_dirs();
      return s;
    }
    if (c->kind == pack->plugin) {
      comp = c;
      loc = l;
      s.runtime_version = runtime_version_form(l.version);
      s.untested = l.untested;
    } else {
      deps.push_back({c, l});  // a library the runtime needs (CUDA, cuDNN): preloaded first
    }
  }
  s.installed = comp != nullptr;
  if (!s.installed) {
    s.reason = "the pack names no runtime of its engine kind";
    return s;
  }
  // An engine that needs a newer runtime than the one found (engines.json engine_runtime_min:
  // onnx-coreml below ONNX Runtime 1.24 runs part of a model on the CPU), the reference's words.
  if (const auto need = m_.runtime_min.find(engine_base_slug(slug));
      need != m_.runtime_min.end() && !loc.version.empty() && compare_versions(loc.version, need->second.version) < 0) {
    s.reason = std::string(comp->kind == "onnx" ? "ONNX Runtime " : comp->kind + " ") + loc.version + " " + need->second.reason;
    s.details["found_version"] = loc.version;
    s.details["needs"] = need->second.version;
    return s;
  }
  // The plugin's own look at the host, from files only (no runtime, no device).
  if (loaded_plugin != nullptr && loaded_plugin->host_check) {
    char reason[256] = {};
    const auto check = reinterpret_cast<depz_engine_plugin_host_check_fn>(loaded_plugin->host_check);
    if (check(slug.c_str(), reason, sizeof reason) != DEPZ_OK) {
      s.reason = reason[0] ? reason : "this host has no device for the engine";
      s.details["host_check"] = s.reason;
    }
  }
  return s;
}

EngineState Loader::describe(const std::string &slug) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (auto it = probed_.find(slug); it != probed_.end() && it->second.usable == 1) return it->second;
  const Pack *pack;
  const Component *comp;
  ComponentLocation loc;
  EngineState s = describe_locked(slug, pack, comp, loc, nullptr);
  if (auto it = probed_.find(slug); it != probed_.end() && s.installed) {
    s.usable = it->second.usable;
    if (it->second.usable == 0) {
      s.reason = it->second.reason;
      s.details = it->second.details;
    }
  }
  return s;
}

EngineState Loader::probe(const std::string &slug) {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  if (auto it = probed_.find(slug); it != probed_.end()) return it->second;
  const Pack *pack;
  const Component *comp;
  ComponentLocation loc;
  std::vector<Dependency> deps;
  EngineState s = describe_locked(slug, pack, comp, loc, &deps);
  if (!s.installed) {
    s.usable = 0;
    return s;  // not cached: an install later in this process is seen
  }
  if (!s.reason.empty()) {  // the plugin's host check: no device here; the runtime is not loaded for it
    s.usable = 0;
    probed_[slug] = s;
    return s;
  }
  // The libraries the runtime needs (the pack's other components: CUDA, cuDNN), each once per
  // process, by absolute path in the pack's order: the runtime's own loads of them by soname
  // (ONNX Runtime's CUDA provider) then find them loaded. Only here, never when describing.
  std::string dep_error;
  json dep_details;
  for (const auto &[dc, dl] : deps) {
    Loaded &D = loaded_[dc->name];
    if (!D.initialised) {
      D.initialised = true;
      D.dir = dl.dir;
      D.version = dl.version;
      for (const auto &path : dl.preload) {
        std::string err;
        put_folder_on_path(path);  // Windows: its siblings loaded by name are found
        if (!open_library(path, &err)) {  // kept for the process's lifetime
          D.init_error = "the engine's runtime cannot be loaded" + (err.empty() ? std::string() : ": " + err);
          D.init_details = {{"component", dc->name}, {"file", path}, {"loader_error", err}};
          break;
        }
      }
    }
    if (!D.init_error.empty() && dep_error.empty()) dep_error = D.init_error, dep_details = D.init_details;
  }
  if (!dep_error.empty()) {
    s.usable = 0;
    s.reason = dep_error;
    s.details.update(dep_details);
    probed_[slug] = s;
    return s;
  }
  const bool links_runtime = pack->plugin_links_runtime;
  Plugin *plugin = links_runtime ? nullptr : &plugin_locked(pack->plugin_file());
  Loaded &L = loaded_[comp->name];
  if (!L.initialised) {
    L.initialised = true;
    L.dir = loc.dir;
    L.version = loc.version;
    // Preload by absolute path, in the manifest's order: later loads of the same
    // soname (the vendor's own DT_NEEDED) find them loaded.
    for (const auto &path : loc.preload) {
      std::string err;
      put_folder_on_path(path);  // Windows: its siblings loaded by name are found
      if (!open_library(path, &err)) {  // kept for the process's lifetime
        // the loader's own words too: the C struct carries the reason only, not the details
        L.init_error = "the engine's runtime cannot be loaded" + (err.empty() ? std::string() : ": " + err);
        L.init_details = {{"file", path}, {"loader_error", err}};
        break;
      }
    }
    if (L.init_error.empty() && links_runtime) {
      // The runtime is in the process now: the plugin's own reference to it (DT_NEEDED,
      // the same soname) resolves to the preloaded file.
      plugin = &plugin_locked(pack->plugin_file());
      if (!plugin->valid) {
        L.init_error = plugin->reason;
        L.init_details = plugin->details;
      }
    }
    if (L.init_error.empty()) {
      const std::string kind = pack->plugin;
      depz_engine_plugin_host_t host{};
      host.struct_size = sizeof host;
      host.kind = kind.c_str();
      host.runtime_dir = loc.dir.c_str();
      host.runtime_library = loc.library.c_str();
      host.runtime_version = loc.version.c_str();
      host.runtime_min = comp->min_for(comp->for_platform(platform_)).c_str();
      char version[64] = {};
      const auto init = reinterpret_cast<depz_engine_plugin_init_fn>(plugin->init);
      if (init(&host, version, sizeof version) != DEPZ_OK) {
        json d = json::object();
        L.init_error = last_error_message(&d);
        if (L.init_error.empty()) L.init_error = "the engine's runtime cannot be used";
        L.init_details = d;
      } else if (version[0]) {
        L.version = version;
      }
    }
    if (!comp->ort_flavour.empty()) ort_loaded_ = comp->name;  // loaded or not, this is the process's build
  }
  if (L.init_error.empty() && plugin == nullptr) plugin = &plugin_locked(pack->plugin_file());  // initialised earlier
  if (!L.init_error.empty()) {
    s.usable = 0;
    s.reason = L.init_error;
    s.details.update(L.init_details);
  } else {
    depz_engine_vtable_t vt{};
    vt.struct_size = sizeof vt;
    const auto get = reinterpret_cast<depz_engine_plugin_engine_fn>(plugin->engine);
    if (get(slug.c_str(), &vt) != DEPZ_OK || vt.open == nullptr || vt.run == nullptr || vt.close == nullptr) {
      json d = json::object();
      s.usable = 0;
      s.reason = last_error_message(&d);
      if (s.reason.empty()) s.reason = "the engine plugin does not offer this engine";
      s.details.update(d);
    } else {
      auto e = std::make_shared<DepzEngine>();
      e->slug = slug;
      e->kind = pack->plugin;
      const std::string prec = m_.precisions_of(pack->plugin, slug);  // tensorrt-fp16: "fp16"
      e->precisions = prec.empty() ? "fp32" : prec;
      vt.release = nullptr;  // the plugin is never unloaded
      e->vt = vt;
      engines_[slug] = e;
      s.usable = 1;
      s.runtime_version = runtime_version_form(L.version);
      const ComponentFile *row = comp->for_platform(platform_);
      s.untested = compare_versions(L.version, comp->max_tested) > 0 || (row && row->untested);
    }
  }
  probed_[slug] = s;
  return s;
}

std::shared_ptr<DepzEngine> Loader::engine(const std::string &slug) {
  EngineState s = probe(slug);
  if (s.usable != 1) {
    json d = s.details;
    d["engine"] = slug;
    throw EngineError(DEPZ_E_UNAVAILABLE, s.reason, d);
  }
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  return engines_.at(slug);
}

std::vector<std::string> Loader::take_warnings(const std::string &kind) {
  depz_engine_plugin_take_warning_fn take = nullptr;
  {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto it = plugins_.find(kind);
    if (it != plugins_.end() && it->second.valid && it->second.take_warning != nullptr)
      take = reinterpret_cast<depz_engine_plugin_take_warning_fn>(it->second.take_warning);
  }
  std::vector<std::string> out;
  if (take == nullptr) return out;
  // The plugin's queue is per thread: called on the thread that opened. A line longer than the
  // buffer arrives cut short (the plugin hands each line once).
  std::vector<char> buf(4096);
  for (int i = 0; i < 64; i++) {
    const size_t n = take(buf.data(), buf.size());
    if (n == 0) break;
    out.emplace_back(buf.data());
  }
  return out;
}

std::map<std::string, std::string> Loader::loaded_components() const {
  std::lock_guard<std::recursive_mutex> lock(mutex_);
  std::map<std::string, std::string> out;
  for (const auto &[name, l] : loaded_)
    if (l.init_error.empty()) out[name] = l.dir;
  return out;
}

}  // namespace depz::engines
