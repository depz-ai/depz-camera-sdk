/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/base/cameras.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz): Cameras: identity is the serial.
 * A part of depz/depz.h, which includes the parts in order: include
 * <depz/depz.h>, not this file. */
#ifndef DEPZ_DEPZ_H
#error "include <depz/depz.h>, not its parts"
#endif /* a part of depz/depz.h */
/* ==== Cameras: identity is the serial ===================================== */

typedef int32_t depz_camera_state;
enum {
  DEPZ_CAMERA_USABLE = 0,        /* the SDK opens it */
  DEPZ_CAMERA_NEEDS_UPDATE = 1,  /* old firmware (legacy_camera): usable after an update */
  DEPZ_CAMERA_UNUSABLE = 2,      /* no update helps; code says why */
  DEPZ_CAMERA_BUSY = 3           /* another program writes it now (its write lock is held; code
                                  * camera_busy): nothing of it was read; look again later */
};

/* A camera's serial and name fields (here, in depz_attached_camera_t,
 * depz_camera_info_t and depz_source_info_t) hold the longest value the
 * contract allows, with the NUL: a name is a USB string, at most 126 UTF-16
 * units (a name with a packed calibration word uses non-ASCII letters: up to 3
 * UTF-8 bytes each), so name[384]; a serial is a serial word of at most 32
 * characters, or a name's word "<serial>-<F>-<N>-<V>-<crc>", so serial[64]. A
 * value that does not fit is never cut: the call that would write it fails
 * with DEPZ_E_INVALID_DATA (details: the field, its size and the value's). */

/* One attached camera and what it can be used for. Python: CameraStatus. */
typedef struct {
  uint32_t struct_size;
  char serial[64];               /* "" for a unit that shows none */
  char name[384];                /* "DEPZ Varius"; "" when it names none */
  depz_camera_state state;
  depz_status code;              /* DEPZ_OK for a usable camera, else why not */
} depz_camera_status_t;

/* A resolved camera: identity, capture modes, calibration. A value: holds no
 * device open. Python: CameraInfo (formerly DepzCameraInfo). */
typedef struct depz_camera depz_camera;

/* What depz_scan_cameras found: a snapshot. */
typedef struct depz_camera_list depz_camera_list;

/* How depz_scan_cameras_with_options / depz_find_camera_with_options read
 * each camera. Python: scan_cameras(web=...), find_camera(serial, web=...). */
typedef struct {
  uint32_t struct_size;
  int32_t web;  /* 1 (default): the web when the configuration allows
                   (calibration_web); 0: no network at all for this call, the
                   calibration from the camera alone */
} depz_scan_options_t;

static inline void depz_scan_options_init(depz_scan_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
  o->web = 1;
}

/* Every attached DEPZ camera, in the order the system lists them. Reads each
 * camera (name, flash; the web when the configuration allows). _with_options:
 * the same with depz_scan_options_t (NULL: the defaults, as depz_scan_cameras). */
DEPZ_API depz_status depz_scan_cameras(depz_context *ctx, depz_camera_list **out);
DEPZ_API depz_status depz_scan_cameras_with_options(depz_context *ctx, const depz_scan_options_t *options,
                                                    depz_camera_list **out);
DEPZ_API depz_status depz_camera_list_count(const depz_camera_list *l, size_t *n);
DEPZ_API depz_status depz_camera_list_status(const depz_camera_list *l, size_t i,
                                             depz_camera_status_t *out);
/* The resolved camera of entry i; the code of the entry when it is not usable. */
DEPZ_API depz_status depz_camera_list_camera(const depz_camera_list *l, size_t i, depz_camera **out);
DEPZ_API void depz_camera_list_release(depz_camera_list *l);

/* The attached DEPZ cameras as the system lists them, found WITHOUT opening or
 * reading any (no flash, no web): enumeration and USB descriptors alone. Whether
 * the SDK can use one is depz_scan_cameras's answer. Python:
 * system_info(list_cameras=True).cameras (AttachedCamera). A system the library
 * cannot list yet gives an empty list. */
