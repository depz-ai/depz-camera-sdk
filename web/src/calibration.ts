// SPDX-License-Identifier: Apache-2.0
// Where a page finds a camera's calibration: its name, this browser's copy, the camera's first
// pictures, the website. Each answer is taken only when the core says that it is this camera's.
// Corrections: the camera's controls (Chrome), else the newer of the website's and this browser's.
// The website is only read. A camera that sends its calibration in its first pictures, by what is
// known of its firmware or by what was seen, is never looked up there.
import type { CameraAnswer, CameraEvidence } from "./core.ts";
import { DepzError, ErrorCode } from "./errors.ts";
import type { FirstPictures } from "./firstFrames.ts";
import { type Correction, keepCorrection } from "./recalibration.ts";

export type CalibrationSource = "name" | "cache" | "frames" | "web";

export interface CalibrationWeb {
  /** The website is asked for a calibration and a correction. Default true. */
  calibrationWeb?: boolean;
  /** Default "https://depz.ai". */
  calibrationWebUrl?: string;
  /** For each request, seconds. Default 2. */
  calibrationWebTimeoutS?: number;
}

export interface FoundCalibration {
  readonly answer: CameraAnswer;
  /** null: no source gave one (answer.tried says what each said). */
  readonly source: CalibrationSource | null;
}

type Seen = Pick<CameraEvidence, "label" | "controls">;
type Ask = (e: CameraEvidence) => Promise<CameraAnswer>;
interface Kept { document?: object; record?: string }

const keyOf = (a: CameraAnswer): string | null =>
  a.serial !== null && a.number ? `depz.calibration.${a.serial}-${a.firmware}-${a.number}` : null;
const toHex = (b: Uint8Array): string => Array.from(b, (x) => x.toString(16).padStart(2, "0")).join("");
const fromHex = (s: string): Uint8Array => Uint8Array.from(s.match(/../g) ?? [], (x) => parseInt(x, 16));

/** The name this browser keeps the camera's correction under; null: the camera is not known well enough. */
export const correctionKeyOf = (a: CameraAnswer): string | null => keyOf(a)?.replace("depz.calibration.", "depz.correction.") ?? null;

function recall(a: CameraAnswer): Kept | null {
  try {
    const key = keyOf(a), text = key && localStorage.getItem(key);
    return text ? (JSON.parse(text) as Kept) : null;
  } catch {
    return null; // no storage in this window, or not ours
  }
}

function keep(a: CameraAnswer, k: Kept): void {
  try {
    const key = keyOf(a);
    if (key !== null) localStorage.setItem(key, JSON.stringify(k));
  } catch {
    // no storage, or no room: looked for again next time
  }
}

/** A document of the website; null: it has none, or did not answer in time. */
async function ask(web: CalibrationWeb, a: CameraAnswer, tail: string): Promise<object | null> {
  if (web.calibrationWeb === false || a.serial === null || !a.number) return null;
  const base = (web.calibrationWebUrl ?? "https://depz.ai").replace(/\/+$/, "");
  const url = `${base}/api/calibration/v2/cameras/${encodeURIComponent(a.serial)}/calibrations/${a.number}${tail}`;
  try {
    const r = await fetch(url, { signal: AbortSignal.timeout((web.calibrationWebTimeoutS ?? 2) * 1000), credentials: "omit" });
    const doc: unknown = r.ok ? await r.json() : null;
    return typeof doc === "object" ? doc : null;
  } catch {
    return null;
  }
}

/** What its name or this browser's copy gives, before the camera is opened. */
async function stored(asked: Ask, camera: Seen): Promise<FoundCalibration & { evidence: CameraEvidence }> {
  const evidence: CameraEvidence = { ...camera }, answer = await asked(evidence);
  if (answer.calibration !== null) return { evidence, answer, source: "name" };
  const k = recall(answer), more: CameraEvidence | null = k?.record ? { ...evidence, record: fromHex(k.record) } : k?.document ? { ...evidence, document: k.document } : null;
  const a = more && await asked(more);
  return more && a && a.calibration !== null ? { evidence: more, answer: a, source: "cache" } : { evidence, answer, source: null };
}

