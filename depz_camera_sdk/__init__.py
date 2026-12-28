"""DEPZ Camera SDK — the base (``depz-camera-sdk-base``).

Capture from DEPZ stereo / mono cameras (or replay an ``.mkv``
recording), rectify with the unit's calibration, recalibrate online,
record and replay; the stages of a :class:`Pipeline` add their streams
(the depth stage: depth maps and point clouds)::

    from depz_camera_sdk import CameraSource, Pipeline, find_camera
    from depz_camera_sdk_inference import build_inference
    from depz_camera_sdk_depth import DepthStage

    source = CameraSource(find_camera())          # the first camera
    model = build_inference("lite-any-stereo", "v2-s-640x384")
    with Pipeline(source, [DepthStage(model)]) as pipeline:
        for packet in pipeline:
            depth = packet.depth        # HxW float32, metres

The pieces, each importable from here:

    Pipeline                      source → rectify → stages → FramePacket
    Stage                         the stage interface (the depth stage: depz_camera_sdk_depth)
    build_pipeline(source, description)       a pipeline from a description (data)
    PipelineConfig / PipelineInfo how it runs / what it runs (info())
    CameraSource / MkvSource      live camera / recording replay
    scan_cameras() / find_camera(serial)      attached cameras with their state / one by serial
    camera_calibration(serial, corrected)     a camera's calibration (its stored correction in force), no pipeline
    stored_correction(serial) / clear_correction(serial)   that stored correction, read / erased
    camera_on_usb_port(port, model)           a camera by its USB port (no serial or calibration yet)
    system_info()                             this computer: its board, OS, attached cameras
    Calibration, Control (one record for every control) and its typed descriptors
    Settings / configure() / current_settings()   the SDK's settings (DEPZ_* read once, at import)
    get_cache_dir()                           where models and caches live

Models, engines and what this computer runs them on are the inference
package's (``depz_camera_sdk_inference``: ``build_inference``,
``list_models``, ``describe_engines``, ``model_support``, ``host_info``).
The depth models, ``DepthStage``, the filters and the region of interest
are the depth package's (``depz_camera_sdk_depth``). ``import
depz_camera_sdk`` loads neither of them, no model and no engine; a
``Pipeline`` without stages gives rectified frames, recalibration and
recording.

``docs/guide.md`` walks through all of it; ``docs/api.md`` is the
generated reference.
"""

# The package's version (scripts/set_version.py writes it with the pyprojects';
# a literal, so a source checkout and a compiled wheel say the same).
__version__ = "0.7.3"

# Flattened multi-module extensions: must be wired BEFORE any subpackage
# import so member modules resolve from their fat .so when one is present
# (no-op in pure-python checkouts). See _flatten.py.
from . import _flatten as _flatten_mod
_flatten_mod.install()
del _flatten_mod

# Process setup (OpenCL off, CUDA runtime findable) before anything below
# imports cv2 or an inference runtime. See _runtime.py.
from ._runtime import initialize as _initialize
_initialize()
del _initialize


