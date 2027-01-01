// SPDX-License-Identifier: Apache-2.0
// Live depth: lists the attached cameras and shows the first usable one's depth in a Texture2D.
//
// The model is the classical sgbm (no download). A worker thread takes the pipeline's frames
// and turns each depth image (metres) into grey pixels in one of three preallocated buffers;
// the main thread uploads the newest finished one with Texture2D.LoadRawTextureData + Apply.
// The handoff is lock-free and keeps only the latest frame (triple buffering): neither thread
// waits for the other, and nothing is allocated per frame by this script.
//
// Mono: MonoModel (or -depzMono left|right) runs the catalog's model for one eye
// (DepzInference.DefaultModel(mono: true): Metric3D, downloaded on first use, onnx-cpu) instead of
// sgbm, on the eye MonoEye of a stereo camera (a mono camera, an Odin, always gets it: sgbm needs
// two eyes). Its depth is metres when the model is metric and the canvas has a focal length,
// else "relative" (PipelineInfo.DepthScaleKind, shown). Set the scale: click points of known
// distance on the picture (ScaleDistanceMetres each), then "Fit scale" (DepthStage.FitDepthScale:
// 1 point for a metric model, 2 or more at different depths for a relative one); "Reset scale"
// gives the model's defaults back.
//
// The model is made and the pipeline started on the worker thread too: a first start may download a model or build an
// engine for minutes. DepzUnityProgress.OnMainThread brings the progress to the main thread, which shows it;
// OnDestroy cancels it.
//
// A recording instead of a camera: RecordingPath, or -depzRecording <path> on the command line.
// MaxFrames (or -depzFrames <n>) stops after n frames; in batch mode the player then quits
// (exit code 0 when frames arrived, 1 when not).
using System;
using System.Collections.Generic;
using System.Text;
using System.Threading;
using Depz.Camera.Sdk;
using Depz.Camera.Sdk.Unity;
using UnityEngine;

namespace Depz.Camera.Sdk.Samples
{
    /// <summary>Shows a DEPZ camera's (or a recording's) live depth.</summary>
    public sealed class DepzLiveDepth : MonoBehaviour
    {
        /// <summary>A recording (.mkv) to play instead of a camera; empty: the first usable camera.</summary>
        public string RecordingPath = "";

        /// <summary>Stop after this many frames; 0: never.</summary>
        public int MaxFrames;

        /// <summary>Nearest shown distance, metres (white).</summary>
        public float NearMetres = 0.3f;

        /// <summary>Farthest shown distance, metres (black).</summary>
        public float FarMetres = 5f;

        /// <summary>Mono model + eye: the catalog's model for one eye instead of sgbm (always on
        /// a mono camera).</summary>
        public bool MonoModel;

        /// <summary>The eye the mono model sees on a stereo camera.</summary>
        public Eye MonoEye = Eye.Left;

        /// <summary>The true distance of the next point clicked for the scale fit, metres.</summary>
        public float ScaleDistanceMetres = 1f;

        private DepthStage _depth;
        private bool _mono;
        private readonly List<(double X, double Y, double DistanceM)> _scalePoints = new List<(double, double, double)>();
        private volatile string _scaleKind = "";

        private const int FreshBit = 4;   // _ready's flag: a frame the main thread has not taken yet

        private Texture2D _texture;
        private Inference _inference;
        private Pipeline _pipeline;
        private Thread _worker;
        private readonly CancellationTokenSource _cancel = new CancellationTokenSource();
        private string _progress = "";     // what the start is at (main thread)
        private volatile bool _running;    // the pipeline has started
        private volatile bool _stop;
        private volatile bool _failed;   // the worker ended with an error (_status), not reported yet

        // three buffers: the worker fills _buffers[_back], the main thread shows _buffers[_front],
        // _ready holds the third (the newest finished one) plus FreshBit
        private byte[][] _buffers;
        private int _width, _height;
        private int _back = 0, _ready = 1, _front = 2;
        private int _frames, _shown;
        private volatile string _status = "starting";
        private string _cameras = "";

        // the recording's base calibration (known before Open) has one eye
        private static bool OneEyeRecording(MkvSource source)
        {
            using (var cal = source.BaseCalibration)
                return cal != null && !cal.IsStereo;
        }

        private void Start()
        {
            ReadCommandLine();
            _cameras = ListCameras();
            Debug.Log("DEPZ live depth: " + _cameras);
            var progress = DepzUnityProgress.OnMainThread(e => _progress = Describe(e), _cancel.Token);
            _worker = new Thread(() => Work(progress)) { IsBackground = true, Name = "DEPZ live depth" };
            _worker.Start();
        }

        // one line for a person: what the first start is at
        private static string Describe(ProgressEvent e)
        {
            var time = $"{(int)e.ElapsedS} s";
            switch (e.Step)
            {
                case ProgressStep.Camera: return "opening the camera " + e.Name;
                case ProgressStep.Download:
                    return e.Total > 0 && e.Done is { } done ? $"downloading {e.Name}: {done / 1e6:0.0} of {e.Total / 1e6:0.0} MB" : "downloading " + e.Name;
                case ProgressStep.Prepare: return $"preparing the model on {e.Name}, {time}";
                default: return $"{e.Step}, {time}";
            }
        }

