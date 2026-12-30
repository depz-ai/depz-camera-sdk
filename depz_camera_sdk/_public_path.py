# SPDX-License-Identifier: Apache-2.0
"""The public import path of every public class and function (``__module__``), as numpy does.

A public name's ``__module__`` is where a program imports it from (``depz_camera_sdk``,
``depz_camera_sdk.cameras``, ``depz_camera_sdk_inference``, ...), not the internal module that
defines it: what ``repr``, help, tracebacks of a type and pickle name is the public path, and
the client Python SDK (which has other internal modules) names the same.

Each public module calls :func:`publish` at its end with its ``__all__``. A package's top
level wins over its subpackages (``depz_camera_sdk.Pipeline``, not
``depz_camera_sdk.pipeline.Pipeline``); among subpackages the first that publishes a name
keeps it. Where a name is defined stays known (:func:`defined_in`: the API docs group by it;
:func:`at_definition`: what reads a class's source).
"""
from __future__ import annotations

import contextlib
import inspect
import sys

__all__: list = []

_DEFINED_IN: dict = {}      # id(obj) -> the module that defines it (before publish)
_KEEP: list = []            # the objects of _DEFINED_IN (their ids stay theirs)


_FIRSTLINENO: dict = {}     # id(cls) -> its __firstlineno__ (Python 3.13+), a line of the defining file


def _set_module(obj, module: str) -> None:
    """``obj.__module__ = module``. Python 3.13+ reads a class's source at ``__firstlineno__`` of
    the file of ``__module__`` (and drops the attribute when ``__module__`` is set): the line
    is kept aside and the class carries it only while it names its defining module (under
    :func:`at_definition`), so ``inspect.getsource`` of a published class is never lines of the
    public module's file (F-lead-20: the API docs need it there; elsewhere it is OSError, as on
    3.12)."""
    if not inspect.isclass(obj):
        obj.__module__ = module
        return
    first = vars(obj).get("__firstlineno__")
    if first is not None:
        _FIRSTLINENO.setdefault(id(obj), first)
    obj.__module__ = module
    if module == _DEFINED_IN.get(id(obj), module) and id(obj) in _FIRSTLINENO:
        if "__firstlineno__" not in vars(obj):
            obj.__firstlineno__ = _FIRSTLINENO[id(obj)]
    elif "__firstlineno__" in vars(obj):
        with contextlib.suppress(AttributeError, TypeError):
            delattr(obj, "__firstlineno__")


def _package_of(module: str) -> str:
    return module.split(".")[0]


def publish(module: str, namespace: dict, names) -> None:
    """Set ``__module__`` of the classes and functions ``names`` of ``namespace`` (the public
    module ``module``'s globals) to ``module``, for those its own package defines (a re-export
    of another distribution's object keeps that package's path). A package's top level (a
    module name without a dot) overrides what a subpackage set."""
    for name in names:
        obj = namespace.get(name)
        if not (inspect.isclass(obj) or inspect.isfunction(obj) or callable(obj) and hasattr(obj, "__qualname__")):
            continue
        current = getattr(obj, "__module__", None) or ""
        if _package_of(current) != _package_of(module) or getattr(obj, "__name__", None) != name:
            continue        # another package's object, or published under another name
        if id(obj) not in _DEFINED_IN:
            _DEFINED_IN[id(obj)] = current
            _KEEP.append(obj)
        elif "." in module:
            continue        # a subpackage already published it: the first keeps it
        if current == module:
            continue
        try:
            _set_module(obj, module)
        except (AttributeError, TypeError):
            pass            # a type that does not allow it (C-level): stays as it is


def defined_in(obj) -> str:
    """The module that defines ``obj`` (its ``__module__`` before :func:`publish`)."""
    return _DEFINED_IN.get(id(obj), getattr(obj, "__module__", None) or "")


def defining_module(obj):
    """The module object that defines ``obj``."""
    return sys.modules.get(defined_in(obj))


@contextlib.contextmanager
def at_definition(obj):
    """``inspect`` finds a class's source (``getsource``, ``getsourcefile``) and ``typing`` a
    class's annotations through ``sys.modules[cls.__module__]``: for as long as the ``with``
    lasts, a published class names the module that defines it (tools that read sources: the API
    docs, the contracts' export)."""
    public = getattr(obj, "__module__", None)
    home = defined_in(obj)
    swap = inspect.isclass(obj) and public is not None and bool(home) and home != public
    if swap:
        _set_module(obj, home)
    try:
        yield
    finally:
        if swap:
            _set_module(obj, public)
