// SPDX-License-Identifier: Apache-2.0
// What a start does now, as events: contracts/sdk/progress.json has the words and the rules, one event in every DEPZ SDK.

/** What a call is at. "camera": openCamera opens the stream and finds the calibration; "download": the model's file, only when it
 * is not kept in this browser; "prepare": the model on its engine; "picture": waiting for a pipeline's first frame.
 * "engines" is of the SDKs that install engine packs: a page is never told it. */
export type ProgressStep = "camera" | "download" | "prepare" | "picture" | "engines";
/** Where a step is. "going" is told at least once a second; "stopped": it did not do what it is for (the call says why, or
 * goes on with another engine). */
export type ProgressState = "begin" | "going" | "end" | "stopped";
/** What a step is doing when that is not its plain work (""). A page is told "checking" and "unpacking". */
export type ProgressDetail = "" | "waiting_for_other" | "checking" | "unpacking" | "building" | "warmup";

/** One event of what takes time. A number that is not known is null; none is a guess: secondsLeft is what is left of the bytes at
 * the speed of the last seconds. */
export interface ProgressEvent {
  readonly step: ProgressStep;
  readonly state: ProgressState;
  readonly detail: ProgressDetail;
  /** The camera's serial, the model's file or the engine; "" when there is none. */
  readonly name: string;
  /** Which of `items` files, from 1. */
  readonly item: number;
  readonly items: number;
  /** Bytes of this file so far. */
  readonly done: number | null;
  /** Bytes of this file. */
  readonly total: number | null;
  /** Over the last 5 seconds. */
  readonly bytesPerS: number | null;
  /** Only while bytes arrive. */
  readonly secondsLeft: number | null;
  /** How long no byte has come, while some are awaited. */
  readonly quietS: number | null;
  /** Since the step began. */
  readonly elapsedS: number;
  /** How long the same took on this computer before: not kept by a browser, always null in a page. */
  readonly earlierS: number | null;
  readonly earlierOtherModel: boolean;
}
export type ProgressListener = (event: ProgressEvent) => void;

/** One piece of what is done, as the worker says it. Internal. */
export type Work =
  | readonly ["begin", ProgressStep, string]
  | readonly ["detail", ProgressDetail]
  /** Of the file: so far, and in all (null: not known). */
  | readonly ["bytes", number, number | null]
  | readonly ["end"]
  | readonly ["stopped"];

let everywhere: ProgressListener | null = null;

/** The function that is told of every call without an `onProgress` of its own, also of those that run already; null: none, and
 * nothing is shown by itself. */
export function setProgress(listener: ProgressListener | null): void {
  everywhere = listener;
}

const TOLD_EVERY_S = 0.2, SPEED_WINDOW_S = 5, SPEED_AFTER_S = 3, EXACT = 1e-9;

/** The events of one call, made of its work. Internal. */
export class Teller {
  private readonly own: ProgressListener | null;
  private readonly now: () => number;
  private readonly ticks: boolean;
  private clock: ReturnType<typeof setInterval> | undefined;
  private silent = false;
  private at: { step: ProgressStep; name: string; item: number; items: number } | null = null;
  private detail: ProgressDetail = "";
  private began = 0;
  private last = 0;
  private done: number | null = null;
  private total: number | null = null;
  private awaited = false;
  private grew = 0;
  /** Bytes have come since they began to be awaited: waiting for the first ones is no speed. */
  private flows = false;
  private history: [number, number][] = [];

  /** `now` in seconds; `ticks`: a step in which nothing happens is told by a clock of its own. */
  constructor(own: ProgressListener | null = null, now = () => performance.now() / 1000, ticks = true) {
    [this.own, this.now, this.ticks] = [own, now, ticks];
  }

  /** The step that has begun and is not over. */
  get step(): ProgressStep | null {
    return this.at?.step ?? null;
  }

  /** Nothing more is told: the call was cancelled, or the pipeline is closed. */
  silence(): void {
    this.silent = true;
    this.over();
  }

  do(w: Work): void {
    if (w[0] === "begin") this.begin(w[1], w[2]);
    else if (w[0] === "detail") this.setDetail(w[1]);
    else if (w[0] === "bytes") this.bytes(w[1], w[2]);
    else this.finish(w[0]);
  }

  begin(step: ProgressStep, name: string, item = 1, items = 1, detail: ProgressDetail = ""): void {
    if (this.silent) return;
    this.over();
    [this.at, this.detail, this.began] = [{ step, name, item, items }, detail, this.now()];
    this.noBytes();
    if (this.ticks) this.clock = setInterval(() => this.going(), TOLD_EVERY_S * 1000);
    this.tell("begin");
  }

  file(name: string, item: number, items: number): void {
    if (this.at === null) return;
    Object.assign(this.at, { name, item, items });
    this.detail = "";
    this.noBytes();
    this.tell("going");
  }

  setDetail(detail: ProgressDetail): void {
    if (this.at === null) return;
    if (detail === this.detail) { this.going(); return; }
    [this.detail, this.awaited, this.history] = [detail, false, []];
    this.tell("going");
  }

  bytes(done: number, total: number | null): void {
    if (this.at === null) return;
    const changed = this.detail !== "", now = this.now();
    this.detail = "";
    if (!this.awaited || done < (this.done ?? 0)) [this.history, this.grew, this.flows] = [[], now, false];
    else if (done > (this.done ?? 0)) [this.grew, this.flows] = [now, true];
    [this.awaited, this.done] = [true, done];
    if (total !== null) this.total = total;
    if (changed) this.tell("going"); else this.going();
  }

  going(): void {
    if (this.at !== null && this.now() - this.last >= TOLD_EVERY_S - EXACT) this.tell("going");
  }

  /** Nothing when no step has begun. */
  finish(state: "end" | "stopped"): void {
    if (this.at === null) return;
    [this.detail, this.awaited, this.history] = ["", false, []];
    this.tell(state);
    this.over();
  }

  private over(): void {
    clearInterval(this.clock);
    this.at = null;
  }

  private noBytes(): void {
    [this.done, this.total, this.awaited, this.history] = [null, null, false, []];
  }

  private tell(state: ProgressState): void {
    const now = this.last = this.now();
    let bytesPerS: number | null = null, secondsLeft: number | null = null, quietS: number | null = null;
    if (this.awaited && this.done !== null && !(this.total && this.done >= this.total)) {
      quietS = now - this.grew;
      if (this.flows) this.history.push([now, this.done]);
      while (this.history.length > 2 && now - this.history[0][0] > SPEED_WINDOW_S) this.history.shift();
      const since = this.history.length ? now - this.history[0][0] : 0;
      if (since >= SPEED_AFTER_S) {
        bytesPerS = (this.done - this.history[0][1]) / since;
        if (this.total && bytesPerS > 0) secondsLeft = (this.total - this.done) / bytesPerS;
      }
    }
    try {
      (this.own ?? everywhere)?.({
        step: this.at!.step, state, detail: this.detail, name: this.at!.name, item: this.at!.item, items: this.at!.items,
        done: this.done, total: this.total, bytesPerS, secondsLeft, quietS, elapsedS: now - this.began, earlierS: null, earlierOtherModel: false,
      });
    } catch (e) { // the page's own error, as one of onFrame
      reportError(e);
    }
  }
}
