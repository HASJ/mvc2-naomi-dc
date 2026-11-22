"""Editing the hand-written fields of a character's movelist page: `move_overrides/char_XX.json`.

The movelist page (`gen_movelists.build_page`) takes the names, extra properties and measure hints of its rows from
that file, but each kind of move keeps them in a different place: a special in `moves[key]`, a follow-up in the
`followups` list of its parent, a throw in `throw_names`, a normal's extra properties in `normals_extra`, and so on.
This module hides the mapping from the editor:

    over = move_catalog.load_overrides(cid)             # the editor's working copy (a plain dict)
    fields = describe(em, over)                         # {field: FieldState}: what the panel shows
    set_field(em, over, "name", "Hadoken")              # writes the right place in `over`, drops what became empty
    with using_overrides(cid, over):                    # builds the catalog and the moves as Save would write them
        moves = editor_data.build_editor_moves(...)
    move_catalog.save_overrides(cid, over)              # on Save

`em` is an `editor_data.EditorMove`. A field a kind of move has no place for is disabled in `describe` (and
`set_field` raises `ValueError`), with the reason in `FieldState.note`.
"""

from __future__ import annotations

import contextlib
import re
from dataclasses import dataclass
from typing import Dict, Iterator, List, Optional, Tuple

from . import editor_data as _ed
from . import move_catalog as _mc

gm = _ed.gm

FIELDS = ("name", "properties", "input", "distance", "setup", "non_attack", "attack", "skip")
TEXT_FIELDS = ("name", "properties", "input", "distance", "setup")
FLAG_FIELDS = ("non_attack", "attack", "skip")
DISTANCES = ("close", "mid")  # where the harness puts the dummy (`setup_for`); "" keeps the default

# Top-level containers whose emptied entries are dropped (an override file never keeps `"moves": {"sp_x": {}}`).
_CONTAINERS = ("assists", "normals_extra", "command_names", "throw_names", "moves")


@dataclass
class FieldState:
    """What the panel shows for one field of the selected move."""

    enabled: bool
    value: object = ""  # str for a text field, bool for a flag
    note: str = ""  # where the value is stored when enabled, why it cannot be edited when not


# ---------------------------------------------------------------------------
# The working copy
# ---------------------------------------------------------------------------


@contextlib.contextmanager
def using_overrides(char_id: int, over: dict) -> Iterator[None]:
    """Makes `move_catalog.load_overrides(char_id)` return `over` (a copy) while the block runs.

    `build_catalog` and `gen_movelists.build_page` read the file on disk; inside this block they read the editor's
    working copy instead, so the catalog and the moves built there are what Save would write. Single-threaded use
    only (it replaces a module attribute)."""
    import copy

    real = _mc.load_overrides
    snapshot = copy.deepcopy(over)

    def patched(cid: int) -> dict:
        return copy.deepcopy(snapshot) if cid == char_id else real(cid)

    _mc.load_overrides = patched  # type: ignore[assignment]
    try:
        yield
    finally:
        _mc.load_overrides = real  # type: ignore[assignment]


# ---------------------------------------------------------------------------
# Where a field lives
# ---------------------------------------------------------------------------

Slot = Tuple[dict, str]  # (the dict that holds the value, its key)


def _kind(em) -> str:
    if em.assist is not None:
        return "assist"
    return str(em.row.recipe.get("kind") or "") if em.row is not None else ""


def _sub(d: dict, key: str, create: bool) -> dict:
    """`d[key]` as a dict; a missing one is created in `d` when `create`, else a throwaway empty dict."""
    cur = d.get(key)
    if isinstance(cur, dict):
        return cur
    fresh: dict = {}
    if create:
        d[key] = fresh
    return fresh


def _find_key(d: dict, wanted: str) -> Optional[str]:
    n = gm._normalize_key(wanted)
    return next((k for k in d if gm._normalize_key(k) == n), None)


def _cmd_entry(em, over: dict) -> Optional[dict]:
    """The `command_normals` entry that makes this command normal's row (an override replaces the source's row)."""
    for cn in over.get("command_normals") or []:
        if (cn.get("key") or gm._cmd_id("cmd_", cn.get("command", ""))) == em.move_id:
            return cn
    return None


