<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from the SDK's camera catalog. Do not edit. -->
# DEPZ Clarity — guide

## Capture modes

The modes the SDK offers (each the sensor's whole picture, at one scale), by the slug a program, a recording and the viewer name them by. Raw frame: what the camera sends (both eyes side by side); eye: one eye.

| Mode | Raw frame | Eye | fps | Format | Geometry | Default |
|---|---|---|---|---|---|---|
| `1280x720@30/MJPG/stereo` | 2560×720 | 1280×720 | 30 | MJPG | scale | yes |
| `1280x720@25/MJPG/stereo` | 2560×720 | 1280×720 | 25 | MJPG | scale |  |
| `1280x720@20/MJPG/stereo` | 2560×720 | 1280×720 | 20 | MJPG | scale |  |
| `1280x720@15/MJPG/stereo` | 2560×720 | 1280×720 | 15 | MJPG | scale |  |
| `1280x720@10/MJPG/stereo` | 2560×720 | 1280×720 | 10 | MJPG | scale |  |
| `1280x720@7.5/MJPG/stereo` | 2560×720 | 1280×720 | 7.5 | MJPG | scale |  |
| `1280x720@5/MJPG/stereo` | 2560×720 | 1280×720 | 5 | MJPG | scale |  |
| `1920x1080@30/MJPG/stereo` | 3840×1080 | 1920×1080 | 30 | MJPG | native |  |
| `1920x1080@25/MJPG/stereo` | 3840×1080 | 1920×1080 | 25 | MJPG | native |  |
| `1920x1080@20/MJPG/stereo` | 3840×1080 | 1920×1080 | 20 | MJPG | native |  |
| `1920x1080@15/MJPG/stereo` | 3840×1080 | 1920×1080 | 15 | MJPG | native |  |
| `1920x1080@10/MJPG/stereo` | 3840×1080 | 1920×1080 | 10 | MJPG | native |  |
| `1920x1080@7.5/MJPG/stereo` | 3840×1080 | 1920×1080 | 7.5 | MJPG | native |  |
| `1920x1080@5/MJPG/stereo` | 3840×1080 | 1920×1080 | 5 | MJPG | native |  |
| `1920x1080@30/MJPG` | 1920×1080 | 1920×1080 | 30 | MJPG | native |  |
| `1920x1080@25/MJPG` | 1920×1080 | 1920×1080 | 25 | MJPG | native |  |
| `1920x1080@20/MJPG` | 1920×1080 | 1920×1080 | 20 | MJPG | native |  |
| `1920x1080@15/MJPG` | 1920×1080 | 1920×1080 | 15 | MJPG | native |  |
| `1920x1080@10/MJPG` | 1920×1080 | 1920×1080 | 10 | MJPG | native |  |
| `1920x1080@7.5/MJPG` | 1920×1080 | 1920×1080 | 7.5 | MJPG | native |  |
| `1920x1080@5/MJPG` | 1920×1080 | 1920×1080 | 5 | MJPG | native |  |
| `1280x720@30/MJPG` | 1280×720 | 1280×720 | 30 | MJPG | scale |  |
| `1280x720@25/MJPG` | 1280×720 | 1280×720 | 25 | MJPG | scale |  |
| `1280x720@20/MJPG` | 1280×720 | 1280×720 | 20 | MJPG | scale |  |
| `1280x720@15/MJPG` | 1280×720 | 1280×720 | 15 | MJPG | scale |  |
| `1280x720@10/MJPG` | 1280×720 | 1280×720 | 10 | MJPG | scale |  |
| `1280x720@7.5/MJPG` | 1280×720 | 1280×720 | 7.5 | MJPG | scale |  |
| `1280x720@5/MJPG` | 1280×720 | 1280×720 | 5 | MJPG | scale |  |
| `1920x1080@2.5/YUYV/stereo` | 3840×1080 | 1920×1080 | 2.5 | YUYV | native |  |
| `1280x720@5/YUYV/stereo` | 2560×720 | 1280×720 | 5 | YUYV | scale |  |
| `1280x720@2.5/YUYV/stereo` | 2560×720 | 1280×720 | 2.5 | YUYV | scale |  |
| `1920x1080@5/YUYV` | 1920×1080 | 1920×1080 | 5 | YUYV | native |  |
| `1920x1080@2.5/YUYV` | 1920×1080 | 1920×1080 | 2.5 | YUYV | native |  |
| `1280x720@7.5/YUYV` | 1280×720 | 1280×720 | 7.5 | YUYV | scale |  |
| `1280x720@5/YUYV` | 1280×720 | 1280×720 | 5 | YUYV | scale |  |

From firmware 4 on the camera also has these modes; the default stays `1280x720@30/MJPG/stereo`:

| Mode | Raw frame | Eye | fps | Format | Geometry | Default |
|---|---|---|---|---|---|---|
| `640x360@30/MJPG/stereo` | 1280×360 | 640×360 | 30 | MJPG | scale |  |
| `640x360@25/MJPG/stereo` | 1280×360 | 640×360 | 25 | MJPG | scale |  |
| `640x360@20/MJPG/stereo` | 1280×360 | 640×360 | 20 | MJPG | scale |  |
| `640x360@15/MJPG/stereo` | 1280×360 | 640×360 | 15 | MJPG | scale |  |
| `640x360@10/MJPG/stereo` | 1280×360 | 640×360 | 10 | MJPG | scale |  |
| `640x360@7.5/MJPG/stereo` | 1280×360 | 640×360 | 7.5 | MJPG | scale |  |
| `640x360@5/MJPG/stereo` | 1280×360 | 640×360 | 5 | MJPG | scale |  |
| `640x360@30/MJPG` | 640×360 | 640×360 | 30 | MJPG | scale |  |
| `640x360@25/MJPG` | 640×360 | 640×360 | 25 | MJPG | scale |  |
| `640x360@20/MJPG` | 640×360 | 640×360 | 20 | MJPG | scale |  |
| `640x360@15/MJPG` | 640×360 | 640×360 | 15 | MJPG | scale |  |
| `640x360@10/MJPG` | 640×360 | 640×360 | 10 | MJPG | scale |  |
| `640x360@7.5/MJPG` | 640×360 | 640×360 | 7.5 | MJPG | scale |  |
| `640x360@5/MJPG` | 640×360 | 640×360 | 5 | MJPG | scale |  |
| `640x360@25/YUYV/stereo` | 1280×360 | 640×360 | 25 | YUYV | scale |  |
| `640x360@20/YUYV/stereo` | 1280×360 | 640×360 | 20 | YUYV | scale |  |
| `640x360@15/YUYV/stereo` | 1280×360 | 640×360 | 15 | YUYV | scale |  |
| `640x360@10/YUYV/stereo` | 1280×360 | 640×360 | 10 | YUYV | scale |  |
| `640x360@7.5/YUYV/stereo` | 1280×360 | 640×360 | 7.5 | YUYV | scale |  |
| `640x360@5/YUYV/stereo` | 1280×360 | 640×360 | 5 | YUYV | scale |  |
| `640x360@30/YUYV` | 640×360 | 640×360 | 30 | YUYV | scale |  |
| `640x360@25/YUYV` | 640×360 | 640×360 | 25 | YUYV | scale |  |
| `640x360@20/YUYV` | 640×360 | 640×360 | 20 | YUYV | scale |  |
| `640x360@15/YUYV` | 640×360 | 640×360 | 15 | YUYV | scale |  |
| `640x360@10/YUYV` | 640×360 | 640×360 | 10 | YUYV | scale |  |
| `640x360@7.5/YUYV` | 640×360 | 640×360 | 7.5 | YUYV | scale |  |
| `640x360@5/YUYV` | 640×360 | 640×360 | 5 | YUYV | scale |  |
| `1280x720@10/YUYV` | 1280×720 | 1280×720 | 10 | YUYV | scale |  |

The firmware also has `640x360@60/MJPG/stereo` and `640x360@60/MJPG`. The SDK does not offer them (`mode_not_offered`): after a start the right eye's picture can be one row repeated, and nothing in the picture's data tells it. The operating system lists these modes all the same: do not choose them in a program that uses the camera without the SDK.

Older firmware also advertised 88 modes the SDK does not offer, firmware 4 hardly any of them (a crop of the sensor's picture, or squeezed unevenly): asking for one, or opening a recording made in one, is refused with the error `mode_not_offered`.

## Firmware

The SDK uses a DEPZ Clarity from firmware 5 on; an older one is refused (`legacy_camera`) until it is updated, once: in a DEPZ Camera program (Viewer or SLAM), or on a computer without one with `pip install -U depz-camera-tools` and `python -m depz_camera_tools.update_firmware` (about half a minute; do not unplug the camera during it). On Android the DEPZ Camera Viewer app and the DEPZ Camera SLAM app, both from version 0.9.9 on, offer the update.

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
| `white_balance_auto` | bool | no |
| `power_line_frequency` | enum | no |

On Linux the SDK runs the automatic exposure of this family itself, with controls of its own: `exposure_ms`, `exposure_min_ms`, `exposure_max_ms`, `gain_min`, `gain_max`, `exposure_priority`, `exposure_lock`.

## Calibration

The camera stores its calibration for the sensor's 1920×1080 picture per eye; the SDK maps it onto the chosen mode (f' = f / s, c' = (c + 0.5) / s − 0.5).

## In Python

The modes of this family, without a camera attached:

```python
from depz_camera_sdk import camera_family_modes

for m in camera_family_modes("clarity"):
    print(m.width, m.height, m.fps, m.fourcc, "stereo" if m.stereo else "mono",
          "default" if m.is_default else "")
```

A camera's own modes and controls, and the calls that read them: [API page](api.md).
