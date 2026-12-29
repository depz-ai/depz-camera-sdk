// SPDX-License-Identifier: Apache-2.0
// A model's file: fetched once, checked against the catalog's SHA-256, kept in the browser's cache.
import type { ModelRecord } from "./catalog.ts";
import { DepzError, ErrorCode } from "./errors.ts";

const RESOLVER = "https://depz.ai/api/public/get-model-file-link";
const CACHE = "depz-models";

function failed(m: ModelRecord, why: string): DepzError {
  return new DepzError(ErrorCode.DownloadFailed, `the model could not be loaded: ${why}`, { file: m.file });
}

async function isTheFile(m: ModelRecord, b: Uint8Array): Promise<boolean> {
  if (b.byteLength !== m.sizeBytes) return false;
  const sum = new Uint8Array(await crypto.subtle.digest("SHA-256", b as BufferSource));
  return Array.from(sum, (x) => x.toString(16).padStart(2, "0")).join("") === m.sha256;
}

/** The first member of a zip file (the models are published so); other bytes as they are. */
export async function unzipped(b: Uint8Array): Promise<Uint8Array> {
  const v = new DataView(b.buffer, b.byteOffset, b.byteLength);
  if (b.length < 30 || v.getUint32(0, true) !== 0x04034b50) return b;
  let end = b.length - 22;
  while (end > 0 && v.getUint32(end, true) !== 0x06054b50) end--;
  const at = v.getUint32(end + 16, true), method = v.getUint16(at + 10, true), size = v.getUint32(at + 20, true), local = v.getUint32(at + 42, true);
  const start = local + 30 + v.getUint16(local + 26, true) + v.getUint16(local + 28, true), body = b.subarray(start, start + size);
  if (method === 0) return body.slice();
  const out = new Blob([body as BlobPart]).stream().pipeThrough(new DecompressionStream("deflate-raw"));
  return new Uint8Array(await new Response(out).arrayBuffer());
}

async function download(url: string, m: ModelRecord, progress: (share: number) => void): Promise<Uint8Array> {
  const r = await fetch(url).catch((e: unknown) => { throw failed(m, String(e)); });
  if (!r.ok || r.body === null) throw failed(m, `HTTP ${r.status}`);
  const total = Number(r.headers.get("content-length")) || m.sizeBytes, parts: Uint8Array[] = [];
  let n = 0;
  const reader = r.body.getReader();
  for (;;) {
    const { done, value } = await reader.read().catch((e: unknown) => { throw failed(m, String(e)); });
    if (done) break;
    parts.push(value);
    n += value.length;
    progress(Math.min(1, n / total));
  }
  const all = new Uint8Array(n);
  let at = 0;
  for (const p of parts) { all.set(p, at); at += p.length; }
  return all;
}

/** index: a mirror ("<index>/<file>" is asked) in place of the catalog's own address. */
export async function loadModel(m: ModelRecord, index: string | null, progress: (share: number) => void): Promise<Uint8Array> {
  const key = `https://model.invalid/${m.file}/${m.sha256}`;
  const cache = await caches.open(CACHE).catch(() => null); // a private window may have none
  const kept = await cache?.match(key).then((r) => r?.arrayBuffer()).catch(() => null); // a cache that does not read: loaded again
  if (kept) {
    const b = new Uint8Array(kept);
    if (await isTheFile(m, b)) return b;
    await cache!.delete(key).catch(() => false);
  }
  let url: string;
  if (index !== null) {
    url = `${index.replace(/\/+$/, "")}/${encodeURIComponent(m.file)}`;
  } else {
    const r = await fetch(`${RESOLVER}?slug=${encodeURIComponent(m.file)}`).catch((e: unknown) => { throw failed(m, String(e)); });
    const link = r.ok ? ((await r.json().catch(() => null)) as { link?: unknown } | null)?.link : null;
    if (typeof link !== "string") throw failed(m, `no address for it (HTTP ${r.status})`);
    url = link;
  }
  const b = await unzipped(await download(url, m, progress)).catch((e: unknown) => { throw e instanceof DepzError ? e : failed(m, `it does not unpack: ${String(e)}`); });
  if (!(await isTheFile(m, b))) throw failed(m, "the file is not the catalog's");
  await cache?.put(key, new Response(b as BodyInit)).catch(() => undefined); // no room: loaded again next time
  return b;
}
