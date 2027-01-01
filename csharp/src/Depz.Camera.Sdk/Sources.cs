// SPDX-License-Identifier: Apache-2.0
using System;
using System.Buffers;
using System.Collections.Generic;
using AOT;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>Geometry and identity of a source (Python: SourceInfo).</summary>
    public sealed record SourceInfo(string Name, string Serial, int Width, int Height, double Fps, bool IsLive,
        string? CameraFamily = null)
    {
        /// <summary>Two eyes side by side.</summary>
        public bool IsStereo { get; init; } = true;

        /// <summary>The clock the source's times are on, known at open: the host clock's name
        /// ("linux_monotonic", "windows_qpc", "macos_mach"), a recording's CLOCK_DOMAIN tag as written;
        /// "unknown" when not known (Python: SourceInfo.clock_domain).</summary>
        public string ClockDomain { get; init; } = "unknown";

        /// <summary>The payload's format, known at open: "MJPG" / "YUYV" (upper case); "" = no payload
        /// (Python: FrameSource.fourcc).</summary>
        public string Fourcc { get; init; } = "";

        /// <summary>The exposures come from the camera's own record of each frame (a DEPZ Odin with the
        /// firmware feature, on Linux; a Varius that writes it into its pictures); false for every other source (Python:
        /// CameraSource.frame_records_active). A program's own source cannot set it.</summary>
        public bool FrameRecordsActive { get; init; }

        internal static unsafe SourceInfo Of(depz_source_info_t i)
        {
            var fam = Utf8.Read(i.camera_family, 16);
            return new SourceInfo(Utf8.Read(i.name, 384), Utf8.Read(i.serial, 64), i.width, i.height, i.fps,
                i.is_live != 0, fam.Length == 0 ? null : fam)
            {
                IsStereo = i.is_stereo != 0, ClockDomain = Utf8.Read(i.clock_domain, 32), Fourcc = Utf8.Read(i.fourcc, 8),
                FrameRecordsActive = i.is_frame_records_active != 0,
            };
        }

        internal unsafe void To(depz_source_info_t* o)
        {
            Utf8.Write(Name ?? "", o->name, 384, "name");
            Utf8.Write(Serial ?? "", o->serial, 64, "serial");
            Utf8.Write(CameraFamily ?? "", o->camera_family, 16, "camera_family");
            o->width = Width;
            o->height = Height;
            o->fps = Fps;
            o->is_live = IsLive ? 1 : 0;
            o->is_stereo = IsStereo ? 1 : 0;
            Utf8.Write(ClockDomain ?? "unknown", o->clock_domain, 32, "clock_domain");
            Utf8.Write(Fourcc ?? "", o->fourcc, 8, "fourcc");
        }
    }

    /// <summary>A frame source's counters, read at one moment (Python: SourceStats). All zero for a
    /// source that counts nothing (a recording, a program's own source).</summary>
    /// <param name="FramesCaptured">Frames the capture read from the device since the source was
    /// made (across a reopen): a liveness signal independent of a slow or stalled pipeline.</param>
    /// <param name="FramesLost">Frames the camera sent that the capture did not deliver in the current
    /// stream (gaps in the driver's frame sequence; Linux only).</param>
    /// <param name="PacketsWithoutTime">Packets the capture library gave without a timestamp (skipped).</param>
    /// <param name="FramesSkippedAtStart">Pictures of the current stream that carried the camera's
    /// calibration as a strip over the first lines (a Varius from firmware 8 on, a Varius V from 7 on, a Clarity from 2 on, a Minima from 5 on; else 0). Nobody
    /// gets them; they count in FramesCaptured, not in FramesLost.</param>
    public sealed record SourceStats(long FramesCaptured = 0, long FramesLost = 0, long PacketsWithoutTime = 0,
        long FramesSkippedAtStart = 0);

    /// <summary>A source of frames (Python: FrameSource): a recording (<see cref="MkvSource"/>),
    /// a live camera (<see cref="CameraSource"/>), or a program's own
    /// (<see cref="CustomFrameSource"/>). Open, Grab, Close; or give it to a Pipeline.</summary>
    public abstract class FrameSource : IDisposable
    {
        private depz_source_handle? _native;
        private bool _open;

        /// <summary>The settings in force when it was made: its own from then on.</summary>
        private protected readonly Settings MadeWith = DepzSdk.CurrentSettings;
        /// <summary>The context it runs in, kept while it lives: SetProgress reaches it.</summary>
        private protected depz_context_handle? Ctx;

        internal FrameSource() { }

        /// <summary>The native source, made on first use (construction does no I/O).</summary>
        internal depz_source_handle Native => _native ??= Create();

        internal abstract depz_source_handle Create();

        /// <summary>True once a finite source has given its last frame.</summary>
        public bool AtEof { get; internal set; }

        /// <summary>A live camera (not a recording or a program's own source).</summary>
        public abstract bool IsLive { get; }

        /// <summary>Opens the source.</summary>
        public unsafe SourceInfo Open()
        {
            AtEof = false;
            Status.Check(NativeMethods.depz_source_open(Native));
            _open = true;
            return Info;
        }

        /// <summary>The source's counters now (Python: stats): frames captured, lost, packets without a
        /// time. All zero for a recording, a program's own source, and a camera never opened.</summary>
        public unsafe SourceStats Stats()
        {
            depz_source_stats_t st;
            st.struct_size = (uint)sizeof(depz_source_stats_t);
            Status.Check(NativeMethods.depz_source_stats(Native, &st));
            return new SourceStats(st.frames_captured, st.frames_lost, st.packets_without_time,
                st.frames_skipped_at_start);
        }

        /// <summary>Frames the source's own capture thread read and dropped (drop-to-latest) since the
        /// last call; both reset on read (Python: get_pump_stats). A source without one (an every-frame
        /// recording, a program's own source) gives (1, 0) per call; a source a pipeline runs on gives
        /// the counts the pipeline's metrics have not taken.</summary>
        public unsafe (long Grabbed, long Dropped) GetPumpStats()
        {
            long grabbed = 0, dropped = 0;
            Status.Check(NativeMethods.depz_source_pump_stats(Native, &grabbed, &dropped));
            return (grabbed, dropped);
        }

        /// <summary>What the source delivers (after Open).</summary>
        public unsafe SourceInfo Info
        {
            get
            {
                depz_source_info_t i;
                i.struct_size = (uint)sizeof(depz_source_info_t);
                Status.Check(NativeMethods.depz_source_info(Native, &i));
                return SourceInfo.Of(i);
            }
        }

        /// <summary>One eye only.</summary>
        public bool IsMono => !Info.IsStereo;

        /// <summary>The payload's format (after Open): "MJPG" / "YUYV"; "" = no payload (Python:
        /// FrameSource.fourcc).</summary>
        public string Fourcc => Info.Fourcc;

        /// <summary>Seeks (a recording; Python: is_seekable).</summary>
        public virtual bool IsSeekable => false;

        /// <summary>Pauses (a recording; Python: is_pausable).</summary>
        public virtual bool IsPausable => false;

        /// <summary>The length of the source, µs; null when it has none (a camera) or says none
        /// (Python: duration_us).</summary>
        public virtual long? DurationUs => null;

        /// <summary>(Width, Height) of the frames in <see cref="RawFrame.Payload"/> (what a recorder must
        /// declare for the stream) when they differ from the delivered size Open reports, else null
        /// (Python: capture_size). A recording of a camera with turned eyes: the frames as stored,
        /// unturned. A live camera: null - the C ABI gives no streamed size of a live source yet
        /// (depz_source_info_t has the delivered one).</summary>
        public virtual (int Width, int Height)? CaptureSize => null;

        private unsafe depz_source_anchors_t Anchors()
        {
            depz_source_anchors_t a;
            a.struct_size = (uint)sizeof(depz_source_anchors_t);
            Status.Check(NativeMethods.depz_source_anchors(Native, &a));
            return a;
        }

        /// <summary>The host clock's time of pts_us = 0, ns, on <see cref="SourceInfo.ClockDomain"/>'s
        /// clock (Python: t0_monotonic_ns); null: not known yet (a camera before its first frame). A
        /// recording gives its T0_HOST_NS tag (0 before Open).</summary>
        public long? T0MonotonicNs { get { var a = Anchors(); return a.has_t0_monotonic != 0 ? a.t0_monotonic_ns : null; } }

        /// <summary>The UTC time of pts_us = 0, ns since the Unix epoch (Python: t0_utc_ns); null: not
        /// known yet.</summary>
        public long? T0UtcNs { get { var a = Anchors(); return a.has_t0_utc != 0 ? a.t0_utc_ns : null; } }

        /// <summary>The pipeline settings a recording holds at its position (its pipeline track's
        /// packet in force: {"mono_eye": "left" | "right"}); empty for a live camera, a program's
        /// own source, and a recording before Open or its first packet. Python:
        /// FrameSource.recorded_pipeline.</summary>
        public virtual IReadOnlyDictionary<string, object?> RecordedPipeline => Empty;

        /// <summary>The camera controls a recording holds at its position (its camera_controls
        /// track's packet in force: {name: value}); empty as <see cref="RecordedPipeline"/>.
        /// Python: FrameSource.recorded_camera_controls.</summary>
        public virtual IReadOnlyDictionary<string, object?> RecordedCameraControls => Empty;

        private static readonly IReadOnlyDictionary<string, object?> Empty = new Dictionary<string, object?>();

        /// <summary>The next frame, waiting up to timeout (null: no limit). null: nothing in time,
        /// or the end of a finite source (then <see cref="AtEof"/>). The camera's bytes at once; the picture is
        /// decoded when first asked for (<see cref="RawFrame.Image"/>).</summary>
        public RawFrame? Grab(TimeSpan? timeout = null)
        {
            if (!_open) throw new DepzException(ErrorCode.InvalidState, "the source is not open");
            var st = NativeMethods.depz_source_grab(Native, Status.Timeout(timeout), out var f);
            if (st == NativeMethods.DEPZ_E_END_OF_STREAM) { AtEof = true; f.Dispose(); return null; }
            if (st == NativeMethods.DEPZ_E_TIMEOUT) { f.Dispose(); return null; }
            if (st != NativeMethods.DEPZ_OK) { f.Dispose(); throw Status.Failure(st); }
            return new RawFrame(f) { GrabbedFrom = this };
        }

        /// <summary>Closes it (idempotent); it may be opened again.</summary>
        public void Close()
        {
            if (_native == null || !_open) return;
            _open = false;
            Status.Check(NativeMethods.depz_source_close(_native));
        }

        /// <summary>Closes it and releases the native source.</summary>
        public void Dispose()
        {
            try { Close(); }
            finally
            {
                // a pipeline may read the source on (it holds a reference of its own): each fan-out
                // is taken off before its handle goes
                List<(Action<RawFrame> Callback, IntPtr User)> fanouts;
                lock (_fanoutLock) fanouts = new(_fanouts);
                foreach (var f in fanouts) RemoveFanout(f.Callback);
                _native?.Dispose();
                FreeRetired();
            }
        }

        // ---- the pump: fan-out, the source's decode of its own bytes, its calibration in force ----

        private readonly object _fanoutLock = new object();
        private readonly List<(Action<RawFrame> Callback, IntPtr User)> _fanouts = new();

        private static readonly unsafe NativeMethods.depz_source_fanout_fn FanoutFn = OnFanout;
        private static readonly IntPtr FanoutPtr = System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(FanoutFn);

        [MonoPInvokeCallback(typeof(NativeMethods.depz_source_fanout_fn))]
        private static unsafe int OnFanout(void* user, IntPtr frame)
        {
            try
            {
                var cb = UserPtr.Get<Action<RawFrame>>(user);
                var outer = _inCallback;
                _inCallback = cb;
                try { cb(new RawFrame(new depz_frame_handle(NativeMethods.depz_frame_retain(frame), true))); }
                finally { _inCallback = outer; }
                return NativeMethods.DEPZ_OK;
            }
            catch (Exception ex) { return Status.FromException(ex); }
        }

        /// <summary>Calls <paramref name="callback"/> for every frame the source's capture thread reads,
        /// at the full rate, before drop-to-latest (Python: add_fanout: the recorder's feed), on that
        /// thread: it must be cheap (hand the frame on). The frame is the callback's (Dispose it, or
        /// keep it); it has its payload and timing, no picture (<see cref="DecodeToBgr(RawFrame)"/>).
        /// Kept across a reopen; the same callback twice is called twice. True: the source really calls
        /// it (a camera, a realtime recording); false: registered, never called (an every-frame
        /// recording, a program's own source). An exception from the callback is logged; the frame
        /// goes on.</summary>
        public unsafe bool AddFanout(Action<RawFrame> callback)
        {
            if (callback == null) throw new DepzException(ErrorCode.InvalidArgument, "a fan-out needs a callback");
            var user = UserPtr.Alloc(callback);
            int fans = 0;
            var st = NativeMethods.depz_source_add_fanout(Native, FanoutPtr, user, &fans);
            if (st != NativeMethods.DEPZ_OK)
            {
                UserPtr.Free(user);
                throw Status.Failure(st);
            }
            lock (_fanoutLock) _fanouts.Add((callback, (IntPtr)user));
            return fans != 0;
        }

        /// <summary>Takes one registration of <paramref name="callback"/> off (Python: remove_fanout): when
        /// this returns it is not running for it and is not called again. None: nothing. Allowed from
        /// inside the callback (it does not wait for the call it is in).</summary>
        public unsafe void RemoveFanout(Action<RawFrame> callback)
        {
            IntPtr user;
            lock (_fanoutLock)
            {
                var k = _fanouts.FindIndex(f => f.Callback.Equals(callback));
                if (k < 0) return;
                user = _fanouts[k].User;
                _fanouts.RemoveAt(k);
            }
            var st = NativeMethods.depz_source_remove_fanout(Native, FanoutPtr, (void*)user);
            if (st != NativeMethods.DEPZ_OK)
            {
                lock (_fanoutLock) _fanouts.Add((callback, user));
                throw Status.Failure(st);
            }
            // from inside the callback the call it is in may still run: its handle is freed with the
            // source then, not now
            if (!OnCaptureThreadOf(callback)) UserPtr.Free((void*)user);
            else lock (_fanoutLock) _retired.Add(user);
        }

        private readonly List<IntPtr> _retired = new();

        [ThreadStatic] private static Action<RawFrame>? _inCallback;

        private static bool OnCaptureThreadOf(Action<RawFrame> callback) => _inCallback != null && _inCallback.Equals(callback);

        private unsafe void FreeRetired()
        {
            lock (_fanoutLock)
            {
                foreach (var u in _retired) UserPtr.Free((void*)u);
                _retired.Clear();
            }
        }

        /// <summary>A frame's bytes as this source gave them (<see cref="RawFrame.Payload"/> of a grabbed or
        /// fanned-out frame) decoded with the source's own geometry: BGR8, the whole frame (a stereo one
        /// both eyes side by side, each turned for a Varius V) (Python: decode_to_bgr). Null: the bytes do
        /// not decode (a dropped frame), or the source has none (a program's own). A recording before
        /// Open with raw bytes: DepzException(InvalidState). Dispose the picture when it is read.</summary>
        public unsafe ImageView? DecodeToBgr(ReadOnlySpan<byte> payload)
        {
            int st;
            depz_frame_handle h;
            fixed (byte* p = payload) st = NativeMethods.depz_source_decode_bgr(Native, p, (nuint)payload.Length, out h);
            if (st == NativeMethods.DEPZ_E_UNAVAILABLE) { h.Dispose(); return null; }
            if (st != NativeMethods.DEPZ_OK) { h.Dispose(); throw Status.Failure(st); }
            return FramePacket.ImageOf(new FrameRef(h), ImageKind.Raw, owns: true);
        }

        /// <summary>A frame decoded with the source's own geometry (<see cref="DecodeToBgr(ReadOnlySpan{byte})"/>
        /// of its payload; Python: decode_to_bgr(raw)). A frame this source's Grab gave: its own picture,
        /// decoded once (<see cref="RawFrame.Image"/>); it stays valid after the frame is disposed.</summary>
        public ImageView? DecodeToBgr(RawFrame frame)
        {
            var picture = ReferenceEquals(frame.GrabbedFrom, this) && !frame.Payload.IsEmpty ? frame.OwnPicture() : DecodeToBgr(frame.Payload);
            GC.KeepAlive(frame);   // its payload's Span keeps nothing
            return picture;
        }

        /// <summary>A camera's bytes decoded as the SDK decodes a grabbed frame, for a program's own
        /// source (Python: FrameSource.decode_to_bgr's default): YUYV (fourcc "YUYV" in any case,
        /// width x height its size), else MJPEG (it reads its own size; every other fourcc is read as
        /// MJPEG), its eyes then put upright (Python: rotate_eyes): with isStereo both eyes side by
        /// side, the left eye taken from the left half (the right half when eyesSwapped) and turned by
        /// eyeRotationsDeg.Left (0, 90, -90; + counter-clockwise), the right eye from the other half
        /// turned by eyeRotationsDeg.Right; one picture is the left half's sensor (turned by the turn
        /// of the eye it holds). BGR8. Null: the bytes do not decode (a corrupt JPEG, empty bytes, a
        /// short YUYV payload). Another turn, or one eye turned and the other not:
        /// DepzException(InvalidArgument). Dispose the picture when it is read.</summary>
        public static unsafe ImageView? DecodeBgr(ReadOnlySpan<byte> data, string fourcc, int width, int height,
            (int Left, int Right) eyeRotationsDeg = default, bool eyesSwapped = false, bool isStereo = false)
        {
            var fc = Utf8.Bytes(fourcc ?? throw new ArgumentNullException(nameof(fourcc)));
            depz_decode_options_t o;
            NativeMethods.depz_decode_options_init(&o);
            o.eye_rotations_deg[0] = eyeRotationsDeg.Left;
            o.eye_rotations_deg[1] = eyeRotationsDeg.Right;
            o.eyes_swapped = eyesSwapped ? 1 : 0;
            o.is_stereo = isStereo ? 1 : 0;
            int st;
            depz_frame_handle h;
            fixed (byte* p = data)
            fixed (byte* pf = fc)
                st = NativeMethods.depz_decode_bgr(p, (nuint)data.Length, pf, width, height, &o, out h);
            if (st == NativeMethods.DEPZ_E_UNAVAILABLE) { h.Dispose(); return null; }
            if (st != NativeMethods.DEPZ_OK) { h.Dispose(); throw Status.Failure(st); }
            return FramePacket.ImageOf(new FrameRef(h), ImageKind.Raw, owns: true);
        }

        /// <summary>A frame's bytes as grayscale at the CAPTURE size divided by <paramref name="reduce"/>
        /// (1, 2, 4 or 8; another: DepzException(InvalidArgument)), turned as <see
        /// cref="DecodeToBgr(ReadOnlySpan{byte})"/> (Python: decode_to_gray). A JPEG rounds up (ceil(w /
        /// reduce)), raw bytes down. Null: the bytes do not decode.</summary>
        public unsafe GrayImage? DecodeToGray(ReadOnlySpan<byte> payload, int reduce = 1)
        {
            int w = 0, h = 0;
            int first;
            fixed (byte* p = payload)
                first = NativeMethods.depz_source_decode_gray(Native, p, (nuint)payload.Length, reduce, null, 0, &w, &h);
            if (first == NativeMethods.DEPZ_E_UNAVAILABLE) return null;
            if (first != NativeMethods.DEPZ_OK && (first != NativeMethods.DEPZ_E_INVALID_ARGUMENT || w <= 0 || h <= 0)) throw Status.Failure(first);
            var pixels = new byte[(long)w * h];
            int st;
            fixed (byte* p = payload)
            fixed (byte* o = pixels)
                st = NativeMethods.depz_source_decode_gray(Native, p, (nuint)payload.Length, reduce, o, (nuint)pixels.Length, &w, &h);
            if (st == NativeMethods.DEPZ_E_UNAVAILABLE) return null;
            Status.Check(st);
            if ((long)w * h != pixels.Length) throw new DepzException(ErrorCode.Internal, $"a gray decode changed size: {pixels.Length} then {w}x{h}");
            return new GrayImage(w, h, pixels);
        }

        /// <summary>A frame as grayscale (<see cref="DecodeToGray(ReadOnlySpan{byte}, int)"/> of its payload;
        /// Python: decode_to_gray(raw, reduce)).</summary>
        public GrayImage? DecodeToGray(RawFrame frame, int reduce = 1)
        {
            var gray = DecodeToGray(frame.Payload, reduce);
            GC.KeepAlive(frame);
            return gray;
        }

        /// <summary>The calibration in force on the source (Python: active_calibration): a recording's
        /// at its position (its base before), a camera's base, a program's source's latest; null when
        /// it has none.</summary>
        public Calibration? ActiveCalibration
        {
            get
            {
                var st = NativeMethods.depz_source_active_calibration(Native, out var h);
                if (st == NativeMethods.DEPZ_E_UNAVAILABLE) { h.Dispose(); return null; }
                if (st != NativeMethods.DEPZ_OK) { h.Dispose(); throw Status.Failure(st); }
                return new Calibration(h);
            }
        }
    }

    /// <summary>A grayscale picture, rows packed (Python: decode_to_gray's array).</summary>
    /// <param name="Width">Pixels.</param>
    /// <param name="Height">Rows.</param>
    /// <param name="Pixels">Width x Height bytes, row after row.</param>
    public sealed record GrayImage(int Width, int Height, byte[] Pixels);

    /// <summary>How a recording is replayed.</summary>
    public enum ReplayMode
    {
        /// <summary>As the camera delivered: late frames are dropped.</summary>
        Realtime = NativeMethods.DEPZ_REPLAY_REALTIME,
        /// <summary>Every frame, none dropped.</summary>
        EveryFrame = NativeMethods.DEPZ_REPLAY_EVERY_FRAME,
    }

    /// <summary>A recording (contracts/recording/FORMAT.md, schema 6) as a source (Python: MkvSource).</summary>
    public sealed class MkvSource : FrameSource
    {
        /// <summary>A recording at path; nothing is read until Open.</summary>
        public MkvSource(string path, ReplayMode replayMode = ReplayMode.Realtime, bool loop = false, bool pacePlayback = true)
        {
            Path = path ?? throw new ArgumentNullException(nameof(path));
            ReplayMode = replayMode;
            _loop = loop;
            PacePlayback = pacePlayback;
        }

        /// <summary>The file.</summary>
        public string Path { get; }
        /// <summary>Realtime or every frame.</summary>
        public ReplayMode ReplayMode { get; }
        private bool _loop;

        /// <summary>Starts again at the end; settable while it plays (Python: loop).</summary>
        public bool Loop
        {
            get => _loop;
            set
            {
                if (_created) Status.Check(NativeMethods.depz_source_replay_set_loop(Native, value ? 1 : 0));
                _loop = value;
            }
        }

        private bool _created;
        /// <summary>Never faster than recorded.</summary>
        public bool PacePlayback { get; }

        /// <inheritdoc/>
        public override bool IsLive => false;

        internal override unsafe depz_source_handle Create()
        {
            depz_replay_options_t o;
            NativeMethods.depz_replay_options_init(&o);
            o.replay_mode = (int)ReplayMode;
            o.loop = _loop ? NativeMethods.DEPZ_SWITCH_ON : NativeMethods.DEPZ_SWITCH_OFF;
            o.pace_playback = PacePlayback ? NativeMethods.DEPZ_SWITCH_ON : NativeMethods.DEPZ_SWITCH_OFF;
            var p = Utf8.Bytes(Path);
            depz_source_handle s;
            fixed (byte* pp = p) Status.Check(NativeMethods.depz_source_create_recording(Ctx = DepzSdk.Context(MadeWith), pp, &o, out s));
            _created = true;
            return s;
        }

        /// <summary>Holds the replay at its position: Grab gives nothing until Resume or a step
        /// (Python: pause).</summary>
        public void Pause() => Status.Check(NativeMethods.depz_source_replay_pause(Native));

        /// <summary>Plays on from the position (Python: resume).</summary>
        public void Resume() => Status.Check(NativeMethods.depz_source_replay_resume(Native));

        /// <summary>One frame forward, paused (Python: step_one_forward). A step or a seek clears
        /// <see cref="FrameSource.AtEof"/>, as the native replay's at_eof.</summary>
        public void StepOneForward() { Status.Check(NativeMethods.depz_source_replay_step(Native, 1)); AtEof = false; }

        /// <summary>One frame back, paused (Python: step_one_backward).</summary>
        public void StepOneBackward() { Status.Check(NativeMethods.depz_source_replay_step(Native, -1)); AtEof = false; }

        /// <summary>Moves to the frame at ptsUs from the recording's start (Python: seek_relative_us).</summary>
        public void SeekRelativeUs(long ptsUs) { Status.Check(NativeMethods.depz_source_replay_seek_us(Native, ptsUs)); AtEof = false; }

        /// <summary>Moves to the frame of this index of the file's frame index (0: the first), paused as a
        /// step (Python: the pipeline's replay.seek(frame=...); the source's own seek by frame).</summary>
        public void SeekFrame(long frame) { Status.Check(NativeMethods.depz_source_replay_seek_frame(Native, frame)); AtEof = false; }

        /// <inheritdoc/>
        public override (int Width, int Height)? CaptureSize
        {
            get
            {
                var r = ReplayInfo();
                return HasTurn(r) && r.stream_width > 0 ? (r.stream_width, r.stream_height) : null;
            }
        }

        private static unsafe bool HasTurn(depz_replay_info_t r) => r.eye_rotations_deg[0] != 0 || r.eye_rotations_deg[1] != 0;

        private unsafe depz_replay_info_t ReplayInfo()
        {
            depz_replay_info_t r;
            r.struct_size = (uint)sizeof(depz_replay_info_t);
            Status.Check(NativeMethods.depz_source_replay_info(Native, &r));
            return r;
        }

        /// <summary>The frames of the file's frame index (0 before Open). Python: frame_count.</summary>
        public long FrameCount => ReplayInfo().frame_count;

        /// <summary>Paused, also when its end paused it. Python: is_paused.</summary>
        public bool IsPaused => ReplayInfo().is_paused != 0;

        /// <inheritdoc/>
        public override bool IsSeekable => true;

        /// <inheritdoc/>
        public override bool IsPausable => true;

        /// <summary>The container's duration, µs; null before Open and when the file says none
        /// (Python: duration_us).</summary>
        public override long? DurationUs { get { var d = ReplayInfo().duration_us; return d > 0 ? d : null; } }

        /// <summary>The rate the file plays at, from its frame index; null before Open and with fewer
        /// than 2 frames (Python: fps_measured).</summary>
        public double? FpsMeasured { get { var f = ReplayInfo().fps_measured; return double.IsFinite(f) ? f : null; } }

        /// <summary>The rate the recorded capture mode declares (30 without one); not the rate it plays
        /// at (<see cref="FpsMeasured"/>). Python: fps_target.</summary>
        public double FpsTarget => ReplayInfo().fps_target;

        /// <summary>The clock the recording's times are on, its CLOCK_DOMAIN tag (after Open; Python:
        /// clock_domain).</summary>
        public string ClockDomain => Info.ClockDomain;

        /// <inheritdoc/>
        public override unsafe IReadOnlyDictionary<string, object?> RecordedPipeline
        {
            get
            {
                var h = Native;
                var text = Status.Text((b, c, n) => NativeMethods.depz_source_recorded_pipeline_json(h, b, c, n));
                return Json.Parse(text) as Dictionary<string, object?> ?? new Dictionary<string, object?>();
            }
        }

        /// <inheritdoc/>
        public override unsafe IReadOnlyDictionary<string, object?> RecordedCameraControls
        {
            get
            {
                var h = Native;
                var text = Status.Text((b, c, n) => NativeMethods.depz_source_recorded_camera_controls_json(h, b, c, n));
                return Json.Parse(text) as Dictionary<string, object?> ?? new Dictionary<string, object?>();
            }
        }

        /// <summary>The recording's base calibration (its camera.json record's, known before Open;
        /// one eye or two); null when it has none. A snapshot the caller disposes. Python:
        /// MkvSource.base_calibration.</summary>
        public Calibration? BaseCalibration
        {
            get
            {
                var st = NativeMethods.depz_source_base_calibration(Native, out var h);
                if (st == NativeMethods.DEPZ_E_UNAVAILABLE) { h.Dispose(); return null; }
                if (st != NativeMethods.DEPZ_OK) { h.Dispose(); throw Status.Failure(st); }
                return new Calibration(h);
            }
        }

        /// <summary>The recording's camera record (camera.json); null without one.</summary>
        public unsafe IReadOnlyDictionary<string, object?>? EmbeddedCameraInfo
        {
            get
            {
                var h = Native;
                var text = Status.Text((b, c, n) => NativeMethods.depz_source_embedded_camera_json(h, b, c, n));
                return Json.Parse(text) as Dictionary<string, object?>;
            }
        }

        /// <summary>Every track as read at Open: {title: [(pts_us, packet), ...]}; empty before Open.</summary>
        public unsafe IReadOnlyDictionary<string, IReadOnlyList<(long PtsUs, object? Packet)>> RecordingTracks()
        {
            var h = Native;
            var text = Status.Text((b, c, n) => NativeMethods.depz_source_recording_tracks_json(h, b, c, n));
            var result = new Dictionary<string, IReadOnlyList<(long, object?)>>();
            if (Json.Parse(text) is Dictionary<string, object?> d)
                foreach (var kv in d)
                {
                    var items = new List<(long, object?)>();
                    if (kv.Value is List<object?> l)
                        foreach (var it in l)
                            if (it is List<object?> pair && pair.Count == 2)
                                items.Add((Convert.ToInt64(pair[0]), pair[1]));
                    result[kv.Key] = items;
                }
            return result;
        }
    }

    /// <summary>A live camera (Python: CameraSource). Opens nothing until Open or a pipeline starts.</summary>
    public sealed class CameraSource : FrameSource
    {
        private readonly CameraInfo _camera;

        /// <summary>A camera's source in a mode (null: its default) at an eye size (null: the camera's rule).
        /// initialControls: {name: value} written at every Open right after the control handle opens,
        /// the automatic switches first, the rest in the order given; one that fails is logged and skipped (Python: initial_controls).</summary>
        public CameraSource(CameraInfo camera, string? modeSlug = null, (int Width, int Height)? eyeSize = null,
            IReadOnlyDictionary<string, double>? initialControls = null, TimeSpan? exposurePoll = null)
        {
            _camera = camera ?? throw new ArgumentNullException(nameof(camera));
            if (exposurePoll is { } e && e < TimeSpan.Zero)
                throw new DepzException(ErrorCode.InvalidArgument, $"exposurePoll must be 0 or more, got {e}",
                    new Dictionary<string, object?> { ["exposure_poll_s"] = e.TotalSeconds });
            ModeSlug = modeSlug;
            EyeSize = eyeSize;
            InitialControls = initialControls;
            ExposurePoll = exposurePoll;
        }

        /// <summary>How often the capture reads the timing controls back (auto_exposure, exposure,
        /// power_line_frequency) to time each frame's exposure: every this much of frame arrival; zero:
        /// only at the open; null: the library's default, 1 s (Python: exposure_poll_s).</summary>
        public TimeSpan? ExposurePoll { get; }

        /// <summary>The controls written at every Open (null: none).</summary>
        public IReadOnlyDictionary<string, double>? InitialControls { get; }

        /// <summary>The camera's control handle while the source is open (Python: camera_controls);
        /// null while it is not open or the system gave none.</summary>
        public unsafe CameraControls? CameraControls
        {
            get
            {
                nuint n;
                Status.Check(NativeMethods.depz_source_controls_count(Native, &n));
                return n == 0 ? null : new CameraControls(this);
            }
        }

        /// <summary>Every camera control with its value read from the device now; empty while the
        /// source is not open or gave no control handle (Python: list_camera_controls).</summary>
        public unsafe IReadOnlyList<Control> ListCameraControls()
        {
            nuint n;
            var result = new List<Control>();
            Status.Check(NativeMethods.depz_source_controls_count(Native, &n));
            for (nuint i = 0; i < n; i++)
            {
                depz_control_t c;
                c.struct_size = (uint)sizeof(depz_control_t);
                var st = NativeMethods.depz_source_controls_at(Native, i, &c);
                if (st == (int)ErrorCode.InvalidArgument) break;  // the handle went away meanwhile
                Status.Check(st);
                var members = new List<EnumMember>(Math.Max(c.enum_count, 0));
                for (var k = 0; k < c.enum_count; k++)
                {
                    depz_enum_member_t m;
                    m.struct_size = (uint)sizeof(depz_enum_member_t);
                    Status.Check(NativeMethods.depz_source_control_enum_member(Native, c.name, (nuint)k, &m));
                    members.Add(new EnumMember(m.value, null, Utf8.Read(m.label, 64)));
                }
                result.Add(Control.Of(c, members));
            }
            return result;
        }

        /// <summary>Gives the source a base calibration in place of the one the camera was resolved
        /// with (one built by hand, or edited with <see cref="Calibration.WithControl(string, string)"/>:
        /// another rectify_alpha). It is the source's base calibration and, for every
        /// pipeline built on the source afterwards, the calibration before any recalibration: the
        /// canvas, the depth and recalibration's base. Kept across a close and reopen. The
        /// calibration is copied (it may be disposed at once); one of another eye size is scaled to
        /// the capture's. null: the camera's own again, with its correction store. A mono
        /// calibration makes the source of a stereo camera mono (<see cref="FrameSource.IsMono"/>:
        /// the picture as it comes is the one eye). hasCorrectionStore: keep the camera's stored
        /// correction (recalibration reads and writes it) - only when the calibration is the
        /// camera's own (an equal copy); false: none, as for a calibration built by hand. An open
        /// source, or one a pipeline runs on: DepzException(InvalidState). Python: a CameraSource
        /// over a CameraInfo whose base_calibration is not the camera's.</summary>
        public void SetBaseCalibration(Calibration? calibration, bool hasCorrectionStore = false)
        {
            var cal = calibration?.Handle ?? new depz_calibration_handle(IntPtr.Zero, false);
            Status.Check(NativeMethods.depz_source_set_base_calibration(Native, cal, hasCorrectionStore ? 1 : 0));
        }

        /// <summary>The camera.</summary>
        public CameraInfo CameraInfo => _camera;
        /// <summary>The capture mode's slug; null: the camera's default.</summary>
        public string? ModeSlug { get; }
        /// <summary>The eye size delivered; null: the camera's rule.</summary>
        public (int Width, int Height)? EyeSize { get; }

        /// <inheritdoc/>
        public override bool IsLive => true;

        /// <summary>The exposures come from the camera's own record of each frame (a DEPZ Odin with the
        /// firmware feature frame-info, on Linux), read when asked: false once the thread that reads them
        /// gave up, and before Open; a Varius that writes it into its pictures: by the last one (Python: frame_records_active).</summary>
        public bool FrameRecordsActive
        {
            get
            {
                try { return Info.FrameRecordsActive; }
                catch (DepzException e) when (e.Code == ErrorCode.InvalidState) { return false; }
            }
        }

        internal override unsafe depz_source_handle Create()
        {
            var m = Utf8.Bytes(ModeSlug);
            Ctx = _camera.Ctx;
            depz_source_handle s;
            fixed (byte* pm = m)
                Status.Check(NativeMethods.depz_source_create_camera(_camera.Handle, pm, EyeSize?.Width ?? 0,
                    EyeSize?.Height ?? 0, out s));
            if (ExposurePoll is { } poll)
            {
                var st = NativeMethods.depz_source_set_exposure_poll_ns(s, poll.Ticks * 100);
                if (st != 0) { s.Dispose(); Status.Check(st); }
            }
            if (InitialControls != null && InitialControls.Count > 0)
            {
                var values = new Dictionary<string, object?>();
                foreach (var kv in InitialControls) values[kv.Key] = kv.Value;
                var j = Utf8.Bytes(Json.Write(values));
                fixed (byte* pj = j)
                {
                    var st = NativeMethods.depz_source_set_initial_controls_json(s, pj);
                    if (st != 0) { s.Dispose(); Status.Check(st); }
                }
            }
            return s;
        }
    }

    /// <summary>A live camera's control handle (Python: CameraSource.camera_controls, get / set).</summary>
    public sealed class CameraControls
    {
        private readonly CameraSource _source;

        internal CameraControls(CameraSource source) { _source = source; }

        /// <summary>The control's value read from the device; null when it could not be read.</summary>
        public unsafe double? Get(string name)
        {
            var nb = Utf8.Bytes(name);
            depz_control_t c;
            c.struct_size = (uint)sizeof(depz_control_t);
            fixed (byte* pn = nb)
                Status.Check(NativeMethods.depz_source_control_get(_source.Native, pn, &c));
            return c.has_value != 0 ? c.value : null;
        }

        /// <summary>Writes the value (as a whole number; the SDK's exposures in ms, exposure_ms,
        /// exposure_min_ms and exposure_max_ms, as given); false when the camera refused it or the
        /// handle is gone. A storage control is read-only: DepzException InvalidArgument.</summary>
        public unsafe bool Set(string name, double value)
        {
            var nb = Utf8.Bytes(name);
            int st;
            fixed (byte* pn = nb)
                st = NativeMethods.depz_source_control_set_number(_source.Native, pn, value);
            if (st == (int)ErrorCode.Unavailable) return false;
            Status.Check(st);
            return true;
        }
    }

    /// <summary>One picture a program's own source gives: BGR8 (both eyes side by side for a
    /// stereo source) and its time. The pixels are read in place (pinned) until the next grab.</summary>
    public sealed class SourceImage
    {
        /// <summary>BGR8 pixels; rows StrideBytes apart (0: Width * 3).</summary>
        public SourceImage(ReadOnlyMemory<byte> bgr, int width, int height, long ptsUs, int strideBytes = 0)
        {
            var stride = strideBytes == 0 ? width * 3 : strideBytes;
            if (width <= 0 || height <= 0 || stride < width * 3L)
                throw new ArgumentException("width, height and stride must describe a BGR8 image");
            if (bgr.Length < (long)stride * (height - 1) + width * 3L)
                throw new ArgumentException("bgr is smaller than the image");
            Bgr = bgr;
            Width = width;
            Height = height;
            StrideBytes = stride;
            PtsUs = ptsUs;
        }

        /// <summary>The pixels.</summary>
        public ReadOnlyMemory<byte> Bgr { get; }
        /// <summary>Width, pixels.</summary>
        public int Width { get; }
        /// <summary>Height, pixels.</summary>
        public int Height { get; }
        /// <summary>Bytes from one row to the next.</summary>
        public int StrideBytes { get; }
        /// <summary>Source-local time, µs.</summary>
        public long PtsUs { get; }
    }

    /// <summary>A program's own frame source over the C ABI's custom source (Python: a
    /// FrameSource subclass). Override OpenSource and GrabImage (CloseSource if needed).
    /// The library calls them on the thread that grabs (the pipeline's, under a pipeline),
    /// one at a time. An exception becomes the call's failure: a DepzException with its
    /// code, any other with a code by its type (timeout, not_found, io_error, ...).</summary>
    public abstract class CustomFrameSource : FrameSource
    {
        private MemoryHandle _pinned;
        private bool _hasPin;

        /// <summary>Opens it and describes it.</summary>
        protected abstract SourceInfo OpenSource();

        /// <summary>The next picture within timeout (null: no limit); null: nothing in time.
        /// The end of a finite source: throw DepzException(ErrorCode.EndOfStream).</summary>
        protected abstract SourceImage? GrabImage(TimeSpan? timeout);

        /// <summary>Closes it; it may be opened again.</summary>
        protected virtual void CloseSource() { }

        /// <summary>Its camera controls with their values now (Python:
        /// FrameSource.list_camera_controls): the pipeline's controls of scope Camera on it.
        /// Empty: none.</summary>
        protected virtual IReadOnlyList<Control> ListCameraControls() => Array.Empty<Control>();

        /// <summary>A control handle (Python: FrameSource.camera_controls not None): true, and
        /// CameraControlGet / CameraControlSet are the camera's. Asked once, when the
        /// library's source is made. False: a write is unavailable ("a program's frames"), a
        /// read gives the list's value.</summary>
        protected virtual bool HasCameraControlHandle => false;

        /// <summary>The handle's read of one control; null: not readable.</summary>
        protected virtual double? CameraControlGet(string name) => null;

        /// <summary>The handle's write of the value as given (not rounded); false: the camera
        /// refused it (unavailable). A storage control is refused before this is called.</summary>
        protected virtual bool CameraControlSet(string name, double value) => false;

        private IReadOnlyList<Control> _listed = Array.Empty<Control>();

        /// <inheritdoc/>
        public override bool IsLive => false;

        private void Unpin()
        {
            if (_hasPin) { _pinned.Dispose(); _hasPin = false; }
        }

        internal override unsafe depz_source_handle Create()
        {
            depz_source_vtable_t vt = default;
            vt.struct_size = (uint)sizeof(depz_source_vtable_t);
            vt.open = Callbacks.SourceOpen;
            vt.grab = Callbacks.SourceGrab;
            vt.close = Callbacks.SourceClose;
            vt.release = Callbacks.SourceRelease;
            vt.camera_controls_count = Callbacks.SourceControlsCount;
            vt.camera_control_at = Callbacks.SourceControlAt;
            vt.camera_control_enum_member = Callbacks.SourceControlEnumMember;
            if (HasCameraControlHandle)
            {
                vt.camera_control_get = Callbacks.SourceControlGet;
                vt.camera_control_set = Callbacks.SourceControlSet;
            }
            vt.user = UserPtr.Alloc(this);
            var st = NativeMethods.depz_source_create_custom(Ctx = DepzSdk.Context(MadeWith), &vt, out var s);
            if (st != NativeMethods.DEPZ_OK)
            {
                UserPtr.Free(vt.user);   // a create that fails does not call release
                throw Status.Failure(st);
            }
            return s;
        }

        internal static unsafe class Callbacks
        {
            private static readonly NativeMethods.depz_source_vtable_t_open OpenFn = Open;
            private static readonly NativeMethods.depz_source_vtable_t_grab GrabFn = Grab;
            private static readonly NativeMethods.depz_source_vtable_t_close CloseFn = Close;
            private static readonly NativeMethods.depz_source_vtable_t_release ReleaseFn = Release;
            internal static readonly IntPtr SourceOpen = System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(OpenFn);
            internal static readonly IntPtr SourceGrab = System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(GrabFn);
            internal static readonly IntPtr SourceClose = System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(CloseFn);
            internal static readonly IntPtr SourceRelease = System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(ReleaseFn);
            private static readonly NativeMethods.depz_source_vtable_t_camera_controls_count CountFn = ControlsCount;
            private static readonly NativeMethods.depz_source_vtable_t_camera_control_at AtFn = ControlAt;
            private static readonly NativeMethods.depz_source_vtable_t_camera_control_enum_member MemberFn = ControlEnumMember;
            private static readonly NativeMethods.depz_source_vtable_t_camera_control_get GetFn = ControlRead;
            private static readonly NativeMethods.depz_source_vtable_t_camera_control_set SetFn = ControlWrite;
            internal static readonly IntPtr SourceControlsCount = System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(CountFn);
            internal static readonly IntPtr SourceControlAt = System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(AtFn);
            internal static readonly IntPtr SourceControlEnumMember = System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(MemberFn);
            internal static readonly IntPtr SourceControlGet = System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(GetFn);
            internal static readonly IntPtr SourceControlSet = System.Runtime.InteropServices.Marshal.GetFunctionPointerForDelegate(SetFn);

            [MonoPInvokeCallback(typeof(NativeMethods.depz_source_vtable_t_camera_controls_count))]
            private static unsafe nuint ControlsCount(void* user)
            {
                try
                {
                    var self = UserPtr.Get<CustomFrameSource>(user);
                    self._listed = self.ListCameraControls();
                    return Status.Counted(self._listed.Count);
                }
                catch (Exception ex) { Status.FromException(ex); return 0; }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_source_vtable_t_camera_control_at))]
            private static unsafe int ControlAt(void* user, nuint i, depz_control_t* o)
            {
                try
                {
                    var list = UserPtr.Get<CustomFrameSource>(user)._listed;
                    if (i >= (nuint)list.Count) return NativeMethods.DEPZ_E_INVALID_ARGUMENT;
                    list[(int)i].To(o);
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_source_vtable_t_camera_control_enum_member))]
            private static unsafe int ControlEnumMember(void* user, byte* name, nuint i, depz_enum_member_t* o)
            {
                try
                {
                    var n = Utf8.Read(name);
                    foreach (var c in UserPtr.Get<CustomFrameSource>(user)._listed)
                    {
                        if (c.Name != n) continue;
                        if (i >= (nuint)c.EnumValues.Count) break;
                        var m = c.EnumValues[(int)i];
                        o->value = m.Value;
                        Utf8.Write(m.ValueText ?? "", o->value_text, 48, "value_text");
                        Utf8.Write(m.Label, o->label, 64, "label");
                        return NativeMethods.DEPZ_OK;
                    }
                    return NativeMethods.DEPZ_E_INVALID_ARGUMENT;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_source_vtable_t_camera_control_get))]
            private static unsafe int ControlRead(void* user, byte* name, int* hasValue, double* value)
            {
                try
                {
                    var v = UserPtr.Get<CustomFrameSource>(user).CameraControlGet(Utf8.Read(name));
                    *hasValue = v.HasValue ? 1 : 0;
                    *value = v ?? 0.0;
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_source_vtable_t_camera_control_set))]
            private static unsafe int ControlWrite(void* user, byte* name, double value, int* taken)
            {
                try
                {
                    *taken = UserPtr.Get<CustomFrameSource>(user).CameraControlSet(Utf8.Read(name), value) ? 1 : 0;
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_source_vtable_t_open))]
            private static unsafe int Open(void* user, depz_source_info_t* info)
            {
                try
                {
                    UserPtr.Get<CustomFrameSource>(user).OpenSource().To(info);
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_source_vtable_t_grab))]
            private static unsafe int Grab(void* user, int timeoutMs, depz_image_t* image, long* ptsUs)
            {
                try
                {
                    var self = UserPtr.Get<CustomFrameSource>(user);
                    self.Unpin();   // the library copied the previous picture before this call
                    var img = self.GrabImage(timeoutMs < 0 ? (TimeSpan?)null : TimeSpan.FromMilliseconds(timeoutMs));
                    if (img == null) return NativeMethods.DEPZ_E_TIMEOUT;
                    self._pinned = img.Bgr.Pin();
                    self._hasPin = true;
                    image->data = self._pinned.Pointer;
                    image->width = img.Width;
                    image->height = img.Height;
                    image->stride_bytes = img.StrideBytes;
                    image->format = NativeMethods.DEPZ_PIX_BGR8;
                    *ptsUs = img.PtsUs;
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_source_vtable_t_close))]
            private static unsafe int Close(void* user)
            {
                try
                {
                    var self = UserPtr.Get<CustomFrameSource>(user);
                    self.Unpin();
                    self.CloseSource();
                    return NativeMethods.DEPZ_OK;
                }
                catch (Exception ex) { return Status.FromException(ex); }
            }

            [MonoPInvokeCallback(typeof(NativeMethods.depz_source_vtable_t_release))]
            private static unsafe void Release(void* user)
            {
                try { UserPtr.Get<CustomFrameSource>(user).Unpin(); }
                catch (Exception) { /* nothing may cross into the library */ }
                UserPtr.Free(user);
            }
        }
    }
}
