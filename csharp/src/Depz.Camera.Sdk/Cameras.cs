// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>What an attached camera can be used for.</summary>
    public enum CameraState
    {
        /// <summary>The SDK opens it.</summary>
        Usable = NativeMethods.DEPZ_CAMERA_USABLE,
        /// <summary>Old firmware: usable after an update.</summary>
        NeedsUpdate = NativeMethods.DEPZ_CAMERA_NEEDS_UPDATE,
        /// <summary>No update helps; the code says why.</summary>
        Unusable = NativeMethods.DEPZ_CAMERA_UNUSABLE,
        /// <summary>Another program writes it now (its write lock is held): nothing of it was read; look again later.</summary>
        Busy = NativeMethods.DEPZ_CAMERA_BUSY,
    }

    /// <summary>A DEPZ camera the system lists (<see cref="DepzSdk.ListCameras"/>), found without
    /// opening it. Name and Serial as its USB descriptor gives them ("" none); Device: the system's
    /// name of its capture device, for people; Accessible: Linux: this user may open it, null where
    /// the system does not tell without opening (Python: AttachedCamera).</summary>
    public sealed record AttachedCamera(string Name, string Serial, string Device, bool? Accessible)
    {
        /// <summary>The program handed this camera over (<see cref="DepzSdk.AddUsbDevice"/>); false: the
        /// system lists it (Python: app_provided).</summary>
        public bool AppProvided { get; init; }

        internal static unsafe AttachedCamera Of(in depz_attached_camera_t c)
        {
            fixed (depz_attached_camera_t* a = &c)
                return new AttachedCamera(Utf8.Read(a->name, 384), Utf8.Read(a->serial, 64), Utf8.Read(a->device, 384),
                    a->accessible < 0 ? null : a->accessible != 0) { AppProvided = a->app_provided == 1 };
        }
    }

    /// <summary>Facts about this computer (<see cref="DepzSdk.GetSystemInfo"/>), read at the time of
    /// the call (Python: SystemInfo). Os: "linux", "windows", "macos". OsRelease: the system's release
    /// as it reports it (Environment.OSVersion). Machine: the processor architecture in the system's
    /// own word ("x86_64", "aarch64", "AMD64", "arm64"). Board: the single-board computer of
    /// contracts/boards.json this is ("rpi4", "rk3588", "jetson"), null on any other.
    /// RecalibrationProfile: the profile this computer runs by default (light on a Raspberry Pi 4).
    /// Cameras: the DEPZ cameras the system lists (nothing opened); null when not asked or when the
    /// list cannot be read.</summary>
    public sealed record SystemInfo(string Os, string OsRelease, string Machine, string? Board,
        RecalibrationProfile RecalibrationProfile, IReadOnlyList<AttachedCamera>? Cameras = null);

    /// <summary>One attached camera and what it can be used for (Python: CameraStatus).</summary>
    public sealed class CameraStatus
    {
        internal CameraStatus(string serial, string name, CameraState state, ErrorCode? code, CameraInfo? camera)
        {
            Serial = serial;
            Name = name;
            State = state;
            Code = code;
            Camera = camera;
        }

        /// <summary>"" for a unit that shows none.</summary>
        public string Serial { get; }

        /// <summary>"DEPZ Varius"; "" when it names none.</summary>
        public string Name { get; }

        /// <summary>Usable, needs an update, or unusable.</summary>
        public CameraState State { get; }

        /// <summary>null for a usable camera, else why not.</summary>
        public ErrorCode? Code { get; }

        /// <summary>The code's meaning; "" for a usable camera.</summary>
        public string Message => Code?.Meaning() ?? "";

        /// <summary>The resolved camera of a usable entry; null otherwise.</summary>
        public CameraInfo? Camera { get; }

        internal static unsafe IReadOnlyList<CameraStatus> ListOf(depz_camera_list_handle list, depz_context_handle ctx)
        {
            nuint n;
            Status.Check(NativeMethods.depz_camera_list_count(list, &n));
            var result = new List<CameraStatus>((int)n);
            for (nuint i = 0; i < n; i++)
            {
                depz_camera_status_t st;
                st.struct_size = (uint)sizeof(depz_camera_status_t);
                Status.Check(NativeMethods.depz_camera_list_status(list, i, &st));
                CameraInfo? cam = null;
                if (st.code == NativeMethods.DEPZ_OK &&
                    NativeMethods.depz_camera_list_camera(list, i, out var h) == NativeMethods.DEPZ_OK)
                    cam = new CameraInfo(h, ctx);
                result.Add(new CameraStatus(Utf8.Read(st.serial, 64), Utf8.Read(st.name, 384), (CameraState)st.state,
                    st.code == NativeMethods.DEPZ_OK ? (ErrorCode?)null : (ErrorCode)st.code, cam));
            }
            return result;
        }
    }

    /// <summary>Which part of the sensor's picture one eye of a capture mode shows, and at what
    /// scale (Python: ModeGeometry). The sensor's picture is the eye image the camera's calibration
    /// is for; the eye's pixel (x, y) shows the sensor's point (CropX + (x + 0.5) * ScaleX - 0.5,
    /// CropY + (y + 0.5) * ScaleY - 0.5). A mode the SDK offers has ScaleX == ScaleY and no crop.</summary>
    public sealed record ModeGeometry(double ScaleX, double ScaleY, double CropX = 0, double CropY = 0, string Eye = "",
        string Kind = "native");

    /// <summary>One capture mode the SDK offers (Python: CaptureMode).</summary>
    public sealed record CaptureMode(string Slug, int Width, int Height, int EyeW, int EyeH, double Fps,
        string Fourcc, bool Stereo, bool IsDefault)
    {
        /// <summary>A mode of one eye.</summary>
        public bool Mono => !Stereo;

        /// <summary>The mode's geometry on the sensor's picture (Python: geometry).</summary>
        public ModeGeometry Geometry { get; init; } = new ModeGeometry(1, 1);

        internal static unsafe CaptureMode Of(in depz_mode_t m)
        {
            var c = m;
            return new CaptureMode(Utf8.Read(c.slug, 48), c.width, c.height, c.eye_width, c.eye_height, c.fps,
                Utf8.Read(c.fourcc, 8), c.stereo != 0, c.is_default != 0)
            {
                Geometry = new ModeGeometry(c.scale_x, c.scale_y, c.crop_x, c.crop_y, Utf8.Read(c.eye, 8), Utf8.Read(c.kind, 24)),
            };
        }
    }

    /// <summary>The lens model of a calibration (contracts/calibration/lens_models.json; Python:
    /// LensModel). Its word: <see cref="LensModelExtensions.Value"/>.</summary>
    public enum LensModel
    {
        /// <summary>"opencv5": OpenCV's pinhole model, 5 distortion terms.</summary>
        Opencv5,
        /// <summary>"opencv8": OpenCV's rational model, 8 distortion terms.</summary>
        Opencv8,
        /// <summary>"kb4": Kannala-Brandt, a fisheye (wide-angle).</summary>
        Kb4,
        /// <summary>"eucm": the enhanced unified camera model (wide-angle).</summary>
        Eucm,
        /// <summary>"splined": a splined model (wide-angle).</summary>
        Splined,
    }

    /// <summary>The words of <see cref="LensModel"/>.</summary>
    public static class LensModelExtensions
    {
        /// <summary>The contract's word: "opencv5", "opencv8", "kb4", "eucm", "splined" (Python: value).</summary>
        public static string Value(this LensModel m) => m.ToString().ToLowerInvariant();

        internal static LensModel Of(string word) => word switch
        {
            "opencv5" => LensModel.Opencv5,
            "opencv8" => LensModel.Opencv8,
            "kb4" => LensModel.Kb4,
            "eucm" => LensModel.Eucm,
            "splined" => LensModel.Splined,
            _ => throw new DepzException(ErrorCode.Internal, $"a lens model the binding does not know: {word}",
                new Dictionary<string, object?> { ["lens_model"] = word }),
        };
    }

    /// <summary>Where a camera's calibration was read from (Python: CalibrationSource).</summary>
    public enum CalibrationSource
    {
        /// <summary>The word in the camera's USB name (schemes 5 and 8).</summary>
        Name = NativeMethods.DEPZ_CALIBRATION_SOURCE_NAME,
        /// <summary>The camera's flash record (schemes 51, 81, 30, ...).</summary>
        Flash = NativeMethods.DEPZ_CALIBRATION_SOURCE_FLASH,
        /// <summary>The web copy, by serial and calibration number.</summary>
        Web = NativeMethods.DEPZ_CALIBRATION_SOURCE_WEB,
        /// <summary>The camera's first pictures (a Varius from firmware 8 on, a Varius V from 7 on, a Clarity from 2 on, a Minima from 5 on).</summary>
        Frames = NativeMethods.DEPZ_CALIBRATION_SOURCE_FRAMES,
        /// <summary>This computer's copy of a calibration the first pictures or the web gave before
        /// (<see cref="Settings.CalibrationCache"/>).</summary>
        Cache = NativeMethods.DEPZ_CALIBRATION_SOURCE_CACHE,
    }

    /// <summary>A resolved camera: identity, capture modes, calibration. Holds no device
    /// open (Python: CameraInfo).</summary>
    public sealed class CameraInfo : IDisposable
    {
        internal readonly depz_camera_handle Handle;
        /// <summary>The context it was found in, which its source runs in.</summary>
        internal readonly depz_context_handle Ctx;
        private readonly depz_camera_info_t _info;
        private IReadOnlyList<CaptureMode>? _modes;

        internal unsafe CameraInfo(depz_camera_handle h, depz_context_handle ctx)
        {
            Handle = h;
            Ctx = ctx;
            depz_camera_info_t info;
            info.struct_size = (uint)sizeof(depz_camera_info_t);
            Status.Check(NativeMethods.depz_camera_info(h, &info));
            _info = info;
        }

        /// <summary>The camera's serial.</summary>
        public unsafe string Serial { get { var i = _info; return Utf8.Read(i.serial, 64); } }

        /// <summary>"DEPZ Varius".</summary>
        public unsafe string Name { get { var i = _info; return Utf8.Read(i.name, 384); } }

        /// <summary>"varius", "minima", "clarity", "odin", "odin_mini".</summary>
        public unsafe string CameraFamily { get { var i = _info; return Utf8.Read(i.camera_family, 16); } }

        /// <summary>The turn of the left and of the right eye (degrees, + counter-clockwise; 0, 90
        /// or -90): not (0, 0) for a Varius V, whose eyes the SDK turns; by the camera's model and its
        /// firmware (Python: eye_rotations_deg).</summary>
        public unsafe (int Left, int Right) EyeRotationsDeg
        {
            get { var i = _info; return (i.eye_rotations_deg[0], i.eye_rotations_deg[1]); }
        }

        /// <summary>The camera sends its left eye in the right half of the frame and its right eye
        /// in the left half (the Ultra Short Varius V); the SDK puts them back (Python:
        /// eyes_swapped).</summary>
        public bool EyesSwapped => _info.eyes_swapped != 0;

        /// <summary>Two eyes.</summary>
        public bool IsStereo => _info.is_stereo != 0;

        /// <summary>F of the camera's name "&lt;serial&gt;-&lt;F&gt;-&lt;N&gt;-&lt;V&gt;" (Python: firmware); null: not
        /// known (a build without the calibration part).</summary>
        public int? Firmware => _info.has_firmware != 0 ? _info.firmware : null;

        /// <summary>N, the number of the calibration the camera carries: 1 the factory's, then
        /// counting up (Python: calibration_number); null: not known.</summary>
        public int? CalibrationNumber => _info.has_calibration_number != 0 ? _info.calibration_number : null;

        /// <summary>V, the scheme of the stored calibration: 5, 8, 51, 81, ... (Python:
        /// calibration_scheme); null: not known.</summary>
        public int? CalibrationScheme => _info.has_calibration_scheme != 0 ? _info.calibration_scheme : null;

        /// <summary>The stored calibration's CRC, 4 hexadecimal digits in lower case (Python:
        /// calibration_crc); null: none.</summary>
        public unsafe string? CalibrationCrc { get { var i = _info; var s = Utf8.Read(i.calibration_crc, 8); return s.Length > 0 ? s : null; } }

        /// <summary>Where the calibration was read from (Python: calibration_source); null: not
        /// known.</summary>
        public CalibrationSource? CalibrationSource =>
            _info.calibration_source == NativeMethods.DEPZ_CALIBRATION_SOURCE_NONE ? null : (CalibrationSource)_info.calibration_source;

        /// <summary>The capture modes the SDK offers.</summary>
        public unsafe IReadOnlyList<CaptureMode> Modes
        {
            get
            {
                if (_modes != null) return _modes;
                nuint n;
                Status.Check(NativeMethods.depz_camera_mode_count(Handle, &n));
                var list = new List<CaptureMode>((int)n);
                for (nuint i = 0; i < n; i++)
                {
                    depz_mode_t m;
                    m.struct_size = (uint)sizeof(depz_mode_t);
                    Status.Check(NativeMethods.depz_camera_mode_at(Handle, i, &m));
                    list.Add(CaptureMode.Of(m));
                }
                return _modes = list;
            }
        }

        /// <summary>The default capture mode.</summary>
        public CaptureMode? Mode
        {
            get
            {
                foreach (var m in Modes) if (m.IsDefault) return m;
                return Modes.Count > 0 ? Modes[0] : null;
            }
        }

        /// <summary>The camera's base calibration (from its flash).</summary>
        public Calibration BaseCalibration
        {
            get
            {
                Status.Check(NativeMethods.depz_camera_calibration(Handle, out var cal));
                return new Calibration(cal);
            }
        }

        /// <summary>Releases the native handle.</summary>
        public void Dispose() => Handle.Dispose();
    }

    /// <summary>A calibration, read only: a value (Python: Calibration).</summary>
    public sealed partial class Calibration : IDisposable
    {
        internal readonly depz_calibration_handle Handle;
        private readonly depz_calibration_info_t _info;

        internal unsafe Calibration(depz_calibration_handle h)
        {
            Handle = h;
            depz_calibration_info_t info;
            info.struct_size = (uint)sizeof(depz_calibration_info_t);
            Status.Check(NativeMethods.depz_calibration_info(h, &info));
            _info = info;
        }

        /// <summary>Two eyes.</summary>
        public bool IsStereo => _info.is_stereo != 0;

        /// <summary>The baseline, metres; 0 for a mono calibration.</summary>
        public double BaselineM => _info.baseline_m;

        /// <summary>The calibration's lens model (Python: lens_model).</summary>
        public unsafe LensModel LensModel { get { var i = _info; return LensModelExtensions.Of(Utf8.Read(i.lens_model, 32)); } }

        /// <summary>The eye width the calibration is for.</summary>
        public int ImageWidth => _info.image_width;

        /// <summary>The eye height the calibration is for.</summary>
        public int ImageHeight => _info.image_height;

        /// <summary>The rectified focal length at the image size, px (a wide-angle model: the
        /// lens's pixels per radian on its axis). Python: focal_native_px.</summary>
        public double FocalNativePx => _info.focal_native_px;

        /// <summary>A calibration read from the SDK calibration JSON (contracts/calibration/sdk_json.md):
        /// one camera (mono) or two (stereo). Text that is not such a calibration:
        /// DepzException(calibration_malformed). Python: Calibration.from_json.</summary>
        public static unsafe Calibration FromJson(string json)
        {
            var b = Utf8.Bytes(json ?? throw new ArgumentNullException(nameof(json)));
            depz_calibration_handle h;
            fixed (byte* p = b) Status.Check(NativeMethods.depz_calibration_from_json(p, out h));
            return new Calibration(h);
        }

        /// <summary>A new calibration for eyes of width x height, the same aspect ratio as the image
        /// size (another size or ratio: DepzException(invalid_argument)). Python: Calibration.rescaled.</summary>
        public Calibration Rescaled(int width, int height)
        {
            using var use = new HandleUse(Handle);
            Status.Check(NativeMethods.depz_calibration_rescaled(Handle, width, height, out var h));
            return new Calibration(h);
        }

        /// <summary>The calibration's controls with their values in it: canvas_fit_mode, and
        /// rectify_alpha (OpenCV); a wide-angle model's view window is the pipeline's (ControlScope.View).
        /// Python: Calibration.controls().</summary>
        public unsafe IReadOnlyList<Control> Controls()
        {
            nuint n;
            Status.Check(NativeMethods.depz_calibration_control_count(Handle, &n));
            var list = new List<Control>((int)n);
            for (nuint i = 0; i < n; i++)
            {
                depz_control_t c;
                c.struct_size = (uint)sizeof(depz_control_t);
                Status.Check(NativeMethods.depz_calibration_control_at(Handle, i, &c));
                var members = new List<EnumMember>(Math.Max(c.enum_count, 0));
                for (var k = 0; k < c.enum_count; k++)
                {
                    depz_enum_member_t m;
                    m.struct_size = (uint)sizeof(depz_enum_member_t);
                    Status.Check(NativeMethods.depz_calibration_control_enum_member(Handle, c.name, (nuint)k, &m));
                    members.Add(new EnumMember(m.value, c.is_text != 0 ? Utf8.Read(m.value_text, 48) : null, Utf8.Read(m.label, 64)));
                }
                list.Add(Control.Of(c, members));
            }
            return list;
        }

        /// <summary>A new calibration with one control set (a number; a bool is 0 / 1), coerced as
        /// the reference's control_set (clamped to [min, max], snapped to the step; rectify_alpha
        /// -1: OpenCV's automatic alpha) and the rectification made again. A name it has not:
        /// DepzException(NotFound); a value it does not take: DepzException(InvalidArgument). This
        /// calibration is not changed (a value). Python: Calibration.control_set.</summary>
        public unsafe Calibration WithControl(string name, double value)
        {
            var nb = Utf8.Bytes(name ?? throw new ArgumentNullException(nameof(name)));
            depz_calibration_handle h;
            fixed (byte* pn = nb) Status.Check(NativeMethods.depz_calibration_with_control_number(Handle, pn, value, out h));
            return new Calibration(h);
        }

        /// <summary>A new calibration with a bool control set (as <see cref="WithControl(string, double)"/> with 1 / 0).</summary>
        public Calibration WithControl(string name, bool value) => WithControl(name, value ? 1.0 : 0.0);

        /// <summary>A new calibration with an enum control of words set (canvas_fit_mode "fit",
        /// "fill", ...; a number given as text is read as a number). As
        /// <see cref="WithControl(string, double)"/>; a word the enum has not:
        /// DepzException(InvalidArgument).</summary>
        public unsafe Calibration WithControl(string name, string value)
        {
            var nb = Utf8.Bytes(name ?? throw new ArgumentNullException(nameof(name)));
            var vb = Utf8.Bytes(value ?? throw new ArgumentNullException(nameof(value)));
            depz_calibration_handle h;
            fixed (byte* pn = nb)
            fixed (byte* pv = vb)
                Status.Check(NativeMethods.depz_calibration_with_control_text(Handle, pn, pv, out h));
            return new Calibration(h);
        }

        /// <summary>The SDK calibration JSON (contracts/calibration/sdk_json.md).</summary>
        public unsafe string ToJson()
        {
            using var use = new HandleUse(Handle);
            return Status.Text((b, c, n) => NativeMethods.depz_calibration_to_json(Handle, b, c, n));
        }

        /// <summary>Releases the native handle.</summary>
        public void Dispose() => Handle.Dispose();
    }

    /// <summary>One camera model of the DEPZ product catalog (contracts/camera_models.json): what a
    /// valid serial names. Data compiled into the library: no I/O (Python: CameraModel).
    /// EyeRotationsDeg: of sensors that send the picture as they are mounted; a firmware can turn one of
    /// them, a camera's own are <see cref="CameraInfo.EyeRotationsDeg"/>.</summary>
    public sealed record CameraModel(string Id, string Sku, IReadOnlyList<string> FormerSkus, string SerialPrefix,
        string CameraFamily, string FirmwareImage, string UsbPid, (int Left, int Right) EyeRotationsDeg,
        bool EyesSwapped, bool Mono, string LensClass, double? BaselineM, string Name, string ShortName)
    {
        /// <summary>The model a valid camera serial names (the bare serial "VRX6L1PSJ4": a catalog
        /// prefix + exactly 8 of A-Z 0-9); null for a serial that is not valid. Python:
        /// camera_model_of_serial.</summary>
        public static unsafe CameraModel? OfSerial(string serial) =>
            Lookup(serial, (p, o) => NativeMethods.depz_camera_model_of_serial(p, o));

        /// <summary>The model of a USB product id: 4 hexadecimal digits, any case ("E004"); null:
        /// none. Python: depz_camera_metadata_codec.codec.camera_model_of_pid.</summary>
        public static unsafe CameraModel? OfPid(string pid) =>
            Lookup(pid, (p, o) => NativeMethods.depz_camera_model_of_pid(p, o));

        /// <summary>The model of a catalog sku, of today or a former one; null: none. Python:
        /// depz_camera_metadata_codec.codec.camera_model_of_sku.</summary>
        public static unsafe CameraModel? OfSku(string sku) =>
            Lookup(sku, (p, o) => NativeMethods.depz_camera_model_of_sku(p, o));

        /// <summary>Its fields by their snake_case names, in the reference's order (baseline_m
        /// null for a mono model). Python: to_dict().</summary>
        public IReadOnlyDictionary<string, object?> ToDict() => new Dictionary<string, object?>
        {
            ["id"] = Id, ["sku"] = Sku, ["former_skus"] = new List<string>(FormerSkus), ["serial_prefix"] = SerialPrefix,
            ["camera_family"] = CameraFamily, ["firmware_image"] = FirmwareImage, ["usb_pid"] = UsbPid,
            ["eye_rotations_deg"] = new List<int> { EyeRotationsDeg.Left, EyeRotationsDeg.Right },
            ["eyes_swapped"] = EyesSwapped, ["mono"] = Mono, ["lens_class"] = LensClass,
            ["baseline_m"] = BaselineM, ["name"] = Name, ["short_name"] = ShortName,
        };

        private unsafe delegate int LookupCall(byte* key, depz_camera_model_t* o);

        private static unsafe CameraModel? Lookup(string key, LookupCall call)
        {
            var kb = Utf8.Bytes(key ?? throw new ArgumentNullException(nameof(key)));
            depz_camera_model_t m;
            m.struct_size = (uint)sizeof(depz_camera_model_t);
            int st;
            fixed (byte* pk = kb) st = call(pk, &m);
            if (st == NativeMethods.DEPZ_E_NOT_FOUND) return null;
            Status.Check(st);
            var id = Utf8.Read(m.id, 16);
            var former = new List<string>(Math.Max(m.former_sku_count, 0));
            var ib = Utf8.Bytes(id);
            for (var i = 0; i < m.former_sku_count; i++)
            {
                var k = (nuint)i;
                former.Add(Status.Text((b, c, n) =>
                {
                    fixed (byte* pi = ib) return NativeMethods.depz_camera_model_former_sku(pi, k, b, c, n);
                }));
            }
            return new CameraModel(id, Utf8.Read(m.sku, 128), former, Utf8.Read(m.serial_prefix, 8),
                Utf8.Read(m.camera_family, 16), Utf8.Read(m.firmware_image, 16), Utf8.Read(m.usb_pid, 8),
                (m.eye_rotations_deg[0], m.eye_rotations_deg[1]), m.eyes_swapped != 0, m.mono != 0,
                Utf8.Read(m.lens_class, 16),
                double.IsNaN(m.baseline_m) ? null : m.baseline_m, Utf8.Read(m.name, 128), Utf8.Read(m.short_name, 96));
        }
    }
}
