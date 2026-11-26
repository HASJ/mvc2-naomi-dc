"""What a shot's routines say about the advantage of the hit it makes (`src/shlXX_YY.c`).

A fighter's own hit freezes both fighters for the hit stop, so the stop drops out of the advantage. A shot's hit does not
work that way, for two reasons the code shows.

`shot_owner_stop`: the damage routine gives the hit stop to the defender and to the work that hit, the shot
(`src/pl_dmg.c:183-184`). The shot's owner gets it only when the shot's `atck_flag` carries `HIT_OWNER`
(`src/pl_dmg.c:185`, `include/pl_work.h:551`), or when the shot's routine copies it to its master by hand
(`src/shl23_00.c:150-152`). A fighter in the hit stop skips its move routine (`src/pl_main.c:259-266`), so an owner without
it keeps recovering while the defender stands frozen, and the advantage is larger by the hit stop.

    ew->atck_flag = HIT_ON | HIT_SHOT ;                  ew->atck_flag = HIT_ON | HIT_SHOT | HIT_OWNER ;
        -> the owner is not frozen: False                     -> the owner is frozen with the defender: True

`shot_register_lag`: the hit check tests only the works that called `hit_work_set` in the frame and have a non-zero
`atck_flag` (`src/hit.c:58-64`, `src/hit.c:276-284`). The training snapshot shows a work's attack box as soon as its frame
has one and its `atck_flag` is not 0, registered or not (`src/dc/training_api.c:526-535`). A shot whose first call sets
the flag and an animation with an attack box on its frame 0, does not reach `hit_work_set`, and registers in its second
call shows the box one tick before the hit check can see it. The hit lands on the next call, and the defender's stun
ends one tick later. A shot whose flag is 0 after its first call shows nothing on that tick, and the reader gives None.

Both readers answer None where the code cannot be read with certainty: the row then keeps the advantage it had without
them. They read the source text through `code_timing`'s parser and interpreter.
"""

from __future__ import annotations

import re
from dataclasses import dataclass
from typing import Callable, Dict, FrozenSet, List, Mapping, Optional, Sequence, Set, Tuple

from . import code_timing as ct
from .csrc import CFunc, CTable


@dataclass(frozen=True)
class ShotHit:
    """What `compute_advantage` takes from a shot's routines. A None field leaves the answer the model had."""

    owner_stop: Optional[bool] = None  # True: the hit stop reaches the owner; False: it does not; None: not read
    lag: Optional[int] = None  # ticks between the shot's first box and the first tick the hit check sees it; None: not read
    rearm_hits: Optional[int] = None  # total hits when a single shot work re-arms itself in place
    rearm_period: Optional[int] = None  # divider period (ticks) when a counter divides ticks before a pre-dec hit-stop gate
    rearm_pre_dec: bool = False  # True for `if (--ew->hit_stop) return`, False for `if (ew->hit_stop) { ew->hit_stop--; return; }`


NO_SHOT = ShotHit()

_STAGE_RE = re.compile(r"routine_\d")  # an index that counts a work's stages: every entry of the table is the same shot
_ATCK_STORE_RE = re.compile(r"\b(\w+)\s*->\s*atck_flag\s*(\|=|&=|\^=|=(?!=))\s*([^;]*);")
_HIT_STOP_STORE_RE = re.compile(r"(\w+)\s*->\s*hit_stop\s*(?:\+=|-=|=(?!=))\s*([^;]*);")
_HIT_STOP_READ_RE = re.compile(r"^\s*\w+\s*->\s*hit_stop\s*$")
_REFUSALS = ct._REFUSALS


# ---------------------------------------------------------------------------
# The routines of one shot
# ---------------------------------------------------------------------------


def _norm(expr: str) -> str:
    return re.sub(r"\s+", "", expr)


def _callees(
    fn: CFunc, funcs: Mapping[str, CFunc], tables: Mapping[str, CTable]
) -> Tuple[Set[str], Set[str], List[Tuple[str, List[str]]]]:
    """The routines `fn` calls, split in the direct calls, the entries of the tables it indexes by a stage counter
    (`routine_0` ..: one shot's stages) and the tables it indexes by anything else (a kind of shot), each as the index it
    is read with and its entries in order (a name that is not a routine of the file stays in place, so positions hold)."""
    text = fn.text
    direct = {n for n in re.findall(r"\b([A-Za-z_]\w*)\s*\(", text) if n in funcs and n != fn.name}
    stage: Set[str] = set()
    variant: List[Tuple[str, List[str]]] = []
    local = ct._local_tables(fn)
    for name in sorted(set(re.findall(r"\b([A-Za-z_]\w*)\s*\[", text))):
        rows = local.get(name)
        if rows is None and name in tables and tables[name].rows:
            rows = tables[name].rows[0]
        if not rows:
            continue
        entries = [e.strip().lstrip("&") for e in rows]
        idx = [i for i in re.findall(rf"\b{re.escape(name)}\s*\[([^\]]*)\]", text) if i.strip()]  # `jmp[]` declares it
        if idx and all(_STAGE_RE.search(i) for i in idx):
            stage.update(e for e in entries if e in funcs)
        else:
            variant.extend((_norm(i), entries) for i in set(idx))
    return direct, stage, variant