typedef struct {
  uint32_t struct_size;
  char name[384];                /* as its USB descriptor gives it ("DEPZ Minima"); "" none */
  char serial[64];               /* as its USB descriptor gives it; "" none */
  char device[384];              /* the system's name of its capture device, for people
                                    (Linux /dev/videoN; Windows the DirectShow name;
                                    macOS the AVFoundation index) */
  char os_id[416];               /* the system's id of it (Linux /dev/videoN; Windows
                                    "<index>\x1f<n-th of the name>\x1f<name>"; macOS
                                    "<index>:none") */
  int32_t accessible;            /* Linux: this user may open it (1) or not (0);
                                    -1 where the system does not tell without opening */
} depz_attached_camera_t;
typedef struct depz_attached_list depz_attached_list;
DEPZ_API depz_status depz_list_cameras(depz_context *ctx, depz_attached_list **out);
DEPZ_API depz_status depz_attached_list_count(const depz_attached_list *l, size_t *n);
DEPZ_API depz_status depz_attached_list_at(const depz_attached_list *l, size_t i,
                                           depz_attached_camera_t *out);
DEPZ_API void depz_attached_list_release(depz_attached_list *l);

/* The attached camera with this serial (letter case ignored), freshly
 * resolved; NULL: the first usable one. Not found: DEPZ_E_CAMERA_NOT_FOUND
 * (never a NULL handle with DEPZ_OK). _with_options: the same with
 * depz_scan_options_t (NULL: the defaults, as depz_find_camera). */
DEPZ_API depz_status depz_find_camera(depz_context *ctx, const char *serial, depz_camera **out);
DEPZ_API depz_status depz_find_camera_with_options(depz_context *ctx, const char *serial,
                                                   const depz_scan_options_t *options, depz_camera **out);

/* The camera behind a usbfs descriptor the program opened (Android: the fd of a
 * UsbDeviceConnection, UsbDeviceConnection.getFileDescriptor(); Linux:
 * open("/dev/bus/usb/BBB/DDD", O_RDWR)), freshly resolved as depz_find_camera
 * resolves one. The library works on a duplicate of usb_fd (F_DUPFD_CLOEXEC):
 * the caller may close its own at once. The camera's sources and controls reach
 * it through that duplicate, with the SDK's own UVC code (no uvcvideo, no V4L2),
 * for as long as the camera or anything opened on it lives. READ ONLY: nothing
 * is written into the camera (no stored correction: its sources keep none).
 * usb_fd < 0, not an open descriptor, or not a usbfs node:
 * DEPZ_E_INVALID_ARGUMENT (details: usb_fd); a USB device that is not a DEPZ
 * camera: DEPZ_E_UNRECOGNISED_CAMERA; another system than Linux / Android:
 * DEPZ_E_UNSUPPORTED_PLATFORM. options: as depz_find_camera_with_options (NULL:
 * the defaults). Python: find_camera(usb_fd=...). */
DEPZ_API depz_status depz_camera_from_usb_fd(depz_context *ctx, int32_t usb_fd, const depz_scan_options_t *options,
                                             depz_camera **out);

DEPZ_API void depz_camera_release(depz_camera *c);

/* Where a camera's calibration was read from. Python: CalibrationSource (its value:
 * "name", "flash", "web"). */
typedef int32_t depz_calibration_source;
enum {
  DEPZ_CALIBRATION_SOURCE_NONE = 0,   /* not known (Python None) */
  DEPZ_CALIBRATION_SOURCE_NAME = 1,   /* the word in the camera's USB name (schemes 5 and 8) */
  DEPZ_CALIBRATION_SOURCE_FLASH = 2,  /* the camera's flash record (schemes 51, 81, 30, ...) */
  DEPZ_CALIBRATION_SOURCE_WEB = 3     /* the web copy, by serial and calibration number */
};

