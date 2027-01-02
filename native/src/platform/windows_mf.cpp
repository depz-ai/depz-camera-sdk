// SPDX-License-Identifier: Apache-2.0
#include "platform/windows_mf.hpp"

#include <cstdio>

// ours before windows.h: its `interface` macro (objbase.h) would rename members of ours
#include <cctype>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <set>
#include <thread>

#include <nlohmann/json.hpp>

#include "common/abi.hpp"
#include "common/py_repr.hpp"
#include "platform/windows_enum.hpp"
#include "timing/host_clock.hpp"

namespace depz::platform::win {

OpenFailure classify_open_failure(uint32_t hr) {
  switch (hr) {
    case kEAccessDenied:
      return OpenFailure::permission;
    case kFileNotFound:
    case kDeviceNotConnected:
    case kDeviceInvalidated:
      return OpenFailure::gone;
    default:
      return OpenFailure::retry;  // busy (kSharingViolation, kHwMftFailedStartStreaming, ...) and the rest
  }
}

std::string hresult_text(uint32_t hr) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "0x%08X", static_cast<unsigned>(hr));
  return buf;
}

std::optional<depz::detail::DepzError> windows_open_refusal(const std::string &os_id, uint32_t hr,
                                                           const std::string &what) {
  using nlohmann::json;
  switch (classify_open_failure(hr)) {
    case OpenFailure::permission:
      return depz::detail::DepzError(DEPZ_E_CAMERA_PERMISSION_DENIED,
                                     "Windows refused access to the camera (" + what + ": " + hresult_text(hr) + ")",
                                     json{{"reason", "windows_privacy"}}.dump());
    case OpenFailure::gone:
      return depz::detail::DepzError(
          DEPZ_E_CAMERA_NOT_FOUND,
          "the camera " + depz::py::str_repr(decode_os_id(os_id).friendly_name) + " is gone (" + hresult_text(hr) + ")",
          json{{"os_id", os_id}, {"hresult", hr}}.dump());
    case OpenFailure::retry:
      break;
  }
  return std::nullopt;
}

depz::detail::DepzError windows_last_refusal(const std::string &os_id, uint32_t hr, const std::string &what,
                                             int attempts) {
  if (hr == kNoSystemResources)
    return depz::detail::DepzError(
        DEPZ_E_USB_BANDWIDTH,
        "not enough USB bandwidth for the camera " + depz::py::str_repr(decode_os_id(os_id).friendly_name) + " (" + what +
            ": " + hresult_text(hr) + ")",
        nlohmann::json{{"os_id", os_id}, {"hresult", hr}, {"attempts", attempts}}.dump());
  return depz::detail::DepzError(
      DEPZ_E_CAMERA_BUSY,
      "the camera " + depz::py::str_repr(decode_os_id(os_id).friendly_name) + " did not open after " +
          std::to_string(attempts) + " attempt(s) (" + what + ": " + hresult_text(hr) + ")",
      nlohmann::json{{"os_id", os_id}, {"hresult", hr}, {"attempts", attempts}}.dump());
}

}  // namespace depz::platform::win

#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// windows.h first
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
// after windows.h and Media Foundation's headers
#include "platform/windows_com.hpp"


static_assert(depz::platform::win::kEAccessDenied == static_cast<uint32_t>(E_ACCESSDENIED));
static_assert(depz::platform::win::kFileNotFound == static_cast<uint32_t>(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)));
static_assert(depz::platform::win::kDeviceNotConnected ==
              static_cast<uint32_t>(HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED)));
static_assert(depz::platform::win::kNoSystemResources ==
              static_cast<uint32_t>(HRESULT_FROM_WIN32(ERROR_NO_SYSTEM_RESOURCES)));
static_assert(depz::platform::win::kSharingViolation ==
              static_cast<uint32_t>(HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION)));
static_assert(depz::platform::win::kHwMftFailedStartStreaming ==
              static_cast<uint32_t>(MF_E_HW_MFT_FAILED_START_STREAMING));
static_assert(depz::platform::win::kDeviceInvalidated == static_cast<uint32_t>(MF_E_VIDEO_RECORDING_DEVICE_INVALIDATED));
static_assert(depz::platform::win::kDevicePreempted == static_cast<uint32_t>(MF_E_VIDEO_RECORDING_DEVICE_PREEMPTED));

