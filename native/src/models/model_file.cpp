// SPDX-License-Identifier: Apache-2.0
//
// Model files into the cache: the reference's inference/model_file.py and
// inference/_download.py.
#include "common/read_json.hpp"
#include "models/model_file.hpp"

#include <nlohmann/json.hpp>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <chrono>
#include <mutex>
#include <sstream>
#include <system_error>
#include <thread>

#if defined(_WIN32)
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <random>
#endif

#include "engines/archive.hpp"
#include "engines/errors.hpp"
#include "engines/fetcher.hpp"
#include "engines/file_lock.hpp"
#include "engines/sha256.hpp"
#include "net/http.hpp"
#include "common/u8path.hpp"

namespace fs = std::filesystem;
using depz::engines::EngineError;
using depz::engines::FileLock;

namespace depz::models {

namespace {

const char kResolver[] = "https://depz.ai/api/public/get-model-file-link";

struct Resolver {
  std::mutex mutex;
  std::string url;                          // "" : kResolver
  std::map<std::string, std::string> links;  // slug -> link (the per-process cache)
  std::vector<int> retry_delays_ms = kModelRetryDelaysMs;
};

Resolver &resolver() {
  static Resolver *r = new Resolver();
  return *r;
}

std::string quote(const std::string &s) {  // urllib.parse.quote(s, safe="")
  static const char hex[] = "0123456789ABCDEF";
  std::string out;
  for (unsigned char c : s) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' ||
        c == '-' || c == '~') {
      out += static_cast<char>(c);
    } else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 15];
    }
  }
  return out;
}

std::string meta_path(const std::string &target) { return target + ".meta.json"; }

std::optional<nlohmann::json> read_meta(const std::string &target) {
  std::ifstream in(u8::path(meta_path(target)), std::ios::binary);
  if (!in) return std::nullopt;
  std::stringstream ss;
  ss << in.rdbuf();
  const nlohmann::json j = try_read_json<nlohmann::json>(ss.str());
  if (j.is_discarded() || !j.is_object()) return std::nullopt;
  return j;
}

// A fresh temp file next to target: <target>.<random>.part (same filesystem: the rename is atomic).
std::string unique_temp_path(const std::string &target) {
#if defined(_WIN32)
  for (int i = 0;; i++) {
    const std::string p = target + "." + std::to_string(std::rand()) + std::to_string(i) + ".part";
    std::FILE *f = u8::fopen(p, "wbx");
    if (f) {
      std::fclose(f);
      return p;
    }
    if (i > 100) throw EngineError(DEPZ_E_IO_ERROR, "no temporary file next to the target", {{"path", target}});
  }
#else
  // With the permissions of any new file (mkstemp's are the owner's only): it becomes the model,
  // and a cache folder two users share is read by both.
  std::random_device random;
  for (;;) {
    char name[16];
    std::snprintf(name, sizeof name, ".%08x", static_cast<unsigned>(random()));
    const std::string p = target + name + ".part";
    const int fd = open(p.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0666);
    if (fd >= 0) {
      close(fd);
      return p;
    }
    if (errno != EEXIST) throw EngineError(DEPZ_E_IO_ERROR, "no temporary file next to the target", {{"path", target}});
  }
#endif
}

void remove_quietly(const std::string &p) {
  std::error_code ec;
  fs::remove(u8::path(p), ec);
}

