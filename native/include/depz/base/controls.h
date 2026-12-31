/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/base/controls.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz): Controls.
 * A part of depz/depz.h, which includes the parts in order: include
 * <depz/depz.h>, not this file. */
#ifndef DEPZ_DEPZ_H
#error "include <depz/depz.h>, not its parts"
#endif /* a part of depz/depz.h */
/* ==== Controls ============================================================== */

/* Who a control belongs to. */
typedef int32_t depz_scope;
enum {
  DEPZ_SCOPE_PIPELINE = 1,
  DEPZ_SCOPE_INFERENCE = 2,
  DEPZ_SCOPE_CALIBRATION = 3,
  DEPZ_SCOPE_CAMERA = 4,
  DEPZ_SCOPE_FILTER = 5,         /* with the filter's slug */
  DEPZ_SCOPE_STAGE = 7,          /* with the stage's name */
  DEPZ_SCOPE_VIEW = 8            /* a wide-angle calibration's view window (base/view.h); a
                                    pinhole calibration: DEPZ_E_NOT_FOUND */
};

typedef int32_t depz_control_type;
enum {
  DEPZ_CONTROL_INT = 1,
  DEPZ_CONTROL_FLOAT = 2,
  DEPZ_CONTROL_BOOL = 3,
  DEPZ_CONTROL_ENUM = 4          /* one of its members */
};

/* A control: data. Python: Control (one type field instead of kind and
 * value_type). label: a short noun, data; a program may word its own.
 * A value is a number for int, float, bool (0 / 1) and the members of a
 * numeric enum; text for an enum whose members are words ("continuous"). */
typedef struct {
  uint32_t struct_size;
  char name[48];                 /* the identifier within its owner */
  char label[64];
  char unit[8];                  /* "px", "m", "%"; "" unitless */
  depz_control_type type;
  int32_t is_text;               /* an enum of words: the *_text fields hold the values */
  double min, max, step;         /* NaN when not bounded or not stepped */
  double value;                  /* the current value */
  char value_text[48];
  double default_value;
  char default_text[48];
  int32_t enum_count;            /* members of an enum control */
  int32_t writable;
  int32_t has_value;             /* 0: value unknown (Python None: a camera control that
                                  * could not be read, a description without a camera) */
  int32_t has_default;           /* 0: no default (Python None) */
  char auto_companion[48];       /* the automatic switch that gates it; "" none */
  int32_t updatable_by_auto;     /* its value moves while that switch is on */
} depz_control_t;

typedef struct {
  uint32_t struct_size;
  double value;
  char value_text[48];           /* when the control is_text */
  char label[64];
} depz_enum_member_t;

/* The controls of a camera family on this system (Python: camera_family_controls,
 * and CameraInfo.controls by depz_camera_info's camera_family): names, ranges,
 * defaults, automatic switches; has_value 0. Where the SDK runs the family's automatic
 * exposure its six rows too (below), with the exposures of the family's default mode; an
 * open camera's own list has those of the mode it runs in. An unknown family has none. */
DEPZ_API depz_status depz_camera_family_controls_count(const char *camera_family, size_t *n);
DEPZ_API depz_status depz_camera_family_control_at(const char *camera_family, size_t i,
                                                   depz_control_t *out);
DEPZ_API depz_status depz_camera_family_control_enum_member(const char *camera_family,
                                                            const char *name, size_t i,
                                                            depz_enum_member_t *out);

