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

// onnxruntime-web on WebGPU turns the pictures round before and after each convolution, to have the channels last. That
// step is wrong on Qualcomm's graphics processors (a Galaxy S22's Adreno 730; others report an Adreno 660: their driver
// makes something else of its shader): the depth was 21 to 52 pixels of disparity off, and nothing said so. With the
// channels first it is not needed; that is slower, up to two and a half times. So the quick layout is only for the graphics cards the
// depth was compared on (tests/engines.mjs), and every other one, one without a name too, gets the other.
// Not on the list though exact in both ways: Intel "xe-lpg" (Arrow Lake, Chrome 158, Linux, the 12 pairs of tests/engines.mjs; Fast
// takes 46 to 50 ms in the slower way, about 36 in the quick one), for its driver on Windows is another one and was not compared.
/** `vendor` and `architecture` as the browser names them (GPUAdapterInfo); null: every architecture of the vendor. */
const QUICK_LAYOUT_COMPARED: Readonly<Record<string, readonly string[] | null>> = { nvidia: null, apple: null };
/** Of the browser's GPUAdapterInfo. Our own shape: the package's .d.ts must not need @webgpu/types. */
type Card = { readonly vendor?: string; readonly architecture?: string } | null | undefined;

export function quickLayout(card: Card): boolean {
  const vendor = card?.vendor?.toLowerCase() ?? "";
  if (!Object.hasOwn(QUICK_LAYOUT_COMPARED, vendor)) return false;
  return QUICK_LAYOUT_COMPARED[vendor]?.includes(card?.architecture?.toLowerCase() ?? "") ?? true;
}

type SessionOptions = import("onnxruntime-web").InferenceSession.SessionOptions;

/** How ONNX Runtime Web opens a model; `card`: the graphics card it is for. */
export function sessionOptions(engine: OrtEngine, model: Uint8Array, card: Card): SessionOptions {
  if (engine === "wasm") return { executionProviders: ["wasm"] };
  return {
    executionProviders: [{ name: "webgpu", preferredLayout: quickLayout(card) ? "NHWC" : "NCHW" }],
    ...(hasActivationsInARow(model) ? ONE_BY_ONE : {}),
  };
}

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

/** Whether WebGPU would run in its slower way here: the card is not one of the compared ones, or there is none to ask. */
export async function slowWebgpu(): Promise<boolean> {
  const adapter = await globalThis.navigator?.gpu?.requestAdapter().catch(() => null); // as the runtime asks for its own
  return !quickLayout(adapter?.info);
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
    if (engine === "wasm") return new OrtNetwork(ort, await ort.InferenceSession.create(model, sessionOptions(engine, model, null)), null);
    const asked = (await navigator.gpu.requestAdapter())?.info; // as the runtime asks for its own
    let session = await ort.InferenceSession.create(model, sessionOptions(engine, model, asked));
    const device = (await ort.env.webgpu.device) as GPUDevice;
    if (quickLayout(asked) !== quickLayout(device.adapterInfo)) { // a computer with two cards: the runtime took the other one
      await session.release();
      session = await ort.InferenceSession.create(model, sessionOptions(engine, model, device.adapterInfo));
    }
    return new OrtNetwork(ort, session, device);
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
