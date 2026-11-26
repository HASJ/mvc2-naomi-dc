"""A move's routines run pass by pass against its animation rows: the real startup, active time and recovery of a
move whose routines go on after the attacking animation (stage 4.3a of the movelist mismatch work).

`routine_run` calls the fighter's dispatcher once per tick, as `player_move` does (`src/pl_main.c:158-172`): a tick is one
call of the routine, after a call of the character's main routine (`plXX_main`, `src/pl_main.c:255`; `Machine.run_main`). A
field that code the run does not follow writes between its calls (the main routine where it cannot be run exactly, a shot the
move made, `shot_master_writes`) reads None. The routines are the C of `src/s_plXX.c`, read through `code_timing`'s statement tree and run on
integers by the executor below. The animation is stepped only by `pl_char_set` and `pl_char_move`
(`src/pl_char.c:97-158`), which the run models over the flat rows of `PlDatCharData` (rows, `start`, `loop`).

The run is exact or it is nothing: a read of a value it does not hold, a statement or a call it does not model, a
sequence with no loop target and the `limit` all end it with None, and the reason goes to `code_timing.unknown_log`. A
caller that gets None keeps the numbers it had. Floats are not held in this stage: a write to one is skipped and a
branch on one gives None (`Hooks.expr` and `Hooks.float_fields` are where stage 4.3b hooks in).

The seams for the later stages are `Work`, `Machine` and `Hooks` (the end of this file calls `install` of the two stage
modules once). Spec: `handoff/mm/spec-4.3.md` Parts 1 to 3 and 7.
"""

from __future__ import annotations

import re
from dataclasses import dataclass, field, replace
from pathlib import Path
from typing import Callable, Dict, List, Mapping, Optional, Sequence, Set, Tuple

from . import code_timing as ct
from .csrc import CFunc, CTable, parse_int_tables
from .frame_data import PlDatCharData

Value = object  # an int, None (not known), a `Work`, a `Local`, a `Fn` or a `Tbl`

REPO_ROOT = Path(__file__).resolve().parents[2]

# ---------------------------------------------------------------------------
# The result
# ---------------------------------------------------------------------------


@dataclass(frozen=True)
class RunTick:
    tick: int  # 1-based call number
    group: int
    anim: int
    row: int  # the animation row on screen after this call: its index in `PlDatCharData.rows`
    box_no: int  # its frame_box_no


@dataclass(frozen=True)
class RunState:
    tick: int
    group: int
    anim: int
    first_row: int  # one per pl_char_set / pl_char_set2 call (the init's included): the row the call starts on


@dataclass(frozen=True)
class Spawn:
    tick: int
    func: str  # a call of an `shlXX_YY_set` / `plsXX_YY_set` routine


@dataclass(frozen=True)
class RoutineRun:
    total: int  # T: the last tick the move is busy; the call after it ends the move
    states: Tuple[RunState, ...]
    ticks: Tuple[RunTick, ...]  # one per tick 1..T
    box_ticks: Tuple[Tuple[int, int], ...]  # (tick, box_no) for every tick
    uncounted: Tuple[int, ...]  # ticks the frame meter does not count (the flash call; the freeze calls of a stop_move_flag hyper)
    spawns: Tuple[Spawn, ...]
    shot_box_tick: Optional[int] = None  # stage 4.3c only
    shot_box_pending: bool = False  # stage 4.3c followed every attacking shot cleanly and none showed a box by tick T
    trace: Tuple[Tuple[int, str, int, str], ...] = ()  # (tick, routine, line, field) of every button read, read as 0
    # what the advantage reads (task 4.6, `rearm.run_advantage`), filled by the stages' result hooks:
    resets: Tuple[Tuple[int, Optional[int]], ...] = ()  # (tick, atck_no) of each `HIT_RESET( pl_w )` of the fighter (stage 4.3c)
    reset_attrs: Tuple[Optional[int], ...] = ()  # the fighter's atck_attr at the end of each reset's tick, None where not known
    # (tick, atck_no) of each hit an effect of an anchored file makes (stage 4.3c); None where a work that can attack was not
    # followed to the end, or a work of a file that is not anchored hit
    shot_hits: Optional[Tuple[Tuple[int, Optional[int]], ...]] = None
    moved: Tuple[Tuple[int, str], ...] = ()  # (tick, kind) of each write to the fighter's position (stage 4.3b, `FloatEval.assign`)
    steppers: Tuple[Tuple[int, str], ...] = ()  # (tick, routine) of each `pl_char_move` of the fighter by its move's routines
    hit_reads: Tuple[int, ...] = ()  # the ticks on which a routine (the main one included) reads the fighter's `hit_flag`


# ---------------------------------------------------------------------------
# What the run cannot tell
# ---------------------------------------------------------------------------


class _OnGround:
    """`pl_stance` of a move that starts on the ground: stand or crouch, which the run does not tell apart. A test of it
    against `STANCE_AIR` is decided; any other use of it is not."""

    def __repr__(self) -> str:
        return "GROUND"


GROUND = _OnGround()
STANCE_AIR = 2  # include/pl_def.h


class Unknown(Exception):
    """The run cannot go on exactly. `where` is (routine, line) once the executor has seen it."""

    def __init__(self, why: str):
        super().__init__(why)
        self.why = why
        self.where: Optional[Tuple[str, int]] = None


class _MoveEnd(Exception):
    """A call that ends the move: the fighter is actionable again."""


class _Break(Exception):
    pass


class _Continue(Exception):
    pass


class _Return(Exception):
    def __init__(self, value: Value):
        super().__init__()
        self.value = value


class _Fork(BaseException):
    """The main routine reached a test on a value the run does not hold, past the decisions given for this path: `run_main` runs
    the routine again once for each outcome (a BaseException, so no handler of the executor stops it)."""


MAX_MAIN_PATHS = 64  # the paths of one call of the main routine the run follows; past it the main routine cannot be run


# ---------------------------------------------------------------------------
# Field types (`include/pl_work.h`, the character's `plXX_def.h`)
# ---------------------------------------------------------------------------

_WIDTH = {"Uint8": (8, False), "Sint8": (8, True), "Uint16": (16, False), "Sint16": (16, True), "Uint32": (32, False), "Sint32": (32, True)}
_MEMBER_RE = re.compile(r"^\s*(Uint8|Sint8|Uint16|Sint16|Uint32|Sint32)\s+(\w+)\s*(?:\[[^\]]*\])?\s*;", re.M)
_types_cache: Dict[str, Dict[str, Tuple[int, bool]]] = {}


def _wrap(v: int, bits: int, signed: bool) -> int:
    v &= (1 << bits) - 1
    return v - (1 << bits) if signed and v >> (bits - 1) else v


def _s32(v: int) -> int:
    return _wrap(v, 32, True)


def _header_types(name: str) -> Dict[str, Tuple[int, bool]]:
    """`Uint8 field;` members of an include file: name -> (bits, signed)."""
    hit = _types_cache.get(name)
    if hit is None:
        hit = {}
        try:
            text = ct.strip_comments((REPO_ROOT / "include" / name).read_text(encoding="utf-8", errors="replace"))
            for m in _MEMBER_RE.finditer(text):
                hit.setdefault(m.group(2), _WIDTH[m.group(1)])
        except OSError:
            pass
        _types_cache[name] = hit
    return hit


_FOREIGN_WRITE_RE = re.compile(r"->\s*(\w+)\s*(?:\[[^\]]*\]\s*)*(?:[-+*/%&|^]|<<|>>)?=(?!=)|(?:\+\+|--)\s*\w+(?:\s*->\s*|\s*\.\s*)(\w+)|->\s*(\w+)\s*(?:\+\+|--)")
_foreign_cache: Dict[int, frozenset] = {}


def foreign_lw_writes(char_id: int) -> frozenset:
    """The local-work members of character `char_id` that a file other than its own `src/s_plXX.c` writes (a shot or an effect
    sets `hold_flag` of the fighter that threw it, `src/shl2c_03.c:152`). The run does not follow those works, so a read of
    such a member gives None. A file counts when it names the fighter's `PLXX_LOCAL_W` or `PLXX_LW`; every member it writes
    through a `->` counts (more members than the fighter's own are listed, and only those the fighter's local work has are used)."""
    hit = _foreign_cache.get(char_id)
    if hit is None:
        names: Set[str] = set()
        tag = f"PL{char_id:02X}_L"
        own = f"s_pl{char_id:02x}.c"
        try:
            for f in sorted((REPO_ROOT / "src").glob("*.c")):
                if f.name == own:
                    continue
                text = f.read_text(encoding="utf-8", errors="replace")
                if tag not in text.upper():
                    continue
                for m in _FOREIGN_WRITE_RE.finditer(ct.strip_comments(text)):
                    names.add(next(g for g in m.groups() if g))
        except OSError:
            pass
        hit = _foreign_cache[char_id] = frozenset(names)
    return hit


_STATIC_RE = re.compile(r"^static\s+(?:const\s+)?(?:struct\s+)?[A-Za-z_]\w*\s*\*?\s*([A-Za-z_]\w*)\s*(?:=[^;{(]*)?;", re.M)
_statics_cache: Dict[str, frozenset] = {}


def file_statics(stem: str) -> frozenset:
    """The file-scope variables of `src/<stem>.c` that are not tables or routines (`static PL25_LOCAL_W *pl25_local_w ;`,
    `src/s_pl25.c:9`). A routine reads one where it does not declare a local of that name; it holds what a routine last stored."""
    hit = _statics_cache.get(stem)
    if hit is None:
        try:
            text = ct.strip_comments((REPO_ROOT / "src" / f"{stem}.c").read_text(encoding="utf-8", errors="replace"))
            hit = frozenset(_STATIC_RE.findall(text))
        except OSError:
            hit = frozenset()
        _statics_cache[stem] = hit
    return hit


def tlocal_statics(stem: str) -> frozenset:
    """The file-scope variables of `src/<stem>.c` that every assignment in the file sets to the fighter's local work
    (`pl25_local_w = ( PL25_LOCAL_W * )pl_w->tlocal ;`, `src/s_pl25.c:1419`, in the slot-8 dispatcher `pl25_sp_atck`, which runs
    before the move's routine in every pass): they hold the fighter's `Local` from the start of the run."""
    out: Set[str] = set()
    try:
        text = ct.strip_comments((REPO_ROOT / "src" / f"{stem}.c").read_text(encoding="utf-8", errors="replace"))
    except OSError:
        return frozenset()
    for name in file_statics(stem):
        sets = re.findall(rf"(?<![\w>.]){re.escape(name)}\s*=(?!=)\s*([^;]*);", text)
        if sets and all(re.fullmatch(r"\(\s*[A-Z0-9]+_LOCAL_W\s*\*\s*\)\s*pl_w\s*->\s*tlocal\s*", s) for s in sets):
            out.add(name)
    return frozenset(out)


# ---------------------------------------------------------------------------
# The fighter's fields another routine writes between the run's calls
# ---------------------------------------------------------------------------

_FIELD_WRITE_RE = re.compile(
    r"->\s*([A-Za-z_][\w.]*)\s*(?:\[[^\]]*\]\s*)*(?:[-+*/%&|^]|<<|>>)?=(?!=)"
    r"|(?:\+\+|--)\s*\w+\s*->\s*([A-Za-z_][\w.]*)|->\s*([A-Za-z_][\w.]*)\s*(?:\+\+|--)"
)


def field_writes(text: str) -> Set[str]:
    """Every member a text writes through a `->`: `x->a = ..`, `x->a += ..`, `x->a ++`, `-- x->a` (`a.b` for a nested member)."""
    return {next(g for g in m.groups() if g) for m in _FIELD_WRITE_RE.finditer(text)}


def main_routine_writes(funcs: Mapping[str, CFunc], main: str) -> frozenset:
    """The members the character's main routine (slot 0, `plXX_main`) and the routines it reaches write: the fields the run
    holds as not known once that routine cannot be run exactly (spec 2.3; `src/pl_main.c:255` calls it before the move's
    routine in every frame)."""
    names: Set[str] = set()
    for name in reach_of(funcs, main) if main in funcs else ():
        names |= field_writes(funcs[name].text)
    return frozenset(names)


# A shot writes its fighter's fields through `ew->master_w->a`, or through a name it gave the fighter (`PLAYER_WORK *pl_w =
# ew->master_w`, or the `pl_w` parameter its routines are passed, `src/shl13_00.c:1385-1389`): in the shot files `pl_w` names
# the fighter that threw the shot (the `_set` routine's own parameter, `src/shl13_00.c:60-66`).
_ALIAS_RE = re.compile(r"\b(\w+)\s*=\s*(?:\(\s*PLAYER_WORK\s*\*\s*\)\s*)?\w+\s*->\s*master_w\b(?!\s*->)")
_HIT_TEST_RE = re.compile(r"^\(*\s*\w+\s*->\s*hit_flag\s*(?:<\s*0|&\s*\w+|!=\s*0)?\s*\)*$")
_TYPE_TABLE_RE = r"\b{}\s*\[\s*\w+\s*->\s*type\s*\]"
_PART_SET_RE = re.compile(r"\b(\w+_part_set\w*)\s*\(\s*\w+\s*,\s*(\d+)\b")
_TYPE_PARAM_RE = re.compile(r"\w+\s*->\s*type\s*=\s*(\w+)\s*;")
_WORK_FUNC_RE = re.compile(r"->\s*work_func\s*=\s*(\w+)\s*;")
_shot_src_cache: Dict[str, Optional[Tuple[Dict[str, CFunc], Dict[str, List[str]]]]] = {}


def _shot_src(stem: str):
    """The routines and the jump tables of `src/<stem>.c`, or None where the file is missing."""
    if stem not in _shot_src_cache:
        try:
            text = ct.strip_comments((REPO_ROOT / "src" / f"{stem}.c").read_text(encoding="utf-8", errors="replace"))
        except OSError:
            _shot_src_cache[stem] = None
            return None
        from .csrc import parse_functions

        funcs = parse_functions(text)
        tabs: Dict[str, Dict[str, List[str]]] = {}
        for name, fn in funcs.items():
            try:
                tabs[name] = ct._local_tables(fn)
            except Exception:  # a table the reader cannot parse adds no entries
                tabs[name] = {}
        _shot_src_cache[stem] = (funcs, tabs)  # type: ignore[assignment]
    return _shot_src_cache[stem]


