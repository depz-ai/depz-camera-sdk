// SPDX-License-Identifier: Apache-2.0
// How many pictures are shown in a second, over the last three seconds; of slower ones, over the last two pictures.
const WINDOW_MS = 3000;

export class Rate {
  private times: number[] = [];

  /** A picture is shown at `t` (ms): pictures a second, null for the first one. */
  note(t: number): number | null {
    this.times.push(t);
    while (this.times.length > 2 && t - this.times[0] > WINDOW_MS) this.times.shift();
    return this.times.length < 2 ? null : ((this.times.length - 1) * 1000) / (t - this.times[0]);
  }
  /** When the last picture was shown; null: none yet. */
  get last(): number | null {
    return this.times.at(-1) ?? null;
  }
  /** What comes now does not go on from what was: another model, a pause. */
  clear(): void {
    this.times = [];
  }
}