from ._controls import (
    BoolControl,
    Control,
    FloatControl,
    IntControl,
    StrControl,
)
from ._settings import Settings, configure, current_settings
from .cache_dir import get_cache_dir
from .logging_setup import configure_logging, enable_default_logging
from .calibration import (
    Calibration,
    CanvasLayout,
    EyeRectification,
    InferenceRoi,
    LensModel,
    ViewGeometry,
)
from .cameras import (
    CalibrationSource,
    CameraModel,
    camera_model_of_serial,
    CameraStatus,
    CameraInfo,
    CameraEvent,
    CameraEventKind,
    add_usb_device,
    camera_family_controls,
    camera_family_modes,
    camera_calibration,
    camera_on_usb_port,
    clear_correction,
    find_camera,
    remove_usb_device,
    scan_cameras,
    stored_correction,
    wait_camera_event,
)
from .system import AttachedCamera, SystemInfo, system_info
from .pipeline import (
    ControlSet,
    Correction,
    ErrorInfo,
    FilterInfo,
    PipelineConfig,
    PipelineInfo,
    PipelineMetrics,
    Recalibration,
    RecalibrationConfig,
    RecalibrationEvent,
    RecalibrationMode,
    RecalibrationProfile,
    RecalibrationStatus,
    Recording,
    RecordingOptions,
    RecordingResult,
    RecordingStatus,
    Replay,
    Stream,
    FramePacket,
    Intrinsics,
    Pipeline,
    Stage,
    CanvasRequest,
    StageBuildContext,
    StageGeometry,
    StageFrame,
    StagePending,
    build_pipeline,
    register_stage_kind,
)
from .sources import CameraSource, FrameSource, MkvSource
from .sources.types import SourceInfo, SourceStats, FrameTiming, PointTime, RawFrame
from .timing.exposure_sets import EXPOSURE_LOW_BLUR, EXPOSURE_LOW_NOISE
from .timing.host_clock import host_clock_ns
from .cameras.camera_spec import CaptureMode, ModeGeometry

from .errors import DepzError, ErrorCode

__all__ = [
    "__version__",
    # Pipeline: its stages, its settings, its description, its sub-objects
    "Pipeline", "Stage", "CanvasRequest", "StageGeometry", "StageBuildContext", "StageFrame", "StagePending",
    "build_pipeline", "register_stage_kind", "PipelineConfig", "PipelineInfo", "FilterInfo", "ErrorInfo",
    "Stream", "ControlSet", "Replay", "Recording", "RecordingOptions",
    # Sources
    "FrameSource", "CameraSource", "MkvSource",
    # This computer: its board, its operating system, the attached cameras
    "system_info", "SystemInfo", "AttachedCamera",
    # Control descriptors — shared by inferences, filters, calibration
    # and the pipeline
    "Control", "IntControl", "FloatControl", "BoolControl", "StrControl",
    # Calibration
    "Calibration", "CanvasLayout", "EyeRectification", "LensModel", "InferenceRoi", "ViewGeometry",
    # Settings (the DEPZ_* variables, read once at import) and the cache root
    "Settings", "configure", "current_settings", "get_cache_dir",
    # Logging bootstrap (opt-in; nothing configured at import time)
    "configure_logging", "enable_default_logging",
    # Camera discovery: every attached camera with its state; one by serial
    "scan_cameras", "find_camera", "CameraStatus",
    # a camera's calibration and the correction it stores, without a pipeline
    "camera_calibration", "stored_correction", "clear_correction",
    # a camera by its USB port as a model the program names (a unit without a serial or a calibration yet)
    "camera_on_usb_port",
    "CameraInfo", "CalibrationSource", "camera_family_controls", "camera_family_modes",
    # Cameras the program hands over (usbfs descriptors: Android) and camera events
    "add_usb_device", "remove_usb_device", "wait_camera_event", "CameraEvent", "CameraEventKind",
    # The camera models of the DEPZ catalog (what a valid serial names)
    "CameraModel", "camera_model_of_serial",
    # Errors: one exception type with a stable code (contracts/errors.json)
    "DepzError", "ErrorCode",
    # Types
    "SourceInfo", "SourceStats", "CaptureMode", "ModeGeometry", "RawFrame", "FramePacket", "Intrinsics", "FrameTiming", "PointTime",
    # Frame timing: the host clock FrameTiming is on
    "host_clock_ns",
    # The two ready sets of the SDK's automatic exposure, for controls("camera").set_many
    "EXPOSURE_LOW_BLUR", "EXPOSURE_LOW_NOISE",
    "RecordingStatus", "RecordingResult",
    "Recalibration", "RecalibrationConfig", "RecalibrationMode", "RecalibrationProfile",
    "RecalibrationStatus", "RecalibrationEvent", "Correction",
    "PipelineMetrics",
]


# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
