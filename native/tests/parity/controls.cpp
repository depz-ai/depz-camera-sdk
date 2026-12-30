// SPDX-License-Identifier: Apache-2.0
//
// The family `controls` (contracts/controls.json "coercion", made by
// scripts/export_contracts.py from the reference's ControlOwner._coerce): every
// declared control and every input, given as a number (depz_control_set_number)
// or as a text (depz_control_set_text), against the value the reference stores
// or the error code it raises. Exact. The UVC rows of the same file are the
// camera controls' data (contracts/README.md), read by their own code.
// "public_writes" (the reference's public camera control handle): a write of each
// control row on the public paths - the storage rows refused with the code, message
// and details byte for byte, every other row written - through the camera scope over
// a stand-in handle (CameraScope, what DEPZ_SCOPE_CAMERA and depz_source_control_set_number
// share) and, for the refusals, through both C entries on the contract's recording.
#include <depz/depz.h>

#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "common/abi.hpp"
#include "common/controls.hpp"
#include "parity.hpp"
#include "sources/camera_scope.hpp"

namespace fs = std::filesystem;

namespace depz::parity {

namespace {

namespace ctl = depz::controls;

ctl::Value member_value(const json &j) {
  if (j.is_string()) return ctl::Value::of(j.get<std::string>());
  return ctl::Value::of(j.get<double>());
}

ctl::ControlDef definition(const json &d) {
  ctl::ControlDef c;
  c.name = d.at("name");
  const std::string type = d.at("type");
  c.type = type == "int" ? ctl::Type::int_ : type == "float" ? ctl::Type::float_ : type == "bool" ? ctl::Type::bool_
                                                                                                 : ctl::Type::enum_;
  if (d.contains("min")) c.min = d.at("min").get<double>();
  if (d.contains("max")) c.max = d.at("max").get<double>();
  if (d.contains("step")) c.step = d.at("step").get<double>();
  if (d.contains("default") && !d.at("default").is_null())
    c.default_value = d.at("default").is_boolean() ? ctl::Value::of(d.at("default").get<bool>() ? 1.0 : 0.0)
                                                   : member_value(d.at("default"));
  if (d.contains("enum_values"))
    for (const json &m : d.at("enum_values")) c.members.push_back({member_value(m.at(0)), m.at(1).get<std::string>()});
  return c;
}

// The vectors' value as text, for the comparison: a number (an int, a bool as 0 / 1, NaN by
// name) or a menu's word.
std::string shown(const ctl::Value &v) {
  if (v.is_text) return "text " + v.text;
  if (std::isnan(v.number)) return "number nan";
  if (std::isinf(v.number)) return v.number > 0 ? "number inf" : "number -inf";
  return "number " + json(v.number).dump();
}

std::string expected_value(const json &v) {
  if (v.is_boolean()) return shown(ctl::Value::of(v.get<bool>() ? 1.0 : 0.0));
  if (v.is_string()) {
    const std::string s = v;
    if (s == "nan" || s == "inf" || s == "-inf") return shown(ctl::Value::of(number(v)));
    return shown(ctl::Value::of(s));
  }
  return shown(ctl::Value::of(v.get<double>()));
}

// A control handle that takes every write (the device the public paths would reach).
class TakingHandle final : public depz::platform::CameraControls {
 public:
  std::optional<int64_t> get(const std::string &name) override {
    std::lock_guard<std::mutex> lock(mu_);
    const auto it = written.find(name);
    if (it == written.end()) return std::nullopt;
    return it->second;
  }
  bool set(const std::string &name, int64_t value) override {
    std::lock_guard<std::mutex> lock(mu_);
    written[name] = value;
    return true;
  }
  void close() override {}
  std::map<std::string, int64_t> written;

