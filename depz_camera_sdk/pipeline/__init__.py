"""Pipeline + its stages + everything that lives inside its lifecycle.

Public API: :class:`Pipeline` with its stage interface (:class:`Stage`,
:class:`CanvasRequest`, :class:`StageGeometry`, :class:`StageFrame`,
:class:`StagePending`, :class:`StageBuildContext`; ``contracts/sdk/pipeline.md``;
the depth model as a stage is ``depz_camera_sdk_depth.DepthStage``), the one
factory from a description (:func:`build_pipeline`,
:func:`register_stage_kind`), its settings (:class:`PipelineConfig`,
:class:`Stream`), its sub-objects (:class:`ControlSet`, :class:`Replay`,
:class:`Recording` with :class:`RecordingOptions`), the value types it
produces (:class:`FramePacket`, :class:`PipelineInfo` with
:class:`FilterInfo`, :class:`ErrorInfo`, :class:`PipelineMetrics`,
:class:`RecordingStatus`, :class:`RecordingResult`,
:class:`RecalibrationStatus`, :class:`RecalibrationEvent`,
:class:`RecalibrationSample`) and :class:`Recalibration`, the object behind
``pipeline.recalibration``, with its settings (:class:`RecalibrationConfig`,
:class:`RecalibrationMode`, :class:`RecalibrationProfile`), the codes of its
status (:class:`RecalibrationState`, :class:`RecalibrationGrade`,
:class:`RecalibrationReason`, :class:`RecalibrationUnavailable`) and the
:class:`Correction` it works in.

Internal helpers (factory, metrics counters,
recording_controller, recorder) are reachable as submodules but
aren't re-exported here — application code shouldn't need them.
"""

from .pipeline import Pipeline
from .description import StageBuildContext, build_pipeline, register_stage_kind
from .stage import CanvasRequest, Stage, StageFrame, StageGeometry, StagePending
from .handles import ControlSet, Recording, Replay
from ..recalibration import Recalibration
from .types import (
    Correction,
    ErrorInfo,
    FilterInfo,
    PipelineConfig,
    PipelineInfo,
    PipelineMetrics,
    RecalibrationConfig,
    RecalibrationEvent,
    RecalibrationDistance,
    RecalibrationGrade,
    RecalibrationMode,
    RecalibrationProfile,
    RecalibrationReason,
    RecalibrationSample,
    RecalibrationState,
    RecalibrationStatus,
    RecalibrationUnavailable,
    RecordingOptions,
    RecordingResult,
    RecordingStatus,
    Stream,
    FramePacket,
    Intrinsics,
)

__all__ = [
    "Pipeline",
    "Stage",
    "CanvasRequest",
    "StageGeometry",
    "StageBuildContext",
    "StageFrame",
    "StagePending",
    "build_pipeline",
    "register_stage_kind",
    "PipelineConfig",
    "PipelineInfo",
    "FilterInfo",
    "ErrorInfo",
    "Stream",
    "ControlSet",
    "Replay",
    "Recording",
    "RecordingOptions",
    "FramePacket",
    "Intrinsics",
    "PipelineMetrics",
    "RecordingStatus",
    "RecordingResult",
    "Recalibration",
    "RecalibrationConfig",
    "RecalibrationMode",
    "RecalibrationProfile",
    "RecalibrationStatus",
    "RecalibrationState",
    "RecalibrationDistance",
    "RecalibrationGrade",
    "RecalibrationReason",
    "RecalibrationUnavailable",
    "RecalibrationEvent",
    "RecalibrationSample",
    "Correction",
]

# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
