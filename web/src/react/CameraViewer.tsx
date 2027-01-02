// SPDX-License-Identifier: Apache-2.0
// The online camera viewer: a camera or a recording, the straightened pair and the depth. All of it
// happens in this page. The surrounding page gives the links and nothing else.
import { useCallback, useEffect, useRef, useState, type ReactNode } from "react";
import {
  type CameraInfo, CameraPipeline, checkPlatform, DepzError, type DepthMethod, type EngineChoice, type EngineName, enginesOf, ErrorCode, type FramePacket, listCameras, modelOf, onAndroid,
  openCamera, openRecording, type Pipeline, type PipelineOptions, type ProgressEvent, type RecalibrationMode, type RecalibrationStatus, RecordingPipeline, stereoModes, onFirefoxLinux,
  webglProblem, webgpuProblem,
} from "../index.ts";
import { slowWebgpu } from "../engine.ts";
import { androidAppLink } from "./androidApp.ts";
import { depthRange, drawDepth, drawPicture } from "./draw.ts";
import { Rate } from "./rate.ts";
import { computingText, ENGINE_TEXT, progressText, rateText, recalibrationText, textOf } from "./texts.ts";

export interface CameraViewerProps {
  /** Where the application is offered: the reminder's link. */
  appUrl: string;
  /** The Android app's installation page: where "Open the app", shown on Android, leads when the app is not installed. Default: appUrl. */
  androidAppUrl?: string;
  /** In place of the English reminder that the application is faster (the page's own language). It must name the application. */
  reminder?: ReactNode;
  /** In place of the English text that a browser on an iPhone does not work (the page's own language). */
  iphone?: ReactNode;
  /** What depth runs on until the person chooses another under "Runs on". Default "auto". "webgl" runs the model Fast only. */
  engine?: EngineChoice;
  /** Settings of the SDK (the website's address, a mirror of the models). */
  options?: Pick<PipelineOptions, "calibrationWeb" | "calibrationWebUrl" | "calibrationWebTimeoutS" | "modelIndex" | "webgpuRuntimeUrl">;
}

type Method = Extract<DepthMethod, "fast" | "balanced" | "accurate" | "none">;
const METHODS: readonly [Method, string][] = [["fast", "Fast"], ["balanced", "Balanced"], ["accurate", "Accurate"], ["none", "Off"]];
const SOURCE_TEXT = { name: "from the camera's name", cache: "kept in this browser", frames: "from the camera", web: "from depz.ai" } as const;
const ONE_EYE = "Depth from one eye is not in the browser viewer yet: use the application.";
const RECALIBRATION = [{ value: "continuous", label: "Continuous" }, { value: "manual", label: "Manual" }, { value: "off", label: "Off" }] as const;
/** What the first use of a model loads, in MB: its file and the runtime of the engine. */
const RUNTIME_MB = { webgpu: 7, webgl: 0, wasm: 15 } as const;
const NOT_ON_WEBGL = "Through WebGL only the model Fast runs.";
const firstLoadMb = (m: "fast" | "balanced" | "accurate", e: EngineName): number => Math.round(modelOf(m).sizeBytes / 1e6) + RUNTIME_MB[e];
const RATES = [30, 25, 20, 15, 10, 5];

interface Stats { fps: number | null; delay: number }

function Choice<T extends string>({ name, value, options, onChange, disabled = false }: {
  name: string; value: T; options: readonly { value: T; label: string; hint?: string; blocked?: string | null }[]; onChange: (v: T) => void; disabled?: boolean;
}) {
  return (
    <div className="depzv-row">
      <span className="depzv-label">{name}</span>
      <div role="radiogroup" aria-label={name} className="depzv-choice">
        {options.map((o) => (
          <button key={o.value} type="button" role="radio" aria-checked={o.value === value} disabled={disabled || !!o.blocked}
            title={o.blocked || o.hint} onClick={() => { if (o.value !== value) onChange(o.value); }}>{o.label}</button>
        ))}
      </div>
    </div>
  );
}

