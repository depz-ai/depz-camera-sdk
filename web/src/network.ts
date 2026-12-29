// SPDX-License-Identifier: Apache-2.0
// The network's own worker, started by the SDK's (networkLink.ts): on the processor a run does not
// give way to anything, so it is ended together with its worker. Internal.
import { Network } from "./engine.ts";
import { recordOfError } from "./errors.ts";
import type { NetworkReply, NetworkRequest } from "./networkLink.ts";

const scope = self as unknown as { postMessage(m: NetworkReply, transfer?: Transferable[]): void; onmessage: ((e: MessageEvent<NetworkRequest>) => void) | null };
let net: Network | null = null;

scope.onmessage = async ({ data }) => { // one request at a time: the link waits for each answer
  try {
    if ("model" in data) {
      net = await Network.open(data.engine, data.model, data.runtimeUrl);
      scope.postMessage({ output: null });
    } else {
      const output = await net!.run(data.inputs, data.outputName);
      scope.postMessage({ output }, [output.data.buffer as ArrayBuffer]);
    }
  } catch (e) {
    scope.postMessage({ error: recordOfError(e) });
  }
};
