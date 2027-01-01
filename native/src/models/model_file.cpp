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
#include <algorithm>
#include <utility>
#include <thread>
#include <tuple>

#if defined(_WIN32)
#include <io.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <random>
#endif

#include "engines/archive.hpp"
#include "engines/errors.hpp"
#include "engines/fetcher.hpp"
#include "engines/file_lock.hpp"
#include "engines/not_written.hpp"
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
    if (errno != EEXIST) throw engines::not_written("no temporary file next to the target", target, errno);
  }
#endif
}

void remove_quietly(const std::string &p) {
  std::error_code ec;
  fs::remove(u8::path(p), ec);
}

bool ends_with_part(const std::string &name) {
  return name.size() > 5 && name.compare(name.size() - 5, 5, ".part") == 0;
}

// <target>.*.part and <target>.part but `keep`: only while holding the target's lock.
void remove_stale_parts(const std::string &target, const std::string &keep) {
  const fs::path t = u8::path(target);
  const std::string prefix = u8::str(t.filename()) + ".";
  std::error_code ec;
  for (fs::directory_iterator it(t.parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
    const std::string name = u8::str(it->path().filename());
    if (name.size() > prefix.size() + 5 && name.rfind(prefix, 0) == 0 && ends_with_part(name) &&
        name != u8::str(u8::path(keep).filename()))
      remove_quietly(u8::str(it->path()));
  }
  remove_quietly(target + ".part");
}

// The payload's bytes whose SHA-256 the catalog gives: the file, or the ZIP it is in ("" when it gives none).
std::string payload_sha256(const ModelFile &f) {
  return (f.archive_member ? f.archive_sha256 : f.sha256).value_or("");
}

// The SHA-256 that decides in the end whether a payload was right: its own, else its member's (most ZIPs of the
// catalog have none of their own). "": nothing would find out a wrong one, so no call goes on from it.
std::string deciding_sha256(const ModelFile &f) {
  const std::string own = payload_sha256(f);
  return own.empty() ? f.sha256.value_or("") : own;
}

// Where a payload arrives.
std::string part_path(const ModelFile &f, const std::string &target) {
  engines::Sha256 key;
  const std::string text = f.slug + "\n" + deciding_sha256(f);
  key.update(text.data(), text.size());
  return target + "." + key.hex().substr(0, 16) + ".part";
}

// The file's bytes are on the disk when it returns true: a name given to it afterwards never shows a file
// whose bytes a power cut took.
bool to_disk(std::FILE *f) {
  if (std::fflush(f) != 0) return false;
#if defined(_WIN32)
  return _commit(_fileno(f)) == 0;
#else
  return fsync(fileno(f)) == 0 || errno == EINVAL;  // a file system that has no such thing
#endif
}

// A rename is on the disk (as far as the system lets one say so).
void folder_to_disk([[maybe_unused]] const fs::path &folder) {
#if !defined(_WIN32)
  if (const int fd = open(folder.c_str(), O_RDONLY | O_CLOEXEC); fd >= 0) {
    (void)fsync(fd);
    close(fd);
  }
#endif
}

[[noreturn]] void stopped(const std::string &slug) {
  throw EngineError(DEPZ_E_ABORTED, "the download was stopped", {{"slug", slug}});
}

// Asks after every kPieceBytes of hashing or unpacking.
engines::OnBytes asking(progress::Teller &tell, const std::string &slug) {
  if (!tell.listens()) return {};
  return [&tell, slug, since = uint64_t{0}](size_t n) mutable {
    since += n;
    if (since < progress::kPieceBytes) return;
    since = 0;
    if (!tell.going()) stopped(slug);
  };
}

std::string resolve_link(const std::string &slug, progress::Teller *tell) {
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
  if (tell != nullptr && tell->listens()) req.progress = [tell](uint64_t, uint64_t) { return tell->going(); };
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

// What has arrived of a payload: in its .part, kept from one try to the next and, when a hash decides over it,
// from one call to the next.
struct Arrived {
  std::FILE *file = nullptr;
  std::string path;
  engines::Sha256 sha;  // of what stands in the file, read back from it
  uint64_t done = 0;

  // go_on: from what an earlier call left there, hashed now.
  Arrived(const std::string &part, bool go_on, progress::Teller &tell, const std::string &slug) : path(part) {
    std::error_code ec;
    const uint64_t there = go_on ? fs::file_size(u8::path(path), ec) : 0;
    if (go_on && !ec && there > 0) {
      if (there >= progress::kPieceBytes && !tell.detail(DEPZ_PROGRESS_DETAIL_CHECKING)) stopped(slug);
      if (hash_what_is_there(asking(tell, slug)) && (file = u8::fopen(path, "ab")) != nullptr) return;
      remove_quietly(path);  // not to be read or not to be written (another user's): a new one
    }
    restart();
  }
  ~Arrived() {
    if (file) std::fclose(file);
    if (back_) std::fclose(back_);
  }
  Arrived(const Arrived &) = delete;
  Arrived &operator=(const Arrived &) = delete;

  void restart() {
    if (file) std::fclose(file);
    if (back_) std::fclose(std::exchange(back_, nullptr));
    file = u8::fopen(path, "wb");
    if (file == nullptr) fail(errno);
    sha = engines::Sha256();
    done = hashed_ = 0;
  }
  void write(const void *data, size_t n) {
    if (std::fwrite(data, 1, n, file) != n) fail(errno);
    done += n;
    if (done - hashed_ >= progress::kPieceBytes) take_piece();
  }
  // (size, sha256) of the file, which is on the disk now.
  std::pair<uint64_t, std::string> finish() {
    take_piece();
    const bool there = to_disk(file);
    const int failed = errno;
    if (!there) fail(failed);
    const int closed = std::fclose(std::exchange(file, nullptr));
    if (closed != 0) fail(errno);
    std::error_code ec;
    if (fs::file_size(u8::path(path), ec) != done || ec) fail(0);
    return {done, sha.hex()};
  }
  [[noreturn]] void fail(int error_number) const {
    throw engines::not_written("the file cannot be written", path, error_number);
  }

 private:
  // What was written since the last piece goes into the file and is hashed from there: a write that failed on
  // the way, whenever it did, is never taken for done.
  void take_piece() {
    if (std::fflush(file) != 0) fail(errno);
#if defined(__linux__) && !defined(__ANDROID__)
    // On its way to the disk while the network is waited for, so that finish() has little left to wait for.
    (void)sync_file_range(fileno(file), static_cast<off64_t>(hashed_), static_cast<off64_t>(done - hashed_),
                          SYNC_FILE_RANGE_WRITE);
#endif
    if (back_ == nullptr && (back_ = u8::fopen(path, "rb")) == nullptr) fail(errno);
    std::clearerr(back_);  // the end of the last piece
    while (hashed_ < done) {
      const size_t n = std::fread(buf_.data(), 1, static_cast<size_t>(std::min<uint64_t>(buf_.size(), done - hashed_)), back_);
      if (n == 0) fail(std::ferror(back_) != 0 ? errno : 0);
      sha.update(buf_.data(), n);
      hashed_ += n;
    }
  }
  bool hash_what_is_there(const engines::OnBytes &on_bytes) {
    if ((back_ = u8::fopen(path, "rb")) == nullptr) return false;
    for (size_t n; (n = std::fread(buf_.data(), 1, buf_.size(), back_)) > 0;) {
      sha.update(buf_.data(), n);
      done += n;
      if (on_bytes) on_bytes(n);
    }
    hashed_ = done;
    return std::ferror(back_) == 0;
  }
  std::FILE *back_ = nullptr;  // the same file, read
  uint64_t hashed_ = 0;
  std::vector<char> buf_ = std::vector<char>(1 << 16);
};

// Streams url into `to`, from what an earlier try left there (the whole file's sha256 decides at the end).
void http_download(const std::string &url, Arrived &to, progress::Teller &tell, std::optional<uint64_t> expected) {
  if (to.done > 0 && expected && to.done == *expected) return;  // cut after the last byte
  std::optional<EngineError> bad;  // libcurl is C: nothing is thrown through it
  net::FetchRequest req;
  req.url = url;
  req.offset = to.done;
  req.sink = [&](const void *data, size_t n) {
    try {
      to.write(data, n);
    } catch (const EngineError &e) {
      bad = e;
      return false;
    }
    return true;
  };
  if (tell.listens())
    req.progress = [&](uint64_t, uint64_t total) {
      return tell.bytes(static_cast<int64_t>(to.done), total > 0  ? static_cast<int64_t>(total)
                                                       : expected ? static_cast<int64_t>(*expected)
                                                                  : -1);
    };
  try {
    net::fetch(req);
  } catch (const EngineError &e) {
    if (bad) throw *bad;
    // it sends the whole file only (or does not have the rest): from the start, now
    const auto &d = e.details();
    const long status = d.contains("http_status") && d["http_status"].is_number() ? d["http_status"].get<long>() : 0;
    if (req.offset == 0 || !(std::string(e.what()) == "the server does not resume downloads" || status == 416)) throw;
    to.restart();
    http_download(url, to, tell, expected);
  }
}

// _fetch_once: the slug resolved, the payload streamed into dest; a link kept from before that
// answers 403 / 404 (an expired signed link, a moved file) is resolved once again.
void fetch_slug_once(const ModelFile &f, Arrived &to, progress::Teller &tell, const std::string &index,
                     const LogSink &log) {
  // the size of a ZIP is not in the catalog: the server says it
  const std::optional<uint64_t> expected = f.archive_member ? std::nullopt : f.size_bytes;
  bool was_kept = false;
  if (index.empty()) {
    std::lock_guard<std::mutex> lock(resolver().mutex);
    was_kept = resolver().links.count(f.slug) > 0;
  }
  std::string url = url_of(f.slug, index, false, &tell);
  // Without the query: a signed link's signature does not belong in a log.
  if (log) log(20, "downloading " + url.substr(0, url.find('?')) + " (slug=" + f.slug + ") -> " + to.path +
                   (to.done > 0 ? ", from byte " + std::to_string(to.done) : std::string()));
  try {
    try {
      return http_download(url, to, tell, expected);
    } catch (const EngineError &e) {
      const auto &d = e.details();
      const long status = d.contains("http_status") && d["http_status"].is_number() ? d["http_status"].get<long>() : 0;
      if (!(e.code() == DEPZ_E_DOWNLOAD_FAILED && was_kept && (status == 403 || status == 404))) throw;
      if (log)
        log(20, "cached link for slug " + f.slug + " answered HTTP " + std::to_string(status) +
                    " - resolving it again");
      url = url_of(f.slug, index, true, &tell);
      return http_download(url, to, tell, expected);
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
std::pair<uint64_t, std::string> fetch_slug(const ModelFile &f, Arrived &to, progress::Teller &tell,
                                            const std::string &index, const LogSink &log) {
  std::vector<int> delays;
  {
    std::lock_guard<std::mutex> lock(resolver().mutex);
    delays = resolver().retry_delays_ms;
  }
  using Clock = std::chrono::steady_clock;
  // Told before anything has answered, too: a program then shows that it downloads, not nothing.
  const auto ask = [&] {
    if (!tell.bytes(static_cast<int64_t>(to.done),
                    f.size_bytes && !f.archive_member ? static_cast<int64_t>(*f.size_bytes) : -1))
      stopped(f.slug);
  };
  auto reached = Clock::now();  // when bytes last came, or the first try began
  ask();
  for (const int delay : delays) {
    const uint64_t had = to.done;
    try {
      fetch_slug_once(f, to, tell, index, log);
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
      ask();
    }
  }
  fetch_slug_once(f, to, tell, index, log);
  return to.finish();
}

void write_meta(const std::string &target, uint64_t size, const std::string &sha256, const std::string &slug) {
  const std::string path = meta_path(target);
  const std::string tmp = unique_temp_path(path);
  // json.dumps' default form, as the reference writes it
  const std::string text = "{\"size\": " + std::to_string(size) + ", \"sha256\": " + nlohmann::json(sha256).dump() +
                           ", \"slug\": " + nlohmann::json(slug).dump() + "}";
  std::FILE *f = u8::fopen(tmp, "wb");
  bool ok = f != nullptr && std::fwrite(text.data(), 1, text.size(), f) == text.size();
  int failed = ok ? 0 : errno;
  if (f && std::fclose(f) != 0 && ok) ok = false, failed = errno;
  std::error_code ec;
  if (ok) fs::rename(u8::path(tmp), u8::path(path), ec);
  if (!ok || ec) {
    const EngineError e = engines::not_written("the sidecar cannot be written", path, ok ? ec.default_error_condition().value() : failed);
    remove_quietly(tmp);
    throw e;
  }
}

void say_damaged(const ModelFile &f, const LogSink &log) {
  if (log) log(30, "what an earlier download left of slug " + f.slug + " was damaged: downloading the whole file");
}

// The payload, whole and right, in `part`: its size and hash. had: how much of it an earlier call had left there.
std::pair<uint64_t, std::string> fetch_payload(const ModelFile &f, const std::string &part, bool go_on, uint64_t &had,
                                               progress::Teller &tell, const std::string &index, const LogSink &log) {
  const std::string want = payload_sha256(f);
  const bool kept = !deciding_sha256(f).empty();
  for (bool from_before = go_on && kept;; from_before = false) {
    std::pair<uint64_t, std::string> got;
    had = 0;
    try {
      Arrived to(part, from_before, tell, f.slug);
      had = to.done;
      engines::Sha256 so_far = to.sha;
      got = had > 0 && so_far.hex() == want ? to.finish()  // all of it was there
                                            : fetch_slug(f, to, tell, index, log);
      if (!tell.detail(DEPZ_PROGRESS_DETAIL_CHECKING)) stopped(f.slug);
    } catch (const EngineError &e) {
      // a disk that is full, or cannot be written: nothing stays on it
      std::error_code ec;
      if (!kept || e.code() == DEPZ_E_IO_ERROR || fs::file_size(u8::path(part), ec) == 0) remove_quietly(part);
      throw;
    }
    const bool right = (want.empty() || got.second == want) &&
                       (f.archive_member || !f.size_bytes || got.first == *f.size_bytes);
    if (right) return got;
    remove_quietly(part);  // a wrong file is never gone on from
    if (had == 0) {
      if (!f.archive_member && f.size_bytes && got.first != *f.size_bytes)
        throw EngineError(DEPZ_E_DOWNLOAD_FAILED,
                          "size mismatch for slug '" + f.slug + "': expected " + std::to_string(*f.size_bytes) +
                              " bytes, got " + std::to_string(got.first),
                          {{"slug", f.slug}, {"status", nullptr}});
      throw EngineError(DEPZ_E_DOWNLOAD_FAILED,
                        (f.archive_member ? "archive sha256 mismatch for slug '" : "sha256 mismatch for slug '") +
                            f.slug + "': expected " + want + ", got " + got.second,
                        {{"slug", f.slug}, {"status", nullptr}});
    }
    say_damaged(f, log);
  }
}

// The model out of its ZIP `part`, whole, right and on the disk in `whole`: its size and hash.
std::pair<uint64_t, std::string> take_member(const ModelFile &f, const std::string &part, const std::string &whole,
                                             progress::Teller &tell) {
  uint64_t size = 0;
  std::string digest;
  try {
    digest = engines::zip_extract_member(part, *f.archive_member, whole, &size, asking(tell, f.slug));
  } catch (const EngineError &e) {
    const nlohmann::json &d0 = e.details();
    const bool unreadable = e.code() == DEPZ_E_IO_ERROR && d0.contains("path") && d0["path"] == part;
    if (e.code() == DEPZ_E_ABORTED || (e.code() == DEPZ_E_IO_ERROR && !unreadable))
      throw;  // cancelled; the cache cannot be written
    nlohmann::json d = d0;
    d["slug"] = f.slug;
    d["status"] = nullptr;
    throw EngineError(DEPZ_E_DOWNLOAD_FAILED,
                      unreadable ? "archive for slug '" + f.slug + "' is not a readable ZIP"
                                 : "archive for slug '" + f.slug + "': " + e.what(),
                      d);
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
  std::FILE *out = u8::fopen(whole, "r+b");
  const bool there = out != nullptr && to_disk(out);
  const int failed = errno;
  if (out != nullptr) std::fclose(out);
  std::error_code ec;
  if (!there) throw engines::not_written("the file cannot be written", whole, failed);
  if (fs::file_size(u8::path(whole), ec) != size || ec)
    throw engines::not_written("the file cannot be written", whole, 0);
  return {size, digest};
}

void download_locked(const ModelFile &f, const std::string &target, progress::Teller &tell, const std::string &index,
                     const LogSink &log) {
  const std::string part = part_path(f, target);
  remove_stale_parts(target, part);
  std::string whole = part;
  uint64_t size = 0;
  std::string digest;
  // False: this ZIP is not the model's. Another failure is thrown; a cancel keeps the ZIP for the next call.
  std::optional<EngineError> wrong;
  const auto taken = [&] {
    whole = unique_temp_path(target);
    try {
      std::tie(size, digest) = take_member(f, part, whole, tell);
      return true;
    } catch (const EngineError &e) {
      remove_quietly(whole);
      if (e.code() != DEPZ_E_DOWNLOAD_FAILED) {
        if (e.code() != DEPZ_E_ABORTED || deciding_sha256(f).empty()) remove_quietly(part);
        throw;
      }
      wrong = e;
      return false;
    }
  };
  // A ZIP without a hash of its own: what an earlier call left may be all of it (a cancel while it was unpacked).
  const bool member_decides = f.archive_member && payload_sha256(f).empty() && f.sha256;
  std::error_code none;
  if (!(member_decides && fs::file_size(u8::path(part), none) > 0 && !none && taken())) {
    for (bool go_on = true;; go_on = false) {
      uint64_t had = 0;
      std::tie(size, digest) = fetch_payload(f, part, go_on, had, tell, index, log);
      if (!f.archive_member) break;
      if (!tell.detail(DEPZ_PROGRESS_DETAIL_UNPACKING)) stopped(f.slug);  // the ZIP stays for the next call
      if (taken()) break;
      remove_quietly(part);
      if (!member_decides || had == 0) throw *wrong;
      say_damaged(f, log);
    }
  }
  // The old sidecar first: a process that dies between the two renames leaves a file
  // without a sidecar (accepted on its size), never one a stale sidecar contradicts.
  remove_quietly(meta_path(target));
  std::error_code ec;
  fs::rename(u8::path(whole), u8::path(target), ec);
  if (whole != part || ec) remove_quietly(part);
  if (ec) {
    remove_quietly(whole);
    throw EngineError(DEPZ_E_IO_ERROR, "the file cannot be put in place", {{"path", target}});
  }
  folder_to_disk(u8::path(target).parent_path());
  write_meta(target, size, digest, f.slug);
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

void resolve(const ModelFile &f, const std::string &target, progress::Teller &tell, const std::string &index,
             const LogSink &log) {
  if (is_cached(f, target)) return;
  std::error_code ec;
  fs::create_directories(u8::path(target).parent_path(), ec);
  if (ec) throw engines::not_written("the cache folder cannot be made", target, ec.default_error_condition().value());
  // engines/file_lock.hpp: flock; LockFileEx on Windows. Another process may hold it for a whole download:
  // the wait is in slices, and the program is asked between them whether to go on.
  std::optional<FileLock> lock;
  while (!lock.emplace(target + ".lock", false).held()) {
    if (!tell.detail(DEPZ_PROGRESS_DETAIL_WAITING_FOR_OTHER)) stopped(f.slug);
    std::this_thread::sleep_for(engines::kRetryWaitSlice);
  }
  if (is_cached(f, target)) return;  // another process fetched it while this one waited
  download_locked(f, target, tell, index, log);
}

void remove_old_parts(const std::string &models_root) {
  std::error_code ec;
  std::vector<fs::path> old;
  const auto now = fs::file_time_type::clock::now();
  for (fs::recursive_directory_iterator it(u8::path(models_root), fs::directory_options::skip_permission_denied, ec), end;
       !ec && it != end; it.increment(ec)) {
    std::error_code one;
    if (!ends_with_part(u8::str(it->path().filename())) || !it->is_regular_file(one) || one) continue;
    const auto written = it->last_write_time(one);
    if (!one && now - written > kPartKeptFor) old.push_back(it->path());
  }
  for (const fs::path &p : old) {
    // <file>.<key>.part is <file>'s, whose lock a download that goes on from it holds
    std::string name = u8::str(p.filename());
    name.resize(name.size() - 5);
    if (const size_t dot = name.rfind('.'); dot != std::string::npos && dot > 0) name.resize(dot);
    try {
      const FileLock lock(u8::str(p.parent_path() / u8::path(name)) + ".lock", false);
      if (lock.held()) remove_quietly(u8::str(p));
    } catch (const EngineError &) {  // another user's folder
    }
  }
}

std::string url_of(const std::string &slug, const std::string &index, bool reresolve, progress::Teller *tell) {
  if (!index.empty()) {
    std::string base = index;
    while (!base.empty() && base.back() == '/') base.pop_back();
    return base + "/" + quote(slug);
  }
  if (reresolve) {
    std::lock_guard<std::mutex> lock(resolver().mutex);
    resolver().links.erase(slug);
  }
  return resolve_link(slug, tell);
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
