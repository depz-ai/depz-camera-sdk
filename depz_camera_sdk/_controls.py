# SPDX-License-Identifier: Apache-2.0
"""The one control record + ``ControlOwner`` mixin.

Used by every class that exposes a list of self-describing runtime
parameters: :class:`~depz_camera_sdk_depth.filters.Filter`,
:class:`~depz_camera_sdk_depth.DepthInferenceBase`,
:class:`~depz_camera_sdk.calibration.base.Calibration`,
:class:`~depz_camera_sdk.pipeline.pipeline.Pipeline`, and the
camera's own controls (exposure, gain, ...: :attr:`CameraInfo.controls`,
:meth:`Pipeline.list_camera_controls`).

A :class:`Control` is the self-description of one parameter: what its value
is (:attr:`Control.type`: ``"int"``, ``"float"``, ``"bool"`` or ``"enum"``),
its range or members, its default and - in a snapshot - its current value.
How a program shows it (a slider, a list, a switch) follows from the type;
the SDK says nothing about widgets. The typed subclasses :class:`IntControl`
/ :class:`FloatControl` / :class:`BoolControl` / :class:`StrControl`
additionally act as read-only *descriptors* (via :class:`_ControlDescriptor`)
— a host declares each control as a class attribute::

    class SomeFilter(Filter):
        enabled  = BoolControl(default=False, label="Enable")
        strength = FloatControl(default=0.5, min=0.0, max=1.0, step=0.05)

From that single declaration:
  - the attribute name (``strength``) becomes the control's ``name``;
  - ``obj.strength`` reads the current value, typed (``float`` here) —
    the IDE / type-checker resolve it because the descriptor's
    ``__get__`` is typed per subclass;
  - ``obj.strength = x`` raises — writes go through :meth:`ControlOwner.control_set`;
  - :meth:`ControlOwner._seed_control_defaults` populates it from ``default``.

An integer menu is an ``IntControl(type="enum", enum_values=...)``; a
:class:`StrControl` is always a menu of strings (``type="enum"``)."""

import logging
import math
from dataclasses import asdict, dataclass
from typing import Any, ClassVar, Optional

from .errors import DepzError, ErrorCode


def _round_to_int(control: "Control | None", x: float) -> int:
    """``round(x)`` to an int with the codes of the vectors: NaN is the caller's
    (``invalid_argument``), an infinity left by an open bound ``internal``."""
    name = control.name if control is not None else "?"
    if math.isnan(x):
        raise DepzError(ErrorCode.INVALID_ARGUMENT, f"control {name}: cannot convert float NaN to integer",
                        {"control": name})
    if math.isinf(x):
        raise DepzError(ErrorCode.INTERNAL, f"control {name}: cannot convert float infinity to integer",
                        {"control": name})
    return int(round(x))

_LOGGER = logging.getLogger("depz_camera_sdk._controls")

# Tolerance for "did coercion materially change the value?" checks.
# Float step-snapping (e.g. 0.05 grids) and int rounding accumulate
# tiny representation error; a difference within this tolerance is
# noise, not a real clamp/snap/round, and must not trigger a warning.
_COERCE_EPS_REL = 1e-9
_COERCE_EPS_ABS = 1e-12


def _coerce_changed(before: float, after: float) -> bool:
    """True iff ``after`` differs from ``before`` by more than float
    representation noise — i.e. coercion really moved the value."""
    return not math.isclose(before, after,
                            rel_tol=_COERCE_EPS_REL, abs_tol=_COERCE_EPS_ABS)


CONTROL_TYPES: tuple[str, ...] = ("int", "float", "bool", "enum")
"""The values of :attr:`Control.type` (``contracts/controls.json``)."""