def _closure(start: str, funcs: Mapping[str, CFunc], tables: Mapping[str, CTable]) -> Set[str]:
    seen: Set[str] = set()
    todo = [start]
    while todo:
        cur = todo.pop()
        if cur in seen or cur not in funcs:
            continue
        seen.add(cur)
        direct, stage, variant = _callees(funcs[cur], funcs, tables)
        todo.extend(direct | stage)
        todo.extend(e for _i, entries in variant for e in entries if e in funcs)
    return seen


def shot_family(funcs: Mapping[str, CFunc], anchors: Sequence[str], tables: Optional[Mapping[str, CTable]] = None) -> Optional[Set[str]]:
    """The routines of the shots that reach one of `anchors` (the routines the move's effect states name).

    From each work routine (`work_func`) that reaches an anchor, every routine it calls. A table indexed by something other
    than a stage counter holds one routine per kind of shot (`shl1b_00_jmp[ew->type]` holds a dozen): the kinds are the
    positions of its entries that reach an anchor, and every table read with the same index (`shl22_00_init_jmp[ew->type]`
    next to `shl22_00_move_jmp[ew->type]`) takes the entries at those positions. None when no work routine reaches an
    anchor, or the file's work routines cannot be read."""
    found = _family(funcs, anchors, tables)
    return None if found is None else found[0]


def _family(
    funcs: Mapping[str, CFunc], anchors: Sequence[str], tables: Optional[Mapping[str, CTable]] = None
) -> Optional[Tuple[Set[str], List[str]]]:
    """`shot_family` and the work routines it starts from."""
    tables = tables or {}
    wanted = {a for a in anchors if a in funcs}
    if not wanted:
        return None
    try:
        entries = ct._work_entries(funcs)
    except _REFUSALS as err:
        ct._refused("shot_family", err)
        return None
    reach: Dict[str, bool] = {}

    def reaches(name: str) -> bool:
        if name not in reach:
            reach[name] = name in funcs and bool(_closure(name, funcs, tables) & wanted)
        return reach[name]

    roots = [e for e in entries if reaches(e)]
    kinds: Dict[str, Set[int]] = {}  # index expression -> the positions that lead to an anchor
    for root in roots:
        for name in _closure(root, funcs, tables):
            for idx, ents in _callees(funcs[name], funcs, tables)[2]:
                kinds.setdefault(idx, set()).update(i for i, e in enumerate(ents) if reaches(e))
    out: Set[str] = set()
    todo = list(roots)
    while todo:
        cur = todo.pop()
        if cur in out or cur not in funcs:
            continue
        out.add(cur)
        direct, stage, variant = _callees(funcs[cur], funcs, tables)
        todo.extend(direct | stage)
        for idx, ents in variant:
            todo.extend(ents[i] for i in kinds.get(idx, ()) if i < len(ents))
    return (out, roots) if out else None


def _call_sites(fn: CFunc, funcs: Mapping[str, CFunc], tables: Mapping[str, CTable]) -> List[Tuple[str, List[str]]]:
    """The calls `fn` makes to routines of the file, each with its arguments: a direct call, and a call through a table
    (`jmp[ew->routine_0]( ew, ew->master_w )`), which hands the same arguments to every entry of the table."""
    text = fn.text
    local = ct._local_tables(fn)
    out: List[Tuple[str, List[str]]] = []
    for m in re.finditer(r"\b([A-Za-z_]\w*)\s*([(\[])", text):
        name, bracket = m.group(1), m.group(2)
        open_at = m.end() - 1
        if bracket == "(":
            if name not in funcs or name == fn.name:
                continue
            targets = [name]
        else:
            rows = local.get(name)
            if rows is None and name in tables and tables[name].rows:
                rows = tables[name].rows[0]
            if not rows:
                continue
            rest_at = ct._match_close(text, open_at) + 1
            rest = text[rest_at:]
            skip = len(rest) - len(rest.lstrip())
            if rest.lstrip().startswith(")"):  # `( *jmp[i] )( .. )`
                skip = len(rest) - len(rest.lstrip()[1:].lstrip())
            if not text[rest_at + skip :].startswith("("):
                continue
            open_at = rest_at + skip
            targets = [e.strip().lstrip("&") for e in rows if e.strip().lstrip("&") in funcs]
        close = ct._match_close(text, open_at)
        inner = text[open_at + 1 : close]
        args = [ct._strip_ptr_cast(a) for a in ct._split_top(inner)] if inner.strip() else []
        out.extend((t, args) for t in targets)
    return out


