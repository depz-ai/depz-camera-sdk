/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/base/frames.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz): Frames: pulled, reference counted.
 * A part of depz/depz.h, which includes the parts in order: include
 * <depz/depz.h>, not this file. */
#ifndef DEPZ_DEPZ_H
#error "include <depz/depz.h>, not its parts"
#endif /* a part of depz/depz.h */
/* ==== Frames: pulled, reference counted ==================================== */

typedef struct depz_frame depz_frame;

typedef int32_t depz_pixel_format;
enum {
  DEPZ_PIX_BGR8 = 1,             /* 3 x uint8 */
  DEPZ_PIX_F32 = 2,              /* 1 x float32 */
  DEPZ_PIX_XYZ_F32 = 3           /* 3 x float32 */
};

/* The images of a frame. */
typedef int32_t depz_image_kind;
enum {
  DEPZ_IMAGE_RAW = 1,            /* a grabbed frame decoded (side by side for stereo) */
  DEPZ_IMAGE_LEFT = 2,           /* raw left eye, BGR8 */
  DEPZ_IMAGE_RIGHT = 3,          /* raw right eye, BGR8 */
  DEPZ_IMAGE_RECTIFIED_LEFT = 4, /* rectified on the model's canvas, BGR8 */
  DEPZ_IMAGE_RECTIFIED_RIGHT = 5,
  DEPZ_IMAGE_DISPARITY = 6,      /* canvas pixels, F32; valid above 0.1 px */
  DEPZ_IMAGE_DEPTH = 7,          /* metres, F32; 0 = no depth */
  DEPZ_IMAGE_POINT_CLOUD = 8,    /* metres, XYZ_F32, rectified frame of frame_info.eye */
  /* Inside a stage's process only (Python: StageFrame.left / right): the whole
   * canvas the stage reads, BGR8, the pipeline's own buffer (no copy; the same
   * buffer frame after frame until the canvas is built again), its pixels valid
   * until process returns: the pipeline rectifies the next frames into it. Its
   * memory stays allocated while a reference of the frame is held
   * (depz_frame_retain), so a pointer kept past process never dangles. Absent
   * elsewhere (unavailable); depz_frame_put_image of these kinds is refused
   * (DEPZ_E_INVALID_ARGUMENT). */
  DEPZ_IMAGE_CANVAS_LEFT = 9,
  DEPZ_IMAGE_CANVAS_RIGHT = 10
};

/* An image of a frame. data belongs to the frame and is valid until the
 * frame's last reference is released. The library never writes it again. */
typedef struct {
  uint32_t struct_size;
  const void *data;
  int32_t width, height;
  int32_t stride_bytes;
  depz_pixel_format format;
} depz_image_t;

typedef int32_t depz_eye;
enum { DEPZ_EYE_DEFAULT = 0, DEPZ_EYE_LEFT = 1, DEPZ_EYE_RIGHT = 2 };


typedef struct {
  uint32_t struct_size;
  int64_t frame_number;          /* the pipeline's counter (0 for a grabbed frame) */
  int64_t pts_us;                /* source-local time of the capture library */
  int64_t source_frame_index;    /* index in a recording; -1 live */
  int64_t sequence;              /* a grabbed frame's grab counter (1 for the first grab, never reset);
                                  * -1 in a pipeline frame */
  depz_eye eye;                  /* the eye depth and point cloud are in */
  int32_t right_shift_px;        /* the pipeline's disparity offset */
  int32_t is_snapshot;
  int32_t has_roi;
  double roi_x, roi_y, roi_w, roi_h;  /* fractions of the rectified frame, when has_roi */
  /* The pinhole intrinsics of this frame's images (the rectified eyes, disparity,
   * depth and point cloud; the canvas it was rectified onto: it can change while the
   * pipeline runs), in their pixels: the padding and the region of the canvas taken
   * into account; NaN for a view window (a wide-angle lens: depz_frame_view maps its
   * pixels).
   * has_intrinsics 0 for a source without a calibration. Python: FramePacket.intrinsics
   * (Intrinsics: fx, fy, cx, cy). */
  int32_t has_intrinsics;
  double intrinsics_fx, intrinsics_fy, intrinsics_cx, intrinsics_cy;
  /* Appended (struct_size): a DEPZ Odin's own record of a frame (firmware feature
   * frame-info, contracts/frame-info) this frame's exposure was taken from (a live
   * DEPZ Odin with frame records, or its recording); has_frame_record 0: the
   * exposure came from the controls (the frame_record_* fields are 0). The frame it
   * was recorded for (the stream's numbering), the camera's frame counter, the
   * exposure and the frame length in sensor lines. Python: RawFrame.frame_record
   * (CameraFrameRecord: frame, counter, exposure_lines, frame_length_lines). */
  int32_t has_frame_record;
  int64_t frame_record_frame;
  int64_t frame_record_counter;
  int64_t frame_record_exposure_lines;
  int64_t frame_record_frame_length_lines;
  /* Appended (struct_size): the raw camera-clock record the frame's timing was made
   * from: the frame's UVC payload headers summed up (Linux, a live camera with its
   * metadata node, or a recording of one); has_device_time 0: the system gave none
   * (the device_time_* fields are then 0). The driver's buffer sequence and timestamp
   * (host clock, ns), the payload headers counted, complete 0 when the metadata buffer
   * overflowed; then camera clock ticks (u32), -1 when absent: the PTS the frame's data
   * carries, the STC of the first header carrying it after another PTS, of the EOF
   * header and of the least late header (the clock sync's sample), and that header's
   * host time (ns). Python: RawFrame.device_time (UvcFrameTime: sequence, buffer_ns,
   * headers, complete, pts, first_data_stc, eof_stc, sync_stc, sync_host_ns; None for
   * -1). */
  int32_t has_device_time;
  int32_t device_time_complete;
  int64_t device_time_sequence;
  int64_t device_time_buffer_ns;
  int64_t device_time_headers;
  int64_t device_time_pts;
  int64_t device_time_first_data_stc;
  int64_t device_time_eof_stc;
  int64_t device_time_sync_stc;
  int64_t device_time_sync_host_ns;
} depz_frame_info_t;
DEPZ_API depz_status depz_frame_info(const depz_frame *f, depz_frame_info_t *out);

