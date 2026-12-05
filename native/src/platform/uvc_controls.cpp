// SPDX-License-Identifier: Apache-2.0
//
// The camera controls as raw UVC class requests: uvc_controls.hpp.
#include "platform/uvc_controls.hpp"

namespace depz::platform {

namespace {

const ControlRow &pan_row() { return *control_row("pan_absolute"); }

uint16_t w_value(const ControlRow &r) { return static_cast<uint16_t>(r.selector << 8); }
uint16_t w_index(const ControlRow &r) { return static_cast<uint16_t>((r.uvc_entity << 8) | r.uvc_interface); }

}  // namespace

std::optional<int64_t> uvc_ae_to_v4l2(uint64_t bitmap) noexcept {
  for (int64_t i = 0; i < 4; i++)
    if (kV4l2AeToUvc[i] == bitmap) return i;
  return std::nullopt;
}

std::optional<std::string> uvc_pack(int64_t value, int size, bool is_signed) {
  if (size < 1 || size > 8) return std::nullopt;
  if (size < 8) {
    const int bits = 8 * size;
    if (is_signed) {
      const int64_t lo = -(INT64_C(1) << (bits - 1)), hi = (INT64_C(1) << (bits - 1)) - 1;
      if (value < lo || value > hi) return std::nullopt;
    } else if (value < 0 || value > (INT64_C(1) << bits) - 1) {
      return std::nullopt;
    }
  } else if (!is_signed && value < 0) {
    return std::nullopt;
  }
  std::string out(static_cast<size_t>(size), '\0');
  const uint64_t u = static_cast<uint64_t>(value);
  for (int i = 0; i < size; i++) out[static_cast<size_t>(i)] = static_cast<char>((u >> (8 * i)) & 0xff);
  return out;
}

int64_t uvc_unpack(const std::string &bytes, int size, bool is_signed) {
  uint64_t u = 0;
  for (int i = 0; i < size; i++) u |= static_cast<uint64_t>(static_cast<unsigned char>(bytes[static_cast<size_t>(i)])) << (8 * i);
  if (is_signed && size < 8 && (u >> (8 * size - 1)) & 1) u |= ~UINT64_C(0) << (8 * size);  // sign-extend
  return static_cast<int64_t>(u);
}

UvcControls::UvcControls(std::unique_ptr<UvcTransfer> transfer) : t_(std::move(transfer)) {}

std::optional<std::string> UvcControls::pan_tilt() {
  const ControlRow &r = pan_row();
  std::optional<std::string> raw = t_->control(kUvcGet, kGetCur, w_value(r), w_index(r), 8, nullptr);
  if (!raw || raw->size() < 8) return std::nullopt;
  return raw->substr(0, 8);
}

std::optional<int64_t> UvcControls::get(const std::string &name) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!t_) return std::nullopt;
  const ControlRow *r = control_row(name);
  if (r == nullptr) return std::nullopt;
  if (r->half >= 0) {
    const std::optional<std::string> pair = pan_tilt();
    if (!pair) return std::nullopt;
    return uvc_unpack(pair->substr(static_cast<size_t>(r->half), 4), 4, true);
  }
  std::optional<std::string> raw =
      t_->control(kUvcGet, kGetCur, w_value(*r), w_index(*r), static_cast<uint16_t>(r->size), nullptr);
  if (!raw || raw->size() < static_cast<size_t>(r->size)) return std::nullopt;
  const int64_t v = uvc_unpack(*raw, r->size, r->is_signed);
  if (name == "auto_exposure") return uvc_ae_to_v4l2(static_cast<uint64_t>(v)).value_or(v);
  return v;
}

bool UvcControls::set(const std::string &name, int64_t value) {
  std::lock_guard<std::mutex> lock(mu_);
  if (!t_) return false;
  const ControlRow *r = control_row(name);
  if (r == nullptr) return false;
  if (r->half >= 0) {  // one control for both: the other half written back as read
    std::optional<std::string> pair = pan_tilt();
    if (!pair) return false;
    const std::optional<std::string> half = uvc_pack(value, 4, true);
    if (!half) return false;
    pair->replace(static_cast<size_t>(r->half), 4, *half);
    const ControlRow &p = pan_row();
    return t_->control(kUvcSet, kSetCur, w_value(p), w_index(p), 8, &*pair).has_value();
  }
  int64_t v = value;
  if (name == "auto_exposure") {
    if (value < 0 || value > 3) return false;
    v = kV4l2AeToUvc[value];
  }
  const std::optional<std::string> payload = uvc_pack(v, r->size, r->is_signed);
  if (!payload) return false;
  return t_->control(kUvcSet, kSetCur, w_value(*r), w_index(*r), static_cast<uint16_t>(r->size), &*payload)
      .has_value();
}

void UvcControls::close() {
  std::lock_guard<std::mutex> lock(mu_);
  t_.reset();
}

}  // namespace depz::platform
