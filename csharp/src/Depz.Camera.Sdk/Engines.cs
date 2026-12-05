// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using AOT;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>The element type of a tensor.</summary>
    public enum TensorType
    {
        /// <summary>float32.</summary>
        F32 = NativeMethods.DEPZ_TENSOR_F32,
        /// <summary>float16.</summary>
        F16 = NativeMethods.DEPZ_TENSOR_F16,
        /// <summary>uint8.</summary>
        U8 = NativeMethods.DEPZ_TENSOR_U8,
        /// <summary>int32.</summary>
        I32 = NativeMethods.DEPZ_TENSOR_I32,
        /// <summary>int64.</summary>
        I64 = NativeMethods.DEPZ_TENSOR_I64,
    }

    /// <summary>A model input's type and shape (-1: a dimension of any size).</summary>
    public sealed record TensorSpec(TensorType Type, IReadOnlyList<long> Shape);

    /// <summary>A dense row-major tensor over memory it does not own: the library's (inside an
    /// engine's Run: valid only during the call) or a pinned array (<see cref="FromArray{T}"/>:
    /// valid until disposed).</summary>
    public sealed unsafe class Tensor : IDisposable
    {
        private readonly byte* _data;
        private readonly int _size;
        private GCHandle _pin;
        private bool _valid = true;

        internal Tensor(depz_tensor_t t)
        {
            Type = (TensorType)t.type;
            var shape = new long[t.rank];
            for (var i = 0; i < t.rank; i++) shape[i] = t.shape[i];
            Shape = shape;
            _data = (byte*)t.data;
            _size = checked((int)t.size_bytes);
        }

        private Tensor(TensorType type, long[] shape, GCHandle pin, int size)
        {
            Type = type;
            Shape = shape;
            _pin = pin;
            _data = (byte*)pin.AddrOfPinnedObject();
            _size = size;
        }

        /// <summary>A tensor over a managed array, pinned until Dispose.</summary>
        public static Tensor FromArray<T>(T[] data, TensorType type, params long[] shape) where T : unmanaged
        {
            var pin = GCHandle.Alloc(data, GCHandleType.Pinned);
            return new Tensor(type, shape, pin, data.Length * sizeof(T));
        }

        /// <summary>The element type.</summary>
        public TensorType Type { get; }
        /// <summary>The shape.</summary>
        public IReadOnlyList<long> Shape { get; }

        /// <summary>The bytes (writable: an engine writes its outputs here).</summary>
        public Span<byte> Bytes
        {
            get
            {
                if (!_valid) throw new ObjectDisposedException(nameof(Tensor));
                return new Span<byte>(_data, _size);
            }
        }

        /// <summary>The elements as T.</summary>
        public Span<T> As<T>() where T : unmanaged => MemoryMarshal.Cast<byte, T>(Bytes);

        internal void End() => _valid = false;

        internal depz_tensor_t Native()
        {
            if (!_valid) throw new ObjectDisposedException(nameof(Tensor));
            var t = new depz_tensor_t { struct_size = (uint)sizeof(depz_tensor_t), type = (int)Type, rank = Shape.Count, data = _data, size_bytes = (nuint)_size };
            for (var i = 0; i < Shape.Count && i < 8; i++) t.shape[i] = Shape[i];
            return t;
        }

        /// <summary>Unpins the array.</summary>
        public void Dispose()
        {
            _valid = false;
            if (_pin.IsAllocated) _pin.Free();
        }
    }

    /// <summary>A model file loaded on a program's engine (see <see cref="InferenceEngine"/>).</summary>
    public abstract class EngineSession : IDisposable
    {
        /// <summary>The model's inputs, in declared order.</summary>
        public abstract IReadOnlyList<TensorSpec> Inputs { get; }

        /// <summary>The model's outputs, in declared order (what Run writes; -1: a dimension
        /// of any size). Empty: the engine lists none (<see cref="ModelSession.RunOutputs"/>
        /// then has nothing to allocate).</summary>
        public virtual IReadOnlyList<TensorSpec> Outputs => Array.Empty<TensorSpec>();

        /// <summary>One run: reads the inputs and writes the outputs' bytes (buffers of the
        /// library, of the sizes the model gives). Blocks.</summary>
        public abstract void Run(IReadOnlyList<Tensor> inputs, IReadOnlyList<Tensor> outputs);

        /// <summary>The runs worth making at once.</summary>
        public virtual int ParallelRuns => 1;

        /// <summary>Frees the session.</summary>
        public virtual void Dispose() { }
    }

    /// <summary>A program's own inference engine over the C ABI's engine callbacks (Python:
    /// InferenceEngine). Registered, it is one more engine of DescribeEngines and of
    /// <see cref="ModelSession.Open"/>, by its slug (the registry is the process's).</summary>
    public abstract class InferenceEngine
    {
        /// <summary>"my-npu": unique among the engines.</summary>
        public abstract string Slug { get; }
        /// <summary>The runtime ("custom").</summary>
        public virtual string Kind => "custom";
        /// <summary>Comma-separated: "fp32,fp16".</summary>
        public virtual string Precisions => "fp32";
        /// <summary>Whether this host can run it now.</summary>
        public virtual bool IsAvailable() => true;

        /// <summary>Loads a model file with the engine's options (a JSON object, empty for none).</summary>
        public abstract EngineSession Open(string modelPath, IReadOnlyDictionary<string, object?> options);

        /// <summary>Adds an engine to the process's registry. A slug that is taken: InvalidArgument.</summary>
        public static unsafe void Register(InferenceEngine engine)
        {
            var slug = Utf8.Bytes(engine.Slug);
            var kind = Utf8.Bytes(engine.Kind);
            var prec = Utf8.Bytes(engine.Precisions);
            depz_engine_vtable_t vt = default;
            vt.struct_size = (uint)sizeof(depz_engine_vtable_t);
            vt.is_available = Callbacks.IsAvailablePtr;
            vt.open = Callbacks.OpenPtr;
            vt.open_with_options = Callbacks.OpenWithOptionsPtr;
            vt.input_count = Callbacks.InputCountPtr;
            vt.input_at = Callbacks.InputAtPtr;
            vt.output_count = Callbacks.OutputCountPtr;
            vt.output_at = Callbacks.OutputAtPtr;
            vt.run = Callbacks.RunPtr;
            vt.parallel_runs = Callbacks.ParallelRunsPtr;
            vt.close = Callbacks.ClosePtr;
            vt.release = Callbacks.ReleasePtr;
            vt.user = UserPtr.Alloc(engine);
            fixed (byte* ps = slug) fixed (byte* pk = kind) fixed (byte* pp = prec)
            {
                vt.slug = ps;
                vt.kind = pk;
                vt.precisions = pp;
                var st = NativeMethods.depz_engine_register(&vt);
                if (st != NativeMethods.DEPZ_OK)
                {
                    UserPtr.Free(vt.user);
                    throw Status.Failure(st);
                }
            }
        }

        /// <summary>Takes an engine out of the registry; its open sessions stay valid.</summary>
        public static unsafe void Unregister(string slug)
        {
            var s = Utf8.Bytes(slug);
            fixed (byte* p = s) Status.Check(NativeMethods.depz_engine_unregister(p));
        }

        internal static unsafe class Callbacks
        {
            private static readonly NativeMethods.depz_engine_vtable_t_is_available IsAvailableFn = OnIsAvailable;
            private static readonly NativeMethods.depz_engine_vtable_t_open OpenFn = OnOpen;
            private static readonly NativeMethods.depz_engine_vtable_t_open_with_options OpenWithOptionsFn = OnOpenWithOptions;
            private static readonly NativeMethods.depz_engine_vtable_t_input_count InputCountFn = OnInputCount;
            private static readonly NativeMethods.depz_engine_vtable_t_input_at InputAtFn = OnInputAt;
            private static readonly NativeMethods.depz_engine_vtable_t_output_count OutputCountFn = OnOutputCount;
            private static readonly NativeMethods.depz_engine_vtable_t_output_at OutputAtFn = OnOutputAt;
            private static readonly NativeMethods.depz_engine_vtable_t_run RunFn = OnRun;
            private static readonly NativeMethods.depz_engine_vtable_t_parallel_runs ParallelRunsFn = OnParallelRuns;
            private static readonly NativeMethods.depz_engine_vtable_t_close CloseFn = OnClose;
            private static readonly NativeMethods.depz_engine_vtable_t_release ReleaseFn = OnRelease;
            internal static readonly IntPtr IsAvailablePtr = Marshal.GetFunctionPointerForDelegate(IsAvailableFn);
            internal static readonly IntPtr OpenPtr = Marshal.GetFunctionPointerForDelegate(OpenFn);
            internal static readonly IntPtr OpenWithOptionsPtr = Marshal.GetFunctionPointerForDelegate(OpenWithOptionsFn);
            internal static readonly IntPtr InputCountPtr = Marshal.GetFunctionPointerForDelegate(InputCountFn);
            internal static readonly IntPtr InputAtPtr = Marshal.GetFunctionPointerForDelegate(InputAtFn);
            internal static readonly IntPtr OutputCountPtr = Marshal.GetFunctionPointerForDelegate(OutputCountFn);
            internal static readonly IntPtr OutputAtPtr = Marshal.GetFunctionPointerForDelegate(OutputAtFn);
            internal static readonly IntPtr RunPtr = Marshal.GetFunctionPointerForDelegate(RunFn);
            internal static readonly IntPtr ParallelRunsPtr = Marshal.GetFunctionPointerForDelegate(ParallelRunsFn);
            internal static readonly IntPtr ClosePtr = Marshal.GetFunctionPointerForDelegate(CloseFn);
            internal static readonly IntPtr ReleasePtr = Marshal.GetFunctionPointerForDelegate(ReleaseFn);

            [MonoPInvokeCallback(typeof(NativeMethods.depz_engine_vtable_t_is_available))]
            private static int OnIsAvailable(void* user)
            {
                try { return UserPtr.Get<InferenceEngine>(user).IsAvailable() ? 1 : 0; }
                catch (Exception ex) { Status.FromException(ex); return 0; }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_engine_vtable_t_open))]
            private static int OnOpen(void* user, byte* path, void** session) => OnOpenWithOptions(user, path, null, session);

            [MonoPInvokeCallback(typeof(NativeMethods.depz_engine_vtable_t_open_with_options))]
            private static int OnOpenWithOptions(void* user, byte* path, byte* options, void** session)
            {
                try
                {
                    var opts = options == null ? new Dictionary<string, object?>() : Json.ParseDetails(Utf8.Read(options));
                    var s = UserPtr.Get<InferenceEngine>(user).Open(Utf8.Read(path), opts)
                            ?? throw new DepzException(ErrorCode.Internal, "Open gave no session");
                    *session = UserPtr.Alloc(s);
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_engine_vtable_t_input_count))]
            private static nuint OnInputCount(void* session)
            {
                try { return (nuint)UserPtr.Get<EngineSession>(session).Inputs.Count; }
                catch (Exception ex) { Status.FromException(ex); return 0; }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_engine_vtable_t_input_at))]
            private static int OnInputAt(void* session, nuint i, depz_tensor_t* o)
            {
                try { return Spec(UserPtr.Get<EngineSession>(session).Inputs, i, o); }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_engine_vtable_t_output_count))]
            private static nuint OnOutputCount(void* session)
            {
                try { return (nuint)UserPtr.Get<EngineSession>(session).Outputs.Count; }
                catch (Exception ex) { Status.FromException(ex); return 0; }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_engine_vtable_t_output_at))]
            private static int OnOutputAt(void* session, nuint i, depz_tensor_t* o)
            {
                try { return Spec(UserPtr.Get<EngineSession>(session).Outputs, i, o); }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            private static int Spec(IReadOnlyList<TensorSpec> specs, nuint i, depz_tensor_t* o)
            {
                if (i >= (nuint)specs.Count) return NativeMethods.DEPZ_E_INVALID_ARGUMENT;
                var spec = specs[(int)i];
                o->type = (int)spec.Type;
                o->rank = spec.Shape.Count;
                for (var d = 0; d < spec.Shape.Count && d < 8; d++) o->shape[d] = spec.Shape[d];
                o->data = null;
                o->size_bytes = 0;
                return NativeMethods.DEPZ_OK;
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_engine_vtable_t_run))]
            private static int OnRun(void* session, depz_tensor_t* inputs, nuint nIn, depz_tensor_t* outputs, nuint nOut)
            {
                var ins = new Tensor[(int)nIn];
                var outs = new Tensor[(int)nOut];
                try
                {
                    for (var i = 0; i < ins.Length; i++) ins[i] = new Tensor(inputs[i]);
                    for (var i = 0; i < outs.Length; i++) outs[i] = new Tensor(outputs[i]);
                    UserPtr.Get<EngineSession>(session).Run(ins, outs);
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
                finally
                {
                    foreach (var t in ins) t?.End();
                    foreach (var t in outs) t?.End();
                }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_engine_vtable_t_parallel_runs))]
            private static int OnParallelRuns(void* session)
            {
                try { return Math.Max(1, UserPtr.Get<EngineSession>(session).ParallelRuns); }
                catch (Exception ex) { Status.FromException(ex); return 1; }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_engine_vtable_t_close))]
            private static void OnClose(void* session)
            {
                try { UserPtr.Get<EngineSession>(session).Dispose(); }
                catch (Exception) { /* nothing may cross into the library */ }
                UserPtr.Free(session);
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_engine_vtable_t_release))]
            private static void OnRelease(void* user) => UserPtr.Free(user);
        }
    }

    /// <summary>A model file loaded on any registered engine, by its slug (the SDK's or a
    /// program's): what a program's own model runs.</summary>
    public sealed unsafe class ModelSession : IDisposable
    {
        private readonly depz_engine_session_handle _h;

        private ModelSession(depz_engine_session_handle h) { _h = h; }

        /// <summary>Loads a model file on an engine with its options (null: none).</summary>
        public static ModelSession Open(string engine, string modelPath, IReadOnlyDictionary<string, object?>? options = null)
        {
            var e = Utf8.Bytes(engine);
            var p = Utf8.Bytes(modelPath);
            var o = options == null ? null : Utf8.Bytes(Json.Write(options));
            fixed (byte* pe = e) fixed (byte* pp = p) fixed (byte* po = o)
            {
                Status.Check(NativeMethods.depz_engine_open_with_options(pe, pp, po, out var h));
                return new ModelSession(h);
            }
        }

        /// <summary>The model's inputs.</summary>
        public IReadOnlyList<TensorSpec> Inputs
        {
            get
            {
                nuint n;
                Status.Check(NativeMethods.depz_engine_session_input_count(_h, &n));
                var list = new List<TensorSpec>((int)n);
                for (nuint i = 0; i < n; i++)
                {
                    depz_tensor_t t;
                    t.struct_size = (uint)sizeof(depz_tensor_t);
                    Status.Check(NativeMethods.depz_engine_session_input(_h, i, &t));
                    var shape = new long[t.rank];
                    for (var d = 0; d < t.rank; d++) shape[d] = t.shape[d];
                    list.Add(new TensorSpec((TensorType)t.type, shape));
                }
                return list;
            }
        }

        /// <summary>The model's outputs (what Run takes, in this order): -1 a dimension the run
        /// gives; an empty shape: an output whose shape only a run gives (mnn). Empty: the engine
        /// lists none.</summary>
        public IReadOnlyList<TensorSpec> Outputs
        {
            get
            {
                nuint n;
                Status.Check(NativeMethods.depz_engine_session_output_count(_h, &n));
                var list = new List<TensorSpec>((int)n);
                for (nuint i = 0; i < n; i++)
                {
                    depz_tensor_t t;
                    t.struct_size = (uint)sizeof(depz_tensor_t);
                    Status.Check(NativeMethods.depz_engine_session_output(_h, i, &t));
                    var shape = new long[t.rank];
                    for (var d = 0; d < t.rank; d++) shape[d] = t.shape[d];
                    list.Add(new TensorSpec((TensorType)t.type, shape));
                }
                return list;
            }
        }

        /// <summary>The runs worth making at once.</summary>
        public int ParallelRuns
        {
            get
            {
                int n;
                Status.Check(NativeMethods.depz_engine_session_parallel_runs(_h, &n));
                return n;
            }
        }

        /// <summary>One run. Blocks.</summary>
        public void Run(IReadOnlyList<Tensor> inputs, IReadOnlyList<Tensor> outputs)
        {
            var ins = new depz_tensor_t[inputs.Count];
            var outs = new depz_tensor_t[outputs.Count];
            for (var i = 0; i < ins.Length; i++) ins[i] = inputs[i].Native();
            for (var i = 0; i < outs.Length; i++) outs[i] = outputs[i].Native();
            fixed (depz_tensor_t* pi = ins) fixed (depz_tensor_t* po = outs)
                Status.Check(NativeMethods.depz_engine_session_run(_h, pi, (nuint)ins.Length, po, (nuint)outs.Length));
        }

        /// <summary>One run whose outputs the library allocates, of the shapes the run gives (an
        /// output whose dimension only the run knows). An empty output, or one not of the model's
        /// declared shape: DepzException Internal (details "shape", "declared"); the session goes on.
        /// Blocks.</summary>
        public EngineOutputs RunOutputs(IReadOnlyList<Tensor> inputs)
        {
            var ins = new depz_tensor_t[inputs.Count];
            for (var i = 0; i < ins.Length; i++) ins[i] = inputs[i].Native();
            fixed (depz_tensor_t* pi = ins)
            {
                Status.Check(NativeMethods.depz_engine_session_run_outputs(_h, pi, (nuint)ins.Length, out var h));
                return new EngineOutputs(h);
            }
        }

        /// <summary>Frees the session.</summary>
        public void Dispose() => _h.Dispose();
    }

    /// <summary>The outputs of one <see cref="ModelSession.RunOutputs"/>, in the library's memory:
    /// each <see cref="Tensor"/> is valid until this is disposed.</summary>
    public sealed unsafe class EngineOutputs : IDisposable
    {
        private readonly depz_engine_outputs_handle _h;
        private readonly Tensor[] _tensors;

        internal EngineOutputs(depz_engine_outputs_handle h)
        {
            _h = h;
            nuint n;
            Status.Check(NativeMethods.depz_engine_outputs_count(_h, &n));
            _tensors = new Tensor[(int)n];
            for (nuint i = 0; i < n; i++)
            {
                depz_tensor_t t;
                t.struct_size = (uint)sizeof(depz_tensor_t);
                Status.Check(NativeMethods.depz_engine_outputs_at(_h, i, &t));
                _tensors[(int)i] = new Tensor(t);
            }
        }

        /// <summary>The outputs, in the session's order.</summary>
        public IReadOnlyList<Tensor> Tensors => _tensors;

        /// <summary>Frees the outputs; their tensors end.</summary>
        public void Dispose()
        {
            foreach (var t in _tensors) t.End();
            _h.Dispose();
        }
    }

    /// <summary>A program's own depth model (Python: DepthInferenceBase): Build() makes it an
    /// <see cref="Inference"/> like one of the catalog, which a DepthStage runs.</summary>
    public abstract class DepthInferenceBase
    {
        /// <summary>The model's name.</summary>
        public abstract string Slug { get; }
        /// <summary>The variant.</summary>
        public virtual string Variant => "";
        /// <summary>The engine it runs on, for information.</summary>
        public virtual string Engine => "";
        /// <summary>Its display name; null: the default rule ("&lt;slug&gt; on &lt;engine&gt;", else the
        /// slug). Python: InferenceBase.label.</summary>
        public virtual string? Label => null;
        /// <summary>The input size; null: any size.</summary>
        public virtual (int Width, int Height)? InputSize => null;
        /// <summary>A monocular model: Infer gets right = null.</summary>
        public virtual bool Mono => false;
        /// <summary>Infer writes depth in metres, not disparity.</summary>
        public virtual bool OutputsDepth => false;
        /// <summary>The model's disparity ceiling in input pixels (Python MAX_DISPARITY_PX); null:
        /// none or not known. A slug of the catalog takes the catalog's.</summary>
        public virtual double? MaxDisparityPx => null;

        /// <summary>Once before the first frame.</summary>
        public virtual void Warmup() { }

        /// <summary>The canvas intrinsics, when they change.</summary>
        public virtual void SetIntrinsics(double fx, double fy, double cx, double cy) { }

        /// <summary>Runs the model on a canvas pair (views valid only during the call) into
        /// output (F32, left's size, rows outputStride floats apart).</summary>
        public abstract void Infer(ImageView left, ImageView? right, Span<float> output, int outputStride);

        /// <summary>The model as an Inference.</summary>
        public unsafe Inference Build()
        {
            var slug = Utf8.Bytes(Slug);
            var variant = Utf8.Bytes(Variant);
            var engine = Utf8.Bytes(Engine);
            var label = Label is null ? null : Utf8.Bytes(Label);
            depz_model_vtable_t vt = default;
            vt.struct_size = (uint)sizeof(depz_model_vtable_t);
            vt.input_width = InputSize?.Width ?? 0;
            vt.input_height = InputSize?.Height ?? 0;
            vt.mono = Mono ? 1 : 0;
            vt.outputs_depth = OutputsDepth ? 1 : 0;
            vt.max_concurrent_runs = 1;   // an own model runs one call at a time
            vt.max_disparity_px = MaxDisparityPx ?? 0.0;
            vt.warmup = Callbacks.WarmupPtr;
            vt.set_intrinsics = Callbacks.SetIntrinsicsPtr;
            vt.infer = Callbacks.InferPtr;
            vt.release = Callbacks.ReleasePtr;
            vt.user = UserPtr.Alloc(this);
            fixed (byte* ps = slug) fixed (byte* pv = variant) fixed (byte* pe = engine) fixed (byte* pl = label)
            {
                vt.slug = ps;
                vt.variant = pv;
                vt.engine = pe;
                vt.label = pl;   // null: the default rule
                var st = NativeMethods.depz_inference_create_custom(DepzSdk.Context(), &vt, out var h);
                if (st != NativeMethods.DEPZ_OK)
                {
                    UserPtr.Free(vt.user);
                    throw Status.Failure(st);
                }
                return new Inference(h);
            }
        }

        internal static unsafe class Callbacks
        {
            private static readonly NativeMethods.depz_model_vtable_t_warmup WarmupFn = OnWarmup;
            private static readonly NativeMethods.depz_model_vtable_t_set_intrinsics SetIntrinsicsFn = OnSetIntrinsics;
            private static readonly NativeMethods.depz_model_vtable_t_infer InferFn = OnInfer;
            private static readonly NativeMethods.depz_model_vtable_t_release ReleaseFn = OnRelease;
            internal static readonly IntPtr WarmupPtr = Marshal.GetFunctionPointerForDelegate(WarmupFn);
            internal static readonly IntPtr SetIntrinsicsPtr = Marshal.GetFunctionPointerForDelegate(SetIntrinsicsFn);
            internal static readonly IntPtr InferPtr = Marshal.GetFunctionPointerForDelegate(InferFn);
            internal static readonly IntPtr ReleasePtr = Marshal.GetFunctionPointerForDelegate(ReleaseFn);

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_warmup))]
            private static int OnWarmup(void* user)
            {
                try { UserPtr.Get<DepthInferenceBase>(user).Warmup(); return NativeMethods.DEPZ_OK; }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_set_intrinsics))]
            private static int OnSetIntrinsics(void* user, double fx, double fy, double cx, double cy)
            {
                try { UserPtr.Get<DepthInferenceBase>(user).SetIntrinsics(fx, fy, cx, cy); return NativeMethods.DEPZ_OK; }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_infer))]
            private static int OnInfer(void* user, depz_image_t* left, depz_image_t* right, float* output, int strideBytes)
            {
                // the images are lent for the call: a token frame that ends with it
                var token = new FrameRef(new depz_frame_handle(new IntPtr(-1), false), lent: true);
                try
                {
                    var l = new ImageView(token, *left);
                    var r = right == null ? null : new ImageView(token, *right);
                    var stride = strideBytes / 4;
                    var span = new Span<float>(output, stride * (left->height - 1) + left->width);
                    UserPtr.Get<DepthInferenceBase>(user).Infer(l, r, span, stride);
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
                finally { token.Handle.SetHandleAsInvalid(); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_release))]
            private static void OnRelease(void* user) => UserPtr.Free(user);
        }
    }
}
