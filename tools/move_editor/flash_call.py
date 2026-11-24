"""The routine call that starts a hyper's super freeze, read from `src/s_plXX.c`.

A hyper stops the game inside the attacker's own routine call. The routine runs `pl_char_move`, sees a signal (a frame
code, or the end of the animation) and calls `pl_hyper_start`, which reaches `hyper_stop_set`: it sets the fighter's
`hyper_stop_flag` and `vs_sys_work.game_stop` in that call (`src/pl_sub.c:1553-1556`). The training snapshot is taken
after the routines run and reads both flags (`src/dc/training_api.c:515`), and the frame meter classes such a frame as
super freeze and does not count it (`ports/port/training/frame_meter.c:103-108`). The meter's startup is the counted
frames plus one on the first hitbox frame (`frame_meter.c:148-151`). While the freeze lasts the attacker's routine does
not run (`src/pl_main.c:164-169`), so its animation does not advance either. A model that counts every routine call up
to the first hitbox therefore counts one call the meter does not: the call that starts the freeze, when it comes before
the first hitbox call.

`flash_call` finds that call in the move's routines and says what triggers it:

* `"type"`: the routine runs `pl_char_move` and then tests a frame code (`pl_w->cg_type`, `pl_w->cg_prm`) and flashes
  inside that test (`src/s_pl00.c:1524-1533`, Ryu's `shinkuu_wait`). The flash call is the call that loads the first
  frame with that code.
* `"end_same"`: the routine flashes inside `if( pl_char_move( pl_w ) < 0 )` and sets the next animation in the same
  branch (`src/s_pl03.c:2195-2212`, Morrigan's `illusion_wait`). The flash call is the next animation's first call.
* `"end_next"`: the routine flashes inside the end test and sets no animation there; the next stage sets it in the next
  call and returns without `pl_char_move` (`src/s_pl0b.c:1913-1925,1956-1968`, Captain America's `hstars_wait` and
  `hstars_start`). The model lays the next state from the flash call on, so the call the code spends on the handover
  and the flash call the meter does not count cancel, and this kind changes nothing (`_end_next_handover`).

It gives None, and the row keeps the timing it had without the rule, when no routine of the move flashes, when the
flash branch writes a non-zero `stop_move_flag` (the fighter animates through the freeze: `src/s_pl03.c:1880`, Morrigan's
`shower_wait`), when the move's flashes disagree, when the shape is one it does not read, or when the call after the
flash does something the tick count does not model: a stage that does not run `pl_char_move` (a call in which the
animation stands still, `src/s_pl08.c:2322-2328`, Psylocke's `maelstrom_voice`) or a write to `cg_ctr`
(`src/s_pl15.c:1241`, Amingo's `taiyou_init`).

The stages of a move are the entries of its jump table (`static void ( *x_jmp[] )( .. )`, called as
`x_jmp[pl_w->routine_N]( .. )`): the table that holds a routine that sets one of the move's states (another move's table
that shares a tail routine is left out, see `_stages`). The state that plays while a stage runs is the one the latest
earlier entry of that table sets; when that entry sets more than one of the move's states, it is the one set on the
paths that run on to the flash stage (`_states_reaching`), and None when more than one is. The stage that runs in the
call after the flash is the one the written counters name, found through the tables above the flash stage's (a parent
indexed by the same counter included) and the subtables it dispatches, and only when each such dispatch is reached on
every path (`_next_stage`, `_dispatch_each_call`). It also gives None when an
extra `&&` term other than the step holds the frame-code test, and when two frame-code flashes on one state test
different codes.
"""

from __future__ import annotations

import re
from dataclasses import dataclass
from typing import Dict, List, Mapping, Optional, Sequence, Tuple

from . import code_timing as ct
from .csrc import CFunc, CTable

