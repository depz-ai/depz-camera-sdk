<!-- SPDX-License-Identifier: Apache-2.0 -->
# SDK for web pages

`@depz/camera-sdk-web` puts a DEPZ stereo camera, or a recording of one, into a web page: both eyes straightened, the depth map
in metres and the points. Everything is computed in the page. The pictures never leave the visitor's computer, and the visitor
installs nothing.

**A browser is slower than the DEPZ application and shows fewer frames.** For daily work, and for a program that must keep up
with the camera, take the [application](https://depz.ai/developers/depth-cameras/viewer?utm_source=npm&utm_medium=docs&utm_campaign=camera-sdk) or the
SDK for Python, C, C++, C#, Rust, Java or Node.js. The web SDK is for a page that shows depth to a visitor.

| | |
|---|---|
| Package | `@depz/camera-sdk-web` on npm, for a page built with a bundler (Vite, webpack) |
| Browsers | Chrome, Edge and other browsers made from Chromium, on Linux, Windows and macOS |
| Depth runs on | the graphics card (WebGPU) or the processor, whichever the page names |
| Depth models | Fast (320x192), Balanced (640x384), Accurate (640x384, with a licence of its own to accept) |
| Licence | the JavaScript: Apache-2.0; the compiled core: the DEPZ Camera Software License Agreement |

## A first program

```ts
import { listCameras, openCamera } from "@depz/camera-sdk-web";

document.querySelector("button")!.onclick = async () => {
  const [camera] = await listCameras();                 // from a click: the browser asks the person
  const pipeline = await openCamera(camera, { method: "fast", engine: "webgpu" });
  pipeline.onFrame = (frame) => {
    const d = frame.depth;
    if (d) console.log(d.data[(d.height >> 1) * d.width + (d.width >> 1)], "m in the middle"); // 0: not measured
  };
  pipeline.onEnd = (error) => console.log("the camera stopped", error);
};
```

To try it without writing a page, open the
[online viewer](https://depz.ai/developers/depth-cameras/online-viewer?utm_source=npm&utm_medium=docs&utm_campaign=camera-sdk). It is made with this package.

## Where it works

| Browser | Camera | Recording | Depth on |
|---|---|---|---|
| Chrome, Edge: Linux, Windows, macOS | yes | yes | graphics card or processor |
| Firefox: Linux | a DEPZ Varius from firmware 8 on (a Varius V: 7), 768 x 432 per eye. Others: `mode_not_offered`; use Chrome or Chromium | yes | processor |
| Chrome: Android | no: the one phone tried (Galaxy S22, Android 13) shows a web page no DEPZ camera, `listCameras()` is empty. The React viewer has a button that opens the DEPZ Viewer app | yes (tried on the same phone) | tried with Fast |
| any browser on an iPhone | no: `unsupported_platform` | no | - |
| Safari, Firefox on Windows and macOS | not tried | not tried | - |

Tried in December 2026 with versions 159 of the browsers: a camera in Chromium on Linux; recordings in Chrome and Firefox on Linux and in
Edge and Chrome on Windows, and in Chrome on Android. Not tried yet: a camera on Windows, macOS, an iPad, and the model Accurate.

For an iPad there is a [Swift SDK](https://depz.ai/developers/depth-cameras/docs/ios?utm_source=npm&utm_medium=docs&utm_campaign=camera-sdk).

## How fast it is

Fast (320x192), a recording of 1280x360 with both eyes, Chrome 159 without a window on Linux, four processor cores:

| Depth runs on | Depth frames per second |
|---|---|
| NVIDIA RTX 5070 laptop graphics card, WebGPU | 39 and 58 (two runs) |
| Intel Arrow Lake graphics in the processor, WebGPU | 25 and 26 (two runs) |
| the same computer's processor | 5 to 6 |

Other programs were running on the computer. Measured in December 2026.

## Next

- [Install](install.md): the package, the bundler's settings, what the server must send.
- [Guide](guide.md): cameras, recordings, depth, calibration, recalibration, errors.
- [Examples](examples.md): a whole page, and the ready viewer as a React component.
