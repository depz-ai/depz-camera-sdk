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

        /// <summary>A mirror of the engine packs' files for <see cref="DepzInference.InstallEngines"/>
        /// (a base URL https://, http://, file://, or a folder serving each pinned file by its name;
        /// its options' <see cref="EngineInstallOptions.IndexMirror"/> wins); null: the manifest's
        /// URLs. The files are checked by the same sizes and hashes. Python: engine_index
        /// (DEPZ_ENGINE_INDEX).</summary>
        public string? EngineIndex { get; init; }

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
                // the native library reads DEPZ_ENGINE_INDEX itself (depz_engines_options_t.index_mirror NULL)
                EngineIndex = Text.Blank(Environment.GetEnvironmentVariable("DEPZ_ENGINE_INDEX")),
            };
        }
    }

    internal static class Text
    {
        internal static string? Blank(string? s) => string.IsNullOrWhiteSpace(s) ? null : s!.Trim();
    }

    /// <summary>One model family of the catalog (Python: ModelInfo).</summary>
    public sealed record ModelInfo(string Slug, string Label, bool Neural, bool Mono, bool OutputsDepth,
        double MaxDisparityPx, bool DisparityOffsetVerified, bool ConsistencyCheck, IReadOnlyList<ModelVariantInfo> Variants)
    {
        /// <summary>What the model's depth is (contracts/models.json depth_output): "metric" (metres:
        /// every stereo model, and Metric3D given the canvas's focal length) or "relative_inverse"
        /// (an affine function of the inverse depth: Depth Anything; its depth_scale / depth_offset
        /// make it metres, <see cref="DepthStage.FitDepthScale"/>). Python: ModelInfo.depth_output.</summary>
        public string DepthOutput { get; init; } = "metric";

        /// <summary>The catalog's recommendation: "stereo" (the default model of a stereo camera),
        /// "mono" (of one eye) or null. Python: ModelInfo.default_for.</summary>
        public string? DefaultFor { get; init; }

        /// <summary>With <see cref="DefaultFor"/>: the recommended variant; else null.
        /// Python: ModelInfo.default_variant.</summary>
        public string? DefaultVariant { get; init; }

        /// <summary>The licence of the model's weights ("MIT", "non-commercial"); null: none
        /// given. Python: ModelInfo.licence.</summary>
        public string? Licence { get; init; }

        /// <summary>Where the licence is written; null: nowhere given. Python: ModelInfo.licence_url.</summary>
        public string? LicenceUrl { get; init; }

        internal static string? DefaultForOf(int v) => v switch
        {
            NativeMethods.DEPZ_DEFAULT_FOR_NONE => null,
            NativeMethods.DEPZ_DEFAULT_FOR_STEREO => "stereo",
            NativeMethods.DEPZ_DEFAULT_FOR_MONO => "mono",
            _ => throw new DepzException(ErrorCode.Internal, $"unknown default_for {v}"),
        };

        internal static string DepthOutputOf(int v) => v switch
        {
            NativeMethods.DEPZ_DEPTH_OUTPUT_METRIC => "metric",
            NativeMethods.DEPZ_DEPTH_OUTPUT_RELATIVE_INVERSE => "relative_inverse",
            _ => throw new DepzException(ErrorCode.Internal, $"unknown depth_output {v}"),
        };
    }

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
            Utf8.Read(e.unavailable_reason, 256), Utf8.Read(e.runtime_version, 32), e.untested != 0, e.hidden != 0)
            { EngineClass = EngineClassOf(e.engine_class) };

        /// <summary>The engine's coarse hardware class: "cpu", "igpu" or "nvidia" (engines.json
        /// engine_class; the classes and their ranks are its engine_classes); "cpu" for an engine
        /// the contract does not name (a program's own); "unknown" for a class this binding does not know
        /// (a later library's). What a model's recommended and minimum engine class are matched
        /// against. Python: EngineInfo.engine_class.</summary>
        public string EngineClass { get; init; } = "cpu";

        internal static string EngineClassOf(int v) => v switch
        {
            NativeMethods.DEPZ_ENGINE_CLASS_CPU => "cpu",
            NativeMethods.DEPZ_ENGINE_CLASS_IGPU => "igpu",
            NativeMethods.DEPZ_ENGINE_CLASS_NVIDIA => "nvidia",
            _ => "unknown",
        };
    }

    /// <summary>The limits of a region of the frame and of a model input, in pixels at the model's
    /// density (engines.json region_limits: the same for every model and engine today).
    /// Python: RegionLimits.</summary>
    public sealed record RegionLimits(int MinWidth, int MinHeight, int GoodWidth, int GoodHeight, int InputMultiple,
        int LeftMarginMaxPx, int LeftMarginShare);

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
        /// <summary>The limits of a region and of a model input: the narrowest and lowest region
        /// (MinWidth, MinHeight), the sizes below which the networks measurably lose accuracy
        /// (GoodWidth, GoodHeight), the multiple a model input's sides are (InputMultiple), and the
        /// left margin of real scene kept beside a region: min(LeftMarginMaxPx, region width /
        /// LeftMarginShare). Python: region_limits.</summary>
        public RegionLimits RegionLimits { get; init; } = new RegionLimits(0, 0, 0, 0, 0, 0, 0);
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

    /// <summary>The engine a built model runs on, as it really runs: what a TensorRT plan was built
    /// as, which the slug alone does not say. Precision: "fp16" / "fp32", null when the engine
    /// leaves it to the runtime's default; Fp32Layers, TotalLayers, OptLevel: TensorRT's (the
    /// layers an FP16 build kept in FP32, the plan's layers, the builder optimization level
    /// 0-5), null for other engines; MaxConcurrentRuns: the runs in flight at once.
    /// Python: RunningEngineInfo.</summary>
    public sealed record RunningEngineInfo(string Slug, string? Precision, int? Fp32Layers, int? TotalLayers,
        int? OptLevel, int MaxConcurrentRuns)
    {
        /// <summary>null for has_engine 0 (a classical matcher, an own model that reports none);
        /// the C ABI's "" and -1 are null.</summary>
        internal static unsafe RunningEngineInfo? Of(depz_running_engine_info_t v)
        {
            if (v.has_engine == 0) return null;
            return new RunningEngineInfo(Utf8.Read(v.slug, 48), Text.Blank(Utf8.Read(v.precision, 8)),
                v.fp32_layers < 0 ? null : v.fp32_layers, v.total_layers < 0 ? null : v.total_layers,
                v.opt_level < 0 ? null : v.opt_level, v.max_concurrent_runs);
        }
    }

    /// <summary>What the engine caches hold for one model variant: its TensorRT plans (any
    /// precision, TensorRT version or GPU), their size on disk with their descriptions, and the
    /// builder optimization level (0-5) the newest was built with (null without a plan; a plan
    /// whose description does not record it: 3, TensorRT's own default). Python: EngineCacheStatus.</summary>
    public sealed record EngineCacheStatus(string Family, string Variant, int TensorrtPlans, long TensorrtBytes,
        int? TensorrtOptLevel);

    /// <summary>One engine pack of the manifest for this platform (<see cref="DepzInference.ListEnginePacks"/>):
    /// its engines, whether the platform has files for it (Offered), whether every component is
    /// installed, the bytes to download and on disk, and its components.</summary>
    public sealed record EnginePack(string Name, IReadOnlyList<string> Engines, bool Offered, bool Installed,
        long DownloadSize, long DiskSize, IReadOnlyList<EnginePackComponent> Components);

    /// <summary>A component of an engine pack: Source "download" (fetched into the engines folder),
    /// "bundled" (ships with the SDK) or "system" (the operating system's); null Source: not
    /// offered for this platform. Licence: its licence id; LicenceAcceptance: whether installing
    /// it needs the licence accepted (<see cref="EngineInstallOptions.AcceptLicenses"/>).</summary>
    public sealed record EnginePackComponent(string Name, bool Offered, string? Version, string? Source, bool Installed,
        long DownloadSize, long DiskSize, string? Licence, bool LicenceAcceptance);

    /// <summary>The engine packs of the manifest for this platform, and where they install.</summary>
    public sealed record EnginePacks(string EnginesDir, string Platform, IReadOnlyList<EnginePack> Packs);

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

    /// <summary>Where and how <see cref="DepzInference.InstallEngines"/> installs (the C ABI's
    /// depz_engines_options_t). null members: the defaults.</summary>
    public sealed record EngineInstallOptions
    {
        /// <summary>The engines folder; null: the shared one the library searches
        /// (%LOCALAPPDATA%\depz\engines; $XDG_DATA_HOME/depz/engines or ~/.local/share/depz/engines;
        /// ~/Library/Application Support/depz/engines). Packs installed elsewhere are found only
        /// through <see cref="DepzInference.AddEngineSearchPath"/>.</summary>
        public string? EnginesDir { get; init; }

        /// <summary>A base URL (https://, http://, file://) or a folder that serves the pinned files by
        /// their names (a mirror; the files are still checked against the SDK's sha256 and size);
        /// null: DEPZ_ENGINE_INDEX, else the manifest's own URLs.</summary>
        public string? IndexMirror { get; init; }

        /// <summary>The licences accepted, such as "nvidia" (the cuda and tensorrt packs) or
        /// "rockchip": a pack whose licence is not accepted is refused before any download.</summary>
        public IReadOnlyList<string>? AcceptLicenses { get; init; }
    }

    /// <summary>What a region plan made of the rectangle (Python: RegionStatus; contracts/region/
    /// region_status.json, frozen ids). Every status but Supported means the whole frame; a status is a
    /// result, never an error. Every calibration shows a region (a wide-angle one: a part of its view
    /// window); the retired id 1 (refused_wide_angle, last produced by 0.3.4) is never given.</summary>
    public enum RegionStatus
    {
        /// <summary>The plan holds: a region and its model input, or the whole frame (no rectangle asked for).</summary>
        Supported = NativeMethods.DEPZ_REGION_SUPPORTED,
        /// <summary>The model runs only at listed sizes and none is smaller than the whole frame's: the whole frame.</summary>
        NoSmallerSize = NativeMethods.DEPZ_REGION_NO_SMALLER_SIZE,
        /// <summary>The model declares no input size (no density to plan the region at): the whole frame.</summary>
        NoInputSize = NativeMethods.DEPZ_REGION_NO_INPUT_SIZE,
    }

    /// <summary>The result of <see cref="DepzInference.PlanRegion"/> (Python: RegionPlan): Region, the
    /// region to run (<see cref="PipelineConfig.Roi"/>; null: the whole frame); ModelInput, the model
    /// input (Height, Width) to build the model at (<see cref="DepzInference.BuildInference"/>'s input
    /// size; null: the variant's own).</summary>
    public sealed record RegionPlan(RegionStatus Status, InferenceRoi? Region, (int Height, int Width)? ModelInput);

    /// <summary>The models, the engines and the cache (Python: the module depz_camera_sdk_inference).</summary>
    public static partial class DepzInference
    {
        private static readonly object CurrentLock = new object();
        private static InferenceSettings? _current;
        private static depz_context_handle? _configured;   // the context _current was put on

        /// <summary>Puts the inference settings of the SDK (Python: configure_inference): in force until the
        /// next call, whatever <see cref="DepzSdk.Configure"/> does.</summary>
        public static void Configure(InferenceSettings settings)
        {
            if (settings == null) throw new DepzException(ErrorCode.InvalidArgument, "settings is null");
            lock (CurrentLock) Apply(DepzSdk.Context(), settings);
        }

        /// <summary>The context of the settings in force with the inference settings on it: each new
        /// native context starts with the library's defaults.</summary>
        private static depz_context_handle Context()
        {
            lock (CurrentLock)
            {
                var ctx = DepzSdk.Context();
                if (!ReferenceEquals(ctx, _configured)) Apply(ctx, _current ?? InferenceSettings.FromEnv());
                return ctx;
            }
        }

        private static unsafe void Apply(depz_context_handle ctx, InferenceSettings settings)
        {
            depz_inference_config_t c;
            NativeMethods.depz_inference_config_init(&c);
            c.tensorrt_opt_level = settings.TensorrtOptLevel;
            var mi = Utf8.Bytes(settings.ModelIndex);
            fixed (byte* p = mi)
            {
                c.model_index = p;
                Status.Check(NativeMethods.depz_inference_configure(ctx, &c));
            }
            _current = settings;
            _configured = ctx;
        }

        /// <summary>The inference settings in force: the last <see cref="Configure"/>'s, else
        /// <see cref="InferenceSettings.FromEnv"/>. Python: current_inference_settings.</summary>
        public static InferenceSettings CurrentInferenceSettings()
        {
            lock (CurrentLock) return _current ?? InferenceSettings.FromEnv();
        }

        /// <summary>The catalog's models (contracts/models.json).</summary>
        public static unsafe IReadOnlyList<ModelInfo> ListModels()
        {
            var ctx = Context();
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
                    m.max_disparity_px, m.disparity_offset_verified != 0, m.consistency_check != 0, variants)
                    {
                        DepthOutput = ModelInfo.DepthOutputOf(m.depth_output),
                        DefaultFor = ModelInfo.DefaultForOf(m.default_for),
                        DefaultVariant = m.default_for != NativeMethods.DEPZ_DEFAULT_FOR_NONE ? Utf8.Read(m.default_variant, 48) : null,
                        Licence = Text.Blank(Utf8.Read(m.licence, 64)),
                        LicenceUrl = Text.Blank(Utf8.Read(m.licence_url, 256)),
                    });
            }
            return list;
        }

        /// <summary>Every engine and whether this host runs it, a snapshot.</summary>
        public static unsafe IReadOnlyList<EngineInfo> DescribeEngines()
        {
            Status.Check(NativeMethods.depz_describe_engines(Context(), out var l));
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
                Status.Check(NativeMethods.depz_model_support(Context(), pa, pb, pc, inputSize?.Width ?? 0, inputSize?.Height ?? 0, &s));
            var regions = new List<(int, int)>(s.region_size_count);
            for (var i = 0; i < s.region_size_count; i++) regions.Add((s.region_sizes[2 * i], s.region_sizes[2 * i + 1]));
            return new ModelSupport(s.ok != 0, Utf8.Read(s.code, 32), Utf8.Read(s.precision, 8), s.verified != 0, Utf8.Read(s.reason, 512))
            {
                RegionKind = s.region_kind == NativeMethods.DEPZ_INPUT_SIZE_ANY ? "any" : "listed",
                RegionSizes = regions,
                MinInput = s.min_input_height != 0 || s.min_input_width != 0 ? (s.min_input_height, s.min_input_width) : null,
                RegionLimits = new RegionLimits(s.region_limits_min_width, s.region_limits_min_height,
                    s.region_limits_good_width, s.region_limits_good_height, s.region_limits_input_multiple,
                    s.region_limits_left_margin_max_px, s.region_limits_left_margin_share),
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
                Status.Check(NativeMethods.depz_model_input_sizes(Context(), pa, pc, &s));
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
                text = Status.Text((buf, cap, needed) => NativeMethods.depz_model_files(Context(), (byte*)sa, (byte*)sb,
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
        /// SDK never applies it. mono: the model for a depth source of one eye (a mono camera, or a
        /// monocular model on one eye of a stereo camera), whatever the engine: the catalog's
        /// default_for "mono" (Metric3D). Python: default_model(engine_slug, mono=).</summary>
        public static unsafe (string Family, string Variant)? DefaultModel(string? engine = null, bool mono = false)
        {
            depz_model_default_t d;
            d.struct_size = (uint)sizeof(depz_model_default_t);
            var c = Utf8.Bytes(engine);
            if (mono) Status.Check(NativeMethods.depz_model_default_mono(Context(), &d));
            else fixed (byte* pc = c) Status.Check(NativeMethods.depz_model_default(Context(), pc, &d));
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

        /// <summary>Whether a build with the same arguments starts from the cache, without the network
        /// (engine null: the files of any engine the default rule would try are enough, as one whose
        /// file cannot be had gives way). For offline preparation (Python: is_model_cached); not needed before
        /// <see cref="BuildInference"/>, which fetches what it lacks.</summary>
        public static unsafe bool IsModelCached(string slug, string variant, string? engine = null, (int Width, int Height)? inputSize = null)
        {
            int cached;
            var a = Utf8.Bytes(slug); var b = Utf8.Bytes(variant); var c = Utf8.Bytes(engine);
            fixed (byte* pa = a) fixed (byte* pb = b) fixed (byte* pc = c)
                Status.Check(NativeMethods.depz_model_is_cached(Context(), pa, pb, pc, inputSize?.Width ?? 0, inputSize?.Height ?? 0, &cached));
            return cached != 0;
        }

        /// <summary>Downloads (and checks) a model's files for an engine and size. Blocks. For
        /// offline preparation - an installer, a cache filled ahead of time (Python:
        /// download_model); not needed before <see cref="BuildInference"/>, which fetches what it
        /// lacks on first use. progress: the step Download, which of how many files, its bytes, the
        /// speed, the time left; nothing when all is there. A cancel keeps what came, and the next call
        /// goes on from it. null: <see cref="DepzSdk.SetProgress"/>'s function.</summary>
        public static unsafe IReadOnlyList<string> DownloadModel(string slug, string variant, string? engine = null,
            (int Width, int Height)? inputSize = null, ProgressCallback? progress = null)
        {
            var a = Utf8.Bytes(slug); var b = Utf8.Bytes(variant); var c = Utf8.Bytes(engine);
            int w = inputSize?.Width ?? 0, ht = inputSize?.Height ?? 0;
            fixed (byte* pa = a) fixed (byte* pb = b) fixed (byte* pc = c)
            {
                var (sa, sb, sc) = ((IntPtr)pa, (IntPtr)pb, (IntPtr)pc);
                Progress.Run(progress, (fn, user) => NativeMethods.depz_model_download(Context(), (byte*)sa, (byte*)sb,
                    (byte*)sc, w, ht, fn, user));
                // the files it fetched (depz_model_files): absolute paths, the entry point first
                var text = Status.Text((buf, cap, needed) => NativeMethods.depz_model_files(Context(), (byte*)sa,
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
        /// files are downloaded on first use when the cache lacks them. progress: the steps Download and
        /// Prepare (ProgressDetail.Building: TensorRT makes the model's plan, minutes, once per model, size and
        /// GPU); return false to cancel (ErrorCode.Aborted, nothing created). null:
        /// <see cref="DepzSdk.SetProgress"/>'s function.</summary>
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
                    var st = NativeMethods.depz_inference_create_with_options(Context(), (byte*)sa, (byte*)sb, (byte*)sc,
                        inputSize?.Width ?? 0, inputSize?.Height ?? 0, (depz_engine_options_t*)po, fn, user, out var h);
                    if (st == NativeMethods.DEPZ_OK) made = h; else h.Dispose();
                    return st;
                });
            }
            return new Inference(made!);
        }

        /// <summary>Makes a later start with the same arguments fast: downloads the model and makes its engine once,
        /// so that a TensorRT plan is built and kept, then releases it. For an installer or a program's first screen.
        /// Blocks. An engine whose pack is missing is an error that names the install (<see cref="InstallEngines"/>);
        /// nothing is installed here. Arguments and progress as <see cref="BuildInference"/>.</summary>
        public static void PrepareModel(string slug, string variant, string? engine = null,
            (int Width, int Height)? inputSize = null, EngineOptions? options = null, ProgressCallback? progress = null)
        {
            using var made = BuildInference(slug, variant, engine, inputSize, progress, options);
        }

        /// <summary>Installs engine packs (the runtimes the neural engines need: "cpu", "dml",
        /// "openvino", "cuda12-bundled", ...; contracts/models/engines.json) once per machine, as
        /// `depz engines install` does: downloads (resuming an interrupted download), checks each
        /// file's sha256 and size, and extracts it into the engines folder under its lock. Blocks;
        /// an installed pack is not downloaded again. progress: the step Engines, the bytes of
        /// each file; return false to cancel (ErrorCode.Aborted; the partial download stays and the
        /// next call resumes it). Errors (DepzException): InvalidArgument (no pack, a name with a
        /// comma, a licence not accepted: details "licence"), NotFound (no pack of that name:
        /// details "packs"), UnsupportedPlatform (the pack has no files for this host),
        /// DownloadFailed (the network, a file that is not the pinned one), IoError (the folder).
        /// Another process installing into the folder holds its lock: this call waits for it
        /// (ProgressDetail.WaitingForOther). A model on the pack's engine can be built right after, in the
        /// same process.</summary>
        public static unsafe void InstallEngines(IReadOnlyList<string> packs, ProgressCallback? progress = null,
            EngineInstallOptions? options = null)
        {
            if (packs == null) throw new DepzException(ErrorCode.InvalidArgument, "packs is null");
            foreach (var pack in packs)
                if (string.IsNullOrWhiteSpace(pack) || pack.IndexOf(',') >= 0)
                    throw new DepzException(ErrorCode.InvalidArgument, "a pack name is empty or holds a comma",
                        new Dictionary<string, object?> { ["pack"] = pack });
            var list = Utf8.Bytes(string.Join(",", packs));
            WithEnginesOptions(options, o =>
            {
                fixed (byte* pl = list)
                {
                    var sl = (IntPtr)pl;
                    Progress.RunInstall(progress, (fn, user) =>
                        NativeMethods.depz_engines_install((depz_engines_options_t*)o, (byte*)sl, fn, user));
                }
            });
        }

        /// <summary>Installs the packs of an archive written by `depz engines pack` (for a machine
        /// without network): every file must be one this SDK pins for those packs on this host;
        /// anything else is refused before anything is installed. No network. Blocks.</summary>
        public static unsafe void InstallEnginesFrom(string archive, ProgressCallback? progress = null,
            EngineInstallOptions? options = null)
        {
            if (archive == null) throw new DepzException(ErrorCode.InvalidArgument, "archive is null");
            var a = Utf8.Bytes(archive);
            WithEnginesOptions(options, o =>
            {
                fixed (byte* pa = a)
                {
                    var sa = (IntPtr)pa;
                    Progress.RunInstall(progress, (fn, user) =>
                        NativeMethods.depz_engines_install_from((depz_engines_options_t*)o, (byte*)sa, fn, user));
                }
            });
        }

        static unsafe void WithEnginesOptions(EngineInstallOptions? options, Action<IntPtr> call)
        {
            var dir = Utf8.Bytes(options?.EnginesDir);
            // the options' mirror, else the settings' engine_index (null: DEPZ_ENGINE_INDEX, read by the library)
            var mirror = Utf8.Bytes(options?.IndexMirror ?? CurrentInferenceSettings().EngineIndex);
            var licences = Utf8.Bytes(options?.AcceptLicenses == null ? null : string.Join(",", options.AcceptLicenses));
            depz_engines_options_t o;
            NativeMethods.depz_engines_options_init(&o);
            fixed (byte* pd = dir) fixed (byte* pm = mirror) fixed (byte* pl = licences)
            {
                o.engines_dir = pd;
                o.index_mirror = pm;
                o.accept_licenses = pl;
                call((IntPtr)(&o));
            }
        }

        /// <summary>The library's "engine pack not installed: depz engines install X" names the
        /// native command; a C# program installs with <see cref="InstallEngines"/>, so its message
        /// names that call (details "install" keep the command).</summary>
        internal static string NameInstallCall(string message, IReadOnlyDictionary<string, object?> details)
        {
            const string command = "depz engines install ";
            if (!details.TryGetValue("install", out var v) || !(v is string install) ||
                !install.StartsWith(command, StringComparison.Ordinal))
                return message;
            var packs = install.Substring(command.Length).Trim();
            if (packs.Length == 0 || packs.IndexOf(' ') >= 0) return message;
            var call = "DepzInference.InstallEngines(new[] { \"" + packs.Replace(",", "\", \"") + "\" })";
            return message.IndexOf(install, StringComparison.Ordinal) >= 0
                ? message.Replace(install, call)
                : message + " (" + call + ")";
        }

        /// <summary>The engine packs of the manifest for this platform: each with its engines,
        /// whether the platform has files for it, whether it is installed, its download and disk
        /// sizes and its components (as `depz engines list`). Reads the engines folder only.</summary>
        public static unsafe EnginePacks ListEnginePacks(EngineInstallOptions? options = null)
        {
            string text = "";
            WithEnginesOptions(options, o =>
                text = Status.Text((buf, cap, needed) => NativeMethods.depz_engines_list((depz_engines_options_t*)o, buf, cap, needed)));
            var doc = (Dictionary<string, object?>)Json.Parse(text)!;
            var packs = new List<EnginePack>();
            foreach (var p in (List<object?>)doc["packs"]!)
            {
                var d = (Dictionary<string, object?>)p!;
                var comps = new List<EnginePackComponent>();
                foreach (var c in (List<object?>)d["components"]!)
                {
                    var e = (Dictionary<string, object?>)c!;
                    comps.Add(new EnginePackComponent((string)e["name"]!, Bool(e, "offered", true), Str(e, "version"),
                        Str(e, "source"), Bool(e, "installed", false), Long(e, "download_size"), Long(e, "disk_size"),
                        Str(e, "licence"), Bool(e, "licence_acceptance", false)));
                }
                var engines = new List<string>();
                foreach (var x in (List<object?>)d["engines"]!) engines.Add((string)x!);
                packs.Add(new EnginePack((string)d["name"]!, engines, Bool(d, "offered", false), Bool(d, "installed", false),
                    Long(d, "download_size"), Long(d, "disk_size"), comps));
            }
            return new EnginePacks((string)doc["engines_dir"]!, (string)doc["platform"]!, packs);
        }

        static string? Str(Dictionary<string, object?> d, string k) => d.TryGetValue(k, out var v) ? Text.Blank(v as string) : null;
        static bool Bool(Dictionary<string, object?> d, string k, bool otherwise) => d.TryGetValue(k, out var v) && v is bool b ? b : otherwise;
        static long Long(Dictionary<string, object?> d, string k) => d.TryGetValue(k, out var v) ? Convert.ToInt64(v ?? 0L) : 0L;

        /// <summary>Re-hashes every installed engine file; returns how many were checked. A file
        /// that differs from the pinned one: DepzException(IoError, details "mismatched").</summary>
        public static unsafe int VerifyEngines(EngineInstallOptions? options = null)
        {
            nuint n = 0;
            WithEnginesOptions(options, o => { nuint k; Status.Check(NativeMethods.depz_engines_verify((depz_engines_options_t*)o, &k)); n = k; });
            return checked((int)n);
        }

        /// <summary>Removes the engine components no installed SDK's reference names (another SDK's
        /// keeps them) and completed downloads (an unfinished one stays, to resume); returns the
        /// components removed. Only when called.</summary>
        public static unsafe int PruneEngines(EngineInstallOptions? options = null)
        {
            nuint n = 0;
            WithEnginesOptions(options, o => { nuint k; Status.Check(NativeMethods.depz_engines_prune((depz_engines_options_t*)o, &k)); n = k; });
            return checked((int)n);
        }

        /// <summary>Engine slugs of a scope, in the contract's order (Python: list_engines):
        /// "available" (runs on this host now, without the hidden ones: what a program offers),
        /// "detected" (runs here, hidden ones too), "full" (every engine the SDK knows, no host
        /// check) or "hidden" (the policy-hidden ones). Another scope: DepzException(InvalidArgument).</summary>
        public static IReadOnlyList<string> ListEngines(string scope = "available")
        {
            Func<EngineInfo, bool> keep = scope switch
            {
                "available" => e => e.Available && !e.Hidden,
                "detected" => e => e.Available,
                "full" => e => true,
                "hidden" => e => e.Hidden,
                _ => throw new DepzException(ErrorCode.InvalidArgument,
                    $"unknown engine-list scope '{scope}'; expected one of available, detected, full, hidden",
                    new Dictionary<string, object?> { ["scope"] = scope }),
            };
            var list = new List<string>();
            foreach (var e in DescribeEngines()) if (keep(e)) list.Add(e.Slug);
            return list;
        }

        /// <summary>Whether an engine runs here: loads its runtime and checks the device and driver
        /// (<see cref="EngineInfo.Usable"/> 0 or 1; cached per process). DescribeEngines only looks
        /// at files.</summary>
        public static unsafe EngineInfo ProbeEngine(string slug)
        {
            var a = Utf8.Bytes(slug);
            depz_engine_info_t e;
            e.struct_size = (uint)sizeof(depz_engine_info_t);
            fixed (byte* pa = a) Status.Check(NativeMethods.depz_engine_probe(pa, &e));
            return EngineInfo.Of(e);
        }

        /// <summary>What the engine caches hold for one model variant (its TensorRT plans: a
        /// settings panel shows it and offers <see cref="ClearEngineCaches"/> for the variant
        /// after a GPU or power-mode change). An unknown family or variant: DepzException(NotFound).
        /// Python: engine_cache_status.</summary>
        public static unsafe EngineCacheStatus EngineCacheStatus(string family, string variant)
        {
            depz_engine_cache_status_t v;
            v.struct_size = (uint)sizeof(depz_engine_cache_status_t);
            var a = Utf8.Bytes(family); var b = Utf8.Bytes(variant);
            fixed (byte* pa = a) fixed (byte* pb = b)
                Status.Check(NativeMethods.depz_engine_cache_status(Context(), pa, pb, &v));
            return new EngineCacheStatus(family, variant, v.tensorrt_plans, v.tensorrt_bytes,
                v.tensorrt_opt_level < 0 ? null : v.tensorrt_opt_level);
        }

        /// <summary>Deletes engine caches under the cache root (<see cref="DepzSdk.GetCacheDir"/>);
        /// downloaded models are kept. kinds: "openvino", "onnx", "tensorrt", "mnn" (a program's own
        /// ONNX files converted on the device), "coreml", "migraphx"; null: all. With family and
        /// variant (both or neither): only that variant's TensorRT plans (kinds null or
        /// "tensorrt"). Returns what was deleted (the folders, or the variant's files); a file that
        /// cannot be deleted does not stop the rest. Call it with no engine running. Errors: an
        /// unknown kind, one of family / variant, another kind with a family: InvalidArgument; an
        /// unknown family or variant: NotFound - nothing deleted. A list of more than 1 MiB of paths:
        /// InvalidArgument with details "cleared" true (the caches ARE cleared, the list is lost).
        /// Python: clear_engine_caches.</summary>
        public static unsafe IReadOnlyList<string> ClearEngineCaches(IReadOnlyList<string>? kinds = null,
            string? family = null, string? variant = null)
            => ClearEngineCachesWithRoom(kinds, family, variant, 1 << 20);

        internal static unsafe IReadOnlyList<string> ClearEngineCachesWithRoom(IReadOnlyList<string>? kinds, string? family,
            string? variant, int cap)
        {
            if (kinds != null)
                foreach (var k in kinds)
                    if (string.IsNullOrWhiteSpace(k) || k.IndexOf(',') >= 0)
                        throw new DepzException(ErrorCode.InvalidArgument, "an engine kind is empty or holds a comma",
                            new Dictionary<string, object?> { ["kinds"] = new List<object?>(kinds) });
            var a = Utf8.Bytes(kinds == null ? null : string.Join(",", kinds));
            var b = Utf8.Bytes(family); var c = Utf8.Bytes(variant);
            // one call: the library clears BEFORE it writes the list, so a retry would clear again
            var buf = new byte[cap];
            nuint needed = 0;
            int st;
            fixed (byte* pa = a) fixed (byte* pb = b) fixed (byte* pc = c) fixed (byte* pbuf = buf)
            {
                st = NativeMethods.depz_engine_caches_clear(Context(), pa, pb, pc, pbuf, (nuint)cap, &needed);
                if (st == NativeMethods.DEPZ_E_INVALID_ARGUMENT && needed > (nuint)cap)
                    throw new DepzException(ErrorCode.InvalidArgument,
                        "the engine caches were cleared, but the list of what was deleted is longer than the room for it and is lost",
                        new Dictionary<string, object?> { ["cleared"] = true, ["needed"] = (long)needed });
                Status.Check(st);
                var paths = new List<string>();
                if (Json.Parse(Utf8.Read(pbuf)) is List<object?> list)
                    foreach (var p in list)
                        if (p is string s) paths.Add(s);
                return paths;
            }
        }

        /// <summary>Adds a directory the engines' runtimes are searched in (process-wide).</summary>
        public static unsafe void AddEngineSearchPath(string dir)
        {
            var d = Utf8.Bytes(dir);
            fixed (byte* p = d) Status.Check(NativeMethods.depz_engine_add_search_path(p));
        }

        /// <summary>What a pipeline is built with to run a model on a region (Python: plan_region): the
        /// region, the model input that holds it, and what the plan made of the rectangle. roi: x, y, w,
        /// h, fractions of the rectified frame; null: the whole frame (Region null, ModelInput the
        /// variant's own size, or the portrait one for a portrait eye). inference / variant: the model
        /// (models.json slug and variant); eyeSize: one camera eye (Width, Height), only its aspect
        /// ratio matters; engine: null, the engine <see cref="BuildInference"/> would take; fullSize: the
        /// model input (Height, Width) the whole frame runs at (the region's density), null its own.
        /// Pure: no download, no pipeline. An unknown model or variant: DepzException(NotFound);
        /// a bad eye size, rectangle or full size: DepzException(InvalidArgument).</summary>
        public static unsafe RegionPlan PlanRegion((double X, double Y, double W, double H)? roi, string inference,
            string variant, (int Width, int Height) eyeSize, string? engine = null, (int Height, int Width)? fullSize = null)
        {
            var m = Utf8.Bytes(inference ?? throw new ArgumentNullException(nameof(inference)));
            var v = Utf8.Bytes(variant ?? throw new ArgumentNullException(nameof(variant)));
            var e = Utf8.Bytes(engine);
            depz_region_query_t q;
            NativeMethods.depz_region_query_init(&q);
            q.eye_width = eyeSize.Width;
            q.eye_height = eyeSize.Height;
            if (roi is { } r)
            {
                q.has_rect = 1;
                (q.x, q.y, q.w, q.h) = (r.X, r.Y, r.W, r.H);
            }
            if (fullSize is { } f) (q.full_width, q.full_height) = (f.Width, f.Height);
            depz_region_plan_t p;
            p.struct_size = (uint)sizeof(depz_region_plan_t);
            fixed (byte* pm = m)
            fixed (byte* pv = v)
            fixed (byte* pe = e)
            {
                q.model = pm;
                q.variant = pv;
                q.engine = pe;
                Status.Check(NativeMethods.depz_plan_region(Context(), &q, &p));
            }
            if (p.status != NativeMethods.DEPZ_REGION_SUPPORTED && p.status != NativeMethods.DEPZ_REGION_NO_SMALLER_SIZE
                && p.status != NativeMethods.DEPZ_REGION_NO_INPUT_SIZE)
                throw new DepzException(ErrorCode.Internal, $"a region status the binding does not know: {p.status}");
            return new RegionPlan((RegionStatus)p.status,
                p.has_region != 0 ? new InferenceRoi(p.region_x, p.region_y, p.region_w, p.region_h) { FrameWidth = p.region_frame_width } : null,
                p.has_input != 0 ? (p.input_height, p.input_width) : null);
        }

        /// <summary>The model input (Height, Width) to build variant with for the whole frame of a camera
        /// whose eye is eyeSize (Width, Height); null: the variant's own size (a landscape or square
        /// eye). A portrait eye (a Varius V) gets a portrait input. Python: input_size_for_eye (the
        /// whole-frame plan's model input).</summary>
        public static (int Height, int Width)? InputSizeForEye(string model, string variant, (int Width, int Height) eyeSize,
            string? engine = null) =>
            PlanRegion(null, model, variant, eyeSize, engine).ModelInput;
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

        /// <summary>What its engine runs as (a TensorRT plan's precision and layers); null for a model
        /// without an engine (a classical matcher, an own model that reports none). Python:
        /// engine_info().</summary>
        public unsafe RunningEngineInfo? EngineInfo()
        {
            depz_running_engine_info_t v;
            v.struct_size = (uint)sizeof(depz_running_engine_info_t);
            Status.Check(NativeMethods.depz_inference_engine_info(Handle, &v));
            return RunningEngineInfo.Of(v);
        }

        /// <summary>The engine's first run (one run with every input zero; a GPU's or NPU's first
        /// compile happens here), what a depth stage does before its first frame. Blocks. Python:
        /// warmup().</summary>
        public void Warmup() => Status.Check(NativeMethods.depz_inference_warmup(Handle));

        /// <summary>The canvas intrinsics in pixels: the models that use them (Metric3D: its metric
        /// depth) keep them, the others ignore them; what a depth stage does when the canvas
        /// changes. Python: set_intrinsics().</summary>
        public void SetIntrinsics(double fx, double fy, double cx, double cy) =>
            Status.Check(NativeMethods.depz_inference_set_intrinsics(Handle, fx, fy, cx, cy));

        /// <summary>Sets one of the model's controls (SGBM's block_size): the same values, coercion
        /// and errors as the pipeline's inference controls (an unknown name: NotFound; a value it
        /// does not take, a read-only control: InvalidArgument). Waits for a running infer; the
        /// next one runs with the value. Python: control_set().</summary>
        public unsafe void ControlSet(string name, double value)
        {
            var n = Utf8.Bytes(name);
            fixed (byte* pn = n) Status.Check(NativeMethods.depz_inference_control_set_number(Handle, pn, value));
        }

        /// <summary>Sets a control that takes one word of a list (as <see cref="ControlSet(string, double)"/>).</summary>
        public unsafe void ControlSet(string name, string value)
        {
            var n = Utf8.Bytes(name); var v = Utf8.Bytes(value);
            fixed (byte* pn = n) fixed (byte* pv = v)
                Status.Check(NativeMethods.depz_inference_control_set_text(Handle, pn, pv));
        }

        /// <summary>One of the model's controls with the value in force, also after a pipeline's inference
        /// controls or <see cref="DepthStage.FitDepthScale"/> changed it (an unknown name: NotFound). The
        /// members of an enum are not in it (EnumValues empty): the pipeline's inference controls give
        /// them. Python: control_get().</summary>
        public unsafe Control ControlGet(string name)
        {
            var n = Utf8.Bytes(name);
            depz_control_t c;
            c.struct_size = (uint)sizeof(depz_control_t);
            fixed (byte* pn = n) Status.Check(NativeMethods.depz_inference_control_get(Handle, pn, &c));
            return Control.Of(c, Array.Empty<EnumMember>());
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