# The routines that reach `hyper_stop_set` (`src/pl_sub.c:1553`) and so stop the game in the caller's call:
# `pl_hyper_start` (`pl_sub.c:1381`, through `pl_hyper_flash` or `team_hyper_flash`), `pl_hyper_flash` (`pl_sub.c:1415`),
# `pl_hyper_scr_flash` (`pl_sub.c:1444-1453`, `hyper_stop_set` at 1448), `pl_hyper_lvup_flash` (`pl_sub.c:1483`, 1489),
# `pl_hyper_flash3` (`pl_sub.c:1504`, 1521) and `pl_snap_flash` (`pl_sub.c:1532`, 1544). No `s_plXX.c` calls
# `pl_hyper_scr_flash` or `pl_hyper_lvup_flash`; their callers are in `src/pl_team.c:833,943`.
FLASH_ROUTINES = (
    "pl_hyper_start",
    "pl_hyper_flash",
    "pl_hyper_scr_flash",
    "pl_hyper_lvup_flash",
    "pl_hyper_flash3",
    "pl_snap_flash",
)
_FLASH_RE = re.compile(r"\b(" + "|".join(FLASH_ROUTINES) + r")\s*\(")
_DISPATCH_RE = r"\b{}\s*\[\s*(\w+)\s*->\s*(routine_\d)\s*\]"
_FLAG_RE = re.compile(r"\b(\w+)\s*->\s*cg_(type|prm)\b")
_GE_RE = re.compile(r"^\s*pl_char_move2?\s*\((.+)\)\s*>=\s*0\s*$", re.S)
_SET_RE = re.compile(r"^\s*pl_char_set2?\s*\(\s*(?:\(\s*PLAYER_WORK\s*\*\s*\)\s*)?(\w+)\s*,")
_MOVE_RE = re.compile(r"\bpl_char_move2?\s*\(\s*(?:\(\s*PLAYER_WORK\s*\*\s*\)\s*)?(\w+)\s*\)")
_ROUTINE_RE = re.compile(
    r"(?:(\+\+|--)\s*(\w+)\s*->\s*(routine_\d)\b)|(?:\b(\w+)\s*->\s*(routine_\d)\s*(\+\+|--|[-+*/|&^]?=(?!=))\s*([^;]*))"
)
_STOP_RE = re.compile(r"\b(\w+)\s*->\s*stop_move_flag\s*(?:[|+]?=)(?!=)\s*([^;]+)")
_CTR_RE = re.compile(r"\b(\w+)\s*->\s*cg_ctr\b\s*(?:[-+|&^]?=(?!=)|\+\+|--)|(?:\+\+|--)\s*(\w+)\s*->\s*cg_ctr\b")
_DEPTH = 4


@dataclass(frozen=True)
class FlashCall:
    func: str  # the routine whose statement calls the flash routine
    line: int  # that statement's file line
    trigger: str  # "type", "end_same" or "end_next" (see the module docstring)
    state: Tuple[int, int]  # the animation whose frame code or end triggers it
    flag: str = ""  # "type": the frame field the test reads, "type" (`cg_type`) or "prm" (`cg_prm`)
    mask: int = 0  # "type": the bits of `field & mask` the test reads; 0 for the field itself (any non-zero value)
    value: Optional[int] = None  # "type": the value of a `field == value` test; None for any non-zero value

    @property
    def cite(self) -> str:
        return f"{self.func}:{self.line}"


@dataclass
class _Stage:
    table: str
    field: str  # the routine counter that indexes the table (`routine_2`, `routine_3`)
    entries: List[str]


@dataclass
class _Site:
    stage: _Stage
    index: int  # the stage's entry in its table
    func: str
    line: int
    chain: List[Tuple[ct.Node, str, frozenset]]  # the enclosing tests: (node, "a" then / "b" else / loop kind, fighter names)


def _entry(text: str) -> str:
    return re.sub(r"^\s*(?:\(.*\)\s*)?&?\s*", "", text).strip()


def _callees(funcs: Mapping[str, CFunc], names: Sequence[str]) -> set:
    """The routines of the file the routines `names` call by name (not through a table), down to `_DEPTH` calls."""
    out: set = set()
    todo = [(n, 0) for n in names]
    while todo:
        cur, depth = todo.pop()
        fn = funcs.get(cur)
        if fn is None or depth >= _DEPTH:
            continue
        for m in ct._CALL_RE.finditer(fn.text):
            c = m.group(1)
            if m.group(2) == "(" and c in funcs and c not in ct._ENGINE_CALLS and c not in out:
                out.add(c)
                todo.append((c, depth + 1))
    return out


def _stages(
    funcs: Mapping[str, CFunc], tables: Mapping[str, CTable], setters: Sequence[str], first: Sequence[str] = ()
) -> List[_Stage]:
    """The jump tables that hold one of the move's setters and are called through a routine counter of the fighter.

    A table that holds none of the setters of the move's first state (`first`), and whose setters are all routines a
    table holding one calls by name, is another move's table that shares a tail routine with this one: it is left out.
    Jill's `tyrant_fall` runs `rocket_fall` (`src/s_pl11.c:2542-2545`), which is also an entry of `rocket_jmp`
    (2108-2119), the table of another hyper."""
    out = []
    for name, t in tables.items():
        if len(t.rows) != 1:
            continue
        entries = [_entry(e) for e in t.rows[0]]
        if not any(s in entries for s in setters):
            continue
        pat = re.compile(_DISPATCH_RE.format(re.escape(name)))
        fields = {m.group(2) for fn in funcs.values() for m in pat.finditer(fn.text)}
        if len(fields) == 1:
            out.append(_Stage(name, fields.pop(), entries))
    own = [s for s in out if any(f in s.entries for f in first)]
    if not own:
        return out
    called = _callees(funcs, [e for s in own for e in s.entries])
    return [s for s in out if s in own or not all(e in called for e in s.entries if e in setters)]


