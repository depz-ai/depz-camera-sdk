// SPDX-License-Identifier: Apache-2.0
//
// Controls by scope (open: control descriptors). The camera's scope and a
// camera family's controls here (Python: ControlSet with scope "camera",
// CameraSource.list_camera_controls, MkvSource.list_camera_controls,
// Pipeline._camera_control_get / _set, camera_family_controls); every other
// scope through base/control_scopes (the pipeline's own, a stage's, the scopes a
// stage adds, the calibration's).
#include <depz/depz.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "base/canvas.hpp"
#include "base/control_scopes.hpp"
#include "base/in_flight.hpp"
#include "base/objects.hpp"
#include "base/pipeline_recording.hpp"
#include "cameras/camera_specs.hpp"
#include "common/abi.hpp"
#include "common/closed.hpp"
#include "common/controls.hpp"
#include "common/log.hpp"
#include "platform/camera_controls.hpp"
#include "recording/recorder.hpp"
#include "recording/replay.hpp"
#include "sources/camera_capture.hpp"
#include "sources/camera_scope.hpp"
#include "timing/exposure_model.hpp"

using depz::detail::check_out;
using depz::detail::copy_text;
using depz::detail::copy_text_or_throw;
using depz::detail::fail;
using depz::detail::guarded;
using depz::detail::null_argument;
using depz::detail::write_out;
using depz::detail::write_text;
namespace cameras = depz::cameras;

