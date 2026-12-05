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
    }

    /// <summary>The live performance counters, a snapshot (Python: PipelineMetrics).</summary>
    public sealed record PipelineMetrics(double CameraFps, double InferenceFps, long CameraDrops, long OutputDrops,
        double CameraDropsPerS, double OutputDropsPerS, long DecodeP50Us, long RectifyP50Us, long InferenceP50Us,
        long InferenceP95Us, long PostprocessP50Us, long WorkerLoopP50Us, long WorkerLoopP95Us, long InferenceInFlight);

    /// <summary>What went wrong in a running pipeline (Python: ErrorInfo).</summary>
    public sealed record ErrorInfo(ErrorCode Code, string Message);

    /// <summary>The SDK's pipeline: source, decode, rectify, stages, FramePacket (Python:
    /// Pipeline). Construction does no I/O; Start opens the source (once per instance);
    /// Get gives the next frame; Stop is idempotent; Dispose stops and releases it.</summary>
    public sealed class Pipeline : IDisposable
    {
        private readonly FrameSource _source;
        private readonly Stage[] _stages;
        private readonly PipelineConfig _config;
        private depz_pipeline_handle? _native;
        private bool _started, _stopped;

        /// <summary>A pipeline on a source with its stages, run in this order on every frame.</summary>
        public Pipeline(FrameSource source, IEnumerable<Stage>? stages = null, PipelineConfig? config = null)
        {
            _source = source ?? throw new ArgumentNullException(nameof(source));
            _stages = (stages ?? Array.Empty<Stage>()).ToArray();
            _config = config ?? new PipelineConfig();
            if (_config.MaxOutputQueue < 1) throw new ArgumentOutOfRangeException(nameof(config), "MaxOutputQueue must be >= 1");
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
            if (c.CanvasSize is { } cs) { cfg.canvas_width = cs.Width; cfg.canvas_height = cs.Height; }
            var recal = (c.Recalibration ?? DepzSdk.CurrentSettings.RecalibrationConfigFor(_source.IsLive)).ToNative();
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
            Progress.Run(progress, (fn, user) => NativeMethods.depz_pipeline_start(p, fn, user));
            _started = true;
            _source.AtEof = false;
        }

        /// <summary>Stops it: closes the source, stops the SDK's threads. Frames still held stay valid.</summary>
        public void Stop()
        {
            if (_native == null || !_started || _stopped) return;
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
        /// failure is thrown (depz_pipeline_get).</summary>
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
        /// is a photo: use Get. Python: wait_photo(timeout).</summary>
        public FramePacket? WaitPhoto(TimeSpan? timeout = null)
        {
            if (!IsRunning) return null;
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
                    { ModelLabel = Utf8.Read(i.model_label, 128) };
            }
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
                return e.code == NativeMethods.DEPZ_OK ? null : new ErrorInfo((ErrorCode)e.code, Utf8.Read(e.message, 256));
            }
        }

        /// <summary>Turns a stream on or off while it runs; off is refused while a stream on
        /// depends on it unless cascade.</summary>
        public void SetStreamEnabled(Streams stream, bool enabled, bool cascade = false)
        {
            var now = Info.Streams;
            var want = enabled ? now | stream : now & ~stream;
            Status.Check(NativeMethods.depz_pipeline_set_streams(Native, (uint)want, cascade ? 1 : 0));
        }

        /// <summary>The calibration in force now (with its correction): a snapshot.</summary>
        public Calibration ActiveCalibration
        {
            get
            {
                Status.Check(NativeMethods.depz_pipeline_calibration(Native, out var c));
                return new Calibration(c);
            }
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
    }
}
