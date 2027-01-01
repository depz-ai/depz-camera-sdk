// SPDX-License-Identifier: Apache-2.0
#include "engines/archive.hpp"

#include <miniz.h>

#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <memory>

#include "engines/errors.hpp"
#include "engines/not_written.hpp"
#include "engines/sha256.hpp"
#include "common/u8path.hpp"

namespace fs = std::filesystem;

namespace depz::engines {

bool glob_match(const std::string &pattern, const std::string &name) {
  size_t p = 0, n = 0, star = std::string::npos, mark = 0;
  while (n < name.size()) {
    if (p < pattern.size() && pattern[p] == '*') {
      star = p++;
      mark = n;
    } else if (p < pattern.size() && (pattern[p] == '?' ? name[n] != '/' : pattern[p] == name[n])) {
      p++, n++;
    } else if (star != std::string::npos && name[mark] != '/') {
      p = star + 1;
      n = ++mark;
    } else {
      return false;
    }
  }
  while (p < pattern.size() && pattern[p] == '*') p++;
  return p == pattern.size();
}

namespace {

// A relative path that stays inside its root: no absolute path, no "..".
bool safe_relative(const std::string &rel) {
  if (rel.empty() || rel[0] == '/' || rel[0] == '\\' || rel.find(':') != std::string::npos) return false;
  for (const auto &part : u8::path(rel))
    if (part == "..") return false;
  return true;
}

struct Zip {
  mz_zip_archive z{};
  bool open = false;
  explicit Zip(const std::string &path) {
    open = mz_zip_reader_init_file(&z, path.c_str(), 0);
    if (!open) throw EngineError(DEPZ_E_IO_ERROR, "the archive is not a readable zip", {{"path", path}});
  }
  ~Zip() {
    if (open) mz_zip_reader_end(&z);
  }
};

// A member on its way into a file, its hash made meanwhile. on_bytes may throw: kept (miniz is C) and thrown
// again once miniz has returned.
struct MemberFile {
  FILE *f = nullptr;
  const OnBytes &on_bytes;
  bool hashed = false;
  Sha256 sha{};
  uint64_t n = 0;
  bool bad = false;
  int error_number = 0;  // why
  std::exception_ptr stopped{};

