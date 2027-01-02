// SPDX-License-Identifier: Apache-2.0
// @depz/camera-sdk-web: DEPZ cameras and recordings in a web page. The pictures are worked on in
// this page alone and never leave it; the website is asked for a calibration by the camera's
// serial and for a model's file, no more.
//
//   const [camera] = await listCameras();
//   const pipeline = await openCamera(camera, { method: "fast" });
//   pipeline.onFrame = (f) => draw(f.left, f.depth);
//   await pipeline.close();
import { correctionKeyOf, findCalibration, isCalibrationMissing, type CalibrationSource, type CalibrationWeb } from "./calibration.ts";
import { enginesOf, firefoxLinuxMode, isHeldBack, modelOf, MODELS, sendsCalibration, stereoModes, type ModelRecord, type ModeRecord, type Preset } from "./catalog.ts";
import type {
  CalibrationInfo, CameraAnswer, CameraEvidence, CanvasInfo, RecalibrationMode, RecalibrationProfile, RecalibrationStatus, RecordingInfo, ViewRequest,
} from "./core.ts";
import { webgpuProblem, type EngineName } from "./engine.ts";
import { webglProblem } from "./webglContext.ts";
import { DepzError, ErrorCode, errorCodeName, errorOfRecord } from "./errors.ts";
import { type FirstPictures, type Look, readStarts, type Start } from "./firstFrames.ts";
import { checkCameraAccess, checkPlatform, onAndroid, onFirefox, onFirefoxLinux } from "./platform.ts";
import { type Correction, Recalibration } from "./recalibration.ts";
import { type ProgressListener, setProgress, Teller, type Work } from "./progress.ts";
import { cancelled, stoppable, throwIfStopped } from "./stop.ts";
import type { TiledMode } from "./tiles.ts";
import type { DepthMethod, EngineChoice, FloatMap, Op, Picture, Reply, Requests, Result, Setup } from "./protocol.ts";

export { checkCameraAccess, checkPlatform, DepzError, enginesOf, ErrorCode, errorCodeName, modelOf, MODELS, onAndroid, Recalibration, setProgress, stereoModes, onFirefoxLinux, webglProblem, webgpuProblem };
export type {
  CalibrationInfo, CalibrationSource, CalibrationWeb, CameraAnswer, CanvasInfo, DepthMethod, EngineChoice, EngineName, FloatMap, ModelRecord, ModeRecord, Picture,
  Preset, RecalibrationMode, RecalibrationProfile, RecalibrationStatus, RecordingInfo, ViewRequest,
};

export type { ProgressDetail, ProgressEvent, ProgressListener, ProgressState, ProgressStep } from "./progress.ts";

/** A camera as the browser names it. */
export interface CameraInfo {
  readonly deviceId: string;
  readonly label: string;
  /** false: the browser hides the camera's name (Android): its first pictures tell which it is. */
  readonly isNamed: boolean;
}

/** One frame: the straightened pair and what was measured on it. */
export interface FramePacket {
  /** In a recording; -1: a camera. */
  readonly index: number;
  readonly ptsUs: number;
  /** RGBA. Without a calibration `left` is the whole picture as the camera sends it. */
  readonly left: Picture | null;
  readonly right: Picture | null;
  /** Metres; 0: no depth there. */
  readonly depth: FloatMap | null;
  /** x, y, z in metres of every pixel of `depth` (options.points). */
  readonly points: FloatMap | null;
  readonly canvas: CanvasInfo | null;
  /** What the depth model ran on; null: no model did. */
  readonly engine: EngineName | null;
  readonly milliseconds: { readonly rectify: number; readonly depth: number; readonly total: number };
}