@dataclass(frozen=True)
class Control:
    """One control — pure data (fields + validation + :meth:`to_dict`).

    The same record describes a parameter of a filter, a model, the
    calibration or the pipeline, and a control of the camera. Declared on
    a host through the typed subclasses (:class:`IntControl` etc.), which
    add read-only descriptor behaviour; a camera's controls are plain
    ``Control`` rows (:attr:`CameraInfo.controls`)."""

    type: str
    """What the value is: ``"int"``, ``"float"``, ``"bool"`` or ``"enum"``
    (one of :attr:`enum_values`, whose values are all numbers or all
    strings)."""

    default: Any = None
    """Factory default. Used by 'Reset' and to seed the backing
    attribute (:meth:`ControlOwner._seed_control_defaults`)."""

    label: str = ""
    """A short English name of the control (data: a default caption, a
    log line); empty → use ``name``."""

    min: float | None = None
    """Inclusive lower bound (``int`` / ``float``)."""

    max: float | None = None
    """Inclusive upper bound (``int`` / ``float``)."""

    step: float | None = None
    """Grid of an ``int`` / ``float`` value. Discrete-grid controls (e.g.
    block_size must be odd) declare ``step`` + ``min``/``max``; the
    coercion enforces grid alignment."""

    enum_values: "tuple[tuple[int | float | str, str], ...]" = ()
    """``((value, label), ...)`` for ``type="enum"`` only: each member's
    value (all numbers or all strings) and its short label."""

    unit: str = ""
    """Unit suffix (``"px"``, ``"%"``, ``"m"``, ``"100us"``); empty when unitless."""

    name: str = ""
    """Control id within its owner. Filled automatically from the class
    attribute name when used as a control descriptor (see
    :class:`_ControlDescriptor`); passed explicitly when constructed as
    plain data (a camera's controls)."""

    value: Any = None
    """The current value in a snapshot (a camera's control as the camera
    reads it back, a number: :meth:`Pipeline.list_camera_controls`);
    ``None`` on a declaration and when it could not be read. A host's own
    controls are read with :meth:`ControlOwner.control_get`."""

    writable: bool = True
    """``False`` for a read-only control (rare)."""

    auto_companion: Optional[str] = None
    """The name of the automatic switch that makes this control read-only
    while it is on (``exposure.auto_companion == "auto_exposure"``); set on
    the gated control, not on the switch. ``None`` for an ungated control.
    ``reset_camera_controls`` turns such switches off first."""

    updatable_by_auto: bool = True
    """With :attr:`auto_companion` only: ``True`` when the value reads back
    live while the automatic switch is on (``exposure``, ``gain``);
    ``False`` when the read-back is then a stale value
    (``white_balance``)."""

    # ── Validation ────────────────────────────────────────────────────

    def __post_init__(self) -> None:
        # Data use (camera controls) passes ``name`` explicitly → validate
        # now. Descriptor use leaves ``name`` empty until __set_name__
        # records it; ControlOwner.__init_subclass__ then validates.
        if self.name:
            self._validate()

    def _validate(self) -> None:
        """Fail-fast validation of this static declaration — unknown
        ``type``, an enum without members, a ``default`` outside its own
        range. Raises at import, not on the first ``control_set`` in
        production. Each failure is ``DepzError`` ``invalid_argument``."""
        if self.type not in CONTROL_TYPES:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"control {self.name!r}: type must be one of "
                f"{list(CONTROL_TYPES)}, got {self.type!r}")
        if self.type == "enum":
            self._validate_enum()
        elif self.enum_values:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"control {self.name!r}: enum_values is only valid for "
                f"type='enum', not type={self.type!r}")
        if self.type in ("int", "float"):
            self._validate_number()

    def _validate_enum(self) -> None:
        """``type="enum"``: members must be non-empty, all strings or all
        numbers, and the ``default`` (if set) must be one of them."""
        if not self.enum_values:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"control {self.name!r}: type='enum' requires a non-empty "
                f"enum_values")
        members = [v for v, _ in self.enum_values]
        if all(isinstance(v, str) for v in members):
            allowed: set = set(members)
            probe = self.default
        elif any(isinstance(v, str) for v in members):
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"control {self.name!r}: enum members must be all strings or "
                f"all numbers; got {members}")
        else:
            try:
                allowed = {float(v) for v in members}
            except (TypeError, ValueError):
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                    f"control {self.name!r}: numeric enum has non-numeric "
                    f"members in {members}")
            probe = None if self.default is None else float(self.default)
        if probe is not None and probe not in allowed:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"control {self.name!r}: default {self.default!r} is not "
                f"one of the enum values {sorted(allowed)}")

    def _validate_number(self) -> None:
        """``type`` int / float: ``min``/``max``/``step`` must be sane and
        ``default`` (if set) must fall inside ``[min, max]``."""
        if (self.min is not None and self.max is not None
                and self.min > self.max):
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"control {self.name!r}: min ({self.min}) > max ({self.max})")
        if self.step is not None and self.step <= 0:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"control {self.name!r}: step must be positive, got {self.step}")
        if self.default is not None:
            d = float(self.default)
            if self.min is not None and d < self.min:
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                    f"control {self.name!r}: default {self.default!r} is below "
                    f"min {self.min}")
            if self.max is not None and d > self.max:
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                    f"control {self.name!r}: default {self.default!r} is above "
                    f"max {self.max}")

    def to_dict(self) -> dict:
        """Every field by name (``enum_values`` as ``[value, label]`` pairs)."""
        return asdict(self)


