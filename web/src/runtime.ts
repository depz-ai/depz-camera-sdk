// SPDX-License-Identifier: Apache-2.0
// The WebGPU runtime's .wasm: the package's own compressed copy, or one from another address. It is
// used only when it is, unpacked, the file named here.
import { DepzError, ErrorCode } from "./errors.ts";

/** ort-wasm-simd-threaded.asyncify.wasm of onnxruntime-web 1.31.1. */
export const WEBGPU_SHA256 = "ca319e9539cd0f1e291cf56074760121eaf39650f5dbf84b6e52c07f4b2944ec";

/** `url`: null for the package's own; the file there may be compressed (gzip) or not. */
export async function webgpuRuntime(url: string | null): Promise<ArrayBuffer> {
  const from = url ?? new URL("../runtime/ort.webgpu.wasm.gz", import.meta.url).href;
  let bytes: ArrayBuffer;
  try {
    const r = await fetch(from, { credentials: "omit" });
    if (!r.ok) throw new Error(`HTTP ${r.status}`);
    bytes = await r.arrayBuffer();
    const [a, b] = new Uint8Array(bytes); // a server may have unpacked it on the way
    if (a === 0x1f && b === 0x8b) bytes = await new Response(new Blob([bytes]).stream().pipeThrough(new DecompressionStream("gzip"))).arrayBuffer();
  } catch (e) {
    throw new DepzError(ErrorCode.DownloadFailed, `the WebGPU runtime could not be loaded: ${String(e)}`, { url: from });
  }
  const sha256 = Array.from(new Uint8Array(await crypto.subtle.digest("SHA-256", bytes)), (x) => x.toString(16).padStart(2, "0")).join("");
  if (sha256 !== WEBGPU_SHA256) throw new DepzError(ErrorCode.DownloadFailed, "the WebGPU runtime is not the file this version was made with", { url: from, sha256 });
  return bytes;
}
