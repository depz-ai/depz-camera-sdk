// SPDX-License-Identifier: Apache-2.0
// The calibration in a camera's first pictures: a strip of black and white cells at the top, one
// piece of the camera's record in each. The marker says that a picture carries a piece; a piece
// and the whole record have their own checks, so that a picture of the world is never taken for one.
// The format: contracts/first-frames (README.md, STRIP.md); tests/strip.test.ts reads its vectors.
// The strip stands in every second picture; the record is the camera's own, without the correction
// (a splined calibration may be packed: the core unpacks it).
import { DepzError, ErrorCode } from "./errors.ts";

const HEAD = 8, MARK = [1, 1, 0, 1, 0, 1, 0, 1, 0, 0, 1, 0, 1, 1, 0, 0], PIXELS = 38400, WIDTH = 1280, VERSION = 2;
const NAME_BYTES = 40; // of the record: what the tag is made of
/** Width and height of a cell, first the kind a camera draws at that width; every kind is looked for, and only the check sum tells which it is. */
const cellsOf = (width: number): readonly (readonly [number, number])[] => (width >= 3840 ? [[8, 4], [8, 2], [4, 4]] : [[4, 4], [8, 4], [8, 2]]);
/** Where in a cell's height its brightness is taken, for an even and an odd row of cells: in the middle; then at the outer lines
 * of the JPEG's blocks of 8. Chrome and Edge decode a camera's JPEG with libjpeg's fast transform, which overflows in blocks of
 * the sharpest cells when the camera compresses little: their lines 1 to 6 can then be wrong, 0 and 7 are right. Only the check sum tells which to take.
 * Cells 8 wide and 2 high have less contrast and need no second look. */
const HEIGHTS = [[[0.375, 0.625], [0.375, 0.625]], [[0.125, 0.125], [0.875, 0.875]]] as const;
const FLAT = 2, UNDER = 20; // an empty strip: one level, over a picture that differs by so much in half its columns
const TILE_STEP = 16, TILE_RATIO = 4, TILES = 20; // the looser test
const CLEAN_TO_END = 6, DOUBTFUL_MORE = 3, LONGEST_MESSAGE = 12543;
/** What reading the calibration may take, ms (`limits` of the vectors): in all, until a stream's first
 * picture, after the last piece that was not there before; and how often the stream is started. */
export const LIMIT_MS = 4000, FIRST_PICTURE_MS = 2000, STALL_MS = 1000, STARTS = 2;

const CRC = new Uint16Array(256);
for (let i = 0; i < 256; i++) {
  let c = i << 8;
  for (let k = 0; k < 8; k++) c = c & 0x8000 ? (c << 1) ^ 0x1021 : c << 1;
  CRC[i] = c;
}
function crc16(b: Uint8Array): number {
  let c = 0xffff;
  for (const x of b) c = ((c << 8) & 0xffff) ^ CRC[(c >> 8) ^ x];
  return c;
}

/** One picture's piece of the record. */
export interface Piece { tag: number; length: number; number: number; data: Uint8Array }

function parse(b: Uint8Array): Piece | null {
  const n = b.length - 2;
  if (n <= HEAD || crc16(b.subarray(0, n)) !== ((b[n] << 8) | b[n + 1]) || b[0] !== 0xd5 || b[1] !== 0x2c || b[2] !== VERSION) return null;
  const p = { tag: b[3], length: (b[4] << 8) | b[5], number: (b[6] << 8) | b[7], data: b.slice(HEAD, n) };
  return p.number * p.data.length < p.length ? p : null;
}

const stripSize = (w: number, h: number): [number, number] => {
  const cols = Math.min(w, WIDTH);
  return [cols, Math.floor(Math.min(Math.floor(PIXELS / cols), h) / 8) * 8];
};