def _bound_args(funcs: Mapping[str, CFunc], text: str, start: int, callee: str, bound: frozenset) -> frozenset:
    close = ct._match_close(text, start)
    inner = text[start + 1 : close]
    args = [ct._strip_ptr_cast(a) for a in ct._split_top(inner)] if inner.strip() else []
    return frozenset(p for p, a in zip(ct._params(funcs[callee]), args) if a.strip() in bound)


def _find_sites(funcs: Mapping[str, CFunc], stage: _Stage, index: int, out: List[_Site]) -> None:
    root = stage.entries[index]
    if root not in funcs:
        return

    def walk(name: str, bound: frozenset, chain: list, stack: Tuple[str, ...]) -> None:
        if name in stack or len(stack) >= _DEPTH:
            raise ct.Unsupported(f"{name} is recursive or too deep")
        visit(ct._tree(funcs[name]), name, bound, chain, stack + (name,))

    def expr(text: str, line: int, name: str, bound: frozenset, chain: list, stack: Tuple[str, ...]) -> None:
        for m in ct._CALL_RE.finditer(text):
            callee, bracket = m.group(1), m.group(2)
            if bracket != "(" or callee in ct._KEYWORDS:
                continue
            if _FLASH_RE.match(text, m.start()):
                arg = ct._split_top(text[m.end() : ct._match_close(text, m.end() - 1)])[0]
                if ct._strip_ptr_cast(arg).strip() in bound:
                    out.append(_Site(stage, index, name, line, list(chain)))
            elif callee in funcs and callee not in ct._ENGINE_CALLS and callee not in stage.entries:
                # a call into another stage of the table (an init that runs the wait routine in its own call) is that
                # stage's code, read as that stage
                walk(callee, _bound_args(funcs, text, m.end() - 1, callee, bound), chain, stack)

    def visit(n: Optional[ct.Node], name: str, bound: frozenset, chain: list, stack: Tuple[str, ...]) -> None:
        if n is None:
            return
        if n.kind in ("expr", "return"):
            expr(n.text, n.line, name, bound, chain, stack)
            return
        if n.kind in ("if", "while", "for", "do", "switch"):
            expr(n.text, n.line, name, bound, chain, stack)
        if n.kind == "if":
            visit(n.a, name, bound, chain + [(n, "a", bound)], stack)
            visit(n.b, name, bound, chain + [(n, "b", bound)], stack)
            return
        if n.kind in ("while", "for", "do", "switch"):
            chain = chain + [(n, n.kind, bound)]
        visit(n.a, name, bound, chain, stack)
        visit(n.b, name, bound, chain, stack)
        for item in n.items:
            visit(item, name, bound, chain, stack)

    params = ct._params(funcs[root])
    walk(root, frozenset(params[:1]) if params and params[0] else frozenset(), [], ())


def _statements(n: Optional[ct.Node]):
    """Every expression and return statement of a branch, with the conditions of its tests and loops."""
    for x in ct._walk(n):
        if x.kind in ("expr", "return", "if", "while", "for", "do", "switch") and x.text:
            yield x


def _writes(branch: ct.Node, bound: frozenset, consts: Mapping[str, int]) -> Optional[Dict[str, object]]:
    """The routine counters the branch writes: `{"routine_2": "++"}` or `{"routine_3": 0}`. None for a write the reader
    cannot follow (a decrement, a value it cannot evaluate, a write under a further test)."""
    out: Dict[str, object] = {}
    direct = branch.items if branch.kind == "block" else [branch]
    for x in _statements(branch):
        for m in _ROUTINE_RE.finditer(x.text):
            obj, field = (m.group(2), m.group(3)) if m.group(1) else (m.group(4), m.group(5))
            if obj not in bound:
                continue
            op = m.group(1) or m.group(6)
            if op not in ("++", "=") or x.kind != "expr" or not any(x is d for d in direct):
                return None
            if op == "++":
                out[field] = "++"
            else:
                v = ct.evaluate(m.group(7), lambda k: consts.get(k))
                if v is None:
                    return None
                out[field] = v
    return out


def _dispatches(funcs: Mapping[str, CFunc], name: str, stage: _Stage) -> bool:
    fn = funcs.get(name)
    return fn is not None and re.search(_DISPATCH_RE.format(re.escape(stage.table)), fn.text) is not None


