// SPDX-License-Identifier: Apache-2.0
#include "engines/fetcher.hpp"

#include <algorithm>
#include <chrono>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <system_error>
#include <thread>

#include "common/beside.hpp"
#include "engines/archive.hpp"
#include "engines/errors.hpp"
#include "engines/gpu_generations.hpp"
#include "engines/loader.hpp"
#include "engines/not_written.hpp"
#include "engines/sha256.hpp"
#include "net/http.hpp"
#include "common/u8path.hpp"

#if defined(_WIN32)
#include <process.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using nlohmann::json;

#ifndef DEPZ_VERSION_STRING
#define DEPZ_VERSION_STRING "0.0.0"
#endif

namespace depz::engines {

bool download_retryable(const std::string &url, const nlohmann::json &details, const std::string &message) {
  if (url.rfind("http://", 0) != 0 && url.rfind("https://", 0) != 0) return false;
  if (message == "the server does not resume downloads") return false;
  const int status = details.is_object() && details.contains("http_status") && details["http_status"].is_number_integer()
                         ? details["http_status"].get<int>()
                         : 0;
  // below 400: the answer was fine and the transfer broke (a cut, a stall); 4xx: the request
  return status < 400 || status == 408 || status == 429 || status >= 500;
}

std::vector<std::string> split_list(const std::string &s, char sep) {
  std::vector<std::string> out;
  std::string item;
  for (size_t i = 0; i <= s.size(); i++) {
    if (i == s.size() || s[i] == sep) {
      const size_t a = item.find_first_not_of(" \t");
      const size_t b = item.find_last_not_of(" \t");
      if (a != std::string::npos) out.push_back(item.substr(a, b - a + 1));
      item.clear();
    } else {
      item += s[i];
    }
  }
  return out;
}

std::string shared_engines_dir() {
#if defined(_WIN32)
  const char *local = u8::getenv("LOCALAPPDATA");
  return local ? u8::str(u8::path(local) / "depz" / "engines") : std::string();
#else
  if (const char *xdg = u8::getenv("XDG_DATA_HOME"); xdg && *xdg) return u8::str(u8::path(xdg) / "depz" / "engines");
  const char *home = u8::getenv("HOME");
  if (!home || !*home) return "";
#if defined(__APPLE__)
  return u8::str(u8::path(home) / "Library" / "Application Support" / "depz" / "engines");
#else
  return u8::str(u8::path(home) / ".local" / "share" / "depz" / "engines");
#endif
#endif
}

namespace {

// The engines directory's lock (flock on <dir>/.lock; LockFileEx on Windows): every change holds it.
class DirLock {
 public:
  // ask: another process has it - called between the slices of the wait, it throws to give up. Empty: a wait
  // nobody can end.
  DirLock(const std::string &dir, bool wait, const std::function<void()> &ask = {}) {
    fs::create_directories(u8::path(dir));
    const std::string path = u8::str(u8::path(dir) / ".lock");
#if defined(_WIN32)
    // LockFileEx on the whole file: the same exclusive lock as flock's; closing releases it.
    const fs::path lock_path = u8::path(dir) / ".lock";
    h_ = CreateFileW(lock_path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                     nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h_ == INVALID_HANDLE_VALUE)
      throw EngineError(DEPZ_E_IO_ERROR, "the engines directory cannot be locked", {{"path", path}});
#else
    fd_ = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd_ < 0) throw EngineError(DEPZ_E_IO_ERROR, "the engines directory cannot be locked", {{"path", path}});
#endif
    try {
      while (!take(wait && !ask, path)) {
        if (!wait)
          throw EngineError(DEPZ_E_BUSY, "another install holds the engines directory's lock", {{"path", path}});
        ask();
        std::this_thread::sleep_for(kRetryWaitSlice);
      }
    } catch (...) {
      release();
      throw;
    }
  }
  ~DirLock() { release(); }
  DirLock(const DirLock &) = delete;
  DirLock &operator=(const DirLock &) = delete;

 private:
  // Whether the lock is held now; block: until it is.
  bool take(bool block, const std::string &path) {
#if defined(_WIN32)
    OVERLAPPED whole{};
    if (LockFileEx(h_, LOCKFILE_EXCLUSIVE_LOCK | (block ? 0 : LOCKFILE_FAIL_IMMEDIATELY), 0, MAXDWORD, MAXDWORD, &whole))
      return true;
    if (GetLastError() == ERROR_LOCK_VIOLATION) return false;
#else
    int rc;
    while ((rc = ::flock(fd_, LOCK_EX | (block ? 0 : LOCK_NB))) != 0 && errno == EINTR) {
    }
    if (rc == 0) return true;
    if (errno == EWOULDBLOCK) return false;
#endif
    throw EngineError(DEPZ_E_IO_ERROR, "the engines directory cannot be locked", {{"path", path}});
  }
  void release() noexcept {
#if defined(_WIN32)
    if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);  // closing releases the lock
    h_ = INVALID_HANDLE_VALUE;
#else
    if (fd_ >= 0) ::close(fd_);  // closing releases the flock
    fd_ = -1;
#endif
  }
#if defined(_WIN32)
  HANDLE h_ = INVALID_HANDLE_VALUE;
#else
  int fd_ = -1;
#endif
};

long process_id() {
#if defined(_WIN32)
  return _getpid();
#else
  return static_cast<long>(::getpid());
#endif
}

json read_json(const fs::path &p) {
  std::ifstream in(p);
  if (!in) throw EngineError(DEPZ_E_IO_ERROR, "a file cannot be read", {{"path", u8::str(p)}});
  try {
    return json::parse(in);
  } catch (const std::exception &e) {
    throw EngineError(DEPZ_E_IO_ERROR, "a file is not valid JSON", {{"path", u8::str(p)}, {"error", e.what()}});
  }
}

// An installed component's record (the reference's _read_record); null: missing or not a JSON
// object, the component is not installed then.
json read_record(const fs::path &dir) {
  std::ifstream in(dir / kComponentRecord);
  json rec;
  if (in) rec = json::parse(in, nullptr, false);
  return rec.is_object() ? rec : json();
}

// Writes a file atomically: a temporary file beside it, then a rename.
void write_atomic(const fs::path &p, const std::string &text) {
  fs::create_directories(p.parent_path());
  fs::path tmp = p;
  tmp += ".tmp" + std::to_string(process_id());
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out << text;
    out.close();  // flushed: a disk that is full shows here
    if (!out) throw not_written("a file cannot be written", u8::str(tmp), 0);
  }
  fs::rename(tmp, p);
}