namespace {

using ojson = depz::recording::ojson;

using depz::sources::CameraScope;
using depz::sources::ControlTable;
using depz::sources::describe;
using depz::sources::family_table;

depz_status enum_member_of(const cameras::ControlData *c, const char *name, size_t i, depz_enum_member_t *out) {
  if (c == nullptr)
    return fail(DEPZ_E_NOT_FOUND, "no such control", ojson{{"control", name}}.dump());
  if (i >= c->n_members) return fail(DEPZ_E_INVALID_ARGUMENT, "no such member of the control");
  depz_enum_member_t m{};
  m.struct_size = sizeof m;
  m.value = c->members[i].value;
  if (depz_status bad = copy_text(m.label, c->members[i].label, "label")) return bad;
  write_out(out, m);
  return DEPZ_OK;
}

// A program's callback that failed: its error, thrown (the scope's calls run in guarded()).
void check_callback(depz_status st) {
  if (st == DEPZ_OK) return;
  const StoredError e = StoredError::of_thread(st);
  throw depz::detail::DepzError(e.code, e.message, e.details);
}

// A program's source's camera controls: its vtable's camera_control_* (NULL: none).
depz::sources::ProgramControls program_controls(const depz_source_vtable_t &vt) {
  using depz::detail::call_extension;
  depz::sources::ProgramControls c;
  void *user = vt.user;
  if (auto *count = vt.camera_controls_count; count && vt.camera_control_at) {
    auto *at = vt.camera_control_at;
    c.list = [count, at, user]() {
      size_t n = 0;
      check_callback(call_extension("source.camera_controls_count", [&] {
        n = count(user);
        return DEPZ_OK;
      }));
      std::vector<depz_control_t> out;
      for (size_t i = 0; i < n; i++) {
        depz_control_t one{};
        one.struct_size = sizeof one;
        check_callback(call_extension("source.camera_control_at", [&] { return at(user, i, &one); }));
        one.struct_size = sizeof one;
        one.name[sizeof one.name - 1] = one.label[sizeof one.label - 1] = one.unit[sizeof one.unit - 1] = '\0';
        one.value_text[sizeof one.value_text - 1] = one.default_text[sizeof one.default_text - 1] = '\0';
        one.auto_companion[sizeof one.auto_companion - 1] = '\0';
        out.push_back(one);
      }
      return out;
    };
  }
  if (auto *fn = vt.camera_control_enum_member) {
    c.enum_member = [fn, user](const std::string &name, size_t i) -> std::optional<depz_enum_member_t> {
      depz_enum_member_t m{};
      m.struct_size = sizeof m;
      check_callback(call_extension("source.camera_control_enum_member", [&] { return fn(user, name.c_str(), i, &m); }));
      m.struct_size = sizeof m;
      m.value_text[sizeof m.value_text - 1] = m.label[sizeof m.label - 1] = '\0';
      return m;
    };
  }
  if (auto *fn = vt.camera_control_get) {
    c.get = [fn, user](const std::string &name) -> std::optional<double> {
      int32_t has = 0;
      double v = 0;
      check_callback(call_extension("source.camera_control_get", [&] { return fn(user, name.c_str(), &has, &v); }));
      return has ? std::optional<double>(v) : std::nullopt;
    };
  }
  if (auto *fn = vt.camera_control_set) {
    c.set = [fn, user](const std::string &name, double value) {
      int32_t taken = 0;
      check_callback(call_extension("source.camera_control_set", [&] { return fn(user, name.c_str(), value, &taken); }));
      return taken != 0;
    };
  }
  return c;
}

// The settings of the SDK's automatic exposure in a mode of a family (closed.hpp exposure_family_rows).
std::vector<depz::controls::ControlDef> mode_exposure_rows(const cameras::FamilyData &f, const cameras::ModeData &m,
                                                           int64_t mains_filter, bool everywhere) {
  const depz::closed::BaseHooks *hooks = depz::closed::base_hooks();
  if (hooks == nullptr || hooks->exposure_family_rows == nullptr) return {};
  const auto period_ns = static_cast<int64_t>(1e9 / m.fps);
  const auto model = depz::timing::timing_model(f.camera_family, m.fourcc, m.height, m.stereo, period_ns);
  if (!model) return {};
  return hooks->exposure_family_rows(f.camera_family, *model, period_ns, mains_filter, everywhere);
}

// Those a recording has values of (Python: recorded_exposure_rows), with the exposures of the
// recorded mode (not known: the family's default) under the recorded mains filter.
std::vector<depz::controls::ControlDef> recorded_exposure_rows(const std::string &family, const std::string &mode,
                                                               const ojson &recorded) {
  const cameras::FamilyData *f = cameras::spec_of_recording(family, mode);
  if (f == nullptr || recorded.empty()) return {};
  const cameras::ModeData *m = cameras::find_mode(*f, mode);
  const auto mains = recorded.find("power_line_frequency");
  const int64_t filter = mains != recorded.end() && mains->is_number() ? static_cast<int64_t>(mains->get<double>()) : 0;
  std::vector<depz::controls::ControlDef> rows =
      mode_exposure_rows(*f, m != nullptr ? *m : cameras::default_mode(*f), filter, true);
  std::erase_if(rows, [&](const depz::controls::ControlDef &c) { return !recorded.contains(c.name); });
  // an exposure in ms alone is no setting of the automatic
  if (rows.size() == 1 && std::string_view(rows[0].name) == "exposure_ms") rows.clear();
  return rows;
}

// What a source gives its camera scope (CameraScope: the pipeline's and the source's own).
depz::sources::CameraScopeSource scope_source(depz_source &s) {
  using Kind = depz::sources::CameraScopeSource::Kind;
  depz::sources::CameraScopeSource v;
  if (s.kind == depz_source::Kind::camera && s.camera) {
    v.kind = Kind::camera;
    v.family = s.camera->camera_family;
    {
      std::lock_guard<std::mutex> lock(s.capture_mu);  // a reopen replaces it
      if (s.capture) v.exposure = s.capture->exposure();
    }
    if (const auto *h = depz::closed::base_hooks(); h != nullptr && h->exposure_after_automatic != nullptr)
      v.after_automatic = h->exposure_after_automatic(v.family);
    v.log = [ctx = s.ctx.get()](depz_log_level level, const std::string &msg) {
      depz::detail::log(ctx, level, depz::detail::loggers::camera_source, msg);
    };
    v.capture_mu = &s.capture_mu;
    v.capture_slot = &s.capture;
  } else if (s.kind == depz_source::Kind::recording) {
    v.kind = Kind::recording;
    v.family = s.replay_family;
    v.replay = s.replay.get();
    if (s.replay) {
      const auto rows = [family = v.family, mode = s.replay->mode_slug()](const ojson &recorded) {
        return recorded_exposure_rows(family, mode, recorded);
      };
      v.recorded.list = [rows](const ojson &recorded) {
        std::vector<depz_control_t> out;
        for (const depz::controls::ControlDef &c : rows(recorded)) {
          depz_control_t o{};
          o.struct_size = sizeof o;
          depz::controls::fill(c, std::nullopt, &o);
          out.push_back(o);
        }
        return out;
      };
      v.recorded.enum_member = [rows](const ojson &recorded, const std::string &name, size_t i) {
        std::optional<depz_enum_member_t> m;
        const std::vector<depz::controls::ControlDef> all = rows(recorded);
        if (const depz::controls::ControlDef *c = depz::controls::find(all, name)) {
          depz_enum_member_t e{};
          e.struct_size = sizeof e;
          if (depz::controls::fill_member(*c, i, &e)) m = e;
        }
        return m;
      };
    }
  } else if (s.kind == depz_source::Kind::custom) {
    v.program = program_controls(s.vt);
  }
  v.handle = s.camera_controls();
  return v;
}

// The checks of every call: a pipeline, a scope that is a depz_scope.
depz_status scope_args(depz_pipeline *p, depz_scope sc) {
  if (p == nullptr) return null_argument("p");
  if (sc < DEPZ_SCOPE_PIPELINE || sc > DEPZ_SCOPE_VIEW)
    return fail(DEPZ_E_INVALID_ARGUMENT, "unknown control scope", ojson{{"scope", sc}}.dump());
  return DEPZ_OK;
}

// The call on the camera's scope or on any other: camera(CameraScope&) or
// other(base::Scope&), the latter under the lock its owner needs.
template <class Camera, class Other>
depz_status dispatch(depz_pipeline *p, depz_scope sc, const char *slug, Camera &&camera, Other &&other) {
  if (const depz_status s = scope_args(p, sc); s != DEPZ_OK) return s;
  return guarded([&]() -> depz_status {
    if (sc == DEPZ_SCOPE_CAMERA) {
      CameraScope cam(scope_source(*p->source.get()));
      return camera(cam);
    }
    const auto scope = depz::base::scope_of(p, sc, slug);
    return other(*scope);
  });
}

// The written-after notes of a camera write (Python: Recording.note_controls).
void note_recording(depz_pipeline *p) {
  std::lock_guard<std::mutex> lock(p->rmu);
  if (p->recorder && p->recorder->is_running()) p->recorder->note_controls();
}

// A running pipeline's worker applies a scope's change between frames (Python:
// Pipeline._control_submit / _control_submit_many through _submit): the reference's command
// and its timeout; `check` whether the caller checks the value first (the pipeline's and a
// stage's controls). The camera's scope is written at once (not a worker command).
struct Route {
  const char *command;
  double timeout_s;
  bool check;
};

Route route_of(depz_scope sc) {
  switch (sc) {
    case DEPZ_SCOPE_PIPELINE: return {"SetPipelineControlCommand", depz_pipeline::kCommandTimeoutFastS, true};
    case DEPZ_SCOPE_CALIBRATION: return {"SetCalibrationControlCommand", depz_pipeline::kCommandTimeoutSlowS, false};
    case DEPZ_SCOPE_STAGE: return {"SetStageControlCommand", depz_pipeline::kCommandTimeoutSlowS, true};
    case DEPZ_SCOPE_VIEW: return {"SetViewControlsCommand", depz_pipeline::kCommandTimeoutSlowS, true};
    default: return {"SetScopedControlCommand", depz_pipeline::kCommandTimeoutFastS, false};  // inference, a filter
  }
}

void put(depz::base::Scope &s, std::string_view name, double value) { s.set_number(name, value); }
void put(depz::base::Scope &s, std::string_view name, std::string_view value) { s.set_text(name, value); }
void put(depz::base::Scope &s, std::string_view name, const std::string &value) { s.set_text(name, value); }
void check(depz::base::Scope &s, std::string_view name, double value) { s.check_number(name, value); }
void check(depz::base::Scope &s, std::string_view name, std::string_view value) { s.check_text(name, value); }

bool is_running(depz_pipeline *p) {
  std::lock_guard<std::mutex> lock(p->mutex);
  return p->state == depz_pipeline::State::running;
}

// The canvas built again; a refused one throws. After a calibration control's change (_handle_set_calibration_control: the frames in
// flight drained, the control set, _rebuild_calibration_geometry): the canvas rebuilt
// before the call returns. On the worker (the command), or here when the worker does not run.
void rebuilt(depz_pipeline *p) {
  if (const depz_status s = depz::base::rebuild_geometry(p); s != DEPZ_OK) {
    const StoredError e = StoredError::of_thread(s);
    throw depz::detail::DepzError(e.code, e.message, e.details);
  }
}

// The view window as it is (under ctlmu: the view scope's lock).
depz::view::Request view_now(depz_pipeline *p) {
  std::lock_guard<std::mutex> lock(p->ctlmu);
  return p->view;
}

// After the view scope's controls changed (_handle_set_view_controls): the maps rebuilt
// once, nothing else restarts (rebuild_geometry drops the frames in flight, made with the
// old window). A window the calibration refuses: the old values back, rebuilt, its error.
void view_rebuilt(depz_pipeline *p, const depz::view::Request &before) {
  if (view_now(p) == before) return;
  std::optional<depz::detail::DepzError> refused;
  try {
    // the canvas throws a window it refuses (geometry::Error as DepzError)
    if (const depz_status s = depz::base::rebuild_geometry(p); s != DEPZ_OK) {
      const StoredError e = StoredError::of_thread(s);
      refused.emplace(e.code, e.message, e.details);
    }
  } catch (const depz::detail::DepzError &e) {
    refused = e;
  }
  if (!refused) return;
  {
    std::lock_guard<std::mutex> lock(p->ctlmu);
    p->view = before;
  }
  depz::base::rebuild_geometry(p);
  throw *refused;
}

// Python: Pipeline._set_view - the view controls of a running pipeline whose canvas is a
// view window: the new window's maps are built here, on the caller's thread (the frames keep
// coming meanwhile), and the worker only puts them in place between two frames, after the
// frames in flight are finished with the window they were made with (none dropped). Calls
// faster than the builds are coalesced: one that a later call overtook while it waited for
// the build returns at once, its values merged into the later window (the latest wins). The
// values are checked first (an unknown name, a value a control refuses: `strict` throws, else
// the name is refused); a window the calibration refuses throws and keeps the old one.
std::vector<std::string> view_set_running(depz_pipeline *p,
                                          const std::vector<std::pair<std::string, depz::controls::Value>> &values,
                                          bool strict) {
  std::vector<std::string> refused;
  std::vector<std::pair<std::string, depz::controls::Value>> ok;
  {
    depz::view::Request scratch = view_now(p);
    for (const auto &[n, v] : values) {
      try {
        depz::base::view_put(scratch, n, v);
        ok.emplace_back(n, v);
      } catch (const depz::detail::DepzError &) {
        if (strict) throw;
        refused.push_back(n);
      }
    }
  }
  uint64_t mine = 0;
  {
    std::lock_guard<std::mutex> lock(p->view_ask_mu);
    mine = ++p->view_seq;
    for (const auto &[n, v] : ok) {
      auto it = std::find_if(p->view_wanted.begin(), p->view_wanted.end(), [&](const auto &e) { return e.first == n; });
      if (it != p->view_wanted.end()) p->view_wanted.erase(it);
      p->view_wanted.emplace_back(n, v);
    }
  }
  std::lock_guard<std::mutex> build(p->view_build_mu);  // one build at a time
  std::vector<std::pair<std::string, depz::controls::Value>> wanted;
  {
    std::lock_guard<std::mutex> lock(p->view_ask_mu);
    if (p->view_seq != mine) return refused;  // a later call takes these values along
    wanted.swap(p->view_wanted);
  }
  // the canvas in force: what the new window's maps are built for
  auto pre = std::make_shared<depz::base::ViewPrebuilt>();
  {
    std::lock_guard<std::mutex> lock(p->ctlmu);
    depz::view::Request target = p->view;
    for (const auto &[n, v] : wanted) depz::base::view_put(target, n, v);
    if (p->canvas && p->canvas->source() && p->canvas->inputs() && p->canvas->source()->supports_view()) {
      pre->inputs = *p->canvas->inputs();
      pre->source = p->canvas->source();
      target.check_and_clamp();
      pre->inputs.view = target;
    } else {
      pre.reset();
    }
  }
  if (pre) depz::base::prebuild_view(*pre);  // throws a refused window: the one in force stays
  const std::shared_ptr<const depz::base::ViewPrebuilt> ready = pre;
  if (const depz_status st = depz::base::run_on_worker(
          p, "SetViewControlsCommand", depz_pipeline::kCommandTimeoutSlowS,
          [p, wanted, ready] {
            const depz::view::Request was = view_now(p);
            {
              const auto scope = depz::base::scope_of(p, DEPZ_SCOPE_VIEW, nullptr);
              for (const auto &[n, v] : wanted) {
                if (v.is_text) scope->set_text(n, v.text);
                else scope->set_number(n, v.number);
              }
            }
            if (view_now(p) == was) return;
            depz::base::complete_in_flight(p);  // finished with their own window
            {
              std::lock_guard<std::mutex> lock(p->ctlmu);
              p->view_prebuilt = ready;
            }
            try {
              view_rebuilt(p, was);  // the canvas takes the maps built above when they still fit
            } catch (...) {
              std::lock_guard<std::mutex> lock(p->ctlmu);
              p->view_prebuilt.reset();
              throw;
            }
            std::lock_guard<std::mutex> lock(p->ctlmu);
            p->view_prebuilt.reset();
          });
      st != DEPZ_OK) {
    const StoredError e = StoredError::of_thread(st);
    throw depz::detail::DepzError(e.code, e.message, e.details);
  }
  return refused;
}

// A running pipeline's view window can be changed off the worker (view_set_running).
bool view_off_worker(depz_pipeline *p, depz_scope sc, bool running) {
  if (sc != DEPZ_SCOPE_VIEW || !running) return false;
  std::lock_guard<std::mutex> lock(p->ctlmu);
  return p->canvas && p->canvas->source() && p->canvas->inputs() && p->canvas->source()->supports_view();
}

// What a change of scope sc needs after its values were stored (with no scope held: the
// scope holds ctlmu, which the rebuild takes): a calibration's control the canvas built
// again, the view's the maps.
void after_change(depz_pipeline *p, depz_scope sc, const depz::view::Request &view_before) {
  if (sc == DEPZ_SCOPE_CALIBRATION) rebuilt(p);
  if (sc == DEPZ_SCOPE_VIEW) view_rebuilt(p, view_before);
}

// A stopped pipeline (stop is final: no start, no worker after it) rebuilds here; one never
// started has no canvas yet (start builds it).
void rebuilt_if_stopped(depz_pipeline *p, depz_scope sc, const depz::view::Request &view_before) {
  if (sc != DEPZ_SCOPE_CALIBRATION && sc != DEPZ_SCOPE_VIEW) return;
  bool stopped = false;
  {
    std::lock_guard<std::mutex> lock(p->mutex);
    stopped = p->state == depz_pipeline::State::stopped;
  }
  if (stopped) after_change(p, sc, view_before);
}

// A stage's control set between two frames (Python: Pipeline._set_stage_control_now): when a
// stage asks for another canvas with it, the canvas is built again; one that is refused puts
// the value back and throws.
template <class Value>
void put_stage(depz_pipeline *p, const char *slug, std::string_view name, const Value &value) {
  depz_control_t before{};
  before.struct_size = sizeof before;
  auto scope = depz::base::scope_of(p, DEPZ_SCOPE_STAGE, slug);
  try {
    scope->get(name, &before);
  } catch (const depz::detail::DepzError &) {
    before.has_value = 0;  // the set says what is wrong with the name
  }
  put(*scope, name, value);
  bool building = false;
  try {
    if (!p->canvas || !p->canvas->source() || !p->canvas->request_changed(p)) return;
    building = true;
    scope.reset();  // its lock: the build takes it
    rebuilt(p);
  } catch (const depz::detail::DepzError &) {
    scope.reset();
    try {
      scope = depz::base::scope_of(p, DEPZ_SCOPE_STAGE, slug);
      if (before.has_value && before.is_text) scope->set_text(name, before.value_text);
      else if (before.has_value) scope->set_number(name, before.value);
    } catch (const depz::detail::DepzError &) {  // the first error is the one to tell
    }
    scope.reset();
    if (building) depz::base::rebuild_geometry(p);  // a refused request touched nothing yet
    throw;
  }
}

// One value of any scope but the camera's and a stage's rebuild (put_stage).
template <class Value>
void put_in(depz_pipeline *p, depz_scope sc, const char *slug, std::string_view name, const Value &value) {
  if (sc == DEPZ_SCOPE_STAGE) put_stage(p, slug, name, value);
  else put(*depz::base::scope_of(p, sc, slug), name, value);
}

// set(name, value) of a scope but the camera's: on a running pipeline's worker, else here.
// The scope is looked up here first (not_found before anything is queued), and checked
// when the reference checks it.
template <class Value>
depz_status scope_set(depz_pipeline *p, depz_scope sc, const char *slug, const char *name, const Value &value) {
  if (const depz_status s = scope_args(p, sc); s != DEPZ_OK) return s;
  return guarded([&]() -> depz_status {
    const Route r = route_of(sc);
    // p->mutex before the scope, never under it: the scope holds ctlmu, and a stop holds
    // p->mutex while its worker finishes a frame under ctlmu (a set racing stop waited for
    // the stop, the stop for the worker, the worker for the set's ctlmu: the worker detached)
    const bool running = is_running(p);
    if (view_off_worker(p, sc, running)) {
      std::vector<std::pair<std::string, depz::controls::Value>> one;
      if constexpr (std::is_same_v<Value, double>) one.emplace_back(name, depz::controls::Value::of(value));
      else one.emplace_back(name, depz::controls::Value::of(std::string(value)));
      view_set_running(p, one, true);
      return DEPZ_OK;
    }
    const depz::view::Request before = sc == DEPZ_SCOPE_VIEW ? view_now(p) : depz::view::Request{};
    if (!running) {  // no worker to race with: here (the reference's _exec_command)
      put_in(p, sc, slug, name, value);
      rebuilt_if_stopped(p, sc, before);  // the scope (and its ctlmu) released
      return DEPZ_OK;
    }
    if (const auto scope = depz::base::scope_of(p, sc, slug); r.check) check(*scope, name, value);
    // owned copies: a command still executing after its caller's timeout outlives the call
    const std::string s = slug != nullptr ? slug : "", n = name;
    const bool has_slug = slug != nullptr;
    using Held = std::conditional_t<std::is_same_v<Value, double>, double, std::string>;
    return depz::base::run_on_worker(p, r.command, r.timeout_s, [p, sc, s, has_slug, n, v = Held(value)] {
      const depz::view::Request was = sc == DEPZ_SCOPE_VIEW ? view_now(p) : depz::view::Request{};
      put_in(p, sc, has_slug ? s.c_str() : nullptr, n, v);
      after_change(p, sc, was);
    });
  });
}

// Writes values in the camera's order (ControlSet.set_many); the names not applied.
std::vector<std::string> camera_set_many(depz_pipeline *p, CameraScope &cam, ojson values) {
  for (auto &v : values)
    if (v.is_boolean()) v = v.get<bool>() ? 1.0 : 0.0;  // before it is compared with what the camera has
  std::vector<std::string> refused;
  for (const auto &[n, v] : depz::sources::writes_of(cam.list(), values)) {
    try {
      if (!v.is_number()) throw depz::detail::DepzError(DEPZ_E_INVALID_ARGUMENT, "not a number");
      cam.set(n, v.get<double>());
      note_recording(p);
    } catch (const depz::detail::DepzError &) {
      refused.push_back(n);
    }
  }
  return refused;
}

// ControlSet.reset for the camera; the names not applied.
std::vector<std::string> camera_reset(depz_pipeline *p, CameraScope &cam) {
  const std::vector<depz_control_t> controls = cam.list();
  std::set<std::string> autos;
  for (const depz_control_t &c : controls)
    if (c.auto_companion[0] != '\0') autos.insert(c.auto_companion);
  std::vector<std::string> refused;
  auto write = [&](const std::string &name, double value) {
    try {
      cam.set(name, value);
      note_recording(p);
    } catch (const depz::detail::DepzError &) {
      if (std::find(refused.begin(), refused.end(), name) == refused.end()) refused.push_back(name);
    }
  };
  // Off: a boolean switch at 0, a menu one (UVC exposure mode) manual at 1.
  for (const depz_control_t &c : controls)
    if (autos.count(c.name)) write(c.name, c.type == DEPZ_CONTROL_BOOL ? 0.0 : 1.0);
  for (const depz_control_t &c : controls)
    if (!autos.count(c.name) && c.has_default) write(c.name, c.default_value);
  for (const depz_control_t &c : controls)
    if (autos.count(c.name) && c.has_default) write(c.name, c.default_value);
  return refused;
}

// ControlSet.set_many of a scope other than the camera's: in the order given; the
// names not applied. A number (a bool as 0 / 1) by set_number, a text by set_text. One hold
// of the scope for them all, but a stage's (each may build the canvas again: put_stage).
std::vector<std::string> scope_set_many(depz_pipeline *p, depz_scope sc, const char *slug, const ojson &values) {
  std::vector<std::string> refused;
  const auto scope = sc == DEPZ_SCOPE_STAGE ? nullptr : depz::base::scope_of(p, sc, slug);
  const auto set = [&](const std::string &n, const auto &v) {
    if (scope) put(*scope, n, v);
    else put_stage(p, slug, n, v);
  };
  for (const auto &[n, v] : values.items()) {
    try {
      if (v.is_boolean()) set(n, v.get<bool>() ? 1.0 : 0.0);
      else if (v.is_number()) set(n, v.get<double>());
      else if (v.is_string()) set(n, v.get<std::string>());
      else throw depz::detail::DepzError(DEPZ_E_INVALID_ARGUMENT, "not a number or a text");
    } catch (const depz::detail::DepzError &) {
      refused.push_back(n);
    }
  }
  return refused;
}

depz_status names_out(const std::vector<std::string> &names, char *buf, size_t cap, size_t *needed) {
  return write_text(ojson(names).dump(), buf, cap, needed);
}

// set_many of a scope but the camera's (Python: ControlSet.set_many). The pipeline's own:
// one set per control, a refusal (a timeout too) is a name not applied; any other scope's:
// one worker command for them all (_SetControlsCommand), whose timeout fails the call.
depz_status scope_many(depz_pipeline *p, depz_scope sc, const char *slug, const ojson &values, char *refused_json,
                       size_t cap, size_t *needed) {
  if (const depz_status s = scope_args(p, sc); s != DEPZ_OK) return s;
  return guarded([&]() -> depz_status {
    depz::base::scope_of(p, sc, slug);  // an unknown scope: not_found before anything is queued
    if (!is_running(p)) {
      std::vector<std::string> refused;
      const depz::view::Request before = sc == DEPZ_SCOPE_VIEW ? view_now(p) : depz::view::Request{};
      refused = scope_set_many(p, sc, slug, values);
      rebuilt_if_stopped(p, sc, before);
      return names_out(refused, refused_json, cap, needed);
    }
    std::vector<std::string> refused;
    if (sc == DEPZ_SCOPE_PIPELINE) {
      for (const auto &[n, v] : values.items()) {
        depz_status s = DEPZ_E_INVALID_ARGUMENT;
        if (v.is_boolean()) s = scope_set(p, sc, slug, n.c_str(), v.get<bool>() ? 1.0 : 0.0);
        else if (v.is_number()) s = scope_set(p, sc, slug, n.c_str(), v.get<double>());
        else if (v.is_string()) s = scope_set(p, sc, slug, n.c_str(), std::string_view(v.get_ref<const std::string &>()));
        if (s != DEPZ_OK) refused.push_back(n);
      }
      return names_out(refused, refused_json, cap, needed);
    }
    if (view_off_worker(p, sc, true)) {
      std::vector<std::pair<std::string, depz::controls::Value>> asked;
      for (const auto &[n, v] : values.items()) {
        if (v.is_boolean()) asked.emplace_back(n, depz::controls::Value::of(v.get<bool>() ? 1.0 : 0.0));
        else if (v.is_number()) asked.emplace_back(n, depz::controls::Value::of(v.get<double>()));
        else if (v.is_string()) asked.emplace_back(n, depz::controls::Value::of(v.get<std::string>()));
        else refused.push_back(n);
      }
      for (const std::string &n : view_set_running(p, asked, false)) refused.push_back(n);
      return names_out(refused, refused_json, cap, needed);
    }
    const std::string s = slug != nullptr ? slug : "";
    const bool has_slug = slug != nullptr;
    auto out = std::make_shared<std::vector<std::string>>();  // outlives a call that timed out
    if (const depz_status st = depz::base::run_on_worker(
            p, sc == DEPZ_SCOPE_VIEW ? "SetViewControlsCommand" : "SetControlsCommand",
            depz_pipeline::kCommandTimeoutSlowS,
            [out, p, sc, s, has_slug, values] {
              const depz::view::Request was = sc == DEPZ_SCOPE_VIEW ? view_now(p) : depz::view::Request{};
              *out = scope_set_many(p, sc, has_slug ? s.c_str() : nullptr, values);
              after_change(p, sc, was);
            });
        st != DEPZ_OK)
      return st;
    return names_out(*out, refused_json, cap, needed);
  });
}

// The writable controls' defaults of a scope (what ControlSet.reset sets).
ojson scope_defaults(depz::base::Scope &s) {
  ojson d = ojson::object();
  const size_t n = s.count();
  for (size_t i = 0; i < n; i++) {
    depz_control_t c{};
    c.struct_size = sizeof c;
    s.at(i, &c);
    if (!c.writable) continue;
    if (c.is_text) {
      if (c.default_text[0] != '\0') d[c.name] = std::string(c.default_text);
    } else if (!std::isnan(c.default_value)) {
      d[c.name] = c.default_value;
    }
  }
  return d;
}

// camera_family_controls beyond the family's table: where the SDK runs the automatic exposure its
// rows, with the exposures of the family's default mode under its default mains filter.
std::vector<depz::controls::ControlDef> exposure_rows(const char *family) {
  const cameras::FamilyData *f = cameras::spec_by_camera_family(family);
  const cameras::ControlData *mains = family_table(family).find("power_line_frequency");
  if (f == nullptr || mains == nullptr) return {};
  return mode_exposure_rows(*f, cameras::default_mode(*f), static_cast<int64_t>(mains->default_value), false);
}

}  // namespace

