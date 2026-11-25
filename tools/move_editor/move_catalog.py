"""Move catalog: groups the many animation states and hit-data rows of a character into named *moves*.

Capcom's code splits one special move across many animation states (Warp = 3 states, Vajra = ~20 including the
shadow clones), shares one animation between the Light and Heavy version, and runs projectiles as separate
effect objects with their own animations. None of that is visible from `char_XX.c` alone, so the catalog is
derived from the decompiled game logic:

* `include/plXX_def.h`   names (`plXX_sp_*` move ids, `plXX_at_*` hit-data ids)
* `src/s_plXX.c`         `pl_sp_tbl[]` (move id -> routine), `com_*[]` (inputs), the routines themselves:
                         `atck_no = ...`, `pl_char_set( pl_w, Group, n )`, `shlXX_YY_set(...)` projectile spawns
* `src/shlXX_YY.c`, `src/plsXX_YY.c`  the projectile/effect routines and the animations they play

Corrections live in `tools/move_editor/move_overrides/char_XX.json` (see `load_overrides`). The derivation is
best-effort: whatever cannot be evaluated is skipped, never guessed.
"""

from __future__ import annotations

import copy
import json
import os
import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Dict, Iterable, List, Optional, Sequence, Set, Tuple

from .constants import ANIM_GROUP_MAP, ANIM_GROUP_SYM_TO_ID, ATCK_NAME_TO_ID, STANDARD_ATCK_NAMES
from .csrc import (
    CFunc,
    CTable,
    Event,
    FunctionWalker,
    Unknown,
    Ver,
    c_eval,
    _STANCE_OF,
    enclosing_guards,
    is_control_header,
    parse_functions,
    parse_tables,
    referenced_functions,
    split_top_level,
    parse_int_tables,
    strip_comments,
)

OVERRIDE_DIR = Path(__file__).resolve().parent / "move_overrides"

KEY_TO_DIGIT = {
    "KEY_UP": 8,
    "KEY_DOWN": 2,
    "KEY_FORWARD": 6,
    "KEY_BACK": 4,
}


# ---------------------------------------------------------------------------
# Data model
# ---------------------------------------------------------------------------


@dataclass
class Version:
    key: str  # "LP" "HP" "LK" "HK" "L" "H" "*"
    label: str
    combos: Tuple[Ver, ...]


@dataclass
class StateInfo:
    group: int
    anim: int
    label: str = ""
    funcs: List[str] = field(default_factory=list)
    versions: Set[str] = field(default_factory=set)
    hits: Dict[str, List[int]] = field(default_factory=dict)  # version key -> hit-data ids (primary first)
    effect: bool = False  # played by a projectile / effect object, not by the fighter
    tags: Tuple[Tuple[str, int], ...] = ()
    custom_label: bool = False
    stance: str = ""  # "ground", "air" or "crouch": only a move that starts in that stance plays it (`_stance_states`); "": every start does
    vc_only: bool = False  # only the `pl_w->team_type == 3` branch reaches it: a Variable Counter plays it, a fighter and an assist do not (`_derive_move`, `_add_vc_states`)

    @property
    def ref(self) -> Tuple[int, int]:
        return (self.group, self.anim)


@dataclass
class HitInfo:
    atck_no: int
    versions: Set[str] = field(default_factory=set)
    label: str = ""
    sym: str = ""
    note: str = ""
    variable_counter: bool = False
    effect: bool = False
    stance: str = ""  # "ground", "air" or "crouch": the stance whose start alone assigns it (`StateInfo.stance`); "" any
    vc_only: bool = False  # only the `pl_w->team_type == 3` branch assigns it (`StateInfo.vc_only`)


@dataclass
class CodeTimer:
    func: str
    line: int
    field_name: str
    values: Dict[str, int]  # version key -> value
    text: str = ""


@dataclass
class MoveEntry:
    key: str  # root routine name, e.g. "sp_warp"
    name: str
    command: str = ""
    kind: str = "Special"  # Special | Hyper | Other
    sp_types: List[int] = field(default_factory=list)
    versions: List[Version] = field(default_factory=list)
    states: List[StateInfo] = field(default_factory=list)
    hits: List[HitInfo] = field(default_factory=list)
    timers: List[CodeTimer] = field(default_factory=list)
    notes: List[str] = field(default_factory=list)
    alt_commands: List[str] = field(default_factory=list)  # other inputs of the same shape that start the move
    form: Optional[str] = None  # the form (`FormsCfg.forms` id) the entry is for; None: the same in every form
    form_label: str = ""  # that form's name, for lists
    funcs_seen: List[str] = field(default_factory=list)  # the fighter's routines the move's walk visited, in order
    hit_from_mark: bool = False  # a routine of the move sets `atck_no = pl_w->cg_flag1`: the hit row is the animation's own mark, not a constant
    # the `routine_2` the move's command checks start it with from a ground and from an air command (`_start_routine_2`); a
    # stance whose checks give no value maps to None
    start_routine_2: Dict[str, Optional[int]] = field(default_factory=dict)
    version_levels: Dict[str, int] = field(default_factory=dict)  # version key -> the `atck_level` the move runs with, where its command check remaps it (`_ck_level_map`)
    super_freeze: bool = False  # a routine of the move calls `pl_hyper_start` / `pl_hyper_flash`: the move stops the game with a super freeze

    def version(self, key: str) -> Optional[Version]:
        return next((v for v in self.versions if v.key == key), None)

    def states_for(self, vkey: str, air: Optional[bool] = None, vc: bool = False) -> List[StateInfo]:
        """The states of version `vkey`. `air` is the stance the move starts in: False (standing) keeps the states of no stance
        and those of "ground", True those of no stance and those of "air", and None keeps them all. The states only a Variable
        Counter plays (`StateInfo.vc_only`) are left out unless `vc` is true: a page row, an assist and the timing are of a
        fighter, and the move editor passes `vc` where it lists what the move can play."""
        keep = None if air is None else ("", "air") if air else ("", "ground")
        return [
            s for s in self.states
            if (not s.versions or vkey in s.versions or vkey == "*") and (keep is None or s.stance in keep) and (vc or not s.vc_only)
        ]

    def hits_for(self, vkey: str, air: Optional[bool] = None, vc: bool = False) -> List[HitInfo]:
        """The hits of version `vkey`; `air` keeps those of the stance the move starts in, and `vc` keeps those only a Variable
        Counter assigns, as in `states_for`."""
        keep = None if air is None else ("", "air") if air else ("", "ground")
        return [
            h for h in self.hits
            if (not h.versions or vkey in h.versions or vkey == "*") and (keep is None or h.stance in keep) and (vc or not h.vc_only)
        ]

    def primary_hit(self, vkey: str, air: Optional[bool] = None) -> Optional[int]:
        """The move's own main hit-data row for this version (first non-projectile, non-variable-counter), of the stance `air`
        the move starts in (None: any)."""
        cands = self.hits_for(vkey, air)
        for pred in (lambda h: not h.effect and not h.variable_counter, lambda h: not h.variable_counter, lambda h: True):
            for h in cands:
                if pred(h):
                    return h.atck_no
        return None

    def dropdown_label(self) -> str:
        cmd = f"  [{self.command}]" if self.command else ""
        who = f"  ({self.form_label})" if self.form and self.form_label else ""
        return f"{self.kind}: {self.name}{cmd}{who}"


@dataclass
class FormInfo:
    id: str  # "normal" "dark": what keys (`sp_hadou@dark`), move ids and `MoveEntry.form` use
    value: int  # what the form variable holds in this form
    name: str  # "Dark Sakura"
    short: str  # "Dark": the suffix of a split move's name in the movelist
    enter: str = ""  # the input that puts the character in this form (empty: it is the form she starts in)
    enter_setup: str = ""  # the measurement setup that input needs (`gauge:3`)


@dataclass
class FormsCfg:
    """A character with modes that change what her moves are: Sakura's dark form (`obj_flag`), Zangief's armor, ..."""

    var: str  # the fighter field that holds the form
    default: str  # the form id she starts in
    forms: Dict[str, FormInfo]

    def env(self, fid: str) -> Dict[str, int]:
        return {self.var: self.forms[fid].value}


def parse_forms(data: Optional[dict]) -> Optional[FormsCfg]:
    """The `forms` block of an overrides file:

    `{"var": "obj_flag", "default": "normal", "forms": {"normal": {"value": 0, "name": "Sakura"},
      "dark": {"value": 1, "name": "Dark Sakura", "short": "Dark", "enter": "421+LK", "enter_setup": "gauge:3"}}}`

    Returns None when there is none, or when it does not describe at least two forms."""
    block = (data or {}).get("forms")
    if not isinstance(block, dict):
        return None
    var = str(block.get("var") or "")
    raw = block.get("forms")
    if not var or not isinstance(raw, dict) or len(raw) < 2:
        return None
    forms: Dict[str, FormInfo] = {}
    for fid, fd in raw.items():
        if not isinstance(fd, dict) or "value" not in fd:
            return None
        name = str(fd.get("name") or fid)
        forms[str(fid)] = FormInfo(
            str(fid), int(fd["value"]), name, str(fd.get("short") or name), str(fd.get("enter") or ""), str(fd.get("enter_setup") or "")
        )
    default = str(block.get("default") or next(iter(forms)))
    if default not in forms:
        return None
    return FormsCfg(var, default, forms)


@dataclass
class CharCatalog:
    char_id: int
    moves: List[MoveEntry] = field(default_factory=list)
    hit_names: Dict[int, str] = field(default_factory=dict)  # atck_no -> def.h symbol
    hit_notes: Dict[int, str] = field(default_factory=dict)  # atck_no -> def.h comment
    overrides_used: bool = False
    forms: Optional["FormsCfg"] = None  # the character's forms (the override file's `forms` block), if it has any

    def move_for_sp(self, sp: Optional[int]) -> Optional[MoveEntry]:
        """The entry of the `pl_sp_tbl` routine type `sp`; for a character with forms the one in the form she starts in
        (what an assist partner does), or else the first."""
        if sp is None:
            return None
        found = [m for m in self.moves if sp in m.sp_types]
        default = self.forms.default if self.forms else None
        return next((m for m in found if m.form in (None, default)), found[0] if found else None)

    def moves_for_state(self, group: int, anim: int) -> List[MoveEntry]:
        return [m for m in self.moves if any(s.ref == (group, anim) for s in m.states)]

    def moves_for_hit(self, atck_no: int) -> List[MoveEntry]:
        return [m for m in self.moves if any(h.atck_no == atck_no for h in m.hits)]

    def state_label(self, group: int, anim: int) -> str:
        for m in self.moves_for_state(group, anim):
            for s in m.states:
                if s.ref == (group, anim) and s.label:
                    return s.label
        return ""

    def state_info(self, group: int, anim: int) -> List[Tuple[MoveEntry, StateInfo]]:
        out: List[Tuple[MoveEntry, StateInfo]] = []
        for m in self.moves:
            for s in m.states:
                if s.ref == (group, anim):
                    out.append((m, s))
        return out

    def hit_label(self, atck_no: int) -> str:
        for m in self.moves_for_hit(atck_no):
            for h in m.hits:
                if h.atck_no == atck_no and h.label:
                    return h.label
        return ""

    def move_by_key(self, key: str) -> Optional[MoveEntry]:
        return next((m for m in self.moves if m.key == key), None)


# ---------------------------------------------------------------------------
# Naming helpers
# ---------------------------------------------------------------------------

