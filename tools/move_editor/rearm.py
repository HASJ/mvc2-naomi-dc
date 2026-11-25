"""Where a normal's last hit lands when its move routine re-arms the attack on an animation mark.

An attack hits only while its `hit_flag` is clear (`src/hit.c:60`), and a hit sets it (`src/hit.c:147`). Nothing in the
engine clears it again during a normal: the move routine does, with `HIT_RESET( pl_w )` (`include/pl_def.h:22-26`) or the
same statements written out (`pl_w->hit_flag = pl_w->atck_attr = 0 ;`, `src/s_pl00.c:650`). Many normals do it when the
animation's current frame carries a mark, and set a new `atck_no` with its own hit stop, stun and reaction:

    case 1:                                                 (src/s_pl00.c:645-653, Ryu's standing MK)
        if( pl_char_move( pl_w ) < 0 ){ ... return ; }
        if( pl_w->cg_type ){
            pl_w->cg_type = 0 ;
            pl_w->atck_no = pl00_at_stand_mk_2 ;
            pl_w->hit_flag = pl_w->atck_attr = 0 ; ...

`pl_char_move` loads a row's `cg_prm` .. `cg_rival` only when it moves on to that row (`src/pl_char.c:97-111`), so a
routine that clears the mark sees it once, in the call the row starts. A test after `pl_char_move` re-arms on the row's
first tick; a test before it (`src/s_pl34.c:773-778`) sees the row one call later.

`normal_rearm` reads the re-arms from `src/s_plXX.c`. It runs the character's attack set routine (`TBL_ATCK_SET`, called
by `nml_atck_set`, `src/pl_act.c:1029-1037`) from what `pl_nml_atck_ck` sets (`src/pl_act.c:212-217`, `:224`,
`atck_type_set` `:280-294`), the stick included (`atck_lever`, `:213`), so the branch of the normal or of its command
version is the one that runs. Then it runs the attack routine (`TBL_ATCK`, the entry after it in `plXX_tbl`) from what
the set routine leaves, again from what each run leaves, and watches every `HIT_RESET`. It uses `code_timing`'s
statement reader and path runner. A reset it cannot tie to a mark, a mark test of a shape it does not read, a condition
it cannot decide on the way, or a routine it cannot follow gives None.

`last_hit` places the last hit on the animation: the last re-arm that an attack box follows before the next one.
`advantage` gives a page row's advantage from it, or None when the rule does not apply (the row keeps today's).
"""

from __future__ import annotations

import re
from pathlib import Path
from typing import Dict, List, Mapping, NamedTuple, Optional, Sequence, Tuple, Union

from . import code_timing as ct
from . import frame_data as fd
from .csrc import CFunc, CTable

# `pl_stance` (`include/pl_def.h:7-9`).
STANCE = {"STANCE_STAND": 0, "STANCE_CROUCH": 1, "STANCE_AIR": 2}

# What `pl_nml_atck_ck` leaves for each normal group (the `Char_*` group of `plXX_atck_set`'s branches): `pl_stance`
# (`atck_type_set`, `src/pl_act.c:283-290`), `atck_pk` (`:214-215`) and `atck_type` (`:285-292`: 0 on the ground, 1 in a
# jump; a super jump's 2 and a dash's 3 are not the page's normals).
NML_GROUPS: Dict[int, Tuple[int, int, int]] = {
    7: (0, 0, 0),  # standing punch
    8: (0, 1, 0),  # standing kick
    9: (1, 0, 0),  # crouching punch
    10: (1, 1, 0),  # crouching kick
    11: (2, 0, 1),  # jumping punch
    12: (2, 1, 1),  # jumping kick
}

unknown_log: List[Tuple[str, str]] = []  # (routine, why) of every answer that was None

_PASSES = 8  # runs of the attack routine, each from what the one before left, before the reader gives up

_RESET_RE = re.compile(r"^\s*(?:HIT_RESET\s*\(\s*pl_w\s*\)|pl_w->hit_flag\s*=(?!=)(?:[^;]*=)?\s*0\s*)\s*$")
# `pl_w->cg_prm = 0`: a routine that clears the row's prm (`src/s_pl38.c:371-372`), see `normal_prm_clear`
_PRM_CLEAR_RE = re.compile(r"^\s*pl_w->cg_prm\s*=\s*0\s*$")
_FIELD_RE = re.compile(r"pl_w->cg_(type|flag1|prm)\b|HI_BYTE\(\s*pl_w->cg_rival\s*\)")
_NUM = r"(0[xX][0-9a-fA-F]+|\d+)[uUlL]*"


class Rearm(NamedTuple):
    """One re-arm of a normal's attack routine."""

    signal: str  # the frame field the routine tests: "type", "flag1", "prm" or "rival" (the high byte of `rival`)
    mask: int  # the bits of that field the test reads: N of `field & N`, 0xff for the field alone
    atck: Union[int, str, None]  # the `atck_no` it sets; "signal" for `atck_no = field`; None: it leaves `atck_no`
    late: int  # 1 when the routine tests the mark before its `pl_char_move`: it re-arms one call after the row starts
    line: int
    func: str
    values: Optional[Tuple[int, ...]] = None  # the test is `field == N` or a `case N:` of `switch( field )`: the values

    def fires(self, frame) -> bool:
        """Does a row with this frame make the routine re-arm here."""
        v = field_value(frame, self.signal)
        return v in self.values if self.values is not None else bool(v & self.mask)

    @property
    def cite(self) -> str:
        return f"{self.func}:{self.line}"


