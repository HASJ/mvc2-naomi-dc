"""Stage 4.3c of the routine run: the walk of the work lists, the effects a move spawns and the shot's box tick
(`routine_run.Hooks.after_fighter`, `on_spawn`, `result`). The core imports this module and calls `install` once, after
the float stage. Spec: `handoff/mm/spec-4.3.md` Part 2.7, Part 3 shape 13 and Part 7.4.

How an effect runs (spec 2.7):

- A `shlXX_YY_set` or `plsXX_YY_set` call of the fighter's routine runs that routine of `src/shlXX_YY.c` on the same
  executor (`on_spawn`). Its `work_get( base, list, mode )` makes an `EffectWork`: every field 0 (`work_get2` clears the
  work, `src/hit_work.c:83`), linked into its list as `work_set_top` / `_end` / `_behind` / `_before` link it
  (`src/hit_work.c:98-155`).
- After the fighter's call of each tick the lists are walked as `all_work_move` walks them (`src/all_move.c:15-31`):
  `W_PLS`, `W_PLS_ST`, `W_SHL`, `W_SHL_ST`, or only the two `_ST` lists in a frame of `game_stop`. A walk calls each work's
  `work_func` and reads `behind_w` after the call (`work_list_move`, `src/hit_work.c:60-70`), so a work the fighter made runs
  its first pass in the same tick, one a work makes behind itself in the same walk, one it makes at the top in the next tick.
  `game_stop` is set from the flash call on (`hyper_stop_set` writes it in the fighter's pass, `src/pl_sub.c:1553-1561`),
  so in the flash frame only the `_ST` lists run; the 45 frames of the freeze that follow a flash without `stop_move_flag`
  are no ticks of the fighter's routine, and the `_ST` lists are walked once for each of them.
- A flag an effect sets is read by the fighter in the next tick, since the fighter runs first: no rule, the order does it.
- The effect's own fields are its own `Work`; `master_w` and `work_func` hold the master and the routine. The effect's
  writes to the master's fields and to its local work are made by the run itself, so the core's "a shot writes it, read
  None" (`foreign_lw_writes`, `shot_master_writes`) is lifted for the files whose works the run follows, and comes back the
  tick after one of them stops being exact.

What an effect cannot tell gives up that effect, not the fighter's run: the effect is dropped from the walk with its reason
in `code_timing.unknown_log`, the fields its file writes read None from the next tick (as in stage 4.3a), and the shot's box
tick is None unless the box was seen before. A fighter that reads such a field then gives None for the row.

Fields an effect reads that the hit check writes (`ENGINE_FIELDS`):

- `hit_box_no` of an effect is set only when an attack box of the other side touches the effect's body box
  (`src/hit.c:57-70,170,257`; the attacker needs `atck_flag`, `:59`) and is cleared by `hit_work_set` (`:279`). The dummy of
  the measured job makes no attack (`ports/port/training/training_dummy.h`: guard, push block and tech settings only), so it
  reads 0, and the read is recorded in the run's trace.
- `hit_flag` of an effect is 0 from `work_get2`'s clear and from `HIT_RESET` (`include/pl_def.h:22-26`) until the end of a
  frame in which it was in the hit list (`hit_work_set`) with `atck_flag` and an attack box and no `game_stop` (`hit_ck0`
  runs after the walk, `src/s_play.c:347-348`, `src/hit.c:33-41`): until then it reads 0, after it None (whether the shot
  reached P2 is the situation's).
- `catch_flag`, `wall_flag`, `target_w`: None.

The shot's box tick (`RoutineRun.shot_box_tick`) is the first tick after whose walk a work of the lists has `atck_flag` and an
attack box on its row: the harness's test (`src/dc/training_api.c:516-545`, `proj_atck`). It is None where a work that can
attack (its file writes `atck_flag`) was not followed exactly up to that tick, or where the box would first show in a frame
of the freeze.
"""

from __future__ import annotations

import re
from contextlib import contextmanager
from dataclasses import dataclass, field
from pathlib import Path
from typing import TYPE_CHECKING, Dict, List, Mapping, Optional, Sequence, Set, Tuple

from . import code_timing as ct
from .csrc import parse_int_tables

if TYPE_CHECKING:
    from .routine_run import Hooks, Machine, Work

REPO_ROOT = Path(__file__).resolve().parents[2]

