// SPDX-License-Identifier: Apache-2.0
//
// A pipeline's recording (depz_recording_*: pipeline_recording.cpp): what the
// worker and stop call. Python: RecordingController.
#pragma once

#include <optional>

#include "base/objects.hpp"
#include "recording/schema.hpp"

namespace depz::base {

// The worker takes a frame on (before it rectifies it), as one step under rmu: the frame
// recorded when the source does not feed the recorder itself, the calibration it is
// rectified with read (returned: the canvas is built from it), the worker's last pts
// moved to it (Python: _last_pts_us). A change announced after this step was not seen
// by the frame: its packet is in force from the frame after it; one whose calibration
// this frame already has is in force from this frame on.
std::shared_ptr<const depz::geometry::Calibration> take_frame(depz_pipeline *p, const depz_frame &f);
// A replay seek on the worker (Python: _handle_seek): the last pts is the target's.
void seeked(depz_pipeline *p, int64_t pts_us);
// depz_pipeline_stop: a recording still open is finished.
void stop_recording_at_pipeline_stop(depz_pipeline *p);
// The calibration in force changed (in_force / correction / the calibration controls
// stored; calmu, ctlmu and rmu released; any thread): while recording, a calibration
// packet {cause, calibration, correction, event?} of the calibration in force now is
// written at once (Python: DepthPipeline._patch_calibration's write_calibration on the
// worker, between frames), in force from the frame after the last one the worker took
// (its pts + 1000), or from that frame when it was already rectified with this
// calibration. cause: "user" or "recalibration"; event: the recalibration's.
void calibration_changed(depz_pipeline *p, const char *cause, const std::optional<depz::recording::ojson> &event);
// A recorded pipeline setting (mono_eye) changed: the next recorded frame carries it
// (Python: RecordingController.note_pipeline). No-op when not recording.
void note_recorded_pipeline(depz_pipeline *p);
// A replay, between two frames (the worker, under ctlmu): when its pipeline track has another
// mono_eye at this frame, an unpinned mono model on a stereo source follows it - the canvas
// is built again, and its build takes the eye (Python: Pipeline._sync_recorded_pipeline,
// DepthStage._adopt_recorded). No-op for another source or a pinned eye.
void follow_recorded_pipeline(depz_pipeline *p, const depz_frame &frame);
// The camera's controls now, {name: value} as their type says (base/controls.cpp;
// Python: DepthPipeline._snapshot_camera_controls); {} without a control handle.
depz::recording::ojson camera_controls_snapshot(depz_source &s);

}  // namespace depz::base