def field_value(frame, signal: str) -> int:
    """The value a frame gives the field the routine tests (`src/pl_char.c:9`: `CG( pl_w )` is the row from `cg_prm` on)."""
    if signal == "type":
        return frame.ftype & 0xFF
    if signal == "flag1":
        return frame.flag1 & 0xFF
    if signal == "prm":
        return frame.prm & 0xFF
    return (frame.rival >> 8) & 0xFF  # HI_BYTE( pl_w->cg_rival )


# ---------------------------------------------------------------------------
# The re-arm sites of a file
# ---------------------------------------------------------------------------


class _Site(NamedTuple):
    node: object  # the statement the run is watched at: the `if` that tests the mark, or the reset itself
    func: str
    line: int
    rearm: Optional[Rearm]  # None: a reset the reader does not tie to a mark (reaching it gives None)
    others: Tuple[str, ...] = ()  # the terms of the test besides the mark, joined to it by `&&`


def _squeeze(text: str) -> str:
    t = re.sub(r"\s+", "", text)
    while t.startswith("(") and ct._match_close(t, 0) == len(t) - 1:
        t = t[1:-1]
    return t


_FIELD = r"(?:pl_w->cg_(type|flag1|prm)|HI_BYTE\(pl_w->cg_rival\))"


def _mark_term(term: str) -> Optional[Tuple[str, int, Optional[Tuple[int, ...]]]]:
    """(signal, mask, values) of a test term that is a mark: the field alone, `field & N` or `field == N`. None for any
    other shape (a negation, another comparison, arithmetic)."""
    t = _squeeze(term)
    m = re.fullmatch(_FIELD, t)
    if m:
        return (m.group(1) or "rival"), 0xFF, None
    m = re.fullmatch(_FIELD + "&" + _NUM, t)
    if m:
        bits = int(m.group(2), 0)
        return ((m.group(1) or "rival"), bits, None) if bits else None
    m = re.fullmatch(_FIELD + "==" + _NUM, t)
    if m:
        return (m.group(1) or "rival"), 0xFF, (int(m.group(2), 0),)
    return None


def _field_text(signal: str) -> str:
    return "HI_BYTE(pl_w->cg_rival)" if signal == "rival" else f"pl_w->cg_{signal}"


def _flat(n) -> List:
    """The statements of a branch: a block's items, or the one statement."""
    if n is None:
        return []
    return list(n.items) if n.kind == "block" else [n]


def _rearm_of(
    items: Sequence, mark: Tuple[str, int, Optional[Tuple[int, ...]]], consts: Mapping[str, int], func: str, line: int
) -> Optional[Rearm]:
    """The re-arm a mark's branch makes, from its statements: the `atck_no` it sets at its top level, and the clear of the
    mark (`field = 0`, or `field &= N` without the tested bits, `src/s_pl37.c:725`). None when the branch does not clear
    the mark (it would re-arm on every call of the row), clears it before it reads it, or sets `atck_no` inside a further
    test."""
    signal, mask, values = mark
    field = _field_text(signal)
    atck: Union[int, str, None] = None
    read_at = cleared_at = -1
    for k, it in enumerate(items):
        if it.kind != "expr":
            if any(s.kind == "expr" and re.search(r"\bpl_w->atck_no\s*=(?!=)", s.text) for s in ct._walk(it)):
                return None
            continue
        for part in ct._split_top(it.text, ","):
            t = _squeeze(part)
            if t == field + "=0":
                cleared_at = k
            m = re.fullmatch(re.escape(field) + "&=" + _NUM, t)
            if m and values is None and not int(m.group(1), 0) & mask:
                cleared_at = k
            m = re.fullmatch(r"pl_w->atck_no=(.+)", t)
            if m:
                rhs = m.group(1)
                if rhs == field:
                    atck, read_at = "signal", k
                elif _FIELD_RE.search(rhs):
                    return None
                else:
                    v = ct.evaluate(rhs, lambda n: consts.get(n))
                    if v is None:
                        return None
                    atck = v
    if cleared_at < 0 or (read_at >= 0 and cleared_at < read_at):
        return None
    return Rearm(signal, mask, atck, 0, line, func, values)


def _scan(n, func: str, consts, chain: List, out: List[_Site], pattern=_RESET_RE) -> None:
    for i, child in enumerate(n.items):
        _scan_one(child, func, consts, chain + [(n, i)], out, pattern)
    for part in (n.a, n.b):
        if part is not None:
            _scan_one(part, func, consts, chain + [(n, part)], out, pattern)


def _scan_one(n, func, consts, chain, out, pattern=_RESET_RE) -> None:
    if n.kind == "expr" and pattern.match(n.text):
        out.append(_site_of(n, func, consts, chain))
        return
    _scan(n, func, consts, chain, out, pattern)


