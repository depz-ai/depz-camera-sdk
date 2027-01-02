<!-- SPDX-License-Identifier: Apache-2.0 -->
# DEPZ camera SDK for web pages

DEPZ stereo cameras and their recordings in a browser: the straightened pair, depth and points.
All of it is computed in the page; pictures never leave it.

A browser is slower than the DEPZ application and shows fewer frames.

```ts
import { listCameras, openCamera } from "@depz/camera-sdk-web";

const [camera] = await listCameras();            // call it from a click: the browser asks the person
const pipeline = await openCamera(camera, { method: "fast" });
pipeline.onFrame = (frame) => console.log(frame.depth);   // metres; 0: not measured
pipeline.onEnd = (error) => console.log(error);
```

The viewer as a React component:

<!-- doc-check: skip — a React component, compiled by the package's own build (demo/main.tsx) -->
```tsx
import { CameraViewer } from "@depz/camera-sdk-web/react";
import "@depz/camera-sdk-web/react/viewer.css";

<CameraViewer appUrl="https://depz.ai/developers/depth-cameras/viewer?utm_source=npm&utm_medium=readme&utm_campaign=camera-viewer" />
```

`reminder` replaces the English line that the application is faster (it must name the application); `iphone` the one
that a browser on an iPhone does not work.

## What is loaded when

Compressed, on the first visit; the second visit loads nothing again.

| When | What | Size |
|---|---|---|
| a camera or a recording is opened | the core, one `.wasm` | 1.5 MB |
| depth is asked for | the model Fast, and the runtime of its engine: WebGPU 7.1 MB, WebGL under 0.1 MB, processor 3.8 MB (14.8 MB when the server does not compress `.wasm`) | 24.3 MB + runtime |

The viewer opens with the two eyes; "Show depth" loads the rest.

## Where it works

| To open | Browser |
|---|---|
| a DEPZ stereo camera | Chrome, Edge and other browsers made from Chromium, on Linux and Windows; Firefox on Linux, in one size: 768 x 432 per eye |
| a recording | Chrome and Firefox on Linux, Chrome and Edge on Windows, Chrome on Android |

Depth runs on the graphics card or the processor; in Firefox on the graphics card through WebGL (the model Fast), and on Android with the
model Fast. Firefox does not read the correction that is stored in a camera: depz.ai's or this browser's is used, and the recalibration
makes a new one. No browser on a phone opens a camera: on Android `listCameras()` is empty, and the React viewer has a button that opens
the DEPZ Camera Viewer app; on an iPhone the package does not run at all (`unsupported_platform`).

The page must be served over https or from localhost. No special headers are needed. A page that
forbids cameras by its own header must allow them: `Permissions-Policy: camera=(self)`.

`engine` is what the depth model runs on. Without it (`"auto"`) the SDK takes the first that runs here: WebGPU, for Fast then
WebGL, then the processor; for Fast WebGL comes first on every graphics card but NVIDIA's and Apple's, where WebGPU gets a slower way only.
`pipeline.engine` says which one it is, and the pipeline keeps it. By name: `"webgpu"` or `"webgl"`, the
graphics card, or `"wasm"`, the processor. A named one runs, or `openCamera` fails with a code: no other is taken. `webgpuProblem()`
and `webglProblem()` say beforehand. `"webgl"` runs the model Fast only.

The page needs a bundler (Vite, webpack): it puts the worker and the `.wasm` files beside the
page's own; none is over 15 MB (the WebGPU runtime is a compressed file, checked by its SHA-256;
`webgpuRuntimeUrl` names another address for it). With Vite:
`optimizeDeps: { exclude: ["@depz/camera-sdk-web"] }, worker: { format: "es" }`.

## The calibration

Looked for in this order: the camera's name, this browser's copy, the camera's first pictures (a Varius, a Varius V, a Minima or a Clarity), depz.ai. A camera that sends its
calibration in its first pictures is never looked up on depz.ai. `calibrationWeb: false` leaves the website out, `calibrationWebTimeoutS` is its time (2 s).
These pictures come in the camera's first second: open the camera before the page begins heavy work of its own, such as loading a game's level. If the
calibration does not come whole, the SDK starts the stream a second time by itself and then says so (`no_calibration`).

## Recalibration

A second worker measures how well the rows of the two eyes meet and corrects the turn of the right
eye, by the SDK's own rules. For a camera it runs from the start; `recalibration: "manual"` corrects
only on `pipeline.recalibration.trigger()`, `"off"` only watches. For a recording:
`await pipeline.startRecalibration()`.

A correction is kept in this browser (`localStorage`), never written into the camera or sent to
depz.ai. At the start the camera's own correction (Chrome) comes first; without one the newer of
depz.ai's and this browser's, by the time they were measured. The eyes need 640 pixels of width each.

## Source

The TypeScript layer is Apache-2.0, in the folder `web/` of
[depz-ai/depz-camera-sdk](https://github.com/depz-ai/depz-camera-sdk). The core comes compiled in this package: it
cannot be built from the public repository. Licences: [LICENSE](LICENSE).
