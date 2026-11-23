#!/usr/bin/env python3
"""Generate the character movelists: runtime `.ml` files, text exports, the measurement job manifest and the
computed-versus-measured merge report.

    python tools/gen_movelists.py                      # all 59 characters
    python tools/gen_movelists.py --chars 00,05,1e     # a subset (the shared outputs keep the other characters' parts)
    python tools/gen_movelists.py --merge-measured results.txt
    python tools/gen_movelists.py --no-measured        # computed values only
    python tools/gen_movelists.py --check

When tools/movelist_measured.txt exists (written by tools/measure_movelists.py) it is merged automatically, so a
regeneration never drops the measured `[M]` rows; `--no-measured` skips it and `--merge-measured PATH` replaces it.

Frame data is computed from each character's `PLXX_DAT.BIN` (`tools/move_editor/frame_data.py`); moves and their
versions come from `move_catalog.py`; a curated page adds hand-written rows and properties through the optional
fields of `tools/move_editor/move_overrides/char_XX.json` (see `docs/movelists/README.md`-style notes in
`handoff` and the `OVERRIDE FIELDS` section below).

Outputs (under `--out-root`, the repository root by default):

    ports/port/dist/movelists/char_XX.ml     runtime data, one tab-separated record per line
    docs/movelists/char_XX_<slug>.txt        plain-text page
    docs/movelists/INDEX.md
    tools/movelist_measure_jobs.txt          jobs for the in-game measurement harness
    docs/movelists/mismatches.{md,json}      only when measured results are merged
    tools/movelist_measured.txt              persisted measured results (read, never written, by this script)

OVERRIDE FIELDS (all optional, added to the `char_XX.json` the move catalog already reads)::

    "full_page": true, "traits": ["..."],
    "assists": {"alpha": {"name": "...", "type": "Projectile", "notes": ""}, "beta": {...}, "gamma": {...}},
    "command_names": {"4+LP": "Back Light Punch"},     (renames a command normal the source found; timing unchanged)
    "throw_names": {"214+LP": "Throw name"},        (names an extra throw by its command)
    "combo_name": "Plasma Combo",                      (the title of the target-combo rows)
    "command_normals": [{"key": "cmd_6mp", "name": "...", "command": "6+MP", "state": "20:0",
                         "atck_no": "0x12", "properties": ["Overhead"],
                         "measure": {"input": "6+LP", "distance": "close"}}],
    "normals_extra": {"2HK": {"properties": ["Sweep"]}},
    "moves": {"sp_x": {"properties": [...], "versions_display": ["LP", "HP"],
                        "measure": {"LP": {"input": "236+LP", "distance": "close", "display": "236+LP"}},
                        "version_labels": {"LP": "PP", "LK": "KK"}}}   (a version is named PP: the row says so, the key stays LP)
    "forms": {"var": "obj_flag", "default": "normal",  (a character with forms, see `move_catalog.parse_forms`)
              "forms": {"normal": {"value": 0, "name": "Sakura"},
                        "dark": {"value": 1, "name": "Dark Sakura", "short": "Dark", "enter": "421+LK", "enter_setup": "gauge:3"}}}

Forms: a move that differs by form is listed once per form, `key@form` for a form that is not the default
(`sp_hadou@dark:LP`). A non-default form's row is named `Dark Hadouken (LP)` when the default form has a move of the
same name, and its measure setup ends with `form:dark` (the harness first puts the fighter in that form). Inside a
section the rows are in the order shared, default form, other forms.
"""

from __future__ import annotations

import argparse
import copy
import json
import re
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

TOOLS_DIR = Path(__file__).resolve().parent
REPO_ROOT = TOOLS_DIR.parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

from move_editor import c_data, frame_data as fd, move_catalog as mc  # noqa: E402
from move_editor.constants import CHAR_BY_ID  # noqa: E402

ML_MAGIC = "MVC2ML 1"
JOB_MAGIC = "MVC2MJOB 1"
RES_MAGIC = "MVC2MRES 1"
MEASURED_NAME = "tools/movelist_measured.txt"
ALL_CHARS = list(range(0x3B))
SECTIONS = ("NORM", "CMD", "SPEC", "HYPER")
SECTION_TITLES = {"NORM": "Normals", "CMD": "Command Normals", "SPEC": "Specials", "HYPER": "Hypers"}
MAX_FIELD = 7  # widest ST/ACT/REC/HIT/BLK value (the C overlay lays its columns out for this)

SHORT_PROPS = {
    "Ground Bounce": "GB",
    "Wall Bounce": "WB",
    "Air Finisher": "AirFin",
    "Unblockable": "Unblock",
}

# (anim group, first hit row, input prefix, name prefix, airborne)
NORMAL_GROUPS = [
    (7, 0x00, "5", "Stand", False),
    (8, 0x03, "5", "Stand", False),
    (9, 0x06, "2", "Crouch", False),
    (10, 0x09, "2", "Crouch", False),
    (11, 0x0C, "j.", "Jump", True),
    (12, 0x0F, "j.", "Jump", True),
]
STRENGTHS = {7: "P", 8: "K", 9: "P", 10: "K", 11: "P", 12: "K"}
LEVELS = ("L", "M", "H")


# ---------------------------------------------------------------------------
# Data model
# ---------------------------------------------------------------------------


@dataclass
class Row:
    sec: str
    name: str
    input: str
    st: str = "-"
    act: str = "-"
    rec: str = "-"
    hit: str = "-"
    blk: str = "-"
    src: str = "-"
    props: List[str] = field(default_factory=list)
    move_id: str = ""
    measure_input: str = ""
    guard: str = "none"
    setup: str = "close"
    timers: List[str] = field(default_factory=list)
    notes: List[str] = field(default_factory=list)
    computed: Dict[str, str] = field(default_factory=dict)  # st/act/rec/hit/blk as computed, before a merge
    measured_note: str = ""
    non_attack: bool = False  # a move with no hitbox (a warp, a buff): measured as the time until P1 can act again
    child: bool = False  # a follow-up of a stance move, listed right under it with an indented name
    # what the timing was computed from, for the move editor (it re-runs the timing on edited data, see `refill`)
    states: List[Tuple[int, int, bool]] = field(default_factory=list)  # (group, anim, played by an effect object)
    atck_no: Optional[int] = None  # the hit row the damage and advantage come from
    # the routine that plays each state (`StateInfo.funcs`): states of one routine are alternatives it chooses between
    routines: Dict[Tuple[int, int], Tuple[str, ...]] = field(default_factory=dict)
    unused: bool = False  # the override file marks the move "skip": the game never starts it
    form: Optional[str] = None  # the character's form (`mc.FormsCfg.forms` id) the move is for; None: the same in every form
    recipe: Dict[str, object] = field(default_factory=dict)  # kind, air, extra props, defence flags, ... (see `refill`)
    # the columns ("hit", "blk", "rec") the generator leaves at "-" on purpose (an airborne move: its advantage depends
    # on where it lands; an animation that ends on an active frame: its recovery runs in a later state). The page shows
    # the measured number there, and a difference is not a mismatch (`merge_measured`).
    adv_dash: Tuple[str, ...] = ()

    def values(self) -> Dict[str, str]:
        return {"st": self.st, "act": self.act, "rec": self.rec, "hit": self.hit, "blk": self.blk}


@dataclass
class AssistRow:
    slot: str  # alpha | beta | gamma
    name: str  # the move the partner does, with its strength: "Shoryuken (H)"
    kind: str  # the select screen's type: "Anti-air", "Projectile", ...
    thc: str  # the hyper the partner does in a team hyper combo
    props: List[str] = field(default_factory=list)  # Pos:+80, Dmg:.., hit level, reaction, bounces, Dur:..F


@dataclass
class CharPage:
    char_id: int
    name: str
    full: bool = False
    assists: List[AssistRow] = field(default_factory=list)
    traits: List[str] = field(default_factory=list)
    rows: List[Row] = field(default_factory=list)
    notes: List[str] = field(default_factory=list)

    @property
    def slug(self) -> str:
        return re.sub(r"[^a-z0-9]+", "_", self.name.lower()).strip("_")