function Pick({ name, value, options, onChange, disabled = false }: {
  name: string; value: string; options: readonly (readonly [string, string])[]; onChange: (v: string) => void; disabled?: boolean;
}) {
  return (
    <label className="depzv-row">
      <span className="depzv-label">{name}</span>
      <select value={value} disabled={disabled} onChange={(e) => onChange(e.target.value)}>
        {options.map(([v, text]) => <option key={v} value={v}>{text}</option>)}
      </select>
    </label>
  );
}

function Panel({ title, note, children }: { title: string; note?: string; children: ReactNode }) {
  return (
    <section className="depzv-panel" aria-label={title}>
      <header><i className="depzv-dot" /><b>{title}</b>{note && <span>{note}</span>}</header>
      <div className="depzv-picture">{children}</div>
    </section>
  );
}

/** That a picture is still being worked on; nothing for one that takes less than a second. */
function Computing({ pipeline, before }: { pipeline: Pipeline; before: number }) {
  const [seconds, setSeconds] = useState(0);
  useEffect(() => {
    const clock = setInterval(() => setSeconds(pipeline.busySince === null ? 0 : Math.floor((performance.now() - pipeline.busySince) / 1000)), 200);
    return () => clearInterval(clock);
  }, [pipeline]);
  return seconds < 1 ? null : <p className="depzv-busy" role="timer" data-testid="computing">{computingText(seconds, before)}</p>;
}

