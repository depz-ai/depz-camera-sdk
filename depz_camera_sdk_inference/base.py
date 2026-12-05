"""The model base class of the inference package: :class:`InferenceBase`.

A model, for this package, is an input, an output, an engine and a file
(``contracts/models.json``): it knows nothing of what the output means. The
depth package's bases (``depz_camera_sdk_depth.DepthInferenceBase`` and the
neural / classical ones below it) and a program's own models subclass it and
register with :func:`~depz_camera_sdk_inference.register_inference`; the
registry, the catalog and :func:`~depz_camera_sdk_inference.build_inference`
read only what is declared here.
"""

__all__ = ["InferenceBase"]


import dataclasses
from abc import ABC, abstractmethod
from typing import ClassVar, Optional

from depz_camera_sdk._controls import ControlOwner
from depz_camera_sdk.errors import DepzError, ErrorCode

from .engines import InferenceFuture, RunningEngineInfo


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

    SLUG: ClassVar[str] = ""        # set by @register_inference decorator
    LABEL: ClassVar[str] = ""       # human-facing display name

    # Whether variants need a downloaded model file and an engine. False for
    # purely classical models (a block matcher): those construct directly
    # with the input size, no file and no engine. build_inference reads it.
    NEURAL: ClassVar[bool] = True

    # The model takes one image (one eye of a stereo camera, the only kind a
    # one-eyed source runs); False: two (a stereo pair).
    MONO: ClassVar[bool] = False

    # The engine binding of a network (build_inference passes them to the
    # engine): ``(H, W)`` to reshape a dynamic-shape export to before it is
    # compiled (None: the file's own shape), and the name of the output to
    # read of a multi-output export (None: the first).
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
        slug = cls.SLUG
        return tuple(
            v if v._inference_slug == slug
            else dataclasses.replace(v, _inference_slug=slug)
            for v in cls._variants())

    @classmethod
    def _variants(cls) -> "tuple":
        """The variants this inference offers, in display order (the
        first one is what "first variant" fallbacks pick): the catalog's
        (``contracts/models.json``, :mod:`.catalog`) for a family it
        lists. A program's own model outside the catalog overrides this;
        build each :class:`InferenceVariant` without an inference slug —
        :meth:`variants` binds it."""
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
    def input_size(self) -> tuple[int, int]:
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