def _site_of(reset, func: str, consts, chain: List) -> _Site:
    unknown = _Site(reset, func, reset.line, None)
    # `if( !mark ) break ;` above the reset in the same statement list (`src/s_pl10.c:561-564`)
    parent, idx = chain[-1] if chain else (None, None)
    if parent is not None and parent.kind == "block" and isinstance(idx, int):
        for k in range(idx - 1, -1, -1):
            it = parent.items[k]
            if it.kind in ("case", "default", "label"):
                break
            if it.kind == "if" and it.b is None and [s.kind for s in _flat(it.a)] in (["break"], ["return"]):
                t = _squeeze(it.text)
                mark = _mark_term(t[1:]) if t.startswith("!") else None
                if mark is None or mark[2] is not None:
                    return unknown
                r = _rearm_of(_tail(parent.items, k + 1), mark, consts, func, it.line)
                return _Site(it, func, it.line, r) if r else unknown
            if it.kind != "expr":
                break
    # a `case N:` of a `switch( field )` (`src/s_pl20.c:621-631`)
    if len(chain) >= 2 and parent is not None and parent.kind == "block" and chain[-2][0].kind == "switch":
        sw = chain[-2][0]
        labels = []
        for k in range(idx - 1, -1, -1):
            it = parent.items[k]
            if it.kind in ("case", "default"):
                labels.append(it)
            elif labels or it.kind not in ("expr", "empty"):
                break
        mark = _mark_term(sw.text)
        if not labels or mark is None or mark[1] != 0xFF or mark[2] is not None or any(lb.kind == "default" for lb in labels):
            return unknown
        values = tuple(ct.evaluate(lb.text, lambda n: consts.get(n)) for lb in labels)
        if any(v is None for v in values):
            return unknown
        start = parent.items.index(labels[0]) + 1
        r = _rearm_of(_tail(parent.items, start), (mark[0], 0xFF, tuple(sorted(values))), consts, func, sw.line)
        return _Site(sw, func, sw.line, r) if r else unknown
    # the innermost `if` whose own branch holds the reset, with only blocks between them
    k = len(chain) - 1
    while k >= 0 and chain[k][0].kind == "block":
        k -= 1
    if k < 0:
        return unknown
    guard, part = chain[k]
    if guard.kind != "if" or part is not guard.a:
        return unknown
    spans = ct._and_terms(guard.text)
    if spans is None:
        return unknown
    terms = [guard.text[a:b] for a, b in spans]
    marks = [t for t in terms if _FIELD_RE.search(t)]
    if len(marks) != 1 or _mark_term(marks[0]) is None:
        return unknown
    others = tuple(t for t in terms if t is not marks[0])
    r = _rearm_of(_flat(guard.a), _mark_term(marks[0]), consts, func, guard.line)
    return _Site(guard, func, guard.line, r, others) if r else unknown


def _tail(items: Sequence, start: int) -> List:
    """The statements from `start` to the next `break`, `return` or case label."""
    out = []
    for s in items[start:]:
        if s.kind in ("break", "return", "case", "default"):
            break
        out.append(s)
    return out


def _sites(funcs: Mapping[str, CFunc], consts, prm_clears: bool = False) -> Optional[List[_Site]]:
    """The re-arm sites of `funcs`; with `prm_clears`, the clears of `cg_prm` instead (`normal_prm_clear`)."""
    out: List[_Site] = []
    for name, fn in funcs.items():
        if prm_clears:
            if "cg_prm" not in fn.text:
                continue
        elif "hit_flag" not in fn.text and "HIT_RESET" not in fn.text:
            continue
        try:
            tree = ct._tree(fn)
        except ct._REFUSALS:
            continue  # a routine the reader cannot parse: the run refuses it if a path reaches it
        _scan(tree, name, consts, [], out, _PRM_CLEAR_RE if prm_clears else _RESET_RE)
    return out


# ---------------------------------------------------------------------------
# The run
# ---------------------------------------------------------------------------

class _ShortCircuit(ct._Interp):
    """An interpreter that settles a condition from a known operand of its top-level `&&` or `||` (C stops there:
    `0 && x` is 0 and `1 || x` is 1 whatever `x` is). `code_timing.evaluate` gives None for the whole condition when one
    operand holds a float or a macro call it cannot read, as `DOT_Y( 64.0f )` in Jin's `( atck_lever & KEY_DOWN ) &&
    pos.y > ground_y + DOT_Y( 64.0f )` (`src/s_pl37.c:535`), even when the other operand is known. Without this the
    reader forks on a test the game decides, and its paths disagree."""

    def value(self, text: str, st, fr):
        t = text.strip()
        while t.startswith("(") and ct._match_close(t, 0) == len(t) - 1:
            t = t[1:-1].strip()
        if len(ct._split_op(t, "?")) == 1 and len(ct._split_op(t, ",")) == 1:
            ors = ct._split_op(t, "||")
            if len(ors) > 1:
                known = [self.value(p, st, fr) for p in ors]
                if any(v for v in known):  # a true operand: the `||` is 1 (an operand before it that is unknown has no effect)
                    return 1
                return 0 if all(v == 0 for v in known) else super().value(text, st, fr)
            ands = ct._split_op(t, "&&")
            if len(ands) > 1 and any(self.value(p, st, fr) == 0 for p in ands):
                return 0
        return super().value(text, st, fr)


_NO_MARK = ct.Node("empty", 0)  # a mark no statement is: the runner taints a path at a call that may step the fighter
_ENDED = "the animation ran out and the routine set what follows"


class _Watch(_ShortCircuit):
    def __init__(self, funcs, tables, consts, sites: Sequence[_Site]):
        super().__init__(funcs, tables, consts, None, mark=_NO_MARK)
        self.sites: Dict[int, List[int]] = {}
        for k, s in enumerate(sites):
            self.sites.setdefault(id(s.node), []).append(k)
        self.all = list(sites)
        self.seen: Dict[int, set] = {}  # site index -> what each path that reached it showed

    def run(self, n, states, fr):
        for k in self.sites.get(id(n), ()):
            for s in states:
                self.seen.setdefault(k, set()).add(self.judge(self.all[k], s, fr))
        return super().run(n, states, fr)

    def opaque(self, name, args, states, fr):
        """A call that may set the fighter's animation, made where its animation ran out (`if( pl_char_move( pl_w ) < 0 )`,
        `pl_stand_ret`): the move is over on that path, and what the routine does after it is not the move's."""
        out = []
        for s in states:
            r = super().opaque(name, args, [s], fr)
            if s.ended and s.taint is None:
                for t in r:
                    if t.taint is not None:
                        t.taint = _ENDED
            out += r
        return self.uniq(out)

    def judge(self, site: _Site, s, fr) -> str:
        """"no" (the path does not re-arm here), "after" / "before" (it does, after or before its `pl_char_move`), or
        "unknown"."""
        if s.taint == _ENDED:
            return "no"
        if s.taint or s.cond or site.rearm is None:
            return "unknown"
        for term in site.others:
            v = self.value(term, s, fr)
            if v is None:
                return "unknown"
            if not v:
                return "no"
        return "after" if s.moved else "before"