_PHASE_WORDS = {
    "init": "start-up",
    "start": "start-up",
    "wait": "wait",
    "ride": "ride",
    "out": "vanish",
    "in": "reappear",
    "jump": "jump",
    "fall": "fall",
    "land": "landing",
    "dive": "dive",
    "dash": "dash",
    "slash": "slash",
    "move": "move",
    "hit": "on hit",
    "end": "end",
    "last": "last hit",
    "run": "run",
    "fly": "fly",
    "blink": "blink",
    "catch": "grab",
    "up": "rising",
    "down": "falling",
    "shot": "shot",
    "keep": "hold",
    "rush": "rush",
    "leap": "leap",
    "bomb": "bomb",
}


def humanize(name: str) -> str:
    return re.sub(r"\s+", " ", name.replace("_", " ")).strip()


def _title(name: str) -> str:
    h = humanize(name)
    return h[:1].upper() + h[1:] if h else h


def phase_label(func: str, move_key: str, effect_prefix: str = "") -> str:
    """`vajra_start` -> `start-up`, `shl05_05_up_leap` -> `rising leap`."""
    base = func
    if effect_prefix and base.startswith(effect_prefix):
        base = base[len(effect_prefix) :]
    stem = re.sub(r"^sp_", "", move_key)
    for strip in (stem + "_", stem):
        if base.startswith(strip) and base != strip:
            base = base[len(strip) :]
            break
    toks = [t for t in re.split(r"[_\s]+", base) if t]
    words: List[str] = []
    for t in toks:
        if t.isdigit():
            continue
        t2 = re.sub(r"\d+$", "", t)
        words.append(_PHASE_WORDS.get(t2, t2))
    return " ".join(w for w in words if w) or "state"


def short_comment(text: str, limit: int = 70) -> str:
    t = re.sub(r"\s+", " ", text).strip()
    t = re.split(r"[;(]", t)[0].strip()
    return (t[: limit - 1] + "…") if len(t) > limit else t


# ---------------------------------------------------------------------------
# Source parsing
# ---------------------------------------------------------------------------


@dataclass
class _Defs:
    values: Dict[str, int]
    sp_by_value: Dict[int, Tuple[str, str]]  # value -> (symbol, comment)
    at_by_value: Dict[int, Tuple[str, str]]
    pl_values: Dict[str, int] = field(default_factory=dict)  # the player's constants of `include/pl_def.h` (`PL_NORM`, `STANCE_STAND`)


def _parse_defs(root: Path, char_id: int) -> _Defs:
    values: Dict[str, int] = dict(ATCK_NAME_TO_ID)
    values.update({sym: grp for sym, grp in ANIM_GROUP_SYM_TO_ID.items()})
    sp: Dict[int, Tuple[str, str]] = {}
    at: Dict[int, Tuple[str, str]] = {}
    p = root / "include" / f"pl{char_id:02x}_def.h"
    if p.exists():
        for line in p.read_text(encoding="utf-8", errors="replace").splitlines():
            m = re.match(r"^\s*#\s*define\s+(\w+)\s+(0x[0-9a-fA-F]+|\d+)\s*(?:/\*(.*?)\*/)?", line)
            if not m:
                continue
            sym, val, cmt = m.group(1), int(m.group(2), 0), (m.group(3) or "").strip()
            values[sym] = val
            if "_sp_" in sym:
                sp[val] = (sym, cmt)
            elif "_at_" in sym:
                at[val] = (sym, cmt)
    # keys / flags used by command arrays
    values.update({"KEY_UP": 0x2000, "KEY_DOWN": 0x1000, "KEY_FORWARD": 0x0800, "KEY_BACK": 0x0400})
    pl: Dict[str, int] = {}
    q = root / "include" / "pl_def.h"
    if q.exists():
        for line in q.read_text(encoding="utf-8", errors="replace").splitlines():
            m = re.match(r"^\s*#\s*define\s+(\w+)\s+(0x[0-9a-fA-F]+|\d+)\b", line)
            if m:
                pl[m.group(1)] = int(m.group(2), 0)
    return _Defs(values, sp, at, pl)


_COM_RE = re.compile(r"(?:static\s+)?Uint16\s+(com_\w+)\s*\[\s*\]\s*=\s*\{([^}]*)\}")
_BUTTON_NAMES = {
    "KEY_PUNCH": ("P", {0}),
    "KEY_KICK": ("K", {1}),
    "KEY_ATCK": ("P/K", {0, 1}),
    "KEY_LP": ("LP", {0}),
    "KEY_HP": ("HP", {0}),
    "KEY_LK": ("LK", {1}),
    "KEY_HK": ("HK", {1}),
    "KEY_LIGHT": ("LP/LK", {0, 1}),
    "KEY_START": ("Start", {0, 1}),  # the taunt button: Dan's and Servbot's taunt-motion moves end on it
}


@dataclass
class CommandInfo:
    """One `com_*[]` command array, as read by one of the six checkers in `pl_com.c`."""

    name: str  # com_xxx
    kind: str  # nml / tame / seq / rot / renda / hold
    sp_type: Optional[int]  # None: no pl_sp_type is set for it (a command throw)
    sp_sym: str
    notation: str
    pks: Set[int]
    is_hyper: bool
    is_air: bool
    func: str = ""  # the function that calls the checker
    window: int = 0
    is_ground: bool = False  # COM_GROUND: checked on the ground only (with neither flag, in either stance)


_CHECKER_KIND = {"nml": "nml", "tame": "tame", "seq": "seq", "rot": "rot", "renda": "renda", "hold": "hold"}
_CHECK_CALL_RE = re.compile(r"\bcom_(nml|tame|seq|rot|renda|hold)_ck\s*\(\s*\w+\s*,\s*(com_\w+)")
_SP_TYPE_SET_RE = re.compile(r"\b(?:delay_sp_type|pl_sp_type)\s*=\s*(\w+)")
_ALL_SW_NAMES = {"KEY_PUNCH": "PP", "KEY_KICK": "KK", "KEY_ATCK": "PP/KK"}


def _key_token(parts: List[str]) -> Optional[str]:
    """One stick-and-buttons element of a command array as a numpad digit or a button name."""
    btn = [p for p in parts if p in _BUTTON_NAMES]
    if btn:
        return _BUTTON_NAMES[btn[0]][0] if len(btn) == 1 else "+".join(_BUTTON_NAMES[b][0] for b in btn)
    dirs = {p for p in parts if p in KEY_TO_DIGIT}
    if not dirs:
        return None
    if dirs == {"KEY_DOWN", "KEY_FORWARD"}:
        return "3"
    if dirs == {"KEY_DOWN", "KEY_BACK"}:
        return "1"
    if dirs == {"KEY_UP", "KEY_FORWARD"}:
        return "9"
    if dirs == {"KEY_UP", "KEY_BACK"}:
        return "7"
    if len(dirs) == 1:
        return str(KEY_TO_DIGIT[next(iter(dirs))])
    return None


def _all_sw_button(parts: List[str]) -> Optional[str]:
    """COM_ALL_SW: every button of the word at once, so a punch word is PP and a kick word KK."""
    for p in parts:
        if p in _ALL_SW_NAMES:
            return _ALL_SW_NAMES[p]
    btn = [p for p in parts if p in _BUTTON_NAMES]
    if len(btn) > 1:
        return "+".join(_BUTTON_NAMES[b][0] for b in btn)
    return None


def _format_command(kind: str, window: int, flags: str, keys: List[List[str]]) -> Tuple[str, Set[int]]:
    all_sw = "COM_ALL_SW" in flags
    pks: Set[int] = {0, 1}
    buttons = ""
    if kind == "seq":
        toks: List[str] = []
        for parts in keys:
            t = _key_token(parts)
            if t is None:
                continue
            toks.append(t)
            btn = [p for p in parts if p in _BUTTON_NAMES]
            if btn:
                pks = set(_BUTTON_NAMES[btn[0]][1])
        return ", ".join(toks), pks
    digits: List[str] = []
    for parts in keys:
        btn = [p for p in parts if p in _BUTTON_NAMES]
        if btn:
            name, pk = _BUTTON_NAMES[btn[0]]
            buttons = (_all_sw_button(parts) if all_sw else None) or name
            pks = set()
            for b in btn:
                pks |= _BUTTON_NAMES[b][1]
            if "KEY_ATCK" in btn:
                pks = {0, 1}
            continue
        t = _key_token(parts)
        if t is not None:
            digits.append(t)
    if kind == "rot":
        motion = f"{window * 90}"
    elif kind == "tame" and digits:
        motion = "[" + digits[0] + "]" + "".join(digits[1:])
    elif kind == "nml" and len(digits) == 2 and all(d in "46" for d in digits):
        motion = ",".join(digits)  # a back-forward or a dash is two taps, not one motion
    else:
        motion = "".join(digits)
    if kind == "renda":
        return f"{buttons} mash".strip(), pks
    if kind == "hold":
        return f"[{buttons}] release" if buttons else "", pks
    if buttons == "P/K":
        buttons = "any button"
    return (f"{motion}+{buttons}" if motion and buttons else motion or buttons).strip(), pks


def parse_command_infos(stripped: str, defs: _Defs, funcs: Optional[Dict[str, CFunc]] = None) -> List[CommandInfo]:
    """Every `com_*[]` array with the checker that reads it and the pl_sp_type it starts.

    An array whose slot 2 is 0 gets its type from the function that calls the checker (`pl_w->pl_sp_type = ...`);
    one that sets none is a command throw (`sp_type` None).

    With the functions given, an array that is named nowhere but in its own definition is left out: it is `static`, so no
    checker reads it and no input starts its move (Psylocke's `com_chouhatsu`, `src/s_pl08.c:53`, where the taunt is
    `pl_chouhatsu_ck`, `src/s_pl08.c:258`).
    """
    calls: Dict[str, Tuple[str, str]] = {}
    sets: Dict[str, str] = {}
    for fname, fn in (funcs or {}).items():
        text = fn.text
        for m in _CHECK_CALL_RE.finditer(text):
            calls.setdefault(m.group(2), (m.group(1), fname))
            if m.group(2) not in sets:
                # the type the function sets after a successful check (first assignment that follows the call)
                tail = text[m.end():]
                nxt = _CHECK_CALL_RE.search(tail)
                seg = tail[: nxt.start()] if nxt else tail
                s = _SP_TYPE_SET_RE.search(seg)
                if s:
                    sets[m.group(2)] = s.group(1)
    out: List[CommandInfo] = []
    for m in _COM_RE.finditer(stripped):
        name = m.group(1)
        if funcs and m.group(0).lstrip().startswith("static") and len(re.findall(rf"\b{name}\b", stripped)) == 1:
            continue  # read by nothing
        items = [t.strip() for t in m.group(2).split(",") if t.strip()]
        if len(items) < 5:
            continue
        window_s, flags, spsym = items[0], items[1], items[2]
        try:
            window = int(window_s, 0)
        except ValueError:
            window = 0
        kind, fname = calls.get(name, ("nml", ""))
        sym = spsym
        sp_type: Optional[int] = defs.values.get(sym)
        if sp_type is None:
            try:
                sp_type = int(sym, 0)
                sym = ""  # a number, not a symbol
            except ValueError:
                sp_type = None
        if sp_type is not None and sym == "" and sp_type == 0:
            sp_type = None  # slot 2 is 0: the calling function sets pl_sp_type
        if sp_type is None and name in sets:
            sp_type = defs.values.get(sets[name])
            sym = sets[name]
        keys = [[p.strip() for p in k.split("|")] for k in items[4:]]
        notation, pks = _format_command(kind, window, flags, keys)
        out.append(
            CommandInfo(name, kind, sp_type, sym, notation, pks, "COM_HYPER" in flags, "COM_AIR" in flags, fname, window, "COM_GROUND" in flags)
        )
    return out


_TWIN_RE = re.compile(r"^(air )?(\d+)\+([PK]{1,2})$")


