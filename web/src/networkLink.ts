// SPDX-License-Identifier: Apache-2.0
// A network in a worker of its own, which can be ended in the middle of a run. Internal.
import type { NetworkInput } from "./core.ts";
import type { EngineName } from "./engine.ts";
import { DepzError, ErrorCode, errorOfRecord, type ErrorRecord } from "./errors.ts";

export interface NetworkOutput { data: Float32Array; shape: readonly number[] }
export type NetworkRequest =
  | { engine: EngineName; model: Uint8Array; runtimeUrl: string | null }
  | { inputs: readonly NetworkInput[]; outputName: string | null };
export type NetworkReply = { output: NetworkOutput | null } | { error: ErrorRecord };

export class NetworkLink {
  private readonly worker = new Worker(new URL("./network.ts", import.meta.url), { type: "module" });
  private over: DepzError | null = null;
  private waiting: { ok: (o: NetworkOutput | null) => void; fail: (e: DepzError) => void } | null = null;

  private constructor() {
    this.worker.onmessage = ({ data }: MessageEvent<NetworkReply>) => {
      const w = this.waiting;
      this.waiting = null;
      if ("error" in data) w?.fail(errorOfRecord(data.error)); else w?.ok(data.output);
    };
    this.worker.onerror = (e) => this.end(new DepzError(ErrorCode.Internal, `the network's worker failed: ${e.message || "it did not load"}`));
  }

  /** `model` is given away. */
  static async open(engine: EngineName, model: Uint8Array, runtimeUrl: string | null): Promise<NetworkLink> {
    const link = new NetworkLink();
    try {
      await link.ask({ engine, model, runtimeUrl }, [model.buffer as ArrayBuffer]);
      return link;
    } catch (e) {
      link.worker.terminate();
      throw e;
    }
  }

  async run(inputs: readonly NetworkInput[], outputName: string | null): Promise<NetworkOutput> {
    const own = inputs.map((t) => ({ shape: t.shape, data: t.data.slice() })); // the core's memory may move meanwhile
    return (await this.ask({ inputs: own, outputName }, own.map((t) => t.data.buffer)))!;
  }

  /** At once; a run that is not over fails with `why`. */
  end(why: DepzError): void {
    this.over ??= why;
    this.worker.terminate();
    this.waiting?.fail(why);
    this.waiting = null;
  }

  private ask(m: NetworkRequest, transfer: Transferable[]): Promise<NetworkOutput | null> {
    return new Promise((ok, fail) => {
      if (this.over !== null) { fail(this.over); return; } // an ended worker would never answer
      this.waiting = { ok, fail };
      this.worker.postMessage(m, transfer);
    });
  }
}
