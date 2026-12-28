// SPDX-License-Identifier: Apache-2.0
//
// The camera's write lock: one writer per camera, and scans that keep out of
// its way, across programs and users of one computer (contracts/sdk/porting.md,
// "The camera write lock"; the reference: depz_camera_metadata_codec._camlock, whose files, keys
// and byte range these are, so a Python writer and a native scan meet).
//
// - key: "port-" + the USB port as the system names it (Linux: the sysfs name
//   of the USB device), every character outside A-Z a-z 0-9 . _ - made '_';
//   without a port "serial-" + the serial in upper case (the same rule).
//   Vectors: contracts/sdk/camera_lock_keys.json.
// - file: <folder>/<key>.lock; the folder: $DEPZ_CAMERA_LOCK_DIR (test runs),
//   else /tmp/depz-camlocks (1777, files 0666, no links followed, regular files
//   only, read-only when this user may not write; a folder that is not a real
//   sticky world-writable one or this user's: ~/.cache/depz/camlocks), iOS the
//   app's own Library/Caches/depz/camlocks, Windows
//   %ProgramData%\DEPZ\camlocks (else %LOCALAPPDATA%\DEPZ\camlocks).
// - lock: POSIX flock (shared / exclusive); Windows LockFileEx on byte 0.
//   The kernel's: a holder that dies releases it.
// - order: this lock first, then the extension unit's transaction lock.
//
// The scan (cameras.cpp resolve) tries it shared without waiting and holds it
// while it reads the camera; held by a writer: camera_busy, reason
// being_written, state DEPZ_CAMERA_BUSY, nothing of the camera read.
//
// Internal: never installed.
#pragma once

#include <optional>
#include <string>

namespace depz::platform {

// The lock key of a camera (see above); none without a port and a serial.
std::optional<std::string> camera_lock_key(const std::optional<std::string> &usb_port,
                                           const std::string &serial);

// The folder of the lock files on this system (made when missing). *per_user: the shared one cannot
// be used, and this is the user's own (the lock then holds between this user's programs only).
std::string camera_lock_dir(bool *per_user = nullptr);

// A held lock (shared or exclusive); released by its destructor or release().
class CameraLock {
 public:
  CameraLock() = default;
  CameraLock(const CameraLock &) = delete;
  CameraLock &operator=(const CameraLock &) = delete;
  CameraLock(CameraLock &&o) noexcept;
  CameraLock &operator=(CameraLock &&o) noexcept;
  ~CameraLock() { release(); }

  bool held() const noexcept { return held_; }
  void release() noexcept;

  // A scan's try, never waiting: held, or not held when a writer holds it.
  // Throws std::system_error when the lock file cannot be opened or used.
  static CameraLock try_shared(const std::string &key, const std::string &dir);
  // A writer's hold, waiting up to timeout_ms (tried every 50 ms): held, or not
  // held when it stayed taken.
  static CameraLock hold_exclusive(const std::string &key, const std::string &dir, int timeout_ms);

 private:
#if defined(_WIN32)
  void *handle_ = nullptr;
#else
  int fd_ = -1;
#endif
  bool held_ = false;
};

}  // namespace depz::platform
