// SPDX-License-Identifier: Apache-2.0
//
// The scopes of depz_controls_* but the camera's (control_scopes.hpp).
#include "base/control_scopes.hpp"

#include <cmath>
#include <algorithm>
#include <cstring>
#include <mutex>

#include "base/objects.hpp"
#include "common/abi.hpp"
#include "common/closed.hpp"
#include "common/controls.hpp"
#include "geometry/calibration.hpp"
#include "geometry/view.hpp"

namespace depz::base {

namespace {

using detail::DepzError;
using detail::json_string;
namespace ctl = depz::controls;

[[noreturn]] void past_end(size_t i, size_t n) {
  throw DepzError(DEPZ_E_INVALID_ARGUMENT, "i is past the scope's controls",
                  "{\"i\": " + std::to_string(i) + ", \"count\": " + std::to_string(n) + "}");
}

// A scope over a ControlOwner (the pipeline's own, an SDK stage's, the inference, a
// filter, the calibration), under the lock its owner needs.
template <class Lock>
class OwnerScope : public Scope {
 public:
  OwnerScope(ctl::Owner &o, Lock lock) : o_(o), lock_(std::move(lock)) {}
  size_t count() override { return o_.definitions().size(); }
  void at(size_t i, depz_control_t *out) override {
    const auto defs = o_.definitions();
    if (i >= defs.size()) past_end(i, defs.size());
    ctl::fill(defs[i], o_.get(defs[i]), out);
  }
  void get(std::string_view name, depz_control_t *out) override {
    const ctl::ControlDef &c = o_.resolve(name);
    ctl::fill(c, o_.get(c), out);
  }
  void member(std::string_view name, size_t i, depz_enum_member_t *out) override {
    const ctl::ControlDef &c = o_.resolve(name);
    if (!ctl::fill_member(c, i, out)) past_end(i, c.members.size());
  }
  void set_number(std::string_view name, double value) override { o_.set(name, value); }
  void set_text(std::string_view name, std::string_view value) override { o_.set(name, value); }
  std::vector<std::string> reset() override { return o_.reset(); }
  void check_number(std::string_view name, double value) override { ctl::coerce(o_.resolve(name), value); }
  void check_text(std::string_view name, std::string_view value) override { ctl::coerce(o_.resolve(name), value); }

 private:
  ctl::Owner &o_;
  Lock lock_;
};

template <class Lock>
std::unique_ptr<Scope> owner_scope(ctl::Owner &o, Lock lock) {
  return std::make_unique<OwnerScope<Lock>>(o, std::move(lock));
}

// ---- the pipeline's own controls (Python: _PipelineControls) -----------------------------

ctl::ControlDef words(std::string name, std::string label, std::vector<std::pair<std::string, std::string>> members) {
  ctl::ControlDef c;
  c.name = std::move(name);
  c.label = std::move(label);
  c.type = ctl::Type::enum_;
  for (auto &[value, word] : members) c.members.push_back({ctl::Value::of(value), word});
  c.default_value = c.members.front().value;
  return c;
}

const std::vector<ctl::ControlDef> &pipeline_definitions() {
  static const std::vector<ctl::ControlDef> defs = [] {
    std::vector<ctl::ControlDef> d;
    ctl::ControlDef photo;
    photo.name = "photo_mode";
    photo.label = "Photo mode";
    photo.type = ctl::Type::bool_;
    photo.default_value = ctl::Value::of(0.0);
    d.push_back(photo);
    d.push_back(words("output_drop_policy", "Output drop policy", {{"drop_oldest", "drop_oldest"}, {"block", "block"}}));
    d.push_back(words("replay_calibration_mode", "Replay calibration mode",
                      {{"all", "all"}, {"exclude_controls", "exclude_controls"}, {"none", "none"}}));
    return d;
  }();
  return defs;
}

// Under the pipeline's qmu (the worker reads output_drop_policy under it).
class PipelineOwner : public ctl::Owner {
 public:
  explicit PipelineOwner(depz_pipeline *p) : p_(p) {}
  std::span<const ctl::ControlDef> definitions() const override { return pipeline_definitions(); }
  std::optional<ctl::Value> get(const ctl::ControlDef &c) const override {
    if (c.name == "photo_mode") return ctl::Value::of(p_->config.photo_mode == DEPZ_SWITCH_ON ? 1.0 : 0.0);
    if (c.name == "output_drop_policy")
      return ctl::Value::of(std::string(p_->config.output_drop_policy == DEPZ_DROP_BLOCK ? "block" : "drop_oldest"));
    return ctl::Value::of(p_->replay_calibration_mode);
  }
  void store(const ctl::ControlDef &c, const ctl::Value &v) override {
    if (c.name == "photo_mode") {
      p_->config.photo_mode = v.number != 0.0 ? DEPZ_SWITCH_ON : DEPZ_SWITCH_OFF;
      // leaving photo mode disarms a pending photo (_set_pipeline_control_now): the stages
      // run on every frame again, a held request has nothing left to do
      if (v.number == 0.0) p_->photo_pending = false;
    } else if (c.name == "output_drop_policy") {
      p_->config.output_drop_policy = v.text == "block" ? DEPZ_DROP_BLOCK : DEPZ_DROP_OLDEST;
      p_->qcv.notify_all();  // a worker waiting for room under "block" looks again
    } else {
      p_->replay_calibration_mode = v.text;  // read by the worker at the source's next calibration
    }
  }
  std::string owner_name() const override { return "pipeline"; }