typedef struct {
  uint32_t struct_size;
  char serial[64];
  char name[384];
  char camera_family[16];        /* "varius", "minima", "clarity", "odin", "odin_mini" */
  int32_t eye_rotation_deg;      /* 0, 90, -90 (a Varius V) */
  int32_t is_stereo;
  /* appended: the camera's stored calibration (Python: CameraInfo.firmware,
   * calibration_number, calibration_scheme, calibration_crc, calibration_source).
   * Not known (a build without the calibration part; the reference's camera record
   * that came from a recording): has_* 0, calibration_crc "", calibration_source
   * DEPZ_CALIBRATION_SOURCE_NONE. */
  int32_t has_firmware;
  int32_t firmware;              /* F of the name's "<serial>-<F>-<N>-<V>" */
  int32_t has_calibration_number;
  int32_t calibration_number;    /* N: 1 the factory's, then counting up */
  int32_t has_calibration_scheme;
  int32_t calibration_scheme;    /* V: 5, 8, 51, 81, ... */
  char calibration_crc[8];       /* 4 hexadecimal digits in lower case, as read (Python
                                    keeps the text as the codec gives it); "" none */
  int32_t calibration_source;    /* depz_calibration_source */
} depz_camera_info_t;
DEPZ_API depz_status depz_camera_info(const depz_camera *c, depz_camera_info_t *out);

/* One capture mode the SDK offers. Python: CaptureMode (its geometry:
 * ModeGeometry; the eye's pixel (x, y) shows the sensor's point
 * (crop_x + (x + 0.5) * scale_x - 0.5, crop_y + (y + 0.5) * scale_y - 0.5)). */
typedef struct {
  uint32_t struct_size;
  char slug[48];                 /* "640x360@30/MJPG/stereo": a stable key */
  int32_t width, height;         /* the raw frame (side by side for stereo) */
  int32_t eye_width, eye_height;
  double fps;                    /* the rate asked for, not the rate delivered */
  char fourcc[8];                /* "MJPG", "YUYV" */
  int32_t stereo;
  int32_t is_default;
  /* appended (N8a2): the mode's geometry on the sensor's picture */
  double scale_x, scale_y;       /* sensor pixels per frame pixel */
  double crop_x, crop_y;         /* the part shown, in sensor pixels (0, 0: from the corner) */
  char eye[8];                   /* a single-eye mode of a two-eye camera: "left", "right"; "" otherwise */
  char kind[24];                 /* "native", "scale"; a removed mode's "anisotropic", "crop", "crop_anisotropic" */
} depz_mode_t;
DEPZ_API depz_status depz_camera_mode_count(const depz_camera *c, size_t *n);
DEPZ_API depz_status depz_camera_mode_at(const depz_camera *c, size_t i, depz_mode_t *out);

/* A camera family's offered capture modes, without a camera (Python:
 * spec_by_camera_family(f).modes). camera_family: "varius", "minima",
 * "clarity", "odin", "odin_mini"; another has none (n = 0), as the family
 * controls (depz_camera_family_controls_count). */
DEPZ_API depz_status depz_camera_family_modes_count(const char *camera_family, size_t *n);
DEPZ_API depz_status depz_camera_family_mode_at(const char *camera_family, size_t i, depz_mode_t *out);
/* A camera family's mode by its slug (Python: CameraSpec.get_mode): DEPZ_OK for
 * an offered one; DEPZ_E_MODE_NOT_OFFERED for one the firmware advertises that
 * the SDK does not offer (a crop of the sensor's picture, or squeezed
 * unevenly: the reference's message and details, *out filled with it all the
 * same); DEPZ_E_NOT_FOUND for a slug the family has no mode of, or a family
 * there is none of. */
DEPZ_API depz_status depz_camera_family_mode(const char *camera_family, const char *slug, depz_mode_t *out);

