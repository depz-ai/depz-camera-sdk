// SPDX-License-Identifier: Apache-2.0
// DepzPlayer over the C# SDK: a thread opens the source, starts a Pipeline and takes its frames; the main thread shows the newest.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using UnityEngine;

namespace Depz.Camera.Sdk.Unity
{
    internal sealed class DepzPipelineEngine : DepzPlayerEngine
    {
        private static readonly TimeSpan Wait = TimeSpan.FromMilliseconds(100);

        private static readonly List<DepzPipelineEngine> Alive = new List<DepzPipelineEngine>();   // under its own lock; until the thread has let all go

        private readonly CancellationTokenSource _stop = new CancellationTokenSource();
        private CancellationToken _leaves;   // _stop or the opening's own
        private readonly object _lock = new object();
        private FramePacket _newest, _shown;   // _newest: under _lock, from the thread; _shown: the main thread's
        private Inference _inference;
        private DepthStage _depth;
        private FrameSource _source;
        private Pipeline _pipeline;
        private Thread _thread;
        private double? _baselineM;
        private byte[] _rgba;
        private float[] _metres;
        private Action<DepzPlayerFrame> _onFrame;
        private Action<DepzException> _onEnd;
        private (bool Is, DepzException Why) _over;   // it ended before the player listened
        private volatile bool _disposed;

        internal override Pipeline Pipeline => _pipeline;

        internal static async Task<IReadOnlyList<DepzPlayerCamera>> ListCamerasAsync(CancellationToken cancel)
        {
            var cameras = await Task.Run(DepzSdk.ListCameras);
            if (cancel.IsCancellationRequested) throw new DepzException(ErrorCode.Aborted);
            return cameras.Select(c => new DepzPlayerCamera(c.Serial, c.Name)).ToArray();
        }

        internal static Task<DepzPlayerEngine> OpenAsync(string camera, string recording, DepzPlayerOptions options, ProgressCallback progress, CancellationToken cancel)
        {
            var engine = new DepzPipelineEngine { IsRecording = recording != null };
            var opened = new TaskCompletionSource<DepzPlayerEngine>();
            var link = CancellationTokenSource.CreateLinkedTokenSource(cancel, engine._stop.Token);
            // the program's function is told on the main thread; its "false" cancels the next event's call
            var told = DepzUnityProgress.OnMainThread(e => { if (progress != null && !progress(e)) engine._stop.Cancel(); }, link.Token);
            engine._leaves = link.Token;
            engine._thread = new Thread(() =>
            {
                try
                {
                    engine.AfterTheOthers();
                    engine.Open(camera, recording, options, told);
                    if (link.IsCancellationRequested) throw new DepzException(ErrorCode.Aborted);
                }
                catch (Exception e)
                {
                    engine.Release();
                    DepzUnityProgress.Post(() => opened.SetException(Of(e)));
                    return;
                }
                finally { link.Dispose(); }
                engine._leaves = engine._stop.Token;
                DepzUnityProgress.Post(() => opened.SetResult(engine));
                engine.Run();
            }) { IsBackground = true, Name = "DEPZ player" };
            lock (Alive) Alive.Add(engine);
            engine._thread.Start();
            return opened.Task;
        }

        // the native code must have ended before the program, or the Editor's play mode, does
        [RuntimeInitializeOnLoadMethod(RuntimeInitializeLoadType.SubsystemRegistration)]
        private static void AtTheEnd()
        {
            Application.quitting -= EndAll;
            Application.quitting += EndAll;
        }

        private static void EndAll()
        {
            DepzPipelineEngine[] all;
            lock (Alive) all = Alive.ToArray();
            foreach (var e in all) e._stop.Cancel();
            var until = DateTime.UtcNow.AddSeconds(3);
            foreach (var e in all) e._thread.Join(Math.Max(0, (int)(until - DateTime.UtcNow).TotalMilliseconds));   // not for ever: an engine's build takes minutes
        }

