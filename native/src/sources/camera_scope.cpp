// SPDX-License-Identifier: Apache-2.0
#include "sources/camera_scope.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <locale>
#include <regex>
#include <map>
#include <set>
#include <sstream>

#include "common/abi.hpp"
#include "common/py_repr.hpp"
#include "recording/replay.hpp"
#include "sources/camera_capture.hpp"
#include "sources/exposure_control.hpp"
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
  for (const depz_control_t &row : settings(recorded)) out.push_back(row);
  return out;
}

std::vector<depz_control_t> CameraScope::settings(const ojson &recorded) const {
  if (s_.exposure) return s_.exposure->rows();
  std::vector<depz_control_t> out;
  if (s_.kind != CameraScopeSource::Kind::recording || !s_.recorded.list) return out;
  out = s_.recorded.list(recorded);
  for (depz_control_t &row : out) {
    const std::optional<double> v = value(row.name, recorded);
    row.has_value = v ? 1 : 0;
    row.value = v.value_or(std::nan(""));
  }
  return out;
}

size_t CameraScope::count() const {
  if (s_.kind == CameraScopeSource::Kind::program) return s_.program.list ? s_.program.list().size() : 0;
  if (s_.kind == CameraScopeSource::Kind::camera && !s_.handle) return 0;
  if (s_.kind == CameraScopeSource::Kind::recording && (!s_.replay || !s_.replay->is_open())) return 0;
  return table_.n + settings(recorded_values()).size();
}

std::optional<depz_control_t> CameraScope::at(size_t i) const {
  if (s_.kind == CameraScopeSource::Kind::program) {
    const std::vector<depz_control_t> all = list();
    if (i >= all.size()) return std::nullopt;
    return all[i];
  }
  if (i >= count()) return std::nullopt;
  if (i >= table_.n) {
    const std::vector<depz_control_t> rows = settings(recorded_values());
    if (i - table_.n >= rows.size()) return std::nullopt;  // (the replay went on)
    return rows[i - table_.n];
  }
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
  if (s_.exposure && s_.exposure->owns(name))
    for (const depz_control_t &row : s_.exposure->rows())
      if (name == row.name) return row;
  const ojson recorded = recorded_values();
  if (s_.kind == CameraScopeSource::Kind::recording && table_.find(name) == nullptr)
    for (const depz_control_t &row : settings(recorded))
      if (name == row.name) return row;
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
    if (!std::isfinite(value))
      throw DepzError(DEPZ_E_INVALID_ARGUMENT, "the value of " + name + " must be a finite number", ojson{{"name", name}}.dump());
    if (!s_.program.set(name, value))
      throw DepzError(DEPZ_E_UNAVAILABLE, "the camera refused " + name + "=" + ojson(value).dump(),
                      ojson{{"name", name}, {"value", value}}.dump());
    return;
  }
  if (!s_.handle) throw DepzError(DEPZ_E_UNAVAILABLE, no_handle_message(), ojson{{"name", name}}.dump());
  if (!std::isfinite(value) || std::fabs(value) >= 9.2e18)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "the value of " + name + " must be a finite number", ojson{{"name", name}}.dump());
  bool ok = false;
  try {
    if (s_.exposure) ok = s_.exposure->set(name, value);  // (a write it makes is told to the frame timer there)
    else
      ok = set_observed(
          *s_.handle,
          {[this](const std::string &n, double v) { return write_starts(n, v); }, s_.after_automatic, s_.log}, name,
          value, static_cast<int64_t>(std::trunc(value)));  // Python: int(value)
  } catch (const DepzError &) {
    throw;
  } catch (const std::exception &e) {  // a value the control cannot carry
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, e.what(), ojson{{"name", name}, {"value", value}}.dump());
  }
  if (!ok)
    throw DepzError(DEPZ_E_UNAVAILABLE, "the camera refused " + name + "=" + ojson(value).dump(),
                    ojson{{"name", name}, {"value", value}}.dump());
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
  if (s_.exposure && s_.exposure->owns(name)) {
    if (const std::optional<depz_enum_member_t> m = s_.exposure->member(name, i)) return *m;
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "no such member of the control");
  }
  const cameras::ControlData *c = table_.find(name);
  if (c == nullptr) {
    const ojson recorded = recorded_values();
    for (const depz_control_t &row : settings(recorded)) {
      if (name != row.name) continue;
      if (s_.recorded.enum_member)
        if (const std::optional<depz_enum_member_t> m = s_.recorded.enum_member(recorded, name, i)) return *m;
      throw DepzError(DEPZ_E_INVALID_ARGUMENT, "no such member of the control");
    }
    throw DepzError(DEPZ_E_NOT_FOUND, "no such control", ojson{{"control", name}}.dump());
  }
  if (i >= c->n_members) throw DepzError(DEPZ_E_INVALID_ARGUMENT, "no such member of the control");
  depz_enum_member_t m{};
  m.struct_size = sizeof m;
  m.value = c->members[i].value;
  copy_text_or_throw(m.label, c->members[i].label, "label");
  return m;
}

