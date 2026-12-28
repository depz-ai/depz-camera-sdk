// SPDX-License-Identifier: Apache-2.0
// The mode a camera has for Firefox on Linux, which lists no size with both eyes: the pair cut into
// tiles that lie in lines of another length in the picture (contracts/cameras.json, hidden_modes).

/** Tile k stands at column k % (width / tileWidth) of the picture and belongs at column
 * k % (pairWidth / tileWidth) of the pair; both in reading order. What is left over is blank. */
export interface TiledMode {
  /** Of the picture, as the camera names it. */
  readonly width: number;
  readonly height: number;
  readonly fps: number;
  /** Both eyes side by side. */
  readonly pairWidth: number;
  readonly pairHeight: number;
  readonly tileWidth: number;
  readonly tileHeight: number;
  /** The first firmware number of the camera family that has it; null: none is released. */
  readonly fromFirmware: number | null;
}

const FLAT = 8; // of 255: what the browser's colour conversion may leave in a blank area

/** Whether the picture's lines behind the last tile are blank, as only this mode leaves them: a
 * picture of the world of the same size is not taken for a pair. */
export function restIsBlank(rgba: Uint8ClampedArray, m: TiledMode): boolean {
  const tiles = (m.pairWidth / m.tileWidth) * (m.pairHeight / m.tileHeight);
  const from = Math.ceil(tiles / (m.width / m.tileWidth)) * m.tileHeight * m.width * 4, to = m.width * m.height * 4;
  if (from >= to || rgba.length !== to) return false;
  const lo = [255, 255, 255], hi = [0, 0, 0];
  for (let i = from; i < to; i += 4) for (let c = 0; c < 3; c++) {
    const v = rgba[i + c];
    if (v < lo[c]) lo[c] = v;
    if (v > hi[c]) hi[c] = v;
  }
  return hi.every((h, c) => h - lo[c] <= FLAT);
}

/** The pair (RGBA) out of the picture (RGBA). */
export function untile(rgba: Uint8ClampedArray, m: TiledMode): Uint8ClampedArray<ArrayBuffer> {
  const across = m.width / m.tileWidth, own = m.pairWidth / m.tileWidth, count = own * (m.pairHeight / m.tileHeight);
  const from = new Uint32Array(rgba.buffer, rgba.byteOffset, m.width * m.height), pair = new Uint32Array(m.pairWidth * m.pairHeight);
  for (let k = 0; k < count;) { // tiles that lie side by side in both go together
    const n = Math.min(across - (k % across), own - (k % own), count - k);
    let a = Math.floor(k / across) * m.tileHeight * m.width + (k % across) * m.tileWidth;
    let b = Math.floor(k / own) * m.tileHeight * m.pairWidth + (k % own) * m.tileWidth;
    for (let y = 0; y < m.tileHeight; y++, a += m.width, b += m.pairWidth) pair.set(from.subarray(a, a + n * m.tileWidth), b);
    k += n;
  }
  return new Uint8ClampedArray(pair.buffer);
}