 private:
  depz_pipeline *p_;
};

class PipelineScope : public OwnerScope<std::unique_lock<std::mutex>> {
 public:
  explicit PipelineScope(depz_pipeline *p)
      : PipelineScope(std::make_unique<PipelineOwner>(p), std::unique_lock<std::mutex>(p->qmu)) {}

 private:
  PipelineScope(std::unique_ptr<PipelineOwner> o, std::unique_lock<std::mutex> lock)
      : OwnerScope(*o, std::move(lock)), owner_(std::move(o)) {}
  std::unique_ptr<PipelineOwner> owner_;  // declared after the base: the base only refers to it
};

// ---- the view window (Python: _ViewControls; contracts/view/view.json "controls") --------

ctl::ControlDef number(std::string name, std::string label, double dflt, double min, double max, double step,
                       std::string unit) {
  ctl::ControlDef c;
  c.name = std::move(name);
  c.label = std::move(label);
  c.unit = std::move(unit);
  c.type = ctl::Type::float_;
  c.min = min;
  c.max = max;
  c.step = step;
  c.default_value = ctl::Value::of(dflt);
  return c;
}

const std::vector<ctl::ControlDef> &view_definitions() {
  static const std::vector<ctl::ControlDef> defs = [] {
    std::vector<ctl::ControlDef> d;
    d.push_back(number("coverage", "Window size", 1.0, 0.0, 1.0, 0.001, ""));
    d.push_back(number("azimuth_deg", "Azimuth", 0.0, -180.0, 180.0, 0.1, "deg"));
    d.push_back(number("elevation_deg", "Elevation", 0.0, -180.0, 180.0, 0.1, "deg"));
    std::vector<std::pair<std::string, std::string>> words_of;
    for (const std::string &w : depz::view::projection_choices()) words_of.emplace_back(w, w);
    d.push_back(words("projection", "Projection", std::move(words_of)));
    return d;
  }();
  return defs;
}

// Under the pipeline's ctlmu (the canvas is built under it with p->view).
class ViewOwner : public ctl::Owner {
 public:
  explicit ViewOwner(depz::view::Request &r) : r_(r) {}
  std::span<const ctl::ControlDef> definitions() const override { return view_definitions(); }
  std::optional<ctl::Value> get(const ctl::ControlDef &c) const override {
    const depz::view::Request &r = r_;
    if (c.name == "coverage") return ctl::Value::of(r.coverage);
    if (c.name == "azimuth_deg") return ctl::Value::of(r.azimuth_deg);
    if (c.name == "elevation_deg") return ctl::Value::of(r.elevation_deg);
    return ctl::Value::of(r.projection);
  }
  void store(const ctl::ControlDef &c, const ctl::Value &v) override {
    depz::view::Request &r = r_;
    if (c.name == "coverage") r.coverage = v.number;
    else if (c.name == "azimuth_deg") r.azimuth_deg = v.number;
    else if (c.name == "elevation_deg") r.elevation_deg = v.number;
    else r.projection = v.text;
  }
  std::string owner_name() const override { return "view"; }