def _carry(env: Mapping[str, Optional[int]]) -> Dict[str, Optional[int]]:
    """What the next call of the routine starts from: the fighter's fields, without the frame's (a new row loads them)."""
    return {k: v for k, v in env.items() if k.startswith(ct._OBJ + ".") and not k.startswith(ct._OBJ + ".cg_")}


# what a re-arm writes: `atck_no`, and `HIT_RESET`'s fields (`include/pl_def.h:22-26`)
_REARM_WRITES = {ct._OBJ + "." + f for f in ("atck_no", "atck_attr", "hit_flag", "unk_1c4")}


def _steer(env: Mapping[str, Optional[int]]) -> Dict[str, Optional[int]]:
    """The carried fields without the ones a re-arm writes (`_REARM_WRITES`)."""
    return {k: v for k, v in env.items() if k not in _REARM_WRITES}


def rearms_in(
    funcs: Mapping[str, CFunc],
    tables: Optional[Mapping[str, CTable]],
    consts: Mapping[str, int],
    set_entry: str,
    move_entry: str,
    nml_group: int,
    nml_no: int,
    lever: int = 0,
    prm_clears: bool = False,
) -> Optional[List[Rearm]]:
    """The re-arms the attack routine `move_entry` makes in the normal of `nml_group` (7..12) and `nml_no` (0 L, 1 M,
    2 H) that `set_entry` starts with the stick at `lever` (the `KEY_*` bits of `atck_lever`, `src/pl_act.c:213`: 0 for a
    standing or jumping normal, `KEY_DOWN` for a crouching one, the command's direction for a command normal). [] when
    it makes none. None when the reader cannot tell (see the module docstring); `unknown_log` says why."""
    if nml_group not in NML_GROUPS or set_entry not in funcs or move_entry not in funcs:
        unknown_log.append((move_entry, "no attack routine"))
        return None
    stance, pk, atck_type = NML_GROUPS[nml_group]
    o = ct._OBJ + "."
    env = {
        o + "pl_stance": stance,
        o + "atck_pk": pk,
        o + "atck_type": atck_type,
        o + "nml_no": nml_no,
        o + "atck_lever": lever,
        o + "atck_level": 1 if nml_no == 2 else 0,  # `src/pl_act.c:216-217`: a light button (L, or M by a chain) gives 0
        o + "routine_2": 0,  # `src/pl_act.c:1033`
        o + "routine_3": 0,
    }
    if stance == STANCE["STANCE_AIR"] and not {"JATK_ONE", "JATK_P_MASK", "JATK_K_MASK"} <= consts.keys():
        # Without the allowance and the two masks the reader cannot start the jump attack the way the set routine tests
        # it (`src/s_pl00.c:552-553`): the roots it would explore start from a state the game never leaves.
        unknown_log.append((move_entry, "no jump attack allowance (include/pl_work.h:612-614)"))
        return None
    if stance == STANCE["STANCE_AIR"]:
        # A jump gives one punch and one kick (`jump_atk_cnt = JATK_ONE`, `src/pl_act.c:363`, `:1207`,
        # `src/pl_main.c:1252`), and the set routine tests it with `JATK_P_MASK` and `JATK_K_MASK`
        # (`include/pl_work.h:612-614`, `src/s_pl00.c:552-553`) before it starts a jump normal.
        env[o + "jump_atk_cnt"] = consts["JATK_ONE"]
    consts = dict(consts)
    for k, v in STANCE.items():
        consts.setdefault(k, v)
    try:
        finals = _ShortCircuit(funcs, tables, consts).run_entry(set_entry, ct._State(dict(env)))
        sites = _sites(funcs, consts, prm_clears)
        watch = _Watch(funcs, tables, consts, sites)
        seen_envs: set = set()
        # Each distinct state the set routine can leave is a root. steady[root]: site -> verdicts from the calls that start
        # from that root; changed: (root, the same) for each call that starts from an undecided change.
        roots = list({frozenset(_carry(s.env).items()): _carry(s.env) for s in finals}.values())
        steady: List[Dict[int, set]] = [{} for _ in roots]
        changed: List[Tuple[int, Dict[int, set]]] = []
        todo = [(e, False, r) for r, e in enumerate(roots)]
        for _ in range(_PASSES):
            new = [(e, c, r) for e, c, r in todo if (frozenset(e.items()), c, r) not in seen_envs]
            if not new:
                break
            seen_envs.update((frozenset(e.items()), c, r) for e, c, r in new)
            todo = []
            for e, c, r in new:
                watch.seen = {}
                outs = [_carry(s.env) for s in watch.run_entry(move_entry, ct._State(dict(e))) if s.taint != _ENDED]
                got = {k: v - {"no"} for k, v in watch.seen.items() if v - {"no"}}
                if c:
                    changed.append((r, got))
                else:
                    for k, v in got.items():
                        steady[r].setdefault(k, set()).update(v)
                # Paths of one call that leave the fighter's fields different (the re-arm's own writes aside) took a test
                # the reader could not decide, a mark among them: which row the call is on. A call that starts from such a
                # change runs from a row the reader cannot name.
                forked = len({frozenset(_steer(o).items()) for o in outs}) > 1
                for o in outs:
                    todo.append((o, c or (forked and _steer(o) != _steer(e)), r))
        else:
            unknown_log.append((move_entry, "the routine keeps leaving new values"))
            return None
    except ct._REFUSALS as err:
        unknown_log.append((move_entry, str(err) if isinstance(err, ct.Unsupported) else f"internal: {err!r}"))
        return None
    # The set routine's paths split on a test the reader could not decide. When the paths lead to different re-arms, the
    # move the game starts is the one of a path the reader cannot name.
    for r in range(1, len(roots)):
        if steady[r] != steady[0]:
            k = min(set(steady[r]) ^ set(steady[0]) or set(steady[r]))
            unknown_log.append((move_entry, f"paths of the set routine disagree on the re-arms ({sites[k].func}:{sites[k].line})"))
            return None
    # A re-arm the change turns on or off fires on rows the marks alone do not name (B.B. Hood's 4/6+HP resets
    # `routine_2` on the row where `cg_type` is back to 0, `src/s_pl1f.c:713-714`, and only then reaches the 5HP's
    # re-arms, on rows its animation has already left). One the change leaves as it was (Tron's 5MK re-arms on
    # `cg_prm` whatever its `routine_2`, `src/s_pl10.c:649-657`) keeps its rows.
    for r, got in changed:
        for k in set(got) | set(steady[r]):
            if got.get(k, set()) != steady[r].get(k, set()):
                unknown_log.append((move_entry, f"a re-arm an undecided change turns on or off ({sites[k].func}:{sites[k].line})"))
                return None
    steady = steady[0] if roots else {}  # type: ignore[assignment]
    out: List[Rearm] = []
    for k, site in enumerate(sites):
        verdicts = steady.get(k, set())
        if not verdicts:
            continue
        if "unknown" in verdicts or len(verdicts) > 1:
            why = "a reset the reader does not tie to a mark" if site.rearm is None else "a re-arm on an undecided path"
            unknown_log.append((move_entry, f"{why} ({site.func}:{site.line})"))
            return None
        out.append(site.rearm._replace(late=int("before" in verdicts)))
    return sorted(out, key=lambda r: (r.func, r.line))


