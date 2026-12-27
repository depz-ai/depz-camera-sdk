/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/base/recalibration.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz): Recalibration.
 * A part of depz/depz.h, which includes the parts in order: include
 * <depz/depz.h>, not this file. */
#ifndef DEPZ_DEPZ_H
#error "include <depz/depz.h>, not its parts"
#endif /* a part of depz/depz.h */
/* ==== Recalibration ========================================================= */

typedef int32_t depz_recal_state;
enum {
  DEPZ_RECAL_STATE_UNAVAILABLE = 0,
  DEPZ_RECAL_STATE_OFF = 1,
  DEPZ_RECAL_STATE_STARTING = 2,   /* no measurement yet */
  DEPZ_RECAL_STATE_NO_TEXTURE = 3, /* too few matched points */
  DEPZ_RECAL_STATE_ALIGNED = 4,
  DEPZ_RECAL_STATE_ADJUSTING = 5,  /* a correction is pending and will be applied */
  DEPZ_RECAL_STATE_DRIFT = 6,      /* a correction is pending and waits for a trigger */
  DEPZ_RECAL_STATE_MISALIGNED = 7, /* poor, nothing pending: see reason */
  DEPZ_RECAL_STATE_NOT_ENOUGH_DATA = 8 /* too few or weak matches to judge (shape_grade unknown): no evidence
                                          of a misalignment */
};

typedef int32_t depz_recal_grade;
enum { DEPZ_GRADE_UNKNOWN = 0, DEPZ_GRADE_GOOD = 1, DEPZ_GRADE_FAIR = 2, DEPZ_GRADE_POOR = 3 };

/* What the depth scale rests on (Python: RecalibrationDistance). No grade: a
 * stereo pair shows its rows plainly and its depth scale hardly at all. */
typedef int32_t depz_recal_distance;
enum {
  DEPZ_DISTANCE_UNVERIFIED = 0, /* nothing checks it: the factory's, a stored one, or the tracker's own */
  DEPZ_DISTANCE_VERIFIED = 1,   /* set from a known distance in this run */
  DEPZ_DISTANCE_SHIFTED = 2     /* the tracker sees it off by more than its bar, and it is not corrected */
};

/* Python: RecalibrationStatus. The code vocabularies (reason, storage,
 * unverified terms) are those of contracts/recalibration/status.json. */
typedef struct {
  uint32_t struct_size;
  int32_t available;           /* 0 for a mono camera or a lens model without support */
  char code[24];      /* status.json "unavailable" code; "" when available */
  depz_recal_mode mode;           /* the mode in force (never DEPZ_RECAL_AUTO) */
  depz_recal_profile profile;     /* the profile in force (never DEPZ_PROFILE_DEFAULT) */
  depz_recal_state state;
  /* The two things a calibration can be wrong in, told apart. The shape: how
   * well the rows of the two eyes meet - shape_grade, given for
   * row_misalignment_px (rms over the image, model pixels) with two of its
   * sigmas (row_uncertainty_px); NaN until measured. The distance: what the
   * depth scale rests on, and how far the tracker sees it off -
   * distance_shift_px, the disparity offset it sees and has not corrected
   * (signed: what offset_px would change by; model pixels at the image centre),
   * with its sigma; NaN while it sees none it can vouch for (which is no proof
   * of a right scale). distance_error_per_m: the same as what it does to the
   * distances - the share of its distance a point near the image centre is off
   * by, for every metre the depth gives it (positive: the depth reads too far;
   * 0.02 is 2 % at 1 m and 10 % at 5 m); NaN with distance_shift_px. */
  depz_recal_grade shape_grade;
  double row_misalignment_px;
  double row_uncertainty_px;
  depz_recal_distance distance;
  double distance_shift_px;
  double distance_uncertainty_px;
  double distance_error_per_m;
  int32_t points;
  double coverage;                /* 0..1 */
  double vertical_px, roll_deg, offset_px;  /* the correction in force, in model pixels / degrees */
  /* The correction in force, term by term (Python: Correction): the turns of
   * the right eye and its move up or down (as an angle of the baseline),
   * radians; all 0 on the base calibration. Extrinsics only. */
  double correction_pitch, correction_roll, correction_yaw, correction_ty;
  char reason[32];                /* status.json "reason" code; "" when unavailable */
  uint32_t unverified_terms;      /* DEPZ_TERM_* bits the matches could not vouch for */
  char storage[48];               /* status.json "storage" value, or "not stored: <code>" */
  int64_t measurements;
  int64_t corrections_applied;
  int32_t busy;                /* a triggered recalibration runs */
  double measure_ms;
  double interval_s;
  /* Appended (struct_size): why the last correction could not be put in force (a
   * log line: the failure's message, UTF-8, cut at a character to fit); "" when the
   * last one was. Python: RecalibrationStatus.error (None for ""). */
  char error[256];
} depz_recal_status_t;
DEPZ_API depz_status depz_recal_status(depz_pipeline *p, depz_recal_status_t *out);