namespace depz::base {

// Python: DepthPipeline._snapshot_camera_controls with _typed_control_value: one device
// read per control, the ones it could not read left out; a bool as bool, an int (and a
// whole enum value) as int, any other number as float.
ojson camera_controls_snapshot(depz_source &s) {
  ojson out = ojson::object();
  // a source without controls: {} (a program's: without a control handle)
  if (!s.camera_controls() && !(s.kind == depz_source::Kind::custom && s.vt.camera_control_set)) return out;
  const CameraScope cam(scope_source(s));
  for (const depz_control_t &c : cam.list()) {
    if (!c.has_value) continue;
    const double v = c.value;
    if (c.type == DEPZ_CONTROL_BOOL)
      out[c.name] = v != 0;
    else if (c.type == DEPZ_CONTROL_INT || (c.type == DEPZ_CONTROL_ENUM && std::floor(v) == v))
      out[c.name] = static_cast<int64_t>(std::llround(v));
    else
      out[c.name] = v;
  }
  return out;
}

}  // namespace depz::base

extern "C" {

DEPZ_API depz_status depz_camera_family_controls_count(const char *camera_family, size_t *n) {
  return depz::detail::guarded([&]() -> depz_status {
    if (camera_family == nullptr) return null_argument("camera_family");
    if (n == nullptr) return null_argument("n");
    *n = family_table(camera_family).n + exposure_rows(camera_family).size();
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_camera_family_control_at(const char *camera_family, size_t i, depz_control_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (camera_family == nullptr) return null_argument("camera_family");
    if (const depz_status s = check_out(out); s != DEPZ_OK) return s;
    return guarded([&]() -> depz_status {
      const ControlTable t = family_table(camera_family);
      if (i >= t.n) {
        const std::vector<depz::controls::ControlDef> rows = exposure_rows(camera_family);
        if (i - t.n >= rows.size()) return fail(DEPZ_E_INVALID_ARGUMENT, "no such control of the family");
        depz::controls::fill(rows[i - t.n], std::nullopt, out);
        return DEPZ_OK;
      }
      write_out(out, describe(t.rows[i], std::nullopt));
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_camera_family_control_enum_member(const char *camera_family, const char *name, size_t i,
                                                            depz_enum_member_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (camera_family == nullptr) return null_argument("camera_family");
    if (name == nullptr) return null_argument("name");
    if (const depz_status s = check_out(out); s != DEPZ_OK) return s;
    const cameras::ControlData *own = family_table(camera_family).find(name);
    if (own == nullptr) {
      const std::vector<depz::controls::ControlDef> rows = exposure_rows(camera_family);
      if (const depz::controls::ControlDef *c = depz::controls::find(rows, name))
        return depz::controls::fill_member(*c, i, out)
                   ? DEPZ_OK
                   : fail(DEPZ_E_INVALID_ARGUMENT, "no such member of the control");
    }
    return enum_member_of(own, name, i, out);
  });
}

DEPZ_API depz_status depz_controls_count(depz_pipeline *p, depz_scope sc, const char *filter_slug, size_t *n) {
  return depz::detail::guarded([&]() -> depz_status {
    if (n == nullptr) return null_argument("n");
    return dispatch(
        p, sc, filter_slug,
        [&](CameraScope &cam) -> depz_status {
          *n = cam.count();  // no device read
          return DEPZ_OK;
        },
        [&](depz::base::Scope &s) -> depz_status {
          *n = s.count();
          return DEPZ_OK;
        });
  });
}

DEPZ_API depz_status depz_controls_at(depz_pipeline *p, depz_scope sc, const char *filter_slug, size_t i,
                                      depz_control_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (const depz_status s = check_out(out); s != DEPZ_OK) return s;
    return dispatch(
        p, sc, filter_slug,
        [&](CameraScope &cam) -> depz_status {
          const std::optional<depz_control_t> c = cam.at(i);  // this control's read only
          if (!c) return fail(DEPZ_E_INVALID_ARGUMENT, "no such control of the scope");
          write_out(out, *c);
          return DEPZ_OK;
        },
        [&](depz::base::Scope &s) -> depz_status {
          s.at(i, out);
          return DEPZ_OK;
        });
  });
}

DEPZ_API depz_status depz_control_get(depz_pipeline *p, depz_scope sc, const char *filter_slug, const char *name,
                                      depz_control_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (name == nullptr) return null_argument("name");
    if (const depz_status s = check_out(out); s != DEPZ_OK) return s;
    return dispatch(
        p, sc, filter_slug,
        [&](CameraScope &cam) -> depz_status {
          write_out(out, cam.get(name));
          return DEPZ_OK;
        },
        [&](depz::base::Scope &s) -> depz_status {
          s.get(name, out);
          return DEPZ_OK;
        });
  });
}

DEPZ_API depz_status depz_control_enum_member(depz_pipeline *p, depz_scope sc, const char *filter_slug,
                                              const char *name, size_t i, depz_enum_member_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (name == nullptr) return null_argument("name");
    if (const depz_status s = check_out(out); s != DEPZ_OK) return s;
    return dispatch(
        p, sc, filter_slug,
        [&](CameraScope &cam) -> depz_status {
          write_out(out, cam.enum_member(name, i));
          return DEPZ_OK;
        },
        [&](depz::base::Scope &s) -> depz_status {
          s.member(name, i, out);
          return DEPZ_OK;
        });
  });
}