namespace depz::platform::win {

using depz::detail::DepzError;
using com::Com;
using com::ensure_com;
using json = nlohmann::json;

namespace {

// An open failure with its HRESULT.
struct HrFailure {
  HRESULT hr;
  std::string what;
};

void check(HRESULT hr, const char *what) {
  if (FAILED(hr)) throw HrFailure{hr, what};
}

GUID subtype_of(const std::string &fourcc) {
  if (fourcc == "MJPG") return MFVideoFormat_MJPG;
  if (fourcc == "YUYV") return MFVideoFormat_YUY2;
  throw DepzError(DEPZ_E_INVALID_ARGUMENT, "unsupported fourcc " + fourcc + "; supported: MJPG, YUYV");
}

// What Windows says about who uses the cameras (Windows 10 1703 and later; no permission is asked for it): the first
// report after the monitor's start has every camera in use, with its processes.
class Activities final : public IMFSensorActivitiesReportCallback {
 public:
  explicit Activities(std::u16string link) : link_(std::move(link)) {}

  STDMETHODIMP QueryInterface(REFIID iid, void **out) override {
    if (out == nullptr) return E_POINTER;
    if (iid != __uuidof(IUnknown) && iid != __uuidof(IMFSensorActivitiesReportCallback)) {
      *out = nullptr;
      return E_NOINTERFACE;
    }
    *out = static_cast<IMFSensorActivitiesReportCallback *>(this);
    AddRef();
    return S_OK;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
  STDMETHODIMP_(ULONG) Release() override {
    const ULONG left = --refs_;
    if (left == 0) delete this;
    return left;
  }

  STDMETHODIMP OnActivitiesReport(IMFSensorActivitiesReport *report) override {
    const bool found = report != nullptr && streams(report);
    std::lock_guard<std::mutex> lock(mu_);
    elsewhere_ = found;
    cv_.notify_all();
    return S_OK;
  }

  // Another process streams the camera; false when Windows does not say so in the time. Not the first report's word:
  // the monitor starts by telling what was, one report a change (the process came, then it streams).
  bool wait(std::chrono::milliseconds time) {
    std::unique_lock<std::mutex> lock(mu_);
    return cv_.wait_for(lock, time, [&] { return elsewhere_; });
  }

 private:
  ~Activities() = default;

  bool streams(IMFSensorActivitiesReport *report) const {
    Com<IMFSensorActivityReport> camera;
    if (FAILED(report->GetActivityReportByDeviceName(reinterpret_cast<LPCWSTR>(link_.c_str()), camera.put())) || !camera)
      return false;
    ULONG n = 0;
    if (FAILED(camera->GetProcessCount(&n))) return false;
    for (ULONG i = 0; i < n; i++) {
      Com<IMFSensorProcessActivity> process;
      ULONG pid = 0;
      BOOL on = FALSE;
      if (SUCCEEDED(camera->GetProcessActivity(i, process.put())) && process && SUCCEEDED(process->GetProcessId(&pid)) &&
          SUCCEEDED(process->GetStreamingState(&on)) && on && pid != GetCurrentProcessId())
        return true;
    }
    return false;
  }

  const std::u16string link_;
  std::atomic<ULONG> refs_{1};
  std::mutex mu_;
  std::condition_variable cv_;
  bool elsewhere_ = false;
};

// Another process streams the camera, by Windows' own word; false when Windows cannot say it.
bool streams_elsewhere(const std::string &device_path) {
  using Create = HRESULT(WINAPI *)(IMFSensorActivitiesReportCallback *, IMFSensorActivityMonitor **);
  const HMODULE lib = LoadLibraryExW(L"mfsensorgroup.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);  // stays loaded
  const auto create =
      lib ? reinterpret_cast<Create>(reinterpret_cast<void *>(GetProcAddress(lib, "MFCreateSensorActivityMonitor"))) : nullptr;
  if (create == nullptr) return false;
  const com::MfStartup mf;
  Com<Activities> told(new Activities(utf16_of(device_path)));
  Com<IMFSensorActivityMonitor> monitor;
  if (FAILED(create(told.get(), monitor.put())) || !monitor || FAILED(monitor->Start())) return false;
  const bool elsewhere = told->wait(std::chrono::seconds(1));
  monitor->Stop();
  return elsewhere;
}

// The cameras this process streams, by device path. A second source on a camera
// the process streams already is not refused by Windows: it takes the camera
// from the first stream (MF_E_VIDEO_RECORDING_DEVICE_PREEMPTED) and gets no
// frames either. So the second open is refused here, as busy - what another
// process gets.
class OpenDevices {
 public:
  static bool claim(const std::string &path) {
    std::lock_guard<std::mutex> lock(mu());
    return paths().insert(lower(path)).second;
  }
  static void release(const std::string &path) {
    std::lock_guard<std::mutex> lock(mu());
    paths().erase(lower(path));
  }

 private:
  static std::string lower(std::string s) {
    for (char &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
  }
  static std::mutex &mu() {
    static std::mutex m;
    return m;
  }
  static std::set<std::string> &paths() {
    static std::set<std::string> p;
    return p;
  }
};

// What the reader's callback hands over, shared with the stream (a callback may
// come after the stream let go of the reader).
struct Shared {
  std::mutex mu;
  std::condition_variable cv;
  std::deque<StreamFrame> frames;
  bool first = false;  // a first answer came (a frame or an error)
  HRESULT error = S_OK;
  bool ended = false;
  bool closing = false;
  bool flushed = false;  // the reader's flush at close completed (OnFlush)
  static constexpr size_t kQueue = 8;  // frames kept for a slow reader; the oldest goes first
};

class Callback final : public IMFSourceReaderCallback {
 public:
  explicit Callback(std::shared_ptr<Shared> s) : s_(std::move(s)) {}
  // not owned; set and taken away under the shared lock (the stream holds it while reads may come)
  void set_reader(IMFSourceReader *r) { reader_ = r; }

  STDMETHODIMP QueryInterface(REFIID iid, void **out) override {
    if (out == nullptr) return E_POINTER;
    if (iid == __uuidof(IUnknown) || iid == __uuidof(IMFSourceReaderCallback)) {
      *out = static_cast<IMFSourceReaderCallback *>(this);
      AddRef();
      return S_OK;
    }
    *out = nullptr;
    return E_NOINTERFACE;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refs_)); }
  STDMETHODIMP_(ULONG) Release() override {
    const LONG n = InterlockedDecrement(&refs_);
    if (n == 0) delete this;
    return static_cast<ULONG>(n);
  }

  STDMETHODIMP OnReadSample(HRESULT status, DWORD, DWORD flags, LONGLONG, IMFSample *sample) override {
    // The frame's time: the host clock (QPC) when Media Foundation handed it over.
    // Not the sample time: on an emulated Varius the UVC driver's stamp was the arrival of the
    // frame's FIRST packet, not the camera's PTS (Windows 11 26100, 2026-12-26: the first packet
    // held back by 28 ms moved the stamp by 28 ms, the last one did not), so the video times were
    // one frame early against the frame timing (measured 2026-12-04 on RN3U674PC5: arrival(N) -
    // sample time(N+1) = +0.54 ms, p5..p95 0.47..0.78; arrival(N) - sample time(N) = one frame).
    // contracts/camera-timing/FORMAT.md section 6.
    const int64_t handed_over_ns = depz::timing::host_clock_ns();
    std::unique_lock<std::mutex> lock(s_->mu);
    if (s_->closing) return S_OK;
    s_->first = true;
    if (FAILED(status)) {
      s_->error = status;
    } else if (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM)) {
      s_->ended = true;
    } else if (sample != nullptr) {
      StreamFrame f;
      f.ts_ns = handed_over_ns;
      Com<IMFMediaBuffer> buf;
      BYTE *data = nullptr;
      DWORD len = 0;
      if (SUCCEEDED(sample->ConvertToContiguousBuffer(buf.put())) && SUCCEEDED(buf->Lock(&data, nullptr, &len))) {
        f.payload.assign(reinterpret_cast<const char *>(data), len);
        buf->Unlock();
      } else {
        f.error = true;
      }
      UINT32 discontinuity = 0;
      if (SUCCEEDED(sample->GetUINT32(MFSampleExtension_Discontinuity, &discontinuity)) && discontinuity) f.error = true;
      if (s_->frames.size() >= Shared::kQueue) s_->frames.pop_front();
      s_->frames.push_back(std::move(f));
    }
    // the next read, under the lock: a stream that is closing (set under it) has
    // its reader taken away and is read no more
    if (s_->error == S_OK && !s_->ended && reader_ != nullptr) {
      const HRESULT hr = reader_->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr,
                                             nullptr, nullptr, nullptr);
      if (FAILED(hr)) s_->error = hr;
    }
    lock.unlock();
    s_->cv.notify_all();
    return S_OK;
  }
  STDMETHODIMP OnFlush(DWORD) override {
    {
      std::lock_guard<std::mutex> lock(s_->mu);
      s_->flushed = true;
    }
    s_->cv.notify_all();
    return S_OK;
  }
  STDMETHODIMP OnEvent(DWORD, IMFMediaEvent *) override { return S_OK; }

