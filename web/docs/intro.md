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
| Depth runs on | the graphics card (WebGPU; the model Fast also through WebGL) or the processor: the one the page names, or `"auto"` |
| Depth models | Fast (320x192), Balanced (640x384), Accurate (640x384, with a licence of its own to accept) |
| Licence | the JavaScript: Apache-2.0; the compiled core: the DEPZ Camera Software License Agreement |

## A first program

```ts
import { listCameras, openCamera } from "@depz/camera-sdk-web";

document.querySelector("button")!.onclick = async () => {
  const [camera] = await listCameras();                 // from a click: the browser asks the person
  const pipeline = await openCamera(camera, { method: "fast" });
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
| Firefox: Linux | a DEPZ Varius from firmware 8 on (a Varius V: 7), a Minima from 5 on or a Clarity from 4 on, 768 x 432 per eye. Others: `mode_not_offered`; use Chrome or Chromium | yes | graphics card (WebGL, the model Fast) or processor |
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
| Intel Arrow Lake graphics in the processor, WebGL: what `"auto"` takes there | 36 |
| the same, WebGPU | 19 and 20 (two runs) |
| the same computer's processor | 5 to 6 |

Other programs were running on the computer. Measured in December 2026.

The network alone, milliseconds a picture (median), browsers of version 159 on Linux:

| Fast runs on | 320x192 | 640x384 |
|---|---|---|
| NVIDIA RTX 5070 Ti laptop, Chrome, WebGPU | 10 to 13 | 19 |
| the same, Chrome, WebGL | 7 to 8 | 17 |
| the same, Firefox, WebGL | 12 | 21 to 22 |
| Intel Arrow Lake graphics, Chrome, WebGPU | 46 to 50 | 109 to 111 |
| the same, Chrome, WebGL | 20 to 25 | 48 to 57 |
| the same, Firefox, WebGL | 24 to 25 | 54 to 60 |
| the processor, four cores, Chrome and Firefox | 172 to 176 | 684 to 698 |

Two runs or more each, nothing else heavy on the computer. On Intel's graphics WebGL is the quicker one for Fast, and `"auto"` takes
it: it does so on every graphics card that gets WebGPU's slower way only ([Guide](guide.md), "Depth"). The disparity on that Intel
card was the processor's to 0.01 pixels, on WebGL and on WebGPU.

The same on Windows and macOS, recorded pictures one after the other: median, and in brackets the 95th percentile. The disparity on
WebGL and WebGPU was the processor's to 0.01 pixels (in Edge not compared).

| Fast runs on | 320x192 | 640x384 |
|---|---|---|
| Windows 11, NVIDIA RTX 3090, Chrome 159, WebGPU | 33 to 34 (38 to 51) | 35 to 36 (39 to 41) |
| the same, WebGL (Direct3D 11) | 11 (12 to 14) | 21 to 22 (23 to 24) |
| the same, Edge 159, WebGPU | 35 (39) | not measured |
| the same, Edge 159, WebGL (Direct3D 11) | 11 (12) | not measured |
| the same computer's processor (Xeon E5-2696 v3), Chrome | 502 (521) | not measured |
| macOS 15, Apple M2, Chrome 158, WebGPU | 31 (31) | 97 to 98 (100 to 101) |
| the same, WebGL (Metal) | 36 (37 to 38) | 99 (103) |
| the same, Firefox 159, WebGL | 33 (34) | 96 (97) |
| the same, WebKit 27.2, WebGL | 40 (46) | 102 (103) |
| the same computer's processor, all three | 177 to 183 (178 to 187) | 697 to 714 (697 to 733) |

Two runs each in Chrome on the graphics card, else one; the Windows computer was in use at the time. The first opening of the network
there took 4 to 5 seconds on WebGPU and under one on WebGL. WebKit is the one Playwright brings, not Safari itself. In WebKit and in
Firefox on macOS there was no WebGPU to use. Not measured by us, neither the speed nor the depth: AMD graphics on any system, and Intel graphics on Windows.

On a computer with two graphics cards the two ways may lead to different ones: on a Linux laptop whose desktop runs on its Intel
graphics, Chrome computed WebGL on Intel and WebGPU on the NVIDIA card.

## Next

- [Install](install.md): the package, the bundler's settings, what the server must send.
- [Guide](guide.md): cameras, recordings, depth, calibration, recalibration, errors.
- [Examples](examples.md): a whole page, and the ready viewer as a React component.
