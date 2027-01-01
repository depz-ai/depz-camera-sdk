// SPDX-License-Identifier: Apache-2.0
//
// The names of the library's own threads, in one place, and the guard that gives the
// calling thread its name (what a debugger, `top -H`, a crash dump or
// /proc/self/task/*/comm shows). Each thread names itself first thing: macOS names only
// the calling thread, and a thread named from its body is named on every platform.
// Linux: pthread_setname_np (at most 15 bytes, checked at compile time); macOS:
// pthread_setname_np(name); Windows: SetThreadDescription (Windows 10 1607 and later,
// looked up at run time: an older system keeps the thread unnamed). Naming is best
// effort: a failure is ignored.
//
// Internal: never installed.
#pragma once

#include <cstddef>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <pthread.h>
#endif
#if defined(__linux__)
#include <sys/prctl.h>
#include <unistd.h>

#include <array>
#include <cstdio>
#include <cstring>
#endif

namespace depz::threads {

// A name the platforms all take: 1 to 15 bytes (Linux's TASK_COMM_LEN 16 with its NUL).
struct Name {
  const char *text;
  template <size_t N>
  consteval Name(const char (&s)[N]) : text(s) {  // NOLINT(google-explicit-constructor): the names below
    static_assert(N >= 2 && N <= 16, "a thread name is 1 to 15 bytes (Linux)");
  }
};

inline constexpr Name kCapture{"depz-capture"};      // a live camera's frames (CameraCapture::pump)
inline constexpr Name kFrameRecords{"depz-records"};  // a DEPZ Odin's frame records (FrameRecords)
inline constexpr Name kExposure{"depz-exposure"};    // the automatic exposure's writes (closed: auto_exposure/driver)
inline constexpr Name kWhiteBalance{"depz-whitebal"};  // a white balance lock's late write (closed: white_balance/lock)
inline constexpr Name kUsb{"depz-usb"};            // a usbfs camera's transfers (UsbStream::reap_loop)
inline constexpr Name kMidi{"depz-midi"};          // a MIDI camera's words into pictures (closed: midi/picture_stream)
inline constexpr Name kReplay{"depz-replay"};        // a recording's realtime pump (Replay::pump)
inline constexpr Name kPipeline{"depz-pipeline"};    // the pipeline's worker (run_worker)
inline constexpr Name kWarmup{"depz-warmup"};        // the stages' warmup while start opens the source
inline constexpr Name kViewTables{"depz-tables"};    // a wide-angle calibration's view tables while start opens the source
inline constexpr Name kReopen{"depz-reopen"};        // a source reopened with a time limit
inline constexpr Name kStop{"depz-stop"};            // the end of a pipeline stopped in a callback of its worker
inline constexpr Name kInference{"depz-infer"};      // a model's runner (built-in engine slots, an own model)
inline constexpr Name kRecalibration{"depz-recal"};  // the recalibration's measurements
inline constexpr Name kEyes{"depz-eyes"};            // whether the two eyes see the same (closed: base/eyes_watch)
inline constexpr Name kCorrectionUpload{"depz-recal-up"};  // the correction store's web upload
inline constexpr Name kLocalCopies{"depz-copies"};  // this computer's copy of a correction (closed: calibration/local_copies)
inline constexpr Name kRecorder{"depz-recorder"};    // a recording's writer
inline constexpr Name kFirstFrames{"depz-frames"};  // a camera opened for the calibration in its first pictures
inline constexpr Name kOpenCamera{"depz-open"};      // a camera opened while start tells and asks
inline constexpr Name kPrepare{"depz-prepare"};    // an engine created while the call tells and asks
inline constexpr Name kInstall{"depz-install"};    // a file copied while an install tells and asks
inline constexpr Name kHttp{"depz-http"};            // an HTTP request with a time limit

// Names the calling thread.
inline void name_this_thread([[maybe_unused]] const char *name) noexcept {
#if defined(__EMSCRIPTEN__)
  // a browser: one thread, no names
#elif defined(_WIN32)
  using SetDescription = HRESULT(WINAPI *)(HANDLE, PCWSTR);
  static const SetDescription set = [] {
    HMODULE k = GetModuleHandleW(L"kernel32.dll");
    return k != nullptr ? reinterpret_cast<SetDescription>(reinterpret_cast<void *>(GetProcAddress(k, "SetThreadDescription")))
                        : nullptr;
  }();
  if (set == nullptr) return;
  wchar_t wide[16] = {};
  for (size_t i = 0; i < 15 && name[i] != '\0'; i++) wide[i] = static_cast<wchar_t>(name[i]);  // ASCII names
  set(GetCurrentThread(), wide);
#elif defined(__APPLE__)
  pthread_setname_np(name);
#else
  pthread_setname_np(pthread_self(), name);
#endif
}

// The name a thread of ours takes as its body ends: after a join, the system may still list
// the thread for a moment (Linux removes the task after pthread_join has returned), and a
// thread named kEnded is one that runs none of the library's code any more.
inline constexpr Name kEnded{"depz-ended"};

// Linux (and Android) gives a new thread the name of the thread that starts it. A library's
// thread pool (OpenCV's parallel_for, ONNX Runtime's intra-op threads, TBB's workers under
// OpenVINO, MNN's, a GPU driver's) started from one of ours would carry our name, e.g.
// depz-pipeline, for the life of the process, though the library's code runs on it and it
// outlives every release. So a call that may start such a pool runs under the process's own
// name (its main thread's), and no thread of a library takes a depz-* name:
//   - Neutral, around every call into an engine (open and every run: src/inference/engines.cpp;
//     a runtime may start or grow a pool at any run: TBB's workers, a slot's own session) and into
//     an own model (src/inference/inference.cpp). The thread shows the process's name during the
//     call and its own again after it (two prctl calls, about a microsecond);
//   - libdepz starts OpenCV's pool once, under Neutral, before the first of its threads takes
//     its name (start_pools, set by src/base/thread_pools.cpp) and when another library of the
//     SDK first takes its image operations (depz_internal_image_ops).
// Other systems give a new thread no name of its creator's: Neutral does nothing there.
#if defined(__linux__)
// The process's name: what its main thread is called (never a depz-* name: "thread" then).
inline const char *process_thread_name() noexcept {
  static const std::array<char, 16> name = [] {
    std::array<char, 16> n{};
    char path[64];
    std::snprintf(path, sizeof path, "/proc/self/task/%d/comm", static_cast<int>(getpid()));
    if (std::FILE *f = std::fopen(path, "r")) {
      if (std::fgets(n.data(), static_cast<int>(n.size()), f) == nullptr) n[0] = '\0';
      std::fclose(f);
    }
    n[n.size() - 1] = '\0';
    if (char *nl = std::strchr(n.data(), '\n')) *nl = '\0';
    if (n[0] == '\0' || std::strncmp(n.data(), "depz-", 5) == 0) std::snprintf(n.data(), n.size(), "thread");
    return n;
  }();
  return name.data();
}

class Neutral {
 public:
  explicit Neutral(bool on = true) noexcept : on_(on) {
    if (!on_) return;
    if (prctl(PR_GET_NAME, saved_) != 0) saved_[0] = '\0';
    saved_[sizeof saved_ - 1] = '\0';
    if (std::strncmp(saved_, "depz-", 5) != 0) {  // not one of ours: nothing to hide
      on_ = false;
      return;
    }
    prctl(PR_SET_NAME, process_thread_name());
  }
  ~Neutral() {
    if (on_) prctl(PR_SET_NAME, saved_);
  }
  Neutral(const Neutral &) = delete;
  Neutral &operator=(const Neutral &) = delete;

 private:
  bool on_;
  char saved_[17] = {};
};
#else
class Neutral {
 public:
  explicit Neutral(bool = true) noexcept {}
};
#endif

// libdepz's start of OpenCV's pool (src/base/thread_pools.cpp; Linux and Android only); null in
// the other libraries (they reach OpenCV through libdepz's image operations, which start it).
inline void (*start_pools)() noexcept = nullptr;

// The first line of every thread body of the library: the thread carries its name while it
// runs the body, and kEnded once the body is over (returned or thrown).
class Named {
 public:
  explicit Named(Name name) noexcept {
#if defined(__linux__)
    if (start_pools != nullptr) start_pools();  // before the name: a pool never takes it
#endif
    name_this_thread(name.text);
  }
  ~Named() { name_this_thread(kEnded.text); }
  Named(const Named &) = delete;
  Named &operator=(const Named &) = delete;
};

}  // namespace depz::threads