# ── Control descriptor ───────────────────────────────────────────────────

@dataclass(frozen=True)
class _ControlDescriptor(Control):
    """A :class:`Control` that also acts as a read-only descriptor — this
    is what a :class:`ControlOwner` host declares as a class attribute.

    The split keeps the two roles honest: plain :class:`Control` is the
    data shape (a camera's controls are plain rows), and only this branch
    carries the descriptor protocol. Use the typed subclasses
    (:class:`IntControl` etc.), never ``_ControlDescriptor`` directly."""

    def __set_name__(self, owner: type, name: str) -> None:
        # `Control` is frozen — use object.__setattr__ to record the
        # attribute name the host bound us to. Validation is not here:
        # Python 3.10 and 3.11 wrap an exception raised in __set_name__ in
        # RuntimeError("Error calling __set_name__ ..."), 3.12 does not;
        # ControlOwner.__init_subclass__ (called right after, never wrapped)
        # validates, so the class statement raises the same DepzError on
        # every Python.
        object.__setattr__(self, "name", name)

    def __get__(self, obj: "object | None", objtype: "type | None" = None) -> Any:
        """Read the live value from the host's ``_control_<name>`` backing
        attribute. Class access (``Host.control``) returns the descriptor
        itself so the catalog machinery can introspect it."""
        if obj is None:
            return self
        return getattr(obj, f"_control_{self.name}")

    def __set__(self, obj: object, value: Any) -> None:
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
            f"control {self.name!r} is read-only — write it via "
            f"control_set({self.name!r}, ...)")


# ── Typed control subclasses ─────────────────────────────────────────────
#
# A host declares each control with one of these. The subclass fixes
# ``type`` (an int or float control may be an ``"enum"`` of such numbers)
# and the ``__get__`` return type, so reading
# ``host.<control>`` resolves to a concrete type in the IDE / type-checker.
# ``__get__`` delegates to the base (typed ``Any``), so narrowing the
# return annotation here is type-safe.

@dataclass(frozen=True)
class IntControl(_ControlDescriptor):
    """A control whose value is an ``int``: ``type="int"`` (a number in
    ``[min, max]``), or ``type="enum"`` with integer members."""
    type: str = "int"

    def _validate(self) -> None:
        """Also: an integer menu has ``int`` members only (no ``bool``,
        no ``float``), so the stored value is an ``int`` — a float member
        would be stored as a float and refused by e.g. OpenCV."""
        super()._validate()
        if self.type == "enum":
            bad = [v for v, _ in self.enum_values
                   if not isinstance(v, int) or isinstance(v, bool)]
            if bad:
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                    f"control {self.name!r}: an IntControl menu needs int "
                    f"members; got {bad}")

    def __get__(self, obj: "object | None",
                objtype: "type | None" = None) -> int:
        return super().__get__(obj, objtype)


