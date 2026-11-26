#!/usr/bin/env python3
"""Generate the character movelists: runtime `.ml` files, text exports, the measurement job manifest and the
computed-versus-measured merge report.

    python tools/gen_movelists.py                      # all 59 characters
    python tools/gen_movelists.py --chars 00,05,1e     # a subset (the shared outputs keep the other characters' parts)
    python tools/gen_movelists.py --merge-measured results.txt   # one MVC2MRES file or a folder of them
    python tools/gen_movelists.py --no-measured        # computed values only
    python tools/gen_movelists.py --check

When the folder tools/movelist_measured/ exists (written by tools/c/build/measure_movelists) its files are merged
automatically, so a regeneration never drops the measured `[M]` rows; `--no-measured` skips them and `--merge-measured PATH`
replaces them.

Frame data is computed from each character's `PLXX_DAT.BIN` (`tools/move_editor/frame_data.py`); moves and their
versions come from `move_catalog.py`; a curated page adds hand-written rows and properties through the optional
fields of `tools/move_editor/move_overrides/char_XX.json` (see `docs/movelists/README.md`-style notes in
`handoff` and the `OVERRIDE FIELDS` section below).

Outputs (under `--out-root`, the repository root by default):

    ports/port/dist/movelists/char_XX.ml     runtime data, one tab-separated record per line
    docs/movelists/char_XX_<slug>.txt        plain-text page
    docs/movelists/INDEX.md
    tools/movelist_measure_jobs/char_XX.txt  jobs for the in-game measurement harness (`MVC2MJOB 1`, then the
                                             character's CHAR and JOB lines)
    docs/movelists/mismatches/               only when measured results are merged: char_XX.json and char_XX.md per
                                             character with a mismatch, and INDEX.md
    tools/movelist_measured/char_XX.txt      persisted measured results (`MVC2MRES 1`, then the character's RES lines;
                                             read, never written, by this script)

OVERRIDE FIELDS (all optional, added to the `char_XX.json` the move catalog already reads)::

    "full_page": true, "traits": ["..."],
    "assists": {"alpha": {"name": "...", "type": "Projectile", "notes": ""}, "beta": {...}, "gamma": {...}},
                        (an assist may also carry `"shot_hit": {"no": "0x30", "source": "shl00_00.c:21-26,83,213"}`: the hit row of its shot, for
                        a projectile whose row the catalog cannot read from a table of the shot's file; `source` is required)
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
    "moves.sp_x.measure.<version or *>.busy_timer": {"ticks": 181, "state": "21:9", "from": 12, "source": "s_pl36.c:932,960"}
                        (a code timer holds the fighter in the move longer than its animations last; the ticks it adds are
                        added to the recovery, or to the busy time of a move with no hitbox. `ticks` is the number of
                        passes the routine counts, `state` and `from` say how many of them already lie inside the
                        listed state's animation (a timer that ends before the animation makes the extra negative; `from` is the
                        sum of the `ctr` of the frames before the one whose signal sets the timer: `pl_char_move` loads that
                        frame and the routine sets the timer in the same pass, and the first count is the next one), `then`
                        lists states set after the timer ends that a move timed from its primary state alone does not count,
                        `source` cites the lines it was read from; see `busy_timer_extra`. Add it only where the value read from
                        the code reproduces the measurement within a frame. A malformed one stops the build, naming the file
                        and the move; see `validate_busy_timer`. A move whose routine sets `pl_hyper_start` / `pl_hyper_flash`
                        and has no hitbox also adds the super freeze, read from `hyper_ef.c` (`super_freeze_ticks`): no
                        override needed)
    "moves.sp_x.followups[].measure.busy_timer", "command_normals[].measure.busy_timer": the same field for a follow-up or a command
                        normal (`build_followups`, `build_command_normals`); the entry may also carry `"routines": {"21:3": ["name"]}`
                        (the routines that set each state) and `"freeze": true` (the move starts a super freeze)
    "moves.sp_x.measure.<version or *>.loops": {"state": "21:6", "count": 2, "enter": 9, "then": "21:5", "source": "s_pl1e.c:1421,1431"}
                        (the code replays one animation `count` times, Akuma's Tatsumaki: the move rises for `enter` ticks,
                        plays `state` `count` times and then sets `then`; see `apply_loops`. The same care as `busy_timer`)
    "moves.sp_x.spawn": {"atck_no": 48, "source": "src/shl00_00.c:21-26,83,213"}
                        (the hit row the shot's own routine gives where it takes it from a table of its own and the catalog
                        reads another; the other keys are `signal`, `delay` and `end_entered`, see `spawn_hint_for`. A
                        `source` line is required)
    "moves.sp_x.measure.<version or *>.attack": true
                        (the fallback for a move that hits but whose hit row the code gives in a way the catalog cannot read:
                        it is measured as an attack. Dan's Danku (`atck_no = pl_w->cg_flag1`) and the tables indexed by
                        `atck_level` are read by the generator now, so those rows no longer need it)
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
import dataclasses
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

from move_editor import c_data, code_timing, frame_data as fd, move_catalog as mc, rearm, shot_hit  # noqa: E402
from move_editor import flash_call as flash_reader  # noqa: E402
from move_editor import routine_run as rr  # noqa: E402
from move_editor.constants import CHAR_BY_ID  # noqa: E402

ML_MAGIC = "MVC2ML 1"
JOB_MAGIC = "MVC2MJOB 1"
RES_MAGIC = "MVC2MRES 1"
MEASURED_NAME = "tools/movelist_measured"  # a folder: one MVC2MRES file per character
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
    spawn: Dict[str, object] = field(default_factory=dict)  # the move's `spawn` override (see `spawn_hint_for`)
    unused: bool = False  # the override file marks the move "skip": the game never starts it
    form: Optional[str] = None  # the character's form (`mc.FormsCfg.forms` id) the move is for; None: the same in every form
    recipe: Dict[str, object] = field(default_factory=dict)  # kind, air, extra props, defence flags, ... (see `refill`)
    # the columns ("hit", "blk", "rec") the generator leaves at "-" on purpose (an airborne move: its advantage depends
    # on where it lands; an animation that ends on an active frame: its recovery runs in a later state). The page shows
    # the measured number there, and a difference is not a mismatch (`merge_measured`).
    adv_dash: Tuple[str, ...] = ()
    # the ticks the fighter is busy in a move with no hitbox, from the routine run (`routine_run.busy_from_run`); None where the
    # run gave nothing. `force_non_attack` lists it where it has it.
    run_busy: Optional[int] = None

    def values(self) -> Dict[str, str]:
        return {"st": self.st, "act": self.act, "rec": self.rec, "hit": self.hit, "blk": self.blk}


@dataclass
class AssistRow:
    slot: str  # alpha | beta | gamma
    name: str  # the move the partner does, with its strength: "Shoryuken (H)"
    kind: str  # the select screen's type: "Anti-air", "Projectile", ...
    thc: str  # the hyper the partner does in a team hyper combo
    props: List[str] = field(default_factory=list)  # Pos:+80, Dmg:.., hit level, reaction, bounces, Dur:..F
    # the stance the partner starts the move in (`mc.assist_air`): False standing, True in the air, None when the code does
    # not settle it (every stance's states and hits); the page does not show it, the move editor reads it
    air: Optional[bool] = None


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


SRC_ROOT = REPO_ROOT  # where `src/s_plXX.c` is read from (`main` points it at `--repo-root`)


def init_step_of(
    data: Optional[fd.PlDatCharData],
    states: Sequence[Tuple[int, int, bool]],
    routines: Dict[Tuple[int, int], Tuple[str, ...]],
) -> Optional[code_timing.InitStep]:
    """Whether the routine that starts the move runs `pl_char_move` in the same call as its `pl_char_set` (so the
    animation's first tick is spent and the busy time is one call shorter). The first state with a routine is the
    one the move starts in; None when the source or the routine is not found."""
    if data is None:
        return None
    src = mc._load_src(SRC_ROOT / "src" / f"s_pl{data.char_id:02x}.c")
    if src is None:
        return None
    consts = _consts_for(data.char_id, src)
    for g, a, eff in states:
        names = routines.get((g, a))
        if eff or not names:
            continue
        found = [code_timing.init_step(src.funcs, n, (g, a), src.tables, consts) for n in names]
        if any(f is None for f in found):
            return None  # a routine the reader cannot follow, or that does not set the state in its first call
        return found[0] if all(f.steps == found[0].steps for f in found) else None
    return None


def flash_call_of(
    data: Optional[fd.PlDatCharData],
    states: Sequence[Tuple[int, int, bool]],
    routines: Dict[Tuple[int, int], Tuple[str, ...]],
) -> Optional[flash_reader.FlashCall]:
    """The call of the move's fighter routines that starts its super freeze (`flash_call.flash_call`); None when the
    source or a routine is not found, or the reader cannot tell (the row then keeps the timing it had without it)."""
    if data is None:
        return None
    src = mc._load_src(SRC_ROOT / "src" / f"s_pl{data.char_id:02x}.c")
    if src is None:
        return None
    fighter = {(g, a): tuple(routines[(g, a)]) for g, a, eff in states if not eff and routines.get((g, a))}
    if not fighter:
        return None
    return flash_reader.flash_call(src.funcs, fighter, src.tables, _consts_for(data.char_id, src))


def _consts_for(char_id: int, src) -> Dict[str, int]:
    """The numbers the routines name: the animation groups, the character's header and the file's own `#define`s."""
    out: Dict[str, int] = dict(mc._parse_defs(SRC_ROOT, char_id).values)
    out.update(code_timing.parse_defines(src.stripped))
    return out


def end_entered_of(
    data: Optional[fd.PlDatCharData],
    states: Sequence[Tuple[int, int, bool]],
    routines: Dict[Tuple[int, int], Tuple[str, ...]],
) -> Tuple[Tuple[int, int], ...]:
    """The fighter states (after the first) that the move's code is seen to enter because the animation before them ran
    out: the routine that sets the state does it inside `if( pl_char_move( .. ) < 0 )`, or sets it at once and the routine
    before it hands over only there (`code_timing.handover_by_end`, `bumps_on_end`). A state set for another reason (a timer,
    a speed), or not read, is left out."""
    if data is None:
        return ()
    src = mc._load_src(SRC_ROOT / "src" / f"s_pl{data.char_id:02x}.c")
    if src is None:
        return ()
    consts = _consts_for(data.char_id, src)
    fighter = [(g, a) for g, a, eff in states if not eff]
    out = []
    for before, after in zip(fighter, fighter[1:]):
        kinds = {code_timing.handover_by_end(src.funcs, n, after, src.tables, consts) for n in routines.get(after, ())}
        if kinds == {"end"} or (
            kinds == {"set"} and any(code_timing.bumps_on_end(src.funcs, n) for n in routines.get(before, ()))
        ):
            out.append(after)
    return tuple(out)


_effect_step_cache: Dict[Tuple[str, int, int], Optional[code_timing.InitStep]] = {}


def effect_steps_of(
    data: Optional[fd.PlDatCharData],
    states: Sequence[Tuple[int, int, bool]],
    routines: Dict[Tuple[int, int], Tuple[str, ...]],
) -> Tuple[Tuple[int, int, int], ...]:
    """The effect animations of the move whose own init routine (the effect's, in `src/shlXX_YY.c`) runs
    `pl_char_move` in the call that sets them: `(group, anim, 1)` for each. The routine is looked for in the character's
    `src/shlXX_YY.c` and `src/plsXX_YY.c`; an animation the reader cannot place in the effect's first call, or whose init
    routine is in another file, is left out."""
    if data is None:
        return ()
    out = []
    for g, a, eff in states:
        names = routines.get((g, a))
        if not eff or not names:
            continue
        paths = sorted((SRC_ROOT / "src").glob(f"shl{data.char_id:02x}_*.c")) + sorted((SRC_ROOT / "src").glob(f"pls{data.char_id:02x}_*.c"))
        for path in paths:
            src = mc._load_src(path)
            if src is None or not any(n in src.funcs for n in names):
                continue
            key = (str(path), g, a)
            if key not in _effect_step_cache:
                _effect_step_cache[key] = code_timing.effect_init_step(src.funcs, (g, a), src.tables, _consts_for(data.char_id, src))
            found = _effect_step_cache[key]
            if found is not None:
                if found.steps:
                    out.append((g, a, 1))
                break
    return tuple(out)


def spawn_hint_for(
    data: Optional[fd.PlDatCharData],
    states: Sequence[Tuple[int, int, bool]],
    routines: Dict[Tuple[int, int], Tuple[str, ...]],
    over: Optional[dict] = None,
) -> fd.SpawnHint:
    """The code's say on a projectile's spawn tick: the init routine's step and the animation flag its move routine
    tests (both read from `src/s_plXX.c`), and a move's `spawn` override (`signal`, `delay`, `end_entered`, with the
    `source` line that shows it). `atck_no` in the same override replaces the move's hit row (`fill_timing`). `end_entered` lists states (`"22:9"`) the code enters because the animation before
    them ran out, where the reader cannot tell (`code_timing.bumps_on_end` gives None); they are added to the ones it
    finds."""
    over = over or {}
    if over and not over.get("source"):
        raise ValueError("a `spawn` override needs a `source` (s_plXX.c:line)")
    step = init_step_of(data, states, routines)
    first = next(((g, a) for g, a, eff in states if not eff and routines.get((g, a))), None)
    rival = late = type_mask = 0
    flag_field = ""
    flag_value: Optional[int] = None
    flag_prior: Tuple[Tuple[int, Optional[int]], ...] = ()
    signal = str(over.get("signal", ""))
    steps = step is not None and step.steps
    if "step" in over:
        steps = bool(over["step"])  # the states come from the override, which has no routine to read
    flagged = bool(signal)
    if over.get("rival"):
        rival = int(str(over["rival"]), 0)
    if data is not None and not flagged:
        src = mc._load_src(SRC_ROOT / "src" / f"s_pl{data.char_id:02x}.c")
        names = [n for g, a, e in states if not e for n in routines.get((g, a), ())]
        flag = (
            code_timing.spawn_flag(src.funcs, names[0], src.tables, _consts_for(data.char_id, src))
            if src is not None and names
            else None
        )
        if flag is not None and not flag.same_anim and flag.func in names[2:]:
            flag = None  # a routine that runs during a later state tests it, so the time to it is not the first animation's
        if flag is not None:
            flagged = True
            if flag.kind == "end":
                signal = "end"
            else:
                rival = flag.mask if flag.kind == "rival" else 0
                type_mask = flag.mask if flag.kind in ("type", "flag1", "prm") else 0
                flag_value = flag.value
                flag_prior = flag.prior
                if flag.kind in ("flag1", "prm") or flag.value is not None or flag.prior:
                    flag_field = flag.kind
                late = int(flag.late)
    return fd.SpawnHint(
        step=int(steps),
        rival=rival,
        late=late,
        signal=signal,
        delay=int(over.get("delay", 0)),
        flagged=flagged,
        step_state=first,
        eff_step=effect_steps_of(data, states, routines),
        end_entered=end_entered_of(data, states, routines) + tuple(mc._ref(v) for v in over.get("end_entered") or ()),
        type_mask=type_mask,
        flag_field=flag_field,
        flag_value=flag_value,
        flag_prior=flag_prior,
    )


def shot_hit_of(
    data: Optional[fd.PlDatCharData],
    states: Sequence[Tuple[int, int, bool]],
    routines: Dict[Tuple[int, int], Tuple[str, ...]],
    timing: fd.TimingResult,
) -> Optional[shot_hit.ShotHit]:
    """What the shot's routines say about its hit (`shot_hit.shot_owner_stop`, `shot_hit.shot_register_lag`), for the
    advantage of a projectile row. The shot is the one whose routines the move's effect state names, found in the
    character's `src/shlXX_YY.c` and `src/plsXX_YY.c` as `effect_steps_of` finds it. None when the row is not a projectile,
    the file is not found, or neither reader can tell (the row then keeps the advantage the timing gives).

    The lag is read only when the model counts the shot's box from its first tick (the effect state the timing took has
    its first attack box on tick 1, or none): the init animation the reader checks is then the one the model times."""
    if data is None or not timing.projectile:
        return None
    seqs = []
    for g, a, eff in states:
        fr = data.frames(g, a)
        if eff and fr:
            seqs.append((g, a, fd.compute_sequence_timing(fr, data.frame_boxes, fd.HOLD_DUR, count_atk_flag=False)))
    chosen = next((x for x in seqs if x[2].is_attack), seqs[0] if seqs else None)
    if chosen is None:
        return None
    names = routines.get((chosen[0], chosen[1]))
    if not names:
        return None
    paths = sorted((SRC_ROOT / "src").glob(f"shl{data.char_id:02x}_*.c")) + sorted((SRC_ROOT / "src").glob(f"pls{data.char_id:02x}_*.c"))
    for path in paths:
        src = mc._load_src(path)
        if src is None or not any(n in src.funcs for n in names):
            continue
        anchors = [n for g, a, _t in seqs for n in routines.get((g, a), ()) if n in src.funcs]
        consts = _consts_for(data.char_id, src)

        def boxed(g: int, a: int) -> Optional[bool]:
            fr = data.frames(g, a)
            if not fr:
                return None
            return fd.compute_sequence_timing(fr, data.frame_boxes, fd.HOLD_DUR, count_atk_flag=False).startup == 1

        owner = shot_hit.shot_owner_stop(src.funcs, anchors, src.tables)
        lag = None
        if (chosen[2].startup or 1) == 1:
            lag = shot_hit.shot_register_lag(src.funcs, anchors, boxed, src.tables, consts, src.stripped)
        aux_texts = [
            s.stripped for p in sorted((SRC_ROOT / "src").glob(f"pls{data.char_id:02x}_*.c"))
            if (s := mc._load_src(p)) is not None
        ]
        rearm = shot_hit.shot_rearm(src.funcs, anchors, src.tables, aux_texts)
        if owner is None and lag is None and rearm is None:
            return None
        if rearm is not None:
            return shot_hit.ShotHit(owner, lag, rearm[0], rearm[1], rearm[2])
        return shot_hit.ShotHit(owner, lag)
    return None


def shot_atck_no_of(
    data: Optional[fd.PlDatCharData],
    states: Sequence[Tuple[int, int, bool]],
    routines: Dict[Tuple[int, int], Tuple[str, ...]],
    timing: fd.TimingResult,
    level: Optional[int] = None,
) -> Optional[int]:
    """The `atck_no` a shot's init routine sets on its own work (`shot_hit.shot_atck_no`), for projectile rows."""
    if data is None or not timing.projectile:
        return None
    seqs = []
    for g, a, eff in states:
        fr = data.frames(g, a)
        if eff and fr:
            seqs.append((g, a, fd.compute_sequence_timing(fr, data.frame_boxes, fd.HOLD_DUR, count_atk_flag=False)))
    chosen = next((x for x in seqs if x[2].is_attack), seqs[0] if seqs else None)
    if chosen is None:
        return None
    names = routines.get((chosen[0], chosen[1]))
    if not names:
        return None
    paths = sorted((SRC_ROOT / "src").glob(f"shl{data.char_id:02x}_*.c")) + sorted((SRC_ROOT / "src").glob(f"pls{data.char_id:02x}_*.c"))
    for path in paths:
        src = mc._load_src(path)
        if src is None or not any(n in src.funcs for n in names):
            continue
        anchors = [n for g, a, _t in seqs for n in routines.get((g, a), ()) if n in src.funcs]
        consts = _consts_for(data.char_id, src)
        return shot_hit.shot_atck_no(src.funcs, anchors, (chosen[0], chosen[1]), level, src.tables, consts, src.stripped)
    return None


