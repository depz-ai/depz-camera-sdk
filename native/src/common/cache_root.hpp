// SPDX-License-Identifier: Apache-2.0
//
// The SDK's cache root (models, the engines' caches), resolved as the reference
// does (depz_camera_sdk.cache_dir.get_cache_dir with configure()'s rule for the
// chosen folder):
//
//   - a chosen folder (depz_config_t.cache_dir; Python Settings.cache_dir):
//     os.path.abspath(os.path.expanduser(folder));
//   - else the platform's per-user cache folder (_platform_cache_dir):
//     linux and the rest: $XDG_CACHE_HOME/depz when it is absolute, else
//     ~/.cache/depz; darwin: ~/Library/Caches/depz; win32: %LOCALAPPDATA%\depz\Cache,
//     else ~\AppData\Local\depz\Cache. ~ is Path.home(): HOME (POSIX; the
//     password database when unset), USERPROFILE else HOMEDRIVE + HOMEPATH (Windows).
//
// The paths are spelled as Python's (posixpath / ntpath, pathlib's string form),
// for any platform on any host: resolve_cache_root is pure, its vectors are
// contracts/sdk/cache_dir_vectors.json (parity family cache-dir). The
// context resolves its root once, when it is made (depz_context_cache_dir).
//
// The data root (depz_config_t.data_dir; Python cache_dir.data_dir) is resolved the same way, by
// resolve_data_root: $XDG_DATA_HOME/depz, else ~/.local/share/depz; ~/Library/Application Support/depz;
// %LOCALAPPDATA%\depz, else ~\AppData\Local\depz.
//
// Internal, header only (libdepz and libdepz_inference both use it).
#pragma once

#include <cstdlib>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "common/u8path.hpp"

#if !defined(_WIN32)
#include <pwd.h>
#include <unistd.h>
#endif