// The files under root, relative, sorted (generic '/' separators).
std::vector<std::string> files_under(const fs::path &root) {
  std::vector<std::string> out;
  if (!fs::exists(root)) return out;
  for (const auto &e : fs::recursive_directory_iterator(root))
    if (e.is_regular_file()) out.push_back(u8::generic(fs::relative(e.path(), root)));
  std::sort(out.begin(), out.end());
  return out;
}

bool is_component_dir_name(const std::string &n) {
  return !n.empty() && n[0] != '.' && n[0] != '_' && n.find('/') == std::string::npos && n.find("..") == std::string::npos;
}

std::string basename_of_url(const std::string &url) {
  const size_t q = url.find_first_of("?#");
  const std::string u = url.substr(0, q);
  return u.substr(u.rfind('/') + 1);
}

}  // namespace

Fetcher::Fetcher(FetcherConfig cfg)
    : cfg_(std::move(cfg)), m_(cfg_.manifest ? *cfg_.manifest : Manifest::builtin()), tell_(cfg_.listener) {
  dir_ = cfg_.engines_dir.empty() ? shared_engines_dir() : cfg_.engines_dir;
  if (dir_.empty()) throw EngineError(DEPZ_E_INVALID_ARGUMENT, "no engines directory: HOME is not set; name one");
  platform_ = cfg_.platform.empty() ? host_platform() : cfg_.platform;
  ref_id_ = cfg_.ref_id.empty() ? std::string("depz-native-") + DEPZ_VERSION_STRING : cfg_.ref_id;
  if (!is_component_dir_name(ref_id_)) throw EngineError(DEPZ_E_INVALID_ARGUMENT, "a ref id is a plain name", {{"ref_id", ref_id_}});
  if (cfg_.index_mirror.empty())
    if (const char *env = u8::getenv("DEPZ_ENGINE_INDEX"); env && *env) cfg_.index_mirror = env;
  if (cfg_.bundled_dirs.empty()) cfg_.bundled_dirs.push_back(sdk_plugin_dir());
}

void Fetcher::stopped() const {
  throw EngineError(DEPZ_E_ABORTED, "the install was stopped",
                    {{"resume", "the next install continues from the bytes already downloaded"}});
}

void Fetcher::tell_file(const std::string &name, size_t item, size_t items) {
  const auto i = static_cast<int32_t>(item), n = static_cast<int32_t>(items);
  if (!(tell_.in_step() ? tell_.file(name, i, n) : tell_.begin(DEPZ_PROGRESS_STEP_ENGINES, name, i, n))) stopped();
}

void Fetcher::tell_detail(depz_progress_detail detail) {
  if (!tell_.detail(detail)) stopped();
}

OnBytes Fetcher::asking(const std::string &name) {
  if (!tell_.listens()) return {};
  return [this, name, since = uint64_t{0}](size_t n) mutable {
    since += n;
    if (since < progress::kPieceBytes) return;
    since = 0;
    if (!tell_.in_step() && !name.empty() &&
        !tell_.begin(DEPZ_PROGRESS_STEP_ENGINES, name, 1, 1, DEPZ_PROGRESS_DETAIL_CHECKING))
      stopped();
    if (!tell_.going()) stopped();
  };
}

Fetcher::SystemRuntime Fetcher::system_runtime(const Component &c, const ComponentFile &f) const {
  SystemRuntime r;
  for (const auto &p : f.system_paths) {
    std::error_code ec;
    if (!fs::is_regular_file(u8::path(p), ec)) continue;
    r = {p, file_version(c, p), false};
    // Two packs' rows can name the same file, each for its own versions of it (libnvinfer.so.10:
    // JetPack 6's TensorRT 10.3 is tensorrt12's, JetPack 7's tensorrt13's).
    const std::string &below = c.below_for(&f);
    r.accepted = !r.version.empty() && compare_versions(r.version, c.min_for(&f)) >= 0 &&
                 (below.empty() || compare_versions(r.version, below) < 0);
    for (const auto &q : f.preload) r.accepted = r.accepted && fs::is_regular_file(u8::path(p).parent_path() / u8::path(q), ec);
    if (r.accepted) break;
  }
  return r;
}

std::string Fetcher::bundled_library(const Component &c, const ComponentFile &f) const {
  for (const auto &plugins : cfg_.bundled_dirs) {
    std::error_code ec;
    const fs::path d = u8::path(plugins) / c.bundled_dir(f);
    bool complete = fs::is_regular_file(d / f.library, ec);
    for (const auto &p : f.preload) complete = complete && fs::is_regular_file(d / p, ec);
    if (complete) return u8::str(d / f.library);
  }
  return "";
}

std::string Fetcher::url_of(const ComponentFile &f) const {
  if (cfg_.index_mirror.empty()) return f.url;
  std::string base = cfg_.index_mirror;
  if (base.find("://") == std::string::npos) {
    std::string p = u8::generic(fs::absolute(u8::path(base)));
    if (p.empty() || p[0] != '/') p = "/" + p;  // Windows: C:/x -> file:///C:/x
    for (size_t i = p.find('%'); i != std::string::npos; i = p.find('%', i + 1)) p.insert(i + 1, "25");  // read back as %
    base = "file://" + p;
  }
  if (base.back() != '/') base += '/';
  return base + basename_of_url(f.url);
}