def _fmt_active(t: fd.TimingResult) -> str:
    if t.projectile or not t.is_attack:
        return "-"
    if t.active_gaps > 0:
        return f"{t.active}({t.active_hits})"
    return str(t.active)


def _dash(v: object) -> str:
    return "-" if v is None else str(v)


def busy_timer_extra(
    data: fd.PlDatCharData, states: Sequence[Tuple[int, int, bool]], busy_timer: Optional[dict], summed: bool = False
) -> int:
    """The ticks a code timer keeps the fighter in a move beyond the length of its listed states (the override field
    `busy_timer`, see `fill_timing`).

    `ticks` is how many ticks the timer holds the move for: the number of times the routine counts it, so a timer set to N
    and tested with `--t < 0` is N + 1. Without `state` the timer starts when the listed states end and all of `ticks` is extra.
    With `state` (`"G:A"`, one of the move's own states) the timer starts counting after `from` ticks of that state's
    animation (default: after its last tick). `from` is the sum of the `ctr` of the frames before the one whose signal sets
    the timer: `pl_char_move` loads that frame and the routine sets the timer in the same pass (s_pl36.c:926-932,
    `reality_wait`: the `ftype` 1 frame of 21:9 starts on tick 12), and the first count is the next pass.
    So the animation's remaining ticks run inside the timer and are not counted twice;
    a timer that ends before the animation does (Hood's Tell Me, `ticks` 21 in a 35-tick state) makes the extra negative.
    `then` lists the states the routine sets once the timer ends (`pl_char_set(..., end_tbl[..])`); a move that is timed from its
    primary state alone (`compute_move_timing`) does not count them, so their lengths are added. `summed` says every state of the
    move is already added up (a projectile or a move with no hitbox), so `then` adds nothing."""
    if not isinstance(busy_timer, dict):
        return 0

    def length(ref) -> int:
        g, a = (int(x) for x in str(ref).split(":")[:2])
        fr = data.frames(g, a) if any((sg, sa) == (g, a) and not eff for sg, sa, eff in states) else None
        return fd.compute_sequence_timing(fr, data.frame_boxes, fd.HOLD_DUR, count_atk_flag=False).total if fr else 0

    ticks = int(busy_timer.get("ticks") or 0)
    overlap = 0
    ref = busy_timer.get("state")
    if ref:
        total = length(ref)
        overlap = max(0, total - int(busy_timer.get("from", total))) if total else 0
    then = 0 if summed else sum(length(r) for r in busy_timer.get("then") or ())
    return ticks - overlap + then


BUSY_TIMER_KEYS = ("ticks", "state", "from", "then", "source")
_STATE_REF = re.compile(r"\d+:\d+")


