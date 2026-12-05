// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>The inference library's settings (Python: InferenceSettings).</summary>
    public sealed record InferenceSettings
    {
        /// <summary>TensorRT's builder optimisation level, 0..5.</summary>
        public int TensorrtOptLevel { get; init; } = 1;

        /// <summary>A mirror of the model files (https://, file://); null: the depz.ai resolver.</summary>
        public string? ModelIndex { get; init; }

        /// <summary>The defaults overwritten by the DEPZ_* variables that are set.</summary>
        public static unsafe InferenceSettings FromEnv()
        {
            depz_inference_config_t c;
            NativeMethods.depz_inference_config_init(&c);
            Status.Check(NativeMethods.depz_inference_config_from_env(&c));
            return new InferenceSettings
            {
                TensorrtOptLevel = c.tensorrt_opt_level,
                ModelIndex = c.model_index == null ? null : Utf8.Read(c.model_index),
            };
        }
    }

    /// <summary>One model family of the catalog (Python: ModelInfo).</summary>
    public sealed record ModelInfo(string Slug, string Label, bool Neural, bool Mono, bool OutputsDepth,
        double MaxDisparityPx, bool DisparityOffsetVerified, bool ConsistencyCheck, IReadOnlyList<ModelVariantInfo> Variants);

    /// <summary>One variant of a model (Python: ModelVariantInfo).</summary>
    public sealed record ModelVariantInfo(string Slug, string Label, int InputWidth, int InputHeight, double DisparityErrorPx);

    /// <summary>One engine the SDK knows and whether this host runs it (Python: EngineInfo).</summary>
    public sealed record EngineInfo(string Slug, string Kind, string Device, bool Available, string Precisions,
        bool ExplicitOnly, string Options, bool Installed, int Usable, string UnavailableReason, string RuntimeVersion,
        bool Untested, bool Hidden)
    {
        internal static unsafe EngineInfo Of(depz_engine_info_t e) => new EngineInfo(Utf8.Read(e.slug, 48),
            Utf8.Read(e.kind, 16), Utf8.Read(e.device, 32), e.available != 0, Utf8.Read(e.precisions, 32),
            e.explicit_only != 0, Utf8.Read(e.options, 64), e.installed != 0, e.usable,
            Utf8.Read(e.unavailable_reason, 256), Utf8.Read(e.runtime_version, 32), e.untested != 0, e.hidden != 0);
    }

    /// <summary>Whether an engine may run a model at a size (Python: ModelSupport).</summary>
    public sealed record ModelSupport(bool Ok, string Code, string Precision, bool Verified, string Reason)
    {
        /// <summary>"any": a region of the variant's frame runs at its own size; "listed": only at
        /// one of RegionSizes (Python: region_kind).</summary>
        public string RegionKind { get; init; } = "any";
        /// <summary>The sizes a region may use, (height, width), smallest first (Python: region_sizes).</summary>
        public IReadOnlyList<(int Height, int Width)> RegionSizes { get; init; } = Array.Empty<(int, int)>();
        /// <summary>The smallest input the engine computes the model correctly at, (height, width);
        /// null: no floor (Python: min_input).</summary>
        public (int Height, int Width)? MinInput { get; init; }
    }

    /// <summary>What an inference runs. MaxDisparityPx: the model's disparity ceiling in input
    /// pixels (the catalog's, else the own model's; null: none or not known), which the depth
    /// stage's reliability filter drops the edge of (Python: max_disparity_px).</summary>
    public sealed record InferenceInfo(string Model, string Variant, string Engine, int InputWidth, int InputHeight,
        bool Mono, bool OutputsDepth, int MaxConcurrentRuns, double? MaxDisparityPx = null)
    {
        /// <summary>Its display name (Python: InferenceBase.label).</summary>
        public string Label { get; init; } = "";
    }

    /// <summary>The CPU cores an engine runs on (mnn; DEPZ_CPUS_*).</summary>
    public enum EngineCpus
    {
        /// <summary>The engine's default.</summary>
        Default = NativeMethods.DEPZ_CPUS_DEFAULT,
        /// <summary>The fast cores of a big.LITTLE CPU.</summary>
        Big = NativeMethods.DEPZ_CPUS_BIG,
        /// <summary>The slow cores of a big.LITTLE CPU.</summary>
        Little = NativeMethods.DEPZ_CPUS_LITTLE,
        /// <summary>Every core.</summary>
        All = NativeMethods.DEPZ_CPUS_ALL,
    }

    /// <summary>Options of the engine that runs a model (Python: build_inference's
    /// engine_options; the names an engine takes: <see cref="EngineInfo.Options"/>). null: the
    /// engine's default. An option the engine does not take, or a wrong value:
    /// DepzException(invalid_argument) naming it, before anything is downloaded.</summary>
    public sealed record EngineOptions
    {
        /// <summary>The threads inside one run (onnx, openvino, mnn), at least 1; null: the CPUs
        /// this process may use.</summary>
        public int? NumThreads { get; init; }

        /// <summary>The runs in flight at once (onnx, openvino, rknn), at least 1; null: the engine's default.</summary>
        public int? MaxConcurrentRuns { get; init; }

        /// <summary>The cores (mnn): big, little or all.</summary>
        public EngineCpus Cpus { get; init; } = EngineCpus.Default;

        /// <summary>The cores (mnn) as core numbers, at most 64; instead of <see cref="Cpus"/>.</summary>
        public IReadOnlyList<int>? CpuList { get; init; }

        /// <summary>The engine's own options by name, each value as JSON text ("true", "3"):
        /// openvino do_models_cache, tensorrt builder_optimization_level. Never num_threads,
        /// max_concurrent_runs or cpus (the properties above).</summary>
        public IReadOnlyDictionary<string, string>? Extras { get; init; }

        internal const int MaxCpuList = 64;
    }

    /// <summary>The models, the engines and the cache (Python: the module depz_camera_sdk_inference).</summary>
    public static class DepzInference
    {
        /// <summary>Puts the inference settings of the current context (Python: configure_inference).</summary>
        public static unsafe void Configure(InferenceSettings settings)
        {
            depz_inference_config_t c;
            NativeMethods.depz_inference_config_init(&c);
            c.tensorrt_opt_level = settings.TensorrtOptLevel;
            var mi = Utf8.Bytes(settings.ModelIndex);
            fixed (byte* p = mi)
            {
                c.model_index = p;
                Status.Check(NativeMethods.depz_inference_configure(DepzSdk.Context(), &c));
            }
        }

        /// <summary>The catalog's models (contracts/models.json).</summary>
        public static unsafe IReadOnlyList<ModelInfo> ListModels()
        {
            var ctx = DepzSdk.Context();
            nuint n;
            Status.Check(NativeMethods.depz_model_count(ctx, &n));
            var list = new List<ModelInfo>((int)n);
            for (nuint i = 0; i < n; i++)
            {
                depz_model_info_t m;
                m.struct_size = (uint)sizeof(depz_model_info_t);
                Status.Check(NativeMethods.depz_model_at(ctx, i, &m));
                var slug = Utf8.Read(m.slug, 48);
                var variants = new List<ModelVariantInfo>(m.variant_count);
                var sb = Utf8.Bytes(slug);
                fixed (byte* ps = sb)
                    for (var v = 0; v < m.variant_count; v++)
                    {
                        depz_model_variant_t mv;
                        mv.struct_size = (uint)sizeof(depz_model_variant_t);
                        Status.Check(NativeMethods.depz_model_variant_at(ctx, ps, (nuint)v, &mv));
                        variants.Add(new ModelVariantInfo(Utf8.Read(mv.slug, 48), Utf8.Read(mv.label, 64),
                            mv.input_width, mv.input_height, mv.disparity_error_px));
                    }
                list.Add(new ModelInfo(slug, Utf8.Read(m.label, 64), m.neural != 0, m.mono != 0, m.outputs_depth != 0,
                    m.max_disparity_px, m.disparity_offset_verified != 0, m.consistency_check != 0, variants));
            }
            return list;
        }

        /// <summary>Every engine and whether this host runs it, a snapshot.</summary>
        public static unsafe IReadOnlyList<EngineInfo> DescribeEngines()
        {
            Status.Check(NativeMethods.depz_describe_engines(DepzSdk.Context(), out var l));
            using (l)
            {
                nuint n;
                Status.Check(NativeMethods.depz_engine_list_count(l, &n));
                var list = new List<EngineInfo>((int)n);
                for (nuint i = 0; i < n; i++)
                {
                    depz_engine_info_t e;
                    e.struct_size = (uint)sizeof(depz_engine_info_t);
                    Status.Check(NativeMethods.depz_engine_list_at(l, i, &e));
                    list.Add(EngineInfo.Of(e));
                }
                return list;
            }
        }

        /// <summary>Whether an engine may run a model at a size; size null: the variant's own.</summary>
        public static unsafe ModelSupport ModelSupport(string slug, string? variant, string engine, (int Width, int Height)? inputSize = null)
        {
            depz_model_support_t s;
            s.struct_size = (uint)sizeof(depz_model_support_t);
            var a = Utf8.Bytes(slug); var b = Utf8.Bytes(variant); var c = Utf8.Bytes(engine);
            fixed (byte* pa = a) fixed (byte* pb = b) fixed (byte* pc = c)
                Status.Check(NativeMethods.depz_model_support(DepzSdk.Context(), pa, pb, pc, inputSize?.Width ?? 0, inputSize?.Height ?? 0, &s));
            var regions = new List<(int, int)>(s.region_size_count);
            for (var i = 0; i < s.region_size_count; i++) regions.Add((s.region_sizes[2 * i], s.region_sizes[2 * i + 1]));
            return new ModelSupport(s.ok != 0, Utf8.Read(s.code, 32), Utf8.Read(s.precision, 8), s.verified != 0, Utf8.Read(s.reason, 512))
            {
                RegionKind = s.region_kind == NativeMethods.DEPZ_INPUT_SIZE_ANY ? "any" : "listed",
                RegionSizes = regions,
                MinInput = s.min_input_height != 0 || s.min_input_width != 0 ? (s.min_input_height, s.min_input_width) : null,
            };
        }

        /// <summary>Which input sizes BuildInference's inputSize takes for a model on an engine (null:
        /// the default rule's): "any" (a multiple of the engine's step; Sizes the catalog's) or
        /// "listed" (only Sizes), each (height, width). An unknown model: DepzException(not_found).
        /// Python: input_size_support.</summary>
        public static unsafe (string Kind, IReadOnlyList<(int Height, int Width)> Sizes) InputSizeSupport(string slug, string? engine = null)
        {
            depz_input_sizes_t s;
            s.struct_size = (uint)sizeof(depz_input_sizes_t);
            var a = Utf8.Bytes(slug); var c = Utf8.Bytes(engine);
            fixed (byte* pa = a) fixed (byte* pc = c)
                Status.Check(NativeMethods.depz_model_input_sizes(DepzSdk.Context(), pa, pc, &s));
            var sizes = new List<(int, int)>(s.count);
            for (var i = 0; i < s.count; i++) sizes.Add((s.sizes[2 * i], s.sizes[2 * i + 1]));
            return (s.kind == NativeMethods.DEPZ_INPUT_SIZE_ANY ? "any" : "listed", sizes);
        }

        /// <summary>The files DownloadModel fetches (and BuildInference runs) for the same arguments,
        /// without fetching anything: absolute paths under the cache root, the entry point first
        /// (none for a classical matcher). The request is checked as DownloadModel checks it.</summary>
        public static unsafe IReadOnlyList<string> ModelFiles(string slug, string variant, string? engine = null,
            (int Width, int Height)? inputSize = null)
        {
            var a = Utf8.Bytes(slug); var b = Utf8.Bytes(variant); var c = Utf8.Bytes(engine);
            int w = inputSize?.Width ?? 0, ht = inputSize?.Height ?? 0;
            string text;
            fixed (byte* pa = a) fixed (byte* pb = b) fixed (byte* pc = c)
            {
                var (sa, sb, sc) = ((IntPtr)pa, (IntPtr)pb, (IntPtr)pc);
                text = Status.Text((buf, cap, needed) => NativeMethods.depz_model_files(DepzSdk.Context(), (byte*)sa, (byte*)sb,
                    (byte*)sc, w, ht, buf, cap, needed));
            }
            var paths = new List<string>();
            if (Json.Parse(text) is List<object?> list)
                foreach (var p in list)
                    if (p is string s) paths.Add(s);
            return paths;
        }

        /// <summary>The model to run on an engine when nobody chooses one, on this host: (family,
        /// variant), or null (none for this engine here; engine null: none). A recommendation: the
        /// SDK never applies it. Python: default_model.</summary>
        public static unsafe (string Family, string Variant)? DefaultModel(string? engine)
        {
            depz_model_default_t d;
            d.struct_size = (uint)sizeof(depz_model_default_t);
            var c = Utf8.Bytes(engine);
            fixed (byte* pc = c) Status.Check(NativeMethods.depz_model_default(DepzSdk.Context(), pc, &d));
            return d.has_default != 0 ? (Utf8.Read(d.family, 48), Utf8.Read(d.variant, 48)) : null;
        }

        /// <summary>An engine slug's two parts ("openvino-GPU.0": "openvino", "GPU.0"; a bare kind: its
        /// tail ""). A malformed slug: DepzException(invalid_argument). Python: parse_engine_slug.</summary>
        public static unsafe (string Kind, string DeviceOrEp) ParseEngineSlug(string slug)
        {
            var a = Utf8.Bytes(slug);
            string text;
            fixed (byte* pa = a)
            {
                var sa = (IntPtr)pa;
                text = Status.Text((buf, cap, needed) => NativeMethods.depz_engine_parse_slug((byte*)sa, buf, cap, needed));
            }
            var o = (Dictionary<string, object?>)Json.Parse(text)!;
            return ((string)o["kind"]!, (string)o["device_or_ep"]!);
        }

        /// <summary>Whether the files a build would use are in the cache (engine null: the default
        /// rule's). For offline preparation (Python: is_model_cached); not needed before
        /// <see cref="BuildInference"/>, which fetches what it lacks.</summary>
        public static unsafe bool IsModelCached(string slug, string variant, string? engine = null, (int Width, int Height)? inputSize = null)
        {
            int cached;
            var a = Utf8.Bytes(slug); var b = Utf8.Bytes(variant); var c = Utf8.Bytes(engine);
            fixed (byte* pa = a) fixed (byte* pb = b) fixed (byte* pc = c)
                Status.Check(NativeMethods.depz_model_is_cached(DepzSdk.Context(), pa, pb, pc, inputSize?.Width ?? 0, inputSize?.Height ?? 0, &cached));
            return cached != 0;
        }

        /// <summary>Downloads (and checks) a model's files for an engine and size. Blocks. For
        /// offline preparation - an installer, a cache filled ahead of time (Python:
        /// download_model); not needed before <see cref="BuildInference"/>, which fetches what it
        /// lacks on first use.</summary>
        public static unsafe IReadOnlyList<string> DownloadModel(string slug, string variant, string? engine = null,
            (int Width, int Height)? inputSize = null, ProgressCallback? progress = null)
        {
            var a = Utf8.Bytes(slug); var b = Utf8.Bytes(variant); var c = Utf8.Bytes(engine);
            int w = inputSize?.Width ?? 0, ht = inputSize?.Height ?? 0;
            fixed (byte* pa = a) fixed (byte* pb = b) fixed (byte* pc = c)
            {
                var (sa, sb, sc) = ((IntPtr)pa, (IntPtr)pb, (IntPtr)pc);
                Progress.Run(progress, (fn, user) => NativeMethods.depz_model_download(DepzSdk.Context(), (byte*)sa, (byte*)sb,
                    (byte*)sc, w, ht, fn, user));
                // the files it fetched (depz_model_files): absolute paths, the entry point first
                var text = Status.Text((buf, cap, needed) => NativeMethods.depz_model_files(DepzSdk.Context(), (byte*)sa,
                    (byte*)sb, (byte*)sc, w, ht, buf, cap, needed));
                var paths = new List<string>();
                if (Json.Parse(text) is List<object?> list)
                    foreach (var p in list)
                        if (p is string s) paths.Add(s);
                return paths;
            }
        }

        /// <summary>Loads a model on an engine (Python: build_inference). engine null: the first
        /// engine of the host the rule allows; options null: the engine's defaults. The model's
        /// files are downloaded on first use (progress: the "download" stage) when the cache
        /// lacks them.</summary>
        public static unsafe Inference BuildInference(string slug, string variant, string? engine = null,
            (int Width, int Height)? inputSize = null, ProgressCallback? progress = null, EngineOptions? options = null)
        {
            var a = Utf8.Bytes(slug); var b = Utf8.Bytes(variant); var c = Utf8.Bytes(engine);
            depz_inference_handle? made = null;
            using var native = NativeEngineOptions.Of(options, engine);
            fixed (byte* pa = a) fixed (byte* pb = b) fixed (byte* pc = c)
            {
                var (sa, sb, sc) = ((IntPtr)pa, (IntPtr)pb, (IntPtr)pc);
                var po = (IntPtr)native.Pointer;
                Progress.Run(progress, (fn, user) =>
                {
                    var st = NativeMethods.depz_inference_create_with_options(DepzSdk.Context(), (byte*)sa, (byte*)sb, (byte*)sc,
                        inputSize?.Width ?? 0, inputSize?.Height ?? 0, (depz_engine_options_t*)po, fn, user, out var h);
                    if (st == NativeMethods.DEPZ_OK) made = h; else h.Dispose();
                    return st;
                });
            }
            return new Inference(made!);
        }

        /// <summary>Adds a directory the engines' runtimes are searched in (process-wide).</summary>
        public static unsafe void AddEngineSearchPath(string dir)
        {
            var d = Utf8.Bytes(dir);
            fixed (byte* p = d) Status.Check(NativeMethods.depz_engine_add_search_path(p));
        }
    }

    /// <summary>A model loaded on an engine (Python: an InferenceBase); give it to a
    /// <see cref="DepthStage"/>, or run it on a canvas pair yourself.</summary>
    public sealed class Inference : IDisposable
    {
        internal readonly depz_inference_handle Handle;

        internal Inference(depz_inference_handle h) { Handle = h; }

        /// <summary>What it runs.</summary>
        public unsafe InferenceInfo Info
        {
            get
            {
                depz_inference_info_t i;
                i.struct_size = (uint)sizeof(depz_inference_info_t);
                Status.Check(NativeMethods.depz_inference_info(Handle, &i));
                return new InferenceInfo(Utf8.Read(i.model, 48), Utf8.Read(i.variant, 48), Utf8.Read(i.engine, 48),
                    i.input_width, i.input_height, i.mono != 0, i.outputs_depth != 0, i.max_concurrent_runs,
                    i.max_disparity_px > 0 ? i.max_disparity_px : (double?)null)
                    { Label = Utf8.Read(i.label, 128) };
            }
        }

        /// <summary>Runs the model once on a canvas pair (BGR8, the model's input size; right null
        /// for a mono model) into output (F32, left's size, packed rows): disparity in canvas
        /// pixels, or depth in metres for a model that outputs depth.</summary>
        public unsafe void Infer(ReadOnlySpan<byte> left, ReadOnlySpan<byte> right, int width, int height, Span<float> output)
        {
            if (left.Length < width * height * 3 || (!right.IsEmpty && right.Length < width * height * 3))
                throw new ArgumentException("left and right must be BGR8 images of width x height");
            if (output.Length < width * height) throw new ArgumentException("output is smaller than width x height", nameof(output));
            fixed (byte* pl = left)
            fixed (byte* pr = right)
            fixed (float* po = output)
            {
                var l = new depz_image_t { struct_size = (uint)sizeof(depz_image_t), data = pl, width = width, height = height, stride_bytes = width * 3, format = NativeMethods.DEPZ_PIX_BGR8 };
                var r = new depz_image_t { struct_size = (uint)sizeof(depz_image_t), data = pr, width = width, height = height, stride_bytes = width * 3, format = NativeMethods.DEPZ_PIX_BGR8 };
                Status.Check(NativeMethods.depz_inference_infer(Handle, &l, right.IsEmpty ? null : &r, po, width * 4));
            }
        }

        /// <summary>Releases this reference (a depth stage keeps its own).</summary>
        public void Dispose() => Handle.Dispose();
    }

    /// <summary>EngineOptions as depz_engine_options_t, in unmanaged memory for the call (the
    /// struct, its items and their strings); freed by Dispose.</summary>
    internal sealed unsafe class NativeEngineOptions : IDisposable
    {
        private readonly List<IntPtr> _blocks = new List<IntPtr>();
        internal depz_engine_options_t* Pointer { get; private set; }

        private NativeEngineOptions() { }

        private IntPtr Alloc(int bytes)
        {
            var p = System.Runtime.InteropServices.Marshal.AllocHGlobal(bytes);
            _blocks.Add(p);
            new Span<byte>((void*)p, bytes).Clear();
            return p;
        }

        private byte* Text(string s)
        {
            var bytes = Utf8.Bytes(s)!;
            var p = (byte*)Alloc(bytes.Length);
            bytes.AsSpan().CopyTo(new Span<byte>(p, bytes.Length));
            return p;
        }

        internal static NativeEngineOptions Of(EngineOptions? o, string? engine)
        {
            var n = new NativeEngineOptions();
            if (o == null) return n;
            try
            {
                var cfg = (depz_engine_options_t*)n.Alloc(sizeof(depz_engine_options_t));
                cfg->struct_size = (uint)sizeof(depz_engine_options_t);
                cfg->cpus = (int)o.Cpus;
                if (o.CpuList != null)
                {
                    if (o.Cpus != EngineCpus.Default)
                        throw new DepzException(ErrorCode.InvalidArgument, "cpus: give Cpus or CpuList, not both",
                            new Dictionary<string, object?> { ["option"] = "cpus" });
                    if (o.CpuList.Count == 0 || o.CpuList.Count > EngineOptions.MaxCpuList)
                        throw new DepzException(ErrorCode.InvalidArgument,
                            $"cpus: a list of 1 to {EngineOptions.MaxCpuList} core numbers",
                            new Dictionary<string, object?> { ["option"] = "cpus" });
                    cfg->cpus = NativeMethods.DEPZ_CPUS_LIST;
                    for (var i = 0; i < o.CpuList.Count; i++) cfg->cpu_list[i] = o.CpuList[i];
                    cfg->cpu_list_count = o.CpuList.Count;
                }
                // the C ABI's 0 is "the default" (null here): a 0 or less given is the reference's
                // wrong value, refused here as there (details: engine, option)
                cfg->num_threads = AtLeastOne(o.NumThreads, "num_threads", engine);
                cfg->max_concurrent_runs = AtLeastOne(o.MaxConcurrentRuns, "max_concurrent_runs", engine);
                if (o.Extras != null && o.Extras.Count > 0)
                {
                    var items = (depz_engine_option_t*)n.Alloc(sizeof(depz_engine_option_t) * o.Extras.Count);
                    var k = 0;
                    foreach (var kv in o.Extras)
                    {
                        items[k].struct_size = (uint)sizeof(depz_engine_option_t);
                        items[k].name = n.Text(kv.Key);
                        items[k].value = n.Text(kv.Value);
                        k++;
                    }
                    cfg->items = items;
                    cfg->count = (nuint)o.Extras.Count;
                }
                n.Pointer = cfg;
                return n;
            }
            catch
            {
                n.Dispose();
                throw;
            }
        }

        private static int AtLeastOne(int? value, string option, string? engine)
        {
            if (value == null) return 0;
            if (value < 1)
                throw new DepzException(ErrorCode.InvalidArgument, $"{option} must be at least 1, not {value}",
                    new Dictionary<string, object?> { ["engine"] = engine, ["option"] = option });
            return value.Value;
        }

        public void Dispose()
        {
            foreach (var p in _blocks) System.Runtime.InteropServices.Marshal.FreeHGlobal(p);
            _blocks.Clear();
            Pointer = null;
        }
    }
}