W_SHL, W_SHL_ST, W_PLS, W_PLS_ST = 1, 2, 3, 4  # include/hit_work.h:15-18
WALK_FREE = (W_PLS, W_PLS_ST, W_SHL, W_SHL_ST)  # src/all_move.c:21-24
WALK_STOP = (W_PLS_ST, W_SHL_ST)  # src/all_move.c:28-29
ST_LISTS = frozenset({W_SHL_ST, W_PLS_ST})
LIST_TOP, LIST_END, LIST_BEHIND, LIST_BEFORE = 0, 1, 2, 3  # include/hit_work.h:29-32
BOX_MASK = 0x1FFF  # src/hit.c:78 (`mask = 0x1fff`)
CHAR_PART_SPAN = (0xDC, 0x19C)  # CHAR_PART: tile_top (0dc) to cpu_ex_adrs, before atck_flag (19c); include/pl_work.h:636-641

_STEM_RE = re.compile(r"^((?:shl|pls)[0-9a-f]{2}_[0-9a-f]{2})", re.I)
_LW_MACRO_RE = re.compile(
    r"^\s*#\s*define\s+((?:SHL|PLS)[0-9A-F]{2}_[0-9A-F]{2}_LW)\s*\(\s*\w+\s*\)\s*"
    r"\(\s*\([^)]*\*\s*\)\s*&\s*\(?\s*\w+\s*\)?\s*->\s*(?:obj_flag|obj_mtx)\b",
    re.M,
)
_OFFSET_RE = re.compile(r"^\s*(?:struct\s+)?[A-Za-z_]\w*\s*\**\s*\(?\**\s*(\w+)[^;]*;\s*/\*\s*([0-9a-f]{3})\b", re.M)
_ATCK_FLAG_WRITE_RE = re.compile(r"->\s*atck_flag\s*(?:[|]?=)(?!=)\s*(?!0\s*;)")


# ---------------------------------------------------------------------------
# The effect's work
# ---------------------------------------------------------------------------

_offsets_cache: Dict[str, int] = {}


def _offsets() -> Dict[str, int]:
    """PLAYER_WORK member -> its offset, from the `/* 130: ... */` comments of `include/pl_work.h`."""
    if not _offsets_cache:
        try:
            text = (REPO_ROOT / "include" / "pl_work.h").read_text(encoding="utf-8", errors="replace")
        except OSError:
            return _offsets_cache
        start = text.find("typedef struct PLAYER_WORK")
        for m in _OFFSET_RE.finditer(text, max(0, start)):
            _offsets_cache.setdefault(m.group(1), int(m.group(2), 16))
    return _offsets_cache


class _Zero(dict):
    """The fields of a work `work_get2` cleared: a field never written reads 0 (`memset( w, 0, WORK_SIZE )`, `src/hit_work.c:83`)."""

    def get(self, k, d=None):  # type: ignore[override]
        return super().get(k, 0)


def _rr():
    from . import routine_run

    return routine_run


class EffectWork:  # the base class is set in `install` (`routine_run.Work`), which this module cannot import at its top
    pass


def _make_effect_work_class():
    rr = _rr()

    class _EffectWork(rr.Work):
        """A work of a list (a shot or an effect): its fields start at 0, it holds pointers (`master_w`) and its `work_func`,
        and it sits in one of the four lists."""

        def __init__(self, name: str, stem: str, kind: int):
            super().__init__(name)
            self.fields = _Zero()
            self.fields["work_kind"] = kind
            self.stem = stem  # the file whose routines it runs
            self.kind = kind
            self.before: Optional["_EffectWork"] = None
            self.behind: Optional["_EffectWork"] = None
            self.linked = True
            self.hit_zero = True  # hit_flag is known to be 0 (see the module docstring)
            self.in_hit_list = False
            self.own = rr.Work(name + ".work")  # EF_WK( ew )->work, the work's own data over obj_flag (include/effect.h:13-16)

        def set(self, name: str, v) -> None:
            if isinstance(v, (rr.Work, rr.Fn, rr.Local)):
                self.fields[name] = v
                return
            super().set(name, v)
            if v is None:
                self.fields[name] = None

        def engine_read(self, m, name: str):
            if name == "hit_box_no":
                m.trace.append((m.tick, m.cur_func, m.cur_line, "hit_box_no"))
                return 0
            if name == "hit_flag" and self.hit_zero:
                return 0
            return None

    class _EfWkC(rr.Scratch):
        """`EF_WK( ew )`: the member `work` is the work's own data, which an effect casts to its local struct."""

        def __init__(self, w):
            self.w = w

        def get(self, name: str):
            return rr.Local(self.w.own) if name == "work" else None

        def set(self, name: str, v) -> None:
            raise rr.Unknown("a write to EF_WK( w ) itself")

    return _EffectWork, _EfWkC


_EfWk = None  # set in `install`


# ---------------------------------------------------------------------------
# One file of works
# ---------------------------------------------------------------------------