def _line_guards(fn: CFunc, ln: int, text: str) -> List[Tuple[str, bool]]:
    """`enclosing_guards` with the one-line form `if( c ) stmt ;` of the statement's own line added."""
    from .csrc import balanced_paren, enclosing_guards

    guards = list(enclosing_guards(fn, ln))
    m = re.match(r"\s*(?:else\s+)?if\s*\(", text)
    if m:
        end = balanced_paren(text, m.end() - 1)
        if end > 0:
            guards.append((text[m.end(): end].strip(), True))
    return guards


def _on_hit(guards: Sequence[Tuple[str, bool]]) -> bool:
    return any(want and _HIT_TEST_RE.match(cond) for cond, want in guards)


def shot_master_writes(stem: str, shot_type: Optional[int], _seen: Optional[Set[str]] = None) -> Dict[str, List[str]]:
    """The fighter's fields a shot of `src/<stem>.c` writes on any tick, each with the `file:line` of its writes (spec 1.2 rule 1;
    the review's L1). The shot's routines are those its `_set` routine and its `work_func` reach, where a jump table indexed by
    `ew->type` gives the entry of the shot's own type only (`shl13_00_init_jmp[ew->type]`, `src/shl13_00.c:169`) and a part
    the shot makes with a type of its own (`shl13_00_part_set2( ew, 7, .. )`, `:1451`) adds that type. `shot_type` None takes
    every entry.

    A write made only on a hit is left out: it sits under `if( ew->hit_flag .. )` (`src/shl13_00.c:1430-1434`), or in a routine
    called only from under one (`ef_rafale_catch_ck`, `:1431`, writes `sub_no` and `timer0` at `:1544-1545`). The harness
    measures the start-up, the active time and the recovery on the whiff pass, where no such write happens, so the run keeps
    the value its own routine wrote; the hit pass may differ. Another shot file the shot makes adds all of its writes."""
    seen = _seen if _seen is not None else set()
    if stem in seen:
        return {}
    seen.add(stem)
    loaded = _shot_src(stem)
    if loaded is None:
        return {}
    funcs, tabs = loaded
    sets = [n for n in funcs if n == f"{stem}_set" or n.startswith(f"{stem}_set")]
    starts = list(sets)
    for n in sets:
        starts += [w for w in _WORK_FUNC_RE.findall(funcs[n].text) if w in funcs]
    types: Optional[Set[int]] = {shot_type} if shot_type is not None else None
    while True:
        reached: Set[str] = set()
        callers: Dict[str, List[Tuple[str, int, str]]] = {}  # routine -> (caller, line, line text) of each call by name
        tabled: Set[str] = set()
        todo = list(starts)
        grown = False
        while todo:
            n = todo.pop()
            if n in reached or n not in funcs:
                continue
            reached.add(n)
            fn = funcs[n]
            for ln, text in fn.lines:
                for c in _IDENT_CALL_RE.findall(text):
                    if c in funcs and c != n:
                        callers.setdefault(c, []).append((n, ln, text))
                        todo.append(c)
                if types is not None:
                    for pm in _PART_SET_RE.finditer(text):
                        t = int(pm.group(2))
                        if t not in types:
                            types.add(t)
                            grown = True
            for tname, entries in tabs[n].items():
                if types is not None and re.search(_TYPE_TABLE_RE.format(re.escape(tname)), fn.text):
                    picked = [entries[t] for t in sorted(types) if 0 <= t < len(entries)]
                else:
                    picked = list(entries)
                for e in picked:
                    if e in funcs:
                        tabled.add(e)
                        todo.append(e)
        if not grown:
            break
    # a routine runs only on a hit when every call of it is under a hit test or inside such a routine
    hit_only: Set[str] = set()
    changed = True
    while changed:
        changed = False
        for n in reached:
            if n in hit_only or n in tabled or n in starts or n not in callers:
                continue
            if all(c in hit_only or _on_hit(_line_guards(funcs[c], ln, text)) for c, ln, text in callers[n]):
                hit_only.add(n)
                changed = True
    out: Dict[str, List[str]] = {}
    for n in sorted(reached):
        if n in hit_only:
            continue
        fn = funcs[n]
        aliases = {"pl_w"} | {a for a in _ALIAS_RE.findall(fn.text) if a != "master_w"}
        who = r"(?:\w+\s*->\s*master_w|" + "|".join(re.escape(a) for a in sorted(aliases)) + r")"
        wre = re.compile(
            rf"\b{who}\s*->\s*([A-Za-z_][\w.]*)\s*(?:\[[^\]]*\]\s*)*(?:[-+*/%&|^]|<<|>>)?=(?!=)"
            rf"|(?:\+\+|--)\s*{who}\s*->\s*([A-Za-z_][\w.]*)|\b{who}\s*->\s*([A-Za-z_][\w.]*)\s*(?:\+\+|--)"
        )
        for ln, text in fn.lines:
            for m in wre.finditer(text):
                if _on_hit(_line_guards(fn, ln, text)):
                    continue
                out.setdefault(next(g for g in m.groups() if g), []).append(f"{stem}.c:{ln}")
            for c in _IDENT_CALL_RE.findall(text):
                if c not in funcs and _SPAWN_RE.match(c):
                    other = re.match(r"^((?:shl|pls)[0-9a-f]{2}_[0-9a-f]{2})", c)
                    if other and other.group(1) != stem:
                        for k, v in shot_master_writes(other.group(1), None, seen).items():
                            out.setdefault(k, []).extend(v)
    return out


_shot_writes_cache: Dict[Tuple[str, Optional[int]], Dict[str, List[str]]] = {}


def _shot_writes(stem: str, shot_type: Optional[int]) -> Dict[str, List[str]]:
    key = (stem, shot_type)
    if key not in _shot_writes_cache:
        _shot_writes_cache[key] = shot_master_writes(stem, shot_type)
    return _shot_writes_cache[key]


def _pure(node) -> bool:
    """An expression with no assignment, no `++`/`--` and no call: reading it changes nothing."""
    stack = [node]
    while stack:
        x = stack.pop()
        if not isinstance(x, tuple):
            continue
        if x[0] in ("assign", "pre", "post", "call"):
            return False
        for y in x[1:]:
            if isinstance(y, tuple):
                stack.append(y)
            elif isinstance(y, list):
                stack.extend(y)
    return True


def shot_type_of(stem: str, args: Sequence[Value]) -> Optional[int]:
    """The shot's `type`: the argument of its `_set` routine that the routine stores in `ew->type` (`src/shl13_00.c:60-67`); None
    where the file or the argument is not known."""
    loaded = _shot_src(stem)
    if loaded is None:
        return None
    funcs, _ = loaded
    fn = funcs.get(f"{stem}_set")
    if fn is None:
        return None
    m = _TYPE_PARAM_RE.search(fn.text)
    if not m:
        return None
    params = ct._params(fn)
    if m.group(1) not in params:
        return None
    i = params.index(m.group(1))
    return args[i] if i < len(args) and isinstance(args[i], int) else None


_DEFINE_RE = re.compile(r"^[ 	]*#[ 	]*define[ 	]+([A-Za-z_]\w*)[ 	]+(\S.*?)\s*$", re.M)
_defs_cache: Dict[str, str] = {}


def file_defines(text: str) -> Dict[str, str]:
    """The object-like `#define NAME text` lines of a source file's text (comments stripped), as text: Juggernaut's
    `#define LW ( ( PL29_LOCAL_W * )pl_w->tlocal )` (`src/s_pl29.c:24`). The first definition of a name is kept."""
    out: Dict[str, str] = {}
    for m in _DEFINE_RE.finditer(text):
        out.setdefault(m.group(1), m.group(2))
    return out


def engine_defs() -> Dict[str, str]:
    """The object-like `#define NAME text` lines of the headers the routines name constants from (`pl_def.h`, `pl_work.h`,
    `key.h`, `char_tbl.h`, `scr.h`, `vs_sys.h`), as text: `Machine._lookup` evaluates one when a routine names it."""
    if not _defs_cache:
        for name in ("pl_def.h", "pl_work.h", "key.h", "char_tbl.h", "scr.h", "vs_sys.h"):
            try:
                text = ct.strip_comments((REPO_ROOT / "include" / name).read_text(encoding="utf-8", errors="replace"))
            except OSError:
                continue
            for m in _DEFINE_RE.finditer(text):
                _defs_cache.setdefault(m.group(1), m.group(2))
    return _defs_cache


FLOAT_PREFIXES = ("pos.", "spd.", "acc.")
# The button reads of shape 9, read as 0 and recorded once the command's press is over. `pl_sw_set` fills them each frame
# (`src/pl_sub.c:766-767`): `pl_new_lvbt` and `pl_sw_new` hold the stick and buttons that are down, and `pl_now_lvbt` and
# `pl_sw_now` the ones newly down this frame (`new & ~last`); `pl_stop_now` gathers the latter during a hit stop
# (`src/pl_main.c:262`). The harness holds the command's last step, button and stick, for HOLD_TICKS frames
# (`ports/port/training/training_measure.c:652`, `tm_hold(last, btn, chain ? 2 : 3)`; a rotation's last step also 3, `:603`),
# and the move's first tick is the first of them (`trace-1b.txt` pass clocks 1 to 3 read `in=00040`). So a press edge is not
# known on tick 1, and a held read is not known on ticks 1 to HOLD_TICKS; after that nothing is down.
BUTTON_PRESS = frozenset({"pl_now_lvbt", "pl_sw_now", "pl_stop_now"})
BUTTON_HELD = frozenset({"pl_new_lvbt", "pl_sw_new"})
HOLD_TICKS = 3
# Fields the game's hit and catch processing writes between the fighter's calls (spec 1.2 rule 1): `hit_flag` starts at 0
# (`src/pl_sub.c:354`, `include/pl_def.h:24`) and stays 0 on the whiff pass (`ports/port/training/training_measure.c:1602-1617`)
# unless the move's own routine writes it; `target_w` is the opposing point fighter (`src/pl_sub.c:362`), read as an opaque
# pointer whose members are unknown (`OpaquePtr`); the others read None.
ENGINE_FIELDS = frozenset({"hit_flag", "catch_flag", "wall_flag", "target_w", "hit_box_no"})
# Fields whose value the run knows at the start of a move (`act_special` leaves routine_2 and routine_3 at 0, `src/pl_main.c:1168-1172`;
# a human fighter has `cpu_flag` 0; the measured job starts no team hyper, so `team_type` is 0; `hit_flag` is 0 on the whiff
# pass, `src/pl_sub.c:354`, `src/hit.c:147`). `hit_stop` is 0: the move's routine is called only outside a hit stop
# (`src/pl_main.c:259-267`), and the run calls it in every tick (the whiff it models). `work_kind` is 0 (`W_PL`,
# `include/hit_work.h:14`): `pl_work_clear_1p` clears the player work (`src/pl_sub.c:126`) and only `work_get2` writes the field,
# for a work of the pool (`src/hit_work.c:94`). `work_no` is 0 for player 1's first fighter (`src/pl_sub.c:128`, `i = 0`).
START_FIELDS = {
    "routine_0": 0, "routine_1": 0, "routine_2": 0, "routine_3": 0, "cpu_flag": 0, "team_type": 0, "stop_move_flag": 0, "pl_no": 0,
    "hit_stop": 0, "hit_flag": 0, "work_kind": 0, "work_no": 0,
}


class Work:
    """A PLAYER_WORK stand-in: the integer fields by their C names, the character's local work, the animation cursor.
    The fighter is `Machine.works[0]`. A field never written reads as None (not known)."""

    def __init__(self, name: str = "fighter", ltypes: Optional[Dict[str, Tuple[int, bool]]] = None):
        self.name = name
        self.fields: Dict[str, Optional[int]] = {}
        self.local: Dict[str, Optional[int]] = {}
        self.ltypes = ltypes or {}
        self.foreign: frozenset = frozenset()  # local-work members another file writes: they read None
        # fields and local-work members that code the run does not follow writes between its calls (the main routine it could
        # not run, a shot it made): a read of one gives None from then on, whatever the move's own routine wrote
        self.poisoned: Set[str] = set()
        self.cur = -1  # the flat row the animation is on
        self.work_func: Optional[str] = None
        self.lists_pos = 0

    def get(self, name: str) -> Value:
        return self.fields.get(name)

    def engine_read(self, m: "Machine", name: str) -> Value:
        """A read of one of `ENGINE_FIELDS`: on the whiff pass `hit_flag` reads what the fighter holds (0 at start, unless
        written or poisoned); `target_w` reads an opaque pointer whose fields read None; the rest read None. The effect stage's
        works answer some of them (`routine_run_effects.EffectWork`)."""
        if name == "hit_flag":
            if self is m.fighter:
                m.hit_reads.append(m.tick)
            return None if "hit_flag" in self.poisoned else self.fields.get("hit_flag")
        if name == "target_w" and self is m.fighter:
            return OpaquePtr("target_w")
        return None

    def set(self, name: str, v: Value) -> None:
        if isinstance(v, int):
            t = _header_types("pl_work.h").get(name)
            if t:
                v = _wrap(v, *t)
        self.fields[name] = v if isinstance(v, int) else None


class Local:
    """The character's local work of a `Work` (`PLXX_LOCAL_W`, `pl_w->tlocal`)."""

    def __init__(self, work: Work):
        self.work = work

    def get(self, name: str) -> Value:
        base = name.split("[")[0]
        if base in self.work.foreign or base in self.work.poisoned:
            return None
        return self.work.local.get(name)

    def set(self, name: str, v: Value) -> None:
        if isinstance(v, int):
            t = self.work.ltypes.get(name.split("[")[0])
            if t:
                v = _wrap(v, *t)
        self.work.local[name] = v if isinstance(v, int) else None


