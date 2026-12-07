<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from the SDK's camera catalog. Do not edit. -->
# DEPZ Varius V — introduction

The DEPZ Varius V is a stereo camera: two eyes side by side in one frame, 1280×720 per eye on the sensor (the size its calibration is for). The catalog has 16 models of it: lenses panoptic, ultra fisheye; baselines 2 cm, 4.5 cm, 10.5 cm, 15 cm. Its default capture mode is `640x360@30/MJPG/stereo`.

A DEPZ Varius V is a Varius with its sensors mounted turned (-90°; firmware image `varius_v`). The SDK turns each eye back right after decoding, so a program gets upright eyes whose width and height are the mode's swapped; its calibration is for the turned eyes. Its family is the same: every mode, control and call of the [Varius](../varius/introduction.md) applies.

A camera's serial names its model: the serial prefix below plus exactly 8 characters `A-Z 0-9`. The SDK reads the model from it and refuses a camera without a valid serial.

| Serial prefix | Model | Lens | Baseline | USB product id |
|---|---|---|---|---|
| `GV` | Varius Regular Baseline Ultra Fisheye V Lenses Module | ultra fisheye | 10.5 cm | `e03e` |
| `GY` | Varius Regular Baseline Panoptic V Lenses Module | panoptic | 10.5 cm | `e040` |
| `HV` | Varius Long Baseline Ultra Fisheye V Lenses Module | ultra fisheye | 15 cm | `e053` |
| `HY` | Varius Long Baseline Panoptic V Lenses Module | panoptic | 15 cm | `e055` |
| `KV` | Varius Short Baseline Ultra Fisheye V Lenses Module | ultra fisheye | 4.5 cm | `e04c` |
| `KY` | Varius Short Baseline Panoptic V Lenses Module | panoptic | 4.5 cm | `e04e` |
| `LV` | Varius Long Baseline Ultra Fisheye V Lenses Enclosed | ultra fisheye | 15 cm | `e033` |
| `LY` | Varius Long Baseline Panoptic V Lenses Enclosed | panoptic | 15 cm | `e035` |
| `MV` | Varius Ultra Short Baseline Ultra Fisheye V Lenses Module | ultra fisheye | 2 cm | `e045` |
| `MY` | Varius Ultra Short Baseline Panoptic V Lenses Module | panoptic | 2 cm | `e047` |
| `RV` | Varius Regular Baseline Ultra Fisheye V Lenses Enclosed | ultra fisheye | 10.5 cm | `e02b` |
| `RY` | Varius Regular Baseline Panoptic V Lenses Enclosed | panoptic | 10.5 cm | `e02d` |
| `SV` | Varius Short Baseline Ultra Fisheye V Lenses Enclosed | ultra fisheye | 4.5 cm | `e023` |
| `SY` | Varius Short Baseline Panoptic V Lenses Enclosed | panoptic | 4.5 cm | `e025` |
| `VV` | Varius Ultra Short Baseline Ultra Fisheye V Lenses Enclosed | ultra fisheye | 2 cm | `e01b` |
| `VY` | Varius Ultra Short Baseline Panoptic V Lenses Enclosed | panoptic | 2 cm | `e01d` |

## In the C SDK

A program tells this family by the `camera_family` field of `depz_camera_info_t`: `"varius"`. Everything else is the same camera API for every family: the [guide](guide.md) lists this family's capture modes and controls, the [API page](api.md) the calls that read them.
