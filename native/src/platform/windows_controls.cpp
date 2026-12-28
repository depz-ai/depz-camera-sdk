// SPDX-License-Identifier: Apache-2.0
//
// A camera's controls on Windows (open): DshowControls (dshow_controls.hpp, the rules)
// over the IAMVideoProcAmp / IAMCameraControl of the camera's Media Foundation media
// source (windows_media_source.hpp), as the reference's _WindowsCameraControls over its
// DirectShow filter. The source stays open as long as the handle: a stream of the same
// camera may be open beside it.
#include "platform/windows_controls.hpp"

#if defined(_WIN32)

#include <cstdio>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

#include "common/abi.hpp"
#include "platform/dshow_controls.hpp"
#include "platform/request_gate.hpp"
#include "platform/windows_enum.hpp"
#include "platform/windows_media_source.hpp"

// the system's headers after ours (windows_com.hpp's rule)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <mfapi.h>
#include <strmif.h>

#include "platform/windows_com.hpp"

namespace depz::platform::win {

using com::Com;
using com::ensure_com;
using depz::detail::DepzError;

namespace {

std::string hex(HRESULT hr) {
  char b[16];
  std::snprintf(b, sizeof b, "0x%08lx", static_cast<unsigned long>(hr));
  return b;
}

// One property set of the source; it keeps the source alive (shared with the other set).
template <class I>
class ComPropertySet final : public DshowPropertySet {
 public:
  ComPropertySet(std::shared_ptr<MediaSource> source, Com<I> iface, RequestGate &gate)
      : source_(std::move(source)), iface_(std::move(iface)), gate_(gate) {}
  ~ComPropertySet() override {
    ensure_com();
    iface_.reset();
  }
  std::pair<int32_t, int32_t> get(int32_t property) override {
    ensure_com();
    long value = 0, flags = 0;
    std::lock_guard<RequestGate> one(gate_);
    const HRESULT hr = iface_->Get(property, &value, &flags);
    if (hr != S_OK) throw std::runtime_error("Get(" + std::to_string(property) + ") failed: " + hex(hr));
    return {static_cast<int32_t>(value), static_cast<int32_t>(flags)};
  }
  void set(int32_t property, int32_t value, int32_t flags) override {
    ensure_com();
    std::lock_guard<RequestGate> one(gate_);
    const HRESULT hr = iface_->Set(property, value, flags);
    if (hr != S_OK) throw std::runtime_error("Set(" + std::to_string(property) + ") failed: " + hex(hr));
  }

 private:
  std::shared_ptr<MediaSource> source_;
  Com<I> iface_;
  RequestGate &gate_;  // the camera's: request_gate.hpp
};

template <class I>
std::unique_ptr<DshowPropertySet> property_set(const std::shared_ptr<MediaSource> &source, REFIID iid,
                                                RequestGate &gate) {
  Com<I> p;
  if (FAILED(source->unknown()->QueryInterface(iid, reinterpret_cast<void **>(p.put()))) || !p) return nullptr;
  return std::make_unique<ComPropertySet<I>>(source, std::move(p), gate);
}

// The camera's USB port as the listing names it; not known (then no clock is read either): the os_id.
std::string gate_name(const std::string &os_id) {
  try {
    if (const auto node = instance_id_of_device_path(video_input_of(os_id).device_path))
      if (const auto port = usb_port_of_node(*node)) return *port;
  } catch (const std::exception &) {  // it went away since: the caller's requests say so
  }
  return os_id;
}

}  // namespace

std::unique_ptr<CameraControls> open_windows_controls(const std::string &os_id) {
  ensure_com();
  std::shared_ptr<MediaSource> source = open_media_source(os_id);  // throws DepzError
  RequestGate &gate = request_gate(gate_name(os_id));
  auto vpa = property_set<IAMVideoProcAmp>(source, IID_IAMVideoProcAmp, gate);
  auto cc = property_set<IAMCameraControl>(source, IID_IAMCameraControl, gate);
  if (!vpa && !cc)
    throw DepzError(DEPZ_E_UNAVAILABLE, "the camera gives neither IAMVideoProcAmp nor IAMCameraControl",
                    "{\"os_id\": " + depz::detail::json_string(os_id) + "}");
  return std::make_unique<DshowControls>(std::move(vpa), std::move(cc));
}

}  // namespace depz::platform::win

#endif
