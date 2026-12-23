// SPDX-License-Identifier: Apache-2.0
// A calibration's canvas: the rectified eyes as a model sees them (Python: the canvas of a pipeline,
// CanvasLayout, Calibration.disparity_to_depth / depth_to_point_cloud / range_factor_m; C: canvas.h,
// contracts/rectification/README.md).
using System;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>Where the rectified eye sits in a model's input (Python: CanvasLayout).</summary>
    /// <param name="Scale">Canvas pixels per rectified-frame pixel.</param>
    /// <param name="ValidW">Width of the valid region, px.</param>
    /// <param name="ValidH">Height of the valid region, px.</param>
    /// <param name="PadX">Left padding of the valid region, px.</param>
    /// <param name="PadY">Top padding of the valid region, px.</param>
    /// <param name="EyeW">Width of one eye at this scale, px.</param>
    /// <param name="EyeH">Height of one eye at this scale, px.</param>
    /// <param name="FrameX">Column of the valid region's left edge in the whole rectified frame at this
    /// scale; 0 when the canvas shows the whole frame.</param>
    /// <param name="FrameY">Row of the valid region's top edge in the whole rectified frame.</param>
    /// <param name="FrameW">Width of the whole rectified frame at this scale; 0 when the canvas shows the
    /// whole frame.</param>
    /// <param name="FrameH">Height of the whole rectified frame; 0 when the canvas shows the whole frame.</param>
    /// <param name="RightShiftPx">The right eye's window this far to the left, px.</param>
    /// <param name="Eye">The eye depth and points are in.</param>
    public sealed record CanvasLayout(double Scale, int ValidW, int ValidH, int PadX, int PadY, int EyeW, int EyeH,
        int FrameX, int FrameY, int FrameW, int FrameH, int RightShiftPx, Eye Eye)
    {
        /// <summary>The canvas's width, px (C: canvas_width).</summary>
        public int CanvasWidth { get; init; }

        /// <summary>The canvas's height, px (C: canvas_height).</summary>
        public int CanvasHeight { get; init; }

        /// <summary>A wide-angle calibration's view window (no pinhole projection).</summary>
        public bool IsView { get; init; }

        /// <summary>The canvas's border replicates the eye's edge (else black).</summary>
        public bool IsBorderReplicate { get; init; }

        /// <summary>The region of the rectified frame the valid area covers, (x, y, w, h) fractions of
        /// the frame; null when it is the whole frame (Python: CanvasLayout.roi).</summary>
        public (double X, double Y, double W, double H)? Roi =>
            FrameW == 0 || FrameH == 0 ? null
            : ((double)FrameX / FrameW, (double)FrameY / FrameH, (double)ValidW / FrameW, (double)ValidH / FrameH);

        internal static CanvasLayout Of(in depz_canvas_layout_t l) =>
            new CanvasLayout(l.scale, l.valid_w, l.valid_h, l.pad_x, l.pad_y, l.eye_w, l.eye_h, l.frame_x, l.frame_y,
                l.frame_w, l.frame_h, l.right_shift_px, l.eye == NativeMethods.DEPZ_EYE_RIGHT ? Eye.Right : Eye.Left)
            {
                CanvasWidth = l.canvas_width, CanvasHeight = l.canvas_height,
                IsView = l.is_view != 0, IsBorderReplicate = l.is_border_replicate != 0,
            };
    }

    /// <summary>The canvas's remap of an eye in OpenCV's fixed point (CV_16SC2 + CV_16UC1): canvas pixel
    /// k (row by row) reads the raw eye at (Xy[2k] + (Index[k] &amp; 31) / 32, Xy[2k+1] + (Index[k] &gt;&gt;
    /// 5) / 32); (-1, -1, 0) where the lens model does not cover it.</summary>
    /// <param name="Xy">Two values per canvas pixel: the whole raw-eye column and row.</param>
    /// <param name="Index">One value per canvas pixel: the 1/32 fractions (x in bits 0-4, y in bits 5-9).</param>
    public sealed record CanvasMap(short[] Xy, ushort[] Index);

    /// <summary>A pinhole eye as OpenCV names its calibration (Python: EyeRectification): the raw eye's
    /// camera matrix and distortion, the rectifying rotation, the rectified projection.</summary>
    /// <param name="K">The raw eye's 3 x 3 camera matrix, row major.</param>
    /// <param name="D">The raw eye's 8 distortion coefficients: k1 k2 p1 p2 k3 k4 k5 k6.</param>
    /// <param name="R">The 3 x 3 rotation that rectifies the eye, row major.</param>
    /// <param name="P">The eye's 3 x 4 projection after rectification, row major.</param>
    /// <param name="Width">The raw eye's width, px.</param>
    /// <param name="Height">The raw eye's height, px.</param>
    public sealed record EyeRectification(double[] K, double[] D, double[] R, double[] P, int Width, int Height)
    {
        internal static unsafe EyeRectification Of(depz_eye_rectification_t e)
        {
            var k = new double[9]; var d = new double[8]; var r = new double[9]; var p = new double[12];
            for (var i = 0; i < 9; i++) { k[i] = e.K[i]; r[i] = e.R[i]; }
            for (var i = 0; i < 8; i++) d[i] = e.D[i];
            for (var i = 0; i < 12; i++) p[i] = e.P[i];
            return new EyeRectification(k, d, r, p, e.width, e.height);
        }
    }

    public sealed unsafe partial class FramePacket
    {
        /// <summary>The calibration this frame was rectified with, its canvas on it: not changed by what the
        /// pipeline does after (a correction, a control, a recording's next calibration), so it describes
        /// this frame's images where <see cref="Pipeline.ActiveCalibration"/> may already be the next one;
        /// null for a frame that was not rectified (Python: FramePacket.calibration). The caller disposes it.</summary>
        public Calibration? Calibration
        {
            get
            {
                var st = NativeMethods.depz_frame_calibration(_f.Handle, out var c);
                if (st == NativeMethods.DEPZ_E_UNAVAILABLE) return null;
                Status.Check(st);
                return new Calibration(c);
            }
        }
    }

    public sealed partial class Calibration
    {
        static int EyeArg(Eye? eye) => eye.HasValue ? (int)eye.Value : NativeMethods.DEPZ_EYE_DEFAULT;

        /// <summary><c>focal · baseline / frame width</c>, metres: the number that turns a stereo model's
        /// pixel limits into distances at any frame size (depth = RangeFactorM · frame width /
        /// disparity), with the rectified focal length of <paramref name="rectifyAlpha"/> (null: the
        /// calibration's own). Null for a mono calibration or one without a usable geometry (Python:
        /// Calibration.range_factor_m).</summary>
        public double? RangeFactorM(double? rectifyAlpha = null)
        {
            if (rectifyAlpha is double a)
            {
                using var c = WithControl("rectify_alpha", a);
                return c.RangeFactorM();
            }
            var r = _info.range_factor_m;
            return double.IsFinite(r) && r > 0 ? r : null;
        }

        /// <summary>A new calibration ready to rectify onto a canvas of
        /// <paramref name="canvasWidth"/> x <paramref name="canvasHeight"/> (Python: the canvas of a
        /// pipeline): <paramref name="eyeSize"/> one eye as the camera delivers it (null: the
        /// calibration's image size), <paramref name="roi"/> a region of the rectified frame (null: all
        /// of it; a pinhole canvas only), <paramref name="rightShiftPx"/> the right eye's window this far
        /// to the left, <paramref name="eye"/> the eye depth and points are in (null: left). A canvas not
        /// above 0, a region outside the frame or larger than the canvas, a region on a wide-angle
        /// calibration's view window, the right eye of a mono calibration, eye sizes of another aspect
        /// ratio: DepzException(InvalidArgument). <paramref name="view"/> the view window of a wide-angle
        /// calibration (null: its default, the whole field straight ahead; ignored by a pinhole one;
        /// <see cref="View"/>). This calibration is not changed.</summary>
        public unsafe Calibration WithCanvas(int canvasWidth, int canvasHeight, (int Width, int Height)? eyeSize = null,
            InferenceRoi? roi = null, int rightShiftPx = 0, Eye? eye = null, ViewRequest? view = null)
        {
            depz_canvas_options_t o;
            NativeMethods.depz_canvas_options_init(&o);
            o.canvas_width = canvasWidth;
            o.canvas_height = canvasHeight;
            o.eye_width = eyeSize?.Width ?? 0;
            o.eye_height = eyeSize?.Height ?? 0;
            o.right_shift_px = rightShiftPx;
            o.eye = EyeArg(eye);
            if (view != null)
            {
                o.view_set = 1;
                o.view_projection = view.NativeProjection;
                o.view_coverage = view.Coverage;
                o.view_azimuth_deg = view.AzimuthDeg;
                o.view_elevation_deg = view.ElevationDeg;
            }
            depz_roi_t r;
            if (roi != null)
            {
                r = new depz_roi_t { struct_size = (uint)sizeof(depz_roi_t), x = roi.X, y = roi.Y, w = roi.W, h = roi.H, frame_width = roi.FrameWidth };
                o.roi = &r;
            }
            Status.Check(NativeMethods.depz_calibration_with_canvas(Handle, &o, out var h));
            return new Calibration(h);
        }

        /// <summary>Where the rectified eye sits in the canvas (Python: CanvasLayout); a calibration
        /// without a canvas: DepzException(InvalidState).</summary>
        public unsafe global::Depz.Camera.Sdk.CanvasLayout CanvasLayout()
        {
            depz_canvas_layout_t l = default;
            l.struct_size = (uint)sizeof(depz_canvas_layout_t);
            Status.Check(NativeMethods.depz_calibration_canvas_layout(Handle, &l));
            return global::Depz.Camera.Sdk.CanvasLayout.Of(l);
        }

        /// <summary>A pinhole eye's camera matrix, distortion, rectifying rotation and projection, as OpenCV
        /// names them (Python: Calibration.eye_rectification). A wide-angle lens has no pinhole model of its
        /// raw eye: DepzException(Unavailable), whichever eye is named; an eye that is neither, the right eye
        /// of a mono calibration: DepzException(InvalidArgument).</summary>
        public unsafe EyeRectification EyeRectification(Eye eye = Eye.Left)
        {
            depz_eye_rectification_t e = default;
            e.struct_size = (uint)sizeof(depz_eye_rectification_t);
            Status.Check(NativeMethods.depz_calibration_eye_rectification(Handle, (int)eye, &e));
            return global::Depz.Camera.Sdk.EyeRectification.Of(e);
        }

        /// <summary>The 3 x 4 projection (row major) of an eye on a pinhole canvas (null: the canvas's
        /// eye). A view window has none: DepzException(Unavailable); without a canvas: InvalidState.</summary>
        public unsafe double[] CanvasProjection(Eye? eye = null)
        {
            var p = new double[12];
            fixed (double* pp = p) Status.Check(NativeMethods.depz_calibration_canvas_projection(Handle, EyeArg(eye), pp));
            return p;
        }

        /// <summary>The canvas's remap of an eye (null: left); without a canvas: InvalidState.</summary>
        public unsafe global::Depz.Camera.Sdk.CanvasMap CanvasMap(Eye? eye = null)
        {
            var l = CanvasLayout();
            var n = l.CanvasWidth * l.CanvasHeight;
            var xy = new short[2 * n];
            var index = new ushort[n];
            fixed (short* px = xy)
            fixed (ushort* pi = index)
                Status.Check(NativeMethods.depz_calibration_canvas_map(Handle, EyeArg(eye), px, pi, (nuint)n));
            return new global::Depz.Camera.Sdk.CanvasMap(xy, index);
        }

        /// <summary>A raw eye (BGR8, rows packed, <paramref name="width"/> x <paramref name="height"/>)
        /// rectified onto the canvas (null eye: left): OpenCV's remap, bilinear, with the canvas's
        /// border; the canvas's BGR8 picture, rows packed. Bytes that are not such a picture:
        /// DepzException(InvalidArgument); without a canvas: InvalidState.</summary>
        public unsafe byte[] Rectify(ReadOnlySpan<byte> bgr, int width, int height, Eye? eye = null)
        {
            if (width <= 0 || height <= 0 || bgr.Length != 3L * width * height)
                throw new DepzException(ErrorCode.InvalidArgument, $"a BGR8 picture of {width}x{height} takes {3L * width * height} bytes, not {bgr.Length}");
            var l = CanvasLayout();
            var output = new byte[3 * l.CanvasWidth * l.CanvasHeight];
            fixed (byte* pin = bgr)
            fixed (byte* pout = output)
            {
                var img = new depz_image_t
                {
                    struct_size = (uint)sizeof(depz_image_t), data = pin, width = width, height = height,
                    stride_bytes = 3 * width, format = NativeMethods.DEPZ_PIX_BGR8,
                };
                Status.Check(NativeMethods.depz_calibration_rectify(Handle, EyeArg(eye), &img, pout, 3 * l.CanvasWidth));
            }
            return output;
        }

        /// <summary>Disparity on the canvas (canvas px, <paramref name="width"/> x
        /// <paramref name="height"/>, row by row) to depth in metres: z = f · B / d on a pinhole canvas,
        /// on a view window its depth kind (z on a plane, else the range); 0 where there is none (Python:
        /// Calibration.disparity_to_depth). A mono calibration: DepzException(Unavailable).</summary>
        public unsafe float[] DisparityToDepth(ReadOnlySpan<float> disparity, int width, int height)
        {
            var output = Floats(disparity.Length, width, height, 1);
            fixed (float* pd = disparity)
            fixed (float* po = output)
                Status.Check(NativeMethods.depz_calibration_disparity_to_depth(Handle, pd, width, height, po));
            return output;
        }

        /// <summary>Depth (m, <paramref name="width"/> x <paramref name="height"/>) to points (x, y, z
        /// per pixel, row by row) in the rectified frame of the canvas eye (X right, Y down, Z forward);
        /// a map of the canvas's valid size is its valid region (Python: Calibration.depth_to_point_cloud).
        /// A pinhole canvas not made yet: DepzException(InvalidState).</summary>
        public unsafe float[] DepthToPointCloud(ReadOnlySpan<float> depth, int width, int height)
        {
            var output = Floats(depth.Length, width, height, 3);
            fixed (float* pd = depth)
            fixed (float* po = output)
                Status.Check(NativeMethods.depz_calibration_depth_to_point_cloud(Handle, pd, width, height, po));
            return output;
        }

        static float[] Floats(int count, int width, int height, int per)
        {
            if (width <= 0 || height <= 0 || count != (long)width * height)
                throw new DepzException(ErrorCode.InvalidArgument, $"{count} values for a map of {width}x{height}");
            return new float[(long)width * height * per];
        }
    }
}