def _dispatch_each_call(funcs: Mapping[str, CFunc], name: str, table: str, field: str) -> bool:
    """The routine dispatches `table[ me->field ]` on every call: the dispatch is a statement of the routine's own top
    level, and no statement before it can leave, runs a routine, or writes a routine counter of the fighter, so the entry
    the counter names runs in the same call (`src/s_pl23.c:2590`, Dan's `otoko_move`: only the declaration of its table
    comes before the dispatch)."""
    fn = funcs.get(name)
    if fn is None:
        return False
    params = ct._params(fn)
    me = params[0] if params else ""
    pat = re.compile(r"\s*" + re.escape(table) + r"\s*\[\s*(\w+)\s*->\s*" + field + r"\s*\]\s*\(")
    for item in ct._tree(fn).items:
        if item.kind != "expr":
            return False  # a test, a loop or a return before the dispatch: not every path reaches it
        m = pat.match(item.text)
        if m:
            return m.group(1) == me
        if item.text.lstrip().startswith("static"):
            continue  # the table's own declaration
        if any(c.group(2) == "(" for c in ct._CALL_RE.finditer(item.text)):
            return False
        if any((w.group(2) or w.group(4)) == me for w in _ROUTINE_RE.finditer(item.text)):
            return False
    return False


def _next_stage(
    funcs: Mapping[str, CFunc],
    tables: Mapping[str, CTable],
    site: _Site,
    writes: Mapping[str, object],
    trail: Optional[List[str]] = None,
    why: Optional[List[str]] = None,
) -> Optional[str]:
    """The routine that runs in the call after the flash: the stage the branch hands over to, or the same one when the
    branch writes no counter. A write of another counter than the stage's own is a handover through an outer table
    (`routine_2 ++ ; routine_3 = 0 ;`): the outer table runs first and picks the stage, so it is followed first, and then
    down into the next stage's own table (`src/s_pl0c.c:2668-2669` hands `hwebthrow_jump` over to `hwebthrow_web`, which
    runs `hwebthrow_web_jmp[pl_w->routine_3]`, `hwebthrow_shot`, at 2689-2696). A write of the stage's own counter and
    of an inner one, with no table one level up, steps this table and resets the next stage's own table
    (`src/s_pl23.c:2568-2569` hands Dan's `otoko_wait` over to `otoko_move`, which runs `otoko_move_jmp[pl_w->routine_3]`,
    `otoko_reach`, at 2584-2591). A parent table indexed by the same counter as the stage's own is read as a parent too:
    the counter steps both, and the entry of the parent runs. A stage that dispatches a subtable runs the entry the
    counter names only when the dispatch is reached on every path of the stage (`_dispatch_each_call`). None when the
    reader cannot place it. `trail` collects every routine the search passes, in order: the one the counters name first,
    then the entries of the tables it dispatches. `why` collects the reason for a None."""
    stage, index = site.stage, site.index
    if trail is None:
        trail = []
    if why is None:
        why = []
    if not writes:
        trail.append(stage.entries[index])
        return stage.entries[index]
    if set(writes) == {stage.field}:
        w = writes[stage.field]
        k = index + 1 if w == "++" else int(w)  # type: ignore[arg-type]
        if not 0 <= k < len(stage.entries):
            return None
        trail.append(stage.entries[k])
        return stage.entries[k]
    # the counter of a table one level up: the stage that dispatches this table is one of its entries
    parents = []
    for name, t in tables.items():
        if len(t.rows) != 1 or name == stage.table:
            continue
        entries = [_entry(e) for e in t.rows[0]]
        pat = re.compile(_DISPATCH_RE.format(re.escape(name)))
        fields = {m.group(2) for fn in funcs.values() for m in pat.finditer(fn.text)}
        if len(fields) != 1:
            continue
        field = next(iter(fields))
        if field not in writes:
            continue
        for k, e in enumerate(entries):
            if _dispatches(funcs, e, stage):
                parents.append((_Stage(name, field, entries), k))
    if len(parents) > 1:
        why.append("more than one table above the stage dispatches it")
        return None
    if parents:
        parent, k = parents[0]
    elif stage.field in writes and all(f >= stage.field for f in writes):
        # no table one level up: the other counters written are inner ones (`routine_3` under `routine_2`,
        # `include/pl_work.h:43-46`), read by the next stage's own table below
        parent, k = stage, index
    else:
        return None
    w = writes[parent.field]
    k = k + 1 if w == "++" else int(w)  # type: ignore[arg-type]
    if not 0 <= k < len(parent.entries):
        return None
    nxt = parent.entries[k]
    trail.append(nxt)
    for _ in range(_DEPTH):  # a stage that dispatches its own table runs the entry its counter names
        fn = funcs.get(nxt)
        if fn is None:
            return None
        m = re.search(r"\b(\w+)\s*\[\s*\w+\s*->\s*(routine_\d)\s*\]\s*\(", fn.text)
        if m is None:
            return nxt
        t = tables.get(m.group(1))
        if t is None or len(t.rows) != 1 or m.group(2) not in writes or writes[m.group(2)] == "++":
            return None
        if not _dispatch_each_call(funcs, nxt, m.group(1), m.group(2)):
            why.append(f"{nxt} does not reach its dispatch of {m.group(1)} on every call")
            return None
        k = int(writes[m.group(2)])  # type: ignore[arg-type]
        entries = [_entry(e) for e in t.rows[0]]
        if not 0 <= k < len(entries):
            return None
        nxt = entries[k]
        trail.append(nxt)
    return None