def validate_busy_timer(bt: object, where: str) -> None:
    """Raise a ValueError naming `where` (the override file and the move) when a `busy_timer` field is malformed.

    `ticks` (a whole number, 0 or more) is required; `state` is `"G:A"`, `from` (a whole number, 0 or more) needs a `state`,
    `then` is a list of `"G:A"`, `source` is the text that cites the lines the numbers were read from."""
    def bad(why: str) -> ValueError:
        return ValueError(f"{where}: {why} (busy_timer is {json.dumps(bt, ensure_ascii=False)})")

    def whole(v: object) -> bool:
        return isinstance(v, int) and not isinstance(v, bool) and v >= 0

    if not isinstance(bt, dict):
        raise bad("busy_timer must be an object")
    for k in bt:
        if k not in BUSY_TIMER_KEYS:
            raise bad(f"unknown field {k!r} (known: {', '.join(BUSY_TIMER_KEYS)})")
    if not whole(bt.get("ticks")):
        raise bad("`ticks` must be a whole number, 0 or more")
    if "state" in bt and not (isinstance(bt["state"], str) and _STATE_REF.fullmatch(bt["state"])):
        raise bad("`state` must be a string like \"21:9\" (animation group:animation)")
    if "from" in bt:
        if "state" not in bt:
            raise bad("`from` counts ticks of `state`, so it needs a `state`")
        if not whole(bt["from"]):
            raise bad("`from` must be a whole number, 0 or more")
    if "then" in bt and not (
        isinstance(bt["then"], list) and all(isinstance(r, str) and _STATE_REF.fullmatch(r) for r in bt["then"])
    ):
        raise bad("`then` must be a list of strings like \"21:3\"")
    if not (isinstance(bt.get("source"), str) and bt["source"].strip()):
        raise bad("`source` must name the lines the timer was read from")


LOOPS_KEYS = ("state", "count", "enter", "then", "source")


def validate_loops(lp: object, where: str) -> None:
    """Raise a ValueError naming `where` when a `loops` field is malformed: `state` (`"G:A"`), `count` (1 or more) and `enter`
    (0 or more) are required, `then` is an optional `"G:A"`, `source` cites the lines the numbers were read from."""
    def bad(why: str) -> ValueError:
        return ValueError(f"{where}: {why} (loops is {json.dumps(lp, ensure_ascii=False)})")

    if not isinstance(lp, dict):
        raise bad("loops must be an object")
    for k in lp:
        if k not in LOOPS_KEYS:
            raise bad(f"unknown field {k!r} (known: {', '.join(LOOPS_KEYS)})")
    if not (isinstance(lp.get("state"), str) and _STATE_REF.fullmatch(lp["state"])):
        raise bad("`state` must be a string like \"21:6\" (animation group:animation)")
    for k, low in (("count", 1), ("enter", 0)):
        v = lp.get(k)
        if not (isinstance(v, int) and not isinstance(v, bool) and v >= low):
            raise bad(f"`{k}` must be a whole number, {low} or more")
    if "then" in lp and not (isinstance(lp["then"], str) and _STATE_REF.fullmatch(lp["then"])):
        raise bad("`then` must be a string like \"21:5\"")
    if not (isinstance(lp.get("source"), str) and lp["source"].strip()):
        raise bad("`source` must name the lines the loop was read from")


def validate_busy_timers(over: dict, char_id: int) -> None:
    """Validate every `busy_timer` and `loops` of a character's override (see `validate_busy_timer`, `validate_loops`)."""
    for key, mv in (over.get("moves") or {}).items():
        for ver, ov in ((mv or {}).get("measure") or {}).items():
            if isinstance(ov, dict) and "busy_timer" in ov:
                validate_busy_timer(ov["busy_timer"], f"char_{char_id:02x}.json: moves.{key}.measure.{ver}.busy_timer")
            if isinstance(ov, dict) and "loops" in ov:
                validate_loops(ov["loops"], f"char_{char_id:02x}.json: moves.{key}.measure.{ver}.loops")
        for fu in (mv or {}).get("followups") or []:
            if "busy_timer" in (fu.get("measure") or {}):
                validate_busy_timer(fu["measure"]["busy_timer"], f"char_{char_id:02x}.json: moves.{key}.followups.{fu.get('id')}.busy_timer")
    for cn in over.get("command_normals") or []:
        if "busy_timer" in (cn.get("measure") or {}):
            validate_busy_timer(cn["measure"]["busy_timer"], f"char_{char_id:02x}.json: command_normals.{cn.get('key')}.busy_timer")


def apply_loops(
    data: fd.PlDatCharData, states: Sequence[Tuple[int, int, bool]], timing: fd.TimingResult, loops: Optional[dict]
) -> fd.TimingResult:
    """The timing of a move whose code replays one animation a counted number of times (the override field `loops`).

    Akuma's Tatsumaki rises for `enter` ticks, then plays the spin animation (`state`) `count` times: the code sets
    `timer0 = atck_level * 2 + 1` and `tatsumaki_spin` ends the spin when `--timer0 < 0` at the end of an animation pass
    (`s_pl1e.c:1421,1431-1433`), so `count` is `timer0 + 1`. `enter` is the code's own length of the rise (`s_pl1e.c:1394-1395,
    1415`: it goes on while the vertical speed keeps its sign, 3.0 / 0.375 = 8 calls after the init call, then the spin starts on the
    next tick). `then` is the animation the routine sets after the last pass; it is the whole of the recovery beyond the last pass.

    The primary state's own startup and the active ticks it has before the first pass are kept (the primary must end by `enter`);
    each pass adds its own active ticks and the span runs to the last active frame of the last pass. The hit-stop table is dropped (the
    primary's rows are not the ones the last hit connects on). A reference that is not one of the move's own fighter states, or
    a move that is not an attack, leaves the timing as it is."""
    if not loops or not timing.is_attack or timing.projectile:
        return timing
    g, a = (int(x) for x in str(loops["state"]).split(":")[:2])
    if not any((sg, sa) == (g, a) and not eff for sg, sa, eff in states):
        return timing
    fr = data.frames(g, a)
    if not fr:
        return timing
    seq = fd.compute_sequence_timing(fr, data.frame_boxes, fd.HOLD_DUR, count_atk_flag=False)
    if not seq.is_attack:
        return timing
    count, enter = int(loops["count"]), int(loops["enter"])
    then = 0
    if loops.get("then"):
        tg, ta = (int(x) for x in str(loops["then"]).split(":")[:2])
        # like `state`, `then` must be one of the move's own fighter states, so a wrong reference adds nothing
        tfr = data.frames(tg, ta) if any((sg, sa) == (tg, ta) and not eff for sg, sa, eff in states) else None
        then = fd.compute_sequence_timing(tfr, data.frame_boxes, fd.HOLD_DUR, count_atk_flag=False).total if tfr else 0
    last_end = enter + (count - 1) * seq.total + seq.last_active_end
    hits = timing.active_hits + count * seq.active_hits
    active = last_end - (timing.startup or 0) + 1
    return dataclasses.replace(
        timing,
        active=active,
        active_hits=hits,
        active_gaps=active - hits,
        last_active_end=last_end,
        recovery=seq.total - seq.last_active_end + then,
        total=enter + count * seq.total + then,
        hit_tick=enter + (count - 1) * seq.total + seq.hit_tick,
        run_count=timing.run_count + count * seq.run_count,
        rows=(),
        hit_row=-1,
    )


_FREEZE_CACHE: Dict[Path, int] = {}


def super_freeze_ticks(root: Path) -> int:
    """The ticks the game stands still for a super freeze: the effect `hyper_ef_nml_init` starts counts `timer0 = N` down
    in `hyper_ef_nml_move` (`--timer0 >= 0`, N passes) after its own first pass, so the game is stopped for N + 1 ticks
    (`src/hyper_ef.c`). Read from the source, so a change there changes the movelist."""
    path = Path(root) / "src" / "hyper_ef.c"
    if path not in _FREEZE_CACHE:
        m = re.search(r"hyper_ef_nml_init\s*\([^)]*\)\s*\{[^}]*?timer0\s*=\s*(\d+)\s*;", path.read_text(encoding="utf-8", errors="replace"))
        if not m:
            raise ValueError(f"{path}: the super freeze length (`timer0 = N` in hyper_ef_nml_init) was not found")
        _FREEZE_CACHE[path] = int(m.group(1)) + 1
    return _FREEZE_CACHE[path]


def move_hit_row(
    m: mc.MoveEntry, vkey: str, data: fd.PlDatCharData, states: Sequence[Tuple[int, int, bool]], air: Optional[bool] = None
) -> Optional[int]:
    """`m.primary_hit(vkey, air)`, or the animation's own mark for a move whose hit row is `atck_no = pl_w->cg_flag1`. `air` is
    the stance the row starts the move in (`webball_init` takes 54 on the ground and 57 in the air, `src/s_pl0c.c:1499-1521`)."""
    hit = m.primary_hit(vkey, air)
    if hit is None and m.hit_from_mark:
        hit = mark_hit_row(data, states)
    return hit


def mark_hit_row(data: fd.PlDatCharData, states: Sequence[Tuple[int, int, bool]]) -> Optional[int]:
    """The hit row a move gets from its animation: the last non-zero `flag1` of its fighter states.

    A routine that does `atck_no = pl_w->cg_flag1` (`MoveEntry.hit_from_mark`; Dankuukyaku, `s_pl23.c:1528-1534`) takes the row of
    the animation's current frame, so there is no constant for the catalog to find. Each strike of the kick carries its own mark
    (`PL23` anim 8: 60, 61, 62), and the move's recovery and the advantage follow the last one. The `+ 28` a team_type 3
    fighter adds (`s_pl23.c:1530`) is not applied: the page lists the normal fighter."""
    last: Optional[int] = None
    for g, a, eff in states:
        fr = data.frames(g, a)
        if eff or not fr:
            continue
        for f in fr:
            if f.flag1:
                last = f.flag1
    return last


# The routine run is on in every build; the tests switch it off to compare a page with and without it (no environment
# variable reaches it, so a page written with it off cannot pass `--check` unnoticed).
ROUTINE_RUN = True


