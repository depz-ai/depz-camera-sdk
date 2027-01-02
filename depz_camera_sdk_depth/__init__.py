# SPDX-License-Identifier: Apache-2.0
"""DEPZ Camera SDK — depth (``depz-camera-sdk-depth``), the client: the depth stage of the base's
pipeline, run by the native library ``libdepz_depth``::

    from depz_camera_sdk import CameraSource, Pipeline, find_camera
    from depz_camera_sdk_inference import build_inference
    from depz_camera_sdk_depth import DepthStage

    source = CameraSource(find_camera())          # the first camera
    model = build_inference("lite-any-stereo", "v2-s-640x384")
    with Pipeline(source, [DepthStage(model)]) as pipeline:
        for packet in pipeline:
            depth = packet.depth        # HxW float32, metres

The pieces:

    DepthInferenceBase, NeuralInferenceBase, NeuralStereoInferenceBase, NeuralMonoInferenceBase,
    ClassicStereoInferenceBase   the bases of a program's own depth model (run natively through
                        the inference package's own-model adapter)
    DepthStage          a depth model as a stage of the base's Pipeline (the kind ``depth`` of
                        build_pipeline's description)
    plan_region         the region of interest and the model input for it (a RegionPlan;
                        RegionStatus: what the plan made of the rectangle)
    input_size_for_eye, region_limits   the whole frame's model input for an eye, the region
                        size limits
    StereoPairOutput, IMAGENET_BLOB_MEAN / IMAGENET_BLOB_SCALE   the depth models' records and
                        input recipe constants
    filters             the filter ABCs (``depz_camera_sdk_depth.filters``); the standard
                        filters are the library's, reached by slug (``"filter:<slug>"``)

The depth models themselves come from ``depz_camera_sdk_inference.build_inference``; a
program's own depth model is the inference package's extension point.
"""
from __future__ import annotations

import os
import sys

import depz_camera_sdk  # libdepz first
import depz_camera_sdk_inference  # libdepz_inference next: libdepz_depth links both

if sys.platform == "win32":
    _DLL_DIRS = [os.add_dll_directory(os.path.dirname(m.__file__))
                 for m in (depz_camera_sdk, depz_camera_sdk_inference)]

from . import _native  # noqa: E402,F401  (loads libdepz_depth)

# The package's version (scripts/set_version.py writes it with the pyprojects').
__version__ = "0.9.10"

from . import filters as filters  # noqa: E402  (the public subpackage, as an attribute)
from ._bases import (  # noqa: E402
    ClassicStereoInferenceBase, DepthInferenceBase, NeuralInferenceBase, NeuralMonoInferenceBase,
    NeuralStereoInferenceBase,
)
from ._records import StereoPairOutput  # noqa: E402
from .region import (  # noqa: E402
    RegionPlan, RegionStatus, input_size_for_eye, plan_region, region_limits,
)
from .stage import DepthStage  # noqa: E402  (registers the stage kind "depth")

# ImageNet statistics on the 0..255 scale: (img/255 - mean) / std (the reference's
# models/base.py; python_only, R11-D1).
IMAGENET_BLOB_MEAN = (0.485 * 255.0, 0.456 * 255.0, 0.406 * 255.0, 0.0)
IMAGENET_BLOB_SCALE = (
    1.0 / (255.0 * 0.229),
    1.0 / (255.0 * 0.224),
    1.0 / (255.0 * 0.225),
    0.0,
)

__all__ = [
    "__version__",
    "DepthStage",
    "DepthInferenceBase", "NeuralInferenceBase", "NeuralStereoInferenceBase",
    "NeuralMonoInferenceBase", "ClassicStereoInferenceBase",
    "StereoPairOutput", "IMAGENET_BLOB_MEAN", "IMAGENET_BLOB_SCALE",
    "plan_region", "RegionPlan", "RegionStatus",
    "input_size_for_eye", "region_limits",
]

# The catalog's depth models (the reference's classes; registered under their slugs; internal:
# build_inference builds them). Last: they take IMAGENET_BLOB_* and the bases from here.
from . import models  # noqa: E402,F401
from .models import SgbmInference, StereoBMInference  # noqa: E402  (the classical matchers: public)

__all__ += ["SgbmInference", "StereoBMInference"]

# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