_SRC_CACHE: Dict[Tuple[str, int], object] = {}


def _jatk_defines(root: Path) -> Dict[str, int]:
    """`JATK_P_MASK`, `JATK_K_MASK` and `JATK_ONE` of `include/pl_work.h:612-614`: the jump attacks a jump allows and the
    masks the set routine tests them with. Empty when the header is missing (a jumping normal then reads None)."""
    p = root / "include" / "pl_work.h"
    try:
        text = p.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return {}
    return {k: v for k, v in ct.parse_defines(text).items() if k.startswith("JATK_")}


def normal_rearm(
    char_id: int, nml_group: int, nml_no: int, lever: int = 0, root: Optional[Path] = None, prm_clears: bool = False
) -> Optional[List[Rearm]]:
    """`rearms_in` for character `char_id`, read from `src/s_plXX.c` under `root` (`code_timing.SOURCE_ROOT`). The
    attack set and attack routines are the third and fourth entries of the file's `plXX_tbl` (`src/s_pl00.c:58-62`).
    None when the file or the routines are missing. With `prm_clears` it reads the clears of `cg_prm` instead of the
    re-arms (`normal_prm_clear`)."""
    from . import move_catalog as mc  # lazy: move_catalog imports frame_data, which imports this module's callers

    root = Path(root or ct.SOURCE_ROOT)
    src = mc._load_src(root / "src" / f"s_pl{char_id:02x}.c")
    if src is None:
        return None
    key = (str(root), char_id)
    consts = _SRC_CACHE.get(key)
    if consts is None:
        consts = dict(mc._parse_defs(root, char_id).values)
        consts.update(_jatk_defines(root))
        consts.update(ct.parse_defines(src.stripped))
        _SRC_CACHE[key] = consts
    pre = f"pl{char_id:02x}"
    return rearms_in(src.funcs, src.tables, consts, f"{pre}_atck_set", f"{pre}_atck", nml_group, nml_no, lever, prm_clears)


def normal_prm_clear(char_id: int, nml_group: int, nml_no: int, lever: int = 0, root: Optional[Path] = None) -> bool:
    """Does the normal's attack routine clear `cg_prm` after its `pl_char_move` on every row whose prm is not 0
    (`if( pl_w->cg_prm ){ pl_w->cg_prm = 0 ; ... }`, Captain Commando's 5HP, `src/s_pl38.c:367-377`). The hit stop starts
    after the routine's call in the hit tick (`src/pl_main.c:259-265`), so `pl_frame_jump` then finds bit 7 clear and the
    animation stands still (`src/pl_sub.c:1597`): the hit stop gives no gain. False when the reader cannot tell, when the
    routine tests the prm before its step (the row's prm is still there when the stop starts), or tests only some of its
    values or bits. A reader error is False too: the row keeps the gain (the editor passes edited data)."""
    try:
        got = normal_rearm(char_id, nml_group, nml_no, lever, root, prm_clears=True)
    except Exception as err:  # noqa: BLE001 - a routine the rule cannot read keeps today's numbers
        unknown_log.append(("prm_clear", f"internal: {err!r}"))
        return False
    return bool(got) and any(r.signal == "prm" and r.mask == 0xFF and r.values is None and not r.late for r in got)


