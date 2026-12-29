// SPDX-License-Identifier: Apache-2.0
// The network Fast on the graphics card through WebGL 2, for a browser without WebGPU: shaders of our own, no library.
// A tensor is a texture of 32-bit numbers: four channels in a texel, the groups of four side by side as tiles. Each step
// of the plan (webglPlan.ts) is one drawing into the texture of its output. Internal; loaded only when it is asked for.
import type { NetworkInput } from "./core.ts";
import { DepzError, ErrorCode } from "./errors.ts";
import { readGraph } from "./onnx.ts";
import { webglContextSoon } from "./webglContext.ts";
import { type ConvStep, type InputPicture, type Plan, planOf, type Post, type Shape, type Step, type Table } from "./webglPlan.ts";

const WIDEST = 2048; // of a tensor's texture, when its tiles allow it; every WebGL 2 has 2048 and nearly every one 4096

const HEAD = `#version 300 es
precision highp float; precision highp int; precision highp sampler2D;
uniform ivec4 O; // of the output, as S below: columns and rows of a tile, tiles side by side, tiles in all
uniform sampler2D W; // the step's table
out vec4 result;
`;
const VERTEX = `#version 300 es
void main() { gl_Position = vec4(gl_VertexID == 1 ? 3. : -1., gl_VertexID == 2 ? 3. : -1., 0., 1.); }`;
// x * the normal distribution's integral; Abramowitz and Stegun 7.1.26, right to 1.5e-7
const GELU = `vec4 gelu(vec4 x) { vec4 a = abs(x), t = 1. / (1. + .23164190 * a);
  vec4 p = ((((1.061405429 * t - 1.453152027) * t + 1.421413741) * t - .284496736) * t + .254829592) * t;
  return max(x, 0.) - .5 * a * p * exp(-.5 * x * x); }
`;
/** Goes through the tiles of input n at the place p: x is each four channels in turn. */
const tiles = (n: number, body: string, count = `S${n}.w`): string => `
      { ivec2 a = p; for (int i = 0; i < ${count}; i++) { vec4 x = texelFetch(T${n}, a, 0); ${body}
        a.x += S${n}.x; if (a.x >= S${n}.x * S${n}.z) a = ivec2(p.x, a.y + S${n}.y); } }`;

function shaderOf(inputs: number, post: readonly Post[], body: string, more = ""): string {
  let text = HEAD, k = 0;
  for (let i = 0; i < inputs; i++) text += `uniform sampler2D T${i}; uniform ivec4 S${i};\n`;
  const own = post.map((p) => {
    if ("with" in p) { text += `uniform sampler2D P${k};\n`; return `v ${p.op === "add" ? "+=" : "*="} texelFetch(P${k++}, at, 0);`; } // the same shape: the same place
    if (p.op === "leaky") { text += `uniform float L;\n`; return "v = max(v, 0.) + L * min(v, 0.);"; }
    return p.op === "relu" ? "v = max(v, 0.);" : "v = gelu(v);";
  });
  if (post.some((p) => p.op === "gelu")) text += GELU;
  return `${text}${more}
void main() {
  ivec2 at = ivec2(gl_FragCoord.xy), tile = at / O.xy, q = at - tile * O.xy;
  int s = tile.y * O.z + tile.x;
  vec4 v = vec4(0.);
${body}
  ${own.join("\n  ")}
  result = v;
}`;
}

