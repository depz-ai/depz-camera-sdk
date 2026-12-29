// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using AOT;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>What the pipeline tells its stages before the first frame and after each
    /// change (Python: StageGeometry).</summary>
    public sealed record StageGeometry(int CanvasWidth, int CanvasHeight, double Fx, double Fy, double Cx, double Cy,
        double BaselineM, (int Left, int Right) EyeRotationsDeg, bool EyesSwapped, bool IsStereo, bool IsRectified)
    {
        /// <summary>The canvas intrinsics are known.</summary>
        public bool HasIntrinsics => !double.IsNaN(Fx) && !double.IsNaN(Fy);

        /// <summary>On a wide-angle camera's view window without a projection (Fx, Fy NaN: a
        /// cylinder, sphere or stereographic window) its pixels per radian at the centre (1 / pitch):
        /// the focal length of a pinhole with the same angular resolution there. NaN on a pinhole canvas.
        /// Python: StageGeometry.px_per_rad_x.</summary>
        public double PxPerRadX { get; init; } = double.NaN;

        /// <summary>As <see cref="PxPerRadX"/>, vertically (the same: one angular pitch on both
        /// axes). Python: StageGeometry.px_per_rad_y.</summary>
        public double PxPerRadY { get; init; } = double.NaN;

        /// <summary>The eye the intrinsics, depth and point cloud are in: left, or right when a stage
        /// asked for that eye alone (<see cref="CanvasRequest.Eyes"/>). Python: StageGeometry.eye.</summary>
        public Eye Eye { get; init; } = Eye.Left;

        /// <summary>Where the rectified eye sits in the canvas (as
        /// <see cref="Calibration.CanvasLayout"/> gives it) when the pipeline rectifies; null for a
        /// source without a calibration (a program's own). Python: StageGeometry.layout.</summary>
        public CanvasLayout? Layout { get; init; }
    }

    /// <summary>What a stage asks the pipeline to rectify onto (Python: CanvasRequest; <see
    /// cref="Stage.RequestedCanvas"/>): a canvas of Width x Height px (a model's input). The requests of
    /// a pipeline's stages must agree on size, region and shift (Start fails with
    /// DepzException(InvalidArgument) otherwise); the eyes are their union.</summary>
    public sealed record CanvasRequest(int Width, int Height)
    {
        /// <summary>The eyes the stage reads: both (the default), or one (a monocular model: depth and
        /// point cloud are then in that eye's rectified frame). Empty: Start fails
        /// (InvalidArgument).</summary>
        public IReadOnlyList<Eye> Eyes { get; init; } = new[] { Eye.Left, Eye.Right };

        /// <summary>A region of the rectified frame instead of the whole frame; null: the whole frame.</summary>
        public InferenceRoi? Region { get; init; }

        /// <summary>Both eyes only: the right eye's window this many px to the left of the left eye's (a
        /// disparity offset).</summary>
        public int RightShiftPx { get; init; }

        /// <summary>The eye the canvas's intrinsics, depth and cloud are in: right when the stage reads
        /// the right eye alone, else left.</summary>
        public Eye Eye => Eyes.Count == 1 && Eyes[0] == Eye.Right ? Eye.Right : Eye.Left;
    }

    /// <summary>The frame a stage gets in Process (Python: StageFrame): it reads the frame's
    /// images and adds its own. Valid only inside the Process call.</summary>
    public sealed unsafe class StageFrame
    {
        private readonly depz_frame_handle _lent;
        private readonly FrameRef _ref;
        private bool _done;

        internal StageFrame(IntPtr frame)
        {
            _lent = new depz_frame_handle(frame, false);
            _ref = new FrameRef(_lent, lent: true);
        }

        internal void End() { _done = true; _lent.SetHandleAsInvalid(); }

        private void Check()
        {
            if (_done) throw new ObjectDisposedException(nameof(StageFrame), "a StageFrame is valid only inside Process");
        }

        /// <summary>An image of the frame by kind; null when it does not carry it. The view is
        /// valid only inside Process.</summary>
        public ImageView? Image(ImageKind kind)
        {
            Check();
            depz_image_t img;
            img.struct_size = (uint)sizeof(depz_image_t);
            var st = NativeMethods.depz_frame_image(_lent, (int)kind, &img);
            if (st == NativeMethods.DEPZ_E_UNAVAILABLE) return null;   // the frame does not carry it
            Status.Check(st);
            return new ImageView(_ref, img);
        }

        /// <summary>The frame's number.</summary>
        public long FrameNumber
        {
            get
            {
                Check();
                depz_frame_info_t i;
                i.struct_size = (uint)sizeof(depz_frame_info_t);
                Status.Check(NativeMethods.depz_frame_info(_lent, &i));
                return i.frame_number;
            }
        }

        /// <summary>Puts an image into the frame (copied); one of this kind is replaced.</summary>
        public void PutImage(ImageKind kind, ReadOnlySpan<byte> pixels, int width, int height, PixelFormat format, int strideBytes = 0)
        {
            Check();
            var bpp = format == PixelFormat.Bgr8 ? 3 : format == PixelFormat.F32 ? 4 : 12;
            var stride = strideBytes == 0 ? width * bpp : strideBytes;
            if (width <= 0 || height <= 0 || stride < (long)width * bpp || pixels.Length < (long)stride * (height - 1) + (long)width * bpp)
                throw new ArgumentException("pixels, width, height and stride do not describe the image");
            fixed (byte* p = pixels)
            {
                var img = new depz_image_t
                {
                    struct_size = (uint)sizeof(depz_image_t), data = p, width = width, height = height,
                    stride_bytes = stride, format = (int)format,
                };
                Status.Check(NativeMethods.depz_frame_put_image(_lent, (int)kind, &img));
            }
        }

        /// <summary>Puts a float image (F32) into the frame (copied).</summary>
        public void PutImage(ImageKind kind, ReadOnlySpan<float> values, int width, int height) =>
            PutImage(kind, MemoryMarshal.AsBytes(values), width, height, PixelFormat.F32);
    }

    /// <summary>A stage of a pipeline (Python: Stage): a program's own stage over the C ABI's
    /// stage callbacks, or the SDK's depth stage (<see cref="DepthStage"/>). The pipeline
    /// calls a stage on its own thread, one call at a time; an exception fails the frame
    /// with its code (a DepzException's own; any other exception's by its type: timeout, not_found, io_error, ...).</summary>
    public abstract class Stage : IDisposable
    {
        private depz_stage_handle? _native;

        /// <summary>Unique within a pipeline: "my_filter".</summary>
        public abstract string Name { get; }

        /// <summary>The streams this stage adds.</summary>
        public virtual Streams Streams => Streams.None;

        /// <summary>Before the first frame and after each change of geometry.</summary>
        public virtual void Prepare(StageGeometry geometry) { }

        /// <summary>The canvas the stage needs (<see cref="CanvasRequest"/>), or null when any will do
        /// (the default). Asked on Start's thread before Prepare, never per frame; an exception fails
        /// Start with its code. Python: requested_canvas.</summary>
        public virtual CanvasRequest? RequestedCanvas() => null;

        /// <summary>Every frame, in the order of the pipeline's stages: reads the frame and adds to it.</summary>
        public abstract void Process(StageFrame frame);

        /// <summary>Its controls (scope Stage with its name).</summary>
        public virtual IReadOnlyList<Control> Controls() => Array.Empty<Control>();

        /// <summary>Sets one of its controls (a number).</summary>
        public virtual void ControlSet(string name, double value) =>
            throw new DepzException(ErrorCode.NotFound, $"no control {name}", new Dictionary<string, object?> { ["name"] = name });

        /// <summary>Sets one of its controls (an enum of words).</summary>
        public virtual void ControlSet(string name, string value) =>
            throw new DepzException(ErrorCode.NotFound, $"no control {name}", new Dictionary<string, object?> { ["name"] = name });

        /// <summary>What it is, a JSON object; default {"name": Name}.</summary>
        public virtual IReadOnlyDictionary<string, object?> Info() => new Dictionary<string, object?> { ["name"] = Name };

        /// <summary>The stage's info() as the library reports it.</summary>
        public string InfoJson()
        {
            var h = Native;
            unsafe { return Status.Text((b, c, n) => NativeMethods.depz_stage_info(h, b, c, n)); }
        }

        internal depz_stage_handle Native => _native ??= CreateNative();

        internal virtual unsafe depz_stage_handle CreateNative()
        {
            var name = Utf8.Bytes(Name);
            depz_stage_vtable_t vt = default;
            vt.struct_size = (uint)sizeof(depz_stage_vtable_t);
            vt.streams = (uint)Streams;
            vt.prepare = Callbacks.PreparePtr;
            vt.process = Callbacks.ProcessPtr;
            vt.control_count = Callbacks.ControlCountPtr;
            vt.control_at = Callbacks.ControlAtPtr;
            vt.control_enum_member = Callbacks.EnumMemberPtr;
            vt.control_set_number = Callbacks.SetNumberPtr;
            vt.control_set_text = Callbacks.SetTextPtr;
            vt.info = Callbacks.InfoPtr;
            vt.release = Callbacks.ReleasePtr;
            vt.requested_canvas = Callbacks.RequestedCanvasPtr;
            vt.user = UserPtr.Alloc(this);
            fixed (byte* pn = name)
            {
                vt.name = pn;
                var st = NativeMethods.depz_stage_create(&vt, out var h);
                if (st != NativeMethods.DEPZ_OK)
                {
                    UserPtr.Free(vt.user);
                    throw Status.Failure(st);
                }
                return h;
            }
        }

        /// <summary>Releases this object's reference of the native stage (a pipeline keeps its own).</summary>
        public void Dispose() => _native?.Dispose();

        internal static unsafe class Callbacks
        {
            private static readonly NativeMethods.depz_stage_vtable_t_prepare PrepareFn = OnPrepare;
            private static readonly NativeMethods.depz_stage_vtable_t_process ProcessFn = OnProcess;
            private static readonly NativeMethods.depz_stage_vtable_t_control_count CountFn = OnControlCount;
            private static readonly NativeMethods.depz_stage_vtable_t_control_at AtFn = OnControlAt;
            private static readonly NativeMethods.depz_stage_vtable_t_control_enum_member MemberFn = OnEnumMember;
            private static readonly NativeMethods.depz_stage_vtable_t_control_set_number NumberFn = OnSetNumber;
            private static readonly NativeMethods.depz_stage_vtable_t_control_set_text TextFn = OnSetText;
            private static readonly NativeMethods.depz_stage_vtable_t_info InfoFn = OnInfo;
            private static readonly NativeMethods.depz_stage_vtable_t_release ReleaseFn = OnRelease;
            private static readonly NativeMethods.depz_stage_vtable_t_requested_canvas RequestedCanvasFn = OnRequestedCanvas;
            internal static readonly IntPtr PreparePtr = Marshal.GetFunctionPointerForDelegate(PrepareFn);
            internal static readonly IntPtr ProcessPtr = Marshal.GetFunctionPointerForDelegate(ProcessFn);
            internal static readonly IntPtr ControlCountPtr = Marshal.GetFunctionPointerForDelegate(CountFn);
            internal static readonly IntPtr ControlAtPtr = Marshal.GetFunctionPointerForDelegate(AtFn);
            internal static readonly IntPtr EnumMemberPtr = Marshal.GetFunctionPointerForDelegate(MemberFn);
            internal static readonly IntPtr SetNumberPtr = Marshal.GetFunctionPointerForDelegate(NumberFn);
            internal static readonly IntPtr SetTextPtr = Marshal.GetFunctionPointerForDelegate(TextFn);
            internal static readonly IntPtr InfoPtr = Marshal.GetFunctionPointerForDelegate(InfoFn);
            internal static readonly IntPtr ReleasePtr = Marshal.GetFunctionPointerForDelegate(ReleaseFn);
            internal static readonly IntPtr RequestedCanvasPtr = Marshal.GetFunctionPointerForDelegate(RequestedCanvasFn);

            [MonoPInvokeCallback(typeof(NativeMethods.depz_stage_vtable_t_prepare))]
            internal static int OnPrepare(void* user, depz_stage_geometry_t* g)
            {
                try
                {
                    // eye, the layout and px_per_rad_x / _y are appended: an older library's struct ends before them
                    var perRad = g->struct_size >= (uint)sizeof(depz_stage_geometry_t);
                    var layoutAt = (uint)((byte*)&g->px_per_rad_x - (byte*)g);
                    var withLayout = g->struct_size >= layoutAt && g->has_layout != 0;
                    var withEye = g->struct_size > (uint)((byte*)&g->eye - (byte*)g);
                    UserPtr.Get<Stage>(user).Prepare(new StageGeometry(g->canvas_width, g->canvas_height, g->fx, g->fy,
                        g->cx, g->cy, g->baseline_m, (g->eye_rotations_deg[0], g->eye_rotations_deg[1]),
                        g->eyes_swapped != 0, g->is_stereo != 0, g->is_rectified != 0)
                    {
                        PxPerRadX = perRad ? g->px_per_rad_x : double.NaN,
                        PxPerRadY = perRad ? g->px_per_rad_y : double.NaN,
                        Eye = withEye && g->eye == NativeMethods.DEPZ_EYE_RIGHT ? Eye.Right : Eye.Left,
                        Layout = withLayout
                            ? new CanvasLayout(g->layout_scale, g->layout_valid_w, g->layout_valid_h, g->layout_pad_x, g->layout_pad_y,
                                g->layout_eye_w, g->layout_eye_h, g->layout_frame_x, g->layout_frame_y, g->layout_frame_w,
                                g->layout_frame_h, g->layout_right_shift_px, g->layout_eye == NativeMethods.DEPZ_EYE_RIGHT ? Eye.Right : Eye.Left)
                            {
                                CanvasWidth = g->layout_canvas_width, CanvasHeight = g->layout_canvas_height,
                                IsView = g->layout_is_view != 0, IsBorderReplicate = g->layout_is_border_replicate != 0,
                            }
                            : null,
                    });
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_stage_vtable_t_process))]
            private static int OnProcess(void* user, IntPtr f)
            {
                var frame = new StageFrame(f);
                try
                {
                    UserPtr.Get<Stage>(user).Process(frame);
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
                finally { frame.End(); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_stage_vtable_t_control_count))]
            private static nuint OnControlCount(void* user)
            {
                try { return Status.Counted(UserPtr.Get<Stage>(user).Controls().Count); }
                catch (Exception ex) { Status.FromException(ex); return 0; }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_stage_vtable_t_control_at))]
            private static int OnControlAt(void* user, nuint i, depz_control_t* o)
            {
                try
                {
                    var list = UserPtr.Get<Stage>(user).Controls();
                    if (i >= (nuint)list.Count) return NativeMethods.DEPZ_E_INVALID_ARGUMENT;
                    list[(int)i].To(o);
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_stage_vtable_t_control_enum_member))]
            private static int OnEnumMember(void* user, byte* name, nuint i, depz_enum_member_t* o)
            {
                try
                {
                    var n = Utf8.Read(name);
                    foreach (var c in UserPtr.Get<Stage>(user).Controls())
                    {
                        if (c.Name != n || i >= (nuint)c.EnumValues.Count) continue;
                        c.EnumValues[(int)i].To(o);
                        return NativeMethods.DEPZ_OK;
                    }
                    throw new DepzException(ErrorCode.InvalidArgument, $"no member {i} of {n}");
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_stage_vtable_t_control_set_number))]
            private static int OnSetNumber(void* user, byte* name, double value)
            {
                try
                {
                    UserPtr.Get<Stage>(user).ControlSet(Utf8.Read(name), value);
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_stage_vtable_t_control_set_text))]
            private static int OnSetText(void* user, byte* name, byte* value)
            {
                try
                {
                    UserPtr.Get<Stage>(user).ControlSet(Utf8.Read(name), Utf8.Read(value));
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_stage_vtable_t_info))]
            private static int OnInfo(void* user, byte* buf, nuint cap, nuint* needed)
            {
                try { return Utf8.WriteBuffer(Json.Write(UserPtr.Get<Stage>(user).Info()), buf, cap, needed); }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_stage_vtable_t_release))]
            private static void OnRelease(void* user) => UserPtr.Free(user);

            [MonoPInvokeCallback(typeof(NativeMethods.depz_stage_vtable_t_requested_canvas))]
            private static int OnRequestedCanvas(void* user, depz_canvas_request_t* req, int* wanted)
            {
                try
                {
                    var r = UserPtr.Get<Stage>(user).RequestedCanvas();
                    if (r == null) return NativeMethods.DEPZ_OK;
                    req->width = r.Width;
                    req->height = r.Height;
                    uint eyes = 0;
                    foreach (var e in r.Eyes)
                        eyes |= e == Eye.Right ? (uint)NativeMethods.DEPZ_CANVAS_EYE_RIGHT : (uint)NativeMethods.DEPZ_CANVAS_EYE_LEFT;
                    req->eyes = eyes;
                    if (r.Region is { } roi)
                    {
                        req->has_region = 1;
                        req->region_x = roi.X;
                        req->region_y = roi.Y;
                        req->region_w = roi.W;
                        req->region_h = roi.H;
                        req->region_frame_width = roi.FrameWidth;
                    }
                    req->right_shift_px = r.RightShiftPx;
                    *wanted = 1;
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }
        }
    }

    /// <summary>The SDK's depth stage, named "depth": runs a model on every frame's canvas
    /// pair and adds disparity (or depth), depth and the point cloud (Python: DepthStage).
    /// Its region, disparity offset and mono eye are the pipeline config's.</summary>
    public sealed class DepthStage : Stage
    {
        /// <summary>A depth stage on a loaded model (it takes a reference of it).</summary>
        public DepthStage(Inference inference) { Inference = inference ?? throw new ArgumentNullException(nameof(inference)); }

        /// <summary>The model it runs.</summary>
        public Inference Inference { get; }

        /// <inheritdoc/>
        public override string Name => "depth";

        /// <inheritdoc/>
        public override Streams Streams => Streams.Disparity | Streams.Depth | Streams.Cloud;

        /// <summary>Runs natively: never called.</summary>
        public override void Process(StageFrame frame) =>
            throw new DepzException(ErrorCode.InvalidState, "the depth stage runs in the library");

        internal override depz_stage_handle CreateNative()
        {
            Status.Check(NativeMethods.depz_depth_stage_create(Inference.Handle, out var h));
            return h;
        }

        /// <summary>Makes a monocular model's depth metres from known distances: points (X, Y,
        /// DistanceM), pixels of the last result's depth map (<see cref="FramePacket.Depth"/>: the
        /// canvas's valid region; a point is in the pixel floor(X + 0.5), floor(Y + 0.5)) and the
        /// true distance there, metres. A relative model (<see cref="ModelInfo.DepthOutput"/>
        /// "relative_inverse") gets depth_scale and depth_offset by least squares in inverse depth
        /// (2 points or more, at different depths); a metric one a trim of depth_scale (1 point or
        /// more; the offset back to 0). Set between frames as the controls of
        /// <see cref="ControlScope.Inference"/> of the pipeline that runs the stage (not recorded: a
        /// replay starts at the defaults); <see cref="PipelineInfo.DepthScaleKind"/> becomes
        /// "user_scaled". Returns the controls set: {"depth_scale": s, "depth_offset": o}.
        /// Refused, nothing changed: DepzException(InvalidArgument) with Details["reason"]
        /// stereo_model (a stereo model: its depth is metres from the calibration),
        /// too_few_points, invalid_point, point_outside, no_depth_at_point, fit_out_of_range
        /// (contracts/errors.json); InvalidState before the stage's first result; Unavailable for a
        /// model without the two controls (a program's own model that lists none). Python:
        /// DepthStage.fit_depth_scale.</summary>
        public unsafe IReadOnlyDictionary<string, double> FitDepthScale(IEnumerable<(double X, double Y, double DistanceM)> points)
        {
            if (points == null) throw new ArgumentNullException(nameof(points));
            var pts = new List<depz_scale_point_t>();
            foreach (var p in points)
                pts.Add(new depz_scale_point_t { struct_size = (uint)sizeof(depz_scale_point_t), x = p.X, y = p.Y, distance_m = p.DistanceM });
            var arr = pts.ToArray();
            depz_depth_scale_t o;
            o.struct_size = (uint)sizeof(depz_depth_scale_t);
            fixed (depz_scale_point_t* pp = arr)
                Status.Check(NativeMethods.depz_depth_stage_fit_scale(Native, pp, (nuint)arr.Length, &o));
            return ScaleOf(o);
        }

        /// <summary>The model's depth_scale / depth_offset back to their defaults
        /// (<see cref="PipelineInfo.DepthScaleKind"/> back to "metric" / "relative"); returns them,
        /// as <see cref="FitDepthScale"/>. A stereo model: DepzException(InvalidArgument),
        /// Details["reason"] stereo_model. Python: DepthStage.reset_depth_scale.</summary>
        public unsafe IReadOnlyDictionary<string, double> ResetDepthScale()
        {
            depz_depth_scale_t o;
            o.struct_size = (uint)sizeof(depz_depth_scale_t);
            Status.Check(NativeMethods.depz_depth_stage_reset_scale(Native, &o));
            return ScaleOf(o);
        }

        private static IReadOnlyDictionary<string, double> ScaleOf(depz_depth_scale_t o) =>
            new Dictionary<string, double> { ["depth_scale"] = o.depth_scale, ["depth_offset"] = o.depth_offset };
    }
}
