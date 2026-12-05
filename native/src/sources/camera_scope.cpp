// SPDX-License-Identifier: Apache-2.0
#include "sources/camera_scope.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <locale>
#include <regex>
#include <sstream>

#include "common/abi.hpp"
#include "common/py_repr.hpp"
#include "recording/replay.hpp"
#include "sources/camera_capture.hpp"
#include "timing/host_clock.hpp"

namespace depz::sources {

using depz::detail::copy_text_or_throw;
using depz::detail::DepzError;
using ojson = recording::ojson;

namespace {

depz_control_type control_type(const char *type) {
  const std::string t = type;
  if (t == "float") return DEPZ_CONTROL_FLOAT;
  if (t == "bool") return DEPZ_CONTROL_BOOL;
  if (t == "enum") return DEPZ_CONTROL_ENUM;
  return DEPZ_CONTROL_INT;
}

// A name the camera's table does not describe: its value only.
depz_control_t bare(const std::string &name, std::optional<double> value) {
  depz_control_t o{};
  o.struct_size = sizeof o;
  copy_text_or_throw(o.name, name, "name");
  o.type = DEPZ_CONTROL_INT;
  o.min = o.max = o.step = o.default_value = std::nan("");
  o.has_value = value ? 1 : 0;
  o.value = value.value_or(std::nan(""));
  o.writable = 1;
  return o;
}

// Python's repr() of the value a program gave (the reference's warning: %r).
std::string value_repr(const ojson &v) {
  if (v.is_string()) return depz::py::str_repr(v.get<std::string>());
  if (v.is_boolean()) return v.get<bool>() ? "True" : "False";
  if (v.is_null()) return "None";
  if (v.is_number_float()) return depz::py::float_repr(v.get<double>());
  return v.dump();
}

}  // namespace

const cameras::ControlData *ControlTable::find(std::string_view name) const {
  for (size_t i = 0; i < n; i++)
    if (name == rows[i].name) return &rows[i];
  return nullptr;
}

ControlTable family_table(std::string_view family) {
  ControlTable t;
  if (const cameras::FamilyData *f = cameras::spec_by_camera_family(family)) t.rows = cameras::platform_controls(*f, &t.n);
  return t;
}

depz_control_t describe(const cameras::ControlData &c, std::optional<double> value) {
  depz_control_t o{};
  o.struct_size = sizeof o;
  copy_text_or_throw(o.name, c.name, "name");
  copy_text_or_throw(o.label, c.label, "label");
  copy_text_or_throw(o.unit, c.unit, "unit");
  o.type = control_type(c.type);
  o.is_text = 0;
  o.min = c.min;
  o.max = c.max;
  o.step = c.step;
  o.has_value = value ? 1 : 0;
  o.value = value.value_or(std::nan(""));
  o.has_default = std::isnan(c.default_value) ? 0 : 1;
  o.default_value = c.default_value;
  o.enum_count = static_cast<int32_t>(c.n_members);
  o.writable = c.writable ? 1 : 0;
  copy_text_or_throw(o.auto_companion, c.auto_companion, "auto_companion");
  o.updatable_by_auto = c.updatable_by_auto ? 1 : 0;
  return o;
}

bool is_storage_control(std::string_view name) noexcept {
  const platform::ControlRow *row = platform::control_row(name);
  return row != nullptr && row->storage != nullptr && row->storage[0] != '\0';
}

CameraScope::CameraScope(CameraScopeSource s) : s_(std::move(s)) {
  if (s_.kind != CameraScopeSource::Kind::program) table_ = family_table(s_.family);
}

std::vector<depz_control_t> CameraScope::list() const {
  std::vector<depz_control_t> out;
  if (s_.kind == CameraScopeSource::Kind::program) return s_.program.list ? s_.program.list() : out;
  if (s_.kind == CameraScopeSource::Kind::camera && !s_.handle) return out;
  if (s_.kind == CameraScopeSource::Kind::recording && (!s_.replay || !s_.replay->is_open())) return out;
  const ojson recorded = recorded_values();
  for (size_t i = 0; i < table_.n; i++) out.push_back(describe(table_.rows[i], value(table_.rows[i].name, recorded)));
  return out;
}

size_t CameraScope::count() const {
  if (s_.kind == CameraScopeSource::Kind::program) return s_.program.list ? s_.program.list().size() : 0;
  if (s_.kind == CameraScopeSource::Kind::camera && !s_.handle) return 0;
  if (s_.kind == CameraScopeSource::Kind::recording && (!s_.replay || !s_.replay->is_open())) return 0;
  return table_.n;
}

std::optional<depz_control_t> CameraScope::at(size_t i) const {
  if (s_.kind == CameraScopeSource::Kind::program) {
    const std::vector<depz_control_t> all = list();
    if (i >= all.size()) return std::nullopt;
    return all[i];
  }
  if (i >= count()) return std::nullopt;
  return describe(table_.rows[i], value(table_.rows[i].name, recorded_values()));
}

depz_control_t CameraScope::get(const std::string &name) const {
  if (s_.kind == CameraScopeSource::Kind::program) {
    // Pipeline._camera_control_get: the handle's read when there is a handle, else the
    // value the list gives; described as the list describes it
    const std::vector<depz_control_t> all = list();
    const auto it = std::find_if(all.begin(), all.end(), [&](const depz_control_t &c) { return name == c.name; });
    std::optional<double> v;
    if (s_.program.set) {
      if (s_.program.get) v = s_.program.get(name);
    } else if (it != all.end() && it->has_value) {
      v = it->value;
    }
    if (it == all.end()) return bare(name, v);
    depz_control_t c = *it;
    c.has_value = v ? 1 : 0;
    c.value = v.value_or(std::nan(""));
    return c;
  }
  const ojson recorded = recorded_values();
  std::optional<double> v;
  if (s_.handle || s_.kind == CameraScopeSource::Kind::recording) v = value(name, recorded);
  if (const cameras::ControlData *c = table_.find(name)) return describe(*c, v);
  return bare(name, v);
}

void CameraScope::set(const std::string &name, double value) {
  if (is_storage_control(name))
    throw DepzError(DEPZ_E_INVALID_ARGUMENT,
                    name + " holds the stored calibration correction; it is read-only here (the correction API writes it)",
                    ojson{{"name", name}, {"reason", "storage_control"}}.dump());
  if (s_.kind == CameraScopeSource::Kind::program) {
    // Pipeline._camera_control_set: the program's handle gets float(value) as it is
    if (!s_.program.set) throw DepzError(DEPZ_E_UNAVAILABLE, no_handle_message(), ojson{{"name", name}}.dump());
    if (!s_.program.set(name, value))
      throw DepzError(DEPZ_E_UNAVAILABLE, "the camera refused " + name + "=" + ojson(value).dump(),
                      ojson{{"name", name}, {"value", value}}.dump());
    return;
  }
  if (!s_.handle) throw DepzError(DEPZ_E_UNAVAILABLE, no_handle_message(), ojson{{"name", name}}.dump());
  if (!std::isfinite(value) || std::fabs(value) >= 9.2e18)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "a control's value must be a finite number", ojson{{"name", name}}.dump());
  bool ok = false;
  // the camera takes the value when it arrives, not when the call returns (a write may block)
  const int64_t at_ns = capture_now_ns();
  try {
    ok = s_.handle->set(name, static_cast<int64_t>(std::trunc(value)));  // Python: int(value)
  } catch (const DepzError &) {
    throw;
  } catch (const std::exception &e) {  // a value the control cannot carry
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, e.what(), ojson{{"name", name}, {"value", value}}.dump());
  }
  if (!ok)
    throw DepzError(DEPZ_E_UNAVAILABLE, "the camera refused " + name + "=" + ojson(value).dump(),
                    ojson{{"name", name}, {"value", value}}.dump());
  if (s_.capture_mu && s_.capture_slot) {  // the capture of now (a reopen replaces it)
    const std::optional<double> filter = mains_filter(*s_.handle, name);
    std::lock_guard<std::mutex> lock(*s_.capture_mu);
    if (*s_.capture_slot) (*s_.capture_slot)->note_control(name, value, at_ns, filter);
  } else if (s_.capture) {
    note_written(*s_.capture, *s_.handle, name, value, at_ns);
  }
}

