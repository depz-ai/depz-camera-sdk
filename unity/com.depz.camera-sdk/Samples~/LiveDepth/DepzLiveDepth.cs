// SPDX-License-Identifier: Apache-2.0
// Live depth: lists the attached cameras and shows the first one's depth, in grey, on a computer, on Android and in a
// web build.
//
// DepzPlayer does the work: its calls are awaited, its frames come on the main thread, its Depth is a texture in metres
// that the shader DepzDepth turns into grey.
//
// One eye: MonoModel (or -depzMono left|right) runs the catalog's model for one eye (downloaded on first use) instead of
// sgbm, on the eye MonoEye of a stereo camera (a camera with one eye, an Odin, always gets it). Its depth is metres when
// the model is metric and the canvas has a focal length, else "relative" (PipelineInfo.DepthScaleKind, shown). Set the
// scale: click points of known distance on the picture (ScaleDistanceMetres each), then "Fit scale"
// (DepthStage.FitDepthScale: 1 point for a metric model, 2 or more at different depths for a relative one); "Reset scale"
// gives the model's defaults back. Not in a browser.
//
// On Android the user is asked for the camera first (DepzAndroidCameras); the depth starts when it is there, ends when
// the app goes to the background and starts anew when it comes back or the camera is plugged in again.
//
// A recording instead of a camera: RecordingPath (in a web build its address), or -depzRecording <path> on the command
// line. MaxFrames (or -depzFrames <n>) stops after n frames; in batch mode the player then quits (exit code 0 when
// frames arrived, 1 when not).
using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading;
using Depz.Camera.Sdk;
using Depz.Camera.Sdk.Unity;
using UnityEngine;

namespace Depz.Camera.Sdk.Samples
{
    /// <summary>Shows a DEPZ camera's (or a recording's) live depth.</summary>
    public sealed class DepzLiveDepth : MonoBehaviour
    {
        /// <summary>A recording (.mkv) to play instead of a camera; empty: the first camera.</summary>
        public string RecordingPath = "";

        /// <summary>Stop after this many frames; 0: never.</summary>
        public int MaxFrames;

        /// <summary>Nearest shown distance, metres (white).</summary>
        public float NearMetres = 0.3f;

        /// <summary>Farthest shown distance, metres (black).</summary>
        public float FarMetres = 5f;

        /// <summary>The shader DepzDepth, beside this script.</summary>
        public Shader DepthShader;

        /// <summary>The catalog's model for one eye instead of sgbm (always with a camera that has one eye).</summary>
        public bool MonoModel;

        /// <summary>The eye the model for one eye sees on a stereo camera.</summary>
        public Eye MonoEye = Eye.Left;

        /// <summary>The true distance of the next point clicked for the scale fit, metres.</summary>
        public float ScaleDistanceMetres = 1f;

        /// <summary>The depth pictures shown so far.</summary>
        public int Shown { get; private set; }

        private DepzPlayer _player;
        private CancellationTokenSource _running;   // null: nothing runs or opens
        private Material _material;
        private RenderTexture _grey;
        private string _status = "starting", _cameras = "", _scaleKind = "";
        private readonly List<(double X, double Y, double DistanceM)> _scalePoints = new List<(double, double, double)>();

        private bool Live => string.IsNullOrEmpty(RecordingPath);

        private void Start()
        {
            if (Application.platform != RuntimePlatform.WebGLPlayer)
            {
                ReadCommandLine();
                Debug.Log("DEPZ SDK " + DepzSdk.Version);
            }
            if (Application.isMobilePlatform) Screen.sleepTimeout = SleepTimeout.NeverSleep;
            _material = new Material(DepthShader);
            DepzAndroidCameras.Changed += OnCameras;
            if (Live) DepzAndroidCameras.Start();   // on a computer and in a browser: there at once
            Begin();
        }

        private void OnCameras()
        {
            if (Live && DepzAndroidCameras.Access != DepzCameraAccess.Ready) End();   // unplugged
            Begin();
        }

        // starts the depth when its camera (or recording) is there and it does not run already
        private async void Begin()
        {
            if (_running != null || !enabled) return;
            if (Live && DepzAndroidCameras.Access != DepzCameraAccess.Ready)
            {
                _status = Describe(DepzAndroidCameras.Access);
                return;
            }
            var running = _running = new CancellationTokenSource();
            bool Ended() => _running != running;   // by End, while a call was awaited
            _status = "starting";
            try
            {
                if (Live)
                {
                    var cameras = await DepzPlayer.ListCamerasAsync(running.Token);
                    if (Ended()) return;
                    _cameras = cameras.Count == 0 ? "no camera attached\n" : string.Concat(cameras.Select(c => c.Name + "  " + c.Id + "\n"));
                    Debug.Log("DEPZ live depth: " + _cameras);
                }
                var options = new DepzPlayerOptions { MonoEye = MonoModel ? MonoEye : (Eye?)null, Loop = MaxFrames == 0, EveryFrame = MaxFrames > 0 };
                bool Progress(ProgressEvent e)
                {
                    if (!Ended() && _player == null) _status = Describe(e);
                    return true;
                }
                var player = Live
                    ? await DepzPlayer.OpenCameraAsync(null, options, Progress, running.Token)
                    : await DepzPlayer.OpenRecordingAsync(RecordingPath, options, Progress, running.Token);
                if (Ended())
                {
                    player.Dispose();
                    return;
                }
                _player = player;
                _status = Live ? "camera " + player.Serial : RecordingPath;
                _scaleKind = player.Pipeline?.Info.DepthScaleKind ?? "";
                player.FrameReady += OnFrame;
                player.Ended += OnEnded;
                if (!Live) player.Play();
            }
            catch (DepzException e)
            {
                if (!Ended()) Fail(e);
            }
        }