@dataclass
class _File:
    stem: str
    funcs: Mapping[str, object]
    statics: Dict[str, object]
    ltypes: Dict[str, Tuple[int, bool]]
    attacks: bool  # it writes a non-zero atck_flag: its works can show a projectile box
    defines: Dict[str, int]  # include/hit_work.h and the file's own `#define`s
    anchored: bool  # its works stand at their master's x plus a fixed offset (`scr_in_x_ck`)
    int_tables: Dict[str, list] = field(default_factory=dict)  # file-scope integer tables (`shl13_00_time[]`, `src/shl13_00.c:24`)
    lw_macros: frozenset = frozenset()  # `SHLxx_yy_LW(w)` / `PLSxx_yy_LW(w)` macros aliasing `obj_flag` / `obj_mtx` to `w.own`


_files: Dict[str, Optional[_File]] = {}
_MEMBER_RE = re.compile(r"^\s*(Uint8|Sint8|Uint16|Sint16|Uint32|Sint32)\s+(\w+)\s*(?:\[[^\]]*\])?\s*;", re.M)
_WIDTH = {"Uint8": (8, False), "Sint8": (8, True), "Uint16": (16, False), "Sint16": (16, True), "Uint32": (32, False), "Sint32": (32, True)}


def _file(stem: str) -> Optional[_File]:
    if stem not in _files:
        rr = _rr()
        loaded = rr._shot_src(stem)
        if loaded is None:
            _files[stem] = None
        else:
            text = ct.strip_comments((REPO_ROOT / "src" / f"{stem}.c").read_text(encoding="utf-8", errors="replace"))
            ltypes = {m.group(2): _WIDTH[m.group(1)] for m in _MEMBER_RE.finditer(text)}
            defines = dict(_hit_work_defines())
            defines.update(ct.parse_defines(text))
            lw_macros = set(_LW_MACRO_RE.findall(text))
            hdr = REPO_ROOT / "include" / f"pl{stem[3:5]}_def.h"
            if hdr.is_file():
                htext = ct.strip_comments(hdr.read_text(encoding="utf-8", errors="replace"))
                lw_macros |= set(_LW_MACRO_RE.findall(htext))
            _files[stem] = _File(
                stem, loaded[0], dict.fromkeys(rr.file_statics(stem)), ltypes, bool(_ATCK_FLAG_WRITE_RE.search(text)), defines,
                anchored(text), parse_int_tables(text), frozenset(lw_macros),
            )
    return _files[stem]


_hw_defs: Dict[str, int] = {}


def _hit_work_defines() -> Dict[str, int]:
    """The list and mode numbers `work_get` is called with (`include/hit_work.h`)."""
    if not _hw_defs:
        try:
            _hw_defs.update(ct.parse_defines(ct.strip_comments((REPO_ROOT / "include" / "hit_work.h").read_text(encoding="utf-8", errors="replace"))))
        except OSError:
            pass
    return _hw_defs


_POS_X_WRITE_RE = re.compile(r"(\w+)\s*->\s*pos\.x\s*([-+*/]?=)(?!=)\s*([^;]*);")
_ANCHOR_RE = re.compile(r"^\w+\s*->\s*master_w\s*->\s*pos\.x$")
_OFFSET_X_RE = re.compile(r"^DOT_X\s*\(\s*(\d+(?:\.\d*)?)f?\s*\)$")
MAX_ANCHOR_OFFSET = 128.0  # dots: the margin scr_in_x_ck gives both sides together, DOT_X( 128.0f ) (src/o_sub1.c:129)


def anchored(text: str) -> bool:
    """Whether a file's works stand at their master's x plus a fixed offset: every write of `pos.x` is `w->pos.x =
    w->master_w->pos.x` or `w->pos.x += / -= DOT_X( c )` with c at most `MAX_ANCHOR_OFFSET`, and nothing else moves them
    (no speed, no write of the whole position, no pointer to it handed on). The master faces P2 and both stand on the screen
    in every pass of the harness, so such a work is on the screen across: `scr_in_x_ck` passes a work up to DOT_X( 64 ) and
    its own width past either edge (`src/o_sub1.c:121-133`)."""
    if re.search(r"\bspd\s*\.\s*x\b|->\s*pos\s*=(?!=)|&\s*\w+\s*->\s*pos\b|\bpos\s*\.\s*x\s*(?:\+\+|--)", text):
        return False
    writes = _POS_X_WRITE_RE.findall(text)
    if not writes:
        return False
    for _, op, rhs in writes:
        rhs = rhs.strip()
        if op == "=":
            if not _ANCHOR_RE.match(rhs):
                return False
        elif op in ("+=", "-="):
            m = _OFFSET_X_RE.match(rhs)
            if not m or float(m.group(1)) > MAX_ANCHOR_OFFSET:
                return False
        else:
            return False
    return True


_const_cache: Dict[Tuple[str, str], Optional[frozenset]] = {}