        // on the worker thread
        private void Open(ProgressCallback progress)
        {
            FrameSource source = string.IsNullOrEmpty(RecordingPath)
                ? new CameraSource(DepzSdk.FindCamera())
                : new MkvSource(RecordingPath, ReplayMode.EveryFrame, loop: MaxFrames == 0, pacePlayback: true);
            // a mono camera or a one-eye recording has one eye: the model for one eye, whatever
            // MonoModel says
            var mono = _mono = MonoModel || (source is CameraSource cs && !cs.CameraInfo.IsStereo)
                               || (source is MkvSource ms && OneEyeRecording(ms));
            var (family, variant) = mono
                ? DepzInference.DefaultModel(mono: true) ?? throw new DepzException(ErrorCode.NotFound, "the catalog names no model for one eye")
                : ("sgbm", "360x640");
            _inference = DepzInference.BuildInference(family, variant, mono ? "onnx-cpu" : null, progress: progress);
            _depth = new DepthStage(_inference);
            _pipeline = new Pipeline(source, new Stage[] { _depth },
                new PipelineConfig
                {
                    Streams = Streams.Depth, MaxOutputQueue = 2, OutputDropPolicy = DropPolicy.DropOldest,
                    MonoEye = mono ? MonoEye : (Eye?)null,
                });
            _pipeline.Start(progress: progress);
            var info = _pipeline.Info;
            _scaleKind = info.DepthScaleKind;
            _status = "running: " + (string.IsNullOrEmpty(RecordingPath) ? "camera" : RecordingPath) + ", " + info.ModelLabel
                      + (info.MonoEyeApplies ? ", " + MonoEye + " eye" : "");
            _running = true;
        }

        private void ReadCommandLine()
        {
            var args = Environment.GetCommandLineArgs();
            for (var i = 0; i + 1 < args.Length; i++)
            {
                if (args[i] == "-depzRecording") RecordingPath = args[i + 1];
                else if (args[i] == "-depzFrames" && int.TryParse(args[i + 1], out var n)) MaxFrames = n;
                else if (args[i] == "-depzMono")
                {
                    MonoModel = true;
                    MonoEye = args[i + 1] == "right" ? Eye.Right : Eye.Left;
                }
            }
        }

        private static string ListCameras()
        {
            try
            {
                var sb = new StringBuilder("DEPZ SDK " + DepzSdk.Version + "\n");
                var cameras = DepzSdk.ScanCameras();
                if (cameras.Count == 0) sb.Append("no camera attached\n");
                foreach (var c in cameras)
                    sb.Append(c.Serial).Append("  ").Append(c.Name).Append("  ").Append(c.State)
                      .Append(c.Code == null ? "" : "  (" + c.Message + ")").Append('\n');
                return sb.ToString();
            }
            catch (DepzException e)
            {
                return "camera scan failed: " + e.Message + "\n";
            }
        }

        // the worker thread: the start, then frames -> grey pixels in _buffers[_back] -> published as _ready
        private void Work(ProgressCallback progress)
        {
            var timeout = TimeSpan.FromMilliseconds(200);
            try
            {
                Open(progress);
                var running = _status;
                while (!_stop)
                {
                    using (var packet = _pipeline.Get(timeout))
                    {
                        if (packet == null)
                        {
                            if (_pipeline.Source.AtEof) { _status = "end of the recording"; return; }
                            // an open camera that sends nothing: the pipeline reopens it once by
                            // itself; a Get with no timeout would throw NoFrames when that fails too
                            if (_pipeline.LastError is { Code: ErrorCode.NoFrames } stall)
                                _status = "the camera delivers no frames: " + stall.Message;
                            continue;
                        }
                        if (!ReferenceEquals(_status, running) && _status.StartsWith("the camera delivers no frames"))
                            _status = running;
                        // depth, metres (the native SDK turns the model's disparity into depth)
                        var depth = packet.Depth;
                        if (depth == null || depth.Format != PixelFormat.F32) continue;
                        if (_buffers == null)
                        {
                            // once: the size is the pipeline's, the same for every frame
                            _width = depth.Width;
                            _height = depth.Height;
                            // the main thread reads them only after the Interlocked.Exchange below (a full fence)
                            _buffers = new[] { new byte[_width * _height * 4], new byte[_width * _height * 4], new byte[_width * _height * 4] };
                        }
                        if (depth.Width != _width || depth.Height != _height) continue;
                        Fill(depth, _buffers[_back]);
                        _back = Interlocked.Exchange(ref _ready, _back | FreshBit) & ~FreshBit;
                        Interlocked.Increment(ref _frames);
                    }
                }
            }
            catch (DepzException e) when (e.Code == ErrorCode.Aborted && _cancel.IsCancellationRequested) { }   // OnDestroy
            catch (DepzException e)
            {
                _status = "failed: " + e.Code.Value() + ": " + e.Message;
                _failed = true;   // after the status: Update reports it
            }
        }