def routine_run_of(
    data: Optional[fd.PlDatCharData],
    states: Sequence[Tuple[int, int, bool]],
    routines: Dict[Tuple[int, int], Tuple[str, ...]],
    level: Optional[int],
    airborne: bool,
    freeze: int,
    use_run: bool = True,
    facing: Optional[int] = None,
    sp_type: Optional[int] = None,
    presses: bool = False,
    act_st: Optional[int] = None,
    routine_2: Optional[int] = None,
    guard: Optional[Tuple[int, int]] = None,
) -> Optional[rr.RoutineRun]:
    """`guard` makes the run the guarded pass of the block column (`routine_run.routine_run`'s `guard`).

    The pass-by-pass run of the move's routines (`routine_run.routine_run`), or None where it cannot tell (the row then keeps
    the numbers the animations and the overrides give). The entry is the dispatcher of the first fighter state that has routines
    (`routine_run.entry_for`); a run whose first state is not that state, or that plays a fighter state the row does not list, is
    not the move the row describes and gives None. The character's main routine (`plXX_main`) runs before the move's routine in
    each tick (`routine_run.Machine.run_main`). `ROUTINE_RUN` False switches the run off; only the tests set it."""
    if data is None or not use_run or not ROUTINE_RUN:
        return None
    first = next(((g, a) for g, a, eff in states if not eff and routines.get((g, a))), None)
    if first is None:
        return None
    src = mc._load_src(SRC_ROOT / "src" / f"s_pl{data.char_id:02x}.c")
    if src is None:
        return None
    entry = rr.entry_for(src.funcs, routines[first])
    if entry is None:
        code_timing.unknown_log.append((routines[first][0], "run: no single dispatcher starts the move's first state"))
        return None
    reach = rr.reach_of(src.funcs, entry)
    unreached = [routines[(g, a)] for g, a, eff in states if not eff and routines.get((g, a)) and not any(r in reach for r in routines[(g, a)])]
    if unreached:
        # the row lists a state the entry cannot reach: the move picks among alternatives above the entry (Weapon Activation picks its
        # item with `item_jmp[lw->item]`, `src/s_pl1c.c:3466-3474`), so the run starts at the routine that reaches them all and
        # follows the picks itself (a pick on a value it does not hold gives None)
        entry = rr.entry_covering(src.funcs, [routines[first]] + unreached)
        if entry is None:
            code_timing.unknown_log.append((routines[first][0], "run: no single dispatcher reaches every state the row lists"))
            return None
    run = rr.routine_run(
        src.funcs, src.tables, _consts_for(data.char_id, src), data, entry, level,
        freeze=freeze or None, int_tables=src.int_tables, airborne=airborne, facing=facing, main=f"pl{data.char_id:02x}_main", sp_type=sp_type,
        presses=presses, act_st=act_st, file_defs=rr.file_defines(src.stripped), routine_2=routine_2, guard=guard,
    )
    if run is None:
        return None
    listed = {(g, a) for g, a, eff in states if not eff}
    if not run.states or (not routine_2 and (run.states[0].group, run.states[0].anim) != first) or (routine_2 and (run.states[0].group, run.states[0].anim) not in listed):
        code_timing.unknown_log.append((entry, f"run: the first state is not {first[0]}:{first[1]}, the row's first state"))
        return None
    extra = [(s.group, s.anim) for s in run.states if (s.group, s.anim) not in listed]
    if extra:
        code_timing.unknown_log.append((entry, f"run: plays {extra[0][0]}:{extra[0][1]}, which the row does not list"))
        return None
    return run


# Rule A of task 9e: the gain of the hit stop (`fd.hit_stop_gain`) for a move the routine run times. In the stop only
# `pl_frame_jump` runs (`src/pl_main.c:259-266`): the move's routine does not, so a counter it counts or a position it moves
# stands still, and the stepping of the animation gains the move nothing unless the state that holds the hit ends on the
# animation's END (`pl_char_move( .. ) < 0`, which passes END only on the call that steps past it, `src/pl_char.c:101-110`).
_ROUTINE_WRITE_RE = re.compile(
    r"(?:(?:\+\+|--)\s*(\w+)\s*->\s*routine_[0-3]\b)|(?:\b(\w+)\s*->\s*routine_[0-3]\s*(?:\+\+|--|[-+*/|&^]?=(?!=)))"
)
_FIELD_RE = re.compile(r"\b(\w+)\s*->\s*(\w+(?:\.\w+)?)")
_STEPPED_RE = re.compile(r"(?:\b(\w+\s*->\s*\w+(?:\.\w+)?)\s*(?:\+\+|--|[-+]=))|(?:(?:\+\+|--)\s*(\w+\s*->\s*\w+(?:\.\w+)?))")
_WRITTEN_RE = re.compile(r"(?:\b(\w+\s*->\s*\w+(?:\.\w+)?)\s*(?:[-+*/|&^]?=(?!=)|\+\+|--))|(?:(?:\+\+|--)\s*(\w+\s*->\s*\w+(?:\.\w+)?))")
_CALLEE_RE = re.compile(r"\b([A-Za-z_]\w*)\s*\(")
HIT_ON_HIT = rr._wrap(0x80, 8, True)  # `hit_flag` after a hit on a fighter: HR_HIT (`src/hit.c:146`, `include/pl_work.h:548`), a Sint8


def _norm(ref: str) -> str:
    return re.sub(r"\s+", "", ref)


def _hr_value(name: str) -> Optional[int]:
    text = rr.engine_defs().get(name)
    try:
        return int(text.strip(), 0) if text else None
    except ValueError:
        return None


def _hit_value(text: str, me: str, hit_flag: int) -> Optional[int]:
    """A test that reads the fighter's `hit_flag`, decided with `hit_flag` at the given value: a number, or None where another
    value it reads decides it (`a && b` is 0 when either side is 0, whatever the other side is)."""
    try:
        tree = rr.parse_expr(text)
    except rr.Unknown:
        return None

    def ev(n) -> Optional[int]:
        k = n[0]
        if k == "num":
            return n[1]
        if k == "id":
            return _hr_value(n[1]) if str(n[1]).startswith("HR_") else None
        if k == "mem":
            return hit_flag if n[1] == ("id", me) and n[2] == "hit_flag" else None
        if k == "cast":
            return ev(n[2])
        if k == "un":
            v = ev(n[2])
            if v is None:
                return None
            return int(not v) if n[1] == "!" else (~v if n[1] == "~" else -v if n[1] == "-" else v)
        if k == "bin":
            op = n[1]
            a = ev(n[2])
            if op in ("&&", "||"):
                short = op == "||"  # the value of a side that decides the test alone
                if a is not None and bool(a) == short:
                    return int(short)
                b = ev(n[3])
                if b is not None and bool(b) == short:
                    return int(short)
                return None if a is None or b is None else int(not short)
            b = ev(n[3])
            if a is None or b is None:
                return None
            ops = {"&": a & b, "|": a | b, "^": a ^ b, "==": int(a == b), "!=": int(a != b), "<": int(a < b), ">": int(a > b),
                   "<=": int(a <= b), ">=": int(a >= b)}
            return ops.get(op)
        return None

    return ev(tree)


def _cond_kind(text: str, me: str, stepped: set, written: set) -> Optional[str]:
    """What a test on the way to a write of `routine_N` waits for: "end" (the whole test is `pl_char_move( me ) < 0`), "type"
    (it reads the fighter's `cg_type` and nothing else), "counter" (a counter or a position the routine itself moves: the test
    steps it, or it reads a field the routine steps with `++`, `--`, `+=` or `-=`, and every other field it reads is the
    fighter's, not an animation field, and not written by the routine), None for a test that reads no field (a local), "other"
    for the rest."""
    if code_timing._end_arg(text) == me:
        return "end"
    if "pl_char_move" in text:
        return "other"
    refs = {(o, f) for o, f in _FIELD_RE.findall(text)}
    if not refs:
        return None
    if refs == {(me, "cg_type")}:
        return "type"
    moved = {f"{o}->{f}" for o, f in refs} & stepped
    if re.search(r"\+\+|--", text) or moved:
        rest = [(o, f) for o, f in refs if f"{o}->{f}" not in moved]
        if all(o == me and not f.startswith("cg_") and f != "hit_flag" and f"{o}->{f}" not in written for o, f in rest):
            return "counter"
    return "other"


def leave_kind(funcs, name: str, hit_flag: int) -> Tuple[Optional[str], bool]:
    """How the routine `name` leaves its state on a pass where the fighter's `hit_flag` holds `hit_flag` after the hit: the kind
    ("end", "type", "counter", `_cond_kind`) that every write of `routine_0..3` and every move-ending call (the calls the run
    ends the move on) in it waits for, and whether none of the "type" ones sets an animation in its branch (the animation then
    goes on into the next state). A test of `hit_flag` on the way is decided with the value (`_hit_value`): a branch the pass
    does not take is left out, and a branch that the hit opens (it differs from `hit_flag` 0) is not timed by the routine.
    A routine it calls with the fighter is read in place (Chun-Li's `tenshou_air` leaves in `tenshou_move`, `src/s_pl1b.c:1283-1325`),
    `if( c ) return ;` adds `c` false to what follows, and a counter or position counts as moved by the routine when it or a
    routine it calls moves it. None where the kinds differ, a write waits for no kind or for another one, a routine it calls
    in another way can leave the state, or a routine cannot be read."""
    if name not in funcs:
        return None, False
    me = "ME"  # each routine's fighter parameter is read as `ME`, so a routine and the ones it calls compare alike

    def fighter_text(fname: str, text: str) -> Optional[str]:
        params = code_timing._params(funcs[fname])
        return re.sub(rf"\b{re.escape(params[0])}\b", me, text) if params else None

    stepped: set = set()
    written: set = set()
    for r in rr.reach_of(funcs, name):  # a counter or position the routine moves through a routine it calls
        body = fighter_text(r, funcs[r].text) or ""
        stepped |= {_norm(a or b) for a, b in _STEPPED_RE.findall(body)}
        written |= {_norm(a or b) for a, b in _WRITTEN_RE.findall(body)}
    enders = {n for n, f in rr.HOOKS.calls.items() if f is rr._c_end}
    leaving: Dict[str, bool] = {}

    def can_leave(callee: str) -> bool:
        if callee not in leaving:
            leaving[callee] = any(
                _ROUTINE_WRITE_RE.search(funcs[r].text) or any(c in enders for c in _CALLEE_RE.findall(funcs[r].text))
                for r in rr.reach_of(funcs, callee)
            )
        return leaving[callee]

    def returns(n) -> bool:
        return n is not None and (n.kind == "return" or (n.kind == "block" and bool(n.items) and n.items[-1].kind == "return"))

    found: List[Tuple[tuple, object, bool]] = []

    def walk_fn(fname: str, path: tuple, stack: tuple) -> bool:
        """Walk the routine `fname` on the way `path`; False where it cannot be read."""
        try:
            tree = code_timing._tree(funcs[fname])
        except Exception:  # a routine the reader cannot parse
            return False
        if isinstance(tree, Exception) or not code_timing._params(funcs[fname]):
            return False

        def walk(n, path: tuple, branch) -> None:
            if n is None:
                return
            text = fighter_text(fname, n.text or "") or ""
            if n.kind in ("expr", "return"):
                own = any((m.group(1) or m.group(2)) == me for m in _ROUTINE_WRITE_RE.finditer(text))
                callees = _CALLEE_RE.findall(text)
                if own or any(c in enders for c in callees):
                    found.append((path, branch, False))
                    return
                for c in callees:
                    if c in funcs and c not in stack and c != fname and can_leave(c):
                        # a routine called with the fighter is read in place; any other call that can leave is not timed
                        if not (re.search(rf"\b{re.escape(c)}\s*\(\s*{me}\b", text) and walk_fn(c, path, stack + (c,))):
                            found.append((path, branch, True))
                return
            if n.kind == "if":
                walk(n.a, path + ((text, True),), n.a)
                walk(n.b, path + ((text, False),), n.b)
                return
            if n.kind in ("while", "for", "do", "switch"):
                walk(n.a, path + ((text if n.kind == "switch" else "", True),), branch)
                return
            walk(n.a, path, branch)
            walk(n.b, path, branch)
            after: tuple = ()
            for i in n.items:
                walk(i, path + after, branch)
                if i.kind == "if" and i.b is None and returns(i.a):
                    # `if( c ) return ;`: what follows runs only where `c` is false (`src/s_pl1b.c:1740`)
                    after += ((fighter_text(fname, i.text or "") or "", False),)

        walk(tree, path, tree)
        return True

    if not walk_fn(name, (), (name,)):
        return None, False
    hit_re = re.compile(rf"\b{re.escape(me)}\s*->\s*hit_flag\b")
    kinds = set()
    keeps = True
    for path, branch, through_call in found:
        timing: set = set()
        taken = True
        for text, pol in path:
            if not text:
                timing.add("other")  # a loop
            elif hit_re.search(text):
                v, w = _hit_value(text, me, hit_flag), _hit_value(text, me, 0)
                if v is None:
                    timing.add("other")
                elif bool(v) != pol:
                    taken = False  # a branch this pass does not take
                    break
                elif w is None or bool(w) != bool(v):
                    timing.add("hit")
            else:
                k = _cond_kind(text, me, stepped, written)
                if k:
                    timing.add(k)
        if not taken:
            continue
        if len(timing) > 1:
            timing.discard("hit")  # the hit picks one of the writes that another test times (`src/s_pl2b.c:1443-1475`)
        kind = "other" if through_call or len(timing) != 1 else timing.pop()
        kinds.add(kind)
        if kind == "type" and "pl_char_set" in code_timing._node_text(branch):
            keeps = False
    if len(kinds) != 1:
        return None, False
    kind = kinds.pop()
    return (kind, keeps) if kind in ("end", "type", "counter") else (None, False)