 private:
  ~Callback() = default;
  LONG refs_ = 1;
  std::shared_ptr<Shared> s_;
  IMFSourceReader *reader_ = nullptr;
};

// The native media type of the mode: the subtype, the frame size, a rate within
// half a frame per second of the mode's (the nearest).
Com<IMFMediaType> find_mode(IMFSourceReader *reader, const GUID &subtype, int32_t w, int32_t h, double fps) {
  Com<IMFMediaType> best;
  double best_diff = 0.5;
  for (DWORD i = 0;; i++) {
    Com<IMFMediaType> t;
    const HRESULT hr = reader->GetNativeMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), i, t.put());
    if (hr == MF_E_NO_MORE_TYPES) break;
    check(hr, "GetNativeMediaType");
    GUID st{};
    UINT32 tw = 0, th = 0, num = 0, den = 0;
    if (FAILED(t->GetGUID(MF_MT_SUBTYPE, &st)) || st != subtype) continue;
    if (FAILED(MFGetAttributeSize(t.get(), MF_MT_FRAME_SIZE, &tw, &th)) || static_cast<int32_t>(tw) != w ||
        static_cast<int32_t>(th) != h)
      continue;
    if (FAILED(MFGetAttributeRatio(t.get(), MF_MT_FRAME_RATE, &num, &den)) || den == 0) continue;
    const double diff = std::fabs(static_cast<double>(num) / den - fps);
    if (diff < best_diff) {
      best_diff = diff;
      best = std::move(t);
    }
  }
  return best;
}