def _set_sites(fn: CFunc, me: str, consts: Mapping[str, int]):
    """Every `pl_char_set( me, group, anim )` statement of the routine's own body, as `((group, anim), branch)`.
    `branch` is the `if` branch the set is a direct statement of when every statement of that branch runs on the set's
    path and nothing of the routine runs after it: no statement of the branch but a final `return` can leave it, and the
    branch ends in `return` or its `if` is the last statement of every block around it. Its counter writes are then the
    ones the routine leaves on that path. `branch` is None otherwise. Raises `Unsupported` for a set the reader cannot
    evaluate."""
    out = []

    def walk(items: Sequence[ct.Node], owner: Optional[ct.Node], last: bool) -> None:
        for i, item in enumerate(items):
            tail = last and i == len(items) - 1
            if item.kind == "if":
                for br in (item.a, item.b):
                    if br is None:
                        continue
                    inner = br.items if br.kind == "block" else [br]
                    ends = bool(inner) and inner[-1].kind == "return"
                    whole = bool(inner) and not any(ct._leaves(x) for x in inner[:-1]) and (ends or not ct._leaves(inner[-1]))
                    walk(inner, br if whole and (ends or tail) else None, tail)
            elif item.kind == "block":
                # a plain block runs whole: its statements keep the branch they sit in (`src/s_pl0e.c:1662-1667`); the
                # `whole` test of that branch has already looked for a return inside the block
                walk(item.items, owner, tail)
            elif item.kind in ("while", "for", "do", "switch", "case", "default"):
                for x in _statements(item):
                    if _SET_RE.match(x.text) and _SET_RE.match(x.text).group(1) == me:
                        raise ct.Unsupported(f"{fn.name}: a pl_char_set under a loop or a switch")
            elif item.kind == "expr":
                m = _SET_RE.match(item.text)
                if m is None or m.group(1) != me:
                    continue
                if not item.text.lstrip().startswith("pl_char_set") or item.text.lstrip().startswith("pl_char_set2"):
                    raise ct.Unsupported(f"{fn.name}:{item.line}: a set the reader does not evaluate")
                start = item.text.index("(")
                args = ct._split_top(item.text[start + 1 : ct._match_close(item.text, start)])
                vals = [ct.evaluate(a, lambda k: consts.get(k)) for a in args[1:3]] if len(args) == 3 else [None]
                if any(v is None for v in vals):
                    raise ct.Unsupported(f"{fn.name}:{item.line}: a set the reader does not evaluate")
                out.append(((vals[0], vals[1]), owner))

    walk(ct._tree(fn).items, None, True)
    return out


def _states_reaching(
    funcs: Mapping[str, CFunc],
    tables: Mapping[str, CTable],
    consts: Mapping[str, int],
    site: _Site,
    last: int,
    cands: Sequence[Tuple[int, int]],
) -> object:
    """The states among `cands` the setter `site.stage.entries[last]` sets on a path that runs on to the flash stage, or
    the reason (a string) the reader does not tell. A set leaves out its state only when it is certain its path does
    not reach the flash stage: the branch `_set_sites` gives for it writes the routine counters with plain values to a
    stage that is neither the flash stage nor an entry of the table up to it, from which the path can still run on to
    the flash stage (`src/s_pl0e.c:1662-1667`, Venom's `bite_init`: `routine_2 = 2 ; routine_3 = 0 ;`, the abort
    animation 22:8, `return`; 22:7 is set below it at 1680 and plays in `bite_flash`). Any doubt keeps the state."""
    setter = site.stage.entries[last]
    fn = funcs.get(setter)
    if fn is None:
        return f"{setter} is not found"
    params = ct._params(fn)
    me = params[0] if params else ""
    on_way = site.stage.entries[: site.index + 1]
    at = _Site(site.stage, last, setter, 0, [])
    reaching = set()
    seen = set()
    for st, br in _set_sites(fn, me, consts):
        seen.add(st)
        leaves = False
        if br is not None:
            w = _writes(br, frozenset({me}), consts)
            if w and not any(v == "++" for v in w.values()):
                trail: List[str] = []
                nxt = _next_stage(funcs, tables, at, w, trail)
                # a routine of the table up to the flash stage anywhere on the way (an intermediate stage that
                # dispatches a subtable, which can step the counter on to the flash stage) keeps the state
                leaves = nxt is not None and not any(e in on_way for e in trail)
        if not leaves:
            reaching.add(st)
    missing = [st for st in cands if st not in seen]
    if missing:
        return f"{setter} sets {missing[0][0]}:{missing[0][1]} outside its own body"
    return [st for st in cands if st in reaching]