def _shot_names(
    funcs: Mapping[str, CFunc], family: Set[str], roots: Sequence[str], tables: Mapping[str, CTable]
) -> Dict[str, Set[str]]:
    """For each routine of the family, the names of its parameters that hold the shot's own work: the first parameter of
    a work routine (`work_func`), and each parameter a routine of the family is handed one of those names in. A local
    that holds another work (`pl_w = ew->master_w`) is not one of them."""
    bound: Dict[str, Set[str]] = {}
    for r in roots:
        first = ct._params(funcs[r])[:1]
        if first and first[0]:
            bound[r] = {first[0]}
    todo = list(bound)
    while todo:
        cur = todo.pop()
        names = bound.get(cur, set())
        for callee, args in _call_sites(funcs[cur], funcs, tables):
            if callee not in family:
                continue
            params = ct._params(funcs[callee])
            new = {p for i, p in enumerate(params) if p and i < len(args) and args[i].strip() in names}
            if new - bound.get(callee, set()):
                bound.setdefault(callee, set()).update(new)
                todo.append(callee)
    return bound


# ---------------------------------------------------------------------------
# Cause A: does the hit stop reach the shot's owner
# ---------------------------------------------------------------------------


def shot_owner_stop(
    funcs: Mapping[str, CFunc],
    anchors: Sequence[str],
    tables: Optional[Mapping[str, CTable]] = None,
) -> Optional[bool]:
    """True when the hit stop of the shot that reaches one of `anchors` reaches its owner, False when it does not.

    True when every store of `atck_flag` in the shot's routines carries `HIT_OWNER` (`src/pl_dmg.c:185`), or when a
    routine copies the shot's `hit_stop` to another work (`src/shl23_00.c:152`). False when no store carries it and no copy
    exists. None when the stores disagree (some carry it and some do not, `src/shl26_00.c:119,546`), when a store is not a
    plain assignment, when another store of `hit_stop` is not a copy, or when the routines cannot be read.

    Only a store to the shot's own work counts (`_shot_names`): the damage routine reads the flag of the work that hit
    (`src/pl_dmg.c:185`), so a store to the fighter (`pl_w->atck_flag = -128`, `src/shl30_01.c:1515`) says nothing of it."""
    found = _family(funcs, anchors, tables)
    if found is None:
        return None
    family, roots = found
    try:
        shot = _shot_names(funcs, family, roots, tables or {})
    except _REFUSALS as err:
        ct._refused("shot_owner_stop", err)
        return None
    with_owner = without = 0
    copy = False
    for name in sorted(family):
        fn = funcs[name]
        own = set(ct._params(fn)[:1]) | shot.get(name, set())
        text = fn.text
        for m in _ATCK_STORE_RE.finditer(text):
            if m.group(1) not in shot.get(name, ()):
                continue  # another work's flag
            op, expr = m.group(2), m.group(3).strip()
            if op in ("&=", "^="):
                return None  # a flag cleared or toggled: which ones the hit sees is not read
            if re.fullmatch(r"0", expr):
                continue  # a clear: the work does not attack
            if op == "=" and "HIT_OWNER" in expr:
                with_owner += 1
            elif op == "=":
                without += 1
            else:  # `|=`: a flag added to a value the reader does not follow
                if "HIT_OWNER" not in expr:
                    return None
                with_owner += 1
        for m in _HIT_STOP_STORE_RE.finditer(text):
            target, expr = m.group(1), m.group(2)
            if target in own:
                continue  # the work's own hit stop
            if _HIT_STOP_READ_RE.match(expr):
                copy = True
            else:
                return None  # a hit stop given to another work by a value the reader does not follow
    if with_owner + without == 0:
        return None
    if copy or without == 0:
        return True
    if with_owner == 0:
        return False
    return None


# ---------------------------------------------------------------------------
# Cause B: does the shot's first call register its box
# ---------------------------------------------------------------------------

_SET_KEY = f"{ct._OBJ}.#set"  # the animations the last `pl_char_set` of the first call can have set, or "?"
_REG_KEY = f"{ct._OBJ}.#reg"  # 1 once `hit_work_set` ran, None when a call the reader does not follow may have run it
_FREED_KEY = f"{ct._OBJ}.#freed"  # 1 once `work_free` ran on the work
_UNKNOWN = "?"
_DOT_FIELD_RE = re.compile(r"^\s*([A-Za-z_]\w*)\s*->\s*([A-Za-z_]\w*(?:\s*\.\s*[A-Za-z_]\w*)+)\s*$")


