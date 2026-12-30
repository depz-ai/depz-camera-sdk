# SPDX-License-Identifier: Apache-2.0
"""Error codes of the SDK: one exception type, :class:`DepzError`, and its code.

Every failure the SDK reports is a :class:`DepzError` with an :class:`ErrorCode`
(``e.code``), a short English ``message`` for logs (texts for people are the
program's, chosen by the code) and ``details`` (a dict of numbers and names). There
are no subclasses: ``except DepzError as e: if e.code is ErrorCode.CAMERA_BUSY``.
No other exception type leaves a public call of the SDK or of depz-camera-tools (a
wrong argument is ``invalid_argument``, an unknown name ``not_found``, a call that
does not finish in time ``timeout``); ``contracts/sdk/error_cases.json`` holds the
calls and inputs that check it. An exception of another type is a bug.

The codes are ``contracts/errors.json`` (``scripts/export_contracts.py`` writes it
from :class:`ErrorCode`): each has a fixed integer ``value`` (1, 2, ... in this order;
0 is success in the C interface). A code is only ever appended, never renumbered,
renamed or removed (``tests/test_contracts.py`` holds the frozen list). The native SDK
returns the same values through its C interface (``contracts/sdk/include/depz/depz.h``).
"""
from __future__ import annotations

import enum
import json
from typing import Any, Optional

__all__ = ["DepzError", "ErrorCode", "CODES", "details_json", "json_safe_details"]