class MfStream final : public CaptureStream {
 public:
  MfStream(const StreamRequest &r, const VideoInput &input) : r_(r), shared_(std::make_shared<Shared>()) {
    com::mf_startup_for_process();
    try {
      start(input);
    } catch (...) {
      shutdown();
      throw;
    }
  }

  ~MfStream() override { shutdown(); }

  void start(const VideoInput &input) {
    const StreamRequest &r = r_;
    const GUID subtype = subtype_of(r.fourcc);
    if (!OpenDevices::claim(input.device_path))
      throw HrFailure{HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION), "the camera streams in this process already"};
    claimed_ = input.device_path;
    Com<IMFAttributes> attrs;
    check(MFCreateAttributes(attrs.put(), 2), "MFCreateAttributes");
    check(attrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID),
          "SetGUID");
    const std::u16string link = utf16_of(input.device_path);
    check(attrs->SetString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK,
                           reinterpret_cast<LPCWSTR>(link.c_str())),
          "SetString");
    check(MFCreateDeviceSource(attrs.get(), source_.put()), "MFCreateDeviceSource");

    callback_ = new Callback(shared_);
    Com<IMFAttributes> rattrs;
    check(MFCreateAttributes(rattrs.put(), 2), "MFCreateAttributes");
    check(rattrs->SetUnknown(MF_SOURCE_READER_ASYNC_CALLBACK, callback_), "SetUnknown");
    check(rattrs->SetUINT32(MF_SOURCE_READER_DISCONNECT_MEDIASOURCE_ON_SHUTDOWN, TRUE), "SetUINT32");
    check(MFCreateSourceReaderFromMediaSource(source_.get(), rattrs.get(), reader_.put()),
          "MFCreateSourceReaderFromMediaSource");
    {
      std::lock_guard<std::mutex> lock(shared_->mu);
      callback_->set_reader(reader_.get());
    }

    Com<IMFMediaType> type = find_mode(reader_.get(), subtype, r.width, r.height, r.fps);
    if (!type)
      throw DepzError(DEPZ_E_MODE_NOT_OFFERED,
                      input.friendly_name + ": the camera does not send " + r.fourcc + " " + std::to_string(r.width) +
                          "x" + std::to_string(r.height) + " at " + std::to_string(r.fps) + " fps",
                      json{{"os_id", r.os_id}, {"fourcc", r.fourcc}, {"width", r.width}, {"height", r.height},
                           {"fps", r.fps}}
                          .dump());
    check(reader_->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE), "SetStreamSelection");
    check(reader_->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), TRUE),
          "SetStreamSelection");
    check(reader_->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, type.get()),
          "SetCurrentMediaType");
    // The stream starts with the first read. Its first answer tells a refusal
    // (busy, privacy, gone) apart from a running stream; a camera slow to send
    // its first frame is running.
    check(reader_->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, nullptr, nullptr,
                              nullptr),
          "ReadSample");
    std::unique_lock<std::mutex> lock(shared_->mu);
    shared_->cv.wait_for(lock, std::chrono::seconds(3), [&] { return shared_->first; });
    if (FAILED(shared_->error)) throw HrFailure{shared_->error, "the stream's start"};
  }

  std::optional<StreamFrame> next(int32_t timeout_ms) override {
    std::unique_lock<std::mutex> lock(shared_->mu);
    shared_->cv.wait_for(lock, std::chrono::milliseconds(timeout_ms < 0 ? 0 : timeout_ms), [&] {
      return !shared_->frames.empty() || FAILED(shared_->error) || shared_->ended || shared_->closing;
    });
    if (shared_->closing) return std::nullopt;  // closed: nothing more
    if (!shared_->frames.empty()) {
      StreamFrame f = std::move(shared_->frames.front());
      shared_->frames.pop_front();
      return f;
    }
    if (FAILED(shared_->error) || shared_->ended) {
      const uint32_t hr = static_cast<uint32_t>(shared_->error);
      throw DepzError(DEPZ_E_CAPTURE_STOPPED, "the camera's stream stopped (" + label() + ")",
                      json{{"os_id", r_.os_id}, {"hresult", shared_->ended ? json(nullptr) : json(hr)}}
                          .dump());
    }
    return std::nullopt;
  }

  void close() override { shutdown(); }

  int32_t width() const noexcept override { return r_.width; }
  int32_t height() const noexcept override { return r_.height; }
  std::string fourcc() const override { return r_.fourcc; }
  const char *clock_domain() const noexcept override { return "windows_dshow"; }

 private:
  std::string label() const {
    try {
      return decode_os_id(r_.os_id).friendly_name;
    } catch (const DepzError &) {
      return r_.os_id;
    }
  }

  void shutdown() {
    {
      std::lock_guard<std::mutex> lock(shared_->mu);
      if (shared_->closing) return;
      shared_->closing = true;
      if (callback_) callback_->set_reader(nullptr);
    }
    shared_->cv.notify_all();
    ensure_com();
    // The read in flight ends with the flush (OnFlush): wait for it, so that nothing of
    // this stream is still running in Media Foundation when the camera is opened again.
    if (reader_ && SUCCEEDED(reader_->Flush(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS)))) {
      std::unique_lock<std::mutex> lock(shared_->mu);
      shared_->cv.wait_for(lock, std::chrono::seconds(2), [&] { return shared_->flushed; });
    }
    reader_.reset();
    if (source_) source_->Shutdown();
    source_.reset();
    if (callback_) callback_->Release();
    callback_ = nullptr;
    if (!claimed_.empty()) OpenDevices::release(claimed_);
    claimed_.clear();
  }

  StreamRequest r_;
  std::shared_ptr<Shared> shared_;
  Com<IMFMediaSource> source_;
  Com<IMFSourceReader> reader_;
  Callback *callback_ = nullptr;
  std::string claimed_;  // the device path this stream holds in OpenDevices
};

}  // namespace

std::unique_ptr<CaptureStream> open_mf_stream(const StreamRequest &r) {
  (void)subtype_of(r.fourcc);  // an unsupported fourcc: invalid_argument before the camera
  constexpr int kAttempts = 3;  // DirectShow's and MF's first open after enumeration is flaky
  HrFailure last{S_OK, ""};
  for (int attempt = 0; attempt < kAttempts; attempt++) {
    if (attempt) std::this_thread::sleep_for(std::chrono::milliseconds(500 * attempt));
    try {
      ensure_com();
      const VideoInput input = video_input_of(r.os_id);  // camera_not_found when it is gone or moved
      return std::make_unique<MfStream>(r, input);
    } catch (const HrFailure &e) {
      last = e;
      if (auto refusal = windows_open_refusal(r.os_id, static_cast<uint32_t>(e.hr), e.what)) throw *refusal;
    }
  }
  const DepzError refusal = windows_last_refusal(r.os_id, static_cast<uint32_t>(last.hr), last.what, kAttempts);
  throw refusal.code() == DEPZ_E_CAMERA_BUSY && streams_elsewhere(video_input_of(r.os_id).device_path) ? in_use(refusal) : refusal;
}

}  // namespace depz::platform::win

#endif