# ---------------------------------------------------------------------------
# The last hit on the animation
# ---------------------------------------------------------------------------


class LastHit(NamedTuple):
    tick: int  # the 1-based tick of the move the last hit connects on
    row: int  # the index of its animation row
    atck: int  # the `atck_no` it hits with
    atcks: Tuple[int, ...]  # the `atck_no` of every hit, the first one included, in order


def last_hit(
    frames: Sequence,
    attacks: Sequence[bool],
    starts: Sequence[int],
    ticks: Sequence[int],
    rearms: Sequence[Rearm],
    first_atck: int,
) -> Optional[LastHit]:
    """The last hit of a normal whose routine makes `rearms`. `frames[i]` is row i, `attacks[i]` whether it has an attack
    box, `starts[i]` / `ticks[i]` its first tick and its length.

    A re-arm fires on each row with ticks whose mark has the tested bits (a row of no ticks is passed over before the
    routine sees it, `src/pl_char.c:100-104`), on the row's first tick, or one later when it is `late`. Rows the same
    call reads with two re-arms take them in the routine's order. A re-arm hits on the first tick an attack box shows at
    or after it, before the next re-arm; one that no box follows in time makes no hit (`hit_flag` stays clear, the next
    re-arm takes over). The last re-arm that hits gives the last hit, with the `atck_no` it set (or the one before it,
    when it sets none). None when no re-arm hits, or two re-arms of one row disagree on their tick."""
    n = len(frames)
    if not (len(attacks) == len(starts) == len(ticks) == n):
        return None
    events: List[Tuple[int, int, Union[int, str, None]]] = []  # (tick, row, atck)
    for i, f in enumerate(frames):
        if ticks[i] <= 0:
            continue
        fired = [r for r in rearms if r.fires(f)]
        if not fired:
            continue
        if len({r.late for r in fired}) > 1:
            return None
        atck: Union[int, str, None] = None
        for r in fired:
            if r.atck is not None:
                atck = field_value(f, r.signal) if r.atck == "signal" else r.atck
        events.append((starts[i] + fired[0].late, i, atck))
    if not events:
        return None
    end = starts[-1] + ticks[-1] - 1 if n else 0
    cur = first_atck
    hits: List[Tuple[int, int, int]] = []
    first = next((i for i in range(n) if attacks[i] and ticks[i] > 0), None)
    if first is not None and starts[first] < events[0][0]:
        hits.append((starts[first], first, first_atck))
    for k, (tick, _row, atck) in enumerate(events):
        if atck is not None:
            cur = atck
        stop = events[k + 1][0] - 1 if k + 1 < len(events) else end
        for j in range(n):
            if not attacks[j] or ticks[j] <= 0:
                continue
            lo, hi = starts[j], starts[j] + ticks[j] - 1
            if hi >= tick and lo <= stop:
                at = max(tick, lo)
                if at <= stop:
                    hits.append((at, j, cur))
                break
    rearmed = [h for h in hits if h[0] >= events[0][0]]
    if not rearmed:
        return None
    t, row, atck = hits[-1]
    return LastHit(t, row, atck, tuple(h[2] for h in hits))


# ---------------------------------------------------------------------------
# A page row's advantage
# ---------------------------------------------------------------------------


def _attacks(fr, frame_boxes: Sequence) -> bool:
    """Has the row an attack box, as `frame_data.compute_sequence_timing` counts one for a move (`count_atk_flag=False`):
    `atck_box`, or a positive `atck_box2` (`src/hit.c:91`), on a row that is not marked `ATE`."""
    fb = frame_boxes[fr.box] if 0 <= fr.box < len(frame_boxes) else fd.FrameBox()
    atck2 = fb.atck_box2 - 0x10000 if fb.atck_box2 >= 0x8000 else fb.atck_box2
    has = bool((fb.atck_box & fd.BOX_MASK) or (atck2 > 0 and (atck2 & fd.BOX_MASK)))
    return has and not (fr.atck & fd.ATE)


def advantage(
    data: "fd.PlDatCharData",
    states: Sequence[Tuple[int, int, bool]],
    timing: "fd.TimingResult",
    atck_no: Optional[int],
    ref_damage: Dict[int, int],
    nml: Optional[Tuple[int, int, int]],
) -> Optional["fd.Advantage"]:
    """The advantage of a normal whose routine re-arms its attack: `compute_advantage` at the last hit `last_hit` finds,
    with that hit's own data, the hit stop stepping from its tick, and the reaction of any hit of the pass.

    `nml` is `(nml_group, nml_no, lever)` of the normal (see `normal_rearm`). None, and the row keeps today's numbers,
    when the row is not a normal, the move is not one animation of the fighter, the reader gives None or [], no row
    carries a mark, no attack box follows a re-arm, or a hit row is missing from the data. The move editor passes its
    edited data: anything the rule cannot read there gives None too, never an exception."""
    try:
        return _advantage(data, states, timing, atck_no, ref_damage, nml)
    except Exception as err:  # noqa: BLE001 - a row the rule cannot read keeps today's numbers
        unknown_log.append(("advantage", f"internal: {err!r}"))
        return None


