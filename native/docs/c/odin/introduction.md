<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from the SDK's camera catalog. Do not edit. -->
# DEPZ Odin — introduction

The DEPZ Odin is a mono camera: one eye, 1920×1080 per eye on the sensor (the size its calibration is for). The catalog has 10 models of it: lenses fisheye, regular, ultra fisheye, ultra wide, wide. Its default capture mode is `1280x720@30/MJPG`.

A camera's serial names its model: the serial prefix below plus exactly 8 characters `A-Z 0-9`. The SDK reads the model from it and refuses a camera without a valid serial.

| Serial prefix | Model | Lens | Baseline | USB product id |
|---|---|---|---|---|
| `PF` | Odin Ultra Fisheye Lens Module | ultra fisheye | — | `e067` |
| `PN` | Odin Regular Lens Module | regular | — | `e064` |
| `PR` | Odin Wide Lens Module | wide | — | `e063` |
| `PU` | Odin Fisheye Lens Module | fisheye | — | `e066` |
| `PW` | Odin Ultra Wide Lens Module | ultra wide | — | `e065` |
| `QF` | Odin Ultra Fisheye Lens Enclosed | ultra fisheye | — | `e062` |
| `QN` | Odin Regular Lens Enclosed | regular | — | `e05f` |
| `QR` | Odin Wide Lens Enclosed | wide | — | `e05e` |
| `QU` | Odin Fisheye Lens Enclosed | fisheye | — | `e061` |
| `QW` | Odin Ultra Wide Lens Enclosed | ultra wide | — | `e060` |

## In the C SDK

A program tells this family by the `camera_family` field of `depz_camera_info_t`: `"odin"`. Everything else is the same camera API for every family: the [guide](guide.md) lists this family's capture modes and controls, the [API page](api.md) the calls that read them.
