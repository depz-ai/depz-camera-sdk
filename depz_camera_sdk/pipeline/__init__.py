# SPDX-License-Identifier: Apache-2.0
"""The pipeline (the reference's ``depz_camera_sdk.pipeline``): ``source`` -> decode ->
rectify -> stages -> :class:`FramePacket`, over ``depz_pipeline_*``. The records are
the reference's own (``types.py``, vendored); :class:`Pipeline` (``pipeline.py``) and
its sub-objects (``handles.py``) are the binding's."""
from __future__ import annotations

from .handles import ControlSet, Recalibration, Recording, Replay
from .description import StageBuildContext, build_pipeline, register_stage_kind
from .pipeline import Pipeline
from .stage import CanvasRequest, Stage, StageFrame, StageGeometry, StagePending
from .types import (Correction, ErrorInfo, FilterInfo, FramePacket, Intrinsics, PipelineConfig, PipelineInfo,
                    PipelineMetrics, RecalibrationConfig, RecalibrationDistance, RecalibrationEvent,
                    RecalibrationGrade,
                    RecalibrationMode, RecalibrationProfile, RecalibrationReason,
                    RecalibrationSample, RecalibrationState, RecalibrationStatus,
                    RecalibrationUnavailable, RecordingOptions, RecordingResult, RecordingStatus,
                    Stream)

__all__ = [
    "Pipeline", "PipelineConfig", "PipelineInfo", "FilterInfo", "ErrorInfo", "Stream", "Replay",
    "Recording", "RecordingOptions", "FramePacket", "PipelineMetrics", "RecordingStatus",
    "RecordingResult", "Recalibration", "RecalibrationConfig", "RecalibrationMode", "RecalibrationProfile",
    "RecalibrationStatus", "RecalibrationState", "RecalibrationGrade", "RecalibrationDistance",
    "RecalibrationReason",
    "RecalibrationUnavailable", "RecalibrationEvent", "RecalibrationSample", "Correction",
    "Stage", "StageFrame", "StageGeometry", "StagePending", "CanvasRequest",
    "StageBuildContext", "build_pipeline", "register_stage_kind",
    "ControlSet", "Intrinsics",
]


# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
