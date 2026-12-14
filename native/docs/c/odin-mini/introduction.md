<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from the SDK's camera catalog. Do not edit. -->
# DEPZ Odin Mini — introduction

The DEPZ Odin Mini is a mono camera: one eye, 1920×1080 per eye on the sensor (the size its calibration is for). The catalog has 10 models of it: lenses regular, wide, ultra wide, fisheye, ultra fisheye. Its default capture mode is `1280x720@30/MJPG`.

A camera's serial names its model: the serial prefix below plus exactly 8 characters `A-Z 0-9`. The SDK reads the model from it and refuses a camera without a valid serial.

| Serial prefix | Model | Lens | Baseline | USB product id |
|---|---|---|---|---|
| `XN` | Odin Mini Regular Lens Enclosed | regular | — | `e069` |
| `YN` | Odin Mini Regular Lens Module | regular | — | `e06e` |
| `XR` | Odin Mini Wide Lens Enclosed | wide | — | `e068` |
| `YR` | Odin Mini Wide Lens Module | wide | — | `e06d` |
| `XW` | Odin Mini Ultra Wide Lens Enclosed | ultra wide | — | `e06a` |
| `YW` | Odin Mini Ultra Wide Lens Module | ultra wide | — | `e06f` |
| `XU` | Odin Mini Fisheye Lens Enclosed | fisheye | — | `e06b` |
| `YU` | Odin Mini Fisheye Lens Module | fisheye | — | `e070` |
| `XF` | Odin Mini Ultra Fisheye Lens Enclosed | ultra fisheye | — | `e06c` |
| `YF` | Odin Mini Ultra Fisheye Lens Module | ultra fisheye | — | `e071` |

## In the C SDK

A program tells this family by the `camera_family` field of `depz_camera_info_t`: `"odin_mini"`. Everything else is the same camera API for every family: the [guide](guide.md) lists this family's capture modes and controls, the [API page](api.md) the calls that read them.
