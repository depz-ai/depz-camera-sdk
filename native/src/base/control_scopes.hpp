// SPDX-License-Identifier: Apache-2.0
//
// The scopes of depz_controls_* but the camera's: the pipeline's own controls,
// a stage's (an SDK stage's owner or a program's vtable), and the scopes a stage
// adds (the depth stage: inference, its filters). Python: Pipeline._control_owner
// and ControlSet. The camera scope is the camera controls' own code (controls.cpp).
#pragma once

#include <depz/depz.h>

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "common/controls.hpp"
#include "geometry/view.hpp"

struct depz_pipeline;

namespace depz::base {

// One scope's controls for the length of one C call: it holds the lock its owner needs.
// Every function throws detail::DepzError: DEPZ_E_NOT_FOUND (an unknown name),
// DEPZ_E_INVALID_ARGUMENT (i past the end, a value refused), the owner's own refusals.
class Scope {
 public:
  virtual ~Scope() = default;
  virtual size_t count() = 0;
  virtual void at(size_t i, depz_control_t *out) = 0;
  virtual void get(std::string_view name, depz_control_t *out) = 0;
  virtual void member(std::string_view name, size_t i, depz_enum_member_t *out) = 0;
  virtual void set_number(std::string_view name, double value) = 0;
  virtual void set_text(std::string_view name, std::string_view value) = 0;
  // Every writable control back to its default; the names not reset.
  virtual std::vector<std::string> reset() = 0;
  // The caller's check before a running pipeline's worker applies a value (Python:
  // _coerce(_resolve_control(name), value) in _set_pipeline_control and for a stage's
  // control): an unknown name or a value the control refuses throws here. A program's
  // stage coerces its own values: no check before.
  virtual void check_number(std::string_view, double) {}
  virtual void check_text(std::string_view, std::string_view) {}
};

// The scope sc of p (slug: the filter's for DEPZ_SCOPE_FILTER, the stage's name for
// DEPZ_SCOPE_STAGE; else ignored). Throws DepzError: DEPZ_E_NOT_FOUND for a stage, a
// filter or a scope the pipeline does not have; DEPZ_E_NOT_IMPLEMENTED for the scopes
// still to come (recalibration); DEPZ_E_INVALID_ARGUMENT for a scope that is no
// depz_scope. Not for DEPZ_SCOPE_CAMERA.
std::unique_ptr<Scope> scope_of(depz_pipeline *p, depz_scope sc, const char *slug);

// The view scope's set on a window that is not the pipeline's (a view set's target, built off
// the worker): coerced as the scope's controls coerce; throws as its set does.
void view_put(depz::view::Request &r, std::string_view name, const depz::controls::Value &v);

}  // namespace depz::base