depz_enum_member_t CameraScope::enum_member(const std::string &name, size_t i) const {
  if (s_.kind == CameraScopeSource::Kind::program) {
    const std::vector<depz_control_t> all = list();
    const auto it = std::find_if(all.begin(), all.end(), [&](const depz_control_t &c) { return name == c.name; });
    if (it == all.end()) throw DepzError(DEPZ_E_NOT_FOUND, "no such control", ojson{{"control", name}}.dump());
    std::optional<depz_enum_member_t> m;
    if (static_cast<int64_t>(i) < it->enum_count && s_.program.enum_member) m = s_.program.enum_member(name, i);
    if (!m) throw DepzError(DEPZ_E_INVALID_ARGUMENT, "no such member of the control");
    return *m;
  }
  const cameras::ControlData *c = table_.find(name);
  if (c == nullptr) throw DepzError(DEPZ_E_NOT_FOUND, "no such control", ojson{{"control", name}}.dump());
  if (i >= c->n_members) throw DepzError(DEPZ_E_INVALID_ARGUMENT, "no such member of the control");
  depz_enum_member_t m{};
  m.struct_size = sizeof m;
  m.value = c->members[i].value;
  copy_text_or_throw(m.label, c->members[i].label, "label");
  return m;
}

int64_t CameraScope::capture_now_ns() const {
  if (s_.capture_mu && s_.capture_slot) {
    std::lock_guard<std::mutex> lock(*s_.capture_mu);
    if (*s_.capture_slot) return (*s_.capture_slot)->now_ns();
  }
  return depz::timing::host_clock_ns();
}

