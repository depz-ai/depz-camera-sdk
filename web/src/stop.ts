// SPDX-License-Identifier: Apache-2.0
// Cancelling by an AbortSignal. Internal.
import { DepzError, ErrorCode } from "./errors.ts";

export const cancelled = (): DepzError => new DepzError(ErrorCode.Aborted, "cancelled");

export function throwIfStopped(signal: AbortSignal | null | undefined): void {
  if (signal?.aborted) throw cancelled();
}

/** `what`, or a refusal as soon as the signal says so; what it was doing then ends unheard. */
export async function stoppable<T>(signal: AbortSignal | null | undefined, what: Promise<T>): Promise<T> {
  if (!signal) return what;
  what.catch(() => undefined);
  throwIfStopped(signal);
  let stop = (): void => undefined;
  const stopped = new Promise<never>((_, fail) => { stop = () => fail(cancelled()); });
  signal.addEventListener("abort", stop, { once: true });
  try { return await Promise.race([what, stopped]); } finally { signal.removeEventListener("abort", stop); }
}
