<!-- SPDX-License-Identifier: Apache-2.0 -->
# SDK for web pages: guide

## A camera

```ts
import { listCameras, openCamera } from "@depz/camera-sdk-web";

const cameras = await listCameras();
for (const c of cameras) console.log(c.label);

const pipeline = await openCamera(cameras[0], { width: 2560, height: 720, fps: 30, method: "none" });
console.log(pipeline.identity?.modelName, pipeline.identity?.serial, pipeline.mode, pipeline.calibrationSource);
```

- Call `listCameras()` from a click. The browser asks the person for access when it has not yet. An empty list is an ordinary
  answer: no DEPZ camera is connected, or the browser does not show it to pages.
- `width` and `height` are the picture with both eyes side by side. The default is 1280 x 360. `stereoModes(model)` lists the
  sizes of a camera model (`pipeline.identity.model`). The recalibration needs eyes of at least 640 pixels in width.
- Do not ask a DEPZ Clarity for more than 30 pictures a second at 1280 x 360: `openCamera` refuses its 60 with `mode_not_offered`, because the
  right eye's picture can be wrong there. It cannot refuse when the browser does not tell the page the camera's model (Android).
- One program at a time can use a camera. When another one has it, `openCamera` fails with `camera_busy`.
- `pipeline.close()` stops everything and lets the camera go.

## Frames

`pipeline.onFrame` gets the newest frame. When the page or the depth model is slower than the camera, the frames between are left out.
An error that `onFrame` throws is your page's own: the browser reports it (the console, `window.onerror`) and the next frame comes.

| Field | What |
|---|---|
| `left`, `right` | the straightened pictures, RGBA (`width`, `height`, `data`) |
| `depth` | metres for each pixel, `Float32Array`; 0: not measured there |
| `points` | x, y, z in metres for each pixel of `depth`; only with `points: true` |
| `canvas` | the camera matrix of the straightened picture (`fx`, `fy`, `cx`, `cy`) and the distance between the eyes (`baselineM`) |
| `index`, `ptsUs` | the frame's number in a recording (-1 for a camera), and its time in microseconds |
| `milliseconds` | what the frame took: `rectify`, `depth`, `total` |

`pipeline.onEnd` is called when no more frames come: with `null` at the end of a recording, with an error when the camera was
unplugged or the source failed.

A wide-angle camera's picture is a window into its field of view. `view: { azimuthDeg: 20, elevationDeg: 0, coverage: 0.4 }` turns it
and sets its width (`coverage` 0: 40° across the diagonal, 1: the whole field), at the start or later with `pipeline.configure({ view: ... })`.

## A recording

```ts
import { openRecording } from "@depz/camera-sdk-web";

const input = document.querySelector<HTMLInputElement>("input[type=file]")!;
input.onchange = async () => {
  const pipeline = await openRecording(input.files![0], { method: "fast", loop: true });
  console.log(pipeline.recording.name, pipeline.recording.frameCount, "frames");
  pipeline.onFrame = (frame) => console.log(frame.index);
  pipeline.play();
};
```

The `.mkv` files of the DEPZ viewer and of every DEPZ SDK play. A recording carries its camera's calibration. `pause()`, `play()` and
`seek(index)` steer it. `everyFrame: true` gives every frame, as fast as the page can take them.

## Depth

| `method` | What runs |
|---|---|
| `"none"` (default) | no depth, only the straightened pair |
| `"fast"` | Lite Any Stereo S, 320x192 |
| `"balanced"` | Lite Any Stereo M, 640x384 |
| `"accurate"` | C-Fast-FoundationStereo, 640x384. Under NVIDIA's licence: show it to the person, then pass `acceptLicence: true` |
| `"sgbm"`, `"stereo-bm"` | classical matchers. No model to load; they run on the processor |

`engine` says what a model runs on:

| `engine` | What it is | Models |
|---|---|---|
| `"webgpu"` | the graphics card, through WebGPU | all |
| `"webgl"` | the graphics card, through WebGL 2, for browsers without WebGPU: Firefox on Linux, Chrome on Linux in X11 sessions | `"fast"` only |
| `"wasm"` | the processor | all |
| `"auto"` (default) | the first of these that runs in this browser, in this order; for `"fast"` WebGL comes before WebGPU on a graphics card that gets WebGPU's slower way (below) | all |

An engine that is named runs, or the call fails: the SDK never takes another one in its place. `webgpuProblem()` and `webglProblem()` say
so before; WebGL that the browser computes on the processor is refused too. With `"auto"`, `pipeline.engine` says what was taken; when
none runs, the error's `details.skipped_engines` says why each one before the last did not. The choice is made when the network is
made: a pipeline keeps its engine until you ask for another model or engine. WebGPU runs in its quicker way only on graphics cards the
depth was compared on (NVIDIA, Apple), and in a slower one, up to two and a half times as long, on every other card and on one the browser does not name. There `"auto"` takes
WebGL for `"fast"`: it was at least twice as fast on both such cards we measured (Intel Arrow Lake on Linux, Qualcomm Adreno 730 on
Android), with the processor's depth. On AMD graphics we have measured neither way; if yours does better on one, name it. The
processor is much slower: tell the person.