/* Why one unverified term could not be vouched for: a status.json
 * "unverified_terms" code ("camera_still", ...); "" when the term is checked. */
DEPZ_API depz_status depz_recal_unverified_reason(depz_pipeline *p, uint32_t term, char *code,
                                                  size_t cap);

/* Changes the settings while the pipeline runs (as depz_pipeline_config_t's
 * recalibration at create). */
DEPZ_API depz_status depz_recal_configure(depz_pipeline *p, const depz_recal_config_t *c);

/* Recalibrates now: measures a short burst and applies a significant
 * correction, whatever the mode. wait_ms 0: returns at once (watch the
 * status); else waits up to wait_ms (DEPZ_E_TIMEOUT). *applied (may be NULL):
 * 1 when a correction was applied. */
DEPZ_API depz_status depz_recal_trigger(depz_pipeline *p, int32_t wait_ms, int32_t *applied);

/* Reset correction: back to the camera's base calibration, in force at once,
 * and stored as "no correction" in the camera (and its web copy when that is
 * on) in every mode, whatever persist says: the old correction does not come
 * back at the next start. The mode stays (continuous starts over from the base
 * calibration). A recording: DEPZ_E_UNAVAILABLE, details {"source":
 * "recording"}. Waits for it up to wait_ms (DEPZ_E_TIMEOUT); 0: 10 s. Python:
 * Recalibration.reset_correction(). */
DEPZ_API depz_status depz_recal_reset(depz_pipeline *p, int32_t wait_ms);

/* Sets the depth scale from one known distance: a point the pipeline gives
 * at measured_m metres is true_m metres away. Waits for it up to wait_ms
 * (DEPZ_E_TIMEOUT); 0: 10 s. */
DEPZ_API depz_status depz_recal_set_reference_distance(depz_pipeline *p, double true_m,
                                                       double measured_m, int32_t wait_ms);

typedef int32_t depz_recal_event_kind;
enum {
  DEPZ_RECAL_EVENT_AUTO = 1,      /* continuous mode */
  DEPZ_RECAL_EVENT_MANUAL = 2,    /* a trigger */
  DEPZ_RECAL_EVENT_RESTORE = 3,   /* the stored correction, applied at start */
  DEPZ_RECAL_EVENT_REFERENCE = 4, /* a known distance */
  DEPZ_RECAL_EVENT_RESET = 5,
  DEPZ_RECAL_EVENT_ROLLBACK = 6   /* a correction that did not hold up, taken back */
};

/* One change recalibration made. Python: RecalibrationEvent. */
typedef struct {
  uint32_t struct_size;
  double time;                  /* wall clock, seconds since the epoch */
  depz_recal_event_kind kind;
  double before_px, after_px;     /* NaN when not measured */
  double vertical_px, roll_deg, offset_px;
  double correction_pitch, correction_roll, correction_yaw, correction_ty;  /* in force after it */
} depz_recal_event_t;

/* This run's changes at or after since_s (wall clock): a snapshot. */
typedef struct depz_recal_history depz_recal_history;
DEPZ_API depz_status depz_recal_history_get(depz_pipeline *p, double since_s,
                                            depz_recal_history **out);
DEPZ_API depz_status depz_recal_history_count(const depz_recal_history *h, size_t *n);
DEPZ_API depz_status depz_recal_history_at(const depz_recal_history *h, size_t i,
                                           depz_recal_event_t *out);
DEPZ_API void depz_recal_history_release(depz_recal_history *h);

/* One measurement of the alignment (only those with an estimate: the grade
 * is never DEPZ_GRADE_UNKNOWN). Python: RecalibrationSample. */
typedef struct {
  uint32_t struct_size;
  double time;                  /* wall clock, seconds since the epoch */
  double row_misalignment_px;   /* as depz_recal_status_t's at that time, */
  double row_uncertainty_px;    /* its one-sigma uncertainty */
  depz_recal_grade shape_grade; /* and the grade given for it */
  double distance_shift_px;     /* as depz_recal_status_t's at that time; NaN: no disparity offset seen */
  int32_t points;               /* matched points the estimate rested on */
  double coverage;              /* share of the image (0..1) that held matched points */
} depz_recal_sample_t;

/* This run's measurements at or after since_s (wall clock), oldest first (the
 * last 1200): a snapshot. Python: Recalibration.samples(since). */
typedef struct depz_recal_samples depz_recal_samples;
DEPZ_API depz_status depz_recal_samples_get(depz_pipeline *p, double since_s,
                                            depz_recal_samples **out);
DEPZ_API depz_status depz_recal_samples_count(const depz_recal_samples *s, size_t *n);
DEPZ_API depz_status depz_recal_samples_at(const depz_recal_samples *s, size_t i,
                                           depz_recal_sample_t *out);
DEPZ_API void depz_recal_samples_release(depz_recal_samples *s);