def char_name(char_id: int) -> str:
    return CHAR_BY_ID.get(char_id, (f"Char {char_id:02X}", ""))[0]


def clean(text: object) -> str:
    """No tab or newline inside a field."""
    return re.sub(r"[\t\r\n]+", " ", str(text)).strip()


# ---------------------------------------------------------------------------
# Frame data of one row
# ---------------------------------------------------------------------------


def disp_name(row: Row) -> str:
    """The move's name as listed: a stance follow-up is indented under its parent."""
    return ("  > " if row.child else "") + clean(row.name)


def code_defence_prop(flag: str, props: Sequence[str]) -> str:
    """The property a code-level defence flag shows as: `Armor`, or `Invuln` for a move that clears dm_flag."""
    if flag == "Armor":
        return "Armor"
    if flag == "NoHurt":
        return "" if any(p.startswith("Invuln") for p in props) else "Invuln"
    return ""


def _fmt_active(t: fd.TimingResult) -> str:
    if t.projectile or not t.is_attack:
        return "-"
    if t.active_gaps > 0:
        return f"{t.active}({t.active_hits})"
    return str(t.active)


def _dash(v: object) -> str:
    return "-" if v is None else str(v)


def fill_timing(
    row: Row,
    data: fd.PlDatCharData,
    states: Sequence[Tuple[int, int, bool]],
    atck_no: Optional[int],
    airborne: bool,
    ref_damage: Dict[int, int],
    bounce_rules: Sequence,
    extra_props: Sequence[str] = (),
    invuln: bool = True,
    routines: Optional[Dict[Tuple[int, int], Tuple[str, ...]]] = None,
) -> None:
    row.states = [(g, a, bool(e)) for g, a, e in states]
    row.routines = dict(routines or {})
    row.atck_no = atck_no
    hit = data.hit(atck_no) if atck_no is not None else None
    timing = fd.compute_move_timing(data, states, has_hit=hit is not None)
    props: List[str] = []
    if hit is not None:
        props = fd.derive_properties(data.char_id, atck_no, hit, bounce_rules)
    if timing.projectile:
        props.append("Projectile")
    label = fd.invuln_label(fd.invuln_spans(data, states)) if states and invuln else ""
    if label:
        props.append(label)
    for p in extra_props:
        if p not in props:
            props.append(p)

    if hit is None and not timing.projectile and (not timing.is_attack or atck_no is None) and states:
        # no hit row: a warp, a buff, a flight: the time the fighter is busy is the length of its own states
        total, hold = 0, False
        played: set = set()
        for g, a, eff in states:
            fr = data.frames(g, a)
            if fr and not eff:
                seq = fd.compute_sequence_timing(fr, data.frame_boxes, fd.HOLD_DUR, count_atk_flag=False)
                hold = hold or seq.has_hold  # a hold in any alternative still makes the length depend on a button
                routine = row.routines.get((g, a))
                if routine:
                    if routine in played:
                        continue  # the routine plays one of its animations (a version or a stance picks it), not all of them
                    played.add(routine)
                total += seq.total
        row.non_attack = total > 0
        if not row.non_attack:
            row.src = "-"
            row.props = props
            row.computed = row.values()
            return
        row.src = "C"
        row.rec = "-" if hold else str(total)
        row.props = props
        row.computed = row.values()
        return
    if not timing.is_attack or hit is None:
        row.src = "-"
        row.props = props
        row.computed = row.values()
        return

    adv = fd.compute_advantage(timing, hit, ref_damage)
    hold_start = timing.hold_before_active
    hold_end = timing.hold_after_active or (timing.projectile and timing.has_hold)
    row.st = "-" if hold_start else str(timing.startup)
    row.act = "-" if hold_start else _fmt_active(timing)
    row.rec = "-" if (hold_start or hold_end) else str(timing.recovery)
    rec_dash: Tuple[str, ...] = ()
    if not (hold_start or hold_end) and timing.recovery == 0:
        # the animation ends on an active frame: the recovery runs in another state (landing, follow-up)
        row.rec = "-"
        rec_dash = ("rec",)
        row.notes.append(f"{row.name}: recovery continues in a later state, so it is not listed")
    row.adv_dash = rec_dash
    if airborne:
        row.hit = adv.reaction or "-"
        row.blk = "-"
        row.adv_dash = rec_dash + (("blk",) if adv.reaction else ("hit", "blk"))
    elif hold_start or hold_end or row.rec == "-":
        row.hit = adv.reaction or "-"
        row.blk = "-"
    else:
        row.hit = adv.on_hit
        row.blk = adv.on_block
    row.src = "C"
    if hold_start or hold_end:
        row.notes.append(f"{row.name}: start-up or recovery depends on a held button or a code timer")
    # a reaction tag already shows in the HIT column
    drop = {"KD": "Soft KD", "HKD": "Hard KD"}.get(row.hit)
    row.props = [p for p in props if p != drop]
    row.computed = row.values()
    if "Low" in row.props:
        row.guard = "crouch"
    elif "Overhead" in row.props:
        row.guard = "stand"
    elif "Unblockable" in row.props:
        row.guard = "none"
    else:
        row.guard = "auto"
    if timing.chain_note:
        row.notes.append(f"{row.name}: states {timing.chain_note}")


# ---------------------------------------------------------------------------
# Inputs
# ---------------------------------------------------------------------------


def _is_button(cmd: str) -> bool:
    return bool(re.search(r"(?:^|\+)(?:[LMH])?[PK]$|any button$", cmd))


# a command whose last button is already named: LP / MK / HK ..., the word PP or KK (COM_ALL_SW), or the taunt button
_BTN_END_RE = r"(PP|KK|[LMH][PK]|Start)$"


def input_for(command: str, vkey: str, hyper: bool) -> Tuple[str, str]:
    """(display input, measurement input) of one version of a move."""
    cmd = command.strip()
    if not cmd:
        return "", ""
    base = cmd.replace("any button", "any")
    meas = cmd.replace("any button", "P")
    if cmd.endswith(" mash"):  # rapid presses: the button, tapped enough times for com_renda_ck
        btn = cmd.split()[0]
        if vkey in ("LP", "HP", "LK", "HK") and len(btn) == 1:
            btn = vkey
        elif len(btn) == 1:
            btn = "L" + btn
        return cmd, ",".join([btn] * 8)
    if cmd.endswith(" release"):  # a held button, then let go
        btn = cmd[1:cmd.index("]")]
        return cmd, f"[{btn}]"
    if "," in cmd:  # a sequence: every element is its own press
        meas = meas.replace(", ", ",")
        if re.search(r"(?:^|[,+])(?:[LMH][PK])$|(?:PP|KK)$", meas):
            return base, meas
    if cmd.startswith("air "):
        meas = meas[4:]
    prefix = "air " if cmd.startswith("air ") else ""
    last = meas[-1]
    if re.search(r"(PP|KK)$", meas) and not hyper:  # COM_ALL_SW: both buttons of the word, whatever the strength
        return base, prefix + meas
    if hyper and last in "PK" and not re.search(r"(PP|KK|[LMH][PK])$", meas):
        meas = meas + last
    elif vkey in ("LP", "HP", "LK", "HK") and last in "PK" and not re.search(_BTN_END_RE, meas):
        meas = meas[:-1] + vkey
    elif vkey in ("L", "H") and last in "PK" and not re.search(_BTN_END_RE, meas):
        meas = meas[:-1] + vkey + last
    elif vkey == "*" and last in "PK" and not re.search(_BTN_END_RE, meas):
        meas = meas[:-1] + ("L" + last if not hyper else last + last)
    display = base
    if hyper and not re.search(r"(PP|KK|any)$", display) and display and display[-1] in "PK" and not re.search(r"[LMH][PK]$", display):
        display = display + display[-1]
    if vkey != "*" and not hyper and display and display[-1] in "PK" and not re.search(_BTN_END_RE, display):
        display = (display[:-1] + (vkey if len(vkey) == 2 else vkey + display[-1]))
    if vkey in ("LP", "HP", "LK", "HK") and not hyper and display.endswith("any"):
        display = display[:-3] + vkey  # one button row of an any-button move: name the button
    return display, prefix + meas