/* filter_slug: the filter for DEPZ_SCOPE_FILTER, the stage's name for
 * DEPZ_SCOPE_STAGE, else NULL. The controls of a scope do not change while
 * the pipeline exists.
 * DEPZ_SCOPE_CAMERA (Python: controls("camera")): a live camera's controls with
 * the values read from the device now (has_value 0 for one that could not be
 * read; none while the source is not open or gave no control handle); a
 * replay's with the values recorded at the frame played last; a program's
 * source's those its vtable's camera_control_* give (none without them).
 * depz_control_get of a name the camera does not have:
 * DEPZ_OK with has_value 0. depz_control_set_number writes the device at once,
 * the value as a whole number (truncated; the exposure limits below: as given):
 * depz_control_get reads it back;
 * DEPZ_E_UNAVAILABLE when the camera refuses it or the source has no control
 * handle (a replay).
 *
 * The SDK's automatic exposure (contracts/auto-exposure/FORMAT.md). Where the SDK
 * runs a camera's automatic itself, `auto_exposure` 3 is that automatic (1: manual,
 * as ever) and seven more rows are in the camera's controls; a camera without these
 * rows runs its own automatic, and writing one of the names is DEPZ_E_UNAVAILABLE:
 *   exposure_ms       the exposure in ms (`exposure` has a scale of the camera's own):
 *                     readable always, written in manual exposure only
 *   exposure_min_ms   the shortest exposure of the automatic, ms; 0: no limit
 *   exposure_max_ms   the longest; 0: as long as the frame allows. These three are
 *                     enums of the exposures this mode has; a write takes any number
 *                     from 0 to 80 (a fraction too, not truncated) and
 *                     depz_control_get gives the step in force, never 0
 *   gain_min          the smallest value of `gain` it uses; 0: none. The same value in
 *                     gain_min and gain_max, above 0, locks the gain: only the exposure
 *                     follows the light, to within half a step of it; at its ends the
 *                     picture gets dark or bright. Above gain_max it is
 *                     DEPZ_E_INVALID_ARGUMENT, as gain_max below it, and nothing changes;
 *                     both in one depz_controls_set_many_json go in the order that works
 *   gain_max          the largest value of `gain` it uses (the row's max: the last useful)
 *   exposure_priority 0 low_noise: exposure first, then gain; 1 low_blur: gain first
 *   exposure_lock     1: exposure and gain stay as they are
 * While the automatic runs a write of `exposure`, `exposure_ms` or `gain` is
 * DEPZ_E_UNAVAILABLE. The
 * exposure and gain of each frame: depz_frame_timing. Three ready sets:
 * EXPOSURE_LOW_NOISE, EXPOSURE_LOW_BLUR and EXPOSURE_LOW_LIGHT of depz.hpp (their
 * values with depz_controls_set_many_json: auto_exposure 3, exposure_min_ms 0,
 * exposure_max_ms 0 / 10 / 80, gain_min 0, gain_max 95, exposure_priority 0 / 1 / 0). */
DEPZ_API depz_status depz_controls_count(depz_pipeline *p, depz_scope sc, const char *filter_slug,
                                         size_t *n);
DEPZ_API depz_status depz_controls_at(depz_pipeline *p, depz_scope sc, const char *filter_slug,
                                      size_t i, depz_control_t *out);
DEPZ_API depz_status depz_control_get(depz_pipeline *p, depz_scope sc, const char *filter_slug,
                                      const char *name, depz_control_t *out);
DEPZ_API depz_status depz_control_enum_member(depz_pipeline *p, depz_scope sc,
                                              const char *filter_slug, const char *name, size_t i,
                                              depz_enum_member_t *out);
/* Sets a control; the value is coerced (clamped, snapped): depz_control_get
 * gives the value in force. _text for an enum of words, _number otherwise. */
DEPZ_API depz_status depz_control_set_number(depz_pipeline *p, depz_scope sc,
                                             const char *filter_slug, const char *name,
                                             double value);
DEPZ_API depz_status depz_control_set_text(depz_pipeline *p, depz_scope sc,
                                           const char *filter_slug, const char *name,
                                           const char *value);
/* Several controls (Python: ControlSet.set_many): values_json an object
 * {name: value}. The names not applied go into the buffer as a JSON array
 * ("[]": all were; section 4: buf, cap, needed). The camera's order is the one a
 * camera needs: the automatic switches first, then the rest in the camera's own
 * order, unknown names last; a control that already reads the value asked for is
 * not written again.
 * An action, not a getter: call once with a buffer sized from the input (the
 * refused names are a subset of those given, or of the scope's list); a
 * too-small buffer means the values were applied and the list is lost
 * (DEPZ_E_INVALID_ARGUMENT, needed set); never call again to learn the size. */
DEPZ_API depz_status depz_controls_set_many_json(depz_pipeline *p, depz_scope sc,
                                                 const char *filter_slug, const char *values_json,
                                                 char *refused_json, size_t cap, size_t *needed);
/* Every control of the scope back to its default; the names not applied as with
 * depz_controls_set_many_json. The camera (UVC cameras keep their settings across
 * a replug): the automatic switches off first, then every other control to its
 * default, then the switches to theirs.
 * An action, not a getter: call once with a buffer sized from the input (the
 * refused names are a subset of those given, or of the scope's list); a
 * too-small buffer means the values were applied and the list is lost
 * (DEPZ_E_INVALID_ARGUMENT, needed set); never call again to learn the size. */