DEPZ_API depz_status depz_control_set_number(depz_pipeline *p, depz_scope sc, const char *filter_slug,
                                             const char *name, double value) {
  return depz::detail::guarded([&]() -> depz_status {
    if (name == nullptr) return null_argument("name");
    if (sc == DEPZ_SCOPE_CAMERA)
      return dispatch(
          p, sc, filter_slug,
          [&](CameraScope &cam) -> depz_status {
            cam.set(name, value);
            note_recording(p);
            return DEPZ_OK;
          },
          [&](depz::base::Scope &) -> depz_status { return DEPZ_OK; });
    return scope_set(p, sc, filter_slug, name, value);
  });
}

DEPZ_API depz_status depz_control_set_text(depz_pipeline *p, depz_scope sc, const char *filter_slug,
                                           const char *name, const char *value) {
  return depz::detail::guarded([&]() -> depz_status {
    if (name == nullptr) return null_argument("name");
    if (value == nullptr) return null_argument("value");
    if (sc == DEPZ_SCOPE_CAMERA)
      return dispatch(
          p, sc, filter_slug,
          [&](CameraScope &) -> depz_status {
            return fail(DEPZ_E_INVALID_ARGUMENT, "a camera control's value is a number: depz_control_set_number",
                        ojson{{"name", name}}.dump());
          },
          [&](depz::base::Scope &) -> depz_status { return DEPZ_OK; });
    return scope_set(p, sc, filter_slug, name, std::string_view(value));
  });
}

