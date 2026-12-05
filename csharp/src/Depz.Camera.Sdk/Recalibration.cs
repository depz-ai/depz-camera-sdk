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
        /// <summary>Does not measure or correct.</summary>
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

    /// <summary>Settings of recalibration (Python: RecalibrationConfig).</summary>
    public sealed record RecalibrationConfig
    {
        /// <summary>The mode.</summary>
        public RecalibrationMode Mode { get; init; } = RecalibrationMode.Continuous;
        /// <summary>The profile.</summary>
        public RecalibrationProfile Profile { get; init; } = RecalibrationProfile.Normal;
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
            c.profile = (int)Profile;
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
    }

    /// <summary>Recalibration's state, a snapshot (Python: RecalibrationStatus).</summary>
    public sealed record RecalibrationStatus
    {
        /// <summary>false for a mono camera or a lens model without support.</summary>
        public bool Available { get; init; }
        /// <summary>status.json "unavailable" code; "" when available.</summary>
        public string Code { get; init; } = "";
        /// <summary>The mode in force.</summary>
        public RecalibrationMode Mode { get; init; }
        /// <summary>The profile in force.</summary>
        public RecalibrationProfile Profile { get; init; }
        /// <summary>The state.</summary>
        public RecalibrationState State { get; init; }
        /// <summary>The grade.</summary>
        public RecalibrationGrade Grade { get; init; }
        /// <summary>NaN until measured.</summary>
        public double MisalignmentPx { get; init; }
        /// <summary>NaN until measured.</summary>
        public double UncertaintyPx { get; init; }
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
        /// <summary>The depth scale was checked.</summary>
        public bool ScaleVerified { get; init; }
        /// <summary>status.json "reason" code.</summary>
        public string Reason { get; init; } = "";
        /// <summary>Terms the matches could not vouch for.</summary>
        public CorrectionTerms UnverifiedTerms { get; init; }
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
            return new RecalibrationStatus
            {
                Available = s.available != 0, Code = Utf8.Read(s.code, 24), Mode = (RecalibrationMode)s.mode,
                Profile = (RecalibrationProfile)s.profile, State = (RecalibrationState)s.state,
                Grade = (RecalibrationGrade)s.grade, MisalignmentPx = s.misalignment_px, UncertaintyPx = s.uncertainty_px,
                Points = s.points, Coverage = s.coverage, VerticalPx = s.vertical_px, RollDeg = s.roll_deg,
                OffsetPx = s.offset_px,
                Correction = new Correction(s.correction_pitch, s.correction_roll, s.correction_yaw, s.correction_ty),
                ScaleVerified = s.scale_verified != 0, Reason = Utf8.Read(s.reason, 32),
                UnverifiedTerms = (CorrectionTerms)s.unverified_terms, Storage = Utf8.Read(s.storage, 48),
                Measurements = s.measurements, CorrectionsApplied = s.corrections_applied, Busy = s.busy != 0,
                MeasureMs = s.measure_ms, IntervalS = s.interval_s,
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

        /// <summary>Back to the camera's base calibration; forgets the stored correction.</summary>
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

        private static int WaitMs(TimeSpan? wait) => wait == null ? 0 : Interop.Status.Timeout(wait);
    }
}
