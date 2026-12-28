// SPDX-License-Identifier: Apache-2.0
// The WebAssembly core (dist/wasm: the native SDK's own code) as a class. It runs in the SDK's
// worker; the tests run it in Node too. Nothing here waits: a call computes and returns.
// Internal: a program uses index.ts.
import { DepzError, errorOfRecord, ErrorCode } from "./errors.ts";

/** What the Emscripten module offers (wasm/CMakeLists.txt EXPORTED_RUNTIME_METHODS). */
export interface WasmModule {
  readonly HEAPU8: Uint8Array;
  readonly HEAPF32: Float32Array;
  readonly FS: {
    mkdir(path: string): void;
    writeFile(path: string, data: Uint8Array): void;
    unlink(path: string): void;
    mount(type: unknown, options: unknown, mountpoint: string): void;
    unmount(mountpoint: string): void;
  };
  readonly WORKERFS: unknown;
  UTF8ToString(ptr: number): string;
  stringToNewUTF8(text: string): number;
  _malloc(bytes: number): number;
  _free(ptr: number): void;
  readonly [f: `_depz_web_${string}`]: (...args: number[]) => number;
}
export type CreateModule = (options?: { locateFile?: (path: string) => string; wasmBinary?: ArrayBuffer }) => Promise<WasmModule>;

export interface RecordingInfo {
  readonly name: string;
  readonly serial: string;
  /** The whole frame, both eyes side by side. */
  readonly width: number;
  readonly height: number;
  readonly fps: number;
  readonly fourcc: string;
  readonly isStereo: boolean;
  readonly frameCount: number;
  readonly durationUs: number;
  /** The camera's calibration without a correction; null: the recording has none. */
  readonly baseCalibration: object | null;
}
export interface RecordingFrame {
  readonly ptsUs: number;
  readonly index: number;
  /** false: the frame's picture could not be decoded (it is not shown). */
  readonly decoded: boolean;
  readonly calibrationChanged: boolean;
}

/** One source of a camera's calibration that was asked, and what it said. */
export interface CalibrationAttempt {
  readonly source: string;
  readonly status: string;
  readonly reason?: string;
}
/** What the core made of what a page knows of a camera. */
export interface CameraAnswer {
  readonly serial: string | null;
  readonly number: number | null;
  readonly firmware: number | null;
  readonly crc: string | null;
  readonly model: string | null;
  readonly modelName: string | null;
  /** The sensors stand upright: an eye's picture is as wide as the stream is high. */
  readonly eyesTurned: boolean;
  readonly needsFirmwareUpdate: boolean;
  /** "ok", "cut" (the browser gave only the name's first 31 characters), "not-a-name", ... */
  readonly nameStatus: string;
  /** Where the calibration came from as the core sees it: "name", "flash" (the record), "web". */
  readonly source: string | null;
  /** Its bytes gave the camera's own check. */
  readonly verified: boolean;
  readonly tried: readonly CalibrationAttempt[];
  /** The calibration with its correction (the SDK's JSON); null: none yet. */
  readonly calibration: object | null;
  readonly baseCalibration: object | null;
  readonly correction: object | null;
  /** "local": this browser's own. */
  readonly correctionSource: "camera" | "web" | "local" | null;
  /** ISO 8601; null: not known. */
  readonly correctionMeasuredAt: string | null;
}
export interface CameraEvidence {
  /** The browser's label of the camera: its USB name. */
  label: string;
  /** The calibration record of the camera's first pictures. */
  record?: Uint8Array | null;
  /** The website's (or a kept) calibration document. */
  document?: object | null;
  controls?: { pan: number; tilt: number; zoom: number; focus: number } | null;
  correctionDocument?: object | null;
  /** The correction this browser keeps, in the same words; of the two the newer is taken. */
  localCorrection?: object | null;
}

export interface CalibrationInfo {
  readonly lensModel: string;
  readonly isStereo: boolean;
  readonly imageWidth: number;
  readonly imageHeight: number;
  /** A wide-angle lens: the canvas is a view window. */
  readonly supportsView: boolean;
  readonly json: object;
}
/** The window of a wide-angle camera's canvas. */
export interface ViewRequest {
  coverage?: number;
  azimuthDeg?: number;
  elevationDeg?: number;
  projection?: string;
}
/** The picture's place on the canvas, and its camera matrix (in the picture's own pixels). */
export interface CanvasInfo {
  readonly width: number;
  readonly height: number;
  readonly isView: boolean;
  readonly baselineM: number | null;
  readonly fx: number | null;
  readonly fy: number | null;
  readonly cx: number | null;
  readonly cy: number | null;
}