def combine_inputs(command: str, alts: Sequence[str]) -> str:
    """One notation for a move that several same-shaped commands start: `623/421+PP/KK`."""
    if not alts:
        return command
    pat = re.compile(r"^(air )?(\d+)\+([PK]{1,2})$")
    parts = [pat.match(c) for c in [command, *alts]]
    if not all(parts):
        return command
    dirs: List[str] = []
    btns: List[str] = []
    for m in parts:
        if m.group(2) not in dirs:
            dirs.append(m.group(2))
        if m.group(3) not in btns:
            btns.append(m.group(3))
    return (parts[0].group(1) or "") + "/".join(dirs) + "+" + "/".join(btns)


def setup_for(command: str, airborne: bool, hyper: bool, distance: str = "close", high: bool = False) -> str:
    toks = [distance]
    if airborne:
        toks = [distance, "air:30" if high else "air:12"]  # a move that needs height (`pos.y > ground_y + 80`) is pressed at the top of the jump
    if command.startswith("[4]"):
        toks.append("charge_back:50")
    elif command.startswith("[2]"):
        toks.append("charge_down:50")
    if hyper:
        toks.append("gauge:3")
    return ",".join(toks)


# ---------------------------------------------------------------------------
# Page builder
# ---------------------------------------------------------------------------


def _normalize_key(key: str) -> str:
    return key.replace(".", "").upper()


def build_normals(
    data: fd.PlDatCharData,
    ref_damage: Dict[int, int],
    bounce_rules: Sequence,
    over: dict,
    plain: Optional[Dict[Tuple[int, int], Tuple[int, int, str, Optional[int]]]] = None,
) -> List[Row]:
    """The plain normals. `plain` is `fd.extract_plain_normals`: the animation (and hit row) the character's code selects
    for a normal, which is not always the catalog's group 7..12 and level row (Ryu's air LK is group 20)."""
    plain = plain or {}
    extra = {_normalize_key(k): v for k, v in (over.get("normals_extra") or {}).items()}
    rows: List[Row] = []
    for group, first_hit, prefix, label, air in NORMAL_GROUPS:
        for i, lvl in enumerate(LEVELS):
            g, a, picked_atck = group, i, None
            btn = lvl + STRENGTHS[group]
            inp = f"{prefix}{btn}"
            variants = fd.range_normal_variants(data.char_id, group, i)
            if variants:
                for distance, anim, hit_no in variants:
                    row = Row("NORM", f"{inp} ({distance})", inp,
                              move_id="norm_" + _normalize_key(inp).lower() + ":" + distance)
                    row.measure_input = inp
                    states = [(group, anim, False)]
                    code_timed = group == 10 and distance == 'far'
                    if code_timed:
                        states.append((group, i + 6, False))
                    props = list((extra.get(_normalize_key(inp)) or {}).get("properties", []))
                    fill_timing(row, data, states, hit_no, air, ref_damage, bounce_rules, props)
                    row.recipe = {"kind": "norm", "air": air, "extra": props, "code_timed": code_timed}
                    row.setup = setup_for("", air, False) + ",range:" + distance
                    if code_timed:
                        _mark_code_timed(row)
                    rows.append(row)
                continue
            if (group, i) in plain:
                pg, pa, _sym, pn = plain[(group, i)]
                if (pg, pa) != (group, i) and data.has_anim(pg, pa):
                    g, a, picked_atck = pg, pa, pn  # the code plays another animation: the game's, not the catalog's
            if not data.has_anim(g, a):
                continue
            row = Row("NORM", f"{label} {btn}", inp, move_id="norm_" + _normalize_key(inp).lower())
            row.measure_input = inp
            fill_timing(
                row,
                data,
                [(g, a, False)],
                picked_atck if picked_atck is not None else first_hit + i,
                air,
                ref_damage,
                bounce_rules,
                (extra.get(_normalize_key(inp)) or {}).get("properties", []),
            )
            row.recipe = {"kind": "norm", "air": air, "extra": list((extra.get(_normalize_key(inp)) or {}).get("properties", []))}
            row.setup = setup_for("", air, False)
            if row.src == "-":
                # a placeholder animation (no hit, no timing): its empty hurtboxes are not an invulnerability
                row.props = [p for p in row.props if not p.startswith("Invuln")]
                row.computed = row.values()
                row.setup = "skip"
            rows.append(row)
    return rows


def _mark_code_timed(row: Row) -> None:
    """The far slide switches animation when its code-controlled speed reaches zero."""
    row.st = row.act = row.rec = row.hit = row.blk = "-"
    row.notes = [n for n in row.notes if "recovery continues" not in n]
    row.notes.append(f"{row.name}: timing depends on the code-controlled slide and follow-up; total timing is unknown")
    row.computed = row.values()


def _measure_command(command: str) -> str:
    """`4/6+HP` is two stick directions for one throw: measure the first."""
    return re.sub(r"(\d)(?:/\d)+", chr(92) + "1", command)


def _cmd_id(prefix: str, command: str) -> str:
    return prefix + re.sub(r"\W+", "_", command).strip("_").lower()


def build_command_normals(
    data: fd.PlDatCharData,
    ref_damage: Dict[int, int],
    bounce_rules: Sequence,
    over: dict,
    auto: Sequence[fd.CommandNormal] = (),
) -> List[Row]:
    """Command normals read from the source (`auto`), then the override file's `command_normals` on top."""
    rows: Dict[str, Row] = {}
    extra = {_normalize_key(k): v for k, v in (over.get("normals_extra") or {}).items()}
    names = over.get("command_names") or {}  # command -> name, for a command normal the source names generically
    for cn in auto:
        row = Row("CMD", clean(names.get(cn.command) or cn.name), cn.command, move_id=_cmd_id("cmd_", cn.command))
        row.measure_input = _measure_command(cn.command)
        air = cn.stance == "jump"
        fill_timing(
            row, data, [(cn.group, cn.anim, False)], cn.atck_no, air, ref_damage, bounce_rules,
            (extra.get(_normalize_key(cn.command)) or {}).get("properties", []),
        )
        row.recipe = {"kind": "cmd", "air": air, "extra": list((extra.get(_normalize_key(cn.command)) or {}).get("properties", []))}
        row.setup = setup_for(cn.command, air, False, "close", cn.condition == "high")
        if row.src == "-":
            row.guard = "auto"  # no hit row was found in the data (the attack is set in code): the game measures it, block included
        rows.setdefault(row.move_id, row)
    for cn in over.get("command_normals") or []:
        try:
            g, a = (int(x) for x in str(cn["state"]).split(":"))
        except (KeyError, ValueError):
            continue
        atck = int(str(cn["atck_no"]), 0) if cn.get("atck_no") not in (None, "") else None
        meas = cn.get("measure") or {}
        key = cn.get("key") or _cmd_id("cmd_", cn.get("command", ""))
        row = Row("CMD", clean(cn.get("name", key)), clean(cn.get("command", "")), move_id=key)
        row.measure_input = meas.get("input") or _measure_command(cn.get("command", ""))
        air = str(cn.get("command", "")).startswith("j.")
        fill_timing(row, data, [(g, a, False)], atck, air, ref_damage, bounce_rules, cn.get("properties", []))
        row.recipe = {"kind": "cmd", "air": air, "extra": list(cn.get("properties", []))}
        row.setup = meas.get("setup") or setup_for(cn.get("command", ""), air, False, meas.get("distance", "close"))
        if row.src == "-":
            if meas.get("distance") or meas.get("setup"):
                row.guard = "auto"  # an explicit measure makes a move with no static timing measurable, its block included
            else:
                row.setup = "skip"
        rows[key] = row  # the override replaces the row the source gave for the same move
    return list(rows.values())