        private static DepzException Of(Exception e) => e as DepzException ?? new DepzException(ErrorCode.Internal, e.ToString());

        // ---- on the thread

        // a player that was disposed just now may still hold the camera
        private void AfterTheOthers()
        {
            DepzPipelineEngine[] before;
            lock (Alive) before = Alive.TakeWhile(e => e != this).Where(e => e._leaves.IsCancellationRequested).ToArray();
            foreach (var e in before) e._thread.Join();
        }

        private void Open(string serial, string recording, DepzPlayerOptions o, ProgressCallback progress)
        {
            var stereo = true;
            if (recording == null)
            {
                var camera = DepzSdk.FindCamera(string.IsNullOrEmpty(serial) ? null : serial);
                (_source, stereo, Serial) = (new CameraSource(camera, eyeSize: o.EyeSize), camera.IsStereo, camera.Serial);
            }
            else
            {
                var file = new MkvSource(recording, o.EveryFrame ? ReplayMode.EveryFrame : ReplayMode.Realtime, o.Loop, pacePlayback: !o.EveryFrame);
                _source = file;
                using (var c = file.BaseCalibration)
                    if (c != null) (stereo, _baselineM, CalibrationJson) = (c.IsStereo, c.IsStereo ? c.BaselineM : (double?)null, c.ToJson());
            }
            var mono = o.MonoEye != null || !stereo;
            if (!string.IsNullOrEmpty(o.Model) || o.MonoEye != null)
            {
                var (family, variant) = mono
                    ? DepzInference.DefaultModel(o.Engine, mono: true) ?? throw new DepzException(ErrorCode.NotFound, "the catalog names no model for one eye")
                    : (o.Model, o.Variant ?? Variant(o.Model));
                _inference = DepzInference.BuildInference(family, variant, o.Engine, progress: progress);
                _depth = new DepthStage(_inference);
            }
            _pipeline = new Pipeline(_source, _depth == null ? Array.Empty<Stage>() : new Stage[] { _depth }, new PipelineConfig
            {
                Streams = Streams.Rectified | (_depth == null ? Streams.None : Streams.Depth), MaxOutputQueue = 2,
                OutputDropPolicy = o.EveryFrame ? DropPolicy.Block : DropPolicy.DropOldest, MonoEye = mono && stereo ? o.MonoEye : null,
            });
            _pipeline.Start(progress);
            if (_source is CameraSource live)
            {
                using var c = DepzSdk.CameraCalibration(live.CameraInfo.Serial);
                (_baselineM, CalibrationJson) = (c.IsStereo ? c.BaselineM : (double?)null, c.ToJson());
            }
            else
            {
                Serial = _pipeline.SourceInfo.Serial;
                _pipeline.Replay.Pause();
                _pipeline.Replay.Seek(frame: 0);   // it shows the first frame and waits for Play
            }
            if (_inference is { } i && DepzInference.ListModels().Any(m => m.Slug == i.Info.Model && m.Neural)) EngineName = _pipeline.Info.Engine;
        }

        private static string Variant(string family)
        {
            var model = DepzInference.ListModels().FirstOrDefault(m => m.Slug == family)
                        ?? throw new DepzException(ErrorCode.ModelNotOffered, $"no model \"{family}\"");
            return model.DefaultVariant ?? (model.Variants.FirstOrDefault(v => v.InputWidth == 640) ?? model.Variants[0]).Slug;
        }

        private void Run()
        {
            try
            {
                var ended = false;
                while (!_stop.IsCancellationRequested)
                {
                    var packet = _pipeline.Get(Wait);
                    if (packet != null)
                    {
                        ended = false;
                        bool first;
                        lock (_lock)
                        {
                            first = _newest == null;   // else the main thread has been told and has not looked yet
                            _newest?.Dispose();
                            _newest = packet;
                        }
                        if (first) DepzUnityProgress.Post(Show);
                    }
                    else if (IsRecording && _pipeline.Source.AtEof)
                    {
                        if (!ended) DepzUnityProgress.Post(() => End(null));
                        ended = true;   // Seek and Play go on from here
                        _stop.Token.WaitHandle.WaitOne(20);
                    }
                    else if (_pipeline.LastError is { } e && (!_pipeline.IsRunning || e.Code == ErrorCode.NoFrames)) throw new DepzException(e.Code, e.Message);
                }
            }
            catch (Exception e)
            {
                DepzUnityProgress.Post(() => End(Of(e)));
            }
            finally { Release(); }
        }