export interface PipelineOptions extends CalibrationWeb {
  /** How depth is made. Default "none": the straightened pair. */
  method?: DepthMethod;
  /** What runs a preset's network. One that is named runs it or the call fails: no other is taken. "webgl" runs "fast"
   * only. Default "auto": the first that runs here when the network is made: WebGPU, WebGL ("fast" only), the processor, and
   * WebGL before WebGPU on a graphics card that gets WebGPU's slower way only. `pipeline.engine` says which, and the pipeline
   * keeps it. */
  engine?: EngineChoice;
  /** The person has accepted the licence of a model with `asksConsent`. */
  acceptLicence?: boolean;
  points?: boolean;
  /** The window of a wide-angle camera. */
  view?: ViewRequest | null;
  /** Online recalibration, in a worker of its own: "continuous" measures and corrects, "manual" measures
   * and corrects on `pipeline.recalibration.trigger()`, "off" only watches. Default: "continuous" for a
   * camera; for a recording none runs until this is given or `startRecalibration()` is called. */
  recalibration?: RecalibrationMode;
  /** "light": a fifth of the work, a measurement every 10 s. Default "normal". */
  recalibrationProfile?: RecalibrationProfile;
  /** A mirror of the models: "<modelIndex>/<file>" is asked. */
  modelIndex?: string | null;
  /** Another address of the WebGPU runtime (runtime/ort.webgpu.wasm.gz, or unpacked). Default: the package's own. */
  webgpuRuntimeUrl?: string | null;
  /** What takes time, as events: the camera opens, the model's file is loaded (bytes), the engine is made ready, the first
   * picture is awaited. Default: the function of `setProgress`. */
  onProgress?: ProgressListener;
  /** Cancels the call it is given to, which then fails with `aborted`; a pipeline that is open already goes on as it was. What
   * is loaded of a model is kept for the next time. */
  signal?: AbortSignal;
}
export interface CameraOptions extends PipelineOptions {
  /** Both eyes side by side. Default 1280 x 360; in Firefox on Linux the one size of `stereoModes`. */
  width?: number;
  height?: number;
  fps?: number;
}
export interface RecordingOptions extends PipelineOptions {
  /** Begins again at the end. Default false. */
  loop?: boolean;
  /** Every frame, as fast as it goes, in place of the recording's own pace. */
  everyFrame?: boolean;
}

/** The DEPZ cameras; none is an ordinary answer, above all on an Android phone (`onAndroid()`: many
 * show a page their own cameras only). Asks the person for access when the browser has not yet. */
export async function listCameras(): Promise<CameraInfo[]> {
  checkCameraAccess();
  const videos = async (): Promise<MediaDeviceInfo[]> => (await navigator.mediaDevices.enumerateDevices()).filter((d) => d.kind === "videoinput");
  let found = await videos();
  if (found.length > 0 && found.every((d) => d.label === "")) {
    const s = await navigator.mediaDevices.getUserMedia({ video: true }).catch((e: unknown) => { throw cameraError(e, ""); });
    try {
      found = await videos();
    } finally {
      for (const t of s.getTracks()) t.stop();
    }
  }
  const hidden = onAndroid();
  return found
    .map((d) => ({ deviceId: d.deviceId, label: d.label, isNamed: /\bDEPZ\b/.test(d.label) }))
    .filter((c) => c.isNamed || (hidden && /external/i.test(c.label)));
}

const modeNotOffered = (details: Record<string, unknown>): DepzError =>
  new DepzError(ErrorCode.ModeNotOffered, "the camera or the browser does not offer this picture size", onFirefoxLinux() ? { reason: "firefox_linux", ...details } : details);

function cameraError(e: unknown, label: string): DepzError {
  const name = e instanceof Error ? e.name : "", details = { camera: label, browser: name };
  if (e instanceof DepzError) return e;
  if (name === "NotAllowedError" || name === "SecurityError") return new DepzError(ErrorCode.CameraPermissionDenied, "the page was not given access to the camera", details);
  if (name === "NotReadableError" || name === "AbortError") return new DepzError(ErrorCode.CameraBusy, "the camera did not open: another program may hold it", details);
  if (name === "OverconstrainedError" && (e as OverconstrainedError).constraint !== "deviceId")
    return modeNotOffered(details);
  if (name === "NotFoundError" || name === "OverconstrainedError") return new DepzError(ErrorCode.CameraNotFound, "the camera is not attached", details);
  return new DepzError(ErrorCode.Internal, String(e), details);
}

class WorkerLink {
  onWork: ((w: Work) => void) | null = null;
  private readonly worker: Worker;
  private readonly waiting = new Map<number, { ok: (r: never) => void; fail: (e: DepzError) => void }>();
  private next = 1;
  private over: DepzError | null = null;

  constructor() {
    this.worker = new Worker(new URL("./worker.ts", import.meta.url), { type: "module" });
    this.worker.onmessage = ({ data }: MessageEvent<Reply>) => {
      if ("work" in data) { this.onWork?.(data.work); return; }
      const w = this.waiting.get(data.id);
      this.waiting.delete(data.id);
      if ("error" in data) w?.fail(errorOfRecord(data.error));
      else w?.ok(data.result as never);
    };
    this.worker.onerror = (e) => this.end(new DepzError(ErrorCode.Internal, `the SDK's worker failed: ${e.message || "it did not load"}`));
  }

  ask<K extends Op>(op: K, args: Requests[K][0], transfer: Transferable[] = [], signal?: AbortSignal): Promise<Requests[K][1]> {
    const id = this.next++, cancel = (): void => this.worker.postMessage({ cancel: id });
    const answer = new Promise<Requests[K][1]>((ok, fail) => {
      if (this.over !== null) { fail(this.over); return; } // an ended worker would never answer
      this.waiting.set(id, { ok: ok as (r: never) => void, fail });
      try {
        this.worker.postMessage({ id, op, args }, transfer);
      } catch (e) { // the browser cannot copy it: a function among the options, for example
        this.waiting.delete(id);
        fail(new DepzError(ErrorCode.InvalidArgument, `not a value that can be given to the SDK's worker: ${e instanceof Error ? e.message : String(e)}`));
      }
    });
    if (signal === undefined) return answer;
    if (signal.aborted) cancel(); else signal.addEventListener("abort", cancel, { once: true });
    return answer.finally(() => signal.removeEventListener("abort", cancel));
  }