def _stop_jumps(rows: Sequence[Tuple[int, int, int]], hit_row: int) -> bool:
    """A row from the hit row on whose `cg_prm` makes `pl_frame_jump` load another row than the next (bit 7 with bit 6 or the
    low nibble, `src/pl_sub.c:1597-1612`): the stop can then pass a row without loading its `cg_type`."""
    return any((r[1] & 0x80) and (r[1] & 0x4F) for r in rows[max(hit_row, 0):])


def stop_gain_rule(funcs, run: rr.RoutineRun, tick: int, hit_flag: int, rows, hit_row: int) -> Optional[bool]:
    """Rule A: whether the gain of the hit stop is taken for a move the routine run times. The state that holds the hit is the
    one whose routine steps the animation on the run's tick after the hit tick `tick` (the first tick after the stop), and its
    routine decides (`leave_kind`): True where it ends on the animation's END, False where it ends on a counter or a position
    it moves (the stop freezes both), None where it cannot be told. A state that ends on `cg_type` without setting an
    animation hands the same animation to the next state, which decides in its place, provided the stop loads every row in
    order (`_stop_jumps`): the step copies the whole row, `cg_type` included (`src/pl_char.c:105`, `src/pl_sub.c:1610`)."""
    steps = [(t, f) for t, f in run.steppers if t > tick]
    if not steps or steps[0][0] != tick + 1:
        return None
    name = steps[0][1]
    seen = set()
    while True:
        kind, keeps = leave_kind(funcs, name, hit_flag)
        if kind == "end":
            return True
        if kind == "counter":
            return False
        if kind != "type" or not keeps or _stop_jumps(rows, hit_row):
            return None
        seen.add(name)
        name = next((f for t, f in steps if f not in seen), "")
        if not name:
            return None


def _raw_tick(run: rr.RoutineRun, counted: int) -> Optional[int]:
    """The run's tick whose counted number (`timing_from_run`: the uncounted ticks before it left out) is `counted`."""
    unc = set(run.uncounted)
    for t in run.ticks:
        if t.tick not in unc and t.tick - sum(1 for x in unc if x < t.tick) == counted:
            return t.tick
    return None


def run_timed_advantage(
    data: fd.PlDatCharData,
    run: rr.RoutineRun,
    timing: fd.TimingResult,
    hit: fd.HitData,
    ref_damage: Dict[int, int],
    shot,
    others,
    steps: bool,
    guarded,
) -> fd.Advantage:
    """The advantage of a move the routine run times, where neither re-arm reader gives it (task 9e).

    Rule A: the gain of the hit stop is taken only where the state that holds the hit ends on its animation's END
    (`stop_gain_rule`); where that cannot be told the column is unknown. It is decided only where the gain is not 0. The hit
    column decides it with `hit_flag` at HR_HIT (`HIT_ON_HIT`) on the whiff pass, the block column with HR_HIT | HR_GUARD
    (`routine_run.HIT_GUARDED`) on the guarded pass.

    Rule B: the run is a whiff pass (`hit_flag` 0). Where a routine reads `hit_flag` after the hit tick, the block column
    takes its busy ticks from the guarded pass, `guarded(T, S)` (`routine_run_of` with `guard`), and is unknown where that
    pass gives None. Where no routine reads it, the guarded pass is the whiff pass and it is not run."""
    adv = fd.compute_advantage(timing, hit, ref_damage, shot=shot, other_hits=others, stop_steps=steps)
    T = _raw_tick(run, timing.hit_tick)
    src = mc._load_src(SRC_ROOT / "src" / f"s_pl{data.char_id:02x}.c")
    if T is None or src is None:
        return adv
    blk_run: Optional[rr.RoutineRun] = run
    blk_timing = timing
    if any(t > T for t in run.hit_reads):
        blk_run = guarded(T, hit.hit_stop)
        if blk_run is not None:
            blk_timing = dataclasses.replace(timing, total=blk_run.total - len(blk_run.uncounted))
    gain = fd.hit_stop_gain(timing.rows, timing.hit_row, hit.hit_stop, timing.image, timing.image_ofs) if steps else 0
    hit_rule: Optional[bool] = True
    blk_rule: Optional[bool] = True
    if gain:
        hit_rule = stop_gain_rule(src.funcs, run, T, HIT_ON_HIT, timing.rows, timing.hit_row)
        if blk_run is not None:
            blk_rule = stop_gain_rule(src.funcs, blk_run, T, rr.HIT_GUARDED, timing.rows, timing.hit_row)
    on_hit = adv.on_hit
    if hit_rule is False:
        on_hit = fd.compute_advantage(timing, hit, ref_damage, shot=shot, other_hits=others, stop_steps=False).on_hit
    elif hit_rule is None and adv.reaction is None:
        on_hit = "-"
    on_block = adv.on_block
    if blk_run is None or blk_rule is None:
        on_block = "-"
    elif blk_timing is not timing or blk_rule is False:
        on_block = fd.compute_advantage(blk_timing, hit, ref_damage, shot=shot, other_hits=others, stop_steps=bool(blk_rule) and steps).on_block
    return dataclasses.replace(adv, on_hit=on_hit, on_block=on_block)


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
    busy_timer: Optional[dict] = None,
    freeze: int = 0,
    loops: Optional[dict] = None,
    spawn: Optional[dict] = None,
    nml: Optional[Tuple[int, int, int]] = None,
    level: Optional[int] = None,
    use_run: bool = True,
    facing: Optional[int] = None,
    sp_type: Optional[int] = None,
    presses: bool = False,
    act_st: Optional[int] = None,
    routine_2: Optional[int] = None,
) -> None:
    """Fill the row's st/act/rec/hit/blk from the animations of `states`.

    `presses` says the job's input presses a button after the token that starts the move (`presses_in_move`): the routine run
    then gives None where a routine reads a button. `act_st` is the state the move runs in (`move_act_st`); a character's main
    routine can test it, so the run starts the fighter with it.

    `facing` is `pl_dir` at the start of the move: 1 (facing right, `src/pl_main.c:208`) when the job's setup puts P1 on the left
    of P2 (every setup but `left`), None where it does not (`left` puts P1 on the right for the hit pass and in the middle, facing the other way, for a whiff pass).
    `sp_type` is the move's `pl_sp_type` (`move_sp_type`), which the character's main routine tests (`src/s_pl0d.c:293`).
    `level` is the `atck_level` the move runs with (0 for a light button, 1 for a heavy one): with it the routine run
    (`routine_run_of`) gives the real start-up, active time and recovery of a move whose routines run on after the attack
    animation. Where it gives a value, `loops`, `busy_timer` and the init step are not applied on top of it (they would count
    the same ticks twice); where it gives None, the row is what it was without it. `use_run` False switches it off.

    `nml` is `(nml_group, nml_no, lever)` of a normal: its routine may re-arm the attack on an animation mark, and the
    advantage is then the last hit's (`rearm.advantage`).

    `loops` is the override field of the same name (`apply_loops`): a spin the code plays a counted number of times.

    `freeze` is the length of the super freeze (`super_freeze_ticks`) of a move that stops the game (`MoveEntry.super_freeze`).
    The time P1 is busy in a move with no hitbox includes it (the harness counts every frame P1 cannot act), while the
    recovery of an attacking hyper starts after it, so it is added to the no-hitbox path only.

    `busy_timer` is the override field of the same name (`{"ticks": N, "state": "G:A", "from": T, "source": "s_plXX.c:L"}`): a
    code timer holds the fighter in the move for longer than the animations last (Thanos's Reality counts `timer0 = 180` down
    in `reality_move`). Its extra ticks (`busy_timer_extra`) are added to the recovery, or to the busy time of a move without
    a hitbox. The override is hand-written from the routine and cited in `source`."""
    row.states = [(g, a, bool(e)) for g, a, e in states]
    row.routines = dict(routines or {})
    row.spawn = dict(spawn or {})
    if row.spawn.get("atck_no") not in (None, ""):
        atck_no = int(str(row.spawn["atck_no"]), 0)  # the hit row the shot's own table gives (`spawn_hint_for` wants a `source`)
    row.atck_no = atck_no
    hit = data.hit(atck_no) if atck_no is not None else None
    hint = spawn_hint_for(data, states, row.routines, row.spawn)
    flash = flash_call_of(data, states, row.routines) if freeze else None
    timing = fd.compute_move_timing(data, states, has_hit=hit is not None, spawn=hint, flash=flash)
    if timing.projectile and row.spawn.get("atck_no") in (None, ""):
        satck = shot_atck_no_of(data, states, row.routines, timing, level)
        if satck is not None and data.hit(satck) is not None:
            atck_no = satck
            row.atck_no = atck_no
            hit = data.hit(atck_no)
    run = routine_run_of(data, states, row.routines, level, airborne, freeze, use_run, facing, sp_type, presses, act_st, routine_2)
    row.run_busy = rr.busy_from_run(run, freeze) if run is not None else None
    from_run = rr.timing_from_run(run, data, timing) if run is not None else None
    adv_basis: Optional[fd.TimingResult] = None
    if from_run is not None:
        if timing.projectile:
            # a shot's advantage keeps the basis it had (`total`, `hit_tick` of the model's own reading, timer included) until the
            # effect run gives the shot's last hit: the measured block advantage is the shot's last blockstun against the fighter's
            # total, so the run's longer total with the first hit tick would only make it more negative (spec 1.5, R4 piece 9)
            adv_basis = apply_loops(data, states, timing, loops)
            old_extra = busy_timer_extra(data, states, busy_timer, summed=True)
            if old_extra and adv_basis.is_attack:
                cut = max(old_extra, -adv_basis.recovery)
                adv_basis = dataclasses.replace(adv_basis, recovery=adv_basis.recovery + cut, total=adv_basis.total + cut)
        timing = from_run
        extra_busy = 0
    else:
        timing = apply_loops(data, states, timing, loops)
        # the no-hitbox path below adds up every state of the move, so `then` adds nothing there (also for a hitbox with no hit row)
        extra_busy = busy_timer_extra(data, states, busy_timer, summed=timing.projectile or not timing.is_attack or hit is None)
    timer_cut = False
    if extra_busy and timing.is_attack:
        # a timer that ends the move inside its animation shortens the recovery, but never below 0; a move that ends that
        # way has no "later state" to continue in (`timer_cut`). A shot whose spawn tick is past the fighter's last tick has a
        # negative difference that the model clamps to 0: the timer's ticks are added to the difference, not to the clamp
        # (a `raw_recovery` that no longer matches `recovery` was changed after the clamp and is not used)
        raw = timing.raw_recovery if timing.raw_recovery is not None and max(0, timing.raw_recovery) == timing.recovery else timing.recovery
        recovery = max(0, raw + extra_busy)
        timer_cut = extra_busy < 0 and recovery == 0
        timing = dataclasses.replace(timing, recovery=recovery, total=timing.total + (recovery - timing.recovery))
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
        if row.run_busy is not None:
            row.non_attack = True
            row.src = "C"
            row.rec = str(row.run_busy)
            row.props = props
            row.computed = row.values()
            return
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
        total += extra_busy + freeze if total else 0
        row.non_attack = total > 0
        if not row.non_attack:
            row.src = "-"
            row.props = props
            row.computed = row.values()
            return
        row.src = "C"
        step = None if hold else init_step_of(data, states, row.routines)
        if step is not None and step.steps and total > 1:
            total -= 1  # the init routine already ran the animation's first tick
        row.rec = "-" if hold else str(total)
        row.props = props
        row.computed = row.values()
        return
    if not timing.is_attack or hit is None:
        row.src = "-"
        row.props = props
        row.computed = row.values()
        return

    shot = shot_hit_of(data, states, row.routines, timing)
    # a move the routine run times takes the run's total and the last hit the run lists (`rearm.run_advantage`); where it lists
    # none, a shot keeps the model's basis (`adv_basis`), and the hit column still takes the reaction of every hit the run lists
    adv = rearm.advantage(data, states, timing, atck_no, ref_damage, nml)
    if adv is None and from_run is not None:
        adv = rearm.run_advantage(data, run, timing, atck_no, ref_damage, shot)
    if adv is None:
        others = rearm.run_other_hits(data, run, timing, atck_no) if from_run is not None else ()
        # a routine that clears `cg_prm` after its step leaves nothing for the hit stop to step (`rearm.normal_prm_clear`)
        steps = not (nml and rearm.normal_prm_clear(data.char_id, *nml))
        if from_run is not None and run is not None and adv_basis is None and not timing.projectile:

            def guarded(t: int, stop: int) -> Optional[rr.RoutineRun]:
                return routine_run_of(
                    data, states, row.routines, level, airborne, freeze, use_run, facing, sp_type, presses, act_st, routine_2, guard=(t, stop)
                )

            adv = run_timed_advantage(data, run, timing, hit, ref_damage, shot, others, steps, guarded)
        else:
            adv = fd.compute_advantage(adv_basis or timing, hit, ref_damage, shot=shot, other_hits=others, stop_steps=steps)
    hold_start = timing.hold_before_active
    hold_end = timing.hold_after_active or (timing.projectile and timing.has_hold)
    row.st = "-" if hold_start else str(timing.startup)
    row.act = "-" if hold_start else _fmt_active(timing)
    row.rec = "-" if (hold_start or hold_end) else str(timing.recovery)
    rec_dash: Tuple[str, ...] = ()
    if not (hold_start or hold_end) and timing.recovery == 0 and not timer_cut:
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
    if timing.flash_cite and flash is not None:
        where = f"s_pl{data.char_id:02x}.c:{flash.line}, {flash.func}"
        row.notes.append(f"{row.name}: the call that starts the super freeze ({where}) is not counted")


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
                    nml = (group, i, rearm.lever_of(group))
                    fill_timing(row, data, states, hit_no, air, ref_damage, bounce_rules, props, nml=nml)
                    row.recipe = {"kind": "norm", "air": air, "extra": props, "code_timed": code_timed, "nml": list(nml)}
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
                nml=(group, i, rearm.lever_of(group)),
            )
            row.recipe = {"kind": "norm", "air": air, "extra": list((extra.get(_normalize_key(inp)) or {}).get("properties", [])), "nml": [group, i, rearm.lever_of(group)]}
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
    freeze: int = 0,
) -> List[Row]:
    """Command normals read from the source (`auto`), then the override file's `command_normals` on top. An override entry takes a
    code timer from `measure.busy_timer`, the routines that set its state from `routines`, and the super freeze (`freeze`, the length
    `super_freeze_ticks` gives) when it says `"freeze": true`; `refill` replays them from the recipe."""
    rows: Dict[str, Row] = {}
    extra = {_normalize_key(k): v for k, v in (over.get("normals_extra") or {}).items()}
    names = over.get("command_names") or {}  # command -> name, for a command normal the source names generically
    for cn in auto:
        row = Row("CMD", clean(names.get(cn.command) or cn.name), cn.command, move_id=_cmd_id("cmd_", cn.command))
        row.measure_input = _measure_command(cn.command)
        air = cn.stance == "jump"
        ng = rearm.command_group(cn.stance, cn.pk)
        nml = (ng, cn.case, rearm.lever_of(ng, cn.keys)) if ng is not None else None
        fill_timing(
            row, data, [(cn.group, cn.anim, False)], cn.atck_no, air, ref_damage, bounce_rules,
            (extra.get(_normalize_key(cn.command)) or {}).get("properties", []), nml=nml,
        )
        row.recipe = {"kind": "cmd", "air": air, "extra": list((extra.get(_normalize_key(cn.command)) or {}).get("properties", []))}
        if nml:
            row.recipe["nml"] = list(nml)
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
        nml = rearm.command_nml(str(cn.get("command", "")))
        bt = meas.get("busy_timer")
        fz = freeze if cn.get("freeze") else 0
        presses = presses_in_move(row.measure_input)
        fill_timing(row, data, [(g, a, False)], atck, air, ref_damage, bounce_rules, cn.get("properties", []), routines=_routines_of(cn), busy_timer=bt, freeze=fz, nml=nml, presses=presses)
        row.recipe = {"kind": "cmd", "air": air, "extra": list(cn.get("properties", [])), "busy_timer": bt, "freeze": fz, "presses": presses}
        if nml:
            row.recipe["nml"] = list(nml)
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


