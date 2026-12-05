<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from the SDK's camera catalog. Do not edit. -->
# DEPZ Clarity — introduction

The DEPZ Clarity is a stereo camera: two eyes side by side in one frame, 1920×1080 per eye on the sensor (the size its calibration is for). The catalog has 10 models of it: lenses fisheye, regular, ultra fisheye, ultra wide, wide; baselines 6 cm. Its default capture mode is `1280x720@30/MJPG/stereo`.

A camera's serial names its model: the serial prefix below plus exactly 8 characters `A-Z 0-9`. The SDK reads the model from it and refuses a camera without a valid serial.

| Serial prefix | Model | Lens | Baseline | USB product id |
|---|---|---|---|---|
| `CF` | Clarity Ultra Fisheye Lenses Enclosed | ultra fisheye | 6 cm | `e004` |
| `CN` | Clarity Regular Lenses Enclosed | regular | 6 cm | `e001` |
| `CR` | Clarity Wide Lenses Enclosed | wide | 6 cm | `e000` |
| `CU` | Clarity Fisheye Lenses Enclosed | fisheye | 6 cm | `e003` |
| `CW` | Clarity Ultra Wide Lenses Enclosed | ultra wide | 6 cm | `e002` |
| `EF` | Clarity Ultra Fisheye Lenses Module | ultra fisheye | 6 cm | `e009` |
| `EN` | Clarity Regular Lenses Module | regular | 6 cm | `e006` |
| `ER` | Clarity Wide Lenses Module | wide | 6 cm | `e005` |
| `EU` | Clarity Fisheye Lenses Module | fisheye | 6 cm | `e008` |
| `EW` | Clarity Ultra Wide Lenses Module | ultra wide | 6 cm | `e007` |

## In the C SDK

A program tells this family by the `camera_family` field of `depz_camera_info_t`: `"clarity"`. Everything else is the same camera API for every family: the [guide](guide.md) lists this family's capture modes and controls, the [API page](api.md) the calls that read them.
