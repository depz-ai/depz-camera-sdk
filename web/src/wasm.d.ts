// SPDX-License-Identifier: Apache-2.0
declare module "*/depz_web.mjs" {
  const createDepzWeb: import("./core.ts").CreateModule;
  export default createDepzWeb;
}

declare module "*/ort.webgpu.mjs" {
  export * from "onnxruntime-web";
}