namespace depz::cache {

using Env = std::function<std::optional<std::string>(const char *name)>;

struct Inputs {
  std::string platform;                  // sys.platform: "linux", "darwin", "win32", ...
  Env env;                               // the process's variables (unset: nullopt)
  std::string cwd;                       // os.getcwd()
  std::optional<std::string> cache_dir;  // the chosen folder; nullopt or "": none
  std::optional<std::string> data_dir;   // the same for the data root
  std::string posix_home_fallback;       // the password database's home (HOME unset)
};

namespace detail {

inline bool windows(const Inputs &in) { return in.platform == "win32"; }

inline std::vector<std::string> split(std::string_view s, char sep) {
  std::vector<std::string> out;
  size_t start = 0;
  for (size_t i = 0; i <= s.size(); i++)
    if (i == s.size() || s[i] == sep) {
      out.emplace_back(s.substr(start, i - start));
      start = i + 1;
    }
  return out;
}

inline std::string join(const std::vector<std::string> &parts, const std::string &sep) {
  std::string out;
  for (size_t i = 0; i < parts.size(); i++) out += (i ? sep : "") + parts[i];
  return out;
}

// ntpath.splitdrive of a path with backslashes: "C:" or "\\server\share".
inline std::pair<std::string, std::string> nt_splitdrive(const std::string &p) {
  if (p.size() >= 2 && p[1] == ':') return {p.substr(0, 2), p.substr(2)};
  if (p.size() >= 2 && p[0] == '\\' && p[1] == '\\' && (p.size() < 3 || p[2] != '\\')) {
    const size_t a = p.find('\\', 2);
    if (a == std::string::npos) return {p, ""};
    const size_t b = p.find('\\', a + 1);
    if (b == std::string::npos) return {p, ""};
    return {p.substr(0, b), p.substr(b)};
  }
  return {"", p};
}

// posixpath.normpath / ntpath.normpath ("..": collapsed).
inline std::string normpath(const Inputs &in, std::string p) {
  if (windows(in)) {
    for (char &c : p)
      if (c == '/') c = '\\';
    const auto [drive, rest] = nt_splitdrive(p);
    std::string root;
    if (!rest.empty() && rest[0] == '\\') root = "\\";  // (the empty parts are skipped below)
    std::vector<std::string> comps;
    for (const auto &c : split(rest, '\\')) {
      if (c.empty() || c == ".") continue;
      if (c == "..") {
        if (!comps.empty() && comps.back() != "..") comps.pop_back();
        else if (root.empty()) comps.push_back(c);
        continue;
      }
      comps.push_back(c);
    }
    const std::string out = drive + root + join(comps, "\\");
    return out.empty() ? "." : out;
  }
  if (p.empty()) return ".";
  size_t lead = 0;
  while (lead < p.size() && p[lead] == '/') lead++;
  const std::string root = lead == 0 ? "" : lead == 2 ? "//" : "/";
  std::vector<std::string> comps;
  for (const auto &c : split(p, '/')) {
    if (c.empty() || c == ".") continue;
    if (c == "..") {
      if (!comps.empty() && comps.back() != "..") comps.pop_back();
      else if (root.empty()) comps.push_back(c);
      continue;
    }
    comps.push_back(c);
  }
  const std::string out = root + join(comps, "/");
  return out.empty() ? "." : out;
}

// pathlib's string form of a path (PurePosixPath / PureWindowsPath): separators
// collapsed, "." dropped, ".." kept.
inline std::string pathlib(const Inputs &in, std::string p) {
  if (windows(in)) {
    for (char &c : p)
      if (c == '/') c = '\\';
    auto [drive, rest] = nt_splitdrive(p);
    const std::string root = !rest.empty() && rest[0] == '\\' ? "\\" : "";
    std::vector<std::string> comps;
    for (const auto &c : split(rest, '\\'))
      if (!c.empty() && c != ".") comps.push_back(c);
    const std::string out = drive + root + join(comps, "\\");
    return out.empty() ? "." : out;
  }
  size_t lead = 0;
  while (lead < p.size() && p[lead] == '/') lead++;
  const std::string root = lead == 0 ? "" : lead == 2 ? "//" : "/";
  std::vector<std::string> comps;
  for (const auto &c : split(p, '/'))
    if (!c.empty() && c != ".") comps.push_back(c);
  const std::string out = root + join(comps, "/");
  return out.empty() ? "." : out;
}

inline bool isabs(const Inputs &in, const std::string &p) {
  if (windows(in)) {
    // ntpath.isabs (Python 3.12): a root after the drive, or a UNC drive
    std::string q = p;
    for (char &c : q)
      if (c == '/') c = '\\';
    const auto [drive, rest] = nt_splitdrive(q);
    return (!rest.empty() && rest[0] == '\\') || (drive.size() > 2 && drive[0] == '\\');
  }
  return !p.empty() && p[0] == '/';
}

inline std::string var(const Inputs &in, const char *name, bool *set = nullptr) {
  const auto v = in.env ? in.env(name) : std::nullopt;
  if (set) *set = v.has_value();
  return v.value_or("");
}

// os.path.expanduser("~") as Path.home(): nullopt where Python cannot tell.
inline std::optional<std::string> home(const Inputs &in) {
  if (windows(in)) {
    bool set = false;
    std::string h = var(in, "USERPROFILE", &set);
    if (!set) {
      bool hp = false;
      const std::string path = var(in, "HOMEPATH", &hp);
      if (!hp) return std::nullopt;
      h = var(in, "HOMEDRIVE") + path;
    }
    return h;
  }
  bool set = false;
  std::string h = var(in, "HOME", &set);
  if (!set) h = in.posix_home_fallback;
  while (!h.empty() && h.back() == '/') h.pop_back();
  return h.empty() ? std::string("/") : h;
}

// os.path.expanduser of a chosen folder ("~" and "~/..." only; "~user" is left as it is).
inline std::string expanduser(const Inputs &in, const std::string &p) {
  if (p.empty() || p[0] != '~') return p;
  const bool win = windows(in);
  const size_t i = win ? p.find_first_of("\\/") : p.find('/');
  if (i != 1 && !(i == std::string::npos && p.size() == 1)) return p;
  const auto h = home(in);
  if (!h) return p;
  std::string userhome = *h;
  if (!win) {
    while (!userhome.empty() && userhome.back() == '/') userhome.pop_back();
    const std::string out = userhome + (i == std::string::npos ? "" : p.substr(i));
    return out.empty() ? "/" : out;
  }
  return userhome + (i == std::string::npos ? "" : p.substr(i));
}

// posixpath.join / ntpath.join of a relative part: no separator after one already there.
inline std::string join_path(const Inputs &in, const std::string &base, const std::string &part) {
  const bool win = windows(in);
  if (base.empty() || base.back() == '/' || (win && (base.back() == '\\' || (base.size() == 2 && base[1] == ':'))))
    return base + part;
  return base + (win ? "\\" : "/") + part;
}

inline std::string child(const Inputs &in, const std::string &base, std::initializer_list<const char *> names) {
  std::string p = base;
  for (const char *n : names) p = join_path(in, p, n);
  return pathlib(in, p);
}

// A chosen folder, made absolute as configure() does.
inline std::string chosen_root(const Inputs &in, const std::string &folder) {
  std::string p = expanduser(in, folder);
  if (!isabs(in, p)) p = join_path(in, in.cwd, p);
  return pathlib(in, normpath(in, p));
}

}  // namespace detail

// The cache root; nullopt where the reference raises (no home it can find).
inline std::optional<std::string> resolve_cache_root(const Inputs &in) {
  using namespace detail;
  if (in.cache_dir && !in.cache_dir->empty()) return chosen_root(in, *in.cache_dir);
  const auto h = home(in);  // Path.home(), asked first whatever the platform uses
  if (!h) return std::nullopt;
  if (in.platform == "darwin") {
    return child(in, *h, {"Library", "Caches", "depz"});
  }
  if (windows(in)) {
    const std::string local = var(in, "LOCALAPPDATA");
    if (!local.empty()) return child(in, local, {"depz", "Cache"});
    return child(in, *h, {"AppData", "Local", "depz", "Cache"});
  }
  const std::string xdg = var(in, "XDG_CACHE_HOME");
  if (!xdg.empty() && isabs(in, xdg)) return child(in, xdg, {"depz"});
  return child(in, *h, {".cache", "depz"});
}

// The data root; nullopt as above.
inline std::optional<std::string> resolve_data_root(const Inputs &in) {
  using namespace detail;
  if (in.data_dir && !in.data_dir->empty()) return chosen_root(in, *in.data_dir);
  const auto h = home(in);
  if (!h) return std::nullopt;
  if (in.platform == "darwin") return child(in, *h, {"Library", "Application Support", "depz"});
  if (windows(in)) {
    const std::string local = var(in, "LOCALAPPDATA");
    if (!local.empty()) return child(in, local, {"depz"});
    return child(in, *h, {"AppData", "Local", "depz"});
  }
  const std::string xdg = var(in, "XDG_DATA_HOME");
  if (!xdg.empty() && isabs(in, xdg)) return child(in, xdg, {"depz"});
  return child(in, *h, {".local", "share", "depz"});
}

// This process now: its platform, variables and working directory.
inline Inputs inputs_now() {
  Inputs in;
#if defined(_WIN32)
  in.platform = "win32";
#elif defined(__APPLE__)
  in.platform = "darwin";
#else
  in.platform = "linux";
#endif
  in.env = [](const char *name) -> std::optional<std::string> {
    const char *v = u8::getenv(name);  // UTF-8 and the process's environment on Windows too
    return v ? std::optional<std::string>(v) : std::nullopt;
  };
  std::error_code ec;
  // never path::string(): MSVC throws for a folder outside the ANSI code page
  in.cwd = u8::str(std::filesystem::current_path(ec));
#if !defined(_WIN32) && !defined(__EMSCRIPTEN__)  // a browser has no user database
  if (const passwd *pw = getpwuid(getuid()); pw != nullptr && pw->pw_dir != nullptr) in.posix_home_fallback = pw->pw_dir;
#endif
  return in;
}

inline std::string cache_root_now(const char *cache_dir) {
  Inputs in = inputs_now();
  if (cache_dir != nullptr) in.cache_dir = cache_dir;
  return resolve_cache_root(in).value_or("");
}

inline std::string data_root_now(const char *data_dir) {
  Inputs in = inputs_now();
  if (data_dir != nullptr) in.data_dir = data_dir;
  return resolve_data_root(in).value_or("");
}

// The root the closed view tables (no context of their own) keep their disk cache in: the reference's
// get_cache_dir() is one per process (configure()), here the root of the context made last; before any
// context, this process's default. "" where there is no root (no home folder): no disk cache.
inline std::string process_root(const std::string *set = nullptr) {
  static std::mutex mu;
  static std::optional<std::string> root;
  std::lock_guard<std::mutex> lock(mu);
  if (set != nullptr) root = *set;
  if (!root) root = cache_root_now(nullptr);
  return *root;
}
inline void set_process_root(const std::string &root) { process_root(&root); }

}  // namespace depz::cache