/** The camera has to be looked at for its calibration: neither its name nor this browser has it. */
export async function isCalibrationMissing(asked: Ask, camera: Seen): Promise<boolean> {
  return (await stored(asked, camera)).source === null;
}

/** first: what the camera's first pictures gave (readStarts); null: they were not needed. sends: the camera is
 * known to send its calibration in them; the website is then not asked for one, whatever they gave. */
export async function findCalibration(
  asked: Ask, camera: Seen, web: CalibrationWeb, first: Pick<FirstPictures<unknown>, "result" | "record"> | null, sends: boolean,
): Promise<FoundCalibration> {
  let { evidence, answer, source } = await stored(asked, camera);
  const attempt = async (more: Partial<CameraEvidence>, from: CalibrationSource): Promise<void> => {
    const e = { ...evidence, ...more }, a = await asked(e);
    if (a.calibration === null) return;
    [evidence, answer, source] = [e, a, from];
  };
  if (source === null && first !== null) {
    if (first.record !== null) await attempt({ record: first.record }, "frames");
    if (source !== null) keep(answer, { record: toHex(first.record!) });
    else if (sends || first.result === "whole" || first.result === "damaged") {
      const missing = first.result === "none" || first.result === "unfinished", details = { serial: answer.serial, tried: answer.tried };
      // sent only when the stream starts: clean pictures alone are those of a stream that ran already
      throw missing
        ? new DepzError(ErrorCode.NoCalibration, first.result === "none"
          ? "the camera sends its calibration when its stream starts, and nothing of it was seen: the stream probably runs already, in another tab or page"
          : "the camera sends its calibration when its stream starts, and too few pictures came to see it", { ...details, reason: "first_frames_missing", pictures: first.result })
        : new DepzError(ErrorCode.NoCalibration, "the camera's first pictures gave no calibration that verifies", { ...details, reason: "first_frames_damaged" });
    }
  }
  if (source === null) {
    const document = await ask(web, answer, "");
    if (document !== null) {
      await attempt({ document }, "web");
      if (source !== null) keep(answer, { document });
    }
  }
  if (source !== null) answer = await withCorrection(asked, evidence, answer, web);
  return { answer, source };
}

/** The camera's own correction, else the newer of the website's and this browser's (FORMAT.md 6.4). What is
 * in force is then also what this browser keeps, the camera's too: another program can erase that one, and
 * its four controls are then all 0. */
async function withCorrection(asked: Ask, evidence: CameraEvidence, answer: CameraAnswer, web: CalibrationWeb): Promise<CameraAnswer> {
  const key = correctionKeyOf(answer);
  const kept = recallCorrection(key);
  if (answer.correctionSource === "camera") {
    const c = answer.correction as Correction;
    // when the camera's was measured is not known; the same one again keeps its time
    if (!sameAngles(kept, c)) keepCorrection(key, { ...c, measured_at: new Date().toISOString() });
    return answer;
  }
  const correctionDocument = await ask(web, answer, "/correction"), erased = evidence.controls != null && Object.values(evidence.controls).every((v) => v === 0);
  const a = correctionDocument === null && kept === null ? answer : await asked({ ...evidence, correctionDocument, localCorrection: kept });
  if (erased) console.info(`${answer.serial}: the camera's four correction controls are all 0 (never written, or erased by another program); ${a.correctionSource === "web" ? "the website's copy is used" : a.correctionSource === "local" ? "this browser's copy is used" : "no copy of it was found"}`);
  if (a.correctionSource === "web") keepCorrection(key, { ...(a.correction as Correction), measured_at: a.correctionMeasuredAt });
  return a;
}

const sameAngles = (kept: object | null, c: Correction): boolean =>
  kept !== null && (["pitch", "roll", "yaw", "ty"] as const).every((k) => (kept as Correction)[k] === c[k]);

function recallCorrection(key: string | null): object | null {
  try {
    const v: unknown = JSON.parse((key && localStorage.getItem(key)) || "null");
    return typeof v === "object" ? v : null;
  } catch {
    return null; // no storage in this window, or not ours
  }
}
