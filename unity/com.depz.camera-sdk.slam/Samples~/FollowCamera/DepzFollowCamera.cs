// SPDX-License-Identifier: Apache-2.0
// Follows the attached DEPZ camera: the object this script is on moves and turns as the camera does, and two lines
// show its path and its direction from above.
//
// A worker thread opens the source and the SLAM session, which takes the camera's frames by itself; the main thread
// asks it for the pose in Update. On Android the user is asked for the camera first (DepzAndroidCameras); the walk
// ends when the app goes to the background and a new one starts when it comes back.
//
// A recording instead of a camera: RecordingPath, or -depzRecording <path> on the command line. In batch mode the
// player quits at its end, with exit code 0 when the camera was followed.
using System;
using System.Collections.Generic;
using System.Threading;
using Depz.Camera.Sdk.Slam;
using Depz.Camera.Sdk.Slam.Unity;
using Depz.Camera.Sdk.Unity;
using UnityEngine;

namespace Depz.Camera.Sdk.Samples
{
    /// <summary>Moves with a DEPZ camera (or a recording of one).</summary>
    public sealed class DepzFollowCamera : MonoBehaviour
    {
        /// <summary>A recording (.mkv) to follow instead of a camera; empty: the first usable camera.</summary>
        public string RecordingPath = "";

        /// <summary>Half the height of what is seen from above, metres.</summary>
        public float ViewMetres = 3f;

        private FrameSource _source;
        private SlamSession _opened;      // the worker's, until it runs
        private volatile SlamSession _slam;
        private Thread _worker;
        private volatile bool _stop, _atEnd;
        private volatile string _failure;
        private string _status = "starting";

        private LineRenderer _pathLine, _headingLine;
        private readonly List<Vector3> _path = new List<Vector3>();
        private long _pathVersion = -1;

        private void Start()
        {
            var args = Environment.GetCommandLineArgs();
            for (var i = 0; i + 1 < args.Length; i++)
                if (args[i] == "-depzRecording") RecordingPath = args[i + 1];
            if (Application.isMobilePlatform) Screen.sleepTimeout = SleepTimeout.NeverSleep;
            _pathLine = Line("path", new UnityEngine.Color(0.3f, 0.8f, 1f));
            _headingLine = Line("heading", UnityEngine.Color.yellow);
            try { DepzSlamLibrary.Load(); }
            catch (DepzException e)   // a web build
            {
                _status = e.Message;
                enabled = false;
                return;
            }
            DepzAndroidCameras.Changed += OnCameras;
            if (string.IsNullOrEmpty(RecordingPath)) DepzAndroidCameras.Start();   // on a computer: there at once
            Begin();
        }

        private static LineRenderer Line(string name, UnityEngine.Color color)
        {
            var line = new GameObject("DEPZ " + name).AddComponent<LineRenderer>();
            line.material = new Material(Shader.Find("Sprites/Default"));
            line.startColor = line.endColor = color;
            line.widthMultiplier = 0.03f;
            line.positionCount = 0;
            return line;
        }

        private void OnCameras()
        {
            if (string.IsNullOrEmpty(RecordingPath) && DepzAndroidCameras.Access != DepzCameraAccess.Ready) End();   // unplugged
            Begin();
        }

        private void Begin()
        {
            if (_worker != null || !enabled) return;
            if (string.IsNullOrEmpty(RecordingPath) && DepzAndroidCameras.Access != DepzCameraAccess.Ready)
            {
                _status = DepzAndroidCameras.Access == DepzCameraAccess.Asking ? "waiting for your answer" : "plug in a DEPZ camera and allow it";
                return;
            }
            _status = "starting";
            _stop = _atEnd = false;
            _failure = null;
            _path.Clear();
            _pathVersion = -1;
            _worker = new Thread(Work) { IsBackground = true, Name = "DEPZ follow camera" };
            _worker.Start();
        }

        private void End()
        {
            if (_worker == null) return;
            _stop = true;
            _worker.Join();
            _worker = null;
            _slam = null;
            _opened?.Dispose();
            _source?.Dispose();
            _opened = null;
            _source = null;
        }