def build_throw_rows(throws: Sequence[fd.ExtraThrow], names: Optional[Dict[str, str]] = None) -> List[Row]:
    """Throws no frame data is computed for (the throw box is not a hit box): listed so the input is known."""
    rows: List[Row] = []
    for t in throws:
        row = Row("CMD", clean((names or {}).get(t.command) or t.name), t.command, move_id=_cmd_id("throw_", t.command), props=["Throw"])
        row.setup = "skip"
        row.measure_input = _measure_command(t.command)
        row.computed = row.values()
        row.recipe = {"kind": "throw"}
        rows.append(row)
    return rows


def build_combo_rows(
    data: fd.PlDatCharData, ref_damage: Dict[int, int], bounce_rules: Sequence, combos: Sequence[fd.TargetCombo], title: str
) -> List[Row]:
    """One row per target-combo route. Timing is the route's last hit; the route is not measured."""
    rows: List[Row] = []
    seen: Dict[str, int] = {}
    for c in combos:
        g, a, atck = c.last
        row = Row("CMD", f"{title} ({len(c.steps) + 1} hits)", c.notation, move_id=_cmd_id("combo_", c.notation))
        fill_timing(row, data, [(g, a, False)], atck, False, ref_damage, bounce_rules, ["Chain"])
        row.recipe = {"kind": "combo", "air": False, "extra": ["Chain"]}
        row.setup = "skip"
        row.notes.append(f"{c.notation}: the timing is the last hit's (the whole route is not measured)")
        n = seen.get(row.move_id, 0)
        seen[row.move_id] = n + 1
        if n:
            row.move_id += f"#{n + 1}"
        rows.append(row)
    return rows


def single_animation_total(data: fd.PlDatCharData, states: Sequence[Tuple[int, int, bool]]) -> Optional[int]:
    """The length of a move that is one animation (its own states, not the ones an effect object plays), or None when it
    has several states (which of them play depends on the version) or a hold (its end depends on a button)."""
    own = [(g, a) for g, a, eff in states if not eff and data.frames(g, a)]
    if len(own) != 1:
        return None
    seq = fd.compute_sequence_timing(data.frames(*own[0]), data.frame_boxes, fd.HOLD_DUR, count_atk_flag=False)
    return None if seq.has_hold or seq.total <= 0 else seq.total


def force_non_attack(row: Row, data: Optional[fd.PlDatCharData] = None) -> None:
    """A stance entry or a move the override says has no hitbox: listed as the time until P1 can act again.
    P1 is busy for the whole animation, so a move of one animation lists its length (the attack path's recovery is
    that length less the start-up frame, and is "-" when no timing was found)."""
    total = row.rec if row.rec.isdigit() else row.computed.get("rec", "-")
    whole = single_animation_total(data, row.states) if data is not None else None
    if whole is not None:
        total = str(whole)
    row.st = row.act = row.hit = row.blk = "-"
    row.rec = total if total.isdigit() else "-"
    row.src = "C"
    row.non_attack = True
    row.guard = "none"
    toks = [t for t in row.setup.split(",") if t not in ("non_attack", "skip")]
    row.setup = ",".join(toks + ["non_attack"])
    row.computed = row.values()


def build_followups(
    data: fd.PlDatCharData, parent: Row, followups: Sequence[dict], ref_damage: Dict[int, int], bounce_rules: Sequence
) -> List[Row]:
    """The moves a stance move leads to (Strider's wall cling), each listed right under the stance move."""
    rows: List[Row] = []
    for fu in followups:
        fid = str(fu.get("id") or re.sub(r"\W+", "_", str(fu.get("name", ""))).strip("_").lower())
        row = Row(parent.sec, clean(fu.get("name", fid)), clean(fu.get("command", "")), move_id=f"{parent.move_id.split(':')[0]}>{fid}", child=True)
        states: List[Tuple[int, int, bool]] = []
        for st in fu.get("states") or ([fu["state"]] if fu.get("state") else []):
            g, a = (int(x) for x in str(st).split(":")[:2])
            states.append((g, a, False))
        atck = int(str(fu["atck_no"]), 0) if fu.get("atck_no") not in (None, "") else None
        fill_timing(row, data, states, atck, bool(fu.get("air")), ref_damage, bounce_rules, fu.get("properties", []))
        row.recipe = {
            "kind": "followup",
            "air": bool(fu.get("air")),
            "extra": list(fu.get("properties", [])),
            "non_attack_ov": bool(fu.get("non_attack")),
            "key": parent.recipe.get("key", ""),
            "vkey": parent.recipe.get("vkey", ""),
            "parent": parent.move_id,
        }
        row.unused = bool(fu.get("skip"))
        meas = fu.get("measure") or {}
        row.measure_input = meas.get("input") or ""
        row.setup = meas.get("setup") or "left"
        if fu.get("non_attack"):
            force_non_attack(row, data)
        if fu.get("skip") or (row.src == "-" and not row.non_attack):
            row.setup = "skip"
            row.guard = "none"
            if row.src != "-":
                row.computed = row.values()
        rows.append(row)
    return rows