def force_non_attack(row: Row, data: Optional[fd.PlDatCharData] = None, busy_timer: Optional[dict] = None, freeze: int = 0) -> None:
    """A stance entry or a move the override says has no hitbox: listed as the time until P1 can act again.
    P1 is busy for the whole animation, so a move of one animation lists its length (the attack path's recovery is
    that length less the start-up frame, and is "-" when no timing was found)."""
    total = row.rec if row.rec.isdigit() else row.computed.get("rec", "-")
    whole = single_animation_total(data, row.states) if data is not None else None
    if whole is None and data is not None and not row.non_attack:
        # the row took the attack path, whose recovery leaves out the start-up and the active ticks (and holds the timer's ticks and
        # no freeze), and the busy time of a move of several states is not known (which of them play depends on the version):
        # list nothing rather than a recovery in its place
        total = "-"
    if whole is not None:
        step = init_step_of(data, row.states, row.routines)
        whole = whole - 1 if step is not None and step.steps and whole > 1 else whole  # the init routine already ran the first tick
        total = str(whole + (busy_timer_extra(data, row.states, busy_timer, summed=True) + freeze if data is not None else 0))
    if row.run_busy is not None:
        total = str(row.run_busy)  # the routine run counted every tick the fighter is busy, the freeze included
    row.st = row.act = row.hit = row.blk = "-"
    row.rec = total if total.isdigit() else "-"
    row.src = "C"
    row.non_attack = True
    row.guard = "none"
    toks = [t for t in row.setup.split(",") if t not in ("non_attack", "skip")]
    row.setup = ",".join(toks + ["non_attack"])
    row.computed = row.values()


def _routines_of(entry: dict) -> Dict[Tuple[int, int], Tuple[str, ...]]:
    """The override's `routines` of a follow-up or a command normal: `{"21:3": ["wall_dash_start"]}`, the routines that set each
    state (what the catalog finds for a move of `build_moves`)."""
    return {tuple(int(x) for x in k.split(":")[:2]): tuple(v) for k, v in (entry.get("routines") or {}).items()}  # type: ignore[misc]


