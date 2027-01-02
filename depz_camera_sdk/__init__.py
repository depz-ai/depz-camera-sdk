# SPDX-License-Identifier: Apache-2.0
"""DEPZ camera SDK, the client Python SDK: the reference SDK's interface over the
native library (``libdepz``, its C ABI, through ``depz/depz.hpp`` and nanobind).

The layout follows the reference's modules: ``errors``, ``_controls``, ``_settings``,
``system``, ``cache_dir``, ``logging_setup``, ``pipeline/types.py`` and
``sources/types.py`` are pure Python;
the rest binds ``_native``. What the C ABI does not offer yet raises
``DepzError(not_implemented)`` (``contracts/sdk/porting.md``, N7).
"""
from __future__ import annotations

from . import _native
from ._controls import BoolControl, Control, FloatControl, IntControl, StrControl
from ._settings import Settings, configure, current_settings
from .cache_dir import get_cache_dir
from .cameras import (CalibrationSource, CameraEvent, CameraEventKind, CameraInfo, CameraModel, CameraStatus,
                      add_usb_device, camera_family_controls, camera_family_modes, camera_model_of_serial,
                      camera_calibration, camera_on_usb_port, clear_correction, find_camera, remove_usb_device,
                      scan_cameras, stored_correction, wait_camera_event)
from .cameras._modes import CaptureMode, ModeGeometry
from .calibration import Calibration, CanvasLayout, EyeRectification, InferenceRoi, LensModel, ViewGeometry
from .errors import DepzError, ErrorCode
from .logging_setup import configure_logging, enable_default_logging
from .pipeline import (ControlSet, Correction, ErrorInfo, FilterInfo, FramePacket, Intrinsics, Pipeline,
                       PipelineConfig,
                       PipelineInfo, PipelineMetrics, Recalibration, RecalibrationConfig, RecalibrationEvent,
                       RecalibrationMode, RecalibrationProfile, RecalibrationStatus, Recording,
                       RecordingOptions, RecordingResult, RecordingStatus, Replay, Stream)
from .pipeline.description import StageBuildContext, build_pipeline, register_stage_kind
from .pipeline.stage import CanvasRequest, Stage, StageFrame, StageGeometry, StagePending
from .progress import ProgressEvent, set_progress
from .sources import CameraSource, FrameSource, MkvSource
from .sources.types import FrameTiming, PointTime, RawFrame, SourceInfo, SourceStats
from .system import AttachedCamera, SystemInfo, system_info
from .timing import host_clock_ns
from .timing.exposure_sets import EXPOSURE_LOW_BLUR, EXPOSURE_LOW_LIGHT, EXPOSURE_LOW_NOISE

__version__ = "0.9.10"
"""The client package's version."""

# The native library this package runs on (``depz_version()``); public names are
# only the reference's (contracts/sdk/public_surface.json).
_NATIVE_VERSION: str = _native.version()

__all__ = [
    "__version__",
    "Pipeline", "PipelineConfig", "PipelineInfo", "FilterInfo", "ErrorInfo", "Stream", "Replay",
    "Recording", "RecordingOptions",
    "CameraSource", "MkvSource", "FrameSource",
    "scan_cameras", "find_camera", "camera_calibration", "stored_correction", "clear_correction",
    "CameraStatus", "CameraInfo", "CalibrationSource", "camera_on_usb_port",
    "camera_family_controls",
    "CameraModel", "camera_model_of_serial", "camera_family_modes",
    "CaptureMode", "ModeGeometry",
    "Stage", "StageFrame", "StageGeometry", "StagePending", "CanvasRequest",
    "StageBuildContext", "build_pipeline", "register_stage_kind",
    "system_info", "SystemInfo", "AttachedCamera",
    "add_usb_device", "remove_usb_device", "wait_camera_event", "CameraEvent", "CameraEventKind",
    "ProgressEvent", "set_progress",
    "Control", "IntControl", "FloatControl", "BoolControl", "StrControl",
    "Calibration", "CanvasLayout", "EyeRectification", "LensModel", "InferenceRoi", "ViewGeometry",
    "Settings", "configure", "current_settings", "get_cache_dir",
    "configure_logging", "enable_default_logging",
    "DepzError", "ErrorCode",
    "FramePacket", "PipelineMetrics", "RecordingStatus", "RecordingResult",
    "Recalibration", "RecalibrationConfig", "RecalibrationMode", "RecalibrationProfile", "RecalibrationStatus",
    "RecalibrationEvent", "Correction", "ControlSet", "Intrinsics",
    "RawFrame", "FrameTiming", "PointTime", "SourceInfo", "SourceStats", "host_clock_ns",
    "EXPOSURE_LOW_BLUR", "EXPOSURE_LOW_LIGHT", "EXPOSURE_LOW_NOISE",
]


# Two OpenCV builds in one environment (a pip upgrade from 0.3.4 keeps opencv-python next to the
# headless one): one warning with the fix, from package metadata alone (the reference does it in
# _runtime.initialize; the client does not import cv2 here).
from ._runtime import warn_two_opencv_builds as _warn_two_opencv_builds  # noqa: E402
_warn_two_opencv_builds()
del _warn_two_opencv_builds


# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