def _parse_commands(
    stripped: str,
    defs: _Defs,
    funcs: Optional[Dict[str, CFunc]] = None,
    alts: Optional[Dict[int, List[str]]] = None,
    include: Optional[Callable[[str], bool]] = None,
) -> Dict[int, Tuple[str, Set[int], bool, bool]]:
    """sp_type -> (notation, valid atck_pk values, is_hyper, is_air).

    Several `com_*` arrays can set the same `pl_sp_type` (Dhalsim's four teleports: 623/421 with punches or
    kicks). The first one is the move's command. A later one of the same shape (stick digits plus a button
    group, same air/hyper kind) is recorded in `alts` and widens the valid buttons; any other one is dropped.
    `include` (a `com_*` array name -> bool) leaves out the arrays that do not apply, e.g. those of another form.
    """
    out: Dict[int, Tuple[str, Set[int], bool, bool]] = {}
    for c in parse_command_infos(stripped, defs, funcs):
        if c.sp_type is None or (include is not None and not include(c.name)):
            continue
        notation = f"air {c.notation}" if c.is_air and c.notation else c.notation
        first = out.get(c.sp_type)
        if first is None:
            out[c.sp_type] = (notation, set(c.pks), c.is_hyper, c.is_air)
        elif (
            alts is not None
            and _TWIN_RE.match(first[0])
            and _TWIN_RE.match(notation)
            and first[2] == c.is_hyper
            and first[3] == c.is_air
            and notation != first[0]
            and notation not in alts.setdefault(c.sp_type, [])
        ):
            alts[c.sp_type].append(notation)
            out[c.sp_type] = (first[0], first[1] | set(c.pks), first[2], first[3])
    return out


def _twin_commands(
    first: Tuple[str, Set[int], bool, bool],
    others: Sequence[Tuple[int, Tuple[str, Set[int], bool, bool]]],
    alts: List[str],
    compared: Callable[[int], bool],
) -> Tuple[str, Set[int], bool, bool]:
    """The command of a routine that several `pl_sp_type`s run, widened by the command of another of its types that has the
    same motion with the other button group (`214+P` and `214+K`) and the same air/hyper kind: it is added to `alts` and its
    buttons to the valid ones. Silver Samurai's `pl2f_sp_elem_p` and `pl2f_sp_elem_k` both run `sp_elem_k`
    (`src/s_pl2f.c:82,241,254,884`), which reads the button only to pick the element (`src/s_pl2f.c:1671-1674`). A type the
    file compares (`compared`, a `pl_sp_type == type` test such as `src/s_pl1f.c:2110`) runs code of its own, so it stays
    a move apart. When the file compares the first command's own type, every other type runs the other branch of that test,
    so none is joined: Servbot's `sp_engo` sets the punch's pieces under `if( pl_w->pl_sp_type == pl3a_sp_engo )` and the
    kick's in its `else` (`src/s_pl3a.c:1509-1515`)."""
    m0 = _TWIN_RE.match(first[0])
    if not m0 or any(c is first and compared(t) for t, c in others):
        return first
    pks = set(first[1])
    for t, c in others:
        m = _TWIN_RE.match(c[0])
        if c is first or not m or c[2] != first[2] or c[3] != first[3] or compared(t):
            continue
        if m.group(1) != m0.group(1) or m.group(2) != m0.group(2) or m.group(3)[0] == m0.group(3)[0]:
            continue
        if c[0] not in alts:
            alts.append(c[0])
            pks |= set(c[1])
    return (first[0], pks, first[2], first[3])


def _sp_type_compared(stripped: str, defs: _Defs, sp_type: int) -> bool:
    """Whether a line of the file compares `pl_sp_type` with the type's symbol (`== pl1f_sp_cheer_k`, `!= ...`)."""
    sym = (defs.sp_by_value.get(sp_type) or ("", ""))[0]
    if not sym:
        return True  # an unnamed type cannot be told apart: treat it as compared
    n = re.escape(sym)
    return re.search(rf"(?:[!=]=\s*{n}\b|\b{n}\s*[!=]=)", stripped) is not None


def _parse_sp_table(raw: str, stripped: str) -> Tuple[List[List[str]], List[str]]:
    """Rows of routine names indexed by pl_sp_type, plus the trailing comments of the first row."""
    tables = parse_tables(stripped, raw)
    tbl = tables.get("pl_sp_tbl") or tables.get("sp_atck_jmp")
    if tbl is None:
        m = re.search(r"\b(\w+)\s*(?:\[[^\]]*\]\s*)?\[\s*(?:\w+\s*->\s*)?pl_sp_type\s*\]", stripped)
        if m:
            tbl = tables.get(m.group(1))
    if tbl is None:
        return [], []
    cmts = tbl.entry_comments[0] if tbl.entry_comments and tbl.entry_comments[0] else []
    return tbl.rows, cmts


def _clean_table_comment(cmt: str) -> str:
    return re.sub(r"^\s*\d+\s*", "", cmt).strip()


# ---------------------------------------------------------------------------
# Move derivation
# ---------------------------------------------------------------------------


@dataclass
class _Src:
    path: Path
    stripped: str
    funcs: Dict[str, CFunc]
    tables: Dict[str, CTable]
    int_tables: Dict[str, list] = field(default_factory=dict)  # file-level integer tables (see `parse_int_tables`)


_src_cache: Dict[Tuple[str, float], _Src] = {}


def _load_src(path: Path) -> Optional[_Src]:
    if not path.exists():
        return None
    key = (str(path), path.stat().st_mtime)
    hit = _src_cache.get(key)
    if hit is not None:
        return hit
    src = _src_from_text(path.read_text(encoding="utf-8", errors="replace"), path)
    _src_cache[key] = src
    return src


def _src_from_text(raw: str, path: Path = Path("<text>")) -> _Src:
    """A source file read from its text: what `_load_src` reads, and what a test gives as a routine of its own."""
    stripped = strip_comments(raw)
    funcs = parse_functions(stripped)
    # the tables outside any function (a function's own `static` tables are read when it is walked)
    outside = stripped.split("\n")
    for fn in funcs.values():
        for ln, _ in fn.lines:
            outside[ln - 1] = ""
    return _Src(path, stripped, funcs, parse_tables(stripped, raw), parse_int_tables("\n".join(outside)))


@dataclass
class _Collected:
    events: List[Event] = field(default_factory=list)
    effect_events: List[Tuple[Event, str]] = field(default_factory=list)  # (event, effect prefix)
    funcs_seen: List[str] = field(default_factory=list)
    texts: Dict[str, str] = field(default_factory=dict)  # function -> body text (for version usage)
    unread_chars: Set[Tuple[str, int]] = field(default_factory=set)  # the fighter's `pl_char_set` calls the walk ran and could not read
    missing_idx: Set[int] = field(default_factory=set)  # values the move gives a `start` field whose jump-table entry the walk did not visit
    open_dispatch: bool = False  # the move gives a `start` field a value the walk cannot read: a table call on it may take any entry


def _dfs_collect(
    roots: Sequence[str],
    src: _Src,
    defs: _Defs,
    combos: Sequence[Ver],
    extra: Optional[Dict[str, Sequence[int]]] = None,
    bindings: Optional[Dict[str, Sequence[int]]] = None,
    effect_prefix: str = "",
    depth: int = 0,
    visited_effects: Optional[Set[Tuple]] = None,
    form_env: Optional[Dict[str, int]] = None,
    read_tables: bool = True,
    sp_type: Optional[int] = None,
    level_map: Optional[Dict[Ver, int]] = None,
    stance: Optional[str] = None,
    start: Optional[Dict[str, int]] = None,
    more_idx: Optional[Set[int]] = None,
    standard: bool = True,
) -> _Collected:
    """With `form_env` (the character's form, as `{field: value}`) the walk follows only what that form runs: branches
    on the field are decided, and a function is visited only when a line that runs names it.

    `stance` ("ground", "crouch" or "air") is the stance the move starts in: the fighter's tests of it are decided (see
    `FunctionWalker`), and a function is visited only when a line that runs names it. The effects the move spawns are walked
    without it. `start` (`{"routine_2": 0}`) gives fighter fields their value at the start: a jump-table call indexed by one
    takes the entry of the value the walk knows there, plus `more_idx`. A value the move gives the field later whose entry the
    walk did not visit goes into `missing_idx` (the caller walks again with it in `more_idx`).

    `sp_type` is the `pl_sp_type` of the move walked and `level_map` the `atck_level` its command check enters it with (see
    `FunctionWalker`); `read_tables` false keeps the walk from reading a hit row out of a table (the level is not known).

    `standard` false makes the walk follow the `pl_w->team_type == 3` branches too (`_derive_move` reads what only they reach)."""
    walker = FunctionWalker(
        defs.values, combos, extra, form_env, src.int_tables if form_env else None,
        atck_tables=src.int_tables if read_tables else None, sp_type=sp_type, level_map=level_map, stance=stance, start=start, standard=standard,
    )
    out = _Collected()
    visited: Set[str] = set()
    visited_effects = visited_effects if visited_effects is not None else set()
    more = set(more_idx or ())

    def fixed(name: str) -> Optional[Dict[Tuple[int, str, str], Set[int]]]:
        # the jump-table calls of `name` whose index the walk knows (`FunctionWalker.dispatch`)
        if not start:
            return None
        return {k: vals | more for k, vals in walker.dispatch.items() if vals is not None and walker.dispatch_fn.get(k) == name}

    def visit(name: str) -> None:
        if name in visited or name not in src.funcs:
            return
        visited.add(name)
        fn = src.funcs[name]
        out.funcs_seen.append(name)
        out.texts[name] = fn.text
        evs = walker.walk(fn)
        for ev in evs:
            if ev.kind == "spawn" and depth < 3:
                _resolve_spawn(ev, src, defs, out, depth, visited_effects, standard, read_tables, level_map)
            if effect_prefix:
                out.effect_events.append((ev, effect_prefix))
            else:
                out.events.append(ev)
        live = walker.live.get(name, set()) if form_env or stance else None
        for child in referenced_functions(fn, src.funcs, src.tables, bindings, live, fixed(name)):
            visit(child)

    for r in roots:
        visit(r)
    out.unread_chars = set(walker.unread_chars)
    for f, values in walker.assigned.items():
        if None in values and any(vals is not None for vals in walker.dispatch.values()):
            out.open_dispatch = True
        for key, vals in walker.dispatch.items():
            if vals is None:
                continue
            owner = src.funcs[walker.dispatch_fn[key]]
            for j in {v for v in values if v is not None} - vals - more:
                if any(t not in visited for t in referenced_functions(owner, src.funcs, src.tables, None, {key[0]}, {key: {j}})):
                    out.missing_idx.add(j)
    return out


def _set_params(head: str) -> List[str]:
    """The parameter names of a set function after its first one (the owner's work), in order, from its header line
    (`CFunc.head`): `void *shl1b_00_set( PLAYER_WORK *pl_w, Uint8 a, Uint8 b )` gives `["a", "b"]`, the names whose values
    are a spawn's `args`. Empty when the header cannot be read."""
    m = re.search(r"\(([^)]*)\)", head or "")
    if not m:
        return []
    names = []
    for part in m.group(1).split(",")[1:]:
        w = re.findall(r"[A-Za-z_]\w*", part)
        if not w:
            return []
        names.append(w[-1])
    return names