/** A strip whose content did not arrive. `px`: the picture's brightness in the camera's own size. */
function isEmpty(px: (x: number, y: number) => number, w: number, h: number): boolean {
  const [cols, lines] = stripSize(w, h);
  if (lines === 0 || h < lines + 8) return false;
  let lo = 255, hi = 0;
  for (let y = 0; y < lines; y++) for (let x = 0; x < cols; x++) {
    const v = px(x, y);
    if (v < lo) lo = v;
    if (v > hi) hi = v;
    if (hi - lo > FLAT) return false;
  }
  let differ = 0;
  for (let x = 0; x < cols; x++) {
    let d = 0;
    for (let y = 0; y < 8; y++) d += px(x, lines + y) - px(x, lines - 8 + y);
    if (Math.abs(d) >= 8 * UNDER) differ++;
  }
  return 2 * differ >= cols;
}

/** The looser test, for a strip whose marker is damaged: the rhythm of its cells in a part of its place, or a
 * sharp edge right under it. It may hold a scene for a strip. */
function mayBeStrip(px: (x: number, y: number) => number, w: number, h: number): boolean {
  const [cols, lines] = stripSize(w, h), cell = cellsOf(w)[0][0], tiles = Math.floor(cols / 64);
  if (tiles === 0 || lines === 0) return false;
  if (h >= lines + 8) {
    const steps = (y: number): number => { // the columns with a sharp step above line y
      let n = 0;
      for (let x = 0; x < cols; x++) if (Math.abs(px(x, y) - px(x, y - 1)) >= UNDER) n++;
      return n;
    };
    const edge = steps(lines); // against a step inside the picture: a picture of noise has them everywhere
    if (4 * edge >= cols && edge >= 2 * steps(lines + 4)) return true;
  }
  let found = 0;
  for (let top = 0; top < lines; top += 8) for (let t = 0; t < tiles; t++) {
    let borders = 0, inside = 0;
    for (let y = top; y < top + 8; y++) for (let x = Math.max(t * 64, 1); x < (t + 1) * 64; x++) {
      const d = Math.abs(px(x, y) - px(x - 1, y));
      if (x % 8 === (cell === 4 ? 4 : 0)) borders += d; // with cells of 4 the others are borders of JPEG blocks too
      if (x % cell !== 0) inside += d;
    }
    if (borders >= 64 * TILE_STEP && borders * 8 * (64 - 64 / cell) >= TILE_RATIO * 64 * inside) found++;
  }
  return TILES * found >= tiles * (lines / 8);
}

/** No more pictures of a stream are left out: the strips a camera draws for the longest message (two rounds and two more). */
export function mostLeftOut(w: number, h: number): number {
  const [cols, lines] = stripSize(w, h), [cw, ch] = cellsOf(w)[w >= 3840 ? 1 : 0]; // a long record's cells
  const data = ((Math.floor(cols / cw) * Math.floor(lines / ch)) >> 3) - 10;
  return data > 0 ? 2 * Math.ceil(LONGEST_MESSAGE / data) + 2 : 0;
}

/** What a picture (RGBA, w x h) holds: "picture" (no strip), "strip" (one that did not read), "doubtful" (the
 * looser test holds it for one) or a piece. A browser may have mirrored or scaled it: `sizes` are the camera's own [w, h].
 * sends: the camera's firmware is known to send the strip; else the marker alone counts, and a scene that looks like a strip is a picture. */
