// SPDX-License-Identifier: Apache-2.0
// The networks, each on the engine that was asked for by name: ONNX Runtime Web for "webgpu" and "wasm", shaders of our
// own for "webgl" (webgl.ts). An engine that cannot run is an error; no other one is taken in its place.
import { DepzError, ErrorCode } from "./errors.ts";
import type { NetworkInput } from "./core.ts";
import { hasActivationsInARow } from "./onnx.ts";
import { webgpuRuntime } from "./runtime.ts";

/** "webgpu" and "webgl": the graphics card; "wasm": the processor. "webgl" runs the model Fast only. */
export type EngineName = "webgpu" | "webgl" | "wasm";
type OrtEngine = Exclude<EngineName, "webgl">;
interface Output { data: Float32Array; shape: readonly number[] }
interface Running { run(inputs: readonly NetworkInput[], outputName: string | null): Promise<Output>; close(): void | Promise<void> }

// onnxruntime-web 1.31.1 on WebGPU puts an activation into the convolution before it, and then a second one in the
// first one's place, which is lost: Accurate computed tanh(x) for tanh(leakyRelu(x)), and on some pictures 43 % of the
// depth was more than 10 % off. Mended in its later versions (their pull request 33666): not needed with one of those.
// Only for a model with such a pair: without this step Balanced takes 5 % longer on an Intel graphics processor.
const ONE_BY_ONE = { extra: { optimization: { disable_specified_optimizers: "ConvActivationFusion" } } };

type Ort = typeof import("onnxruntime-web");
let loaded: { engine: OrtEngine; ort: Ort } | null = null;

/** Why WebGPU does not run here, or null. A software adapter is not the graphics card asked for. */
export async function webgpuProblem(): Promise<string | null> {
  if (typeof navigator === "undefined" || !("gpu" in navigator) || !navigator.gpu) return "this browser has no WebGPU";
  const adapter = await navigator.gpu.requestAdapter({ powerPreference: "high-performance" }).catch(() => null);
  if (adapter === null) return "WebGPU found no graphics card";
  if (adapter.info?.isFallbackAdapter) return "WebGPU offers a software adapter only";
  return null;
}

async function runtime(engine: OrtEngine, url: string | null): Promise<Ort> {
  if (loaded?.engine === engine) return loaded.ort;
  const ort = (engine === "webgpu" ? await import("../runtime/ort.webgpu.mjs") : await import("onnxruntime-web/wasm")) as unknown as Ort;
  ort.env.wasm.numThreads = 1; // no threads: a page needs no special headers
  if (engine === "webgpu") ort.env.wasm.wasmBinary = await webgpuRuntime(url);
  ort.env.logLevel = "error";
  loaded = { engine, ort };
  return ort;
}

/** A model in ONNX Runtime Web. */
class OrtNetwork implements Running {
  private readonly ort: Ort;
  private readonly session: import("onnxruntime-web").InferenceSession;

  private readonly device: GPUDevice | null; // of "webgpu"

  private constructor(ort: Ort, session: import("onnxruntime-web").InferenceSession, device: GPUDevice | null) {
    this.ort = ort;
    this.session = session;
    this.device = device;
  }

  static async open(engine: OrtEngine, model: Uint8Array, runtimeUrl: string | null): Promise<OrtNetwork> {
    const ort = await runtime(engine, runtimeUrl);
    const session = await ort.InferenceSession.create(model, {
      executionProviders: [engine], ...(engine === "webgpu" && hasActivationsInARow(model) ? ONE_BY_ONE : {}),
    });
    return new OrtNetwork(ort, session, engine === "webgpu" ? ((await ort.env.webgpu.device) as GPUDevice) : null);
  }

  /** Whether a run failed because the browser took the graphics card away. The runtime's error names a buffer then, not
   * the device, and may come before the device itself says so. */
  private async lost(): Promise<boolean> {
    if (this.device === null) return false;
    return Promise.race([this.device.lost.then(() => true), new Promise<boolean>((ok) => setTimeout(ok, 1000, false))]);
  }

  async run(inputs: readonly NetworkInput[], outputName: string | null): Promise<Output> {
    const names = this.session.inputNames;
    if (names.length !== inputs.length) throw new DepzError(ErrorCode.Internal, "the network's inputs are not the model's");
    const feeds: Record<string, import("onnxruntime-web").Tensor> = {};
    inputs.forEach((t, i) => { feeds[names[i]] = new this.ort.Tensor("float32", t.data, t.shape); });
    try {
      const wanted = outputName ?? this.session.outputNames[0], out = (await this.session.run(feeds, [wanted]))[wanted];
      const data = (await out.getData()) as Float32Array;
      out.dispose();
      return { data, shape: out.dims };
    } catch (e) {
      if (!(await this.lost())) throw e;
      throw new DepzError(ErrorCode.EngineDeviceLost, "the browser took the graphics card away from the page (the WebGPU device is lost): its driver was started again", { engine: "webgpu" });
    }
  }

  close(): Promise<void> {
    return this.session.release();
  }
}

export class Network {
  readonly engine: EngineName;
  private readonly net: Running;

  private constructor(engine: EngineName, net: Running) {
    this.engine = engine;
    this.net = net;
  }

  static async open(engine: EngineName, model: Uint8Array, runtimeUrl: string | null = null): Promise<Network> {
    if (engine !== "webgpu" && engine !== "webgl" && engine !== "wasm") throw new DepzError(ErrorCode.InvalidArgument, `no such engine: ${String(engine)}`, { engine });
    if (engine === "webgpu") {
      const why = await webgpuProblem();
      if (why !== null) throw new DepzError(ErrorCode.Unavailable, why, { engine });
    }
    try {
      return new Network(engine, engine === "webgl" ? await (await import("./webgl.ts")).WebglNetwork.open(model) : await OrtNetwork.open(engine, model, runtimeUrl));
    } catch (e) {
      if (e instanceof DepzError) throw e;
      throw new DepzError(ErrorCode.EngineBuildFailed, `the engine "${engine}" could not be made: ${textOf(e)}`, { engine });
    }
  }

  /** The inputs are not to change until it is over. */
  async run(inputs: readonly NetworkInput[], outputName: string | null): Promise<Output> {
    try {
      return await this.net.run(inputs, outputName);
    } catch (e) {
      if (e instanceof DepzError) throw e;
      throw new DepzError(ErrorCode.Internal, `a run on "${this.engine}" failed: ${textOf(e)}`, { engine: this.engine });
    }
  }

  async close(): Promise<void> {
    await this.net.close();
  }
}

function textOf(e: unknown): string {
  return (e instanceof Error ? e.message : String(e)).split("\n")[0].slice(0, 300);
}
