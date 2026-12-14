// SPDX-License-Identifier: Apache-2.0
// The view window of a wide-angle camera (Python: depz_camera_sdk.ViewGeometry, ViewRequest and the
// view module's Window; C: depz/base/view.h, contracts/view): a frame's or a calibration's window,
// its mask and outline, and the window's formulas (depz_view_pixel_to_ray, _ray_to_pixel,
// _disparity_to_range).
using System;
using System.Collections.Generic;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>The view window asked of a wide-angle calibration (Python: ViewRequest; the pipeline's
    /// scope "view"): its size <see cref="Coverage"/> (0 the smallest window, a 40 degree diagonal; 1
    /// the lens's whole common field; clamped to 0 ... 1), its centre's <see cref="AzimuthDeg"/> and
    /// <see cref="ElevationDeg"/>, and the <see cref="Projection"/> ("auto", "plane", "cylinder",
    /// "sphere" (stereo), "stereographic" (mono)). A number that is not finite or another projection:
    /// DepzException(InvalidArgument). <see cref="Calibration.WithCanvas"/> solves it.</summary>
    public sealed record ViewRequest
    {
        /// <summary>The size asked for, clamped to 0 ... 1.</summary>
        public double Coverage { get; }

        /// <summary>The window centre's azimuth, degrees (towards +X).</summary>
        public double AzimuthDeg { get; }

        /// <summary>The window centre's elevation, degrees (up is +).</summary>
        public double ElevationDeg { get; }

        /// <summary>"auto" or one of <see cref="ViewGeometry.Projections"/>.</summary>
        public string Projection { get; }

        /// <summary>A window request; the defaults are the whole field straight ahead, the projection
        /// the camera's.</summary>
        public ViewRequest(double coverage = 1.0, double azimuthDeg = 0.0, double elevationDeg = 0.0, string projection = "auto")
        {
            foreach (var (name, v) in new[] { ("coverage", coverage), ("azimuth_deg", azimuthDeg), ("elevation_deg", elevationDeg) })
                if (!double.IsFinite(v)) throw new DepzException(ErrorCode.InvalidArgument, $"view {name} must be a number");
            if (projection != "auto" && Array.IndexOf(ViewGeometry.Projections, projection) < 0)
                throw new DepzException(ErrorCode.InvalidArgument,
                    $"view projection must be one of auto, {string.Join(", ", ViewGeometry.Projections)}, got '{projection}'");
            Coverage = Math.Min(1.0, Math.Max(0.0, coverage));
            AzimuthDeg = azimuthDeg;
            ElevationDeg = elevationDeg;
            Projection = projection;
        }

        internal int NativeProjection =>
            Projection == "auto" ? NativeMethods.DEPZ_VIEW_AUTO : Array.IndexOf(ViewGeometry.Projections, Projection) + 1;
    }

    /// <summary>A solved view window (Python: the view module's Window): what maps its pixels to rays.</summary>
    /// <param name="Projection">"plane", "cylinder", "sphere" or "stereographic".</param>
    /// <param name="Stereo">A stereo pair's window (rows are epipolar planes).</param>
    /// <param name="Width">Canvas width, pixels.</param>
    /// <param name="Height">Canvas height, pixels.</param>
    /// <param name="Theta0">The centre's azimuth, radians (stereo: clamped).</param>
    /// <param name="Phi0">The centre's elevation, radians, in (-pi, pi].</param>
    /// <param name="Pitch">Radians per pixel at the centre, both axes.</param>
    /// <param name="Coverage">The size asked for, 0 ... 1.</param>
    /// <param name="HRad">The window's angle across, through its centre, radians.</param>
    /// <param name="VRad">The window's angle up-down, through its centre, radians.</param>
    /// <param name="FrameWidth">The whole window's width, pixels (a region of the window: its whole frame;
    /// else the images').</param>
    /// <param name="FrameHeight">The whole window's height, pixels.</param>
    /// <param name="X0">The images' left column in the whole window (a region's; else 0).</param>
    /// <param name="Y0">The images' top row in the whole window.</param>
    public sealed record ViewWindow(string Projection, bool Stereo, int Width, int Height, double Theta0, double Phi0,
        double Pitch, double Coverage, double HRad, double VRad, int FrameWidth, int FrameHeight, int X0, int Y0)
    {
        /// <summary>The centre column on the images (pixel centres at whole numbers).</summary>
        public double Cx => (FrameWidth - 1) / 2.0 - X0;

        /// <summary>The centre row on the images.</summary>
        public double Cy => (FrameHeight - 1) / 2.0 - Y0;

        /// <summary>sqrt(H^2 + V^2), radians.</summary>
        public double DRad => Math.Sqrt(HRad * HRad + VRad * VRad);

        /// <summary>"z" on a plane, else "range".</summary>
        public string DepthKind => Projection == "plane" ? "z" : "range";
    }

    /// <summary>The view window of a packet (<see cref="FramePacket.View"/>) or a calibration's canvas
    /// (<see cref="Calibration.View"/>) on a wide-angle camera (fisheye, EUCM, splined; Python:
    /// ViewGeometry): which part of the lens's field the rectified images, the disparity, the depth and
    /// the point cloud cover, and how their pixels map to directions. Null on a pinhole calibration
    /// (no window).
    ///
    /// Directions are rays of the camera frame, which the window does not move: a stereo pair's
    /// rectified frame (the left camera's centre, X along the baseline towards the right camera, Y
    /// down, Z forward), a mono camera's own frame. Canvas pixel centres at whole numbers.</summary>
    public sealed class ViewGeometry
    {
        /// <summary>The projections a window can be, in the C ABI's order (DEPZ_VIEW_PLANE = 1 ...).</summary>
        public static readonly string[] Projections = { "plane", "cylinder", "sphere", "stereographic" };

        readonly depz_view_geometry_t _g;

        /// <summary>What the canvas is.</summary>
        public string Projection { get; }
        /// <summary>The window centre's azimuth, degrees (towards +X).</summary>
        public double AzimuthDeg => _g.azimuth_deg;
        /// <summary>The window centre's elevation, degrees (up is +).</summary>
        public double ElevationDeg => _g.elevation_deg;
        /// <summary>The size asked for: 0 the smallest window, 1 the lens's whole common field.</summary>
        public double Coverage => _g.coverage;
        /// <summary>Canvas width, pixels.</summary>
        public int Width => _g.width;
        /// <summary>Canvas height, pixels.</summary>
        public int Height => _g.height;
        /// <summary>The window's angle across, through its centre, degrees.</summary>
        public double HFovDeg => _g.h_fov_deg;
        /// <summary>The window's angle up-down, through its centre, degrees.</summary>
        public double VFovDeg => _g.v_fov_deg;
        /// <summary>sqrt(H^2 + V^2), degrees: the size the coverage is linear in.</summary>
        public double DFovDeg => _g.d_fov_deg;
        /// <summary>Canvas pixels per degree at the window centre (both axes).</summary>
        public double PxPerDeg => _g.px_per_deg;
        /// <summary>The left eye's raw pixels per degree in the same direction (NaN: not seen); above
        /// <see cref="PxPerDeg"/> the window magnifies beyond what the sensor resolves.</summary>
        public double LensPxPerDeg => _g.lens_px_per_deg;
        /// <summary>The share of the window's pixels every eye sees (<see cref="Mask"/>).</summary>
        public double ValidFraction => _g.valid_fraction;
        /// <summary>Stereo: the depth accuracy at the window's worst seen pixel as a share of straight
        /// ahead's; null for a mono camera.</summary>
        public double? EdgeAccuracy => double.IsNaN(_g.edge_accuracy) ? null : _g.edge_accuracy;
        /// <summary>The edge accuracy is below edge_accuracy_warn of contracts/view/view.json.</summary>
        public bool EdgeWarning => _g.edge_warning != 0;
        /// <summary>"z": the distance along the window's axis (a plane); "range": from the eye's centre
        /// along the pixel's ray.</summary>
        public string DepthKind => _g.depth_kind == NativeMethods.DEPZ_VIEW_DEPTH_Z ? "z" : "range";
        /// <summary>A stereo pair's window.</summary>
        public bool IsStereo => _g.is_stereo != 0;
        /// <summary>The baseline, metres (NaN for a mono camera).</summary>
        public double BaselineM => _g.baseline_m;
        /// <summary>The disparity offset the right eye's window was moved by (0 without).</summary>
        public int RightShiftPx => _g.right_shift_px;
        /// <summary>Height x width, row by row: 1 where every eye sees the pixel (no depth outside), else 0.</summary>
        public byte[] Mask { get; }
        /// <summary>The solved window.</summary>
        public ViewWindow Window { get; }
        /// <summary>The window's border in the raw left eye, pixels, NaN where the eye does not see it:
        /// what a mini map draws.</summary>
        public IReadOnlyList<(float X, float Y)> OutlineLeftPx { get; }
        /// <summary>The raw eye the outline is in.</summary>
        public (int Width, int Height) EyeSize => (_g.eye_w, _g.eye_h);
        /// <summary>Where the window's centre can be turned to in azimuth, degrees (min, max): the lens's
        /// common field at elevation 0 (a stereo pair's within +-89); what an Azimuth slider spans
        /// (Python: azimuth_range_deg).</summary>
        public (double Min, double Max) AzimuthRangeDeg => (_g.azimuth_min_deg, _g.azimuth_max_deg);
        /// <summary>Where the window's centre can be turned to in elevation, degrees (min, max), at
        /// azimuth 0 (Python: elevation_range_deg).</summary>
        public (double Min, double Max) ElevationRangeDeg => (_g.elevation_min_deg, _g.elevation_max_deg);
        /// <summary>The smallest off-axis angle (degrees, over the eyes) at which a lens model of the
        /// calibration turns back (a fit extrapolated past the corners its calibration saw); null when
        /// none does within 179.5 degrees (Python: model_reach_deg).</summary>
        public double? ModelReachDeg => double.IsNaN(_g.model_reach_deg) ? null : _g.model_reach_deg;
        /// <summary>The window shows directions past <see cref="ModelReachDeg"/> in that eye: its picture
        /// there is not mapped by the lens model (a viewer warns; Python: past_model_reach).</summary>
        public bool PastModelReach => _g.past_model_reach != 0;

        internal ViewGeometry(in depz_view_geometry_t g, byte[] mask, float[] outline)
        {
            if (g.projection < 1 || g.projection > Projections.Length)
                throw new DepzException(ErrorCode.Internal, $"depz_view_geometry_t: not a view projection: {g.projection}");
            _g = g;
            Projection = Projections[g.projection - 1];
            Mask = mask;
            Window = new ViewWindow(Projection, g.is_stereo != 0, g.width, g.height, g.theta0, g.phi0, g.pitch, g.coverage,
                g.h_rad, g.v_rad, g.frame_width, g.frame_height, g.x0, g.y0);
            var pts = new (float X, float Y)[outline.Length / 2];
            for (var i = 0; i < pts.Length; i++) pts[i] = (outline[2 * i], outline[2 * i + 1]);
            OutlineLeftPx = pts;
        }

        /// <summary>The unit ray (x, y, z) of canvas pixel (u, v), camera frame (Python: pixel_to_ray).</summary>
        public unsafe (double X, double Y, double Z) PixelToRay(double u, double v)
        {
            var g = _g;
            var r = stackalloc double[3];
            Status.Check(NativeMethods.depz_view_pixel_to_ray(&g, u, v, r));
            return (r[0], r[1], r[2]);
        }

        /// <summary>The canvas pixel (u, v) of a ray of the camera frame (any length); null where the
        /// window's projection does not reach it (behind a plane, a stereo azimuth of 90 degrees or more,
        /// the stereographic antipode). It may lie outside the canvas: check 0 &lt;= u &lt; Width
        /// (Python: ray_to_pixel, NaN there).</summary>
        public unsafe (double U, double V)? RayToPixel((double X, double Y, double Z) ray)
        {
            var g = _g;
            var r = stackalloc double[3] { ray.X, ray.Y, ray.Z };
            double u, v;
            int reached;
            Status.Check(NativeMethods.depz_view_ray_to_pixel(&g, r, &u, &v, &reached));
            return reached != 0 ? (u, v) : null;
        }

        /// <summary>The range in metres from the left eye's centre along the ray of pixel (u, v) for a
        /// disparity in canvas pixels (the true one); NaN where there is none (Python:
        /// disparity_to_range). A mono window: DepzException(Unavailable).</summary>
        public unsafe double DisparityToRange(double disparity, double u, double v)
        {
            var g = _g;
            double range;
            Status.Check(NativeMethods.depz_view_disparity_to_range(&g, disparity, u, v, &range));
            return range;
        }

        internal unsafe delegate int Geometry(depz_view_geometry_t* g);
        internal unsafe delegate int Buffer<T>(T* buf, nuint cap, nuint* needed) where T : unmanaged;

        /// <summary>A buffer by the C ABI's rule (buf, cap, needed): asks for the size, then reads.</summary>
        static unsafe T[] Read<T>(Buffer<T> call) where T : unmanaged
        {
            nuint needed = 0;
            var first = call(null, 0, &needed);
            if (first != NativeMethods.DEPZ_OK && first != (int)ErrorCode.InvalidArgument) Status.Check(first);
            if (needed == 0)
            {
                Status.Check(first);
                return Array.Empty<T>();
            }
            var buf = new T[(int)needed];
            nuint got = 0;
            fixed (T* p = buf) Status.Check(call(p, needed, &got));
            if (got != needed) throw new DepzException(ErrorCode.Internal, $"a view buffer changed size: {needed} then {got}");
            return buf;
        }

        /// <summary>A frame's or a calibration's window; null where there is none (Unavailable: a
        /// pinhole one, a frame not rectified).</summary>
        internal static unsafe ViewGeometry? Of(Geometry geometry, Buffer<byte> mask, Buffer<float> outline)
        {
            depz_view_geometry_t g = default;
            g.struct_size = (uint)sizeof(depz_view_geometry_t);
            var st = geometry(&g);
            if (st == NativeMethods.DEPZ_E_UNAVAILABLE) return null;
            Status.Check(st);
            return new ViewGeometry(g, Read(mask), Read(outline));
        }
    }

    public sealed unsafe partial class FramePacket
    {
        /// <summary>The view window of a wide-angle camera's canvas (fisheye, EUCM, splined) the frame
        /// was rectified onto, with its mask and outline; null on a pinhole calibration or a frame not
        /// rectified (Python: FramePacket.view).</summary>
        public ViewGeometry? View
        {
            get
            {
                var f = _f.Handle;
                return ViewGeometry.Of(g => NativeMethods.depz_frame_view(f, g),
                    (b, c, n) => NativeMethods.depz_frame_view_mask(f, b, c, n),
                    (b, c, n) => NativeMethods.depz_frame_view_outline(f, b, c, n));
            }
        }
    }

    public sealed partial class Calibration
    {
        /// <summary>The view window of a wide-angle calibration's canvas (<see cref="WithCanvas"/>;
        /// fisheye, EUCM, splined); null on a pinhole calibration. Without a canvas:
        /// DepzException(InvalidState).</summary>
        public unsafe ViewGeometry? View()
        {
            var c = Handle;
            return ViewGeometry.Of(g => NativeMethods.depz_calibration_view(c, g),
                (b, n, k) => NativeMethods.depz_calibration_view_mask(c, b, n, k),
                (b, n, k) => NativeMethods.depz_calibration_view_outline(c, b, n, k));
        }

        /// <summary>The coverage (0 to 1) of the view window that is <paramref name="hFovDeg"/> degrees
        /// across through its centre (at <paramref name="azimuthDeg"/> / <paramref name="elevationDeg"/>)
        /// on a canvas of width x height: the largest window not wider, in the default projection; 1 when
        /// even the lens's whole field is not wider. Null on a pinhole calibration. Needs no canvas. An
        /// angle that is not a positive number or a canvas of no pixels: DepzException(InvalidArgument)
        /// (Python: Calibration.view_coverage).</summary>
        public unsafe double? ViewCoverage(double hFovDeg, int width, int height, double azimuthDeg = 0.0,
            double elevationDeg = 0.0)
        {
            double coverage;
            var st = NativeMethods.depz_calibration_view_coverage(Handle, hFovDeg, width, height, azimuthDeg,
                elevationDeg, &coverage);
            if (st == NativeMethods.DEPZ_E_UNAVAILABLE) return null;
            Status.Check(st);
            return coverage;
        }

        /// <summary>The direction (azimuth, elevation, degrees: <see cref="ViewRequest"/>'s angles) of the view
        /// window pointed at what the raw pixel (<paramref name="x"/>, <paramref name="y"/>) of
        /// <paramref name="eye"/> sees: the inverse of the lens model; both NaN where it sees nothing. Null on a
        /// pinhole calibration. Needs no canvas. A coordinate that is not finite, an eye that is neither, the
        /// right eye of a mono calibration: DepzException(InvalidArgument) (Python:
        /// Calibration.view_direction_of_raw).</summary>
        public unsafe (double AzimuthDeg, double ElevationDeg)? ViewDirectionOfRaw(double x, double y,
            Eye eye = Eye.Left)
        {
            double az, el;
            var st = NativeMethods.depz_calibration_view_direction_of_raw(Handle, x, y, (int)eye, &az, &el);
            if (st == NativeMethods.DEPZ_E_UNAVAILABLE) return null;
            Status.Check(st);
            return (az, el);
        }
    }
}