std::optional<double> mains_filter(platform::CameraControls &handle, const std::string &name) {
  // read now: another program may have changed it
  if (name != "exposure") return std::nullopt;
  try {
    if (const std::optional<int64_t> v = handle.get("power_line_frequency")) return static_cast<double>(*v);
  } catch (const std::exception &) {  // not readable: no snap
  }
  return std::nullopt;
}

void note_written(CameraCapture &capture, platform::CameraControls &handle, const std::string &name, double value,
                  int64_t at_ns) {
  // the frame timer hears of it, with the mains filter an exposure snaps to
  capture.note_control(name, value, at_ns, mains_filter(handle, name));
}

// Why a write has nowhere to go: a recording has no camera; a camera that is not
// streaming gives no handle yet; an open camera whose system gave no handle.
std::string CameraScope::no_handle_message() const {
  if (s_.kind == CameraScopeSource::Kind::recording) return "this source has no camera controls to write (a recording)";
  if (s_.kind != CameraScopeSource::Kind::camera) return "this source has no camera controls to write (a program's frames)";
  if (!s_.capture || !s_.capture->is_open()) return "the camera is not open: its controls are written while it streams";
  return "the camera's controls are not reached on this system by the native SDK yet";
}

ojson CameraScope::recorded_values() const {
  if (s_.kind == CameraScopeSource::Kind::recording && s_.replay) return s_.replay->recorded_camera_controls();
  return ojson::object();
}

std::optional<double> CameraScope::value(const std::string &name, const ojson &recorded) const {
  if (s_.handle) {
    try {
      if (const std::optional<int64_t> v = s_.handle->get(name)) return static_cast<double>(*v);
    } catch (const std::exception &) {
    }
    return std::nullopt;
  }
  const auto it = recorded.find(name);
  if (it != recorded.end() && it->is_number()) return it->get<double>();
  return std::nullopt;
}

std::optional<double> py_float(const ojson &v) {
  if (v.is_boolean()) return v.get<bool>() ? 1.0 : 0.0;
  if (v.is_number()) return v.get<double>();
  if (!v.is_string()) return std::nullopt;
  std::string t = v.get<std::string>();
  auto space = [](unsigned char c) { return std::isspace(c) != 0; };
  while (!t.empty() && space(static_cast<unsigned char>(t.back()))) t.pop_back();
  size_t b = 0;
  while (b < t.size() && space(static_cast<unsigned char>(t[b]))) b++;
  t.erase(0, b);
  std::string low = t;
  std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  const bool neg = !low.empty() && low[0] == '-';
  const std::string body = (!low.empty() && (low[0] == '-' || low[0] == '+')) ? low.substr(1) : low;
  if (body == "inf" || body == "infinity") return neg ? -INFINITY : INFINITY;
  if (body == "nan") return std::nan("");
  // float()'s decimal literal: digits with single underscores between them
  static const std::regex literal(R"(^[+-]?((\d(_?\d)*)(\.(\d(_?\d)*)?)?|\.\d(_?\d)*)([eE][+-]?\d(_?\d)*)?$)");
  if (!std::regex_match(t, literal)) return std::nullopt;
  t.erase(std::remove(t.begin(), t.end(), '_'), t.end());
  std::istringstream in(t);
  in.imbue(std::locale::classic());
  double d = 0;
  in >> d;
  if (in.fail()) {  // out of a double's range: Python gives inf
    const size_t e = t.find_first_of("eE");
    const bool tiny = e != std::string::npos && t.find('-', e) != std::string::npos;
    if (tiny) return t[0] == '-' ? -0.0 : 0.0;
    return t[0] == '-' ? -INFINITY : INFINITY;
  }
  return d;
}

void apply_initial_controls(platform::CameraControls &handle, const ojson &values,
                            const std::function<void(const std::string &)> &warn,
                            const std::function<void(const std::string &, double, int64_t)> &taken) {
  if (!values.is_object()) return;
  for (const auto &[name, given] : values.items()) {
    auto failed = [&] {
      if (warn) warn("initial control " + depz::py::str_repr(name) + "=" + value_repr(given) + " failed (non-fatal)");
    };
    // the public paths' refusal of a storage control (CameraScope::set), as the reference's
    // control handle raises it: warned of and skipped
    if (is_storage_control(name)) {
      failed();
      continue;
    }
    const std::optional<double> v = py_float(given);
    // float() refused it, or the handle's int() cannot (nan, inf), or no integer the
    // control carries (the reference's struct.pack of a 32-bit value)
    if (!v || !std::isfinite(*v) || std::fabs(*v) >= 9.2e18) {
      failed();
      continue;
    }
    try {
      const int64_t at_ns = depz::timing::host_clock_ns();  // as _ObservedControls.set
      if (handle.set(name, static_cast<int64_t>(std::trunc(*v))) && taken) taken(name, *v, at_ns);
    } catch (const std::exception &) {
      failed();
    }
  }
}

}  // namespace depz::sources
