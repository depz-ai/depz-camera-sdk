// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.Collections.Concurrent;
using System.Runtime.InteropServices;
using System.Threading;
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

        private readonly object? _owner;   // whose memory it is (EngineOutputs), kept while the tensor is

        internal Tensor(depz_tensor_t t, object? owner = null)
        {
            _owner = owner;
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
                try { return Status.Counted(UserPtr.Get<EngineSession>(session).Inputs.Count); }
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
                try { return Status.Counted(UserPtr.Get<EngineSession>(session).Outputs.Count); }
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

        /// <summary>What the session runs as (the engine's precision, TensorRT's layers and level).
        /// Python: InferenceEngine.engine_info().</summary>
        public RunningEngineInfo EngineInfo()
        {
            depz_running_engine_info_t v;
            v.struct_size = (uint)sizeof(depz_running_engine_info_t);
            Status.Check(NativeMethods.depz_engine_session_running_info(_h, &v));
            return RunningEngineInfo.Of(v) ?? throw new DepzException(ErrorCode.Internal, "an engine session without an engine");
        }

        private readonly Dictionary<int, (IReadOnlyList<Tensor>, IReadOnlyList<Tensor>)> _bound =
            new Dictionary<int, (IReadOnlyList<Tensor>, IReadOnlyList<Tensor>)>();

        /// <summary>Binds tensors to a slot (0 .. <see cref="ParallelRuns"/> - 1) once, for
        /// <see cref="RunBound"/>: their memory stays the caller's and must stay valid (a
        /// <see cref="Tensor.FromArray{T}"/> not disposed) while bound; a later bind of the slot
        /// replaces it. No such slot: DepzException(InvalidArgument, details "slots").</summary>
        public void Bind(int slot, IReadOnlyList<Tensor> inputs, IReadOnlyList<Tensor> outputs)
        {
            var ins = new depz_tensor_t[inputs.Count];
            var outs = new depz_tensor_t[outputs.Count];
            for (var i = 0; i < ins.Length; i++) ins[i] = inputs[i].Native();
            for (var i = 0; i < outs.Length; i++) outs[i] = outputs[i].Native();
            fixed (depz_tensor_t* pi = ins) fixed (depz_tensor_t* po = outs)
                Status.Check(NativeMethods.depz_engine_session_bind(_h, slot, pi, (nuint)ins.Length, po, (nuint)outs.Length));
            lock (_bound) _bound[slot] = (inputs, outputs);   // the tensors live as long as the binding
        }

        /// <summary>Runs a bound slot: no allocation. Slots run concurrently, one run per slot at a
        /// time. A slot never bound: DepzException(InvalidState). Blocks.</summary>
        public void RunBound(int slot)
        {
            Status.Check(NativeMethods.depz_engine_session_run_bound(_h, slot));
            GC.KeepAlive(this);   // the bound tensors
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
            GC.KeepAlive(inputs);
            GC.KeepAlive(outputs);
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
                GC.KeepAlive(inputs);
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
                _tensors[(int)i] = new Tensor(t, this);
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
        /// <summary>What that depth is (Python DEPTH_OUTPUT): "metric", or "relative_inverse", an affine
        /// function of the inverse depth. A slug of the catalog takes the catalog's.</summary>
        public virtual string DepthOutput => "metric";
        /// <summary>Its depth is metres only with the canvas's focal length (<see cref="SetIntrinsics"/>;
        /// Python METRIC_NEEDS_INTRINSICS): on a canvas without one it is relative.</summary>
        public virtual bool MetricNeedsIntrinsics => false;
        /// <summary>The model's disparity ceiling in input pixels (Python MAX_DISPARITY_PX); null:
        /// none or not known. A slug of the catalog takes the catalog's.</summary>
        public virtual double? MaxDisparityPx => null;

        /// <summary>Once before the first frame.</summary>
        public virtual void Warmup() { }

        /// <summary>The canvas intrinsics, when they change.</summary>
        public virtual void SetIntrinsics(double fx, double fy, double cx, double cy) { }

        /// <summary>The model's controls with their values now (Python: ControlOwner.controls): the scope
        /// <see cref="ControlScope.Inference"/> of the pipeline that runs it, <see
        /// cref="Inference.ControlGet"/> and <see cref="Inference.ControlSet(string, double)"/>. Empty
        /// (the default): none. What they are (all but the value) is read once, by <see cref="Build"/>;
        /// the values are read again between the model's calls, never during one: while <see
        /// cref="Infer"/> runs, a program reads the values before it. A monocular model with numbers named
        /// "depth_scale" and "depth_offset", with defaults, can be scaled by <see
        /// cref="DepthStage.FitDepthScale"/>.</summary>
        public virtual IReadOnlyList<Control> Controls() => Array.Empty<Control>();

        /// <summary>Sets one of its controls (a number; a switch: 0 or 1), the value already brought to the
        /// control's range, step and members (Python: control_set). Never during <see cref="Infer"/>: the
        /// call that sets it waits for a run in progress (after 10 s: DepzException Timeout, not set). An
        /// exception refuses the value.</summary>
        public virtual void ControlSet(string name, double value) =>
            throw new DepzException(ErrorCode.InvalidArgument, $"{name} is read-only", new Dictionary<string, object?> { ["control"] = name });

        /// <summary>Sets one of its controls (an enum of words), as <see cref="ControlSet(string, double)"/>.</summary>
        public virtual void ControlSet(string name, string value) =>
            throw new DepzException(ErrorCode.InvalidArgument, $"{name} is read-only", new Dictionary<string, object?> { ["control"] = name });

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
            var runner = new Runner(this);
            depz_model_vtable_t vt = default;
            vt.struct_size = (uint)sizeof(depz_model_vtable_t);
            vt.input_width = InputSize?.Width ?? 0;
            vt.input_height = InputSize?.Height ?? 0;
            vt.mono = Mono ? 1 : 0;
            vt.outputs_depth = OutputsDepth ? 1 : 0;
            vt.depth_output = DepthOutput switch
            {
                "metric" => NativeMethods.DEPZ_DEPTH_OUTPUT_METRIC,
                "relative_inverse" => NativeMethods.DEPZ_DEPTH_OUTPUT_RELATIVE_INVERSE,
                _ => throw new DepzException(ErrorCode.InvalidArgument, $"DepthOutput is \"metric\" or \"relative_inverse\", not \"{DepthOutput}\""),
            };
            vt.metric_needs_intrinsics = MetricNeedsIntrinsics ? 1 : 0;
            vt.max_concurrent_runs = 1;   // an own model runs one call at a time
            vt.max_disparity_px = MaxDisparityPx ?? 0.0;
            vt.warmup = Callbacks.WarmupPtr;
            vt.set_intrinsics = Callbacks.SetIntrinsicsPtr;
            vt.infer = Callbacks.InferPtr;
            // the asynchronous four: a pipeline's runs go to the model's own thread, so the
            // pipeline's worker never waits in the program's code (stop returns at once)
            vt.submit = Callbacks.SubmitPtr;
            vt.wait = Callbacks.WaitPtr;
            vt.complete = Callbacks.CompletePtr;
            vt.cancel = Callbacks.CancelPtr;
            vt.release = Callbacks.ReleasePtr;
            if (runner.HasControls)
            {
                vt.control_count = Callbacks.ControlCountPtr;
                vt.control_at = Callbacks.ControlAtPtr;
                vt.control_enum_member = Callbacks.EnumMemberPtr;
                vt.control_set_number = Callbacks.SetNumberPtr;
                vt.control_set_text = Callbacks.SetTextPtr;
                vt.complete_with_scale = Callbacks.CompleteWithScalePtr;
            }
            vt.user = UserPtr.Alloc(runner);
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
            private static readonly NativeMethods.depz_model_vtable_t_submit SubmitFn = OnSubmit;
            private static readonly NativeMethods.depz_model_vtable_t_wait WaitFn = OnWait;
            private static readonly NativeMethods.depz_model_vtable_t_complete CompleteFn = OnComplete;
            private static readonly NativeMethods.depz_model_vtable_t_cancel CancelFn = OnCancel;
            internal static readonly IntPtr SubmitPtr = Marshal.GetFunctionPointerForDelegate(SubmitFn);
            internal static readonly IntPtr WaitPtr = Marshal.GetFunctionPointerForDelegate(WaitFn);
            internal static readonly IntPtr CompletePtr = Marshal.GetFunctionPointerForDelegate(CompleteFn);
            internal static readonly IntPtr CancelPtr = Marshal.GetFunctionPointerForDelegate(CancelFn);
            private static readonly NativeMethods.depz_model_vtable_t_control_count CountFn = OnControlCount;
            private static readonly NativeMethods.depz_model_vtable_t_control_at AtFn = OnControlAt;
            private static readonly NativeMethods.depz_model_vtable_t_control_enum_member MemberFn = OnEnumMember;
            private static readonly NativeMethods.depz_model_vtable_t_control_set_number NumberFn = OnSetNumber;
            private static readonly NativeMethods.depz_model_vtable_t_control_set_text TextFn = OnSetText;
            private static readonly NativeMethods.depz_model_vtable_t_complete_with_scale CompleteWithScaleFn = OnCompleteWithScale;
            internal static readonly IntPtr ControlCountPtr = Marshal.GetFunctionPointerForDelegate(CountFn);
            internal static readonly IntPtr ControlAtPtr = Marshal.GetFunctionPointerForDelegate(AtFn);
            internal static readonly IntPtr EnumMemberPtr = Marshal.GetFunctionPointerForDelegate(MemberFn);
            internal static readonly IntPtr SetNumberPtr = Marshal.GetFunctionPointerForDelegate(NumberFn);
            internal static readonly IntPtr SetTextPtr = Marshal.GetFunctionPointerForDelegate(TextFn);
            internal static readonly IntPtr CompleteWithScalePtr = Marshal.GetFunctionPointerForDelegate(CompleteWithScaleFn);

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_warmup))]
            private static int OnWarmup(void* user)
            {
                try { UserPtr.Get<Runner>(user).Warmup(); return NativeMethods.DEPZ_OK; }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_set_intrinsics))]
            private static int OnSetIntrinsics(void* user, double fx, double fy, double cx, double cy)
            {
                try { UserPtr.Get<Runner>(user).SetIntrinsics(fx, fy, cx, cy); return NativeMethods.DEPZ_OK; }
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
                    UserPtr.Get<Runner>(user).InferNow(l, r, span, stride);
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
                finally { token.Handle.SetHandleAsInvalid(); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_submit))]
            private static int OnSubmit(void* user, depz_image_t* left, depz_image_t* right, void** run)
            {
                try
                {
                    var r = UserPtr.Get<Runner>(user).Take(*left, right == null ? (depz_image_t?)null : *right);
                    *run = UserPtr.Alloc(r);
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_wait))]
            private static int OnWait(void* user, void* run, int timeoutMs)
            {
                try
                {
                    var r = UserPtr.Get<Run>(run);
                    if (!r.Done.Wait(Math.Max(0, timeoutMs))) return NativeMethods.DEPZ_E_TIMEOUT;
                    return r.Error is null ? NativeMethods.DEPZ_OK : Status.FromException(r.Error);
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_complete))]
            private static int OnComplete(void* user, void* run, float* output, int strideBytes)
            {
                try
                {
                    var r = UserPtr.Get<Run>(run);
                    var stride = strideBytes / 4;
                    for (var y = 0; y < r.Height; y++)
                        new ReadOnlySpan<float>(r.Output, y * r.Width, r.Width).CopyTo(new Span<float>(output + (long)y * stride, r.Width));
                    // complete follows a wait that saw Done set: the runner no longer touches it. (Not
                    // in cancel: a cancelled run's call may still be going on, and sets Done after it.)
                    r.Done.Dispose();
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
                finally { UserPtr.Free(run); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_complete_with_scale))]
            private static int OnCompleteWithScale(void* user, void* run, float* output, int strideBytes, double* scale, double* offset)
            {
                try
                {
                    var r = UserPtr.Get<Run>(run);
                    *scale = r.DepthScale;
                    *offset = r.DepthOffset;
                }
                catch (Exception) { /* no run: OnComplete says so */ }
                return OnComplete(user, run, output, strideBytes);
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_control_count))]
            private static nuint OnControlCount(void* user)
            {
                try { return Status.Counted(UserPtr.Get<Runner>(user).Controls().Length); }
                catch (Exception ex) { Status.FromException(ex); return 0; }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_control_at))]
            private static int OnControlAt(void* user, nuint i, depz_control_t* o)
            {
                try
                {
                    var list = UserPtr.Get<Runner>(user).Controls();
                    if (i >= (nuint)list.Length) throw new DepzException(ErrorCode.InvalidArgument, $"no control {i}");
                    list[(int)i].To(o);
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_control_enum_member))]
            private static int OnEnumMember(void* user, byte* name, nuint i, depz_enum_member_t* o)
            {
                try
                {
                    var n = Utf8.Read(name);
                    foreach (var c in UserPtr.Get<Runner>(user).Controls())
                    {
                        if (c.Name != n || i >= (nuint)c.EnumValues.Count) continue;
                        c.EnumValues[(int)i].To(o);
                        return NativeMethods.DEPZ_OK;
                    }
                    throw new DepzException(ErrorCode.InvalidArgument, $"no member {i} of {n}");
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_control_set_number))]
            private static int OnSetNumber(void* user, byte* name, double value)
            {
                try
                {
                    var n = Utf8.Read(name);
                    UserPtr.Get<Runner>(user).ControlSet(n, m => m.ControlSet(n, value));
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_control_set_text))]
            private static int OnSetText(void* user, byte* name, byte* value)
            {
                try
                {
                    var n = Utf8.Read(name);
                    var v = Utf8.Read(value);
                    UserPtr.Get<Runner>(user).ControlSet(n, m => m.ControlSet(n, v));
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_cancel))]
            private static void OnCancel(void* user, void* run)
            {
                try { UserPtr.Get<Run>(run).Cancelled = true; }
                catch { /* a cancel cannot fail */ }
                finally { UserPtr.Free(run); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_model_vtable_t_release))]
            private static void OnRelease(void* user)
            {
                try { UserPtr.Get<Runner>(user).Close(); }
                catch { /* release cannot fail */ }
                finally { UserPtr.Free(user); }
            }
        }

        /// <summary>One run of a pipeline: the canvases copied at submit (the library's end with
        /// its complete or cancel, which never waits for the model), the model's output.</summary>
        internal sealed class Run
        {
            internal readonly depz_image_t LeftImage;
            internal readonly depz_image_t? RightImage;
            internal readonly byte[] Left;
            internal readonly byte[]? Right;
            internal readonly int Width, Height;
            internal readonly float[] Output;
            internal readonly ManualResetEventSlim Done = new ManualResetEventSlim(false);
            internal Exception? Error;
            internal volatile bool Cancelled;
            // the model's depth_scale / depth_offset this map was made with; NaN: none, or not known
            internal double DepthScale = double.NaN, DepthOffset = double.NaN;

            internal unsafe Run(depz_image_t left, depz_image_t? right)
            {
                LeftImage = left;
                RightImage = right;
                Left = Copy(left);
                Right = right is { } r ? Copy(r) : null;
                Width = left.width;
                Height = left.height;
                Output = new float[(long)Width * Height];
            }

            static unsafe byte[] Copy(depz_image_t img)
            {
                var row = new ImageView(null, img).Width * new ImageView(null, img).BytesPerPixel;
                var n = img.height <= 0 ? 0 : (long)img.stride_bytes * (img.height - 1) + row;
                var b = new byte[n];
                new ReadOnlySpan<byte>(img.data, (int)n).CopyTo(b);
                return b;
            }
        }

        /// <summary>The model's calls in order on a thread of its own (an own model runs one call at
        /// a time): the pipeline's runs, and the intrinsics set between them. A call that never
        /// returns holds that thread only; the release ends it after the call returns (a background
        /// thread: it never keeps the process alive).</summary>
        internal sealed class Runner
        {
            private readonly DepthInferenceBase _model;
            private readonly object _gate = new object();   // one model call at a time
            private readonly BlockingCollection<Action> _queue = new BlockingCollection<Action>();
            private readonly object _start = new object();   // the thread's start and what goes before or into its queue
            private Thread? _thread;
            // A SetIntrinsics queued behind runs (in order with them) returns before it is applied: if
            // the model's SetIntrinsics throws then, the next run fails with that error (the call
            // already returned). Before the first run it is applied at once and throws in the call.
            private Exception? _intrinsicsError;

            // The controls as last read. The library asks for them on the pipeline's worker (every
            // submit), under its lock: the answer never waits for a model call in progress.
            private volatile Control[] _controls;
            private static readonly TimeSpan SetWait = TimeSpan.FromSeconds(10);

            internal Runner(DepthInferenceBase model)
            {
                _model = model;
                _controls = Copy(model.Controls());
            }

            /// <summary>The model has controls (asked once: a model's list does not change).</summary>
            internal bool HasControls => _controls.Length > 0;

            private static Control[] Copy(IReadOnlyList<Control> list)
            {
                var a = new Control[list.Count];
                for (var i = 0; i < a.Length; i++) a[i] = list[i];
                return a;
            }

            /// <summary>The controls now; during a model call: as before it.</summary>
            internal Control[] Controls()
            {
                if (!Monitor.TryEnter(_gate)) return _controls;
                try { return _controls = Copy(_model.Controls()); }
                finally { Monitor.Exit(_gate); }
            }

            /// <summary>One value set between two model calls. The wait has an end: the library's lock is
            /// held meanwhile, and a model that never returns must not hold the pipeline's stop.</summary>
            internal void ControlSet(string name, Action<DepthInferenceBase> set)
            {
                if (!Monitor.TryEnter(_gate, SetWait))
                    throw new DepzException(ErrorCode.Timeout, $"{name} was not set: the model's call has not returned for {SetWait.TotalSeconds:0} s",
                        new Dictionary<string, object?> { ["control"] = name });
                try
                {
                    set(_model);
                    _controls = Copy(_model.Controls());
                }
                finally { Monitor.Exit(_gate); }
            }

            // The scale in force (the gate held); NaN: the model has none, or cannot say.
            private (double Scale, double Offset) ScaleNow()
            {
                double scale = double.NaN, offset = double.NaN;
                try
                {
                    var list = Copy(_model.Controls());
                    _controls = list;
                    foreach (var c in list)
                    {
                        if (!c.HasValue || c.IsText) continue;
                        if (c.Name == "depth_scale") scale = c.Value;
                        else if (c.Name == "depth_offset") offset = c.Value;
                    }
                }
                catch (Exception) { return (double.NaN, double.NaN); }
                return (scale, offset);
            }

            internal void Warmup() { lock (_gate) _model.Warmup(); }

            internal void SetIntrinsics(double fx, double fy, double cx, double cy)
            {
                // depz_inference_set_intrinsics may come from any thread: the check and the queueing
                // under the start lock, so a run started meanwhile is not overtaken
                lock (_start)
                {
                    if (_thread is null) { lock (_gate) _model.SetIntrinsics(fx, fy, cx, cy); return; }
                    // in order with the runs: a run uses the intrinsics in force at its submit
                    _queue.Add(() =>
                    {
                        try { lock (_gate) _model.SetIntrinsics(fx, fy, cx, cy); }
                        catch (Exception ex) { _intrinsicsError = ex; }
                    });
                }
            }

            internal void InferNow(ImageView left, ImageView? right, Span<float> output, int stride)
            {
                lock (_gate) _model.Infer(left, right, output, stride);
            }

            internal Run Take(depz_image_t left, depz_image_t? right)
            {
                var run = new Run(left, right);
                lock (_start)
                {
                    if (_thread is null)
                    {
                        _thread = new Thread(Loop) { IsBackground = true, Name = "depz-own-model" };
                        _thread.Start();
                    }
                    _queue.Add(() => Execute(run));
                }
                return run;
            }

            unsafe void Execute(Run run)
            {
                try
                {
                    if (run.Cancelled) return;   // dropped before it started: the model is not called
                    if (_intrinsicsError is { } e) { _intrinsicsError = null; throw e; }
                    var token = new FrameRef(new depz_frame_handle(new IntPtr(-1), false), lent: true);
                    try
                    {
                        fixed (byte* pl = run.Left)
                        fixed (byte* pr = run.Right)
                        {
                            var li = run.LeftImage; li.data = pl;
                            var l = new ImageView(token, li);
                            ImageView? r = null;
                            if (run.RightImage is { } ri0) { var ri = ri0; ri.data = pr; r = new ImageView(token, ri); }
                            lock (_gate)
                            {
                                var before = HasControls ? ScaleNow() : (double.NaN, double.NaN);
                                _model.Infer(l, r, run.Output, run.Width);
                                // a scale changed by the run itself: which one the map has is not known
                                if (HasControls && ScaleNow().Equals(before)) (run.DepthScale, run.DepthOffset) = before;
                            }
                        }
                    }
                    finally { token.Handle.SetHandleAsInvalid(); }
                }
                catch (Exception ex) { run.Error = ex; }
                finally { run.Done.Set(); }
            }

            void Loop()
            {
                foreach (var work in _queue.GetConsumingEnumerable()) work();
            }

            /// <summary>The release: no more runs; the thread ends after the call it is in.</summary>
            internal void Close() => _queue.CompleteAdding();
        }
    }
}