DEPZ_API depz_status depz_controls_set_many_json(depz_pipeline *p, depz_scope sc, const char *filter_slug,
                                                 const char *values_json, char *refused_json, size_t cap,
                                                 size_t *needed) {
  return depz::detail::guarded([&]() -> depz_status {
    if (values_json == nullptr) return null_argument("values_json");
    const ojson values = ojson::parse(values_json, nullptr, false);
    if (values.is_discarded() || !values.is_object())
      return fail(DEPZ_E_INVALID_ARGUMENT, "values_json is not a JSON object");
    if (sc == DEPZ_SCOPE_CAMERA)
      return dispatch(
          p, sc, filter_slug,
          [&](CameraScope &cam) { return names_out(camera_set_many(p, cam, values), refused_json, cap, needed); },
          [&](depz::base::Scope &) { return DEPZ_OK; });
    return scope_many(p, sc, filter_slug, values, refused_json, cap, needed);
  });
}

DEPZ_API depz_status depz_controls_reset(depz_pipeline *p, depz_scope sc, const char *filter_slug,
                                         char *refused_json, size_t cap, size_t *needed) {
  return depz::detail::guarded([&]() -> depz_status {
    if (sc == DEPZ_SCOPE_CAMERA)
      return dispatch(
          p, sc, filter_slug, [&](CameraScope &cam) { return names_out(camera_reset(p, cam), refused_json, cap, needed); },
          [&](depz::base::Scope &) { return DEPZ_OK; });
    // Python: ControlSet.reset is set_many of the writable controls' defaults
    std::optional<ojson> defaults;
    if (const depz_status s = dispatch(p, sc, filter_slug, [&](CameraScope &) { return DEPZ_OK; },
                                       [&](depz::base::Scope &scope) {
                                         defaults = scope_defaults(scope);
                                         return DEPZ_OK;
                                       });
        s != DEPZ_OK)
      return s;
    return scope_many(p, sc, filter_slug, *defaults, refused_json, cap, needed);
  });
}