        private void Release()
        {
            _pipeline?.Stop();
            _pipeline?.Dispose();
            _depth?.Dispose();
            _inference?.Dispose();
            _source?.Dispose();
            lock (Alive) Alive.Remove(this);
        }

        // ---- on the main thread

        internal override void Listen(Action<DepzPlayerFrame> frame, Action<DepzException> end)
        {
            (_onFrame, _onEnd) = (frame, end);
            Show();
            if (_over.Is) end(_over.Why);
        }

        private void End(DepzException why)
        {
            if (_onEnd == null) _over = (true, why);
            else if (!_disposed) _onEnd(why);
        }

        private void Show()
        {
            if (_onFrame == null || _disposed) return;   // Listen looks again
            FramePacket packet;
            lock (_lock) (packet, _newest) = (_newest, null);
            if (packet == null) return;
            _shown?.Dispose();
            _shown = packet;
            var (w, h) = SizeOf(2);
            _onFrame(new DepzPlayerFrame(packet.FrameNumber, packet.SourceFrameIdx, packet.PtsUs, w, h, packet.Intrinsics, _baselineM));
        }

        private ImageView Image(int image) => image == 2 ? _shown.Depth : image == 1 ? _shown.RectifiedRight : _shown.RectifiedLeft ?? _shown.Left;

        internal override (int Width, int Height) SizeOf(int image) => Image(image) is { } v ? (v.Width, v.Height) : (0, 0);

        // Unity's rows go from the bottom to the top
        internal override void Fill(int image, Texture2D texture)
        {
            var v = Image(image);
            var (w, h) = (v.Width, v.Height);
            if (image == 2)
            {
                if (_metres?.Length != w * h) _metres = new float[w * h];
                for (var y = 0; y < h; y++) v.Row<float>(y).CopyTo(_metres.AsSpan((h - 1 - y) * w, w));
                texture.SetPixelData(_metres, 0);
            }
            else
            {
                if (_rgba?.Length != w * h * 4) _rgba = new byte[w * h * 4];
                for (var y = 0; y < h; y++)
                {
                    var bgr = v.Row(y);
                    var to = MemoryMarshal.Cast<byte, uint>(_rgba.AsSpan((h - 1 - y) * w * 4, w * 4));
                    for (int x = 0, i = 0; x < to.Length; x++, i += 3) to[x] = 0xff000000u | (uint)bgr[i] << 16 | (uint)bgr[i + 1] << 8 | bgr[i + 2];
                }
                texture.SetPixelData(_rgba, 0);
            }
            texture.Apply(false);
        }

        internal override bool ReadDepth(float[] metres)
        {
            var v = _shown?.Depth;
            if (v == null) return false;
            for (var y = 0; y < v.Height; y++) v.Row<float>(y).CopyTo(metres.AsSpan(y * v.Width, v.Width));
            return true;
        }

        internal override void Play()
        {
            if (_pipeline.Source.AtEof) _pipeline.Replay.Seek(frame: 0);
            _pipeline.Replay.Resume();
        }

        internal override void Pause() => _pipeline.Replay.Pause();
        internal override void Seek(int frame) => _pipeline.Replay.Seek(frame: frame);

        public override void Dispose()
        {
            _disposed = true;
            _stop.Cancel();
            lock (_lock)
            {
                _newest?.Dispose();
                _newest = null;
            }
            _shown?.Dispose();
            _shown = null;
        }
    }
}
