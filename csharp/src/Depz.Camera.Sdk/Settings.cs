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

    /// <summary>How the SDK reaches cameras on Linux (Python: Settings.linux_backend, a string of
    /// LINUX_BACKENDS; DEPZ_LINUX_BACKEND); other systems ignore it.</summary>
    public enum LinuxBackend
    {
        /// <summary>"v4l2": the uvcvideo driver's video nodes.</summary>
        V4l2 = NativeMethods.DEPZ_LINUX_BACKEND_V4L2,
        /// <summary>"usbfs": the USB device itself (/dev/bus/usb) with the SDK's own UVC code; read
        /// only: nothing is written into a camera, no stored correction.</summary>
        Usbfs = NativeMethods.DEPZ_LINUX_BACKEND_USBFS,
    }

    /// <summary>Everything the SDK would otherwise take from its environment
    /// (contracts/settings.json). Python: Settings. A source or pipeline made now uses the
    /// settings in force now (<see cref="DepzSdk.Configure"/>); one made earlier keeps its own.</summary>
    public sealed partial record Settings
    {
        /// <summary>The calibration website's default address.</summary>
        public const string DefaultCalibrationWebUrl = "https://depz.ai";

        /// <summary>Root folder of the models and the engines' caches; null: the platform's cache folder.</summary>
        public string? CacheDir { get; init; }

        /// <summary>Root folder of what this device keeps of the cameras: calibrations
        /// (calibrations/) and corrections (corrections/), which may exist nowhere else. Emptying the
        /// cache folder does not delete it; null: the platform's data folder. A Unity app on Android gives Application.persistentDataPath.</summary>
        public string? DataDir { get; init; }

        /// <summary>Use the calibration website: read a camera's calibration and correction there
        /// when the camera itself does not give them, and send it a copy of a new correction.
        /// false: nothing is read from it or sent to it (DEPZ_CALIBRATION_WEB).</summary>
        public bool CalibrationWeb { get; init; } = true;

        /// <summary>Address of the calibration website, http or https; empty or no such address is
        /// refused with invalid_argument, also while the website is off
        /// (DEPZ_CALIBRATION_WEB_URL).</summary>
        public string CalibrationWebUrl { get; init; } = DefaultCalibrationWebUrl;

        /// <summary>Seconds one request to the website may take, all of it: name lookup,
        /// connection, answer; also what one look at the attached cameras waits for the website in
        /// all. Above 0 (DEPZ_CALIBRATION_WEB_TIMEOUT_S).</summary>
        public double CalibrationWebTimeoutS { get; init; } = 2.0;

        /// <summary>Keep a calibration that came from the camera's first pictures or the website on
        /// this device (data folder, calibrations/) and read it there while the camera's name says
        /// it is the same one (DEPZ_CALIBRATION_CACHE).</summary>
        public bool CalibrationCache { get; init; } = true;

        /// <summary>Keep the camera's correction on this device too (data folder,
        /// corrections/) and read it there when the camera holds none (DEPZ_CORRECTION_LOCAL_COPY).</summary>
        public bool CorrectionLocalCopy { get; init; } = true;

        /// <summary>Read and write the calibration correction in the camera.</summary>
        public bool CorrectionStore { get; init; } = true;

        /// <summary>The recalibration mode of a pipeline given no RecalibrationConfig; null:
        /// continuous for a live camera, off for a recording.</summary>
        public RecalibrationMode? Recalibration { get; init; }

        /// <summary>The terms auto-recalibration of such a pipeline may not change.</summary>
        public CorrectionTerms RecalibrationHeldTerms { get; init; } = CorrectionTerms.None;

        /// <summary>How cameras are reached on Linux (DEPZ_LINUX_BACKEND); other systems ignore it.</summary>
        public LinuxBackend LinuxBackend { get; init; } = LinuxBackend.V4l2;

        /// <summary>Time a live camera's frames by its own clock (FrameTiming.TimeSource "device_clock"); false:
        /// every frame by its arrival, with a larger uncertainty; null: on on Linux; on Windows and macOS, where the
        /// clock is read by command, on by default for some camera families only: on macOS for the Clarity (docs/guide.md) (DEPZ_CAMERA_CLOCK).</summary>
        public bool? CameraClock { get; init; }

        /// <summary>How the SDK's own progress line is shown (DEPZ_PROGRESS).</summary>
        public ProgressMode Progress { get; init; } = ProgressMode.Auto;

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
                DataDir = cfg.data_dir == null ? null : Utf8.Read(cfg.data_dir),
                CalibrationWeb = cfg.calibration_web != NativeMethods.DEPZ_SWITCH_OFF,
                CalibrationWebUrl = cfg.calibration_web_url == null ? DefaultCalibrationWebUrl : Utf8.Read(cfg.calibration_web_url),
                CalibrationWebTimeoutS = cfg.calibration_web_timeout_s,
                CalibrationCache = cfg.calibration_cache != NativeMethods.DEPZ_SWITCH_OFF,
                CorrectionLocalCopy = cfg.correction_local_copy != NativeMethods.DEPZ_SWITCH_OFF,
                CorrectionStore = cfg.correction_store != NativeMethods.DEPZ_SWITCH_OFF,
                Recalibration = RecalibrationConfig.ModeOf(cfg.recalibration),
                RecalibrationHeldTerms = (CorrectionTerms)cfg.recalibration_held_terms,
                LinuxBackend = cfg.linux_backend == NativeMethods.DEPZ_LINUX_BACKEND_USBFS ? LinuxBackend.Usbfs : LinuxBackend.V4l2,
                CameraClock = cfg.camera_clock == NativeMethods.DEPZ_SWITCH_DEFAULT
                    ? (bool?)null : cfg.camera_clock == NativeMethods.DEPZ_SWITCH_ON,
                Progress = (ProgressMode)cfg.progress,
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
        private static Settings? _current;   // null: the environment's, read at the first use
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

        /// <summary>The name of the host clock frame times are on (Python: timing.HOST_CLOCK_DOMAIN;
        /// FrameTiming.ClockDomain): contracts/camera-timing/timing.json host_clock for this platform,
        /// "linux_monotonic", "windows_qpc" or "macos_mach".</summary>
        public static string HostClockDomain =>
            System.Runtime.InteropServices.RuntimeInformation.IsOSPlatform(System.Runtime.InteropServices.OSPlatform.Windows) ? "windows_qpc"
            : System.Runtime.InteropServices.RuntimeInformation.IsOSPlatform(System.Runtime.InteropServices.OSPlatform.OSX) ? "macos_mach"
            : "linux_monotonic";

        /// <summary>Automatic exposure for the cleanest picture, the defaults: exposure first, as long as
        /// the frame allows, then gain. For <c>pipeline.Controls(ControlScope.Camera).SetMany</c> or a
        /// camera source's initialControls (Python: EXPOSURE_LOW_NOISE).</summary>
        public static IReadOnlyDictionary<string, double> ExposureLowNoise { get; } = ExposureSet(0, 0);

        /// <summary>Automatic exposure for motion (SLAM, robots, a camera in the hand): gain first, and no
        /// exposure longer than one half period of the mains. It only sets these values: change any of
        /// them afterwards. Where the camera runs its own automatic, SetMany returns the limits' names
        /// as not applied (Python: EXPOSURE_LOW_BLUR).</summary>
        public static IReadOnlyDictionary<string, double> ExposureLowBlur { get; } = ExposureSet(10, 1);

        /// <summary>Automatic exposure for dark rooms and a camera that stands still: as
        /// <see cref="ExposureLowNoise"/>, with the longest exposure the camera has, longer than a frame:
        /// in the dark fewer frames per second (Python: EXPOSURE_LOW_LIGHT).</summary>
        public static IReadOnlyDictionary<string, double> ExposureLowLight { get; } = ExposureSet(80, 0);

        private static IReadOnlyDictionary<string, double> ExposureSet(double maxMs, double priority) =>
            new System.Collections.ObjectModel.ReadOnlyDictionary<string, double>(new Dictionary<string, double>
            {
                ["auto_exposure"] = 3, ["exposure_min_ms"] = 0, ["exposure_max_ms"] = maxMs, ["gain_min"] = 0,
                ["gain_max"] = 95, ["exposure_priority"] = priority,
            });

        /// <summary>Facts about this computer, read at the time of the call (Python: system_info).
        /// listCameras: also the DEPZ cameras the system lists (<see cref="ListCameras"/>; nothing is
        /// opened); false (the default): <see cref="SystemInfo.Cameras"/> null.</summary>
        public static unsafe SystemInfo GetSystemInfo(bool listCameras = false)
        {
            depz_board_info_t b;
            b.struct_size = (uint)sizeof(depz_board_info_t);
            Status.Check(NativeMethods.depz_board_info(&b));
            var board = Utf8.Read(b.board, 24);
            IReadOnlyList<AttachedCamera>? cameras = null;
            if (listCameras)
            {
                try { cameras = ListCameras(); }
                catch (DepzException) { cameras = null; }   // the list cannot be read: None, as the reference
            }
            return new SystemInfo(OsName(), Environment.OSVersion.Version.ToString(), MachineName(),
                board.Length > 0 ? board : null,
                b.recalibration_profile == NativeMethods.DEPZ_PROFILE_LIGHT ? RecalibrationProfile.Light : RecalibrationProfile.Normal,
                cameras);
        }

        private static string OsName()
        {
            if (System.Runtime.InteropServices.RuntimeInformation.IsOSPlatform(System.Runtime.InteropServices.OSPlatform.Windows)) return "windows";
            if (System.Runtime.InteropServices.RuntimeInformation.IsOSPlatform(System.Runtime.InteropServices.OSPlatform.OSX)) return "macos";
            if (System.Runtime.InteropServices.RuntimeInformation.IsOSPlatform(System.Runtime.InteropServices.OSPlatform.Linux)) return "linux";
            return System.Runtime.InteropServices.RuntimeInformation.OSDescription.Split(' ')[0].ToLowerInvariant();
        }

        // Python's platform.machine(): the system's own word ("x86_64" / "aarch64" on Linux,
        // "AMD64" / "ARM64" on Windows, "x86_64" / "arm64" on macOS)
        private static string MachineName()
        {
            var a = System.Runtime.InteropServices.RuntimeInformation.OSArchitecture;
            var x64 = a == System.Runtime.InteropServices.Architecture.X64;
            var arm64 = a == System.Runtime.InteropServices.Architecture.Arm64;
            switch (OsName())
            {
                case "windows": return x64 ? "AMD64" : arm64 ? "ARM64" : a.ToString().ToUpperInvariant();
                case "macos": return x64 ? "x86_64" : arm64 ? "arm64" : a.ToString().ToLowerInvariant();
                default: return x64 ? "x86_64" : arm64 ? "aarch64" : a.ToString().ToLowerInvariant();
            }
        }

        /// <summary>Puts the settings in force for what is made from now on. A value the SDK refuses
        /// (an empty <see cref="Settings.CalibrationWebUrl"/>, a time that is not above 0):
        /// DepzException (invalid_argument), and the settings before stay.</summary>
        public static void Configure(Settings settings)
        {
            if (settings == null) throw new ArgumentNullException(nameof(settings));
            try { Create(settings, null).Dispose(); }
            catch (Exception e) when (Settings.NotLoaded(e)) { }   // the first call that needs the library says it
            lock (Lock) _current = settings;
        }

        /// <summary>The settings in force: Configure's, else the environment's, read once at the first
        /// use. A DEPZ_* variable of a value it cannot have: DepzException (invalid_argument), at each
        /// use until Configure or the variable is right.</summary>
        public static Settings CurrentSettings
        {
            get { lock (Lock) return _current ??= Settings.FromEnvSafe(); }
        }

        /// <summary>The SDK's cache root in force, an absolute path (models under models/, the
        /// engines' caches): the settings' cache folder, else the platform's per-user cache. Not
        /// created here: whoever writes into it creates it. Python: get_cache_dir().</summary>
        public static unsafe string GetCacheDir()
        {
            var ctx = Context();
            return Status.Text((buf, cap, needed) => NativeMethods.depz_context_cache_dir(ctx, buf, cap, needed));
        }

        /// <summary>Every attached DEPZ camera, usable or not, with why not. web: true (the
        /// default): each calibration also from the web when the settings allow it
        /// (<see cref="Settings.CalibrationWeb"/>); false: no network at all for this call, the
        /// calibration from the camera alone. Python: scan_cameras(web=...).</summary>
        public static unsafe IReadOnlyList<CameraStatus> ScanCameras(bool web = true)
        {
            var o = ScanOptions(web);
            var ctx = Context();
            Status.Check(NativeMethods.depz_scan_cameras_with_options(ctx, &o, out var list));
            using (list) return CameraStatus.ListOf(list, ctx);
        }

        /// <summary>The attached DEPZ cameras as the system lists them, found WITHOUT opening or
        /// reading any (no flash, no web): enumeration and USB descriptors alone; whether the SDK
        /// can use one is <see cref="ScanCameras"/>'s answer. A system the library cannot list yet
        /// gives an empty list. Python: system_info(list_cameras=True).cameras.</summary>
        public static unsafe IReadOnlyList<AttachedCamera> ListCameras()
        {
            Status.Check(NativeMethods.depz_list_cameras(Context(), out var list));
            using (list)
            {
                nuint n;
                Status.Check(NativeMethods.depz_attached_list_count(list, &n));
                var r = new List<AttachedCamera>((int)n);
                for (nuint i = 0; i < n; i++)
                {
                    depz_attached_camera_t a;
                    a.struct_size = (uint)sizeof(depz_attached_camera_t);
                    Status.Check(NativeMethods.depz_attached_list_at(list, i, &a));
                    r.Add(new AttachedCamera(Utf8.Read(a.name, 384), Utf8.Read(a.serial, 64), Utf8.Read(a.device, 384),
                        a.accessible < 0 ? null : a.accessible != 0));
                }
                return r;
            }
        }

        /// <summary>The attached camera with this serial (letter case ignored); null: the first
        /// usable one. None: DepzException(camera_not_found). web: as <see cref="ScanCameras"/>.
        /// Python: find_camera(serial, web=...).</summary>
        public static unsafe CameraInfo FindCamera(string? serial = null, bool web = true)
        {
            var s = Utf8.Bytes(serial);
            var o = ScanOptions(web);
            depz_camera_handle cam;
            var ctx = Context();
            fixed (byte* ps = s) Status.Check(NativeMethods.depz_find_camera_with_options(ctx, ps, &o, out cam));
            return new CameraInfo(cam, ctx);
        }

        /// <summary>The calibration of the attached camera with this serial (null: the first usable one),
        /// without starting a pipeline. corrected (the default): the base calibration with the camera's
        /// stored correction in force - what a pipeline started on the camera rectifies with before its
        /// first measurement; a camera with no stored correction is no error: the base calibration.
        /// corrected false: the base calibration. Only reads. Throws what <see cref="FindCamera"/>
        /// throws. Python: camera_calibration(serial, corrected).</summary>
        public static Calibration CameraCalibration(string? serial = null, bool corrected = true)
        {
            using var cam = FindCamera(serial);
            if (!corrected) return cam.BaseCalibration;
            Status.Check(NativeMethods.depz_camera_corrected_calibration(cam.Handle, out var cal));
            return new Calibration(cal);
        }

        /// <summary>The correction stored for the attached camera with this serial (null: the first
        /// usable one), without a pipeline: the one a started pipeline puts in force (radians), or null
        /// when there is none - controls never written, a stored zero (what <see cref="ClearCorrection"/>
        /// stores), no valid correction for this base in the camera nor on the web, one too large to be
        /// real; also a mono camera, a lens model without recalibration, a camera read through usbfs, the
        /// correction store off. Only reads. Python: stored_correction(serial).</summary>
        public static unsafe Correction? StoredCorrection(string? serial = null)
        {
            using var cam = FindCamera(serial);
            int stored;
            double* t = stackalloc double[4];
            Status.Check(NativeMethods.depz_camera_stored_correction(cam.Handle, &stored, t));
            return stored == 0 ? null : new Correction(t[0], t[1], t[2], t[3]);
        }

        /// <summary>Erases the correction stored for the attached camera with this serial (null: the
        /// first usable one), without a pipeline: "no correction" stored exactly as a reset stores it (the
        /// camera's storage controls during a short stream of its own, and its web copy). Throws
        /// camera_busy, unavailable (Details reason "mono", "lens_model", "no_store", "no_place"),
        /// io_error, and what <see cref="FindCamera"/> throws. Python: clear_correction(serial).</summary>
        public static void ClearCorrection(string? serial = null)
        {
            using var cam = FindCamera(serial);
            Status.Check(NativeMethods.depz_camera_clear_correction(cam.Handle));
        }

                private static unsafe depz_scan_options_t ScanOptions(bool web)
        {
            depz_scan_options_t o;
            NativeMethods.depz_scan_options_init(&o);
            o.web = web ? 1 : 0;
            return o;
        }

        /// <summary>The capture modes a camera family offers, without a camera attached: what
        /// <see cref="CameraInfo.Modes"/> has for a camera of that family ("varius", "minima",
        /// "clarity", "odin", "odin_mini"); empty for an unknown family. Python: camera_family_modes.</summary>
        public static unsafe IReadOnlyList<CaptureMode> CameraFamilyModes(string cameraFamily)
        {
            var f = Utf8.Bytes(cameraFamily ?? throw new ArgumentNullException(nameof(cameraFamily)));
            fixed (byte* pf = f)
            {
                nuint n;
                Status.Check(NativeMethods.depz_camera_family_modes_count(pf, &n));
                var list = new List<CaptureMode>((int)n);
                for (nuint i = 0; i < n; i++)
                {
                    depz_mode_t m;
                    m.struct_size = (uint)sizeof(depz_mode_t);
                    Status.Check(NativeMethods.depz_camera_family_mode_at(pf, i, &m));
                    list.Add(CaptureMode.Of(m));
                }
                return list;
            }
        }

        /// <summary>A camera family's capture mode by its slug ("640x360@30/MJPG/stereo"). A mode the
        /// firmware advertises that the SDK does not offer (a crop, or squeezed unevenly):
        /// DepzException(ModeNotOffered); a slug the family has no mode of, or a family there is none
        /// of: DepzException(NotFound). Python: spec_by_camera_family(family).get_mode(slug).</summary>
        public static unsafe CaptureMode CameraFamilyMode(string cameraFamily, string slug)
        {
            var f = Utf8.Bytes(cameraFamily ?? throw new ArgumentNullException(nameof(cameraFamily)));
            var sl = Utf8.Bytes(slug ?? throw new ArgumentNullException(nameof(slug)));
            depz_mode_t m;
            m.struct_size = (uint)sizeof(depz_mode_t);
            fixed (byte* pf = f)
            fixed (byte* ps = sl)
                Status.Check(NativeMethods.depz_camera_family_mode(pf, ps, &m));
            return CaptureMode.Of(m);
        }

        /// <summary>The controls of a camera family on this host (names, ranges, defaults, automatic
        /// switches; <see cref="Control.HasValue"/> false): what a camera of that family has, without
        /// one attached; empty for an unknown family. Python: camera_family_controls.</summary>
        public static unsafe IReadOnlyList<Control> CameraFamilyControls(string cameraFamily)
        {
            var f = Utf8.Bytes(cameraFamily ?? throw new ArgumentNullException(nameof(cameraFamily)));
            fixed (byte* pf = f)
            {
                nuint n;
                Status.Check(NativeMethods.depz_camera_family_controls_count(pf, &n));
                var list = new List<Control>((int)n);
                for (nuint i = 0; i < n; i++)
                {
                    depz_control_t c;
                    c.struct_size = (uint)sizeof(depz_control_t);
                    Status.Check(NativeMethods.depz_camera_family_control_at(pf, i, &c));
                    var members = new List<EnumMember>(Math.Max(c.enum_count, 0));
                    for (var k = 0; k < c.enum_count; k++)
                    {
                        depz_enum_member_t e;
                        e.struct_size = (uint)sizeof(depz_enum_member_t);
                        Status.Check(NativeMethods.depz_camera_family_control_enum_member(pf, c.name, (nuint)k, &e));
                        members.Add(new EnumMember(e.value, c.is_text != 0 ? Utf8.Read(e.value_text, 48) : null, Utf8.Read(e.label, 64)));
                    }
                    list.Add(Control.Of(c, members));
                }
                return list;
            }
        }

        /// <summary>The program's progress function: told what DownloadModel, BuildInference, PrepareModel,
        /// InstallEngines and Pipeline.Start do when the call has no function of its own, and of a pipeline's wait for its
        /// first picture (ProgressStep.Picture, in Pipeline.Get, Frames and WaitPhoto). It runs on the thread of the
        /// call (a window: <see cref="DepzProgress.On"/>). Return false to cancel: the call throws
        /// DepzException(Aborted) (a pipeline whose first picture was awaited runs on); what it throws, the call
        /// throws, but not at a step's last event (<see cref="ProgressCallback"/>). Kept across a later
        /// <see cref="Configure"/>, in force for everything made before too; a call that runs meanwhile tells the new one
        /// from its next event on (one that began with the SDK's own line keeps the line). null, as at the start: the SDK's own line, shown only
        /// where standard error is a terminal and a step takes longer than a second (never in Unity). null is not silence: that
        /// is Settings.Progress = ProgressMode.Off, or DEPZ_PROGRESS=off.</summary>
        public static void SetProgress(ProgressCallback? progress)
        {
            lock (Lock)
            {
                Sdk.Progress.Program = progress;
                foreach (var (made, settings) in Contexts)
                    if (made.TryGetTarget(out var ctx)) Sdk.Progress.Listen(ctx, settings);
            }
        }

        /// <summary>Every native context something still holds: a source and its pipeline keep theirs after a
        /// Configure.</summary>
        private static readonly List<(WeakReference<depz_context_handle> Ctx, Settings Settings)> Contexts =
            new List<(WeakReference<depz_context_handle>, Settings)>();

        /// <summary>The native context of the settings in force (one per Settings record).</summary>
        internal static depz_context_handle Context() => Context(CurrentSettings);

        /// <summary>The native context of s, the settings in force where the object that asks was made.</summary>
        internal static depz_context_handle Context(Settings s)
        {
            lock (Lock)
            {
                if (_made is { } m && ReferenceEquals(m.Settings, s)) return m.Ctx;
                var sink = s.Log == null ? null : new LogSink(s.Log);
                depz_context_handle ctx;
                try { ctx = Create(s, sink); }
                catch { sink?.Dispose(); throw; }
                if (sink != null) sink.Attach(ctx);
                Progress.Listen(ctx, s);
                Contexts.RemoveAll(c => !c.Ctx.TryGetTarget(out _));
                Contexts.Add((new WeakReference<depz_context_handle>(ctx), s));
                if (ReferenceEquals(s, _current)) _made = (s, ctx);   // the previous context stays alive while what uses it does
                return ctx;
            }
        }

        private static unsafe depz_context_handle Create(Settings s, LogSink? sink)
        {
            static int Switch(bool on) => on ? NativeMethods.DEPZ_SWITCH_ON : NativeMethods.DEPZ_SWITCH_OFF;
            depz_config_t cfg;
            NativeMethods.depz_config_init(&cfg);
            var cache = Utf8.Bytes(s.CacheDir);
            var data = Utf8.Bytes(s.DataDir);
            var url = Utf8.Bytes(s.CalibrationWebUrl);
            fixed (byte* pc = cache)
            fixed (byte* pd = data)
            fixed (byte* pu = url)
            {
                cfg.cache_dir = pc;
                cfg.data_dir = pd;
                cfg.calibration_web = Switch(s.CalibrationWeb);
                cfg.calibration_web_url = pu;
                cfg.calibration_web_timeout_s = s.CalibrationWebTimeoutS;
                cfg.calibration_cache = Switch(s.CalibrationCache);
                cfg.correction_local_copy = Switch(s.CorrectionLocalCopy);
                cfg.log_level = (int)s.LogLevel;
                cfg.progress = (int)s.Progress;
                if (sink != null)
                {
                    cfg.log = LogSink.Trampoline;
                    cfg.log_user = (void*)sink.Id;
                }
                cfg.correction_store = Switch(s.CorrectionStore);
                cfg.recalibration = s.Recalibration == null
                    ? NativeMethods.DEPZ_RECAL_AUTO
                    : RecalibrationConfig.NativeMode(s.Recalibration.Value);
                cfg.recalibration_held_terms = (uint)s.RecalibrationHeldTerms;
                cfg.linux_backend = (int)s.LinuxBackend;
                cfg.camera_clock = s.CameraClock == null ? NativeMethods.DEPZ_SWITCH_DEFAULT : Switch(s.CameraClock.Value);
                Status.Check(NativeMethods.depz_context_create(&cfg, out var ctx));
                return ctx;
            }
        }
    }

    public sealed partial record Settings
    {
        internal static Settings FromEnvSafe()
        {
            try { return FromEnv(); }
            catch (Exception e) when (NotLoaded(e)) { return new Settings(); }   // the next call says it
        }

        /// <summary>Whether e says that the native library is not there (NativeLoader.LoadFailure).</summary>
        internal static bool NotLoaded(Exception e) =>
            e is DllNotFoundException || e is EntryPointNotFoundException
            || (e is DepzException d && d.Code == ErrorCode.Unavailable && d.Details.TryGetValue("reason", out var r)
                && r as string == "native_load_failed");
    }
}