class Scratch:
    """A local struct or palette table the run does not track (`VEC3 ofs`, `COL_WORK col_work[]`)."""

    def get(self, name: str) -> Value:
        return None

    def set(self, name: str, v: Value) -> None:
        pass


class OpaquePtr(Scratch):
    """A non-null engine pointer (`pl_w->target_w`, `Sys`) whose members are not held: reading a member gives None (so storing
    `lw->em_type = em->pl_type`, `src/s_pl02.c:1839`, leaves the target unknown without stopping the run), while writing through
    it raises Unknown."""

    def __init__(self, label: str):
        self.label = label

    def set(self, name: str, v: Value) -> None:
        raise Unknown(f"a write through an opaque pointer ({self.label}->{name})")


class VsSys:
    """`vs_sys_work`: `game_stop` as the fighter's own routine sees it during a stop_move_flag freeze. Any other member reads
    None, and a write to one is kept nowhere (the side's attack count `atck_cnt[pl_no] ++`, `src/s_pl15.c:1689`, which no
    routine of the move reads back); a member once written reads None, `game_stop` included."""

    def __init__(self, m: "Machine"):
        self.m = m
        self.written: Set[str] = set()

    def get(self, name: str) -> Value:
        if name.split("[")[0] in self.written:
            return None
        if name == "game_stop":
            lo, hi = self.m.stop_window
            return 1 if lo <= self.m.tick <= hi else 0
        if name == "vs_st":
            return 4  # VS_FIGHT (`include/vs_sys.h:11`): every move runs during the live fight
        if name == "push_bit":
            # cleared every frame (`src/pl_sub.c:569`) and set only when P1 and P2 pushboxes overlap (`:646,:659`): 0 on whiff
            self.m.trace.append((self.m.tick, self.m.cur_func, self.m.cur_line, "push_bit"))
            return 0
        return None

    def set(self, name: str, v: Value) -> None:
        self.written.add(name.split("[")[0])


class ScrWork(VsSys):
    """`scr_work`, the screen (`SCR_WORK`, `include/scr.h:29-71`): every member reads None (the camera and the screen edges are
    floats the run does not hold), and a write to one is kept nowhere: the quake Juggernaut's punch starts
    (`scr_work.quake_level = 1`, `src/s_pl29.c:1070-1071`) moves the screen, not the fighter."""

    def get(self, name: str) -> Value:
        return None


@dataclass(frozen=True)
class Fn:
    name: str


@dataclass(frozen=True)
class Tbl:
    kind: str  # "fn" or "int"
    rows: Tuple  # names (fn), or C expression text (int), nested for a 2-D table


# ---------------------------------------------------------------------------
# Expressions
# ---------------------------------------------------------------------------

_TOK_RE = re.compile(
    r"\s*(?:(0[xX][0-9a-fA-F]+|\d+\.\d*(?:[eE][-+]?\d+)?|\d+)([uUlLfF]*)"
    r"|([A-Za-z_]\w*)"
    r"|(->|\+\+|--|<<=|>>=|<<|>>|<=|>=|==|!=|&&|\|\||[-+*/%&|^]=|[-+*/%&|^~!<>?:,.()\[\]=])"
    r"|('(?:\\.|[^'])')|(\"(?:\\.|[^\"])*\"))"
)
_BIN = [("||",), ("&&",), ("|",), ("^",), ("&",), ("==", "!="), ("<", ">", "<=", ">="), ("<<", ">>"), ("+", "-"), ("*", "/", "%")]
_ASSIGN_OPS = {"=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>="}
_TYPE_WORDS = {
    "Uint8", "Sint8", "Uint16", "Sint16", "Uint32", "Sint32", "int", "short", "char", "long", "unsigned", "signed", "void",
    "Float", "float", "double", "const", "struct", "PLAYER_WORK", "VEC3", "CHAR_DATA", "COL_WORK",
}
_LOCAL_W_RE = re.compile(r"^[A-Z0-9_]+_LOCAL_W$")
_LW_MACRO_RE = re.compile(r"^PL[0-9A-Fa-f]{2}_LW$")
_SPAWN_RE = re.compile(r"^(shl|pls)[0-9a-f]{2}_[0-9a-f]{2}\w*_set\w*$", re.I)


def _tokenize(text: str) -> List[Tuple[str, object]]:
    out: List[Tuple[str, object]] = []
    pos = 0
    text = text.strip()
    while pos < len(text):
        m = _TOK_RE.match(text, pos)
        if not m or m.end() == pos:
            raise Unknown(f"cannot read `{text[pos:pos + 20]}`")
        if m.group(1) is not None:
            num, suf = m.group(1), m.group(2)
            if "." in num or (suf and "f" in suf.lower() and not num.lower().startswith("0x")):
                out.append(("f", num + suf))  # the literal's text: stage 4.3b reads its value and its type (`f`: float)
            else:
                out.append(("n", ct._number(num)))
        elif m.group(3) is not None:
            out.append(("i", m.group(3)))
        elif m.group(4) is not None:
            out.append(("o", m.group(4)))
        elif m.group(5) is not None:
            out.append(("n", ord(m.group(5)[1]) if len(m.group(5)) == 3 else 0))
        else:
            out.append(("s", m.group(6)))
        pos = m.end()
    return out


class _ExprParser:
    def __init__(self, toks: List[Tuple[str, object]]):
        self.t = toks
        self.i = 0

    def peek(self, k: int = 0) -> Optional[Tuple[str, object]]:
        return self.t[self.i + k] if self.i + k < len(self.t) else None

    def op(self, *ops: str) -> Optional[str]:
        p = self.peek()
        if p and p[0] == "o" and p[1] in ops:
            self.i += 1
            return p[1]  # type: ignore[return-value]
        return None

    def need(self, o: str) -> None:
        if not self.op(o):
            raise Unknown(f"expected {o}")

    def parse(self):
        e = self.comma()
        if self.i != len(self.t):
            raise Unknown("trailing tokens")
        return e

    def comma(self):
        e = self.assign()
        if self.peek() == ("o", ","):
            items = [e]
            while self.op(","):
                items.append(self.assign())
            return ("comma", items)
        return e

    def assign(self):
        lhs = self.ternary()
        p = self.peek()
        if p and p[0] == "o" and p[1] in _ASSIGN_OPS:
            self.i += 1
            return ("assign", p[1], lhs, self.assign())
        return lhs

    def ternary(self):
        c = self.binary(0)
        if self.op("?"):
            a = self.comma()
            self.need(":")
            b = self.ternary()
            return ("tern", c, a, b)
        return c

    def binary(self, lvl: int):
        if lvl == len(_BIN):
            return self.unary()
        e = self.binary(lvl + 1)
        while True:
            o = self.op(*_BIN[lvl])
            if not o:
                return e
            e = ("bin", o, e, self.binary(lvl + 1))

    def _is_cast(self) -> bool:
        if self.peek() != ("o", "("):
            return False
        k = 1
        saw = False
        while True:
            p = self.peek(k)
            if p is None:
                return False
            if p[0] == "i" and (p[1] in _TYPE_WORDS or _LOCAL_W_RE.match(str(p[1]))):
                saw = True
            elif p == ("o", "*"):
                pass
            elif p == ("o", ")"):
                return saw
            else:
                return False
            k += 1

    def unary(self):
        p = self.peek()
        if p is None:
            raise Unknown("expression ends early")
        if p[0] == "o":
            if p[1] in ("!", "~", "-", "+"):
                self.i += 1
                return ("un", p[1], self.unary())
            if p[1] in ("++", "--"):
                self.i += 1
                return ("pre", p[1], self.unary())
            if p[1] == "&":
                self.i += 1
                return ("addr", self.unary())
            if p[1] == "*":
                self.i += 1
                return ("deref", self.unary())
            if self._is_cast():
                self.i += 1
                words = []
                while not self.op(")"):
                    words.append(self.peek()[1])  # type: ignore[index]
                    self.i += 1
                return ("cast", tuple(words), self.unary())
        if p == ("i", "sizeof"):
            raise Unknown("sizeof")
        return self.postfix()

    def postfix(self):
        e = self.primary()
        while True:
            if self.op("("):
                args = []
                if not self.op(")"):
                    args.append(self.assign())
                    while self.op(","):
                        args.append(self.assign())
                    self.need(")")
                e = ("call", e, args)
            elif self.op("["):
                idx = self.comma()
                self.need("]")
                e = ("idx", e, idx)
            elif self.peek() in (("o", "->"), ("o", ".")):
                arrow = self.peek()[1] == "->"  # type: ignore[index]
                self.i += 1
                n = self.peek()
                if not n or n[0] != "i":
                    raise Unknown("member name expected")
                self.i += 1
                if not arrow and e[0] == "mem":
                    e = ("mem", e[1], e[2] + "." + str(n[1]))
                else:
                    e = ("mem", e, str(n[1]))
            elif self.op("++", "--"):
                e = ("post", self.t[self.i - 1][1], e)
            else:
                return e

    def primary(self):
        p = self.peek()
        if p is None:
            raise Unknown("expression ends early")
        self.i += 1
        if p[0] == "n":
            return ("num", p[1])
        if p[0] == "f":
            return ("flt", p[1])
        if p[0] == "s":
            return ("str",)
        if p[0] == "i":
            return ("id", p[1])
        if p == ("o", "("):
            e = self.comma()
            self.need(")")
            return e
        raise Unknown(f"unexpected `{p[1]}`")


_expr_cache: Dict[str, object] = {}


def parse_expr(text: str):
    hit = _expr_cache.get(text)
    if hit is None:
        try:
            hit = _ExprParser(_tokenize(text)).parse()
        except Unknown as e:
            hit = e
        _expr_cache[text] = hit
    if isinstance(hit, Unknown):
        raise Unknown(hit.why)
    return hit


def _is_float_text(text: str) -> bool:
    return bool(re.search(r"\b(?:spd|acc|pos)\.|\d\.\d*f?\b|\bDOT_[XY]\b", text))


def _pure_expr(n) -> bool:
    """True when AST `n` has no assignments, increments/decrements, or calls."""
    if not isinstance(n, tuple):
        return True
    if n[0] in ("assign", "pre", "post", "call"):
        return False
    return all(_pure_expr(x) for x in n[1:])


def _split_commas(text: str) -> List[str]:
    out, depth, cur = [], 0, []
    for ch in text:
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        if ch == "," and depth == 0:
            out.append("".join(cur))
            cur = []
        else:
            cur.append(ch)
    out.append("".join(cur))
    return out


_DECL_RE = re.compile(
    r"^\s*(?:(?:static|const|register)\s+)*"
    r"(?P<type>Sint8|Uint8|Sint16|Uint16|Sint32|Uint32|int|short|char|long|unsigned|signed|Float|float|double|VEC3|PLAYER_WORK|COL_WORK|[A-Z0-9_]+_LOCAL_W)\b"
    r"(?P<rest>[\s*].*)$",
    re.S,
)

# ---------------------------------------------------------------------------
# The calls with no effect on what the run tracks (spec 1.7). Each entry: the reason, with the `file:line` of the body.
# ---------------------------------------------------------------------------

CORE_INERT: Dict[str, str] = {
    "pl_gauge_add": "writes the power gauge only; src/pl_dmg.c:624-632 (pl_gauge_add, gauge_add)",
    "pl_dir_set": "writes pl_dir and disp_dir only; src/pl_act.c:570-579 (no timer, routine or animation field)",
    "pl_color_set": "writes the palette tables only; src/pl_char.c:215-",
    "pl_sp_ef_set": "makes a ground effect through sp_ef_set; src/pl_sub.c:1619-1627",
    "pl_voice_req": "asks the sound driver for a voice; src/sound.c:633-636",
    "pl_se_req": "asks the sound driver for a sound effect; src/sound.c:724-",
    "vib_req": "the pad's vibration; src/vib.c:96-",
    "pl_color_trans": "copies palette words into col_work only; src/pl_char.c:321-336",
    "ef_color_set": "copies palette words into col_work only; src/pl_char.c:342-357",
    "scr_excep_set": "sets the camera's modes and the side that set them (scr_work) only; src/scr.c:1346-1371",
    "pl_brake_set": "writes spd.x, spd.y, acc.x and acc.y only, which this stage does not hold; src/pl_act.c:987-1017",
    "pl_brake_stop": "writes spd.x and acc.x only, which this stage does not hold; src/pl_act.c:1020-1024",
    "HIT_RESET": "a new attack can hit again: atck_attr, hit_flag and unk_1c4 become 0 and the attack count goes up; include/pl_def.h:22-26 (the run does not hold hit_flag, so it reads as not known after it)",
}


@dataclass
class Hooks:
    """What the later stages add to the run (spec 7.2). The core fills `calls` and `inert` with its own."""

    calls: Dict[str, Callable[["Machine", Work, Sequence[Value]], Value]] = field(default_factory=dict)
    inert: Dict[str, str] = field(default_factory=lambda: dict(CORE_INERT))
    float_fields: Set[str] = field(default_factory=set)
    # tried in order before the integer evaluator, by `Machine.ev_text` with the text, the routine's variables and the routine:
    # None declines, a 1-tuple `(value,)` is the expression's value (stage 4.3b: the float32 evaluator)
    expr: List[Callable[["Machine", str, Dict[str, Value], Optional[CFunc]], Optional[Tuple[Value]]]] = field(default_factory=list)
    after_fighter: List[Callable[["Machine", int], None]] = field(default_factory=list)
    on_spawn: List[Callable[["Machine", str, Sequence[Value]], None]] = field(default_factory=list)
    result: List[Callable[["Machine"], Dict[str, object]]] = field(default_factory=list)
    on_start: List[Callable[["Machine"], None]] = field(default_factory=list)  # once, before the first tick


HOOKS = Hooks()


# ---------------------------------------------------------------------------
# The machine
# ---------------------------------------------------------------------------

MAX_STEPS = 400000
MAX_DEPTH = 40