 private:
  std::mutex mu_;
};

std::string last_error_details() {
  size_t needed = 0;
  depz_last_error_details(nullptr, 0, &needed);
  std::string buf(needed, '\0');
  if (needed == 0 || depz_last_error_details(buf.data(), buf.size(), &needed) != DEPZ_OK) return "";
  return buf.c_str();
}

std::string last_error_message() {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  return e.message;
}

// The refusal a C call gave, against the contract's.
void refusal_equal(Check &c, const std::string &path, depz_status got, const json &want) {
  c.equal(path + " code", std::string(depz_status_name(got)), want.at("code").get<std::string>());
  c.equal(path + " message", last_error_message(), want.at("message").get<std::string>());
  c.equal(path + " details", json::parse(last_error_details(), nullptr, false).dump(), want.at("details").dump());
}

void run_public_writes(Result &r, const fs::path &contracts, const json &cases) {
  // the C entries on the contract's recording, a pipeline on it (DEPZ_SCOPE_CAMERA) and the
  // source itself
  depz_context *ctx = nullptr;
  depz_source *src = nullptr;
  depz_pipeline *p = nullptr;
  const fs::path mkv = contracts / "recording" / "tiny_stereo.mkv";
  if (depz_context_create(nullptr, &ctx) == DEPZ_OK &&
      depz_source_create_recording(ctx, mkv.string().c_str(), nullptr, &src) == DEPZ_OK) {
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.streams = DEPZ_STREAM_RAW;
    if (depz_pipeline_create(src, nullptr, 0, &cfg, &p) != DEPZ_OK) p = nullptr;
  }
  {
    Check c(r, "public write: a pipeline on tiny_stereo.mkv");
    c.truth("created", p != nullptr);
  }
  for (const json &cs : cases) {
    const std::string name = cs.at("name");
    Check c(r, "public write " + name);
    auto handle = std::make_shared<TakingHandle>();
    depz::sources::CameraScopeSource view;
    view.kind = depz::sources::CameraScopeSource::Kind::camera;
    view.family = "varius";
    view.handle = handle;
    depz::sources::CameraScope scope(view);
    std::optional<detail::DepzError> refused;
    try {
      scope.set(name, 1);
    } catch (const detail::DepzError &e) {
      refused = e;
    }
    if (cs.contains("refused")) {
      const json &want = cs.at("refused");
      if (!c.truth("camera scope: refused", refused.has_value())) continue;
      c.equal("camera scope code", std::string(depz_status_name(refused->code())), want.at("code").get<std::string>());
      c.equal("camera scope message", std::string(refused->what()), want.at("message").get<std::string>());
      c.equal("camera scope details", json::parse(refused->details()).dump(), want.at("details").dump());
      c.truth("the device not asked", handle->written.empty());
      handle->written[name] = 12345;  // what the camera holds: the refusal is of the write alone
      const depz_control_t held = scope.get(name);
      c.truth("still read", held.has_value != 0 && held.value == 12345.0);
      if (p != nullptr) {
        refusal_equal(c, "DEPZ_SCOPE_CAMERA", depz_control_set_number(p, DEPZ_SCOPE_CAMERA, nullptr, name.c_str(), 1),
                      want);
        refusal_equal(c, "depz_source_control_set_number", depz_source_control_set_number(src, name.c_str(), 1), want);
      }
    } else {
      c.truth("camera scope: written", !refused.has_value() && handle->written.count(name) == 1);
    }
  }
  depz_pipeline_release(p);
  depz_source_release(src);
  depz_context_release(ctx);
}

}  // namespace

Result run_controls(const fs::path &contracts) {
  Result r;
  run_public_writes(r, contracts, load(contracts / "controls.json").at("public_writes").at("cases"));
  const json coercion = load(contracts / "controls.json").at("coercion");
  std::map<std::string, ctl::ControlDef> defs;
  for (const json &d : coercion.at("controls")) defs[d.at("name")] = definition(d);
  for (const json &cs : coercion.at("cases")) {
    const std::string name = cs.at("control");
    const bool as_text = cs.contains("text");
    const json &given = as_text ? cs.at("text") : cs.at("number");
    Check c(r, name + " " + (as_text ? "text " : "number ") + given.dump());
    const auto it = defs.find(name);
    if (!c.truth("a declared control", it != defs.end())) continue;
    std::string got;
    try {
      const ctl::Value v = as_text ? ctl::coerce(it->second, given.get<std::string>())
                                   : ctl::coerce(it->second, number(given));
      got = shown(v);
    } catch (const detail::DepzError &e) {
      got = std::string("error ") + depz_status_name(e.code());
    }
    const std::string want = cs.contains("error") ? "error " + cs.at("error").get<std::string>()
                                                  : expected_value(cs.at("value"));
    c.equal("coerced", got, want);
  }
  return r;
}

}  // namespace depz::parity