  end(why: DepzError): void {
    this.over ??= why;
    this.worker.terminate();
    for (const w of this.waiting.values()) w.fail(why);
    this.waiting.clear();
  }
}

const CLOSED = new DepzError(ErrorCode.Aborted, "the pipeline was closed");
const FOREIGN_FIRST = 5; // the first ones may be damaged
const wait = (ms: number): Promise<void> => new Promise((r) => setTimeout(r, ms));

/** A camera or a recording being shown. `onFrame` gets the newest frame; when the page or the
 * network is slower than the source, the frames between are left out. */
export abstract class Pipeline {
  /** What it throws is the page's own error: the browser reports it (`window.onerror`), and the next frame comes. */
  onFrame: ((f: FramePacket) => void) | null = null;
  /** The recording ended, or the source failed: no more frames come. */
  onEnd: ((e: DepzError | null) => void) | null = null;

  /** @internal */
  protected readonly link: WorkerLink;
  /** @internal */
  protected options: PipelineOptions;
  /** @internal */
  protected closed = false;
  private _calibration: CalibrationInfo | null = null;
  private _recalibration: Recalibration | null = null;
  private second: WorkerLink | null = null;
  private _engine: EngineName | null = null;
  private since: number | null = null;
  private changing: Promise<unknown> = Promise.resolve();
  private teller: Teller;
  private first: "to come" | "awaited" | "there" = "to come"; // the first frame

  /** @internal */
  constructor(link: WorkerLink, { signal: _, ...options }: PipelineOptions, teller = new Teller(options.onProgress)) {
    this.link = link;
    this.options = options;
    this.teller = teller;
    link.onWork = (w) => {
      if (w[0] === "begin") this.teller.finish("stopped"); // the wait for the first frame, when its network is made again
      const made = w[0] === "end" && this.teller.step === "prepare";
      this.teller.do(w);
      if (made) this.awaitFirst();
    };
  }

  /** @internal The first frame is waited for from now on; nothing once it was there. */
  protected awaitFirst(begins = false): void {
    if (begins && this.first === "to come") this.first = "awaited";
    if (this.first === "awaited" && this.teller.step === null) this.teller.begin("picture", "");
  }

  /** null: no source gave one; the pictures are shown as the camera sends them. */
  get calibration(): CalibrationInfo | null {
    return this._calibration;
  }

  /** Since when a picture is being worked on (as `performance.now()` counts); null: none is. "accurate" on the
   * processor takes half a minute for one. */
  get busySince(): number | null {
    return this.since;
  }

  /** @internal */
  protected async work(picture: Promise<Result>): Promise<Result> {
    this.since = performance.now();
    try { return await picture; } finally { this.since = null; }
  }

  /** Another method, engine, view ... from the next frame on. The picture being worked on is not waited for
   * when its network is another one and takes long: that picture is left out. What cannot run is refused and
   * everything stays as it was. Changes asked for at once are made one after the other. */
  configure({ signal, ...change }: Partial<PipelineOptions>): Promise<void> {
    const made = this.changing.then(async () => {
      const o = { ...this.options, ...change }, setup = setupOf(o);
      throwIfStopped(signal);
      this.teller.finish("stopped"); // the wait for the first frame
      const teller = this.teller = new Teller(o.onProgress), hush = (): void => teller.silence();
      signal?.addEventListener("abort", hush, { once: true });
      try {
        this._engine = await this.link.ask("setup", setup, [], signal);
        this.options = o;
        if (this.since !== null) this.since = performance.now(); // the next picture has waited until now
      } finally {
        signal?.removeEventListener("abort", hush);
        if (!this.closed) {
          this.teller = new Teller(this.options.onProgress);
          this.awaitFirst();
        }
      }
    });
    this.changing = made.catch(() => undefined);
    return made;
  }

  /** What the depth model runs on; null: the method has none. */
  get engine(): EngineName | null {
    return this._engine;
  }

  /** null: none runs (no stereo calibration, or a recording it was not asked for). */
  get recalibration(): Recalibration | null {
    return this._recalibration;
  }

  /** @internal What the recalibration starts from; null: nothing to recalibrate. */
  protected abstract base(): { calibration: object; eyeWidth: number; isCamera: boolean; held: Correction | null; key: string | null } | null;

