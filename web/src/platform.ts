// SPDX-License-Identifier: Apache-2.0
// What this browser can do: refused openly, with a code, where the SDK cannot work.
import { DepzError, ErrorCode } from "./errors.ts";

/** The part of navigator and screen the answer depends on (a test gives its own). */
export interface Surroundings {
  readonly userAgent: string;
  readonly maxTouchPoints: number;
  /** The screen's smaller side, CSS pixels. */
  readonly screenSide: number;
  readonly secure: boolean;
  readonly cameras: boolean;
}

function here(): Surroundings {
  return {
    userAgent: navigator.userAgent, maxTouchPoints: navigator.maxTouchPoints ?? 0,
    screenSide: Math.min(screen.width, screen.height), secure: isSecureContext, cameras: !!navigator.mediaDevices?.getUserMedia,
  };
}

/** "iphone", "ipad" or null. An iPad's Safari names itself a Mac, and so does an iPhone's when
 * asked for the desktop page: a Mac has no touch screen, and no iPad is under 600 pixels wide. */
export function appleTouchDevice(s: Surroundings = here()): "iphone" | "ipad" | null {
  if (/\b(iPhone|iPod)\b/.test(s.userAgent)) return "iphone";
  if (/\biPad\b/.test(s.userAgent)) return "ipad";
  if (/\bMacintosh\b/.test(s.userAgent) && s.maxTouchPoints > 1) return s.screenSide < 600 ? "iphone" : "ipad";
  return null;
}

/** Android: whether a page is shown a USB camera is up to the phone; it is never told its name. */
export const onAndroid = (userAgent: string = navigator.userAgent): boolean => /\bAndroid\b/.test(userAgent);

export const onFirefox = (userAgent: string = navigator.userAgent): boolean => /\bFirefox\//.test(userAgent);

/** Firefox on Linux lists a DEPZ camera's one-eye sizes only. */
export const onFirefoxLinux = (userAgent: string = navigator.userAgent): boolean => onFirefox(userAgent) && /\bLinux\b/.test(userAgent) && !onAndroid(userAgent);

export const IPHONE_TEXT =
  "DEPZ cameras do not work in a browser on an iPhone. Open this page on a computer (Windows, Mac or Linux).";

/** Throws where the SDK does not work: unsupported_platform (details.reason "iphone_browser"). */
export function checkPlatform(s: Surroundings = here()): void {
  if (appleTouchDevice(s) === "iphone")
    throw new DepzError(ErrorCode.UnsupportedPlatform, IPHONE_TEXT, { reason: "iphone_browser" });
}

/** Throws where a page gets no camera (a recording may still play): details.reason
 * "insecure_page" (neither https nor localhost) or "no_camera_access". */
export function checkCameraAccess(s: Surroundings = here()): void {
  checkPlatform(s);
  if (!s.secure) throw new DepzError(ErrorCode.UnsupportedPlatform, "a page gets cameras over https or from localhost only", { reason: "insecure_page" });
  if (!s.cameras) throw new DepzError(ErrorCode.UnsupportedPlatform, "this browser gives a page no cameras", { reason: "no_camera_access" });
}
