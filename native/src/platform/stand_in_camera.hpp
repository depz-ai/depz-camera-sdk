// SPDX-License-Identifier: Apache-2.0
//
// TESTS ONLY: a stand-in camera, so that a test without hardware (the client binding's CI,
// on every system) can run a live camera's whole path - the listing, CameraInfo, a camera
// source, a pipeline on it, its controls, its info, its failures - without a device. Off
// unless the environment variable DEPZ_TEST_STAND_IN_CAMERA names a JSON file:
//   {"recording": "<a DEPZ recording (.mkv), relative to the file's folder or absolute>",
//    "calibration": <the camera's calibration, as depz_calibration_from_json takes it>,
//    "serial": "<the camera's serial>",
//    "clock_domain": "<the capture's clock name>",
//    "controls": true, "ptz": false,
//    "start_strips": 0,
//    "profile": "<a camera profile of tools/virtual_camera (schema 2), relative or absolute>",
//    "failures": {"busy_opens": 0, "unplug_after_frames": null, "corrupt_every": 0,
//                 "headerless_starts": 0}}
// "recording" or "calibration" is required; every other key is optional.
//
// Set, the listing gives this one camera and no other, also while DEPZ_TEST_NO_DEVICES
// blocks real devices (it is none):
// - its serial: "serial", else the recording's camera's (camera.json), else ANSTANDIN0 (a
//   DEPZ Minima). Its model is the serial's catalog model (stereo or mono, its family, its
//   turned sensors), its name "DEPZ <family word>", its USB product id the model's; a serial
//   the catalog does not hold is refused as a real camera's is (invalid_serial);
// - its calibration: "calibration", else the recording's base calibration;
// - its capture: the recording's video frames as recorded (MJPG or YUYV, the recording's
//   frame size), looped, else an endless grey YUYV stream at the mode's size - either at the
//   mode's frame period, timed on arrival, on clock_domain (default "depz_stand_in"). No
//   system capture library is used: the same on Linux, Windows and macOS;
// - the calibration strip at a stream's start ("start_strips", default 0; the grey stream only): the
//   first picture and every second one after it, so many of them, carry the marker of
//   contracts/first-frames, as a camera that sends its calibration in its first pictures;
// - its controls ("controls", default on; off: no control handle, as a camera whose
//   controls do not open): the family's controls of this system (CameraInfo.controls), at
//   their defaults, kept for the process's life per configuration (a UVC camera keeps its
//   settings across a reopen). A write is refused (CameraControls::set false: the camera
//   scope's unavailable) for an unknown name, a value outside the control's range or not a
//   member of its menu, and, as on the real camera (tools/virtual_camera), for the exposure
//   while auto exposure is not manual (1) and the white balance while its automatic is on.
//   (Linux's uvcvideo would clamp an integer out of range instead; the stand-in refuses as
//   DirectShow does.) The storage controls (pan_absolute, tilt_absolute, focus_absolute,
//   zoom_absolute, focus_auto) only with "ptz": true; without, the camera has none, as the
//   real Varius v2.1 (no PTZ): the correction is then not kept in the camera;
// - the SDK's automatic exposure ("sdk_exposure", default off): this switch alone decides, not
//   what contracts/auto-exposure says of the family (proven) and the system. Off: the camera's own
//   automatic. On: the SDK's runs, on every system, and its six rows are in the source's
//   controls (a family's rows without a source are the contract's, whatever the switch); the
//   pictures do not follow the exposure. Closed part, and a family and mode with exposure steps, needed;
// - its base record ("base_record": a JSON object, what the closed part keeps of a camera's
//   calibration read: {"status": "ok", "serial": "<serial>-<N>", "number": N, ...}): with it
//   (and "ptz": true) the camera has a correction store, as a real one - its storage controls
//   only: the stand-in's correction store has a web copy only at a server on this machine
//   (calibration_web_url on 127.0.0.1, localhost or ::1), never at the calibration site; without it, none;
// - its storage controls' values at the start ("storage": {"pan_absolute": ..., "tilt_absolute":
//   ..., "focus_absolute": ..., "zoom_absolute": ...}, with "ptz": true; default all 0, never
//   written): what its flash holds, as a camera recalibration once stored a correction in;
// - its profile ("profile": tools/virtual_camera/profiles/<family>.json, captured from a real
//   unit by capture_profile.py; its identity is ignored, the serial decides the model): the
//   controls its "v4l2_controls" lists, with their captured ranges, menus, defaults and values
//   (a value it could not read: unreadable here too - get gives none - and still writable: set
//   takes it within its range, as a real control the camera will not read back) - a control it does not list is absent (the
//   unit's quirk, e.g. no PTZ; the storage controls are there when it lists them); on Windows
//   the family's Windows table keeps its own units, the profile only says which are there. The
//   frame period of a mode its "timing" measured is the measured one;
// - its failures ("failures"), each as the system's backends give it
//   (src/platform/linux_v4l2.cpp): the first "busy_opens" opens of the stream are refused
//   as busy (EBUSY: camera_busy, details os_id, errno, attempts); every stream stops after
//   "unplug_after_frames" frames as an unplugged camera's (capture_stopped, details os_id,
//   errno ENODEV; a reopen is a new stream, as after a replug); every "corrupt_every"-th
//   frame of a stream comes damaged (MJPG: a JPEG with no image; YUYV: cut short), which
//   decoding skips; the first "headerless_starts" streams (after the busy ones) send JPEGs with other
//   data in the place of their header, the whole stream long (MJPG only), as a Varius now and then.
// A file (or its recording) that cannot be read or is not of this form: DepzError
// invalid_argument naming the file (a test's mistake). Never set in a program: not part of
// the SDK's interface (contracts/sdk/porting.md "Test-only switches").
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "platform/camera_controls.hpp"
#include "platform/camera_listing.hpp"
#include "platform/capture_stream.hpp"