class Machine:
    """The state of one run: the works, the tick, what the run records. `call` runs a routine of the file."""

    def __init__(
        self,
        funcs: Mapping[str, CFunc],
        tables: Mapping[str, CTable],
        consts: Mapping[str, int],
        data: PlDatCharData,
        level: Optional[int],
        freeze: Optional[int],
        hooks: Hooks,
        int_tables: Optional[Mapping[str, list]] = None,
        airborne: Optional[bool] = None,
        facing: Optional[int] = None,
        main: Optional[str] = None,
        sp_type: Optional[int] = None,
        presses: bool = False,
        act_st: Optional[int] = None,
        file_defs: Optional[Mapping[str, str]] = None,
        routine_2: Optional[int] = None,
    ):
        # the object-like `#define NAME text` lines of the character's own file (`file_defines`): a name one of them defines is
        # its text, read where the routine names it, so `LW` of `src/s_pl29.c:24` is the local work of the caller's `pl_w`
        self.file_defs: Mapping[str, str] = file_defs or {}
        self.decisions: List[bool] = []  # the outcomes `test` gives, in order, on the current path of the main routine
        self.dpos = 0
        self.funcs = funcs
        # the job's input presses a button after the token that starts the move (a mash, a `w:` wait then a button): the button
        # rule of shape 9 (neutral after the last token's 3 frames, `training_measure.c:652`) does not hold, and a read gives None
        self.presses = presses
        self.main = main if main in funcs else None
        self.main_writes = main_routine_writes(funcs, main) if self.main else frozenset()
        self.main_failed: Optional[str] = None  # why the main routine could not be run exactly, once it could not
        self.join_unknown = False  # while the main routine runs: a branch on a value the run does not hold is joined
        self.pending: Dict[str, List[str]] = {}  # the fields a shot made in this tick writes from the next tick on
        self.tables = tables
        self.consts = consts
        self.data = data
        # the file-scope variables of the character's file, None until a routine sets one (`file_statics`)
        self.statics: Dict[str, Value] = dict.fromkeys(file_statics(f"s_pl{data.char_id:02x}"))
        self.freeze = freeze
        self.hooks = hooks
        self.int_tables = dict(int_tables or {})
        ltypes = _header_types(f"pl{data.char_id:02x}_def.h")
        fighter = Work("fighter", ltypes)
        fighter.foreign = foreign_lw_writes(data.char_id)
        for k, v in START_FIELDS.items():
            fighter.fields[k] = v
        fighter.fields["pl_type"] = data.char_id  # character ID (`src/pl_sub.c:363`, `pl_w->pl_type = pl_w->load_type`)
        if facing is not None:
            fighter.fields["pl_dir"] = facing
            fighter.fields["disp_dir"] = facing
        if sp_type is not None:  # the move's own type, which `act_special` dispatches on (`src/pl_main.c:1168-1172`)
            fighter.fields["pl_sp_type"] = sp_type
        if act_st is not None:  # the state the command set (`gen_movelists.move_act_st`), in which `pl_normal` reaches the move
            fighter.fields["act_st"] = act_st
        if routine_2 is not None:  # the starting step the command check set (`MoveEntry.start_routine_2`, e.g. `s_pl30.c:257`)
            fighter.fields["routine_2"] = routine_2
        if level is not None:  # None: the move has no button that picks it, and a read of it gives None
            fighter.fields["atck_level"] = level
        if airborne:
            fighter.fields["pl_stance"] = STANCE_AIR
        elif airborne is False:
            fighter.fields["pl_stance"] = GROUND  # type: ignore[assignment]
        self.fighter = fighter
        self.airborne = airborne  # the start stance as given (stage 4.3b: the start height)
        self.entry = ""  # the move's dispatcher (`routine_run` sets it)
        for name in tlocal_statics(f"s_pl{data.char_id:02x}"):
            self.statics[name] = Local(fighter)
        self.works: List[Work] = [fighter]
        self.tick = 0
        self.trace: List[Tuple[int, str, int, str]] = []
        self.uncounted: List[int] = []
        self.spawns: List[Spawn] = []
        self._inert_memo: Dict[str, bool] = {}
        self.spawned: List[Work] = []  # the work each `spawns` entry returned to the fighter's routine
        self.states: List[RunState] = []
        self.ticks: List[RunTick] = []
        self.steppers: List[Tuple[int, str]] = []
        self.hit_reads: List[int] = []
        self.guard: Optional[Tuple[int, int]] = None  # (hit tick, hit stop) of the guarded pass (`routine_run`'s `guard`)
        self.stop_window: Tuple[int, int] = (0, -1)  # ticks whose `game_stop` the fighter's own routine reads as set
        self.flash_tick: Optional[int] = None
        self.cur_func = ""
        self.cur_line = 0
        self.steps = 0
        self.depth = 0
        self.vs = VsSys(self)
        self.scr = ScrWork(self)
        self._expanding: Set[str] = set()
        self._ftabs: Dict[str, Dict[str, List[str]]] = {}
        self._itabs: Dict[str, Dict[str, list]] = {}
        self._branch_depth = 0
        self._freeze_stepped = False
        self._main_float_writes: Set[str] = set()

    # -- animation (spec 2.4): takes a Work, so a later stage can step an effect with it --------------------------------

    def _load_row(self, w: Work, idx: int) -> None:
        rows = self.data.rows
        if not 0 <= idx < len(rows):
            raise Unknown("the animation runs past the character's rows")
        r = rows[idx]
        w.cur = idx
        w.fields["cg_prm"] = _wrap(r.prm, 8, True)
        w.fields["cg_type"] = _wrap(r.ftype, 8, True)
        w.fields["cg_ctr"] = _wrap(r.ctr, 8, True)
        w.fields["cg_end_flag"] = _wrap(r.end, 8, True)
        w.fields["cg_flag1"] = r.flag1 & 255
        w.fields["cg_atck_flag"] = r.atck & 255
        # the row's last word: the hold position (low byte) and a code (high byte), `Sint16 cg_rival` (`include/pl_work.h:124`); a
        # row load copies `cg_prm` to `cg_rival` as one record (`CHAR_ANIM_COPY`, `include/pl_work.h:643-647`, `src/pl_char.c:125`)
        w.fields["cg_rival"] = _wrap(r.rival & 0xFFFF, 16, True)

    def _next_row(self, w: Work) -> int:
        """The row `cg_adrs` goes to after the current one: the next, or the loop target of an END row (`pl_char.c:105-106`)."""
        if w.fields["cg_end_flag"] & 0x80:  # type: ignore[operator]
            tgt = self.data.loop.get(w.cur, -1)
            if tgt < 0:
                raise Unknown("an END row without a loop target")
            return tgt
        return w.cur + 1

    def char_set(self, w: Work, grp: int, no: int, frame: int = 0) -> None:
        """`pl_char_set` / `pl_char_set2` (`src/pl_char.c:115-158`): load the row, step on while its `cg_ctr` is 0."""
        w.fields["char_no.b.grp"] = grp & 255
        w.fields["char_no.b.no"] = no & 255
        st = self.data.start.get((grp & 255, no & 255))
        if st is None:
            raise Unknown(f"no animation {grp}:{no}")
        if frame:
            if frame < 0 or st + frame >= len(self.data.rows) or any(self.data.rows[k].end & 0x80 for k in range(st, st + frame)):
                raise Unknown("pl_char_set2 names a row outside the animation")
        self.states.append(RunState(self.tick, grp & 255, no & 255, st + frame))
        self._load_row(w, st + frame)
        n = 0
        if w.fields["cg_ctr"] == 0:
            while True:
                self._load_row(w, self._next_row(w))
                n += 1
                if w.fields["cg_ctr"] != 0:
                    break
                if n > 512:
                    raise Unknown("rows of ctr 0 without an end")
        self._check_hold(w)

    def _check_hold(self, w: Work) -> None:
        if self.data.rows[w.cur].ctr & 255 == 255:
            raise Unknown("a hold row (cg_ctr 255)")

    def char_move(self, w: Work) -> int:
        """`pl_char_move` (`src/pl_char.c:97-111`): the countdown, the next row(s), the END result (-128) only in the call that steps past END."""
        end = 0
        if w.cur < 0:
            raise Unknown("pl_char_move before any animation is set")
        c = _wrap(w.fields["cg_ctr"] - 1, 8, True)  # type: ignore[operator]
        w.fields["cg_ctr"] = c
        if c == 0:
            n = 0
            while True:
                end = _wrap(w.fields["cg_end_flag"] & 0x80, 8, True)  # type: ignore[operator]
                self._load_row(w, self._next_row(w))
                n += 1
                if w.fields["cg_ctr"] != 0:
                    break
                if n > 512:
                    raise Unknown("rows of ctr 0 without an end")
            self._check_hold(w)
        return end

    def frame_jump(self, w: Work) -> None:
        """`pl_frame_jump` (`src/pl_sub.c:1591-1613`), called on every freeze frame while `vs_sys_work.game_stop` is set and
        `!stop_move_flag` (`src/pl_main.c:164-170`). `cg_prm` is `Sint8` (`include/pl_work.h:111`) and `c` is `Uint8`
        (`src/pl_sub.c:1594`), so when `(Sint8)c < 0`, `c` promotes to 128..255 while `pl_w->cg_prm` promotes to -128..127 and
        `c == pl_w->cg_prm` (`:1600`) is false for every negative row."""
        prm = w.fields.get("cg_prm")
        if not isinstance(prm, int) or prm >= 0:
            return
        c = prm & 0xFF
        p = w.cur
        self.char_move(w)
        if c == w.fields.get("cg_prm"):
            return
        if not (c & 0x40):
            off = c & 15
            if not off:
                return
            target = p - (off - 1)
            if target < 0 or any(self.data.rows[k].end & 0x80 for k in range(target, p)):
                raise Unknown("pl_frame_jump jumps before the animation's rows")
        else:
            bytes_fwd = (c & 0x3F) * 4
            if bytes_fwd % 20:
                raise Unknown("pl_frame_jump forward offset is not a multiple of sizeof(CHAR_DATA)")
            target = p + bytes_fwd // 20
            if target >= len(self.data.rows) or any(self.data.rows[k].end & 0x80 for k in range(p, target)):
                raise Unknown("pl_frame_jump jumps past the animation's rows")
        self._load_row(w, target)
        w.fields["cg_ctr"] = _wrap(w.fields["cg_ctr"] + 1, 8, True)  # type: ignore[operator]
        self.char_move(w)

    # -- reads and writes of a field -------------------------------------------------------------------------------------

    def read(self, obj: Value, name: str) -> Value:
        if isinstance(obj, Work):
            if name in BUTTON_PRESS or name in BUTTON_HELD:
                if self.presses:
                    raise Unknown(f"a button read ({name}) while the job's input presses buttons during the move")
                if self.tick <= (1 if name in BUTTON_PRESS else HOLD_TICKS):
                    if self.join_unknown:
                        return None
                    held = "a press edge" if name in BUTTON_PRESS else "a held button"
                    raise Unknown(f"{held} ({name}) read at tick {self.tick}, while the command's press is down")
                self.trace.append((self.tick, self.cur_func, self.cur_line, name))
                return 0
            if name == "tlocal":
                return Local(obj)
            if name.startswith(FLOAT_PREFIXES) or name in self.hooks.float_fields:
                return None
            if name in ENGINE_FIELDS:
                return obj.engine_read(self, name)
            if name in obj.poisoned:
                return None
            return obj.fields.get(name)
        if isinstance(obj, (Local, Scratch, VsSys)):
            return obj.get(name)
        raise Unknown("a field of a pointer the run does not hold")

    def write(self, obj: Value, name: str, v: Value) -> None:
        if isinstance(obj, Work):
            if name.startswith(FLOAT_PREFIXES) or name in self.hooks.float_fields:
                return
            obj.set(name, v)
        elif isinstance(obj, (Local, Scratch, VsSys)):
            obj.set(name, v)
        else:
            raise Unknown("a write through a pointer the run does not hold")

    # -- evaluation ------------------------------------------------------------------------------------------------------

    def ftables(self, fn: CFunc) -> Dict[str, List[str]]:
        hit = self._ftabs.get(fn.name)
        if hit is None:
            hit = ct._local_tables(fn)
            self._ftabs[fn.name] = hit
        return hit

    def itables(self, fn: CFunc) -> Dict[str, list]:
        hit = self._itabs.get(fn.name)
        if hit is None:
            hit = parse_int_tables(fn.text)
            self._itabs[fn.name] = hit
        return hit

    def test(self, v: Value, what: str = "") -> bool:
        """The outcome of a test: `truth`, except in the main routine, where a value the run does not hold takes the outcome this
        path of `run_main` gives it (and raises `_Fork` past the given ones)."""
        if self.join_unknown and (v is None or v is GROUND):
            if self.dpos < len(self.decisions):
                self.dpos += 1
                return self.decisions[self.dpos - 1]
            raise _Fork()
        return self.truth(v, what)

    def truth(self, v: Value, what: str = "") -> bool:
        if v is None:
            kind = "a branch on a float" if what and _is_float_text(what) else "a branch on a value the run does not hold"
            raise Unknown(kind + (f": {what}" if what else ""))
        if v is GROUND:
            raise Unknown("pl_stance is stand or crouch on the ground, and the run does not tell which")
        if isinstance(v, int):
            return v != 0
        if isinstance(v, float):  # stage 4.3b's floats
            return v != 0.0
        return True

    def ev_text(self, text: str, vars_: Dict[str, Value], fn: Optional[CFunc]) -> Value:
        try:
            for h in self.hooks.expr:
                got = h(self, text, vars_, fn)
                if got is not None:
                    return got[0]
            return self.ev(parse_expr(text), vars_, fn)
        except Unknown as e:
            if not e.where and e.why and _is_float_text(text) and "float" not in e.why:
                e.why = f"{e.why} (float: {text.strip()[:60]})"
            raise

    def ev_int(self, text: str, vars_: Dict[str, Value], fn: Optional[CFunc]) -> int:
        v = self.ev_text(text, vars_, fn)
        if not isinstance(v, int):
            raise Unknown(f"a value the run does not hold: {text.strip()[:60]}")
        return v

    def _lookup(self, name: str, vars_: Dict[str, Value], fn: Optional[CFunc]) -> Value:
        if name in vars_:
            return vars_[name]
        if name in self.statics:
            return self.statics[name]
        if fn is not None:
            ft = self.ftables(fn)
            if name in ft:
                return Tbl("fn", tuple(ft[name]))
            it = self.itables(fn)
            if name in it:
                return Tbl("int", tuple(it[name]))
        if name in self.consts:
            return self.consts[name]
        if name in self.int_tables:
            return Tbl("int", tuple(self.int_tables[name]))
        t = self.tables.get(name)
        if t is not None and t.rows:
            return Tbl("fn", tuple(t.rows[0]))
        if name in self.funcs:
            return Fn(name)
        if name in ("vs_sys_work", "vs_sys_w"):
            return self.vs
        if name == "scr_work":
            return self.scr
        if name == "col_work":
            return Scratch()  # palette table (`include/work.h`, `src/s_pl08.c:356`): palette writes do not affect timing
        if name == "Sys":
            return OpaquePtr("Sys")  # `SYSTEM_WORK *Sys` (`include/system.h`): reads are unknown, writes raise Unknown
        if name == "work_rest_cnt":
            # `WORK_MAX - WORK_KEEP` (256 - 10 = 246, `src/hit_work.c:5,44`), decremented per `work_get2` (`:90`). The works the
            # stage and the fight already hold are not counted, so the value is an upper bound of the free works.
            fx = getattr(self, "_fx", None)
            used = 0 if fx is None else fx.live_count()
            return 246 - used
        if name in self.file_defs and name not in self._expanding:
            self._expanding.add(name)
            try:
                return self.ev_text(self.file_defs[name], vars_, fn)
            finally:
                self._expanding.discard(name)
        defs = engine_defs()
        if name in defs and name not in self._expanding:
            self._expanding.add(name)
            try:
                return self.ev_text(defs[name], {}, None)
            finally:
                self._expanding.discard(name)
        if name == "TRUE":
            return 1
        if name == "FALSE" or name == "NULL":
            return 0
        raise Unknown(f"a name the run does not know: {name}")

    def _index(self, base: Value, i: Value, vars_: Dict[str, Value], fn: Optional[CFunc]) -> Value:
        if isinstance(base, Scratch):
            return base  # an element of a local array the run does not track (`VEC3 pos[2]`): read None, written to nothing
        if not isinstance(i, int):
            raise Unknown("a table index the run does not hold")
        if not isinstance(base, Tbl):
            raise Unknown("an index into something that is not a table")
        if not 0 <= i < len(base.rows):
            raise Unknown("a table index out of range")
        item = base.rows[i]
        if base.kind == "fn":
            return Fn(str(item))
        if isinstance(item, list):
            return Tbl("int", tuple(item))
        return self.ev_text(str(item), {}, None)

    def _key(self, node, vars_: Dict[str, Value], fn: Optional[CFunc]) -> Tuple[Value, str]:
        """The object and the field name of an lvalue `x->a`, `x->a[i]` (local-work arrays are keyed `a[i]`)."""
        if node[0] == "mem":
            return self.ev(node[1], vars_, fn), node[2]
        if node[0] == "idx":
            obj, name = self._key(node[1], vars_, fn)
            i = self.ev(node[2], vars_, fn)
            if not isinstance(i, int):
                if isinstance(obj, Scratch) and not isinstance(obj, OpaquePtr):
                    return obj, f"{name}[?]"
                raise Unknown("an array index the run does not hold")
            return obj, f"{name}[{i}]"
        raise Unknown("an assignment target the run does not read")

    def _cast(self, words: Tuple, v: Value) -> Value:
        if "*" in words:
            return v
        for w in words:
            if w in _WIDTH:
                return _wrap(v, *_WIDTH[w]) if isinstance(v, int) else None
        if "int" in words or "long" in words:
            return _s32(v) if isinstance(v, int) else None
        if "short" in words:
            return _wrap(v, 16, True) if isinstance(v, int) else None
        if "char" in words:
            return _wrap(v, 8, "unsigned" not in words) if isinstance(v, int) else None
        if "unsigned" in words:
            return v & 0xFFFFFFFF if isinstance(v, int) else None
        return None  # Float and the like

    def ev(self, n, vars_: Dict[str, Value], fn: Optional[CFunc]) -> Value:
        k = n[0]
        if k == "num":
            return n[1]
        if k in ("flt", "str"):
            return None
        if k == "id":
            return self._lookup(n[1], vars_, fn)
        if k == "mem":
            return self.read(self.ev(n[1], vars_, fn), n[2])
        if k == "idx":
            inner = n[1]
            while inner[0] == "idx":
                inner = inner[1]
            if inner[0] == "mem":
                # a local-work array member `lw->hp_btn[0]`, or an element of a table the member names
                obj, name = self._key(n, vars_, fn)
                if isinstance(obj, (Local, VsSys, Scratch)):
                    return obj.get(name)
                if isinstance(obj, Work):
                    return self.read(obj, name)
            return self._index(self.ev(n[1], vars_, fn), self.ev(n[2], vars_, fn), vars_, fn)
        if k == "un":
            v = self.ev(n[2], vars_, fn)
            if n[1] == "!" and isinstance(v, (Work, Local, Fn, OpaquePtr)):  # a pointer the run holds is not NULL, as `truth` reads it
                return 0
            if v is None or not isinstance(v, int):
                return None
            return {"!": int(v == 0), "~": _s32(~v), "-": _s32(-v), "+": v}[n[1]]
        if k == "bin":
            return self._bin(n, vars_, fn)
        if k == "tern":
            c = self.ev(n[1], vars_, fn)
            return self.ev(n[2] if self.test(c, "a ?: condition") else n[3], vars_, fn)
        if k == "cast":
            return self._cast(n[1], self.ev(n[2], vars_, fn))
        if k == "comma":
            v = None
            for item in n[1]:
                v = self.ev(item, vars_, fn)
            return v
        if k == "addr":
            inner = n[1]
            if inner[0] == "id" and isinstance(vars_.get(inner[1]), Scratch):
                return vars_[inner[1]]
            # `( PL2E_LOCAL_W * )&pl_w->tlocal[0]` (`src/shl2e_03.c:111`) is the local work, as `pl_w->tlocal` is
            if inner[0] == "idx" and inner[1][0] == "mem" and inner[1][2] == "tlocal" and inner[2] == ("num", 0):
                return self.ev(inner[1], vars_, fn)
            return Scratch()
        if k == "deref":
            v = self.ev(n[1], vars_, fn)
            if isinstance(v, Fn):
                return v
            raise Unknown("a dereference the run does not read")
        if k == "assign":
            return self._assign(n, vars_, fn)
        if k in ("pre", "post"):
            old = self.ev(n[2], vars_, fn)
            new = None if not isinstance(old, int) else old + (1 if n[1] == "++" else -1)
            self._store(n[2], new, vars_, fn)
            return new if k == "pre" else old
        if k == "call":
            return self._call_expr(n, vars_, fn)
        raise Unknown(f"an expression the run does not read ({k})")

    def _bin(self, n, vars_: Dict[str, Value], fn: Optional[CFunc]) -> Value:
        op = n[1]
        if op in ("&&", "||") and self.join_unknown:
            # the main routine: a side the run does not hold is a decision of the path (`test`), so each side is read only on
            # the paths where C evaluates it
            at = self.test(self.ev(n[2], vars_, fn), "left of " + op)
            if op == "&&" and not at:
                return 0
            if op == "||" and at:
                return 1
            return int(self.test(self.ev(n[3], vars_, fn), ("right of " + op)))
        if op in ("&&", "||"):
            try:
                lv = self.ev(n[2], vars_, fn)
            except Unknown:
                # the guarded pass: a pure left side the run cannot read (the opponent's work, `em_w`) is decided by a pure
                # right side as below, such as `em->work_kind == W_PL && !( pl_w->hit_flag & ( HR_GUARD | HR_ARMOR ) )`
                if self.guard is None or not (_pure_expr(n[2]) and _pure_expr(n[3])):
                    raise
                lv = None
            if lv is None and _pure_expr(n[3]):
                rv = self.ev(n[3], vars_, fn)
                if op == "&&" and rv == 0:
                    return 0
                if op == "||" and isinstance(rv, int) and rv != 0:
                    return 1
            a = self.truth(lv, "left of " + op)
            if op == "&&":
                return int(a and self.truth(self.ev(n[3], vars_, fn), "right of &&")) if a else 0
            return 1 if a else int(self.truth(self.ev(n[3], vars_, fn), "right of ||"))
        a = self.ev(n[2], vars_, fn)
        b = self.ev(n[3], vars_, fn)
        if a is GROUND or b is GROUND:
            other = b if a is GROUND else a
            if op in ("==", "!=") and other == STANCE_AIR:
                return int(op == "!=")  # a move that starts on the ground is not in the air
            raise Unknown("pl_stance is stand or crouch on the ground, and the run does not tell which")
        if op in ("==", "!=") and (isinstance(a, (Work, OpaquePtr)) and b == 0 or isinstance(b, (Work, OpaquePtr)) and a == 0):
            return int(op == "!=")  # a work the run holds is not the null pointer
        if op in ("+", "-") and isinstance(a, Scratch) and not isinstance(a, OpaquePtr) and isinstance(b, int):
            return a  # pointer arithmetic on a palette table (`&col_work[pl_w->col_no] + 1`, `src/s_pl08.c:356`)
        if not isinstance(a, int) or not isinstance(b, int):
            return None
        if op == "+":
            return _s32(a + b)
        if op == "-":
            return _s32(a - b)
        if op == "*":
            return _s32(a * b)
        if op in ("/", "%"):
            if b == 0:
                raise Unknown("a division by zero")
            q = abs(a) // abs(b) * (1 if (a < 0) == (b < 0) else -1)
            return _s32(q) if op == "/" else _s32(a - q * b)
        if op == "<<":
            return _s32(a << (b & 31))
        if op == ">>":
            return a >> (b & 31)
        if op == "&":
            return a & b
        if op == "|":
            return a | b
        if op == "^":
            return a ^ b
        return int({"==": a == b, "!=": a != b, "<": a < b, ">": a > b, "<=": a <= b, ">=": a >= b}[op])

    def _store(self, target, v: Value, vars_: Dict[str, Value], fn: Optional[CFunc]) -> None:
        if target[0] == "id":
            if target[1] not in vars_ and target[1] in self.statics:
                self.statics[target[1]] = v  # a file-scope variable (`pl25_local_w`, `src/s_pl25.c:9`, set at `:1419`)
            else:
                vars_[target[1]] = v
            return
        obj, name = self._key(target, vars_, fn)
        self.write(obj, name, v)

    def _assign(self, n, vars_: Dict[str, Value], fn: Optional[CFunc]) -> Value:
        op, lhs, rhs = n[1], n[2], n[3]
        if lhs[0] == "call" and lhs[1][0] == "id" and lhs[1][1] in ("HI_BYTE", "LO_BYTE") and len(lhs[2]) == 1:
            # `HI_BYTE( pl_w->cg_rival ) = 0 ;` (`include/player.h:57-58`, `src/s_pl26.c:2201`): byte write into a 16-bit field
            hi = lhs[1][1] == "HI_BYTE"
            target = lhs[2][0]
            v = self.ev(rhs, vars_, fn)
            if op != "=":
                old_b = self.ev(lhs, vars_, fn)
                v = self._compound(op[:-1], old_b, v)
            cur = self.ev(target, vars_, fn)
            if isinstance(cur, int) and isinstance(v, int):
                nv = ((cur & 0x00FF) | ((v & 0xFF) << 8)) if hi else ((cur & 0xFF00) | (v & 0xFF))
                self._store(target, nv, vars_, fn)
            else:
                self._store(target, None, vars_, fn)
            return _wrap(v, 8, True) if isinstance(v, int) else None
        if lhs[0] == "mem" and lhs[2].startswith(FLOAT_PREFIXES) or (lhs[0] == "mem" and lhs[2] in self.hooks.float_fields):
            self._skippable(rhs)  # a float write: not held in this stage
            if self.join_unknown and self.ev(lhs[1], vars_, fn) is self.fighter:
                self._main_float_writes.add(lhs[2])
            return None
        v = self.ev(rhs, vars_, fn)
        if op != "=":
            old = self.ev(lhs, vars_, fn)
            v = self._compound(op[:-1], old, v)
        if lhs[0] == "id" and isinstance(vars_.get(lhs[1]), Scratch):
            return None
        self._store(lhs, v, vars_, fn)
        return v

    def _compound(self, op: str, a: Value, b: Value) -> Value:
        if not isinstance(a, int) or not isinstance(b, int):
            return None
        return self._bin(("bin", op, ("num", a), ("num", b)), {}, None)

    def _skippable(self, rhs) -> None:
        """The right side of a float write is not evaluated: it must have no effect either."""
        stack = [rhs]
        while stack:
            x = stack.pop()
            if not isinstance(x, tuple):
                continue
            if x[0] in ("assign", "pre", "post"):
                raise Unknown("a float write whose right side changes something")
            if x[0] == "call" and not (x[1][0] == "id" and x[1][1] in ("DOT_X", "DOT_Y", "DOT_Z")):
                raise Unknown("a float write whose right side calls a routine")
            for y in x[1:]:
                if isinstance(y, tuple):
                    stack.append(y)
                elif isinstance(y, list):
                    stack.extend(y)

    # -- calls ------------------------------------------------------------------------------------------------------------

    def _call_expr(self, n, vars_: Dict[str, Value], fn: Optional[CFunc]) -> Value:
        callee, argn = n[1], n[2]
        if callee[0] == "id" and callee[1] not in vars_:
            name = callee[1]
            if name in ("DOT_X", "DOT_Y", "DOT_Z"):
                return None
            if name in ("HI_BYTE", "LO_BYTE") and len(argn) == 1:
                return self._byte_of(name, argn[0], vars_, fn)
            if name in self.hooks.inert and name not in self.hooks.calls:
                for a in argn:
                    self._skippable(a)  # an inert call's arguments are not evaluated: they must change nothing
                return None
            if name in self.hooks.calls:
                args = [self.ev(a, vars_, fn) for a in argn]
                return self.call_named(name, args)
            if _LW_MACRO_RE.match(name):
                w = self.ev(argn[0], vars_, fn)
                if not isinstance(w, Work):
                    raise Unknown("a local work of a pointer the run does not hold")
                return Local(w)
            if name not in self.funcs:
                args = [self.ev(a, vars_, fn) for a in argn]
                return self.call_named(name, args)
        else:
            c = self.ev(callee[1] if callee[0] == "deref" else callee, vars_, fn)
            if not isinstance(c, Fn):
                raise Unknown("a call through a value the run does not hold")
            name = c.name
        return self.call_named(name, [self.ev(a, vars_, fn) for a in argn])

    def _byte_of(self, name: str, arg, vars_: Dict[str, Value], fn: Optional[CFunc]) -> Value:
        """`HI_BYTE( w )` and `LO_BYTE( w )`: `( ( Sint8 * )&( w ) )[1]` and `[0]` (`include/player.h:57-58`), a signed byte of a
        field in the SH-4's little-endian order (byte 0 is the low one). The field must be a work's or the local work's member of
        16 bits or more, whose type the headers give: a byte past a narrower field is another field, which the run does not read."""
        if arg[0] != "mem":
            raise Unknown(f"{name} of a value that is not a field")
        obj, field_name = self._key(arg, vars_, fn)
        if isinstance(obj, Work):
            t = _header_types("pl_work.h").get(field_name)
        elif isinstance(obj, Local):
            t = obj.work.ltypes.get(field_name.split("[")[0])
        else:
            raise Unknown(f"{name} of a field of a pointer the run does not hold")
        if t is None or t[0] < 16:
            raise Unknown(f"{name} of a field the run does not know as 16 bits or more: {field_name}")
        v = self.ev(arg, vars_, fn)
        if not isinstance(v, int):
            return None
        return _wrap((v >> 8) & 255 if name == "HI_BYTE" else v & 255, 8, True)

    def call_named(self, name: str, args: Sequence[Value]) -> Value:
        """`Machine.call`: a routine of the file, an engine call of the hooks, or an inert call."""
        if name in self.hooks.calls:
            w = args[0] if args and isinstance(args[0], Work) else self.fighter
            return self.hooks.calls[name](self, w, args)
        if name in self.hooks.inert:
            return None
        if name in self.funcs:
            if self._pure_inert(name):
                return None
            return self.call(self.fighter, name, args)
        fx = getattr(self, "_fx", None)
        if fx is not None and fx.cur_file is not None and name in fx.cur_file.lw_macros and args and isinstance(args[0], Work):
            return Local(args[0].own)  # type: ignore[attr-defined]
        if _SPAWN_RE.match(name):
            self.spawns.append(Spawn(self.tick, name))
            # the fields the shot writes on any tick read None once it runs, from the next tick (it runs after the fighter's call)
            stem = re.match(r"^((?:shl|pls)[0-9a-f]{2}_[0-9a-f]{2})", name, re.I).group(1).lower()  # type: ignore[union-attr]
            for k, v in _shot_writes(stem, shot_type_of(stem, args)).items():
                self.pending.setdefault(k, []).extend(v)
            # the set routine returns the new work (0 only when the pool is full, `work_get2`, `src/hit_work.c`): a stub the
            # fighter's routine may write to (`ew->sub_type = ..`); a later stage may replace `spawned[-1]` in `on_spawn`
            self.spawned.append(Work(name))
            for h in self.hooks.on_spawn:
                h(self, name, args)
            return self.spawned[-1]
        raise Unknown(f"a call the run does not model: {name}")

    def _pure_inert(self, name: str, _seen: Tuple[str, ...] = ()) -> bool:
        """A routine of the file that assigns nothing, steps nothing and calls only inert routines (the `Hooks.inert` ones or
        routines of this kind): both arms of any test in it do nothing the run tracks, so the run steps over it (a palette
        choice by `pl_color` or by the frame counter)."""
        hit = self._inert_memo.get(name)
        if hit is not None:
            return hit
        if name in _seen:
            return False
        fn = self.funcs.get(name)
        ok = fn is not None
        if ok:
            text = fn.text
            body = text[text.index("{"):] if "{" in text else text
            ok = not _ASSIGN_RE.search(body) and not _STEP_RE.search(body) and "return" not in body
            if ok:
                for callee in _IDENT_CALL_RE.findall(body):
                    if callee in _KEYWORDS or callee in self.hooks.inert:
                        continue
                    if callee in self.funcs and self._pure_inert(callee, _seen + (name,)):
                        continue
                    ok = False
                    break
        self._inert_memo[name] = ok
        return ok

    def call(self, work: Work, name: str, args: Sequence[Value]) -> Value:
        """Run the routine `name` of the file with the arguments it is given (a `Work` for `pl_w`, a `Local` for `lw`)."""
        fn = self.funcs.get(name)
        if fn is None:
            raise Unknown(f"no routine {name}")
        if self.depth >= MAX_DEPTH:
            raise Unknown("calls nested too deep")
        params = ct._params(fn)
        vars_: Dict[str, Value] = {p: (args[i] if i < len(args) else None) for i, p in enumerate(params)}
        try:
            tree = ct._tree(fn)
        except ct.Unsupported as e:
            raise Unknown(f"the routine {name} cannot be read: {e}")
        self.depth += 1
        saved = (self.cur_func, self.cur_line)
        try:
            self.exec_node(tree, vars_, fn)
            return None
        except _Return as r:
            return r.value
        finally:
            self.depth -= 1
            self.cur_func, self.cur_line = saved

    # -- statements ------------------------------------------------------------------------------------------------------

    def exec_node(self, n: ct.Node, vars_: Dict[str, Value], fn: CFunc) -> None:
        self.steps += 1
        if self.steps > MAX_STEPS:
            raise Unknown("too many statements")
        self.cur_func, self.cur_line = fn.name, n.line
        try:
            self._exec(n, vars_, fn)
        except Unknown as e:
            if e.where is None:
                e.where = (fn.name, n.line)
            raise

    def _exec(self, n: ct.Node, vars_: Dict[str, Value], fn: CFunc) -> None:
        k = n.kind
        if k == "block":
            for it in n.items:
                self.exec_node(it, vars_, fn)
        elif k == "expr":
            self._expr_stmt(n.text, vars_, fn)
        elif k == "if":
            v = self.ev_text(n.text, vars_, fn)
            in_effect = getattr(getattr(self, "_fx", None), "cur_file", None) is not None
            if v is None and not self.join_unknown and not in_effect and self._branch_depth < 2:
                self._exec_unknown_if(n, vars_, fn)
                return
            if self.test(v, n.text.strip()[:60]):
                self.exec_node(n.a, vars_, fn)  # type: ignore[arg-type]
            elif n.b is not None:
                self.exec_node(n.b, vars_, fn)
        elif k in ("while", "do", "for"):
            self._loop(n, vars_, fn)
        elif k == "switch":
            self._switch(n, vars_, fn)
        elif k == "break":
            raise _Break()
        elif k == "continue":
            raise _Continue()
        elif k == "return":
            raise _Return(self.ev_text(n.text, vars_, fn) if n.text.strip() else None)
        elif k in ("case", "default", "empty", "label"):
            return
        else:
            raise Unknown(f"a {k} statement")

    def _expr_stmt(self, text: str, vars_: Dict[str, Value], fn: CFunc) -> None:
        text = text.strip()
        if not text or (text.startswith("static") and "{" in text):
            return  # empty, or a table: read by name through `_local_tables`
        m = _DECL_RE.match(text)
        if m and "(" not in text.split("=")[0] and not re.match(r"^\s*(?:static\s+)?\w+\s*\(", text):
            self._declare(text, m, vars_, fn)
            return
        self.ev_text(text, vars_, fn)

    def _declare(self, text: str, m: "re.Match[str]", vars_: Dict[str, Value], fn: CFunc) -> None:
        if re.match(r"^\s*static\b", text) and "{" in text:
            return  # a table: read by name through `_local_tables`
        ty = m.group("type")
        for part in _split_commas(m.group("rest")):
            dm = re.match(r"^[\s*]*([A-Za-z_]\w*)\s*(\[[^\]]*\])?\s*(?:=(.*))?$", part, re.S)
            if not dm:
                raise Unknown(f"a declaration the run does not read: {text[:50]}")
            name, init = dm.group(1), dm.group(3)
            if ty in ("Float", "float", "double") and "*" not in part:
                vars_.setdefault("$float", set()).add(name)  # a float variable or array (stage 4.3b rounds what it is given)
            if ty == "VEC3" and "*" not in part:
                vars_[name] = Scratch()
            elif init is not None and "{" not in init:
                v = self.ev_text(init, vars_, fn)
                if isinstance(v, float) and ty not in ("Float", "float", "double") and "*" not in part:
                    v = int(v)  # C converts a float to an integer by truncation (stage 4.3b's floats)
                vars_[name] = _wrap(v, *_WIDTH[ty]) if isinstance(v, int) and ty in _WIDTH and "*" not in part else v
            else:
                vars_[name] = None

    def _full_snap(self, vars_: Dict[str, Value]):
        f = self.fighter
        fx = getattr(self, "_fx", None)
        return (
            self._snapshot(vars_),
            dict(f.__dict__.get("floats", {})),
            "floats" in f.__dict__,
            list(self.uncounted),
            self.flash_tick,
            self.stop_window,
            list(self.__dict__.get("moved", ())),
            (len(fx.resets), len(fx.reset_attrs), len(fx.hits), fx.contact) if fx is not None else None,
        )

    def _full_restore(self, full, vars_: Dict[str, Value]) -> None:
        snap, flts, had_flts, unc, ft, sw, moved, fx_s = full
        self._restore(snap, vars_)
        if had_flts:
            self.fighter.__dict__["floats"] = dict(flts)
        else:
            self.fighter.__dict__.pop("floats", None)
        self.uncounted = list(unc)
        self.flash_tick = ft
        self.stop_window = sw
        if "moved" in self.__dict__:
            self.__dict__["moved"] = list(moved)
        fx = getattr(self, "_fx", None)
        if fx is not None and fx_s is not None:
            del fx.resets[fx_s[0]:]
            del fx.reset_attrs[fx_s[1]:]
            del fx.hits[fx_s[2]:]
            fx.contact = fx_s[3]

    def _exec_unknown_if(self, n: ct.Node, vars_: Dict[str, Value], fn: CFunc) -> None:
        """An `if` on a value the run does not hold: run both arms from the same state and join them when they leave the same
        animation cursor, states, flash, resets and spawns (a display-only test such as Hayato's `sp_start_set` / `sp_end_set`
        on `lw->hyper_timer`, `src/s_pl12.c:613-639`, or a voice/smoke test on `Sys`, `src/s_pl1b.c:1256`, `src/s_pl07.c:2010`).
        Where either arm exits, fails, spawns a work or diverges in animation or flash, raise Unknown as usual."""
        full0 = self._full_snap(vars_)
        self._branch_depth += 1
        try:
            outs = []
            for arm in (n.a, n.b):
                self._full_restore(full0, vars_)
                try:
                    if arm is not None:
                        self.exec_node(arm, vars_, fn)
                except (Unknown, _MoveEnd, _Break, _Continue, _Return):
                    self._full_restore(full0, vars_)
                    self.truth(None, n.text.strip()[:60])
                outs.append((self._full_snap(vars_), tuple(self.states[full0[0][3]:]), tuple(self.trace[full0[0][5]:])))
        finally:
            self._branch_depth -= 1
        (a, sa, ta), (b, sb, tb) = outs
        # must not spawn a new work (would duplicate live works in `_fx`), and must agree on animation, states, flash, trace, fx and routine_0..3
        if (
            a[0][2] != b[0][2]
            or sa != sb
            or a[0][4] != full0[0][4]
            or b[0][4] != full0[0][4]
            or ta != tb
            or a[3] != b[3]
            or a[4] != b[4]
            or a[5] != b[5]
            or a[7] != b[7]
            or any(a[0][0].get(r) != b[0][0].get(r) for r in ("routine_0", "routine_1", "routine_2", "routine_3"))
        ):
            self._full_restore(full0, vars_)
            self.truth(None, n.text.strip()[:60])
        # join integer fields, locals, statics, vars and floats: keep equal values, set differing ones to None
        f = self.fighter
        self._full_restore(a, vars_)
        for k in set(a[0][0]) | set(b[0][0]):
            va, vb = a[0][0].get(k), b[0][0].get(k)
            f.fields[k] = va if (va is vb or va == vb) else None
        for k in set(a[0][1]) | set(b[0][1]):
            va, vb = a[0][1].get(k), b[0][1].get(k)
            f.local[k] = va if va == vb else None
        for k in set(a[0][7]) | set(b[0][7]):
            va, vb = a[0][7].get(k), b[0][7].get(k)
            self.statics[k] = va if (va is vb or va == vb) else None
        for k in set(a[0][6]) | set(b[0][6]):
            if k == "$float":
                continue
            va, vb = a[0][6].get(k), b[0][6].get(k)
            vars_[k] = va if (va is vb or va == vb) else None
        if a[2] or b[2]:
            flts = {}
            for k in set(a[1]) | set(b[1]):
                va, vb = a[1].get(k), b[1].get(k)
                flts[k] = va if va == vb else None
            f.__dict__["floats"] = flts

    def _snapshot(self, vars_: Dict[str, Value]):
        f = self.fighter
        return (dict(f.fields), dict(f.local), f.cur, len(self.states), len(self.spawns), len(self.trace), dict(vars_), dict(self.statics))

    def _restore(self, snap, vars_: Dict[str, Value]) -> None:
        f = self.fighter
        f.fields.clear()
        f.fields.update(snap[0])
        f.local.clear()
        f.local.update(snap[1])
        f.cur = snap[2]
        self.statics = dict(snap[7])
        del self.states[snap[3]:]
        del self.spawns[snap[4]:]
        del self.spawned[snap[4]:]
        del self.trace[snap[5]:]
        vars_.clear()
        vars_.update(snap[6])

    def _main_paths(self) -> List[tuple]:
        """Every path of one call of the main routine through its tests on values the run does not hold: the routine is run
        once per path from the same state, each test of that kind taking the outcome the path gives it (`test`). Returns the
        state each path leaves (`_snapshot`) and the records it added. The state is the one before the call on return."""
        f = self.fighter
        snap = self._snapshot({})
        outs: List[tuple] = []
        todo: List[List[bool]] = [[]]
        while todo:
            dec = todo.pop()
            self._restore(snap, {})
            self.decisions, self.dpos = dec, 0
            try:
                self.call(f, self.main, [f])  # type: ignore[arg-type]
            except _Fork:
                todo += [dec + [False], dec + [True]]
                if len(outs) + len(todo) > MAX_MAIN_PATHS:
                    self._restore(snap, {})
                    raise Unknown(f"the main routine has more than {MAX_MAIN_PATHS} paths through values the run does not hold")
                continue
            except Unknown:
                self._restore(snap, {})
                raise
            except _MoveEnd:
                taken = self.dpos
                self._restore(snap, {})
                if taken:  # only a path through a value the run does not hold ends the move: the main routine is not known
                    raise Unknown("a branch of the main routine on a value the run does not hold ends the move")
                raise
            out = self._snapshot({})
            outs.append((out, tuple(self.states[snap[3]:]), tuple(self.spawns[snap[4]:]), tuple(self.trace[snap[5]:])))
        self._restore(snap, {})
        return outs

    def run_main(self) -> None:
        """The character's main routine (slot 0), which `pl_move_fight` calls before the move's routine in every frame
        (`src/pl_main.c:255`). It is run exactly, with the button rule of shape 9. A test on a value the run does not hold is
        followed both ways to the end of the routine (`_main_paths`): where every path leaves the animation, the shots and the
        records the same, the run goes on with each field and local-work member every path leaves at one value, and with
        the others not known (the armour flag Sakura's main routine clears, `src/s_pl22.c:431-442`). Where it cannot be run so,
        every field it can write (`main_routine_writes`) reads None from then on, and it is not run again."""
        if self.main is None or self.main_failed is not None:
            return
        f = self.fighter
        self.join_unknown = True
        self._main_float_writes = set()
        try:
            outs = self._main_paths()
            first = outs[0]
            if first[2]:
                raise Unknown("the main routine makes a shot")
            for o in outs[1:]:
                if o[0][2] != first[0][2] or o[1] != first[1] or o[2] != first[2]:
                    raise Unknown("a branch of the main routine on a value the run does not hold steps the animation")
            fields: Dict[str, Optional[int]] = {}
            for k in set().union(*(o[0][0].keys() for o in outs)):
                vals = [o[0][0].get(k) for o in outs]
                fields[k] = vals[0] if all(v is vals[0] or v == vals[0] for v in vals) else None
            local: Dict[str, Optional[int]] = {}
            for k in set().union(*(o[0][1].keys() for o in outs)):
                vals = [o[0][1].get(k) for o in outs]
                local[k] = vals[0] if all(v == vals[0] for v in vals) else None
            statics: Dict[str, Value] = {}  # the file's variables, kept where every path leaves one value
            for k in set().union(*(o[0][7].keys() for o in outs)):
                svals = [o[0][7].get(k) for o in outs]
                statics[k] = svals[0] if all(v is svals[0] or v == svals[0] for v in svals) else None
            f.fields, f.local, f.cur = fields, local, first[0][2]
            f.poisoned |= self._main_float_writes
            self.statics = statics
            self.states.extend(first[1])
            seen_tr = set(self.trace)
            for o in outs:
                for tr in o[3]:
                    if tr not in seen_tr:
                        seen_tr.add(tr)
                        self.trace.append(tr)
        except Unknown as e:
            self.main_failed = e.why
            f.poisoned |= set(self.main_writes)
        except _MoveEnd:
            raise Unknown(f"the main routine {self.main} ends the move")
        finally:
            self.join_unknown = False
            self.decisions, self.dpos = [], 0

    def _loop(self, n: ct.Node, vars_: Dict[str, Value], fn: CFunc) -> None:
        k = n.kind
        init = step = None
        cond = n.text
        if k == "for":
            parts = [p for p in _split_semicolons(n.text)]
            if len(parts) != 3:
                raise Unknown("a for statement the run does not read")
            init, cond, step = parts
            if init.strip():
                self._expr_stmt(init, vars_, fn)
        count = 0
        first = k == "do"
        while True:
            if not first and cond.strip() and not self.test(self.ev_text(cond, vars_, fn), cond.strip()[:60]):
                return
            first = False
            count += 1
            if count > 100000:
                raise Unknown("a loop that does not end")
            try:
                self.exec_node(n.a, vars_, fn)  # type: ignore[arg-type]
            except _Break:
                return
            except _Continue:
                pass
            if k == "do" and not self.test(self.ev_text(cond, vars_, fn), cond.strip()[:60]):
                return
            if step and step.strip():
                self.ev_text(step, vars_, fn)

    def _switch(self, n: ct.Node, vars_: Dict[str, Value], fn: CFunc) -> None:
        v = self.ev_text(n.text, vars_, fn)
        if not isinstance(v, int):
            raise Unknown(f"a switch on a value the run does not hold: {n.text.strip()[:50]}")
        body = n.a
        if body is None or body.kind != "block":
            raise Unknown("a switch without a block")
        items = body.items
        start = None
        for i, it in enumerate(items):
            if it.kind == "case" and self.ev_int(it.text, vars_, fn) == v:
                start = i
                break
        if start is None:
            start = next((i for i, it in enumerate(items) if it.kind == "default"), None)
        if start is None:
            return
        try:
            for it in items[start:]:
                self.exec_node(it, vars_, fn)
        except _Break:
            pass