/* The calibration the frame was rectified with, its canvas on it (a new
 * reference: depz_calibration_release): not changed by what the pipeline does
 * after (a correction, a control, a recording's next calibration), so its
 * baseline and depz_calibration_eye_rectification describe this frame's
 * images where depz_pipeline_calibration may already be the next one. A frame
 * not rectified (a source without a calibration, a grabbed frame):
 * DEPZ_E_UNAVAILABLE. Python: FramePacket.calibration. */
DEPZ_API depz_status depz_frame_calibration(const depz_frame *f, depz_calibration **out);

typedef int32_t depz_clock_domain;
enum { DEPZ_CLOCK_LINUX_MONOTONIC = 1, DEPZ_CLOCK_WINDOWS_QPC = 2, DEPZ_CLOCK_MACOS_MACH = 3 };
typedef int32_t depz_time_source;
enum { DEPZ_TIME_DEVICE_CLOCK = 1, DEPZ_TIME_ARRIVAL = 2 };

/* When the frame's rows were exposed, on the host clock (ns). Python:
 * FrameTiming; the model and its vectors: contracts/camera-timing/. Row y of
 * the captured frame was exposed from exposure_start_ns + y * row_time_ns for
 * exposure_ns. A frame without timing (a schema 4 recording): unavailable. */
typedef struct {
  uint32_t struct_size;
  int64_t exposure_start_ns;     /* start of the first row's exposure */
  int64_t exposure_end_ns;       /* end of the last row's exposure (its readout) */
  int64_t mid_exposure_ns;       /* (start + end) / 2 */
  int64_t exposure_ns;
  int64_t row_time_ns;
  int64_t timestamp_uncertainty_ns;
  int64_t exposure_uncertainty_ns;
  depz_clock_domain clock_domain;
  depz_time_source time_source;
  int32_t has_utc_offset;
  int64_t utc_offset_ns;         /* UTC (Unix epoch ns) = host time + this, when has_utc_offset */
  int32_t rows;                  /* rows per eye of the captured frame; 0 when not known */
  /* The camera's `gain` control the frame was taken with (its value, not a factor), when it is
   * certain: written by this program in manual exposure or by the SDK's automatic exposure, and in
   * force for this frame. has_gain 0: not known (the camera's own automatic runs, the value was
   * only read back, or the frame lies around a change of it). */
  int32_t has_gain;
  double gain;
} depz_frame_timing_t;
DEPZ_API depz_status depz_frame_timing(const depz_frame *f, depz_frame_timing_t *out);

/* The image of this kind; a stream the frame does not carry: unavailable. */
DEPZ_API depz_status depz_frame_image(const depz_frame *f, depz_image_kind kind, depz_image_t *out);

/* A grabbed frame's bytes as the camera sent them (MJPEG or YUYV, by the
 * mode's fourcc); valid until the frame is released. */
DEPZ_API depz_status depz_frame_payload(const depz_frame *f, const void **data, size_t *size);

DEPZ_API depz_frame *depz_frame_retain(depz_frame *f);   /* one more reference; returns f */
DEPZ_API void depz_frame_release(depz_frame *f);          /* one reference less */

