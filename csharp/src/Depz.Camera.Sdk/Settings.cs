// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.Linq;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>A term of a calibration correction (DEPZ_TERM_* bits).</summary>
    [Flags]
    public enum CorrectionTerms
    {
        /// <summary>No term.</summary>
        None = 0,
        /// <summary>The right eye's pitch.</summary>
        Pitch = NativeMethods.DEPZ_TERM_PITCH,
        /// <summary>The right eye's roll.</summary>
        Roll = NativeMethods.DEPZ_TERM_ROLL,
        /// <summary>The right eye's yaw.</summary>
        Yaw = NativeMethods.DEPZ_TERM_YAW,
        /// <summary>The right eye's move up or down.</summary>
        Ty = NativeMethods.DEPZ_TERM_TY,
    }

    /// <summary>Everything the SDK would otherwise take from its environment
    /// (contracts/settings.json). Python: Settings. A source or pipeline made now uses the
    /// settings in force now (<see cref="DepzSdk.Configure"/>); one made earlier keeps its own.</summary>
    public sealed partial record Settings
    {
        /// <summary>The calibration web API's default server.</summary>
        public const string DefaultCalibrationWeb = "https://depz.ai";

        /// <summary>Root folder of the models and the engines' caches; null: the platform's cache folder.</summary>
        public string? CacheDir { get; init; }

        /// <summary>Server of the calibration web API; "": never ask the web.</summary>
        public string CalibrationWeb { get; init; } = DefaultCalibrationWeb;

        /// <summary>Read and write the calibration correction in the camera.</summary>
        public bool CorrectionStore { get; init; } = true;

        /// <summary>The recalibration mode of a pipeline given no RecalibrationConfig; null:
        /// continuous for a live camera, off for a recording.</summary>
        public RecalibrationMode? Recalibration { get; init; }

        /// <summary>The terms auto-recalibration of such a pipeline may not change.</summary>
        public CorrectionTerms RecalibrationHeldTerms { get; init; } = CorrectionTerms.None;

        /// <summary>The SDK's log records (level, logger, message), at or above
        /// <see cref="LogLevel"/>; null: the SDK is silent. Called from any thread of the SDK,
        /// also while a context is released: it must be thread-safe and must not call into the
        /// SDK; an exception it throws is dropped. logger is the reference's module path
        /// (contracts/sdk/log_events.json), message one English line for logs.</summary>
        public Action<LogLevel, string, string>? Log { get; init; }

        /// <summary>The least level handed to <see cref="Log"/>.</summary>
        public LogLevel LogLevel { get; init; } = LogLevel.Warning;

        /// <summary>The defaults overwritten by the DEPZ_* variables that are set (read by the
        /// library's depz_config_from_env, the contract's rules).</summary>
        public static unsafe Settings FromEnv()
        {
            depz_config_t cfg;
            NativeMethods.depz_config_init(&cfg);
            Status.Check(NativeMethods.depz_config_from_env(&cfg));
            return new Settings
            {
                CacheDir = cfg.cache_dir == null ? null : Utf8.Read(cfg.cache_dir),
                CalibrationWeb = cfg.calibration_web == null ? DefaultCalibrationWeb : Utf8.Read(cfg.calibration_web),
                CorrectionStore = cfg.correction_store != NativeMethods.DEPZ_SWITCH_OFF,
                Recalibration = RecalibrationConfig.ModeOf(cfg.recalibration),
                RecalibrationHeldTerms = (CorrectionTerms)cfg.recalibration_held_terms,
                LogLevel = (LogLevel)cfg.log_level,
            };
        }

        /// <summary>The recalibration of a pipeline given no RecalibrationConfig.</summary>
        public RecalibrationConfig RecalibrationConfigFor(bool live)
        {
            var mode = Recalibration ?? (live ? RecalibrationMode.Continuous : RecalibrationMode.Off);
            return new RecalibrationConfig { Mode = mode, HeldTerms = RecalibrationHeldTerms };
        }
    }

    /// <summary>The SDK's process-wide entry points (Python: the module depz_camera_sdk).</summary>
    public static class DepzSdk
    {
        private static readonly object Lock = new object();
        private static Settings _current = Settings.FromEnvSafe();
        private static (Settings Settings, depz_context_handle Ctx)? _made;

        /// <summary>The native library's version: its PEP 440 release version ("0.3.0", "0.3.0rc1"; c_api.md).</summary>
        public static unsafe string Version
        {
            get { return Utf8.Read(NativeMethods.depz_version()); }
        }

        /// <summary>The C ABI version this binding was generated for.</summary>
        public const int ApiVersion = NativeMethods.DEPZ_API_VERSION;

        /// <summary>The host clock frame times are on, ns.</summary>
        public static long HostClockNs() => NativeMethods.depz_host_clock_ns();

        /// <summary>The single-board computer this is ("rpi4", "rk3588", "jetson", ... as
        /// contracts/boards.json names it); "" on any other computer. Python: system_info().board.</summary>
        public static unsafe string Board
        {
            get
            {
                depz_board_info_t b;
                b.struct_size = (uint)sizeof(depz_board_info_t);
                Status.Check(NativeMethods.depz_board_info(&b));
                return Utf8.Read(b.board, 24);
            }
        }

        /// <summary>Puts the settings in force for what is made from now on.</summary>
        public static void Configure(Settings settings)
        {
            if (settings == null) throw new ArgumentNullException(nameof(settings));
            lock (Lock) _current = settings;
        }

        /// <summary>The settings in force.</summary>
        public static Settings CurrentSettings
        {
            get { lock (Lock) return _current; }
        }

        /// <summary>Every attached DEPZ camera, usable or not, with why not.</summary>
        public static IReadOnlyList<CameraStatus> ScanCameras()
        {
            Status.Check(NativeMethods.depz_scan_cameras(Context(), out var list));
            using (list) return CameraStatus.ListOf(list);
        }

        /// <summary>The attached camera with this serial (letter case ignored); null: the first
        /// usable one. None: DepzException(camera_not_found).</summary>
        public static unsafe CameraInfo FindCamera(string? serial = null)
        {
            var s = Utf8.Bytes(serial);
            depz_camera_handle cam;
            fixed (byte* ps = s) Status.Check(NativeMethods.depz_find_camera(Context(), ps, out cam));
            return new CameraInfo(cam);
        }

        /// <summary>The native context of the settings in force (one per Settings record).</summary>
        internal static unsafe depz_context_handle Context()
        {
            lock (Lock)
            {
                var s = _current;
                if (_made is { } m && ReferenceEquals(m.Settings, s)) return m.Ctx;
                depz_config_t cfg;
                NativeMethods.depz_config_init(&cfg);
                var cache = Utf8.Bytes(s.CacheDir);
                var web = Utf8.Bytes(s.CalibrationWeb);
                depz_context_handle ctx;
                var sink = s.Log == null ? null : new LogSink(s.Log);
                fixed (byte* pc = cache)
                fixed (byte* pw = web)
                {
                    cfg.cache_dir = pc;
                    cfg.calibration_web = pw;
                    cfg.log_level = (int)s.LogLevel;
                    if (sink != null)
                    {
                        cfg.log = LogSink.Trampoline;
                        cfg.log_user = (void*)sink.Id;
                    }
                    cfg.correction_store = s.CorrectionStore ? NativeMethods.DEPZ_SWITCH_ON : NativeMethods.DEPZ_SWITCH_OFF;
                    cfg.recalibration = s.Recalibration == null
                        ? NativeMethods.DEPZ_RECAL_AUTO
                        : RecalibrationConfig.NativeMode(s.Recalibration.Value);
                    cfg.recalibration_held_terms = (uint)s.RecalibrationHeldTerms;
                    try { Status.Check(NativeMethods.depz_context_create(&cfg, out ctx)); }
                    catch { sink?.Dispose(); throw; }
                }
                if (sink != null) sink.Attach(ctx);
                _made = (s, ctx);   // the previous context stays alive while what uses it does
                return ctx;
            }
        }
    }

    public sealed partial record Settings
    {
        internal static Settings FromEnvSafe()
        {
            try { return FromEnv(); }
            catch (DllNotFoundException) { return new Settings(); }
            catch (EntryPointNotFoundException) { return new Settings(); }
        }
    }
}