  /** Begins the recalibration, or changes its mode. Refused for one eye and without a calibration. */
  async startRecalibration(mode: RecalibrationMode = "continuous"): Promise<Recalibration> {
    if (this.closed) throw CLOSED; // else its worker would stay
    const profile = this.options.recalibrationProfile ?? "normal";
    if (this._recalibration !== null) {
      await this._recalibration.configure(mode, profile);
      return this._recalibration;
    }
    const base = this.base();
    if (base === null || this._calibration?.isStereo !== true)
      throw new DepzError(ErrorCode.Unavailable, "recalibration needs both eyes and a calibration", { reason: "mono" });
    const second = new WorkerLink();
    const r = new Recalibration({
      calibration: base.calibration, isCamera: base.isCamera, held: base.held, key: base.key,
      ask: (op, args, transfer) => second.ask(op, args, transfer),
      picture: (after) => this.link.ask("raw", { after }),
      apply: (c) => this.use(c),
    });
    [this.second, this._recalibration] = [second, r]; // now: a second call meanwhile finds it
    try {
      await r.begin(mode, profile, base.eyeWidth);
      return r;
    } catch (e) {
      second.end(CLOSED);
      [this.second, this._recalibration] = [null, null];
      throw e;
    }
  }

  /** @internal */
  async use(calibration: object | null): Promise<void> {
    this._calibration = await this.link.ask("calibration", { calibration });
  }

  /** @internal */
  protected give(r: Result): void {
    if (r.skipped || this.closed) return;
    if (this.first !== "there") {
      this.first = "there";
      this.teller.finish("end");
    }
    try { this.onFrame?.(r); } catch (e) { reportError(e); }
  }

  /** @internal */
  protected ended(e: unknown): void {
    if (this.closed) return;
    this.teller.finish("stopped");
    if (this.first === "awaited") this.first = "to come"; // played again, it is waited for again
    this.onEnd?.(e === null ? null : e instanceof DepzError ? e : new DepzError(ErrorCode.Internal, String(e)));
  }

  /** Stops, lets the camera go and frees the memory. */
  close(): void {
    this.closed = true;
    this.teller.silence();
    this._recalibration?.end();
    this.second?.end(CLOSED);
    this.link.end(CLOSED);
  }
}

function setupOf(o: PipelineOptions): Setup {
  const method = o.method ?? "none";
  if (method === "fast" || method === "balanced" || method === "accurate") {
    const m = modelOf(method);
    if (m.asksConsent && o.acceptLicence !== true)
      throw new DepzError(ErrorCode.ModelNotOffered, `the licence of this model is to be accepted first: ${m.licenceUrl}`, { reason: "licence", licence: m.licence, licence_url: m.licenceUrl });
    if (o.engine === "webgl" && !enginesOf(method).includes("webgl"))
      throw new DepzError(ErrorCode.ModelNotOffered, `the engine "webgl" runs the model "fast" only, not "${method}"`, { reason: "not_on_webgl", engine: o.engine, method });
  }
  return { method, engine: o.engine ?? "auto", modelIndex: o.modelIndex ?? null, webgpuRuntimeUrl: o.webgpuRuntimeUrl ?? null, view: o.view ?? null, points: o.points === true };
}

async function begin(o: PipelineOptions): Promise<WorkerLink> {
  checkPlatform();
  setupOf(o); // a refusal before anything opens
  throwIfStopped(o.signal);
  const link = new WorkerLink();
  try {
    await stoppable(o.signal, link.ask("init", null));
    return link;
  } catch (e) {
    link.end(CLOSED);
    throw e;
  }
}

/** Loads a model and makes its network once, before any camera is there: an app's first screen. The next `openCamera` finds the
 * file in this browser, and the browser what it made for the graphics card. An engine that is named runs it or the call fails. */
export async function prepareModel(method: Preset, options: Pick<PipelineOptions, "engine" | "acceptLicence" | "modelIndex" | "webgpuRuntimeUrl" | "onProgress" | "signal"> = {}): Promise<void> {
  if (!MODELS.some((m) => m.preset === method)) throw new DepzError(ErrorCode.InvalidArgument, `not a model: ${String(method)}`, { method });
  const setup = setupOf({ ...options, method });
  throwIfStopped(options.signal);
  checkPlatform();
  const link = new WorkerLink(), teller = new Teller(options.onProgress);
  link.onWork = (w) => teller.do(w);
  try {
    await stoppable(options.signal, link.ask("setup", setup));
  } finally {
    teller.silence();
    link.end(CLOSED);
  }
}

/** A recording being played. */
export class RecordingPipeline extends Pipeline {
  readonly recording: RecordingInfo;
  private readonly loop: boolean;
  private readonly every: boolean;
  private paused = false;
  private seekTo: number | null = null;
  private running: Promise<void> | null = null;