  static size_t write(void *user, mz_uint64, const void *buf, size_t len) {
    auto *o = static_cast<MemberFile *>(user);
    if (std::fwrite(buf, 1, len, o->f) != len) {
      o->bad = true;
      o->error_number = errno;
      return 0;
    }
    if (o->hashed) o->sha.update(buf, len);
    o->n += len;
    if (o->on_bytes) try {
        o->on_bytes(len);
      } catch (...) {
        o->stopped = std::current_exception();
        return 0;
      }
    return len;
  }
  // The member `i` into the open file, which is closed: whether miniz took it whole.
  bool take(mz_zip_archive &z, mz_uint i) {
    const bool ok = mz_zip_reader_extract_to_callback(&z, i, write, this, 0);
    if (std::fclose(f) != 0 && !bad) {
      bad = true;
      error_number = errno;
    }
    f = nullptr;
    if (stopped) std::rethrow_exception(stopped);
    return ok;
  }
};

}  // namespace

std::vector<std::string> zip_members(const std::string &zip_path) {
  Zip zip(zip_path);
  std::vector<std::string> out;
  const mz_uint n = mz_zip_reader_get_num_files(&zip.z);
  for (mz_uint i = 0; i < n; i++) {
    char name[1024];
    mz_zip_reader_get_filename(&zip.z, i, name, sizeof name);
    out.emplace_back(name);
  }
  return out;
}

std::string zip_extract_member(const std::string &zip_path, const std::string &member, const std::string &dest,
                               uint64_t *size, const OnBytes &on_bytes) {
  Zip zip(zip_path);
  const mz_uint n = mz_zip_reader_get_num_files(&zip.z);
  int found = mz_zip_reader_locate_file(&zip.z, member.c_str(), nullptr, 0);
  nlohmann::json files = nlohmann::json::array();
  for (mz_uint i = 0; i < n; i++) {
    if (mz_zip_reader_is_file_a_directory(&zip.z, i)) continue;
    char name[1024];
    mz_zip_reader_get_filename(&zip.z, i, name, sizeof name);
    files.push_back(name);
    if (found < 0 && u8::str(u8::path(name).filename()) == member) found = static_cast<int>(i);
  }
  if (found < 0)
    throw EngineError(DEPZ_E_DOWNLOAD_FAILED, "the archive has no member " + member,
                      {{"member", member}, {"available", files}});
  MemberFile out{u8::fopen_from_start(dest), on_bytes, true};
  if (out.f == nullptr) throw not_written("the file cannot be written", dest, errno);
  const bool ok = out.take(zip.z, static_cast<mz_uint>(found));
  if (out.bad) throw not_written("the file cannot be written", dest, out.error_number);
  if (!ok)
    throw EngineError(DEPZ_E_DOWNLOAD_FAILED, "the archive member cannot be extracted",
                      {{"member", member}, {"error", mz_zip_get_error_string(mz_zip_get_last_error(&zip.z))}});
  if (size) *size = out.n;
  return out.sha.hex();
}

std::vector<std::string> zip_extract(const std::string &zip_path, const std::vector<std::string> &globs,
                                     const std::string &strip, const std::string &dir, const OnBytes &on_bytes) {
  Zip zip(zip_path);
  std::vector<std::string> written;
  const mz_uint n = mz_zip_reader_get_num_files(&zip.z);
  for (mz_uint i = 0; i < n; i++) {
    if (mz_zip_reader_is_file_a_directory(&zip.z, i)) continue;
    char name[1024];
    mz_zip_reader_get_filename(&zip.z, i, name, sizeof name);
    const std::string member = name;
    bool keep = false;
    for (const auto &g : globs) keep = keep || glob_match(g, member);
    if (!keep) continue;
    std::string rel = member;
    if (!strip.empty() && rel.rfind(strip, 0) == 0) rel = rel.substr(strip.size());
    if (!safe_relative(rel))
      throw EngineError(DEPZ_E_IO_ERROR, "an archive member would leave the folder", {{"member", member}});
    const fs::path out = u8::path(dir) / u8::path(rel);
    fs::create_directories(out.parent_path());
    MemberFile to{u8::fopen(u8::str(out), "wb"), on_bytes};
    if (to.f == nullptr) throw not_written("an archive member cannot be extracted", u8::str(out), errno, {{"member", member}});
    const bool whole = to.take(zip.z, i);
    if (to.bad) throw not_written("an archive member cannot be extracted", u8::str(out), to.error_number, {{"member", member}});
    if (!whole)
      throw EngineError(DEPZ_E_IO_ERROR, "an archive member cannot be extracted",
                        {{"member", member}, {"error", mz_zip_get_error_string(mz_zip_get_last_error(&zip.z))}});
    fs::permissions(out, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec |
                             fs::perms::others_read | fs::perms::others_exec);
    written.push_back(rel);
  }
  return written;
}

// ---- tar (ustar) ---------------------------------------------------------------------

namespace {

void octal(char *dst, size_t width, uint64_t v) {
  std::snprintf(dst, width, "%0*llo", static_cast<int>(width - 1), static_cast<unsigned long long>(v));
}

uint64_t parse_octal(const char *p, size_t n) {
  uint64_t v = 0;
  for (size_t i = 0; i < n && p[i]; i++) {
    if (p[i] == ' ') continue;
    if (p[i] < '0' || p[i] > '7') break;
    v = v * 8 + static_cast<uint64_t>(p[i] - '0');
  }
  return v;
}

struct FileCloser {
  void operator()(FILE *f) const {
    if (f) std::fclose(f);
  }
};
using FilePtr = std::unique_ptr<FILE, FileCloser>;

}  // namespace

void tar_write(const std::string &tar_path, const std::string &root, const std::vector<std::string> &rel_paths,
               const OnBytes &on_bytes) {
  FilePtr out(u8::fopen(tar_path, "wb"));
  if (!out) throw not_written("the archive cannot be written", tar_path, errno);
  const auto put = [&out, &tar_path](const char *data, size_t n) {
    if (std::fwrite(data, 1, n, out.get()) != n)
      throw not_written("the archive cannot be written", tar_path, errno);
  };
  static thread_local char buf[1 << 16];
  for (const auto &rel : rel_paths) {
    if (!safe_relative(rel)) throw EngineError(DEPZ_E_INVALID_ARGUMENT, "a path to pack leaves its root", {{"path", rel}});
    const fs::path src = u8::path(root) / u8::path(rel);
    const uint64_t size = fs::file_size(src);
    char h[512] = {};
    std::string name = rel, prefix;
    if (name.size() > 99) {
      const size_t cut = name.rfind('/', 154);
      if (cut == std::string::npos || name.size() - cut - 1 > 99)
        throw EngineError(DEPZ_E_INVALID_ARGUMENT, "a path too long for the archive", {{"path", rel}});
      prefix = name.substr(0, cut);
      name = name.substr(cut + 1);
    }
    std::memcpy(h, name.data(), name.size());
    const bool exec = (fs::status(src).permissions() & fs::perms::owner_exec) != fs::perms::none;
    octal(h + 100, 8, exec ? 0755 : 0644);
    octal(h + 108, 8, 0);
    octal(h + 116, 8, 0);
    octal(h + 124, 12, size);
    octal(h + 136, 12, 0);  // mtime 0: the same files give the same archive
    h[156] = '0';
    std::memcpy(h + 257, "ustar", 6);
    std::memcpy(h + 263, "00", 2);
    std::memcpy(h + 345, prefix.data(), prefix.size());
    std::memset(h + 148, ' ', 8);
    unsigned sum = 0;
    for (unsigned char ch : h) sum += ch;
    std::snprintf(h + 148, 8, "%06o", sum);
    h[155] = ' ';
    put(h, sizeof h);
    FilePtr in(u8::fopen(u8::str(src), "rb"));
    if (!in) throw EngineError(DEPZ_E_IO_ERROR, "a file cannot be read", {{"path", u8::str(src)}});
    uint64_t left = size;
    while (left > 0) {
      const size_t n = std::fread(buf, 1, static_cast<size_t>(std::min<uint64_t>(sizeof buf, left)), in.get());
      if (n == 0) throw EngineError(DEPZ_E_IO_ERROR, "a file changed while it was packed", {{"path", u8::str(src)}});
      put(buf, n);
      left -= n;
      if (on_bytes) on_bytes(n);
    }
    const size_t pad = static_cast<size_t>((512 - size % 512) % 512);
    static const char zeros[512] = {};
    put(zeros, pad);
  }
  static const char end[1024] = {};
  put(end, sizeof end);
  if (std::fclose(out.release()) != 0)
    throw not_written("the archive cannot be written", tar_path, errno);
}

std::vector<std::string> tar_extract(const std::string &tar_path, const std::string &dir, const OnBytes &on_bytes) {
  FilePtr in(u8::fopen(tar_path, "rb"));
  if (!in) throw EngineError(DEPZ_E_NOT_FOUND, "the archive is not there", {{"path", tar_path}});
  std::vector<std::string> files;
  static thread_local char buf[1 << 16];
  char h[512];
  while (std::fread(h, 1, 512, in.get()) == 512) {
    bool zero = true;
    for (char ch : h) zero = zero && ch == 0;
    if (zero) break;
    if (std::memcmp(h + 257, "ustar", 5) != 0)
      throw EngineError(DEPZ_E_IO_ERROR, "the archive is not a tar of depz engines pack", {{"path", tar_path}});
    std::string name(h, strnlen(h, 100));
    std::string prefix(h + 345, strnlen(h + 345, 155));
    if (!prefix.empty()) name = prefix + "/" + name;
    const uint64_t size = parse_octal(h + 124, 12);
    const char type = h[156];
    if (!safe_relative(name)) throw EngineError(DEPZ_E_IO_ERROR, "an archive member would leave the folder", {{"member", name}});
    const fs::path out = u8::path(dir) / u8::path(name);
    if (type == '5') {
      fs::create_directories(out);
      continue;
    }
    if (type != '0' && type != '\0')
      throw EngineError(DEPZ_E_IO_ERROR, "the archive holds something other than files", {{"member", name}});
    fs::create_directories(out.parent_path());
    FilePtr f(u8::fopen(u8::str(out), "wb"));
    if (!f) throw not_written("a file cannot be written", u8::str(out), errno);
    uint64_t left = size;
    while (left > 0) {
      const size_t n = std::fread(buf, 1, static_cast<size_t>(std::min<uint64_t>(sizeof buf, left)), in.get());
      if (n == 0) throw EngineError(DEPZ_E_IO_ERROR, "the archive is cut short", {{"path", tar_path}});
      if (std::fwrite(buf, 1, n, f.get()) != n) throw not_written("a file cannot be written", u8::str(out), errno);
      left -= n;
      if (on_bytes) on_bytes(n);
    }
    if (std::fclose(f.release()) != 0) throw not_written("a file cannot be written", u8::str(out), errno);
    const auto mode = parse_octal(h + 100, 8);
    fs::permissions(out, (mode & 0100) ? (fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec |
                                          fs::perms::others_read | fs::perms::others_exec)
                                       : (fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read |
                                          fs::perms::others_read));
    const size_t pad = static_cast<size_t>((512 - size % 512) % 512);
    if (pad && std::fread(buf, 1, pad, in.get()) != pad) throw EngineError(DEPZ_E_IO_ERROR, "the archive is cut short");
    files.push_back(name);
  }
  return files;
}

}  // namespace depz::engines