function convolution(c: ConvStep): string {
  const more = "uniform ivec2 K, G, D; uniform int N;\n"; // kernel, stride, pad; channels that go through it, when not all do
  const [kh, kw] = c.kernel, one = kh * kw === 1, places = `K.y * K.x`;
  if (c.kind === "depthwise") return shaderOf(1, c.post, `
  ivec2 base = q + ivec2(s % S0.z, s / S0.z) * S0.xy;
  for (int k = 0; k < ${places}; k++) {
    ivec2 d = ivec2(k % K.x, k / K.x) - D, p = q * G + d;
    if (p.x >= 0 && p.y >= 0 && p.x < S0.x && p.y < S0.y) v += texelFetch(T0, base + d, 0) * texelFetch(W, ivec2(k, s), 0);
  }
  v += texelFetch(W, ivec2(${places}, s), 0);`, more);
  const mul = "v += mat4(texelFetch(W, ivec2(c, row), 0), texelFetch(W, ivec2(c + 1, row), 0), texelFetch(W, ivec2(c + 2, row), 0), texelFetch(W, ivec2(c + 3, row), 0)) * x; c += 4;";
  const all = c.inputs.map((_, n) => tiles(n, mul, c.partial ? "(N + 3) / 4" : undefined)).join("");
  const sum = c.kind === "transposed" ? `
  ivec2 t = q + D;
  for (int y = t.y % G.y; y < K.y; y += G.y) for (int x = t.x % G.x; x < K.x; x += G.x) {
    ivec2 p = (t - ivec2(x, y)) / G;
    if (t.x < x || t.y < y || p.x >= S0.x || p.y >= S0.y) continue;
    int c = 0, row = s * ${places} + y * K.x + x;${all}
  }` : one ? `
  ivec2 p = q * G; int c = 0, row = s;${all}` : `
  for (int k = 0; k < ${places}; k++) {
    ivec2 p = q * G + ivec2(k % K.x, k / K.x) - D;
    ${c.clamp ? "p = clamp(p, ivec2(0), S0.xy - 1);" : "if (p.x < 0 || p.y < 0 || p.x >= S0.x || p.y >= S0.y) continue;"}
    int c = 0, row = s * ${places} + k;${all}
  }`;
  const bias = `
  v += texelFetch(W, ivec2(textureSize(W, 0).x - 1, s * ${places}), 0);`;
  if (!c.partial) return shaderOf(c.inputs.length, c.post, sum + bias, more);
  return shaderOf(1, c.post, `
  vec4 old = texelFetch(T0, at, 0);
  if (s * 4 < N) {${sum}${bias}
  }
  v = mix(old, v, lessThan(s * 4 + ivec4(0, 1, 2, 3), ivec4(N)));`, more);
}

const MATCH = (post: readonly Post[]): string => shaderOf(2, post, `
  ivec4 d = q.x - s * 4 - ivec4(0, 1, 2, 3); // where the right eye would see it
  ivec2 a = q, b = ivec2(0, q.y);
  for (int i = 0; i < S0.w; i++) {
    vec4 l = texelFetch(T0, a, 0);
    if (d.x >= 0) v.x += dot(l, texelFetch(T1, b + ivec2(d.x, 0), 0));
    if (d.y >= 0) v.y += dot(l, texelFetch(T1, b + ivec2(d.y, 0), 0));
    if (d.z >= 0) v.z += dot(l, texelFetch(T1, b + ivec2(d.z, 0), 0));
    if (d.w >= 0) v.w += dot(l, texelFetch(T1, b + ivec2(d.w, 0), 0));
    a.x += S0.x; b.x += S0.x; if (b.x >= S0.x * S0.z) { a = ivec2(q.x, a.y + S0.y); b = ivec2(0, b.y + S0.y); }
  }
  v /= float(N);`, "uniform int N;\n"); // channels

/** The mean along the rows (G.x = 1) or the columns; `squares`: of the squares of the distance from T1. */
const mean = (squares: boolean): string => shaderOf(squares ? 2 : 1, [], `
  ivec2 a = q + ivec2(s % S0.z, s / S0.z) * S0.xy; int n = G.x == 1 ? S0.x : S0.y;
  ${squares ? "vec4 m = texelFetch(T1, ivec2(s % S1.z, s / S1.z), 0);" : ""}
  for (int i = 0; i < n; i++) { vec4 x = texelFetch(T0, a + G * i, 0)${squares ? " - m; x *= x" : ""}; v += x; }
  v /= float(n);`, "uniform ivec2 G;\n");
const NORM = (post: readonly Post[]): string => shaderOf(3, post, `
  v = (texelFetch(T0, at, 0) - texelFetch(T1, ivec2(s % S1.z, s / S1.z), 0)) * inversesqrt(texelFetch(T2, ivec2(s % S2.z, s / S2.z), 0) + E);
  v = v * texelFetch(W, ivec2(s, 0), 0) + texelFetch(W, ivec2(s, 1), 0);`, "uniform float E;\n");