        private void Fill(ImageView depth, byte[] rgba)
        {
            // near (white) .. far (black)
            var near = NearMetres;
            var scale = 255f / Mathf.Max(0.01f, FarMetres - NearMetres);
            for (var y = 0; y < _height; y++)
            {
                // Texture2D rows go bottom to top
                var row = depth.Row<float>(y);
                var o = (_height - 1 - y) * _width * 4;
                for (var x = 0; x < _width; x++, o += 4)
                {
                    var m = row[x];
                    byte g = 0;
                    if (m > 0f && !float.IsInfinity(m) && !float.IsNaN(m))
                        g = (byte)(255f - Mathf.Clamp((m - near) * scale, 0f, 255f));
                    rgba[o] = g;
                    rgba[o + 1] = g;
                    rgba[o + 2] = g;
                    rgba[o + 3] = 255;
                }
            }
        }

        private void Update()
        {
            if ((Volatile.Read(ref _ready) & FreshBit) != 0)
            {
                _front = Interlocked.Exchange(ref _ready, _front) & ~FreshBit;
                if (_texture == null)
                    _texture = new Texture2D(_width, _height, TextureFormat.RGBA32, false) { filterMode = FilterMode.Bilinear };
                _texture.LoadRawTextureData(_buffers[_front]);
                _texture.Apply(false);
                _shown++;
            }
            if (_failed)
            {
                _failed = false;   // reported once; the status stays on the screen
                Debug.LogError("DEPZ live depth: " + _status);
                if (Application.isBatchMode) Application.Quit(1);
                return;
            }
            if (MaxFrames > 0 && Volatile.Read(ref _frames) >= MaxFrames || _status == "end of the recording")
                Finish();
        }

        private void Finish()
        {
            if (!enabled) return;
            enabled = false;
            Debug.Log($"DEPZ live depth: {Volatile.Read(ref _frames)} frames of depth, {_shown} shown");
            if (Application.isBatchMode) Application.Quit(_frames > 0 ? 0 : 1);
        }

        private void OnGUI()
        {
            if (_texture != null)
            {
                var h = Screen.height - 120f;
                var w = h * _texture.width / _texture.height;
                var picture = new Rect(10, 110, w, h);
                GUI.DrawTexture(picture, _texture, ScaleMode.ScaleToFit, false);
                // a click on the picture: a point of the scale fit, in pixels of the depth map
                // (the texture is the depth map, shown with its rows as they come)
                var e = Event.current;
                if (_mono && e.type == EventType.MouseDown && picture.Contains(e.mousePosition))
                {
                    _scalePoints.Add(((e.mousePosition.x - picture.x) * _width / picture.width,
                                      (e.mousePosition.y - picture.y) * _height / picture.height, ScaleDistanceMetres));
                    e.Use();
                }
            }
            GUI.Label(new Rect(10, 10, Screen.width - 20, 100), _cameras + (_status == "starting" && _progress.Length > 0 ? _progress : _status) + (_scaleKind.Length > 0 ? ", depth: " + _scaleKind : ""));
            if (!_running || !_mono) return;
            var x = Screen.width - 230f;
            GUI.Label(new Rect(x, 10, 220, 20), $"scale points: {_scalePoints.Count} (click the picture)");
            if (GUI.Button(new Rect(x, 35, 105, 25), "Fit scale")) Scale(() => _depth.FitDepthScale(_scalePoints));
            if (GUI.Button(new Rect(x + 115, 35, 105, 25), "Reset scale")) Scale(_depth.ResetDepthScale);
        }

        // the scale fit or reset (between frames, by the pipeline); a refusal (too few points, a
        // point without depth, ...) changes nothing and is shown
        private void Scale(Func<IReadOnlyDictionary<string, double>> call)
        {
            try
            {
                var controls = call();
                _scaleKind = _pipeline.Info.DepthScaleKind;
                Debug.Log($"DEPZ live depth: depth_scale {controls["depth_scale"]}, depth_offset {controls["depth_offset"]}");
            }
            catch (DepzException e)
            {
                var reason = e.Details.TryGetValue("reason", out var r) ? " (" + r + ")" : "";
                Debug.LogWarning("DEPZ live depth: scale not set: " + e.Code.Value() + reason + ": " + e.Message);
            }
            finally { _scalePoints.Clear(); }
        }

        private void OnDestroy()
        {
            _stop = true;
            _cancel.Cancel();   // a start under way ends at its next event
            if (_worker == null || _worker.Join(3000)) Release();
            else ThreadPool.QueueUserWorkItem(_ => { _worker.Join(); Release(); });   // an engine's build ends first
            if (_texture != null) Destroy(_texture);
        }

        // after the worker's end
        private void Release()
        {
            _pipeline?.Stop();
            _pipeline?.Dispose();
            _depth?.Dispose();
            _inference?.Dispose();
        }
    }
}