export type RecalibrationMode = "off" | "manual" | "continuous";
export type RecalibrationProfile = "normal" | "light";
/** The words: contracts/recalibration/status.json; `storage` also "browser": kept in this browser. */
export interface RecalibrationStatus {
  readonly available: boolean;
  /** Why it is not available. */
  readonly code: string | null;
  readonly mode: RecalibrationMode;
  readonly profile: RecalibrationProfile;
  readonly state: "unavailable" | "off" | "starting" | "no_texture" | "aligned" | "adjusting" | "drift" | "misaligned" | "not_enough_data";
  readonly reason: string | null;
  /** How well the rows of the two eyes meet, in pixels of the picture the depth is made from. */
  readonly shapeGrade: "unknown" | "good" | "fair" | "poor";
  readonly rowMisalignmentPx: number | null;
  readonly rowUncertaintyPx: number | null;
  readonly distance: "unverified" | "verified" | "shifted";
  readonly distanceShiftPx: number | null;
  readonly points: number;
  readonly coverage: number;
  /** In force, radians. */
  readonly correction: { readonly pitch: number; readonly roll: number; readonly yaw: number; readonly ty: number };
  readonly storage: string;
  readonly busy: boolean;
  readonly measurements: number;
  readonly correctionsApplied: number;
  readonly measureMs: number;
  /** Why the last correction could not be put in force. */
  readonly error: string | null;
}
export interface RecalibrationStart {
  calibration: object;
  isCamera: boolean;
  keeps: boolean;
  stored: [number, number, number, number] | null;
  eyeWidth: number;
  mode: RecalibrationMode;
  profile: RecalibrationProfile;
}
/** What the page does next. */
export interface RecalibrationAnswer {
  /** 0: a new picture is wanted. */
  readonly waitS: number;
  /** To be put in force. */
  readonly calibration: object | null;
  /** The correction to be kept: pitch, roll, yaw, ty. */
  readonly keep: readonly number[] | null;
  readonly status: RecalibrationStatus;
}

export const ImageKind = { raw: 0, rectifiedLeft: 1, rectifiedRight: 2, disparity: 3, depth: 4, pointCloud: 5 } as const;
export type ImageKind = keyof typeof ImageKind;

/** An image inside the core: `data` is a view that the next call may move or overwrite. */
export interface CoreImage {
  readonly width: number;
  readonly height: number;
  readonly channels: number;
  readonly data: Uint8Array | Float32Array;
}
export interface NetworkInput {
  readonly shape: readonly number[];
  readonly data: Float32Array;
}

type Json = Record<string, any>;
const RECORDING = "/recording";

export class Core {
  private readonly m: WasmModule;
  private readonly h: number;
  private frameBuffer = 0;
  private frameBytes = 0;
  private mounted: "file" | "bytes" | null = null;

  constructor(module: WasmModule) {
    this.m = module;
    this.h = module._depz_web_create();
    if (this.h === 0) throw new DepzError(ErrorCode.Internal, "out of memory");
    module.FS.mkdir(RECORDING);
  }

  private call(name: string, ...args: (number | string)[]): any {
    const texts: number[] = [];
    const raw = args.map((a) => {
      if (typeof a === "number") return a;
      const p = this.m.stringToNewUTF8(a);
      texts.push(p);
      return p;
    });
    let status: number;
    try {
      status = this.m[`_depz_web_${name}`](this.h, ...raw);
    } finally {
      for (const p of texts) this.m._free(p);
    }
    const out = JSON.parse(this.m.UTF8ToString(this.m._depz_web_text())) as Json;
    if (status !== 0) throw errorOfRecord(out as { code: number; message: string; details: Json });
    return out;
  }

  close(): void {
    this.closeRecording();
    this.m._depz_web_destroy(this.h);
    if (this.frameBuffer !== 0) this.m._free(this.frameBuffer);
    this.frameBuffer = 0;
  }

  // ---- a recording