// <target>.*.part and <target>.part: only while holding the target's lock.
void remove_stale_parts(const std::string &target) {
  const fs::path t = u8::path(target);
  const std::string prefix = u8::str(t.filename()) + ".";
  std::error_code ec;
  for (fs::directory_iterator it(t.parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
    const std::string name = u8::str(it->path().filename());
    if (name.size() > prefix.size() + 5 && name.rfind(prefix, 0) == 0 && name.size() >= 5 &&
        name.compare(name.size() - 5, 5, ".part") == 0)
      remove_quietly(u8::str(it->path()));
  }
  remove_quietly(target + ".part");
}


std::string resolve_link(const std::string &slug) {
  Resolver &r = resolver();
  std::string base;
  {
    std::lock_guard<std::mutex> lock(r.mutex);
    if (auto it = r.links.find(slug); it != r.links.end()) return it->second;
    base = r.url.empty() ? kResolver : r.url;
  }
  std::string body;
  net::FetchRequest req;
  req.url = base + "?slug=" + quote(slug);
  req.sink = [&](const void *data, size_t n) {
    body.append(static_cast<const char *>(data), n);
    return body.size() < (1u << 20);
  };
  try {
    net::fetch(req);
  } catch (const EngineError &e) {
    nlohmann::json d = e.details();
    d["slug"] = slug;
    const std::string why = e.what();
    // no connection: said as it is (the reference's _resolve_url), the slug in the details
    if (e.code() == DEPZ_E_DOWNLOAD_FAILED && net::nothing_reached(why))
      throw EngineError(DEPZ_E_DOWNLOAD_FAILED, why, d);
    throw EngineError(e.code() == DEPZ_E_UNAVAILABLE ? DEPZ_E_UNAVAILABLE : DEPZ_E_DOWNLOAD_FAILED,
                      "failed to resolve slug '" + slug + "': " + why, d);
  }
  const nlohmann::json j = try_read_json<nlohmann::json>(body);
  std::string link;
  if (!j.is_discarded() && j.is_object() && j.contains("link") && j["link"].is_string()) link = j["link"];
  if (link.empty())
    throw EngineError(DEPZ_E_DOWNLOAD_FAILED, "failed to resolve slug '" + slug + "': no link in the answer",
                      {{"slug", slug}, {"status", nullptr}});
  std::lock_guard<std::mutex> lock(r.mutex);
  r.links[slug] = link;
  return link;
}

// What has arrived of a download, kept from one try to the next.
struct Arrived {
  std::FILE *file = nullptr;
  std::string path;
  engines::Sha256 sha;
  uint64_t done = 0;

  Arrived(const std::string &dest) : path(dest) { restart(); }
  ~Arrived() {
    if (file) std::fclose(file);
  }
  Arrived(const Arrived &) = delete;
  Arrived &operator=(const Arrived &) = delete;

  void restart() {
    if (file) std::fclose(file);
    file = u8::fopen_from_start(path);
    if (file == nullptr) fail();
    sha = engines::Sha256();
    done = 0;
  }
  // (size, sha256) of what was written.
  std::pair<uint64_t, std::string> finish() {
    const int closed = std::fclose(file);
    file = nullptr;
    if (closed != 0) fail();
    return {done, sha.hex()};
  }
  [[noreturn]] void fail() const { throw EngineError(DEPZ_E_IO_ERROR, "the file cannot be written", {{"path", path}}); }
};

// Streams url into `to`, from what an earlier try left there (the whole file's sha256 decides at the end).
void http_download(const std::string &url, Arrived &to, const DownloadProgress &progress,
                   std::optional<uint64_t> expected) {
  if (to.done > 0 && expected && to.done == *expected) return;  // cut after the last byte
  bool bad = false;
  net::FetchRequest req;
  req.url = url;
  req.offset = to.done;
  req.sink = [&](const void *data, size_t n) {
    if (std::fwrite(data, 1, n, to.file) != n) {
      bad = true;
      return false;
    }
    to.sha.update(data, n);
    to.done += n;
    return true;
  };
  if (progress)
    req.progress = [&](uint64_t d, uint64_t total) {
      const int64_t t = total > 0 ? static_cast<int64_t>(total) : expected ? static_cast<int64_t>(*expected) : -1;
      return progress(static_cast<int64_t>(d), t);
    };
  try {
    net::fetch(req);
  } catch (const EngineError &e) {
    if (bad) to.fail();
    // it sends the whole file only (or does not have the rest): from the start, now
    const auto &d = e.details();
    const long status = d.contains("http_status") && d["http_status"].is_number() ? d["http_status"].get<long>() : 0;
    if (req.offset == 0 || !(std::string(e.what()) == "the server does not resume downloads" || status == 416)) throw;
    to.restart();
    http_download(url, to, progress, expected);
  }
}

// _fetch_once: the slug resolved, the payload streamed into dest; a link kept from before that
// answers 403 / 404 (an expired signed link, a moved file) is resolved once again.
void fetch_slug_once(const ModelFile &f, Arrived &to, const DownloadProgress &progress, const std::string &index,
                     const LogSink &log) {
  bool was_kept = false;
  if (index.empty()) {
    std::lock_guard<std::mutex> lock(resolver().mutex);
    was_kept = resolver().links.count(f.slug) > 0;
  }
  std::string url = url_of(f.slug, index);
  // Without the query: a signed link's signature does not belong in a log.
  if (log) log(20, "downloading " + url.substr(0, url.find('?')) + " (slug=" + f.slug + ") -> " + to.path +
                   (to.done > 0 ? ", from byte " + std::to_string(to.done) : std::string()));
  try {
    try {
      return http_download(url, to, progress, f.size_bytes);
    } catch (const EngineError &e) {
      const auto &d = e.details();
      const long status = d.contains("http_status") && d["http_status"].is_number() ? d["http_status"].get<long>() : 0;
      if (!(e.code() == DEPZ_E_DOWNLOAD_FAILED && was_kept && (status == 403 || status == 404))) throw;
      if (log)
        log(20, "cached link for slug " + f.slug + " answered HTTP " + std::to_string(status) +
                    " - resolving it again");
      url = url_of(f.slug, index, true);
      return http_download(url, to, progress, f.size_bytes);
    }
  } catch (const EngineError &e) {
    if (e.code() != DEPZ_E_DOWNLOAD_FAILED && e.code() != DEPZ_E_NOT_FOUND) throw;
    nlohmann::json d = e.details();
    d["slug"] = f.slug;
    if (!d.contains("status")) d["status"] = d.contains("http_status") ? d["http_status"] : nlohmann::json(nullptr);
    const std::string why = e.what();
    // no connection: said as it is (the reference's _fetch), the request names the model
    if (e.code() == DEPZ_E_DOWNLOAD_FAILED && net::nothing_reached(why))
      throw EngineError(DEPZ_E_DOWNLOAD_FAILED, why, d);
    throw EngineError(DEPZ_E_DOWNLOAD_FAILED, "download of slug '" + f.slug + "' failed: " + why, d);
  }
}

// _fetch: tried again after each wait when it broke on the way (no answer, a cut, a 5xx, 408 or
// 429; another 4xx is the answer), from the bytes that have arrived: a name lookup that fails once must not cost a board its engine.
std::pair<uint64_t, std::string> fetch_slug(const ModelFile &f, const std::string &dest,
                                            const DownloadProgress &progress, const std::string &index,
                                            const LogSink &log) {
  std::vector<int> delays;
  {
    std::lock_guard<std::mutex> lock(resolver().mutex);
    delays = resolver().retry_delays_ms;
  }
  Arrived to(dest);
  using Clock = std::chrono::steady_clock;
  // Told before anything has answered, too: a program then shows that it downloads, not nothing.
  const auto tell = [&] {
    if (progress && !progress(static_cast<int64_t>(to.done), f.size_bytes ? static_cast<int64_t>(*f.size_bytes) : -1))
      throw EngineError(DEPZ_E_ABORTED, "the download was stopped", {{"slug", f.slug}});
  };
  auto reached = Clock::now();  // when bytes last came, or the first try began
  tell();
  for (const int delay : delays) {
    const uint64_t had = to.done;
    try {
      fetch_slug_once(f, to, progress, index, log);
      return to.finish();
    } catch (const EngineError &e) {
      const std::string where = index.empty() ? kResolver : index;
      if (e.code() != DEPZ_E_DOWNLOAD_FAILED || !engines::download_retryable(where, e.details(), e.what())) throw;
      if (to.done != had) reached = Clock::now();
      const std::chrono::duration<double> waited = Clock::now() - reached;
      if (net::nothing_reached(e.what()) && waited.count() >= net::limits().unreachable_s) throw;
      if (log) log(20, std::string(e.what()) + ": trying again in " + std::to_string(delay) + " ms");
    }
    const auto end = Clock::now() + std::chrono::milliseconds(delay);
    for (auto now = Clock::now(); now < end; now = Clock::now()) {
      std::this_thread::sleep_for(std::min<Clock::duration>(engines::kRetryWaitSlice, end - now));
      tell();
    }
  }
  fetch_slug_once(f, to, progress, index, log);
  return to.finish();
}

void write_meta(const std::string &target, uint64_t size, const std::string &sha256, const std::string &slug) {
  const std::string path = meta_path(target);
  const std::string tmp = unique_temp_path(path);
  // json.dumps' default form, as the reference writes it
  const std::string text = "{\"size\": " + std::to_string(size) + ", \"sha256\": " + nlohmann::json(sha256).dump() +
                           ", \"slug\": " + nlohmann::json(slug).dump() + "}";
  std::FILE *f = u8::fopen(tmp, "wb");
  const bool ok = f != nullptr && std::fwrite(text.data(), 1, text.size(), f) == text.size();
  if (f) std::fclose(f);
  std::error_code ec;
  if (ok) fs::rename(u8::path(tmp), u8::path(path), ec);
  if (!ok || ec) {
    remove_quietly(tmp);
    throw EngineError(DEPZ_E_IO_ERROR, "the sidecar cannot be written", {{"path", path}});
  }
}

void download_locked(const ModelFile &f, const std::string &target, const DownloadProgress &progress,
                     const std::string &index, const LogSink &log) {
  remove_stale_parts(target);
  const std::string tmp = unique_temp_path(target);
  const std::string arch = f.archive_member ? unique_temp_path(target) : std::string();
  try {
    uint64_t size = 0;
    std::string digest;
    if (!f.archive_member) {
      std::tie(size, digest) = fetch_slug(f, tmp, progress, index, log);
    } else {
      const std::string arch_digest = fetch_slug(f, arch, progress, index, log).second;
      if (f.archive_sha256 && arch_digest != *f.archive_sha256)
        throw EngineError(DEPZ_E_DOWNLOAD_FAILED,
                          "archive sha256 mismatch for slug '" + f.slug + "': expected " + *f.archive_sha256 +
                              ", got " + arch_digest,
                          {{"slug", f.slug}, {"status", nullptr}});
      try {
        digest = engines::zip_extract_member(arch, *f.archive_member, tmp, &size);
      } catch (const EngineError &e) {
        const nlohmann::json &d0 = e.details();
        const bool unreadable = e.code() == DEPZ_E_IO_ERROR && d0.contains("path") && d0["path"] == arch;
        if (e.code() == DEPZ_E_IO_ERROR && !unreadable) throw;  // the cache cannot be written
        nlohmann::json d = d0;
        d["slug"] = f.slug;
        d["status"] = nullptr;
        throw EngineError(DEPZ_E_DOWNLOAD_FAILED,
                          unreadable ? "archive for slug '" + f.slug + "' is not a readable ZIP"
                                     : "archive for slug '" + f.slug + "': " + e.what(),
                          d);
      }
      remove_quietly(arch);
    }
    if (f.size_bytes && size != *f.size_bytes)
      throw EngineError(DEPZ_E_DOWNLOAD_FAILED,
                        "size mismatch for slug '" + f.slug + "': expected " + std::to_string(*f.size_bytes) +
                            " bytes, got " + std::to_string(size),
                        {{"slug", f.slug}, {"status", nullptr}});
    if (f.sha256 && digest != *f.sha256)
      throw EngineError(DEPZ_E_DOWNLOAD_FAILED,
                        "sha256 mismatch for slug '" + f.slug + "': expected " + *f.sha256 + ", got " + digest,
                        {{"slug", f.slug}, {"status", nullptr}});
    // The old sidecar first: a process that dies between the two renames leaves a file
    // without a sidecar (accepted on its size), never one a stale sidecar contradicts.
    remove_quietly(meta_path(target));
    std::error_code ec;
    fs::rename(u8::path(tmp), u8::path(target), ec);
    if (ec) throw EngineError(DEPZ_E_IO_ERROR, "the file cannot be put in place", {{"path", target}});
    write_meta(target, size, digest, f.slug);
  } catch (...) {
    remove_quietly(tmp);
    if (!arch.empty()) remove_quietly(arch);
    throw;
  }
  remove_quietly(tmp);
  if (!arch.empty()) remove_quietly(arch);
}

}  // namespace

