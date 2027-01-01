// SPDX-License-Identifier: Apache-2.0
//
// UTF-8 paths and environment (common/u8path.hpp) and the SDK's file code on them: a
// folder whose name is outside every ANSI code page (Polish and CJK letters together),
// as a user's profile folder can be on Windows. Each check is an effect on the disk:
// the folder and files exist under their wide names, what was written is read back -
// a tar written and extracted, a model file fetched from a file:// mirror into a cache,
// a recording written and read, the engines directory taken from the environment.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

#include <depz/depz.h>

#include "fetch_model.hpp"
#include "common/abi.hpp"
#include "common/cache_root.hpp"
#include "common/u8path.hpp"
#include "engines/archive.hpp"
#include "engines/fetcher.hpp"
#include "engines/sha256.hpp"
#include "models/model_file.hpp"
#include "recording/mkv.hpp"

namespace fs = std::filesystem;
namespace u8 = depz::u8;

namespace {

// "Lodz-Nihon-u" with their Polish, Japanese and German letters, in UTF-8 (escaped: the
// source's own encoding is not relied on).
const std::string kName = "\xC5\x81\xC3\xB3" "d\xC5\xBA-\xE6\x97\xA5\xE6\x9C\xAC-\xC3\xBC";
#if defined(_WIN32)
// From code points (the source stays ASCII).
const wchar_t kWideChars[] = {0x0141, 0x00F3, L'd', 0x017A, L'-', 0x65E5, 0x672C, L'-', 0x00FC, 0};
const std::wstring kWide = kWideChars;
#endif

struct TempDir {
  fs::path path;
  std::string utf8;  // the folder as UTF-8
  TempDir() {
    std::random_device rd;
    for (int i = 0; i < 100 && path.empty(); i++) {
      const fs::path p = fs::temp_directory_path() / u8::path("depz-u8-" + std::to_string(rd()) + "-" + kName);
      if (fs::create_directory(p)) path = p;
    }
    REQUIRE(!path.empty());
    utf8 = u8::str(path);
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

void write_file(const std::string &utf8_path, const std::string &bytes) {
  std::FILE *f = u8::fopen(utf8_path, "wb");
  REQUIRE(f != nullptr);
  REQUIRE(std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size());
  REQUIRE(std::fclose(f) == 0);
}

std::string read_file(const std::string &utf8_path) {
  std::FILE *f = u8::fopen(utf8_path, "rb");
  if (f == nullptr) return "<not readable>";
  std::string out;
  char buf[4096];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
  std::fclose(f);
  return out;
}

std::string sha_of(const std::string &bytes) {
  depz::engines::Sha256 s;
  s.update(bytes.data(), bytes.size());
  return s.hex();
}

void set_env(const char *name, const std::string &utf8) {
#if defined(_WIN32)
  const std::wstring w = u8::path(utf8).wstring();
  REQUIRE(::_wputenv_s(u8::path(name).wstring().c_str(), w.c_str()) == 0);
#else
  REQUIRE(::setenv(name, utf8.c_str(), 1) == 0);
#endif
}

void unset_env(const char *name) {
#if defined(_WIN32)
  ::_wputenv_s(u8::path(name).wstring().c_str(), L"");
#else
  ::unsetenv(name);
#endif
}

}  // namespace

TEST_CASE("a UTF-8 name is the path's name, and back") {
  const fs::path p = u8::path(kName);
  CHECK(u8::str(p) == kName);
  CHECK(u8::generic(u8::path("a/" + kName)) == "a/" + kName);
#if defined(_WIN32)
  CHECK(p.wstring() == kWide);  // not the ANSI code page's reading of the bytes
#endif
}

TEST_CASE("files in the folder: written, read back, hashed, under their wide names") {
  TempDir t;
#if defined(_WIN32)
  bool found = false;
  for (const auto &e : fs::directory_iterator(t.path.parent_path()))
    found = found || e.path().filename().wstring().find(kWide) != std::wstring::npos;
  CHECK(found);
#endif
  const std::string file = u8::str(t.path / u8::path(kName + ".bin"));
  write_file(file, "depz bytes");
  CHECK(fs::exists(t.path / u8::path(kName + ".bin")));
  CHECK(read_file(file) == "depz bytes");
  uint64_t size = 0;
  CHECK(depz::engines::sha256_file(file, &size) == sha_of("depz bytes"));
  CHECK(size == 10);
}

TEST_CASE("a file written from its start: a new one, an empty one, one with something in it") {
  TempDir t;
  const std::string file = u8::str(t.path / u8::path(kName + ".part"));
  auto write_from_start = [&](const std::string &bytes) {
    std::FILE *f = u8::fopen_from_start(file);
    REQUIRE(f != nullptr);
    REQUIRE(std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size());
    REQUIRE(std::fclose(f) == 0);
  };
  write_from_start("new");
  CHECK(read_file(file) == "new");
  write_file(file, "");  // as a fresh temporary file is
  write_from_start("into the empty one");
  CHECK(read_file(file) == "into the empty one");
  write_from_start("shorter");  // nothing of the old bytes stays
  CHECK(read_file(file) == "shorter");
}

TEST_CASE("a tar written from the folder and extracted into it") {
  TempDir t;
  fs::create_directories(t.path / "src" / u8::path(kName));
  const std::string member = kName + "/" + kName + ".txt";
  write_file(u8::str(t.path / "src" / u8::path(member)), "inside");
  write_file(u8::str(t.path / "src" / "plain.txt"), "plain");
  const std::string tar = u8::str(t.path / u8::path(kName + ".tar"));
  depz::engines::tar_write(tar, u8::str(t.path / "src"), {member, "plain.txt"});
  CHECK(fs::exists(u8::path(tar)));
  const std::vector<std::string> got = depz::engines::tar_extract(tar, u8::str(t.path / "out"));
  CHECK(got.size() == 2);
  CHECK(read_file(u8::str(t.path / "out" / u8::path(member))) == "inside");
  CHECK(read_file(u8::str(t.path / "out" / "plain.txt")) == "plain");
}

TEST_CASE("a model file fetched from a file:// mirror in the folder into a cache in it") {
  TempDir t;
  const std::string bytes = "model bytes";
  fs::create_directories(t.path / "mirror");
  write_file(u8::str(t.path / "mirror" / "m_raw"), bytes);  // a mirror holds a file per slug
  std::string g = u8::generic(t.path / "mirror");
  const std::string index = (g.empty() || g[0] == '/' ? "file://" : "file:///") + g + "/";
  const depz::models::ModelFile f{"m_raw", "model.onnx", sha_of(bytes), bytes.size(), std::nullopt, std::nullopt};
  const std::string target = u8::str(t.path / "cache" / u8::path(kName) / "model.onnx");
  CHECK_FALSE(depz::models::is_cached(f, target));
  depz::testing::fetch_model(f, target, nullptr, index);
  CHECK(read_file(target) == bytes);
  CHECK(fs::exists(u8::path(target + ".meta.json")));
  CHECK(depz::models::is_cached(f, target));
}

TEST_CASE("a recording written into the folder and read back") {
  TempDir t;
  const std::string path = u8::str(t.path / u8::path(kName + ".mkv"));
  {
    depz::recording::MkvVideo v;
    v.width = 4;
    v.height = 2;
    depz::recording::MkvWriter w(path, v, {}, "unit_u8path");
    w.set_tag("NAME", kName);
    w.write_video(0, "frame-0");
    w.write_video(40000, "frame-1");
    w.close();
  }
  CHECK(fs::exists(u8::path(path)));
  const depz::recording::MkvReader r(path);
  CHECK(r.tags().at("NAME") == kName);
  const auto video = r.video_track();
  REQUIRE(video.has_value());
  const auto &blocks = r.blocks(*video);
  REQUIRE(blocks.size() == 2);
  CHECK(r.read(blocks[1]) == "frame-1");
}

TEST_CASE("the environment as UTF-8: the shared engines directory in the folder") {
  TempDir t;
  set_env("DEPZ_UNIT_U8PATH", kName);
  CHECK(std::string(u8::getenv("DEPZ_UNIT_U8PATH")) == kName);
  unset_env("DEPZ_UNIT_U8PATH");
  CHECK(u8::getenv("DEPZ_UNIT_U8PATH") == nullptr);
#if defined(_WIN32)
  const char *var = "LOCALAPPDATA";
#else
  const char *var = "XDG_DATA_HOME";
#endif
  const char *old = u8::getenv(var);
  const std::string saved = old ? old : "";
  set_env(var, t.utf8);
  const std::string dir = depz::engines::shared_engines_dir();
  if (old) set_env(var, saved); else unset_env(var);
  CHECK(dir == u8::str(t.path / "depz" / "engines"));
  fs::create_directories(u8::path(dir));
  CHECK(fs::is_directory(t.path / "depz" / "engines"));
}

#if defined(_WIN32)
TEST_CASE("the environment on Windows: set and empty is a value, no variable or an error is none") {
  REQUIRE(SetEnvironmentVariableW(L"DEPZ_UNIT_U8PATH_EMPTY", L""));
  const char *v = u8::getenv("DEPZ_UNIT_U8PATH_EMPTY");
  REQUIRE(v != nullptr);
  CHECK(std::string(v).empty());
  REQUIRE(SetEnvironmentVariableW(L"DEPZ_UNIT_U8PATH_EMPTY", nullptr));
  CHECK(u8::getenv("DEPZ_UNIT_U8PATH_EMPTY") == nullptr);
  // GetEnvironmentVariableW's 0: empty only without an error
  CHECK(u8::env_zero_is_empty(ERROR_SUCCESS));
  CHECK_FALSE(u8::env_zero_is_empty(ERROR_ENVVAR_NOT_FOUND));
  CHECK_FALSE(u8::env_zero_is_empty(ERROR_NOT_ENOUGH_MEMORY));
  CHECK_FALSE(u8::env_zero_is_empty(ERROR_INVALID_PARAMETER));
}
#endif

TEST_CASE("the current folder outside the code page: a context is made, the cache root resolved") {
  // A terminal opens in the user's profile folder (C:/Users/<name>); a name outside the
  // ANSI code page made depz_context_create fail (path::string() of the current folder).
  TempDir t;
  std::error_code ec;
  const fs::path before = fs::current_path(ec);
  fs::current_path(t.path);
  const std::string root = depz::cache::cache_root_now(nullptr);
  depz_context *ctx = nullptr;
  const depz_status st = depz_context_create(nullptr, &ctx);
  fs::current_path(before, ec);
  CHECK(st == DEPZ_OK);
  if (ctx != nullptr) depz_context_release(ctx);
  CHECK(u8::is_utf8(root));
}

TEST_CASE("bytes that are not UTF-8 name no file") {
  const std::string bad = "depz-\xff\xfe-not-utf8.mkv";
  errno = 0;
  CHECK(u8::fopen(bad, "rb") == nullptr);
  CHECK(errno == ENOENT);  // to read: a file that is not there (the reader: not_found)
  CHECK_THROWS_AS(depz::recording::MkvReader{bad}, depz::detail::DepzError);
#if defined(_WIN32)
  CHECK_FALSE(u8::is_utf8(bad));
  CHECK_THROWS_AS(u8::path(bad), u8::NotUtf8);  // never MSVC's system_error (DEPZ_E_INTERNAL)
  errno = 0;
  CHECK(u8::fopen(bad, "wb") == nullptr);
  CHECK(errno == EINVAL);  // to write: no file is made under a name the bytes do not give
#endif
  CHECK(u8::is_utf8(kName));
}