  /** A file the user chose is read in pieces as it plays (a worker only); bytes are taken whole. */
  openRecording(file: File | Uint8Array): RecordingInfo {
    this.closeRecording();
    if (file instanceof Uint8Array) {
      this.m.FS.writeFile(`${RECORDING}/file.mkv`, file);
      this.mounted = "bytes";
    } else {
      this.m.FS.mount(this.m.WORKERFS, { blobs: [{ name: "file.mkv", data: file }] }, RECORDING);
      this.mounted = "file";
    }
    const o = this.call("recording_open", `${RECORDING}/file.mkv`);
    return {
      name: o.name, serial: o.serial, width: o.width, height: o.height, fps: o.fps, fourcc: o.fourcc,
      isStereo: o.is_stereo, frameCount: o.frame_count, durationUs: o.duration_us, baseCalibration: o.base_calibration,
    };
  }

  closeRecording(): void {
    if (this.mounted === null) return;
    this.m._depz_web_recording_close(this.h);
    if (this.mounted === "file") this.m.FS.unmount(RECORDING);
    else this.m.FS.unlink(`${RECORDING}/file.mkv`);
    this.mounted = null;
  }

  seek(index: number): void {
    this.call("recording_seek", index);
  }

  /** The next frame becomes the raw image; null at the end. */
  nextFrame(): RecordingFrame | null {
    const o = this.call("recording_next");
    if (o.eof) return null;
    return { ptsUs: o.pts_us, index: o.index, decoded: o.decoded, calibrationChanged: o.calibration_changed };
  }

  // ---- a camera

  /** Reads what the page knows of a camera; the eyes of the frames that follow are this model's. */
  camera(e: CameraEvidence): CameraAnswer {
    const o = this.call("camera", JSON.stringify({
      label: e.label, record: e.record ? hexOf(e.record) : null, document: e.document ?? null,
      controls: e.controls ?? null, correction_document: e.correctionDocument ?? null, local_correction: e.localCorrection ?? null,
    }));
    return {
      serial: o.serial_base, number: o.number, firmware: o.firmware, crc: o.crc, model: o.model, modelName: o.model_name, eyesTurned: o.eyes_turned,
      needsFirmwareUpdate: o.needs_firmware_update, nameStatus: o.name_status, source: o.source, verified: o.verified === true,
      tried: o.tried, calibration: o.calibration, baseCalibration: o.base_calibration, correction: o.correction,
      correctionSource: o.correction_source, correctionMeasuredAt: o.correction_measured_at,
    };
  }

  /** A picture of the browser (RGBA) becomes the raw image. */
  frame(rgba: Uint8Array | Uint8ClampedArray, width: number, height: number): void {
    this.call("frame_rgba", this.lend(rgba, width * height * 4), width, height);
  }

  /** The picture's bytes in the core's memory, until the next one. */
  private lend(data: Uint8Array | Uint8ClampedArray, bytes: number): number {
    if (data.byteLength < bytes) throw new DepzError(ErrorCode.InvalidArgument, "the picture is smaller than its size says");
    if (bytes > this.frameBytes) {
      if (this.frameBuffer !== 0) this.m._free(this.frameBuffer);
      this.frameBuffer = this.m._malloc(bytes);
      this.frameBytes = this.frameBuffer === 0 ? 0 : bytes;
      if (this.frameBuffer === 0) throw new DepzError(ErrorCode.Internal, "out of memory");
    }
    this.m.HEAPU8.set(data.subarray(0, bytes), this.frameBuffer);
    return this.frameBuffer;
  }

  // ---- the calibration and the canvas

  /** null: the recording's own calibration at the frame read last. */
  setCalibration(calibration: object | null): CalibrationInfo {
    const o = this.call("calibration_set", calibration === null ? "" : JSON.stringify(calibration));
    return {
      lensModel: o.lens_model, isStereo: o.is_stereo, imageWidth: o.image_width, imageHeight: o.image_height,
      supportsView: o.supports_view, json: o.json,
    };
  }

  setCanvas(width: number, height: number, view: ViewRequest | null = null): CanvasInfo {
    const v: Json = {};
    if (view?.coverage !== undefined) v.coverage = view.coverage;
    if (view?.azimuthDeg !== undefined) v.azimuth_deg = view.azimuthDeg;
    if (view?.elevationDeg !== undefined) v.elevation_deg = view.elevationDeg;
    if (view?.projection !== undefined) v.projection = view.projection;
    const o = this.call("canvas", width, height, view === null ? "" : JSON.stringify(v));
    return {
      width: o.valid_w, height: o.valid_h, isView: o.is_view, baselineM: o.baseline_m,
      fx: o.fx ?? null, fy: o.fy ?? null, cx: o.cx ?? null, cy: o.cy ?? null,
    };
  }

