# SPDX-License-Identifier: Apache-2.0
"""Find the cameras, open one by serial, run a depth model, read 100 frames with their timing,
print the recalibration status, close.

The Python form of the SDK's end-to-end example; the C form is contracts/sdk/examples/
depth_frames.c, step for step. ``pip install "depz-camera-sdk[cpu]"``, then:

    python depth_frames.py [SERIAL]
    python depth_frames.py --recording clip.mkv --model sgbm --variant 360x640   # no camera

No --model: MODEL / VARIANT on a source of two eyes, the catalog's mono model on a source of one
(an Odin; ``default_model(mono=True)``): a stereo model refuses one eye. No --engine: ENGINE when
this computer has it, else the one the SDK chooses; an engine named with --engine is used or
refused, never replaced. A classical matcher (sgbm) runs on the CPU without an engine. A test runs
it on a recording with a classical matcher (no camera, no download).

"centre depth" is the median of the valid depths (finite, above 0) in the middle third of the
image: a classical matcher leaves pixels it cannot match at 0, so one pixel may have none.
"""
from __future__ import annotations

import argparse
import math
import sys

import numpy as np

from depz_camera_sdk import (CameraSource, DepzError, ErrorCode, MkvSource, Pipeline,
                             PipelineConfig, Stream, find_camera, scan_cameras)
from depz_camera_sdk_depth import DepthStage
from depz_camera_sdk_inference import (build_inference, default_model, describe_engines, download_model,
                                       is_model_cached, list_models, model_support)

MODEL = "lite-any-stereo"
VARIANT = "v2-s-640x384"
ENGINE = "onnx-cpu"


def progress(stage: str, done: int, total: int) -> None:
    """A download's bytes and the other stages, one line each on stderr (depz_camera_sdk.progress).
    "build": TensorRT prepares a model it has not run on this GPU yet, which takes minutes."""
    print(f"{stage}: {done}/{total}" if total > 0 else f"{stage}: {done}", file=sys.stderr)


def centre_depth(depth) -> float:
    """The median of the valid depths (finite, above 0) in the middle third of the image; NaN
    when there is none (a classical matcher leaves unmatched pixels at 0)."""
    h, w = depth.shape[:2]
    centre = depth[h // 3:h - h // 3, w // 3:w - w // 3]
    valid = centre[np.isfinite(centre) & (centre > 0)]
    return float(np.median(valid)) if valid.size else math.nan


def main(argv: "list[str] | None" = None) -> int:
    ap = argparse.ArgumentParser(allow_abbrev=False, description=__doc__.splitlines()[0])
    ap.add_argument("serial", nargs="?", help="the camera's serial (none: the first usable one)")
    ap.add_argument("--recording", help="replay this recording instead of a camera")
    ap.add_argument("--model", help=f"none: {MODEL} on two eyes, the catalog's mono model on one")
    ap.add_argument("--variant", help=f"none: the model's above ({VARIANT} for {MODEL})")
    ap.add_argument("--engine", help=f"none: {ENGINE} when this computer has it, else the SDK's "
                                     "choice; '' lets the SDK choose")
    ap.add_argument("-n", "--frames", type=int, default=100)
    args = ap.parse_args(argv)

    try:
        if args.recording:
            source = MkvSource(args.recording, replay_mode="every_frame")
        else:
            # Every attached camera and what it can be used for.
            for st in scan_cameras():
                print(st.serial or "-", st.name, st.state.value, st.code.value if st.code else "")
            # One camera by serial (none given: the first usable one).
            source = CameraSource(find_camera(args.serial))

        # The model, explicitly; the engine too, here. None given: one for the source's eyes.
        model, variant = args.model, args.variant
        if model is None and source.is_mono:
            mono = default_model(mono=True)
            if mono is None:
                print("no mono model in the catalog: give --model", file=sys.stderr)
                return 1
            model, variant = mono[0], variant or mono[1]
        elif model is None:
            model = MODEL
        variant = variant or VARIANT
        # The engine: a classical matcher has none; one named is used or refused; none named:
        # ENGINE when this computer has it, else the SDK's choice.
        info = next((m for m in list_models() if m.slug == model), None)
        engines = describe_engines()
        available = [e.slug for e in engines if e.available]
        if info is not None and not info.neural:
            engine = None
        elif args.engine is None:
            engine = ENGINE if ENGINE in available else None
        else:
            engine = args.engine or None
        print(f"model {model} {variant} on "
              f"{engine or ('no engine (a classical matcher)' if info and not info.neural else '-')}")
        if engine:
            support = model_support(model, variant, engine)
            if not support.ok:
                print(f"{model} not offered on {engine}: {support.code}", file=sys.stderr)
                return 1
            here = next((e for e in engines if e.slug.lower() == support.engine.lower()), None)
            if here is not None and not here.available:
                print(f"{engine} is not available on this computer: {here.unavailable_reason}; "
                      f"available: {', '.join(available) or 'none'} (--engine NAME, or --engine '' "
                      "to let the SDK choose)", file=sys.stderr)
                return 1
        if not is_model_cached(model, variant, engine=engine):
            download_model(model, variant, engine=engine, progress=progress)
        inference = build_inference(model, variant, engine=engine, progress=progress)
        running = inference.engine_info()                  # None: a classical matcher
        if engine is None and running is not None:
            print(f"engine {running.slug} (the SDK's choice)")

        # Depth only. Recalibration keeps its default: continuous, corrections stored in the
        # camera.
        config = PipelineConfig(streams=frozenset({Stream.DEPTH}))
        pipeline = Pipeline(source, [DepthStage(inference)], config)
        pipeline.start()
    except DepzError as e:
        print(f"{e.code.value}: {e}", file=sys.stderr)
        return 1

    try:
        for _ in range(args.frames):
            frame = pipeline.get(timeout=2.0)
            if frame is None:
                if pipeline.replay is not None and pipeline.replay.at_eof:
                    break                                   # the recording ended
                err = pipeline.last_error                   # no_frames, capture_stopped, ...
                print("no frame", err.code.value if err else "")
                if err is not None and err.code is not ErrorCode.NO_FRAMES:
                    break
                continue
            t = frame.timing
            print(f"{frame.frame_number} mid={t.mid_exposure_ns if t else -1} "
                  f"+-{t.timestamp_uncertainty_ns if t else -1} ns "
                  f"centre depth {centre_depth(frame.depth):.3f} m")

        rs = pipeline.recalibration.status()
        if rs.available:
            print(f"recalibration state={rs.state.value} shape={rs.shape_grade.value} "
                  f"(rows off by {rs.row_misalignment_px} px +- {rs.row_uncertainty_px}) "
                  f"distance={rs.distance.value} (shift {rs.distance_shift_px} px) "
                  f"reason={rs.reason.value if rs.reason else None} storage={rs.storage}")
    finally:
        pipeline.stop()                 # closes the camera, stops the SDK's threads
    return 0


if __name__ == "__main__":
    sys.exit(main())
