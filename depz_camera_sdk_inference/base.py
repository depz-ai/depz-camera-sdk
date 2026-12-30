# SPDX-License-Identifier: Apache-2.0
"""The model base class of the inference package: :class:`InferenceBase`, and the client's
model of the catalog: a model loaded by the native library (``depz_inference``), which
:func:`~depz_camera_sdk_inference.build_inference` returns.

A model, for this package, is an input, an output, an engine and a file
(``contracts/models.json``). A program's own models subclass :class:`InferenceBase` and
register with :func:`~depz_camera_sdk_inference.register_inference`; the native library runs
them through :meth:`InferenceBase._depz_native_inference` (``depz_inference_create_custom``).
"""
from __future__ import annotations

__all__ = ["InferenceBase"]

from abc import ABC, abstractmethod
from typing import Any, ClassVar, Optional

import numpy as np

from depz_camera_sdk._controls import ControlOwner
from depz_camera_sdk.errors import DepzError, ErrorCode

from .engines import EventFuture, InferenceFuture, RunningEngineInfo


class InferenceBase(ABC, ControlOwner):
    """A model as the inference package sees it: its catalog facts (the
    class), and an instance that takes input images and returns the engine's
    raw output.

    Lifecycle (driven by the stage that runs it):
      - construction: cheap. No model load, no matcher allocation.
      - :meth:`warmup`: heavy compile / allocation, once, on the pipeline's
        start.
      - per frame: :meth:`submit` with the input images, an
        :class:`~depz_camera_sdk_inference.engines.InferenceFuture` back.
      - :meth:`shutdown`: release native resources. Idempotent.

    Controls are declared as class attributes (``ControlOwner``: the
    descriptors of ``depz_camera_sdk``).

    Concrete classes register via ``@register_inference("slug")`` — the
    decorator sets :data:`SLUG` and adds the class to the registry. The class
    declares its facts (:attr:`LABEL`, :attr:`NEURAL`, :attr:`MONO`); its
    variants are the catalog's (``contracts/models.json``), so a program can
    list it without instantiating."""

    SLUG: ClassVar[str] = ""
    LABEL: ClassVar[str] = ""
    NEURAL: ClassVar[bool] = True
    MONO: ClassVar[bool] = False
    INPUT_SIZE: ClassVar["tuple[int, int] | None"] = None
    OUTPUT_NAME: ClassVar["str | None"] = None

    # ── Catalog (classmethods) ───────────────────────────────────────
    @classmethod
    def variants(cls) -> "tuple":
        """Catalog of every supported variant (:class:`InferenceVariant`),
        each bound to this inference's :data:`SLUG` (the cache layout, the
        download flow and :func:`build_inference` need that back-pointer).
        Pure — no I/O, cheap to recompute.

        Do not override: declare the variants in :meth:`_variants`."""
        import dataclasses
        slug = cls.SLUG
        return tuple(
            v if v._inference_slug == slug else dataclasses.replace(v, _inference_slug=slug)
            for v in cls._variants())

    @classmethod
    def _variants(cls) -> "tuple":
        """The variants this inference offers, in display order: the catalog's for a family it
        lists. A program's own model outside the catalog overrides this."""
        from .catalog import variants
        return variants(cls.SLUG)

    @classmethod
    def get_variant(cls, slug: str):
        """Look up a single variant by slug. Convenience over
        ``next(v for v in cls.variants() if v.slug == slug)``. An
        unknown slug raises ``DepzError`` with the code ``not_found``
        (the known variant slugs in its details)."""
        for v in cls.variants():
            if v.slug == slug:
                return v
        raise DepzError(
            ErrorCode.NOT_FOUND,
            f"unknown variant {slug!r} in inference {cls.SLUG!r}; "
            f"available: {tuple(v.slug for v in cls.variants())}",
            {"model": cls.SLUG, "variant": slug,
             "available": [v.slug for v in cls.variants()]})

    # ── What a stage reads ───────────────────────────────────────────
    @property
    @abstractmethod
    def input_size(self) -> "tuple[int, int]":
        """``(H, W)`` of the model's input: a network's compiled input
        size; a classical matcher's, what it was constructed with."""

    @property
    def label(self) -> str:
        """Human-readable label for UI / logs (e.g. ``"lightstereo on
        openvino-CPU"``)."""
        return self.SLUG

    @property
    def parallel_runs(self) -> int:
        """How many submitted inputs the model computes at the same time:
        1, or its engine's (a Rockchip NPU with several cores runs one per
        core). A stage reports it in its ``info()`` and a pipeline keeps one
        more frame than this in flight by default."""
        return 1

    def engine_info(self) -> "Optional[RunningEngineInfo]":
        """The engine the model runs on, as it really runs
        (:class:`~depz_camera_sdk_inference.RunningEngineInfo`: the precision a
        TensorRT plan computes in, its layers kept in FP32, its optimization
        level); None for a model without an engine (a classical matcher)."""
        return None

    def control_set(self, name: str, value: Any) -> Any:
        """Apply one control update: look up descriptor, coerce + clamp by
        ``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
        onto ``_control_<name>``. Returns the value actually stored.

        Subclasses override to add side effects (e.g. SGBM rebuilds
        its matcher when controls change) — call ``super().control_set(...)``
        for the coerce/store, then act on the new value."""
        lock = self.__dict__.get("_depz_controls_lock")      # a model the library runs has it
        if lock is None:
            return super().control_set(name, value)
        with lock:
            return super().control_set(name, value)

    # ── Hot path ──────────────────────────────────────────────────────
    @abstractmethod
    def submit(self, *images) -> InferenceFuture:
        """Submit one inference on the input images (BGR uint8 ``H×W×3``,
        :attr:`input_size`). Synchronous models wrap the result in a
        completed :class:`~depz_camera_sdk_inference.engines.EventFuture`
        so the caller's polling is uniform."""

    # ── Lifecycle ─────────────────────────────────────────────────────
    def warmup(self) -> None:
        """Pre-compile / pre-allocate. Default no-op (classical
        models usually have nothing to warm); networks compile their
        engine here."""

    def abort(self) -> None:
        """Abort the in-flight inference NOW (stop/cancel path).
        Default no-op — classical models run synchronously; networks
        delegate to the engine (see
        :class:`~depz_camera_sdk_inference.engines.base.AbortedInference`)."""

    def shutdown(self, abandon: bool = False) -> None:
        """Release native resources. Default no-op; override only when
        a model holds GPU/NPU contexts. ``abandon=True`` (stop path)
        must not block on in-flight work."""

    # ── The native library's view ─────────────────────────────────────
    def _depz_native_inference(self):
        """The native model (``depz_camera_sdk_inference._native.Inference``) that runs this
        one: a program's own model is adapted once (``depz_inference_create_custom``, W6's
        ``_extensions.native_inference``); what the depth stage and the pipeline take."""
        native = self.__dict__.get("_native_inference")
        if native is None:
            from ._extensions import native_inference
            native = self.__dict__["_native_inference"] = native_inference(self)
        return native