def _split_semicolons(text: str) -> List[str]:
    out, depth, cur = [], 0, []
    for ch in text:
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        if ch == ";" and depth == 0:
            out.append("".join(cur))
            cur = []
        else:
            cur.append(ch)
    out.append("".join(cur))
    return out


# ---------------------------------------------------------------------------
# The engine calls the core owns (spec 2.5)
# ---------------------------------------------------------------------------


def _int(v: Value, what: str) -> int:
    if not isinstance(v, int):
        raise Unknown(f"an argument the run does not hold: {what}")
    return v


def _c_char_set(m: Machine, w: Work, a: Sequence[Value]) -> Value:
    m.char_set(w, _int(a[1], "group"), _int(a[2], "animation"))
    return None


def _c_char_set2(m: Machine, w: Work, a: Sequence[Value]) -> Value:
    m.char_set(w, _int(a[1], "group"), _int(a[2], "animation") & 255, _int(a[3], "row"))
    return None


def _c_char_move(m: Machine, w: Work, a: Sequence[Value]) -> Value:
    if w is m.fighter and not m.join_unknown:
        m.steppers.append((m.tick, m.cur_func))
    return m.char_move(w)


def _c_end(m: Machine, w: Work, a: Sequence[Value]) -> Value:
    raise _MoveEnd()


