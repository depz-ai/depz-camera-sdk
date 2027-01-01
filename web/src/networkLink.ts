// SPDX-License-Identifier: Apache-2.0
// A network in a worker of its own, which can be ended in the middle of a run. Internal.
import { enginesOf, type Preset } from "./catalog.ts";
import type { NetworkInput } from "./core.ts";
import type { EngineName } from "./engine.ts";
import { DepzError, ErrorCode, errorCodeName, errorOfRecord, type ErrorRecord } from "./errors.ts";
import type { Work } from "./progress.ts";
import type { EngineChoice } from "./protocol.ts";
import { stoppable } from "./stop.ts";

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
  static async open(engine: EngineName, model: Uint8Array, runtimeUrl: string | null, signal: AbortSignal | null = null): Promise<NetworkLink> {
    const link = new NetworkLink();
    try {
      await stoppable(signal, link.ask({ engine, model, runtimeUrl }, [model.buffer as ArrayBuffer]));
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

/** What lets the engine "auto" try the next one: this one does not work here. The web SDK's own list, an exception with
 * its reason in contracts/models/default_fallthrough.json ("web"). */
const GIVES_WAY: readonly ErrorCode[] = [ErrorCode.Unavailable, ErrorCode.EngineBuildFailed, ErrorCode.EngineDeviceLost, ErrorCode.EngineOutOfMemory];

/** The engines a network may be made on. `took`: the one it ran on before (its graphics card was lost, or its long run was
 * ended for a change that was then refused): a pipeline keeps its engine. `slow`: asked for "auto" only. */
export const enginesFor = async (choice: EngineChoice, preset: Preset, took: EngineName | null, slow: () => Promise<boolean>): Promise<readonly EngineName[]> =>
  took !== null ? [took] : choice === "auto" ? enginesOf(preset, await slow()) : [choice];

/** The network on the first of these engines that runs here. When none does, the last one's refusal, with what was
 * skipped before it and why: `details.skipped_engines`. */
export async function firstOf(engines: readonly EngineName[], model: Uint8Array, runtimeUrl: string | null,
  tell: (w: Work) => void = () => undefined, signal: AbortSignal | null = null): Promise<{ engine: EngineName; net: NetworkLink }> {
  const skipped: Record<string, string> = {};
  for (const [i, engine] of engines.entries()) {
    tell(["begin", "prepare", engine]);
    try {
      const net = await NetworkLink.open(engine, i < engines.length - 1 ? model.slice() : model, runtimeUrl, signal);
      tell(["end"]);
      return { engine, net };
    } catch (e) {
      tell(["stopped"]);
      if (!(e instanceof DepzError)) throw e;
      const next = engines[i + 1];
      if (next === undefined || !GIVES_WAY.includes(e.code)) {
        if (i > 0) e.details.skipped_engines = skipped;
        throw e;
      }
      skipped[engine] = `${errorCodeName(e.code)}: ${e.message}`;
      console.info(`depth does not run on "${engine}" here (${e.message}): trying "${next}"`);
    }
  }
  throw new DepzError(ErrorCode.Internal, "no engine was named");
}
