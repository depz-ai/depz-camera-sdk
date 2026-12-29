// SPDX-License-Identifier: Apache-2.0
// Whether WebGL 2 runs on a graphics card here, and the context to compute with.

/** What browsers and drivers call WebGL computed by the processor. */
const SOFTWARE = /swiftshader|llvmpipe|softpipe|lavapipe|software|basic render/i;

interface Context { gl: WebGL2RenderingContext; problem: null }
/** `passes`: perhaps not for long. A browser whose graphics process has just ended gives no context, or a software one,
 * until it has started the process again. */
interface NoContext { gl: null; problem: string; passes: boolean }

/** A context, or why there is none. The caller gives it back (WEBGL_lose_context). */
export function webglContext(): Context | NoContext {
  const none = (problem: string, gl?: WebGL2RenderingContext, passes = false): NoContext => { gl?.getExtension("WEBGL_lose_context")?.loseContext(); return { gl: null, problem, passes }; };
  if (typeof OffscreenCanvas === "undefined") return none("this browser gives WebGL to no worker");
  const make = (failIfMajorPerformanceCaveat: boolean): WebGL2RenderingContext | null =>
    new OffscreenCanvas(1, 1).getContext("webgl2", { alpha: false, antialias: false, depth: false, stencil: false, powerPreference: "high-performance", failIfMajorPerformanceCaveat }) as WebGL2RenderingContext | null;
  const gl = make(true);
  if (gl === null) {
    const slow = make(false);
    return slow ? none("WebGL 2 runs on the processor only here", slow, true) : none("this browser has no WebGL 2", undefined, typeof WebGL2RenderingContext !== "undefined");
  }
  // Firefox makes software contexts in spite of the wish above: the name decides too. Chrome tells it through the extension
  // only, in Firefox the extension is on its way out
  let name = String(gl.getParameter(gl.RENDERER));
  if (/^WebKit/.test(name)) { const info = gl.getExtension("WEBGL_debug_renderer_info"); if (info) name = String(gl.getParameter(info.UNMASKED_RENDERER_WEBGL)); }
  if (SOFTWARE.test(name)) return none(`WebGL 2 runs on the processor only here (${name})`, gl);
  if (!gl.getExtension("EXT_color_buffer_float")) return none("the graphics card's WebGL 2 does not compute in 32 bits", gl);
  return { gl, problem: null };
}

/** The same, asked for again for `ms` milliseconds when the refusal may pass (seen: 0.7 to 1.4 s): a pipeline keeps the
 * engine it finds at its start. */
export async function webglContextSoon(ms = 2000): Promise<Context | NoContext> {
  for (const end = performance.now() + ms; ;) {
    const c = webglContext();
    if (c.gl !== null || !c.passes || performance.now() >= end) return c;
    await new Promise((ok) => setTimeout(ok, 100));
  }
}

/** Why the engine "webgl" does not run here, or null. */
export function webglProblem(): string | null {
  const { gl, problem } = webglContext();
  gl?.getExtension("WEBGL_lose_context")?.loseContext();
  return problem;
}