export function CameraViewer({ appUrl, androidAppUrl = appUrl, reminder, iphone, engine: first = "auto", options }: CameraViewerProps) {
  const [problem, setProblem] = useState<DepzError | null>(() => {
    try { checkPlatform(); return null; } catch (e) { return e as DepzError; }
  });
  const [ofRecording, setOfRecording] = useState(false); // the problem is a recording's
  const [refused] = useState(problem !== null); // this browser: nothing below works
  const [pipeline, setPipeline] = useState<Pipeline | null>(null);
  const [busy, setBusy] = useState<string | null>(null);
  const [waiting, setWaiting] = useState<string | null>(null); // for the first picture: nothing is locked meanwhile
  const stop = useRef<AbortController | null>(null);
  const [method, setMethod] = useState<Method>("none");
  const [engine, setEngine] = useState<EngineChoice>(first);
  const [runsOn, setRunsOn] = useState<EngineName | null>(null); // what the depth model really runs on
  const [no, setNo] = useState<Partial<Record<EngineName, string | null>>>({}); // why an engine does not run in this browser
  const [slow, setSlow] = useState<boolean>(); // enginesOf's slowWebgpu
  const [consent, setConsent] = useState(false);
  const [asking, setAsking] = useState(false);
  const [size, setSize] = useState("1280x360");
  const [rate, setRate] = useState(30);
  const [cameras, setCameras] = useState<CameraInfo[]>([]);
  const [paused, setPaused] = useState(false);
  const [at, setAt] = useState(0);
  const [stats, setStats] = useState<Stats | null>(null);
  const [hasDepth, setHasDepth] = useState(false);
  const [cameraRecal, setCameraRecal] = useState<RecalibrationMode>("continuous"); // a recording: off until it is chosen
  const [recal, setRecal] = useState<RecalibrationStatus | null>(null);
  const [pointer, setPointer] = useState<string | null>(null);
  const left = useRef<HTMLCanvasElement>(null), right = useRef<HTMLCanvasElement>(null), depth = useRef<HTMLCanvasElement>(null);
  const range = useRef<[number, number] | null>(null), last = useRef<FramePacket | null>(null), shown = useRef(new Rate());
  const file = useRef<HTMLInputElement>(null), current = useRef<Pipeline | null>(null), gone = useRef(false);

  useEffect(() => {
    gone.current = false;
    void webgpuProblem().then((webgpu) => setNo({ webgpu, webgl: webglProblem() }));
    void slowWebgpu().then(setSlow);
    return () => { gone.current = true; stop.current?.abort(); current.current?.close(); };
  }, []);

  // Refused when the page opened (Chrome refuses WebGL for about a second when its graphics process restarts), and a
  // model runs on it now. Not asked again: a new context beside a running model can end that process once more.
  useEffect(() => { if (runsOn) setNo((now) => (now[runsOn] ? { ...now, [runsOn]: null } : now)); }, [runsOn]);

  const told = useCallback((e: ProgressEvent) => {
    if (e.step === "picture") setWaiting(progressText(e));
    else setBusy((now) => (now === null ? null : progressText(e) ?? now));
  }, []);

  const failed = useCallback((x: unknown, recording = false) => {
    if (x instanceof DepzError && x.code === ErrorCode.Aborted) return; // the person stopped it
    const e = x instanceof DepzError ? x : new DepzError(ErrorCode.Internal, String(x));
    console.warn(String(e), e.details);
    setProblem(e);
    setOfRecording(recording);
  }, []);

  const show = useCallback((f: FramePacket) => {
    last.current = f;
    if (f.left && left.current) drawPicture(left.current, f.left);
    if (f.right && right.current) drawPicture(right.current, f.right);
    if (f.depth && depth.current) {
      const now = depthRange(f.depth), old = range.current;
      // follows the scene within about half a second, whatever the frame rate
      const k = 1 - Math.exp(-(performance.now() - (shown.current.last ?? 0)) / 400);
      if (now) range.current = old ? [old[0] + (now[0] - old[0]) * k, old[1] + (now[1] - old[1]) * k] : now;
      if (range.current) drawDepth(depth.current, f.depth, range.current);
    }
    setHasDepth(f.depth !== null);
    if (f.index >= 0) setAt(f.index);
    setRunsOn(f.engine);
    setStats({ fps: shown.current.note(performance.now()), delay: f.milliseconds.total });
  }, []);

  const close = useCallback(() => {
    current.current?.close();
    current.current = null;
    setPipeline(null);
    setWaiting(null);
    setStats(null);
    setHasDepth(false);
    setRunsOn(null);
    setRecal(null);
    last.current = range.current = null;
    shown.current.clear();
  }, []);

  const follow = useCallback((p: Pipeline) => {
    const r = p.recalibration;
    if (r === null) return;
    r.onStatus = (s) => { if (r.error) failed(r.error); if (current.current === p) setRecal(s); };
    setRecal(r.status);
  }, [failed]);
  /** One request to the recalibration; what it refuses is shown. */
  const recalibrate = async (what: RecalibrationMode | "trigger" | "reset") => {
    const p = current.current;
    if (p === null) return;
    setProblem(null);
    try {
      if (what === "trigger") await (p.recalibration ?? await p.startRecalibration("manual")).trigger();
      else if (what === "reset") await p.recalibration?.reset();
      else {
        await p.startRecalibration(what);
        if (p instanceof CameraPipeline) setCameraRecal(what);
      }
      follow(p);
    } catch (e) {
      failed(e);
    }
  };

  const start = useCallback(async (what: string, open: (o: PipelineOptions) => Promise<Pipeline>, recorded = false) => {
    close();
    setProblem(null);
    setBusy(what);
    const { signal } = stop.current = new AbortController();
    try {
      const p = await open({ ...options, method, engine, acceptLicence: consent, onProgress: told, signal });
      if (gone.current) { p.close(); return; } // the page left this viewer meanwhile: the camera is let go
      current.current = p;
      p.onFrame = show;
      p.onEnd = (e) => { if (e) { failed(e, recorded); close(); } else setPaused(true); };
      setPipeline(p);
      follow(p);
      if (p instanceof RecordingPipeline) { setPaused(false); p.play(); }
    } catch (e) {
      failed(e, recorded);
    } finally {
      setBusy(null);
    }
  }, [close, consent, engine, failed, follow, method, options, show, told]);

  const connect = async (wanted = size, fps = rate, deviceId?: string) => {
    try {
      const found = await listCameras();
      setCameras(found);
      if (found.length === 0) throw new DepzError(ErrorCode.CameraNotFound, "no DEPZ camera is listed", onAndroid() ? { reason: "android_browser" } : {});
      const now = deviceId ?? (current.current instanceof CameraPipeline ? current.current.camera.deviceId : null);
      const chosen = found.find((c) => c.deviceId === now) ?? found[0];
      const [width, height] = wanted.split("x").map(Number);
      await start("Opening the camera", (o) => openCamera(chosen, { ...o, ...(onFirefoxLinux() ? {} : { width, height, fps }), recalibration: cameraRecal }));
    } catch (e) {
      failed(e);
    }
  };

  const change = async (m: Method, e: EngineChoice, accepted = consent) => {
    if (m === "accurate" && !accepted) { setAsking(true); return; }
    const p = current.current, was: [Method, EngineChoice] = [method, engine];
    setMethod(m);
    setEngine(e);
    if (p === null) return;
    const anew = (): void => { shown.current.clear(); setStats(null); }; // the former model's speed says nothing now
    setProblem(null);
    anew();
    setBusy("Changing the depth model");
    const { signal } = stop.current = new AbortController();
    try {
      await p.configure({ method: m, engine: e, acceptLicence: accepted, onProgress: told, signal });
      if (current.current === p) anew(); // pictures of the former one may have come meanwhile
    } catch (x) {
      if (current.current !== p) return; // closed meanwhile: nothing failed
      failed(x, p instanceof RecordingPipeline);
      setMethod(was[0]);
      setEngine(was[1]);
    } finally {
      setBusy(null);
    }
  };

  const camera = pipeline instanceof CameraPipeline ? pipeline : null, recording = pipeline instanceof RecordingPipeline ? pipeline : null;
  const known = stereoModes(camera?.identity?.model ?? null).map((m) => `${m.width}x${m.height}`);
  const sizes = known.length > 0 ? known : ["2560x720", "1280x360"];
  const oneMode = onFirefoxLinux(); // nothing to choose there
  const answer = camera?.identity ?? null;
  const alignable = pipeline?.calibration?.isStereo === true, alignment = recalibrationText(recal);

  const measure = (e: React.PointerEvent<HTMLCanvasElement>) => {
    const d = last.current?.depth, box = e.currentTarget.getBoundingClientRect();
    if (!d) return;
    const x = Math.floor(((e.clientX - box.left) / box.width) * d.width), y = Math.floor(((e.clientY - box.top) / box.height) * d.height);
    const z = d.data[y * d.width + x];
    setPointer(z > 0 ? `${z.toFixed(2)} m` : "no depth");
  };

  if (refused) return <div className="depzv"><p className="depzv-refusal" role="alert">{iphone ?? textOf(problem!)}</p></div>;
  return (
    <div className="depzv">
      <header className="depzv-bar">
        <strong>DEPZ Camera Viewer</strong>
        <button type="button" className="depzv-main" disabled={busy !== null} onClick={() => void connect()}>Connect camera</button>
        <button type="button" disabled={busy !== null} onClick={() => file.current?.click()}>Open recording</button>
        {onAndroid() && <a className="depzv-app" href={androidAppLink(androidAppUrl)}>Open the app</a>}
        <input ref={file} type="file" accept=".mkv" hidden data-testid="recording" onChange={(e) => {
          const f = e.target.files?.[0];
          e.target.value = "";
          if (f) void start("Opening the recording", (o) => openRecording(f, { ...o, loop: true }), true);
        }} />
        {pipeline && <span className="depzv-chip"><i className="depzv-dot" />{answer?.modelName ?? recording?.recording.name ?? camera?.camera.label}</span>}
        {pipeline && <button type="button" onClick={close}>Close</button>}
        <span className="depzv-private">Pictures stay on this device</span>
      </header>
      <p className="depzv-reminder">{reminder ?? <>A browser is slower than the application and shows fewer frames. <a href={appUrl}>Install the DEPZ viewer</a> for full speed, recording and calibration.</>}</p>
      {problem && <p className="depzv-problem" role="alert">{textOf(problem, ofRecording)}{problem.details.reason === "android_browser" && <> <a href={androidAppUrl}>Get the app</a></>}</p>}
      {camera && !camera.calibration && <p className="depzv-problem" role="alert">No calibration was found for this camera, so there is no depth. Check the internet connection, then connect again.</p>}
      {busy && <div className="depzv-busy"><span role="status">{busy}…</span> <button type="button" onClick={() => stop.current?.abort()}>Cancel</button></div>}
      {waiting && busy === null && <p className="depzv-busy" data-testid="waiting">{waiting}…</p>}
      {pipeline && method !== "none" && busy === null && <Computing pipeline={pipeline} before={(stats?.delay ?? 0) / 1000} />}
      {asking && (
        <div className="depzv-problem" role="dialog" aria-label="Licence">
          <p>Accurate uses a model under the {modelOf("accurate").licence}. <a href={modelOf("accurate").licenceUrl} target="_blank" rel="noreferrer">Read it</a>. The model's file is {Math.round(modelOf("accurate").sizeBytes / 1e6)} MB.</p>
          <button type="button" className="depzv-main" onClick={() => { setAsking(false); setConsent(true); void change("accurate", engine, true); }}>I accept</button>{" "}
          <button type="button" onClick={() => setAsking(false)}>Cancel</button>
        </div>
      )}
      <main className="depzv-body">
        <div className="depzv-panels" data-open={pipeline !== null}>
          {pipeline === null && busy === null && <p className="depzv-empty">Connect a DEPZ camera, or open a recording.</p>}
          <div hidden={pipeline === null} className="depzv-grid">
            {method === "none" && pipeline?.calibration?.isStereo && (
              <div className="depzv-panel depzv-wide depzv-offer">
                <button type="button" className="depzv-main" disabled={busy !== null} onClick={() => void change("fast", engine)}>Show depth</button>
                <span>The first time, the depth model is loaded: up to {firstLoadMb("fast", engine === "auto" ? enginesOf("fast", slow).find((e) => !no[e])! : engine)} MB. It is then kept in this browser.</span>
              </div>
            )}
            <div className="depzv-wide" hidden={!hasDepth}>
              <Panel title="Depth" note={pointer ?? "point at the picture for the distance"}>
                <canvas ref={depth} data-testid="depth" onPointerMove={measure} onPointerLeave={() => setPointer(null)} />
              </Panel>
            </div>
            <Panel title={pipeline?.calibration ? "Left eye" : "Camera"}><canvas ref={left} data-testid="left" /></Panel>
            <div hidden={!pipeline?.calibration?.isStereo}><Panel title="Right eye"><canvas ref={right} data-testid="right" /></Panel></div>
          </div>
        </div>
        <aside className="depzv-side">
          <h2>Depth</h2>
          <Choice name="Model" value={method} disabled={busy !== null} options={METHODS.map(([value, label]) => ({ value, label, blocked: engine === "webgl" && (value === "balanced" || value === "accurate") ? NOT_ON_WEBGL : null }))} onChange={(m) => void change(m, engine)} />
          <Choice name="Runs on" value={engine} disabled={busy !== null}
            options={[
              { value: "auto", label: "Auto", hint: "The graphics card when this browser can use it, else the processor" },
              { value: "webgpu", label: "WebGPU", hint: ENGINE_TEXT.webgpu, blocked: no.webgpu && "This browser cannot use the graphics card through WebGPU." },
              { value: "webgl", label: "WebGL", hint: ENGINE_TEXT.webgl, blocked: no.webgl ? "This browser cannot use the graphics card through WebGL." : method === "balanced" || method === "accurate" ? NOT_ON_WEBGL : null },
              { value: "wasm", label: ENGINE_TEXT.wasm },
            ]}
            onChange={(e) => void change(method, e)} />
          {runsOn && <div className="depzv-row"><span className="depzv-label">Now on</span><span data-testid="engine">{ENGINE_TEXT[runsOn]}</span></div>}
          <h2>Camera</h2>
          {camera && cameras.length > 1 && <Pick name="Camera" value={camera.camera.deviceId} disabled={busy !== null}
            options={cameras.map((c) => [c.deviceId, c.isNamed ? c.label : "Camera without a name"])} onChange={(id) => void connect(size, rate, id)} />}
          <Choice name="Eyes" value="both" options={[{ value: "both", label: "Both" }, { value: "left", label: "Left", blocked: ONE_EYE }, { value: "right", label: "Right", blocked: ONE_EYE }]} onChange={() => undefined} />
          {!recording && !oneMode && <Pick name="Frame rate" value={String(rate)} disabled={busy !== null} options={RATES.map((r) => [String(r), `${r} fps`])}
            onChange={(v) => { setRate(Number(v)); if (camera) void connect(size, Number(v)); }} />}
          {recording && <div className="depzv-row"><span className="depzv-label">Frame rate</span><span>{Math.round(recording.recording.fps)} fps recorded</span></div>}
          {recording && <div className="depzv-row"><span className="depzv-label">Resolution</span><span>{recording.recording.isStereo ? `${recording.recording.width / 2} × ${recording.recording.height} per eye` : `${recording.recording.width} × ${recording.recording.height}`}</span></div>}
          {!recording && oneMode && <div className="depzv-row"><span className="depzv-label">Resolution</span><span data-testid="one-mode">{camera ? `${camera.mode.width / 2} × ${camera.mode.height} per eye, ${Math.round(camera.mode.fps)} fps` : "the one Firefox can open"}</span></div>}
          {!recording && !oneMode && <Pick name="Resolution" value={size} disabled={busy !== null}
            options={sizes.map((s) => { const [w, h] = s.split("x").map(Number); return [s, `${w / 2} × ${h} per eye`]; })}
            onChange={(v) => { setSize(v); if (camera) void connect(v); }} />}
          {!recording && <div className="depzv-row"><span className="depzv-label">Format</span><span>the browser chooses</span></div>}
          <h2>Calibration</h2>
          <div className="depzv-row"><span className="depzv-label">Calibration</span>
            <span data-testid="calibration">{!pipeline ? "—" : !pipeline.calibration ? "none found: the pictures are not straightened" : camera?.calibrationSource ? SOURCE_TEXT[camera.calibrationSource] : "from the recording"}</span></div>
          <div className="depzv-row"><span className="depzv-label">Correction</span>
            <span>{!answer ? "—" : answer.correctionSource === "camera" ? "from the camera" : answer.correctionSource === "web" ? "from depz.ai" : recal && Object.values(recal.correction).some((x) => x !== 0) ? "of this browser" : "none stored"}</span></div>
          <h2>Recalibration</h2>
          <Choice name="Mode" value={recal?.mode ?? "off"} disabled={!alignable || busy !== null} options={RECALIBRATION} onChange={(m) => void recalibrate(m)} />
          {alignable && <p className="depzv-state" data-testid="recalibration"><i className="depzv-dot" style={{ background: alignment.color }} />{alignment.text}</p>}
          {recal && <div className="depzv-row"><span className="depzv-label">Rows of the eyes</span><span data-testid="rows">{recal.rowMisalignmentPx === null ? "—" : `${recal.rowMisalignmentPx.toFixed(2)} px off`}</span></div>}
          {recal && <div className="depzv-row"><span className="depzv-label">Corrections</span><span data-testid="corrections">{recal.correctionsApplied}</span></div>}
          <div className="depzv-row">
            <button type="button" disabled={!alignable || recal?.busy} onClick={() => void recalibrate("trigger")}>Recalibrate now</button>
            <button type="button" disabled={!camera || recal === null} onClick={() => void recalibrate("reset")}>Reset correction</button>
          </div>
          {alignable && <p className="depzv-note">{camera ? "A correction is kept in this browser, not in the camera." : "A correction is for this playback only."}</p>}
          <h2>Speed</h2>
          <div className="depzv-row"><span className="depzv-label">Shown</span><span data-testid="fps">{stats?.fps != null ? rateText(stats.fps) : "—"}</span></div>
          <div className="depzv-row"><span className="depzv-label">Work per frame</span><span>{stats ? `${Math.round(stats.delay)} ms` : "—"}</span></div>
        </aside>
      </main>
      {recording && (
        <footer className="depzv-player">
          <button type="button" className="depzv-main" onClick={() => { if (paused) recording.play(); else recording.pause(); shown.current.clear(); setPaused(!paused); }}>{paused ? "Play" : "Pause"}</button>
          <input type="range" aria-label="Position" min={0} max={recording.recording.frameCount - 1} value={at} onChange={(e) => { shown.current.clear(); recording.seek(Number(e.target.value)); }} />
          <span>{at + 1} / {recording.recording.frameCount}</span>
        </footer>
      )}
    </div>
  );
}