  /** @internal */
  constructor(link: WorkerLink, options: RecordingOptions, recording: RecordingInfo) {
    super(link, options);
    this.recording = recording;
    this.loop = options.loop === true;
    this.every = options.everyFrame === true;
  }

  /** @internal */
  protected base() {
    const { baseCalibration, width, isStereo } = this.recording;
    return baseCalibration && isStereo ? { calibration: baseCalibration, eyeWidth: width / 2, isCamera: false, held: null, key: null } : null;
  }

  get isPaused(): boolean {
    return this.paused;
  }
  /** Begins, or goes on after a pause. */
  play(): void {
    this.paused = false;
    this.go();
  }
  pause(): void {
    this.paused = true;
  }
  /** To a frame of the recording; a paused one shows it. */
  seek(index: number): void {
    this.seekTo = Math.max(0, Math.min(this.recording.frameCount - 1, Math.trunc(index)));
    this.go();
  }

  private go(): void {
    this.awaitFirst(true);
    this.running ??= this.run().catch((e: unknown) => {
      this.running = null; // the next play() or seek() tries again
      this.ended(e);
    });
  }

  private async run(): Promise<void> {
    const { frameCount, durationUs } = this.recording, step = frameCount > 1 ? durationUs / (frameCount - 1) / 1000 : 33;
    let at = -1, start: number | null = null; // the wall time of frame 0 at this pace
    while (!this.closed) {
      if (this.paused && this.seekTo === null) { start = null; await wait(20); continue; }
      let seek = this.seekTo;
      this.seekTo = null;
      if (seek !== null) start = null;
      if (!this.every && !this.paused) {
        const now = performance.now();
        start ??= now - ((seek ?? at + 1) * step);
        const due = Math.floor((now - start) / step);
        if (due > at + 1 && at + 1 < frameCount && seek === null) seek = Math.min(due, frameCount - 1); // late: the frames between are left out
        const early = start + (seek ?? at + 1) * step - now;
        if (early > 1) await wait(early);
      }
      const r = await this.work(this.link.ask("step", { seek }));
      if (r.eof) {
        if (this.loop && frameCount > 0) { this.seekTo = 0; continue; }
        this.running = null;
        this.paused = true;
        this.seekTo = 0;
        this.ended(null);
        return;
      }
      at = r.index;
      this.give(r);
    }
  }
}

/** Waits for the camera's next picture. A hidden page gets none: there the time does not run. */
function picture(video: HTMLVideoElement, camera: string): Promise<void> {
  return new Promise((ok, fail) => {
    let quiet = 0;
    const clock = setInterval(() => {
      if (document.hidden || ++quiet < 10) return;
      clearInterval(clock);
      fail(new DepzError(ErrorCode.NoFrames, "the camera sends no pictures", { camera }));
    }, 1000);
    video.requestVideoFrameCallback(() => { clearInterval(clock); ok(); });
  });
}

const UNUSABLE = 30; // pictures one after the other

/** The next picture, after `coming` when that is given. A stream that has just begun may tell of a picture
 * that cannot be read yet (Chrome on a busy computer): then the one after it. */
async function grab(video: HTMLVideoElement, camera: string, coming = picture(video, camera)): Promise<ImageBitmap> {
  for (let i = 0; ; i++) {
    await coming;
    try {
      return await createImageBitmap(video);
    } catch (e) {
      if (!(e instanceof DOMException && e.name === "InvalidStateError") || i === UNUSABLE) throw e;
    }
    coming = picture(video, camera);
  }
}

/** The time while this page is shown: a hidden one gets no pictures. */
class ShownTime {
  private hidden = 0;
  private last = performance.now();
  private wasHidden = document.hidden;
  private readonly note = (): void => {
    const now = performance.now();
    if (this.wasHidden) this.hidden += now - this.last;
    [this.last, this.wasHidden] = [now, document.hidden];
  };
  constructor() {
    document.addEventListener("visibilitychange", this.note);
  }
  readonly now = (): number => { this.note(); return this.last - this.hidden; };
  /** What it takes does not count. */
  async without<T>(what: Promise<T>): Promise<T> {
    const t = this.now();
    try { return await what; } finally { this.hidden += this.now() - t; }
  }
  /** null: not within the time. */
  async within<T>(ms: number, what: Promise<T>): Promise<T | null> {
    const until = this.now() + ms;
    for (let left = ms; left > 0; left = until - this.now()) {
      let clock: ReturnType<typeof setTimeout> | undefined;
      const r = await Promise.race([what.then((value) => ({ value })), new Promise<null>((ok) => { clock = setTimeout(ok, Math.max(left, 20), null); })]);
      clearTimeout(clock);
      if (r !== null) return r.value;
    }
    return null;
  }
  end(): void {
    document.removeEventListener("visibilitychange", this.note);
  }
}

