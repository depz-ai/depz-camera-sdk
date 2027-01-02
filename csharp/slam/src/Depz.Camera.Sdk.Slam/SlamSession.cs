// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.Numerics;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Slam.Native;

namespace Depz.Camera.Sdk.Slam
{
    /// <summary>One walk with one camera or recording: the pose, the path and the map (Python: SlamSession).
    /// It takes every frame the source reads, on threads of its own, beside a <see cref="Pipeline"/> or
    /// without one, and changes nothing there. A new walk is a new session; with a map path it goes on in a
    /// saved map. Every method may be called from any thread. <see cref="Stop"/> ends the walk and leaves the
    /// path and the map readable; <see cref="Dispose"/> stops and frees them.</summary>
    public sealed unsafe class SlamSession : IDisposable
    {
        private const int Pose = 16;

        private static readonly object RunningLock = new object();
        private static readonly List<WeakReference<SlamSession>> Running = new List<WeakReference<SlamSession>>();

        // the library's threads must not run on while the process takes it down
        static SlamSession() => AppDomain.CurrentDomain.ProcessExit += (_, _) => StopTheRunning();

        private readonly FrameSource _source;
        private readonly depz_slam_session_handle _native;

        /// <summary>Starts a session on a source, which may be opened before or after. A <see cref="DepzException"/>:
        /// Unavailable (details "reason": "slam_not_installed", the package has no library for this system),
        /// UnsupportedPlatform (the processor lacks AVX2, FMA or BMI2; x86 only),
        /// IoError (the map cannot be read), InvalidData ("not_a_map", "damaged"), UnsupportedVersion ("newer_version"),
        /// InvalidArgument ("other_camera", "other_lens": the map belongs to another camera), ModelNeedsStereo,
        /// NoCalibration. What is only known once the source is
        /// open is checked at the first frame: the session then ends by itself (<see cref="Error"/>).</summary>
        /// <param name="source">A <see cref="CameraSource"/> or a <see cref="MkvSource"/>.</param>
        /// <param name="mapPath">A saved map to go on in; null: a new one.</param>
        /// <param name="calibration">What to rectify with, for the whole session. Null: a live camera's with the
        /// correction stored in the camera, a recording's own. <see cref="Pipeline.ActiveCalibration"/> has what a
        /// running pipeline's recalibration has found since.</param>
        public SlamSession(FrameSource source, string? mapPath = null, Calibration? calibration = null)
        {
            if (!(source is CameraSource) && !(source is MkvSource))
                throw Invalid("source", "source must be a CameraSource or a MkvSource");
            _source = source;
            var native = source.Native;
            depz_slam_session_options_t o;
            SlamNativeMethods.depz_slam_session_options_init(&o);
            using var cal = calibration == null ? default(HandleUse?) : new HandleUse(calibration.Handle);
            if (cal != null) o.calibration = cal.Value.Pointer;
            try
            {
                fixed (byte* map = Utf8.Bytes(mapPath))
                {
                    o.map_path = map;
                    var st = SlamNativeMethods.depz_slam_session_create(native, &o, out _native);
                    if (st != 0) { _native.Dispose(); throw Status_(st); }
                }
            }
            catch (DllNotFoundException e) { throw NotInstalled(e.Message); }
            lock (RunningLock)
            {
                Running.RemoveAll(w => !w.TryGetTarget(out _));
                Running.Add(new WeakReference<SlamSession>(this));
            }
        }

        /// <summary>Takes no more frames and waits until those taken are worked through. The path and the map can
        /// still be read and saved. A second stop does nothing.</summary>
        public void Stop() => Check(SlamNativeMethods.depz_slam_session_stop(_native));

        /// <summary>Stops the session and frees its path and map.</summary>
        public void Dispose() => _native.Dispose();

        /// <summary>What ended the session by itself (<see cref="SlamState.Failed"/>), or null.</summary>
        public DepzException? Error
        {
            get
            {
                var st = SlamNativeMethods.depz_slam_session_check(_native);
                return st == 0 ? null : Status_(st);
            }
        }

        /// <summary>The last frame worked through: the pose, the state, the counts.</summary>
        public SlamStatus Status()
        {
            depz_slam_session_status_t s;
            s.struct_size = (uint)sizeof(depz_slam_session_status_t);
            Check(SlamNativeMethods.depz_slam_session_status(_native, &s));
            var pose = new double[Pose];
            for (var i = 0; i < Pose; i++) pose[i] = s.camera_from_world[i];
            return new SlamStatus((SlamState)s.state, s.pts_us, s.time_ns, pose, s.agreed_points, s.path_count,
                s.path_version, s.map_points_count, s.map_version, s.frames_taken, s.frames_skipped, s.frame_ms,
                s.nearest_m, s.frames_at_start);
        }

        /// <summary>The rectified pair the session works on. Before the first frame: DepzException(InvalidState).</summary>
        public SlamLens Lens
        {
            get
            {
                depz_slam_lens_t l;
                l.struct_size = (uint)sizeof(depz_slam_lens_t);
                Check(SlamNativeMethods.depz_slam_session_lens(_native, &l));
                return new SlamLens(l.width, l.height, l.fx, l.fy, l.cx, l.cy, l.baseline_m, l.readout_s, l.exposure_s,
                    Utf8.Read(l.serial, 32));
            }
        }