def const_writes(stem: str, member: str) -> Optional[frozenset]:
    """The values file `stem` writes to `member` through a `->`, where every such write is `= <integer>` (`lw->ready_flag = 1`,
    `src/shl2e_03.c:115`); None where any write is something else."""
    key = (stem, member)
    if key not in _const_cache:
        f = _file(stem)
        text = ct.strip_comments((REPO_ROOT / "src" / f"{stem}.c").read_text(encoding="utf-8", errors="replace")) if f else ""
        vals: Optional[Set[int]] = set()
        name = re.escape(member)
        for m in re.finditer(rf"->\s*{name}\b\s*(\[[^\]]*\]\s*)?([-+*/%&|^]=|<<=|>>=|=(?!=)|\+\+|--)\s*([^;]*)", text):
            v = m.group(3).strip()
            if m.group(1) or m.group(2) != "=" or not re.fullmatch(r"\d+", v):
                vals = None
                break
            vals.add(int(v))
        if vals is not None and re.search(rf"(\+\+|--)\s*\w+\s*->\s*{name}\b", text):
            vals = None
        _const_cache[key] = frozenset(vals) if vals is not None and f else None
    return _const_cache[key]


_lw_writers_cache: Dict[int, Dict[str, Set[str]]] = {}


def lw_writers(char_id: int) -> Dict[str, Set[str]]:
    """The fighter's local-work members another file writes (`routine_run.foreign_lw_writes`), each with the stems of the files
    that write it."""
    hit = _lw_writers_cache.get(char_id)
    if hit is None:
        rr = _rr()
        hit = {}
        tag = f"PL{char_id:02X}_L"
        own = f"s_pl{char_id:02x}.c"
        for f in sorted((REPO_ROOT / "src").glob("*.c")):
            if f.name == own:
                continue
            text = f.read_text(encoding="utf-8", errors="replace")
            if tag not in text.upper():
                continue
            for m in rr._FOREIGN_WRITE_RE.finditer(ct.strip_comments(text)):
                hit.setdefault(next(g for g in m.groups() if g), set()).add(f.stem)
        _lw_writers_cache[char_id] = hit
    return hit


# ---------------------------------------------------------------------------
# The state of the effect run in one machine
# ---------------------------------------------------------------------------


@dataclass
class _Spawned:
    tick: int
    stem: str
    shot_type: Optional[int]
    exact: bool  # the run follows every work it made


@dataclass
class _Fx:
    top: Dict[int, object] = field(default_factory=dict)
    end: Dict[int, object] = field(default_factory=dict)
    spawned: List[_Spawned] = field(default_factory=list)
    lost: Set[str] = field(default_factory=set)  # files a work of which the run stopped following (or never could)
    lost_attack_tick: Optional[int] = None  # the first tick a work that can attack was lost
    box_tick: Optional[int] = None
    box_in_freeze: bool = False
    resets: List[Tuple[int, Optional[int]]] = field(default_factory=list)  # (tick, atck_no) of the fighter's HIT_RESET calls
    reset_attrs: List[Optional[int]] = field(default_factory=list)  # the fighter's atck_attr at the end of each reset's tick
    hits: List[Tuple[int, Optional[int], str]] = field(default_factory=list)  # (tick, atck_no, file) of each hit an effect makes
    contact: bool = False  # a work of the side (the fighter or an effect) has had an attack box out: a hit may have landed
    cur_file: Optional[_File] = None
    base_foreign: frozenset = frozenset()
    base_consts: Mapping[str, int] = field(default_factory=dict)
    consts: Dict[str, Dict[str, int]] = field(default_factory=dict)
    statics: Dict[str, Dict[str, object]] = field(default_factory=dict)  # each effect file's file-scope variables in this run

    def live_count(self) -> int:
        return sum(1 for _ in _alive(self))


def _fx(m) -> _Fx:
    fx = getattr(m, "_fx", None)
    if fx is None:
        fx = _Fx(base_foreign=m.fighter.foreign, base_consts=m.consts)
        m._fx = fx
    return fx


@contextmanager
def _in_file(m, fx: _Fx, f: _File):
    """Run routines of the effect's own file: its routines and its file-scope variables stand for the character's."""
    saved = (m.funcs, m.statics, m.consts, m.int_tables, fx.cur_file)
    consts = fx.consts.get(f.stem)
    if consts is None:
        consts = fx.consts[f.stem] = {**fx.base_consts, **f.defines}
    # the file's variables are this run's own (a fresh copy per run), kept across its calls
    statics = fx.statics.setdefault(f.stem, dict(f.statics))
    m.funcs, m.statics, m.consts, m.int_tables, fx.cur_file = f.funcs, statics, consts, f.int_tables, f
    try:
        yield
    finally:
        fx.statics[f.stem] = m.statics  # `Machine._restore` may have put a copy in place
        m.funcs, m.statics, m.consts, m.int_tables, fx.cur_file = saved


