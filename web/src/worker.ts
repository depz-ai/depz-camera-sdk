// SPDX-License-Identifier: Apache-2.0
// The SDK's worker: the core and the network, one request after the other; a second one of the same
// does the recalibration. Internal.
import createDepzWeb from "../wasm/out/depz_web.mjs";
import { modelOf, type ModelRecord } from "./catalog.ts";
import { Core, type RecordingFrame } from "./core.ts";
import { type EngineName, slowWebgpu } from "./engine.ts";
import { DepzError, ErrorCode, recordOfError } from "./errors.ts";
import { EveryPicture, greyPicture, type Look, readStrip, StartReader } from "./firstFrames.ts";
import { loadModel } from "./models.ts";
import { enginesFor, firstOf, type NetworkLink } from "./networkLink.ts";
import { throwIfStopped } from "./stop.ts";
import { restIsBlank, type TiledMode, untile } from "./tiles.ts";
import type { Work } from "./progress.ts";
import type { Cancel, FloatMap, Picture, RawPicture, Reply, Request, Requests, Result, Setup } from "./protocol.ts";

const scope = self as unknown as { postMessage(m: Reply, transfer?: Transferable[]): void; onmessage: ((e: MessageEvent<Request | Cancel>) => void) | null };

const PATIENCE_MS = 300; // how long another setup waits for the run of the network it does not want any more
const DROPPED = new DepzError(ErrorCode.Aborted, "another setup was asked for");
const FOREIGN_PICTURES = 30; // one after the other: the camera sends something else

let core: Core | null = null;
let setup: Setup = { method: "none", engine: "wasm", modelIndex: null, webgpuRuntimeUrl: null, view: null, points: false };
let network: { key: string; engine: EngineName; net: NetworkLink } | null = null;
let took: { key: string; engine: EngineName } | null = null; // what the setup's network runs on, also while it is gone
let run: Promise<unknown> | null = null; // the network's, while it is not over
let canvasOf = "";
let canvas: Result["canvas"] = null;
let calibrationSet = false;
let model = "", focal = 0; // the second worker's: of the last picture
let own = false; // the recording's own calibration is in force, and followed
let size: [number, number] = [0, 0]; // the camera's pictures, both eyes side by side
let start = new StartReader(0, 0, false, () => false);
let every: EveryPicture<VideoFrame> | null = null;
let sends = false; // the camera's firmware is known to send the calibration there
let tiled: TiledMode | null = null;
let foreign = 0;
let taken = 0; // raw pictures so far
let paper: OffscreenCanvasRenderingContext2D | null = null;

function theCore(): Core {
  if (core === null) throw new DepzError(ErrorCode.InvalidState, "the worker is not ready");
  return core;
}

function pixels(bitmap: ImageBitmap): ImageData {
  const { width, height } = bitmap;
  if (paper === null || paper.canvas.width !== width || paper.canvas.height !== height) {
    paper = new OffscreenCanvas(width, height).getContext("2d", { willReadFrequently: true, alpha: false });
    if (paper === null) throw new DepzError(ErrorCode.Internal, "the browser gives no canvas");
  }
  paper.drawImage(bitmap, 0, 0);
  bitmap.close();
  return paper.getImageData(0, 0, width, height);
}

/** The camera's picture with both eyes side by side; null: not one of the mode it was opened in. */
function pair(bitmap: ImageBitmap): { data: Uint8ClampedArray; width: number; height: number } | null {
  const im = pixels(bitmap);
  if (tiled === null) return im;
  if (im.width !== tiled.width || im.height !== tiled.height || !restIsBlank(im.data, tiled)) return null;
  return { data: untile(im.data, tiled), width: tiled.pairWidth, height: tiled.pairHeight };
}

/** Whether this picture of a stream's start carries the calibration's strip: nobody gets it. */
function leftOut(im: { data: Uint8ClampedArray; width: number; height: number }, s = start): boolean {
  if (!s.looking) return false;
  const out = s.note(readStrip(im.data, im.width, im.height, [size], s.loose));
  if (s.gaveUp) console.warn("the camera does not stop sending its calibration in the pictures: they are shown as they are");
  return out;
}

const found = (s = start): Look => ({ result: s.result, record: s.record, pictures: s.pictures, pieces: s.pieces });

/** One of `every`'s pictures, for the start it came in: the next one can have begun meanwhile. */
async function lookAt(p: VideoFrame, s: StartReader): Promise<Look> {
  try {
    const im = await greyPicture(p) ?? pair(await createImageBitmap(p));
    if (im) leftOut(im, s);
  } catch { s.note(null); } finally { p.close(); }
  return found(s);
}