        /// <summary>The path from pose number <paramref name="first"/> on, with the map's corrections; beyond the
        /// end: no poses.</summary>
        /// <param name="first">The first pose wanted.</param>
        /// <param name="tracked">As the tracking alone went, without the corrections.</param>
        public SlamPath Path(long first = 0, bool tracked = false)
        {
            if (first < 0) throw Invalid("first", "first must be 0 or more");
            var kind = tracked ? SlamNativeMethods.DEPZ_SLAM_PATH_TRACKED : SlamNativeMethods.DEPZ_SLAM_PATH_CORRECTED;
            var cap = checked((int)Math.Max(Status().PathCount - first, 0) + 16);
            while (true)    // a few poses may have come since the count was read
            {
                var poses = new double[checked(cap * Pose)];
                var times = new long[cap];
                nuint n;
                fixed (double* p = poses)
                fixed (long* t = times)
                    Check(SlamNativeMethods.depz_slam_session_path(_native, kind, (nuint)first, p, t, (nuint)cap, &n));
                if ((int)n < cap)
                {
                    Array.Resize(ref poses, (int)n * Pose);
                    Array.Resize(ref times, (int)n);
                    return new SlamPath(poses, times);
                }
                cap = checked(cap * 2);
            }
        }

        /// <summary>The map's points, metres, a loaded map's too. Their world is the map's: the first frame's axes,
        /// or the loaded map's.</summary>
        public Vector3[] MapPoints()
        {
            var cap = checked((int)Status().MapPointsCount + 1024);
            while (true)
            {
                var xyz = new Vector3[cap];
                nuint n;
                fixed (Vector3* p = xyz)
                    Check(SlamNativeMethods.depz_slam_session_map_points(_native, (float*)p, (nuint)cap, &n));
                if ((int)n < cap)
                {
                    Array.Resize(ref xyz, (int)n);
                    return xyz;
                }
                cap = checked(cap * 2);
            }
        }

        /// <summary>The last frame's left picture and the points followed in it. Before the first frame:
        /// DepzException(InvalidState).</summary>
        public SlamView View()
        {
            var lens = Lens;
            var grey = new byte[lens.Width * lens.Height];
            var cap = 4096;
            while (true)
            {
                var row = new float[4 * cap];
                nuint n;
                long pts;
                fixed (byte* g = grey)
                fixed (float* p = row)
                    Check(SlamNativeMethods.depz_slam_session_view(_native, g, (nuint)grey.Length, p, (nuint)cap, &n, &pts));
                if ((int)n < cap)
                {
                    var points = new SlamPoint[(int)n];
                    for (var i = 0; i < points.Length; i++)
                        points[i] = new SlamPoint(row[4 * i], row[4 * i + 1], row[4 * i + 2], (int)row[4 * i + 3]);
                    return new SlamView(new GrayImage(lens.Width, lens.Height, grey), points, pts);
                }
                cap *= 2;
            }
        }

        /// <summary>Saves the map, during the walk or after <see cref="Stop"/>. While a loaded map is not
        /// recognised only the new walk is saved, and not over the file the map came from:
        /// DepzException(InvalidState), reason "not_recognised". No map yet: reason "empty", or
        /// "no_depth" when the two eyes found no common points.</summary>
        public void SaveMap(string path)
        {
            if (path == null) throw Invalid("path", "path must be a path, got null");
            fixed (byte* p = Utf8.Bytes(path)) Check(SlamNativeMethods.depz_slam_session_save_map(_native, p));
        }

        /// <summary>Works through one frame of a recording opened with <see cref="ReplayMode.EveryFrame"/> and waits
        /// for the map, so that the answer does not depend on the computer's speed. The frames in the order Grab gave
        /// them. A camera and a realtime recording hand their frames over by themselves:
        /// DepzException(InvalidState).</summary>
        public void Feed(RawFrame frame)
        {
            if (frame == null) throw Invalid("frame", "frame must be a RawFrame, got null");
            if (!ReferenceEquals(frame.GrabbedFrom, _source))
                throw Invalid("frame", "not a frame the session's source gave");
            Check(SlamNativeMethods.depz_slam_session_feed(_native, frame.NativeHandle));
        }

        private static void Check(int status) => Interop.Status.Check(status);

        private static DepzException Status_(int status) => Interop.Status.Failure(status);

        private static DepzException Invalid(string argument, string message) =>
            new DepzException(ErrorCode.InvalidArgument, message, new Dictionary<string, object?> { ["argument"] = argument });

        internal static DepzException NotInstalled(string cause) =>
            new DepzException(ErrorCode.Unavailable,
                "SLAM is not installed: its native library (depz_slam) is not beside the program; add the NuGet package "
                + "Depz.Camera.Sdk.Slam, which has it for linux-x64, linux-arm64, win-x64, win-arm64 and osx-arm64 "
                + "(in Unity: com.depz.camera-sdk.slam)",
                new Dictionary<string, object?> { ["reason"] = "slam_not_installed", ["library"] = "depz_slam", ["cause"] = cause });

        private static void StopTheRunning()
        {
            WeakReference<SlamSession>[] all;
            lock (RunningLock) all = Running.ToArray();
            foreach (var w in all)
            {
                if (!w.TryGetTarget(out var s) || s._native.IsClosed) continue;
                try { s.Stop(); }
                catch (Exception e) when (e is DepzException || e is ObjectDisposedException) { }
            }
        }
    }
}