class _RegInterp(ct._Interp):
    """The interpreter of `code_timing`, also following which animation the work holds and whether it registered."""

    def __init__(self, *args, family: Set[str], text: str = "", level: Optional[int] = None, master_team_type: Optional[int] = None, **kw):
        super().__init__(*args, **kw)
        self.family = family
        self.text = text
        self.level = level
        self.master_team_type = master_team_type
        self.sites: Dict[str, List[List[str]]] = {}
        self._hits: Dict[str, bool] = {}
        self.visited: Set[str] = set()

    def reaches(self, name, stack=()):
        """The entries of a table indexed by a value the run does not know are the ones of the shot being read."""
        return name in self.family

    def lookup_in(self, st, fr, name):
        v = super().lookup_in(st, fr, name)
        if v is not None:
            return v
        m = ct._LV_RE.match(name)
        if m and fr.bind.get(m.group(1)) != ct._OBJ:
            fld = m.group(2)
            if fld == "atck_level" and self.level is not None:
                return self.level
            if fld == "team_type" and self.master_team_type is not None:
                return self.master_team_type
        return None

    def assign(self, text, states, fr):
        states = super().assign(text, states, fr)
        parts = ct._split_assign(text)
        if len(parts) < 2:
            return states
        *lhs, rhs = parts
        for s in states:
            for lv, op in lhs:
                if op:
                    continue
                if self.level is not None:
                    mlv = ct._LV_RE.match(lv)
                    if mlv and fr.bind.get(mlv.group(1)) == ct._OBJ and mlv.group(2) == "atck_level":
                        if s.env.get(f"{ct._OBJ}.atck_level") is None and re.search(r"->\s*atck_level\b", rhs):
                            s.env[f"{ct._OBJ}.atck_level"] = self.level
                m = _DOT_FIELD_RE.match(lv)
                if not m or fr.bind.get(m.group(1)) != ct._OBJ:
                    continue
                key = f"{ct._OBJ}.{re.sub(r'\s+', '', m.group(2))}"
                s.env[key] = self.value(rhs, s, fr)
        return states

    def _arg_val(self, expr: str, st, fr) -> Optional[int]:
        v = self.value(expr, st, fr)
        if v is not None:
            return v
        m = _DOT_FIELD_RE.match(expr)
        if m and fr.bind.get(m.group(1)) == ct._OBJ:
            return st.env.get(f"{ct._OBJ}.{re.sub(r'\s+', '', m.group(2))}")
        return None

    # -- the calls that hand a table row to a routine ------------------------------

    def call_func(self, name, args, states, fr):
        self.visited.add(name)
        self.sites.setdefault(name, []).append(list(args))
        return super().call_func(name, args, states, fr)

    def candidates(self, g, a: str, st, fr) -> object:
        """The animations a `pl_char_set( ew, g, a )` can set: one, or the column of a table row the routine was handed."""
        group = self._arg_val(g, st, fr)
        anim = self._arg_val(a, st, fr)
        if group is not None and anim is not None:
            return frozenset({(group, anim)})
        m = re.match(r"^\s*(\w+)\s*->\s*(\w+)\s*$", a)
        if group is None or m is None:
            return _UNKNOWN
        param, field_name = m.groups()
        names = ct._params(fr.fn)
        if param not in names:
            return _UNKNOWN
        sites = self.sites.get(fr.name)
        if not sites:
            return _UNKNOWN
        out: Set[Tuple[int, int]] = set()
        for args in sites:
            if names.index(param) >= len(args):
                return _UNKNOWN
            values = _table_column(self.text, args[names.index(param)], field_name, lambda t: self.consts.get(t.strip()))
            if values is None:
                return _UNKNOWN
            out.update((group, v) for v in values)
        return frozenset(out) if out else _UNKNOWN

    def engine_call(self, name, args, states, fr, line):
        out = super().engine_call(name, args, states, fr, line)
        if name in ("pl_char_set", "pl_char_set2") and args and fr.bind.get(args[0].strip()) == ct._OBJ and len(args) > 2:
            for s, t in zip(states, out):
                t.env[_SET_KEY] = self.candidates(args[1], args[2], s, fr)
        return out

    # -- hit_work_set ----------------------------------------------------------------

    def runs_hit_work_set(self, name: str, stack: Tuple[str, ...] = ()) -> Optional[bool]:
        """Does a routine of the repository (outside the file) call `hit_work_set`, directly or through its calls?
        Read from the text between its head and the next definition, which holds more than the body, never less. None
        when the repository's index cannot be built: the reader then cannot say."""
        if name in self._hits:
            return self._hits[name]
        if name in stack:
            return False
        idx = ct._repo_cache.get(str(ct.SOURCE_ROOT))
        if idx is None:
            ct._repo_touches(name)
            idx = ct._repo_cache.get(str(ct.SOURCE_ROOT))
        if idx is None:
            return None
        defs = idx.defs.get(name)
        found = False
        for _params, body, _macro in defs or ():
            if re.search(r"\bhit_work_set\b", body) or any(
                c != name and c in idx.defs and self.runs_hit_work_set(c, stack + (name,))
                for c in re.findall(r"\b([A-Za-z_]\w*)\s*\(", body)
            ):
                found = True
                break
        if not stack:
            self._hits[name] = found
        return found

    def opaque(self, name, args, states, fr):
        on_obj = any(fr.bind.get(a.strip()) == ct._OBJ for a in args)
        if on_obj and name == "work_free":  # the work goes back to the pool (`src/hit_work.c:174`): the shot is gone
            out = []
            for s in states:
                t = s.copy()
                t.env[_FREED_KEY] = 1
                out.append(t)
            states = self.uniq(out)
        if on_obj and (name == "hit_work_set" or self.runs_hit_work_set(name) is not False):
            value = 1 if name == "hit_work_set" else None
            out = []
            for s in states:
                t = s.copy()
                if t.env.get(_REG_KEY) != 1:
                    t.env[_REG_KEY] = value
                out.append(t)
            states = self.uniq(out)
        return super().opaque(name, args, states, fr)