def _c_hyper_start(m: Machine, w: Work, a: Sequence[Value]) -> Value:
    """The flash (spec 2.6; `src/pl_sub.c:1381-1440`, `hyper_stop_set` `:1553-1561`)."""
    if w is not m.fighter:
        raise Unknown("a flash of a work that is not the fighter")
    tt = w.fields.get("team_type")
    if tt != 0:
        raise Unknown("a flash with a team_type the run does not hold")
    smf = w.fields.get("stop_move_flag")
    if smf is None:
        raise Unknown("a flash with a stop_move_flag the run does not hold")
    if m.flash_tick is not None:
        raise Unknown("a second flash")
    m.flash_tick = m.tick
    m.uncounted.append(m.tick)
    if smf:
        if m.freeze is None:
            raise Unknown("a flash with stop_move_flag set and no freeze length")
        m.stop_window = (m.tick + 1, m.tick + m.freeze)
    return None


def _c_hit_reset(m: Machine, w: Work, a: Sequence[Value]) -> Value:
    return None


def _c_renda_ck(m: Machine, w: Work, a: Sequence[Value]) -> Value:
    """`lever_gacha_ck`, `sw_renda_ck`, `lever_sw_renda_ck` (`src/pl_com.c:1477-1501`): return 0 when `team_no` is non-zero
    (`:1479`, `:1488`, `:1497`), otherwise for a human fighter (`cpu_flag` 0) test `pl_now_lvbt` and return 0 at `:1482`,
    `:1491`, `:1500` when nothing is newly pressed. `pl_now_lvbt` is the press edge (`new & ~last`, `src/pl_sub.c:767`), so the
    command's press sets it on tick 1 only: on ticks 2 and 3 the harness still holds the button (`training_measure.c:652`),
    and the edge reads 0. A read gives 0 from tick 2 on when the job presses nothing after the command (`not m.presses`)."""
    if w is not m.fighter:
        raise Unknown("a press check of a work that is not the fighter")
    if w.fields.get("team_no"):
        return 0
    if "cpu_flag" in w.poisoned or w.fields.get("cpu_flag") != 0:
        raise Unknown("a press check with a cpu_flag the run does not hold at 0")
    if m.presses:
        raise Unknown("a press check while the job's input presses buttons during the move")
    if m.tick <= 1:
        raise Unknown("a press check on tick 1, while the command input is pressed")
    m.trace.append((m.tick, m.cur_func, m.cur_line, "pl_now_lvbt"))
    return 0