# The reference's classical matchers' labels (SgbmInference.label, StereoBMInference.label:
# "<name> (<h>x<w>)"), by the catalog's slug.
_CLASSICAL_LABELS = {"sgbm": "SGBM", "stereo-bm": "StereoBM"}


class _NativeInference(InferenceBase):
    """A model of the catalog loaded by the native library (``depz_inference_create``): what
    :func:`~depz_camera_sdk_inference.build_inference` returns. Its facts are the instance's
    (the catalog's record and ``depz_inference_info``), read as the reference's class
    attributes are."""

    def __init__(self, native, model) -> None:
        info = native.info()
        self._native_inference = native
        self.SLUG = info["model"]
        self.LABEL = model.label
        self.NEURAL = model.neural
        self.MONO = info["mono"]
        self.OUTPUTS_DEPTH = info["outputs_depth"]
        self.MAX_DISPARITY_PX = model.max_disparity_px
        self.DISPARITY_OFFSET_VERIFIED = model.disparity_offset_verified
        self.INPUT_SIZE = info["input_size"]
        self._variant = info["variant"]
        self._engine = info["engine"]
        self._closed = False
        self._engine_info_at_close = None

    def _depz_native_inference(self):
        return self._native_inference

    @property
    def input_size(self) -> "Optional[tuple[int, int]]":
        return self.INPUT_SIZE

    @property
    def label(self) -> str:
        # the reference's: a classical matcher's "SGBM (360x640)" (its class's name and size),
        # a network's "<slug> on <engine>"
        name = _CLASSICAL_LABELS.get(self.SLUG)
        if name is not None and self.INPUT_SIZE:
            return f"{name} ({int(self.INPUT_SIZE[0])}x{int(self.INPUT_SIZE[1])})"
        if self._engine is None:
            return self.LABEL or self.SLUG
        return f"{self.SLUG} on {self._engine}"

    @property
    def max_disparity_px(self) -> "Optional[float]":
        return self.MAX_DISPARITY_PX

    @property
    def disparity_offset_verified(self) -> bool:
        return self.DISPARITY_OFFSET_VERIFIED

    @property
    def parallel_runs(self) -> int:
        info = self.engine_info()
        return max(1, info.max_concurrent_runs) if info is not None else 1

    def engine_info(self) -> "Optional[RunningEngineInfo]":
        if self._closed:                 # what it ran on, read before the release
            return self._engine_info_at_close
        d = self._native_inference.engine_info()
        return None if d is None else RunningEngineInfo(**d)

    def submit(self, *images) -> InferenceFuture:
        """One run (``depz_inference_infer``): the left image and, for a stereo model, the
        right one; the future holds the model's output (disparity in input pixels, or depth in
        metres when :attr:`OUTPUTS_DEPTH`)."""
        future = EventFuture()
        try:
            left = np.ascontiguousarray(images[0], dtype=np.uint8)
            right = None if self.MONO or len(images) < 2 or images[1] is None else \
                np.ascontiguousarray(images[1], dtype=np.uint8)
            future.set_result(self._native_inference.infer(left, right))
        except BaseException as e:   # the future carries it, as an engine's would
            future.set_error(e)
        return future

    def warmup(self) -> None:
        self._native_inference.warmup()

    def set_intrinsics(self, fx: float, fy: float, cx: float, cy: float) -> None:
        """The input's intrinsics in px: the models that use them keep them (Metric3D)."""
        self._native_inference.set_intrinsics(fx, fy, cx, cy)

    def shutdown(self, abandon: bool = False) -> None:
        """Release the native model (the reference's: its engine's resources freed; a stopped
        pipeline shuts its stages' models down). Its runs and engine end once no pipeline or
        stage holds it either; using it afterwards is ``DepzError`` ``invalid_state``."""
        if self._closed:
            return
        try:
            self._engine_info_at_close = self.engine_info()
        except Exception:                # noqa: BLE001 - a model that cannot say keeps None
            self._engine_info_at_close = None
        self._closed = True
        self._native_inference.close()

    def __repr__(self) -> str:
        return f"<{self.SLUG} {self._variant} on {self._engine or 'no engine'}>"
