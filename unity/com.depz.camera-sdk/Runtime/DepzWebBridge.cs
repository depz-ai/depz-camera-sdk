// SPDX-License-Identifier: Apache-2.0
// The C# side of Plugins/WebGL/DepzWeb.jslib: calls go out with a number and JSON, answers and frames come back with it.
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using AOT;
using UnityEngine;

namespace Depz.Camera.Sdk.Unity
{
    internal static class DepzWebBridge
    {
        // the folder of the web SDK's files beside the build's index.html (Editor/DepzWebBuildStep.cs)
        internal const string Folder = "DepzCameraSdk";

#pragma warning disable 649, 169   // JsonUtility fills them; the names are unity/bridge.ts's of the web SDK
        [Serializable] internal class Nothing { }
        [Serializable] internal class CameraEntry { public string id, name; }
        [Serializable] internal class Cameras { public CameraEntry[] cameras; }
        [Serializable] internal class To { public int player, index; }

        [Serializable] internal class Open
        {
            public string camera = "", url = "", model, variant, engine, modelIndex = "";
            public bool loop, everyFrame, acceptLicence;
            public int width, height;

            internal Open(DepzPlayerOptions o)
            {
                if (o.MonoEye != null) throw new DepzException(ErrorCode.ModelNotOffered, "the models for one eye do not run in a browser");
                (model, variant, engine) = (o.Model ?? "", o.Variant ?? "", o.Engine ?? "auto");
                (acceptLicence, loop, everyFrame) = (o.AcceptLicence, o.Loop, o.EveryFrame);
                if (o.EyeSize is { } eye) (width, height) = (2 * eye.Width, eye.Height);
            }
        }

        [Serializable] internal class Opened
        {
            public string serial, engine, calibration;
        }

        [Serializable] internal class Frame
        {
            public long number, index, ptsUs;
            public int width, height, depthWidth, depthHeight;
            public bool hasRight;
            public double fx, fy, cx, cy, baselineM;
        }

        [Serializable] private class Failure { public int code; public string message, reason; }
        [Serializable] private class Work
        {
            public string step, state, detail, name;
            public int item, items;
            public double done, total, bytesPerS, secondsLeft, quietS, elapsedS;   // below 0: not known
        }
#pragma warning restore 649, 169

        private sealed class Asked
        {
            internal TaskCompletionSource<(int, string)> Answer;
            internal ProgressCallback Progress;
            internal Action<Frame> OnFrame;
            internal Action<DepzException> OnEnd;
            internal bool Opens;      // its player's frames come under the same number
            internal Frame Early;     // what came before the player listened
            internal string Over;
        }

        private static readonly Dictionary<int, Asked> Open_ = new Dictionary<int, Asked>();
        private static int _last;

        private delegate void Told(int id, IntPtr what, IntPtr json);

#if UNITY_WEBGL && !UNITY_EDITOR
        [DllImport("__Internal")] private static extern void depz_unity_start(string folder, Told tell);
        [DllImport("__Internal")] private static extern void depz_unity_ask(int id, string name, string json);
        [DllImport("__Internal")] private static extern void depz_unity_close(int id);
        [DllImport("__Internal")] private static extern int depz_unity_upload(int id, int image, int texture);
        [DllImport("__Internal")] private static extern int depz_unity_copy(int id, int image, float[] to, int bytes);
#else
        private static void depz_unity_start(string folder, Told tell) => throw new DepzException(ErrorCode.UnsupportedPlatform);
        private static void depz_unity_ask(int id, string name, string json) { }
        private static void depz_unity_close(int id) { }
        private static int depz_unity_upload(int id, int image, int texture) => 0;
        private static int depz_unity_copy(int id, int image, float[] to, int bytes) => 0;
#endif

        internal static async Task<(int Id, string Json)> Ask(string name, object args, ProgressCallback progress, CancellationToken cancel)
        {
            if (cancel.IsCancellationRequested) throw new DepzException(ErrorCode.Aborted);
            if (_last == 0) depz_unity_start(Folder, OnTold);
            var id = ++_last;
            var asked = new Asked { Answer = new TaskCompletionSource<(int, string)>(), Progress = progress, Opens = name.StartsWith("open") };
            Open_[id] = asked;
            depz_unity_ask(id, name, JsonUtility.ToJson(args));
            using (cancel.Register(() => depz_unity_close(id)))
                return await asked.Answer.Task;
        }

        internal static async void Tell(string name, object args, Action<DepzException> failed)
        {
            try { await Ask(name, args, null, default); }
            catch (DepzException e) { failed(e); }
        }

        internal static void Hear(int id, Action<Frame> frame, Action<DepzException> end)
        {
            var asked = Open_[id];
            (asked.OnFrame, asked.OnEnd) = (frame, end);
            if (asked.Early != null) frame(asked.Early);
            asked.Early = null;
            if (asked.Over != null) OnTold(id, "end", asked.Over);
        }

        internal static void Upload(int id, int image, IntPtr texture) => depz_unity_upload(id, image, (int)texture);

        internal static bool Copy(int id, int image, float[] to) => depz_unity_copy(id, image, to, to.Length * sizeof(float)) > 0;

        internal static void Close(int id)
        {
            Open_.Remove(id);
            depz_unity_close(id);
        }