class ErrorCode(str, enum.Enum):
    """A stable error code: the string (``ErrorCode.CAMERA_BUSY == "camera_busy"``),
    its frozen integer ``number`` (the C value) and what it ``meaning``."""

    number: int
    meaning: str

    def __new__(cls, code: str, number: int, meaning: str):
        obj = str.__new__(cls, code)
        obj._value_ = code
        obj.number = number
        obj.meaning = meaning
        return obj

    def __str__(self) -> str:
        return self.value

    # the SDK's own failures
    ABORTED = ('aborted', 1, 'an operation was cancelled on request (an inference aborted by stop); not a fault')
    DOWNLOAD_FAILED = ('download_failed', 2, 'a model download failed (network, HTTP status, truncated file, a slug the registry does not resolve, a file or archive whose size or SHA-256 is not the declared one)')
    LEGACY_CAMERA = ('legacy_camera', 3, 'the camera has old firmware (the legacy-v1 firmware, or a firmware number below the first its model is run with); it is used once its firmware is updated')
    INVALID_SERIAL = ('invalid_serial', 4, "the camera's serial is not a valid DEPZ serial (a catalog prefix + 8 characters), or its USB product id is not the one of the serial's variant")
    UNRECOGNISED_CAMERA = ('unrecognised_camera', 5, "the camera's name or USB serial number is not of the form a DEPZ camera has, and it is not old firmware either")
    CAMERA_NOT_FOUND = ('camera_not_found', 6, 'no DEPZ camera is attached, or none with the requested serial')
    CAMERA_BUSY = ('camera_busy', 7, 'the camera did not open after retries: another program holds it, or its USB connection is in a wedged state')
    CAMERA_PERMISSION_DENIED = ('camera_permission_denied', 8, 'the system refused this program access to the camera (Linux: no permission on its video device; Windows: camera access is off in the privacy settings)')
    NO_CALIBRATION = ('no_calibration', 9, 'the camera has no calibration (number 0), or none of its sources gave one that can be read')
    UNSUPPORTED_SCHEME = ('unsupported_scheme', 10, 'the camera carries a calibration of a scheme this SDK cannot use')
    UNKNOWN_CAMERA_FAMILY = ('unknown_camera_family', 11, 'the camera names a camera family this SDK does not know')
    USB_BANDWIDTH = ('usb_bandwidth', 12, 'not enough USB bandwidth for this mode: too many cameras on this USB hub/controller, or the mode needs more than the port gives (not another program holding the camera)')
    NO_FRAMES = ('no_frames', 13, 'a live source delivers no frames although its stream is open (reported while the pipeline runs; a camera is reopened once, then a blocking get raises it)')
    CAPTURE_STOPPED = ('capture_stopped', 14, "the camera's stream stopped while capturing (the device went away or failed)")
    RECORDING_NEEDS_MIGRATION = ('recording_needs_migration', 15, 'the recording is of schema 3: it is opened once it is migrated to schema 6')
    RECALIBRATION_DEFERRED = ('recalibration_deferred', 16, 'the pipeline cannot take a calibration correction now; retried later')
    MODEL_NEEDS_STEREO = ('model_needs_stereo', 17, 'a stereo depth model was asked for a source with one eye (a mono camera, a single-eye recording)')
    RECORDING_UNSUPPORTED = ('recording_unsupported', 18, 'the file is a recording of a schema that is neither opened nor migrated (1, 2, 4, 5, or newer than the SDK), or no DEPZ recording (no schema tag)')
    MODEL_NOT_OFFERED = ('model_not_offered', 19, "the model, or the model at this input size, is not offered on the engine (contracts/models/compat.json: never, a TensorRT precision it is not verified for, below the engine's minimum input or at its maximum, a size not built for the Rockchip NPU or measured there outside the tolerance); nothing was downloaded")
    MODE_NOT_OFFERED = ('mode_not_offered', 20, "a capture mode the camera's firmware advertises but the SDK does not offer: its picture is a crop of the sensor's or squeezed unevenly, so the calibration does not map onto it (asked for, or a recording made in one)")
    # the calibration stored in the camera (depz_camera_metadata_codec)
    CALIBRATION_MALFORMED = ('calibration_malformed', 21, 'a calibration string, record or correction does not follow the format')
    CALIBRATION_WEB = ('calibration_web', 22, 'the calibration web API did not answer as its contract says')
    # the flasher engine (depz_camera_tools.flasher, depz-camera-tools): firmware update, restore, base calibration write
    FLASH_DEVICE = ('flash_device', 23, 'the camera to flash is missing, is not a camera the flasher knows, or does not answer as expected')
    FIRMWARE_IMAGE = ('firmware_image', 24, 'the firmware image could not be built or fails a structural check (the camera was not written)')
    FLASH_ABORTED = ('flash_aborted', 25, "a firmware flash, update or restore stopped; the exception's camera_state says what the camera runs now (unchanged, isp: recovery mode, flashed, partial, unknown)")
    UNAVAILABLE = ('unavailable', 26, 'the system does not offer what was asked (no controls, no serial, no engine)')
    UNSUPPORTED_PLATFORM = ('unsupported_platform', 27, "writing a camera's firmware or calibration is not available on this operating system yet (Windows: until that path is verified on hardware); nothing was written")
    # general failures
    INVALID_ARGUMENT = ('invalid_argument', 28, 'an argument has the wrong type or value, or names a choice that is not one of the allowed ones')
    NOT_FOUND = ('not_found', 29, 'a file, camera, model, stage, control or other named thing does not exist')
    IO_ERROR = ('io_error', 30, 'the operating system refused an operation or a file could not be read or written')
    TIMEOUT = ('timeout', 31, 'an operation did not finish in time')
    INTERNAL = ('internal', 32, 'anything else: a bug, or a failure without a more precise code')
    # appended 2026-12-03 (API plan step 1)
    INVALID_STATE = ('invalid_state', 33, 'the object is not in a state that allows the call: a pipeline started twice or used after stop, a source read while a pipeline owns it, an operation on something closed')
    BUSY = ('busy', 34, 'another job runs that holds what the call needs (a flash, an update, a calibration, an extension unit another program uses); try again when it ends')
    # appended 2026-12-03 (native SDK, milestone N0)
    NOT_IMPLEMENTED = ('not_implemented', 35, 'the call is part of the interface but this build of the SDK does not carry it out yet (the native SDK while it is ported); not a fault of the arguments or of the system')
    UNSUPPORTED_VERSION = ('unsupported_version', 36, 'the program and the SDK library do not agree on the interface: the program was built for a newer API version than the library has, or passed a struct whose struct_size is too small to read (the native C interface)')
    END_OF_STREAM = ('end_of_stream', 37, 'a finite source (a recording that does not loop) has delivered its last frame: none follows until it is repositioned (a seek, a step) or opened again; not a fault. The reference says it without raising: grab() and the pipeline\'s get() give None with at_eof set, iterating the pipeline stops; the C interface returns this code there')
    ENGINE_BUILD_FAILED = ('engine_build_failed', 38, 'an inference engine could not build or compile the model for this device (a TensorRT plan that this GPU, precision and TensorRT version cannot build). It is not a fault of the model file or of the arguments. details: model, precision, gpu, sm, cause (the engine\'s first error line), and suggestion when another engine is expected to work (tensorrt-fp32 after a failed fp16 build)')
    # appended 2026-12-04 (one error model: no built-in exception leaves a public call)
    INVALID_DATA = ('invalid_data', 39, 'a file or record the call reads does not follow its format (a JSON file of the wrong shape, a lens-model file, settings read from a file); not an argument of the call and not a calibration string (calibration_malformed)')
    CALIBRATION_FAILED = ('calibration_failed', 40, 'a calibration or a correction could not be computed from what was given: too few usable board views, the cameras never see the board together, the solver found no start, a correction larger than a camera can drift; nothing was changed')
    # appended 2026-12-05 (engine placement: the model runs on the device asked for, or fails)
    ENGINE_WRONG_DEVICE = ('engine_wrong_device', 41, 'an inference engine would run the model, or a part of it, on another device than its own: ONNX Runtime nodes assigned to the CPU under a GPU provider, a provider that did not take the model, OpenVINO compiled for another device, a DirectML software adapter, MNN another backend, an RKNN layer on the CPU (contracts/models/engines.json placement). Nothing runs. details: engine, device, actual (what the runtime reported), and for ONNX Runtime cpu_nodes and cpu_ops')
    ENGINE_DEVICE_LOST = ('engine_device_lost', 42, 'the device under an inference engine failed during a run or while the engine was made (a DirectML device removed or reset, a CUDA error that leaves the context unusable, an Intel GPU reset under OpenVINO): the engine is dead, every later run of it fails the same, and nothing is re-created by the SDK; the program makes a new engine when it chooses to. details: engine, cause (the line of the runtime\'s text that says so, else its first line)')
    ENGINE_STALLED = ('engine_stalled', 43, 'an inference engine has not finished a run for much longer than its runs take: no result for PipelineConfig.engine_stall_after_s (default 30 s) or 20 times the measured time of a run, whichever is longer (a GPU driver hang, a device that stopped answering). The pipeline cancels the run once without waiting for it and ends its worker with this error in last_error (is_running false); the stuck run is left behind and no other engine is chosen; a new pipeline builds a new engine. details: stage, engine, seconds (how long the run has waited), limit_s. An engine that waits for its runtime itself (OpenVINO: start_async + wait_for) fails the run with this error after the same limit (floor 30 s), cancels it once on a thread of its own and stays failed: every later run of it fails the same (details: engine, device, model, seconds, limit_s)')
    # appended 2026-12-27
    ENGINE_OUT_OF_MEMORY = ('engine_out_of_memory', 44, 'the device has too little free memory for the model at this input size: making the engine or a run of it failed for want of memory (contracts/models/engines.json placement.out_of_memory). No other engine or size is taken: choose a smaller input size or a lighter model, or free the device\'s memory. A run that failed so does not end the engine: a later run may succeed. details: engine, model, cause (the runtime\'s line that says so)')