namespace depz::platform {

inline constexpr const char *kStandInOsId = "depz-stand-in";

struct StandInFailures {
  int64_t busy_opens = 0;                    // the first opens of the stream refused: busy
  std::optional<int64_t> unplug_after_frames;  // each stream stops after this many frames
  int64_t corrupt_every = 0;                 // every n-th frame of a stream damaged; 0: none
  int64_t headerless_starts = 0;             // the first streams' JPEGs without their header
};

// A control of the profile (its V4L2 description).
struct ProfileControl {
  uint32_t v4l2_id = 0;
  double min = 0, max = 0, default_value = 0;
  std::vector<double> members;  // a menu's values (empty: a range)
  std::optional<int64_t> value;  // none: the unit could not read it
};

// A mode's frame rate the profile measured.
struct ProfileTiming {
  std::string fourcc;
  int32_t width = 0, height = 0;
  double nominal_fps = 0, fps = 0;
};

struct StandInCamera {
  ListedCamera listed;
  std::string calibration_json;  // the camera's calibration, as JSON text
  std::string base_record_json;  // "base_record": what its calibration was read as (JSON object text); "": none
  std::string clock_domain;
  std::string recording;  // the replayed recording's path; "": grey frames
  bool controls = true;
  bool ptz = false;
  bool sdk_exposure = false;
  std::map<std::string, int64_t> storage;  // "storage": the storage controls' values at the start
  int64_t start_strips = 0;  // so many of a stream's first pictures, every second one, carry the calibration strip
  StandInFailures failures;
  std::optional<std::vector<ProfileControl>> profile_controls;  // none: no profile
  std::vector<ProfileTiming> profile_timing;
  std::string key;  // the configuration (the file's path and text): its open count, its controls' memory
};

// The stand-in camera of DEPZ_TEST_STAND_IN_CAMERA; none when it is unset or empty.
std::optional<StandInCamera> stand_in_camera();

// Whether a camera's os_id is the stand-in's.
bool is_stand_in(const std::string &os_id);

// The stand-in's capture stream for a request (the recording's frames or grey ones, at the
// request's rate, on its clock; its failures). Throws the busy refusal for a refused open.
std::unique_ptr<CaptureStream> open_stand_in_stream(const StreamRequest &r, const StandInCamera &camera);

// The stand-in's control handle for a camera of the family; none when it has no controls.
std::shared_ptr<CameraControls> open_stand_in_controls(const StandInCamera &camera, const std::string &camera_family);

}  // namespace depz::platform