```ts
import { type CameraInfo, openCamera, webglProblem, webgpuProblem } from "@depz/camera-sdk-web";

declare const camera: CameraInfo;
console.log(await webgpuProblem(), webglProblem());     // null: it can be used; else why not
const pipeline = await openCamera(camera, {
  method: "fast",
  onProgress: (share) => console.log(`model ${Math.round(share * 100)} %`),
});
if (pipeline.engine === "wasm") console.log("no graphics card here: depth is slow");
await pipeline.configure({ method: "balanced" });       // from the next frame on
```

A browser can take the graphics card away from a page, for example when its driver starts again. The pipeline then ends with
`engine_device_lost`; opened or played again, it makes the network anew; played again, on the same engine.

On the processor Accurate takes about half a minute for one picture. `pipeline.busySince` says since when a picture is being worked
on (as `performance.now()` counts; `null`: none is), to show that. `configure()` with another model or engine and `close()` do not
wait for it.

A change that cannot run is refused, and everything stays as it was.

## Calibration

A camera needs its calibration to give depth. The page looks for it in this order:

1. the camera's name, which holds the calibration of some cameras;
2. the copy this browser kept from an earlier visit;
3. the camera's first pictures, for a camera that sends its calibration in them (a Varius from firmware 8 on, a Varius V from 7 on, a Clarity from 2 on, a Minima from 5 on);
4. depz.ai, by the camera's serial. A camera that sends its calibration in its first pictures is never looked up there.

`pipeline.calibrationSource` says which one it was (`"name"`, `"cache"`, `"frames"`, `"web"`). A copy is used only when it belongs to this very calibration of the camera: a
camera that was calibrated again is looked up again. `pipeline.calibration` is `null` when none was found: the picture is
then shown as the camera sends it, without depth.

| Option | Default | |
|---|---|---|
| `calibrationWeb` | `true` | `false`: depz.ai is not asked, for a calibration or a correction |
| `calibrationWebUrl` | `https://depz.ai` | another address with the same answers |
| `calibrationWebTimeoutS` | 2 | the longest each request may take, in seconds |

## Recalibration

A stereo camera's eyes can move a little against each other over time. A second worker measures how well the rows of the two eyes
meet, and corrects it. For a camera it runs from the start.

```ts
import { type CameraInfo, openCamera } from "@depz/camera-sdk-web";

declare const camera: CameraInfo;
const pipeline = await openCamera(camera, { recalibration: "manual" });
console.log(pipeline.recalibration?.status?.state);     // "aligned", "drift", "no_texture", ...
await pipeline.recalibration?.trigger();                // measure and correct now
```

`"continuous"` (default for a camera) measures and corrects, `"manual"` corrects only on `trigger()`, `"off"` only watches. For a recording it
begins with `await pipeline.startRecalibration()`.

The correction stays in this browser. It is never written into the camera and never sent to depz.ai. To keep one in the camera,
use the DEPZ application. At a start, a correction that the camera itself holds comes first (Chrome and Edge can read it); without one, the newer
of depz.ai's and this browser's. The browser keeps a copy of the camera's own too, for the case that another program erases it.

## Errors

Every failure is a `DepzError`: a `code` that never changes, a short English `message` for a log, and `details`.

```ts
import { DepzError, ErrorCode, listCameras } from "@depz/camera-sdk-web";

try {
  await listCameras();
} catch (e) {
  if (e instanceof DepzError && e.code === ErrorCode.CameraPermissionDenied) console.log("allow the camera next to the page's address");
  else throw e;
}
```

| Code | What happened |
|---|---|
| `camera_permission_denied` | the person or the page's `Permissions-Policy` refused the camera |
| `camera_busy` | another program or page has the camera |
| `camera_not_found` | the camera was unplugged |
| `mode_not_offered` | the browser does not give this picture size. Firefox on Linux gives both eyes of a DEPZ Varius from firmware 8 on (a Varius V: 7), a Minima from 5 on or a Clarity from 4 on only: `details.reason` starts with "firefox_linux" |
| `legacy_camera` | the camera's firmware must be updated first, in the DEPZ viewer application |
| `unsupported_platform` | `details.reason`: "iphone_browser", "insecure_page" (no https) or "no_camera_access" |
| `unavailable` | the engine does not run here, such as WebGPU or WebGL without a graphics card |
| `model_not_offered` | the licence of "accurate" was not accepted |
| `download_failed` | the model did not load: no network, or the file is not the right one |
| `capture_stopped`, `no_frames` | the camera was unplugged, or sends nothing |

`errorCodeName(code)` gives the name in the table.