def _resolve_spawn(
    ev: Event,
    src: _Src,
    defs: _Defs,
    out: _Collected,
    depth: int,
    visited: Set[Tuple],
    standard: bool = True,
    read_tables: bool = True,
    level_map: Optional[Dict[Ver, int]] = None,
) -> None:
    """Walk the shot or effect that `ev` spawns. The shot reads its owner's `atck_level` (Omega Red's coil shot takes
    `shl30_01_atck_no[pl_w->atck_level]`, `src/shl30_01.c:458`), so it is walked with the level the command check enters the
    move with (`level_map`), and reads no hit row from a table when that level is not known (`read_tables`)."""
    m = re.match(r"^((?:shl|pls)[0-9a-fA-F]{2}_[0-9a-fA-F]{2})", ev.name)
    if not m:
        return
    prefix = m.group(1)
    eff_src = _load_src(src.path.parent / f"{prefix}.c")
    if eff_src is None or ev.name not in eff_src.funcs:
        return
    key = (ev.name, ev.args, ev.ver)
    if key in visited:
        return
    visited.add(key)
    set_fn = eff_src.funcs[ev.name]
    text = set_fn.text
    # which `type` / `sub_type` values does this spawn create?
    params = _set_params(set_fn.head)
    types: Optional[List[int]] = None
    lits: List[int] = []
    unresolved = False
    for tm in re.finditer(r"->\s*type\s*=\s*([^;]+);", text):
        rhs = tm.group(1).strip()
        if re.fullmatch(r"0[xX][0-9a-fA-F]+|\d+", rhs):
            lits.append(int(rhs, 0))
        elif ev.args:
            idx = params.index(rhs) if rhs in params else 0
            if idx < len(ev.args):
                lits.append(ev.args[idx])
            else:
                unresolved = True
        else:
            unresolved = True
    if lits and not unresolved:
        types = sorted(set(lits))
    subs = sorted({int(x, 0) for x in re.findall(r"->\s*sub_type\s*=\s*(0[xX][0-9a-fA-F]+|\d+)\s*;", text)})
    # a `sub_type` the set function copies from one of its parameters is the spawn's argument for it: Yun's kick shot is
    # `shl1b_00_set( pl_w, 4, 2 )` and the set function does `ew->sub_type = b ;` (`src/s_pl1b.c:1263`, `src/shl1b_00.c:21-29`).
    # Any other `sub_type` assignment (a loop counter) leaves the literal reading as it was.
    sub_vals: List[int] = []
    for sm in re.finditer(r"->\s*sub_type\s*=\s*([^;]+);", text):
        rhs = sm.group(1).strip()
        if re.fullmatch(r"0[xX][0-9a-fA-F]+|\d+", rhs):
            sub_vals.append(int(rhs, 0))
        elif rhs in params and params.index(rhs) < len(ev.args):
            sub_vals.append(ev.args[params.index(rhs)])
        else:
            sub_vals = []
            break
    if sub_vals:
        subs = sorted(set(sub_vals))
    extra: Dict[str, Sequence[int]] = {}
    bindings: Dict[str, Sequence[int]] = {}
    if types is not None:
        extra["type"] = types
        bindings["type"] = types
    if subs:
        extra["sub_type"] = subs
        bindings["sub_type"] = subs
    wf = re.search(r"work_func\s*=\s*(\w+)\s*;", text)
    if not wf:
        return
    sub = _dfs_collect(
        [wf.group(1)],
        eff_src,
        defs,
        [ev.ver],
        extra=extra,
        bindings=bindings,
        effect_prefix=prefix,
        depth=depth + 1,
        visited_effects=visited,
        standard=standard,
        read_tables=read_tables,
        level_map=level_map,
    )
    out.effect_events.extend(sub.effect_events)
    for fnm in sub.funcs_seen:
        out.funcs_seen.append(fnm)
    out.texts.update(sub.texts)


def _version_set(uses_level: bool, uses_pk: bool, pks: Set[int]) -> Tuple[List[Version], List[Ver]]:
    """The strengths this move can be performed with, and the (level, pk) combos to simulate."""
    pk_vals = sorted(pks) if pks else [0, 1]
    combos: List[Ver] = [(lv, pk) for lv in (0, 1) for pk in pk_vals]
    versions: List[Version] = []
    if not uses_level and not uses_pk:
        versions.append(Version("*", "All versions", tuple(combos)))
        return versions, combos
    pk_name = {0: "P", 1: "K"}
    if uses_pk and len(pk_vals) > 1:
        # punch and kick are different versions
        if uses_level:
            for pk in pk_vals:
                for lv in (0, 1):
                    key = ("H" if lv else "L") + pk_name[pk]
                    label = f"{'Heavy' if lv else 'Light'} {'Punch' if pk == 0 else 'Kick'} ({key})"
                    versions.append(Version(key, label, ((lv, pk),)))
        else:
            for pk in pk_vals:
                versions.append(Version(pk_name[pk], "Punch" if pk == 0 else "Kick", tuple(c for c in combos if c[1] == pk)))
        return versions, combos
    # strength only (or the button type is fixed by the command)
    for lv in (0, 1):
        cs = tuple(c for c in combos if c[0] == lv)
        if len(pk_vals) == 1:
            btn = ("H" if lv else "L") + pk_name[pk_vals[0]]
            label = f"{'Heavy' if lv else 'Light'} {'Punch' if pk_vals[0] == 0 else 'Kick'} ({btn})"
            versions.append(Version(btn, label, cs))
        else:
            versions.append(Version("H" if lv else "L", "Heavy (HP/HK)" if lv else "Light (LP/LK)", cs))
    return versions, combos


def _version_key_for_combo(versions: Sequence[Version], combo: Ver) -> str:
    for v in versions:
        if combo in v.combos:
            return v.key
    return "*"


def _ck_level_map(src: _Src, defs: _Defs, ck_name: str) -> Optional[Dict[Ver, int]]:
    """The `atck_level` the command check `ck_name` enters the move with, per (level, pk) of the pressed button.

    Omega Red's `coil_ck` turns a heavy punch into 1 and a light one into 2 (`s_pl30.c:155-159`) before the move indexes its tables
    with it. `{}` when the check never assigns it (the move gets the button's own level), `None` when it does and the value cannot
    be read: a value that depends on something the walk does not know, two different values for one button, or an assignment in a
    routine the check calls."""
    fn = src.funcs.get(ck_name)
    if fn is None:
        return {}
    combos: List[Ver] = [(lv, pk) for lv in (0, 1) for pk in (0, 1)]
    levels: Dict[Ver, Set[Optional[int]]] = {}
    for ev in FunctionWalker(defs.values, combos, track_level=True).walk(fn):
        if ev.kind == "level":
            levels.setdefault(ev.ver, set()).add(None if ev.name == "unknown" else ev.value)
    called = [fn.name]
    for name in called:  # the routines of the same file the check calls (and theirs)
        for callee in referenced_functions(src.funcs[name], src.funcs, src.tables):
            if callee not in called:
                called.append(callee)
    if any(re.search(r"\batck_level\s*=(?!=)", src.funcs[n].text) for n in called[1:]):
        return None
    out: Dict[Ver, int] = {}
    for ver, vals in levels.items():
        if len(vals) != 1 or None in vals:
            return None
        out[ver] = next(iter(vals))  # type: ignore[arg-type]
    return out


def _entry_type_and_levels(src: _Src, defs: _Defs, sp_types: Sequence[int]) -> Tuple[Optional[int], Optional[Dict[Ver, int]]]:
    """The `pl_sp_type` the entry is walked for and the `atck_level` map of its command check (`_ck_level_map`).

    The type is the first of the move's `pl_sp_type`s that has a command: it is the command the entry lists (Gambit's Cajun Slash
    is types 3 and 8, and 8 is the two-button form). A move with no command (an assist's) keeps its first type and the button's own level."""
    infos = [c for c in parse_command_infos(src.stripped, defs, src.funcs) if c.sp_type is not None]
    for t in sp_types:
        cmd = next((c for c in infos if c.sp_type == t), None)
        if cmd is not None:
            return t, _ck_level_map(src, defs, cmd.func) if cmd.func else {}
    return (sp_types[0] if sp_types else None), {}


_ROUTINE_2_SET_RE = re.compile(r"\bpl_w\s*->\s*routine_2\s*=(?!=)\s*([^;]+);")
_ROUTINE_2_STEP_RE = re.compile(r"\bpl_w\s*->\s*routine_2\s*(?:\+\+|--|[-+*/%&|^]=)|(?:\+\+|--)\s*pl_w\s*->\s*routine_2\b")


def _routine_2_value(rhs: str, defs: _Defs) -> Optional[int]:
    """The value of `pl_w->routine_2 = rhs`, where `rhs` may chain further assignments (`pl_w->routine_3 = 0`): the last
    operand, a number or a constant (`PL_NORM`, `include/pl_def.h:62`). None for anything else."""
    last = rhs.split("=")[-1].strip()
    if not re.fullmatch(r"0[xX][0-9a-fA-F]+|\d+|[A-Z_][A-Z0-9_]*", last):
        return None
    try:
        return c_eval(last, {**defs.pl_values, **defs.values})
    except Unknown:
        return None


_CONTROL_RE = re.compile(r"\b(?:if|else|for|while|do|switch|case|default)\b")
_PERSONAL_SWITCH_RE = re.compile(r"\bswitch\s*\(\s*pl_w\s*->\s*pl_personal\s*\)\s*\{")
_STANCE_SET_RE = re.compile(r"\bpl_w\s*->\s*pl_stance\s*=(?!=)\s*([^;]+);")


def assist_start(src: "_Src", defs: _Defs, char_id: int, personal: int) -> Optional[Tuple[str, Optional[int]]]:
    """(stance, routine_2) the partner starts the assist move of slot `personal` (0 alpha, 1 beta, 2 gamma) with.

    The partner lands and `act_change_assist_move` sets `pl_w->pl_stance = STANCE_STAND ;` before it calls the character's
    `plXX_sp_assist` (`src/pl_main.c:1682,1690`; slot 18, `TBL_SP_ASSIST`, `include/pl_work.h:511`). That routine sets
    `routine_2` (`pl_w->routine_2 = pl_w->routine_3 = pl_w->routine_1 = PL_NORM ;`, `src/s_pl0c.c:3036`), and in the case of
    the slot may set it again (Hulk's gamma `pl_w->routine_2 = 1 ;`, `src/s_pl0d.c:2558`) or set the stance (Mega Man's
    buster `pl_w->pl_stance = STANCE_STAND ;`, `src/s_pl1c.c:4483`). The stance is "ground" for `STANCE_STAND`, "crouch"
    or "air" for the others. routine_2 is None when the routine gives it no number. The result is None when the routine is
    not read with certainty: no routine, an assignment of either field under an `if` or in a block other than the
    `switch( pl_w->pl_personal )` and its cases, a stance it does not name, or a case it cannot find."""
    fn = src.funcs.get("pl%02x_sp_assist" % char_id)
    if fn is None:
        return None
    text = fn.text
    lines = text.split("\n")
    m = _PERSONAL_SWITCH_RE.search(text)
    picked: List[str] = []
    if m is None:
        picked = lines
    else:
        start = text.count("\n", 0, m.start())
        depth = 0
        end = None
        for i in range(start, len(lines)):
            depth += lines[i].count("{") - lines[i].count("}")
            if depth == 0 and i > start:
                end = i
                break
        if end is None:
            return None
        if start and is_control_header(lines[start - 1].strip()):
            return None  # the whole switch is the statement of a braceless `if`, `else`, `for` or `while`
        cases: List[str] = []
        taking = False
        returned = False
        for line in lines[start + 1 : end]:
            labels = re.findall(r"\bcase\s+(\w+)\s*:", line)
            if labels or re.match(r"^\s*default\s*:", line):
                taking = taking or str(personal) in labels
                if taking and re.sub(r"^\s*(?:(?:case\s+\w+|default)\s*:\s*)+", "", line).strip():
                    return None  # a statement on the label's line
                continue
            if not taking:
                continue
            body = line.strip()
            if re.match(r"^break\s*;$", body) and not (cases and is_control_header(cases[-1].strip())):
                break
            if re.search(r"\bbreak\b|\bgoto\b", body):
                return None  # a `break` that is not a line of its own, a conditional `break`, or a jump
            cases.append(line)
            if re.match(r"^return\b", body) and not is_control_header(cases[-2].strip() if len(cases) > 1 else ""):
                returned = True  # nothing after the switch runs
                break
        if not cases:
            return None
        picked = lines[:start] + cases + ([] if returned else lines[end + 1 :])
    stance = "ground"
    routine: Optional[int] = None
    depth = 0
    prev = ""
    may_exit = False  # an earlier line may have returned: what follows may not run
    for line in picked:
        body = line.strip()
        if not body:
            continue
        found = [x.start() for x in (_ROUTINE_2_SET_RE.search(body), _STANCE_SET_RE.search(body), _ROUTINE_2_STEP_RE.search(body)) if x]
        if found:
            before = body[: min(found)]
            if may_exit or depth + before.count("{") - before.count("}") > 1 or _CONTROL_RE.search(before) or is_control_header(prev):
                return None
        rt = re.search(r"\breturn\b", body)
        if rt and (_CONTROL_RE.search(body[: rt.start()]) or is_control_header(prev) or depth > 1):
            may_exit = True
        depth += body.count("{") - body.count("}")
        for r in _ROUTINE_2_SET_RE.finditer(body):
            routine = _routine_2_value(r.group(1), defs)
        if _ROUTINE_2_STEP_RE.search(body):
            routine = None
        for r in _STANCE_SET_RE.finditer(body):
            name = r.group(1).strip()
            if name not in _STANCE_OF:
                return None
            stance = _STANCE_OF[name]
        prev = body
    return stance, routine


