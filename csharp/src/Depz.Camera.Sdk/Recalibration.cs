// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>What recalibration does while the pipeline runs.</summary>
    public enum RecalibrationMode
    {
        /// <summary>Keeps the stored correction in force and does not change it; only watches (the status's RowMisalignmentPx and DistanceShiftPx, every few seconds).</summary>
        Off = NativeMethods.DEPZ_RECAL_OFF,
        /// <summary>Measures; corrects only on Recalibration.Trigger().</summary>
        Manual = NativeMethods.DEPZ_RECAL_MANUAL,
        /// <summary>Measures and corrects by itself.</summary>
        Continuous = NativeMethods.DEPZ_RECAL_CONTINUOUS,
    }

    /// <summary>How much work recalibration does.</summary>
    public enum RecalibrationProfile
    {
        /// <summary>The richer matcher, a measurement every 2 s in steady state.</summary>
        Normal = NativeMethods.DEPZ_PROFILE_NORMAL,
        /// <summary>A fifth of the matching cost, a measurement every 10 s.</summary>
        Light = NativeMethods.DEPZ_PROFILE_LIGHT,
    }

    /// <summary>Recalibration's state (contracts/recalibration/status.json).</summary>
    public enum RecalibrationState
    {
        /// <summary>Not available.</summary>
        Unavailable = NativeMethods.DEPZ_RECAL_STATE_UNAVAILABLE,
        /// <summary>Off.</summary>
        Off = NativeMethods.DEPZ_RECAL_STATE_OFF,
        /// <summary>No measurement yet.</summary>
        Starting = NativeMethods.DEPZ_RECAL_STATE_STARTING,
        /// <summary>Too few matched points.</summary>
        NoTexture = NativeMethods.DEPZ_RECAL_STATE_NO_TEXTURE,
        /// <summary>Aligned.</summary>
        Aligned = NativeMethods.DEPZ_RECAL_STATE_ALIGNED,
        /// <summary>A correction is pending and will be applied.</summary>
        Adjusting = NativeMethods.DEPZ_RECAL_STATE_ADJUSTING,
        /// <summary>A correction is pending and waits for a trigger.</summary>
        Drift = NativeMethods.DEPZ_RECAL_STATE_DRIFT,
        /// <summary>Poor, nothing pending: see Reason.</summary>
        Misaligned = NativeMethods.DEPZ_RECAL_STATE_MISALIGNED,
        /// <summary>Too few or too weak matches to judge the alignment (ShapeGrade Unknown): no evidence of a misalignment.</summary>
        NotEnoughData = NativeMethods.DEPZ_RECAL_STATE_NOT_ENOUGH_DATA,
    }

    /// <summary>The alignment's grade.</summary>
    public enum RecalibrationGrade
    {
        /// <summary>Not measured.</summary>
        Unknown = NativeMethods.DEPZ_GRADE_UNKNOWN,
        /// <summary>Good.</summary>
        Good = NativeMethods.DEPZ_GRADE_GOOD,
        /// <summary>Fair.</summary>
        Fair = NativeMethods.DEPZ_GRADE_FAIR,
        /// <summary>Poor.</summary>
        Poor = NativeMethods.DEPZ_GRADE_POOR,
    }

    /// <summary>What the depth scale rests on (Python: RecalibrationDistance). A stereo pair shows
    /// its rows plainly and its depth scale hardly at all, so this is no grade.</summary>
    public enum RecalibrationDistance
    {
        /// <summary>Nothing checks the depth scale: the factory's, a stored one, or the tracker's own.</summary>
        Unverified = NativeMethods.DEPZ_DISTANCE_UNVERIFIED,
        /// <summary>The depth scale was set from a known distance in this run.</summary>
        Verified = NativeMethods.DEPZ_DISTANCE_VERIFIED,
        /// <summary>The tracker sees the depth scale off by more than its bar, and it is not corrected.</summary>
        Shifted = NativeMethods.DEPZ_DISTANCE_SHIFTED,
    }

    /// <summary>What the tracker decided at the last measurement (Python: RecalibrationReason;
    /// contracts/recalibration/status.json "reason"). Its word and meaning:
    /// <see cref="RecalibrationCodeExtensions"/>.</summary>
    public enum RecalibrationReason
    {
        /// <summary>"first_frame": waiting for the first frame.</summary>
        FirstFrame,
        /// <summary>"few_points": not enough matched points.</summary>
        FewPoints,
        /// <summary>"undetermined": the matches do not determine a correction.</summary>
        Undetermined,
        /// <summary>"matches_disagree": the matched points do not agree with one another.</summary>
        MatchesDisagree,
        /// <summary>"rolled_back": the last correction did not hold up on new frames: taken back.</summary>
        RolledBack,
        /// <summary>"too_far_off": the calibration is too far off to correct.</summary>
        TooFarOff,
        /// <summary>"nothing_significant": no significant correction to apply.</summary>
        NothingSignificant,
        /// <summary>"applied": a correction is applied (in continuous mode, or on a trigger).</summary>
        Applied,
        /// <summary>"within_tolerance": within tolerance.</summary>
        WithinTolerance,
        /// <summary>"not_significant": not significant yet.</summary>
        NotSignificant,
        /// <summary>"waiting_persist": waiting for the change to persist.</summary>
        WaitingPersist,
        /// <summary>"waiting_interval": waiting between patches.</summary>
        WaitingInterval,
        /// <summary>"waiting_finer": waiting for more frames to confirm a finer correction.</summary>
        WaitingFiner,
        /// <summary>"held_term": misaligned in a term whose auto-correction is off.</summary>
        HeldTerm,
        /// <summary>"correction_due": a correction is due: recalibrate to apply it.</summary>
        CorrectionDue,
        /// <summary>"apply_deferred": the correction could not be applied yet.</summary>
        ApplyDeferred,
        /// <summary>"frame_size": the frame's aspect ratio differs from the calibration's.</summary>
        FrameSize,
        /// <summary>"eyes_swapped": the camera gives its eyes in swapped halves of the frame (its firmware): nothing is corrected or stored.</summary>
        EyesSwapped,
        /// <summary>"low_resolution": the frame is too small to measure on (less than 640 px per eye): nothing is measured or corrected, the correction in force stays.</summary>
        LowResolution,
    }

    /// <summary>Why recalibration is unavailable (Python: RecalibrationUnavailable;
    /// contracts/recalibration/status.json "unavailable").</summary>
    public enum RecalibrationUnavailable
    {
        /// <summary>"mono": the camera has one eye: there is nothing to align.</summary>
        Mono,
        /// <summary>"lens_model": recalibration has no geometry for the calibration's lens model.</summary>
        LensModel,
    }

    /// <summary>The words of <see cref="RecalibrationReason"/> and <see cref="RecalibrationUnavailable"/>
    /// (status.json's codes) and their English meanings, for logs.</summary>
    public static class RecalibrationCodeExtensions
    {
        /// <summary>The code ("first_frame", ...). Python: value.</summary>
        public static string Value(this RecalibrationReason r) => r switch
        {
            RecalibrationReason.FirstFrame => "first_frame",
            RecalibrationReason.FewPoints => "few_points",
            RecalibrationReason.Undetermined => "undetermined",
            RecalibrationReason.MatchesDisagree => "matches_disagree",
            RecalibrationReason.RolledBack => "rolled_back",
            RecalibrationReason.TooFarOff => "too_far_off",
            RecalibrationReason.NothingSignificant => "nothing_significant",
            RecalibrationReason.Applied => "applied",
            RecalibrationReason.WithinTolerance => "within_tolerance",
            RecalibrationReason.NotSignificant => "not_significant",
            RecalibrationReason.WaitingPersist => "waiting_persist",
            RecalibrationReason.WaitingInterval => "waiting_interval",
            RecalibrationReason.WaitingFiner => "waiting_finer",
            RecalibrationReason.HeldTerm => "held_term",
            RecalibrationReason.CorrectionDue => "correction_due",
            RecalibrationReason.ApplyDeferred => "apply_deferred",
            RecalibrationReason.FrameSize => "frame_size",
            RecalibrationReason.EyesSwapped => "eyes_swapped",
            RecalibrationReason.LowResolution => "low_resolution",
            _ => throw new ArgumentOutOfRangeException(nameof(r)),
        };

        /// <summary>An English phrase for logs. Python: meaning.</summary>
        public static string Meaning(this RecalibrationReason r) => r switch
        {
            RecalibrationReason.FirstFrame => "waiting for the first frame",
            RecalibrationReason.FewPoints => "not enough matched points",
            RecalibrationReason.Undetermined => "the matches do not determine a correction",
            RecalibrationReason.MatchesDisagree => "the matched points do not agree with one another",
            RecalibrationReason.RolledBack => "the last correction did not hold up on new frames: taken back",
            RecalibrationReason.TooFarOff => "the calibration is too far off to correct",
            RecalibrationReason.NothingSignificant => "no significant correction to apply",
            RecalibrationReason.Applied => "a correction is applied (in continuous mode, or on a trigger)",
            RecalibrationReason.WithinTolerance => "within tolerance",
            RecalibrationReason.NotSignificant => "not significant yet",
            RecalibrationReason.WaitingPersist => "waiting for the change to persist",
            RecalibrationReason.WaitingInterval => "waiting between patches",
            RecalibrationReason.WaitingFiner => "waiting for more frames to confirm a finer correction",
            RecalibrationReason.HeldTerm => "misaligned in a term whose auto-correction is off",
            RecalibrationReason.CorrectionDue => "a correction is due: recalibrate to apply it",
            RecalibrationReason.ApplyDeferred => "the correction could not be applied yet",
            RecalibrationReason.FrameSize => "the frame's aspect ratio differs from the calibration's",
            RecalibrationReason.EyesSwapped => "the camera gives its eyes in swapped halves of the frame (its firmware): nothing is corrected or stored",
            RecalibrationReason.LowResolution => "the frame is too small to measure on (less than 640 px per eye): nothing is measured or corrected, the correction in force stays",
            _ => throw new ArgumentOutOfRangeException(nameof(r)),
        };

        /// <summary>The code ("mono", "lens_model"). Python: value.</summary>
        public static string Value(this RecalibrationUnavailable u) => u switch
        {
            RecalibrationUnavailable.Mono => "mono",
            RecalibrationUnavailable.LensModel => "lens_model",
            _ => throw new ArgumentOutOfRangeException(nameof(u)),
        };

        /// <summary>An English phrase for logs. Python: meaning.</summary>
        public static string Meaning(this RecalibrationUnavailable u) => u switch
        {
            RecalibrationUnavailable.Mono => "the camera has one eye: there is nothing to align",
            RecalibrationUnavailable.LensModel => "recalibration has no geometry for the calibration's lens model",
            _ => throw new ArgumentOutOfRangeException(nameof(u)),
        };

        internal static RecalibrationReason? ReasonOf(string code) => code switch
        {
            "" => null,
            "first_frame" => RecalibrationReason.FirstFrame,
            "few_points" => RecalibrationReason.FewPoints,
            "undetermined" => RecalibrationReason.Undetermined,
            "matches_disagree" => RecalibrationReason.MatchesDisagree,
            "rolled_back" => RecalibrationReason.RolledBack,
            "too_far_off" => RecalibrationReason.TooFarOff,
            "nothing_significant" => RecalibrationReason.NothingSignificant,
            "applied" => RecalibrationReason.Applied,
            "within_tolerance" => RecalibrationReason.WithinTolerance,
            "not_significant" => RecalibrationReason.NotSignificant,
            "waiting_persist" => RecalibrationReason.WaitingPersist,
            "waiting_interval" => RecalibrationReason.WaitingInterval,
            "waiting_finer" => RecalibrationReason.WaitingFiner,
            "held_term" => RecalibrationReason.HeldTerm,
            "correction_due" => RecalibrationReason.CorrectionDue,
            "apply_deferred" => RecalibrationReason.ApplyDeferred,
            "frame_size" => RecalibrationReason.FrameSize,
            "eyes_swapped" => RecalibrationReason.EyesSwapped,
            "low_resolution" => RecalibrationReason.LowResolution,
            _ => throw new DepzException(ErrorCode.Internal, $"a recalibration reason the binding does not know: {code}",
                new Dictionary<string, object?> { ["reason"] = code }),
        };

        internal static RecalibrationUnavailable? UnavailableOf(string code) => code switch
        {
            "" => null,
            "mono" => RecalibrationUnavailable.Mono,
            "lens_model" => RecalibrationUnavailable.LensModel,
            _ => throw new DepzException(ErrorCode.Internal, $"an unavailable code the binding does not know: {code}",
                new Dictionary<string, object?> { ["code"] = code }),
        };
    }

    /// <summary>Settings of recalibration (Python: RecalibrationConfig).</summary>
    public sealed record RecalibrationConfig
    {
        /// <summary>The mode.</summary>
        public RecalibrationMode Mode { get; init; } = RecalibrationMode.Continuous;
        /// <summary>The profile; null: this computer's (light on a Raspberry Pi 4, else normal; DEPZ_PROFILE_DEFAULT).</summary>
        public RecalibrationProfile? Profile { get; init; }
        /// <summary>The correction is written to the camera.</summary>
        public bool Persist { get; init; } = true;
        /// <summary>With Persist: a copy of the correction on the web.</summary>
        public bool WebCopy { get; init; } = true;
        /// <summary>The terms recalibration may not change (Python: the auto_* fields off).</summary>
        public CorrectionTerms HeldTerms { get; init; } = CorrectionTerms.None;

        internal static int NativeMode(RecalibrationMode m) => (int)m;

        internal static RecalibrationMode? ModeOf(int native) =>
            native == NativeMethods.DEPZ_RECAL_AUTO ? (RecalibrationMode?)null : (RecalibrationMode)native;

        internal depz_recal_config_t ToNative()
        {
            depz_recal_config_t c;
            unsafe { NativeMethods.depz_recal_config_init(&c); }
            c.mode = (int)Mode;
            c.profile = Profile.HasValue ? (int)Profile.Value : NativeMethods.DEPZ_PROFILE_DEFAULT;
            c.persist = Persist ? NativeMethods.DEPZ_SWITCH_ON : NativeMethods.DEPZ_SWITCH_OFF;
            c.web_copy = WebCopy ? NativeMethods.DEPZ_SWITCH_ON : NativeMethods.DEPZ_SWITCH_OFF;
            c.held_terms = (uint)HeldTerms;
            return c;
        }
    }

    /// <summary>A calibration correction, term by term, radians (Python: Correction).</summary>
    public sealed record Correction(double Pitch, double Roll, double Yaw, double Ty)
    {
        /// <summary>All terms finite.</summary>
        public bool IsFinite => !(double.IsNaN(Pitch) || double.IsNaN(Roll) || double.IsNaN(Yaw) || double.IsNaN(Ty) ||
                                  double.IsInfinity(Pitch) || double.IsInfinity(Roll) || double.IsInfinity(Yaw) || double.IsInfinity(Ty));

        /// <summary>[pitch, roll, yaw, ty].</summary>
        public double[] AsArray() => new[] { Pitch, Roll, Yaw, Ty };

        /// <summary>The row offset at the image centre, / focal length (Python: vertical): -Pitch.</summary>
        public double Vertical => -Pitch;

        /// <summary>The disparity offset at the image centre, / focal length: what moves the depth
        /// scale (Python: offset): Yaw.</summary>
        public double Offset => Yaw;
    }

    /// <summary>Recalibration's state, a snapshot (Python: RecalibrationStatus).</summary>
    public sealed record RecalibrationStatus
    {
        /// <summary>false for a mono camera or a lens model without support.</summary>
        public bool Available { get; init; }
        /// <summary>Why recalibration is unavailable (status.json "unavailable"); null when available.</summary>
        public RecalibrationUnavailable? Code { get; init; }
        /// <summary>The mode in force.</summary>
        public RecalibrationMode Mode { get; init; }
        /// <summary>The profile in force.</summary>
        public RecalibrationProfile Profile { get; init; }
        /// <summary>The state.</summary>
        public RecalibrationState State { get; init; }
        /// <summary>The shape: how well the rows of the two eyes meet, judged against what the active depth model
        /// tolerates. Rows that are off cost the depth its surfaces, at every distance. Unknown also with
        /// <see cref="RecalibrationState.NotEnoughData"/>: the measurement cannot judge. It says nothing of the depth
        /// scale: that is <see cref="Distance"/>.</summary>
        public RecalibrationGrade ShapeGrade { get; init; }
        /// <summary>How far the rows of the two eyes miss each other under the calibration in use (rms over the image),
        /// in pixels of the depth model's input; NaN until measured. <see cref="ShapeGrade"/> is given for this number
        /// with two of its sigmas.</summary>
        public double RowMisalignmentPx { get; init; }
        /// <summary>One-sigma uncertainty of <see cref="RowMisalignmentPx"/>; NaN until measured.</summary>
        public double RowUncertaintyPx { get; init; }
        /// <summary>The distance: what the depth scale rests on. <see cref="RecalibrationDistance.Verified"/>: a known
        /// distance given in this run; <see cref="RecalibrationDistance.Shifted"/>: the tracker sees a disparity offset
        /// beyond its bar (0.5 px of a 640-wide image) that is not corrected (<see cref="DistanceShiftPx"/>);
        /// <see cref="RecalibrationDistance.Unverified"/>: neither. There is no grade: only a known distance verifies it.</summary>
        public RecalibrationDistance Distance { get; init; }
        /// <summary>How far the depth scale is seen off: the disparity offset the tracker sees against the calibration in
        /// use and has not corrected (signed), in pixels of the depth model's input at the image centre. NaN (none)
        /// while it sees none it can vouch for. NaN is no proof of a right scale (<see cref="Distance"/>).</summary>
        public double DistanceShiftPx { get; init; }
        /// <summary>One-sigma uncertainty of <see cref="DistanceShiftPx"/>; NaN with it.</summary>
        public double DistanceUncertaintyPx { get; init; }
        /// <summary><see cref="DistanceShiftPx"/> as what it does to the distances: the share of its distance a point near
        /// the image centre is off by, for every metre the depth gives it (signed: positive, the depth reads too far).
        /// 0.02 is 2 % at 1 m, 10 % at 5 m. NaN with <see cref="DistanceShiftPx"/>.</summary>
        public double DistanceErrorPerM { get; init; }
        /// <summary>Matched points.</summary>
        public int Points { get; init; }
        /// <summary>0..1.</summary>
        public double Coverage { get; init; }
        /// <summary>The correction in force, model pixels.</summary>
        public double VerticalPx { get; init; }
        /// <summary>The correction in force, degrees.</summary>
        public double RollDeg { get; init; }
        /// <summary>The correction in force, model pixels.</summary>
        public double OffsetPx { get; init; }
        /// <summary>The correction in force, term by term.</summary>
        public Correction Correction { get; init; } = new Correction(0, 0, 0, 0);
        /// <summary>What the tracker decided at the last measurement (status.json "reason"); null when
        /// unavailable.</summary>
        public RecalibrationReason? Reason { get; init; }
        /// <summary>Terms the matches could not vouch for.</summary>
        public CorrectionTerms UnverifiedTerms { get; init; }
        /// <summary>Why each term of <see cref="UnverifiedTerms"/> could not be vouched for: a
        /// status.json "unverified_terms" code ("camera_still", "too_early", "not_covered", "uncertain",
        /// "implausible"). Python: unverified_terms, {term: code}.</summary>
        public IReadOnlyDictionary<CorrectionTerms, string> UnverifiedReasons { get; init; } = new Dictionary<CorrectionTerms, string>();
        /// <summary>status.json "storage" value.</summary>
        public string Storage { get; init; } = "";
        /// <summary>Measurements made.</summary>
        public long Measurements { get; init; }
        /// <summary>Corrections applied.</summary>
        public long CorrectionsApplied { get; init; }
        /// <summary>A triggered recalibration runs.</summary>
        public bool Busy { get; init; }
        /// <summary>The last measurement's time, ms.</summary>
        public double MeasureMs { get; init; }
        /// <summary>The time between measurements, s.</summary>
        public double IntervalS { get; init; }
        /// <summary>Why the last correction could not be put in force (a log line); null when it was
        /// (Python: RecalibrationStatus.error).</summary>
        public string? Error { get; init; }
    }

    /// <summary>What a recalibration event was.</summary>
    public enum RecalibrationEventKind
    {
        /// <summary>Continuous mode.</summary>
        Auto = NativeMethods.DEPZ_RECAL_EVENT_AUTO,
        /// <summary>A trigger.</summary>
        Manual = NativeMethods.DEPZ_RECAL_EVENT_MANUAL,
        /// <summary>The stored correction, applied at start.</summary>
        Restore = NativeMethods.DEPZ_RECAL_EVENT_RESTORE,
        /// <summary>A known distance.</summary>
        Reference = NativeMethods.DEPZ_RECAL_EVENT_REFERENCE,
        /// <summary>Back to the base calibration.</summary>
        Reset = NativeMethods.DEPZ_RECAL_EVENT_RESET,
        /// <summary>A correction that did not hold up, taken back.</summary>
        Rollback = NativeMethods.DEPZ_RECAL_EVENT_ROLLBACK,
    }

    /// <summary>One change recalibration made (Python: RecalibrationEvent).</summary>
    public sealed record RecalibrationEvent(double Time, RecalibrationEventKind Kind, double BeforePx, double AfterPx,
        double VerticalPx, double RollDeg, double OffsetPx, Correction Correction);

    /// <summary>One measurement of recalibration (Python: RecalibrationSample): Time, wall clock,
    /// seconds since the epoch; RowMisalignmentPx and RowUncertaintyPx as <see cref="RecalibrationStatus"/>'s at
    /// that time (its one-sigma uncertainty); ShapeGrade, the grade given for it (never Unknown); DistanceShiftPx, as the
    /// status's at that time (NaN: no offset seen); Points, the matched points the estimate rested on;
    /// Coverage, the share of the image (0..1) that held them.</summary>
    public sealed record RecalibrationSample(double Time, double RowMisalignmentPx, double RowUncertaintyPx,
        RecalibrationGrade ShapeGrade, double DistanceShiftPx, int Points, double Coverage);

    /// <summary>Online recalibration of a pipeline (Python: pipeline.recalibration).</summary>
    public sealed class Recalibration
    {
        private readonly Pipeline _p;
        internal Recalibration(Pipeline p) { _p = p; }

        /// <summary>The state now.</summary>
        public unsafe RecalibrationStatus Status()
        {
            depz_recal_status_t s;
            s.struct_size = (uint)sizeof(depz_recal_status_t);
            Interop.Status.Check(NativeMethods.depz_recal_status(_p.Native, &s));
            var unverified = new Dictionary<CorrectionTerms, string>();
            var buf = stackalloc byte[64];
            foreach (var term in new[] { CorrectionTerms.Pitch, CorrectionTerms.Roll, CorrectionTerms.Yaw, CorrectionTerms.Ty })
            {
                if (((uint)s.unverified_terms & (uint)term) == 0) continue;
                Interop.Status.Check(NativeMethods.depz_recal_unverified_reason(_p.Native, (uint)term, buf, 64));
                var why = Utf8.Read(buf, 64);
                if (why.Length > 0) unverified[term] = why;
                else s.unverified_terms &= ~(uint)term;   // vouched for by a measurement that ended meanwhile
            }
            return new RecalibrationStatus
            {
                Available = s.available != 0, Code = RecalibrationCodeExtensions.UnavailableOf(Utf8.Read(s.code, 24)),
                Mode = (RecalibrationMode)s.mode,
                Profile = (RecalibrationProfile)s.profile, State = (RecalibrationState)s.state,
                ShapeGrade = (RecalibrationGrade)s.shape_grade, RowMisalignmentPx = s.row_misalignment_px,
                RowUncertaintyPx = s.row_uncertainty_px, Distance = (RecalibrationDistance)s.distance,
                DistanceShiftPx = s.distance_shift_px, DistanceUncertaintyPx = s.distance_uncertainty_px,
                DistanceErrorPerM = s.distance_error_per_m,
                Points = s.points, Coverage = s.coverage, VerticalPx = s.vertical_px, RollDeg = s.roll_deg,
                OffsetPx = s.offset_px,
                Correction = new Correction(s.correction_pitch, s.correction_roll, s.correction_yaw, s.correction_ty),
                Reason = RecalibrationCodeExtensions.ReasonOf(Utf8.Read(s.reason, 32)),
                UnverifiedTerms = (CorrectionTerms)s.unverified_terms, UnverifiedReasons = unverified, Storage = Utf8.Read(s.storage, 48),
                Measurements = s.measurements, CorrectionsApplied = s.corrections_applied, Busy = s.busy != 0,
                MeasureMs = s.measure_ms, IntervalS = s.interval_s,
                Error = Utf8.Read(s.error, 256) is { Length: > 0 } error ? error : null,
            };
        }

        /// <summary>Changes the settings while the pipeline runs.</summary>
        public unsafe void Configure(RecalibrationConfig config)
        {
            var c = config.ToNative();
            Interop.Status.Check(NativeMethods.depz_recal_configure(_p.Native, &c));
        }

        /// <summary>Recalibrates now; waits up to wait (null or zero: returns at once). True when a correction was applied.</summary>
        public unsafe bool Trigger(TimeSpan? wait = null)
        {
            int applied;
            Interop.Status.Check(NativeMethods.depz_recal_trigger(_p.Native, WaitMs(wait), &applied));
            return applied != 0;
        }

        /// <summary>Reset correction: back to the camera's base calibration, in force at once, and "no
        /// correction" stored in the camera (and its web copy when that is on) in every mode, whatever
        /// persist says; the mode stays (continuous starts over from the base calibration). A recording:
        /// DepzException Unavailable, details {"source": "recording"}. Python: reset_correction.</summary>
        public void ResetCorrection(TimeSpan? wait = null) =>
            Interop.Status.Check(NativeMethods.depz_recal_reset(_p.Native, WaitMs(wait)));

        /// <summary>Sets the depth scale from one known distance.</summary>
        public void SetReferenceDistance(double trueM, double measuredM, TimeSpan? wait = null) =>
            Interop.Status.Check(NativeMethods.depz_recal_set_reference_distance(_p.Native, trueM, measuredM, WaitMs(wait)));

        /// <summary>This run's changes at or after sinceS (wall clock, seconds since the epoch).</summary>
        public unsafe IReadOnlyList<RecalibrationEvent> History(double sinceS = 0)
        {
            Interop.Status.Check(NativeMethods.depz_recal_history_get(_p.Native, sinceS, out var h));
            using (h)
            {
                nuint n;
                Interop.Status.Check(NativeMethods.depz_recal_history_count(h, &n));
                var list = new List<RecalibrationEvent>((int)n);
                for (nuint i = 0; i < n; i++)
                {
                    depz_recal_event_t e;
                    e.struct_size = (uint)sizeof(depz_recal_event_t);
                    Interop.Status.Check(NativeMethods.depz_recal_history_at(h, i, &e));
                    list.Add(new RecalibrationEvent(e.time, (RecalibrationEventKind)e.kind, e.before_px, e.after_px,
                        e.vertical_px, e.roll_deg, e.offset_px,
                        new Correction(e.correction_pitch, e.correction_roll, e.correction_yaw, e.correction_ty)));
                }
                return list;
            }
        }

        /// <summary>This run's measurements at or after sinceS (wall clock, seconds since the epoch),
        /// oldest first (the last 1200): a snapshot. Python: samples(since).</summary>
        public unsafe IReadOnlyList<RecalibrationSample> Samples(double sinceS = 0)
        {
            Interop.Status.Check(NativeMethods.depz_recal_samples_get(_p.Native, sinceS, out var h));
            using (h)
            {
                nuint n;
                Interop.Status.Check(NativeMethods.depz_recal_samples_count(h, &n));
                var list = new List<RecalibrationSample>((int)n);
                for (nuint i = 0; i < n; i++)
                {
                    depz_recal_sample_t e;
                    e.struct_size = (uint)sizeof(depz_recal_sample_t);
                    Interop.Status.Check(NativeMethods.depz_recal_samples_at(h, i, &e));
                    list.Add(new RecalibrationSample(e.time, e.row_misalignment_px, e.row_uncertainty_px,
                        (RecalibrationGrade)e.shape_grade, e.distance_shift_px, e.points, e.coverage));
                }
                return list;
            }
        }

        private static int WaitMs(TimeSpan? wait) => wait == null ? 0 : Interop.Status.Timeout(wait);
    }
}
