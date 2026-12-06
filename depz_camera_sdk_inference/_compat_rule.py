"""Which ``contracts/models/compat.json`` entry decides a model on an
engine: the one rule, shared by the SDK (:mod:`.model_base`) and the
Rockchip build tool (``tools/model_export/convert_rknn.py``, which loads
this file by its path: it imports nothing else of the SDK).

No imports, no I/O: the entries are passed in.
"""

__all__ = ["engine_matches", "compat_entry", "precision_on_gpu"]


def engine_matches(pattern: str, engine_slug: str) -> bool:
    """An entry's ``engine`` names the slug or the start of one:
    ``tensorrt`` matches ``tensorrt-fp16``, ``openvino-NPU`` matches
    ``openvino-NPU.0``, ``rknn`` matches ``rknn-npu``."""
    if pattern == engine_slug:
        return True
    head = engine_slug.split(".", 1)[0]
    return head == pattern or engine_slug.startswith(pattern + "-")


def compat_entry(entries, family, engine_slug, variant=None):
    """The entry of ``entries`` that decides ``family`` (/ ``variant``) on
    ``engine_slug``: the most specific of ``family/variant``, ``family``,
    ``*`` (the first of equal ones); None when no entry speaks of this
    engine. A ``never`` entry with a ``precision`` refuses only that
    precision and is skipped (informational: the engines run the
    precision of the ``offered`` entry)."""
    if not engine_slug:
        return None
    best, rank = None, -1
    for e in entries:
        if not engine_matches(e["engine"], engine_slug):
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