def assist_air(
    move: MoveEntry, start: Optional[Tuple[str, Optional[int]]], checks: Optional[Dict[str, Optional[int]]] = None
) -> Optional[bool]:
    """The `air` argument of `states_for` and `primary_hit` for the assist that starts `move` with `start` (`assist_start`).

    The assist runs what a command of the same stance runs when it starts the move in the same stance and with the same
    `routine_2` as that command's check. `checks` holds those values (`_start_routine_2`) for the sp type the assist sets;
    None takes the move's (`move.start_routine_2`). Spider-Man's Web Swing gets `PL_NORM` from both `pl0c_sp_assist` and its
    check (`src/s_pl0c.c:3036`), so the assist plays the ground branch of `swing_init`. Cyclops's Optic Blast groups five sp
    types, and the check of one, `catch_com_ck`, gives no value; the assist sets `pl06_sp_blast` (`src/s_pl06.c:2846`), whose
    `blast_ck` gives 0 (`src/s_pl06.c:177`). The result is None, every stance, when the start is unknown, is a crouch, or
    gives a `routine_2` the command does not: Hulk's gamma sets `pl_w->routine_2 = 1 ;` (`src/s_pl0d.c:2558`) while
    `charge_ck` sets it only when `!pl_w->team_no` (`src/s_pl0d.c:131`)."""
    if start is None or start[0] not in ("ground", "air") or start[1] is None:
        return None
    stance, routine = start
    if (move.start_routine_2 if checks is None else checks).get(stance) != routine:
        return None
    return stance == "air"


def _routine_2_fixed(texts: Sequence[str], defs: _Defs) -> bool:
    """The move's own routines (`texts`) never count `pl_w->routine_2` and give it numbers only, so the value it starts with
    picks one routine for the whole move (`sp_soul_jmp[pl_w->routine_2]`, `src/s_pl03.c:1446`). A move that counts its phases
    with it (`shienbu_init`, `src/s_pl14.c:1335`) runs every entry of its table in turn."""
    for t in texts:
        if _ROUTINE_2_STEP_RE.search(t):
            return False
        if any(_routine_2_value(m.group(1), defs) is None for m in _ROUTINE_2_SET_RE.finditer(t)):
            return False
    return True


def _check_routine_2(src: _Src, defs: _Defs, name: str) -> Optional[int]:
    """The `routine_2` a command check routine starts the move with: `soul_ck` 0 and `jsoul_ck` 1 (`src/s_pl03.c:152,170`).
    None when the check sets none, sets two different values, sets one under a condition, counts it, or calls a routine of
    the file that sets it."""
    fn = src.funcs.get(name)
    if fn is None:
        return None
    called = [name]
    for n in called:
        for callee in referenced_functions(src.funcs[n], src.funcs, src.tables):
            if callee not in called:
                called.append(callee)
    if any(_ROUTINE_2_SET_RE.search(src.funcs[n].text) or _ROUTINE_2_STEP_RE.search(src.funcs[n].text) for n in called[1:]):
        return None
    if _ROUTINE_2_STEP_RE.search(fn.text):
        return None
    values: Set[Optional[int]] = set()
    depth = 0
    prev = ""
    for ln, text in fn.lines:
        for m in _ROUTINE_2_SET_RE.finditer(text):
            before = text[: m.start()]
            # the assignment is a plain statement of the function's own block: no other block (`if`, `switch`, `for`, a bare
            # `{`), no control keyword before it on its line, and no braceless header on the line before
            if depth + before.count("{") - before.count("}") != 1 or _CONTROL_RE.search(before) or is_control_header(prev):
                return None
            values.add(_routine_2_value(m.group(1), defs))
        depth += text.count("{") - text.count("}")
        if text.strip():
            prev = text.strip()
    return next(iter(values)) if len(values) == 1 else None


def _start_routine_2(src: _Src, defs: _Defs, sp_types: Sequence[int]) -> Dict[str, Optional[int]]:
    """{"ground": value, "air": value}: the `routine_2` the move starts with from a ground command and from an air command,
    read from their check routines (`_check_routine_2`). A command with COM_GROUND counts for the ground, one with COM_AIR for
    the air, one with neither for both. A stance whose checks give no value, or two values, gets None."""
    infos = [c for c in parse_command_infos(src.stripped, defs, src.funcs) if c.sp_type is not None and c.sp_type in sp_types]
    out: Dict[str, Optional[int]] = {}
    for stance in ("ground", "air"):
        values = {
            _check_routine_2(src, defs, c.func) if c.func else None
            for c in infos
            if not (c.is_air if stance == "ground" else c.is_ground)
        }
        out[stance] = next(iter(values)) if len(values) == 1 else None
    return out


def _derive_move(
    key: str,
    roots: Sequence[str],
    src: _Src,
    defs: _Defs,
    sp_types: List[int],
    command: Tuple[str, Set[int], bool, bool],
    form_env: Optional[Dict[str, int]] = None,
) -> MoveEntry:
    notation, pks, is_hyper, _is_air = command
    # first pass over all four strengths to see whether the move cares about the buttons at all
    probe_combos: List[Ver] = [(lv, pk) for lv in (0, 1) for pk in sorted(pks or {0, 1})]
    sp_type, level_map = _entry_type_and_levels(src, defs, sp_types)
    walk_kw = dict(form_env=form_env, read_tables=level_map is not None, sp_type=sp_type, level_map=level_map)
    texts_probe = _dfs_collect(roots, src, defs, probe_combos, **walk_kw)
    all_text = "\n".join(texts_probe.texts.values()) + "\n".join(t for t in texts_probe.texts.values())
    # include projectile code as well
    uses_level = "atck_level" in all_text
    uses_pk = "atck_pk" in all_text
    versions, combos = _version_set(uses_level, uses_pk, pks)
    col = texts_probe if combos == probe_combos else _dfs_collect(roots, src, defs, combos, **walk_kw)

    move = MoveEntry(key=key, name="", command=notation, sp_types=list(sp_types), versions=versions)
    move.kind = "Hyper" if is_hyper else "Special"
    move.funcs_seen = list(col.funcs_seen)
    if level_map:
        for v in versions:
            levels = {level_map.get(c, c[0]) for c in v.combos}
            if len(levels) == 1:
                move.version_levels[v.key] = next(iter(levels))
    move.hit_from_mark = any(re.search(r"\batck_no\s*=\s*pl_w\s*->\s*cg_flag1\s*;", t) for t in col.texts.values())
    # a command grab (`pl_catch_ck` and `Char_Catch` states: the shungoku of Sakura, Rogue and Akuma) is not a move that freezes
    # the game and then does nothing: its busy time is the dash plus the catch's own animations, with no freeze added
    move.super_freeze = any(re.search(r"\bpl_hyper_(?:start|flash)\s*\(", t) for t in col.texts.values()) and not any(
        re.search(r"\bpl_catch_ck\s*\(", t) for t in col.texts.values()
    )

    states: Dict[Tuple[int, int], StateInfo] = {}
    hit_infos: Dict[int, HitInfo] = {}
    timers: Dict[Tuple[str, int, str], CodeTimer] = {}
    vercode_lines: Dict[Tuple[str, int], str] = {}
    dead: Dict[str, Set[int]] = {}

    def overwritten(name: str) -> Set[int]:
        if name not in dead:
            dead[name] = _overwritten_atck(src.funcs[name], set(src.funcs)) if name in src.funcs else set()
        return dead[name]

    def process(
        events: List[Tuple[Event, bool, str]],
        states: Dict[Tuple[int, int], StateInfo],
        hit_infos: Dict[int, HitInfo],
        timers: Dict[Tuple[str, int, str], CodeTimer],
        vercode_lines: Dict[Tuple[str, int], str],
    ) -> None:
        events = [e for e in events if not (e[0].kind == "atck" and not e[1] and e[0].line in overwritten(e[0].func))]
        # per (func, version) hit ids assigned inside that function
        fn_atcks: Dict[Tuple[str, str, Ver], List[Tuple[int, int]]] = {}
        for ev, is_eff, pref in events:
            if ev.kind == "atck":
                fn_atcks.setdefault((pref, ev.func, ev.ver), []).append((ev.line, ev.value))
        carried: Dict[Tuple[str, Ver], int] = {}
        for ev, is_eff, pref in events:
            vkey = _version_key_for_combo(versions, ev.ver)
            if ev.kind == "atck":
                carried[(pref, ev.ver)] = ev.value
                hi = hit_infos.setdefault(ev.value, HitInfo(ev.value, effect=True))
                hi.versions.add(vkey)
                if not is_eff:
                    hi.effect = False  # also assigned by the fighter himself
            elif ev.kind == "char" and ev.group >= 0:
                if ev.obj not in ("pl_w", "ew", "pw", "w", "") and not is_eff:
                    continue
                ref = (ev.group, ev.value)
                st = states.get(ref)
                if st is None:
                    st = StateInfo(ev.group, ev.value, effect=is_eff)
                    states[ref] = st
                if ev.func not in st.funcs:
                    st.funcs.append(ev.func)
                if ev.tag and not st.tags:
                    st.tags = ev.tag
                st.versions.add(vkey)
                own = [v for _, v in fn_atcks.get((pref, ev.func, ev.ver), [])]
                if not own and (pref, ev.ver) in carried:
                    own = [carried[(pref, ev.ver)]]
                if own:
                    ordered = _order_hits(own, defs)
                    cur = st.hits.setdefault(vkey, [])
                    for h in ordered:
                        if h not in cur:
                            cur.append(h)
            elif ev.kind == "timer":
                k = (ev.func, ev.line, ev.name)
                t = timers.setdefault(k, CodeTimer(ev.func, ev.line, ev.name, {}, ev.text))
                t.values[vkey] = ev.value
            elif ev.kind == "vercode" and not is_eff:
                vercode_lines[(ev.func, ev.line)] = ev.text

    def tagged(c: _Collected) -> List[Tuple[Event, bool, str]]:
        # keep fighter events first (in walk order), then projectile events (in the order they were spawned)
        return [(e, False, "") for e in c.events] + [(e, True, p) for e, p in c.effect_events]

    process(tagged(col), states, hit_infos, timers, vercode_lines)
    move.start_routine_2 = _start_routine_2(src, defs, sp_types)

    def stance_walks(c: _Collected, standard: bool):
        """The walks of `c`'s move that start it in each stance its code tells apart (`_stance_states`): the states and hits each
        one reads, and whether each one read everything the walk of both branches read."""
        by_stance: Dict[str, Dict[Tuple[int, int], StateInfo]] = {}
        hits_by_stance: Dict[str, Dict[int, HitInfo]] = {}
        complete: Dict[str, bool] = {}
        own_texts = [src.funcs[n].text for n in c.funcs_seen if n in src.funcs]
        starts = move.start_routine_2 if _routine_2_fixed(own_texts, defs) else {}
        switch = [t for t in own_texts if re.search(r"\bswitch\s*\(\s*pl_w\s*->\s*pl_stance\s*\)", t)]
        differ = None not in (starts.get("ground"), starts.get("air")) and starts.get("ground") != starts.get("air")
        if any(_STANCE_TEST_RE.search(t) for t in c.texts.values()) or switch or differ:
            stances = ("ground", "air") + (("crouch",) if any(re.search(r"\bcase\s+STANCE_CROUCH\b", t) for t in switch) else ())
            for stance in stances:
                by_stance[stance] = {}
                hits_by_stance[stance] = {}
                seed = starts.get("air" if stance == "air" else "ground")
                start = {"routine_2": seed} if seed is not None else None
                more: Set[int] = set()
                for _ in range(4):
                    sc = _dfs_collect(roots, src, defs, combos, stance=stance, start=start, more_idx=more, standard=standard, **walk_kw)
                    if not sc.missing_idx - more:
                        break
                    more |= sc.missing_idx
                process(tagged(sc), by_stance[stance], hits_by_stance[stance], {}, {})
                # the walk read every state the walk of both branches read (`fang_init`, `src/s_pl0e.c:927-929`, sets `no` in a
                # chained assignment the walk cannot read: on the ground it never knows the state), and every routine the start's
                # `routine_2` can pick
                complete[stance] = not (sc.unread_chars - c.unread_chars) and not sc.open_dispatch and not (sc.missing_idx - more)
        return by_stance, hits_by_stance, complete

    by_stance, hits_by_stance, complete = stance_walks(col, True)
    if hits_by_stance:
        _stance_hits(hit_infos, hits_by_stance, complete)
    # what only a Variable Counter reaches: a walk that follows the `pl_w->team_type == 3` branches too, minus what the standard
    # walk found (`FunctionWalker`, `standard`)
    vc_states: List[StateInfo] = []
    if any(_VC_BRANCH_RE.search(t) for t in col.texts.values()):
        vcol = _dfs_collect(roots, src, defs, combos, standard=False, **walk_kw)
        vstates: Dict[Tuple[int, int], StateInfo] = {}
        vhits: Dict[int, HitInfo] = {}
        process(tagged(vcol), vstates, vhits, {}, {})
        v_by_stance, v_hits_by_stance, v_complete = stance_walks(vcol, False)
        if v_hits_by_stance:
            _stance_hits(vhits, v_hits_by_stance, v_complete)
        for hid, hi in vhits.items():
            if hid not in hit_infos:
                hi.vc_only = True
                hit_infos[hid] = hi
        vc_states = list(vstates.values())
        if v_by_stance:
            vc_states = _stance_states(vc_states, v_by_stance, v_complete)
    for hid, hi in hit_infos.items():
        sym, cmt = defs.at_by_value.get(hid, ("", ""))
        hi.sym = sym
        hi.note = cmt
        hi.variable_counter = "_vc_" in sym or "variable counter" in cmt.lower()
        move.hits.append(hi)
    # primary hit first
    move.hits.sort(key=lambda h: (h.variable_counter or h.vc_only, h.effect))
    move.states = list(states.values())
    if by_stance:
        move.states = _stance_states(move.states, by_stance, complete)
    _add_vc_states(move.states, vc_states)
    move.timers = sorted(timers.values(), key=lambda t: (t.line, t.field_name))
    if vercode_lines:
        for (fn, ln), text in sorted(vercode_lines.items(), key=lambda kv: kv[0][1])[:4]:
            move.notes.append(f"Light/Heavy (or Punch/Kick) also change behavior in code, e.g. {src.path.name}:{ln} `{text.strip().rstrip(';').strip()}`")
    return move


