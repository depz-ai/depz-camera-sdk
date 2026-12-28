// SPDX-License-Identifier: Apache-2.0
#include "platform/camera_lock.hpp"

#include "common/u8path.hpp"

#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <system_error>
#include <thread>

#if defined(_WIN32)
#include <windows.h>
#include <sddl.h>
#pragma comment(lib, "advapi32.lib")  // ConvertStringSecurityDescriptorToSecurityDescriptorW

#else
#include <fcntl.h>
#include <pwd.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace fs = std::filesystem;

namespace depz::platform {

namespace {

std::string safe(const std::string &text) {
  // trimmed, every character outside A-Z a-z 0-9 . _ - made '_' (byte by byte, as the
  // reference's re.sub over a str of ASCII; a non-ASCII byte is outside too)
  size_t b = 0, e = text.size();
  while (b < e && std::isspace(static_cast<unsigned char>(text[b]))) b++;
  while (e > b && std::isspace(static_cast<unsigned char>(text[e - 1]))) e--;
  std::string out;
  for (size_t i = b; i < e; i++) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    out += (std::isalnum(c) && c < 0x80) || c == '.' || c == '_' || c == '-' ? static_cast<char>(c) : '_';
  }
  return out;
}

std::string env(const char *name) {
  const char *v = depz::u8::getenv(name);
  return v ? std::string(v) : std::string();
}

}  // namespace

std::optional<std::string> camera_lock_key(const std::optional<std::string> &usb_port, const std::string &serial) {
  if (usb_port && !usb_port->empty()) return "port-" + safe(*usb_port);
  if (!serial.empty()) {
    std::string upper;
    for (char c : serial) upper += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return "serial-" + safe(upper);
  }
  return std::nullopt;
}

CameraLock::CameraLock(CameraLock &&o) noexcept {
  *this = std::move(o);
}

CameraLock &CameraLock::operator=(CameraLock &&o) noexcept {
  if (this != &o) {
    release();
#if defined(_WIN32)
    handle_ = o.handle_;
    o.handle_ = nullptr;
#else
    fd_ = o.fd_;
    o.fd_ = -1;
#endif
    held_ = o.held_;
    o.held_ = false;
  }
  return *this;
}

#if defined(_WIN32)

std::string camera_lock_dir(bool *per_user) {
  if (per_user != nullptr) *per_user = false;
  const std::string forced = env("DEPZ_CAMERA_LOCK_DIR");
  std::error_code ec;
  if (!forced.empty()) {
    fs::create_directories(u8::path(forced), ec);
    return forced;
  }
  std::string pd = env("ProgramData");
  if (pd.empty()) pd = "C:\\ProgramData";
  const fs::path dir = u8::path(pd) / "DEPZ" / "camlocks";
  if (!fs::is_directory(dir, ec)) {
    fs::create_directories(dir.parent_path(), ec);
    PSECURITY_DESCRIPTOR sd = nullptr;
    // SYSTEM and the administrators: full; every user: create and modify files (inherited)
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(
            L"D:(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;0x1301bf;;;BU)", SDDL_REVISION_1, &sd, nullptr)) {
      SECURITY_ATTRIBUTES sa{sizeof sa, sd, FALSE};
      CreateDirectoryW(dir.c_str(), &sa);
      LocalFree(sd);
    }
  }
  if (fs::is_directory(dir, ec)) return u8::str(dir);
  if (per_user != nullptr) *per_user = true;
  const fs::path user = u8::path(env("LOCALAPPDATA")) / "DEPZ" / "camlocks";
  fs::create_directories(user, ec);
  return u8::str(user);
}

namespace {

HANDLE open_lock_file(const std::string &path) {
  const fs::path p = u8::path(path);
  constexpr DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE;  // not delete: a deleted file splits the lock
  HANDLE h = CreateFileW(p.c_str(), GENERIC_READ | GENERIC_WRITE, share, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                         nullptr);
  if (h == INVALID_HANDLE_VALUE)  // another user's file this one may not write: read-only
    h = CreateFileW(p.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE)
    throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "camera lock file " + path);
  return h;
}

bool try_lock(HANDLE h, bool exclusive) {
  OVERLAPPED first{};  // byte 0, length 1: the reference's range
  if (LockFileEx(h, LOCKFILE_FAIL_IMMEDIATELY | (exclusive ? LOCKFILE_EXCLUSIVE_LOCK : 0), 0, 1, 0, &first)) return true;
  const DWORD err = GetLastError();
  if (err == ERROR_LOCK_VIOLATION) return false;
  throw std::system_error(static_cast<int>(err), std::system_category(), "camera lock");
}

}  // namespace

void CameraLock::release() noexcept {
  if (handle_ != nullptr) CloseHandle(static_cast<HANDLE>(handle_));  // releases its locks
  handle_ = nullptr;
  held_ = false;
}