def _steps_each_call(funcs: Mapping[str, CFunc], name: str, no_hit: bool, depth: int = 0) -> bool:
    """The routine runs `pl_char_move` on the fighter on every call before the first hit: a top-level statement (or the
    condition of a top-level test) does, before any test that can leave, or a top-level call to a routine of the file
    that does. With `no_hit` (the move cleared `hit_flag` with `HIT_RESET`, `include/pl_def.h:22-24`, and no hit has
    connected before the first hitbox), a top-level `if( !pl_w->hit_flag )` whose own top level steps counts too
    (`src/s_pl22.c:2156-2157`, Sakura's `midare_run`)."""
    fn = funcs.get(name)
    if fn is None or depth > 2:
        return False
    params = ct._params(fn)
    me = params[0] if params else ""
    items = list(ct._tree(fn).items)
    for item in items:
        for m in _MOVE_RE.finditer(item.text if item.kind in ("expr", "if", "return") else ""):
            if m.group(1) == me:
                return True
        if item.kind == "expr":
            for m in ct._CALL_RE.finditer(item.text):
                if m.group(2) == "(" and m.group(1) in funcs and m.group(1) not in ct._ENGINE_CALLS:
                    if _steps_each_call(funcs, m.group(1), no_hit, depth + 1):
                        return True
        if no_hit and item.kind == "if" and re.fullmatch(r"!\s*" + re.escape(me) + r"\s*->\s*hit_flag", ct._unparen(item.text).strip()):
            inner = item.a.items if item.a is not None and item.a.kind == "block" else [item.a]
            for x in inner:
                if x is None:
                    continue
                if any(m.group(1) == me for m in _MOVE_RE.finditer(x.text if x.kind in ("expr", "if") else "")):
                    return True
                if x.kind == "return" or (x.kind in ("if", "while", "for", "do", "switch") and ct._leaves(x)):
                    break
        if item.kind == "return" or (item.kind in ("if", "while", "for", "do", "switch") and ct._leaves(item)):
            return False
    return False


def _end_next_handover(
    funcs: Mapping[str, CFunc],
    tables: Mapping[str, CTable],
    consts: Mapping[str, int],
    nxt: str,
    order: Sequence[Tuple[int, int]],
    state: Tuple[int, int],
) -> str:
    """Why an `"end_next"` flash is not read (empty when it is). The flash call ends the animation and sets none, and the
    next stage sets the next one in the call after. The model lays the next state from the tick after the end, which is
    the flash call. When the next stage sets it and returns without `pl_char_move` (`src/s_pl0b.c:1956-1968`, Captain
    America's `hstars_start`), the next state's frames come one call later than the model lays them, and the meter does
    not count the flash call: the two cancel and the timing stays. When the next stage steps in its setting call, the
    next state's frames come on the calls the model lays them on and the flash call would come off, as for `"end_same"`,
    but only if every later call steps too, and the stage after the next one is not placed by the reader: that shape is
    refused."""
    k = order.index(state)
    if k + 1 >= len(order):
        return f"the stage after the flash ({nxt}) has no next state of the move to set"
    after = order[k + 1]
    # the set comes in the next stage's first call only when it sets the animation whenever it runs; a set under a timer
    # (`src/s_pl34.c:1572-1585`, Sentinel's `hforce_fire`) comes later
    if ct.handover_by_end(funcs, nxt, after, tables, consts) != "set":
        return f"the stage after the flash ({nxt}) does not set {after[0]}:{after[1]} at once whenever it runs"
    v = ct.init_step(funcs, nxt, after, tables, consts)
    if v is None:
        return f"the stage after the flash ({nxt}) is not read to set {after[0]}:{after[1]}"
    if v.steps:
        return f"the stage after the flash ({nxt}) runs pl_char_move in the call that sets {after[0]}:{after[1]} ({v.cite})"
    return ""


