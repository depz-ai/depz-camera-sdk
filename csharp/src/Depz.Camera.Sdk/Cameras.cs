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

        internal static unsafe IReadOnlyList<CameraStatus> ListOf(depz_camera_list_handle list)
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
                    cam = new CameraInfo(h);
                result.Add(new CameraStatus(Utf8.Read(st.serial, 64), Utf8.Read(st.name, 384), (CameraState)st.state,
                    st.code == NativeMethods.DEPZ_OK ? (ErrorCode?)null : (ErrorCode)st.code, cam));
            }
            return result;
        }
    }

    /// <summary>One capture mode the SDK offers (Python: CaptureMode).</summary>
    public sealed record CaptureMode(string Slug, int Width, int Height, int EyeW, int EyeH, double Fps,
        string Fourcc, bool Stereo, bool IsDefault)
    {
        /// <summary>A mode of one eye.</summary>
        public bool Mono => !Stereo;
    }

    /// <summary>A resolved camera: identity, capture modes, calibration. Holds no device
    /// open (Python: CameraInfo).</summary>
    public sealed class CameraInfo : IDisposable
    {
        internal readonly depz_camera_handle Handle;
        private readonly depz_camera_info_t _info;
        private IReadOnlyList<CaptureMode>? _modes;

        internal unsafe CameraInfo(depz_camera_handle h)
        {
            Handle = h;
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

        /// <summary>0, 90 or -90 (a Varius V).</summary>
        public int EyeRotationDeg => _info.eye_rotation_deg;

        /// <summary>Two eyes.</summary>
        public bool IsStereo => _info.is_stereo != 0;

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
                    list.Add(new CaptureMode(Utf8.Read(m.slug, 48), m.width, m.height, m.eye_width, m.eye_height,
                        m.fps, Utf8.Read(m.fourcc, 8), m.stereo != 0, m.is_default != 0));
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
    public sealed class Calibration : IDisposable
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

        /// <summary>"opencv5", "opencv8", "kb4", "eucm", "splined".</summary>
        public unsafe string LensModel { get { var i = _info; return Utf8.Read(i.lens_model, 32); } }

        /// <summary>The eye width the calibration is for.</summary>
        public int ImageWidth => _info.image_width;

        /// <summary>The eye height the calibration is for.</summary>
        public int ImageHeight => _info.image_height;

        /// <summary>The rectified focal length at the image size, px (a latitude-longitude model:
        /// pixels per radian). Python: focal_native_px.</summary>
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

        /// <summary>The SDK calibration JSON (contracts/calibration/sdk_json.md).</summary>
        public unsafe string ToJson()
        {
            using var use = new HandleUse(Handle);
            return Status.Text((b, c, n) => NativeMethods.depz_calibration_to_json(Handle, b, c, n));
        }

        /// <summary>Releases the native handle.</summary>
        public void Dispose() => Handle.Dispose();
    }
}
