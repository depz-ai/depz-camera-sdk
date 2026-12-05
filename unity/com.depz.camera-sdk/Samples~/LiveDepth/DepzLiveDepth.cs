// SPDX-License-Identifier: Apache-2.0
// Live depth: lists the attached cameras and shows the first usable one's depth in a Texture2D.
//
// The model is the classical sgbm (no download). A worker thread takes the pipeline's frames
// and turns each depth image (metres) into grey pixels in one of three preallocated buffers;
// the main thread uploads the newest finished one with Texture2D.LoadRawTextureData + Apply.
// The handoff is lock-free and keeps only the latest frame (triple buffering): neither thread
// waits for the other, and nothing is allocated per frame by this script.
//
// A recording instead of a camera: RecordingPath, or -depzRecording <path> on the command line.
// MaxFrames (or -depzFrames <n>) stops after n frames; in batch mode the player then quits
// (exit code 0 when frames arrived, 1 when not).
using System;
using System.Text;
using System.Threading;
using Depz.Camera.Sdk;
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

        private const int FreshBit = 4;   // _ready's flag: a frame the main thread has not taken yet

        private Texture2D _texture;
        private Inference _inference;
        private Pipeline _pipeline;
        private Thread _worker;
        private volatile bool _stop;

        // three buffers: the worker fills _buffers[_back], the main thread shows _buffers[_front],
        // _ready holds the third (the newest finished one) plus FreshBit
        private byte[][] _buffers;
        private int _width, _height;
        private int _back = 0, _ready = 1, _front = 2;
        private int _frames, _shown;
        private volatile string _status = "starting";
        private string _cameras = "";

        private void Start()
        {
            ReadCommandLine();
            _cameras = ListCameras();
            Debug.Log("DEPZ live depth: " + _cameras);
            try
            {
                FrameSource source = string.IsNullOrEmpty(RecordingPath)
                    ? new CameraSource(DepzSdk.FindCamera())
                    : new MkvSource(RecordingPath, ReplayMode.EveryFrame, loop: MaxFrames == 0, pacePlayback: true);
                _inference = DepzInference.BuildInference("sgbm", "360x640");
                _pipeline = new Pipeline(source, new Stage[] { new DepthStage(_inference) },
                    new PipelineConfig { Streams = Streams.Depth, MaxOutputQueue = 2, OutputDropPolicy = DropPolicy.DropOldest });
                _pipeline.Start();
                _status = "running: " + (string.IsNullOrEmpty(RecordingPath) ? "camera" : RecordingPath);
                _worker = new Thread(Work) { IsBackground = true, Name = "DEPZ live depth" };
                _worker.Start();
            }
            catch (DepzException e)
            {
                _status = "failed: " + e.Code.Value() + ": " + e.Message;
                Debug.LogError("DEPZ live depth " + _status);
                if (Application.isBatchMode) Application.Quit(1);
            }
        }

        private void ReadCommandLine()
        {
            var args = Environment.GetCommandLineArgs();
            for (var i = 0; i + 1 < args.Length; i++)
            {
                if (args[i] == "-depzRecording") RecordingPath = args[i + 1];
                else if (args[i] == "-depzFrames" && int.TryParse(args[i + 1], out var n)) MaxFrames = n;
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

        // the worker thread: frames -> grey pixels in _buffers[_back] -> published as _ready
        private void Work()
        {
            var timeout = TimeSpan.FromMilliseconds(200);
            try
            {
                while (!_stop)
                {
                    using (var packet = _pipeline.Get(timeout))
                    {
                        if (packet == null)
                        {
                            if (_pipeline.Source.AtEof) { _status = "end of the recording"; return; }
                            continue;
                        }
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
            catch (DepzException e)
            {
                _status = "failed: " + e.Code.Value() + ": " + e.Message;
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
                GUI.DrawTexture(new Rect(10, 110, w, h), _texture, ScaleMode.ScaleToFit, false);
            }
            GUI.Label(new Rect(10, 10, Screen.width - 20, 100), _cameras + _status);
        }

        private void OnDestroy()
        {
            _stop = true;
            _worker?.Join(2000);
            _pipeline?.Stop();
            _pipeline?.Dispose();
            _inference?.Dispose();
            if (_texture != null) Destroy(_texture);
        }
    }
}