_STRUCT_RE = r"typedef\s+struct\s+\w*\s*\{{([^}}]*)\}}\s*{name}\s*;"


def _table_column(text: str, arg: str, field_name: str, lookup: Callable[[str], Optional[int]]) -> Optional[List[int]]:
    """The values of `field_name` in the table a routine was handed as `&table[i]` (every row, since `i` is not known).
    None when the argument is not that, the table is not a table of one structure in `text`, or a value is not a number."""
    m = re.match(r"^\s*&\s*(\w+)\s*\[.*\]\s*$", arg, re.S)
    if m is None:
        return None
    table = m.group(1)
    head = re.search(rf"\b(\w+)\s+{re.escape(table)}\s*\[[^\]]*\]\s*=\s*\{{", text)
    if head is None:
        return None
    struct = re.search(_STRUCT_RE.format(name=re.escape(head.group(1))), text)
    if struct is None:
        return None
    fields: List[str] = []
    for decl in struct.group(1).split(";"):
        decl = decl.strip()
        if decl:
            fields.extend(f.strip().lstrip("*") for f in decl.split(None, 1)[1].split(","))
    if field_name not in fields:
        return None
    start = head.end() - 1
    try:
        close = ct._match_close(text, start)
    except _REFUSALS:
        return None
    rows = [r.strip() for r in ct._split_top(text[start + 1 : close])]
    out: List[int] = []
    for row in rows:
        if not row:
            continue
        if not (row.startswith("{") and row.endswith("}")):
            return None
        cells = [c.strip() for c in ct._split_top(row[1:-1]) if c.strip()]
        if len(cells) != len(fields):
            return None
        v = ct.evaluate(cells[fields.index(field_name)], lookup)
        if v is None:
            return None
        out.append(v)
    return out or None


def shot_register_lag(
    funcs: Mapping[str, CFunc],
    anchors: Sequence[str],
    boxed: Callable[[int, int], Optional[bool]],
    tables: Optional[Mapping[str, CTable]] = None,
    consts: Optional[Mapping[str, int]] = None,
    text: str = "",
) -> Optional[int]:
    """The ticks between the first box of the shot that reaches one of `anchors` and the first tick the hit check sees it.

    The hit check skips a work whose `atck_flag` is 0 (`src/hit.c:60`), and the frame meter shows only a work whose
    `atck_flag` is not 0 (`src/dc/training_api.c:526,535,541`). So the box counts from the first tick on which the work
    has both the flag and a box, and the reader follows the flag (`O.atck_flag`, a number from the `HIT_` names of
    `include/pl_work.h`) along with the animation and the registration.

    Runs the shot's first call (the work's routine with every field zero, as `effect_init_step` does: `work_get` clears
    the work). 0 when every path that sets an animation reaches `hit_work_set` and leaves the flag set. 1 when every such
    path leaves the flag set without registering, every animation it can set has an attack box on its first tick
    (`boxed(group, anim)` says so; a table row's `char_no` gives all of its rows), and the second call registers the
    shot with the flag still set on every path that keeps the work in its stage (`_second_call`). None for every other
    case: a flag that is 0 or not known after the first call (the box comes on a later tick, whose registration is not
    read: `src/shl17_00.c:198`), a second call that does not register (`src/shl17_04.c:148-166`), paths that disagree,
    an animation without a box on frame 0, an animation the reader cannot place, a call it cannot follow, a missing file.
    Every work routine of the shot must give the same answer: a family that holds a work that only shows (the setter
    picks one of two, `src/shl17_04.c:15-20`) gives None.

    `text` is the stripped source of the file (the structure a table of rows is made of), `consts` the names the routines
    use for numbers (`Char_Effect`)."""
    family = shot_family(funcs, anchors, tables)
    if family is None:
        return None
    names = dict(_hit_defines())
    names.update(consts or {})
    try:
        entries = ct._work_entries(funcs)
        verdicts: Set[int] = set()
        for entry, setters in entries.items():
            if entry not in family:
                continue
            assigned: Set[str] = set()
            for setter in setters:
                assigned |= ct._fields_written(funcs, setter)
            it = _RegInterp(funcs, tables, names, None, zero=True, unknown_fields=sorted(assigned), family=family, text=text)
            finals = [s for s in it.run_entry(entry) if _SET_KEY in s.env and not s.env.get(_FREED_KEY)]
            for s in finals:  # a path that sets no animation, or frees the work, shows no box: the shot is not made on it
                reg = s.env.get(_REG_KEY, 0)
                animations = s.env[_SET_KEY]
                if reg is None or not _flag_set(it, s):
                    return None
                if reg == 1:
                    verdicts.add(0)
                    continue
                if animations == _UNKNOWN:
                    return None
                flags = {boxed(g, a) for g, a in animations}
                if flags != {True} or not _second_call(it, entry, s):
                    return None
                verdicts.add(1)
    except _REFUSALS as err:
        ct._refused("shot_register_lag", err)
        return None
    return verdicts.pop() if len(verdicts) == 1 else None