function picture(kind: "rectifiedLeft" | "rectifiedRight" | "raw"): Picture | null {
  const im = theCore().rgba(kind);
  return im && { width: im.width, height: im.height, data: new Uint8ClampedArray(im.data as Uint8Array) };
}

function floats(kind: "depth" | "pointCloud"): FloatMap | null {
  const im = theCore().image(kind);
  return im && { width: im.width, height: im.height, data: new Float32Array(im.data as Float32Array) };
}

const presetOf = (s: Setup): ModelRecord | null => (s.method === "fast" || s.method === "balanced" || s.method === "accurate" ? modelOf(s.method) : null);
const networkKey = (s: Setup): string | null => { const m = presetOf(s); return m && `${m.file} ${s.engine}`; };

const tell = (work: Work): void => scope.postMessage({ work });

/** The setup's network, made when it is not there; the former one is let go once the new one runs. */
async function networkOf(s: Setup, signal: AbortSignal | null = null): Promise<{ engine: EngineName; net: NetworkLink }> {
  const m = presetOf(s)!, key = networkKey(s)!;
  if (network?.key !== key) {
    const bytes = await loadModel(m, s.modelIndex, tell, signal);
    const made = await firstOf(await enginesFor(s.engine, m.preset, took?.key === key ? took.engine : null, slowWebgpu), bytes, s.webgpuRuntimeUrl, tell, signal);
    network?.net.end(DROPPED);
    network = { key, ...made };
    took = { key, engine: made.engine };
  }
  return network;
}

/** Another network, or none, is asked for: a run of the present one that is not over soon is ended with
 * it (Accurate on the processor takes half a minute). Should the new setup be refused, it is made again. */
function dropRunFor(s: Setup): void {
  const now = run;
  if (now === null || networkKey(s) === network?.key) return;
  setTimeout(() => {
    if (run !== now) return;
    network?.net.end(DROPPED);
    network = null;
  }, PATIENCE_MS);
}

/** The canvas for the setup and the frame's size; made again when one of them changed. */
function fit(c: Core): void {
  const raw = c.image("raw")!;
  let w = 640, h = 360;
  const preset = presetOf(setup);
  if (preset !== null) {
    ({ width: w, height: h } = preset);
  } else {
    const eyeW = raw.width / 2;
    if (eyeW <= 640 || setup.method === "none") { w = Math.floor(eyeW); h = raw.height; } else { h = Math.round((raw.height * 640) / eyeW); }
  }
  const key = JSON.stringify([w, h, raw.width, raw.height, setup.view]);
  if (key === canvasOf) return;
  canvas = c.setCanvas(w, h, setup.view);
  canvasOf = key;
}

async function process(f: { index: number; ptsUs: number }): Promise<Result> {
  const c = theCore(), t0 = performance.now();
  taken++;
  const out: Result = {
    eof: false, skipped: false, index: f.index, ptsUs: f.ptsUs, left: null, right: null, depth: null, points: null, canvas: null, engine: null,
    milliseconds: { rectify: 0, depth: 0, total: 0 },
  };
  if (!calibrationSet) { // the pictures as the camera sends them, until its calibration is known
    out.left = picture("raw");
    out.milliseconds.total = performance.now() - t0;
    return out;
  }
  const net = presetOf(setup) && await networkOf(setup); // gone when a setup was refused after its run had been ended
  fit(c);
  c.rectify();
  const t1 = performance.now();
  out.milliseconds.rectify = t1 - t0;
  if (c.image("rectifiedRight") !== null && setup.method !== "none") {
    if (setup.method === "sgbm" || setup.method === "stereo-bm") {
      c.match(setup.method);
    } else {
      const { inputs, outputName } = c.networkInputs(modelOf(setup.method).family);
      try {
        const running = run = net!.net.run(inputs, outputName), o = await running;
        c.networkOutput(o.data, o.shape);
      } catch (e) {
        if (e === DROPPED) return nothing({ index: f.index, ptsUs: f.ptsUs });
        if (e instanceof DepzError && e.code === ErrorCode.EngineDeviceLost) { // it gives no answer any more: the next picture makes another, on the same engine
          net!.net.end(e);
          if (network === net) network = null;
        }
        throw e;
      } finally {
        run = null;
      }
    }
    out.depth = floats("depth");
    if (setup.points) { c.pointCloud(); out.points = floats("pointCloud"); }
    out.milliseconds.depth = performance.now() - t1;
  }
  out.canvas = canvas;
  out.engine = net?.engine ?? null;
  out.left = picture("rectifiedLeft");
  out.right = picture("rectifiedRight");
  out.milliseconds.total = performance.now() - t0;
  return out;
}