def build_moves(
    data: fd.PlDatCharData,
    cat: mc.CharCatalog,
    ref_damage: Dict[int, int],
    bounce_rules: Sequence,
    over: dict,
    durations: Optional[Dict[int, fd.TimerDuration]] = None,
    defence: Optional[Dict[int, List[str]]] = None,
) -> List[Row]:
    rows: List[Row] = []
    durations = durations or {}
    defence = defence or {}
    move_over = over.get("moves") or {}
    used_ids: Dict[str, int] = {}
    forms = cat.forms
    forms_of_name: Dict[str, set] = {}  # a move's name -> the forms it has an entry in
    for m in cat.moves:
        if m.form:
            forms_of_name.setdefault(m.name, set()).add(m.form)
    for m in cat.moves:
        if m.kind not in ("Special", "Hyper") or not m.command or m.key.startswith("__"):
            continue
        # a form other than the default one is named with its short name in front when the default form has a move of that name (the overlay cuts a long name at the end)
        tag = ""
        entered = ""  # the form the harness must put the fighter in
        if m.form and forms is not None and m.form != forms.default:
            entered = m.form
            if len(forms_of_name.get(m.name, ())) > 1:
                tag = f"{forms.forms[m.form].short} "
        hyper = m.kind == "Hyper"
        mo = move_over.get(m.key) or {}
        air = m.command.startswith("air ")
        extra_props = mo.get("properties", [])
        meas_over = mo.get("measure") or {}
        timers = [f"{t.func}:{t.line} {t.field_name} {t.values}" for t in m.timers]

        def one(vkey: str) -> Row:
            display, meas_in = input_for(m.command, vkey, hyper)
            if m.alt_commands:
                display = input_for(combine_inputs(m.command, m.alt_commands), vkey, hyper)[0]
            ov = meas_over.get(vkey) or meas_over.get("*") or {}
            shown_key = (mo.get("version_labels") or {}).get(vkey, vkey)  # e.g. LP -> PP: the move needs both punches
            name = tag + (m.name if vkey == "*" else f"{m.name} ({shown_key})")
            row = Row("HYPER" if hyper else "SPEC", clean(name), ov.get("display") or display)
            row.form = m.form
            sts = [(s.group, s.anim, s.effect) for s in m.states_for(vkey)]
            routines = {(s.group, s.anim): tuple(s.funcs) for s in m.states_for(vkey) if s.funcs}
            fill_timing(row, data, sts, m.primary_hit(vkey), air, ref_damage, bounce_rules, extra_props, routines=routines)
            row.measure_input = ov.get("input") or meas_in
            row.setup = setup_for(m.command, air, hyper, ov.get("distance", "close"))
            if row.non_attack:
                row.guard = "none"
                row.setup = setup_for(m.command, air, hyper, ov.get("distance", "mid")) + ",non_attack"
            if ov.get("attack") and row.non_attack:
                # hits come from the animation's marks, so no hit row is found: measure it as an attack in game
                row.non_attack = False
                row.src = "-"
                row.rec = "-"
                row.guard = "auto"
                row.setup = setup_for(m.command, air, hyper, ov.get("distance", "close"))
                row.computed = row.values()
            row.timers = timers
            dur = next((durations[t] for t in m.sp_types if t in durations), None)
            label = f"Dur:{mo['duration']}F" if mo.get("duration") else dur.label if dur else ""
            if label:
                row.props = [p for p in row.props if not p.startswith("Dur:")] + [label]
            row.measured_note = ""
            flags = next((defence[t] for t in m.sp_types if t in defence), [])
            row.recipe = {
                "kind": "hyper" if hyper else "spec",
                "key": m.key,
                "vkey": vkey,
                "air": air,
                "extra": list(extra_props),
                "attack_ov": bool(ov.get("attack")),
                "non_attack_ov": bool(mo.get("non_attack") or ov.get("non_attack")),
                "dur": label,
                "defence": list(flags),
                "form": m.form,
            }
            for flag in flags:
                prop = code_defence_prop(flag, row.props)
                if prop and prop not in row.props:
                    row.props.append(prop)
            row._forced = bool(ov.get("setup") or ov.get("distance") or ov.get("attack"))  # type: ignore[attr-defined]
            if ov.get("setup"):
                row.setup = ov["setup"]
            if row._forced and row.src == "-" and not row.non_attack and row.guard == "none":  # type: ignore[attr-defined]
                row.guard = "auto"  # an override made a move with no static timing measurable: its block is measured too
            if mo.get("non_attack") or ov.get("non_attack"):
                force_non_attack(row, data)
            if mo.get("skip"):
                # a move whose command is never checked (the same input starts another move): listed, never measured
                row.unused = True
                row.setup = "skip"
                row.guard = "none"
                row._forced = False  # type: ignore[attr-defined]
            if entered and row.setup != "skip":
                row.setup += f",form:{entered}"
            row._sig = (tuple(sts), m.primary_hit(vkey))  # type: ignore[attr-defined]
            return row

        vkeys = [v.key for v in m.versions] or ["*"]
        shown = mo.get("versions_display")
        built = {vk: one(vk) for vk in vkeys}
        sigs = {(r._sig, tuple(r.values().items())) for r in built.values()}  # type: ignore[attr-defined]
        if len(sigs) == 1 and not shown and vkeys != ["*"] and not (not hyper and any(r.non_attack for r in built.values())):
            # every strength behaves the same: one row (not for a move with no hitbox: its length can differ by button)
            first = one("*")
            first.measure_input = (meas_over.get("*") or meas_over.get(vkeys[0]) or {}).get("input") or built[vkeys[0]].measure_input
            first.move_id = f"{m.key}:*"
            chosen = [first]
        else:
            chosen = []
            for vk in vkeys:
                if shown and vk not in shown:
                    continue
                r = built[vk]
                r.move_id = f"{m.key}:{vk}"
                chosen.append(r)
        for r in chosen:
            n = used_ids.get(r.move_id, 0)
            used_ids[r.move_id] = n + 1
            if n:
                r.move_id += f"#{n + 1}"
            if r.src == "-" and not getattr(r, "_forced", False):
                r.setup = "skip"
                r.guard = "none"
            rows.append(r)
        if mo.get("followups") and chosen:
            for fr in build_followups(data, chosen[-1], mo["followups"], ref_damage, bounce_rules):
                fr.form = m.form
                rows.append(fr)
    return rows


def refill(row: Row, data: fd.PlDatCharData, ref_damage: Dict[int, int], bounce_rules: Sequence) -> Row:
    """A fresh copy of `row` with its timing computed again from `data` (the move editor's live readout).

    Replays `fill_timing` and the steps the builders apply after it (a placeholder normal drops `Invuln`, a special
    takes its `Dur:` and code-level defence, an override can force "no hitbox"), from `row.states`, `row.atck_no`
    and `row.recipe`. For unchanged data the values and properties equal the page row's. A throw has no timing."""
    r = row.recipe
    kind = r.get("kind")
    new = Row(
        row.sec, row.name, row.input, move_id=row.move_id, measure_input=row.measure_input, guard=row.guard,
        setup=row.setup, child=row.child, unused=row.unused, recipe=r,
    )
    if kind in (None, "throw"):
        new.st, new.act, new.rec, new.hit, new.blk, new.src = row.st, row.act, row.rec, row.hit, row.blk, row.src
        new.props, new.states, new.atck_no, new.computed = list(row.props), list(row.states), row.atck_no, row.values()
        return new
    fill_timing(new, data, row.states, row.atck_no, bool(r.get("air")), ref_damage, bounce_rules, r.get("extra") or (), routines=row.routines)  # type: ignore[arg-type]
    if kind == "norm":
        if r.get("code_timed"):
            _mark_code_timed(new)
        if new.src == "-":
            new.props = [p for p in new.props if not p.startswith("Invuln")]
            new.computed = new.values()
    elif kind in ("spec", "hyper"):
        if r.get("attack_ov") and new.non_attack:
            new.non_attack = False
            new.src = "-"
            new.rec = "-"
            new.computed = new.values()
        label = str(r.get("dur") or "")
        if label:
            new.props = [p for p in new.props if not p.startswith("Dur:")] + [label]
        for flag in r.get("defence") or []:  # type: ignore[attr-defined]
            prop = code_defence_prop(flag, new.props)
            if prop and prop not in new.props:
                new.props.append(prop)
    if r.get("non_attack_ov"):
        force_non_attack(new, data)
    return new


def _assist_version(m: mc.MoveEntry, level: Optional[int]) -> str:
    """The version of a move the partner does: atck_level 0 is the light button, 1 the heavy one."""
    keys = [v.key for v in m.versions]
    if not keys:
        return "*"
    want = "L" if level == 0 else "H"
    return next((k for k in keys if k.upper().startswith(want)), keys[0])


def build_assists(
    root: Path,
    char_id: int,
    data: fd.PlDatCharData,
    cat: mc.CharCatalog,
    defs,
    durations: Dict[int, fd.TimerDuration],
    bounce_rules: Sequence,
    over: dict,
    defence: Optional[Dict[int, List[str]]] = None,
) -> List[AssistRow]:
    """One row per assist slot: the move, its type, the team hyper combo hyper and the move's combat properties."""
    ov_assists = over.get("assists") or {}
    rows: List[AssistRow] = []
    for slot, a in fd.parse_assist_details(root, char_id).items():
        ov = ov_assists.get(slot) or {}
        name = ov.get("name") or a.name
        if not ov.get("name") and a.strength:
            name = f"{name} ({a.strength})"
        props: List[str] = []
        if a.offset is not None:
            props.append(f"Pos:{a.offset:+d}")
        sp = defs.values.get(a.macro)
        move = cat.move_for_sp(sp)
        if move is not None:
            vkey = _assist_version(move, a.level)
            atck_no = move.primary_hit(vkey)
            hit = data.hit(atck_no) if atck_no is not None else None
            if hit is not None and hit.damage == 0:  # a projectile move: the damage is in the shot's own hit row
                for h in move.hits_for(vkey):
                    cand = data.hit(h.atck_no)
                    if cand is not None and cand.damage > 0:
                        atck_no, hit = h.atck_no, cand
                        break
            if hit is not None:
                states = [(s.group, s.anim, s.effect) for s in move.states_for(vkey)]
                timing = fd.compute_move_timing(data, states, has_hit=True)
                guard = hit.atck_kind & 0x0F
                props.append(f"Dmg:{hit.damage}")
                props.append(
                    "Overhead" if guard == fd.A_HI else "Low" if guard == fd.A_LO else "Unblockable" if guard == fd.A_GUARD_NG else "Mid"
                )
                tag = fd.reaction_tag(hit)
                if tag:
                    props.append(tag)
                for p in fd.derive_properties(char_id, atck_no, hit, bounce_rules):
                    if p not in props and p not in ("Overhead", "Low", "Unblockable", "Soft KD", "Hard KD"):
                        props.append(SHORT_PROPS.get(p, p))
                if timing.projectile:
                    props.append("Projectile")
            ast = [(s.group, s.anim, s.effect) for s in move.states_for(vkey)]
            label = fd.invuln_label(fd.invuln_spans(data, ast)) if ast else ""
            if label:
                props.append(label)
            for flag in (defence or {}).get(sp, []):
                prop = code_defence_prop(flag, props)
                if prop and prop not in props:
                    props.append(prop)
        dur = durations.get(sp)
        if ov.get("duration"):
            props.append(f"Dur:{ov['duration']}F")
        elif dur is not None:
            props.append(dur.label)
        if ov.get("notes"):
            props.append(str(ov["notes"]))
        rows.append(
            AssistRow(slot, clean(name), clean(ov.get("type") or a.kind), clean(ov.get("thc") or a.thc), [clean(p).replace(",", ";") for p in props])
        )
    return rows