def _advantage(data, states, timing, atck_no, ref_damage, nml) -> Optional["fd.Advantage"]:
    if not nml or atck_no is None or timing.projectile or not timing.is_attack:
        return None
    own = [(g, a) for g, a, eff in states if not eff and data.frames(g, a)]
    if len(own) != 1:
        return None
    frames = data.frames(*own[0])
    starts = fd.row_starts(timing)
    if starts is None or len(frames) != len(timing.rows) or any(f.prm != r[1] for f, r in zip(frames, timing.rows)):
        return None
    rearms = normal_rearm(data.char_id, *nml)
    if not rearms:
        return None
    ticks = [r[0] for r in timing.rows]
    last = last_hit(frames, [_attacks(f, data.frame_boxes) for f in frames], starts, ticks, rearms, atck_no)
    if last is None:
        return None
    hits = [data.hit(a) for a in last.atcks]
    if any(h is None for h in hits):
        return None
    steps = not normal_prm_clear(data.char_id, *nml)
    return fd.compute_advantage(
        timing, hits[-1], ref_damage, hit_tick=last.tick, hit_row=last.row, other_hits=hits[:-1], stop_steps=steps
    )


# ---------------------------------------------------------------------------
# The advantage of a move the routine run follows (task 4.6)
# ---------------------------------------------------------------------------


def run_fighter_hits(
    active: Sequence[int], resets: Sequence[Tuple[int, Optional[int]]], first_atck: Optional[int]
) -> Optional[List[Tuple[int, Optional[int]]]]:
    """The hits of a move whose routine the run follows: `active` are the ticks the fighter's row has an attack box (in
    order), `resets` the (tick, atck_no) of its `HIT_RESET( pl_w )` calls, `first_atck` the hit row of the move.

    The routine runs before the hit check of its tick (`pl_move_fight` in the work walk, then `hit_ck0`,
    `src/s_play.c:347-348`), so a reset re-arms the box of that same tick. A hit sets `hit_flag` (`src/hit.c:147`) and only
    a reset clears it (`include/pl_def.h:22-26`), so each reset hits once, on the first box at or after it and before the
    next reset; a box before the first reset hits with `first_atck`. Contact on each box is taken, as `last_hit` takes it
    for a normal. None when no box shows."""
    if not active:
        return None
    rs = sorted(resets, key=lambda r: r[0])
    hits: List[Tuple[int, Optional[int]]] = []
    if not rs or active[0] < rs[0][0]:
        hits.append((active[0], first_atck))
    for k, (t, atck) in enumerate(rs):
        stop = rs[k + 1][0] - 1 if k + 1 < len(rs) else active[-1]
        at = next((a for a in active if t <= a <= stop), None)
        if at is not None:
            hits.append((at, atck))
    return hits


# The kinds of `RoutineRun.moved` that move the fighter: a speed (`pos.x += pl_w->spd.x`) the run does not hold at 0, a stored
# position, a position the main routine writes. A literal drift ("const", `src/s_pl00.c:1742`) and a speed held at 0
# ("speed0") are not counted.
_MOVES = frozenset({"speed", "set", "main"})


def run_moves(moved: Sequence[Tuple[int, str]], first: int, last: int) -> bool:
    """The fighter moves by a speed between its first hit and its last (`first < tick <= last`; a write on the first hit's
    own tick comes before that tick's hit check), or the main routine writes its position. Then which of the re-armed hits
    reach the defender depends on where it stands (its pushback at the wall, `src/pl_dmg.c:999-1015`), and the reader gives
    None."""
    return any(kind in _MOVES and (tick == 0 or first < tick <= last) for tick, kind in moved)


ATR_BACK_POS = 0x0010  # include/pl_work.h:533


def run_pushes_by_place(
    hits: Sequence[Tuple[int, Optional[int]]], resets: Sequence[Tuple[int, Optional[int]]], attrs: Sequence[Optional[int]]
) -> bool:
    """Every hit in `hits` was armed by a reset whose tick left `atck_attr` with `ATR_BACK_POS` (`attrs[k]` is the value
    after reset k's tick). A guard copies `atck_attr` to `dm_attr` (`guard_back_set`, `src/pl_dmg.c:750`); with
    `ATR_BACK_POS` the slide goes through `back_move_push` (`src/pl_dmg.c:924-927, 963-975`), which steps the defender by
    the attacker's place and holds the attacker's push off (`push_ng_timer`). Any other guard slides the defender by the
    attack's facing (`src/pl_dmg.c:931-959`), and whether the next box still reaches is a matter of boxes and distance
    the reader does not hold (Marrow's Towering Spine is measured as one guarded hit), so the advantage of the last hit
    is taken only for the first shape. A hit before any reset, or a reset whose value is not known, gives False."""
    rs = sorted(range(len(resets)), key=lambda k: resets[k][0])
    for t, _a in hits:
        k = next((k for k in reversed(rs) if resets[k][0] <= t), None)
        if k is None or k >= len(attrs) or attrs[k] is None or not attrs[k] & ATR_BACK_POS:
            return False
    return True


def run_advantage(
    data: "fd.PlDatCharData",
    run,
    timing: "fd.TimingResult",
    atck_no: Optional[int],
    ref_damage: Dict[int, int],
    shot=None,
) -> Optional["fd.Advantage"]:
    """The advantage of a move the routine run follows (`routine_run.RoutineRun`, `timing` from `timing_from_run`), at the
    last hit the run lists, with the run's total, and the reaction of any hit of the pass (`compute_advantage`'s
    `other_hits`). None, and the row keeps the advantage it had, where the run lists no such hits:

    - a projectile: the hits of `run.shot_hits` (anchored effects only). `shot` (`shot_hit.ShotHit`) says whether the owner is
      in the shot's hit stop; its `lag` is not used, since the run counts a hit in the frame the work is in the hit list.
    - a move of the fighter's own boxes: `run_fighter_hits` from the run's ticks and resets, when at least one reset re-arms
      a hit after the first one and the fighter does not move between them (`run_moves`).

    The animation is taken to stand still in the hit stop of the last hit (no `hit_row`). Anything the rule cannot read on
    the move editor's edited data gives None, never an exception."""
    try:
        return _run_advantage(data, run, timing, atck_no, ref_damage, shot)
    except Exception as err:  # noqa: BLE001 - a row the rule cannot read keeps today's numbers
        unknown_log.append(("run_advantage", f"internal: {err!r}"))
        return None