def _c_sp_catch_ck(m: Machine, w: Work, a: Sequence[Value]) -> Value:
    """`pl_sp_catch_ck` (`src/pl_act.c:777-794`): returns 0 at `:781` when `!(pl_w->hit_flag & HR_HIT)` (`0x80`), and with
    HR_GUARD set (the guarded pass) at `:782` or `:783`, whatever `em_w` holds. Otherwise the check reads `em_w` and the
    opponent's state, which the run does not hold."""
    hf = m.read(w, "hit_flag")
    if isinstance(hf, int) and (not (hf & 0x80) or hf & 0x01):
        return 0
    raise Unknown("pl_sp_catch_ck with hit_flag set or unknown")


_cancel_cache: Dict[str, frozenset] = {}


def custom_sp_types() -> frozenset:
    """The `pl_type`s that have a row with bit 0x02 (special cancel) in the tool-owned `cancel_rules[]` of `src/pl_com.c:338-344`
    (`c_data.parse_cancel_rules`), read once."""
    if "sp" not in _cancel_cache:
        from . import c_data

        _cancel_cache["sp"] = frozenset(r.pl_type for r in c_data.parse_cancel_rules(REPO_ROOT) if r.flags & 0x02)
    return _cancel_cache["sp"]


def _c_sp_ok_ck(m: Machine, w: Work, a: Sequence[Value]) -> Value:
    """`sp_ok_ck` (`src/pl_com.c:1364-1367`, `sp_ok_common_ck` at `:1338-1361`): returns 0 in `N_SUPER` (29,
    `sp_ng_act_tbl[29] == 1` at `:1328,1359`), and in `N_SPECIAL` (21) when `!(hit_flag & HR_HIT)` (`:1350-1351`). That second
    answer holds only when the custom special-cancel branch (`:1348`, `custom_sp && (hit_flag || cancel_timer > 0)`) is not
    taken. `custom_sp` comes from `cancel_rule_flags` (`:340`, `:346-363`) over the tool-owned table, so the run raises Unknown
    when `cancel_rules[]` holds a row with bit 0x02 for the fighter's `pl_type` (or the run does not hold `pl_type`) and
    `hit_flag` is not 0 or `cancel_timer` is above 0 (or either is not held). `act_st_set` leaves `cancel_timer` at 0xff (-1) on
    entering `N_SPECIAL` (`src/pl_act.c:1227`), the value the run takes when the move does not write it. Without such a row the
    branch is never taken, and `cancel_timer` does not change the answer. Otherwise raises Unknown."""
    act = m.read(w, "act_st")
    if act == 29:
        return 0
    if act == 21:
        hf = m.read(w, "hit_flag")
        pl_type = w.fields.get("pl_type")
        if not isinstance(pl_type, int) or pl_type in custom_sp_types():
            timer = w.fields.get("cancel_timer", -1) if "cancel_timer" not in w.poisoned else None
            if not isinstance(hf, int) or hf or not isinstance(timer, int) or timer > 0:
                raise Unknown("sp_ok_ck in N_SPECIAL where the custom special-cancel branch may be taken")
        if isinstance(hf, int) and not (hf & 0x80):
            return 0
        # with the custom branch not taken, `:1350-1351` returns 0 unless the fighter is Akuma (`include/fighter.h`): a hit or
        # a guarded hit of any other fighter's special answers 0
        if isinstance(pl_type, int) and pl_type != _pl_akuma():
            return 0
    raise Unknown("sp_ok_ck outside N_SUPER / non-hit N_SPECIAL")


_akuma: List[int] = []


def _pl_akuma() -> int:
    """`PL_AKUMA` of `include/fighter.h`, the one fighter `sp_ok_common_ck` lets cancel a special on a hit (`src/pl_com.c:1350`)."""
    if not _akuma:
        text = ct.strip_comments((REPO_ROOT / "include" / "fighter.h").read_text(encoding="utf-8", errors="replace"))
        _akuma.append(int(file_defines(text)["PL_AKUMA"], 0))
    return _akuma[0]