std::vector<Fetcher::Planned> Fetcher::plan(const std::vector<std::string> &packs, bool for_this_host) const {
  if (packs.empty()) throw EngineError(DEPZ_E_INVALID_ARGUMENT, "name at least one pack");
  std::vector<Planned> out;
  std::set<std::string> seen;
  const std::string glibc = cfg_.glibc_overridden ? cfg_.glibc_override : running_glibc_version();
  for (const auto &name : packs) {
    const Pack *p = m_.pack(name);
    if (!p) {
      json known = json::array();
      for (const auto &k : m_.packs) known.push_back(k.name);
      throw EngineError(DEPZ_E_NOT_FOUND, "no engine pack of this name", {{"pack", name}, {"packs", known}});
    }
    for (const auto &cn : p->components) {
      if (!seen.insert(cn).second) continue;
      const Component *c = m_.component(cn);
      const ComponentFile *f = c->for_platform(platform_);
      if (!f)
        throw EngineError(DEPZ_E_UNSUPPORTED_PLATFORM, "the pack has no runtime for this platform",
                          {{"pack", name}, {"component", cn}, {"platform", platform_}});
      if (f->system()) {  // the operating system's (JetPack's TensorRT): nothing to download or pack
        if (!for_this_host) continue;
        const SystemRuntime r = system_runtime(*c, *f);
        if (!r.accepted) {
          json details = {{"pack", name}, {"component", cn}, {"library", f->library}, {"looked_in", f->system_paths}};
          if (!r.version.empty()) details["found_version"] = r.version;
          throw EngineError(DEPZ_E_NOT_FOUND,
                            "the " + name + " engine's runtime comes with " +
                                (f->system_package.empty() ? std::string("the system") : f->system_package) +
                                (r.version.empty() ? std::string() : "; this system's is version " + r.version) +
                                ": install it with the system's package manager",
                            details);
        }
        continue;
      }
      if (f->bundled()) {  // ships with the SDK: nothing to download, pack or install
        if (for_this_host && bundled_library(*c, *f).empty()) {
          json looked = json::array();
          for (const auto &d : cfg_.bundled_dirs) looked.push_back(u8::str(u8::path(d) / c->bundled_dir(*f)));
          throw EngineError(DEPZ_E_NOT_FOUND,
                            "the " + name + " engine's runtime comes with this SDK, but its file is missing: reinstall the SDK",
                            {{"pack", name}, {"component", cn}, {"library", f->library}, {"looked_in", looked}});
        }
        continue;
      }
      if (for_this_host) {
        const std::string why = host_refusal(*f, host_platform(), glibc);
        if (!why.empty())
          throw EngineError(DEPZ_E_UNSUPPORTED_PLATFORM, why,
                            {{"pack", name}, {"component", cn}, {"glibc_min", f->glibc_min}, {"glibc", glibc}});
      }
      if (c->licence_acceptance &&
          std::find(cfg_.accepted_licences.begin(), cfg_.accepted_licences.end(), c->licence_id) ==
              cfg_.accepted_licences.end())
        throw EngineError(DEPZ_E_INVALID_ARGUMENT, "the component's licence must be accepted first",
                          {{"component", cn}, {"licence", c->licence_id}, {"url", c->licence_url}});
      out.push_back({c, f});
    }
  }
  return out;
}

std::string Fetcher::download(const ComponentFile &f, const std::string &downloads_dir) {
  fs::create_directories(u8::path(downloads_dir));
  const fs::path part = u8::path(downloads_dir) / (f.sha256 + ".part");
  const fs::path done = u8::path(downloads_dir) / (f.sha256 + ".download");
  if (fs::exists(done) && fs::file_size(done) == f.size) {
    tell_detail(DEPZ_PROGRESS_DETAIL_CHECKING);
    if (sha256_file(u8::str(done), nullptr, asking()) == f.sha256) return u8::str(done);
  }
  uint64_t have = fs::exists(part) ? fs::file_size(part) : 0;
  if (have > f.size) {
    fs::remove(part);
    have = 0;
  }
  stats_.resumed_from = have;
  const std::string url = url_of(f);
  // One try: from what the .part holds to the end (or to a failure: the .part keeps what came).
  auto one_try = [&] {
    std::FILE *out = u8::fopen(u8::str(part), have ? "ab" : "wb");
    if (!out) throw not_written("a download cannot be written", u8::str(part), errno);
    net::FetchRequest req;
    req.url = url;
    req.offset = have;
    int write_errno = 0;
    req.sink = [&](const void *d, size_t n) {
      if (std::fwrite(d, 1, n, out) != n) {
        write_errno = errno != 0 ? errno : EIO;
        return false;
      }
      have += n;
      stats_.bytes_downloaded += n;
      return true;
    };
    if (tell_.listens())
      req.progress = [&](uint64_t, uint64_t) {
        return tell_.bytes(static_cast<int64_t>(have), static_cast<int64_t>(f.size));
      };
    try {
      net::fetch(req);
    } catch (...) {
      std::fclose(out);  // the part stays: the next try (or install) resumes it
      if (write_errno != 0)  // a full disk, not the program's cancel
        throw not_written("a download cannot be written", u8::str(part), write_errno);
      throw;
    }
    if (std::fclose(out) != 0)
      throw not_written("a download cannot be written", u8::str(part), errno);
  };
  auto reached = std::chrono::steady_clock::now();  // when bytes last came, or the first try began
  for (size_t attempt = 0; have < f.size; ++attempt) {
    const uint64_t had = have;
    try {
      one_try();
      break;
    } catch (const EngineError &e) {
      if (e.code() != DEPZ_E_DOWNLOAD_FAILED || !download_retryable(url, e.details(), e.what())) throw;
      if (have > had) reached = std::chrono::steady_clock::now();
      const std::chrono::duration<double> waited = std::chrono::steady_clock::now() - reached;
      const bool dead = net::nothing_reached(e.what()) && waited.count() >= net::limits().unreachable_s;
      if (dead || attempt >= cfg_.retry_delays_ms.size()) {
        nlohmann::json d = e.details().is_object() ? e.details() : nlohmann::json::object();
        d["tries"] = attempt + 1;
        d["have"] = have;
        d["size"] = f.size;
        d["resume"] = "the next install continues from the bytes already downloaded";
        throw EngineError(DEPZ_E_DOWNLOAD_FAILED,
                          "the download failed " + std::to_string(attempt + 1) + " times; " + std::to_string(have) +
                              " of " + std::to_string(f.size) + " bytes are kept for the next install",
                          d);
      }
      if (fs::exists(part)) have = fs::file_size(part);
      // The wait before the next try, in slices: progress is asked between them, so a cancel is
      // seen during the wait (aborted; the .part stays for the next install), as the reference's
      // packs._wait.
      const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(cfg_.retry_delays_ms[attempt]);
      for (auto now = std::chrono::steady_clock::now(); now < end; now = std::chrono::steady_clock::now()) {
        std::this_thread::sleep_for(std::min<std::chrono::steady_clock::duration>(kRetryWaitSlice, end - now));
        if (!tell_.bytes(static_cast<int64_t>(have), static_cast<int64_t>(f.size)))
          throw EngineError(DEPZ_E_ABORTED, "the download was stopped",
                            {{"url", url}, {"have", have}, {"size", f.size},
                             {"resume", "the next install continues from the bytes already downloaded"}});
      }
      ++stats_.download_retries;
    }
  }
  tell_detail(DEPZ_PROGRESS_DETAIL_CHECKING);
  uint64_t size = 0;
  const std::string sha = sha256_file(u8::str(part), &size, asking());
  if (size != f.size || sha != f.sha256) {
    fs::remove(part);  // a wrong file is never resumed
    throw EngineError(DEPZ_E_DOWNLOAD_FAILED, "the downloaded file is not the pinned one",
                      {{"url", url_of(f)}, {"size", size}, {"expected_size", f.size}, {"sha256", sha},
                       {"expected_sha256", f.sha256}});
  }
  fs::rename(part, done);
  return u8::str(done);
}

