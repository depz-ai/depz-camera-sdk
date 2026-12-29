// SPDX-License-Identifier: Apache-2.0
// What the SDK reads of a model's file (ONNX, a protobuf) before the engine gets it. Internal.

const GRAPH = 7, NODE = 1, INPUT = 1, OUTPUT = 2, OP_TYPE = 4;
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
