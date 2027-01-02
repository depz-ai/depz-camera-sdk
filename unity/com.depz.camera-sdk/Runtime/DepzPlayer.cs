// SPDX-License-Identifier: Apache-2.0
// A camera or a recording as textures, by calls that are awaited and never block: so one script serves every target, the
// browser too, whose page has one thread. Two engines: DepzPipelineEngine (the C# SDK), DepzWebEngine (the web SDK).
using System;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;
using UnityEngine;

namespace Depz.Camera.Sdk.Unity
{
    /// <summary>A camera that <see cref="DepzPlayer.OpenCameraAsync"/> opens. Id: its serial; on the web the browser's own name of it.</summary>
    public sealed record DepzPlayerCamera(string Id, string Name);

    /// <summary>What <see cref="DepzPlayer"/> opens with.</summary>
    public sealed record DepzPlayerOptions
    {
        /// <summary>The depth model's family, as for DepzInference.BuildInference: "sgbm" (nothing is downloaded), "stereo-bm",
        /// "lite-any-stereo", ...; "": no depth. On the web these, "lite-any-stereo-m" and "c-fast-foundationstereo".</summary>
        public string Model { get; init; } = "sgbm";
        /// <summary>The model's variant; null: the recommended one, else the one for pictures 640 wide. The web has one of each model.</summary>
        public string Variant { get; init; }
        /// <summary>The engine; null: the first that runs here. On the web "webgpu", "webgl" or "wasm".</summary>
        public string Engine { get; init; }
        /// <summary>The person has accepted the licence of a model that asks for it on the web ("c-fast-foundationstereo").</summary>
        public bool AcceptLicence { get; init; }
        /// <summary>Depth from this eye alone, by the model for one eye (<see cref="Model"/> does not count then). Not on the web.</summary>
        public Eye? MonoEye { get; init; }
        /// <summary>The size of one eye's picture; null: the camera's rule.</summary>
        public (int Width, int Height)? EyeSize { get; init; }
        /// <summary>A recording begins again at its end.</summary>
        public bool Loop { get; init; }
        /// <summary>Every frame of a recording is worked on, none left out.</summary>
        public bool EveryFrame { get; init; }
    }

    /// <summary>One frame of a <see cref="DepzPlayer"/>. Its pictures are the player's textures. SourceFrameIdx: in a recording; null: a camera.
    /// Intrinsics: of the pictures and the depth, pixels; BaselineM: metres; both null without a calibration.</summary>
    public sealed record DepzPlayerFrame(long Number, long? SourceFrameIdx, long PtsUs, int DepthWidth, int DepthHeight,
        Intrinsics Intrinsics, double? BaselineM);

    /// <summary>A camera or a recording being shown, by calls that are awaited and never block. The same on every target: on a
    /// computer and on Android over a <see cref="Depz.Camera.Sdk.Pipeline"/> and a thread, in a web build over the DEPZ web SDK. Made, used and
    /// answered on Unity's main thread. What fails is a <see cref="DepzException"/>.</summary>
    public sealed class DepzPlayer : IDisposable
    {
        private readonly DepzPlayerEngine _engine;
        private readonly Texture2D[] _textures = new Texture2D[3];
        private bool _disposed;

        private DepzPlayer(DepzPlayerEngine engine) => _engine = engine;

        /// <summary>The cameras that are attached. On the web the browser asks the person for access when it has not yet; on Android
        /// <see cref="DepzAndroidCameras"/> asks first.</summary>
        public static Task<IReadOnlyList<DepzPlayerCamera>> ListCamerasAsync(CancellationToken cancel = default) => Engine.ListCamerasAsync(cancel);

        /// <summary>Opens a camera; null: the first one.</summary>
        public static Task<DepzPlayer> OpenCameraAsync(DepzPlayerCamera camera = null, DepzPlayerOptions options = null,
            ProgressCallback progress = null, CancellationToken cancel = default) =>
            Open(Engine.OpenAsync(camera?.Id, null, options ?? new DepzPlayerOptions(), progress, cancel));

        /// <summary>Opens a recording (.mkv): the path of a file, on the web its address (Application.streamingAssetsPath + "/name.mkv"
        /// is right on both). It shows its first frame and waits for <see cref="Play"/>.</summary>
        public static Task<DepzPlayer> OpenRecordingAsync(string address, DepzPlayerOptions options = null,
            ProgressCallback progress = null, CancellationToken cancel = default) =>
            Open(Engine.OpenAsync(null, address ?? throw new ArgumentNullException(nameof(address)), options ?? new DepzPlayerOptions(), progress, cancel));

        private static async Task<DepzPlayer> Open(Task<DepzPlayerEngine> opening)
        {
            var player = new DepzPlayer(await opening);
            player._engine.Listen(player.OnFrame, e => { if (!player._disposed) player.Ended?.Invoke(e); });
            return player;
        }

#if UNITY_WEBGL && !UNITY_EDITOR
        private static class Engine
        {
            internal static Task<IReadOnlyList<DepzPlayerCamera>> ListCamerasAsync(CancellationToken cancel) => DepzWebEngine.ListCamerasAsync(cancel);
            internal static Task<DepzPlayerEngine> OpenAsync(string camera, string recording, DepzPlayerOptions o, ProgressCallback p, CancellationToken c) =>
                DepzWebEngine.OpenAsync(camera, recording, o, p, c);
        }
#else
        private static class Engine
        {
            internal static Task<IReadOnlyList<DepzPlayerCamera>> ListCamerasAsync(CancellationToken cancel) => DepzPipelineEngine.ListCamerasAsync(cancel);
            internal static Task<DepzPlayerEngine> OpenAsync(string camera, string recording, DepzPlayerOptions o, ProgressCallback p, CancellationToken c) =>
                DepzPipelineEngine.OpenAsync(camera, recording, o, p, c);
        }
#endif