_FLAG_FIELD = "atck_flag"
_STAGE_FIELD_RE = re.compile(r"^routine_\d$")
_hit_names: Dict[str, Dict[str, int]] = {}


def _hit_defines() -> Dict[str, int]:
    """The `HIT_` flags of `include/pl_work.h:551-558` (`HIT_ON 0x40`, `HIT_SHOT 0x02`, ..), by which the routines set
    `atck_flag`. Empty when the header cannot be read: a flag set by name is then not known and the reader gives None."""
    key = str(ct.SOURCE_ROOT)
    if key not in _hit_names:
        try:
            text = (ct.SOURCE_ROOT / "include" / "pl_work.h").read_text(encoding="utf-8", errors="replace")
        except OSError:
            text = ""
        _hit_names[key] = {k: v for k, v in ct.parse_defines(text).items() if k.startswith("HIT_")}
    return _hit_names[key]


def _field(it: "_RegInterp", s: ct._State, field_name: str) -> Optional[int]:
    """The value a field of the shot's work holds at the end of a path: the one the run stored, else 0 for a field
    `work_get` cleared and nothing wrote, else None."""
    key = f"{ct._OBJ}.{field_name}"
    if key in s.env:
        return s.env[key]
    return None if field_name in it.unknown_fields else 0


def _flag_set(it: "_RegInterp", s: ct._State) -> bool:
    v = _field(it, s, _FLAG_FIELD)
    return v is not None and v != 0


def _second_call(it: "_RegInterp", entry: str, first: ct._State) -> bool:
    """Does the call after the first register the shot with its flag set? The work's routine runs again from the values
    the first call left. A path that moves the work to another stage (`routine_0 = 2` off the screen,
    `src/shl00_00.c:110-113,144`) or frees it (`work_free`, `src/shl36_03.c:127-135`) ends the flight on that tick and
    is left out. True when at least one path stays in its
    stage and every such path reaches `hit_work_set` with the flag set (`src/shl00_00.c:125`). A stage the reader cannot
    follow gives False, and so does a call it cannot run (the caller then gives None)."""
    stages = sorted(
        {k[len(ct._OBJ) + 1 :] for k in first.env if k.startswith(ct._OBJ + ".") and _STAGE_FIELD_RE.match(k[len(ct._OBJ) + 1 :])}
        | {f for f in it.unknown_fields if _STAGE_FIELD_RE.match(f)}
    )
    before = {f: _field(it, first, f) for f in stages}
    if any(v is None for v in before.values()):
        return False
    env = {k: v for k, v in first.env.items() if k not in (_REG_KEY, _SET_KEY)}
    staying = 0
    for s in it.run_entry(entry, ct._State(env)):
        after = {f: _field(it, s, f) for f in stages}
        after.update(
            {k[len(ct._OBJ) + 1 :]: v for k, v in s.env.items() if k.startswith(ct._OBJ + ".") and _STAGE_FIELD_RE.match(k[len(ct._OBJ) + 1 :])}
        )
        if s.env.get(_FREED_KEY):
            continue  # the work was freed (`src/shl36_03.c:127-135`)
        if any(v is None for v in after.values()):
            return False
        if any(after[f] != before.get(f, 0) for f in after):
            continue  # the work moved to another stage
        staying += 1
        if s.env.get(_REG_KEY, 0) != 1 or not _flag_set(it, s):
            return False
    return staying > 0


# ---------------------------------------------------------------------------
# Cause C: the shot's own attack row (`ew->atck_no`)
# ---------------------------------------------------------------------------