def _followup_entry(em, over: dict) -> Optional[dict]:
    fid = em.move_id.split(">", 1)[1] if ">" in em.move_id else ""
    parent = (over.get("moves") or {}).get(em.catalog_key) or {}
    for fu in parent.get("followups") or []:
        if str(fu.get("id") or re.sub(r"\W+", "_", str(fu.get("name", ""))).strip("_").lower()) == fid:
            return fu
    return None


def _measure_slot(mo: dict, vkey: str, create: bool) -> dict:
    """The `measure` entry that applies to a version of a special: its own, else the shared `*`, else a new one."""
    meas = _sub(mo, "measure", create)
    for k in (vkey, "*"):
        if isinstance(meas.get(k), dict):
            return meas[k]
    return _sub(meas, vkey or "*", create)


def _locate(em, over: dict, field: str, create: bool) -> Tuple[Optional[Slot], str]:
    """(slot, note): where `field` of `em` lives in `over` (None when this kind of move has no place for it) and a
    one-line explanation. With `create` missing parents are added to `over`; without, the slot may be a throwaway."""
    kind = _kind(em)
    measure_fields = ("input", "distance", "setup", "non_attack", "attack")

    def off(why: str) -> Tuple[None, str]:
        return None, why

    if kind == "assist":
        if field == "name":
            return (_sub(_sub(over, "assists", create), em.input, create), "name"), f'assists.{em.input}.name'
        return off("An assist is edited through its slot (Assists & Timers) and its name here.")

    if kind == "norm":
        if field == "properties":
            ne = _sub(over, "normals_extra", create)
            key = _find_key(ne, em.input) or em.input
            return (_sub(ne, key, create), "properties"), f"normals_extra.{key}.properties"
        if field == "name":
            return off("A normal's name is fixed (Stand LP, Crouch HK, ...).")
        return off("A normal is measured with its own input; there is nothing to set.")

    if kind == "cmd":
        entry = _cmd_entry(em, over)
        if entry is not None:
            tag = f"command_normals[{em.move_id}]"
            if field in ("name", "properties"):
                return (entry, field), f"{tag}.{field}"
            if field in ("input", "distance", "setup"):
                return (_sub(entry, "measure", create), field), f"{tag}.measure.{field}"
            return off("A command normal has no such flag.")
        if field == "name":
            return (_sub(over, "command_names", create), em.input), f"command_names.{em.input}"
        if field == "properties":
            ne = _sub(over, "normals_extra", create)
            key = _find_key(ne, em.input) or em.input
            return (_sub(ne, key, create), "properties"), f"normals_extra.{key}.properties"
        return off("The measure recipe of a command normal the source found is built from its command.")

    if kind == "combo":
        if field == "name":
            return (over, "combo_name"), "combo_name (the title shared by every target-combo row)"
        return off("A target combo's timing is its last hit's, and the route is not measured.")

    if kind == "throw":
        if field == "name":
            return (_sub(over, "throw_names", create), em.input), f"throw_names.{em.input}"
        return off("A throw has no frame data and is not measured.")

    if kind in ("spec", "hyper"):
        key = em.catalog_key
        mo = _sub(_sub(over, "moves", create), key, create)
        tag = f"moves.{key}"
        if field in ("name", "properties", "skip"):
            return (mo, field), f"{tag}.{field}"
        if field == "non_attack":
            return (mo, "non_attack"), f"{tag}.non_attack"
        if field in ("input", "distance", "setup", "attack"):
            return (_measure_slot(mo, em.vkey, create), field), f"{tag}.measure.{em.vkey or '*'}.{field}"
        return off("")

    if kind == "followup":
        entry = _followup_entry(em, over)
        if entry is None:
            return off("This follow-up is not in the override file.")
        tag = f"followups[{em.move_id.split('>', 1)[1]}]"
        if field in ("name", "properties", "skip", "non_attack"):
            return (entry, field), f"{tag}.{field}"
        if field in ("input", "setup"):
            return (_sub(entry, "measure", create), field), f"{tag}.measure.{field}"
        return off("A follow-up is measured from its stance: only the input and the setup are set.")

    if kind == "" and field in measure_fields:
        return off("This entry has no movelist row.")
    return off("This entry has no movelist row.")


# ---------------------------------------------------------------------------
# Reading and writing
# ---------------------------------------------------------------------------


