<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from the SDK's camera catalog. Do not edit. -->
# DEPZ Odin Mini — guide

## Capture modes

The modes the SDK offers (each the sensor's whole picture, at one scale), by the slug a program, a recording and the viewer name them by. Raw frame: what the camera sends; eye: one eye.

| Mode | Raw frame | Eye | fps | Format | Geometry | Default |
|---|---|---|---|---|---|---|
| `1920x1080@30/MJPG` | 1920×1080 | 1920×1080 | 30 | MJPG | native |  |
| `1280x720@30/MJPG` | 1280×720 | 1280×720 | 30 | MJPG | scale | yes |
| `1920x1080@5/YUYV` | 1920×1080 | 1920×1080 | 5 | YUYV | native |  |
| `1280x720@10/YUYV` | 1280×720 | 1280×720 | 10 | YUYV | scale |  |

DEPZ's firmware has only these modes. The camera module's factory firmware had 14 more, which the SDK does not offer (a crop of the sensor's picture, or squeezed unevenly): asking for one, or opening a recording made in one, is refused with the error `mode_not_offered`.

## Controls

| Control | Type | On Windows |
|---|---|---|
| `auto_exposure` | enum | yes |
| `exposure` | int | yes |
| `gain` | int | yes |
| `brightness` | int | yes |
| `contrast` | int | yes |
| `saturation` | int | yes |
| `hue` | int | yes |
| `gamma` | int | yes |
| `sharpness` | int | yes |
| `white_balance_auto` | bool | yes |
| `white_balance` | int | yes |
| `power_line_frequency` | enum | no |
| `backlight_compensation` | int | yes |

## Calibration

The camera stores its calibration for the sensor's 1920×1080 picture per eye; the SDK maps it onto the chosen mode (f' = f / s, c' = (c + 0.5) / s − 0.5).

One eye: depth comes from a monocular depth model; the stereo models need two eyes.

## In Python

The modes of this family, without a camera attached:

```python
from depz_camera_sdk import camera_family_modes

for m in camera_family_modes("odin_mini"):
    print(m.width, m.height, m.fps, m.fourcc, "stereo" if m.stereo else "mono",
          "default" if m.is_default else "")
```

A camera's own modes and controls, and the calls that read them: [API page](api.md).