bool is_cached(const ModelFile &f, const std::string &target) {
  std::error_code ec;
  const fs::file_status st = fs::status(u8::path(target), ec);
  if (ec || !fs::is_regular_file(st)) return false;
  const uint64_t size = fs::file_size(u8::path(target), ec);
  if (ec) return false;
  if (f.size_bytes && size != *f.size_bytes) return false;
  if (const auto meta = read_meta(target)) {
    const auto s = meta->find("size");
    if (s == meta->end() || !s->is_number_integer() || s->get<uint64_t>() != size) return false;
    const auto slug = meta->find("slug");
    if (slug != meta->end() && !slug->is_null() && !(slug->is_string() && slug->get<std::string>() == f.slug))
      return false;
  }
  return true;
}

void resolve(const ModelFile &f, const std::string &target, const DownloadProgress &progress,
             const std::string &index, const LogSink &log) {
  if (is_cached(f, target)) return;
  std::error_code ec;
  fs::create_directories(u8::path(target).parent_path(), ec);
  if (ec) throw EngineError(DEPZ_E_IO_ERROR, "the cache folder cannot be made", {{"path", target}});
  // engines/file_lock.hpp: flock; LockFileEx on Windows. Another process may hold it for a whole download:
  // the wait is in slices, and the program is asked between them whether to go on.
  std::optional<FileLock> lock;
  while (!lock.emplace(target + ".lock", false).held()) {
    if (progress && !progress(0, f.size_bytes ? static_cast<int64_t>(*f.size_bytes) : -1))
      throw EngineError(DEPZ_E_ABORTED, "the download was stopped", {{"slug", f.slug}});
    std::this_thread::sleep_for(engines::kRetryWaitSlice);
  }
  if (is_cached(f, target)) return;  // another process fetched it while this one waited
  download_locked(f, target, progress, index, log);
}

std::string url_of(const std::string &slug, const std::string &index, bool reresolve) {
  if (!index.empty()) {
    std::string base = index;
    while (!base.empty() && base.back() == '/') base.pop_back();
    return base + "/" + quote(slug);
  }
  if (reresolve) {
    std::lock_guard<std::mutex> lock(resolver().mutex);
    resolver().links.erase(slug);
  }
  return resolve_link(slug);
}

void set_resolver_url_for_tests(const std::string &url) {
  std::lock_guard<std::mutex> lock(resolver().mutex);
  resolver().url = url;
  resolver().links.clear();
}

void set_retry_delays_for_tests(const std::vector<int> &ms) {
  std::lock_guard<std::mutex> lock(resolver().mutex);
  resolver().retry_delays_ms = ms;
}

}  // namespace depz::models
