// SPDX-License-Identifier: Apache-2.0
#include "engines/elf_version.hpp"
#include "common/u8path.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <tuple>

namespace depz::engines {

namespace {

struct File {
  FILE *f = nullptr;
  explicit File(const std::string &path) : f(u8::fopen(path, "rb")) {}
  ~File() {
    if (f) std::fclose(f);
  }
  bool read(uint64_t off, void *dst, size_t n) const {
    if (std::fseek(f, static_cast<long>(off), SEEK_SET) != 0) return false;
    return std::fread(dst, 1, n, f) == n;
  }
};

constexpr uint32_t kShtGnuVerdef = 0x6ffffffd;

// Reads an unsigned little- or big-endian integer of n bytes.
uint64_t get(const unsigned char *p, size_t n, bool le) {
  uint64_t v = 0;
  for (size_t i = 0; i < n; i++) v |= uint64_t(p[le ? i : n - 1 - i]) << (8 * i);
  return v;
}

}  // namespace

std::vector<std::string> elf_version_definitions(const std::string &path) {
  std::vector<std::string> out;
  File file(path);
  if (!file.f) return out;
  unsigned char ident[64];
  if (!file.read(0, ident, sizeof ident)) return out;
  if (std::memcmp(ident, "\x7f" "ELF", 4) != 0) return out;
  const bool is64 = ident[4] == 2;
  const bool le = ident[5] == 1;
  const uint64_t shoff = is64 ? get(ident + 0x28, 8, le) : get(ident + 0x20, 4, le);
  const size_t shentsize = get(ident + (is64 ? 0x3A : 0x2E), 2, le);
  const size_t shnum = get(ident + (is64 ? 0x3C : 0x30), 2, le);
  if (shoff == 0 || shnum == 0 || shnum > 4096 || shentsize < (is64 ? 64u : 40u)) return out;
  std::unique_ptr<unsigned char[]> sh(new unsigned char[shentsize * shnum]);
  if (!file.read(shoff, sh.get(), shentsize * shnum)) return out;
  auto section = [&](size_t i, uint32_t &type, uint64_t &offset, uint64_t &size, uint32_t &link, uint32_t &info) {
    const unsigned char *s = sh.get() + i * shentsize;
    type = static_cast<uint32_t>(get(s + 4, 4, le));
    offset = is64 ? get(s + 0x18, 8, le) : get(s + 0x10, 4, le);
    size = is64 ? get(s + 0x20, 8, le) : get(s + 0x14, 4, le);
    link = static_cast<uint32_t>(get(s + (is64 ? 0x28 : 0x18), 4, le));
    info = static_cast<uint32_t>(get(s + (is64 ? 0x2C : 0x1C), 4, le));
  };
  for (size_t i = 0; i < shnum; i++) {
    uint32_t type, link, info;
    uint64_t off, size;
    section(i, type, off, size, link, info);
    if (type != kShtGnuVerdef || link >= shnum || size > (1u << 20)) continue;
    uint32_t stype, slink, sinfo;
    uint64_t stroff, strsize;
    section(link, stype, stroff, strsize, slink, sinfo);
    if (strsize > (64u << 20)) return out;
    std::unique_ptr<unsigned char[]> vd(new unsigned char[size]);
    if (!file.read(off, vd.get(), size)) return out;
    uint64_t pos = 0;
    for (uint32_t n = 0; n < info && pos + 20 <= size; n++) {
      const unsigned char *d = vd.get() + pos;
      const uint64_t aux = get(d + 12, 4, le);
      const uint64_t next = get(d + 16, 4, le);
      if (pos + aux + 8 <= size) {
        const uint64_t name = get(vd.get() + pos + aux, 4, le);
        if (name < strsize) {
          char buf[256] = {};
          const size_t want = static_cast<size_t>(std::min<uint64_t>(sizeof buf - 1, strsize - name));
          if (file.read(stroff + name, buf, want) || want > 0) {
            buf[sizeof buf - 1] = '\0';
            out.emplace_back(buf);
          }
        }
      }
      if (next == 0) break;
      pos += next;
    }
    break;
  }
  return out;
}

std::string elf_version_with_prefix(const std::string &path, const std::string &prefix) {
  for (const auto &name : elf_version_definitions(path))
    if (name.rfind(prefix, 0) == 0) return name.substr(prefix.size());
  return "";
}

namespace {

constexpr uint32_t kShtDynsym = 11;

// The version in the name of the first .dynsym symbol starting with prefix, "" when none.
std::string dynsym_version(const std::string &path, const std::string &prefix) {
  File file(path);
  if (!file.f) return "";
  unsigned char ident[64];
  if (!file.read(0, ident, sizeof ident) || std::memcmp(ident, "\x7f" "ELF", 4) != 0) return "";
  const bool is64 = ident[4] == 2;
  const bool le = ident[5] == 1;
  const uint64_t shoff = is64 ? get(ident + 0x28, 8, le) : get(ident + 0x20, 4, le);
  const size_t shentsize = get(ident + (is64 ? 0x3A : 0x2E), 2, le);
  const size_t shnum = get(ident + (is64 ? 0x3C : 0x30), 2, le);
  if (shoff == 0 || shnum == 0 || shnum > 4096 || shentsize < (is64 ? 64u : 40u)) return "";
  std::unique_ptr<unsigned char[]> sh(new unsigned char[shentsize * shnum]);
  if (!file.read(shoff, sh.get(), shentsize * shnum)) return "";
  for (size_t i = 0; i < shnum; i++) {
    const unsigned char *h = sh.get() + i * shentsize;
    if (get(h + 4, 4, le) != kShtDynsym) continue;
    const uint64_t off = is64 ? get(h + 0x18, 8, le) : get(h + 0x10, 4, le);
    const uint64_t size = is64 ? get(h + 0x20, 8, le) : get(h + 0x14, 4, le);
    const uint32_t link = static_cast<uint32_t>(get(h + (is64 ? 0x28 : 0x18), 4, le));
    const uint64_t entsize = is64 ? get(h + 0x38, 8, le) : get(h + 0x24, 4, le);
    if (link >= shnum || entsize < (is64 ? 24u : 16u) || size > (256u << 20)) return "";
    const unsigned char *sh_str = sh.get() + link * shentsize;
    const uint64_t stroff = is64 ? get(sh_str + 0x18, 8, le) : get(sh_str + 0x10, 4, le);
    const uint64_t strsize = is64 ? get(sh_str + 0x20, 8, le) : get(sh_str + 0x14, 4, le);
    if (strsize > (256u << 20)) return "";
    std::unique_ptr<unsigned char[]> syms(new unsigned char[size]);
    std::unique_ptr<char[]> strs(new char[strsize + 1]);
    if (!file.read(off, syms.get(), size) || !file.read(stroff, strs.get(), strsize)) return "";
    strs[strsize] = '\0';
    for (uint64_t at = 0; at + entsize <= size; at += entsize) {
      const uint64_t name = get(syms.get() + at, 4, le);
      if (name >= strsize) continue;
      const char *n = strs.get() + name;
      if (std::strncmp(n, prefix.c_str(), prefix.size()) != 0) continue;
      std::string v = n + prefix.size();
      if (v.empty() || v.find_first_not_of("0123456789_") != std::string::npos || v.front() == '_' || v.back() == '_')
        continue;
      std::replace(v.begin(), v.end(), '_', '.');
      return v;
    }
    return "";
  }
  return "";
}

}  // namespace

bool is_elf_file(const std::string &path) {
  File file(path);
  unsigned char magic[4];
  return file.f && file.read(0, magic, 4) && std::memcmp(magic, "\x7f" "ELF", 4) == 0;
}

std::string elf_cut_short(const std::string &path) {
  File file(path);
  if (!file.f) return "";
  std::error_code ec;
  const uint64_t size = std::filesystem::file_size(u8::path(path), ec);
  if (ec) return "";
  unsigned char magic[4];
  if (!file.read(0, magic, 4) || std::memcmp(magic, "\x7f" "ELF", 4) != 0) return "";
  auto shorter = [&](const char *what, uint64_t end) {
    return std::string(what) + " end at byte " + std::to_string(end) + ", the file has " + std::to_string(size) + " bytes";
  };
  unsigned char eh[64] = {};
  if (size < 52 || !file.read(0, eh, size < 64 ? 52 : 64)) return shorter("the ELF header would", 52);
  const bool is64 = eh[4] == 2;
  const bool le = eh[5] == 1;
  if (is64 && size < 64) return shorter("the ELF header would", 64);
  const uint64_t phoff = is64 ? get(eh + 0x20, 8, le) : get(eh + 0x1C, 4, le);
  const uint64_t shoff = is64 ? get(eh + 0x28, 8, le) : get(eh + 0x20, 4, le);
  const uint64_t phentsize = get(eh + (is64 ? 0x36 : 0x2A), 2, le);
  const uint64_t phnum = get(eh + (is64 ? 0x38 : 0x2C), 2, le);
  const uint64_t shentsize = get(eh + (is64 ? 0x3A : 0x2E), 2, le);
  const uint64_t shnum = get(eh + (is64 ? 0x3C : 0x30), 2, le);
  // (compared without a sum that could wrap: a corrupted header must not look whole)
  if (phnum != 0 && (phoff > size || phentsize * phnum > size - phoff))
    return shorter("the program headers", phoff + phentsize * phnum);
  if (shoff != 0 && (shoff > size || shentsize * shnum > size - shoff))
    return shorter("the section headers", shoff + shentsize * shnum);
  if (phnum == 0 || phnum > 4096 || phentsize < (is64 ? 56u : 32u)) return "";
  std::unique_ptr<unsigned char[]> ph(new unsigned char[phentsize * phnum]);
  if (!file.read(phoff, ph.get(), phentsize * phnum)) return shorter("the program headers", phoff + phentsize * phnum);
  constexpr uint32_t kPtLoad = 1;
  uint64_t end = 0;  // (the largest end: within the file, every one was)
  for (uint64_t i = 0; i < phnum; i++) {
    const unsigned char *p = ph.get() + i * phentsize;
    if (get(p, 4, le) != kPtLoad) continue;
    const uint64_t off = is64 ? get(p + 0x08, 8, le) : get(p + 0x04, 4, le);
    const uint64_t filesz = is64 ? get(p + 0x20, 8, le) : get(p + 0x10, 4, le);
    if (off > size || filesz > size - off) return shorter("the loadable segments", off + filesz);
    end = std::max(end, off + filesz);
  }
  return "";
}

std::string elf_symbol_version(const std::string &path, const std::string &prefix) {
  namespace fs = std::filesystem;
  std::error_code ec;
  const auto size = fs::file_size(u8::path(path), ec);
  if (ec) return "";
  const auto mtime = fs::last_write_time(u8::path(path), ec);
  if (ec) return "";
  static std::mutex mutex;
  static std::map<std::string, std::tuple<uintmax_t, fs::file_time_type, std::string>> seen;
  const std::string key = prefix + "\n" + path;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (auto it = seen.find(key); it != seen.end() && std::get<0>(it->second) == size && std::get<1>(it->second) == mtime)
      return std::get<2>(it->second);
  }
  std::string found = dynsym_version(path, prefix);
  std::lock_guard<std::mutex> lock(mutex);
  seen[key] = {size, mtime, found};
  return found;
}

