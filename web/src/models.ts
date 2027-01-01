// SPDX-License-Identifier: Apache-2.0
// A model's file: fetched once, checked against the catalog's SHA-256, kept in the browser's cache. A download
// that was cut is kept in pieces, apart from the whole files, and gone on from.
import type { ModelRecord } from "./catalog.ts";
import { DepzError, ErrorCode } from "./errors.ts";
import type { Work } from "./progress.ts";
import { cancelled, throwIfStopped } from "./stop.ts";

const RESOLVER = "https://depz.ai/api/public/get-model-file-link";
const CACHE = "depz-models", PARTS = "depz-models-part";
const PIECE = 1 << 20; // so much is lost at most when the page is closed
const PART_DAYS = 7; // contracts/sdk/progress.json: partial_file_kept_days
const NOT_THE_FILE = "the file is not the catalog's";

function failed(m: ModelRecord, why: string): DepzError {
  return new DepzError(ErrorCode.DownloadFailed, `the model could not be loaded: ${why}`, { file: m.file });
}

async function isTheFile(m: ModelRecord, b: Uint8Array): Promise<boolean> {
  if (b.byteLength !== m.sizeBytes) return false;
  const sum = new Uint8Array(await crypto.subtle.digest("SHA-256", b as BufferSource));
  return Array.from(sum, (x) => x.toString(16).padStart(2, "0")).join("") === m.sha256;
}

const isZip = (b: Uint8Array): boolean => b.length >= 30 && b[0] === 0x50 && b[1] === 0x4b && b[2] === 3 && b[3] === 4;

/** The first member of a zip file (the models are published so); other bytes as they are. */
export async function unzipped(b: Uint8Array): Promise<Uint8Array> {
  if (!isZip(b)) return b;
  const v = new DataView(b.buffer, b.byteOffset, b.byteLength);
  let end = b.length - 22;
  while (end > 0 && v.getUint32(end, true) !== 0x06054b50) end--;
  const at = v.getUint32(end + 16, true), method = v.getUint16(at + 10, true), size = v.getUint32(at + 20, true), local = v.getUint32(at + 42, true);
  const start = local + 30 + v.getUint16(local + 26, true) + v.getUint16(local + 28, true), body = b.subarray(start, start + size);
  if (method === 0) return body.slice();
  const out = new Blob([body as BlobPart]).stream().pipeThrough(new DecompressionStream("deflate-raw"));
  return new Uint8Array(await new Response(out).arrayBuffer());
}

function joined(pieces: readonly Uint8Array[]): Uint8Array {
  const all = new Uint8Array(pieces.reduce((n, p) => n + p.length, 0));
  let at = 0;
  for (const p of pieces) { all.set(p, at); at += p.length; }
  return all;
}

/** What is there of one model's download: pieces by the place they begin at, in a cache of their own, under the wanted hash. One
 * page keeps no more than the file itself; two that load the same one and went on from different places can leave about twice that, until
 * the next load lets go of what does not join, or for PART_DAYS. Without a cache: nothing is kept. */
class Part {
  private readonly cache: Cache | null;
  private readonly prefix: string;
  private writing: Promise<unknown> = Promise.resolve();
  private on: boolean;

  private constructor(m: ModelRecord, cache: Cache | null) {
    [this.cache, this.on, this.prefix] = [cache, cache !== null, `https://model.invalid/part/${m.file}/${m.sha256}/`];
  }

  /** What is too old of any model is let go here. */
  static async open(m: ModelRecord): Promise<Part> {
    const cache = await globalThis.caches?.open(PARTS).catch(() => null) ?? null;
    for (const k of await cache?.keys().catch(() => []) ?? []) {
      const kept = await cache!.match(k).catch(() => undefined), age = Date.now() - Number(kept?.headers.get("x-depz-time"));
      if (!(Math.abs(age) < PART_DAYS * 86_400_000)) await cache!.delete(k).catch(() => false);
    }
    return new Part(m, cache);
  }

  private async places(): Promise<[number, Request][]> {
    const all = await this.cache?.keys().catch(() => []) ?? [];
    return all.filter((k) => k.url.startsWith(this.prefix)).map((k): [number, Request] => [Number(k.url.slice(this.prefix.length)), k]).sort((a, b) => a[0] - b[0]);
  }

  /** The pieces from the beginning on without a gap; the others are let go. total: of the whole download. */
  async read(): Promise<{ pieces: Uint8Array[]; have: number; total: number }> {
    const pieces: Uint8Array[] = [];
    let have = 0, total = 0;
    for (const [at, k] of await this.places()) {
      const r = await this.cache!.match(k).catch(() => undefined), of = Number(r?.headers.get("x-depz-total"));
      const b = at === have && of > 0 && (total === 0 || of === total) ? await r!.arrayBuffer().catch(() => null) : null;
      if (b === null || b.byteLength === 0 || have + b.byteLength > of) { await this.cache!.delete(k).catch(() => false); continue; }
      pieces.push(new Uint8Array(b));
      [have, total] = [have + b.byteLength, of];
    }
    return { pieces, have, total };
  }

  /** Not waited for. No room: nothing more of it is kept. */
  write(at: number, b: Uint8Array, total: number): void {
    if (!this.on) return;
    const kept = new Response(b as BodyInit, { headers: { "x-depz-total": String(total), "x-depz-time": String(Date.now()) } });
    this.writing = this.writing.then(() => (this.on ? this.cache!.put(this.prefix + at, kept) : undefined)).catch(() => { this.on = false; });
  }