  rectify(): void {
    this.call("rectify");
  }

  // ---- depth

  /** A classical matcher on the rectified pair: disparity and depth. */
  match(slug: string): void {
    this.call("match", slug);
  }

  /** What a network takes of the rectified pair, in its inputs' order. */
  networkInputs(slug: string): { inputs: NetworkInput[]; outputName: string | null } {
    const o = this.call("network_inputs", slug);
    return {
      inputs: o.inputs.map((i: { ptr: number; shape: number[] }) => ({
        shape: i.shape,
        data: this.m.HEAPF32.subarray(i.ptr / 4, i.ptr / 4 + i.shape.reduce((a, b) => a * b, 1)),
      })),
      outputName: o.output_name,
    };
  }

  /** What the network gave: disparity and depth. */
  networkOutput(data: Float32Array, shape: readonly number[]): void {
    const p = this.m._malloc(data.byteLength);
    if (p === 0) throw new DepzError(ErrorCode.Internal, "out of memory");
    try {
      this.m.HEAPF32.set(data, p / 4);
      this.call("network_output", p, JSON.stringify(shape));
    } finally {
      this.m._free(p);
    }
  }

  pointCloud(): void {
    this.call("point_cloud");
  }

  // ---- the recalibration

  recalOpen(s: RecalibrationStart): RecalibrationAnswer {
    return answerOf(this.call("recal_open", JSON.stringify({
      calibration: s.calibration, is_camera: s.isCamera, keeps: s.keeps, stored: s.stored, eye_width: s.eyeWidth, mode: s.mode, profile: s.profile,
    })));
  }
  /** picture: raw, the eyes upright, BGR; null: is one wanted yet? */
  recalStep(picture: { data: Uint8Array; width: number; height: number } | null, model: string, focal: number): RecalibrationAnswer {
    const at = picture ? this.lend(picture.data, picture.width * picture.height * 3) : 0;
    return answerOf(this.call("recal_step", at, picture?.width ?? 0, picture?.height ?? 0, model, focal));
  }
  /** "trigger", "reset", or {"mode", "profile"} as JSON. */
  recalAsk(what: string): RecalibrationAnswer {
    return answerOf(this.call("recal_ask", what));
  }

  // ---- the images

  /** BGR bytes, or floats (disparity in canvas pixels, depth in metres, points in metres). */
  image(kind: ImageKind): CoreImage | null {
    const o = this.call("image", ImageKind[kind]);
    if (o === null) return null;
    const n = o.width * o.height * o.channels;
    const data = o.float ? this.m.HEAPF32.subarray(o.ptr / 4, o.ptr / 4 + n) : this.m.HEAPU8.subarray(o.ptr, o.ptr + n);
    return { width: o.width, height: o.height, channels: o.channels, data };
  }

  /** A picture as RGBA. */
  rgba(kind: "raw" | "rectifiedLeft" | "rectifiedRight"): CoreImage | null {
    const o = this.call("image_rgba", ImageKind[kind]);
    if (o === null) return null;
    return { width: o.width, height: o.height, channels: 4, data: this.m.HEAPU8.subarray(o.ptr, o.ptr + o.width * o.height * 4) };
  }
}

function answerOf(o: Json): RecalibrationAnswer {
  const s = o.status;
  return {
    waitS: o.wait_s, calibration: o.calibration, keep: o.keep,
    status: {
      available: s.available, code: s.code, mode: s.mode, profile: s.profile, state: s.state, reason: s.reason, shapeGrade: s.shape_grade,
      rowMisalignmentPx: s.row_misalignment_px, rowUncertaintyPx: s.row_uncertainty_px, distance: s.distance, distanceShiftPx: s.distance_shift_px,
      points: s.points, coverage: s.coverage, correction: s.correction, storage: s.storage, busy: s.busy, measurements: s.measurements,
      correctionsApplied: s.corrections_applied, measureMs: s.measure_ms, error: s.error,
    },
  };
}

function hexOf(b: Uint8Array): string {
  let s = "";
  for (const x of b) s += x.toString(16).padStart(2, "0");
  return s;
}