namespace {

bool digit(unsigned char c) { return c >= '0' && c <= '9'; }
bool hex(unsigned char c) { return digit(c) || (c >= 'a' && c <= 'f'); }

// The version of a build string starting at p (n bytes there), or "".
std::string build_string_at(const unsigned char *p, size_t n) {
  size_t i = 0;
  auto run = [&](bool (*cls)(unsigned char)) {
    const size_t s = i;
    while (i < n && cls(p[i])) i++;
    return i - s;
  };
  if (run(digit) != 4 || i >= n || p[i++] != '.') return "";
  if (const size_t m = run(digit); m == 0 || m > 2 || i >= n || p[i++] != '.') return "";
  if (const size_t m = run(digit); m == 0 || m > 2) return "";
  const size_t version_end = i;
  if (i >= n || p[i++] != '-' || run(digit) == 0 || i >= n || p[i++] != '-' || run(hex) < 7) return "";
  return std::string(reinterpret_cast<const char *>(p), version_end);
}

}  // namespace

std::string embedded_build_version(const std::string &path) {
  namespace fs = std::filesystem;
  std::error_code ec;
  const auto size = fs::file_size(u8::path(path), ec);
  if (ec) return "";
  const auto mtime = fs::last_write_time(u8::path(path), ec);
  if (ec) return "";
  static std::mutex mutex;
  static std::map<std::string, std::tuple<uintmax_t, fs::file_time_type, std::string>> seen;
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (auto it = seen.find(path); it != seen.end() && std::get<0>(it->second) == size && std::get<1>(it->second) == mtime)
      return std::get<2>(it->second);
  }
  File f(path);
  if (!f.f) return "";
  constexpr size_t kChunk = 1 << 20, kKeep = 64;  // a build string is shorter than kKeep
  std::unique_ptr<unsigned char[]> buf(new unsigned char[kChunk + kKeep]);
  size_t have = 0;
  unsigned char before = 0;  // the byte before buf[0]: the file's start counts as a NUL
  std::string found;
  while (found.empty()) {
    const size_t got = std::fread(buf.get() + have, 1, kChunk, f.f);
    const size_t n = have + got;
    const size_t scan_to = got == 0 ? n : (n > kKeep ? n - kKeep : 0);
    for (size_t i = 0; i < scan_to && found.empty(); i++)
      if ((i == 0 ? before : buf[i - 1]) == 0 && digit(buf[i])) found = build_string_at(buf.get() + i, n - i);
    if (got == 0) break;
    if (scan_to > 0) before = buf[scan_to - 1];
    std::memmove(buf.get(), buf.get() + scan_to, n - scan_to);
    have = n - scan_to;
  }
  std::lock_guard<std::mutex> lock(mutex);
  seen[path] = {size, mtime, found};
  return found;
}