const nothing = (o: Partial<Result>): Result => ({
  eof: false, skipped: true, index: -1, ptsUs: 0, left: null, right: null, depth: null, points: null, canvas: null, engine: null,
  milliseconds: { rectify: 0, depth: 0, total: 0 }, ...o,
});

const handlers: { [K in keyof Requests]: (a: Requests[K][0], signal: AbortSignal) => Promise<Requests[K][1]> | Requests[K][1] } = {
  async init() {
    core ??= new Core(await createDepzWeb({ locateFile: () => new URL("../wasm/out/depz_web.wasm", import.meta.url).href }));
    return null;
  },
  opened(a) {
    size = [a.width, a.height];
    tiled = a.tiled;
    foreign = 0;
    sends = a.sends;
    start = new StartReader(...size, sends, (record) => theCore().camera({ label: a.label, record }).calibration !== null);
    every?.end();
    const s = start;
    every = a.every && new EveryPicture(a.every, (p) => lookAt(p, s));
    calibrationSet = false;
    canvasOf = "";
    return null;
  },
  seen({ ms }) {
    return every === null ? null : every.seen(ms);
  },
  camera(a) {
    return theCore().camera(a);
  },
  look({ bitmap }) {
    const im = bitmap && pair(bitmap);
    if (im) leftOut(im); else if (bitmap) start.note(null); else { every?.end(); start.stop(); }
    return { foreign: bitmap !== null && im === null, ...found() };
  },
  recording({ file }) {
    const info = theCore().openRecording(file);
    canvasOf = "";
    return info;
  },
  calibration({ calibration }) {
    const info = theCore().setCalibration(calibration);
    calibrationSet = true;
    own = calibration === null;
    canvasOf = "";
    return info;
  },
  async setup(s, signal) {
    throwIfStopped(signal);
    const engine = presetOf(s) === null ? null : (await networkOf(s, signal)).engine;
    setup = s;
    return engine;
  },
  async step({ seek }) {
    const c = theCore();
    if (seek !== null) c.seek(seek);
    const f: RecordingFrame | null = c.nextFrame();
    if (f === null) return nothing({ eof: true });
    if (f.calibrationChanged && own) { c.setCalibration(null); canvasOf = ""; }
    if (!f.decoded) return nothing({ index: f.index, ptsUs: f.ptsUs });
    return process(f);
  },
  async frame({ bitmap }) {
    const im = pair(bitmap);
    if (im === null) { // a damaged one is left out
      if (++foreign >= FOREIGN_PICTURES) throw new DepzError(ErrorCode.NoFrames, "the camera's pictures are not of the mode it was opened in");
      return nothing({});
    }
    foreign = 0;
    if (leftOut(im)) return nothing({});
    theCore().frame(im.data, im.width, im.height);
    return process({ index: -1, ptsUs: 0 });
  },
  raw({ after }) {
    if (taken <= after || !calibrationSet) return null;
    const im = theCore().image("raw");
    const model = presetOf(setup)?.family ?? "";
    return im && { number: taken, width: im.width, height: im.height, data: new Uint8Array(im.data as Uint8Array), model, focal: canvas?.fx ?? 0 };
  },
  recalOpen(a) {
    return theCore().recalOpen(a);
  },
  recalStep({ picture: p }) {
    if (p) [model, focal] = [p.model, p.focal];
    return theCore().recalStep(p, model, focal);
  },
  recalAsk({ what }) {
    return theCore().recalAsk(what);
  },
};

let queue: Promise<void> = Promise.resolve();
const running = new Map<number, AbortController>();
scope.onmessage = ({ data }) => {
  if ("cancel" in data) { running.get(data.cancel)?.abort(); return; } // not after what runs: it is to end that
  const stop = new AbortController();
  running.set(data.id, stop);
  if (data.op === "setup") dropRunFor(data.args);
  queue = queue.then(async () => {
    try {
      const result = await (handlers[data.op] as (a: unknown, signal: AbortSignal) => unknown)(data.args, stop.signal);
      const r = result as Partial<Result> | null, transfer: Transferable[] = [];
      for (const im of [r?.left, r?.right, r?.depth, r?.points]) if (im) transfer.push(im.data.buffer);
      if (data.op === "raw" && result !== null) transfer.push((result as RawPicture).data.buffer);
      scope.postMessage({ id: data.id, result }, transfer);
    } catch (e) {
      scope.postMessage({ id: data.id, error: recordOfError(e) });
    } finally {
      running.delete(data.id);
    }
  });
};