def _sync_master(m) -> None:
    """`char_no.w` is the halfword of `char_no.b.no` and `.b.grp` (`include/pl_work.h:18-22`, little-endian)."""
    f = m.fighter.fields
    grp, no = f.get("char_no.b.grp"), f.get("char_no.b.no")
    f["char_no.w"] = (grp << 8 | no) if isinstance(grp, int) and isinstance(no, int) else None


def _refresh(m, fx: _Fx) -> None:
    """The fields a shot writes read None (stage 4.3a) for every file the run does not follow exactly; the others the run writes."""
    rr = _rr()
    pending: Dict[str, List[str]] = {}
    for s in fx.spawned:
        if not s.exact or s.stem in fx.lost:
            for k, v in rr._shot_writes(s.stem, s.shot_type).items():
                pending.setdefault(k, []).extend(v)
    m.pending = pending
    writers = lw_writers(m.data.char_id)
    followed = {s.stem for s in fx.spawned if s.exact and s.stem not in fx.lost}
    spawned = {s.stem for s in fx.spawned}
    lifted = set()
    for name in fx.base_foreign:
        files = writers.get(name, set())
        # a member is the run's own while every file that writes it and has a work in this run is followed: a file with no work
        # in the run writes nothing, since the move starts with none of the shots alive (the harness measures each move from
        # neutral); so from the first tick the fighter reads back what it wrote (`lw->ready_flag = 0`, `src/s_pl2e.c:1922`)
        unfollowed = (files & spawned) - followed
        if not unfollowed:
            lifted.add(name)
            continue
        # a file the run gave up can still only write constants: where each writes the one value the member already holds, the
        # member keeps it (`ready_flag` is 1 once the cannon has come down, and the cannon only ever writes 1)
        held = m.fighter.local.get(name)
        if isinstance(held, int) and all(const_writes(s, name) == frozenset({held}) for s in unfollowed):
            lifted.add(name)
    m.fighter.foreign = frozenset(fx.base_foreign - lifted)


def _lose(m, fx: _Fx, w, why: str) -> None:
    """The run stops following a work: it leaves the walk and the fields of its file read None from the next tick."""
    ct.unknown_log.append((w.stem, f"effect: {why}"))
    fx.lost.add(w.stem)
    f = _file(w.stem)
    if (f is None or f.attacks) and fx.lost_attack_tick is None:
        fx.lost_attack_tick = m.tick
    _unlink(fx, w)
    _refresh(m, fx)


# ---------------------------------------------------------------------------
# The lists (src/hit_work.c:60-155)
# ---------------------------------------------------------------------------


def _link(fx: _Fx, w, base, mode: int) -> None:
    kind = w.kind
    top, end = fx.top.get(kind), fx.end.get(kind)
    if mode in (LIST_BEHIND, LIST_BEFORE) and not (base is not None and getattr(base, "linked", False) and base.kind == kind):
        raise _rr().Unknown("work_get behind or before a work the run does not hold in that list")
    if top is None and mode in (LIST_TOP, LIST_END):
        fx.top[kind] = fx.end[kind] = w
    elif mode == LIST_TOP:
        w.before, w.behind = None, top
        top.before = w
        fx.top[kind] = w
    elif mode == LIST_END:
        w.behind, w.before = None, end
        end.behind = w
        fx.end[kind] = w
    elif mode == LIST_BEHIND:
        w.before, w.behind = base, base.behind
        if base.behind is None:
            fx.end[kind] = w
        else:
            base.behind.before = w
        base.behind = w
    elif mode == LIST_BEFORE:
        w.before, w.behind = base.before, base
        if base.before is None:
            fx.top[kind] = w
        else:
            base.before.behind = w
        base.before = w
    else:
        raise _rr().Unknown("work_get with a mode the run does not read")


def _unlink(fx: _Fx, w) -> None:
    """`work_free` (`src/hit_work.c:173-198`): out of its list; `behind_w` is kept, so a walk that freed it goes on behind it."""
    if not w.linked:
        return
    w.linked = False
    w.fields["disp_flag"] = 0
    kind = w.kind
    if w.before is None:
        fx.top[kind] = w.behind
        if w.behind is None:
            fx.end[kind] = None
        else:
            w.behind.before = None
    elif w.behind is None:
        fx.end[kind] = w.before
        w.before.behind = None
    else:
        w.before.behind = w.behind
        w.behind.before = w.before
    w.before = None


def _alive(fx: _Fx):
    for kind in WALK_FREE:
        w = fx.top.get(kind)
        while w is not None:
            yield w
            w = w.behind