@dataclass(frozen=True)
class FloatControl(_ControlDescriptor):
    """A control whose value is a ``float`` (``type="float"``: a number in
    ``[min, max]``)."""
    type: str = "float"

    def __get__(self, obj: "object | None",
                objtype: "type | None" = None) -> float:
        return super().__get__(obj, objtype)


@dataclass(frozen=True)
class BoolControl(_ControlDescriptor):
    """A control whose value is a ``bool`` (``type="bool"``)."""
    type: str = "bool"

    def __get__(self, obj: "object | None",
                objtype: "type | None" = None) -> bool:
        return super().__get__(obj, objtype)


@dataclass(frozen=True)
class StrControl(_ControlDescriptor):
    """A control whose value is a ``str``: always one of a fixed set
    (``type="enum"`` with string members)."""
    type: str = "enum"

    def __get__(self, obj: "object | None",
                objtype: "type | None" = None) -> str:
        return super().__get__(obj, objtype)


class ControlOwner:
    """Mixin: control storage, accessors, and the coerce-clamp-snap logic.

    A host declares its controls as class attributes (typed
    :class:`IntControl` / :class:`FloatControl` / :class:`BoolControl` /
    :class:`StrControl` descriptors). :meth:`__init_subclass__` collects
    them — across the MRO, so controls inherited from a base class compose
    with the subclass's own — into :data:`_CONTROL_SPECS` (ordered tuple)
    and :data:`_control_index` (name → :class:`Control`).

    The host calls :meth:`_seed_control_defaults` once in ``__init__`` to
    populate the ``_control_<name>`` backing attributes from each
    descriptor's ``default`` — the default lives in exactly one place.

    The rest is inherited:
      - reading ``host.<control>`` goes through the descriptor (typed,
        read-only); ``control_get(name)`` is the by-string equivalent;
      - :meth:`control_set(name, value)` → coerce + store. Subclasses that
        need side effects (matcher rebuilds, invariants) override and
        call ``super().control_set(...)`` first;
      - :meth:`controls_to_dict()` → snapshot every current value.

    The ``control_`` prefix on the accessors is intentional: hosts
    (``Pipeline``, ``Calibration``) already own ``get`` / ``set`` /
    ``to_dict`` for their own primary APIs."""

    # Populated per class by __init_subclass__ from the Control descriptors
    # declared (or inherited) on the class.
    _CONTROL_SPECS: ClassVar["tuple[Control, ...]"] = ()
    _control_index: ClassVar["dict[str, Control]"] = {}

    def __init_subclass__(cls, **kwargs: Any) -> None:
        super().__init_subclass__(**kwargs)
        # Collect every Control descriptor across the MRO — base-defined
        # controls first, subclass overrides win, class-body order kept
        # (dict preserves insertion order; re-insert keeps position).
        for val in vars(cls).values():      # the class's own declarations
            if isinstance(val, _ControlDescriptor):
                val._validate()
        collected: "dict[str, Control]" = {}
        for klass in reversed(cls.__mro__):
            for attr, val in vars(klass).items():
                if isinstance(val, _ControlDescriptor):
                    collected[attr] = val
        cls._control_index = collected
        cls._CONTROL_SPECS = tuple(collected.values())

    # ── Public API ───────────────────────────────────────────────────

    def control_get(self, name: str) -> Any:
        """Return the current value of one control by name — reads its
        ``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
        (the descriptor) but takes the name as a string."""
        return getattr(self, self._control_attr(self._resolve_control(name)))

    def control_set(self, name: str, value: Any) -> Any:
        """Apply one control update: look up descriptor, coerce + clamp by
        ``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
        onto ``_control_<name>``. Returns the value actually stored.

        Subclasses override to add side effects (e.g. SGBM rebuilds
        its matcher when controls change) — call ``super().control_set(...)``
        for the coerce/store, then act on the new value."""
        control = self._resolve_control(name)
        coerced = self._coerce(control, value)
        setattr(self, self._control_attr(control), coerced)
        return coerced

    @staticmethod
    def _control_attr(control: Control) -> str:
        """Backing-attribute name for ``control`` — always ``_control_<name>``.
        The ``_control_`` prefix namespaces control storage away from a host's
        other private state (``_matcher``, ``_prev``, buffers, ...)."""
        return f"_control_{control.name}"

    def _seed_control_defaults(self) -> None:
        """Populate every ``_control_<name>`` backing attribute from its
        descriptor's ``default``. Hosts call this once, early in
        ``__init__`` — before any ``control_set`` / rebuild hook. The
        default lives only in :attr:`Control.default`; hosts repeat it
        nowhere."""
        for k in self.controls():
            self._store_control_raw(k.name, k.default)

    def _store_control_raw(self, name: str, value: Any) -> None:
        """Write a control's ``_control_<name>`` backing attribute directly —
        **no coercion, no side effects**. The single named escape hatch
        for the handful of in-class cases that legitimately bypass
        :meth:`control_set`:

          - :meth:`_seed_control_defaults` populating descriptor defaults;
          - a ctor applying a constructor argument before the object is
            fully built (a side-effect hook like a matcher rebuild
            would fire on a half-constructed object);
          - a sentinel value deliberately outside the descriptor's
            range (``rectify_alpha = -1`` 'auto');
          - an invariant correction inside a :meth:`control_set` override
            (ZClip's ``max > min``).

        ``name`` is still validated against the control index. Application
        code must never call this — use :meth:`control_set`."""
        setattr(self, self._control_attr(self._resolve_control(name)), value)

    def controls_to_dict(self) -> dict:
        """Snapshot every current control value — for the UI live-state
        pane, recorder sidecar, etc."""
        return {k.name: self.control_get(k.name) for k in self.controls()}

    def controls(self) -> "tuple[Control, ...]":
        """This host's control descriptors — the class-level
        :data:`_CONTROL_SPECS` tuple (same object every call, no per-call
        allocation). The single public accessor shared by every
        ControlOwner: filters, inference, calibration, pipeline."""
        return type(self)._CONTROL_SPECS

    # ── Internals ────────────────────────────────────────────────────

    def _resolve_control(self, name: str) -> Control:
        control = type(self)._control_index.get(name)
        if control is None:
            owner = getattr(self, "SLUG", "") or type(self).__name__
            raise DepzError(ErrorCode.NOT_FOUND,
                f"unknown control {name!r} for {owner!r}; "
                f"valid: {list(type(self)._control_index)}")
        return control

    # ── Coercion ──────────────────────────────────────────────────────
    #
    # ``_coerce`` is a plain dispatch on ``type``; each branch is its
    # own small, independently testable helper.

    @staticmethod
    def _coerce(control: Control, value: Any) -> Any:
        """Coerce ``value`` for ``control`` — dispatch by ``type``."""
        if control.type == "bool":
            return ControlOwner._coerce_bool(control, value)
        if control.type == "enum":
            return ControlOwner._coerce_enum(control, value)
        if control.type in ("int", "float"):
            return ControlOwner._coerce_number(control, value)
        raise DepzError(ErrorCode.INVALID_ARGUMENT, f"unknown control type {control.type!r}")

    _TRUE_STRINGS = frozenset({"true", "1", "yes", "on"})
    _FALSE_STRINGS = frozenset({"false", "0", "no", "off", ""})

    @staticmethod
    def _coerce_bool(control: Control, value: Any) -> bool:
        """``type="bool"``: bools and numbers by truthiness; strings
        by meaning. Values arriving over RPC / from config files are
        often strings, and ``bool("false")`` is ``True`` — so the common
        spellings are parsed (case-insensitive) and anything else is
        rejected rather than guessed."""
        if isinstance(value, str):
            text = value.strip().lower()
            if text in ControlOwner._TRUE_STRINGS:
                return True
            if text in ControlOwner._FALSE_STRINGS:
                return False
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"control {control.name!r} is boolean; cannot interpret "
                f"{value!r} (use true/false, 1/0, yes/no, on/off)")
        if value is None:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"control {control.name!r} is boolean; got None")
        return bool(value)

    @staticmethod
    def _coerce_number(control: Control, value: Any) -> "int | float":
        """``type`` int / float: cast to float, clamp to ``[min, max]``,
        snap to the ``step`` grid, then return ``int`` or ``float``
        per ``control.type``.

        Each transform that *materially* changes the value (clamp to a
        bound, snap to the step grid, round a fractional float to int)
        emits a ``WARNING`` — a silent clamp otherwise hides a caller
        bug (passed 1000, got 64, no signal). Float-noise-sized
        differences are not warned about (see :func:`_coerce_changed`)."""
        try:
            raw = float(value)
        except (TypeError, ValueError):
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            f"control {control.name!r} is a number; got {value!r}",
                            {"control": control.name}) from None
        v = ControlOwner._clamp(raw, control.min, control.max)
        if _coerce_changed(raw, v):
            _LOGGER.warning(
                "control %r: value %r out of range [%s, %s] — clamped to %r",
                control.name, raw, control.min, control.max, v)
        if control.step is not None and control.step > 0:
            snapped = ControlOwner._snap_to_grid(v, control.step, control.min, control.max, control)
            if _coerce_changed(v, snapped):
                # debug: a slider or a drag sends values between the steps all the time (a view
                # window turned by the mouse: two lines every 110 ms)
                _LOGGER.debug(
                    "control %r: value %r off the %s-step grid — snapped to %r",
                    control.name, v, control.step, snapped)
            v = snapped
        if control.type == "int":
            iv = _round_to_int(control, v)
            if _coerce_changed(v, iv):
                _LOGGER.warning(
                    "control %r: value %r is not integral — rounded to %d",
                    control.name, v, iv)
            return iv
        return float(v)

    @staticmethod
    def _coerce_enum(control: Control, value: Any) -> Any:
        """``type="enum"``: ``value`` must match one of ``enum_values``
        and the member itself is returned. String members match by
        equality; numeric members compare as floats (``3.0`` is the member
        ``3``)."""
        allowed = [val for val, _ in control.enum_values]
        if allowed and isinstance(allowed[0], str):
            if value not in allowed:
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                    f"value {value!r} not in enum {allowed} "
                    f"for {control.name!r}")
            return value
        try:
            v = float(value)
        except (TypeError, ValueError):
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"value {value!r} not in enum {allowed} for {control.name!r}")
        for member in allowed:
            if float(member) == v:
                return member
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
            f"value {value!r} not in enum {sorted(float(a) for a in allowed)} "
            f"for {control.name!r}")

    @staticmethod
    def _clamp(v: float, lo: "float | None", hi: "float | None") -> float:
        """Clamp ``v`` into the inclusive ``[lo, hi]`` range; either
        bound may be ``None`` (open on that side)."""
        if lo is not None:
            v = max(lo, v)
        if hi is not None:
            v = min(hi, v)
        return v

    @staticmethod
    def _snap_to_grid(v: float, step: float,
                      lo: "float | None", hi: "float | None",
                      control: "Control | None" = None) -> float:
        """Snap ``v`` to the nearest ``lo + n*step`` grid point (grid
        origin is ``lo``, or ``0.0`` when ``lo`` is open), then re-clamp
        to ``hi`` so rounding can't push past the upper bound."""
        base = lo if lo is not None else 0.0
        v = base + _round_to_int(control, (v - base) / step) * step
        return min(hi, v) if hi is not None else v
