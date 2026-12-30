// SPDX-License-Identifier: Apache-2.0
//
// A camera's controls on Windows (open): DshowControls (dshow_controls.hpp, the rules)
// over the IAMVideoProcAmp / IAMCameraControl / IKsControl of the camera's Media Foundation media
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

// IKsControl (ksproxy.h {28F54685-06FD-11D2-B27A-00A0C9223196}), declared here: the header's shape
// differs between the Windows SDK and MinGW.
struct KsControl : public IUnknown {
  virtual HRESULT STDMETHODCALLTYPE KsProperty(void *property, ULONG property_size, void *data, ULONG data_size,
                                               ULONG *returned) = 0;
  virtual HRESULT STDMETHODCALLTYPE KsMethod(void *method, ULONG method_size, void *data, ULONG data_size,
                                             ULONG *returned) = 0;
  virtual HRESULT STDMETHODCALLTYPE KsEvent(void *event, ULONG event_size, void *data, ULONG data_size,
                                            ULONG *returned) = 0;
};
constexpr IID kIidKsControl = {0x28F54685, 0x06FD, 0x11D2, {0xB2, 0x7A, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96}};

// The driver's own properties (the mains filter); null: the source has no IKsControl.
std::unique_ptr<DshowPropertySet> ks_property_set(const std::shared_ptr<MediaSource> &source, RequestGate &gate) {
  Com<KsControl> p;
  if (FAILED(source->unknown()->QueryInterface(kIidKsControl, reinterpret_cast<void **>(p.put()))) || !p) return nullptr;
  struct Held {  // the interface goes before the source, on a thread with COM
    std::shared_ptr<MediaSource> source;
    Com<KsControl> iface;
    Held(std::shared_ptr<MediaSource> s, Com<KsControl> i) : source(std::move(s)), iface(std::move(i)) {}
    ~Held() {
      ensure_com();
      iface.reset();
    }
  };
  auto held = std::make_shared<Held>(source, std::move(p));
  return std::make_unique<KsPropertySet>([held, &gate](KsVideoProcAmp &d) {
    ensure_com();
    ULONG returned = 0;
    std::lock_guard<RequestGate> one(gate);
    const HRESULT hr = held->iface->KsProperty(&d, sizeof d, &d, sizeof d, &returned);
    if (hr != S_OK) throw std::runtime_error("KsProperty(" + std::to_string(d.id) + ") failed: " + hex(hr));
  });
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
  return std::make_unique<DshowControls>(std::move(vpa), std::move(cc), ks_property_set(source, gate));
}

}  // namespace depz::platform::win

#endif