CameraLock CameraLock::try_shared(const std::string &key, const std::string &dir) {
  CameraLock out;
  HANDLE h = open_lock_file(u8::str(u8::path(dir) / u8::path(key + ".lock")));
  try {
    if (!try_lock(h, false)) {
      CloseHandle(h);
      return out;
    }
  } catch (...) {
    CloseHandle(h);
    throw;
  }
  out.handle_ = h;
  out.held_ = true;
  return out;
}

CameraLock CameraLock::hold_exclusive(const std::string &key, const std::string &dir, int timeout_ms) {
  CameraLock out;
  HANDLE h = open_lock_file(u8::str(u8::path(dir) / u8::path(key + ".lock")));
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  try {
    while (!try_lock(h, true)) {
      if (std::chrono::steady_clock::now() >= end) {
        CloseHandle(h);
        return out;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
  } catch (...) {
    CloseHandle(h);
    throw;
  }
  out.handle_ = h;
  out.held_ = true;
  return out;
}

#else

namespace {

constexpr const char *kPosixDir = "/tmp/depz-camlocks";

bool usable_dir(const std::string &path) {
  struct stat st {};
  if (lstat(path.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) return false;
  if (st.st_uid == getuid()) return true;
  return (st.st_mode & S_ISVTX) != 0 && (st.st_mode & S_IWOTH) != 0;
}

int open_lock_file(const std::string &path) {
  const int flags = O_NOFOLLOW | O_CLOEXEC;
  int fd = open(path.c_str(), O_RDWR | flags);
  if (fd < 0 && errno == ENOENT) {
    fd = open(path.c_str(), O_RDWR | O_CREAT | O_EXCL | flags, 0666);
    if (fd >= 0) {
      (void)fchmod(fd, 0666);  // whatever the umask
    } else if (errno == EEXIST) {
      fd = open(path.c_str(), O_RDWR | flags);
    }
  }
  if (fd < 0 && (errno == EACCES || errno == EPERM)) fd = open(path.c_str(), O_RDONLY | flags);
  if (fd < 0) throw std::system_error(errno, std::generic_category(), "camera lock file " + path);
  struct stat st {};
  if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
    close(fd);
    throw std::system_error(EINVAL, std::generic_category(), "camera lock file " + path + " is not a regular file");
  }
  return fd;
}

// An iPhone or iPad app sees no folder but its own, and may not write at its top.
#if defined(__APPLE__) && TARGET_OS_IPHONE
constexpr bool kSandbox = true;
#else
constexpr bool kSandbox = false;
#endif

bool try_lock(int fd, bool exclusive) {
  if (flock(fd, (exclusive ? LOCK_EX : LOCK_SH) | LOCK_NB) == 0) return true;
  if (errno == EWOULDBLOCK) return false;
  throw std::system_error(errno, std::generic_category(), "camera lock");
}

}  // namespace

std::string camera_lock_dir(bool *per_user) {
  if (per_user != nullptr) *per_user = false;
  const std::string forced = env("DEPZ_CAMERA_LOCK_DIR");
  std::error_code ec;
  if (!forced.empty()) {
    fs::create_directories(forced, ec);
    return forced;
  }
  if (!kSandbox) {
    if (mkdir(kPosixDir, 01777) == 0) (void)chmod(kPosixDir, 01777);  // whatever the umask
    if (usable_dir(kPosixDir)) return kPosixDir;
    if (per_user != nullptr) *per_user = true;
  }
  std::string home = env("HOME");
  if (home.empty()) {  // a service without it: the user's own (Python's expanduser)
    const struct passwd *pw = getpwuid(getuid());
    if (pw != nullptr && pw->pw_dir != nullptr) home = pw->pw_dir;
  }
  const fs::path user = fs::path(home) / (kSandbox ? "Library/Caches" : ".cache") / "depz" / "camlocks";
  fs::create_directories(user, ec);
  return user.string();
}

void CameraLock::release() noexcept {
  if (fd_ >= 0) close(fd_);  // releases the flock
  fd_ = -1;
  held_ = false;
}

CameraLock CameraLock::try_shared(const std::string &key, const std::string &dir) {
  CameraLock out;
  const int fd = open_lock_file((fs::path(dir) / (key + ".lock")).string());
  try {
    if (!try_lock(fd, false)) {
      close(fd);
      return out;
    }
  } catch (...) {
    close(fd);
    throw;
  }
  out.fd_ = fd;
  out.held_ = true;
  return out;
}

CameraLock CameraLock::hold_exclusive(const std::string &key, const std::string &dir, int timeout_ms) {
  CameraLock out;
  const int fd = open_lock_file((fs::path(dir) / (key + ".lock")).string());
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  try {
    while (!try_lock(fd, true)) {
      if (std::chrono::steady_clock::now() >= end) {
        close(fd);
        return out;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
  } catch (...) {
    close(fd);
    throw;
  }
  out.fd_ = fd;
  out.held_ = true;
  return out;
}

#endif

}  // namespace depz::platform
