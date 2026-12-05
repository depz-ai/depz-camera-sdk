"""Inference variants: one concrete configuration of an inference
(:class:`InferenceVariant`) and the common one-ONNX-file catalog entry
(:func:`onnx_variant`).

Re-exported by :mod:`.base` for code that imports from there."""

from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Callable, Optional

from .model_file import ModelFile
from depz_camera_sdk.errors import DepzError, ErrorCode

__all__ = ["InferenceVariant", "onnx_variant"]


@dataclass(frozen=True, slots=True)
class InferenceVariant:
    """One concrete configuration of an inference.

    ``slug`` is the second identifier in the (inference, variant)
    pair — stable, URL-safe, unique within the inference's catalog.
    ``label`` is the human-facing string the UI shows in the dropdown.

    ``files_to_download`` lists every file the variant needs on disk.
    Empty tuple = nothing to fetch (classical algorithms — SGBM,
    StereoBM). For neural variants the **first** entry
    is the entry point the engine loads.

    ``input_size`` is the ``(H, W)`` canvas the variant runs at — the
    model's fixed input size for neural variants, the chosen working
    size for classical ones. ``None`` when a variant does not pin one.

    ``inference_kwargs`` are forwarded verbatim to the inference's
    constructor by :func:`build_inference`
    (``cls(engine=..., **variant.inference_kwargs)``). Use this for
    per-variant ctor args — SGBM/StereoBM ``canvas_size``,
    etc.

    ``configurations`` is opaque to the framework — free-form metadata
    for consumers; the catalog stores the viewer's model-picker facts
    under ``"selector_meta"``. Not passed to the constructor or the
    engine.

    ``inference_slug`` is bound by :meth:`InferenceBase.variants`
    when the inference enumerates its catalog — concrete classes don't
    pass it when constructing the dataclass."""

    slug: str
    label: str
    files_to_download: tuple[ModelFile, ...] = ()
    input_size: Optional[tuple[int, int]] = None
    inference_kwargs: dict[str, Any] = field(default_factory=dict)
    configurations: dict[str, Any] = field(default_factory=dict)
    _inference_slug: str = ""

    @property
    def inference_slug(self) -> str:
        """Inference identifier (e.g. ``"lightstereo"``). Raises
        ``DepzError`` ``invalid_argument`` when read on a variant whose registry binding
        hasn't happened (``_inference_slug`` is empty)."""
        if not self._inference_slug:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"variant {self.slug!r} has no inference_slug bound — "
                "pass a variant returned by Inference.variants() / "
                "Inference.get_variant(), not one constructed in "
                "isolation")
        return self._inference_slug

    @property
    def cache_dir(self) -> Path:
        """Deterministic cache directory for this variant. Read-only
        path computation — does NOT create the directory. Layout:
        ``<cache_root>/<inference_slug>/<slug>/``."""
        from .registry import cache_root
        return cache_root() / self.inference_slug / self.slug

    @property
    def inference(self) -> "type":
        """The inference class this variant belongs to — looked up
        via :func:`get_inference` from :attr:`inference_slug`."""
        from .registry import get_inference
        return get_inference(self.inference_slug)

    @property
    def is_cached(self) -> bool:
        """True iff every file in :attr:`files_to_download` passes
        :meth:`ModelFile.is_cached` (present, size consistent). Cheap:
        ``stat()`` calls and small sidecar reads only."""
        cache_dir = self.cache_dir
        return all(f.is_cached(cache_dir / f.filename)
                   for f in self.files_to_download)

    def resolve_files(
            self, *,
            download_progress_cb: "Optional[Callable[[int, int], None]]" = None,
    ) -> list[Path]:
        """Ensure the variant's cache directory is populated, then
        return absolute paths of every file in
        :attr:`files_to_download` (entry-point first).

        Silent by default. ``download_progress_cb(done_bytes,
        total_bytes)`` is called while a file is being transferred
        (never on a cache hit); pass :func:`stderr_progress` for a
        ready-made console progress line."""
        cache_dir = self.cache_dir
        cache_dir.mkdir(parents=True, exist_ok=True)
        for f in self.files_to_download:
            f.resolve(cache_dir / f.filename, download_progress_cb)
        return [cache_dir / f.filename for f in self.files_to_download]


def onnx_variant(*, slug: str, label: str, input_size: tuple[int, int],
                 model_slug: str, selector_meta: dict,
                 archive_member: Optional[str] = None,
                 sha256: Optional[str] = None,
                 size_bytes: Optional[int] = None) -> InferenceVariant:
    """The common catalog entry: one ONNX file, stored as ``model.onnx``
    in the variant's cache directory, running at a fixed ``input_size``
    ``(H, W)``. ``model_slug`` is the model-registry identifier of the
    download (see :class:`ModelFile`); ``archive_member`` names the
    ``.onnx`` inside it when the download is a zip. ``selector_meta``
    lands in ``configurations["selector_meta"]``.

    A slug of ``contracts/models/catalog.json`` takes its SHA-256, size
    and ZIP member from there (the one place they are written); the
    arguments are for a model outside the catalog."""
    from .model_base import _SOURCES
    src = _SOURCES.get(model_slug)
    if src is not None:
        sha256 = sha256 or src.get("sha256")
        size_bytes = size_bytes or src.get("size_bytes")
        archive_member = archive_member or src.get("archive_member")
    return InferenceVariant(
        slug=slug,
        label=label,
        input_size=(int(input_size[0]), int(input_size[1])),
        files_to_download=(
            ModelFile(slug=model_slug, filename="model.onnx",
                      archive_member=archive_member,
                      sha256=sha256, size_bytes=size_bytes),
        ),
        configurations={"selector_meta": selector_meta},
    )