/** `four`: four pixels side by side in one texel, as the page reads them. */
const expect = (values: boolean, four: boolean): string => {
  const at = "ivec2((i % S0.z) * S0.x, (i / S0.z) * S0.y)", there = "lessThan(i * 4 + ivec4(0, 1, 2, 3), ivec4(N))";
  return shaderOf(values ? 2 : 1, [], four ? "  for (int j = 0; j < 4; j++) v[j] = one(ivec2(q.x * 4 + j, q.y));" : "  v.x = one(q);", `uniform int N, Z;
float one(ivec2 p) {
  float top = -1e30, sum = 0., all = 0.;
  for (int i = 0; i < S0.w; i++) { vec4 x = mix(vec4(-1e30), texelFetch(T0, p + ${at}, 0), ${there}); top = max(top, max(max(x.x, x.y), max(x.z, x.w))); }
  for (int i = 0; i < S0.w; i++) {
    vec4 e = mix(vec4(0.), exp(texelFetch(T0, p + ${at}, 0) - top), ${there});
    all += dot(e, vec4(1.));
    sum += dot(e, ${values ? "texelFetch(T1, p / Z + ivec2((i % S1.z) * S1.x, (i / S1.z) * S1.y), 0)" : "texelFetch(W, ivec2(i, 0), 0)"});
  }
  return sum / all;
}
`);
};

type Numbers = readonly number[];
interface Tensor { texture: WebGLTexture; frame: WebGLFramebuffer; size: Numbers }
interface Drawing { program: WebGLProgram; textures: [string, WebGLTexture][]; numbers: [string, Numbers][]; reals: [string, number][]; output: Tensor }

/** How a tensor's tiles lie: [columns, rows, tiles side by side, tiles in all]. The number side by side divides the
 * whole, so that nothing is drawn for nobody. */
export function layoutOf([c, h, w]: Shape, widest = WIDEST): Numbers {
  const all = Math.ceil(c / 4);
  let side = Math.max(1, Math.min(all, Math.floor(widest / w)));
  while (all % side !== 0) side--;
  return [w, h, side, all];
}

export class WebglNetwork {
  private readonly gl: WebGL2RenderingContext;
  private readonly programs = new Map<string, WebGLProgram>();
  private readonly places = new Map<WebGLProgram, Map<string, WebGLUniformLocation | null>>();
  private readonly drawings: Drawing[] = [];
  private readonly inputs: { from: number; picture: InputPicture; tensor: Tensor; texels: Float32Array }[] = [];
  private readonly buffer: WebGLBuffer;
  private readonly answer: Tensor;
  private last = 0; // milliseconds from the last drawing to the answer
  private closed = false;
  /** Bytes in the graphics card's textures. */
  bytes = 0;

