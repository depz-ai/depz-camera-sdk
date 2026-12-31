// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using AOT;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>A stream of FramePacket the pipeline can hand out (DEPZ_STREAM_* bits).</summary>
    [Flags]
    public enum Streams
    {
        /// <summary>No stream.</summary>
        None = 0,
        /// <summary>The raw eyes.</summary>
        Raw = NativeMethods.DEPZ_STREAM_RAW,
        /// <summary>The rectified eyes.</summary>
        Rectified = NativeMethods.DEPZ_STREAM_RECTIFIED,
        /// <summary>Disparity.</summary>
        Disparity = NativeMethods.DEPZ_STREAM_DISPARITY,
        /// <summary>Depth.</summary>
        Depth = NativeMethods.DEPZ_STREAM_DEPTH,
        /// <summary>The point cloud.</summary>
        Cloud = NativeMethods.DEPZ_STREAM_CLOUD,
    }

    /// <summary>What a full output queue does.</summary>
    public enum DropPolicy
    {
        /// <summary>Drops its oldest frame.</summary>
        DropOldest = NativeMethods.DEPZ_DROP_OLDEST,
        /// <summary>The pipeline waits for the consumer.</summary>
        Block = NativeMethods.DEPZ_DROP_BLOCK,
    }

    /// <summary>Progress of a blocking call: return false to cancel it (ErrorCode.Aborted).</summary>
    public delegate bool ProgressCallback(string stage, long done, long total);

    /// <summary>How a Pipeline runs (Python: PipelineConfig).</summary>
    public sealed record PipelineConfig
    {
        /// <summary>The streams handed out, taken as given; null: depth for a pipeline with
        /// stages, the rectified eyes without (the C ABI's 0).</summary>
        public Streams? Streams { get; init; }
        /// <summary>The output queue's length.</summary>
        public int MaxOutputQueue { get; init; } = 4;
        /// <summary>Frames in flight; null: the SDK's rule.</summary>
        public int? PipelineDepth { get; init; }
        /// <summary>What a full output queue does; null: the source's (Block for an every-frame
        /// replay, so a slow consumer loses no frame; DropOldest otherwise).</summary>
        public DropPolicy? OutputDropPolicy { get; init; }
        /// <summary>Photo mode.</summary>
        public bool PhotoMode { get; init; }
        /// <summary>null: the settings' rule (Settings.RecalibrationConfigFor).</summary>
        public RecalibrationConfig? Recalibration { get; init; }
        /// <summary>The region the depth stage runs on; null: the whole frame.</summary>
        public InferenceRoi? Roi { get; init; }
        /// <summary>The disparity offset, px.</summary>
        public int DisparityOffsetPx { get; init; }
        /// <summary>The eye a mono model sees; null: left (a recording: the eye it recorded).</summary>
        public Eye? MonoEye { get; init; }
        /// <summary>Report no_frames after this many seconds; null: never.</summary>
        public double? NoFramesAfterS { get; init; } = 10.0;
        /// <summary>An engine run unfinished for this many seconds, or 20 times the measured run if
        /// longer, ends the pipeline with EngineStalled (a GPU driver hang); null: never (0 or NaN:
        /// InvalidArgument). Default: the C config's, 30 s.</summary>
        public double? EngineStallAfterS { get; init; } = DefaultEngineStallAfterS();

        private static unsafe double DefaultEngineStallAfterS()
        {
            depz_pipeline_config_t c;
            NativeMethods.depz_pipeline_config_init(&c);
            return c.engine_stall_after_s;
        }
        /// <summary>The canvas when no stage asks for one; null: the eye's capture size.</summary>
        public (int Width, int Height)? CanvasSize { get; init; }
    }

    /// <summary>What the pipeline runs (Python: PipelineInfo).</summary>
    public sealed record PipelineInfo(bool IsRunning, string Model, string Variant, string Engine, int InputWidth,
        int InputHeight, Streams Streams, InferenceRoi? Roi)
    {
        /// <summary>The model's display name ("SGBM (360x640)", "lite-any-stereo on onnx-cpu"); ""
        /// without a model (Python: PipelineInfo.model_label).</summary>
        public string ModelLabel { get; init; } = "";

        /// <summary>A monocular model runs on a stereo source: <see cref="PipelineConfig.MonoEye"/>
        /// chooses the eye it sees. False on a source of one eye (a mono camera, a single-eye mode
        /// or recording): there is no eye to choose and MonoEye is ignored (kept, so a preference
        /// recorded on a stereo camera does not break the replay of a one-eye source). Python:
        /// PipelineInfo.mono_eye_applies.</summary>
        public bool MonoEyeApplies { get; init; }

        /// <summary>What the depth of this run is: "metric" (metres: a stereo model, a metric
        /// monocular model given the canvas's focal length, or no depth stage), "relative" (the
        /// right order but no metres: Depth Anything at its defaults, Metric3D on a canvas without
        /// a focal length) or "user_scaled" (a monocular model's depth_scale / depth_offset are not
        /// their defaults: <see cref="DepthStage.FitDepthScale"/>, or set). Python:
        /// PipelineInfo.depth_scale_kind.</summary>
        public string DepthScaleKind { get; init; } = "metric";

        /// <summary>The model's input, (Height, Width) pixels; without a model, the canvas (Python:
        /// PipelineInfo.input_size, in its order).</summary>
        public (int Height, int Width) InputSize => (InputHeight, InputWidth);

        /// <summary>The pinhole intrinsics of the images the pipeline delivers now (as
        /// FramePacket.Intrinsics); null until it has placed its first frame, or for a source
        /// without a calibration (Python: PipelineInfo.canvas_intrinsics).</summary>
        public Intrinsics? CanvasIntrinsics { get; init; }

        /// <summary>How the rectified frame is fitted into the model's input: the calibration in
        /// force's control canvas_fit_mode ("fit-with-padding-middle", ...); "" for a source without a
        /// calibration yet (Python: PipelineInfo.canvas_fit_mode).</summary>
        public string CanvasFitMode { get; init; } = "";

        /// <summary>The depth model's disparity ceiling, in its input's pixels; null for a model without
        /// a fixed one (a monocular model, a classical matcher) or without a depth stage (Python:
        /// PipelineInfo.max_disparity_px).</summary>
        public double? MaxDisparityPx { get; init; }

        /// <summary>The depth model was verified with a disparity offset; false without a depth stage
        /// (Python: PipelineInfo.disparity_offset_verified).</summary>
        public bool DisparityOffsetVerified { get; init; }

        /// <summary>The filters of the depth stage's chain, in its order; empty without a depth stage
        /// (Python: PipelineInfo.filters). Their controls are the scope Filter with the slug.</summary>
        public IReadOnlyList<FilterInfo> Filters { get; init; } = Array.Empty<FilterInfo>();

        /// <summary>Where the rectified eye sits in the canvas (as <see cref="Calibration.CanvasLayout"/>
        /// of the active calibration); null until the pipeline has placed its first frame (Python:
        /// PipelineInfo.canvas_layout).</summary>
        public CanvasLayout? CanvasLayout { get; init; }

        /// <summary>Whether the two eyes see anything in common, from a look once a second at the
        /// pictures a stereo model gets: "common"; "no_common_points" (a lens is covered, it is dark, or
        /// everything is nearer than <see cref="NearestM"/>: the depth shown now is a guess); "unknown" (no
        /// stereo depth stage, too few looks yet, no fresh frame, or a scene that does not let it be judged,
        /// as a bare wall: depth may well be right there). The depth itself does not change with it.
        /// Python: PipelineInfo.eyes_view.</summary>
        public string EyesView { get; init; } = "unknown";

        /// <summary>Nothing nearer than this has a depth, metres: the model's disparity ceiling at this
        /// camera's focal length and baseline; null when not known (no ceiling, a wide-angle window, not
        /// started). Python: PipelineInfo.nearest_m.</summary>
        public double? NearestM { get; init; }

        internal static string EyesViewOf(int v) => v switch
        {
            NativeMethods.DEPZ_EYES_VIEW_UNKNOWN => "unknown",
            NativeMethods.DEPZ_EYES_VIEW_COMMON => "common",
            NativeMethods.DEPZ_EYES_VIEW_NO_COMMON_POINTS => "no_common_points",
            _ => throw new DepzException(ErrorCode.Internal, $"unknown eyes_view {v}"),
        };

        internal static string DepthScaleKindOf(int v) => v switch
        {
            NativeMethods.DEPZ_DEPTH_SCALE_METRIC => "metric",
            NativeMethods.DEPZ_DEPTH_SCALE_RELATIVE => "relative",
            NativeMethods.DEPZ_DEPTH_SCALE_USER_SCALED => "user_scaled",
            _ => throw new DepzException(ErrorCode.Internal, $"unknown depth_scale_kind {v}"),
        };
    }

    /// <summary>One filter of a pipeline's depth stage's chain (Python: FilterInfo).</summary>
    /// <param name="Slug">Its id: "reliability", "speckle", ...; its controls are the scope Filter
    /// with this owner.</param>
    /// <param name="Label">A short English name (the slug when it has none).</param>
    /// <param name="OperatesOn">"disparity" (before depth), "depth" (after) or "point_cloud".</param>
    public sealed record FilterInfo(string Slug, string Label, string OperatesOn);

    /// <summary>The live performance counters, a snapshot (Python: PipelineMetrics).</summary>
    public sealed record PipelineMetrics(double CameraFps, double InferenceFps, long CameraDrops, long OutputDrops,
        double CameraDropsPerS, double OutputDropsPerS, long DecodeP50Us, long RectifyP50Us, long InferenceP50Us,
        long InferenceP95Us, long PostprocessP50Us, long WorkerLoopP50Us, long WorkerLoopP95Us, long InferenceInFlight);

    /// <summary>What went wrong in a running pipeline (Python: ErrorInfo).</summary>
    public sealed record ErrorInfo(ErrorCode Code, string Message)
    {
        /// <summary>When the run ended on what a program's own callback threw (its source's grab, a
        /// stage's Process, ...): that exception's text and stack (Exception.ToString()); null
        /// otherwise (Python: detail, the traceback).</summary>
        public string? Detail { get; init; }
    }

    /// <summary>The SDK's pipeline: source, decode, rectify, stages, FramePacket (Python:
    /// Pipeline). Construction does no I/O; Start opens the source (once per instance);
    /// Get gives the next frame; Stop is idempotent; Dispose stops and releases it.</summary>
    public sealed class Pipeline : IDisposable
    {
        private readonly FrameSource _source;
        private readonly Stage[] _stages;
        private readonly PipelineConfig _config;
        private readonly Settings _settings = DepzSdk.CurrentSettings;   // in force when it was made: its own from then on
        private depz_pipeline_handle? _native;
        private volatile bool _starting, _started, _stopped;   // Stop comes from the worker's callbacks too

        /// <summary>A pipeline on a source with its stages, run in this order on every frame.</summary>
        public Pipeline(FrameSource source, IEnumerable<Stage>? stages = null, PipelineConfig? config = null)
        {
            _source = source ?? throw new ArgumentNullException(nameof(source));
            _stages = (stages ?? Array.Empty<Stage>()).ToArray();
            _config = config ?? new PipelineConfig();
            Recording = new Recording(this);
            Replay = new Replay(this);
            Recalibration = new Recalibration(this);
        }

        /// <summary>The source.</summary>
        public FrameSource Source => _source;
        /// <summary>The stages, in order.</summary>
        public IReadOnlyList<Stage> Stages => _stages;
        /// <summary>The stage of this name; null: none.</summary>
        public Stage? Stage(string name) => _stages.FirstOrDefault(s => s.Name == name);
        /// <summary>Recording of the source.</summary>
        public Recording Recording { get; }
        /// <summary>A replay's position.</summary>
        public Replay Replay { get; }
        /// <summary>Online recalibration.</summary>
        public Recalibration Recalibration { get; }

        internal depz_pipeline_handle Native => _native ??= Create();

        private unsafe depz_pipeline_handle Create()
        {
            var c = _config;
            depz_pipeline_config_t cfg;
            NativeMethods.depz_pipeline_config_init(&cfg);
            cfg.streams = (uint)(c.Streams ?? Sdk.Streams.None);
            cfg.max_output_queue = c.MaxOutputQueue;
            cfg.pipeline_depth = c.PipelineDepth ?? 0;
            cfg.output_drop_policy = c.OutputDropPolicy is { } drop ? (int)drop : NativeMethods.DEPZ_DROP_SOURCE_DEFAULT;
            cfg.photo_mode = c.PhotoMode ? NativeMethods.DEPZ_SWITCH_ON : NativeMethods.DEPZ_SWITCH_OFF;
            cfg.disparity_offset_px = c.DisparityOffsetPx;
            cfg.mono_eye = c.MonoEye == null ? NativeMethods.DEPZ_EYE_DEFAULT : (int)c.MonoEye.Value;
            cfg.no_frames_after_s = c.NoFramesAfterS ?? -1.0;
            cfg.engine_stall_after_s = c.EngineStallAfterS ?? -1.0;
            if (c.CanvasSize is { } cs) { cfg.canvas_width = cs.Width; cfg.canvas_height = cs.Height; }
            var recal = (c.Recalibration ?? _settings.RecalibrationConfigFor(_source.IsLive)).ToNative();
            cfg.recalibration = &recal;
            depz_roi_t roi;
            if (c.Roi != null)
            {
                roi = new depz_roi_t { struct_size = (uint)sizeof(depz_roi_t), x = c.Roi.X, y = c.Roi.Y, w = c.Roi.W, h = c.Roi.H, frame_width = c.Roi.FrameWidth };
                cfg.roi = &roi;
            }
            var uses = new List<HandleUse>();
            try
            {
                var ptrs = new IntPtr[_stages.Length];
                for (var i = 0; i < _stages.Length; i++)
                {
                    var u = new HandleUse(_stages[i].Native);
                    uses.Add(u);
                    ptrs[i] = u.Pointer;
                }
                fixed (IntPtr* pp = ptrs)
                {
                    Status.Check(NativeMethods.depz_pipeline_create(_source.Native, pp, (nuint)ptrs.Length, &cfg, out var p));
                    return p;
                }
            }
            finally
            {
                foreach (var u in uses) u.Dispose();
            }
        }

        /// <summary>Opens the source and prepares the stages (the depth stage warms its engine
        /// up). Blocks. Once per pipeline.</summary>
        public unsafe void Start(ProgressCallback? progress = null)
        {
            if (_started) throw new DepzException(ErrorCode.InvalidState, "a pipeline starts once");
            var p = Native;
            _source.AtEof = false;
            _starting = true;   // the first frames' callbacks, which may Stop, run before start returns
            try
            {
                Progress.Run(progress, (fn, user) => NativeMethods.depz_pipeline_start(p, fn, user));
                _started = true;
            }
            finally { _starting = false; }
        }

        /// <summary>Stops it: closes the source, stops the SDK's threads. Frames still held stay
        /// valid. Inside a stage's or a source's own call it returns at once, and the pipeline
        /// ends after that call (a Stop from outside then waits for that end); inside a call that
        /// Start makes, Start throws DepzException(Aborted).</summary>
        public void Stop()
        {
            // stopped already: again all the same, it waits for a stop begun in a callback
            if (_native == null || _native.IsClosed || !(_starting || _started)) return;
            _stopped = true;
            Status.Check(NativeMethods.depz_pipeline_stop(_native));
        }

        /// <summary>Closes the live source and opens it again in place (a wedged camera); the
        /// worker runs on. false, nothing done: before Start, after Stop, a replay. A reopen that
        /// fails is tried once more after 0.5 s, then thrown. timeout (null: no limit): past it
        /// DepzException(Timeout), the reopen going on. Python: reset_camera_source().</summary>
        public unsafe bool ResetCameraSource(TimeSpan? timeout = null)
        {
            if (_native == null || !_started || _stopped) return false;
            int reopened = 0;
            Status.Check(NativeMethods.depz_pipeline_reset_camera_source(_native, Status.Timeout(timeout), &reopened));
            return reopened != 0;
        }

        /// <summary>The next frame, waiting up to timeout (null: until one comes, the pipeline
        /// stops or a replay ends). null: nothing in time, or the end (Replay.AtEof). After a
        /// failure ended the run (IsRunning false) the frames made before it still come, then the
        /// failure is thrown (depz_pipeline_get). A live camera that delivers no frames is
        /// reopened once; still none after that (PipelineConfig.NoFramesAfterS), a Get with no
        /// timeout (and Frames()) throws DepzException(NoFrames) instead of waiting for ever.</summary>
        public FramePacket? Get(TimeSpan? timeout = null)
        {
            // Not IsRunning (the worker alive): a worker that failed left its last frames queued.
            if (_native == null || !_started || _stopped) return null;
            var st = NativeMethods.depz_pipeline_get(_native!, Status.Timeout(timeout), out var f);
            if (st == NativeMethods.DEPZ_E_END_OF_STREAM) { _source.AtEof = true; f.Dispose(); return null; }
            if (st == NativeMethods.DEPZ_E_TIMEOUT || st == NativeMethods.DEPZ_E_INVALID_STATE) { f.Dispose(); return null; }
            if (st != NativeMethods.DEPZ_OK) { f.Dispose(); throw Status.Failure(st); }
            return new FramePacket(f);
        }

        /// <summary>Photo mode (PipelineConfig.PhotoMode, the pipeline control "photo_mode"):
        /// run the stages on the next frame. The packet that carries their result has
        /// IsSnapshot set (WaitPhoto waits for it). Outside photo mode the stages run on every
        /// frame and this does nothing. Repeated requests before the photo is taken ask for one
        /// photo. Returns at once. Python: request_photo().</summary>
        public void RequestPhoto() => Status.Check(NativeMethods.depz_pipeline_request_photo(Native));

        /// <summary>The packet of the photo RequestPhoto asked for: the next one with
        /// IsSnapshot, the preview packets before it dropped. null when the timeout passes
        /// (null: no limit), the pipeline stops or a replay ends. Outside photo mode no packet
        /// is a photo: use Get. After a failure ended the run a photo made before it still comes,
        /// then the failure is thrown. Python: wait_photo(timeout).</summary>
        public FramePacket? WaitPhoto(TimeSpan? timeout = null)
        {
            // as Get: a run that failed may have left the photo queued
            if (_native == null || !_started || _stopped) return null;
            var st = NativeMethods.depz_pipeline_wait_photo(_native!, Status.Timeout(timeout), out var f);
            if (st == NativeMethods.DEPZ_E_END_OF_STREAM) { _source.AtEof = true; f.Dispose(); return null; }
            if (st == NativeMethods.DEPZ_E_TIMEOUT || st == NativeMethods.DEPZ_E_INVALID_STATE) { f.Dispose(); return null; }
            if (st != NativeMethods.DEPZ_OK) { f.Dispose(); throw Status.Failure(st); }
            return new FramePacket(f);
        }

        /// <summary>Every frame until the pipeline stops or a replay ends. Each packet is the
        /// caller's to dispose.</summary>
        public IEnumerable<FramePacket> Frames()
        {
            if (!IsRunning) throw new DepzException(ErrorCode.InvalidState, "the pipeline is not running");
            while (true)
            {
                var p = Get();
                if (p == null) yield break;
                yield return p;
            }
        }

        /// <summary>Started, not stopped, and its worker runs.</summary>
        public bool IsRunning => _native != null && _started && !_stopped && Info.IsRunning;

        /// <summary>What it runs.</summary>
        public unsafe PipelineInfo Info
        {
            get
            {
                depz_pipeline_info_t i;
                i.struct_size = (uint)sizeof(depz_pipeline_info_t);
                Status.Check(NativeMethods.depz_pipeline_info(Native, &i));
                return new PipelineInfo(i.is_running != 0, Utf8.Read(i.model, 48), Utf8.Read(i.variant, 48),
                    Utf8.Read(i.engine, 48), i.input_width, i.input_height, (Streams)i.streams,
                    i.has_roi != 0 ? new InferenceRoi(i.roi_x, i.roi_y, i.roi_w, i.roi_h) { FrameWidth = i.roi_frame_width } : null)
                    {
                        ModelLabel = Utf8.Read(i.model_label, 128),
                        MonoEyeApplies = i.mono_eye_applies != 0,
                        DepthScaleKind = PipelineInfo.DepthScaleKindOf(i.depth_scale_kind),
                        CanvasIntrinsics = i.has_canvas_intrinsics != 0
                            ? new Intrinsics(i.canvas_intrinsics_fx, i.canvas_intrinsics_fy, i.canvas_intrinsics_cx, i.canvas_intrinsics_cy)
                            : null,
                        CanvasFitMode = Utf8.Read(i.canvas_fit_mode, 48),
                        MaxDisparityPx = i.max_disparity_px > 0 ? i.max_disparity_px : null,
                        DisparityOffsetVerified = i.disparity_offset_verified != 0,
                        Filters = FiltersOf(i.filter_count),
                        EyesView = PipelineInfo.EyesViewOf(i.eyes_view),
                        NearestM = i.nearest_m > 0 ? i.nearest_m : null,
                        CanvasLayout = i.has_canvas_layout != 0
                            ? new CanvasLayout(i.canvas_layout_scale, i.canvas_layout_valid_w, i.canvas_layout_valid_h,
                                i.canvas_layout_pad_x, i.canvas_layout_pad_y, i.canvas_layout_eye_w, i.canvas_layout_eye_h,
                                i.canvas_layout_frame_x, i.canvas_layout_frame_y, i.canvas_layout_frame_w, i.canvas_layout_frame_h,
                                i.canvas_layout_right_shift_px, i.canvas_layout_eye == NativeMethods.DEPZ_EYE_RIGHT ? Eye.Right : Eye.Left)
                            {
                                CanvasWidth = i.canvas_layout_canvas_width, CanvasHeight = i.canvas_layout_canvas_height,
                                IsView = i.canvas_layout_is_view != 0, IsBorderReplicate = i.canvas_layout_is_border_replicate != 0,
                            }
                            : null,
                    };
            }
        }

        /// <summary>The depth stage's chain, filter by filter (depz_pipeline_filter_at), as of now.</summary>
        unsafe FilterInfo[] FiltersOf(int count)
        {
            var list = new FilterInfo[count];
            for (var k = 0; k < count; k++)
            {
                depz_pipeline_filter_t f;
                f.struct_size = (uint)sizeof(depz_pipeline_filter_t);
                Status.Check(NativeMethods.depz_pipeline_filter_at(Native, k, &f));
                list[k] = new FilterInfo(Utf8.Read(f.slug, 48), Utf8.Read(f.label, 128), Utf8.Read(f.operates_on, 16));
            }
            return list;
        }

        /// <summary>The source as the pipeline sees it.</summary>
        public unsafe SourceInfo SourceInfo
        {
            get
            {
                depz_source_info_t i;
                i.struct_size = (uint)sizeof(depz_source_info_t);
                Status.Check(NativeMethods.depz_pipeline_source_info(Native, &i));
                return SourceInfo.Of(i);
            }
        }

        /// <summary>The live performance counters.</summary>
        public unsafe PipelineMetrics Metrics()
        {
            depz_pipeline_metrics_t m;
            m.struct_size = (uint)sizeof(depz_pipeline_metrics_t);
            Status.Check(NativeMethods.depz_pipeline_metrics(Native, &m));
            return new PipelineMetrics(m.camera_fps, m.inference_fps, m.camera_drops, m.output_drops, m.camera_drops_per_s,
                m.output_drops_per_s, m.decode_p50_us, m.rectify_p50_us, m.inference_p50_us, m.inference_p95_us,
                m.postprocess_p50_us, m.worker_loop_p50_us, m.worker_loop_p95_us, m.inference_in_flight);
        }

        /// <summary>The last problem of the running pipeline; null: none.</summary>
        public unsafe ErrorInfo? LastError
        {
            get
            {
                depz_error_t e;
                e.struct_size = (uint)sizeof(depz_error_t);
                Status.Check(NativeMethods.depz_pipeline_last_error(Native, &e));
                if (e.code == NativeMethods.DEPZ_OK) return null;
                var message = Utf8.Read(e.message, 256);
                return new ErrorInfo((ErrorCode)e.code, message) { Detail = Status.RaisedFor(e.code, message)?.ToString() };
            }
        }

        /// <summary>Switches one stream on or off while it runs (Python: set_stream_enabled). On also
        /// switches on what it needs (depth needs disparity, the point cloud both). Off is refused while
        /// a stream that needs this one is on, unless <paramref name="cascade"/> (then those go off with
        /// it). Returns (Applied, Reason): (true, "") when the change was made, (false, "depended on by:
        /// depth, cloud") when it was refused, nothing changed; Info.Streams has the set in force. A set
        /// of more than one stream, or none: DepzException invalid_argument. Not atomic across threads:
        /// it reads the set in force, then sets the new one (Python's is one command to the pipeline's
        /// worker).</summary>
        public (bool Applied, string Reason) SetStreamEnabled(Streams stream, bool enabled, bool cascade = false)
        {
            if (!StreamNames.ContainsKey(stream))
                throw new DepzException(ErrorCode.InvalidArgument,
                    $"unknown stream: {(int)stream} (one of Streams.Raw, Rectified, Disparity, Depth, Cloud)");
            var now = Info.Streams;
            Streams want;
            if (enabled)
                want = StreamDeps.First(t => t.Stream == stream).Needs.Aggregate(now | stream, (b, d) => b | d);
            else
            {
                // the streams still on that need this one (Python's _STREAM_DEPS order)
                var downstream = StreamDeps.Where(t => t.Needs.Contains(stream) && (now & t.Stream) != 0).Select(t => t.Stream).ToList();
                if (downstream.Count > 0 && !cascade)
                    return (false, "depended on by: " + string.Join(", ", downstream.Select(d => StreamNames[d])));
                want = downstream.Aggregate(now & ~stream, (b, d) => b & ~d);
            }
            Status.Check(NativeMethods.depz_pipeline_set_streams(Native, (uint)want, cascade ? 1 : 0));
            return (true, "");
        }

        /// <summary>Python's _STREAM_NAMES, in its order.</summary>
        static readonly Dictionary<Streams, string> StreamNames = new()
        {
            [Streams.Raw] = "raw", [Streams.Rectified] = "rectified", [Streams.Disparity] = "disparity",
            [Streams.Depth] = "depth", [Streams.Cloud] = "cloud",
        };

        /// <summary>Python's _STREAM_DEPS: what each stream needs, spelled out transitively (in
        /// _STREAM_NAMES's order, which a refusal's reason follows).</summary>
        static readonly (Streams Stream, Streams[] Needs)[] StreamDeps =
        {
            (Streams.Raw, Array.Empty<Streams>()), (Streams.Rectified, Array.Empty<Streams>()),
            (Streams.Disparity, Array.Empty<Streams>()), (Streams.Depth, new[] { Streams.Disparity }),
            (Streams.Cloud, new[] { Streams.Disparity, Streams.Depth }),
        };

        /// <summary>The calibration in force now (with its correction): a snapshot.</summary>
        public Calibration ActiveCalibration
        {
            get
            {
                Status.Check(NativeMethods.depz_pipeline_calibration(Native, out var c));
                return new Calibration(c);
            }
        }

        /// <summary>Puts a whole calibration in force (Python: set_calibration): from then on it is
        /// what recalibration corrects, starting from no correction; a pipeline not running takes
        /// it at once. A running one: DepzException timeout / invalid_state as the reference's.</summary>
        public void SetCalibration(Calibration calibration)
        {
            if (calibration == null) throw new DepzException(ErrorCode.InvalidArgument, "calibration must be a Calibration");
            Status.Check(NativeMethods.depz_pipeline_set_calibration(Native, calibration.Handle));
        }

        /// <summary>Corrects the source's calibration by a correction (Python: apply_correction):
        /// absolute against the source's calibration, so applying it twice changes nothing;
        /// extrinsics only. A term that is not a finite number: DepzException invalid_argument,
        /// nothing changed; a source without a stereo calibration: unavailable.</summary>
        public void ApplyCorrection(Correction correction)
        {
            if (correction == null) throw new DepzException(ErrorCode.InvalidArgument, "correction must be a Correction");
            Status.Check(NativeMethods.depz_pipeline_apply_correction(Native, correction.Pitch, correction.Roll,
                correction.Yaw, correction.Ty));
        }

        /// <summary>The controls of a scope (a stage's: its name; a filter's: its slug).</summary>
        public ControlSet Controls(ControlScope scope, string? owner = null) => new ControlSet(this, scope, owner);

        /// <summary>Sets the depth stage's region while it runs; null: the whole frame.</summary>
        public unsafe void SetRoi(InferenceRoi? roi)
        {
            if (roi == null)
            {
                Status.Check(NativeMethods.depz_pipeline_clear_roi(Native));
                return;
            }
            var r = new depz_roi_t { struct_size = (uint)sizeof(depz_roi_t), x = roi.X, y = roi.Y, w = roi.W, h = roi.H, frame_width = roi.FrameWidth };
            Status.Check(NativeMethods.depz_pipeline_set_roi(Native, &r));
        }

        /// <summary>Depth (metres, 0 where none) from a disparity image of this pipeline's canvas.</summary>
        public unsafe void DisparityToDepth(ImageView disparity, Span<float> depth)
        {
            if (depth.Length < disparity.Width * disparity.Height) throw new ArgumentException("depth is too small", nameof(depth));
            var img = disparity.Native();
            fixed (float* pd = depth)
                Status.Check(NativeMethods.depz_pipeline_disparity_to_depth(Native, &img, pd, disparity.Width * 4));
            GC.KeepAlive(disparity);
        }

        /// <summary>Stops it and releases the native pipeline.</summary>
        public void Dispose()
        {
            try { Stop(); }
            finally { _native?.Dispose(); }
        }
    }

    /// <summary>Runs a blocking call with a progress callback (a GCHandle of the delegate for
    /// the call's duration; the native function pointer is a static one).</summary>
    internal static unsafe class Progress
    {
        internal delegate int Call(IntPtr fn, void* user);

        private static readonly NativeMethods.depz_progress_fn Fn = OnProgress;
        private static readonly IntPtr FnPtr = Marshal.GetFunctionPointerForDelegate(Fn);

        public static void Run(ProgressCallback? progress, Call call)
        {
            if (progress == null)
            {
                Status.Check(call(IntPtr.Zero, null));
                return;
            }
            var box = new Box(progress);
            var user = UserPtr.Alloc(box);
            try
            {
                var st = call(FnPtr, user);
                if (box.Error != null && st == NativeMethods.DEPZ_E_ABORTED) throw box.Error;
                Status.Check(st);
            }
            finally { UserPtr.Free(user); }
        }

        private sealed class Box
        {
            public readonly ProgressCallback Callback;
            public Exception? Error;
            public Box(ProgressCallback cb) { Callback = cb; }
        }

        [MonoPInvokeCallback(typeof(NativeMethods.depz_progress_fn))]
        private static int OnProgress(void* user, byte* stage, long done, long total)
        {
            var box = UserPtr.Get<Box>(user);
            try { return box.Callback(Utf8.Read(stage), done, total) ? 0 : 1; }
            catch (Exception ex)
            {
                box.Error = ex;   // rethrown by Run on the caller's thread
                return 1;
            }
        }
    }

    /// <summary>Options of a recording (Python: RecordingOptions).</summary>
    public sealed record RecordingOptions
    {
        /// <summary>{name: value} the file starts with; null: as the camera reports them.</summary>
        public IReadOnlyDictionary<string, object?>? CameraControls { get; init; }
    }

    /// <summary>A finished recording (Python: RecordingResult).</summary>
    public sealed record RecordingResult(string Path, long Frames, long Bytes, double DurationS, long Dropped, int Width,
        int Height, string CaptureMode, string? Error);

    /// <summary>A recording under way (Python: RecordingStatus).</summary>
    public sealed record RecordingStatus(bool IsRecording, string Path, long FramesWritten, long BytesWritten, long Dropped,
        double DurationS, bool IsPaused, int Width, int Height, string CaptureMode, string? Error);

    /// <summary>Records the pipeline's source to an MKV file (Python: pipeline.recording).</summary>
    public sealed class Recording
    {
        private readonly Pipeline _p;
        internal Recording(Pipeline p) { _p = p; }

        /// <summary>Starts recording on a running pipeline.</summary>
        public unsafe void Start(string path, RecordingOptions? options = null)
        {
            depz_recording_options_t o;
            NativeMethods.depz_recording_options_init(&o);
            var controls = options?.CameraControls == null ? null : Utf8.Bytes(Json.Write(options.CameraControls));
            var pp = Utf8.Bytes(path);
            fixed (byte* pc = controls)
            fixed (byte* ppath = pp)
            {
                o.camera_controls_json = pc;
                Interop.Status.Check(NativeMethods.depz_recording_start(_p.Native, ppath, &o));
            }
        }

        /// <summary>Finishes the file.</summary>
        public unsafe RecordingResult Stop()
        {
            depz_recording_result_t r;
            r.struct_size = (uint)sizeof(depz_recording_result_t);
            Interop.Status.Check(NativeMethods.depz_recording_stop(_p.Native, &r));
            return Result(r);
        }

        /// <summary>Stops writing frames, keeping the file open.</summary>
        public void Pause() => Interop.Status.Check(NativeMethods.depz_recording_pause(_p.Native));

        /// <summary>Writes frames again.</summary>
        public void Resume() => Interop.Status.Check(NativeMethods.depz_recording_resume(_p.Native));

        /// <summary>The recording under way; null when idle.</summary>
        public unsafe RecordingStatus? Status()
        {
            depz_recording_status_t s;
            s.struct_size = (uint)sizeof(depz_recording_status_t);
            Interop.Status.Check(NativeMethods.depz_recording_status(_p.Native, &s));
            var path = Utf8.Read(s.path, 4096);
            if (path.Length == 0) return null;
            return new RecordingStatus(s.is_recording != 0, path, s.frames_written, s.bytes_written, s.dropped, s.duration_s,
                s.is_paused != 0, s.width, s.height, Utf8.Read(s.capture_mode, 48), s.has_error != 0 ? Utf8.Read(s.error, 256) : null);
        }

        /// <summary>A recording of one frame: the next the source delivers.</summary>
        public unsafe RecordingResult CaptureStill(string path, TimeSpan? timeout = null)
        {
            depz_recording_result_t r;
            r.struct_size = (uint)sizeof(depz_recording_result_t);
            var pp = Utf8.Bytes(path);
            fixed (byte* ppath = pp)
                Interop.Status.Check(NativeMethods.depz_recording_capture_still(_p.Native, ppath,
                    Interop.Status.Timeout(timeout ?? TimeSpan.FromSeconds(2)), &r));
            return Result(r);
        }

        private static unsafe RecordingResult Result(depz_recording_result_t r) =>
            new RecordingResult(Utf8.Read(r.path, 4096), r.frames, r.bytes, r.duration_s, r.dropped, r.width, r.height,
                Utf8.Read(r.capture_mode, 48), r.has_error != 0 ? Utf8.Read(r.error, 256) : null);
    }

    /// <summary>A replay's position (Python: pipeline.replay).</summary>
    public sealed class Replay
    {
        private readonly Pipeline _p;
        internal Replay(Pipeline p) { _p = p; }

        /// <summary>True once a recording that does not loop has given its last frame.</summary>
        public bool AtEof => _p.Source.AtEof;

        /// <summary>The replay is paused (also when it paused itself at its end). Python: is_paused.</summary>
        public unsafe bool IsPaused
        {
            get
            {
                depz_replay_status_t r;
                r.struct_size = (uint)sizeof(depz_replay_status_t);
                Interop.Status.Check(NativeMethods.depz_replay_status(_p.Native, &r));
                return r.is_paused != 0;
            }
        }

        /// <summary>No new frames until <see cref="Resume"/> (a seek or a step still shows the frame
        /// it lands on). Python: pause.</summary>
        public void Pause() => Interop.Status.Check(NativeMethods.depz_replay_pause(_p.Native));

        /// <summary>Plays on from where it is. Python: resume.</summary>
        public void Resume() => Interop.Status.Check(NativeMethods.depz_replay_resume(_p.Native));

        /// <summary>Goes to a time (ptsUs, microseconds from the first frame: FramePacket.PtsUs) or
        /// to a frame by its index (frame, 0-based); exactly one (else
        /// DepzException(InvalidArgument)). On the running pipeline's worker between two frames:
        /// the frames in the output queue are dropped, stateful stages start over, and
        /// <see cref="AtEof"/> is false again (a seek of the source alone,
        /// <see cref="MkvSource.SeekRelativeUs"/>, leaves the end the pipeline saw). Not running:
        /// DepzException(InvalidState). Python: seek(pts_us, frame=).</summary>
        public void Seek(long? ptsUs = null, long? frame = null)
        {
            if (ptsUs.HasValue == frame.HasValue)
                throw new DepzException(ErrorCode.InvalidArgument, "seek takes exactly one of ptsUs and frame");
            Interop.Status.Check(ptsUs is { } t ? NativeMethods.depz_replay_seek_us(_p.Native, t)
                                                : NativeMethods.depz_replay_seek_frame(_p.Native, frame!.Value));
            _p.Source.AtEof = false;
        }

        /// <summary>Exactly one frame forward (+1) or back (-1); pause first, or playing on moves past
        /// it. Stateful stages keep their state. Python: step.</summary>
        public void Step(int direction)
        {
            if (direction != 1 && direction != -1)
                throw new DepzException(ErrorCode.InvalidArgument, $"step takes +1 or -1, got {direction}");
            Interop.Status.Check(NativeMethods.depz_replay_step(_p.Native, direction));
            _p.Source.AtEof = false;
        }
    }
}
