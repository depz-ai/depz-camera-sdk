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

        internal static unsafe SourceInfo Of(depz_source_info_t i)
        {
            var fam = Utf8.Read(i.camera_family, 16);
            return new SourceInfo(Utf8.Read(i.name, 384), Utf8.Read(i.serial, 64), i.width, i.height, i.fps,
                i.is_live != 0, fam.Length == 0 ? null : fam) { IsStereo = i.is_stereo != 0 };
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
        }
    }

    /// <summary>A source of frames (Python: FrameSource): a recording (<see cref="MkvSource"/>),
    /// a live camera (<see cref="CameraSource"/>), or a program's own
    /// (<see cref="CustomFrameSource"/>). Open, Grab, Close; or give it to a Pipeline.</summary>
    public abstract class FrameSource : IDisposable
    {
        private depz_source_handle? _native;
        private bool _open;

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

        /// <summary>The next frame, waiting up to timeout (null: no limit). null: nothing in time,
        /// or the end of a finite source (then <see cref="AtEof"/>).</summary>
        public RawFrame? Grab(TimeSpan? timeout = null)
        {
            if (!_open) throw new DepzException(ErrorCode.InvalidState, "the source is not open");
            var st = NativeMethods.depz_source_grab(Native, Status.Timeout(timeout), out var f);
            if (st == NativeMethods.DEPZ_E_END_OF_STREAM) { AtEof = true; f.Dispose(); return null; }
            if (st == NativeMethods.DEPZ_E_TIMEOUT) { f.Dispose(); return null; }
            if (st != NativeMethods.DEPZ_OK) { f.Dispose(); throw Status.Failure(st); }
            return new RawFrame(f);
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
            finally { _native?.Dispose(); }
        }
    }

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
            fixed (byte* pp = p) Status.Check(NativeMethods.depz_source_create_recording(DepzSdk.Context(), pp, &o, out s));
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
        /// in the order given; one that fails is logged and skipped (Python: initial_controls).</summary>
        public CameraSource(CameraInfo camera, string? modeSlug = null, (int Width, int Height)? eyeSize = null,
            IReadOnlyDictionary<string, double>? initialControls = null)
        {
            _camera = camera ?? throw new ArgumentNullException(nameof(camera));
            ModeSlug = modeSlug;
            EyeSize = eyeSize;
            InitialControls = initialControls;
        }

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
            var family = Utf8.Bytes(_camera.CameraFamily);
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
                    fixed (byte* pf = family)
                        Status.Check(NativeMethods.depz_camera_family_control_enum_member(pf, c.name, (nuint)k, &m));
                    members.Add(new EnumMember(m.value, null, Utf8.Read(m.label, 64)));
                }
                result.Add(Control.Of(c, members));
            }
            return result;
        }

        /// <summary>The camera.</summary>
        public CameraInfo CameraInfo => _camera;
        /// <summary>The capture mode's slug; null: the camera's default.</summary>
        public string? ModeSlug { get; }
        /// <summary>The eye size delivered; null: the camera's rule.</summary>
        public (int Width, int Height)? EyeSize { get; }

        /// <inheritdoc/>
        public override bool IsLive => true;

        internal override unsafe depz_source_handle Create()
        {
            var m = Utf8.Bytes(ModeSlug);
            depz_source_handle s;
            fixed (byte* pm = m)
                Status.Check(NativeMethods.depz_source_create_camera(_camera.Handle, pm, EyeSize?.Width ?? 0,
                    EyeSize?.Height ?? 0, out s));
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

        /// <summary>Writes the value (as a whole number); false when the camera refused it or the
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
            if (width <= 0 || height <= 0 || stride < width * 3)
                throw new ArgumentException("width, height and stride must describe a BGR8 image");
            if (bgr.Length < stride * (height - 1) + width * 3)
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

        /// <summary>The next picture within timeout (-1 ms: no limit); null: nothing in time.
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
            var st = NativeMethods.depz_source_create_custom(DepzSdk.Context(), &vt, out var s);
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
                    return (nuint)self._listed.Count;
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
                    o->has_value = 1;    // a Control's Value is a value
                    o->has_default = 1;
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
