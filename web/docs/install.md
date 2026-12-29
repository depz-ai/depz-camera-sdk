<!-- SPDX-License-Identifier: Apache-2.0 -->
# Install the SDK for web pages

```bash
npm install @depz/camera-sdk-web
```

The package needs a bundler. It starts a worker of its own and loads `.wasm` files; the bundler puts them beside the page's
own files. No file is over 15 MB. React is needed only for the ready viewer component.

## Vite

```ts
import { defineConfig } from "vite";

export default defineConfig({
  optimizeDeps: { exclude: ["@depz/camera-sdk-web"] },
  worker: { format: "es" },
  build: { target: "es2022" },
});
```

## What the server must do

- **https.** A browser gives cameras only to a page from https, or from this computer (`localhost`). Else `listCameras()` fails
  with `unsupported_platform` and `details.reason` "insecure_page".
- **`Permissions-Policy`.** When the server sends this header, it must allow the camera: `Permissions-Policy: camera=(self)`.
  The page needs no other special header.
- **Compression.** Send `.wasm` and `.js` files compressed (gzip or brotli). The runtime for the processor is 14.8 MB without
  it, and 3.8 MB with it.

## What a visitor loads

On the first visit, compressed. The browser keeps the depth model; the other files are kept as your server's cache headers say.

| When | What | Size |
|---|---|---|
| a camera or a recording is opened | the core | 1.5 MB |
| depth is asked for, on the graphics card through WebGPU | the runtime, and the model Fast | 7.1 MB + 24.3 MB |
| depth is asked for, on the graphics card through WebGL | the shaders, and the model Fast | under 0.1 MB + 24.3 MB |
| depth is asked for, on the processor | the runtime, and the model Fast | 3.8 MB + 24.3 MB |

The model Balanced has 41.7 MB, Accurate 62.5 MB. The models come from depz.ai. To serve them yourself, give the address of
your copy as `modelIndex`: the SDK asks for `<modelIndex>/<file>` and checks the file by its size and SHA-256. The names of the files are in the
exported list `MODELS`.

## What leaves the page

No picture. The page asks depz.ai for the address of a model's file, and for a camera's calibration by the camera's serial
when the camera's name does not hold it and the browser has no copy. See [Calibration](guide.md#calibration) to switch the second one off.
