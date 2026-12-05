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
        double BaselineM, int EyeRotationDeg, bool IsStereo, bool IsRectified)
    {
        /// <summary>The canvas intrinsics are known.</summary>
        public bool HasIntrinsics => !double.IsNaN(Fx) && !double.IsNaN(Fy);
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
            if (NativeMethods.depz_frame_image(_lent, (int)kind, &img) != NativeMethods.DEPZ_OK) return null;
            return new ImageView(_ref, img);
        }

        /// <summary>The frame's number, times and eye.</summary>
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
            if (width <= 0 || height <= 0 || stride < width * bpp || pixels.Length < stride * (height - 1) + width * bpp)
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
            vt.control_set_number = Callbacks.SetNumberPtr;
            vt.control_set_text = Callbacks.SetTextPtr;
            vt.info = Callbacks.InfoPtr;
            vt.release = Callbacks.ReleasePtr;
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
            private static readonly NativeMethods.depz_stage_vtable_t_control_set_number NumberFn = OnSetNumber;
            private static readonly NativeMethods.depz_stage_vtable_t_control_set_text TextFn = OnSetText;
            private static readonly NativeMethods.depz_stage_vtable_t_info InfoFn = OnInfo;
            private static readonly NativeMethods.depz_stage_vtable_t_release ReleaseFn = OnRelease;
            internal static readonly IntPtr PreparePtr = Marshal.GetFunctionPointerForDelegate(PrepareFn);
            internal static readonly IntPtr ProcessPtr = Marshal.GetFunctionPointerForDelegate(ProcessFn);
            internal static readonly IntPtr ControlCountPtr = Marshal.GetFunctionPointerForDelegate(CountFn);
            internal static readonly IntPtr ControlAtPtr = Marshal.GetFunctionPointerForDelegate(AtFn);
            internal static readonly IntPtr SetNumberPtr = Marshal.GetFunctionPointerForDelegate(NumberFn);
            internal static readonly IntPtr SetTextPtr = Marshal.GetFunctionPointerForDelegate(TextFn);
            internal static readonly IntPtr InfoPtr = Marshal.GetFunctionPointerForDelegate(InfoFn);
            internal static readonly IntPtr ReleasePtr = Marshal.GetFunctionPointerForDelegate(ReleaseFn);

            [MonoPInvokeCallback(typeof(NativeMethods.depz_stage_vtable_t_prepare))]
            private static int OnPrepare(void* user, depz_stage_geometry_t* g)
            {
                try
                {
                    UserPtr.Get<Stage>(user).Prepare(new StageGeometry(g->canvas_width, g->canvas_height, g->fx, g->fy,
                        g->cx, g->cy, g->baseline_m, g->eye_rotation_deg, g->is_stereo != 0, g->is_rectified != 0));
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
                try { return (nuint)UserPtr.Get<Stage>(user).Controls().Count; }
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
    }
}