std::string version_after_marker(const std::string &path, const std::string &marker) {
  if (marker.empty()) return "";
  File file(path);
  if (!file.f) return "";
  // Chunks overlapping by the marker and the longest version kept (64 bytes).
  constexpr size_t kChunk = 1 << 16, kKeep = 64;
  std::string window;
  std::unique_ptr<char[]> buf(new char[kChunk]);
  for (;;) {
    const size_t n = std::fread(buf.get(), 1, kChunk, file.f);
    window.append(buf.get(), n);
    for (size_t at = window.find(marker); at != std::string::npos; at = window.find(marker, at + 1)) {
      size_t end = at + marker.size();
      const size_t start = end;
      while (end < window.size() && end - start < kKeep &&
             (std::isalnum(static_cast<unsigned char>(window[end])) || window[end] == '.' || window[end] == '+' ||
              window[end] == '-'))
        end++;
      if (end == window.size() && n == kChunk) break;  // the version may go on in the next chunk
      if (end > start && std::isdigit(static_cast<unsigned char>(window[start]))) return window.substr(start, end - start);
    }
    if (n < kChunk) return "";
    const size_t keep = marker.size() + kKeep;
    if (window.size() > keep) window.erase(0, window.size() - keep);
  }
}

}  // namespace depz::engines