  private constructor(gl: WebGL2RenderingContext, plan: Plan, names: readonly string[]) {
    this.gl = gl;
    gl.disable(gl.DITHER);
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 4);
    const until = new Map<string, number>(), tensors = new Map<string, Tensor>(), free: Tensor[] = [], tables = new Map<Table, WebGLTexture>();
    const read = (s: Step): string[] => [...s.inputs, ...s.post.flatMap((p) => ("with" in p ? [p.with] : []))];
    plan.steps.forEach((s, i) => { for (const x of read(s)) until.set(x, i); });
    const take = (shape: Shape): Tensor => { // a texture nobody reads any more serves again
      const size = layoutOf(shape), wide = size[0] * size[2], high = size[1] * (size[3] / size[2]);
      const i = free.findIndex((t) => t.size[0] * t.size[2] === wide && t.size[1] * (t.size[3] / t.size[2]) === high);
      if (i >= 0) return { ...free.splice(i, 1)[0], size };
      const texture = this.texture(wide, high, null), frame = gl.createFramebuffer()!;
      gl.bindFramebuffer(gl.FRAMEBUFFER, frame);
      gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, texture, 0);
      const state = gl.checkFramebufferStatus(gl.FRAMEBUFFER);
      if (state !== gl.FRAMEBUFFER_COMPLETE) throw new Error(`the graphics driver does not draw into ${wide}x${high} numbers of 32 bits (${state})`);
      return { texture, frame, size };
    };
    const table = (t: Table): WebGLTexture => { let x = tables.get(t); if (!x) tables.set(t, x = this.texture(t.width, t.height, t.data)); return x; };
    const of = (n: number, t: Tensor): Pick<Drawing, "textures" | "numbers"> => ({ textures: [[`T${n}`, t.texture]], numbers: [[`S${n}`, t.size]] });
    const draw = (source: string, from: Tensor[], output: Tensor, more: Partial<Drawing> = {}): void => {
      const parts = from.map((t, n) => of(n, t));
      this.drawings.push({
        program: this.program(source), output, reals: more.reals ?? [],
        textures: [...parts.flatMap((p) => p.textures), ...(more.textures ?? [])], numbers: [["O", output.size], ...parts.flatMap((p) => p.numbers), ...(more.numbers ?? [])],
      });
    };

    for (const picture of plan.inputs) {
      const tensor = take(picture.shape), [, h, w] = picture.shape;
      tensors.set(picture.name, tensor);
      this.inputs.push({ from: names.indexOf(picture.from), picture, tensor, texels: new Float32Array(w * h * 4) });
    }
    plan.steps.forEach((s, i) => {
      const from = s.inputs.map((x) => tensors.get(x)!), shape = plan.shapes.get(s.output)!, isAnswer = s.output === plan.output;
      const output = take(isAnswer ? [4, shape[1], shape[2] / 4] : shape); // the answer: four pixels in a texel
      const others: Drawing["textures"] = s.post.flatMap((p) => ("with" in p ? [tensors.get(p.with)!.texture] : [])).map((t, k) => [`P${k}`, t]);
      const reals: Drawing["reals"] = s.post.flatMap((p) => (p.op === "leaky" ? [["L", p.alpha] as [string, number]] : []));
      if (s.kind === "match") {
        draw(MATCH(s.post), from, output, { textures: others, reals, numbers: [["N", [plan.shapes.get(s.inputs[0])![0]]]] });
      } else if (s.kind === "norm") {
        const [c, h] = shape, made: Tensor[] = [], pass = (squares: Tensor | null): Tensor => { // over the rows, then their means
          const rows = take([c, h, 1]), whole = take([c, 1, 1]);
          draw(mean(squares !== null), squares ? [from[0], squares] : [from[0]], rows, { numbers: [["G", [1, 0]]] });
          draw(mean(false), [rows], whole, { numbers: [["G", [0, 1]]] });
          made.push(rows, whole);
          return whole;
        };
        const middle = pass(null), spread = pass(middle);
        draw(NORM(s.post), [from[0], middle, spread], output, { textures: [["W", table(s.table)], ...others], reals: [["E", s.eps], ...reals] });
        free.push(...made);
      } else if (s.kind === "expect") {
        draw(expect(s.table === null, isAnswer), from, output, { textures: s.table ? [["W", table(s.table)]] : [], numbers: [["N", [plan.shapes.get(s.inputs[0])![0]]], ["Z", [s.zoom]]] });
      } else {
        const back = (p: Numbers): Numbers => [p[1], p[0]]; // the shader counts across, then down
        draw(convolution(s), from, output, { textures: [["W", table(s.weights)], ...others], reals, numbers: [["K", back(s.kernel)], ["G", back(s.stride)], ["D", back(s.pad)], ["N", [s.partial]]] });
      }
      tensors.set(s.output, output);
      for (const x of new Set(read(s))) if (until.get(x) === i && !plan.inputs.some((p) => p.name === x)) free.push(tensors.get(x)!);
    });
    this.answer = tensors.get(plan.output)!;
    this.buffer = gl.createBuffer()!;
    gl.bindBuffer(gl.PIXEL_PACK_BUFFER, this.buffer);
    gl.bufferData(gl.PIXEL_PACK_BUFFER, this.answer.size[0] * this.answer.size[1] * 16, gl.STREAM_READ);
    gl.bindBuffer(gl.PIXEL_PACK_BUFFER, null);
  }

  /** The published ONNX file of Fast, any of its sizes. Its first run is made here: a driver finishes its work on the shaders in it. */
  static async open(model: Uint8Array): Promise<WebglNetwork> {
    const { gl, problem } = await webglContextSoon();
    if (gl === null) throw new DepzError(ErrorCode.Unavailable, problem, { engine: "webgl" });
    let net: WebglNetwork | null = null;
    try {
      const graph = readGraph(model), names = graph.inputs.map((i) => i.name);
      net = new WebglNetwork(gl, planOf(graph), names);
      net.finishPrograms();
      await net.run(graph.inputs.map((i) => ({ shape: i.shape, data: new Float32Array(i.shape.reduce((a, b) => a * b, 1)) })));
      return net;
    } catch (e) {
      const lost = gl.isContextLost();
      if (net) net.close(); else gl.getExtension("WEBGL_lose_context")?.loseContext();
      if (e instanceof DepzError || !lost) throw e;
      throw lostContext();
    }
  }

  private texture(width: number, height: number, data: Float32Array | null): WebGLTexture {
    const gl = this.gl, t = gl.createTexture()!, most = gl.getParameter(gl.MAX_TEXTURE_SIZE) as number;
    if (width > most || height > most) throw new Error(`the graphics driver takes textures up to ${most}, this network needs ${width}x${height}`);
    gl.bindTexture(gl.TEXTURE_2D, t);
    gl.texStorage2D(gl.TEXTURE_2D, 1, gl.RGBA32F, width, height);
    for (const [k, v] of [[gl.TEXTURE_MIN_FILTER, gl.NEAREST], [gl.TEXTURE_MAG_FILTER, gl.NEAREST], [gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE], [gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE]]) gl.texParameteri(gl.TEXTURE_2D, k, v);
    if (data) gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, width, height, gl.RGBA, gl.FLOAT, data);
    this.bytes += width * height * 16;
    return t;
  }

  /** Only started here: a driver that can makes them side by side (KHR_parallel_shader_compile). */
  private program(fragment: string): WebGLProgram {
    const gl = this.gl, there = this.programs.get(fragment);
    if (there) return there;
    const p = gl.createProgram()!;
    for (const [kind, text] of [[gl.VERTEX_SHADER, VERTEX], [gl.FRAGMENT_SHADER, fragment]] as const) {
      const s = gl.createShader(kind)!;
      gl.shaderSource(s, text);
      gl.compileShader(s);
      gl.attachShader(p, s);
      gl.deleteShader(s); // goes with the program
    }
    gl.linkProgram(p);
    this.programs.set(fragment, p);
    return p;
  }

  private finishPrograms(): void {
    const gl = this.gl;
    for (const p of this.programs.values()) {
      if (!gl.getProgramParameter(p, gl.LINK_STATUS) && !gl.isContextLost())
        throw new Error(`the graphics driver refused a shader: ${gl.getProgramInfoLog(p) || gl.getAttachedShaders(p)?.map((s) => gl.getShaderInfoLog(s)).join(" ")}`);
      const of = new Map<string, WebGLUniformLocation | null>(), n = gl.getProgramParameter(p, gl.ACTIVE_UNIFORMS) as number;
      for (let i = 0; i < n; i++) { const { name } = gl.getActiveUniform(p, i)!; of.set(name, gl.getUniformLocation(p, name)); }
      this.places.set(p, of);
    }
  }

  private draw(d: Drawing): void {
    const gl = this.gl, at = this.places.get(d.program)!;
    gl.useProgram(d.program);
    gl.bindFramebuffer(gl.FRAMEBUFFER, d.output.frame);
    const [w, h, side, all] = d.output.size;
    gl.viewport(0, 0, w * side, h * (all / side));
    let unit = 0;
    for (const [name, t] of d.textures) {
      const place = at.get(name);
      if (!place) continue;
      gl.activeTexture(gl.TEXTURE0 + unit);
      gl.bindTexture(gl.TEXTURE_2D, t);
      gl.uniform1i(place, unit++);
    }
    for (const [name, v] of d.numbers) {
      const place = at.get(name);
      if (place) (v.length === 4 ? gl.uniform4iv(place, v) : v.length === 2 ? gl.uniform2iv(place, v) : gl.uniform1iv(place, v));
    }
    for (const [name, v] of d.reals) { const place = at.get(name); if (place) gl.uniform1f(place, v); }
    gl.drawArrays(gl.TRIANGLES, 0, 3);
  }

  /** The inputs as the model has them (channel after channel); the answer row by row. */
  async run(inputs: readonly NetworkInput[]): Promise<{ data: Float32Array; shape: readonly number[] }> {
    const gl = this.gl, [w, h] = this.answer.size;
    for (const { from, picture, tensor, texels } of this.inputs) {
      const { data } = inputs[from], [, H, W] = picture.shape, n = W * H;
      if (data.length !== 3 * n) throw new DepzError(ErrorCode.Internal, "the network's inputs are not the model's");
      for (let c = 0; c < 3; c++) { const a = picture.scale[c], b = picture.move[c]; for (let i = 0, k = c * n; i < n; i++, k++) texels[4 * i + c] = data[k] * a + b; }
      gl.activeTexture(gl.TEXTURE0);
      gl.bindTexture(gl.TEXTURE_2D, tensor.texture);
      gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, W, H, gl.RGBA, gl.FLOAT, texels);
    }
    for (const d of this.drawings) this.draw(d);
    gl.bindBuffer(gl.PIXEL_PACK_BUFFER, this.buffer); // the last drawing's frame is bound: the answer's
    gl.readPixels(0, 0, w, h, gl.RGBA, gl.FLOAT, 0);
    gl.bindBuffer(gl.PIXEL_PACK_BUFFER, null);
    await this.done();
    const data = new Float32Array(w * h * 4);
    gl.bindBuffer(gl.PIXEL_PACK_BUFFER, this.buffer);
    gl.getBufferSubData(gl.PIXEL_PACK_BUFFER, 0, data);
    gl.bindBuffer(gl.PIXEL_PACK_BUFFER, null);
    const error = gl.getError();
    if (gl.isContextLost()) throw lostContext(); // what was read then is nothing
    if (error === gl.OUT_OF_MEMORY) throw new DepzError(ErrorCode.EngineOutOfMemory, "the graphics card has no memory left for the depth model", { engine: "webgl" });
    if (error !== gl.NO_ERROR) throw new DepzError(ErrorCode.Internal, `a run on "webgl" failed: WebGL error ${error}`, { engine: "webgl" });
    return { data, shape: [1, 1, h, w * 4] };
  }

  /** Until the graphics card is through, without holding up the browser: most of the usual time asleep, then asking. */
  private async done(): Promise<void> {
    const gl = this.gl, sync = gl.fenceSync(gl.SYNC_GPU_COMMANDS_COMPLETE, 0), t = performance.now();
    gl.flush();
    if (sync === null) return; // the context is lost; run() says so
    const turn = new MessageChannel(), next = (): Promise<void> => new Promise((ok) => { turn.port1.onmessage = () => ok(); turn.port2.postMessage(null); });
    try {
      if (this.last > 8) await new Promise((ok) => setTimeout(ok, this.last * 0.7));
      while (!this.closed && !gl.isContextLost()) {
        const state = gl.clientWaitSync(sync, gl.SYNC_FLUSH_COMMANDS_BIT, 0);
        if (state === gl.ALREADY_SIGNALED || state === gl.CONDITION_SATISFIED) break;
        // a page's timers are 4 ms coarse; after half a second that is nothing
        if (performance.now() - t < 500) await next(); else await new Promise((ok) => setTimeout(ok, 5));
      }
    } finally {
      turn.port1.close();
      gl.deleteSync(sync);
    }
    if (this.closed) throw new DepzError(ErrorCode.Aborted, "the network was closed");
    this.last = performance.now() - t;
  }

  /** Everything the graphics card holds of it goes with the context. */
  close(): void {
    this.closed = true;
    this.gl.getExtension("WEBGL_lose_context")?.loseContext();
  }
}

const lostContext = (): DepzError => new DepzError(ErrorCode.EngineDeviceLost,
  "the browser took the graphics card away from the page (the WebGL context is lost): its driver was started again, or too many pages use it", { engine: "webgl" });
