"""The lens models' maths, in numpy: one implementation for the reference SDK's runtime and
recalibration and for the tools' calibration solver (``depz_camera_tools.calibrate``).

- :mod:`depz_camera_metadata_codec.lensmath.kb4`: Kannala-Brandt (OpenCV's fisheye) over the whole sphere:
  projection, its Jacobians, unprojection;
- :mod:`depz_camera_metadata_codec.lensmath.eucm`: the Enhanced Unified Camera Model: projection, Jacobians,
  closed-form unprojection;
- :mod:`depz_camera_metadata_codec.lensmath.splined`: mrcal's splined stereographic model: projection, its
  Jacobians and spline basis, unprojection;
- :mod:`depz_camera_metadata_codec.lensmath.reach`: how far a projection maps outward before it
  turns back (a fold), for any of them.

Open (docs/architecture/boundary.md: native ``geometry/lens``; the owner, 2026-12-03): shipped
as source in the codec's wheel and mirrored to the public repository, while the codec's reading
and writing of the camera (``depz_camera_metadata_codec.codec``, ``depz_camera_metadata_codec.io``, ...) ship compiled. The native SDK is held to the same numbers by the vectors in
``contracts/calibration-storage/`` (projection, EUCM) and ``contracts/rectification/``.
It exports nothing here: import the modules.
"""

__all__: list[str] = []