export function readStrip(rgba: Uint8ClampedArray | Uint8Array, w: number, h: number, sizes: readonly (readonly [number, number])[], sends: boolean): Piece | "strip" | "doubtful" | "picture" {
  const fits = sizes.filter((s) => Math.abs(w / s[0] / (h / s[1]) - 1) < 0.02).sort((a, b) => Math.abs(a[0] - w) - Math.abs(b[0] - w));
  const own = fits.some(([W, H]) => W === w && H === h);
  let marked = false, doubtful = false;
  for (let turn = 0; turn < 4; turn++) {
    const px = (x: number, y: number): number => { // the brightness
      const i = ((turn & 2 ? h - 1 - y : y) * w + (turn & 1 ? w - 1 - x : x)) * 4;
      return (77 * rgba[i] + 150 * rgba[i + 1] + 29 * rgba[i + 2]) >> 8;
    };
    for (const [W, H] of fits) for (const [cw, ch] of cellsOf(W)) for (const heights of ch === 4 ? HEIGHTS : HEIGHTS.slice(0, 1)) {
      if (W < 16 * cw || H < ch) continue;
      const sx = (w / W) * cw, sy = (h / H) * ch;
      const at = (c: number, r: number): number => {
        let s = 0;
        for (const a of heights[r & 1]) for (const d of [0.375, 0.625]) s += px(Math.min(((c + d) * sx) | 0, w - 1), Math.min(((r + a) * sy) | 0, h - 1));
        return s / 4;
      };
      let lo = 255, hi = 0, s1 = 0, s0 = 0, n1 = 0;
      for (let i = 0; i < 16; i++) {
        const v = at(i, 0);
        if (MARK[i]) { lo = Math.min(lo, v); s1 += v; n1++; } else { hi = Math.max(hi, v); s0 += v; }
      }
      if (!(lo - hi >= 40)) continue;
      marked ||= heights === HEIGHTS[0]; // the second look counts for a whole piece only
      const t = (s1 / n1 + s0 / (16 - n1)) / 2;
      const [cols, rows] = stripSize(W, H);
      const C = Math.floor(cols / cw), n = (C * Math.floor(rows / ch)) >> 3, b = new Uint8Array(n);
      for (let i = 0; i < n * 8; i++) if (at(i % C, (i / C) | 0) > t) b[i >> 3] |= 128 >> (i & 7);
      const p = parse(b);
      if (p !== null) return p;
    }
    if (!sends || !own || turn > 1) continue; // upside down, the flat rest of a picture that came in part would pass for an empty strip
    marked ||= isEmpty(px, w, h);
    doubtful ||= !marked && mayBeStrip(px, w, h);
  }
  return marked ? "strip" : doubtful ? "doubtful" : "picture";
}

/** After so many pictures of a stream the looking ends in any case. */
export function longestLook(w: number, h: number): number {
  const [cols, lines] = stripSize(w, h), [cw, ch] = cellsOf(w)[0];
  const data = ((Math.floor(cols / cw) * Math.floor(lines / ch)) >> 3) - 10;
  return data > 0 ? 3 * (2 * Math.ceil(LONGEST_MESSAGE / data) + 2) : CLEAN_TO_END;
}

/** What a record says of its own length: the name and the body, each after its length (FORMAT.md 3). */
function ownLength(r: Uint8Array): number {
  const v = new DataView(r.buffer, r.byteOffset, r.length), name = r.length >= 2 ? v.getUint16(0, true) : 0;
  return r.length >= name + 6 ? name + 6 + v.getUint32(name + 2, true) : -1;
}

export type StartResult = "whole" | "damaged" | "none" | "unfinished";

/** One stream's first pictures: which of them nobody gets, and the calibration they carry. */
export class StartReader {
  /** false: the pattern is over, no picture has to be looked at any more. */
  looking = true;
  /** Whether the looser test still counts: not after CLEAN_TO_END clean pictures running. */
  get loose(): boolean { return this.known && this.clean < CLEAN_TO_END; }
  /** The looking ended by its longest time, or with one strip more than are left out. */
  gaveUp = false;
  /** A strip was seen: this camera sends its calibration, whether it came out or not. */
  sends = false;
  /** null: the reading goes on; "damaged": the camera sends its calibration and it did not come out; "none":
   * no strip, and the pictures were clean long enough to say so; "unfinished": no strip, and too few clean ones. */
  result: StartResult | null = null;
  record: Uint8Array | null = null;
  /** Pictures looked at, readable or not, and pieces that were not there before. */
  pictures = 0;
  pieces = 0;
  private readonly longest: number;
  private readonly most: number;
  private readonly known: boolean;
  private readonly verified: (record: Uint8Array) => boolean;
  private clean = 0;
  private doubts: number; // doubtful pictures that may still be left out
  private skipped = 0;
  private key = "";
  private readonly parts = new Map<number, Uint8Array>();

