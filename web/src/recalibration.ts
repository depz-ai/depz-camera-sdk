// SPDX-License-Identifier: Apache-2.0
// Online recalibration in a page: a second worker measures how well the rows of the two eyes meet on
// a picture now and then, and corrects the turn of the right eye. The rules are the SDK's own (the
// core); here are the pictures' way to it, and the correction's into the pipeline and this browser's
// storage. Nothing is written into the camera or the website.
import type { RecalibrationAnswer, RecalibrationMode, RecalibrationProfile, RecalibrationStatus } from "./core.ts";
import { DepzError, ErrorCode } from "./errors.ts";
import type { Op, RawPicture, Requests } from "./protocol.ts";

/** What the recalibration needs of the pipeline and of its own worker. Internal. */
export interface RecalibrationHost {
  /** The base calibration, without a correction. */
  readonly calibration: object;
  /** false: a recording; its corrections are for this playback only. */
  readonly isCamera: boolean;
  /** The correction in force at the start; null: none. */
  readonly held: Correction | null;
  /** The name this browser keeps the correction under; null: it is not kept. */
  readonly key: string | null;
  ask<K extends Op>(op: K, args: Requests[K][0], transfer?: Transferable[]): Promise<Requests[K][1]>;
  /** A raw picture newer than `after`; null: none yet. */
  picture(after: number): Promise<RawPicture | null>;
  apply(calibration: object): Promise<void>;
}
export type Correction = RecalibrationStatus["correction"];
type Four = [number, number, number, number];

/** A correction as this browser keeps it: the website's words, with the time it was measured, by which the
 * newer of the two is taken (calibration.ts). */
export type KeptCorrection = Correction & { measured_at: string | null };

/** key null: nothing is kept. c null: the one that was there goes. */
export function keepCorrection(key: string | null, c: KeptCorrection | null): void {
  if (key === null) return;
  try {
    if (c === null) localStorage.removeItem(key);
    else localStorage.setItem(key, JSON.stringify(c));
  } catch (e) {
    console.warn("the correction could not be kept in this browser:", String(e));
  }
}

function canKeep(key: string | null): boolean {
  try {
    if (key === null) return false;
    localStorage.setItem("depz.probe", "");
    localStorage.removeItem("depz.probe");
    return true;
  } catch {
    return false;
  }
}

export class Recalibration {
  /** After every measurement and every change. */
  onStatus: ((s: RecalibrationStatus) => void) | null = null;
  /** Why it stopped by itself; the pictures go on with the calibration in force. */
  error: DepzError | null = null;
  private _status: RecalibrationStatus | null = null;
  private readonly host: RecalibrationHost;
  private ended = false;
  private wake: (() => void) | null = null;
  private calls: Promise<unknown> = Promise.resolve();

  /** @internal */
  constructor(host: RecalibrationHost) {
    this.host = host;
  }

  /** null: not begun yet. */
  get status(): RecalibrationStatus | null {
    return this._status;
  }

  /** "continuous" measures and corrects, "manual" measures, "off" only watches now and then. */
  configure(mode: RecalibrationMode, profile: RecalibrationProfile = "normal"): Promise<void> {
    return this.request(JSON.stringify({ mode, profile }));
  }
  /** Measures and corrects now, in any mode; `status.busy` while it lasts. */
  trigger(): Promise<void> {
    return this.request("trigger");
  }
  /** Back to the calibration without a correction, and kept so in this browser. A camera only. */
  reset(): Promise<void> {
    return this.request("reset");
  }

  /** @internal With the stored correction in force, when there is one. */
  async begin(mode: RecalibrationMode, profile: RecalibrationProfile, eyeWidth: number): Promise<void> {
    const { calibration, isCamera, held, key, ask } = this.host;
    const stored: Four | null = held && [held.pitch, held.roll, held.yaw, held.ty];
    await this.serial(async () => { // what is asked meanwhile comes after it
      await ask("init", null);
      await this.take(await ask("recalOpen", { calibration, isCamera, keeps: canKeep(key), stored, eyeWidth, mode, profile }));
    });
    void this.run().catch((e: unknown) => {
      if (this.ended) return;
      this.error = e instanceof DepzError ? e : new DepzError(ErrorCode.Internal, String(e));
      console.warn("the recalibration stopped:", String(e));
      if (this._status) this.onStatus?.(this._status);
    });
  }

  /** @internal */
  end(): void {
    this.ended = true;
    this.wake?.();
  }

  private async request(what: string): Promise<void> {
    if (this.error !== null) throw this.error;
    if (this.ended) throw new DepzError(ErrorCode.InvalidState, "the pipeline was closed");
    await this.serial(async () => this.take(await this.host.ask("recalAsk", { what })));
    this.wake?.();
  }

  /** One call after the other: an older answer never overtakes a newer one. */
  private serial<T>(f: () => Promise<T>): Promise<T> {
    const r = this.calls.then(f);
    this.calls = r.catch(() => undefined);
    return r;
  }

  private async take(a: RecalibrationAnswer): Promise<number> {
    if (a.calibration !== null && !this.ended) await this.host.apply(a.calibration);
    if (a.keep !== null) {
      const [pitch, roll, yaw, ty] = a.keep;
      keepCorrection(this.host.key, { pitch, roll, yaw, ty, measured_at: new Date().toISOString() });
    }
    this._status = a.status;
    if (!this.ended) this.onStatus?.(a.status);
    return a.waitS;
  }

  private sleep(ms: number): Promise<void> {
    return new Promise((ok) => {
      const done = () => { clearTimeout(clock); this.wake = null; ok(); };
      const clock = setTimeout(done, ms);
      this.wake = done;
    });
  }

  private async run(): Promise<void> {
    let last = 0, picture: RawPicture | null = null;
    while (!this.ended) {
      const now = picture;
      const waitS = await this.serial(async () => this.take(await this.host.ask("recalStep", { picture: now }, now ? [now.data.buffer] : [])));
      if (this.ended) return;
      picture = null;
      if (waitS > 0) { await this.sleep(waitS * 1000); continue; }
      picture = await this.host.picture(last);
      if (picture === null) await this.sleep(100); // paused, or slower than this
      else last = picture.number;
    }
  }
}
