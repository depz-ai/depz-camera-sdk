<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from the SDK's camera catalog. Do not edit. -->
# DEPZ Varius — introduction

The DEPZ Varius is a stereo camera: two eyes side by side in one frame, 1280×720 per eye on the sensor (the size its calibration is for). The catalog has 56 models of it: lenses narrow, regular, wide, ultra wide, fisheye, ultra fisheye, panoptic; baselines 2 cm, 4.5 cm, 10.5 cm, 15 cm. Its default capture mode is `640x360@30/MJPG/stereo`.

A camera's serial names its model: the serial prefix below plus exactly 8 characters `A-Z 0-9`. The SDK reads the model from it and refuses a camera without a valid serial.

| Serial prefix | Model | Lens | Baseline | USB product id |
|---|---|---|---|---|
| `MP` | Varius Ultra Short Baseline Narrow Lenses Module | narrow | 2 cm | `e05a` |
| `VP` | Varius Ultra Short Baseline Narrow Lenses Enclosed | narrow | 2 cm | `e056` |
| `GP` | Varius Short Baseline Narrow Lenses Module | narrow | 4.5 cm | `e05b` |
| `SP` | Varius Short Baseline Narrow Lenses Enclosed | narrow | 4.5 cm | `e057` |
| `JP` | Varius Regular Baseline Narrow Lenses Module | narrow | 10.5 cm | `e05c` |
| `RP` | Varius Regular Baseline Narrow Lenses Enclosed | narrow | 10.5 cm | `e058` |
| `LP` | Varius Long Baseline Narrow Lenses Enclosed | narrow | 15 cm | `e059` |
| `ZP` | Varius Long Baseline Narrow Lenses Module | narrow | 15 cm | `e05d` |
| `MN` | Varius Ultra Short Baseline Regular Lenses Module | regular | 2 cm | `e041` |
| `VN` | Varius Ultra Short Baseline Regular Lenses Enclosed | regular | 2 cm | `e016` |
| `KN` | Varius Short Baseline Regular Lenses Module | regular | 4.5 cm | `e048` |
| `SN` | Varius Short Baseline Regular Lenses Enclosed | regular | 4.5 cm | `e01e` |
| `GN` | Varius Regular Baseline Regular Lenses Module | regular | 10.5 cm | `e03a` |
| `RN` | Varius Regular Baseline Regular Lenses Enclosed | regular | 10.5 cm | `e026` |
| `HN` | Varius Long Baseline Regular Lenses Module | regular | 15 cm | `e04f` |
| `LN` | Varius Long Baseline Regular Lenses Enclosed | regular | 15 cm | `e02e` |
| `MR` | Varius Ultra Short Baseline Wide Lenses Module | wide | 2 cm | `e037` |
| `VR` | Varius Ultra Short Baseline Wide Lenses Enclosed | wide | 2 cm | `e017` |
| `KR` | Varius Short Baseline Wide Lenses Module | wide | 4.5 cm | `e038` |
| `SR` | Varius Short Baseline Wide Lenses Enclosed | wide | 4.5 cm | `e01f` |
| `GR` | Varius Regular Baseline Wide Lenses Module | wide | 10.5 cm | `e036` |
| `RR` | Varius Regular Baseline Wide Lenses Enclosed | wide | 10.5 cm | `e027` |
| `HR` | Varius Long Baseline Wide Lenses Module | wide | 15 cm | `e039` |
| `LR` | Varius Long Baseline Wide Lenses Enclosed | wide | 15 cm | `e02f` |
| `MW` | Varius Ultra Short Baseline Ultra Wide Lenses Module | ultra wide | 2 cm | `e042` |
| `VW` | Varius Ultra Short Baseline Ultra Wide Lenses Enclosed | ultra wide | 2 cm | `e018` |
| `KW` | Varius Short Baseline Ultra Wide Lenses Module | ultra wide | 4.5 cm | `e049` |
| `SW` | Varius Short Baseline Ultra Wide Lenses Enclosed | ultra wide | 4.5 cm | `e020` |
| `GW` | Varius Regular Baseline Ultra Wide Lenses Module | ultra wide | 10.5 cm | `e03b` |
| `RW` | Varius Regular Baseline Ultra Wide Lenses Enclosed | ultra wide | 10.5 cm | `e028` |
| `HW` | Varius Long Baseline Ultra Wide Lenses Module | ultra wide | 15 cm | `e050` |
| `LW` | Varius Long Baseline Ultra Wide Lenses Enclosed | ultra wide | 15 cm | `e030` |
| `MU` | Varius Ultra Short Baseline Fisheye Lenses Module | fisheye | 2 cm | `e043` |
| `VU` | Varius Ultra Short Baseline Fisheye Lenses Enclosed | fisheye | 2 cm | `e019` |
| `KU` | Varius Short Baseline Fisheye Lenses Module | fisheye | 4.5 cm | `e04a` |
| `SU` | Varius Short Baseline Fisheye Lenses Enclosed | fisheye | 4.5 cm | `e021` |
| `GU` | Varius Regular Baseline Fisheye Lenses Module | fisheye | 10.5 cm | `e03c` |
| `RU` | Varius Regular Baseline Fisheye Lenses Enclosed | fisheye | 10.5 cm | `e029` |
| `HU` | Varius Long Baseline Fisheye Lenses Module | fisheye | 15 cm | `e051` |
| `LU` | Varius Long Baseline Fisheye Lenses Enclosed | fisheye | 15 cm | `e031` |
| `MF` | Varius Ultra Short Baseline Ultra Fisheye Lenses Module | ultra fisheye | 2 cm | `e044` |
| `VF` | Varius Ultra Short Baseline Ultra Fisheye Lenses Enclosed | ultra fisheye | 2 cm | `e01a` |
| `KF` | Varius Short Baseline Ultra Fisheye Lenses Module | ultra fisheye | 4.5 cm | `e04b` |
| `SF` | Varius Short Baseline Ultra Fisheye Lenses Enclosed | ultra fisheye | 4.5 cm | `e022` |
| `GF` | Varius Regular Baseline Ultra Fisheye Lenses Module | ultra fisheye | 10.5 cm | `e03d` |
| `RF` | Varius Regular Baseline Ultra Fisheye Lenses Enclosed | ultra fisheye | 10.5 cm | `e02a` |
| `HF` | Varius Long Baseline Ultra Fisheye Lenses Module | ultra fisheye | 15 cm | `e052` |
| `LF` | Varius Long Baseline Ultra Fisheye Lenses Enclosed | ultra fisheye | 15 cm | `e032` |
| `MX` | Varius Ultra Short Baseline Panoptic Lenses Module | panoptic | 2 cm | `e046` |
| `VX` | Varius Ultra Short Baseline Panoptic Lenses Enclosed | panoptic | 2 cm | `e01c` |
| `KX` | Varius Short Baseline Panoptic Lenses Module | panoptic | 4.5 cm | `e04d` |
| `SX` | Varius Short Baseline Panoptic Lenses Enclosed | panoptic | 4.5 cm | `e024` |
| `GX` | Varius Regular Baseline Panoptic Lenses Module | panoptic | 10.5 cm | `e03f` |
| `RX` | Varius Regular Baseline Panoptic Lenses Enclosed | panoptic | 10.5 cm | `e02c` |
| `HX` | Varius Long Baseline Panoptic Lenses Module | panoptic | 15 cm | `e054` |
| `LX` | Varius Long Baseline Panoptic Lenses Enclosed | panoptic | 15 cm | `e034` |

## In the C SDK

A program tells this family by the `camera_family` field of `depz_camera_info_t`: `"varius"`. Everything else is the same camera API for every family: the [guide](guide.md) lists this family's capture modes and controls, the [API page](api.md) the calls that read them.