 private:
  depz::view::Request &r_;
};

class ViewScope : public OwnerScope<std::unique_lock<std::mutex>> {
 public:
  explicit ViewScope(depz_pipeline *p)
      : ViewScope(std::make_unique<ViewOwner>(p->view), std::unique_lock<std::mutex>(p->ctlmu)) {}

 private:
  ViewScope(std::unique_ptr<ViewOwner> o, std::unique_lock<std::mutex> lock)
      : OwnerScope(*o, std::move(lock)), owner_(std::move(o)) {}
  std::unique_ptr<ViewOwner> owner_;
};

// ---- a program's stage: its vtable (the stage coerces its own values) --------------------

class VtableScope : public Scope {
 public:
  VtableScope(depz_stage &st, std::unique_lock<std::mutex> lock) : st_(st), lock_(std::move(lock)) {}
  size_t count() override {
    if (st_.vt.control_count == nullptr) return 0;
    try {
      return st_.vt.control_count(st_.vt.user);
    } catch (...) {
      throw DepzError(DEPZ_E_INTERNAL, "an extension's callback failed", "{\"callback\": \"stage.control_count\"}");
    }
  }
  void at(size_t i, depz_control_t *out) override {
    const size_t n = count();
    if (i >= n || st_.vt.control_at == nullptr) past_end(i, n);
    const uint32_t size = out->struct_size;
    depz_control_t c{};
    c.struct_size = sizeof c;
    check(detail::call_extension("stage.control_at", [&] { return st_.vt.control_at(st_.vt.user, i, &c); }));
    c.struct_size = size;
    std::memcpy(out, &c, std::min<size_t>(size, sizeof c));
  }
  void get(std::string_view name, depz_control_t *out) override { at(index(name), out); }
  void member(std::string_view name, size_t, depz_enum_member_t *) override {
    index(name);  // not_found first
    throw DepzError(DEPZ_E_UNAVAILABLE, "a program's stage gives no enum members (depz_stage_vtable_t has none)",
                    "{\"stage\": " + json_string(st_.name) + "}");
  }
  void set_number(std::string_view name, double value) override {
    const std::string n(name);
    if (st_.vt.control_set_number == nullptr) {
      index(name);
      read_only(n);
    }
    check(detail::call_extension("stage.control_set_number",
                                 [&] { return st_.vt.control_set_number(st_.vt.user, n.c_str(), value); }));
  }
  void set_text(std::string_view name, std::string_view value) override {
    const std::string n(name), v(value);
    if (st_.vt.control_set_text == nullptr) {
      index(name);
      read_only(n);
    }
    check(detail::call_extension("stage.control_set_text",
                                 [&] { return st_.vt.control_set_text(st_.vt.user, n.c_str(), v.c_str()); }));
  }
  std::vector<std::string> reset() override {
    std::vector<std::string> refused;
    const size_t n = count();
    for (size_t i = 0; i < n; i++) {
      depz_control_t c{};
      c.struct_size = sizeof c;
      at(i, &c);
      const bool has_default = c.is_text ? c.default_text[0] != '\0' : !std::isnan(c.default_value);
      if (!c.writable || !has_default) continue;
      try {
        if (c.is_text) set_text(c.name, c.default_text);
        else set_number(c.name, c.default_value);
      } catch (const DepzError &) {
        refused.emplace_back(c.name);
      }
    }
    return refused;
  }

 private:
  size_t index(std::string_view name) {
    const size_t n = count();
    for (size_t i = 0; i < n; i++) {
      depz_control_t c{};
      c.struct_size = sizeof c;
      at(i, &c);
      if (name == c.name) return i;
    }
    throw DepzError(DEPZ_E_NOT_FOUND, "unknown control " + std::string(name) + " for " + st_.name,
                    "{\"control\": " + json_string(std::string(name)) + ", \"owner\": " + json_string(st_.name) + "}");
  }
  [[noreturn]] void read_only(const std::string &name) {
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "control " + name + " of " + st_.name + " is read-only",
                    "{\"control\": " + json_string(name) + "}");
  }
  static void check(depz_status s) {
    if (s == DEPZ_OK) return;
    const StoredError e = StoredError::of_thread(s);
    throw DepzError(e.code, e.message, e.details);
  }
  depz_stage &st_;
  std::unique_lock<std::mutex> lock_;
};

std::string scope_name(depz_scope sc) {
  switch (sc) {
    case DEPZ_SCOPE_INFERENCE: return "inference";
    case DEPZ_SCOPE_FILTER: return "filter";
    default: return std::to_string(sc);
  }
}

}  // namespace

