"""DEPZ Camera SDK — depth (``depz-camera-sdk-depth``): the depth models, the depth stage of
the base's pipeline, the region of interest, the filters and the post-processing::

    from depz_camera_sdk import CameraSource, Pipeline, find_camera
    from depz_camera_sdk_inference import build_inference
    from depz_camera_sdk_depth import DepthStage

    source = CameraSource(find_camera())          # the first camera
    model = build_inference("lite-any-stereo", "v2-s-640x384")
    with Pipeline(source, [DepthStage(model)]) as pipeline:
        for packet in pipeline:
            depth = packet.depth        # HxW float32, metres

The pieces, each importable from here:

    DepthStage                    a depth model as a stage of the base's Pipeline
                                  (the kind ``depth`` of build_pipeline's description)
    DepthInferenceBase and the neural / classical bases below it   a program's own depth model
    the catalog's model classes   (built with depz_camera_sdk_inference.build_inference)
    roi_canvas_size / snap_roi / plan_region / input_size_for_eye  the region of interest and
    RegionPlan / RegionStatus     (the plan and what it made of the rectangle)
                                  the model input for it (and for portrait eyes)
    region_limits / calibration_supports_region
                                  what a region editor snaps to (the sizes and an engine's
                                  smallest input: depz_camera_sdk_inference.ModelSupport
                                  region_sizes / min_input)
    filters                       the filter chain (``depz_camera_sdk_depth.filters``)

Depends on the base (``depz_camera_sdk``) and the inference package
(``depz_camera_sdk_inference``); neither imports this package. The depth models register with
the inference package's registry (entry point ``depz_camera_sdk_inference.models``) and the
stage kind ``depth`` with ``build_pipeline`` (entry point ``depz_camera_sdk.stage_kinds``),
read on first use. Importing this package loads no engine runtime.
"""

# The package's version (scripts/set_version.py writes it with the pyprojects').
__version__ = "0.3.0"

from . import filters as filters  # the public subpackage, as an attribute (re-exported)
from .models import (
    CFastFoundationStereoInference,
    CREStereoCombinedInference,
    CREStereoInitialInference,
    DepthAnythingV2SmallInference,
    LightStereoInference,
    LiteAnyStereoInference,
    LiteAnyStereoMInference,
    Metric3DV2VitSmallInference,
    SgbmInference,
    StereoBMInference,
)
from .models.base import (
    IMAGENET_BLOB_MEAN,
    IMAGENET_BLOB_SCALE,
    ClassicStereoInferenceBase,
    DepthInferenceBase,
    NeuralInferenceBase,
    NeuralMonoInferenceBase,
    NeuralStereoInferenceBase,
    StereoPairOutput,
)
from .region import (
    RegionPlan,
    RegionStatus,
    calibration_supports_region,
    input_size_for_eye,
    plan_region,
    region_limits,
    roi_canvas_size,
    snap_roi,
)
from .stage import DepthStage

__all__ = [
    "__version__",
    # The depth stage
    "DepthStage",
    # The depth models' base classes and their input recipes
    "DepthInferenceBase", "NeuralInferenceBase", "NeuralStereoInferenceBase",
    "NeuralMonoInferenceBase", "ClassicStereoInferenceBase", "StereoPairOutput",
    "IMAGENET_BLOB_MEAN", "IMAGENET_BLOB_SCALE",
    # The catalog's depth models
    "LiteAnyStereoInference", "LiteAnyStereoMInference", "LightStereoInference",
    "CREStereoInitialInference", "CREStereoCombinedInference", "CFastFoundationStereoInference",
    "DepthAnythingV2SmallInference", "Metric3DV2VitSmallInference",
    "SgbmInference", "StereoBMInference",
    # The region of interest
    "roi_canvas_size", "snap_roi", "plan_region", "input_size_for_eye",
    "region_limits", "calibration_supports_region",
    "RegionPlan", "RegionStatus",
]
# The filter chain is the subpackage depz_camera_sdk_depth.filters (a public module of its own).

# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
