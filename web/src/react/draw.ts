// SPDX-License-Identifier: Apache-2.0
// Pictures and depth onto a canvas. Near is red, far is blue, no depth is dark: as in the DEPZ viewer.
import type { FloatMap, Picture } from "../protocol.ts";

const SPECTRAL = ["9e0142", "d53e4f", "f46d43", "fdae61", "fee08b", "ffffbf", "e6f598", "abdda4", "66c2a5", "3288bd", "5e4fa2"];
const LUT = new Uint32Array(256);
{
  const stops = SPECTRAL.map((s) => [0, 2, 4].map((i) => parseInt(s.slice(i, i + 2), 16)));
  for (let i = 0; i < 256; i++) {
    const t = (i / 255) * (stops.length - 1), k = Math.min(stops.length - 2, Math.floor(t));
    const [r, g, b] = [0, 1, 2].map((c) => Math.round(stops[k][c] + (stops[k + 1][c] - stops[k][c]) * (t - k)));
    LUT[i] = (255 << 24) | (b << 16) | (g << 8) | r;
  }
}
const NO_DEPTH = (255 << 24) | (13 << 16) | (13 << 8) | 13;

function paper(canvas: HTMLCanvasElement, width: number, height: number): CanvasRenderingContext2D {
  if (canvas.width !== width || canvas.height !== height) { canvas.width = width; canvas.height = height; }
  return canvas.getContext("2d")!;
}

export function drawPicture(canvas: HTMLCanvasElement, p: Picture): void {
  paper(canvas, p.width, p.height).putImageData(new ImageData(p.data, p.width, p.height), 0, 0);
}

/** The distances the colours run between: the nearest and farthest 2 % left out. */
export function depthRange(d: FloatMap): [number, number] | null {
  const seen: number[] = [];
  for (let i = 0; i < d.data.length; i += 37) if (d.data[i] > 0) seen.push(d.data[i]);
  if (seen.length < 20) return null;
  seen.sort((a, b) => a - b);
  return [seen[Math.floor(seen.length * 0.02)], seen[Math.floor(seen.length * 0.98)]];
}

/** On a log scale: near distances get more of the colours. */
export function drawDepth(canvas: HTMLCanvasElement, d: FloatMap, [near, far]: readonly [number, number]): void {
  const out = new ImageData(d.width, d.height), px = new Uint32Array(out.data.buffer);
  const lo = Math.log(Math.max(near, 0.05)), k = 255 / Math.max(Math.log(Math.max(far, 0.06)) - lo, 0.01);
  for (let i = 0; i < px.length; i++) {
    const z = d.data[i];
    px[i] = z > 0 ? LUT[Math.max(0, Math.min(255, Math.round((Math.log(z) - lo) * k)))] : NO_DEPTH;
  }
  paper(canvas, d.width, d.height).putImageData(out, 0, 0);
}