std::vector<std::string> Fetcher::gpu_to_keep(const ComponentFile &f) {
  if (f.gpu_sm.empty()) return {};
  if (!host_gpu_)
    host_gpu_ = cfg_.gpu_generations_overridden ? cfg_.gpu_generations_override : host_gpu_generations();
  std::vector<std::string> keys;
  for (const auto &[k, g] : f.gpu_sm) keys.push_back(k);
  return gpu_generations_to_keep(keys, *host_gpu_);
}

std::vector<std::string> Fetcher::gpu_missing(const Component &c, const ComponentFile &f,
                                              const std::vector<std::string> &keep) const {
  if (keep.empty()) return {};
  const json rec = read_json(u8::path(dir_) / "_runtimes" / c.dir_name(f) / kComponentRecord);
  std::set<std::string> have;
  if (rec.contains("gpu_sm") && rec.at("gpu_sm").is_array())
    for (const auto &k : rec.at("gpu_sm"))
      if (k.is_string()) have.insert(k.get<std::string>());
  std::vector<std::string> out;
  for (const auto &k : keep)
    if (!have.count(k)) out.push_back(k);
  return out;
}

namespace {

// A temporary folder of this run, gone with it whatever ends it (a full disk).
struct TempFolder {
  fs::path p;
  ~TempFolder() {
    std::error_code e;
    fs::remove_all(p, e);
  }
};

}  // namespace

void Fetcher::add_gpu_files(const Component &c, const ComponentFile &f, const std::string &archive,
                            const std::vector<std::string> &gpu) {
  const fs::path final_dir = u8::path(dir_) / "_runtimes" / c.dir_name(f);
  const fs::path tmp = u8::path(dir_) / "_tmp" / (c.dir_name(f) + ".gpu." + std::to_string(process_id()));
  std::error_code ec;
  fs::remove_all(tmp, ec);
  fs::create_directories(tmp);
  const TempFolder cleanup{tmp};
  std::vector<std::string> globs;
  for (const auto &k : gpu)
    for (const auto &g : f.gpu_sm.at(k).files) globs.push_back(g);
  tell_detail(DEPZ_PROGRESS_DETAIL_UNPACKING);
  zip_extract(archive, globs, f.strip, u8::str(tmp), asking());
  tell_detail(DEPZ_PROGRESS_DETAIL_CHECKING);
  json record = read_json(final_dir / kComponentRecord);
  for (const auto &rel : files_under(tmp)) {
    record["files"][rel] = sha256_file(u8::str(tmp / u8::path(rel)), nullptr, asking());
    fs::create_directories((final_dir / u8::path(rel)).parent_path());
    fs::rename(tmp / u8::path(rel), final_dir / u8::path(rel));
  }
  std::set<std::string> kept(gpu.begin(), gpu.end());
  if (record.contains("gpu_sm") && record.at("gpu_sm").is_array())
    for (const auto &k : record.at("gpu_sm"))
      if (k.is_string()) kept.insert(k.get<std::string>());
  record["gpu_sm"] = std::vector<std::string>(kept.begin(), kept.end());
  write_atomic(final_dir / kComponentRecord, record.dump(1) + "\n");
  record_verified(final_dir);
}

void Fetcher::extract_component(const Component &c, const ComponentFile &f, const std::string &archive,
                                const std::string &root, const std::vector<std::string> &gpu) {
  const fs::path final_dir = u8::path(root) / "_runtimes" / c.dir_name(f);
  const fs::path tmp = u8::path(root) / "_tmp" / (c.dir_name(f) + "." + std::to_string(process_id()));
  std::error_code ec;
  fs::remove_all(tmp, ec);  // a leftover of an interrupted install of this process id
  fs::create_directories(tmp);
  const TempFolder cleanup{tmp};
  std::vector<std::string> written;
  tell_detail(DEPZ_PROGRESS_DETAIL_UNPACKING);
  if (f.format == "file") {  // the download is the library itself (Rockchip's librknnrt.so)
    if (f.library.empty() || !is_component_dir_name(f.library))
      throw EngineError(DEPZ_E_INVALID_ARGUMENT, "a single-file component names no plain library file",
                        {{"component", c.name}, {"library", f.library}});
    fs::copy_file(u8::path(archive), tmp / f.library, fs::copy_options::overwrite_existing);
    fs::permissions(tmp / f.library, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec |
                                         fs::perms::others_read | fs::perms::others_exec);
    written.push_back(f.library);
  } else {
    std::vector<std::string> globs = f.files;
    for (const auto &k : gpu)
      for (const auto &g : f.gpu_sm.at(k).files) globs.push_back(g);
    written = zip_extract(archive, globs, f.strip, u8::str(tmp), asking());
  }
  if (written.empty())
    throw EngineError(DEPZ_E_DOWNLOAD_FAILED, "the archive holds none of the component's files",
                      {{"component", c.name}, {"files", f.files}});
  tell_detail(DEPZ_PROGRESS_DETAIL_CHECKING);
  json files = json::object();
  for (const auto &rel : files_under(tmp)) files[rel] = sha256_file(u8::str(tmp / u8::path(rel)), nullptr, asking());
  for (const auto &want : f.preload)
    if (!files.contains(want))
      throw EngineError(DEPZ_E_DOWNLOAD_FAILED, "a library the manifest preloads is not in the archive",
                        {{"component", c.name}, {"file", want}});
  json record = {{"name", c.name},
                 {"kind", c.kind},
                 {"version", c.version_of(&f)},
                 {"platform", f.platform},
                 {"archive_sha256", f.sha256},
                 {"library", f.library},
                 {"version_file", f.version_file},
                 {"preload", f.preload},
                 {"arch", f.arch},
                 {"glibc_min", f.glibc_min},
                 {"macos_min", f.macos_min},
                 {"files", files}};
  if (!f.gpu_sm.empty()) record["gpu_sm"] = gpu;  // the generations whose files it holds
  write_atomic(tmp / kComponentRecord, record.dump(1) + "\n");
  fs::create_directories(final_dir.parent_path());
  fs::rename(tmp, final_dir);  // not there: remove_if_damaged, under the directory's lock
  record_verified(final_dir);
}