        // ends the depth; Begin starts it anew
        private void End()
        {
            _running?.Cancel();
            _running = null;
            _player?.Dispose();
            _player = null;
            _scalePoints.Clear();
        }

        private void OnFrame(DepzPlayerFrame frame)
        {
            var depth = _player?.Depth;
            if (depth == null || !enabled) return;
            if (_grey == null || _grey.width != depth.width || _grey.height != depth.height)
            {
                if (_grey != null) Destroy(_grey);
                _grey = new RenderTexture(depth.width, depth.height, 0);
            }
            _material.SetFloat("_Near", NearMetres);
            _material.SetFloat("_Far", FarMetres);
            Graphics.Blit(depth, _grey, _material);
            Shown++;
            if (MaxFrames > 0 && Shown >= MaxFrames) Finish();
        }

        private void OnEnded(DepzException why)
        {
            if (why != null) Fail(why);
            else if (MaxFrames > 0) Finish();   // the recording is shorter
        }

        private void Fail(DepzException e)
        {
            End();   // a camera plugged in again starts it anew
            _status = "failed: " + e.Code.Value() + ": " + e.Message;
            Debug.LogError("DEPZ live depth: " + _status);
            if (Application.isBatchMode) Application.Quit(1);
        }

        private void Finish()
        {
            if (!enabled) return;
            enabled = false;
            End();
            Debug.Log($"DEPZ live depth: {Shown} frames of depth");
            if (Application.isBatchMode) Application.Quit(Shown > 0 ? 0 : 1);
        }

        // Android gives the camera to the app in front
        private void OnApplicationPause(bool paused)
        {
            if (Application.platform != RuntimePlatform.Android) return;
            if (paused) End();
            else Begin();
        }

        private void OnDestroy()
        {
            DepzAndroidCameras.Changed -= OnCameras;
            End();
            if (_grey != null) Destroy(_grey);
            if (_material != null) Destroy(_material);
        }

        private static string Describe(DepzCameraAccess access)
        {
            switch (access)
            {
                case DepzCameraAccess.Asking: return "waiting for your answer";
                case DepzCameraAccess.CameraPermissionRefused:
                case DepzCameraAccess.UsbPermissionRefused: return "the app may not use the camera";
                default: return "plug in a DEPZ camera";
            }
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

        private void OnGUI()
        {
            // a phone's pixels are small: everything as large as on a screen of 160 dots per inch
            var zoom = Application.isMobilePlatform ? Mathf.Max(1f, Screen.dpi / 160f) : 1f;
            GUI.matrix = Matrix4x4.Scale(new Vector3(zoom, zoom, 1f));
            var width = Screen.width / zoom;
            // the scale is the pipeline's, so not in a browser; a stereo model's is right as it is
            var depth = _player?.Pipeline != null && (MonoModel || _player.Right == null) ? _player.Pipeline.Stage("depth") as DepthStage : null;
            if (_grey != null)
            {
                var h = Mathf.Min(Screen.height / zoom - 120f, (width - 20f) * _grey.height / _grey.width);
                var picture = new Rect(10, 110, h * _grey.width / _grey.height, h);
                GUI.DrawTexture(picture, _grey, ScaleMode.ScaleToFit, false);
                // a click on the picture: a point of the scale fit, in pixels of the depth map
                var e = Event.current;
                if (depth != null && e.type == EventType.MouseDown && picture.Contains(e.mousePosition))
                {
                    _scalePoints.Add(((e.mousePosition.x - picture.x) * _grey.width / picture.width,
                                      (e.mousePosition.y - picture.y) * _grey.height / picture.height, ScaleDistanceMetres));
                    e.Use();
                }
            }
            GUI.Label(new Rect(10, 10, width - 20, 100), _cameras + _status + (_scaleKind.Length > 0 ? ", depth: " + _scaleKind : ""));
            if (DepzAndroidCameras.Access == DepzCameraAccess.CameraPermissionRefused || DepzAndroidCameras.Access == DepzCameraAccess.UsbPermissionRefused)
                if (GUI.Button(new Rect(10, 60, 200, 40), "Allow the camera")) DepzAndroidCameras.Start();
            if (depth == null) return;
            var x = width - 230f;
            GUI.Label(new Rect(x, 10, 220, 20), $"scale points: {_scalePoints.Count} (click the picture)");
            if (GUI.Button(new Rect(x, 35, 105, 25), "Fit scale")) Scale(() => depth.FitDepthScale(_scalePoints));
            if (GUI.Button(new Rect(x + 115, 35, 105, 25), "Reset scale")) Scale(depth.ResetDepthScale);
        }

        // the scale fit or reset (between frames, by the pipeline); a refusal (too few points, a
        // point without depth, ...) changes nothing and is shown
        private void Scale(Func<IReadOnlyDictionary<string, double>> call)
        {
            try
            {
                var controls = call();
                _scaleKind = _player.Pipeline.Info.DepthScaleKind;
                Debug.Log($"DEPZ live depth: depth_scale {controls["depth_scale"]}, depth_offset {controls["depth_offset"]}");
            }
            catch (DepzException e)
            {
                var reason = e.Details.TryGetValue("reason", out var r) ? " (" + r + ")" : "";
                Debug.LogWarning("DEPZ live depth: scale not set: " + e.Code.Value() + reason + ": " + e.Message);
            }
            finally { _scalePoints.Clear(); }
        }
    }
}
