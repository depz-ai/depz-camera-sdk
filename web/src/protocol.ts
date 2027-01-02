// SPDX-License-Identifier: Apache-2.0
// What the page and its worker say to each other. Internal.
import type {
  CalibrationInfo, CameraAnswer, CameraEvidence, CanvasInfo, RecalibrationAnswer, RecalibrationStart, RecordingInfo, ViewRequest,
} from "./core.ts";
import type { EngineName } from "./engine.ts";
import type { Preset } from "./catalog.ts";
import type { ErrorRecord } from "./errors.ts";
import type { Look } from "./firstFrames.ts";
import type { Work } from "./progress.ts";
import type { TiledMode } from "./tiles.ts";

/** How the pictures become depth: a preset's network, a classical matcher, or not at all. */
export type DepthMethod = Preset | "sgbm" | "stereo-bm" | "none";

/** An engine by its name, or "auto": the first of `enginesOf` that runs here. */
export type EngineChoice = EngineName | "auto";

export interface Setup {
  method: DepthMethod;
  engine: EngineChoice;
  modelIndex: string | null;
  webgpuRuntimeUrl: string | null;
  view: ViewRequest | null;
  points: boolean;
}
export interface Picture { width: number; height: number; data: Uint8ClampedArray<ArrayBuffer> }
export interface FloatMap { width: number; height: number; data: Float32Array<ArrayBuffer> }
export interface Result {
  /** The recording ended. */
  eof: boolean;
  /** Nothing to show: a picture that did not decode, or one of the camera's first ones. */
  skipped: boolean;
  index: number;
  ptsUs: number;
  left: Picture | null;
  right: Picture | null;
  depth: FloatMap | null;
  points: FloatMap | null;
  canvas: CanvasInfo | null;
  /** What made the depth; null: no network did. */
  engine: EngineName | null;
  milliseconds: { rectify: number; depth: number; total: number };
}

/** The raw picture as the recalibration takes it: the eyes upright, BGR. */
export interface RawPicture {
  /** Counted from 1. */
  number: number;
  width: number;
  height: number;
  data: Uint8Array<ArrayBuffer>;
  /** The depth model's family; "": none. */
  model: string;
  /** Of the canvas it is shown on, pixels; 0: unknown. */
  focal: number;
}

export interface Requests {
  init: [null, null];
  /** A camera's stream opened, `width` x `height` both eyes side by side; `tiled`: its pictures are to be put together;
   * `sends`: its firmware is known to send the calibration in the first ones; `every`: all its pictures, which the worker
   * then looks at by itself (`seen`); null: `look` brings them. */
  opened: [{ label: string; width: number; height: number; tiled: TiledMode | null; sends: boolean; every: ReadableStream<VideoFrame> | null }, null];
  camera: [CameraEvidence, CameraAnswer];
  /** The stream's next first picture, for the calibration alone; `foreign`: not one of the tiled mode the
   * camera was opened in. bitmap null: no more is waited for. */
  look: [{ bitmap: ImageBitmap | null }, { foreign: boolean } & Look];
  /** What the worker found in `every` and did not tell yet; null: no picture came within `ms`. */
  seen: [{ ms: number }, Look | null];
  recording: [{ file: File | Uint8Array }, RecordingInfo];
  calibration: [{ calibration: object | null }, CalibrationInfo];
  /** The engine the network runs on; null: the method has no network. */
  setup: [Setup, EngineName | null];
  step: [{ seek: number | null }, Result];
  frame: [{ bitmap: ImageBitmap }, Result];
  /** The newest raw picture, when it is newer than `after`. */
  raw: [{ after: number }, RawPicture | null];
  // the second worker's
  recalOpen: [RecalibrationStart, RecalibrationAnswer];
  recalStep: [{ picture: RawPicture | null }, RecalibrationAnswer];
  recalAsk: [{ what: string }, RecalibrationAnswer];
}
export type Op = keyof Requests;
/** `cancel`: the request that is to end, heard while it runs. */
export type Cancel = { cancel: number };
export type Request = { [K in Op]: { id: number; op: K; args: Requests[K][0] } }[Op];
export type Reply =
  | { id: number; result: unknown }
  | { id: number; error: ErrorRecord }
  | { work: Work };