_VC_BRANCH_RE = re.compile(r"\bteam_type\s*[!=]=\s*3\b|\b3\s*[!=]=\s*pl_w\s*->\s*team_type\b")


def _add_vc_states(states: List[StateInfo], vc_states: List[StateInfo]) -> None:
    """Adds to `states` the states of `vc_states` (the walk that follows the Variable Counter's branches) that `states` lacks,
    marked `vc_only`, at the end; a state both walks play gains the hit rows the second walk gives it, after its own, for each
    version the first walk gave it rows. A version the first walk gave none gains none: the editor's hit sync takes a state's
    first row, and a Variable Counter's row would stand first (Ryu's fireball state 21:13 holds no row of its own, the shot
    plays row 48 and only the Variable Counter's branch gives 87, `src/shl00_00.c:21-26,83-85,213`). The move's hit list
    keeps the Variable Counter's row, marked (`HitInfo.vc_only`)."""
    have = {s.ref: s for s in states}
    for st in vc_states:
        cur = have.get(st.ref)
        if cur is None:
            st.vc_only = True
            states.append(st)
            have[st.ref] = st
            continue
        for vkey, ids in st.hits.items():
            row = cur.hits.get(vkey)
            if not row:
                continue
            row.extend(h for h in ids if h not in row)


_STANCE_TEST_RE = re.compile(r"\bpl_stance\s*[!=]=\s*STANCE_AIR\b|\bSTANCE_AIR\s*[!=]=\s*\w+\s*->\s*pl_stance\b")


def _stance_states(
    states: List[StateInfo],
    walks: Dict[str, Dict[Tuple[int, int], StateInfo]],
    complete: Dict[str, bool],
) -> List[StateInfo]:
    """The move's states with the stance each one is played in.

    `states` are those of the walk that follows both branches of every stance test; `walks` those of the walks that start the
    move standing ("ground"), in the air ("air") and, for a move with a `switch` on the stance, crouching ("crouch"). A state
    the air walk alone plays gets "air"; one the ground walks play and the air walk does not gets "ground", or "crouch" when
    the standing walk does not play it either. That holds when each walk that does not play it is complete (`complete`: it read
    every state the first walk read); any other state keeps `""`. A state the first walk lost (it follows both branches, so the
    second assignment of a variable hides the first: `webball_init`, `src/s_pl0c.c:1499-1520`) is added after the state that
    comes before it in its own walk."""
    out = list(states)
    have = {s.ref: s for s in out}
    for walk in walks.values():
        refs = list(walk)
        for i, ref in enumerate(refs):
            if ref in have:
                continue
            pos = 0
            for prev in reversed(refs[:i]):
                if prev in have:
                    pos = next(j for j, s in enumerate(out) if s is have[prev]) + 1
                    break
            out.insert(pos, walk[ref])
            have[ref] = walk[ref]
    for ref, st in have.items():
        played = {name for name, walk in walks.items() if ref in walk}
        if not played or len(played) == len(walks) or not all(complete[name] for name in walks if name not in played):
            continue
        if played == {"air"}:
            st.stance = "air"
        elif "air" not in played:
            st.stance = "ground" if "ground" in played else "crouch"
    return out


_ATCK_LINE_RE = re.compile(r"^pl_w\s*->\s*atck_no\s*=(?!=)[^;]*;$")
_ATCK_USE_RE = re.compile(
    r"[{}]|\b(?:pl_char_set2?|ef_char_set2?|return|break|case|default|goto|else|if|for|while|switch|do)\b|\b(?:shl|pls)[0-9a-fA-F]{2}_[0-9a-fA-F]{2}\w*_set\s*\(|\]\s*\(|\batck_no\b"
)


def _overwritten_atck(fn: CFunc, local: Set[str]) -> Set[int]:
    """The lines of `fn` whose `pl_w->atck_no = ... ;` a later one replaces before anything can use it.

    `jhadou_init` gives `atck_no` `atck_level + 68` and then `jhadou_atck_tbl[obj_flag][atck_level]` before its `pl_char_set`
    (`src/s_pl22.c:1860,1870-1872`): the hit is the second value. A line counts only when both assignments are whole lines under
    the same `if` blocks and every line between them is straight code that plays no animation, spawns no shot, calls no routine
    of the file (`local`), jumps nowhere, opens or closes no block, holds no `if`, `for`, `while`, `switch` or `do` (a braceless
    `if( c )` before the later assignment makes it conditional) and does not name `atck_no`, and the later assignment does not
    read `atck_no`. Any other shape keeps both."""
    plain = [(i, ln) for i, (ln, text) in enumerate(fn.lines) if _ATCK_LINE_RE.match(text.strip())]
    out: Set[int] = set()
    for (i, ln), (j, ln2) in zip(plain, plain[1:]):
        between = [text for _, text in fn.lines[i + 1 : j]]
        if any(_ATCK_USE_RE.search(t) for t in between):
            continue
        if re.search(r"\batck_no\b", fn.lines[j][1].split("=", 1)[1]):
            continue  # the later assignment reads the earlier value (`atck_no = atck_no + 1 ;`)
        if any(name in local for t in between for name in re.findall(r"\b([A-Za-z_]\w*)\s*\(", t)):
            continue
        if enclosing_guards(fn, ln) != enclosing_guards(fn, ln2):
            continue
        out.add(ln)
    return out


def _stance_hits(hits: Dict[int, HitInfo], walks: Dict[str, Dict[int, HitInfo]], complete: Dict[str, bool]) -> None:
    """Gives each hit the stance whose walk alone assigns it, by the rule of `_stance_states`, and adds the hits a stance walk
    finds that the walk of both branches lost: `webball_init` assigns `atck` 54 on the ground and 57 in the air and then
    `atck_no = atck_level + atck` once (`src/s_pl0c.c:1505,1518,1521`), so the walk of both branches keeps the last value, 57."""
    for walk in walks.values():
        for hid, hi in walk.items():
            if hid not in hits:
                hits[hid] = HitInfo(hid, set(hi.versions), effect=hi.effect)
    for hid, hi in hits.items():
        # a row the fighter assigns belongs to the walks where the fighter assigns it: the walk of either stance's web ball shot
        # keeps the last value of `atck = 54 ; if( ew->type ) atck = 57 ;` (`shl0c_00_init`, `src/shl0c_00.c:88-90`), and on
        # the ground the fighter's own row is 54
        played = {name for name, walk in walks.items() if hid in walk and (hi.effect or not walk[hid].effect)}
        if not played or len(played) == len(walks) or not all(complete[name] for name in walks if name not in played):
            continue
        if played == {"air"}:
            hi.stance = "air"
        elif "air" not in played:
            hi.stance = "ground" if "ground" in played else "crouch"


def _order_hits(hits: Sequence[int], defs: _Defs) -> List[int]:
    """Primary first: the last assigned id that is not a variable-counter / alternate-trigger row."""
    uniq: List[int] = []
    for h in hits:
        if h not in uniq:
            uniq.append(h)

    def is_alt(h: int) -> bool:
        sym, cmt = defs.at_by_value.get(h, ("", ""))
        return "_vc_" in sym or "variable counter" in cmt.lower() or "not 0" in cmt.lower()

    primary = [h for h in uniq if not is_alt(h)]
    alts = [h for h in uniq if is_alt(h)]
    primary_last = primary[-1:] if primary else []
    return primary_last + [h for h in primary[:-1]] + alts


