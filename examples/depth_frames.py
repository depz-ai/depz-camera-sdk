# SPDX-License-Identifier: Apache-2.0
"""Find the cameras, open one by serial, run a depth model, read 100 frames with their timing,
print the recalibration status, close.

The Python form of the SDK's end-to-end example; the C form is contracts/sdk/examples/
depth_frames.c, step for step. ``pip install "depz-camera-sdk[cpu]"``, then:

    python depth_frames.py [SERIAL]
    python depth_frames.py --recording clip.mkv --model sgbm --variant 360x640   # no camera

A test runs it on a recording with a classical matcher (no camera, no download).
"""
from __future__ import annotations

import argparse
import sys

from depz_camera_sdk import (CameraSource, DepzError, ErrorCode, MkvSource, Pipeline,
                             PipelineConfig, Stream, find_camera, scan_cameras)
from depz_camera_sdk_depth import DepthStage
from depz_camera_sdk_inference import build_inference, download_model, is_model_cached, model_support

MODEL = "lite-any-stereo"
VARIANT = "v2-s-640x384"
ENGINE = "onnx-cpu"


def progress(stage: str, done: int, total: int) -> None:
    """A download's bytes and the other stages, one line each on stderr (depz_camera_sdk.progress)."""
    print(f"{stage}: {done}/{total}" if total > 0 else f"{stage}: {done}", file=sys.stderr)


def main(argv: "list[str] | None" = None) -> int:
    ap = argparse.ArgumentParser(allow_abbrev=False, description=__doc__.splitlines()[0])
    ap.add_argument("serial", nargs="?", help="the camera's serial (none: the first usable one)")
    ap.add_argument("--recording", help="replay this recording instead of a camera")
    ap.add_argument("--model", default=MODEL)
    ap.add_argument("--variant", default=VARIANT)
    ap.add_argument("--engine", default=ENGINE, help="'' lets the SDK choose")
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

        # The model, explicitly; the engine too, here.
        engine = args.engine or None
        if engine:
            support = model_support(args.model, args.variant, engine)
            if not support.ok:
                print(f"{args.model} not offered on {engine}: {support.code}", file=sys.stderr)
                return 1
        if not is_model_cached(args.model, args.variant, engine=engine):
            download_model(args.model, args.variant, engine=engine, progress=progress)
        inference = build_inference(args.model, args.variant, engine=engine, progress=progress)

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
                if args.recording and not pipeline.is_running:
                    break                                   # the recording ended
                err = pipeline.last_error                   # no_frames, capture_stopped, ...
                print("no frame", err.code.value if err else "")
                if err is not None and err.code is not ErrorCode.NO_FRAMES:
                    break
                continue
            t = frame.timing
            h, w = frame.depth.shape[:2]
            print(f"{frame.frame_number} mid={t.mid_exposure_ns if t else -1} "
                  f"+-{t.timestamp_uncertainty_ns if t else -1} ns "
                  f"centre depth {float(frame.depth[h // 2, w // 2]):.3f} m")

        rs = pipeline.recalibration.status()
        if rs.available:
            print(f"recalibration state={rs.state.value} grade={rs.grade.value} "
                  f"{rs.misalignment_px} px +- {rs.uncertainty_px} "
                  f"reason={rs.reason.value if rs.reason else None} storage={rs.storage}")
    finally:
        pipeline.stop()                 # closes the camera, stops the SDK's threads
    return 0


if __name__ == "__main__":
    sys.exit(main())
