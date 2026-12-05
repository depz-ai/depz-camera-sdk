// SPDX-License-Identifier: Apache-2.0
//
// The cross-process file lock (engines/file_lock.hpp) that guards a model file's
// download and the engines directory: flock on POSIX, LockFileEx on Windows. Two
// locks on one path exclude each other also within a process, so one process can
// test it: held, refused without waiting, waited for, freed on destruction.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <random>
#include <string>
#include <thread>

#include "engines/errors.hpp"
#include "engines/file_lock.hpp"

namespace fs = std::filesystem;
using depz::engines::EngineError;
using depz::engines::FileLock;

namespace {

struct TempDir {
  fs::path path;
  TempDir() {
    std::random_device rd;
    for (int i = 0; i < 100 && path.empty(); i++) {
      const fs::path p = fs::temp_directory_path() / ("depz-file-lock-" + std::to_string(rd()));
      if (fs::create_directory(p)) path = p;
    }
    REQUIRE(!path.empty());
  }
  ~TempDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

}  // namespace

TEST_CASE("a file lock: held, refused to a second one without waiting, free again when destroyed") {
  TempDir dir;
  const std::string lock = (dir.path / "model.onnx.lock").string();
  {
    FileLock a(lock);
    CHECK(a.held());
    CHECK(fs::exists(lock));
    FileLock b(lock, false);
    CHECK_FALSE(b.held());
  }
  FileLock c(lock, false);
  CHECK(c.held());
  CHECK(fs::exists(lock));  // the lock file stays
}

TEST_CASE("a file lock: a waiting one gets it when the holder lets go") {
  TempDir dir;
  const std::string lock = (dir.path / "model.onnx.lock").string();
  std::atomic<bool> got{false};
  std::thread waiter;
  {
    FileLock a(lock);
    waiter = std::thread([&] {
      FileLock b(lock);  // blocks while a is held
      got = b.held();
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK_FALSE(got.load());
  }
  waiter.join();
  CHECK(got.load());
}

TEST_CASE("a file lock: a folder that is not there is an io_error") {
  TempDir dir;
  try {
    FileLock a((dir.path / "missing" / "x.lock").string());
    FAIL("locked a file in a missing folder");
  } catch (const EngineError &e) {
    CHECK(e.code() == DEPZ_E_IO_ERROR);
    CHECK(e.details().at("path").get<std::string>().find("x.lock") != std::string::npos);
  }
}