# ---------------------------------------------------------------------------
# Naming moves, states and hits
# ---------------------------------------------------------------------------


def _name_move(move: MoveEntry, defs: _Defs, cmts: List[str], sp_rows_first: List[str]) -> None:
    name = ""
    for t in move.sp_types:
        sym_cmt = defs.sp_by_value.get(t)
        if sym_cmt and sym_cmt[1]:
            name = short_comment(sym_cmt[1], 48)
            break
    if not name:
        for t in move.sp_types:
            if t < len(cmts) and cmts[t]:
                name = short_comment(_clean_table_comment(cmts[t]), 48)
                if name:
                    break
    if not name:
        for t in move.sp_types:
            sym_cmt = defs.sp_by_value.get(t)
            if sym_cmt:
                name = _title(re.sub(r"^pl[0-9a-f]{2}_sp_", "", sym_cmt[0]))
                break
    if not name:
        name = _title(re.sub(r"^sp_", "", move.key))
    move.name = name


def _label_states(move: MoveEntry) -> None:
    for st in move.states:
        if st.custom_label:
            continue
        if st.group < 21 and not st.effect:
            gsym = ANIM_GROUP_MAP.get(st.group, (f"Group {st.group}", ""))[1]
            st.label = f"{move.name}: {gsym} #{st.anim} (common state)"
            continue
        phases: List[str] = []
        for fn in st.funcs[:2]:
            pref = ""
            m = re.match(r"^((?:shl|pls)[0-9a-fA-F]{2}_[0-9a-fA-F]{2})_?", fn)
            if m:
                pref = m.group(1) + "_"
            ph = phase_label(fn, move.key, pref)
            if ph and ph not in phases:
                phases.append(ph)
        phase = " / ".join(phases) if phases else "state"
        tag = ""
        if st.tags:
            tag = " (" + ", ".join(f"{k.replace('_', ' ')} {v}" for k, v in st.tags) + ")"
        who = "projectile/effect" if st.effect else ""
        suffix = f" [{who}]" if who else ""
        st.label = f"{move.name}: {phase}{tag}{suffix}"


def _label_hits(move: MoveEntry, char_hit_syms: Dict[int, Tuple[str, str]]) -> None:
    ver_keys = [v.key for v in move.versions]
    for h in move.hits:
        parts = [move.name]
        if h.versions and len(h.versions) < len(ver_keys):
            labels = [move.version(k).label if move.version(k) else k for k in ver_keys if k in h.versions]
            parts.append(" / ".join(labels))
        if h.variable_counter:
            parts.append("Variable Counter")
        if h.effect:
            parts.append("projectile")
        if h.sym and not h.variable_counter:
            tail = re.sub(r"^pl[0-9a-f]{2}_at_", "", h.sym)
            if tail and humanize(tail).lower() not in move.name.lower():
                parts.append(humanize(tail))
        h.label = " – ".join(parts)


# ---------------------------------------------------------------------------
# Forms
# ---------------------------------------------------------------------------


def _form_reach(src: _Src, defs: _Defs, cfg: FormsCfg, char_id: int) -> Dict[str, Set[str]]:
    """form id -> the `com_*` arrays the character's command checkers read in that form.

    Walks `plXX_com_ck` and `plXX_delay_ck` with the form's value bound, so a checker called only from an
    `if( obj_flag )` block counts for that form only. Empty when the character has neither function."""
    roots = [n for n in (f"pl{char_id:02x}_com_ck", f"pl{char_id:02x}_delay_ck") if n in src.funcs]
    out: Dict[str, Set[str]] = {fid: set() for fid in cfg.forms}
    if not roots:
        return out
    for fid in cfg.forms:
        seen: Set[str] = set()
        queue = list(roots)
        while queue:
            name = queue.pop(0)
            if name in seen or name not in src.funcs:
                continue
            seen.add(name)
            walker = FunctionWalker(defs.values, [(0, 0)], None, cfg.env(fid), src.int_tables, refs=True)
            for ev in walker.walk(src.funcs[name]):
                if ev.kind == "comref":
                    out[fid].add(ev.name)
                elif ev.kind == "call" and ev.name in src.funcs:
                    queue.append(ev.name)
    return out


def _entry_signature(m: MoveEntry) -> Tuple:
    """Everything that makes one form's entry differ from another's (the key and form fields aside)."""
    return (
        m.name,
        m.kind,
        m.command,
        tuple(m.alt_commands),
        tuple((v.key, v.combos) for v in m.versions),
        tuple((s.ref, tuple(s.funcs), tuple(sorted(s.versions)), s.effect, s.tags, tuple(sorted((k, tuple(h)) for k, h in s.hits.items())), s.stance, s.vc_only) for s in m.states),
        tuple((h.atck_no, tuple(sorted(h.versions)), h.effect, h.variable_counter, h.stance, h.vc_only) for h in m.hits),
        tuple((t.func, t.line, t.field_name, tuple(sorted(t.values.items()))) for t in m.timers),
        tuple(m.notes),
        m.super_freeze,
        m.hit_from_mark,
    )


# ---------------------------------------------------------------------------
# Public API
# ---------------------------------------------------------------------------


def build_catalog(
    root: Path,
    char_id: int,
    actions: Optional[Iterable[Tuple[int, int, str, str]]] = None,
    use_overrides: bool = True,
    overrides: Optional[dict] = None,
) -> CharCatalog:
    """Derive the move catalog for character `char_id`.

    `actions` optionally lists the editor's `(group, anim_idx, seq_name, comment)` states; states in the
    special/super/effect groups that no move claims are gathered in a final "Unassigned" entry.
    `overrides` is the content of the character's overrides file to apply instead of reading `move_overrides/char_XX.json`
    (`None`: read the file; `{}`: no overrides). It is not changed. It is ignored when `use_overrides` is false.
    """
    defs = _parse_defs(root, char_id)
    cat = CharCatalog(char_id)
    cat.hit_names = {v: s for v, (s, _) in defs.at_by_value.items()}
    cat.hit_notes = {v: c for v, (_, c) in defs.at_by_value.items()}

    cfg = parse_forms(load_overrides(char_id) if overrides is None else overrides) if use_overrides else None
    cat.forms = cfg
    src = _load_src(root / "src" / f"s_pl{char_id:02x}.c")
    if src is not None:
        raw = (root / "src" / f"s_pl{char_id:02x}.c").read_text(encoding="utf-8", errors="replace")
        rows, cmts = _parse_sp_table(raw, src.stripped)
        alt_cmds: Dict[int, List[str]] = {}
        commands = _parse_commands(src.stripped, defs, src.funcs, alt_cmds)
        form_cmds: Dict[str, Dict[int, Tuple[str, Set[int], bool, bool]]] = {}
        form_alts: Dict[str, Dict[int, List[str]]] = {}
        if cfg is not None:
            reach = _form_reach(src, defs, cfg, char_id)
            read_anywhere = set().union(*reach.values())
            for fid in cfg.forms:
                form_alts[fid] = {}
                form_cmds[fid] = _parse_commands(
                    src.stripped, defs, src.funcs, form_alts[fid],
                    include=lambda n, fid=fid: n in reach[fid] or n not in read_anywhere,
                )
        if rows:
            groups: Dict[str, List[int]] = {}
            order: List[str] = []
            for idx, fname in enumerate(rows[0]):
                if fname not in groups:
                    groups[fname] = []
                    order.append(fname)
                groups[fname].append(idx)
            for fname in order:
                sp_types = groups[fname]
                roots = [fname]
                for extra_row in rows[1:]:
                    for t in sp_types:
                        if t < len(extra_row) and extra_row[t] != fname and extra_row[t] not in roots:
                            roots.append(extra_row[t])

                def make(
                    cmd: Tuple[str, Set[int], bool, bool],
                    alt_list: List[str],
                    form_env: Optional[Dict[str, int]] = None,
                    fname: str = fname,
                    sp_types: List[int] = sp_types,
                    roots: List[str] = roots,
                ) -> MoveEntry:
                    try:
                        move = _derive_move(fname, roots, src, defs, sp_types, cmd, form_env)
                    except Exception as exc:  # best effort: never let one odd routine break the editor
                        move = MoveEntry(key=fname, name=_title(re.sub(r"^sp_", "", fname)), sp_types=sp_types)
                        move.notes.append(f"Could not analyse routine `{fname}`: {exc}")
                    if not move.name:
                        _name_move(move, defs, cmts, rows[0])
                    move.kind = move.kind if move.kind == "Hyper" else (
                        "Hyper" if any("(hyper)" in (defs.sp_by_value.get(t, ("", ""))[1]).lower() for t in sp_types) else "Special"
                    )
                    _name_move(move, defs, cmts, rows[0])
                    move.alt_commands = alt_list
                    _label_states(move)
                    _label_hits(move, defs.at_by_value)
                    return move

                if cfg is None:
                    cmd = next((commands[t] for t in sp_types if t in commands), ("", {0, 1}, False, False))
                    alt_list = [a for t in sp_types for a in alt_cmds.get(t, [])]
                    cmd = _twin_commands(cmd, [(t, commands[t]) for t in sp_types if t in commands], alt_list, lambda t: _sp_type_compared(src.stripped, defs, t))
                    cat.moves.append(make(cmd, alt_list))
                    continue
                cat.moves.extend(_form_moves(cfg, sp_types, form_cmds, form_alts, make))

    if use_overrides:
        apply_overrides(cat, char_id, overrides)
    if actions is not None:
        _add_unassigned(cat, list(actions))
    return cat


def _form_moves(
    cfg: FormsCfg,
    sp_types: List[int],
    form_cmds: Dict[str, Dict[int, Tuple[str, Set[int], bool, bool]]],
    form_alts: Dict[str, Dict[int, List[str]]],
    make: Callable[..., MoveEntry],
) -> List[MoveEntry]:
    """The entries of one routine for a character with forms.

    The routine is in a form when one of its commands can be read there (one no command reaches is in every form).
    It is derived once per form it is in. When it is in all of them and the entries are alike, the result is one
    entry for every form (`form` None). Otherwise there is one entry per form: the default form's keeps the routine's
    key, another's is `routine@form` (unless the routine is in no other form: then it keeps its key, and only `form`
    says which)."""
    anywhere = any(t in form_cmds[fid] for fid in cfg.forms for t in sp_types)
    present = [fid for fid in cfg.forms if not anywhere or any(t in form_cmds[fid] for t in sp_types)]
    derived: Dict[str, MoveEntry] = {}
    for fid in present:
        cmd = next((form_cmds[fid][t] for t in sp_types if t in form_cmds[fid]), ("", {0, 1}, False, False))
        alts = [a for t in sp_types for a in form_alts[fid].get(t, [])]
        derived[fid] = make(cmd, alts, cfg.env(fid))
    sigs = {_entry_signature(m) for m in derived.values()}
    if len(present) == len(cfg.forms) and len(sigs) == 1:
        return [derived[present[0]]]
    out: List[MoveEntry] = []
    for fid in present:
        m = derived[fid]
        m.form = fid
        m.form_label = cfg.forms[fid].name
        if len(present) > 1 and fid != cfg.default:
            m.key = f"{m.key}@{fid}"
        out.append(m)
    return out