# ---------------------------------------------------------------------------
# Engine calls of the effects
# ---------------------------------------------------------------------------


def _int(v, what: str) -> int:
    if not isinstance(v, int):
        raise _rr().Unknown(f"an argument the run does not hold: {what}")
    return v


def _c_work_get(m, w, a):
    """`work_get( base, list, mode )` (`src/hit_work.c:73-96`): a cleared work in the list; the pool is taken not to be full."""
    fx = _fx(m)
    f = fx.cur_file
    if f is None:
        raise _rr().Unknown("work_get outside an effect's file")
    kind = _int(a[1], "list")
    if kind not in (W_SHL, W_SHL_ST, W_PLS, W_PLS_ST):
        raise _rr().Unknown(f"work_get into list {kind}, which the run does not walk")
    ew = EffectWork(f"{f.stem}@{m.tick}", f.stem, kind)  # type: ignore[call-arg]
    ew.ltypes = {}
    ew.own.ltypes = f.ltypes
    base = a[0] if isinstance(a[0], EffectWork) else None
    _link(fx, ew, base, _int(a[2], "mode"))
    return ew


def _c_work_free(m, w, a):
    if isinstance(a[0], EffectWork):
        _unlink(_fx(m), a[0])
        return None
    raise _rr().Unknown("work_free of a work the run does not hold")


def _c_ef_wk(m, w, a):
    if isinstance(a[0], EffectWork):
        return _EfWk(a[0])  # type: ignore[misc]
    raise _rr().Unknown("EF_WK of a work the run does not hold")


def _c_char_part_copy(m, w, a):
    """`CHAR_PART_COPY( d, s )`: the members from tile_top up to atck_flag, the animation's cursor and its row fields among them."""
    rr = _rr()
    d, s = a[0], a[1]
    if not isinstance(d, rr.Work) or not isinstance(s, rr.Work):
        raise rr.Unknown("CHAR_PART_COPY of a work the run does not hold")
    if s is m.fighter:
        _sync_master(m)
    offs = _offsets()
    lo, hi = CHAR_PART_SPAN
    for k in list(s.fields):
        o = offs.get(k.split(".")[0].split("[")[0])
        if o is not None and lo <= o < hi:
            d.fields[k] = s.fields[k] if k not in s.poisoned else None
    d.cur = s.cur
    return None


def _c_hit_work_set(m, w, a):
    """`hit_work_set` (`src/hit.c:274-282`): into the hit list, when the game is not stopped."""
    if isinstance(a[0], EffectWork) and not _stopped(m):
        a[0].in_hit_list = True
    return None


def _c_hit_reset(m, w, a):
    """`HIT_RESET` (`include/pl_def.h:22-26`): hit_flag is 0 again. The fighter's calls are recorded with the `atck_no` it holds
    then, for the advantage (`RoutineRun.resets`)."""
    if isinstance(a[0], EffectWork):
        a[0].hit_zero = True
    elif a and a[0] is m.fighter:
        f = m.fighter
        _fx(m).resets.append((m.tick, None if "atck_no" in f.poisoned else f.fields.get("atck_no")))
        f.fields["atck_attr"] = 0  # the macro clears it; a write after it in the routine sets it again
        f.poisoned.discard("atck_attr")
        f.fields["hit_flag"] = 0
        f.poisoned.discard("hit_flag")
    return None


def _c_scr_in_x_ck(m, w, a):
    """`scr_in_x_ck` (`src/o_sub1.c:121-133`): 1 for a work of an anchored file (`anchored`); otherwise the position decides."""
    fx = _fx(m)
    if isinstance(a[0], EffectWork):
        f = _file(a[0].stem)
        if f is not None and f.anchored:
            m.trace.append((m.tick, m.cur_func, m.cur_line, "scr_in_x_ck"))
            return 1
    raise _rr().Unknown("scr_in_x_ck of a work whose position the run does not hold")


def _wrap_set(orig):
    def call(m, w, a):
        if w is m.fighter:
            return orig(m, w, a)
        n = len(m.states)
        try:
            return orig(m, w, a)
        finally:
            del m.states[n:]  # RunState is the fighter's: an effect's animation is not a state of the move

    return call


def _stopped(m) -> bool:
    return bool(getattr(m, "_fx_stop", False))


# ---------------------------------------------------------------------------
# The hooks
# ---------------------------------------------------------------------------


