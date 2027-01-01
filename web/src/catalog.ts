// SPDX-License-Identifier: Apache-2.0
// The models a page offers and the cameras' modes (generated from the contracts).
import { FAMILY_MODES, FIREFOX_LINUX_MODES, HELD_BACK_MODES, MODEL_FAMILY, MODELS, STRIP_FROM_FIRMWARE } from "./generated/catalog.g.ts";
import { onAndroid, onFirefoxLinux } from "./platform.ts";
import type { EngineName } from "./engine.ts";
import type { TiledMode } from "./tiles.ts";

export type Preset = "fast" | "balanced" | "accurate";
/** A model of the viewer's presets. `label` is what a person reads; `family` is the API's word. */
export interface ModelRecord {
  readonly preset: Preset;
  readonly family: string;
  readonly variant: string;
  readonly label: string;
  readonly width: number;
  readonly height: number;
  readonly file: string;
  readonly sizeBytes: number;
  readonly sha256: string;
  readonly licence: string;
  readonly licenceUrl: string;
  /** Its licence is to be accepted by the person first. */
  readonly asksConsent: boolean;
}
/** One picture size of a camera family. The browser chooses the format itself. */
export interface ModeRecord {
  readonly width: number;
  readonly height: number;
  readonly stereo: boolean;
  readonly fps: readonly number[];
  readonly formats: readonly string[];
}

export { MODELS };

export function modelOf(preset: Preset): ModelRecord {
  return MODELS.find((m) => m.preset === preset)!;
}

/** What a preset's network can run on, in the order the engine "auto" tries them: the graphics card before the processor.
 * `slowWebgpu`: the graphics card gets WebGPU's slower way only; WebGL then comes first where it runs the model, for it was
 * twice as fast or more on both such cards that were measured (Intel Arrow Lake, Adreno 730). "auto" asks the browser for
 * the card; left out, it is guessed: only on Android. */
export function enginesOf(preset: Preset, slowWebgpu: boolean = onAndroid(globalThis.navigator?.userAgent ?? "")): readonly EngineName[] {
  if (preset !== "fast") return ["webgpu", "wasm"];
  return slowWebgpu ? ["webgl", "webgpu", "wasm"] : ["webgpu", "webgl", "wasm"];
}

/** Whether a camera of this model and firmware number is known to send its calibration in its first pictures. */
export function sendsCalibration(cameraModel: string | null, firmware: number | null, from = STRIP_FROM_FIRMWARE): boolean {
  const first = from[MODEL_FAMILY[cameraModel ?? ""] ?? ""] ?? null;
  return first !== null && firmware !== null && firmware >= first;
}

/** The camera model's mode for Firefox on Linux; null: its family has none. */
export function firefoxLinuxMode(cameraModel: string | null): TiledMode | null {
  return FIREFOX_LINUX_MODES[MODEL_FAMILY[cameraModel ?? ""] ?? ""] ?? null;
}

/** Whether a camera of this model streams in a mode its firmware has and the SDK does not offer. */
export function isHeldBack(cameraModel: string | null, { width, height, frameRate }: { width?: number; height?: number; frameRate?: number }): boolean {
  return (HELD_BACK_MODES[MODEL_FAMILY[cameraModel ?? ""] ?? ""] ?? [])
    .some((m) => m.width === width && m.height === height && Math.abs(m.fps - (frameRate ?? 0)) < 1);
}

/** The sizes of a camera model's family with both eyes that this browser can open, the largest first;
 * [] for one not known. In Firefox on Linux: the one the camera has for it, or none. */
export function stereoModes(cameraModel: string | null): readonly ModeRecord[] {
  if (onFirefoxLinux()) {
    const t = firefoxLinuxMode(cameraModel);
    return t ? [{ width: t.pairWidth, height: t.pairHeight, stereo: true, fps: [t.fps], formats: ["MJPG"] }] : [];
  }
  const modes = FAMILY_MODES[MODEL_FAMILY[cameraModel ?? ""] ?? ""] ?? [];
  return modes.filter((m) => m.stereo).sort((a, b) => b.width * b.height - a.width * a.height);
}