def build_page(
    root: Path,
    char_id: int,
    disc: Optional[Path],
    ref_damage: Dict[int, int],
    bounce_rules: Sequence,
    data: Optional[fd.PlDatCharData] = None,
    cat: Optional[mc.CharCatalog] = None,
    overrides: Optional[dict] = None,
) -> CharPage:
    """The page of one character. `data` and `cat` default to the character's PLXX_DAT.BIN and a fresh catalog;
    the move editor passes its in-memory data and its catalog. `overrides` is the content of
    `move_overrides/char_XX.json` to use instead of the file (`None`: read the file); it is not changed, and a fresh
    catalog is built with it too."""
    if data is None:
        data = fd.load_char_binary(root, char_id, disc)
    if cat is None:
        cat = mc.build_catalog(root, char_id, overrides=overrides)
    over = mc.load_overrides(char_id) if overrides is None else copy.deepcopy(overrides)
    page = CharPage(char_id, char_name(char_id), full=bool(over.get("full_page")))
    page.traits = [clean(t) for t in over.get("traits", [])]
    defs = mc._parse_defs(root, char_id)
    durations = {
        defs.values[macro]: d for macro, d in fd.extract_timer_durations(root, char_id).items() if macro in defs.values
    }
    defence = {defs.values[macro]: flags for macro, flags in fd.code_defense(root, char_id).items() if macro in defs.values}
    page.assists = build_assists(root, char_id, data, cat, defs, durations, bounce_rules, over, defence)
    auto_cmds = fd.extract_command_normals(root, char_id)
    page.rows = (
        build_normals(data, ref_damage, bounce_rules, over, fd.extract_plain_normals(root, char_id))
        + build_command_normals(data, ref_damage, bounce_rules, over, auto_cmds)
        + build_combo_rows(
            data, ref_damage, bounce_rules, fd.extract_target_combos(root, char_id, auto_cmds), over.get("combo_name") or "Target Combo"
        )
        + build_throw_rows(fd.extract_extra_throws(root, char_id), over.get("throw_names"))
        + build_moves(data, cat, ref_damage, bounce_rules, over, durations, defence)
    )
    for r in page.rows:
        for n in r.notes:
            if "depends on" in n or "recovery continues" in n:
                page.notes.append(n)
        r.notes = [n for n in r.notes]
    form_order = {fid: i + 1 for i, fid in enumerate(cat.forms.forms)} if cat.forms else {}
    # inside a section: the moves every form shares, then each form's own (the form order of the overrides file)
    page.rows.sort(key=lambda r: (SECTIONS.index(r.sec), form_order.get(r.form or "", 0)))
    for n in over.get("notes", []):
        page.notes.append(clean(n))
    return page


# ---------------------------------------------------------------------------
# Writers
# ---------------------------------------------------------------------------


def row_props(row: Row, short: bool = True) -> str:
    props = [SHORT_PROPS.get(p, p) if short else p for p in row.props]
    return clean(",".join(props))


def render_ml(page: CharPage) -> str:
    out = [ML_MAGIC, f"CHAR\t{page.char_id:02x}\t{clean(page.name)}\t{'full' if page.full else 'auto'}"]
    for a in page.assists:
        out.append(f"ASSIST\t{a.slot}\t{clean(a.name)}\t{clean(a.kind) or '-'}\t{clean(a.thc) or '-'}\t{clean(','.join(a.props)) or '-'}")
    for t in page.traits:
        out.append(f"TRAIT\t{clean(t)}")
    for r in page.rows:
        for f in (r.st, r.act, r.rec, r.hit, r.blk):
            if len(f) > MAX_FIELD:
                raise ValueError(f"{page.name}: field {f!r} of {r.name!r} is wider than {MAX_FIELD}")
        out.append(
            "MOVE\t" + "\t".join([r.sec, disp_name(r), clean(r.input) or "-", r.st, r.act, r.rec, r.hit, r.blk, r.src, row_props(r)])
        )
    for n in page.notes:
        out.append(f"NOTE\t{clean(n)}")
    return "\n".join(out) + "\n"


def render_txt(page: CharPage) -> str:
    kind = "Full Page" if page.full else "Automatic Page"
    title = f"{page.name} (0x{page.char_id:02x}) — {kind}"
    out = [title, "=" * len(title), ""]
    out += ["Unique traits", "-------------"]
    out += [f"  * {t}" for t in page.traits] or ["  (none listed)"]
    out += ["", "Assists", "-------"]
    if page.assists:
        acols = ("Slot", "Assist", "Type", "THC Hyper", "Details")
        atable = [acols] + [(a.slot.capitalize(), a.name, a.kind or "-", a.thc or "-", ", ".join(a.props) or "-") for a in page.assists]
        aw = [max(len(str(line[i])) for line in atable) for i in range(len(acols))]
        for k, line in enumerate(atable):
            out.append("  " + " | ".join(str(v).ljust(w) for v, w in zip(line, aw)).rstrip())
            if k == 0:
                out.append("  " + "-+-".join("-" * w for w in aw))
    else:
        out.append("  (none)")
    cols = ("Move", "Input", "St", "Act", "Rec", "Hit", "Blk", "Src", "Properties")
    for sec in SECTIONS:
        rows = [r for r in page.rows if r.sec == sec]
        if not rows:
            continue
        table = [cols] + [(disp_name(r), r.input or "-", r.st, r.act, r.rec, r.hit, r.blk, f"[{r.src}]", row_props(r, short=False)) for r in rows]
        widths = [max(len(str(line[i])) for line in table) for i in range(len(cols))]
        out += ["", SECTION_TITLES[sec], "-" * len(SECTION_TITLES[sec])]
        for k, line in enumerate(table):
            out.append("  " + " | ".join(str(v).ljust(w) for v, w in zip(line, widths)).rstrip())
            if k == 0:
                out.append("  " + "-+-".join("-" * w for w in widths))
    out += ["", "[M] = measured in game, [C] = computed from the character data, [-] = no frame data", ""]
    if page.notes:
        out += ["Notes", "-----"] + [f"  * {n}" for n in page.notes] + [""]
    return "\n".join(out)


def render_jobs(pages: Sequence[CharPage]) -> str:
    out = [JOB_MAGIC]
    for page in pages:
        out.append(f"CHAR\t{page.char_id:02x}\t{clean(page.name)}")
        for r in page.rows:
            inp = r.measure_input or r.input
            if not inp:
                continue
            guard = r.guard if r.setup != "skip" else "none"
            out.append("JOB\t" + "\t".join([clean(r.move_id), r.sec, clean(inp), guard, r.setup]))
    return "\n".join(out) + "\n"


def _index_row(p: CharPage) -> str:
    m = sum(1 for r in p.rows if r.src == "M")
    c = sum(1 for r in p.rows if r.src == "C")
    return f"| {p.char_id:02x} | [{p.name}](char_{p.char_id:02x}_{p.slug}.txt) | {'full' if p.full else 'auto'} | {len(p.rows)} | {m} | {c} |"


