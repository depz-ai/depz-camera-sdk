// SPDX-License-Identifier: Apache-2.0
//
// Recalibration: closed (dynamic recalibration: native-private); the history's
// records and the samples' are open (snapshots the closed part fills).
#include <depz/depz.h>

#include <cstddef>
#include <string>

#include "base/objects.hpp"
#include "common/abi.hpp"
#include "common/closed.hpp"

using depz::closed::base_hooks;

extern "C" {

DEPZ_API depz_status depz_recal_status(depz_pipeline *p, depz_recal_status_t *out) {
  DEPZ_CLOSED_CALL(base_hooks(), recal_status, p, out);
}

DEPZ_API depz_status depz_recal_unverified_reason(depz_pipeline *p, uint32_t term, char *code, size_t cap) {
  DEPZ_CLOSED_CALL(base_hooks(), recal_unverified_reason, p, term, code, cap);
}

DEPZ_API depz_status depz_recal_configure(depz_pipeline *p, const depz_recal_config_t *c) {
  return depz::detail::guarded([&]() -> depz_status {
    // DEPZ_PROFILE_DEFAULT is this computer's profile (the reference's RecalibrationConfig default).
    depz_recal_config_t resolved{};
    if (c != nullptr && c->struct_size >= offsetof(depz_recal_config_t, profile) + sizeof c->profile &&
        c->profile == DEPZ_PROFILE_DEFAULT) {
      resolved = depz::detail::read_in(c, depz_recal_config_init);
      resolved.profile = depz_default_recal_profile();
      c = &resolved;
    }
    DEPZ_CLOSED_CALL(base_hooks(), recal_configure, p, c);
  });
}

DEPZ_API depz_status depz_recal_trigger(depz_pipeline *p, int32_t wait_ms, int32_t *applied) {
  return depz::detail::guarded([&]() -> depz_status {
    if (applied != nullptr) *applied = 0;  // also when the closed part is not in the build
    DEPZ_CLOSED_CALL(base_hooks(), recal_trigger, p, wait_ms, applied);
  });
}

DEPZ_API depz_status depz_recal_reset(depz_pipeline *p, int32_t wait_ms) {
  DEPZ_CLOSED_CALL(base_hooks(), recal_reset, p, wait_ms);
}

DEPZ_API depz_status depz_recal_set_reference_distance(depz_pipeline *p, double true_m, double measured_m,
                                                       int32_t wait_ms) {
  DEPZ_CLOSED_CALL(base_hooks(), recal_set_reference_distance, p, true_m, measured_m, wait_ms);
}

DEPZ_API depz_status depz_recal_history_get(depz_pipeline *p, double since_s, depz_recal_history **out) {
  DEPZ_CLOSED_CALL(base_hooks(), recal_history_get, p, since_s, out);
}

DEPZ_API depz_status depz_recal_history_count(const depz_recal_history *h, size_t *n) {
  return depz::detail::guarded([&]() -> depz_status {
    if (h == nullptr) return depz::detail::null_argument("h");
    if (n == nullptr) return depz::detail::null_argument("n");
    *n = h->events.size();
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_recal_history_at(const depz_recal_history *h, size_t i, depz_recal_event_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (h == nullptr) return depz::detail::null_argument("h");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    if (i >= h->events.size())
      return depz::detail::fail(DEPZ_E_INVALID_ARGUMENT, "i is past the history's end",
                                "{\"i\": " + std::to_string(i) + ", \"count\": " + std::to_string(h->events.size()) + "}");
    depz::detail::write_out(out, h->events[i]);
    return DEPZ_OK;
  });
}

DEPZ_API void depz_recal_history_release(depz_recal_history *h) {
  depz::detail::guarded_void([&] {
    depz::detail::release(h);
  });
}

DEPZ_API depz_status depz_recal_samples_get(depz_pipeline *p, double since_s, depz_recal_samples **out) {
  DEPZ_CLOSED_CALL(base_hooks(), recal_samples_get, p, since_s, out);
}

DEPZ_API depz_status depz_recal_samples_count(const depz_recal_samples *s, size_t *n) {
  return depz::detail::guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (n == nullptr) return depz::detail::null_argument("n");
    *n = s->samples.size();
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_recal_samples_at(const depz_recal_samples *s, size_t i, depz_recal_sample_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (s == nullptr) return depz::detail::null_argument("s");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    if (i >= s->samples.size())
      return depz::detail::fail(DEPZ_E_INVALID_ARGUMENT, "i is past the samples' end",
                                "{\"i\": " + std::to_string(i) + ", \"count\": " + std::to_string(s->samples.size()) + "}");
    depz::detail::write_out(out, s->samples[i]);
    return DEPZ_OK;
  });
}

DEPZ_API void depz_recal_samples_release(depz_recal_samples *s) {
  depz::detail::guarded_void([&] {
    depz::detail::release(s);
  });
}

}  // extern "C"
