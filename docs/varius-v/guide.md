<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from the SDK's camera catalog. Do not edit. -->
# DEPZ Varius V — guide

A DEPZ Varius V is a Varius with its sensors mounted turned (firmware image `varius`). The SDK takes each eye from its half of the frame and turns it right after decoding (the models of baseline 4.5 cm, 10.5 cm, 15 cm: each eye from its own half, the left eye turned -90°, the right +90°; the models of baseline 2.4 cm: the left eye from the right half, the right eye from the left half, the left eye turned +90°, the right -90°; a firmware that turns one sensor in the camera is taken into account by its number), so a program gets upright eyes whose width and height are the mode's swapped; its calibration is for the turned eyes. Its family is the same: every control and call of the [Varius](../varius/introduction.md) applies, and every mode but those at 90 frames per second.

## Capture modes

The modes the SDK offers (each the sensor's whole picture, at one scale), by the slug a program, a recording and the viewer name them by. Raw frame: what the camera sends (both eyes side by side); eye: one eye before the SDK turns it.

| Mode | Raw frame | Eye | fps | Format | Geometry | Default |
|---|---|---|---|---|---|---|
| `1280x720@30/MJPG` | 1280×720 | 1280×720 | 30 | MJPG | native |  |
| `1280x720@25/MJPG` | 1280×720 | 1280×720 | 25 | MJPG | native |  |
| `1280x720@20/MJPG` | 1280×720 | 1280×720 | 20 | MJPG | native |  |
| `1280x720@15/MJPG` | 1280×720 | 1280×720 | 15 | MJPG | native |  |
| `1280x720@10/MJPG` | 1280×720 | 1280×720 | 10 | MJPG | native |  |
| `1280x720@7.5/MJPG` | 1280×720 | 1280×720 | 7.5 | MJPG | native |  |
| `1280x720@5/MJPG` | 1280×720 | 1280×720 | 5 | MJPG | native |  |
| `640x360@30/MJPG` | 640×360 | 640×360 | 30 | MJPG | scale |  |
| `640x360@25/MJPG` | 640×360 | 640×360 | 25 | MJPG | scale |  |
| `640x360@20/MJPG` | 640×360 | 640×360 | 20 | MJPG | scale |  |
| `640x360@15/MJPG` | 640×360 | 640×360 | 15 | MJPG | scale |  |
| `640x360@10/MJPG` | 640×360 | 640×360 | 10 | MJPG | scale |  |
| `640x360@7.5/MJPG` | 640×360 | 640×360 | 7.5 | MJPG | scale |  |
| `640x360@5/MJPG` | 640×360 | 640×360 | 5 | MJPG | scale |  |
| `1280x720@30/MJPG/stereo` | 2560×720 | 1280×720 | 30 | MJPG | native |  |
| `1280x720@25/MJPG/stereo` | 2560×720 | 1280×720 | 25 | MJPG | native |  |
| `1280x720@20/MJPG/stereo` | 2560×720 | 1280×720 | 20 | MJPG | native |  |
| `1280x720@15/MJPG/stereo` | 2560×720 | 1280×720 | 15 | MJPG | native |  |
| `1280x720@10/MJPG/stereo` | 2560×720 | 1280×720 | 10 | MJPG | native |  |
| `1280x720@7.5/MJPG/stereo` | 2560×720 | 1280×720 | 7.5 | MJPG | native |  |
| `1280x720@5/MJPG/stereo` | 2560×720 | 1280×720 | 5 | MJPG | native |  |
| `640x360@30/MJPG/stereo` | 1280×360 | 640×360 | 30 | MJPG | scale | yes |
| `640x360@25/MJPG/stereo` | 1280×360 | 640×360 | 25 | MJPG | scale |  |
| `640x360@20/MJPG/stereo` | 1280×360 | 640×360 | 20 | MJPG | scale |  |
| `640x360@15/MJPG/stereo` | 1280×360 | 640×360 | 15 | MJPG | scale |  |
| `640x360@10/MJPG/stereo` | 1280×360 | 640×360 | 10 | MJPG | scale |  |
| `640x360@7.5/MJPG/stereo` | 1280×360 | 640×360 | 7.5 | MJPG | scale |  |
| `640x360@5/MJPG/stereo` | 1280×360 | 640×360 | 5 | MJPG | scale |  |
| `1280x720@10/YUYV` | 1280×720 | 1280×720 | 10 | YUYV | native |  |
| `1280x720@7.5/YUYV` | 1280×720 | 1280×720 | 7.5 | YUYV | native |  |
| `1280x720@5/YUYV` | 1280×720 | 1280×720 | 5 | YUYV | native |  |
| `640x360@30/YUYV` | 640×360 | 640×360 | 30 | YUYV | scale |  |
| `640x360@25/YUYV` | 640×360 | 640×360 | 25 | YUYV | scale |  |
| `640x360@20/YUYV` | 640×360 | 640×360 | 20 | YUYV | scale |  |
| `640x360@15/YUYV` | 640×360 | 640×360 | 15 | YUYV | scale |  |
| `640x360@10/YUYV` | 640×360 | 640×360 | 10 | YUYV | scale |  |
| `640x360@7.5/YUYV` | 640×360 | 640×360 | 7.5 | YUYV | scale |  |
| `640x360@5/YUYV` | 640×360 | 640×360 | 5 | YUYV | scale |  |
| `1280x720@5/YUYV/stereo` | 2560×720 | 1280×720 | 5 | YUYV | native |  |
| `640x360@25/YUYV/stereo` | 1280×360 | 640×360 | 25 | YUYV | scale |  |
| `640x360@20/YUYV/stereo` | 1280×360 | 640×360 | 20 | YUYV | scale |  |
| `640x360@15/YUYV/stereo` | 1280×360 | 640×360 | 15 | YUYV | scale |  |
| `640x360@10/YUYV/stereo` | 1280×360 | 640×360 | 10 | YUYV | scale |  |
| `640x360@7.5/YUYV/stereo` | 1280×360 | 640×360 | 7.5 | YUYV | scale |  |
| `640x360@5/YUYV/stereo` | 1280×360 | 640×360 | 5 | YUYV | scale |  |

From firmware 5 on the camera also has these faster modes; the default stays `640x360@30/MJPG/stereo`:

| Mode | Raw frame | Eye | fps | Format | Geometry | Default |
|---|---|---|---|---|---|---|
| `1280x720@60/MJPG/stereo` | 2560×720 | 1280×720 | 60 | MJPG | native |  |
| `1280x720@60/MJPG` | 1280×720 | 1280×720 | 60 | MJPG | native |  |

In dim light the camera's own automatic exposure lowers their rate, as it lowers 30 fps (to about 25 fps in a dim room); a short manual exposure keeps it.

The Varius's modes at 90 frames per second are not offered on a DEPZ Varius V (`mode_not_offered`): the pictures of its two eyes lie up to half a pixel apart in them, which would give a wrong distance.

From firmware 13 on the camera also has these modes; the default stays `640x360@30/MJPG/stereo`:

| Mode | Raw frame | Eye | fps | Format | Geometry | Default |
|---|---|---|---|---|---|---|
| `640x360@60/MJPG/stereo` | 1280×360 | 640×360 | 60 | MJPG | scale |  |
| `640x360@60/MJPG` | 640×360 | 640×360 | 60 | MJPG | scale |  |
| `1280x720@2.5/YUYV/stereo` | 2560×720 | 1280×720 | 2.5 | YUYV | native |  |

Older firmware also advertised 65 modes the SDK does not offer, firmware 13 hardly any of them (a crop of the sensor's picture, or squeezed unevenly): asking for one, or opening a recording made in one, is refused with the error `mode_not_offered`.

## Firmware

The SDK uses a DEPZ Varius V from firmware 29 on; an older one is refused (`legacy_camera`) until it is updated, once: in a DEPZ Camera program (Viewer or SLAM), or on a computer without one with `pip install -U depz-camera-tools` and `python -m depz_camera_tools.update_firmware` (about half a minute; do not unplug the camera during it). On Android the DEPZ Camera Viewer app and the DEPZ Camera SLAM app, both from version 0.9.9 on, offer the update.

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

The camera stores its calibration for the sensor's 1280×720 picture per eye; the SDK maps it onto the chosen mode (f' = f / s, c' = (c + 0.5) / s − 0.5).

## In Python

The modes of this family, without a camera attached:

```python
from depz_camera_sdk import camera_family_modes

for m in camera_family_modes("varius"):
    print(m.width, m.height, m.fps, m.fourcc, "stereo" if m.stereo else "mono",
          "default" if m.is_default else "")
```

A camera's own modes and controls, and the calls that read them: [API page](api.md).
