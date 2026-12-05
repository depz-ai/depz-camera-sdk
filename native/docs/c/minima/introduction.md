<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from the SDK's camera catalog. Do not edit. -->
# DEPZ Minima — introduction

The DEPZ Minima is a stereo camera: two eyes side by side in one frame, 1280×720 per eye on the sensor (the size its calibration is for). The catalog has 12 models of it: lenses fisheye, regular, ultra wide, wide; baselines 6 cm. Its default capture mode is `640x360@30/MJPG/stereo`.

A camera's serial names its model: the serial prefix below plus exactly 8 characters `A-Z 0-9`. The SDK reads the model from it and refuses a camera without a valid serial.

| Serial prefix | Model | Lens | Baseline | USB product id |
|---|---|---|---|---|
| `AF` | Minima Fisheye Lenses Enclosed | fisheye | 6 cm | `e00d` |
| `AN` | Minima Regular Lenses Enclosed | regular | 6 cm | `e00b` |
| `AR` | Minima Wide Lenses Enclosed | wide | 6 cm | `e00a` |
| `AW` | Minima Ultra Wide Lenses Enclosed | ultra wide | 6 cm | `e00c` |
| `BF` | Minima Fisheye Lenses Module No Mount | fisheye | 6 cm | `e011` |
| `BN` | Minima Regular Lenses Module No Mount | regular | 6 cm | `e00f` |
| `BR` | Minima Wide Lenses Module No Mount | wide | 6 cm | `e00e` |
| `BW` | Minima Ultra Wide Lenses Module No Mount | ultra wide | 6 cm | `e010` |
| `DF` | Minima Fisheye Lenses Module Side Mounts | fisheye | 6 cm | `e015` |
| `DN` | Minima Regular Lenses Module Side Mounts | regular | 6 cm | `e013` |
| `DR` | Minima Wide Lenses Module Side Mounts | wide | 6 cm | `e012` |
| `DW` | Minima Ultra Wide Lenses Module Side Mounts | ultra wide | 6 cm | `e014` |

## In the C SDK

A program tells this family by the `camera_family` field of `depz_camera_info_t`: `"minima"`. Everything else is the same camera API for every family: the [guide](guide.md) lists this family's capture modes and controls, the [API page](api.md) the calls that read them.