        /// <summary>A frame is there: the textures are filled, its numbers can be read.</summary>
        public event Action<DepzPlayerFrame> FrameReady;

        /// <summary>No more frames come: null, a recording's end; else what failed.</summary>
        public event Action<DepzException> Ended;

        /// <summary>The camera's serial; a recording's: the camera it was made with.</summary>
        public string Serial => _engine.Serial;

        /// <summary>What the depth model runs on; "": no depth, or a classical matcher.</summary>
        public string EngineName => _engine.EngineName;

        /// <summary>The calibration as the SDK's JSON (on a computer Calibration.FromJson reads it); null: there is none, and the pictures are
        /// as the camera sends them.</summary>
        public string CalibrationJson => _engine.CalibrationJson;

        /// <summary>The pipeline behind it, for what has no name here; null on the web.</summary>
        public Pipeline Pipeline => _engine.Pipeline;

        /// <summary>The frame shown now; null before the first.</summary>
        public DepzPlayerFrame Frame { get; private set; }

        /// <summary>The left eye, straightened; null before the first frame. Filled with every frame from the first time it is asked for;
        /// another object when the picture's size changes.</summary>
        public Texture2D Left => Texture(0);

        /// <summary>The right eye, straightened; null when there is none.</summary>
        public Texture2D Right => Texture(1);

        /// <summary>Depth in metres, one float a pixel (TextureFormat.RFloat); 0: none there. null: the frame has none.</summary>
        public Texture2D Depth => Texture(2);

        /// <summary>The depth of the frame shown now in metres, rows from the top; false: it has none. The array is made when it is null or
        /// has another length.</summary>
        public bool ReadDepth(ref float[] metres)
        {
            if (_disposed || Frame == null || Frame.DepthWidth == 0) return false;
            var n = Frame.DepthWidth * Frame.DepthHeight;
            if (metres == null || metres.Length != n) metres = new float[n];
            return _engine.ReadDepth(metres);
        }

        /// <summary>Plays the recording, or goes on after <see cref="Pause"/>; at its end from the beginning.</summary>
        public void Play() => Recording().Play();

        /// <summary>Pauses the recording.</summary>
        public void Pause() => Recording().Pause();

        /// <summary>To a frame of the recording, from 0; a paused one shows it.</summary>
        public void Seek(int frame) => Recording().Seek(frame);

        private DepzPlayerEngine Recording() =>
            _disposed ? throw new DepzException(ErrorCode.InvalidState, "the player was disposed")
            : _engine.IsRecording ? _engine : throw new DepzException(ErrorCode.InvalidState, "a camera is not played, paused or sought");

        private void OnFrame(DepzPlayerFrame frame)
        {
            if (_disposed) return;
            Frame = frame;
            for (var i = 0; i < _textures.Length; i++)
                if (_textures[i] != null) Fill(i);
            FrameReady?.Invoke(frame);
        }

        private Texture2D Texture(int i)
        {
            if (_textures[i] == null && Frame != null && !_disposed) Fill(i);
            return _textures[i];
        }

        private void Fill(int i)
        {
            var (w, h) = _engine.SizeOf(i);
            if (w == 0) return;
            var t = _textures[i];
            if (t == null || t.width != w || t.height != h)
            {
                if (t != null) UnityEngine.Object.Destroy(t);
                _textures[i] = t = new Texture2D(w, h, i == 2 ? TextureFormat.RFloat : TextureFormat.RGBA32, false)
                {
                    filterMode = i == 2 ? FilterMode.Point : FilterMode.Bilinear, wrapMode = TextureWrapMode.Clamp, name = i == 0 ? "DEPZ left" : i == 1 ? "DEPZ right" : "DEPZ depth",
                };
            }
            _engine.Fill(i, t);
        }

        /// <summary>Lets the camera go and destroys the textures.</summary>
        public void Dispose()
        {
            if (_disposed) return;
            _disposed = true;
            _engine.Dispose();
            foreach (var t in _textures)
                if (t != null) UnityEngine.Object.Destroy(t);
        }
    }

    /// <summary>What a <see cref="DepzPlayer"/> plays with. Images: 0 the left eye, 1 the right one, 2 depth.</summary>
    internal abstract class DepzPlayerEngine : IDisposable
    {
        internal string Serial = "", EngineName = "", CalibrationJson;
        internal bool IsRecording;
        internal virtual Pipeline Pipeline => null;
        /// <summary>On the main thread from now on, the newest frame that came already too; end is called once.</summary>
        internal abstract void Listen(Action<DepzPlayerFrame> frame, Action<DepzException> end);
        /// <summary>Of the frame told last; (0, 0): it has not this image.</summary>
        internal abstract (int Width, int Height) SizeOf(int image);
        internal abstract void Fill(int image, Texture2D texture);
        internal abstract bool ReadDepth(float[] metres);
        internal abstract void Play();
        internal abstract void Pause();
        internal abstract void Seek(int frame);
        public abstract void Dispose();
    }
}