def _add_unassigned(cat: CharCatalog, actions: List[Tuple[int, int, str, str]]) -> None:
    claimed = {s.ref for m in cat.moves for s in m.states}
    leftovers = [a for a in actions if a[0] in (21, 22, 23, 24, 25) and (a[0], a[1]) not in claimed]
    if not leftovers:
        return
    mv = MoveEntry(key="__unassigned__", name="Unassigned special / super / effect states", kind="Other")
    mv.versions = [Version("*", "All versions", ((0, 0), (1, 0), (0, 1), (1, 1)))]
    for g, i, seq, cmt in leftovers:
        label = ""
        first = (cmt or "").splitlines()[0].strip() if cmt else ""
        if first:
            label = f"{ANIM_GROUP_MAP.get(g, ('', ''))[0]} {i}: {first.split(':', 1)[-1].strip() if ':' in first else ''}".strip()
        mv.states.append(StateInfo(g, i, label=label or f"{ANIM_GROUP_MAP.get(g, ('Grp', ''))[0]} #{i} (no known owner)", versions=set()))
    cat.moves.append(mv)


# ---------------------------------------------------------------------------
# Overrides
# ---------------------------------------------------------------------------


def override_path(char_id: int) -> Path:
    return OVERRIDE_DIR / f"char_{char_id:02x}.json"


def load_overrides(char_id: int) -> dict:
    p = override_path(char_id)
    if not p.exists():
        return {}
    try:
        return json.loads(p.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}


def dump_overrides(data: dict) -> str:
    """The text of an overrides file: 2-space-indented JSON, keys in the order given, no ASCII escaping, one
    trailing newline. This is the layout of the `move_overrides/char_XX.json` files."""
    return json.dumps(data, indent=2, ensure_ascii=False) + "\n"


def save_overrides(char_id: int, data: dict) -> List[Path]:
    """Writes `data` as `move_overrides/char_XX.json` and returns the files it wrote.

    A file that already holds exactly `data` is left alone (nothing is written, `[]` is returned), so loading and
    saving an unchanged file keeps its bytes, hand-made layout included (`char_00.json`). Otherwise the file is
    written in the `dump_overrides` layout, replaced in one step (a crash cannot leave half a file). Empty `data`
    with no file on disk writes nothing."""
    if not isinstance(data, dict):
        raise TypeError("overrides must be a dict")
    path = override_path(char_id)
    text = dump_overrides(data)  # raises before anything is touched when `data` is not JSON
    if path.exists():
        try:
            if json.loads(path.read_text(encoding="utf-8")) == data:
                return []
        except (OSError, ValueError):
            pass  # unreadable or broken: write it again
    elif not data:
        return []
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(path.name + ".tmp")
    try:
        tmp.write_bytes(text.encode("utf-8"))
        os.replace(tmp, path)
    finally:
        tmp.unlink(missing_ok=True)
    return [path]


def _ref(v) -> Tuple[int, int]:
    if isinstance(v, str):
        g, i = v.split(":")
        return int(g), int(i)
    return int(v[0]), int(v[1])


def _override_versions(move: MoveEntry, entry: dict, field_name: str) -> Set[str]:
    """The `versions` of an object entry of `hits_add` or `states_add`: a list of the move's version keys. Left out, or holding
    `"*"`, it is every version, which the catalog stores as an empty set (`states_for`, `hits_for`). Anything else raises
    `ValueError` with the move's key, so that a malformed override names itself."""
    raw = entry.get("versions")
    if raw is None:
        return set()
    if not isinstance(raw, list) or not all(isinstance(v, str) for v in raw):
        raise ValueError(f"the `versions` of a `{field_name}` entry of {move.key} must be a list of version keys, not {raw!r}")
    versions = set(raw)
    if "*" in versions:
        return set()
    unknown = versions - {v.key for v in move.versions}
    if unknown:
        raise ValueError(f"a `{field_name}` entry of {move.key} names versions the move lacks: {sorted(unknown)}")
    return versions


def _add_state(move: MoveEntry, add) -> None:
    """One `states_add` entry: `[group, anim]` or `[group, anim, "label"]` (every version), `"G:A"`, or the object form
    `{"state": [21, 43], "label": "...", "versions": ["HK"], "source": "s_pl30.c:1582-1583"}` for a state only some versions
    play (Omega Strike plays `strike_tbl[lw->level][0]`: 0x2c for LK, 0x2b for HK, `src/s_pl30.c:1582-1583,1605`). The object
    form needs its `source`. A state the move already lists is left as it is by the list form; the object form gives it the
    versions it names, unless it is every version's already."""
    obj = isinstance(add, dict)
    if obj:
        if not str(add.get("source") or "").strip():
            raise ValueError(f"a `states_add` entry of {move.key} needs a `source` (s_plXX.c:line)")
        if "state" not in add:
            raise ValueError(f"a `states_add` entry of {move.key} needs a `state` ([group, anim])")
        ref = _ref(add["state"])
        versions = _override_versions(move, add, "states_add")
        label = str(add.get("label") or "")
    else:
        ref = _ref(add)
        versions = set()
        label = add[2] if len(add) > 2 and not isinstance(add, str) else ""
    cur = next((s for s in move.states if s.ref == ref), None)
    if cur is None:
        move.states.append(StateInfo(ref[0], ref[1], label=label, versions=versions, custom_label=True))
    elif obj and cur.versions:  # an empty set is every version already
        cur.versions = cur.versions | versions if versions else set()


def _add_hit_row(move: MoveEntry, h: dict) -> None:
    """A `hits_add` entry in its object form: `{"no": "0x39", "label": "...", "versions": ["LK"], "source": "s_pl30.c:1607-1608"}`.

    It adds a hit row the routine reads out of a static table by an index the catalog does not follow (Omega Strike takes
    `strike_tbl[lw->level][2]`, `src/s_pl30.c:1607`), for the versions it names (all of them when `versions` is left out). The
    `source` line is required: it cites the code the row was read from. A row the move already lists gains the versions."""
    if not str(h.get("source") or "").strip():
        raise ValueError(f"a `hits_add` entry of {move.key} needs a `source` (s_plXX.c:line)")
    if "no" not in h:
        raise ValueError(f"a `hits_add` entry of {move.key} needs a `no` (the hit row)")
    try:
        no = int(str(h["no"]), 0)
    except ValueError:
        raise ValueError(f"the `no` of a `hits_add` entry of {move.key} is not a number: {h['no']!r}") from None
    versions = _override_versions(move, h, "hits_add")
    cur = next((x for x in move.hits if x.atck_no == no), None)
    if cur is None:
        move.hits.append(HitInfo(no, versions, label=str(h.get("label") or "")))
    elif cur.versions:  # an empty set is every version already
        cur.versions = cur.versions | versions if versions else set()


def apply_overrides(cat: CharCatalog, char_id: int, overrides: Optional[dict] = None) -> None:
    """Apply `move_overrides/char_XX.json`, or `overrides` (same layout; copied, never changed) when it is not `None`.

    ```
    {
      "state_labels": {"21:29": "Shadow clone 0: leaps"},
      "hit_labels":   {"0x4b": "Vajra: dive hit"},
      "forms": {"var": "obj_flag", "default": "normal",
                "forms": {"normal": {"value": 0, "name": "Sakura"},
                          "dark": {"value": 1, "name": "Dark Sakura", "short": "Dark",
                                   "enter": "421+LK", "enter_setup": "gauge:3"}}},
      "moves": {
        "sp_warp": {"name": "Warp", "command": "41236+any", "notes": ["..."], "form": "dark",
                     "states_remove": ["1:3"], "states_add": [["21", 2]],
                     "state_order": ["21:2", "21:3"], "hits_remove": [75],
                     "hits_add": [[48, "label"], {"no": "0x39", "label": "...", "versions": ["LK"], "source": "s_pl30.c:1607"}]},
        "sp_lariat": {"form": "normal",
                      "form_variants": {"mecha": {"states_remove": ["21:1"], "hits_remove": [52]}}}
      },
      "extra_moves": [{"key": "x", "name": "...", "command": "", "kind": "Special", "form": "giant",
                       "states": [["21", 4, "label"]], "hits": [[48, "label"]]}]
    }
    ```
    """
    data = load_overrides(char_id) if overrides is None else copy.deepcopy(overrides)
    if not data:
        return
    cat.overrides_used = True
    if cat.forms is None:
        cat.forms = parse_forms(data)
    for key, mo in (data.get("moves") or {}).items():
        move = cat.move_by_key(key)
        if move is None:
            continue
        if mo.get("name"):
            move.name = mo["name"]
            for st in move.states:
                st.custom_label = False
            _label_states(move)
            _label_hits(move, {})
        if "command" in mo:
            move.command = mo["command"]
        if "form" in mo:  # tag the entry with a form (or "" for none: it is the same in every form)
            fid = mo["form"] or None
            move.form = fid
            info = (cat.forms.forms.get(fid) if cat.forms and fid else None)
            move.form_label = info.name if info else ""
        if mo.get("kind"):
            move.kind = mo["kind"]
        for n in mo.get("notes", []):
            move.notes.append(n)
        rem = {_ref(r) for r in mo.get("states_remove", [])}
        move.states = [s for s in move.states if s.ref not in rem]
        for add in mo.get("states_add", []):
            _add_state(move, add)
        order = [_ref(r) for r in mo.get("state_order", [])]
        if order:
            pos = {r: i for i, r in enumerate(order)}
            move.states.sort(key=lambda s: pos.get(s.ref, len(pos) + 1))
        hrem = {int(str(h), 0) for h in mo.get("hits_remove", [])}
        move.hits = [h for h in move.hits if h.atck_no not in hrem]
        for h in mo.get("hits_add", []):
            if isinstance(h, dict):
                _add_hit_row(move, h)
                continue
            no = int(str(h[0]), 0)
            if not any(x.atck_no == no for x in move.hits):
                move.hits.append(HitInfo(no, label=h[1] if len(h) > 1 else ""))
        for fid, vo in (mo.get("form_variants") or {}).items():
            # The same routine started by another form's checker, which the command arrays cannot tell apart (Mecha
            # Zangief's lariats: mecha_lariat_ck starts pl01_sp_lariat, on the ground only). A copy of the entry as it
            # now stands, tagged with the form, right after it; `states_remove` / `hits_remove` drop what the form lacks.
            twin = copy.deepcopy(move)
            twin.key = f"{key}@{fid}"
            twin.form = fid
            info = cat.forms.forms.get(fid) if cat.forms else None
            twin.form_label = info.name if info else ""
            trem = {_ref(r) for r in vo.get("states_remove", [])}
            twin.states = [s for s in twin.states if s.ref not in trem]
            threm = {int(str(h), 0) for h in vo.get("hits_remove", [])}
            twin.hits = [h for h in twin.hits if h.atck_no not in threm]
            twin.notes.extend(vo.get("notes", []))
            cat.moves.insert(cat.moves.index(move) + 1, twin)
    for em in data.get("extra_moves") or []:
        mv = MoveEntry(key=em["key"], name=em["name"], command=em.get("command", ""), kind=em.get("kind", "Special"))
        mv.versions = [Version("*", "All versions", ((0, 0), (1, 0), (0, 1), (1, 1)))]
        if em.get("form"):  # an entry of a form (the giant monkey's normals)
            mv.form = em["form"]
            info = cat.forms.forms.get(mv.form) if cat.forms else None
            mv.form_label = info.name if info else ""
        for s in em.get("states", []):
            g, i = _ref(s)
            mv.states.append(StateInfo(g, i, label=s[2] if len(s) > 2 else "", custom_label=True))
        for h in em.get("hits", []):
            mv.hits.append(HitInfo(int(str(h[0]), 0), label=h[1] if len(h) > 1 else ""))
        cat.moves.append(mv)
    for ref_s, label in (data.get("state_labels") or {}).items():
        g, i = _ref(ref_s)
        for m in cat.moves:
            for s in m.states:
                if s.ref == (g, i):
                    s.label = label
                    s.custom_label = True
    for hid, label in (data.get("hit_labels") or {}).items():
        no = int(str(hid), 0)
        for m in cat.moves:
            for h in m.hits:
                if h.atck_no == no:
                    h.label = label