def _run_hits(data, run, timing, atck_no) -> Optional[List[Tuple[int, Optional[int]]]]:
    """The hits the run lists for the move (raw ticks): `run.shot_hits` for a projectile, `run_fighter_hits` otherwise."""
    if run is None or timing is None or not timing.is_attack or atck_no is None:
        return None
    skip = set(run.uncounted)
    if timing.projectile:
        hits = list(run.shot_hits or ())
        return hits if hits and not any(t in skip for t, _a in hits) else None
    active = [t.tick for t in run.ticks if t.tick not in skip and fd.frame_is_active(data.rows[t.row], data.frame_boxes, False)]
    return run_fighter_hits(active, run.resets, atck_no)


def run_other_hits(data, run, timing, atck_no) -> Tuple["fd.HitData", ...]:
    """The hit rows of every hit the run lists for the move, for the reaction of the pass (the harness reports a reaction of
    any hit, `fd.HARNESS_REACTION_ORDER`): `compute_advantage`'s `other_hits` where `run_advantage` gives None, the fighter
    having moved between its hits. Empty where the run lists none, or a hit row is not known."""
    try:
        hits = _run_hits(data, run, timing, atck_no)
        if not hits or any(a is None for _t, a in hits):
            return ()
        rows = tuple(data.hit(a) for _t, a in hits)
        return () if any(h is None for h in rows) else rows
    except Exception as err:  # noqa: BLE001 - a row the rule cannot read keeps today's numbers
        unknown_log.append(("run_other_hits", f"internal: {err!r}"))
        return ()


def _run_advantage(data, run, timing, atck_no, ref_damage, shot) -> Optional["fd.Advantage"]:
    hits = _run_hits(data, run, timing, atck_no)
    if not hits:
        return None
    unc = sorted(run.uncounted)

    def counted(t: int) -> int:
        return t - sum(1 for x in unc if x < t)

    if timing.projectile:
        if shot is not None:
            shot = type(shot)(shot.owner_stop, None)
    else:
        if len(hits) < 2 or hits[-1][0] <= hits[0][0]:
            return None
        if run_moves(run.moved, hits[0][0], hits[-1][0]):
            unknown_log.append(("run_advantage", "the fighter moves by a speed between its first and last hit"))
            return None
        if not run_pushes_by_place(hits[:-1], run.resets, run.reset_attrs):
            unknown_log.append(("run_advantage", "a guarded hit before the last slides the defender by its facing"))
            return None
    if any(a is None for _t, a in hits):
        return None
    rows = [data.hit(a) for _t, a in hits]
    if any(h is None for h in rows):
        return None
    return fd.compute_advantage(timing, rows[-1], ref_damage, hit_tick=counted(hits[-1][0]), other_hits=rows[:-1], shot=shot)


# The stick's bits (`include/key.h:8-13`).
KEYS: Dict[str, int] = {"KEY_UP": 0x2000, "KEY_DOWN": 0x1000, "KEY_FORWARD": 0x0800, "KEY_BACK": 0x0400}


def lever_of(nml_group: int, keys: Sequence[str] = ()) -> int:
    """`atck_lever` of a normal started with the stick at `keys` (`KEY_*` names): a crouching normal holds `KEY_DOWN`
    (`atck_type_set`, `src/pl_act.c:289`, crouches on it)."""
    out = 0
    for k in keys:
        out |= KEYS.get(k, 0)
    if NML_GROUPS.get(nml_group, (0,))[0] == STANCE["STANCE_CROUCH"]:
        out |= KEYS["KEY_DOWN"]
    return out


def command_group(stance: str, pk: int) -> Optional[int]:
    """The normal group of a command normal's stance and button kind (the inverse of `NML_GROUPS`)."""
    want = {"stand": 0, "crouch": 1, "jump": 2}.get(stance)
    return next((g for g, (st, p, _t) in NML_GROUPS.items() if st == want and p == pk), None)


# The stick of a numpad digit, facing right.
_DIGIT_KEYS: Dict[str, Tuple[str, ...]] = {
    "1": ("KEY_DOWN", "KEY_BACK"), "2": ("KEY_DOWN",), "3": ("KEY_DOWN", "KEY_FORWARD"), "4": ("KEY_BACK",),
    "5": (), "6": ("KEY_FORWARD",), "7": ("KEY_UP", "KEY_BACK"), "8": ("KEY_UP",), "9": ("KEY_UP", "KEY_FORWARD"),
}


def command_nml(command: str) -> Optional[Tuple[int, int, int]]:
    """`(nml_group, nml_no, lever)` of a command normal the override file names by its notation (`6+HP`, `j.2HK`):
    one stick digit and one button. None for any other notation (a special, a two-button press, a wall move)."""
    m = re.fullmatch(r"(j\.)?([1-9])\+?([LMH])([PK])", command.strip())
    if not m:
        return None
    air, digit, strength, button = m.groups()
    keys = _DIGIT_KEYS[digit]
    stance = "jump" if air else ("crouch" if "KEY_DOWN" in keys else "stand")
    group = command_group(stance, 0 if button == "P" else 1)
    if group is None:
        return None
    return group, "LMH".index(strength), lever_of(group, keys)
