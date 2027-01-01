<!-- SPDX-License-Identifier: Apache-2.0 -->
# SDK for web pages: examples

## A whole small page

[github.com/depz-ai/depz-camera-examples, folder `web`](https://github.com/depz-ai/depz-camera-examples/tree/main/web): a page
without a framework. It opens a camera or a recording, draws the left picture and the depth map, and reads the distance under the mouse. A
sample recording is in the repository, so it runs without a camera:

<!-- doc-check: skip — clones and starts a page server -->
```bash
git clone https://github.com/depz-ai/depz-camera-examples.git
cd depz-camera-examples/web
npm install
npm run dev
```

## The ready viewer, as a React component

Both eyes, depth, the recalibration's state, recordings, and texts for what can go wrong:

<!-- doc-check: skip — a React component, compiled by the package's own build (demo/main.tsx) -->
```tsx
import { CameraViewer } from "@depz/camera-sdk-web/react";
import "@depz/camera-sdk-web/react/viewer.css";

export function Page() {
  return <CameraViewer appUrl="https://example.com/get-the-application" />;
}
```

`appUrl` is where the reminder "the application is faster" leads. On Android the viewer also has the button "Open the app": it opens the
installed DEPZ Camera Viewer app (from version 0.8.1), or `androidAppUrl`, its installation page, when there is none (default: `appUrl`). `reminder` puts your own words in place of that English line, `iphone`
in place of the one that a browser on an iPhone does not work. `engine` names what depth runs on until the person chooses another
(default `"auto"`), and
`options` takes `calibrationWeb`, `calibrationWebUrl`, `calibrationWebTimeoutS`, `modelIndex` and `webgpuRuntimeUrl`. The viewer's
own words are in English only.

## Depth onto a canvas

`drawPicture`, `drawDepth` and `depthRange` of the viewer can be used alone. Near is red, far is blue:

<!-- doc-check: skip — part of a page; the same calls run in the package's viewer -->
```ts
import { openRecording } from "@depz/camera-sdk-web";
import { depthRange, drawDepth, drawPicture } from "@depz/camera-sdk-web/react";

const pipeline = await openRecording(file, { method: "fast" });
pipeline.onFrame = ({ left, depth }) => {
  if (left) drawPicture(leftCanvas, left);
  const range = depth && depthRange(depth);
  if (depth && range) drawDepth(depthCanvas, depth, range);
};
pipeline.play();
```