def render_index(pages: Sequence[CharPage], previous: Optional[str] = None) -> str:
    """INDEX.md. With the `previous` text (a run on a subset of the characters) the other characters' rows are kept."""
    out = [
        "# Character movelists",
        "",
        "Generated by `tools/gen_movelists.py`; do not edit by hand. `[M]` rows are measured in game, `[C]` rows are",
        "computed from `PLXX_DAT.BIN`.",
        "",
        "| ID | Character | Page | Moves | Measured | Computed |",
        "|----|-----------|------|------:|---------:|---------:|",
    ]
    rows = {p.char_id: _index_row(p) for p in pages}
    if previous:
        for line in previous.splitlines():
            m = re.match(r"\| ([0-9a-f]{2}) \|", line)
            if m and int(m.group(1), 16) not in rows:
                rows[int(m.group(1), 16)] = line
    out += [rows[k] for k in sorted(rows)]
    return "\n".join(out) + "\n"


def merge_jobs(pages: Sequence[CharPage], previous: Optional[str]) -> str:
    """The job manifest of `pages` with the other characters' blocks of the `previous` manifest kept (a subset run)."""
    blocks: Dict[int, List[str]] = {}
    if previous:
        cur: Optional[int] = None
        for line in previous.splitlines()[1:]:
            f = line.split("\t")
            if f[0] == "CHAR" and len(f) == 3:
                cur = int(f[1], 16)
                blocks[cur] = [line]
            elif cur is not None and line:
                blocks[cur].append(line)
    for text in render_jobs(pages).splitlines()[1:]:
        f = text.split("\t")
        if f[0] == "CHAR":
            cur = int(f[1], 16)
            blocks[cur] = [text]
        else:
            blocks[cur].append(text)  # type: ignore[index]
    return "\n".join([JOB_MAGIC] + [line for k in sorted(blocks) for line in blocks[k]]) + "\n"


def merge_mismatches(entries: Sequence[dict], previous: Optional[str], chars: Sequence[int]) -> List[dict]:
    """The report entries of `entries` (those of `chars`) with the other characters' entries of the `previous` JSON kept."""
    kept: List[dict] = []
    if previous:
        try:
            old = json.loads(previous)
        except ValueError:
            old = []
        mine = {f"{c:02x}" for c in chars}
        kept = [e for e in old if isinstance(e, dict) and e.get("char") not in mine]
    return sorted(kept + list(entries), key=lambda e: e.get("char", ""))  # stable: the order inside a character is kept


def write_text(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


@dataclass
class Outputs:
    ml_dir: Path
    docs_dir: Path
    jobs: Path
    measured: Path

    @classmethod
    def under(cls, out_root: Path) -> "Outputs":
        return cls(
            out_root / "ports" / "port" / "dist" / "movelists",
            out_root / "docs" / "movelists",
            out_root / "tools" / "movelist_measure_jobs.txt",
            out_root / "tools" / "movelist_measured.txt",
        )


def _read_or_none(path: Path) -> Optional[str]:
    return path.read_text(encoding="utf-8") if path.exists() else None


def write_all(pages: Sequence[CharPage], outs: Outputs, subset: bool) -> None:
    """Writes the characters' pages and the shared files (job manifest, INDEX.md). A `subset` run keeps the other
    characters' blocks and rows of the shared files, so several runs on different characters do not undo each other."""
    for p in pages:
        write_text(outs.ml_dir / f"char_{p.char_id:02x}.ml", render_ml(p))
        write_text(outs.docs_dir / f"char_{p.char_id:02x}_{p.slug}.txt", render_txt(p))
    index = outs.docs_dir / "INDEX.md"
    if subset:
        write_text(outs.jobs, merge_jobs(pages, _read_or_none(outs.jobs)))
        write_text(index, render_index(pages, _read_or_none(index)))
    else:
        write_text(outs.jobs, render_jobs(pages))
        write_text(index, render_index(pages))


# ---------------------------------------------------------------------------
# Merge of measured results
# ---------------------------------------------------------------------------


@dataclass
class Measured:
    char_id: int
    move_id: str
    status: str
    st: str
    act: str
    act_hits: str
    rec: str
    hit: str
    blk: str
    note: str


def parse_measured(path: Path) -> List[Measured]:
    lines = path.read_text(encoding="utf-8").splitlines()
    if not lines or lines[0].strip() != RES_MAGIC:
        raise ValueError(f"{path}: first line must be {RES_MAGIC!r}")
    out: List[Measured] = []
    for n, line in enumerate(lines[1:], 2):
        if not line.strip() or line.startswith("#"):
            continue
        f = line.rstrip("\n").split("\t")
        if f[0] != "RES":
            continue
        f += [""] * (11 - len(f))
        out.append(Measured(int(f[1], 16), f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9], f[10]))
    return out


def _norm_num(v: str) -> str:
    v = v.strip()
    return v if v else "-"


def measured_page_values(res: Measured, computed: Dict[str, str]) -> Dict[str, str]:
    """The measured st/act/rec/hit/blk of an OK result as the movelist page prints them.

    `act` is `N(hits)` for a multi-hit move whose hits are not all on the first frame. A field the harness could not
    observe keeps the computed value: `keep_st`/`keep_act`/`keep_rec` in the note, or `-` for hit/blk (a whiff or an
    unblockable). A value longer than `MAX_FIELD` is cut, as on the page. `computed` is the row's st/act/rec/hit/blk
    before the measurement (`Row.values()`)."""
    act = _norm_num(res.act)
    hits = _norm_num(res.act_hits)
    act_s = act if hits in ("-", act) else f"{act}({hits})"
    measured = {"st": _norm_num(res.st), "act": act_s, "rec": _norm_num(res.rec), "hit": _norm_num(res.hit), "blk": _norm_num(res.blk)}
    notes = set(res.note.split(","))
    for k in ("st", "act", "rec"):  # the harness could not observe the field: keep the computed value
        if f"keep_{k}" in notes:
            measured[k] = computed.get(k, "-")
    for k in ("hit", "blk"):  # "-" means the advantage was not observed (whiff, unblockable): keep the computed value
        if measured[k] == "-":
            measured[k] = computed.get(k, "-")
    for k, v in measured.items():
        if len(v) > MAX_FIELD:
            measured[k] = v[:MAX_FIELD]
    return measured


def merge_measured(pages: Sequence[CharPage], results: Sequence[Measured]) -> List[dict]:
    """Overlay measured values onto the rows; return one entry per measured move that disagrees."""
    by_page = {p.char_id: p for p in pages}
    mismatches: List[dict] = []
    for res in results:
        page = by_page.get(res.char_id)
        if page is None:
            continue
        row = next((r for r in page.rows if r.move_id == res.move_id), None)
        if row is None:
            continue
        computed = dict(row.computed) if row.computed else row.values()
        row.measured_note = res.note
        if res.status != "OK":
            if row.src == "C":
                mismatches.append(_entry(page, row, computed, None, res))
            continue
        measured = measured_page_values(res, computed)
        row.st, row.act, row.rec, row.hit, row.blk = (measured[k] for k in ("st", "act", "rec", "hit", "blk"))
        row.src = "M"
        if row.rec != "-":
            stale = f"{row.name}: recovery continues in a later state, so it is not listed"
            row.notes = [n for n in row.notes if n != stale]
            page.notes = [n for n in page.notes if n != stale]
        skip = _dashed_columns(row, computed)
        if any(measured[k] != computed.get(k, "-") for k in measured if k not in skip):
            mismatches.append(_entry(page, row, computed, measured, res, skip))
    return mismatches


def _delta(a: str, b: str) -> Optional[int]:
    try:
        return int(b) - int(a)
    except ValueError:
        return None


def _dashed_columns(row: Row, computed: Dict[str, str]) -> Tuple[str, ...]:
    """The columns whose computed "-" is by design (`Row.adv_dash`); a column the generator did fill is still compared."""
    return tuple(k for k in row.adv_dash if computed.get(k, "-") == "-")