/** A camera being shown. */
export class CameraPipeline extends Pipeline {
  readonly camera: CameraInfo;
  /** What the camera is and where its calibration came from; null until it is known. */
  identity: CameraAnswer | null = null;
  calibrationSource: CalibrationSource | null = null;
  private readonly stream: MediaStream;
  private readonly video: HTMLVideoElement;
  private readonly tiled: TiledMode | null;

  /** @internal */
  constructor(link: WorkerLink, options: CameraOptions, camera: CameraInfo, stream: MediaStream, video: HTMLVideoElement, tiled: TiledMode | null, teller: Teller) {
    super(link, options, teller);
    this.camera = camera;
    this.stream = stream;
    this.video = video;
    this.tiled = tiled;
  }

  /** The size of both eyes side by side and the rate the browser gives. */
  get mode(): { width: number; height: number; fps: number } {
    const s = this.stream.getVideoTracks()[0].getSettings();
    return { width: this.tiled?.pairWidth ?? s.width ?? 0, height: this.tiled?.pairHeight ?? s.height ?? 0, fps: s.frameRate ?? 0 };
  }

  /** @internal */
  protected base() {
    const a = this.identity, { width, height } = this.mode;
    return a?.baseCalibration
      ? { calibration: a.baseCalibration, eyeWidth: a.eyesTurned ? height : width / 2, isCamera: true, held: a.correction as Correction | null, key: correctionKeyOf(a) } : null;
  }

  /** @internal The next new picture of the camera. */
  async next(): Promise<ImageBitmap> {
    return grab(this.video, this.camera.label);
  }

  /** @internal */
  async run(): Promise<void> {
    while (!this.closed) {
      const bitmap = await this.next();
      if (this.closed) { bitmap.close(); return; }
      this.give(await this.work(this.link.ask("frame", { bitmap }, [bitmap])));
    }
  }

  /** @internal broken: fails when the camera is unplugged. The first of the two failures is the only one told. */
  begin(broken: Promise<never>): void {
    this.awaitFirst(true);
    Promise.race([this.run(), broken]).catch((e: unknown) => this.ended(e));
  }

  override close(): void {
    super.close();
    for (const t of this.stream.getTracks()) t.stop();
    this.video.srcObject = null;
  }
}

/** Opens a recording of the DEPZ viewer or SDK (.mkv): a file the person chose, or its bytes. Then play(). */
export async function openRecording(file: File | Uint8Array, options: RecordingOptions = {}): Promise<RecordingPipeline> {
  const link = await begin(options);
  const open = async (): Promise<RecordingPipeline> => {
    const p = opened = new RecordingPipeline(link, options, await link.ask("recording", { file }));
    // its calibration is read with a frame: the first
    await link.ask("step", { seek: 0 });
    await p.use(null).catch((e: unknown) => { if (!(e instanceof DepzError && e.code === ErrorCode.NoCalibration)) throw e; });
    await p.configure({});
    if (options.recalibration !== undefined && p.calibration?.isStereo) await p.startRecalibration(options.recalibration);
    throwIfStopped(options.signal);
    p.seek(0);
    p.pause();
    return p;
  };
  let opened: RecordingPipeline | null = null;
  try {
    return await stoppable(options.signal, open());
  } catch (e) {
    (opened as RecordingPipeline | null)?.close();
    link.end(CLOSED);
    throw e;
  }
}

type Wanted = MediaTrackConstraintSet & { pan?: boolean; tilt?: boolean; zoom?: boolean; resizeMode?: { exact: "none" } };

const withoutFirefoxMode = (camera: CameraInfo): DepzError => modeNotOffered({ camera: camera.label, reason: "firefox_linux_update" });

/** Firefox on Linux lists one-eye sizes only; the camera's mode for it, known by the camera's name.
 * null: a camera family without one, opened as anywhere else (and refused by the browser). */
async function firefoxMode(link: WorkerLink, camera: CameraInfo, o: CameraOptions): Promise<TiledMode | null> {
  const a = await link.ask("camera", { label: camera.label }), t = firefoxLinuxMode(a.model);
  if (a.needsFirmwareUpdate) throw new DepzError(ErrorCode.LegacyCamera, "the camera's firmware is to be updated first", { serial: a.serial, firmware: a.firmware });
  if (t === null) return null;
  if (t.fromFirmware !== null && (a.firmware ?? 0) < t.fromFirmware) throw withoutFirefoxMode(camera);
  if ((o.width ?? t.pairWidth) !== t.pairWidth || (o.height ?? t.pairHeight) !== t.pairHeight) throw modeNotOffered({ camera: camera.label });
  return t;
}

/** Chrome's and Edge's way to every picture of a stream: a <video> tells only of those the page has time to draw, and a
 * busy page would miss pieces of the calibration. TypeScript does not know it. */