        [MonoPInvokeCallback(typeof(Told))]
        private static void OnTold(int id, IntPtr what, IntPtr json)
        {
            try { OnTold(id, Marshal.PtrToStringUTF8(what), Marshal.PtrToStringUTF8(json)); }
            catch (Exception e) { Debug.LogException(e); }   // nothing may pass into the browser's code
        }

        private static void OnTold(int id, string what, string json)
        {
            if (!Open_.TryGetValue(id, out var asked)) return;
            switch (what)
            {
                case "ok":
                    if (!asked.Opens) Open_.Remove(id);
                    asked.Answer.SetResult((id, json));
                    break;
                case "error": Open_.Remove(id); asked.Answer.SetException(Of(json)); break;
                case "missing":
                    Open_.Remove(id);
                    asked.Answer.SetException(new DepzException(ErrorCode.NotFound, "the DEPZ web SDK's files are not beside the page: " + json));
                    break;
                case "progress":
                    if (asked.Progress != null && !asked.Progress(Of(JsonUtility.FromJson<Work>(json)))) depz_unity_close(id);
                    break;
                case "frame":
                    var frame = JsonUtility.FromJson<Frame>(json);
                    if (asked.OnFrame == null) asked.Early = frame;
                    else asked.OnFrame(frame);
                    break;
                case "end":
                    if (asked.OnEnd == null) asked.Over = json;
                    else asked.OnEnd(json.Length == 0 ? null : Of(json));
                    break;
            }
        }

        private static ProgressEvent Of(Work w)
        {
            static double? Known(double v) => v < 0 ? (double?)null : v;
            static T Word<T>(string s) where T : struct =>   // "waiting_for_other" -> WaitingForOther; "": the plain work
                Enum.TryParse<T>(s.Replace("_", ""), true, out var v) ? v : default;
            return new ProgressEvent
            {
                Step = Word<ProgressStep>(w.step), State = Word<ProgressState>(w.state), Detail = Word<ProgressDetail>(w.detail), Name = w.name,
                Item = w.item, Items = w.items, Done = (long?)Known(w.done), Total = (long?)Known(w.total), BytesPerS = Known(w.bytesPerS),
                SecondsLeft = Known(w.secondsLeft), QuietS = Known(w.quietS), ElapsedS = w.elapsedS,
            };
        }

        private static DepzException Of(string json)
        {
            var f = JsonUtility.FromJson<Failure>(json);
            return new DepzException((ErrorCode)f.code, f.message, f.reason.Length == 0 ? null : new Dictionary<string, object> { ["reason"] = f.reason });
        }
    }

    /// <summary>A player of the web SDK in the page.</summary>
    internal sealed class DepzWebEngine : DepzPlayerEngine
    {
        private readonly int _id;
        private Action<DepzException> _end;
        private DepzWebBridge.Frame _frame;

        private DepzWebEngine(int id, DepzWebBridge.Opened o, bool recording)
        {
            (_id, IsRecording, Serial, EngineName) = (id, recording, o.serial, o.engine);
            CalibrationJson = o.calibration.Length > 0 ? o.calibration : null;
        }

        internal static async Task<IReadOnlyList<DepzPlayerCamera>> ListCamerasAsync(CancellationToken cancel)
        {
            var (_, json) = await DepzWebBridge.Ask("listCameras", new DepzWebBridge.Nothing(), null, cancel);
            return Array.ConvertAll(JsonUtility.FromJson<DepzWebBridge.Cameras>(json).cameras, c => new DepzPlayerCamera(c.id, c.name));
        }

        internal static async Task<DepzPlayerEngine> OpenAsync(string camera, string recording, DepzPlayerOptions options, ProgressCallback progress, CancellationToken cancel)
        {
            var args = new DepzWebBridge.Open(options) { camera = camera ?? "", url = recording ?? "" };
            var (id, json) = await DepzWebBridge.Ask(recording == null ? "openCamera" : "openRecording", args, progress, cancel);
            return new DepzWebEngine(id, JsonUtility.FromJson<DepzWebBridge.Opened>(json), recording != null);
        }

        internal override void Listen(Action<DepzPlayerFrame> frame, Action<DepzException> end)
        {
            _end = end;
            DepzWebBridge.Hear(_id, f =>
            {
                _frame = f;
                frame(new DepzPlayerFrame(f.number, f.index < 0 ? (long?)null : f.index, f.ptsUs, f.depthWidth, f.depthHeight,
                    f.fx > 0 ? new Intrinsics(f.fx, f.fy, f.cx, f.cy) : null, f.baselineM > 0 ? f.baselineM : (double?)null));
            }, end);
        }

        internal override (int Width, int Height) SizeOf(int image) =>
            image == 2 ? (_frame.depthWidth, _frame.depthHeight) : image == 1 && !_frame.hasRight ? (0, 0) : (_frame.width, _frame.height);

        // in the page: the picture does not come into C#'s memory
        internal override void Fill(int image, Texture2D texture) => DepzWebBridge.Upload(_id, image, texture.GetNativeTexturePtr());

        internal override bool ReadDepth(float[] metres) => DepzWebBridge.Copy(_id, 2, metres);
        internal override void Play() => DepzWebBridge.Tell("play", new DepzWebBridge.To { player = _id }, _end);
        internal override void Pause() => DepzWebBridge.Tell("pause", new DepzWebBridge.To { player = _id }, _end);
        internal override void Seek(int frame) => DepzWebBridge.Tell("seek", new DepzWebBridge.To { player = _id, index = frame }, _end);
        public override void Dispose() => DepzWebBridge.Close(_id);
    }
}
