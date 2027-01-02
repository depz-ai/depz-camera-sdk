// SPDX-License-Identifier: Apache-2.0
// What a person reads when something does not work, by the error's code.
import type { RecalibrationStatus } from "../core.ts";
import type { EngineName } from "../engine.ts";
import { type DepzError, ErrorCode, errorCodeName } from "../errors.ts";
import { IPHONE_TEXT } from "../platform.ts";
import type { ProgressEvent } from "../progress.ts";

/** No camera listed on an Android phone. */
export const ANDROID_TEXT =
  "This phone does not show the camera to web pages. Use the DEPZ app for Android, or open this page on a computer.";

const BY_REASON: Record<string, string> = {
  iphone_browser: IPHONE_TEXT,
  android_browser: ANDROID_TEXT,
  insecure_page: "The browser gives cameras only to a page opened over https.",
  firefox_linux: "Firefox on Linux does not give this page the pictures of both eyes. Open the page in Chrome or Chromium.",
  firefox_linux_update: "Firefox on Linux does not give this page the pictures of both eyes. Open the page in Chrome or Chromium, or update the camera's firmware in a DEPZ Camera program (Viewer or SLAM) on a computer.",
  first_frames_damaged: "The camera's calibration arrived damaged. Unplug the camera, plug it in again, then connect.",
  first_frames_missing: "The camera's calibration did not arrive. The camera sends it only when it starts: if another tab, page or program shows this camera, close it there, then connect again. Otherwise unplug the camera and plug it in again.",
  not_on_webgl: "Through WebGL only the model Fast runs. Choose Fast, or Auto under \"Runs on\".",
  no_camera_access: "This browser gives web pages no cameras. Try Chrome or Edge.",
};
const BY_CODE: Record<string, string> = {
  camera_permission_denied: "The browser did not give this page the camera. Allow the camera next to the page's address, then connect again.",
  camera_busy: "The camera did not open. Close other programs and pages that use it, then connect again.",
  camera_not_found: "No DEPZ camera is connected. Plug it in, then connect again.",
  mode_not_offered: "This browser does not offer this resolution. Choose another one.",
  capture_stopped: "The camera was unplugged or stopped. Plug it in, then connect again. If it does not open again, load the page again.",
  no_frames: "The camera sends no pictures. Plug it in again.",
  legacy_camera: "This camera needs a firmware update first. Do it in a DEPZ Camera program (Viewer or SLAM) on a computer.",
  no_calibration: "No calibration was found for this camera.",
  recording_unsupported: "This file is not a recording of the DEPZ viewer.",
  recording_needs_migration: "This recording is of an old version. Open it in the DEPZ viewer application first.",
  download_failed: "The depth model could not be loaded. Check the internet connection.",
  unavailable: "This browser cannot use the graphics card. Choose Auto or Processor.",
  engine_build_failed: "The depth model does not run here. Choose another one, or Auto or Processor.",
  engine_device_lost: "The graphics card stopped answering. Connect again.",
  model_not_offered: "Accept the model's licence first.",
};

/** `recording`: of a recording that was played or opened, not of a camera. */
export function textOf(e: DepzError, recording = false): string {
  if (recording && e.code === ErrorCode.EngineDeviceLost) return "The graphics card stopped answering. Open the recording again.";
  return BY_REASON[String(e.details.reason)] ?? BY_CODE[errorCodeName(e.code)] ?? "Something went wrong. Reload the page and try again.";
}

const MB = (n: number): string => (n < 9.95e6 ? (n / 1e6).toFixed(1) : String(Math.round(n / 1e6)));

/** What a start does now, in words; null: nothing worth a word. A share is told of bytes only. */
export function progressText(e: ProgressEvent): string | null {
  if (e.state === "end" || e.state === "stopped") return null;
  const seconds = Math.floor(e.elapsedS), long = seconds >= 3 ? `: ${seconds} s` : "";
  if (e.step === "camera") return `Opening the camera${long}`;
  if (e.step === "prepare") return `Preparing the depth model${long}`;
  if (e.step === "picture") return seconds >= 1 ? `Waiting for the first picture: ${seconds} s` : null;
  if (e.detail !== "") return "Loading the depth model: checking the file";
  const share = !e.done ? "" : e.total ? `: ${Math.floor((e.done / e.total) * 100)} % (${MB(e.done)} of ${MB(e.total)} MB)` : `: ${MB(e.done)} MB`;
  return `Loading the depth model${share}${(e.quietS ?? 0) >= 5 ? `, no answer from the network for ${Math.floor(e.quietS!)} s` : ""}`;
}

/** What a person reads for an engine. */
export const ENGINE_TEXT: Readonly<Record<EngineName, string>> = { webgpu: "Graphics card (WebGPU)", webgl: "Graphics card (WebGL)", wasm: "Processor" };

/** Pictures a second; a slow model's the other way round. */
export const rateText = (fps: number): string => (fps >= 0.5 ? `${fps.toFixed(1)} fps` : `1 picture in ${Math.round(1 / fps)} s`);

/** A picture that takes long: for how long already, and how long the one before took (0: there was none). */
export const computingText = (seconds: number, before: number): string =>
  `Computing the depth of this picture: ${seconds} s${before >= 1 ? `. The one before took ${Math.round(before)} s.` : ""}`;

const GOOD = "#22c55e", FAIR = "#84cc16", BAD = "#ef4444", WAIT = "#f59e0b", WORK = "#3b82f6", NONE = "#9ca3af";
const px = (v: number | null): string => (v === null ? "an unknown amount" : `${Math.abs(v).toFixed(2)} px`);

/** The recalibration's state in one line, in the words and colours of the DEPZ viewer; null: none runs. */
export function recalibrationText(s: RecalibrationStatus | null): { text: string; color: string } {
  if (s === null) return { text: "Recalibration is off", color: NONE };
  if (!s.available) return { text: s.code === "mono" ? "This camera has one eye; there is nothing to align." : "Recalibration does not support this camera's lens model.", color: NONE };
  if (s.busy) return { text: "Recalibrating…", color: WORK };
  if (s.state !== "off" && s.reason === "low_resolution") return { text: "Off at this resolution: the picture is too small to measure on", color: NONE };
  const scale = s.distance === "shifted", off = px(scale ? s.distanceShiftPx : s.rowMisalignmentPx);
  switch (s.state) {
    case "off": return { text: "Recalibration is off", color: NONE };
    case "starting": return { text: "Measuring…", color: NONE };
    case "no_texture": return { text: "Cannot measure: the scene has too little texture", color: WAIT };
    case "not_enough_data": return { text: "Not enough data to judge the alignment: move the camera, or point it at a more textured scene", color: WAIT };
    case "adjusting": return { text: scale ? `Adjusting the depth scale (${off} off)` : `Adjusting (${off} off)`, color: WORK };
    case "drift": return { text: `${scale ? "Depth scale off" : "Off"} by ${off}: press Recalibrate now`, color: WAIT };
  }
  if (scale) return { text: `Depth scale off by ${off}`, color: BAD };
  if (s.shapeGrade === "good") return { text: `Aligned (${off})`, color: GOOD };
  return s.shapeGrade === "poor" ? { text: `Misaligned by ${off}`, color: BAD } : { text: `Nearly aligned (${off})`, color: FAIR };
}
