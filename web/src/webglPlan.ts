// SPDX-License-Identifier: Apache-2.0
// The network Fast as a list of drawings for WebGL 2 (webgl.ts): the model's own published file is read, and operations
// that belong together become one drawing. Only what Lite Any Stereo S has; anything else is refused. Internal.
import type { Constant, Graph, GraphNode } from "./onnx.ts";

/** Channels, rows, columns. */
export type Shape = readonly [number, number, number];
/** Done to each number after a drawing's own work, in this order; add and mul with another tensor of the same shape. */
export type Post = { op: "gelu" | "relu" } | { op: "leaky"; alpha: number } | { op: "add" | "mul"; with: string };
/** Numbers in fours as a texture holds them: `width` x `height` texels. */
export interface Table { width: number; height: number; data: Float32Array }

export interface ConvStep {
  kind: "conv" | "transposed" | "depthwise";
  /** Joined, channel after channel. */
  inputs: string[];
  output: string;
  /** Rows of the table: output channels in fours x the kernel's places; columns: input channels, then the bias. */
  weights: Table;
  kernel: [number, number];
  stride: [number, number];
  /** Above and to the left. */
  pad: [number, number];
  /** Beyond the edge: its own last pixel, not 0. */
  clamp: boolean;
  /** Only so many first channels go through the convolution, the others stay as they are; 0: all go. */
  partial: number;
  post: Post[];
}
/** output(c) = mean over the channels of left(x) * right(x - c). */
export interface MatchStep { kind: "match"; inputs: [string, string]; output: string; post: Post[] }
/** Each channel with mean 0 and deviation 1 over the picture, then scaled and moved: the table's two rows. */
export interface NormStep { kind: "norm"; inputs: [string]; output: string; table: Table; eps: number; post: Post[] }
/** The mean of the values by the softmax of the input's channels: the values are a table, or another tensor `zoom` times smaller. */
export interface ExpectStep { kind: "expect"; inputs: string[]; output: string; table: Table | null; zoom: number; post: Post[] }
export type Step = ConvStep | MatchStep | NormStep | ExpectStep;

/** An input picture as a tensor: each colour of the network's input `from` as value * scale + move. */
export interface InputPicture { name: string; from: string; shape: Shape; scale: number[]; move: number[] }
export interface Plan { inputs: InputPicture[]; steps: Step[]; shapes: ReadonlyMap<string, Shape>; output: string }

const fours = (n: number): number => Math.ceil(n / 4);
const refuse = (what: string): never => { throw new Error(`the WebGL engine does not run this network: ${what}`); };

/** One row of numbers per entry, in fours. */
function table(...rows: ArrayLike<number>[]): Table {
  const width = fours(rows[0].length), data = new Float32Array(width * 4 * rows.length);
  rows.forEach((r, i) => data.set(r, i * width * 4));
  return { width, height: rows.length, data };
}

/** `at(o, i, k)`: the weight's place in the file for output channel o, input channel i, kernel place k. */
function weightTable(w: Float32Array, out: number, into: number, places: number, bias: Float32Array | null, at: (o: number, i: number, k: number) => number): Table {
  const width = fours(into) * 4 + 1, height = fours(out) * places, data = new Float32Array(width * height * 4);
  for (let o = 0; o < out; o++) {
    const row = (o >> 2) * places;
    for (let k = 0; k < places; k++) for (let i = 0; i < into; i++) data[((row + k) * width + i) * 4 + (o & 3)] = w[at(o, i, k)];
    if (bias) data[(row * width + width - 1) * 4 + (o & 3)] = bias[o];
  }
  return { width, height, data };
}