std::function<void()> CameraScope::write_starts(const std::string &name, double value) const {
  if (s_.capture_mu && s_.capture_slot) {  // the capture of now (a reopen replaces it)
    bool snaps = false;
    {
      std::lock_guard<std::mutex> lock(*s_.capture_mu);
      snaps = *s_.capture_slot && (*s_.capture_slot)->anti_banding() != nullptr;
    }
    const std::optional<double> filter = snaps ? mains_filter(*s_.handle, name) : std::nullopt;
    std::lock_guard<std::mutex> lock(*s_.capture_mu);
    if (*s_.capture_slot) return (*s_.capture_slot)->note_write(name, value, filter);
  }
  return {};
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

std::function<void()> note_write(CameraCapture &capture, platform::CameraControls &handle, const std::string &name,
                                 double value) {
  return capture.note_write(name, value,
                            capture.anti_banding() != nullptr ? mains_filter(handle, name) : std::nullopt);
}

bool CameraScope::camera_open() const {
  if (s_.capture_mu == nullptr || s_.capture_slot == nullptr) return false;
  std::lock_guard<std::mutex> lock(*s_.capture_mu);
  return *s_.capture_slot && (*s_.capture_slot)->is_open();
}

// Why a write has nowhere to go: a recording has no camera; a camera that is not
// streaming gives no handle yet; an open camera whose system gave no handle.
std::string CameraScope::no_handle_message() const {
  if (s_.kind == CameraScopeSource::Kind::recording) return "this source has no camera controls to write (a recording)";
  if (s_.kind != CameraScopeSource::Kind::camera) return "this source has no camera controls to write (a program's frames)";
  if (!camera_open()) return "the camera is not open: its controls are written while it streams";
  return "the camera's controls are not reached on this system by the native SDK yet";
}

ojson CameraScope::recorded_values() const {
  if (s_.kind == CameraScopeSource::Kind::recording && s_.replay) return s_.replay->recorded_camera_controls();
  return ojson::object();
}

std::optional<double> CameraScope::value(const std::string &name, const ojson &recorded) const {
  if (s_.exposure) return s_.exposure->get(name);
  if (s_.handle) {
    try {
      if (const std::optional<int64_t> v = s_.handle->get(name)) return static_cast<double>(*v);
    } catch (const std::exception &) {
    }
    return std::nullopt;
  }
  const auto it = recorded.find(name);
  if (it != recorded.end() && it->is_boolean()) return it->get<bool>() ? 1.0 : 0.0;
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

std::vector<std::pair<std::string, ojson>> writes_of(const std::vector<depz_control_t> &now, const ojson &values) {
  std::map<std::string, std::string> gate_of;
  std::set<std::string> gates, names, changed;
  for (const depz_control_t &c : now) {
    names.insert(c.name);
    if (c.auto_companion[0] != '\0') gates.insert(gate_of[c.name] = c.auto_companion);
    const auto v = values.find(c.name);
    if (v != values.end() && !(c.has_value && v->is_number() && v->get<double>() == c.value)) changed.insert(c.name);
  }
  // manual once this is written: what is asked for it, else what the camera has
  const auto manual = [&](const std::string &gate) {
    for (const depz_control_t &c : now)
      if (gate == c.name) {
        const auto v = values.find(gate);
        const std::optional<double> is = v != values.end() && v->is_number() ? std::optional(v->get<double>())
                                         : c.has_value                       ? std::optional(c.value)
                                                                             : std::nullopt;
        return is == (c.type == DEPZ_CONTROL_BOOL ? 0.0 : 1.0);
      }
    return false;
  };
  const auto written = [&](const std::string &n) {
    if (!values.contains(n) || (n == "exposure" && values.contains("exposure_ms") && names.count("exposure_ms"))) return false;
    const auto gate = gate_of.find(n);
    return !names.count(n) || changed.count(n) || (gate != gate_of.end() && (changed.count(gate->second) || manual(gate->second)));
  };
  std::vector<std::pair<std::string, ojson>> out;
  for (const bool gate : {true, false})
    for (const depz_control_t &c : now)
      if ((gates.count(c.name) != 0) == gate && written(c.name)) out.emplace_back(c.name, values[c.name]);
  // a smallest gain above the largest is refused: moving up, the largest goes first
  const auto at = [&](const char *n) { return std::find_if(out.begin(), out.end(), [&](const auto &w) { return w.first == n; }); };
  const auto low = at("gain_min"), high = at("gain_max");
  if (low != out.end() && high != out.end() && low->second.is_number())
    for (const depz_control_t &c : now)
      if (std::string_view(c.name) == "gain_max" && c.has_value && low->second.get<double>() > c.value)
        std::iter_swap(low, high);
  for (const auto &[n, v] : values.items())
    if (!names.count(n)) out.emplace_back(n, v);
  return out;
}

void apply_initial_controls(platform::CameraControls &handle, ExposureSettings *limits, const ojson &values,
                            const std::function<void(const std::string &)> &warn,
                            const ObservedWrites &with) {
  if (!values.is_object()) return;
  // both gain limits given: what a program set before must not refuse one of them
  if (limits != nullptr && limits->has("gain_min") && values.contains("gain_min") && values.contains("gain_max")) {
    limits->set("gain_min", 0);
    limits->set("gain_max", 95);
  }
  // the automatic switches first: a step of the automatic takes the place of the values written before the switch
  std::vector<std::pair<std::string, ojson>> ordered;
  for (const bool switches : {true, false})
    for (const auto &[name, given] : values.items())
      if ((name == "auto_exposure" || name == "white_balance_auto" || name == "focus_auto") == switches)
        ordered.emplace_back(name, given);
  for (const auto &[name, given] : ordered) {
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
      if (limits != nullptr && limits->has(name)) {
        limits->set(name, *v);
        continue;
      }
      if (!set_observed(handle, with, name, *v, static_cast<int64_t>(std::trunc(*v)))) failed();
    } catch (const std::exception &) {
      failed();
    }
  }
}

}  // namespace depz::sources