DEPZ_API depz_status depz_controls_reset(depz_pipeline *p, depz_scope sc, const char *filter_slug,
                                         char *refused_json, size_t cap, size_t *needed);

/* A source's own camera controls (Python: CameraSource.list_camera_controls,
 * CameraSource.camera_controls get / set; MkvSource.list_camera_controls), with or
 * without a pipeline on the source: the same as DEPZ_SCOPE_CAMERA of a pipeline on
 * it, from any thread. A live camera's: none while it is not open or the system gave
 * no control handle. A recording's: the values recorded at the frame played last
 * (set: DEPZ_E_UNAVAILABLE). A program's source: those of its vtable's
 * camera_control_* (none without them; a write goes to its camera_control_set
 * as given, not truncated). Enum members: depz_source_control_enum_member. */
DEPZ_API depz_status depz_source_controls_count(depz_source *s, size_t *n);
DEPZ_API depz_status depz_source_controls_at(depz_source *s, size_t i, depz_control_t *out);
DEPZ_API depz_status depz_source_control_get(depz_source *s, const char *name, depz_control_t *out);
/* Member i (from 0, below the row's enum_count) of an enum control of the source: the
 * same as depz_control_enum_member of DEPZ_SCOPE_CAMERA of a pipeline on it, for every
 * enum row of the source. The members of exposure_ms, exposure_min_ms and exposure_max_ms are the
 * exposures of the mode the source is open in, under the mains filter in force.
 * Errors: DEPZ_E_NOT_FOUND no such control, DEPZ_E_INVALID_ARGUMENT no such member.
 * Before the source is open (and after its close) no control is listed, but the
 * members of the camera family's own enum controls are answered; the rows of the
 * SDK's automatic exposure are not there yet: DEPZ_E_NOT_FOUND. */
DEPZ_API depz_status depz_source_control_enum_member(depz_source *s, const char *name, size_t i,
                                                     depz_enum_member_t *out);
/* Writes the device at once, the value as a whole number (truncated; an exposure limit
 * of the SDK's automatic, DEPZ_SCOPE_CAMERA above: as given); the frame
 * timer hears of a write the camera took. DEPZ_E_UNAVAILABLE: no control handle, or
 * the camera refused it. A storage control (pan_absolute, tilt_absolute,
 * focus_absolute, zoom_absolute: the stored calibration correction) is read-only
 * here and in DEPZ_SCOPE_CAMERA: DEPZ_E_INVALID_ARGUMENT, details {"name",
 * "reason": "storage_control"}. */
DEPZ_API depz_status depz_source_control_set_number(depz_source *s, const char *name, double value);
/* A live camera's initial controls (Python: CameraSource(initial_controls=...)):
 * values_json a JSON object {name: value}, kept by the source and applied at every
 * depz_source_open right after its control handle opens: the automatic switches
 * (auto_exposure, white_balance_auto, focus_auto) first, for the automatic overwrites
 * an exposure or a gain sent before its switch, the rest in the order given. Each value as Python's float() reads it (a number, a bool, a
 * number's text), written as a whole number (an exposure limit: as given); one that cannot be read or written
 * (a storage control among them) is logged as a warning and skipped; one the
 * camera refuses is skipped. Without a control handle none is applied. NULL or "{}"
 * clears them. values_json not an object, or a source that is not a live camera:
 * DEPZ_E_INVALID_ARGUMENT; an open source: DEPZ_E_INVALID_STATE. */
DEPZ_API depz_status depz_source_set_initial_controls_json(depz_source *s, const char *values_json);
/* How often a live camera's capture reads the timing controls back (auto_exposure,
 * exposure, power_line_frequency) to time each frame's exposure (Python:
 * CameraSource(exposure_poll_s=...), in ns: int(max(0, s) * 1e9)): every poll_ns of
 * frame arrival; 0: only at the open. The default is 1 s (1000000000). Kept by the
 * source for its every open. poll_ns below 0, or a source that is not a live camera:
 * DEPZ_E_INVALID_ARGUMENT; an open source: DEPZ_E_INVALID_STATE. */
DEPZ_API depz_status depz_source_set_exposure_poll_ns(depz_source *s, int64_t poll_ns);