def _on_spawn(m, name: str, args: Sequence[object]) -> None:
    rr = _rr()
    fx = _fx(m)
    sm = _STEM_RE.match(name)
    stem = sm.group(1).lower() if sm else name.lower()
    f = _file(stem)
    rec = _Spawned(m.tick, stem, rr.shot_type_of(stem, args), False)
    fx.spawned.append(rec)
    if f is None or name not in f.funcs:
        ct.unknown_log.append((name, "effect: the set routine is not in its file"))
        fx.lost.add(stem)
        if fx.lost_attack_tick is None:
            fx.lost_attack_tick = m.tick
        _refresh(m, fx)
        return
    before = list(_alive(fx))
    if m.fighter is not None:
        _sync_master(m)
    try:
        with _in_file(m, fx, f):
            ew = m.call(m.fighter, name, list(args))
    except rr.Unknown as e:
        where = f"{e.where[0]}:{e.where[1]}" if e.where else name
        for w in list(_alive(fx)):
            if w not in before:
                _unlink(fx, w)
        ct.unknown_log.append((name, f"effect: {where}: {e.why}"))
        fx.lost.add(stem)
        if f.attacks and fx.lost_attack_tick is None:
            fx.lost_attack_tick = m.tick
        _refresh(m, fx)
        return
    rec.exact = True
    if isinstance(ew, EffectWork):
        m.spawned[-1] = ew
    _refresh(m, fx)


def _walk(m, fx: _Fx, lists: Sequence[int]) -> None:
    rr = _rr()
    for kind in lists:
        w = fx.top.get(kind)
        while w is not None:
            if w.linked:
                fn = w.fields.get("work_func")
                f = _file(w.stem)
                if not isinstance(fn, rr.Fn) or f is None or fn.name not in f.funcs:
                    _lose(m, fx, w, f"a work whose routine the run does not hold ({w.name})")
                else:
                    try:
                        with _in_file(m, fx, f):
                            m.call(w, fn.name, [w])
                    except rr.Unknown as e:
                        where = f"{e.where[0]}:{e.where[1]}" if e.where else fn.name
                        _lose(m, fx, w, f"{where}: {e.why}")
                    except rr._MoveEnd:
                        _lose(m, fx, w, f"{fn.name}: an effect calls a routine that ends the fighter's move")
            w = w.behind


def _shows_box(m, w) -> bool:
    """`training_api.c:524-545`: `atck_flag` and an attack box (`atck_box & BOX_MASK`, or `atck_box2 > 0`) on the work's row."""
    if not w.fields.get("atck_flag") or w.cur < 0:
        return False
    boxes = m.data.frame_boxes
    b = m.data.rows[w.cur].box
    if not 0 <= b < len(boxes):
        return False
    fb = boxes[b]
    a2 = fb.atck_box2 - 0x10000 if fb.atck_box2 >= 0x8000 else fb.atck_box2
    return bool(fb.atck_box & BOX_MASK) or (a2 > 0 and bool(a2 & BOX_MASK))


def _fighter_box(m) -> bool:
    """The fighter's row has an attack box (its `atck_flag` is not asked: a box the run cannot rule out counts)."""
    w = m.fighter
    boxes = m.data.frame_boxes
    if w.cur < 0 or not 0 <= m.data.rows[w.cur].box < len(boxes):
        return False
    fb = boxes[m.data.rows[w.cur].box]
    a2 = fb.atck_box2 - 0x10000 if fb.atck_box2 >= 0x8000 else fb.atck_box2
    return bool(fb.atck_box & BOX_MASK) or (a2 > 0 and bool(a2 & BOX_MASK))


def _frame(m, fx: _Fx, stopped: bool, in_freeze: bool) -> None:
    """One frame of the lists: the walk, then what the hit check after it (`src/s_play.c:347-348`) and the harness's snapshot see."""
    _sync_master(m)
    saved = m.stop_window
    m._fx_stop = stopped
    if stopped:
        m.stop_window = (m.tick, m.tick)  # `vs_sys_work.game_stop` as an effect reads it in this frame
    if not stopped and _fighter_box(m):
        fx.contact = True
    # the master's `hit_stop` as an effect reads it (`if( pl_w->hit_stop ) return ;`, `src/shl2e_03.c:103`): only a hit sets it
    # (`src/pl_dmg.c:184-186,270-272`, `src/hit.c:192`), the move starts from neutral with 0, so it is 0 until a work of the side
    # has had an attack box out in a frame the hit check ran; after that it is not known
    f = m.fighter.fields
    had, saved_hs = "hit_stop" in f, f.get("hit_stop")
    f["hit_stop"] = None if fx.contact else 0
    try:
        _walk(m, fx, WALK_STOP if stopped else WALK_FREE)
    finally:
        m.stop_window = saved
        m._fx_stop = False
        if had:
            m.fighter.fields["hit_stop"] = saved_hs
        else:
            m.fighter.fields.pop("hit_stop", None)
    for w in _alive(fx):
        if not stopped and w.in_hit_list and _shows_box(m, w):  # only `hit_work_set` puts an effect in the hit check
            fx.contact = True
        if fx.box_tick is None and not fx.box_in_freeze and _shows_box(m, w):
            if in_freeze:
                fx.box_in_freeze = True
            else:
                fx.box_tick = m.tick
        if not stopped and w.in_hit_list and w.fields.get("atck_flag") and _shows_box(m, w):
            if w.hit_zero:  # the hit the run takes to land in this frame (see the module docstring)
                fx.hits.append((m.tick, w.fields.get("atck_no"), w.stem))
            w.hit_zero = False
        w.in_hit_list = False