// ---- a source's own camera controls (CameraSource.list_camera_controls, camera_controls) ----
// The pipeline's DEPZ_SCOPE_CAMERA on the same source, with or without a pipeline on it.

DEPZ_API depz_status depz_source_controls_count(depz_source *s, size_t *n) {
  return depz::detail::guarded([&]() -> depz_status {
    if (s == nullptr) return null_argument("s");
    if (n == nullptr) return null_argument("n");
    return guarded([&]() -> depz_status {
      *n = CameraScope(scope_source(*s)).count();  // no device read
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_source_controls_at(depz_source *s, size_t i, depz_control_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (s == nullptr) return null_argument("s");
    if (const depz_status st = check_out(out); st != DEPZ_OK) return st;
    return guarded([&]() -> depz_status {
      const std::optional<depz_control_t> c = CameraScope(scope_source(*s)).at(i);  // this control's read only
      if (!c) return fail(DEPZ_E_INVALID_ARGUMENT, "no such control of the source");
      write_out(out, *c);
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_source_control_get(depz_source *s, const char *name, depz_control_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (s == nullptr) return null_argument("s");
    if (name == nullptr) return null_argument("name");
    if (const depz_status st = check_out(out); st != DEPZ_OK) return st;
    return guarded([&]() -> depz_status {
      write_out(out, CameraScope(scope_source(*s)).get(name));
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_source_control_enum_member(depz_source *s, const char *name, size_t i,
                                                     depz_enum_member_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (s == nullptr) return null_argument("s");
    if (name == nullptr) return null_argument("name");
    if (const depz_status st = check_out(out); st != DEPZ_OK) return st;
    return guarded([&]() -> depz_status {
      write_out(out, CameraScope(scope_source(*s)).enum_member(name, i));
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_source_control_set_number(depz_source *s, const char *name, double value) {
  return depz::detail::guarded([&]() -> depz_status {
    if (s == nullptr) return null_argument("s");
    if (name == nullptr) return null_argument("name");
    return guarded([&]() -> depz_status {
      CameraScope(scope_source(*s)).set(name, value);
      return DEPZ_OK;
    });
  });
}

}  // extern "C"