def build_followups(
    data: fd.PlDatCharData,
    parent: Row,
    followups: Sequence[dict],
    ref_damage: Dict[int, int],
    bounce_rules: Sequence,
    freeze: int = 0,
) -> List[Row]:
    """The moves a stance move leads to (Strider's wall cling), each listed right under the stance move.

    A follow-up takes a code timer from `measure.busy_timer`, the routines that set its states from `routines`, and the super
    freeze (`freeze`, the length `super_freeze_ticks` gives) when its entry says `"freeze": true`; `refill` replays them from the recipe."""
    rows: List[Row] = []
    for fu in followups:
        fid = str(fu.get("id") or re.sub(r"\W+", "_", str(fu.get("name", ""))).strip("_").lower())
        row = Row(parent.sec, clean(fu.get("name", fid)), clean(fu.get("command", "")), move_id=f"{parent.move_id.split(':')[0]}>{fid}", child=True)
        states: List[Tuple[int, int, bool]] = []
        for st in fu.get("states") or ([fu["state"]] if fu.get("state") else []):
            g, a = (int(x) for x in str(st).split(":")[:2])
            states.append((g, a, False))
        atck = int(str(fu["atck_no"]), 0) if fu.get("atck_no") not in (None, "") else None
        bt = (fu.get("measure") or {}).get("busy_timer")
        fz = freeze if fu.get("freeze") else 0
        presses = presses_in_move((fu.get("measure") or {}).get("input") or "")
        fill_timing(row, data, states, atck, bool(fu.get("air")), ref_damage, bounce_rules, fu.get("properties", []), routines=_routines_of(fu), busy_timer=bt, freeze=fz, presses=presses)
        row.recipe = {
            "kind": "followup",
            "presses": presses,
            "busy_timer": bt,
            "freeze": fz,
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
            force_non_attack(row, data, bt, fz)
        if fu.get("skip") or (row.src == "-" and not row.non_attack):
            row.setup = "skip"
            row.guard = "none"
            if row.src != "-":
                row.computed = row.values()
        rows.append(row)
    return rows


_command_types: Dict[int, frozenset] = {}


def move_sp_type(char_id: int, sp_types: Sequence[int]) -> Optional[int]:
    """The `pl_sp_type` the move's command starts it with: the one of the move's types that a command array of the character starts
    (`move_catalog.parse_command_infos`). None where none or more than one does: the run then reads the field as not known."""
    if char_id not in _command_types:
        src = mc._load_src(SRC_ROOT / "src" / f"s_pl{char_id:02x}.c")
        types: frozenset = frozenset()
        if src is not None:
            infos = mc.parse_command_infos(src.stripped, mc._parse_defs(SRC_ROOT, char_id), src.funcs)
            types = frozenset(c.sp_type for c in infos if c.sp_type is not None)
        _command_types[char_id] = types
    started = {t for t in sp_types if t in _command_types[char_id]}
    return next(iter(started)) if len(started) == 1 else None


_ACT_ST_SET_RE = re.compile(r"\bact_st_set\s*\(\s*\w+\s*,\s*(\w+)\s*\)")
_command_acts: Dict[int, Dict[int, frozenset]] = {}


def move_act_st(char_id: int, sp_types: Sequence[int]) -> Optional[int]:
    """The `act_st` the move runs in: the value the command routine that starts it passes to `act_st_set` after its check
    (`N_SPECIAL` for a special, `N_SUPER` for a hyper: Ryu's `hadou_ck` at `src/s_pl00.c:133-139`). The move's dispatcher runs
    from `act_special` (`src/pl_main.c:1168-1172`), which `pl_normal` reaches from those two values only (`act_jmp`, `:323-341`).
    None where the starting commands set none, or more than one value, or a value the headers do not define."""
    if char_id not in _command_acts:
        acts: Dict[int, set] = {}
        src = mc._load_src(SRC_ROOT / "src" / f"s_pl{char_id:02x}.c")
        if src is not None:
            defs = mc._parse_defs(SRC_ROOT, char_id)
            for c in mc.parse_command_infos(src.stripped, defs, src.funcs):
                fn = src.funcs.get(c.func)
                if c.sp_type is None or fn is None:
                    continue
                text = fn.text
                at = re.search(rf"\bcom_\w+_ck\s*\(\s*\w+\s*,\s*{re.escape(c.name)}\b", text)
                if not at:
                    continue
                tail = text[at.end():]
                nxt = mc._CHECK_CALL_RE.search(tail)
                seg = tail[: nxt.start()] if nxt else tail
                for name in _ACT_ST_SET_RE.findall(seg):
                    v = rr.engine_defs().get(name, name)
                    try:
                        acts.setdefault(c.sp_type, set()).add(int(str(v).strip(), 0))
                    except ValueError:
                        acts.setdefault(c.sp_type, set()).add(-1)
        _command_acts[char_id] = {k: frozenset(v) for k, v in acts.items()}
    found: set = set()
    for t in sp_types:
        found |= _command_acts[char_id].get(t, frozenset())
    return next(iter(found)) if len(found) == 1 and -1 not in found else None


def presses_in_move(inp: str) -> bool:
    """True where a job's input (`MVC2_MEASURE` tokens, comma-separated) presses a button after the token that starts the move,
    so the button rule of the routine run (neutral after the last token's 3 frames, `ports/port/training/training_measure.c:652`)
    does not hold: a `w:N` token idles inside the input before a button the move reads in flight (`training_measure.c:579-586`), a
    held button `[HP]` is down for 100 frames (`:608-618`), and a mash repeats one button token, so the move starts on a press before
    the last (`LK,LK,LK,...`; Chun-Li's Hyakuretsukyaku reads `pl_sw_now & KEY_KICK` in every call, `src/s_pl1b.c:1861`)."""
    toks = [t.strip() for t in str(inp or "").split(",") if t.strip()]
    if any(t.startswith("w:") for t in toks):
        return True
    if any(re.match(r"^\[[A-Z][A-Z0-9]*\]", t) for t in toks):
        return True
    return len(toks) > 1 and toks[-1] == toks[-2]


def move_level(m: mc.MoveEntry, vkey: str) -> Optional[int]:
    """The `atck_level` a version of the move runs with: what its command check sets where it remaps the level
    (`MoveEntry.version_levels`), else 0 for a light button and 1 for a heavy one (the version `*` of a move with versions takes the first one's).
    None for a move with no version: no button picks its level, and the run gives None where a routine reads it."""
    keys = [v.key for v in m.versions]
    if vkey == "*" and keys:
        vkey = keys[0]
    if vkey in m.version_levels:
        return m.version_levels[vkey]
    return {"L": 0, "H": 1}.get(vkey[:1].upper()) if vkey != "*" else None


def build_moves(
    data: fd.PlDatCharData,
    cat: mc.CharCatalog,
    ref_damage: Dict[int, int],
    bounce_rules: Sequence,
    over: dict,
    durations: Optional[Dict[int, fd.TimerDuration]] = None,
    defence: Optional[Dict[int, List[str]]] = None,
    freeze: int = 0,
    use_run: bool = True,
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
                # a hyper's single-button command is pressed with both buttons of its group (`214+K` shows as `214+KK`), and so
                # is each of its other commands before they are joined (`214+KK/PP`, not `214+K/PP`)
                dbl = (lambda c: re.sub(r"\+([PK])$", r"+\1\1", c)) if hyper else (lambda c: c)
                display = input_for(combine_inputs(dbl(m.command), [dbl(a) for a in m.alt_commands]), vkey, hyper)[0]
            ov = meas_over.get(vkey) or meas_over.get("*") or {}
            shown_key = (mo.get("version_labels") or {}).get(vkey, vkey)  # e.g. LP -> PP: the move needs both punches
            name = tag + (m.name if vkey == "*" else f"{m.name} ({shown_key})")
            row = Row("HYPER" if hyper else "SPEC", clean(name), ov.get("display") or display)
            row.form = m.form
            # the row's command gives the stance the move starts in: a move that can start in either plays that stance's states
            sts = [(s.group, s.anim, s.effect) for s in m.states_for(vkey, air=air)]
            routines = {(s.group, s.anim): tuple(s.funcs) for s in m.states_for(vkey, air=air) if s.funcs}
            level = move_level(m, vkey)
            level_key = m.versions[0].key if vkey == "*" and m.versions else vkey
            if hyper and level_key not in m.version_levels and re.search(r"\+(PP|KK)(/|$)", display):
                # both buttons of the group are held, so a heavy one is among them: `com_sw_set` sets the light level first and
                # the heavy level after it (`src/pl_com.c:1449-1450`), and no input plays the light one
                level = 1
            sp_type = move_sp_type(data.char_id, m.sp_types)
            # P1 on the left of P2 faces right: `pl_dir` 1 (`src/pl_main.c:208`, `pl_dir_set` `src/pl_act.c:570-579`)
            facing = None if "left" in str(ov.get("setup") or "").split(",") + [str(ov.get("distance") or "")] else 1
            start_r2 = m.start_routine_2.get("air" if air else "ground")
            fill_timing(row, data, sts, move_hit_row(m, vkey, data, sts, air), air, ref_damage, bounce_rules, extra_props, routines=routines, busy_timer=ov.get("busy_timer"), freeze=freeze if m.super_freeze else 0, loops=ov.get("loops"), spawn=mo.get("spawn"), level=level, use_run=use_run, facing=facing, sp_type=sp_type, presses=presses_in_move(ov.get("input") or meas_in), act_st=move_act_st(data.char_id, m.sp_types), routine_2=start_r2)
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
                "busy_timer": ov.get("busy_timer"),
                "freeze": freeze if m.super_freeze else 0,
                "loops": ov.get("loops"),
                "level": level,
                "use_run": use_run,
                "facing": facing,
                "sp_type": sp_type,
                "presses": presses_in_move(ov.get("input") or meas_in),
                "act_st": move_act_st(data.char_id, m.sp_types),
                "routine_2": start_r2,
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
                force_non_attack(row, data, ov.get("busy_timer"), freeze if m.super_freeze else 0)
            if mo.get("skip"):
                # a move whose command is never checked (the same input starts another move): listed, never measured
                row.unused = True
                row.setup = "skip"
                row.guard = "none"
                row._forced = False  # type: ignore[attr-defined]
            if entered and row.setup != "skip":
                row.setup += f",form:{entered}"
            row._sig = (tuple(sts), move_hit_row(m, vkey, data, sts, air))  # type: ignore[attr-defined]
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
            for fr in build_followups(data, chosen[-1], mo["followups"], ref_damage, bounce_rules, freeze):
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
    fill_timing(new, data, row.states, row.atck_no, bool(r.get("air")), ref_damage, bounce_rules, r.get("extra") or (), routines=row.routines, busy_timer=r.get("busy_timer"), freeze=int(r.get("freeze") or 0), loops=r.get("loops"), spawn=row.spawn, nml=tuple(r["nml"]) if r.get("nml") else None, level=r.get("level"), use_run=bool(r.get("use_run", True)), facing=r.get("facing"), sp_type=r.get("sp_type"), presses=bool(r.get("presses")), act_st=r.get("act_st"), routine_2=r.get("routine_2"))  # type: ignore[arg-type]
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
        force_non_attack(new, data, r.get("busy_timer"), int(r.get("freeze") or 0))  # type: ignore[arg-type]
    return new


def _assist_version(m: mc.MoveEntry, level: Optional[int]) -> str:
    """The version of a move the partner does: atck_level 0 is the light button, 1 the heavy one.

    A move whose command check remaps the level (Omega Red's coil: a light punch enters with 2, a heavy one with 1) is entered by the
    assist with the level it sets itself, so the version that runs with that level is the one."""
    keys = [v.key for v in m.versions]
    if not keys:
        return "*"
    own = next((k for k in keys if m.version_levels.get(k) == level), None)
    if own is not None:
        return own
    want = "L" if level == 0 else "H"
    return next((k for k in keys if k.upper().startswith(want)), keys[0])


def _shot_hit_row(data: fd.PlDatCharData, slot: str, shot: dict) -> Tuple[int, "c_data.HitData"]:
    """The hit row an assist's `shot_hit` override names: `{"no": "0x30", "source": "shl00_00.c:21-26,83,213"}`. A projectile assist whose
    shot takes its row from a table of the shot's file by an index (Ryu's fireball: `shl00_00_tbl[ew->atck_level + ew->type * 2]`,
    `src/shl00_00.c:21-26,83,213`) shows the damage of that row. The `source` line is required, and the row must have damage: a row
    without it would show `Dmg:0`."""
    if not str(shot.get("source") or "").strip() or "no" not in shot:
        raise ValueError(f"the `shot_hit` override of assist {slot} needs a `no` and a `source` (shlXX_YY.c:line)")
    no = int(str(shot["no"]), 0)
    hit = data.hit(no)
    if hit is None or hit.damage <= 0:
        raise ValueError(f"the `shot_hit` row {no} of assist {slot} has no damage")
    return no, hit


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
    src = mc._load_src(root / "src" / f"s_pl{char_id:02x}.c")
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
        air: Optional[bool] = None
        if move is not None:
            vkey = _assist_version(move, a.level)
            # the stance the assist starts the move in (`act_change_assist_move` stands the partner, `src/pl_main.c:1682,1690`);
            # None keeps the states and hits of every stance
            start = mc.assist_start(src, defs, char_id, fd.ASSIST_NAMES.index(slot)) if src is not None else None
            air = mc.assist_air(move, start, mc._start_routine_2(src, defs, [sp]) if start is not None else None)
            atck_no = move.primary_hit(vkey, air)
            hit = data.hit(atck_no) if atck_no is not None else None
            if hit is not None and hit.damage == 0:  # a projectile move: the damage is in the shot's own hit row
                for h in move.hits_for(vkey, air):
                    cand = data.hit(h.atck_no)
                    if cand is not None and cand.damage > 0:
                        atck_no, hit = h.atck_no, cand
                        break
            if hit is not None and hit.damage == 0 and ov.get("shot_hit"):
                atck_no, hit = _shot_hit_row(data, slot, ov["shot_hit"])
            if hit is not None:
                states = [(s.group, s.anim, s.effect) for s in move.states_for(vkey, air)]
                timing = fd.compute_move_timing(data, states, has_hit=True)
                guard = hit.atck_kind & 0x0F
                if hit.damage > 0:  # a projectile whose shot row neither the catalog nor a `shot_hit` override gives has no damage to show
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
            ast = [(s.group, s.anim, s.effect) for s in move.states_for(vkey, air)]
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
            AssistRow(slot, clean(name), clean(ov.get("type") or a.kind), clean(ov.get("thc") or a.thc), [clean(p).replace(",", ";") for p in props], air)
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
    validate_busy_timers(over, char_id)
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
        + build_command_normals(data, ref_damage, bounce_rules, over, auto_cmds, super_freeze_ticks(root))
        + build_combo_rows(
            data, ref_damage, bounce_rules, fd.extract_target_combos(root, char_id, auto_cmds), over.get("combo_name") or "Target Combo"
        )
        + build_throw_rows(fd.extract_extra_throws(root, char_id), over.get("throw_names"))
        + build_moves(data, cat, ref_damage, bounce_rules, over, durations, defence, super_freeze_ticks(root))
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


def merge_mismatches(entries: Sequence[dict], previous: Sequence[dict], chars: Sequence[int]) -> List[dict]:
    """The report entries of `entries` (those of `chars`) with the other characters' entries of `previous` kept."""
    mine = {f"{c:02x}" for c in chars}
    kept = [e for e in previous if isinstance(e, dict) and e.get("char") not in mine]
    return sorted(kept + list(entries), key=lambda e: e.get("char", ""))  # stable: the order inside a character is kept


def read_mismatches(folder: Path) -> List[dict]:
    """The entries of the per-character report files `char_XX.json` of `folder`, joined in id order (a file that is not
    valid JSON is skipped)."""
    out: List[dict] = []
    if not folder.is_dir():
        return out
    for p in sorted(p for p in folder.iterdir() if re.fullmatch(r"char_[0-9a-f]{2}\.json", p.name)):
        try:
            data = json.loads(p.read_text(encoding="utf-8"))
        except ValueError:
            continue
        if isinstance(data, list):
            out += data
    return out


def mismatch_files(entries: Sequence[dict]) -> Dict[str, str]:
    """The report as {file name: text}: `INDEX.md`, then `char_XX.json` and `char_XX.md` of each character in id order."""
    by_char: Dict[str, List[dict]] = {}
    for e in entries:
        by_char.setdefault(e["char"], []).append(e)
    files = {"INDEX.md": render_mismatch_index(entries)}
    for char in sorted(by_char):
        mine = by_char[char]
        files[f"char_{char}.json"] = json.dumps(mine, indent=2) + "\n"
        files[f"char_{char}.md"] = render_mismatches(mine, f"{MISMATCH_TITLE}: {mine[0]['name']} ({char})")
    return files


def write_mismatches(folder: Path, entries: Sequence[dict], chars: Optional[Sequence[int]] = None) -> None:
    """Writes the report folder. A full run (`chars` None) writes every file and removes a character file the report no
    longer has; a subset run merges with the folder's other characters and writes only the files of `chars` and INDEX.md."""
    shown = list(entries) if chars is None else merge_mismatches(entries, read_mismatches(folder), chars)
    files = mismatch_files(shown)
    mine = None if chars is None else {f"{c:02x}" for c in chars}
    if folder.is_dir():
        for p in folder.iterdir():
            m = re.fullmatch(r"char_([0-9a-f]{2})\.(json|md)", p.name)
            if m and p.name not in files and (mine is None or m.group(1) in mine):
                p.unlink()
    for name, text in files.items():
        if mine is None or name == "INDEX.md" or name[5:7] in mine:
            write_text(folder / name, text)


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
            out_root / "tools" / "movelist_measure_jobs",
            out_root / "tools" / "movelist_measured",
        )


def _read_or_none(path: Path) -> Optional[str]:
    return path.read_text(encoding="utf-8") if path.exists() else None


def char_file(folder: Path, cid: int) -> Path:
    """The file of character `cid` in a per-character folder (`tools/movelist_measure_jobs`, `tools/movelist_measured`)."""
    return folder / f"char_{cid:02x}.txt"


def char_files(folder: Path) -> List[Tuple[int, Path]]:
    """(character id, path) of the per-character files in `folder`, in id order; none when the folder is missing."""
    if not folder.is_dir():
        return []
    found = []
    for p in folder.iterdir():
        m = re.fullmatch(r"char_([0-9a-f]{2})\.txt", p.name)
        if m and p.is_file():
            found.append((int(m.group(1), 16), p))
    return sorted(found)


def read_jobs(folder: Path, chars: Optional[Sequence[int]] = None) -> str:
    """The job files of `chars` (default: every file, in id order) as one manifest: the header once, then each file's
    CHAR and JOB lines. A character with no file is left out. Raises ValueError on a file with a bad header."""
    files = dict(char_files(folder))
    out = [JOB_MAGIC]
    for cid in sorted(files) if chars is None else [c for c in chars if c in files]:
        lines = files[cid].read_text(encoding="utf-8").splitlines()
        if not lines or lines[0].strip() != JOB_MAGIC:
            raise ValueError(f"{files[cid]}: first line must be {JOB_MAGIC!r}")
        out += lines[1:]
    return "\n".join(out) + "\n"


def write_all(pages: Sequence[CharPage], outs: Outputs, subset: bool) -> None:
    """Writes the characters' pages, their job files and INDEX.md. A `subset` run keeps the other characters' job files
    and INDEX.md rows, so several runs on different characters do not undo each other; a full run removes the job file
    of a character it did not write."""
    for p in pages:
        write_text(outs.ml_dir / f"char_{p.char_id:02x}.ml", render_ml(p))
        write_text(outs.docs_dir / f"char_{p.char_id:02x}_{p.slug}.txt", render_txt(p))
        write_text(char_file(outs.jobs, p.char_id), render_jobs([p]))
    index = outs.docs_dir / "INDEX.md"
    if subset:
        write_text(index, render_index(pages, _read_or_none(index)))
    else:
        written = {p.char_id for p in pages}
        for cid, path in char_files(outs.jobs):
            if cid not in written:
                path.unlink()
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
    """The results of one MVC2MRES file, or of every per-character file of a folder in id order."""
    if path.is_dir():
        return [m for _, p in char_files(path) for m in parse_measured(p)]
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
    unblockable). `until_land` in the note (the box lasted until the landing, a dive kick) gives `-` for `act`: how
    long it is out depends on the arc. A value longer than `MAX_FIELD` is cut, as on the page. `computed` is the row's
    st/act/rec/hit/blk before the measurement (`Row.values()`)."""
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
    if "until_land" in notes:
        measured["act"] = "-"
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
        if "until_land" in res.note.split(","):
            # the box lasted until the landing (a dive kick): the page lists no active frames (`measured_page_values`)
            skip = skip + ("act",)
            note = f"{row.name}: stays active until it lands, so the active frames are not listed"
            if note not in page.notes:
                page.notes.append(note)
        calc = _computed_columns(row, res, computed)
        if calc:
            row.props.append("Calc:" + "/".join(calc))
        if any(measured[k] != computed.get(k, "-") for k in measured if k not in skip):
            mismatches.append(_entry(page, row, computed, measured, res, skip))
    return mismatches


COLUMN_LABELS = (("st", "St"), ("act", "Act"), ("rec", "Rec"), ("hit", "Hit"), ("blk", "Blk"))


def _computed_columns(row: Row, res: Measured, computed: Dict[str, str]) -> List[str]:
    """The column labels of a measured row that show a computed value, for its Properties (`Calc:Rec`, `Calc:Act/Rec`).

    The row keeps `[M]`, the one letter the in-game reader takes. A St / Act / Rec the harness did not observe
    (`keep_st` / `keep_act` / `keep_rec` in its note) shows the generator's number, and so does a Hit or Blk the harness left at
    `-` (a whiff, an unblockable, a chained press that did not touch), with or without a flag; the Properties name every such
    column that shows a number, so a reader does not take it for measured. A column whose shown value is `-` has no number to
    name. The computed value is cut to `MAX_FIELD` like the shown one before the two are compared."""
    flags = set(res.note.split(","))
    shown = row.values()
    out = []
    for key, label in COLUMN_LABELS:
        kept = f"keep_{key}" in flags if key in ("st", "act", "rec") else _norm_num(getattr(res, key)) == "-"
        if kept and shown[key] != "-" and shown[key] == computed.get(key, "-")[:MAX_FIELD]:
            out.append(label)
    return out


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
        # the page section (throws and target combos are CMD rows) and whether the move starts in the air, for `tools/c/build/mismatch_triage`
        "kind": row.sec,
        "air": bool(row.recipe.get("air")) or row.input.startswith(("j.", "air ")),
        "status": res.status,
        "computed": computed,
        "measured": measured,
        "deltas": deltas,
        "note": res.note,
        "code_timers": row.timers,
    }


MISMATCH_TITLE = "# Computed versus measured mismatches"


def render_mismatch_index(entries: Sequence[dict]) -> str:
    """INDEX.md of the report folder: the count of all entries and one line per character with its count and its page."""
    counts: Dict[str, List] = {}
    for e in entries:
        counts.setdefault(e["char"], [e["name"], 0])[1] += 1
    out = [MISMATCH_TITLE, "", f"{len(entries)} move(s) where the in-game measurement differs from the computed frame data.", "",
           "| Character | Moves |", "|-----------|------:|"]
    for char in sorted(counts):
        name, n = counts[char]
        out.append(f"| [{name} ({char})](char_{char}.md) | {n} |")
    return "\n".join(out) + "\n"


def render_mismatches(entries: Sequence[dict], title: str = MISMATCH_TITLE) -> str:
    """The sections of `entries` under `title` and their count: one character's `char_XX.md` of the report folder."""
    out = [title, "", f"{len(entries)} move(s) where the in-game measurement differs from the computed frame data.", ""]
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
    for cid in char_ids:
        jp = char_file(outs.jobs, cid)
        jname = f"{outs.jobs.name}/{jp.name}"
        if not jp.exists():
            errors.append(f"missing {jp}")
        else:
            ids: Optional[List[str]] = None
            lines = jp.read_text(encoding="utf-8").splitlines()
            if not lines or lines[0] != JOB_MAGIC:
                errors.append(f"{jname}: bad header")
            for n, line in enumerate(lines[1:], 2):
                f = line.split("\t")
                if f[0] == "CHAR" and len(f) == 3:
                    ids = []
                elif f[0] == "JOB" and len(f) == 6 and ids is not None:
                    ids.append(f[1])
                else:
                    errors.append(f"{jname}:{n}: bad line {line!r}")
            if ids and len(ids) != len(set(ids)):
                errors.append(f"{jname}: duplicate move ids")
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
    ap.add_argument("--merge-measured", type=Path, metavar="PATH", help="overlay measured results (an MVC2MRES 1 file or a folder of them) and write the mismatch report")
    ap.add_argument("--no-measured", action="store_true", help=f"do not auto-merge {MEASURED_NAME}")
    ap.add_argument("--check", action="store_true", help="verify the generated outputs; exit 0 when they pass")
    ap.add_argument("--out-root", type=Path, default=REPO_ROOT, help=argparse.SUPPRESS)
    ap.add_argument("--repo-root", type=Path, default=REPO_ROOT, help=argparse.SUPPRESS)
    args = ap.parse_args(argv)

    root = args.repo_root
    global SRC_ROOT
    SRC_ROOT = root
    code_timing.SOURCE_ROOT = root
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
        write_mismatches(outs.docs_dir / "mismatches", mismatches, chars if subset else None)

    rows = sum(len(p.rows) for p in pages)
    msg = f"{len(pages)} characters, {rows} rows"
    if mismatches is not None:
        msg += f", {len(mismatches)} mismatches"
    print(msg)
    return 0


if __name__ == "__main__":
    sys.exit(main())
