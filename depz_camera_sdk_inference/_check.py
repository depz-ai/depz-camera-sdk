# SPDX-License-Identifier: Apache-2.0
"""The self-check (``depz_check``): what is installed for the SDK on this computer, what is missing and
what repairs it."""
from __future__ import annotations

import json
import sys
from typing import Optional

from depz_camera_sdk._native_errors import engine_reason_text

from . import _calls, _native

__all__ = ["check"]


def check(expect_engine: "Optional[str]" = None, camera_scan: bool = True) -> dict:
    """Look at this computer and say what works, what does not and the one command that repairs it.
    What the command ``depz-camera check --json`` prints, as a dict (schema ``depz.check/1``), an engine
    pack named as the ``pip install`` that brings it::

        report = check()
        for c in report["checks"]:
            if c["status"] in ("warn", "fail"):
                print(c["message"], "->", c.get("fix", ""))

    ``report["ok"]`` is False when a check failed: the SDK cannot do its work here until that is
    repaired. ``checks``: each with ``id``, ``status`` (``"ok"``, ``"info"``, ``"warn"``, ``"fail"``),
    ``message``, and where there is one ``fix`` and ``code``; beside them ``versions``, ``host``,
    ``device``, ``engines``, ``cameras`` and ``model_cache``. The home folder is written ``~``.

    ``expect_engine``: the engine this installation is for (``"tensorrt"``, ``"cuda"``, ``"rknn"``,
    ``"cpu"``, ...; an unknown one is ``DepzError`` ``invalid_argument``): not there is a failure; None: the
    board's own, else any. ``camera_scan=False`` lists the attached cameras without asking what they are.

    Writes nothing, uses no network, opens no camera's stream. Blocks a few seconds; other
    threads run meanwhile."""
    report = json.loads(_native.check(_calls.context(), expect_engine, camera_scan))
    python = sys.version_info[:2]
    for c in report["checks"]:
        c["message"] = engine_reason_text(c["message"], python)
    unavailable = report["engines"]["unavailable"]
    unavailable.update({slug: reason and engine_reason_text(reason, python) for slug, reason in unavailable.items()})
    return report