def shot_atck_no(
    funcs: Mapping[str, CFunc],
    anchors: Sequence[str],
    target_anim: Optional[Tuple[int, int]] = None,
    level: Optional[int] = None,
    tables: Optional[Mapping[str, CTable]] = None,
    consts: Optional[Mapping[str, int]] = None,
    text: str = "",
) -> Optional[int]:
    """The `atck_no` a shot's first call writes to its own work (`ew->atck_no = ...`), when every path that sets
    `target_anim` (or any animation when `target_anim` is None) agrees on one positive integer and no routine of the
    shot's family later writes another value (`src/shl34_04.c:92`).

    Follows `ew->atck_level` and `pl_w->atck_level` from `level`, and `pl_w->team_type = 0` (normal match, not
    Variable Counter `team_type == 3`, `src/shl35_01.c:89`). None when paths disagree, a path leaves `atck_no`
    unset or unknown, a later routine overwrites `atck_no`, or the routine cannot be read."""
    found = _family(funcs, anchors, tables)
    if found is None:
        return None
    family, roots = found
    names = dict(_hit_defines())
    names.update(consts or {})
    try:
        entries = ct._work_entries(funcs)
        shot_params = _shot_names(funcs, family, roots, tables or {})
        verdicts: Set[int] = set()
        visited: Set[str] = set(entries)
        for entry, setters in entries.items():
            if entry not in family:
                continue
            visited.add(entry)
            assigned: Set[str] = set()
            for setter in setters:
                assigned |= ct._fields_written(funcs, setter)
            init_env: Dict[str, Optional[int]] = {}
            if level is not None:
                init_env[f"{ct._OBJ}.atck_level"] = level
            it = _RegInterp(
                funcs, tables, names, None,
                zero=True, unknown_fields=sorted(assigned), family=family, text=text,
                level=level, master_team_type=0,
            )
            finals = [s for s in it.run_entry(entry, ct._State(init_env)) if _SET_KEY in s.env and not s.env.get(_FREED_KEY)]
            visited |= it.visited
            if target_anim is not None:
                matched = [
                    s for s in finals
                    if s.env[_SET_KEY] == _UNKNOWN or target_anim in s.env[_SET_KEY]
                ]
                if matched:
                    finals = matched
            for s in finals:
                key = f"{ct._OBJ}.atck_no"
                if key not in s.env:
                    return None
                v = s.env[key]
                if v is None or v <= 0:
                    return None
                verdicts.add(v)
        if len(verdicts) != 1:
            return None
        verdict = next(iter(verdicts))
        # Refuse if any routine in `family` outside the first call later writes a different or dynamic `atck_no` (e.g. `shl34_04.c:92`)
        atck_write_re = re.compile(r"\b(\w+)\s*->\s*atck_no\s*=(?!=)\s*([^;]+);")
        for fn_name in sorted(family - visited):
            own = shot_params.get(fn_name, set())
            if not own:
                continue
            for m in atck_write_re.finditer(funcs[fn_name].text):
                if m.group(1) not in own:
                    continue
                rhs = m.group(2).strip()
                val = ct.evaluate(rhs, lambda n: names.get(n))
                if val is None or val != verdict:
                    return None
    except _REFUSALS as err:
        ct._refused("shot_atck_no", err)
        return None
    return verdict


# ---------------------------------------------------------------------------
# Cause D: a shot work that re-arms itself in place (`hit_flag` reset on a counter)
# ---------------------------------------------------------------------------

_REARM_RESET_RE = re.compile(r"\bHIT_RESET\s*\(\s*(\w+)\s*\)|\b(\w+)\s*->\s*hit_flag\s*=\s*(?:\w+\s*->\s*atck_attr\s*=\s*)?0\b")
_HIT_STOP_POST_RE = re.compile(r"if\s*\(\s*(\w+)\s*->\s*hit_stop\s*\)\s*\{\s*\1\s*->\s*hit_stop\s*--\s*;\s*return\s*;\s*\}")
_HIT_STOP_PRE_RE = re.compile(r"if\s*\(\s*(\w+)\s*->\s*hit_stop\s*\)\s*\{[^}]*if\s*\(\s*--\s*\1\s*->\s*hit_stop\s*\)\s*return\s*;")
_DIVIDER_RE = re.compile(r"!\s*\(\s*([^;=]+?)\s*\+=\s*(0[xX][0-9a-fA-F]+|\d+)\s*\)")


def _counter_in(text: str) -> Optional[Tuple[str, str]]:
    """Find a decremented counter `(expr, field_name)` inside a hit_flag re-arm block."""
    m = re.search(r"--\s*((?:[A-Za-z_]\w*\s*\([^)]*\)|[A-Za-z_]\w*)\s*->\s*([A-Za-z_]\w*(?:\s*\[\s*\d+\s*\])?))", text)
    if not m:
        m = re.search(r"((?:[A-Za-z_]\w*\s*\([^)]*\)|[A-Za-z_]\w*)\s*->\s*([A-Za-z_]\w*(?:\s*\[\s*\d+\s*\])?))\s*--", text)
    if not m:
        return None
    return re.sub(r"\s+", "", m.group(1)), re.sub(r"\s+", "", m.group(2))