  async written(): Promise<void> {
    await this.writing;
  }

  async drop(): Promise<void> {
    await this.writing;
    for (const [, k] of await this.places()) await this.cache!.delete(k).catch(() => false);
  }
}

type Tell = (w: Work) => void;

/** The bytes at `url`, gone on from `part` when the server gives the rest. */
async function download(url: string, m: ModelRecord, part: Part, tell: Tell, signal: AbortSignal | null): Promise<{ bytes: Uint8Array; resumed: boolean }> {
  const why = (e: unknown): DepzError => (signal?.aborted ? cancelled() : failed(m, String(e)));
  let { pieces, have, total }: { pieces: Uint8Array[]; have: number; total: number | null } = await part.read();
  if (have === 0) total = null;
  tell(["bytes", have, total]); // awaited from here on: how long the server says nothing is told
  if (have > 0 && have === total) return { bytes: joined(pieces), resumed: true };
  let r: Response | null = null;
  if (have > 0) {
    // a page of another address does not read Content-Range: the length of the rest says whether it is the rest
    r = await fetch(url, { signal, headers: { Range: `bytes=${have}-` } }).catch(() => null); // refused with this header, or no network: the next one tells
    throwIfStopped(signal);
    if (r?.status !== 206 || Number(r.headers.get("content-length")) !== total! - have) {
      if (r?.status !== 200) { await r?.body?.cancel().catch(() => undefined); r = null; }
    }
  }
  const resumed = r?.status === 206;
  r ??= await fetch(url, { signal }).catch((e: unknown) => { throw why(e); });
  if (!r.ok || r.body === null) throw failed(m, `HTTP ${r.status}`);
  if (!resumed) {
    if (have > 0) await part.drop();
    [pieces, have, total] = [[], 0, Number(r.headers.get("content-length")) || null];
  }
  const most = m.sizeBytes + PIECE; // packed or not, the file is not longer
  let fresh: Uint8Array[] = [], size = 0;
  const keep = (): void => {
    if (size === 0) return;
    const b = joined(fresh);
    pieces.push(b);
    if (total !== null && have <= total) part.write(have - size, b, total);
    [fresh, size] = [[], 0];
  };
  const reader = r.body.getReader();
  tell(["bytes", have, total]);
  try {
    for (;;) {
      const { done, value } = await reader.read();
      if (done) break;
      fresh.push(value);
      [size, have] = [size + value.length, have + value.length];
      if (total !== null && have > total) total = null; // sent packed by the server: its length is another
      if (have > most) throw NOT_THE_FILE;
      if (size >= PIECE) keep();
      tell(["bytes", have, total]);
    }
  } catch (e) {
    if (e === NOT_THE_FILE) {
      await reader.cancel().catch(() => undefined);
      await part.drop();
      throw failed(m, NOT_THE_FILE);
    }
    keep();
    await part.written();
    throw why(e);
  }
  keep();
  return { bytes: joined(pieces), resumed };
}

/** index: a mirror ("<index>/<file>" is asked) in place of the catalog's own address. `tell`: nothing when the file is kept already. */
export async function loadModel(m: ModelRecord, index: string | null, tell: Tell = () => undefined, signal: AbortSignal | null = null): Promise<Uint8Array> {
  const key = `https://model.invalid/${m.file}/${m.sha256}`;
  const cache = await globalThis.caches?.open(CACHE).catch(() => null) ?? null; // a private window may have none
  const kept = await cache?.match(key).then((r) => r?.arrayBuffer()).catch(() => null); // a cache that does not read: loaded again
  if (kept) {
    const b = new Uint8Array(kept);
    if (await isTheFile(m, b)) return b;
    await cache!.delete(key).catch(() => false);
  }
  throwIfStopped(signal);
  tell(["begin", "download", m.file]);
  try {
    const b = await fetched(m, index, tell, signal);
    throwIfStopped(signal);
    await cache?.put(key, new Response(b as BodyInit)).catch(() => undefined); // no room: loaded again next time
    tell(["end"]);
    return b;
  } catch (e) {
    tell(["stopped"]);
    throw e;
  }
}

async function fetched(m: ModelRecord, index: string | null, tell: Tell, signal: AbortSignal | null): Promise<Uint8Array> {
  let url: string;
  if (index !== null) {
    url = `${index.replace(/\/+$/, "")}/${encodeURIComponent(m.file)}`;
  } else {
    const r = await fetch(`${RESOLVER}?slug=${encodeURIComponent(m.file)}`, { signal }).catch((e: unknown) => { throw signal?.aborted ? cancelled() : failed(m, String(e)); });
    const link = r.ok ? ((await r.json().catch(() => null)) as { link?: unknown } | null)?.link : null;
    throwIfStopped(signal);
    if (typeof link !== "string") throw failed(m, `no address for it (HTTP ${r.status})`);
    url = link;
  }
  const part = await Part.open(m);
  for (;;) {
    const { bytes, resumed } = await download(url, m, part, tell, signal);
    if (isZip(bytes)) tell(["detail", "unpacking"]);
    let why = NOT_THE_FILE;
    const b = await unzipped(bytes).catch((e: unknown) => { why = `it does not unpack: ${String(e)}`; return null; });
    if (b !== null) tell(["detail", "checking"]);
    const good = b !== null && await isTheFile(m, b);
    await part.drop(); // whole now, or of no use
    if (good) return b;
    if (!resumed) throw failed(m, why); // else once more, from the beginning
    throwIfStopped(signal);
  }
}
