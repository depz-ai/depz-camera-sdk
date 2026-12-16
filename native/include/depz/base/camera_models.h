/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/base/camera_models.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz): Camera models: the product catalog.
 * A part of depz/depz.h, which includes the parts in order: include
 * <depz/depz.h>, not this file. */
#ifndef DEPZ_DEPZ_H
#error "include <depz/depz.h>, not its parts"
#endif /* a part of depz/depz.h */
/* ==== Camera models: the product catalog ==================================== */

/* One camera model of the catalog (contracts/camera_models.json): what a valid
 * serial names. Data compiled into the library: no I/O, no context. Python:
 * CameraModel (former_skus: depz_camera_model_former_sku). */
typedef struct {
  uint32_t struct_size;
  char id[16];                   /* the catalog's variant id: "v_BC6C" */
  char sku[128];                 /* the sku of today */
  int32_t former_sku_count;      /* the skus it had before (depz_camera_model_former_sku) */
  char serial_prefix[8];         /* a valid serial is this prefix + exactly 8 of A-Z 0-9 */
  char camera_family[16];        /* "varius", "minima", "clarity", "odin", "odin_mini" */
  char firmware_image[16];       /* the family's image (a Varius V: "varius") */
  char usb_pid[8];               /* the model's USB product id: 4 lower-case hex digits */
  int32_t eye_rotations_deg[2];  /* the left and the right eye's turn: 0, 90, -90 (a Varius V), of
                                    sensors that send the picture as they are mounted; a firmware can
                                    turn one of them: a camera's own are depz_camera_info_t's */
  int32_t eyes_swapped;          /* 1: the left eye in the frame's right half (Ultra Short Varius V) */
  int32_t mono;                  /* 1: one eye (an Odin), 0: stereo (Python: CameraModel.mono) */
  char lens_class[16];           /* "narrow" ... "panoptic" */
  double baseline_m;             /* the nominal baseline; NaN: mono, or none in the catalog */
  char name[128];                /* the catalog's full model name: "Stereo Camera Clarity ..." */
  char short_name[96];           /* the name without kind words and version (the viewer's) */
} depz_camera_model_t;

/* The model a valid serial names (the bare serial "VRX6L1PSJ4", not the serial
 * word). A serial that is not valid: DEPZ_E_NOT_FOUND. Python:
 * camera_model_of_serial (None). */
DEPZ_API depz_status depz_camera_model_of_serial(const char *serial, depz_camera_model_t *out);
/* The model of a USB product id: 4 hexadecimal digits, any case ("E004").
 * None: DEPZ_E_NOT_FOUND. Python: depz_camera_metadata_codec.codec.camera_model_of_pid. */
DEPZ_API depz_status depz_camera_model_of_pid(const char *pid, depz_camera_model_t *out);
/* The model of a catalog sku, of today or a former one. None: DEPZ_E_NOT_FOUND.
 * Python: depz_camera_metadata_codec.codec.camera_model_of_sku. */
DEPZ_API depz_status depz_camera_model_of_sku(const char *sku, depz_camera_model_t *out);
/* Former sku i of the model with this id. Text: section 4 (buf, cap, needed).
 * An id the catalog has not: DEPZ_E_NOT_FOUND; i >= former_sku_count:
 * DEPZ_E_INVALID_ARGUMENT. */
DEPZ_API depz_status depz_camera_model_former_sku(const char *id, size_t i, char *buf, size_t cap,
                                                  size_t *needed);

