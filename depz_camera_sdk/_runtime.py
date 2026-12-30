# SPDX-License-Identifier: Apache-2.0
"""Process setup the SDK needs before it touches OpenCV, and its hook for the program's end
(:func:`before_exit`).

:func:`initialize` runs once, first thing when ``depz_camera_sdk`` is
imported (the package's ``__init__`` calls it explicitly), and does two
things in this order:

1. ``OPENCV_OPENCL_RUNTIME=disabled`` (unless already set) — before any
   module imports ``cv2``, so OpenCV never loads an OpenCL ICD that can
   hang or crash with a GPU driver it was not built for;
2. switches OpenCV's OpenCL / UMat path off at run time as well.

Before both it logs one warning when more than one OpenCV build is installed
(:func:`warn_two_opencv_builds`; package metadata only, nothing imported).

The CUDA runtime of a bundled install is the inference package's
(``depz_camera_sdk_inference.cuda_runtime``), made findable when an engine
first needs it: importing the base loads no engine and no CUDA library.
The native SDK has the same step as an explicit init function.
"""
from __future__ import annotations

import os

_done = False


def initialize() -> None:
    """Prepare the process (idempotent; later calls do nothing)."""
    global _done
    if _done:
        return
    _done = True
    warn_two_opencv_builds()
    os.environ.setdefault("OPENCV_OPENCL_RUNTIME", "disabled")
    try:
        import cv2
        cv2.ocl.setUseOpenCL(False)
    except Exception:
        pass


# OpenCV's builds that each install the same ``cv2`` package. The SDK depends on the headless one;
# an install upgraded from 0.3.4 or older (which depended on opencv-python) keeps both, since pip
# never removes a distribution a new release stops depending on.
OPENCV_DISTS = ("opencv-python", "opencv-python-headless", "opencv-contrib-python",
                "opencv-contrib-python-headless")
# Two commands on two lines, no "&&" (Windows PowerShell 5.1, the default shell, refuses it) and no
# ";" (cmd.exe does not separate on it): pasted, sh, cmd.exe and both PowerShells run them in turn.
TWO_OPENCV_FIX = ("pip uninstall -y opencv-python opencv-python-headless opencv-contrib-python "
                  "opencv-contrib-python-headless\npip install \"opencv-python-headless>=4.14,<5\"")


def installed_opencv_builds() -> "list[str]":
    """The OpenCV distributions installed in this environment (package metadata only: nothing is
    imported)."""
    from importlib.metadata import PackageNotFoundError, distribution
    found = []
    for name in OPENCV_DISTS:
        try:
            distribution(name)
        except PackageNotFoundError:
            continue
        found.append(name)
    return found


def warn_two_opencv_builds() -> "list[str]":
    """Log one warning when more than one OpenCV build is installed: they share the ``cv2``
    folder, so which one runs depends on the install order, and removing either breaks both.
    Returns the builds found."""
    found = installed_opencv_builds()
    if len(found) > 1:
        import logging
        logging.getLogger(__name__).warning(
            "%d OpenCV builds are installed (%s); they share one cv2 folder. Keep only the "
            "headless one, with these two commands:\n    %s", len(found), ", ".join(found),
            TWO_OPENCV_FIX.replace("\n", "\n    "))
    return found


def before_exit(callback) -> None:
    """Call ``callback()`` when the program starts to end, while its threads and thread pools
    still work: the place to stop what the SDK left running (a pipeline nobody stopped, an
    engine's release still on its way).

    An ``atexit`` function is too late for that. Python first closes every thread pool
    (``concurrent.futures`` refuses new work from then on: "cannot schedule new futures after
    interpreter shutdown") and joins the threads that are not daemons, and only then runs the
    ``atexit`` functions; a pipeline still running in between fails on its next frame. So this
    uses the interpreter's earlier hook, ``threading._register_atexit`` - the one
    ``concurrent.futures`` itself registers its pool shutdown with (CPython 3.9 and later; not
    a public name, hence the fallback to ``atexit`` where it is missing). The hooks run last
    registered first: ``concurrent.futures.thread`` is imported here so that its own is
    registered before, and runs after, every callback given to this function."""
    import atexit
    import threading
    import concurrent.futures.thread  # noqa: F401  (registers its hook before ours: see above)
    register = getattr(threading, "_register_atexit", None)
    if register is not None:
        try:
            register(callback)
            return
        except RuntimeError:        # the program is ending already
            pass
    atexit.register(callback)
