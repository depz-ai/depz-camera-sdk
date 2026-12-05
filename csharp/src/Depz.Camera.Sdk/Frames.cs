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
    public sealed unsafe class ImageView
    {
        private readonly FrameRef? _frame;
        private readonly byte* _data;

        internal ImageView(FrameRef? frame, depz_image_t img)
        {
            _frame = frame;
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

        /// <summary>All the image's bytes, rows StrideBytes apart.</summary>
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
        /// Memory (or a Span of it) is in use, even after the frame is disposed.</summary>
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
            return a;
        }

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

    /// <summary>When a frame's rows were exposed, on the host clock, ns (Python: FrameTiming).</summary>
    public sealed record FrameTiming(long ExposureStartNs, long ExposureEndNs, long MidExposureNs, long ExposureNs,
        long RowTimeNs, long TimestampUncertaintyNs, long ExposureUncertaintyNs, string ClockDomain, string TimeSource,
        long? UtcOffsetNs, int Rows)
    {
        /// <summary>Row y's exposure: from ExposureStartNs + y * RowTimeNs for ExposureNs.</summary>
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
                t.has_utc_offset != 0 ? t.utc_offset_ns : (long?)null, t.rows);
        }
    }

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
        }

        /// <summary>Source-local time of the capture library, µs.</summary>
        public long PtsUs { get; }

        /// <summary>The grab counter (1 for the first grab).</summary>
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

        /// <summary>The decoded frame (side by side for stereo); null when the frame has none.</summary>
        public ImageView? Image => FramePacket.ImageOf(_f, ImageKind.Raw);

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

    /// <summary>One frame out of the pipeline: its number, times and images, null for a
    /// stream it does not carry (Python: FramePacket). The images are zero-copy views of
    /// the native frame: valid until this packet is disposed.</summary>
    public sealed unsafe class FramePacket : IDisposable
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

        internal static ImageView? ImageOf(FrameRef f, ImageKind kind)
        {
            depz_image_t img;
            img.struct_size = (uint)sizeof(depz_image_t);
            if (NativeMethods.depz_frame_image(f.Handle, (int)kind, &img) != NativeMethods.DEPZ_OK) return null;
            return new ImageView(f, img);
        }

        /// <summary>The pipeline's counter.</summary>
        public long FrameNumber => _i.frame_number;

        /// <summary>Source-local time, µs.</summary>
        public long PtsUs => _i.pts_us;

        /// <summary>Index in a recording; null live.</summary>
        public long? SourceFrameIdx => _i.source_frame_index < 0 ? (long?)null : _i.source_frame_index;

        /// <summary>When its rows were exposed.</summary>
        public FrameTiming? Timing { get; }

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
        public InferenceRoi? Roi => _i.has_roi != 0 ? new InferenceRoi(_i.roi_x, _i.roi_y, _i.roi_w, _i.roi_h) : null;

        /// <summary>The pipeline's disparity offset.</summary>
        public int RightShiftPx => _i.right_shift_px;

        /// <summary>A photo-mode snapshot.</summary>
        public bool IsSnapshot => _i.is_snapshot != 0;

        /// <summary>The eye depth and the point cloud are in.</summary>
        public Eye Eye => _i.eye == NativeMethods.DEPZ_EYE_RIGHT ? Eye.Right : Eye.Left;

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