def _initial_counter(
    field_name: str,
    funcs: Mapping[str, CFunc],
    family: Set[str],
    setters: Sequence[str],
    aux_texts: Sequence[str],
) -> Optional[int]:
    """The initial positive integer stored into `field_name` by the shot's init/setter (or its charge helper in `pls*.c`)."""
    pat = re.compile(rf"->\s*{re.escape(field_name)}\s*=\s*(0[xX][0-9a-fA-F]+|\d+)\s*;")
    vals: Set[int] = set()
    for name in sorted(family):
        for m in pat.finditer(funcs[name].text):
            vals.add(int(m.group(1), 0))
    if len(vals) == 1:
        v = next(iter(vals))
        return v if v > 1 else None
    if vals:
        return None
    # Check setter copying from master's local work (`ew->obj_flag = lw->charge_lv`, `src/shl1c_01.c:19`)
    copy_pat = re.compile(rf"->\s*{re.escape(field_name)}\s*=\s*\w+\s*->\s*([A-Za-z_]\w*)\s*;")
    src_fields: Set[str] = set()
    for sname in setters:
        if sname in funcs:
            for m in copy_pat.finditer(funcs[sname].text):
                src_fields.add(m.group(1))
    if len(src_fields) != 1:
        return None
    sf = next(iter(src_fields))
    aux_pat = re.compile(rf"->\s*{re.escape(sf)}\s*=\s*(0[xX][0-9a-fA-F]+|\d+)\s*;")
    for txt in aux_texts:
        for m in aux_pat.finditer(txt):
            v = int(m.group(1), 0)
            if v > 1:
                vals.add(v)
    return next(iter(vals)) if len(vals) == 1 else None


def shot_rearm(
    funcs: Mapping[str, CFunc],
    anchors: Sequence[str],
    tables: Optional[Mapping[str, CTable]] = None,
    aux_texts: Sequence[str] = (),
) -> Optional[Tuple[int, int, bool]]:
    """`(hits, period, pre_dec)` when a shot work re-arms itself in place on `ew->hit_flag` with a fixed hit count and
    hit-stop cadence (`src/shl23_00.c:215,240-254`, `src/shl1c_01.c:19,109-139`, `src/shl36_00.c:121,160-194`).

    `pre_dec` False (`period` 0): `if (ew->hit_stop) { ew->hit_stop--; return; }` gates the re-arm -> cadence is
    `hit_stop + 1`. `pre_dec` True (`period` > 0): an overflow divider `+= STEP` clears `hit_flag` every `period`
    ticks before `if (ew->hit_stop) { ... if (--ew->hit_stop) return; }` -> cadence is `max(period, hit_stop)`.
    None when the shot does not match either proven pattern."""
    found = _family(funcs, anchors, tables)
    if found is None:
        return None
    family, roots = found
    try:
        entries = ct._work_entries(funcs)
        shot_params = _shot_names(funcs, family, roots, tables or {})
    except _REFUSALS:
        return None
    setters = [s for e, ss in entries.items() if e in family for s in ss]
    rearm_hits: Optional[int] = None
    rearm_period = 0
    rearm_pre_dec = False
    found_rearm = False
    for name in sorted(family):
        fn = funcs[name]
        own = shot_params.get(name, set())
        if not own:
            continue
        try:
            tree = ct._tree(fn)
        except _REFUSALS:
            continue
        for node in ct._walk(tree):
            if node.kind != "if":
                continue
            cond = re.sub(r"\s+", "", node.text)
            if not any(cond == f"{p}->hit_flag" or cond == f"({p}->hit_flag)" for p in own):
                continue
            body = ct._node_text(node.a)
            rm = _REARM_RESET_RE.search(body)
            if not rm or (rm.group(1) or rm.group(2)) not in own:
                continue
            ctr = _counter_in(body)
            if ctr is None:
                return None
            hits = _initial_counter(ctr[1], funcs, family, setters, aux_texts)
            if hits is None:
                return None
            div_m = _DIVIDER_RE.search(body)
            period = 0
            if div_m:
                step_val = int(div_m.group(2), 0)
                if step_val <= 0 or (1 << 32) % step_val != 0:
                    return None
                period = (1 << 32) // step_val
            # Check hit-stop gate in `name` or its caller in `family`
            gate_texts = [fn.text] + [
                funcs[c].text for c in sorted(family)
                if c != name and any(t == name for t, _a in _call_sites(funcs[c], funcs, tables or {}))
            ]
            has_post = any(_HIT_STOP_POST_RE.search(gt) for gt in gate_texts)
            has_pre = any(_HIT_STOP_PRE_RE.search(gt) for gt in gate_texts)
            if has_post and not period and not has_pre:
                pre_dec = False
            elif has_pre and period > 0 and not has_post:
                pre_dec = True
            else:
                return None
            if found_rearm and (rearm_hits, rearm_period, rearm_pre_dec) != (hits, period, pre_dec):
                return None
            rearm_hits, rearm_period, rearm_pre_dec = hits, period, pre_dec
            found_rearm = True
    return (rearm_hits, rearm_period, rearm_pre_dec) if found_rearm and rearm_hits is not None else None