# code -> what it means, in the order (and numbering) of contracts/errors.json.
CODES: dict[str, str] = {c.value: c.meaning for c in ErrorCode}

# The documented values of details["reason"] of a code (contracts/errors.json "reasons"): what a
# program may branch on beside the code itself. A reason is no new code: the number stays the code's.
_DETAILS_REASONS: "dict[ErrorCode, dict[str, str]]" = {
    ErrorCode.INVALID_ARGUMENT: {
        # DepthStage.fit_depth_scale / reset_depth_scale (depz_camera_sdk_depth.scale_fit)
        "stereo_model": "the depth scale was asked of a stereo model: its depth is metres from the calibration",
        "too_few_points": "a depth-scale fit got fewer points than it needs (a relative model: 2 at different "
                          "depths; a metric model: 1); details: needed, given",
        "invalid_point": "a depth-scale point is not (x, y, distance_m) with finite numbers and a distance > 0; "
                         "details: point (its index) when one is named",
        "point_outside": "a depth-scale point lies outside the last result's depth map; details: point, width, "
                         "height",
        "no_depth_at_point": "the last result's depth map has no depth at a depth-scale point; details: point",
        "fit_out_of_range": "the fitted depth_scale / depth_offset fall outside the controls' ranges (the "
                            "distances contradict the model's depth); details: depth_scale, depth_offset",
    },
}


