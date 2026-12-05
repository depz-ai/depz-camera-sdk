// SPDX-License-Identifier: Apache-2.0
//
// A camera's Media Foundation media source for its controls (windows_media_source.hpp).
#include "platform/windows_media_source.hpp"

#if defined(_WIN32)

#include <chrono>
#include <thread>

#include "common/abi.hpp"
#include "platform/windows_enum.hpp"
#include "platform/windows_mf.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <mfapi.h>
#include <mfidl.h>

#include "platform/windows_com.hpp"

namespace depz::platform::win {

namespace {

struct HrFailure {
  HRESULT hr;
  std::string what;
};

void check(HRESULT hr, const char *what) {
  if (FAILED(hr)) throw HrFailure{hr, what};
}

class MfMediaSource final : public MediaSource {
 public:
  explicit MfMediaSource(const VideoInput &input) {
    com::Com<IMFAttributes> attrs;
    check(MFCreateAttributes(attrs.put(), 2), "MFCreateAttributes");
    check(attrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID),
          "SetGUID");
    const std::u16string link = utf16_of(input.device_path);
    check(attrs->SetString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK,
                           reinterpret_cast<LPCWSTR>(link.c_str())),
          "SetString");
    check(MFCreateDeviceSource(attrs.get(), source_.put()), "MFCreateDeviceSource");
  }
  ~MfMediaSource() override {
    if (source_) source_->Shutdown();
    source_.reset();
  }
  IUnknown *unknown() const override { return source_.get(); }

 private:
  com::MfStartup mf_;  // first: Media Foundation outlives the source
  com::Com<IMFMediaSource> source_;
};

}  // namespace

std::unique_ptr<MediaSource> open_media_source(const std::string &os_id) {
  (void)decode_os_id(os_id);  // invalid_argument for an os_id of another form
  constexpr int kAttempts = 3;  // as the stream's open (windows_mf.cpp)
  HrFailure last{S_OK, ""};
  for (int attempt = 0; attempt < kAttempts; attempt++) {
    if (attempt) std::this_thread::sleep_for(std::chrono::milliseconds(500 * attempt));
    try {
      com::ensure_com();
      const VideoInput input = video_input_of(os_id);  // camera_not_found when it is gone or moved
      return std::make_unique<MfMediaSource>(input);
    } catch (const HrFailure &e) {
      last = e;
      if (auto refusal = windows_open_refusal(os_id, static_cast<uint32_t>(e.hr), e.what)) throw *refusal;
    }
  }
  throw windows_busy_refusal(os_id, static_cast<uint32_t>(last.hr), last.what, kAttempts);
}

}  // namespace depz::platform::win

#endif