export function planOf(g: Graph): Plan {
  const nodes = g.nodes, uses = new Map<string, number[]>(), maker = new Map<string, number>();
  nodes.forEach((n, i) => {
    for (const x of n.inputs) uses.set(x, [...(uses.get(x) ?? []), i]);
    for (const x of n.outputs) maker.set(x, i);
  });
  const constant = (name: string | undefined): Constant | null => (name ? g.constants.get(name) ?? null : null);
  const numbers = (name: string | undefined): number[] => Array.from(constant(name)?.data ?? refuse(`${name} is no constant`));
  const floats = (name: string): Float32Array => Float32Array.from(numbers(name));
  const ints = (n: GraphNode, name: string, other: number[]): number[] => (n.attributes[name] as number[] | undefined) ?? other;
  const made = (name: string, op: string): GraphNode | null => { const n = nodes[maker.get(name) ?? -1]; return n?.op === op ? n : null; };
  /** The one operation that reads it; -1: none, several, or it is the network's answer. */
  const only = (name: string): number => { const u = uses.get(name) ?? []; return u.length === 1 && !g.outputs.includes(name) ? u[0] : -1; };

  const taken = new Set<number>(), steps: { at: number; step: Step }[] = [], shapes = new Map<string, Shape>();
  const pictures = new Map<string, InputPicture>(), joined = new Map<string, string[]>(), edges = new Map<string, string>(), padded = new Map<string, { of: string; left: number }>();

  /** The operations behind `name` that need no drawing of their own. */
  const follow = (name: string, at: number): { output: string; at: number; post: Post[] } => {
    const post: Post[] = [];
    for (;;) {
      const i = only(name), n = nodes[i];
      if (i < 0 || taken.has(i)) break;
      if (n.op === "Gelu" && (n.attributes.approximate ?? "none") === "none") post.push({ op: "gelu" });
      else if (n.op === "Relu") post.push({ op: "relu" });
      else if (n.op === "LeakyRelu") post.push({ op: "leaky", alpha: Number(n.attributes.alpha ?? 0.01) });
      else if (n.op === "Add" || n.op === "Mul") {
        const other = n.inputs[0] === name ? n.inputs[1] : n.inputs[0];
        if (constant(other)) break;
        post.push({ op: n.op === "Add" ? "add" : "mul", with: other });
      } else break;
      taken.add(i);
      at = Math.max(at, i);
      name = n.outputs[0];
    }
    return { output: name, at, post };
  };
  const put = (at: number, step: Step, shape: Shape): void => { steps.push({ at, step }); shapes.set(step.output, shape); };
  const shapeOf = (name: string): Shape => shapes.get(name) ?? pictures.get(name)?.shape ?? refuse(`${nodes[maker.get(name) ?? -1]?.op ?? "nothing"} makes ${name}`);

  /** x with its own edge around it, written as four cuts and two joins. */
  const edgeOf = (n: GraphNode, axis: number): string | null => {
    if (n.inputs.length !== 3 || n.attributes.axis !== axis) return null;
    const [a, x, z] = n.inputs, cut = (name: string, from: number): boolean => {
      const s = made(name, "Slice");
      return s !== null && s.inputs[0] === x && numbers(s.inputs[3])[0] === axis && numbers(s.inputs[1])[0] === from;
    };
    return cut(a, 0) && cut(z, -1) ? x : null;
  };
  /** The matching cost: for each disparity the right eye's features moved by it, times the left one's, their mean. */
  const matched = (n: GraphNode): { left: string; right: string } | null => {
    let left = "", right = "";
    const ok = n.inputs.every((name, c) => {
      const mean = made(name, "ReduceMean"), mul = mean && numbers(mean.inputs[1]).join() === "1" ? made(mean.inputs[0], "Mul") : null;
      const s = mul && (made(mul.inputs[1], "Slice") ?? made(mul.inputs[0], "Slice"));
      if (!mul || !s || numbers(s.inputs[3]).join() !== "3") return false;
      const l = mul.inputs[0] === s.outputs[0] ? mul.inputs[1] : mul.inputs[0], p = padded.get(s.inputs[0]), from = numbers(s.inputs[1])[0];
      if (!p || p.left - from !== c || numbers(s.inputs[2])[0] - from !== shapeOf(p.of)[2] || (c > 0 && (l !== left || p.of !== right))) return false;
      [left, right] = [l, p.of];
      return true;
    });
    return ok ? { left, right } : null;
  };

  const tables = new Map<string, Table>(); // both eyes go through the same weights
  const shared = (n: GraphNode, make: () => Table): Table => {
    const key = `${n.op} ${n.inputs[1]} ${n.inputs[2] ?? ""}`, t = tables.get(key) ?? make();
    tables.set(key, t);
    return t;
  };
  const convolution = (n: GraphNode, i: number): void => {
    const weights = constant(n.inputs[1]), bias = constant(n.inputs[2]);
    if (!weights) return refuse(`${n.op} without constant weights`);
    const transposed = n.op === "ConvTranspose", w = weights.data as Float32Array, [a, b, kh, kw] = weights.shape, places = kh * kw, group = Number(n.attributes.group ?? 1);
    if (ints(n, "dilations", [1, 1]).some((d) => d !== 1) || (n.attributes.auto_pad ?? "NOTSET") !== "NOTSET") refuse(`${n.op} of another kind`);
    const stride = ints(n, "strides", [1, 1]) as [number, number], more = ints(n, "output_padding", [0, 0]), pads = [...ints(n, "pads", [0, 0, 0, 0])], b32 = bias && (bias.data as Float32Array);
    let source = n.inputs[0], clamp = false, output = n.outputs[0], at = i;
    if (edges.has(source)) {
      if (pads.some((p) => p !== 0) || kh !== 3 || kw !== 3) refuse("an edge that is not one pixel wide");
      source = edges.get(source)!; clamp = true; pads.fill(1);
    }
    // the first channels through the convolution, the others past it
    const split = made(source, "Split"), join = split ? nodes[only(output)] : undefined;
    if (split && join?.op === "Concat" && split.inputs[0] !== undefined) {
      const x = split.inputs[0], whole = shapeOf(x), same = kh === 2 * pads[0] + 1 && kw === 2 * pads[1] + 1 && stride.every((s) => s === 1);
      if (transposed || group !== 1 || !same || split.outputs.length !== 2 || split.outputs[0] !== source || split.attributes.axis !== 1 || join.attributes.axis !== 1 ||
          join.inputs.join() !== [output, split.outputs[1]].join() || a !== b) refuse("a split of another kind");
      at = only(output);
      taken.add(at);
      const f = follow(join.outputs[0], at);
      put(f.at, {
        kind: "conv", inputs: [x], output: f.output, kernel: [kh, kw], stride, pad: [pads[0], pads[1]], clamp, partial: a, post: f.post,
        weights: shared(n, () => weightTable(w, a, b, places, b32, (o, c, k) => (o * b + c) * places + k)),
      }, whole);
      return;
    }
    const inputs = joined.get(source) ?? [source], [, h, wide] = shapeOf(inputs[0]), into = inputs.reduce((s, x) => s + shapeOf(x)[0], 0);
    if (inputs.slice(0, -1).some((x) => shapeOf(x)[0] % 4 !== 0) || inputs.some((x) => shapeOf(x)[1] !== h || shapeOf(x)[2] !== wide)) refuse("a join of another kind");
    const depthwise = !transposed && group !== 1;
    if (depthwise ? group !== into || a !== into || b !== 1 : group !== 1 || (transposed ? a : b) !== into) refuse(`${n.op} in ${group} groups`);
    const out = transposed ? b : a;
    let H: number, W: number;
    if (transposed) {
      H = (h - 1) * stride[0] + kh - pads[0] - pads[2] + more[0];
      W = (wide - 1) * stride[1] + kw - pads[1] - pads[3] + more[1];
      const cut = nodes[only(output)]; // its first rows and columns cut off: a larger pad
      if (cut?.op === "Slice") {
        const [starts, ends, axes] = [1, 2, 3].map((k) => numbers(cut.inputs[k]));
        if (axes.join() !== "2,3" || starts.some((s) => s < 0) || ends[0] < H || ends[1] < W || (cut.inputs[4] && numbers(cut.inputs[4]).some((s) => s !== 1))) refuse("a cut of another kind");
        pads[0] += starts[0]; pads[1] += starts[1]; H -= starts[0]; W -= starts[1];
        at = only(output);
        taken.add(at);
        output = cut.outputs[0];
      }
    } else {
      H = Math.floor((h + pads[0] + pads[2] - kh) / stride[0]) + 1;
      W = Math.floor((wide + pads[1] + pads[3] - kw) / stride[1]) + 1;
    }
    const f = follow(output, at);
    put(f.at, {
      kind: transposed ? "transposed" : depthwise ? "depthwise" : "conv", inputs, output: f.output, kernel: [kh, kw], stride, pad: [pads[0], pads[1]], clamp, partial: 0, post: f.post,
      // depthwise: a row per four channels, a column per place, then the bias
      weights: shared(n, () => (depthwise ? depthwiseTable(w, out, places, b32)
        : weightTable(w, out, into, places, b32, transposed ? (o, c, k) => (c * b + o) * places + k : (o, c, k) => (o * b + c) * places + k))),
    }, [out, H, W]);
  };

  for (const i of g.inputs) {
    if (i.shape.length !== 4 || i.shape[0] !== 1 || i.shape[1] !== 3 || i.shape.some((d) => d < 1)) refuse(`an input of ${i.shape.join("x")}`);
    pictures.set(i.name, { name: i.name, from: i.name, shape: i.shape.slice(1) as [number, number, number], scale: [1, 1, 1], move: [0, 0, 0] });
  }
  nodes.forEach((n, i) => {
    if (taken.has(i)) return;
    const [x, y] = n.inputs, out = n.outputs[0], p = pictures.get(x);
    if (p && ["Div", "Sub", "Mul", "Add"].includes(n.op) && constant(y)) { // the colours' own scale: done where the picture is handed over
      const v = numbers(y), of = (c: number): number => v[v.length === 1 ? 0 : c], by = (c: number): number => (n.op === "Div" ? 1 / of(c) : n.op === "Mul" ? of(c) : 1), plus = (c: number): number => (n.op === "Sub" ? -of(c) : n.op === "Add" ? of(c) : 0);
      if (v.length !== 1 && v.length !== 3) refuse("the colours' scale");
      pictures.set(out, { ...p, name: out, scale: p.scale.map((s, c) => s * by(c)), move: p.move.map((m, c) => m * by(c) + plus(c)) });
    } else if (n.op === "Conv" || n.op === "ConvTranspose") {
      convolution(n, i);
    } else if (n.op === "InstanceNormalization") {
      const f = follow(out, i);
      put(f.at, { kind: "norm", inputs: [x], output: f.output, table: table(floats(y), floats(n.inputs[2])), eps: Number(n.attributes.epsilon ?? 1e-5), post: f.post }, shapeOf(x));
    } else if (n.op === "Pad") {
      const v = numbers(y), mode = n.attributes.mode ?? "constant";
      if (mode === "edge" && v.join() === "0,0,1,1,0,0,1,1") edges.set(out, x);
      else if (mode === "constant" && v.every((d, k) => d === 0 || k === 3) && !(n.inputs[2] && numbers(n.inputs[2]).some((d) => d !== 0))) padded.set(out, { of: x, left: v[3] });
    } else if (n.op === "Concat") {
      const inner = edgeOf(n, 3), rows = inner === null ? null : made(inner, "Concat"), core = rows && edgeOf(rows, 2);
      const m = n.attributes.axis === 1 && n.inputs.length > 4 ? matched(n) : null;
      if (core) edges.set(out, core);
      else if (m) { const f = follow(out, i), [, h, w] = shapeOf(m.left); put(f.at, { kind: "match", inputs: [m.left, m.right], output: f.output, post: f.post }, [n.inputs.length, h, w]); }
      else if (n.attributes.axis === 1) joined.set(out, [...n.inputs]);
    } else if (n.op === "ReduceSum") {
      const mul = made(x, "Mul"), [a, b] = mul?.inputs ?? [], soft = a === undefined ? null : made(a, "Softmax") ?? made(b, "Softmax");
      if (!soft || Number(soft.attributes.axis ?? -1) !== 1 || numbers(y).join() !== "1") return refuse("a ReduceSum of another kind");
      const from = soft.inputs[0], values = a === soft.outputs[0] ? b : a, [c, h, w] = shapeOf(from), resize = made(values, "Resize"), own = constant(values);
      let zoom = 1;
      if (resize) {
        const how = resize.attributes, [vc, vh, vw] = shapeOf(resize.inputs[0]);
        // by factors or by the new size
        const s = resize.inputs[3] ? numbers(resize.inputs[3]).map((d, k) => d / [1, vc, vh, vw][k]) : numbers(resize.inputs[2]);
        zoom = s[2];
        if (how.mode !== "nearest" || how.coordinate_transformation_mode !== "asymmetric" || how.nearest_mode !== "floor" || s.length !== 4 || !Number.isInteger(zoom) || s.join() !== [1, 1, zoom, zoom].join() ||
            [vc, vh * zoom, vw * zoom].join() !== [c, h, w].join()) refuse("a Resize of another kind");
      } else if (own?.data.length !== c) refuse("a mean of another kind");
      put(i, { kind: "expect", inputs: resize ? [from, resize.inputs[0]] : [from], output: out, table: resize ? null : table(own!.data), zoom, post: [] }, [1, h, w]);
    }
  });

  steps.sort((a, b) => a.at - b.at); // a step stands where the last of its operations stood: what it reads is made by then
  const known = new Set<string>(pictures.keys());
  for (const { step } of steps) {
    const shape = shapes.get(step.output)!;
    for (const x of [...step.inputs, ...step.post.flatMap((p) => ("with" in p ? [p.with] : []))]) if (!known.has(x)) refuse(`${nodes[maker.get(x) ?? -1]?.op ?? "nothing"} makes ${x}`);
    for (const p of step.post) if ("with" in p && shapeOf(p.with).join() !== shape.join()) refuse("two tensors of different shapes");
    known.add(step.output);
  }
  const last = steps.at(-1)?.step, output = g.outputs[0];
  if (g.outputs.length !== 1 || last?.output !== output || last.kind !== "expect") refuse("its answer is not a disparity");
  const read = new Set(steps.flatMap(({ step }) => step.inputs));
  return { inputs: [...pictures.values()].filter((p) => read.has(p.name)), steps: steps.map((s) => s.step), shapes: new Map([...[...pictures].map(([n, p]) => [n, p.shape] as const), ...shapes]), output };
}

function depthwiseTable(w: Float32Array, channels: number, places: number, bias: Float32Array | null): Table {
  const width = places + 1, height = fours(channels), data = new Float32Array(width * height * 4);
  for (let c = 0; c < channels; c++) {
    for (let k = 0; k < places; k++) data[((c >> 2) * width + k) * 4 + (c & 3)] = w[c * places + k];
    if (bias) data[((c >> 2) * width + places) * 4 + (c & 3)] = bias[c];
  }
  return { width, height, data };
}
