// SPDX-License-Identifier: Apache-2.0
using System;
using System.Buffers;
using System.Runtime.InteropServices;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>The pixels of an image.</summary>
    public enum PixelFormat
    {
        /// <summary>3 x uint8, blue green red.</summary>
        Bgr8 = NativeMethods.DEPZ_PIX_BGR8,
        /// <summary>1 x float32.</summary>
        F32 = NativeMethods.DEPZ_PIX_F32,
        /// <summary>3 x float32 (a point cloud: X right, Y down, Z forward, metres).</summary>
        XyzF32 = NativeMethods.DEPZ_PIX_XYZ_F32,
    }

    /// <summary>The images a frame can carry.</summary>
    public enum ImageKind
    {
        /// <summary>A grabbed frame decoded (side by side for stereo).</summary>
        Raw = NativeMethods.DEPZ_IMAGE_RAW,
        /// <summary>Raw left eye, BGR8.</summary>
        Left = NativeMethods.DEPZ_IMAGE_LEFT,
        /// <summary>Raw right eye, BGR8.</summary>
        Right = NativeMethods.DEPZ_IMAGE_RIGHT,
        /// <summary>Rectified on the model's canvas, BGR8.</summary>
        RectifiedLeft = NativeMethods.DEPZ_IMAGE_RECTIFIED_LEFT,
        /// <summary>Rectified on the model's canvas, BGR8.</summary>
        RectifiedRight = NativeMethods.DEPZ_IMAGE_RECTIFIED_RIGHT,
        /// <summary>Canvas pixels, F32; valid above 0.1 px.</summary>
        Disparity = NativeMethods.DEPZ_IMAGE_DISPARITY,
        /// <summary>Metres, F32; 0 = no depth.</summary>
        Depth = NativeMethods.DEPZ_IMAGE_DEPTH,
        /// <summary>Metres, XYZ_F32.</summary>
        PointCloud = NativeMethods.DEPZ_IMAGE_POINT_CLOUD,
        /// <summary>Inside a stage's Process only (Python: StageFrame.left): the whole canvas the stage
        /// reads, BGR8 (the size its <see cref="StageGeometry"/> and <see cref="Stage.RequestedCanvas"/>
        /// say); null elsewhere. Read only: <see cref="StageFrame.PutImage(ImageKind, ReadOnlySpan{byte}, int, int, PixelFormat, int)"/>
        /// of this kind is refused.</summary>
        CanvasLeft = NativeMethods.DEPZ_IMAGE_CANVAS_LEFT,
        /// <summary>As <see cref="CanvasLeft"/>, the right eye's canvas (Python: StageFrame.right).</summary>
        CanvasRight = NativeMethods.DEPZ_IMAGE_CANVAS_RIGHT,
    }

    /// <summary>One reference of a native frame, shared by the images handed out of it.</summary>
    internal sealed class FrameRef : IDisposable
    {
        internal readonly depz_frame_handle Handle;
        internal readonly bool Lent;   // a frame lent to a stage's Process: no Memory of it
        internal FrameRef(depz_frame_handle h, bool lent = false) { Handle = h; Lent = lent; }
        internal bool IsAlive => !Handle.IsClosed && !Handle.IsInvalid;
        public void Dispose() => Handle.Dispose();

        /// <summary>One more native reference, owned by the caller.</summary>
        internal depz_frame_handle Retain()
        {
            using var use = new HandleUse(Handle);
            return new depz_frame_handle(NativeMethods.depz_frame_retain(use.Pointer), true);
        }
    }

    /// <summary>An image of a frame, zero copy: its bytes are the native frame's. Valid while
    /// the frame it came from is not disposed (an access after that throws
    /// ObjectDisposedException); <see cref="Memory"/> holds a reference of its own and stays
    /// valid for as long as it is reachable. Read only: the library's frame is shared.</summary>
    public sealed unsafe class ImageView : IDisposable
    {
        private readonly FrameRef? _frame;
        private readonly byte* _data;
        private readonly bool _owns;   // a decoded picture: the frame is this view's alone

        /// <summary>Releases a decoded picture (<see cref="FrameSource.DecodeToBgr(ReadOnlySpan{byte})"/>,
        /// FrameSource.DecodeBgr), which belongs to no frame. An image of a frame: nothing, the frame
        /// is disposed.</summary>
        public void Dispose() { if (_owns) _frame!.Dispose(); }

        internal ImageView(FrameRef? frame, depz_image_t img, bool owns = false)
        {
            _frame = frame;
            _owns = owns;
            _data = (byte*)img.data;
            Width = img.width;
            Height = img.height;
            StrideBytes = img.stride_bytes;
            Format = (PixelFormat)img.format;
        }

        /// <summary>Width, pixels.</summary>
        public int Width { get; }

        /// <summary>Height, pixels.</summary>
        public int Height { get; }

        /// <summary>Bytes from one row to the next.</summary>
        public int StrideBytes { get; }

        /// <summary>The pixel format.</summary>
        public PixelFormat Format { get; }

        /// <summary>Bytes of one pixel.</summary>
        public int BytesPerPixel => Format switch
        {
            PixelFormat.Bgr8 => 3,
            PixelFormat.F32 => 4,
            PixelFormat.XyzF32 => 12,
            _ => throw new DepzException(ErrorCode.Internal, $"unknown pixel format {(int)Format}"),
        };

        /// <summary>Values per pixel (3 for BGR8 and XYZ, 1 for F32).</summary>
        public int Channels => Format == PixelFormat.F32 ? 1 : 3;

        private int Length => StrideBytes * (Height - 1) + Width * BytesPerPixel;

        private void CheckAlive()
        {
            if (_frame != null && !_frame.IsAlive) throw new ObjectDisposedException(nameof(ImageView), "its frame was disposed");
        }

        /// <summary>All the image's bytes, rows StrideBytes apart. A Span keeps nothing: hold the
        /// frame (or a decoded picture's view) for as long as the Span is read.</summary>
        public ReadOnlySpan<byte> Bytes
        {
            get { CheckAlive(); return new ReadOnlySpan<byte>(_data, Height == 0 ? 0 : Length); }
        }

        /// <summary>Row y's bytes.</summary>
        public ReadOnlySpan<byte> Row(int y)
        {
            if ((uint)y >= (uint)Height) throw new ArgumentOutOfRangeException(nameof(y));
            CheckAlive();
            return new ReadOnlySpan<byte>(_data + (long)y * StrideBytes, Width * BytesPerPixel);
        }

        /// <summary>Row y as values of T (float for F32 and XYZ, byte for BGR8).</summary>
        public ReadOnlySpan<T> Row<T>(int y) where T : unmanaged => MemoryMarshal.Cast<byte, T>(Row(y));

        /// <summary>The whole image as values of T; only for rows without padding.</summary>
        public ReadOnlySpan<T> Pixels<T>() where T : unmanaged
        {
            if (StrideBytes != Width * BytesPerPixel)
                throw new InvalidOperationException("rows are padded: read them with Row<T>(y)");
            return MemoryMarshal.Cast<byte, T>(Bytes);
        }

        /// <summary>The bytes as Memory, with a native reference of its own: valid while the
        /// Memory is reachable, even after the frame is disposed. A Span of it keeps nothing: hold the
        /// Memory for as long as the Span is read.</summary>
        public ReadOnlyMemory<byte> Memory
        {
            get
            {
                CheckAlive();
                if (_frame == null || _frame.Lent) throw new InvalidOperationException("an image of a frame lent to a stage has no Memory: copy it (ToArray)");
                return new NativeMemory(_frame.Retain(), _data, Height == 0 ? 0 : Length).Memory;
            }
        }

        /// <summary>A copy of the pixels, rows packed (Width * BytesPerPixel apart).</summary>
        public byte[] ToArray()
        {
            var row = Width * BytesPerPixel;
            var a = new byte[row * Height];
            for (var y = 0; y < Height; y++) Row(y).CopyTo(new Span<byte>(a, y * row, row));
            GC.KeepAlive(this);   // the spans keep no frame
            return a;
        }

        /// <summary>For a native call: the caller keeps this view (GC.KeepAlive) until it returned.</summary>
        internal depz_image_t Native() => new depz_image_t
        {
            struct_size = (uint)sizeof(depz_image_t), data = _data, width = Width, height = Height,
            stride_bytes = StrideBytes, format = (int)Format,
        };

        private sealed class NativeMemory : MemoryManager<byte>
        {
            private readonly depz_frame_handle _ref;
            private readonly byte* _p;
            private readonly int _n;

            public NativeMemory(depz_frame_handle retained, byte* p, int n)
            {
                _ref = retained;
                _p = p;
                _n = n;
            }

            public override Span<byte> GetSpan()
            {
                if (_ref.IsClosed) throw new ObjectDisposedException(nameof(ImageView));
                return new Span<byte>(_p, _n);
            }

            public override MemoryHandle Pin(int elementIndex = 0) => new MemoryHandle(_p + elementIndex, default, this);
            public override void Unpin() { }
            protected override void Dispose(bool disposing) => _ref.Dispose();
        }
    }

    /// <summary>When a frame's rows were exposed, on the host clock, ns (Python: FrameTiming).
    /// Gain: the camera's gain control the frame was taken with (its value, not a factor); null: not
    /// known (the camera's own automatic runs, or the frame lies around a change of it). A Varius
    /// from firmware 6 on, a Varius V from 7, a Minima from 5, a Clarity from 4
    /// say it in their MJPG pictures once a change has settled, in their own automatic too.</summary>
    public sealed record FrameTiming(long ExposureStartNs, long ExposureEndNs, long MidExposureNs, long ExposureNs,
        long RowTimeNs, long TimestampUncertaintyNs, long ExposureUncertaintyNs, string ClockDomain, string TimeSource,
        long? UtcOffsetNs, int Rows, double? Gain)
    {
        /// <summary>The exposure of captured sensor row y: from ExposureStartNs + y * RowTimeNs for ExposureNs.
        /// For a point of a picture use <see cref="FramePacket.PointTimeNs(double, double, Picture, Eye)"/>.</summary>
        public (long Start, long End) RowExposureNs(int y) =>
            (ExposureStartNs + y * RowTimeNs, ExposureStartNs + y * RowTimeNs + ExposureNs);

        internal static unsafe FrameTiming? Of(depz_frame_handle f)
        {
            depz_frame_timing_t t;
            t.struct_size = (uint)sizeof(depz_frame_timing_t);
            if (NativeMethods.depz_frame_timing(f, &t) != NativeMethods.DEPZ_OK) return null;
            var clock = t.clock_domain switch
            {
                NativeMethods.DEPZ_CLOCK_LINUX_MONOTONIC => "linux_monotonic",
                NativeMethods.DEPZ_CLOCK_WINDOWS_QPC => "windows_qpc",
                NativeMethods.DEPZ_CLOCK_MACOS_MACH => "macos_mach",
                _ => "unknown",
            };
            var source = t.time_source == NativeMethods.DEPZ_TIME_DEVICE_CLOCK ? "device_clock" : "arrival";
            return new FrameTiming(t.exposure_start_ns, t.exposure_end_ns, t.mid_exposure_ns, t.exposure_ns, t.row_time_ns,
                t.timestamp_uncertainty_ns, t.exposure_uncertainty_ns, clock, source,
                t.has_utc_offset != 0 ? t.utc_offset_ns : (long?)null, t.rows,
                t.has_gain != 0 ? t.gain : (double?)null);
        }
    }

    /// <summary>What the UVC payload headers of one frame say about its time (Python:
    /// timing.uvc_meta.UvcFrameTime): raw camera clock values (ticks, u32) and host times (ns). The
    /// exposure model turns it into a <see cref="FrameTiming"/>.</summary>
    /// <param name="Sequence">The driver's buffer sequence number (counts frames, gaps = lost).</param>
    /// <param name="BufferNs">The driver's buffer timestamp (host clock, ns).</param>
    /// <param name="Headers">Payload headers recorded for the frame.</param>
    /// <param name="Complete">False when the metadata buffer overflowed (the frame's last headers,
    /// with its EOF, are missing).</param>
    /// <param name="Pts">The PTS the frame's data carries; null when absent.</param>
    /// <param name="FirstDataStc">STC of the first header carrying <paramref name="Pts"/> after headers
    /// that carried another PTS; null when the buffer carries one PTS only.</param>
    /// <param name="EofStc">STC of the header with the EOF flag (the frame's last data); null when absent.</param>
    /// <param name="SyncStc">The STC of the frame's least late header (the sample the clock sync takes).</param>
    /// <param name="SyncHostNs">Host time of that header, ns.</param>
    public sealed record UvcFrameTime(long Sequence, long BufferNs, long Headers, bool Complete, long? Pts,
        long? FirstDataStc, long? EofStc, long? SyncStc, long? SyncHostNs);

    /// <summary>What a camera recorded itself about one frame of its sensor (Python:
    /// CameraFrameRecord; contracts/frame-info: a DEPZ Odin with the firmware feature frame-info;
    /// contracts/frame-block: a Varius writes it into its pictures): the exposure and the frame length in sensor lines.</summary>
    /// <param name="Frame">The number of the stream's frame this record belongs to (the driver's
    /// sequence, from 0 at the stream's start).</param>
    /// <param name="Counter">The camera's frame counter of the record (unwrapped).</param>
    /// <param name="ExposureLines">The exposure of that frame, sensor lines.</param>
    /// <param name="FrameLengthLines">The frame length (VTS) of that frame, sensor lines.</param>
    public sealed record CameraFrameRecord(long Frame, long Counter, long ExposureLines, long FrameLengthLines);

    /// <summary>A raw frame from a source: the camera's bytes and when it was taken (Python:
    /// RawFrame). Dispose it when done (its bytes are the native frame's).</summary>
    public sealed unsafe class RawFrame : IDisposable
    {
        private readonly FrameRef _f;

        internal RawFrame(depz_frame_handle h)
        {
            _f = new FrameRef(h);
            depz_frame_info_t i;
            i.struct_size = (uint)sizeof(depz_frame_info_t);
            Status.Check(NativeMethods.depz_frame_info(h, &i));
            PtsUs = i.pts_us;
            Sequence = i.sequence;
            SourceFrameIdx = i.source_frame_index < 0 ? (long?)null : i.source_frame_index;
            Timing = FrameTiming.Of(h);
            static long? Tick(long v) => v < 0 ? null : v;
            if (i.has_device_time != 0)
                DeviceTime = new UvcFrameTime(i.device_time_sequence, i.device_time_buffer_ns, i.device_time_headers,
                    i.device_time_complete != 0, Tick(i.device_time_pts), Tick(i.device_time_first_data_stc),
                    Tick(i.device_time_eof_stc), Tick(i.device_time_sync_stc), Tick(i.device_time_sync_host_ns));
            if (i.has_frame_record != 0)
                FrameRecord = new CameraFrameRecord(i.frame_record_frame, i.frame_record_counter,
                    i.frame_record_exposure_lines, i.frame_record_frame_length_lines);
        }

        /// <summary>The raw camera-clock record the frame's timing was made from (the frame's UVC
        /// payload headers summed up: Linux, a live camera with its metadata node, or a recording of
        /// one); null when the system gave none (Python: RawFrame.device_time).</summary>
        public UvcFrameTime? DeviceTime { get; }

        /// <summary>The camera's own record this frame's exposure was taken from (a DEPZ Odin
        /// with frame records, a Varius that writes them into its pictures, live or recorded); null when the exposure came from the controls
        /// (Python: RawFrame.frame_record).</summary>
        public CameraFrameRecord? FrameRecord { get; }

        /// <summary>Source-local time of the capture library, µs.</summary>
        public long PtsUs { get; }

        /// <summary>The source's frame counter, from 1, never reset. A camera: the frames captured, a gap is
        /// frames this program did not take or that came damaged. A recording: the grabs.</summary>
        public long Sequence { get; }

        /// <summary>Index in a recording; null live.</summary>
        public long? SourceFrameIdx { get; }

        /// <summary>When its rows were exposed; null without timing.</summary>
        public FrameTiming? Timing { get; }

        /// <summary>The bytes as the camera sent them (MJPEG or YUYV); empty for a source that
        /// has none (a program's own source: see <see cref="Image"/>).</summary>
        public ReadOnlySpan<byte> Payload
        {
            get
            {
                void* data;
                nuint size;
                if (NativeMethods.depz_frame_payload(_f.Handle, &data, &size) != NativeMethods.DEPZ_OK) return default;
                return new ReadOnlySpan<byte>(data, (int)size);
            }
        }

        /// <summary>The decoded frame (side by side for stereo): decoded by the first question, on that
        /// thread; null when the frame has none (a damaged one: it does not decode).</summary>
        public ImageView? Image => FramePacket.ImageOf(_f, ImageKind.Raw);

        /// <summary>The source whose Grab gave it; null: a fan-out's.</summary>
        internal FrameSource? GrabbedFrom { get; init; }

        /// <summary>The native frame (the optional SLAM package feeds it).</summary>
        internal depz_frame_handle NativeHandle => _f.Handle;

        /// <summary>The picture with a reference of its own.</summary>
        internal ImageView? OwnPicture()
        {
            var f = new FrameRef(_f.Retain());
            var picture = FramePacket.ImageOf(f, ImageKind.Raw, owns: true);
            if (picture == null) f.Dispose();
            return picture;
        }

        /// <summary>Releases the frame's native reference.</summary>
        public void Dispose() => _f.Dispose();
    }

    /// <summary>Which eye a frame's depth is in.</summary>
    public enum Eye
    {
        /// <summary>The left eye.</summary>
        Left = NativeMethods.DEPZ_EYE_LEFT,
        /// <summary>The right eye.</summary>
        Right = NativeMethods.DEPZ_EYE_RIGHT,
    }

    /// <summary>Pinhole intrinsics, pixels (Python: Intrinsics).</summary>
    public sealed record Intrinsics(double Fx, double Fy, double Cx, double Cy);

    /// <summary>One frame out of the pipeline: its number, times and images, null for a
    /// stream it does not carry (Python: FramePacket). The images are zero-copy views of
    /// the native frame: valid until this packet is disposed.</summary>
    public sealed unsafe partial class FramePacket : IDisposable
    {
        private readonly FrameRef _f;
        private readonly depz_frame_info_t _i;

        internal FramePacket(depz_frame_handle h)
        {
            _f = new FrameRef(h);
            depz_frame_info_t i;
            i.struct_size = (uint)sizeof(depz_frame_info_t);
            Status.Check(NativeMethods.depz_frame_info(h, &i));
            _i = i;
            Timing = FrameTiming.Of(h);
        }

        internal static ImageView? ImageOf(FrameRef f, ImageKind kind, bool owns = false)
        {
            depz_image_t img;
            img.struct_size = (uint)sizeof(depz_image_t);
            var st = NativeMethods.depz_frame_image(f.Handle, (int)kind, &img);
            if (st == NativeMethods.DEPZ_E_UNAVAILABLE) return null;   // the frame does not carry it
            Status.Check(st);
            return new ImageView(f, img, owns);
        }

        /// <summary>The pipeline's counter.</summary>
        public long FrameNumber => _i.frame_number;

        /// <summary>Source-local time, µs.</summary>
        public long PtsUs => _i.pts_us;

        /// <summary>Index in a recording; null live.</summary>
        public long? SourceFrameIdx => _i.source_frame_index < 0 ? (long?)null : _i.source_frame_index;

        /// <summary>When its rows were exposed.</summary>
        public FrameTiming? Timing { get; }

        /// <summary>The pinhole intrinsics of this frame's images (the rectified eyes, disparity,
        /// depth: the canvas they were rectified onto), pixels (Python: FramePacket.intrinsics);
        /// null for a source without a calibration.</summary>
        public Intrinsics? Intrinsics => _i.has_intrinsics != 0
            ? new Intrinsics(_i.intrinsics_fx, _i.intrinsics_fy, _i.intrinsics_cx, _i.intrinsics_cy) : null;

        /// <summary>An image of this frame by kind; null when it does not carry it.</summary>
        public ImageView? Image(ImageKind kind) => ImageOf(_f, kind);

        /// <summary>The raw left eye, BGR8.</summary>
        public ImageView? Left => Image(ImageKind.Left);
        /// <summary>The raw right eye, BGR8.</summary>
        public ImageView? Right => Image(ImageKind.Right);
        /// <summary>The rectified left eye on the canvas, BGR8.</summary>
        public ImageView? RectifiedLeft => Image(ImageKind.RectifiedLeft);
        /// <summary>The rectified right eye on the canvas, BGR8.</summary>
        public ImageView? RectifiedRight => Image(ImageKind.RectifiedRight);
        /// <summary>Disparity, canvas pixels, F32.</summary>
        public ImageView? Disparity => Image(ImageKind.Disparity);
        /// <summary>Depth, metres, F32; 0 = none.</summary>
        public ImageView? Depth => Image(ImageKind.Depth);
        /// <summary>Point cloud, metres, XYZ F32.</summary>
        public ImageView? PointCloud => Image(ImageKind.PointCloud);

        /// <summary>The region the model ran on (fractions of the rectified frame); null: the whole frame.</summary>
        public (double X, double Y, double W, double H)? Roi =>
            _i.has_roi != 0 ? (_i.roi_x, _i.roi_y, _i.roi_w, _i.roi_h) : ((double X, double Y, double W, double H)?)null;

        /// <summary>The pipeline's disparity offset.</summary>
        public int RightShiftPx => _i.right_shift_px;

        /// <summary>A photo-mode snapshot.</summary>
        public bool IsSnapshot => _i.is_snapshot != 0;

        /// <summary>The eye depth and the point cloud are in.</summary>
        public Eye Eye => _i.eye == NativeMethods.DEPZ_EYE_RIGHT ? Eye.Right : Eye.Left;

        /// <summary>The rectified picture Depth and the point cloud line up with, the one to show next
        /// to them: RectifiedRight when Eye is Right, else RectifiedLeft (Python: rectified_eye).</summary>
        public ImageView? RectifiedEye => Eye == Eye.Right ? RectifiedRight : RectifiedLeft;

        /// <summary>Releases the frame's native reference (the images' Spans end with it).</summary>
        public void Dispose() => _f.Dispose();
    }

    /// <summary>A region of the rectified frame, fractions (Python: InferenceRoi).</summary>
    public sealed record InferenceRoi(double X, double Y, double W, double H)
    {
        /// <summary>The whole-frame width at the model's scale, px (0: not known).</summary>
        public int FrameWidth { get; init; }

        /// <summary>The region in pixels of a frame of this size: (x, y, w, h).</summary>
        public (int X, int Y, int W, int H) PixelRect(int width, int height) =>
            ((int)Math.Round(X * width), (int)Math.Round(Y * height), (int)Math.Round(W * width), (int)Math.Round(H * height));
    }
}
