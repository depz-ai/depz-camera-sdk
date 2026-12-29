"""Which ``contracts/models/compat.json`` entry decides a model on an
engine: the one rule, shared by the SDK (:mod:`.model_base`) and the
Rockchip build tool (``tools/model_export/convert_rknn.py``, which loads
this file by its path: it imports nothing else of the SDK).

No imports, no I/O: the entries are passed in.
"""

__all__ = ["engine_matches", "runtime_applies", "runtime_asked", "compat_entry", "precision_on_gpu"]


def engine_matches(pattern: str, engine_slug: str) -> bool:
    """An entry's ``engine`` names the slug or the start of one:
    ``tensorrt`` matches ``tensorrt-fp16``, ``openvino-NPU`` matches
    ``openvino-NPU.0``, ``rknn`` matches ``rknn-npu``. Only a bare kind is a
    start: ``onnx-coreml`` is not ``onnx-coreml-npu``."""
    if pattern == engine_slug:
        return True
    head = engine_slug.split(".", 1)[0]
    return head == pattern or ("-" not in pattern and engine_slug.startswith(pattern + "-"))


def _version_numbers(text):
    """The leading numbers of a version (``"1.26.0.dev1"`` -> ``(1, 26, 0)``), ``()`` for none."""
    numbers = []
    for part in str(text or "").split("."):
        digits = ""
        for ch in part:
            if not ch.isdigit():
                break
            digits += ch
        if not digits:
            break
        numbers.append(int(digits))
        if len(digits) != len(part):
            break
    return tuple(numbers)


def runtime_applies(entry, runtime_version):
    """An entry with ``runtime_below`` speaks only of an engine whose runtime is older than
    that version (ONNX Runtime 1.26 puts two LightStereo nodes on the CPU, 1.32 does not):
    True when ``runtime_version`` (the runtime of the engine asked, as ``describe_engines``
    reads it) is known and below it; an unknown version (None, ``""``, no leading number) is
    not below it, as engines.json ``engine_runtime_min`` refuses no unknown version. An entry
    without ``runtime_below`` always applies."""
    below = entry.get("runtime_below")
    if not below:
        return True
    v = _version_numbers(runtime_version)
    if not v:
        return False
    limit = _version_numbers(below)
    n = max(len(v), len(limit))
    return v + (0,) * (n - len(v)) < limit + (0,) * (n - len(limit))


def runtime_asked(entries, family, engine_slug, variant=None):
    """Whether the engine's runtime version can change the entry that decides ``family``
    (/ ``variant``) on ``engine_slug``: an entry with ``runtime_below`` speaks of that engine
    and of that family. Reading the version looks at the installed engines, so it is read
    only then."""
    names = {family, "*"} if variant is None else {family, "*", f"{family}/{variant}"}
    return any(e.get("runtime_below") and e["family"] in names and engine_matches(e["engine"], engine_slug)
               for e in entries)


def compat_entry(entries, family, engine_slug, variant=None, runtime_version=None):
    """The entry of ``entries`` that decides ``family`` (/ ``variant``) on
    ``engine_slug``: the most specific of ``family/variant``, ``family``,
    ``*`` (the first of equal ones); None when no entry speaks of this
    engine. A ``never`` entry with a ``precision`` refuses only that
    precision and is skipped (informational: the engines run the
    precision of the ``offered`` entry). An entry with ``runtime_below``
    is skipped unless ``runtime_version`` (the engine's runtime) is below
    it (:func:`runtime_applies`)."""
    if not engine_slug:
        return None
    best, rank = None, -1
    for e in entries:
        if not engine_matches(e["engine"], engine_slug):
            continue
        if not runtime_applies(e, runtime_version):
            continue
        if e.get("status") == "never" and "precision" in e:
            continue
        fam = e["family"]
        if variant is not None and fam == f"{family}/{variant}":
            r = 2
        elif fam == family:
            r = 1
        elif fam == "*":
            r = 0
        else:
            continue
        if r > rank:
            best, rank = e, r
    return best


def precision_on_gpu(entry, gpu_arch):
    """The precision ``entry`` (an ``offered`` one) is verified in on a GPU
    of ``gpu_arch`` (``"sm_86"``; ``""``: not known): its ``precision``
    where it has no ``verified_on`` or one of its records names the arch,
    else its ``precision_elsewhere``. None for no entry."""
    if entry is None:
        return None
    on = entry.get("verified_on")
    if not on or any(r["arch"] == gpu_arch for r in on):
        return entry.get("precision")
    return entry["precision_elsewhere"]
