// SPDX-License-Identifier: Apache-2.0
//
// The pipeline's frames in flight (N5; depz_pipeline::in_flight): what a command
// running on the worker between frames calls when it changes what the frames in
// flight were made with. Python: Pipeline._drain_inflight_for_rebuild,
// _complete_inflight. Worker only.
#pragma once

#include "base/objects.hpp"

namespace depz::base {

// _drain_inflight_for_rebuild: waits for the frames in flight (one 2 s budget for
// all of them) and drops them unread - a geometry or calibration change (a region, a
// calibration control, a correction, recalibration), a seek, a step.
void drop_in_flight(depz_pipeline *p);

// _complete_inflight: waits for them and puts them out with the geometry in force (the
// one they were made with); what does not finish within 2 s is dropped - a replay's
// calibration packet adopted. true: a seek or a step ran while one waited for room (they are
// dropped then, and what the caller holds is from before it).
bool complete_in_flight(depz_pipeline *p);

}  // namespace depz::base