void view_put(depz::view::Request &r, std::string_view name, const depz::controls::Value &v) {
  ViewOwner o(r);
  if (v.is_text) o.set(name, std::string_view(v.text));
  else o.set(name, v.number);
}

std::unique_ptr<Scope> scope_of(depz_pipeline *p, depz_scope sc, const char *slug) {
  const std::string_view name = slug ? slug : "";
  switch (sc) {
    case DEPZ_SCOPE_PIPELINE:
      return std::make_unique<PipelineScope>(p);
    case DEPZ_SCOPE_STAGE: {
      for (auto &st : p->stages) {
        if (st->name != name) continue;
        std::unique_lock<std::mutex> lock(p->ctlmu);
        if (st->scopes != nullptr)
          if (ctl::Owner *o = st->scopes->owner(p, DEPZ_SCOPE_STAGE, ""); o != nullptr) return owner_scope(*o, std::move(lock));
        return std::make_unique<VtableScope>(*st.get(), std::move(lock));
      }
      throw DepzError(DEPZ_E_NOT_FOUND, "no stage named " + std::string(name), "{\"stage\": " + json_string(std::string(name)) + "}");
    }
    case DEPZ_SCOPE_INFERENCE:
    case DEPZ_SCOPE_FILTER: {
      // the stage that adds the scope (Python: Pipeline._scope_stage)
      std::unique_lock<std::mutex> lock(p->ctlmu);
      for (auto &st : p->stages)
        if (st->scopes != nullptr)
          if (ctl::Owner *o = st->scopes->owner(p, sc, name); o != nullptr) return owner_scope(*o, std::move(lock));
      if (sc == DEPZ_SCOPE_FILTER)
        throw DepzError(DEPZ_E_NOT_FOUND, "unknown filter " + std::string(name), "{\"filter\": " + json_string(std::string(name)) + "}");
      throw DepzError(DEPZ_E_NOT_FOUND, "the pipeline has no " + scope_name(sc) + " scope (no stage adds it)",
                      "{\"scope\": " + json_string(scope_name(sc)) + "}");
    }
    case DEPZ_SCOPE_CALIBRATION: {
      const closed::BaseHooks *h = closed::base_hooks();
      if (h == nullptr) throw DepzError(DEPZ_E_UNAVAILABLE, "the calibration's controls are in the closed part", "{\"function\": \"depz_controls_*\", \"scope\": \"calibration\"}");
      if (h->calibration_controls == nullptr)
        throw DepzError(DEPZ_E_NOT_IMPLEMENTED, "the calibration scope is not implemented yet", "{\"scope\": \"calibration\"}");
      std::unique_lock<std::mutex> lock(p->ctlmu);
      ctl::Owner *o = h->calibration_controls(p);
      if (o == nullptr) throw DepzError(DEPZ_E_NOT_FOUND, "the pipeline has no calibration", "{\"scope\": \"calibration\"}");
      return owner_scope(*o, std::move(lock));
    }
    case DEPZ_SCOPE_VIEW: {
      // Python: controls("view") on the active calibration (before ctlmu: it takes calmu)
      const auto cal = detail::pipeline_calibration(p);
      if (!cal || !cal->supports_view())
        throw DepzError(DEPZ_E_NOT_FOUND,
                        "the view window is for a wide-angle calibration (fisheye, EUCM, splined); this one is a "
                        "pinhole calibration: it shows a region of interest instead (the depth stage's set_region)",
                        "{\"scope\": \"view\"}");
      return std::make_unique<ViewScope>(p);
    }
    case DEPZ_SCOPE_RECALIBRATION:
      throw DepzError(DEPZ_E_NOT_IMPLEMENTED, "the recalibration scope is not implemented yet", "{\"scope\": \"recalibration\"}");
    default:
      throw DepzError(DEPZ_E_INVALID_ARGUMENT, "sc is not a depz_scope", "{\"sc\": " + std::to_string(sc) + "}");
  }
}

}  // namespace depz::base