const TrackProcessor = (globalThis as {
  MediaStreamTrackProcessor?: new (o: { track: MediaStreamTrack; maxBufferSize: number }) => { readable: ReadableStream<VideoFrame> };
}).MediaStreamTrackProcessor;
const WAITING_PICTURES = 30; // so many may wait until the worker takes them; the browser can have room for fewer

/** One start of a camera's stream. */
class CameraStream implements Start {
  readonly media: MediaStream;
  readonly video: HTMLVideoElement;
  private readonly link: WorkerLink;
  private readonly label: string;
  private readonly time: ShownTime;
  /** Fails when the camera is unplugged. */
  readonly broken: Promise<never>;
  private first: Promise<void> | null;
  /** All its pictures, for the worker alone; null: take() gives those the page draws. */
  readonly every: ReadableStream<VideoFrame> | null;

  /** every: no picture may be missed, the calibration is in them. */
  constructor(link: WorkerLink, label: string, media: MediaStream, time: ShownTime, every: boolean) {
    [this.link, this.label, this.media, this.time] = [link, label, media, time];
    this.every = every && TrackProcessor ? new TrackProcessor({ track: media.getVideoTracks()[0], maxBufferSize: WAITING_PICTURES }).readable : null;
    const video = this.video = document.createElement("video");
    video.muted = true;
    video.playsInline = true;
    video.srcObject = media;
    this.broken = new Promise((_, fail) => {
      media.getVideoTracks()[0].onended = () => fail(new DepzError(ErrorCode.CaptureStopped, "the camera's stream stopped", { camera: label }));
    });
    const first = picture(video, label);
    this.first = Promise.race([first, video.play().then(() => first)]); // play() alone waits for ever
    for (const p of [this.broken, this.first]) p.catch(() => undefined); // told where it is waited for
  }

  /** Its first picture has come. */
  async begun(): Promise<void> {
    await Promise.race([this.first, this.broken]);
  }

  /** The first picture, then each time the next new one. */
  async take(): Promise<ImageBitmap> {
    const next = grab(this.video, this.label, this.first ?? undefined);
    this.first = null;
    next.catch(() => undefined);
    return Promise.race([next, this.broken]);
  }

  look(bitmap: ImageBitmap | null) {
    return this.link.ask("look", { bitmap }, bitmap ? [bitmap] : []);
  }
  async next(ms: number): Promise<Look | null> {
    // the worker sees a hidden page's pictures too: its time goes on
    if (this.every !== null) return Promise.race([this.link.ask("seen", { ms }), this.broken]);
    const taken = this.take(), bitmap = await this.time.within(ms, taken);
    if (bitmap === null) taken.then((b) => b.close(), () => undefined);
    return bitmap && this.look(bitmap);
  }
  stop() {
    return this.look(null);
  }
  close(): void {
    for (const t of this.media.getTracks()) t.stop();
    this.video.srcObject = null;
  }
}

/** Opens a camera and shows it: frames come at once. */
export async function openCamera(camera: CameraInfo, options: CameraOptions = {}): Promise<CameraPipeline> {
  checkCameraAccess();
  const link = await begin(options), time = new ShownTime(), teller = new Teller(options.onProgress), { signal } = options;
  let last: CameraStream | null = null, opened: CameraPipeline | null = null;
  const show = async (): Promise<CameraPipeline> => {
    const ask = (e: CameraEvidence): Promise<CameraAnswer> => link.ask("camera", e), { label } = camera;
    const tiled = onFirefoxLinux() ? await firefoxMode(link, camera, options) : null;
    const known = await ask({ label }), sends = sendsCalibration(known.model, known.firmware), missing = await isCalibrationMissing(ask, { label });
    throwIfStopped(signal);
    teller.begin("camera", known.serial ?? "");
    const open = async (): Promise<CameraStream> => {
      const media = await openStream(camera, options, tiled); // ends with the signal, whatever the browser does
      if (over) { // cancelled while the browser opened it
        for (const t of media.getTracks()) t.stop();
        throw cancelled();
      }
      const s = last = new CameraStream(link, label, media, time, missing && tiled === null);
      await link.ask("opened", { label, width: tiled?.pairWidth ?? options.width ?? 1280, height: tiled?.pairHeight ?? options.height ?? 360, tiled, sends, every: s.every }, s.every ? [s.every] : []).catch((e: unknown) => { s.close(); throw e; });
      if (!sends || !missing || tiled !== null) await s.begun(); // one that sends it has its own time limit
      for (let i = 0; tiled !== null; i++) { // the size alone does not say it: the picture itself does
        if (!(await s.look(await s.take())).foreign) break;
        if (i === FOREIGN_FIRST) throw modeNotOffered({ camera: label });
      }
      return s;
    };
    let first: FirstPictures<CameraStream> | null = null;
    if (missing) first = await readStarts(() => time.without(open()), sends, time.now);
    const { media, video, broken } = first?.start ?? await open(), s = media.getVideoTracks()[0].getSettings() as MediaTrackSettings & Partial<Record<"pan" | "tilt" | "zoom" | "focusDistance", number>>;
    const controls = s.pan !== undefined && s.tilt !== undefined && s.zoom !== undefined && s.focusDistance !== undefined
      ? { pan: s.pan, tilt: s.tilt, zoom: s.zoom, focus: s.focusDistance } : null;
    const p = opened = new CameraPipeline(link, options, camera, media, video, tiled, teller);
    const prepare = async (): Promise<void> => {
      const found = await findCalibration(ask, { label, controls }, options, first, sends);
      p.identity = found.answer;
      p.calibrationSource = found.source;
      if (found.answer.needsFirmwareUpdate)
        throw new DepzError(ErrorCode.LegacyCamera, "the camera's firmware is to be updated first", { serial: found.answer.serial, firmware: found.answer.firmware });
      if (isHeldBack(found.answer.model, s)) throw modeNotOffered({ camera: label, width: s.width, height: s.height, fps: s.frameRate });
      if (found.answer.calibration !== null) await p.use(found.answer.calibration);
      teller.finish("end");
      await p.configure({});
      if (p.calibration?.isStereo) await p.startRecalibration(options.recalibration ?? "continuous");
    };
    await Promise.race([prepare(), broken]); // a model may load for minutes: an unplugged camera is told at once
    if (over) throw cancelled();
    p.begin(broken);
    return p;
  };
  let over = false;
  try {
    return await stoppable(signal, show());
  } catch (e) {
    over = true;
    if (signal?.aborted) teller.silence(); else teller.finish("stopped");
    (opened as CameraPipeline | null)?.close();
    (last as CameraStream | null)?.close();
    link.end(CLOSED);
    throw e;
  } finally {
    time.end();
  }
}

