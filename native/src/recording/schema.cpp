// SPDX-License-Identifier: Apache-2.0
//
// The schema of DEPZ recordings: see schema.hpp.
#include "recording/schema.hpp"

#include <cmath>
#include <limits>

#include "common/abi.hpp"
#include "common/abi.hpp"
#include "common/py_repr.hpp"
#include "common/pynum.hpp"
#include "common/read_json.hpp"

namespace depz::recording {

using depz::detail::DepzError;
using depz::detail::json_string;

const std::map<std::string, std::vector<std::string>> &track_keys() {
  static const std::map<std::string, std::vector<std::string>> keys = [] {
    std::map<std::string, std::vector<std::string>> k;
    k["calibration"] = {"cause", "calibration", "correction", "event"};
    k["recalibration"] = {"config",   "state",             "reason",                  "shape_grade",
                          "row_misalignment_px",         "row_uncertainty_px",      "distance",
                          "distance_shift_px",           "distance_uncertainty_px", "points",
                          "coverage", "px_basis"};
    k["camera_controls"] = {};
    k["pipeline"] = {"mono_eye"};
    std::vector<std::string> ft = {"sequence"};
    for (auto f : kTimingFields) ft.emplace_back(f);
    ft.insert(ft.end(), {"clock_domain", "device", "frame_record"});
    k["frame_timing"] = ft;
    k["stats"] = {kStatsFields.begin(), kStatsFields.end()};
    k["recording"] = {"paused"};
    return k;
  }();
  return keys;
}

namespace {

void dump(std::string &out, const ojson &v, int indent, int level) {
  using T = ojson::value_t;
  auto newline = [&](int lvl) {
    out += '\n';
    out.append(static_cast<size_t>(indent * lvl), ' ');
  };
  switch (v.type()) {
    case T::null: out += "null"; break;
    case T::boolean: out += v.get<bool>() ? "true" : "false"; break;
    case T::number_integer: out += std::to_string(v.get<int64_t>()); break;
    case T::number_unsigned: out += std::to_string(v.get<uint64_t>()); break;
    case T::number_float: {
      const double d = v.get<double>();
      out += std::isfinite(d) ? depz::py::float_repr(d) : "null";  // JSON has no NaN or Infinity
      break;
    }
    case T::string: out += depz::detail::json_string(v.get_ref<const std::string &>()); break;
    case T::array: {
      if (v.empty()) {
        out += "[]";
        break;
      }
      out += '[';
      bool first = true;
      for (const auto &e : v) {
        if (!first) out += ',';
        first = false;
        if (indent >= 0) newline(level + 1);
        dump(out, e, indent, level + 1);
      }
      if (indent >= 0) newline(level);
      out += ']';
      break;
    }
    case T::object: {
      if (v.empty()) {
        out += "{}";
        break;
      }
      out += '{';
      bool first = true;
      for (auto it = v.begin(); it != v.end(); ++it) {
        if (!first) out += ',';
        first = false;
        if (indent >= 0) newline(level + 1);
        out += depz::detail::json_string(it.key());
        out += indent >= 0 ? ": " : ":";
        dump(out, it.value(), indent, level + 1);
      }
      if (indent >= 0) newline(level);
      out += '}';
      break;
    }
    case T::binary:
    case T::discarded: out += "null"; break;
  }
}

}  // namespace

std::string recording_json(const ojson &value, int indent) {
  std::string out;
  dump(out, value, indent, 0);
  return out;
}

std::optional<int64_t> python_int(std::string_view text) {
  auto space = [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; };
  size_t a = 0, b = text.size();
  while (a < b && space(text[a])) a++;
  while (b > a && space(text[b - 1])) b--;
  if (a == b) return std::nullopt;
  bool neg = false;
  if (text[a] == '+' || text[a] == '-') neg = text[a++] == '-';
  if (a == b) return std::nullopt;
  depz::py::i128 v = 0;
  bool last_digit = false;
  for (size_t k = a; k < b; k++) {
    const char c = text[k];
    if (c == '_') {
      if (!last_digit || k + 1 == b) return std::nullopt;
      last_digit = false;
      continue;
    }
    if (c < '0' || c > '9') return std::nullopt;
    v = v * 10 + (c - '0');
    if (v > static_cast<depz::py::i128>(std::numeric_limits<int64_t>::max()) + 1) return std::nullopt;
    last_digit = true;
  }
  if (!last_digit) return std::nullopt;
  if (neg) v = -v;
  if (v > std::numeric_limits<int64_t>::max()) return std::nullopt;
  return static_cast<int64_t>(v);
}

std::optional<int64_t> schema_of(const std::map<std::string, std::string> &tags) {
  auto it = tags.find(std::string(kSchemaTag));
  if (it == tags.end()) return std::nullopt;
  return python_int(it->second);
}

void check_schema(const std::map<std::string, std::string> &tags, const std::string &path) {
  const std::optional<int64_t> schema = schema_of(tags);
  if (schema && *schema == kSchema) return;
  const std::string details = "{\"path\": " + json_string(path) +
                              ", \"schema\": " + (schema ? std::to_string(*schema) : std::string("null")) + "}";
  if (schema) {
    for (int m : kMigratedSchemas) {
      if (*schema == m)
        throw DepzError(DEPZ_E_RECORDING_NEEDS_MIGRATION,
                        path + ": recording schema " + std::to_string(*schema) + " needs a migration to schema " +
                            std::to_string(kSchema),
                        details);
    }
  }
  std::string text;
  if (!schema) {
    text = path + " is no DEPZ recording (it carries no " + std::string(kSchemaTag) + " tag)";
  } else if (*schema > kSchema) {
    text = path + " is a recording of schema " + std::to_string(*schema) + ", newer than this SDK's (" +
           std::to_string(kSchema) + "): a newer SDK opens it";
  } else {
    text = path + " is a recording of schema " + std::to_string(*schema) + ", which this SDK neither opens (schema " +
           std::to_string(kSchema) + ") nor migrates (schema 3)";
  }
  throw DepzError(DEPZ_E_RECORDING_UNSUPPORTED, text, details);
}

// Python's int(value) of a JSON value, none for None or a value it refuses.
std::optional<int64_t> int_or_none(const ojson *v) {
  if (v == nullptr || v->is_null()) return std::nullopt;
  if (v->is_boolean()) return v->get<bool>() ? 1 : 0;
  if (v->is_number_integer()) return v->get<int64_t>();
  if (v->is_number_float()) {
    const double d = v->get<double>();
    if (!std::isfinite(d)) return std::nullopt;
    return static_cast<int64_t>(std::trunc(d));
  }
  if (v->is_string()) return python_int(v->get_ref<const std::string &>());
  return std::nullopt;
}

namespace {

const ojson *member(const ojson &doc, const char *key) {
  auto it = doc.find(key);
  return it == doc.end() ? nullptr : &*it;
}

// Python's str(value) of a JSON scalar.
std::string py_str(const ojson &v) {
  if (v.is_string()) return v.get<std::string>();
  if (v.is_boolean()) return v.get<bool>() ? "True" : "False";
  if (v.is_number_float()) return depz::py::float_repr(v.get<double>());
  if (v.is_number()) return v.dump();
  return recording_json(v);
}

}  // namespace

std::optional<std::array<double, 4>> recorded_correction(const ojson &doc) {
  if (!doc.is_object()) return std::nullopt;
  std::array<double, 4> c{};
  for (size_t k = 0; k < kCorrectionKeys.size(); k++) {
    const ojson *v = member(doc, std::string(kCorrectionKeys[k]).c_str());
    if (v == nullptr) continue;  // a term left out: 0
    if (!v->is_number()) return std::nullopt;  // null (a term not finite), a text, a bool, ...
    c[k] = v->get<double>();
  }
  return c;
}

RecordingInfo recording_info(const std::map<std::string, std::string> &tags,
                             const std::optional<std::string> &camera_json) {
  RecordingInfo info;
  auto tag = [&](const char *name) -> std::optional<std::string> {
    auto it = tags.find(name);
    if (it == tags.end() || it->second.empty()) return std::nullopt;
    return it->second;
  };
  auto tag_int = [&](const char *name) -> std::optional<int64_t> {
    auto t = tag(name);
    return t ? python_int(*t) : std::nullopt;
  };
  info.schema = schema_of(tags).value_or(0);
  info.capture_mode = tag("CAPTURE_MODE");
  info.clock_domain = tag("CLOCK_DOMAIN").value_or("unknown");
  info.timing_clock_domain = tag("TIMING_CLOCK_DOMAIN");
  info.t0_host_ns = tag_int("T0_HOST_NS").value_or(0);
  info.t0_utc_ns = tag_int("T0_UTC_NS").value_or(0);
  info.sdk_version = tag("SDK_VERSION");
  info.timing_model = tag("TIMING_MODEL");
  info.migrated_from_schema = tag_int("MIGRATED_FROM_SCHEMA");
  if (camera_json && !camera_json->empty()) {
    ojson doc;
    try {
      doc = read_json<ojson>(*camera_json);
    } catch (const ojson::exception &) {
      doc = nullptr;
    }
    if (doc.is_object()) {
      RecordedCamera c;
      const ojson *serial = member(doc, "serial");
      const ojson *name = member(doc, "name");
      // str(doc.get(...) or "")
      auto truthy = [](const ojson *v) {
        if (v == nullptr || v->is_null()) return false;
        if (v->is_string() || v->is_array() || v->is_object()) return !v->empty() && !(v->is_string() && v->get_ref<const std::string &>().empty());
        if (v->is_boolean()) return v->get<bool>();
        if (v->is_number_float()) return v->get<double>() != 0.0;
        if (v->is_number()) return v->get<int64_t>() != 0;
        return true;
      };
      c.serial = truthy(serial) ? py_str(*serial) : "";
      c.name = truthy(name) ? py_str(*name) : "";
      c.firmware = int_or_none(member(doc, "firmware"));
      c.calibration_number = int_or_none(member(doc, "calibration_number"));
      c.calibration_scheme = int_or_none(member(doc, "calibration_scheme"));
      if (const ojson *v = member(doc, "calibration_crc"); v && !v->is_null()) c.calibration_crc = py_str(*v);
      if (const ojson *v = member(doc, "calibration_source"); v && !v->is_null()) c.calibration_source = py_str(*v);
      if (const ojson *v = member(doc, "base_calibration"); v && v->is_object()) c.base_calibration = *v;
      if (const ojson *v = member(doc, "stored_correction")) c.stored_correction = recorded_correction(*v);
      info.camera = std::move(c);
    }
  }
  return info;
}

}  // namespace depz::recording