def _classify(
    funcs: Mapping[str, CFunc], tables: Mapping[str, CTable], consts: Mapping[str, int], site: _Site
) -> object:
    """(trigger, flag, mask, value) of one flash site, or the reason (a string) the reader does not read its shape."""
    if not site.chain:
        return "the flash is under no test: no signal"
    inner, branch, bound = site.chain[-1]
    if inner.kind != "if" or branch != "a":
        return f"the flash is in a {inner.kind} {branch} branch"
    for node, br, b in site.chain[:-1]:
        # an outer test the reader reads: the animation did not run out (`if( pl_char_move( pl_w ) >= 0 )`, or the
        # `else` of `if( pl_char_move( pl_w ) < 0 )`)
        ge = _GE_RE.match(ct._unparen(node.text)) if node.kind == "if" else None
        end = ct._end_arg(node.text) if node.kind == "if" else None
        if not ((ge and br == "a" and ct._strip_ptr_cast(ge.group(1)).strip() in b) or (end in b and br == "b")):
            return f"an outer test the reader does not read: {node.text.strip()}"
    for x in _statements(inner.a):
        for m in _STOP_RE.finditer(x.text):
            if m.group(1) in bound:
                v = ct.evaluate(m.group(2), lambda k: consts.get(k))
                if v is None or v != 0:
                    return "the flash branch writes a non-zero stop_move_flag: the fighter animates through the freeze"
        for m in _CTR_RE.finditer(x.text):
            if (m.group(1) or m.group(2)) in bound:
                return "the flash branch writes cg_ctr"
    end = ct._end_arg(inner.text)
    if end is not None:
        if end not in bound:
            return "the end test is on another object"
        top = inner.a.items if inner.a is not None and inner.a.kind == "block" else [inner.a]
        sets = [x for x in _statements(inner.a) if x.kind == "expr" and _SET_RE.match(x.text)]
        if any(_SET_RE.match(x.text).group(1) not in bound or not any(x is t for t in top) for x in sets):
            return "the next animation is set under a further test, or on another object"
        if not sets:
            # a routine of the file called in the flash branch can set the next animation in the flash call itself,
            # which `end_next` does not lay (`src/s_pl34.c:1563`, Sentinel's `hforce_wait` runs `hforce_fire`)
            for x in _statements(inner.a):
                for m in ct._CALL_RE.finditer(x.text):
                    c = m.group(1)
                    if m.group(2) == "(" and c in funcs and c not in ct._ENGINE_CALLS and c not in FLASH_ROUTINES:
                        return f"the flash branch calls {c}, whose sets in the flash call are not read"
        return ("end_same" if sets else "end_next", "", 0, None)
    flags = [m for m in _FLAG_RE.finditer(inner.text) if m.group(1) in bound]
    if len(flags) != 1:
        return f"the test is not one frame code of the fighter: {inner.text.strip()}"
    # a term joined with `&&` other than the frame code's own can hold the flash back past the first frame with the
    # code; the one further term read is the step itself, `pl_char_move( pl_w ) >= 0` (`src/s_pl13.c:1878`, Ruby Heart's
    # `flammeile_start`), which holds on every call before the animation ends
    cond = ct._unparen(inner.text)
    spans = ct._and_terms(cond)
    if spans is None:
        return f"a test of the frame code the reader does not read: {inner.text.strip()}"
    for a, b in spans:
        term = cond[a:b]
        if any(m.group(1) in bound for m in _FLAG_RE.finditer(term)):
            continue
        ge = _GE_RE.match(ct._unparen(term.strip()))
        if not (ge and ct._strip_ptr_cast(ge.group(1)).strip() in bound):
            return f"a term of the test the reader does not read: {term.strip()}"
    plain, value, bits = ct._flag_test(inner.text, flags[0].start(), flags[0].end(), False)
    if not plain and re.fullmatch(re.escape(re.sub(r"\s+", "", flags[0].group(0))) + r"<0", re.sub(r"\s+", "", ct._unparen(inner.text))):
        # `cg_type` and `cg_prm` are `Sint8` (`include/pl_work.h:111-112`): `< 0` is the frame code's bit 7
        plain, value, bits = True, None, 0x80
    if not plain:
        return f"a test of the frame code the reader does not read: {inner.text.strip()}"
    it = ct._Interp(funcs, tables, consts, None, mark=inner)
    it.run_entry(site.stage.entries[site.index])
    if it.marks != {True}:
        return "the test is not reached after pl_char_move on every path"
    return ("type", flags[0].group(2), bits, value)