/** The browser's answer, or capture_stopped as soon as the camera is listed no more: Chrome on Windows can leave the request
 * of a camera that is unplugged meanwhile without an answer. No time limit: a person may think about the browser's question.
 * Nothing of a request that was given up is kept: the next start asks anew, and a late stream is closed. */
async function whileAttached(camera: CameraInfo, signal: AbortSignal | null | undefined, request: () => Promise<MediaStream>): Promise<MediaStream> {
  const { mediaDevices } = navigator;
  let over = false, look = (): void => undefined, stop = (): void => undefined;
  const gone = new Promise<never>((_, fail) => {
    stop = () => { over = true; fail(cancelled()); };
    look = () => void mediaDevices.enumerateDevices().then((all) => {
      const cameras = all.filter((d) => d.kind === "videoinput");
      if (cameras.some((d) => d.deviceId === camera.deviceId || d.deviceId === "" || (d.label !== "" && d.label === camera.label))) return; // "": not told yet
      over = true;
      fail(new DepzError(ErrorCode.CaptureStopped, "the camera was unplugged while the browser opened it", { camera: camera.label }));
    }, () => undefined);
  });
  mediaDevices.addEventListener("devicechange", look);
  signal?.addEventListener("abort", stop);
  try {
    const asked = request();
    asked.then((late) => { if (over) for (const t of late.getTracks()) t.stop(); }, () => undefined);
    return await Promise.race([asked, gone]);
  } finally {
    mediaDevices.removeEventListener("devicechange", look);
    signal?.removeEventListener("abort", stop);
  }
}

async function openStream(camera: CameraInfo, options: CameraOptions, tiled: TiledMode | null): Promise<MediaStream> {
  const { width, height } = tiled ?? { width: options.width ?? 1280, height: options.height ?? 360 }, fps = tiled?.fps ?? options.fps ?? 30;
  const known = navigator.mediaDevices.getSupportedConstraints() as MediaTrackSupportedConstraints & Partial<Record<"pan" | "resizeMode", boolean>>;
  // A size the camera itself sends: Firefox otherwise cuts it out of a one-eye picture, whose
  // halves would then pass for the two eyes. A Firefox too old to be told so is refused.
  if (!known.resizeMode && onFirefox()) throw modeNotOffered({ camera: camera.label });
  const more: Wanted = { resizeMode: { exact: "none" }, ...(known.pan ? { pan: true, tilt: true, zoom: true } : {}) };
  return whileAttached(camera, options.signal, () => navigator.mediaDevices.getUserMedia({
    audio: false,
    video: { deviceId: { exact: camera.deviceId }, width: { exact: width }, height: { exact: height }, frameRate: { ideal: fps }, ...more },
  })).catch((e: unknown) => {
    const why = cameraError(e, camera.label);
    throw why.code === ErrorCode.ModeNotOffered && tiled?.fromFirmware != null ? withoutFirefoxMode(camera) : why;
  });
}
