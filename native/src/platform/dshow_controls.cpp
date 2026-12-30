// SPDX-License-Identifier: Apache-2.0
//
// The Windows camera controls' rules: dshow_controls.hpp.
#include "platform/dshow_controls.hpp"

#include <limits>
#include <string_view>

#include "common/abi.hpp"

namespace depz::platform {

namespace {

bool fits_long(int64_t v) {
  return v >= std::numeric_limits<int32_t>::min() && v <= std::numeric_limits<int32_t>::max();
}

// {C6E13360-30AC-11D0-A18C-00A0C9118956}
KsVideoProcAmp request(int32_t property, uint32_t type, int32_t value, int32_t flags) {
  return {{0x60, 0x33, 0xe1, 0xc6, 0xac, 0x30, 0xd0, 0x11, 0xa1, 0x8c, 0x00, 0xa0, 0xc9, 0x11, 0x89, 0x56},
          static_cast<uint32_t>(property), type, value, static_cast<uint32_t>(flags), 0, 0};
}

}  // namespace

DshowControls::DshowControls(std::unique_ptr<DshowPropertySet> vpa, std::unique_ptr<DshowPropertySet> cc,
                             std::unique_ptr<DshowPropertySet> ks)
    : vpa_(std::move(vpa)), cc_(std::move(cc)), ks_(std::move(ks)) {}

std::pair<int32_t, int32_t> KsPropertySet::get(int32_t property) {
  KsVideoProcAmp d = request(property, kKsGet, 0, kDshowFlagManual);
  send_(d);
  return {d.value, static_cast<int32_t>(d.flags)};
}

void KsPropertySet::set(int32_t property, int32_t value, int32_t flags) {
  KsVideoProcAmp d = request(property, kKsSet, value, flags);
  send_(d);
}

std::optional<int64_t> DshowControls::get(const std::string &name) {
  std::lock_guard<std::mutex> lock(mu_);
  DshowPropertySet *iface = nullptr;
  int32_t prop = -1;
  const ControlRow *row = control_row(name);
  if (name == "auto_exposure") {
    iface = cc_.get(), prop = kCcExposure;
  } else if (name == "white_balance_auto") {
    iface = vpa_.get(), prop = kVpaWhiteBalance;
  } else if (name == "focus_auto") {
    iface = cc_.get(), prop = kCcFocus;
  } else if (name == "power_line_frequency") {
    iface = ks_.get(), prop = kKsPowerlineFrequency;
  } else if (row != nullptr && row->dshow_property >= 0) {
    iface = std::string_view(row->dshow) == "vpa" ? vpa_.get() : cc_.get();
    prop = row->dshow_property;
  } else {
    return std::nullopt;
  }
  if (iface == nullptr) return std::nullopt;
  std::pair<int32_t, int32_t> got;
  try {
    got = iface->get(prop);
  } catch (const std::exception &) {
    return std::nullopt;  // (the reference logs it, throttled)
  }
  const auto [value, flags] = got;
  // the V4L2 EXPOSURE_AUTO menu the SDK's spec uses: 3 auto (aperture priority), 1 manual
  if (name == "auto_exposure") return (flags & kDshowFlagAuto) ? 3 : 1;
  if (name == "white_balance_auto" || name == "focus_auto") return (flags & kDshowFlagAuto) ? 1 : 0;
  if (row != nullptr && row->windows_scaled) return static_cast<int64_t>(value) * kPanTiltUnit;
  return value;
}

bool DshowControls::set(const std::string &name, int64_t value) {
  std::lock_guard<std::mutex> lock(mu_);
  if (name == "auto_exposure") return set_flag(cc_.get(), kCcExposure, value != 1);
  if (name == "white_balance_auto") return set_flag(vpa_.get(), kVpaWhiteBalance, value != 0);
  if (name == "focus_auto") return set_flag(cc_.get(), kCcFocus, value != 0);
  if (name == "power_line_frequency") {
    if (ks_ == nullptr || !fits_long(value)) return false;
    try {
      ks_->set(kKsPowerlineFrequency, static_cast<int32_t>(value), kDshowFlagManual);
    } catch (const depz::detail::DepzError &) {
      throw;  // not sent: an earlier request has no answer
    } catch (const std::exception &) {
      return false;
    }
    return true;
  }
  const ControlRow *row = control_row(name);
  if (row == nullptr || row->dshow_property < 0) return false;
  const bool storage = row->storage[0] != '\0';
  if (storage && row->windows_scaled) {
    if (value % kPanTiltUnit != 0) return false;  // only a multiple reaches the camera unchanged
    value /= kPanTiltUnit;
  }
  DshowPropertySet *iface = std::string_view(row->dshow) == "vpa" ? vpa_.get() : cc_.get();
  if (iface == nullptr || !fits_long(value)) return false;
  try {
    if (!storage) {
      // a value written while the setting is automatic: refused, mode and value
      // unchanged (DirectShow would switch the mode to manual with it)
      if (iface->get(row->dshow_property).second & kDshowFlagAuto) return false;
    }
    iface->set(row->dshow_property, static_cast<int32_t>(value), kDshowFlagManual);
  } catch (const depz::detail::DepzError &) {
    throw;  // not sent: an earlier request has no answer
  } catch (const std::exception &) {
    return false;
  }
  return true;
}

bool DshowControls::set_flag(DshowPropertySet *iface, int32_t property, bool automatic) {
  if (iface == nullptr) return false;
  try {
    // only the mode changes: the property's current value handed back with the
    // new flag (manual: the live value under AE becomes the manual baseline)
    const int32_t current = iface->get(property).first;
    iface->set(property, current, automatic ? kDshowFlagAuto : kDshowFlagManual);
  } catch (const depz::detail::DepzError &) {
    throw;  // not sent: an earlier request has no answer
  } catch (const std::exception &) {
    return false;
  }
  return true;
}

void DshowControls::close() {
  std::lock_guard<std::mutex> lock(mu_);
  vpa_.reset();
  cc_.reset();
  ks_.reset();
}

}  // namespace depz::platform