def flash_call(
    funcs: Mapping[str, CFunc],
    state_funcs: Mapping[Tuple[int, int], Sequence[str]],
    tables: Optional[Mapping[str, CTable]] = None,
    consts: Optional[Mapping[str, int]] = None,
) -> Optional[FlashCall]:
    """The call of the move's routines that starts the super freeze (see the module docstring). `state_funcs` maps each
    of the move's states, in the order the move plays them, to the routines that set it (`MoveEntry.states_for`).
    None when the reader cannot tell, or the move does not flash; `why_none` keeps the reason of the last None."""
    found = _flash_call(funcs, state_funcs, tables or {}, consts or {})
    if isinstance(found, str):
        why_none[:] = [found]
        return None
    return found


why_none: List[str] = []  # the reason of the last None `flash_call` gave


def _flash_call(
    funcs: Mapping[str, CFunc],
    state_funcs: Mapping[Tuple[int, int], Sequence[str]],
    tables: Mapping[str, CTable],
    consts: Mapping[str, int],
) -> object:
    order = list(state_funcs)
    setters = [n for st in order for n in state_funcs[st] if n in funcs]
    try:
        stages = _stages(funcs, tables, setters, [n for n in state_funcs[order[0]] if n in funcs] if order else [])
        sites: List[_Site] = []
        for stage in stages:
            for k in range(len(stage.entries)):
                _find_sites(funcs, stage, k, sites)
        if not sites:
            return "no stage of the move calls a flash routine"
        found: List[FlashCall] = []
        for site in sites:
            kind = _classify(funcs, tables, consts, site)
            if isinstance(kind, str):
                return f"{site.func}:{site.line}: {kind}"
            trigger, flag, mask, value = kind  # type: ignore[misc]
            inner, _, bound = site.chain[-1]
            # the state that plays while the stage runs: the one the latest earlier entry of the table sets
            before = [(k, st) for st in order for n in state_funcs[st] for k, e in enumerate(site.stage.entries[: site.index]) if e == n]
            if not before:
                return f"{site.func}:{site.line}: no earlier stage of {site.stage.table} sets one of the move's states"
            last = max(k for k, _ in before)
            cands = list(dict.fromkeys(st for k, st in before if k == last))
            if len(cands) > 1:
                # the setter sets more than one of the move's states: the one the flash stage plays is read from the
                # paths that run on to it, never picked by order
                reach = _states_reaching(funcs, tables, consts, site, last, cands)
                if isinstance(reach, str):
                    return f"{site.func}:{site.line}: {reach}"
                if len(reach) != 1:  # type: ignore[arg-type]
                    return (
                        f"{site.func}:{site.line}: {site.stage.entries[last]} sets more than one of the move's states on"
                        f" the paths to the flash stage: " + ", ".join(f"{g}:{a}" for g, a in (reach or cands))  # type: ignore[union-attr]
                    )
                cands = list(reach)  # type: ignore[arg-type]
            state = cands[0]
            writes = _writes(inner.a, bound, consts)
            if writes is None:
                return f"{site.func}:{site.line}: the flash branch writes a routine counter the reader does not follow"
            why: List[str] = []
            nxt = _next_stage(funcs, tables, site, writes, None, why)
            if nxt is None:
                return f"{site.func}:{site.line}: the stage after the flash is not found" + (f" ({why[0]})" if why else "")
            if trigger == "end_next":
                why = _end_next_handover(funcs, tables, consts, nxt, order, state)
                if why:
                    return f"{site.func}:{site.line}: {why}"
                found.append(FlashCall(site.func, site.line, trigger, state, flag, mask, value))
                continue
            no_hit = any(
                re.search(r"\bHIT_RESET\s*\(\s*" + re.escape(next(iter(bound), "pl_w")) + r"\s*\)", funcs[e].text)
                for e in site.stage.entries[: site.index + 1]
                if e in funcs
            )
            if not _steps_each_call(funcs, nxt, no_hit):
                return f"{site.func}:{site.line}: the stage after the flash ({nxt}) does not run pl_char_move on every call"
            if "cg_ctr" in ct._fields_written(funcs, nxt):
                return f"{site.func}:{site.line}: the stage after the flash ({nxt}) writes cg_ctr"
            found.append(FlashCall(site.func, site.line, trigger, state, flag, mask, value))
    except ct._REFUSALS as e:
        ct._refused("flash_call", e)
        return f"a routine the reader cannot follow: {e}"
    if len({f.trigger for f in found}) != 1:
        return "the move's flashes have different triggers: " + ", ".join(f"{f.cite} {f.trigger}" for f in found)
    first = min(found, key=lambda f: order.index(f.state))
    # two frame-code flashes on one state that test different codes: which frame comes first is not read here
    if len({(f.flag, f.mask, f.value) for f in found if f.state == first.state}) > 1:
        return "the move's flashes test different frame codes on one state: " + ", ".join(f.cite for f in found)
    return first
