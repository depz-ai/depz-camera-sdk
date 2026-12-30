# SPDX-License-Identifier: Apache-2.0
"""A native failure as the reference's :class:`~depz_camera_sdk.errors.DepzError`.

``_native``'s exception translator calls :func:`_from_native` with the C ABI's status
value, message and details (a JSON object's text). ``errors.py`` is the reference's
own module (vendored).
"""
from __future__ import annotations

import json
import re
import sys

from .errors import DepzError, ErrorCode

_BY_NUMBER: "dict[int, ErrorCode]" = {c.number: c for c in ErrorCode}


# How the native SDK names an engine pack's install (details "install", and the message).
# This distribution ships no `depz` command: its user installs the same pack as the SDK's pip
# extra (every pack of engines.json is named as its extra; depz-camera-sdk passes them
# through to the inference package).
_NATIVE_INSTALL = "depz engines install "


def _pip_route(pack: str) -> str:
    """This distribution's install route of an engine pack (the one hint source of the
    client wheels)."""
    return f"pip install 'depz-camera-sdk[{pack}]'"


# The packs whose runtime is a library the SDK loads from the engines folder, not a Python
# package (engines.json python_runtimes with a "library": RKNN2). No pip extra brings them: their
# route is install_engines([pack]), as the reference's install_command says. The inference
# package, which has the catalog, tells them (:func:`_set_engines_folder_packs`).
_ENGINES_FOLDER_PACKS: "frozenset[str]" = frozenset()


def _set_engines_folder_packs(packs) -> None:
    global _ENGINES_FOLDER_PACKS
    _ENGINES_FOLDER_PACKS = frozenset(packs)


def _install_route(pack: str) -> str:
    """How a user of this distribution installs an engine pack: ``install_engines([pack])``
    (``depz_camera_sdk_inference``) for a pack loaded from the engines folder, else its pip
    extra (the reference's ``install_command``)."""
    if pack in _ENGINES_FOLDER_PACKS:
        return f"install_engines([{pack!r}])"
    return _pip_route(pack)


def _python_install_route(message: str, details: dict) -> str:
    """The native install command renamed to this package's: the pack the native SDK chose,
    as its pip extra or its ``install_engines`` call (:func:`_install_route`), in details
    "install" and in the message (the reference's words: contracts/sdk/porting.md, "No engine
    installed names the fix")."""
    native = details.get("install")
    pack = native[len(_NATIVE_INSTALL):] if isinstance(native, str) and native.startswith(_NATIVE_INSTALL) else ""
    if not pack or any(c.isspace() for c in pack):
        # no one pack in details (e.g. "engine pack not installed: depz engines install cuda12-bundled"
        # from the loader): the install named in the message itself, the same way as a reason
        return engine_reason_text(message, sys.version_info[:2])
    details["install"] = _install_route(pack)
    # and any other pack the message names (the default pick's reasons of each engine: "install
    # the tensorrt12 pack (depz engines install tensorrt12)" beside its own install hint)
    return _cuda13_note(python_install_text(message.replace(native, details["install"])), sys.version_info[:2])


_NATIVE_INSTALL_IN_TEXT = re.compile(r"(?<!`)depz engines install ([A-Za-z0-9](?:[A-Za-z0-9_.-]*[A-Za-z0-9])?)(?![A-Za-z0-9_-])")


def python_install_text(text: str) -> str:
    """``text`` (an engine's unavailable reason) with every native pack install named the
    Python way (:func:`_install_route`: ``depz engines install cpu`` -> ``pip install
    'depz-camera-sdk[cpu]'``, a pack from the engines folder ``install_engines([...])``): this
    distribution ships no ``depz`` command. ``depz engines install --from <archive>`` (an
    offline install of the native SDK) is left as it is."""
    return _NATIVE_INSTALL_IN_TEXT.sub(lambda m: _install_route(m.group(1)), text) if text else text


#: Python 3.10: the cuda13 extras install nothing there (no ONNX Runtime of CUDA 13 for 3.10).
CUDA13_NEEDS_PY311 = "on Python 3.10 only the cuda12 extras install an ONNX Runtime; the cuda13 ones need 3.11+"


def engine_reason_text(text: str, python: "tuple[int, int]") -> str:
    """An engine's unavailable reason for this distribution: the pip route
    (:func:`python_install_text`) and, on Python 3.10 where a CUDA pack is named, that the
    cuda13 extras do not install there (a ``[cuda13]`` install leaves no ONNX Runtime at all)."""
    return _cuda13_note(python_install_text(text), python)


def _cuda13_note(text: str, python: "tuple[int, int]") -> str:
    """``text`` with the cuda13 note on Python 3.10 when it names a CUDA pack's pip route."""
    if text and python < (3, 11) and "depz-camera-sdk[cuda" in text:
        return f"{text} ({CUDA13_NEEDS_PY311})"
    return text


def _from_native(number: int, message: str, details: str) -> DepzError:
    """The :class:`DepzError` of a native failure: its status value, message and details
    (an unknown value: ``internal`` with the value in ``details["status"]``). An engine pack
    to install is named the Python way (:func:`_python_install_route`)."""
    code = _BY_NUMBER.get(number, ErrorCode.INTERNAL)
    try:
        parsed = json.loads(details) if details else {}
    except ValueError:
        parsed = {"details": details}
    if not isinstance(parsed, dict):
        parsed = {"details": parsed}
    if number not in _BY_NUMBER:
        parsed.setdefault("status", number)
    message = _python_install_route(message, parsed)
    refused = parsed.get("refused")
    if isinstance(refused, dict):
        # the default pick's reason of each engine, named the Python way as the message is
        parsed["refused"] = {k: engine_reason_text(v, sys.version_info[:2]) if isinstance(v, str) else v
                             for k, v in refused.items()}
    return DepzError(code, message, parsed)
