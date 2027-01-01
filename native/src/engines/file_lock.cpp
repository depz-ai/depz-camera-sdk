// SPDX-License-Identifier: Apache-2.0
#include "engines/file_lock.hpp"

#include <cerrno>
#include <filesystem>

#include "common/u8path.hpp"
#include "engines/errors.hpp"
#include "engines/not_written.hpp"

#if defined(_WIN32)
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace depz::engines {

#if defined(_WIN32)

FileLock::FileLock(const std::string &path, bool wait) {
  // UTF-8 to the wide path (not the ANSI code page; bytes that are not UTF-8: NotUtf8)
  const std::filesystem::path p = u8::path(path);
  HANDLE h = CreateFileW(p.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE)
    throw EngineError(DEPZ_E_IO_ERROR, "the lock file cannot be opened", {{"path", path}});
  OVERLAPPED whole{};  // offset 0, the whole range: flock's whole-file lock
  if (!LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | (wait ? 0 : LOCKFILE_FAIL_IMMEDIATELY), 0, MAXDWORD, MAXDWORD, &whole)) {
    const DWORD err = GetLastError();
    CloseHandle(h);
    if (!wait && err == ERROR_LOCK_VIOLATION) return;  // held by another: not held here
    throw EngineError(DEPZ_E_IO_ERROR, "the lock file cannot be locked", {{"path", path}});
  }
  handle_ = h;
  held_ = true;
}

FileLock::~FileLock() {
  if (handle_ == nullptr) return;
  OVERLAPPED whole{};
  UnlockFileEx(static_cast<HANDLE>(handle_), 0, MAXDWORD, MAXDWORD, &whole);
  CloseHandle(static_cast<HANDLE>(handle_));
}

#else

FileLock::FileLock(const std::string &path, bool wait) {
  fd_ = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
  if (fd_ < 0) throw not_written("the lock file cannot be opened", path, errno);
  while (flock(fd_, LOCK_EX | (wait ? 0 : LOCK_NB)) != 0) {
    if (errno == EINTR) continue;
    const int err = errno;
    ::close(fd_);
    fd_ = -1;
    if (!wait && err == EWOULDBLOCK) return;  // held by another: not held here
    throw EngineError(DEPZ_E_IO_ERROR, "the lock file cannot be locked", {{"path", path}});
  }
  held_ = true;
}

FileLock::~FileLock() {
  if (fd_ < 0) return;
  flock(fd_, LOCK_UN);
  ::close(fd_);
}

#endif

}  // namespace depz::engines