def parse_properties(text: str) -> List[str]:
    """`"Throw, Counter"` -> ["Throw", "Counter"]: comma-separated, blanks dropped."""
    return [p.strip() for p in text.split(",") if p.strip()]


def _auto_name(em) -> str:
    """The row's name without the version suffix a special gets for each strength ("Hadouken (LP)")."""
    if _kind(em) in ("spec", "hyper") and em.vkey not in ("", "*"):
        suffix = f" ({em.vkey})"
        if em.label.endswith(suffix):
            return em.label[: -len(suffix)]
    return em.label


def describe(em, over: dict) -> Dict[str, FieldState]:
    """Every field of `FIELDS` for `em`: whether it can be edited, its value in `over`, and a note."""
    out: Dict[str, FieldState] = {}
    for field in FIELDS:
        slot, note = _locate(em, over, field, create=False)
        if slot is None:
            out[field] = FieldState(False, False if field in FLAG_FIELDS else "", note)
            continue
        cont, key = slot
        raw = cont.get(key)
        if field in FLAG_FIELDS:
            value: object = bool(raw)
            if field == "non_attack" and not value and _kind(em) in ("spec", "hyper"):
                ov = _measure_slot(_sub(_sub(over, "moves", False), em.catalog_key, False), em.vkey, False)
                value = bool(ov.get("non_attack"))  # the shared or per-version measure entry can say it too
        elif field == "properties":
            value = ", ".join(str(p) for p in raw) if isinstance(raw, list) else ""
        elif raw not in (None, ""):
            value = str(raw)
        else:
            value = _auto_name(em) if field == "name" else ""
        out[field] = FieldState(True, value, note)
    return out


def _is_empty(value: object) -> bool:
    return value in ("", None, False) or value == [] or value == {}


def _prune(d: dict) -> None:
    """Drops the empty dicts a removal left behind (recursively), not the lists or the values of other keys."""
    for k in list(d):
        v = d[k]
        if isinstance(v, dict):
            _prune(v)
            if not v:
                del d[k]


def set_field(em, over: dict, field: str, value: object) -> bool:
    """Sets `field` of `em` in `over`: an empty text, an empty properties list or a false flag removes the key (the
    page falls back to its automatic value). Returns True when `over` changed. Raises `ValueError` when the kind of
    move has no place for the field."""
    if field not in FIELDS:
        raise ValueError(f"unknown field {field!r}")
    before = _snapshot(over)
    slot, note = _locate(em, over, field, create=True)
    if slot is None:
        raise ValueError(note or f"{em.label}: {field} cannot be edited")
    cont, key = slot
    if field in FLAG_FIELDS:
        if value:
            cont[key] = True
        else:
            cont.pop(key, None)
            if field == "non_attack" and _kind(em) in ("spec", "hyper"):
                # a per-version or shared `measure` entry can also force "no hitbox": a cleared box clears it too
                _measure_slot(_sub(_sub(over, "moves", False), em.catalog_key, False), em.vkey, False).pop("non_attack", None)
    elif field == "properties":
        props = parse_properties(value) if isinstance(value, str) else [str(p) for p in value]  # type: ignore[union-attr]
        if props:
            cont[key] = props
        else:
            cont.pop(key, None)
    else:
        text = str(value).strip()
        if field == "distance" and text and text not in DISTANCES:
            raise ValueError(f"distance must be one of {', '.join(DISTANCES)} (or empty)")
        if text:
            cont[key] = text
        else:
            cont.pop(key, None)
    for name in _CONTAINERS:
        if name in over and isinstance(over[name], dict):
            _prune(over[name])
            if not over[name]:
                del over[name]
    return _snapshot(over) != before


def _snapshot(over: dict) -> str:
    return _mc.dump_overrides(over)


# ---------------------------------------------------------------------------
# Character traits
# ---------------------------------------------------------------------------


def get_traits(over: dict) -> List[str]:
    return [str(t) for t in over.get("traits") or []]


def set_traits(over: dict, text: str) -> bool:
    """One trait per line (blank lines dropped); no traits removes the key. True when `over` changed."""
    traits = [ln.strip() for ln in text.splitlines() if ln.strip()]
    if traits == get_traits(over) and ("traits" in over) == bool(traits):
        return False
    if traits:
        over["traits"] = traits
    else:
        over.pop("traits", None)
    return True


def traits_text(over: dict) -> str:
    return "\n".join(get_traits(over))