  /** w, h: the picture as the camera sends it. known: the camera's firmware is known to send the strip.
   * verified: the record's own check, and that it is this camera's. */
  constructor(w: number, h: number, known: boolean, verified: (record: Uint8Array) => boolean) {
    this.longest = longestLook(w, h);
    this.most = mostLeftOut(w, h);
    this.known = known;
    this.doubts = known ? DOUBTFUL_MORE : 0;
    this.verified = verified;
  }

  /** The stream's next picture (readStrip's answer; null: it could not be read). true: nobody gets it. */
  note(p: Piece | "strip" | "doubtful" | "picture" | null): boolean {
    if (!this.looking) return false;
    this.pictures++;
    const piece = typeof p === "object" ? p : null, strip = piece !== null || p === "strip";
    let out = strip;
    if (strip) { if (this.known) this.doubts++; } else if (p === "doubtful" && this.doubts > 0 && this.loose) { this.doubts--; out = true; }
    this.sends ||= strip;
    if (out && this.skipped >= this.most) { this.looking = false; this.gaveUp = true; this.stop(); return false; }
    if (out) { this.clean = 0; this.skipped++; } else if (p !== null) this.clean++;
    if (piece !== null && this.result === null && this.add(piece)) this.result = "whole";
    // A change of the exposure holds the pattern: at a camera that sends one, strips can follow clean pictures.
    if (this.clean >= CLEAN_TO_END && !this.known && !this.sends) this.looking = false;
    else if (this.pictures >= this.longest) { this.looking = false; this.gaveUp = out; }
    if (!this.looking || this.clean >= CLEAN_TO_END) this.stop();
    return out;
  }

  /** No more pictures are waited for: the result is there from here on. */
  stop(): void {
    this.result ??= this.sends ? "damaged" : this.clean >= CLEAN_TO_END ? "none" : "unfinished";
  }

  private add(p: Piece): boolean {
    const key = `${p.tag} ${p.length} ${p.data.length}`;
    if (key !== this.key) { this.key = key; this.parts.clear(); }
    if (!this.parts.has(p.number)) this.pieces++;
    this.parts.set(p.number, p.data);
    const n = Math.ceil(p.length / p.data.length);
    if (this.parts.size < n) return false;
    const all = new Uint8Array(n * p.data.length);
    for (const [i, d] of this.parts) all.set(d, i * d.length);
    const record = all.slice(0, p.length);
    if ((crc16(record.subarray(0, NAME_BYTES)) & 0xff) === p.tag && ownLength(record) === record.length && this.verified(record)) { this.record = record; return true; }
    this.parts.clear();
    return false;
  }
}

/** What a stream's reader has so far (StartReader). */
export type Look = Pick<StartReader, "result" | "record" | "pictures" | "pieces">;

/** A picture as a stream gives it: what is used here of the browser's VideoFrame. */
export interface StreamPicture {
  readonly format: string | null;
  readonly visibleRect: { readonly width: number; readonly height: number } | null;
  allocationSize(): number;
  copyTo(to: Uint8Array): Promise<readonly { offset: number; stride: number }[]>;
  close(): void;
}
/** Its brightness as a grey picture; null: it has no plane of it. Only bytes are copied: whatever draws a picture, in a
 * worker too, waits in Chrome for a page that is busy. */
