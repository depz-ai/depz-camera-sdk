<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from the SDK's camera catalog. Do not edit. -->
# DEPZ Varius V — introduction

The DEPZ Varius V is a stereo camera: two eyes side by side in one frame, 1280×720 per eye on the sensor (the size its calibration is for). The catalog has 16 models of it: lenses ultra fisheye, panoptic; baselines 2.4 cm, 4.5 cm, 10.5 cm, 15 cm. Its default capture mode is `640x360@30/MJPG/stereo`.

A DEPZ Varius V is a Varius with its sensors mounted turned (firmware image `varius`). The SDK takes each eye from its half of the frame and turns it right after decoding (the models of baseline 4.5 cm, 10.5 cm, 15 cm: each eye from its own half, the left eye turned -90°, the right +90°; the models of baseline 2.4 cm: the left eye from the right half, the right eye from the left half, the left eye turned +90°, the right -90°; a firmware that turns one sensor in the camera is taken into account by its number), so a program gets upright eyes whose width and height are the mode's swapped; its calibration is for the turned eyes. Its family is the same: every control and call of the [Varius](../varius/introduction.md) applies, and every mode but those at 90 frames per second.

A camera's serial names its model: the serial prefix below plus exactly 8 characters `A-Z 0-9`. The SDK reads the model from it and refuses a camera without a valid serial.

| Serial prefix | Model | Lens | Baseline | USB product id |
|---|---|---|---|---|
| `MV` | Varius Ultra Short Baseline Ultra Fisheye V Lenses Module | ultra fisheye | 2.4 cm | `e045` |
| `VV` | Varius Ultra Short Baseline Ultra Fisheye V Lenses Enclosed | ultra fisheye | 2.4 cm | `e01b` |
| `KV` | Varius Short Baseline Ultra Fisheye V Lenses Module | ultra fisheye | 4.5 cm | `e04c` |
| `SV` | Varius Short Baseline Ultra Fisheye V Lenses Enclosed | ultra fisheye | 4.5 cm | `e023` |
| `GV` | Varius Regular Baseline Ultra Fisheye V Lenses Module | ultra fisheye | 10.5 cm | `e03e` |
| `RV` | Varius Regular Baseline Ultra Fisheye V Lenses Enclosed | ultra fisheye | 10.5 cm | `e02b` |
| `HV` | Varius Long Baseline Ultra Fisheye V Lenses Module | ultra fisheye | 15 cm | `e053` |
| `LV` | Varius Long Baseline Ultra Fisheye V Lenses Enclosed | ultra fisheye | 15 cm | `e033` |
| `MY` | Varius Ultra Short Baseline Panoptic V Lenses Module | panoptic | 2.4 cm | `e047` |
| `VY` | Varius Ultra Short Baseline Panoptic V Lenses Enclosed | panoptic | 2.4 cm | `e01d` |
| `KY` | Varius Short Baseline Panoptic V Lenses Module | panoptic | 4.5 cm | `e04e` |
| `SY` | Varius Short Baseline Panoptic V Lenses Enclosed | panoptic | 4.5 cm | `e025` |
| `GY` | Varius Regular Baseline Panoptic V Lenses Module | panoptic | 10.5 cm | `e040` |
| `RY` | Varius Regular Baseline Panoptic V Lenses Enclosed | panoptic | 10.5 cm | `e02d` |
| `HY` | Varius Long Baseline Panoptic V Lenses Module | panoptic | 15 cm | `e055` |
| `LY` | Varius Long Baseline Panoptic V Lenses Enclosed | panoptic | 15 cm | `e035` |

## In the C SDK

A program tells this family by the `camera_family` field of `depz_camera_info_t`: `"varius"`. Everything else is the same camera API for every family: the [guide](guide.md) lists this family's capture modes and controls, the [API page](api.md) the calls that read them.
