// SPDX-License-Identifier: Apache-2.0
// The one error model (contracts/errors.json): DepzError(code, message, details), as in every
// DEPZ SDK. The message is a short English line for a log; a page shows its own words by the code.
import { ERROR_CODES, ErrorCode } from "./generated/error_code.g.ts";

export { ErrorCode };

const BY_CODE = new Map<number, readonly [string, string]>(ERROR_CODES.map(([c, n, m]) => [c, [n, m]]));

/** The code's name as in errors.json ("camera_busy"); "unknown" for a value it has not. */
export function errorCodeName(code: ErrorCode): string {
  return BY_CODE.get(code)?.[0] ?? "unknown";
}

/** Every failure of the SDK: a stable code, a short English line for logs, and details. */
export class DepzError extends Error {
  readonly code: ErrorCode;
  /** What the failure concerns (the serial, the engine, "reason", ...). */
  readonly details: Record<string, unknown>;

  constructor(code: ErrorCode, message?: string | null, details?: Record<string, unknown> | null) {
    super(message || BY_CODE.get(code)?.[1] || "unknown");
    this.name = "DepzError";
    this.code = code;
    this.details = details ?? {};
  }

  override toString(): string {
    return `DepzError(${errorCodeName(this.code)}): ${this.message}`;
  }
}

/** A failure as plain data (what crosses from the worker to the page). Internal. */
export interface ErrorRecord {
  readonly code: number;
  readonly message: string;
  readonly details: Record<string, unknown>;
}

/** Internal. */
export function recordOfError(e: unknown): ErrorRecord {
  if (e instanceof DepzError) return { code: e.code, message: e.message, details: e.details };
  return { code: ErrorCode.Internal, message: e instanceof Error ? e.message : String(e), details: {} };
}

/** Internal. */
export function errorOfRecord(r: ErrorRecord): DepzError {
  if (BY_CODE.has(r.code)) return new DepzError(r.code as ErrorCode, r.message, r.details);
  return new DepzError(ErrorCode.Internal, r.message, { ...r.details, status: r.code });
}