# The tests' check that the SDK never builds details that are not strict JSON: None (off, the
# default: a DepzError does nothing more) or a list that the repository's conftest.py puts here
# for each test, which takes the first such DepzError (code, details' repr). Never raises.
_DETAILS_CHECK: Optional[list] = None


def _strict_json(value: Any) -> bool:
    """``value`` is JSON as it is: None, bool, int, str, a finite float, lists / tuples and
    dicts with str keys of such."""
    if value is None or isinstance(value, (bool, int, str)):
        return True
    if isinstance(value, float):
        return value == value and value not in (float("inf"), float("-inf"))
    if isinstance(value, (list, tuple)):
        return all(_strict_json(v) for v in value)
    if isinstance(value, dict):
        return all(isinstance(k, str) and _strict_json(v) for k, v in value.items())
    return False


class DepzError(Exception):
    """The one exception of the SDK: ``code`` (an :class:`ErrorCode`), ``message``
    (short English, for logs) and ``details`` (a dict: what the code needs said -
    a serial, a path, a schema, an HTTP status...). Details are strict JSON: str
    keys, JSON values, finite numbers (a value that is not known is None); they
    are serialized by :func:`details_json`."""

    def __init__(self, code: "ErrorCode | str", message: str = "",
                 details: Optional[dict] = None) -> None:
        self.code = ErrorCode(code)
        self.message = str(message) if message else self.code.meaning
        self.details: dict[str, Any] = dict(details or {})
        super().__init__(self.message)
        check = _DETAILS_CHECK
        if check is not None and not check and self.details:
            try:
                if not _strict_json(self.details):
                    check.append((self.code.value, repr(self.details)[:300]))
            except Exception:  # noqa: BLE001 - a check must never hide the error being built
                pass

    def __reduce__(self):
        # crosses process boundaries (the viewer's pipeline host) with its code
        return (type(self), (self.code.value, self.message, self.details))

    def __repr__(self) -> str:
        return f"DepzError({self.code.value!r}, {self.message!r}" + (
            f", {self.details!r})" if self.details else ")")


def _choice(enum_cls, value: Any, what: str):
    """``enum_cls(value)``, or ``DepzError`` ``invalid_argument`` naming ``what`` and the
    values it takes (a string set of the API: a mode, a stream, a profile)."""
    try:
        return enum_cls(value)
    except (ValueError, TypeError):
        allowed = [m.value for m in enum_cls]
        raise DepzError(ErrorCode.INVALID_ARGUMENT, f"{what} must be one of {allowed}, got {value!r}",
                        {"argument": what, "value": str(value), "allowed": allowed}) from None


def _refuse_constant(name: str) -> None:
    raise ValueError(f"{name} is not JSON")   # caught in details_json


def details_json(details: Optional[dict]) -> str:
    """``details`` as the JSON object text that the C ABI's ``depz_error_set`` keeps
    (native ``details_object``): Python's text of them (``json.dumps``, other objects as
    ``str``) when it reads back as a strict JSON object - no ``NaN`` / ``Infinity`` -,
    ``"{}"`` when there are none, otherwise that text kept under ``"details"`` as a JSON
    string (ASCII, ``\\u`` escapes), so nothing said is lost and the result is always a
    JSON object. Every path that serializes an error's details uses this."""
    if not details:
        return "{}"
    text = json.dumps(details, default=str)
    try:
        if isinstance(json.loads(text, parse_constant=_refuse_constant), dict):
            return text
    except ValueError:
        pass
    return json.dumps({"details": text})


def json_safe_details(details: Optional[dict]) -> dict:
    """``details`` as a dict that is strict JSON: :func:`details_json` read back."""
    return json.loads(details_json(details))