void Fetcher::write_ref(const std::vector<std::string> &component_dirs) {
  const fs::path ref = u8::path(dir_) / "_refs" / (ref_id_ + ".json");
  std::set<std::string> all(component_dirs.begin(), component_dirs.end());
  if (fs::exists(ref)) {
    const json old = read_json(ref);
    if (old.contains("components"))
      for (const auto &c : old.at("components")) all.insert(c.get<std::string>());
  }
  json j = {{"ref_id", ref_id_}, {"sdk", "depz-native"}, {"sdk_version", DEPZ_VERSION_STRING},
            {"components", std::vector<std::string>(all.begin(), all.end())}};
  write_atomic(ref, j.dump(1) + "\n");
}

namespace {

// F-arm-pi5-01: a file's stamp - its size and modification time in ns since the Unix epoch (the
// reference's os.stat st_size / st_mtime_ns, so that the record serves both).
bool file_stamp(const fs::path &p, uint64_t *size, int64_t *mtime_ns) {
#if defined(_WIN32)
  WIN32_FILE_ATTRIBUTE_DATA a;
  if (!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
    return false;
  *size = (static_cast<uint64_t>(a.nFileSizeHigh) << 32) | a.nFileSizeLow;
  const uint64_t t = (static_cast<uint64_t>(a.ftLastWriteTime.dwHighDateTime) << 32) | a.ftLastWriteTime.dwLowDateTime;
  *mtime_ns = (static_cast<int64_t>(t) - 116444736000000000LL) * 100;  // 100 ns since 1601 -> ns since 1970
#else
  struct stat st;
  if (::stat(p.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
  *size = static_cast<uint64_t>(st.st_size);
#if defined(__APPLE__)
  *mtime_ns = static_cast<int64_t>(st.st_mtimespec.tv_sec) * 1000000000LL + st.st_mtimespec.tv_nsec;
#else
  *mtime_ns = static_cast<int64_t>(st.st_mtim.tv_sec) * 1000000000LL + st.st_mtim.tv_nsec;
#endif
#endif
  return true;
}

unsigned long this_process() {
#if defined(_WIN32)
  return static_cast<unsigned long>(GetCurrentProcessId());
#else
  return static_cast<unsigned long>(::getpid());
#endif
}

struct Stamp {
  uint64_t size = 0;
  int64_t mtime_ns = 0;
  bool operator==(const Stamp &o) const { return size == o.size && mtime_ns == o.mtime_ns; }
};

std::mutex &verified_mutex() {
  static std::mutex m;
  return m;
}
std::map<std::string, std::pair<Stamp, std::string>> &verified_hashes() {  // path -> (stamp, sha256)
  static std::map<std::string, std::pair<Stamp, std::string>> m;
  return m;
}

// A writer's temporary of kVerifiedRecord older than this is a crash's leftover (removed).
constexpr auto kStaleTmp = std::chrono::hours(1);
thread_local int no_record = 0;  // KeepsNoRecord

json read_verified(const fs::path &dir) {
  std::ifstream in(dir / kVerifiedRecord);
  if (!in) return json::object();
  json j = json::parse(in, nullptr, false);
  return j.is_object() ? j : json::object();
}

// Merges `entries` into the folder's kVerifiedRecord, atomically: written whole to a temporary,
// renamed over it only when every byte was written. Best effort (a folder that cannot be written
// keeps none). A temporary another writer left behind (a crash) and older than an hour goes.
void write_verified(const fs::path &dir, const json &entries) {
  std::error_code ec;
  const std::string prefix = std::string(kVerifiedRecord) + ".";
  const auto now = fs::file_time_type::clock::now();
  for (const auto &e : fs::directory_iterator(dir, ec)) {
    const std::string n = u8::str(e.path().filename());
    if (n.rfind(prefix, 0) != 0 || n.size() < 4 || n.compare(n.size() - 4, 4, ".tmp") != 0) continue;
    std::error_code ec2;
    const auto t = fs::last_write_time(e.path(), ec2);
    if (!ec2 && now - t > kStaleTmp) fs::remove(e.path(), ec2);
  }
  json merged = read_verified(dir);
  merged.update(entries);
  const fs::path tmp = dir / (prefix + std::to_string(this_process()) + ".tmp");
  bool ok = false;
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (out) {
      out << merged.dump(1) << "\n";
      out.flush();
      ok = out.good();
      out.close();
      ok = ok && !out.fail();
    }
  }
  if (ok) fs::rename(tmp, dir / kVerifiedRecord, ec);
  if (!ok || ec) fs::remove(tmp, ec);
}

}  // namespace

KeepsNoRecord::KeepsNoRecord() { ++no_record; }
KeepsNoRecord::~KeepsNoRecord() { --no_record; }

std::vector<std::string> damaged_runtime_files(const fs::path &dir, const json &rec, const std::vector<std::string> &rels,
                                               const OnBytes &on_bytes) {
  std::vector<std::string> damaged;
  if (!rec.contains("files") || !rec.at("files").is_object()) return damaged;
  const json &files = rec.at("files");
  std::vector<std::string> todo = rels;
  if (todo.empty())
    for (const auto &[rel, sha] : files.items()) todo.push_back(rel);
  std::lock_guard<std::mutex> lock(verified_mutex());
  std::optional<json> sidecar;  // read once, when a file is not known to this process
  json fresh = json::object();
  for (const std::string &rel : todo) {
    if (!files.contains(rel) || !files.at(rel).is_string()) continue;
    if (std::find(damaged.begin(), damaged.end(), rel) != damaged.end()) continue;
    const std::string want = files.at(rel).get<std::string>();
    const fs::path p = dir / u8::path(rel);
    Stamp st;
    if (!file_stamp(p, &st.size, &st.mtime_ns)) {
      damaged.push_back(rel);
      continue;
    }
    const std::string key = u8::str(p);
    auto &cache = verified_hashes();
    std::string got;
    if (auto it = cache.find(key); it != cache.end() && it->second.first == st) got = it->second.second;
    if (got.empty()) {
      if (!sidecar) sidecar = read_verified(dir);
      if (const auto it = sidecar->find(rel); it != sidecar->end() && it->is_object() &&
          it->value("size", uint64_t{0}) == st.size && it->value("mtime_ns", int64_t{0}) == st.mtime_ns &&
          it->value("sha256", std::string()) == want)
        got = want;
    }
    if (got.empty()) {
      try {
        got = sha256_file(key, nullptr, on_bytes);
      } catch (const EngineError &e) {
        if (e.code() == DEPZ_E_ABORTED) throw;
        got = "?";  // unreadable: damaged
      }
      if (got == want) fresh[rel] = {{"size", st.size}, {"mtime_ns", st.mtime_ns}, {"sha256", got}};
    }
    cache[key] = {st, got};
    if (got != want) damaged.push_back(rel);
  }
  if (!fresh.empty() && no_record == 0) write_verified(dir, fresh);
  std::sort(damaged.begin(), damaged.end());
  return damaged;
}

void record_verified(const fs::path &dir) {
  std::ifstream in(dir / kComponentRecord);
  if (!in) return;
  const json rec = json::parse(in, nullptr, false);
  if (rec.is_discarded() || !rec.contains("files") || !rec.at("files").is_object()) return;
  json entries = json::object();
  std::lock_guard<std::mutex> lock(verified_mutex());
  for (const auto &[rel, sha] : rec.at("files").items()) {
    Stamp st;
    if (!sha.is_string() || !file_stamp(dir / u8::path(rel), &st.size, &st.mtime_ns)) continue;
    entries[rel] = {{"size", st.size}, {"mtime_ns", st.mtime_ns}, {"sha256", sha}};
    verified_hashes()[u8::str(dir / u8::path(rel))] = {st, sha.get<std::string>()};
  }
  if (!entries.empty()) write_verified(dir, entries);
}

namespace {

// F-arm-pi5-01 (the reference's packs.py place / _damaged_files): an installed component whose
// file is not what its record says was unpacked (missing, cut short, replaced), or whose record is
// missing or not readable, is removed, so the install makes it again; an intact one stays. Each
// file hashed once per stamp (damaged_runtime_files).
void remove_if_damaged(const fs::path &dir, const OnBytes &on_bytes) {
  std::error_code ec;
  if (!fs::exists(dir, ec)) return;
  if (const json rec = read_record(dir); !rec.is_null() && damaged_runtime_files(dir, rec, {}, on_bytes).empty()) return;
  fs::remove_all(dir, ec);
  if (ec)
    throw EngineError(DEPZ_E_IO_ERROR, "an installed runtime is damaged and its folder could not be removed",
                      {{"folder", u8::str(dir)}, {"error", ec.message()}});
}

}  // namespace

std::function<void()> Fetcher::waiting() {
  if (!tell_.listens()) return {};
  return [this] {
    if (!tell_.in_step() &&
        !tell_.begin(DEPZ_PROGRESS_STEP_ENGINES, "", 1, 1, DEPZ_PROGRESS_DETAIL_WAITING_FOR_OTHER))
      stopped();
    tell_detail(DEPZ_PROGRESS_DETAIL_WAITING_FOR_OTHER);
  };
}

void Fetcher::place(const std::vector<Planned> &planned, const std::function<std::string(const Planned &)> &archive_of,
                    bool remove_archives) {
  struct Missing {
    const Planned *p;
    std::vector<std::string> gpu;
    bool there;  // a GPU of another generation since: its files are added to it
  };
  std::vector<std::string> dirs;
  std::vector<Missing> missing;
  for (const auto &p : planned) {
    const std::string name = p.component->dir_name(*p.file);
    dirs.push_back(name);
    std::vector<std::string> gpu = gpu_to_keep(*p.file);
    remove_if_damaged(u8::path(dir_) / "_runtimes" / name, asking(p.component->name));
    const bool there = fs::exists(u8::path(dir_) / "_runtimes" / name);
    if (there) gpu = gpu_missing(*p.component, *p.file, gpu);
    if (there && gpu.empty()) stats_.components_present++;
    else missing.push_back({&p, std::move(gpu), there});
  }
  for (size_t i = 0; i < missing.size(); i++) {
    const Missing &m = missing[i];
    tell_file(m.p->component->name, i + 1, missing.size());
    const std::string archive = archive_of(*m.p);
    if (m.there) add_gpu_files(*m.p->component, *m.p->file, archive, m.gpu);
    else extract_component(*m.p->component, *m.p->file, archive, dir_, m.gpu);
    if (remove_archives) fs::remove(u8::path(archive));
    stats_.components_installed++;
  }
  if (!dirs.empty()) write_ref(dirs);  // a bundled runtime only: nothing installed, nothing to keep
}

void Fetcher::install(const std::vector<std::string> &packs) {
  if (platform_ != host_platform())
    throw EngineError(DEPZ_E_INVALID_ARGUMENT, "install is for this host; `depz engines pack --platform` for another",
                      {{"platform", platform_}, {"host", host_platform()}});
  const auto planned = plan(packs, true);  // every refusal before any download
  progress::Step step(tell_);
  const DirLock lock(dir_, cfg_.wait_for_lock, waiting());
  place(planned, [&](const Planned &p) { return download(*p.file, u8::str(u8::path(dir_) / "_downloads")); }, true);
  step.end();
}

// The archive of `depz engines pack`: the pinned vendor files themselves (as downloaded,
// size and sha256 checked) under files/, and depz-engines-pack.json naming the packs and
// which component each file is. Nothing in it is trusted by install --from: every file is
// checked against the SDK's own manifest, then extracted as a network install extracts.
constexpr const char *kPackAbout = "depz-engines-pack.json";
constexpr const char *kPackFormat = "depz-engines-pack/2";

void Fetcher::pack(const std::vector<std::string> &packs, const std::string &archive_path) {
  const auto planned = plan(packs, false);  // for the target platform, not this host
  // Downloads are cached (and resumed) in this engines directory's _downloads/, under its lock;
  // the archive is made from a staging folder beside it.
  progress::Step step(tell_);
  const DirLock lock(dir_, cfg_.wait_for_lock, waiting());
  const fs::path staging = u8::path(dir_) / "_tmp" / ("pack." + std::to_string(process_id()));
  std::error_code ec;
  fs::remove_all(staging, ec);
  fs::create_directories(staging / "files");
  const TempFolder cleanup{staging};
  json files = json::array();
  std::vector<std::string> members = {kPackAbout};
  const size_t items = planned.size() + 1;  // and the archive itself
  uint64_t bytes = 0, written = 0;
  for (size_t i = 0; i < planned.size(); i++) {
    const Planned &p = planned[i];
    tell_file(p.component->name, i + 1, items);
    const std::string got = download(*p.file, u8::str(u8::path(dir_) / "_downloads"));
    const std::string rel = "files/" + basename_of_url(p.file->url);
    progress::beside(tell_, threads::kInstall, [&] {
      fs::copy_file(u8::path(got), staging / u8::path(rel), fs::copy_options::overwrite_existing);
    });
    if (tell_.cancelled()) stopped();
    bytes += p.file->size;
    files.push_back({{"component", p.component->name}, {"file", rel}, {"sha256", p.file->sha256}, {"size", p.file->size}});
    members.push_back(rel);
  }
  json about = {{"format", kPackFormat}, {"platform", platform_}, {"packs", packs}, {"files", files}};
  write_atomic(staging / kPackAbout, about.dump(1) + "\n");
  std::sort(members.begin(), members.end());
  const std::string tmp_archive = archive_path + ".tmp" + std::to_string(process_id());
  try {
    tell_file(u8::str(u8::path(archive_path).filename()), items, items);
    tar_write(tmp_archive, u8::str(staging), members, [&](size_t n) {
      written += n;
      if (!tell_.bytes(static_cast<int64_t>(written), static_cast<int64_t>(std::max(bytes, written)))) stopped();
    });
    fs::rename(u8::path(tmp_archive), u8::path(archive_path));
  } catch (...) {
    fs::remove(u8::path(tmp_archive), ec);
    throw;
  }
  step.end();
}

void Fetcher::install_from(const std::string &archive_path) {
  if (platform_ != host_platform())
    throw EngineError(DEPZ_E_INVALID_ARGUMENT, "install --from is for this host", {{"platform", platform_}, {"host", host_platform()}});
  progress::Step step(tell_);
  const DirLock lock(dir_, cfg_.wait_for_lock, waiting());
  const fs::path staging = u8::path(dir_) / "_tmp" / ("from." + std::to_string(process_id()));
  std::error_code ec;
  fs::remove_all(staging, ec);
  fs::create_directories(staging);
  const TempFolder cleanup{staging};
  tell_file(u8::str(u8::path(archive_path).filename()), 1, 1);
  tell_detail(DEPZ_PROGRESS_DETAIL_UNPACKING);
  tar_extract(archive_path, u8::str(staging), asking());
  if (!fs::exists(staging / kPackAbout))
    throw EngineError(DEPZ_E_INVALID_ARGUMENT, "not an archive of `depz engines pack`", {{"path", archive_path}});
  json about;
  try {
    about = read_json(staging / kPackAbout);
  } catch (const std::exception &) {
    throw EngineError(DEPZ_E_INVALID_ARGUMENT, "not an archive of `depz engines pack`", {{"path", archive_path}});
  }
  if (!about.is_object() || about.value("format", "") != kPackFormat || !about.contains("packs") ||
      !about.at("packs").is_array() || !about.contains("files") || !about.at("files").is_array())
    throw EngineError(DEPZ_E_INVALID_ARGUMENT, "not an archive of this SDK's `depz engines pack`",
                      {{"path", archive_path}, {"format", about.is_object() ? about.value("format", "") : ""}});
  const std::string platform = about.value("platform", "");
  if (platform != host_platform())
    throw EngineError(DEPZ_E_UNSUPPORTED_PLATFORM, "the archive is for another platform",
                      {{"platform", platform}, {"host", host_platform()}});
  // What this SDK's manifest pins for these packs on this host (unknown packs, the host's glibc
  // and licences refused here, as for a network install), and nothing else.
  std::vector<std::string> packs;
  for (const auto &p : about.at("packs")) {
    if (!p.is_string()) throw EngineError(DEPZ_E_INVALID_ARGUMENT, "a malformed pack name in the archive");
    packs.push_back(p.get<std::string>());
  }
  const auto planned = plan(packs, true);  // the files are the archive's
  std::map<std::string, const Planned *> by_member;
  std::set<std::string> components;
  for (const auto &p : planned) {
    by_member["files/" + basename_of_url(p.file->url)] = &p;
    components.insert(p.component->name);
  }
  for (const auto &e : about.at("files")) {
    const std::string c = e.is_object() ? e.value("component", "") : "";
    if (!components.count(c))
      throw EngineError(DEPZ_E_INVALID_ARGUMENT, "the archive names a component this SDK's manifest does not pin for its packs",
                        {{"component", c}, {"packs", packs}});
  }
  for (const auto &rel : files_under(staging))
    if (rel != kPackAbout && !by_member.count(rel))
      throw EngineError(DEPZ_E_INVALID_ARGUMENT, "the archive holds a file this SDK's manifest does not pin", {{"file", rel}});
  // Every pinned file present and the pinned one, before anything is installed.
  tell_detail(DEPZ_PROGRESS_DETAIL_CHECKING);
  for (const auto &[rel, p] : by_member) {
    const fs::path file = staging / u8::path(rel);
    if (!fs::exists(file))
      throw EngineError(DEPZ_E_NOT_FOUND, "the archive lacks a file of its packs", {{"file", rel}, {"component", p->component->name}});
    uint64_t size = 0;
    const std::string sha = sha256_file(u8::str(file), &size, asking());
    if (size != p->file->size || sha != p->file->sha256)
      throw EngineError(DEPZ_E_IO_ERROR, "a file of the archive is not the pinned one",
                        {{"file", rel}, {"component", p->component->name}, {"size", size}, {"expected_size", p->file->size},
                         {"sha256", sha}, {"expected_sha256", p->file->sha256}});
  }
  std::vector<Planned> all;
  std::map<const ComponentFile *, std::string> member_of;
  for (const auto &[rel, p] : by_member) {
    all.push_back(*p);
    member_of[p->file] = u8::str(staging / u8::path(rel));
  }
  place(all, [&](const Planned &p) { return member_of.at(p.file); }, false);
  step.end();
}

size_t Fetcher::verify() {
  DirLock lock(dir_, cfg_.wait_for_lock);
  size_t checked = 0;
  json bad = json::array();
  // The runtimes bundled with the SDK for this platform: their library is the pinned one.
  for (const auto &c : m_.components) {
    const ComponentFile *f = c.for_platform(platform_);
    if (!f || !f->bundled()) continue;
    const std::string lib = bundled_library(c, *f);
    if (lib.empty()) continue;
    checked++;
    if (sha256_file(lib) != f->sha256) bad.push_back(lib);
  }
  const fs::path runtimes = u8::path(dir_) / "_runtimes";
  std::error_code missing;  // no _runtimes/: nothing installed there
  for (const auto &e : fs::directory_iterator(runtimes, missing)) {
    if (!e.is_directory()) continue;
    const json rec = read_record(e.path());
    if (rec.is_null()) {
      bad.push_back(u8::str(e.path().filename()) + "/" + kComponentRecord);
      continue;
    }
    const json files = rec.value("files", json::object());
    for (const auto &[rel, sha] : files.items()) {
      const fs::path p = e.path() / u8::path(rel);
      checked++;
      if (!fs::exists(p) || sha256_file(u8::str(p)) != sha.get<std::string>())
        bad.push_back(u8::str(e.path().filename()) + "/" + rel);
    }
  }
  if (!bad.empty())
    throw EngineError(DEPZ_E_IO_ERROR, "installed engine files differ from what was installed",
                      {{"mismatched", bad}, {"engines_dir", dir_}});
  return checked;
}

size_t Fetcher::prune() {
  DirLock lock(dir_, cfg_.wait_for_lock);
  std::set<std::string> referenced;
  const fs::path refs = u8::path(dir_) / "_refs";
  if (fs::exists(refs))
    for (const auto &e : fs::directory_iterator(refs))
      if (e.path().extension() == ".json") {
        const json r = read_json(e.path());
        if (r.contains("components"))
          for (const auto &c : r.at("components")) referenced.insert(c.get<std::string>());
      }
  // Completed downloads: every component made from one has been extracted, so none needs it
  // (a .part stays: the next install resumes it).
  const fs::path downloads = u8::path(dir_) / "_downloads";
  if (fs::exists(downloads)) {
    std::vector<fs::path> done;
    for (const auto &e : fs::directory_iterator(downloads))
      if (e.is_regular_file() && e.path().extension() == ".download") done.push_back(e.path());
    for (const auto &p : done) {
      fs::remove(p);
      stats_.downloads_removed++;
    }
  }
  // What a run that was killed left half unpacked (the folder's lock is held: no run is at work).
  std::error_code ec;
  fs::remove_all(u8::path(dir_) / "_tmp", ec);
  size_t removed = 0;
  const fs::path runtimes = u8::path(dir_) / "_runtimes";
  if (!fs::exists(runtimes)) return 0;
  std::vector<fs::path> gone;
  for (const auto &e : fs::directory_iterator(runtimes)) {
    const std::string name = u8::str(e.path().filename());
    if (e.is_directory() && is_component_dir_name(name) && !referenced.count(name)) gone.push_back(e.path());
  }
  for (const auto &p : gone) {
    // Renamed out of _runtimes/ first: a loader never sees half a component.
    const fs::path trash = u8::path(dir_) / "_tmp" / ("prune." + u8::str(p.filename()) + "." + std::to_string(process_id()));
    fs::create_directories(trash.parent_path());
    fs::rename(p, trash);
    fs::remove_all(trash);
    removed++;
  }
  return removed;
}

json Fetcher::list() const {
  json packs = json::array();
  for (const auto &p : m_.packs) {
    bool installed = true, offered = true;
    uint64_t dl = 0, disk = 0;
    json comps = json::array();
    for (const auto &cn : p.components) {
      const Component *c = m_.component(cn);
      const ComponentFile *f = c->for_platform(platform_);
      if (!f) {
        offered = false;
        installed = false;
        comps.push_back({{"name", cn}, {"offered", false}});
        continue;
      }
      if (f->system()) {  // the operating system's: installed when the system has it, in a version this pack takes
        const SystemRuntime r = system_runtime(*c, *f);
        installed = installed && r.accepted;
        comps.push_back({{"name", cn},
                         {"version", r.version},  // the system's, not the pin
                         {"source", "system"},
                         {"system_package", f->system_package},
                         {"installed", r.accepted},
                         {"library", r.library},
                         {"download_size", 0},
                         {"disk_size", 0},
                         {"licence", c->licence_id},
                         {"licence_acceptance", false}});
        continue;
      }
      if (f->bundled()) {  // comes with the SDK: installed when its file is there
        const std::string lib = bundled_library(*c, *f);
        installed = installed && !lib.empty();
        disk += f->disk_size;
        comps.push_back({{"name", cn},
                         {"version", c->version_of(f)},
                         {"source", "bundled"},
                         {"installed", !lib.empty()},
                         {"library", lib},
                         {"download_size", 0},
                         {"disk_size", f->disk_size},
                         {"licence", c->licence_id},
                         {"licence_acceptance", false}});
        continue;
      }
      const json rec = read_record(u8::path(dir_) / "_runtimes" / c->dir_name(*f));
      const bool here = !rec.is_null();
      installed = installed && here;
      dl += f->size;
      // Per-generation files (gpu_sm): installed, the ones kept; else one generation's, the
      // largest (the driver is not asked here: listing loads nothing).
      uint64_t comp_disk = f->disk_size, gpu_disk = 0;
      json gpu_sizes = json::object(), kept = json::array();
      for (const auto &[k, g] : f->gpu_sm) {
        gpu_sizes[k] = g.disk_size;
        gpu_disk = std::max(gpu_disk, g.disk_size);
      }
      if (here && !f->gpu_sm.empty()) {
        if (rec.contains("gpu_sm") && rec.at("gpu_sm").is_array()) {
          kept = rec.at("gpu_sm");
          gpu_disk = 0;
          for (const auto &k : kept)
            if (k.is_string() && f->gpu_sm.count(k.get<std::string>())) gpu_disk += f->gpu_sm.at(k.get<std::string>()).disk_size;
        }
      }
      comp_disk += gpu_disk;
      disk += comp_disk;
      json entry = {{"name", cn},
                    {"version", c->version_of(f)},
                    {"dir", c->dir_name(*f)},
                    {"source", "download"},
                    {"installed", here},
                    {"download_size", f->size},
                    {"disk_size", comp_disk},
                    {"licence", c->licence_id},
                    {"licence_acceptance", c->licence_acceptance}};
      if (!f->gpu_sm.empty()) {
        entry["gpu_sm"] = gpu_sizes;
        if (here) entry["gpu_sm_installed"] = kept;
      }
      comps.push_back(entry);
    }
    packs.push_back({{"name", p.name},
                     {"engines", p.engines},
                     {"offered", offered},
                     {"installed", installed},
                     {"download_size", dl},
                     {"disk_size", disk},
                     {"components", comps}});
  }
  return {{"engines_dir", dir_}, {"platform", platform_}, {"packs", packs}};
}

}  // namespace depz::engines
