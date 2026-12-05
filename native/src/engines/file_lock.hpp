// SPDX-License-Identifier: Apache-2.0
//
// The cross-process lock of a file: an exclusive OS lock on a lock file (flock on
// POSIX, LockFileEx over the whole file on Windows), released when the object is
// destroyed or the process ends (also on a crash); the lock file stays. Two
// FileLocks on one path exclude each other also within one process (separate
// opens: flock's open file descriptions, separate Windows handles). Internal.
#pragma once

#include <string>

namespace depz::engines {

class FileLock {
 public:
  // path: UTF-8. wait: block until the lock is held; otherwise held() tells
  // whether it was free. Throws EngineError (io_error) when the file cannot be
  // opened or locked.
  explicit FileLock(const std::string &path, bool wait = true);
  ~FileLock();
  FileLock(const FileLock &) = delete;
  FileLock &operator=(const FileLock &) = delete;

  bool held() const noexcept { return held_; }

 private:
#if defined(_WIN32)
  void *handle_ = nullptr;  // HANDLE
#else
  int fd_ = -1;
#endif
  bool held_ = false;
};

}  // namespace depz::engines