def _entry(
    page: CharPage, row: Row, computed: Dict[str, str], measured: Optional[Dict[str, str]], res: Measured, skip: Sequence[str] = ()
) -> dict:
    deltas = {}
    if measured:
        for k in computed:
            if k not in skip and measured.get(k) != computed[k]:
                deltas[k] = _delta(computed[k], measured[k])
    return {
        "char": f"{page.char_id:02x}",
        "name": page.name,
        "move_id": row.move_id,
        "move": row.name,
        "input": row.input,
        "status": res.status,
        "computed": computed,
        "measured": measured,
        "deltas": deltas,
        "note": res.note,
        "code_timers": row.timers,
    }


def render_mismatches(entries: Sequence[dict]) -> str:
    out = ["# Computed versus measured mismatches", "", f"{len(entries)} move(s) where the in-game measurement differs from the computed frame data.", ""]
    for e in entries:
        out.append(f"## {e['name']} ({e['char']}): {e['move']} `{e['move_id']}`")
        out.append("")
        out.append(f"Input `{e['input']}`, status {e['status']}.")
        out.append("")
        out.append("| Field | Computed | Measured | Delta |")
        out.append("|-------|---------:|---------:|------:|")
        for k in ("st", "act", "rec", "hit", "blk"):
            c = e["computed"].get(k, "-")
            m = e["measured"].get(k, "-") if e["measured"] else "-"
            d = e["deltas"].get(k)
            out.append(f"| {k} | {c} | {m} | {'' if d is None else format(d, '+d')} |")
        if e["note"]:
            out += ["", f"Harness note: {e['note']}"]
        for t in e["code_timers"]:
            out.append(f"- code timer: `{t}`")
        out.append("")
    return "\n".join(out)


# ---------------------------------------------------------------------------
# Check
# ---------------------------------------------------------------------------


def check_outputs(outs: Outputs, char_ids: Sequence[int]) -> List[str]:
    errors: List[str] = []
    jobs_ids: Dict[int, List[str]] = {}
    if not outs.jobs.exists():
        errors.append(f"missing {outs.jobs}")
    else:
        cur = None
        lines = outs.jobs.read_text(encoding="utf-8").splitlines()
        if not lines or lines[0] != JOB_MAGIC:
            errors.append("jobs: bad header")
        for n, line in enumerate(lines[1:], 2):
            f = line.split("\t")
            if f[0] == "CHAR" and len(f) == 3:
                cur = int(f[1], 16)
                jobs_ids[cur] = []
            elif f[0] == "JOB" and len(f) == 6 and cur is not None:
                jobs_ids[cur].append(f[1])
            else:
                errors.append(f"jobs:{n}: bad line {line!r}")
    for cid in char_ids:
        p = outs.ml_dir / f"char_{cid:02x}.ml"
        if not p.exists():
            errors.append(f"missing {p}")
            continue
        lines = p.read_text(encoding="utf-8").splitlines()
        if not lines or lines[0] != ML_MAGIC:
            errors.append(f"{p.name}: bad header")
            continue
        move_names = []
        for n, line in enumerate(lines[1:], 2):
            f = line.split("\t")
            kind = f[0]
            want = {"CHAR": 4, "ASSIST": 6, "TRAIT": 2, "MOVE": 11, "NOTE": 2}.get(kind)
            if want is None or len(f) != want:
                errors.append(f"{p.name}:{n}: bad {kind} line ({len(f)} fields)")
                continue
            if kind == "CHAR":
                if int(f[1], 16) != cid:
                    errors.append(f"{p.name}:{n}: id {f[1]} != {cid:02x}")
            elif kind == "MOVE":
                if f[1] not in SECTIONS:
                    errors.append(f"{p.name}:{n}: section {f[1]}")
                if f[9] not in ("M", "C", "-"):
                    errors.append(f"{p.name}:{n}: src {f[9]}")
                for v in f[4:9]:
                    if not v or len(v) > MAX_FIELD:
                        errors.append(f"{p.name}:{n}: field {v!r}")
                move_names.append(f[2])
        if not any(l.startswith("CHAR\t") for l in lines):
            errors.append(f"{p.name}: no CHAR line")
        if cid in jobs_ids and len(jobs_ids[cid]) != len(set(jobs_ids[cid])):
            errors.append(f"{p.name}: duplicate move ids in the job manifest")
        txts = list(outs.docs_dir.glob(f"char_{cid:02x}_*.txt"))
        if not txts:
            errors.append(f"char {cid:02x}: no text page")
    idx = outs.docs_dir / "INDEX.md"
    if not idx.exists():
        errors.append("missing INDEX.md")
    return errors


# ---------------------------------------------------------------------------
# Command line
# ---------------------------------------------------------------------------


def parse_chars(spec: Optional[str]) -> List[int]:
    if not spec:
        return list(ALL_CHARS)
    out = []
    for tok in spec.split(","):
        tok = tok.strip()
        if tok:
            out.append(int(tok, 16))
    return out


def main(argv: Optional[Sequence[str]] = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--chars", help="comma-separated hex ids, e.g. 00,05,1e (default: all 59)")
    ap.add_argument("--disc", type=Path, help="folder with PLXX_DAT.BIN (default ports/build-dist/disc)")
    ap.add_argument("--merge-measured", type=Path, metavar="PATH", help="overlay measured results (MVC2MRES 1) and write the mismatch report")
    ap.add_argument("--no-measured", action="store_true", help=f"do not auto-merge {MEASURED_NAME}")
    ap.add_argument("--check", action="store_true", help="verify the generated outputs; exit 0 when they pass")
    ap.add_argument("--out-root", type=Path, default=REPO_ROOT, help=argparse.SUPPRESS)
    ap.add_argument("--repo-root", type=Path, default=REPO_ROOT, help=argparse.SUPPRESS)
    args = ap.parse_args(argv)

    root = args.repo_root
    chars = parse_chars(args.chars)
    outs = Outputs.under(args.out_root)

    if args.check:
        errors = check_outputs(outs, chars)
        for e in errors:
            print("FAIL", e)
        print("CHECK", "PASS" if not errors else f"FAIL ({len(errors)} problems)", f"{len(chars)} characters")
        return 0 if not errors else 1

    disc = args.disc
    ref_data = fd.load_char_binary(root, 0, disc)
    ref_damage = fd.damage_durations(ref_data)
    bounce_rules = c_data.parse_bounce_rules(root)

    pages: List[CharPage] = []
    for cid in chars:
        try:
            pages.append(build_page(root, cid, disc, bounce_rules=bounce_rules, ref_damage=ref_damage))
        except Exception as exc:  # one bad character must not stop the others
            print(f"WARN char {cid:02x}: {type(exc).__name__}: {exc}", file=sys.stderr)
            pages.append(CharPage(cid, char_name(cid), notes=[f"generation failed: {exc}"]))

    mismatches: Optional[List[dict]] = None
    measured_path = args.merge_measured
    if measured_path is None and not args.no_measured:
        auto = outs.measured
        if auto.exists():
            measured_path = auto
    if measured_path is not None:
        mismatches = merge_measured(pages, parse_measured(measured_path))

    subset = bool(args.chars)
    write_all(pages, outs, subset=subset)
    if mismatches is not None:
        shown = mismatches
        if subset:
            shown = merge_mismatches(mismatches, _read_or_none(outs.docs_dir / "mismatches.json"), chars)
        write_text(outs.docs_dir / "mismatches.md", render_mismatches(shown))
        write_text(outs.docs_dir / "mismatches.json", json.dumps(shown, indent=2) + "\n")

    rows = sum(len(p.rows) for p in pages)
    msg = f"{len(pages)} characters, {rows} rows"
    if mismatches is not None:
        msg += f", {len(mismatches)} mismatches"
    print(msg)
    return 0


if __name__ == "__main__":
    sys.exit(main())
