// SPDX-License-Identifier: Apache-2.0
//
// COM and Media Foundation on Windows for the platform code (open): a COM
// pointer that releases, COM on a thread for as long as the thread lives, Media
// Foundation for as long as an object lives. The capture (windows_mf) and the
// controls (the camera's media source, IAMCameraControl / IAMVideoProcAmp /
// IKsControl) share it.
//
// Windows only. Include it after windows.h and mfapi.h, and after every header
// of ours: windows.h's `interface` macro (objbase.h) would rename members of
// ours (linux_enum.hpp's UsbVideoDevice::interface, through camera_listing.hpp).
//
// Internal: never installed.
#pragma once

#if !defined(_WIN32)
#error "windows_com.hpp is Windows only"
#endif

namespace depz::platform::win::com {

template <class T>
class Com {
 public:
  Com() = default;
  explicit Com(T *p) : p_(p) {}
  ~Com() { reset(); }
  Com(const Com &) = delete;
  Com &operator=(const Com &) = delete;
  Com(Com &&o) noexcept : p_(o.p_) { o.p_ = nullptr; }
  Com &operator=(Com &&o) noexcept {
    if (this != &o) {
      reset();
      p_ = o.p_;
      o.p_ = nullptr;
    }
    return *this;
  }
  void reset() {
    if (p_) p_->Release();
    p_ = nullptr;
  }
  T **put() {
    reset();
    return &p_;
  }
  T *get() const { return p_; }
  T *operator->() const { return p_; }
  explicit operator bool() const { return p_ != nullptr; }

 private:
  T *p_ = nullptr;
};

// COM (multithreaded) on the calling thread until the thread ends (a thread
// that has COM already keeps what it has).
inline void ensure_com() {
  struct Thread {
    bool mine = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    ~Thread() {
      if (mine) CoUninitialize();
    }
  };
  thread_local Thread t;
}

// Media Foundation for as long as the object lives (counted by the system).
struct MfStartup {
  bool on = false;
  MfStartup() {
    ensure_com();
    on = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
  }
  ~MfStartup() {
    if (on) MFShutdown();
  }
  MfStartup(const MfStartup &) = delete;
  MfStartup &operator=(const MfStartup &) = delete;
};

// Media Foundation for the rest of the process, started on the first call and never
// shut down. A stream's close followed by an open of the same camera must not shut
// Media Foundation down in between: MFShutdown under the first stream's teardown, still
// in flight, stops the second stream (seen on a real Varius: the camera's stream
// stopped right after the reopen).
inline void mf_startup_for_process() {
  static MfStartup *const once = new MfStartup();  // never deleted: no MFShutdown at exit
  (void)once;
}

}  // namespace depz::platform::win::com