def install_core(h: Hooks) -> None:
    for name in ("pl_char_set",):
        h.calls[name] = _c_char_set
    h.calls["pl_char_set2"] = _c_char_set2
    h.calls["pl_char_move"] = _c_char_move
    h.calls["pl_char_move2"] = _c_char_move
    for name in ("pl_stand_ret", "pl_jump_ret", "pl_jump_ret2", "pl_sjump_ret", "pl_stop_stand_ret"):
        h.calls[name] = _c_end
    h.calls["pl_hyper_start"] = _c_hyper_start
    h.calls["pl_air_set"] = _c_air_set
    h.calls["pl_sp_catch_ck"] = _c_sp_catch_ck
    h.calls["sp_ok_ck"] = _c_sp_ok_ck
    for name in ("sw_renda_ck", "lever_gacha_ck", "lever_sw_renda_ck"):
        h.calls[name] = _c_renda_ck


def _c_air_set(m: Machine, w: Work, a: Sequence[Value]) -> Value:
    """`src/pl_act.c:1199-1209`: the fighter is in the air; the jump counters it also clears are not read by the run."""
    w.fields["pl_stance"] = 2
    return None


install_core(HOOKS)


# ---------------------------------------------------------------------------
# The run
# ---------------------------------------------------------------------------


def routine_run(
    funcs: Mapping[str, CFunc],
    tables: Mapping[str, CTable],
    consts: Mapping[str, int],
    data: PlDatCharData,
    entry: str,
    level: Optional[int],
    limit: int = 600,
    *,
    freeze: Optional[int] = None,
    int_tables: Optional[Mapping[str, list]] = None,
    airborne: Optional[bool] = None,
    facing: Optional[int] = None,
    main: Optional[str] = None,
    sp_type: Optional[int] = None,
    presses: bool = False,
    act_st: Optional[int] = None,
    file_defs: Optional[Mapping[str, str]] = None,
    routine_2: Optional[int] = None,
    guard: Optional[Tuple[int, int]] = None,
) -> Optional[RoutineRun]:
    """Call the move's dispatcher `entry` once per tick until a call ends the move; None where the run cannot tell.

    `guard` is `(T, S)`: the guarded pass of the block column (`_guard_hit`). The move's attack is guarded on tick T and the
    hit stop is S ticks long; the run's tick T + 1 is the game's first tick after the stop. None is the whiff pass.

    `freeze` is the super freeze length (needed only for a flash called with `stop_move_flag` set); `int_tables` are the
    file's integer tables (`move_catalog._Src.int_tables`: `charge_time[]`); `airborne` says the move starts in the air
    (`pl_stance`); `facing` is `pl_dir` and `disp_dir` at the start: 1 faces right, which the game gives P1 at the start of a
    round (`src/pl_main.c:208`) and keeps while P2 is to its right (`pl_dir_set`, `src/pl_act.c:570-579`), so 1 for P1 on the
    left of P2 (`training_check.c:102-117`); None where the side is not known. `main` is the character's main routine
    (`plXX_main`, slot 0), run before the move's routine in each tick as `pl_move_fight` does (`src/pl_main.c:255`,
    `Machine.run_main`); None leaves it out. `sp_type` is the move's `pl_sp_type` (None: not known). `presses` says the job's input
    presses a button after the token that starts the move (`gen_movelists.presses_in_move`): a button read then gives None.
    `act_st` is the state the move runs in (`gen_movelists.move_act_st`; None: not known). `file_defs` are the object-like
    macros of the character's file (`file_defines`). Spec 1.1: `handoff/mm/spec-4.3.md`."""
    if entry not in funcs:
        ct.unknown_log.append((entry, "run: the entry is not a routine of the file"))
        return None
    m = Machine(funcs, tables, consts, data, level, freeze, HOOKS, int_tables, airborne, facing, main, sp_type, presses, act_st, file_defs, routine_2)
    m.entry = entry
    m.guard = guard
    try:
        for h in HOOKS.on_start:
            h(m)
        total = _run_ticks(m, entry, limit)
    except Unknown as e:
        where = f"{e.where[0]}:{e.where[1]}" if e.where else entry
        ct.unknown_log.append((entry, f"run: {where}: {e.why}"))
        return None
    ticks = tuple(m.ticks[:total])
    res = RoutineRun(
        total=total,
        states=tuple(m.states),
        ticks=ticks,
        box_ticks=tuple((t.tick, t.box_no) for t in ticks),
        uncounted=tuple(m.uncounted),
        spawns=tuple(m.spawns),
        trace=tuple(m.trace),
        steppers=tuple(m.steppers),
        hit_reads=tuple(m.hit_reads),
    )
    for h in HOOKS.result:
        res = replace(res, **h(m))
    return res


def _run_ticks(m: Machine, entry: str, limit: int) -> int:
    fighter = m.fighter
    nparams = len(ct._params(m.funcs[entry]))
    for t in range(1, limit + 1):
        m.tick = t
        if m.flash_tick is not None and m.stop_window[0] <= t <= m.stop_window[1]:
            m.uncounted.append(t)
        fighter.poisoned |= set(m.pending)
        args: List[Value] = [fighter] + ([Local(fighter)] if nparams > 1 else [])
        try:
            m.run_main()
            # `pl_move_fight` calls the move only outside a hit stop (`src/pl_main.c:259-267`, after the main routine at :255): the
            # run calls it in every tick, so a hit stop it does not hold at 0 is a tick it cannot count
            if "hit_stop" in fighter.poisoned or fighter.fields.get("hit_stop") != 0:
                raise Unknown("a hit stop the run does not hold at 0")
            m.call(fighter, entry, args)
        except _MoveEnd:
            if m.flash_tick is not None and m.stop_window[1] >= t:
                raise Unknown("the move ends inside the freeze")
            return t - 1
        if fighter.cur < 0:
            raise Unknown("the move sets no animation")
        row = m.data.rows[fighter.cur]
        m.ticks.append(
            RunTick(t, fighter.fields.get("char_no.b.grp") or 0, fighter.fields.get("char_no.b.no") or 0, fighter.cur, row.box)
        )
        for h in m.hooks.after_fighter:
            h(m, t)
        if m.guard is not None:
            if t == m.guard[0]:
                _guard_hit(m)
            elif t > m.guard[0] and fighter.fields.get("hit_flag") != HIT_GUARDED:
                # a re-arm (`HIT_RESET`, `include/pl_def.h:22-26`) or a write of the routine: a later box may or may not
                # touch the guard again, so the field is one the run does not hold from here on
                fighter.poisoned.add("hit_flag")
        if m.flash_tick == t and m.stop_window[1] < t and not m._freeze_stepped and fighter.fields.get("cg_prm", 0) < 0:  # type: ignore[operator]
            if m.freeze is None:
                raise Unknown("a flash on a row with cg_prm < 0 and no freeze length")
            for _ in range(m.freeze):
                m.frame_jump(fighter)
    raise Unknown(f"the move does not end in {limit} ticks")


# `hit_flag` after a guarded hit on a fighter: `hit_ck0` sets HR_HIT (`src/hit.c:146`, kind 0 for a player) and `guard_set`
# adds HR_GUARD (`src/pl_dmg.c:561`); the field is a Sint8 (`include/pl_work.h:146`), so 0x81 reads -127 (`include/pl_work.h:544`,
# `:548`)
HIT_GUARDED = _wrap(0x80 | 0x01, 8, True)


def _guard_hit(m: Machine) -> None:
    """The hit of the guarded pass, after the move's call of the hit tick: the hit check runs after the move routines in the
    same frame (`src/s_play.c:347-348`). The S ticks of the hit stop follow. In each the main routine runs with `hit_stop`
    above 0 (`src/pl_main.c:255`) and the move's routine does not (`src/pl_main.c:259-266`), so the run's next tick is the
    first after the stop. The animation is not stepped in the stop: the gain of the stop is the caller's (`stop_gain_rule`)."""
    f = m.fighter
    f.fields["hit_flag"] = HIT_GUARDED
    f.poisoned.discard("hit_flag")
    for left in range(m.guard[1], 0, -1):  # type: ignore[index]
        f.fields["hit_stop"] = left
        m.run_main()
    f.fields["hit_stop"] = 0


# ---------------------------------------------------------------------------
# From the run to the timing columns (spec 1.5)
# ---------------------------------------------------------------------------

_IDENT_CALL_RE = re.compile(r"\b([A-Za-z_]\w*)\s*\(")
_ASSIGN_RE = re.compile(r"(?<![=!<>])=(?!=)")
_STEP_RE = re.compile(r"\+\+|--")
_KEYWORDS = frozenset({"if", "else", "while", "for", "switch", "sizeof", "do"})


def _reach(funcs: Mapping[str, CFunc], name: str, memo: Dict[str, frozenset]) -> frozenset:
    """The routines a routine can run: itself, what it calls by name and every entry of the jump tables it indexes, all
    of them followed in turn."""
    if name in memo:
        return memo[name]
    out: Set[str] = set()
    todo = [name]
    while todo:
        n = todo.pop()
        if n in out or n not in funcs:
            continue
        out.add(n)
        fn = funcs[n]
        todo.extend(m for m in _IDENT_CALL_RE.findall(fn.text) if m in funcs)
        try:
            tabs = ct._local_tables(fn)
        except Exception:  # a routine the table reader cannot parse adds no entries
            tabs = {}
        for entries in tabs.values():
            todo.extend(e for e in entries if e in funcs)
    memo[name] = frozenset(out)
    return memo[name]


def entry_covering(funcs: Mapping[str, CFunc], groups: Sequence[Sequence[str]]) -> Optional[str]:
    """The innermost routine that indexes a jump table and reaches at least one setter of every group in `groups`; None where
    two are equally near or none reaches them all."""
    best: List[Tuple[int, str]] = []
    for name, fn in funcs.items():
        try:
            if not ct._local_tables(fn):
                continue
        except Exception:
            continue
        reach = reach_of(funcs, name)
        if all(any(s in reach for s in grp) for grp in groups):
            best.append((len(reach), name))
    best.sort()
    if not best or (len(best) > 1 and best[0][0] == best[1][0]):
        return None
    return best[0][1]


def reach_of(funcs: Mapping[str, CFunc], name: str) -> frozenset:
    """`_reach` with no shared memo: the routines `name` can run."""
    return _reach(funcs, name, {})


def entry_for(funcs: Mapping[str, CFunc], setters: Sequence[str]) -> Optional[str]:
    """The move's dispatcher (spec 1.3): the innermost routine that indexes a jump table and can reach one of `setters`
    (the routines that set the move's first state). It starts at `routine_2 = routine_3 = 0`, as `act_special` leaves a new
    move (`src/pl_main.c:1168-1172`), so the innermost one is the one the move's init enters when the setter is in its own
    stage chain (an air start enters `charge_air`, a ground start `charge_ground`, `s_pl0d.c:1213-1228`). With no routine
    that indexes a table, a single setter is the entry. None where two dispatchers are equally near, or none is found."""
    memo: Dict[str, frozenset] = {}
    best: List[Tuple[int, str]] = []
    for name, fn in funcs.items():
        try:
            if not ct._local_tables(fn):
                continue
        except Exception:
            continue
        reach = _reach(funcs, name, memo)
        if any(s in reach for s in setters):
            best.append((len(reach), name))
    if best:
        best.sort()
        if len(best) > 1 and best[0][0] == best[1][0]:
            return None
        return best[0][1]
    return setters[0] if len(setters) == 1 and setters[0] in funcs else None


def timing_from_run(run: RoutineRun, data: PlDatCharData, base):
    """The `TimingResult` of a move from its run (spec 1.5), built on `base` (what `compute_move_timing` gave: it keeps the
    fields the run does not know). None where the run cannot give the move's attack: `base` is not an attack, or a shot
    move whose shot the run did not see.

    A tick is counted as `t - u(t)`, `u(t)` the uncounted ticks (the flash call) before it. The startup is the counted number of
    the first tick the row on screen is an attack; for a shot move (no fighter box) it is the spawn tick plus the shot's own
    startup less 1 (`base.eff_start`), or `run.shot_box_tick` where stage 4.3c gave it."""
    from .frame_data import frame_is_active

    if not base.is_attack:
        return None
    unc = sorted(run.uncounted)
    skip = set(unc)

    def counted(t: int) -> int:
        return t - sum(1 for x in unc if x < t)

    total = run.total - len(unc)
    act = [t.tick for t in run.ticks if t.tick not in skip and frame_is_active(data.rows[t.row], data.frame_boxes, False)]
    if act:
        cn = [counted(t) for t in act]
        runs, run_start = 1, cn[0]
        for a, b in zip(cn, cn[1:]):
            if b != a + 1:
                runs, run_start = runs + 1, b
        start, last = cn[0], cn[-1]
        return replace(
            base, startup=start, active=last - start + 1, active_hits=len(cn), active_gaps=last - start + 1 - len(cn),
            recovery=total - last, total=total, last_active_end=last, hit_tick=run_start, run_count=runs,
            hold_before_active=False, hold_after_active=False, has_hold=False, projectile=False,
        )
    if not base.projectile:
        return None
    if run.shot_box_tick is not None:
        st = counted(run.shot_box_tick)
    elif run.shot_box_pending:
        return None
    else:
        shots = [s for s in run.spawns if s.func.startswith("shl")]
        if not shots or base.eff_start < 1:
            return None
        st = counted(shots[0].tick) + base.eff_start - 1
    return replace(
        base, startup=st, active=0, active_hits=0, active_gaps=0, recovery=max(0, total - st), total=max(total, st),
        last_active_end=st, hit_tick=st, run_count=1, hold_before_active=False, hold_after_active=False, has_hold=False,
    )


def busy_from_run(run: RoutineRun, freeze: int) -> int:
    """The ticks the fighter is busy in a move with no hitbox (spec 1.5): the harness counts every frame it cannot act in,
    the freeze frames included. A flash without `stop_move_flag` has its freeze frames outside the run's ticks (the routine is
    not called in them), so they are added; with it (more than one uncounted tick) the calls through the freeze are ticks."""
    return run.total + (freeze if len(run.uncounted) == 1 else 0)


# The two stage modules add their hooks once, in this order (spec 7.1). They are imported last because they name `Hooks`.
from . import routine_run_float  # noqa: E402
from . import routine_run_effects  # noqa: E402

routine_run_float.install(HOOKS)
routine_run_effects.install(HOOKS)