def _after_fighter(m, t: int) -> None:
    fx = getattr(m, "_fx", None)
    if fx is None:
        return
    f = m.fighter
    while len(fx.reset_attrs) < len(fx.resets):  # the atck_attr each reset of this tick leaves once the routine has run
        fx.reset_attrs.append(None if "atck_attr" in f.poisoned else f.fields.get("atck_attr"))
    stopped = m.flash_tick == t or m.stop_window[0] <= t <= m.stop_window[1]
    if fx.lost:
        _refresh(m, fx)  # a held value the fighter changed no longer matches a lost file's constant
    _frame(m, fx, stopped, False)
    if m.flash_tick == t and m.stop_window[1] < t:
        # the frames of the freeze after a flash without stop_move_flag: `player_move` runs `pl_frame_jump` for the fighter
        # (`src/pl_main.c:164-170`, `src/pl_sub.c:1591-1613`) before `all_work_move` walks the `_ST` lists (`src/all_move.c:18-32`)
        st = [w for w in _alive(fx) if w.kind in ST_LISTS]
        need_jump = isinstance(f.fields.get("cg_prm"), int) and f.fields["cg_prm"] < 0
        if (st or need_jump) and m.freeze is None:
            if need_jump:
                raise _rr().Unknown("a flash on a row with cg_prm < 0 and no freeze length")
            for w in st:
                _lose(m, fx, w, "a work in an _ST list through a freeze whose length the run does not hold")
        elif st or need_jump:
            m._freeze_stepped = True
            for _ in range(m.freeze):
                m.frame_jump(f)
                if st:
                    _frame(m, fx, True, True)


def _result(m) -> Dict[str, object]:
    """The shot's box tick, the fighter's `HIT_RESET` calls and the effects' hits (`RoutineRun.shot_hits`): the hits are given
    only where no work that can attack was given up and every hit is a work of an anchored file, whose box stands at a fixed
    offset from its master in every pass (`anchored`); a shot that travels reaches the defender at a tick the distance decides."""
    fx = getattr(m, "_fx", None)
    if fx is None:
        return {}
    out: Dict[str, object] = {"resets": tuple(fx.resets), "reset_attrs": tuple(fx.reset_attrs)}
    if fx.lost_attack_tick is None and fx.hits and all(getattr(_file(s), "anchored", False) for _t, _a, s in fx.hits):
        out["shot_hits"] = tuple((t, a) for t, a, _s in fx.hits)
    if fx.box_tick is None:
        if fx.lost_attack_tick is None and not fx.box_in_freeze and any(getattr(_file(s.stem), "attacks", False) for s in fx.spawned):
            out["shot_box_pending"] = True
        return out
    if fx.lost_attack_tick is not None and fx.lost_attack_tick <= fx.box_tick:
        return out
    out["shot_box_tick"] = fx.box_tick
    return out


def _on_start(m) -> None:
    """Before the first tick: no shot is alive, so the members only shots write are the fighter's own (`_refresh`)."""
    _refresh(m, _fx(m))


EFFECT_INERT: Dict[str, str] = {}


def install(h: "Hooks") -> None:
    """Add this stage's hooks, engine calls and inert entries to `h`."""
    global EffectWork, _EfWk
    EffectWork, _EfWk = _make_effect_work_class()  # type: ignore[misc]
    h.calls["work_get"] = _c_work_get
    h.calls["work_get2"] = _c_work_get
    h.calls["work_free"] = _c_work_free
    h.calls["EF_WK"] = _c_ef_wk
    h.calls["CHAR_PART_COPY"] = _c_char_part_copy
    h.calls["hit_work_set"] = _c_hit_work_set
    h.calls["HIT_RESET"] = _c_hit_reset
    h.calls["scr_in_x_ck"] = _c_scr_in_x_ck
    for name in ("pl_char_set", "pl_char_set2"):
        if name in h.calls:
            h.calls[name] = _wrap_set(h.calls[name])
    h.inert.update(EFFECT_INERT)
    if hasattr(h, "on_start"):
        h.on_start.append(_on_start)
    h.on_spawn.append(_on_spawn)
    h.after_fighter.append(_after_fighter)
    h.result.append(_result)
