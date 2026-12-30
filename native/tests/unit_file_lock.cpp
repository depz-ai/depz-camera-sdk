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

#if !defined(_WIN32)
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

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

#if !defined(_WIN32)
TEST_CASE("a file lock: held against another process, free as soon as that one is killed") {
  TempDir dir;
  const std::string lock = (dir.path / "model.onnx.lock").string();
  int ready[2];
  REQUIRE(pipe(ready) == 0);
  const pid_t pid = fork();
  if (pid == 0) {
    const FileLock held(lock);
    const char ok = held.held() ? '1' : '0';
    if (write(ready[1], &ok, 1) != 1) _exit(1);
    for (;;) pause();  // never lets go by itself
  }
  char ok = 0;
  CHECK(read(ready[0], &ok, 1) == 1);
  CHECK(ok == '1');
  {
    FileLock mine(lock, false);
    CHECK_FALSE(mine.held());
  }
  kill(pid, SIGKILL);
  int status = 0;
  CHECK(waitpid(pid, &status, 0) == pid);
  FileLock after(lock, false);
  CHECK(after.held());
  close(ready[0]);
  close(ready[1]);
}
#endif
