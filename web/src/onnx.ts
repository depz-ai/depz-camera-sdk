// SPDX-License-Identifier: Apache-2.0
// What the SDK reads of a model's file (ONNX, a protobuf) before the engine gets it. Internal.

const GRAPH = 7, NODE = 1, INPUT = 1, OUTPUT = 2, OP_TYPE = 4, ATTRIBUTE = 5;
const INITIALIZER = 5, GRAPH_INPUT = 11, GRAPH_OUTPUT = 12;
/** What ONNX Runtime puts into a convolution before it. */
const ACTIVATIONS = new Set(["Relu", "LeakyRelu", "Sigmoid", "Tanh", "Clip", "HardSigmoid"]);

function varint(b: Uint8Array, at: number): [number, number] {
  let v = 0, k = 1;
  for (;;) {
    const x = b[at++];
    v += (x & 127) * k;
    if (x < 128) return [v, at];
    k *= 128;
  }
}

/** [field, begin, body, end] of each field of a message. */
export function* fields(b: Uint8Array): Generator<[number, number, number, number]> {
  for (let at = 0; at < b.length; ) {
    const begin = at, [tag, body] = varint(b, at), wire = tag % 8;
    if (wire === 2) { const [n, from] = varint(b, body); at = from + n; yield [Math.floor(tag / 8), begin, from, at]; continue; }
    at = wire === 0 ? varint(b, body)[1] : body + (wire === 1 ? 8 : 4);
    yield [Math.floor(tag / 8), begin, body, at];
  }
}

/** Whether an activation comes right behind another one (C-Fast-FoundationStereo: Conv, LeakyRelu, Tanh). */
export function hasActivationsInARow(model: Uint8Array): boolean {
  const text = new TextDecoder(), made = new Set<string>(); // what the activations put out
  for (const [part, , from, to] of fields(model)) {
    if (part !== GRAPH) continue;
    const graph = model.subarray(from, to);
    for (const [field, , a, z] of fields(graph)) { // a node comes after those it reads
      if (field !== NODE) continue;
      const node = graph.subarray(a, z), names: Record<number, string> = {};
      for (const [f, , i, k] of fields(node)) if (f === INPUT || f === OUTPUT || f === OP_TYPE) names[f] ??= text.decode(node.subarray(i, k));
      if (!ACTIVATIONS.has(names[OP_TYPE])) continue;
      if (made.has(names[INPUT])) return true;
      made.add(names[OUTPUT]);
    }
  }
  return false;
}

/** A constant of the graph; whole numbers of 64 bits come as ordinary ones. */
export interface Constant { shape: readonly number[]; data: Float32Array | readonly number[] }
export interface GraphNode {
  op: string;
  inputs: readonly string[];
  outputs: readonly string[];
  attributes: Readonly<Record<string, number | string | readonly number[]>>;
}
export interface Graph {
  nodes: readonly GraphNode[];
  constants: ReadonlyMap<string, Constant>;
  inputs: readonly { name: string; shape: readonly number[] }[];
  outputs: readonly string[];
}

const text = (b: Uint8Array): string => new TextDecoder().decode(b);

function* whole(b: Uint8Array): Generator<number> { // int64 as varints: a negative one has ten bytes
  for (let at = 0; at < b.length; ) {
    let v = 0n, shift = 0n;
    for (;;) { const x = b[at++]; v |= BigInt(x & 127) << shift; shift += 7n; if (x < 128) break; }
    yield Number(BigInt.asIntN(64, v));
  }
}

function tensorOf(b: Uint8Array): { name: string; value: Constant } {
  const shape: number[] = [], numbers: number[] = [], floats: number[] = [];
  let name = "", type = 0, raw: Uint8Array | null = null;
  for (const [f, , a, z] of fields(b)) {
    const body = b.subarray(a, z);
    if (f === 1) shape.push(...whole(body));
    else if (f === 2) type = b[a];
    else if (f === 4) for (const v of new Float32Array(new Uint8Array(body).buffer)) floats.push(v);
    else if (f === 7) for (const v of whole(body)) numbers.push(v);
    else if (f === 8) name = text(body);
    else if (f === 9) raw = new Uint8Array(body); // a copy: the file's bytes are not aligned
  }
  if (type !== 1 && type !== 7) throw new Error(`${name}: numbers of a kind that is not read (${type})`);
  if (type === 1) return { name, value: { shape, data: raw ? new Float32Array(raw.buffer) : Float32Array.from(floats) } };
  return { name, value: { shape, data: raw ? Array.from(new BigInt64Array(raw.buffer), Number) : numbers } };
}

function valueOf(b: Uint8Array): { name: string; shape: number[] } { // ValueInfoProto; a size with a name only: 0
  let name = "";
  const shape: number[] = [], into = (m: Uint8Array, wanted: number): Uint8Array => { for (const [f, , a, z] of fields(m)) if (f === wanted) return m.subarray(a, z); return new Uint8Array(); };
  for (const [f, , a, z] of fields(b)) {
    if (f === 1) name = text(b.subarray(a, z));
    if (f !== 2) continue;
    const dims = into(into(b.subarray(a, z), 1), 2);
    for (const [, , i, k] of fields(dims)) { const d = into(dims.subarray(i, k), 1); shape.push(d.length ? [...whole(d)][0] : 0); }
  }
  return { name, shape };
}

/** The network as a list of operations; constants told by an operation (Constant) are with the others. */
export function readGraph(model: Uint8Array): Graph {
  const nodes: GraphNode[] = [], constants = new Map<string, Constant>(), inputs: { name: string; shape: number[] }[] = [], outputs: string[] = [];
  for (const [part, , from, to] of fields(model)) {
    if (part !== GRAPH) continue;
    const graph = model.subarray(from, to);
    for (const [field, , a, z] of fields(graph)) {
      const b = graph.subarray(a, z);
      if (field === INITIALIZER) { const t = tensorOf(b); constants.set(t.name, t.value); }
      if (field === GRAPH_INPUT) inputs.push(valueOf(b));
      if (field === GRAPH_OUTPUT) outputs.push(valueOf(b).name);
      if (field !== NODE) continue;
      const node = { op: "", inputs: [] as string[], outputs: [] as string[], attributes: {} as Record<string, number | string | number[]> };
      let constant: Constant | null = null;
      for (const [f, , i, k] of fields(b)) {
        const x = b.subarray(i, k);
        if (f === INPUT) node.inputs.push(text(x));
        if (f === OUTPUT) node.outputs.push(text(x));
        if (f === OP_TYPE) node.op = text(x);
        if (f !== ATTRIBUTE) continue;
        let name = "", value: number | string | number[] | null = null;
        const ints: number[] = [];
        for (const [g, , c, d] of fields(x)) {
          const y = x.subarray(c, d);
          if (g === 1) name = text(y);
          if (g === 2) value = new DataView(y.buffer, y.byteOffset, 4).getFloat32(0, true);
          if (g === 3) value = [...whole(y)][0];
          if (g === 4) value = text(y);
          if (g === 5) constant = tensorOf(y).value;
          if (g === 8) ints.push(...whole(y));
        }
        node.attributes[name] = value ?? ints;
      }
      if (node.op === "Constant" && constant !== null) constants.set(node.outputs[0], constant); else nodes.push(node);
    }
  }
  return { nodes, constants, inputs: inputs.filter((i) => !constants.has(i.name)), outputs };
}