        // the worker thread: opening takes a second or more, and a recording is handed over frame by frame
        private void Work()
        {
            try
            {
                var recording = !string.IsNullOrEmpty(RecordingPath);
                _source = recording
                    ? new MkvSource(RecordingPath, ReplayMode.EveryFrame)
                    : (FrameSource)new CameraSource(DepzSdk.FindCamera());
                _opened = new SlamSession(_source);
                _source.Open();
                _slam = _opened;
                while (recording && !_stop && !_source.AtEof)
                    using (var frame = _source.Grab(TimeSpan.FromMilliseconds(200)))
                        if (frame != null) _opened.Feed(frame);
                _atEnd = recording && !_stop;
            }
            catch (DepzException e)
            {
                _failure = e.Code.Value() + ": " + e.Message;
            }
        }

        private void Update()
        {
            var atEnd = _atEnd;   // before the status: the last frame is in it then
            var slam = _slam;
            if (slam != null) Follow(slam);
            if (_failure != null)
            {
                _status = _failure;
                Debug.LogError("DEPZ follow camera: " + _failure);
                Finish(1);
            }
            else if (atEnd)
            {
                Debug.Log($"DEPZ follow camera: {_path.Count} poses, ends at {transform.position.ToString("F2")}");
                Finish(_path.Count > 0 ? 0 : 1);
            }
        }

        private void Follow(SlamSession slam)
        {
            var s = slam.Status();
            if (s.State == SlamState.Failed) _failure = slam.Error?.Message ?? "the session ended";
            _status = $"{s.State}, {s.PathCount} poses, {s.MapPointsCount} map points";
            if (s.PathCount == 0) return;
            var pose = DepzSlamPose.ToUnity(s.CameraFromWorld);
            transform.SetPositionAndRotation(pose.position, pose.rotation);

            // a place was recognised: earlier poses moved, and the whole path is read again
            if (s.PathVersion != _pathVersion) _path.Clear();
            _pathVersion = s.PathVersion;
            var more = slam.Path(_path.Count);
            for (var i = 0; i < more.Count; i++) _path.Add(DepzSlamPose.ToUnity(more.Pose(i)).position);
            _pathLine.positionCount = _path.Count;
            for (var i = _path.Count - more.Count; i < _path.Count; i++) _pathLine.SetPosition(i, _path[i]);
            _headingLine.positionCount = 2;
            _headingLine.SetPosition(0, pose.position);
            _headingLine.SetPosition(1, pose.position + pose.forward * (0.15f * ViewMetres));

            var above = UnityEngine.Camera.main;   // "Camera" alone is a part of this namespace's name
            if (above == null) return;
            above.orthographic = true;
            above.orthographicSize = ViewMetres;
            above.transform.SetPositionAndRotation(pose.position + Vector3.up * 50f, Quaternion.Euler(90f, 0f, 0f));
        }

        private void Finish(int code)
        {
            End();
            if (Application.isBatchMode) Application.Quit(code);
            if (!Application.isMobilePlatform) enabled = false;
            _failure = null;
            _atEnd = false;
        }

        private void OnApplicationPause(bool paused)
        {
            if (!Application.isMobilePlatform) return;
            if (paused) End();
            else Begin();
        }

        private void OnGUI()
        {
            var zoom = Application.isMobilePlatform ? Mathf.Max(1f, Screen.dpi / 160f) : 1f;
            GUI.matrix = Matrix4x4.Scale(new Vector3(zoom, zoom, 1f));
            GUI.Label(new Rect(10, 10, Screen.width / zoom - 20, 60), _status);
            if (DepzAndroidCameras.Access == DepzCameraAccess.CameraPermissionRefused || DepzAndroidCameras.Access == DepzCameraAccess.UsbPermissionRefused)
                if (GUI.Button(new Rect(10, 60, 200, 40), "Allow the camera")) DepzAndroidCameras.Start();
        }

        private void OnDestroy()
        {
            DepzAndroidCameras.Changed -= OnCameras;
            End();
        }
    }
}