export async function greyPicture(p: StreamPicture): Promise<{ data: Uint8ClampedArray; width: number; height: number } | null> {
  if (p.visibleRect === null || !/^(I4(20|22|44)A?|NV12)$/.test(p.format ?? "")) return null;
  const { width, height } = p.visibleRect, bytes = new Uint8Array(p.allocationSize()), [{ offset, stride }] = await p.copyTo(bytes);
  const data = new Uint8ClampedArray(width * height * 4).fill(255);
  for (let y = 0, i = 0; y < height; y++) for (let x = 0, at = offset + y * stride; x < width; x++, i += 4) data[i] = data[i + 1] = data[i + 2] = bytes[at + x];
  return { data, width, height };
}

/** Looks at every picture of a stream as it comes, whenever the page asks for what was found. `look` closes its picture. */
export class EveryPicture<P> {
  private readonly reader: ReadableStreamDefaultReader<P>;
  private news: Look | null = null;
  private over = false;
  private wake = (): void => undefined;

  constructor(pictures: ReadableStream<P>, look: (p: P) => Promise<Look>) {
    this.reader = pictures.getReader();
    this.run(look).catch(() => undefined).finally(() => { // a stream that breaks off: the page hears of it from its track
      this.end();
      this.wake();
    });
  }
  private async run(look: (p: P) => Promise<Look>): Promise<void> {
    while (!this.over) {
      const { value } = await this.reader.read();
      if (value === undefined) return;
      this.news = await look(value);
      if (this.news.result !== null) return;
      this.wake();
    }
  }
  /** The newest answer that was not given yet; null: no picture came within the time, or none comes any more. */
  async seen(ms: number): Promise<Look | null> {
    if (this.news === null && !this.over) await new Promise<void>((ok) => {
      const clock = setTimeout(ok, ms);
      this.wake = () => { clearTimeout(clock); ok(); };
    });
    const news = this.news;
    this.news = null;
    return news;
  }
  end(): void {
    this.over = true;
    this.reader.cancel().catch(() => undefined);
  }
}

/** A camera's stream as readStarts looks at it. */
export interface Start {
  /** Looks at the next picture; null: none came within the time. Throws when the stream breaks off. */
  next(ms: number): Promise<Look | null>;
  /** No more is waited for. */
  stop(): Promise<Look>;
  close(): void;
}
export interface FirstPictures<S> {
  /** The last stream, still running. */
  start: S;
  result: StartResult;
  record: Uint8Array | null;
}

async function readStart(s: Start, until: number, now: () => number): Promise<Look> {
  let wait = Math.min(until, now() + FIRST_PICTURE_MS), pictures = 0, pieces = 0;
  for (;;) {
    const left = wait - now(), l = left > 0 ? await s.next(left) : null;
    if (l === null) return s.stop();
    if (l.result !== null) return l;
    if (pictures === 0 || l.pieces > pieces) wait = Math.min(until, now() + STALL_MS);
    [pictures, pieces] = [l.pictures, l.pieces];
  }
}

/** A camera's calibration out of the first pictures of at most two starts of its stream. sends: the camera is
 * known to send it: it is started again also when nothing of it was seen, or the stream was refused or broke
 * off. Any other camera only after a damaged one: from then on it is known. now: milliseconds. */
export async function readStarts<S extends Start>(open: () => Promise<S>, sends: boolean, now: () => number): Promise<FirstPictures<S>> {
  const until = now() + LIMIT_MS;
  let best: Omit<FirstPictures<S>, "start"> | null = null, last: S | null = null, failed: unknown = null;
  for (let i = 0; i < STARTS && (i === 0 || (sends && now() < until)); i++) {
    last?.close();
    last = null;
    try {
      last = await open();
      const { result, record } = await readStart(last, until, now);
      if (best === null || result === "whole" || result === "damaged") best = { result: result!, record };
      if (result === "whole") break;
      sends ||= result === "damaged";
    } catch (e) {
      last?.close();
      last = null;
      if (!sends || (e instanceof DepzError && e.code === ErrorCode.CameraPermissionDenied)) throw e; // no second question
      failed = e;
    }
  }
  if (best === null) throw failed;
  if (sends && best.result !== "whole") last?.close();
  return { start: last!, ...best };
}
