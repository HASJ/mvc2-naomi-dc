"""The throws of a character as the game runs them, read from `src/s_plXX.c`.

A throw is not one animation. `plXX_catch_ck` picks a throw number (`catch_no`) from the stance and the button,
`plXX_catch_set` starts it (`pl_char_set( pl_w, Char_Catch, n )`) and `plXX_catch` / `plXX_hold` carry it through
its other states (the grab, the throw, the fall), setting the opponent's hit row (`em->atck_no`) on the way. The
data has no link between those states; only this code does. This module walks it:

* `catch_ck` is run once for every stance (stand, crouch, air) and button (punch, kick) with the heavy button
  pressed and the stick toward or away from the opponent, unknown conditions (a distance, a height) taken as true;
  the `catch_no` it ends with names the throw that input starts.
* `catch_set`, `catch` and `hold` are then run for every throw number with the unknown conditions taken both ways;
  every `Char_Catch` state they set, and every `atck_no` they give the opponent, belongs to that throw.
* a command throw (a `com_catch*` array) sets its `catch_no` in its own check function: that function is run too.

It is a small statement interpreter, not a C parser: `if`, `switch`, assignments, calls to the file's own functions
and to the function-pointer tables a routine declares. A routine it cannot follow (a state machine kept in
`routine_2`) adds every branch, so a throw may list a state its neighbour owns: `ThrowSpec.partial` says so.
"""
from __future__ import annotations

import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Set, Tuple

from .csrc import Unknown, c_eval, split_top_level, ternary_branches

CHAR_CATCH = 15  # the animation group of the throws (`Char_Catch`)
_CONSTS = {"STANCE_STAND": 0, "STANCE_CROUCH": 1, "STANCE_AIR": 2, "STANCE_DOWN": 3, "CATCH_NO_MASK": 0x3F, "ATCK_H": 1}
_STANCE_KIND = {0: "ground", 1: "crouch", 2: "air"}
_MAX_DEPTH = 8


# --- a tiny statement parser ------------------------------------------------------------------------------------------


class _P:
    def __init__(self, s: str) -> None:
        self.s = s
        self.i = 0

    def ws(self) -> None:
        s = self.s
        while self.i < len(s) and s[self.i].isspace():
            self.i += 1

    def word(self) -> str:
        m = re.compile(r"[A-Za-z_]\w*").match(self.s, self.i)
        return m.group(0) if m else ""

    def paren(self) -> str:
        self.ws()
        s, depth, j = self.s, 0, self.i
        while j < len(s):
            if s[j] == "(":
                depth += 1
            elif s[j] == ")":
                depth -= 1
                if depth == 0:
                    inner = s[self.i + 1 : j]
                    self.i = j + 1
                    return inner
            j += 1
        self.i = len(s)
        return s[self.i :]

    def until_semicolon(self) -> str:
        s, depth, j = self.s, 0, self.i
        while j < len(s):
            c = s[j]
            if c in "({[":
                depth += 1
            elif c in ")}]":
                depth -= 1
            elif c == ";" and depth <= 0:
                break
            j += 1
        text = s[self.i : j].strip()
        self.i = min(j + 1, len(s))
        return text

    def block(self) -> list:
        self.i += 1  # the {
        out: list = []
        while True:
            self.ws()
            if self.i >= len(self.s):
                return out
            if self.s[self.i] == "}":
                self.i += 1
                return out
            st = self.stmt()
            if st:
                out.append(st)

    def stmt(self):
        self.ws()
        s = self.s
        if self.i >= len(s):
            return None
        c = s[self.i]
        if c == "{":
            return ("block", self.block())
        if c == ";":
            self.i += 1
            return None
        w = self.word()
        if w == "if":
            self.i += 2
            cond = self.paren()
            then = self.stmt()
            self.ws()
            els = None
            if self.word() == "else":
                self.i += 4
                els = self.stmt()
            return ("if", cond, then, els)
        if w == "switch":
            self.i += 6
            cond = self.paren()
            self.ws()
            return ("switch", cond, self.cases())
        if w in ("for", "while"):
            self.i += len(w)
            self.paren()
            return ("loop", self.stmt())
        if w == "do":
            self.i += 2
            body = self.stmt()
            self.ws()
            if self.word() == "while":
                self.i += 5
                self.paren()
            self.until_semicolon()
            return ("loop", body)
        if w == "return":
            self.i += 6
            return ("return", self.until_semicolon())
        if w == "break":
            self.i += 5
            self.until_semicolon()
            return ("break",)
        return ("expr", self.until_semicolon())

    def cases(self) -> list:
        self.i += 1  # the {
        out: list = []  # [labels, stmts]; no labels: default
        cur = None
        while True:
            self.ws()
            if self.i >= len(self.s):
                return out
            if self.s[self.i] == "}":
                self.i += 1
                return out
            w = self.word()
            if w in ("case", "default"):
                self.i += len(w)
                label = None
                if w == "case":
                    j = self.s.index(":", self.i)
                    label = self.s[self.i : j].strip()
                    self.i = j + 1
                else:
                    self.ws()
                    self.i += 1
                if cur is None or cur[1]:
                    cur = [[], []]
                    out.append(cur)
                cur[0].append(label)
                continue
            st = self.stmt()
            if st:
                if cur is None:
                    cur = [[None], []]
                    out.append(cur)
                cur[1].append(st)


def _parse_body(text: str) -> list:
    j = text.find("{")
    return _P(text[j:]).block() if j >= 0 else []


_TABLE_RE = re.compile(r"(\w+)\s*\[\s*\]\s*\)?\s*\([^)]*\)\s*=\s*\{([^}]*)\}")
_CALL_RE = re.compile(r"(?<![\w>.])(\w+)\s*\(")
_INDEX_CALL_RE = re.compile(r"(\w+)\s*\[(.*)\]\s*\(")
_ASSIGN_RE = re.compile(r"^((?:\w+\s*->\s*)*)(\w+(?:\.\w+)*)\s*=(?!=)\s*(.+)$", re.S)  # a field may be `char_no.b.no`
_CHAR_SET_RE = re.compile(r"\bpl_char_set\s*\(\s*\w+\s*,(.+)\)\s*$", re.S)
_LEAD_ASSIGN = re.compile(r"^\s*(?:\w+\s*->\s*)*\w+\s*=(?!=)\s*(.*)$", re.S)
_LVALUE_PAREN = re.compile(r"\(\s*(?:\w+\s*->\s*)*\w+\s*=(?!=)")


def _int_tables(text: str) -> Dict[str, list]:
    """`static Sint32 catch_tbl[][2] = { { 1, 0 }, ... }`: the integer tables of the file (any depth)."""
    out: Dict[str, list] = {}
    for m in re.finditer(r"(\w+)\s*(?:\[[^\]]*\]\s*)+=\s*\{", text):
        depth, j = 0, m.end() - 1
        while j < len(text):
            if text[j] == "{":
                depth += 1
            elif text[j] == "}":
                depth -= 1
                if depth == 0:
                    break
            j += 1
        body = text[m.end() - 1 : j + 1]
        try:
            val = eval(body.replace("{", "[").replace("}", "]"), {"__builtins__": {}}, {})
        except Exception:  # names, casts: not an integer table
            continue
        out[m.group(1)] = val
    return out


_INDEXED = re.compile(r"\b(\w+)((?:\s*\[[^\[\]]*\])+)")


# --- the interpreter --------------------------------------------------------------------------------------------------


# The values a work field can hold when no code in the file picks one (read from the game's input code, src/pl_com.c).
# `atck_level` is the strength class of the button a special was started with: com_sw_set writes 0 or 1 only.
# `pl_stance` of a fighter using a special or hyper is STANCE_STAND, STANCE_CROUCH or STANCE_AIR (include/pl_def.h).
_DOMAINS: Dict[str, Tuple[int, ...]] = {"atck_level": (0, 1), "pl_stance": (0, 1, 2)}


class _Run:
    """One walk of the file's functions. `explore`: an unknown condition runs both ways (else it is taken as true)."""

    def __init__(self, funcs: Dict[str, "object"], defs: Dict[str, int], explore: bool, tables: Optional[Dict[str, list]] = None, found: int = 1) -> None:
        self.found = found  # what `pl_catch_ck` answers: a grab target is in reach (1) or not (0)
        self.itables = tables or {}
        self.funcs = funcs
        self.defs = {**_CONSTS, **defs}
        self.explore = explore
        self.states: List[Tuple[int, int]] = []
        self.any_states: List[Tuple[int, int]] = []  # every state set, whatever the group
        self.atck: List[int] = []
        self.catch_nos: List[int] = []  # every throw number assigned on the way (masked)
        self.partial = False
        self.why: List[str] = []
        self.alts: Dict[str, set] = {}  # a variable a branch we could not choose wrote: the values it may hold
        self._parsed: Dict[str, list] = {}

    def body(self, name: str) -> list:
        if name not in self._parsed:
            self._parsed[name] = _parse_body(self.funcs[name].text)
        return self._parsed[name]

    def _assign_parens(self, cond: str, env: Dict[str, int]) -> Optional[str]:
        """`( catch_no = tbl[..] )` and `( em = pl_catch_ck( pl_w ) )`: do the assignment, leave its value; None when the value is not known."""
        while True:
            m = _LVALUE_PAREN.search(cond)
            if not m:
                return cond
            depth, j = 0, m.start()
            while j < len(cond):
                if cond[j] == "(":
                    depth += 1
                elif cond[j] == ")":
                    depth -= 1
                    if depth == 0:
                        break
                j += 1
            inner = cond[m.start() + 1 : j]
            lhs, rhs = inner.split("=", 1)
            lhs = lhs.replace("pl_w->", "").strip()
            v = self.ev(rhs, env)
            if v is None:
                env.pop(lhs, None)
            else:
                env[lhs] = v
            if v is None:
                return None
            cond = cond[: m.start()] + str(v) + cond[j + 1 :]

    def ev(self, expr: str, env: Dict[str, int]) -> Optional[int]:
        e = re.sub(r"\bpl_catch_ck\s*\([^()]*\)", str(self.found), expr)
        e = self._assign_parens(e, env)
        if e is None:
            return None
        m = _LEAD_ASSIGN.match(e)
        if m:  # `if( type = tbl[..] )`: the value of the assignment, which also sets the variable
            lhs = e.split("=", 1)[0].replace("pl_w->", "").strip()
            e = m.group(1)
            v = self.ev(e, env)
            if v is None:
                env.pop(lhs, None)
            else:
                env[lhs] = v
            return v
        if self.itables:
            e = self._lookups(e, env)
            if e is None:
                return None
        try:
            return c_eval(e, {**self.defs, **env})
        except Unknown:
            return None
        except Exception:  # a shape the evaluator was not built for
            return None

    def _lookups(self, e: str, env: Dict[str, int]) -> Optional[str]:
        """Replace `tbl[i][j]` of a known integer table by its value; None when an index is not known."""
        while True:
            m = next((x for x in _INDEXED.finditer(e) if x.group(1) in self.itables), None)
            if m is None:
                return e
            val = self.itables[m.group(1)]
            for idx in re.findall(r"\[([^\[\]]*)\]", m.group(2)):
                i = self.ev(idx, env)
                if i is None or not isinstance(val, list) or not 0 <= i < len(val):
                    return None
                val = val[i]
            if isinstance(val, list):
                return None
            e = e[: m.start()] + str(val) + e[m.end() :]

    def run_function(self, name: str, env: Dict[str, int], depth: int = 0) -> None:
        if name in self.funcs and depth < _MAX_DEPTH:
            tables = {m.group(1): [x.strip() for x in m.group(2).split(",") if x.strip()] for m in _TABLE_RE.finditer(self.funcs[name].text)}
            self.exec_list(self.body(name), env, name, tables, depth)

    def exec_list(self, stmts: Sequence, env: Dict[str, int], fn: str, tables: dict, depth: int) -> Optional[str]:
        for st in stmts:
            r = self.exec_stmt(st, env, fn, tables, depth)
            if r:
                return r
        return None

    def exec_stmt(self, st, env: Dict[str, int], fn: str, tables: dict, depth: int) -> Optional[str]:
        kind = st[0]
        if kind == "block":
            return self.exec_list(st[1], env, fn, tables, depth)
        if kind == "loop":
            return self.exec_stmt(st[1], env, fn, tables, depth) if st[1] else None
        if kind == "break":
            return "break"
        if kind == "return":
            self.calls(st[1], env, tables, depth)
            return "return"
        if kind == "expr":
            self.expr(st[1], env, tables, depth)
            return None
        if kind == "if":
            v = self.ev(st[1], env)
            if v is not None:
                branch = st[2] if v else st[3]
                return self.exec_stmt(branch, env, fn, tables, depth) if branch else None
            if not self.explore:
                return self.exec_stmt(st[2], env, fn, tables, depth) if st[2] else None
            outs = []
            forked = []
            for branch in (st[2], st[3]):
                if branch:
                    forked.append(dict(env))
                    outs.append(self.exec_stmt(branch, forked[-1], fn, tables, depth))
            self._forget_branch_writes(env, forked)
            return "return" if outs and all(o == "return" for o in outs) and st[3] else None
        if kind == "switch":
            v = self.ev(st[1], env)
            groups = st[2]
            if v is not None:
                start = next((n for n, g in enumerate(groups) if any(l is not None and self.ev(l, env) == v for l in g[0])), None)
                if start is None:
                    start = next((n for n, g in enumerate(groups) if None in g[0]), None)
                if start is None:
                    return None
                for g in groups[start:]:
                    r = self.exec_list(g[1], env, fn, tables, depth)
                    if r == "break":
                        return None
                    if r:
                        return r
                return None
            forked = []
            for g in groups if self.explore else groups[:1]:
                forked.append(dict(env))
                self.exec_list(g[1], forked[-1], fn, tables, depth)
            self._forget_branch_writes(env, forked)
            return None
        return None

    def _forget_branch_writes(self, env: Dict[str, int], forked: Sequence[Dict[str, int]]) -> None:
        """After branches we could not choose between, a variable a branch wrote is unknown (`x = 0; if( ? ) x = 1; if( x )`),
        but a use that takes any value (`em->atck_no = x`, `pl_char_set( .., x )`) gets each one it may hold."""
        for k in {k for f in forked for k in set(f) | set(env) if f.get(k) != env.get(k)}:
            vals = {d[k] for d in (env, *forked) if k in d} | self.alts.get(k, set())
            self.alts[k] = vals
            env.pop(k, None)

    def _values(self, text: str, env: Dict[str, int]) -> List[int]:
        """What an expression may be: its value, or every value a branch left in the variable it names; [] when unknown."""
        v = self.ev(text, env)
        if v is not None:
            return [v]
        used = [k for k in _DOMAINS if re.search(rf"\b{k}\b", text) and k not in env]
        if len(used) == 1 and used[0] not in self.alts:
            vals = {self.ev(text, {**env, used[0]: d}) for d in _DOMAINS[used[0]]}
            if None not in vals:
                return sorted(vals)
        m = re.fullmatch(r"\s*(\w+)\s*\[([^\[\]]*)\]\s*", text)  # `tbl[stick]`: the stick is not known, so any entry of the table
        if m and isinstance(self.itables.get(m.group(1)), list) and all(isinstance(x, int) for x in self.itables[m.group(1)]):
            if self.ev(m.group(2), env) is not None:  # an index we know, past the end of the table: no entry
                return []
            return sorted(set(self.itables[m.group(1)]))
        key = re.sub(r"^pl_w\s*->\s*", "", text.strip())
        if key in env:  # a field with dots (`char_no.b.no`) is no expression the evaluator reads, but a variable we track
            return [env[key]]
        return sorted(self.alts.get(key, ()))

    def expr(self, text: str, env: Dict[str, int], tables: dict, depth: int) -> None:
        m = _CHAR_SET_RE.search(text)
        if m:
            parts = split_top_level(m.group(1))
            if len(parts) >= 2:
                grp = self.ev(parts[0], env)
                nos = self._values(parts[1], env) or [None]
                if nos[0] is None:
                    t = ternary_branches(parts[1])
                    nos = [self.ev(t[1], env), self.ev(t[2], env)] if t else []
                    if not nos or None in nos:
                        self.partial = True
                        self.why.append(f"state {parts[1].strip()}")
                        nos = []
                for n in nos:
                    if grp is not None and n is not None and (grp, n) not in self.any_states:
                        self.any_states.append((grp, n))
                    if grp == CHAR_CATCH and (CHAR_CATCH, n) not in self.states:
                        self.states.append((CHAR_CATCH, n))
            return
        m = _ASSIGN_RE.match(text)
        if m and not text.startswith(("if", "else", "for", "while")):
            obj, lhs, rhs = re.sub(r"\s*->\s*$", "", re.sub(r"\s+", "", m.group(1))), m.group(2), m.group(3).strip()
            if "=" in re.sub(r"[=!<>]=", "", rhs) and _ASSIGN_RE.match(rhs):  # `a = b->atck_no = X`: both get it
                self.expr(rhs, env, tables, depth)
                rhs = _ASSIGN_RE.match(rhs).group(3).strip()
            if lhs == "atck_no" and obj not in ("", "pl_w"):
                for v in self._values(rhs, env):
                    if (v & 0x7F) not in self.atck:
                        self.atck.append(v & 0x7F)
                return
            if obj in ("", "pl_w"):
                if "(" in rhs:
                    self.calls(rhs, env, tables, depth)
                v = self.ev(rhs, env)
                self.alts.pop(lhs, None)
                if v is None:
                    env.pop(lhs, None)
                    if obj == "pl_w":  # the code wrote it, so what the input code would have left there no longer applies
                        self.alts[lhs] = set(self._values(rhs, env))
                    if obj == "pl_w" and lhs == "catch_no":  # `catch_no = tbl[Rnd() & 3]`: every number the table holds
                        for w in self._values(rhs, env):
                            if (w & _CONSTS["CATCH_NO_MASK"]) not in self.catch_nos:
                                self.catch_nos.append(w & _CONSTS["CATCH_NO_MASK"])
                else:
                    env[lhs] = v
                    if obj == "pl_w" and lhs == "catch_no" and (v & _CONSTS["CATCH_NO_MASK"]) not in self.catch_nos:
                        self.catch_nos.append(v & _CONSTS["CATCH_NO_MASK"])
                return
            self.calls(rhs, env, tables, depth)
            return
        self.calls(text, env, tables, depth)

    def calls(self, text: str, env: Dict[str, int], tables: dict, depth: int) -> None:
        """Follow the calls in a statement: the file's own functions and the entries of a function-pointer table."""
        m = _INDEX_CALL_RE.search(text)
        if m and m.group(1) in tables:
            names = tables[m.group(1)]
            idx = self.ev(m.group(2), env)
            if idx is not None:
                if 0 <= idx < len(names):
                    self.run_function(names[idx], env, depth + 1)  # the callee's work fields are ours
                return  # a throw number the table has no entry for starts nothing here
            if self.explore and not re.search(r"\broutine_\d\b", m.group(2)):
                # a state machine (`routine_2`) runs all of its steps; any other index we cannot tell is a guess
                self.partial = True
                self.why.append(f"table {m.group(1)}[{m.group(2).strip()}]")
            for name in names if self.explore else names[:1]:
                self.run_function(name, dict(env), depth + 1)
            return
        for cm in _CALL_RE.finditer(text):
            if cm.group(1) in self.funcs:
                self.run_function(cm.group(1), env, depth + 1)


# --- the throws ---------------------------------------------------------------------------------------------------------


@dataclass
class ThrowSpec:
    catch_no: int
    inputs: List[Tuple[str, str]] = field(default_factory=list)  # (stance kind, button) that start it
    command: str = ""  # a command throw's notation
    states: List[Tuple[int, int]] = field(default_factory=list)  # the `Char_Catch` states, in numeric order
    atck_nos: List[int] = field(default_factory=list)  # the hit rows it gives the opponent
    why: List[str] = field(default_factory=list)
    partial: bool = False  # a routine could not be followed: states of another throw may be listed
    setters: List[str] = field(default_factory=list)  # a special or hyper that sets this number itself: its routines
    hands_to: List[str] = field(default_factory=list)  # the specials (`sp_chaos`) a setter hands the fighter to, by `pl_sp_type = pl2d_sp_chaos`

    @property
    def stances(self) -> List[str]:
        return [k for k in ("ground", "crouch", "air") if any(s == k for s, _b in self.inputs)]

    def buttons(self, stance: str) -> List[str]:
        return [b for b in ("HP", "HK") if (stance, b) in self.inputs]


def _ck_env(stance: int, pk: int, defs: Dict[str, int]) -> Dict[str, int]:
    return {"pl_stance": stance, "atck_pk": pk, "atck_level": 1, "dir": 3, "atck_lever": defs.get("KEY_FORWARD", 0x0800) | defs.get("KEY_BACK", 0x0400)}


def extract_throw_specs(funcs: Dict[str, "object"], defs: Dict[str, int], char_id: int, command_funcs: Sequence[Tuple[str, str]] = (), text: str = "") -> List[ThrowSpec]:
    """Every throw the character's code can start. `command_funcs` are `(notation, function)` of the command throws."""
    pre = f"pl{char_id:02x}_"
    specs: Dict[int, ThrowSpec] = {}
    itables = _int_tables(text + "\n" + "\n".join(f.text for f in funcs.values()))

    def spec(no: int) -> ThrowSpec:
        return specs.setdefault(no, ThrowSpec(no))

    ck = pre + "catch_ck"
    if ck in funcs:
        for stance in (0, 1, 2):
            for pk in (0, 1):
                run = _Run(funcs, defs, explore=True, tables=itables)  # what the check cannot decide (a flag, a distance) runs both ways
                run.run_function(ck, _ck_env(stance, pk, defs))
                for no in run.catch_nos:
                    s = spec(no)
                    pair = (_STANCE_KIND[stance], "HK" if pk else "HP")
                    if pair not in s.inputs:
                        s.inputs.append(pair)
    for notation, fname in command_funcs:
        run = _Run(funcs, defs, explore=True, tables=itables)  # `if( !com_nml_ck(...) ) return 0` cannot be decided: take every branch
        run.run_function(fname, {})
        for no in run.catch_nos:
            s = spec(no)
            if not s.inputs and not s.command:
                s.command = notation
    direct = re.compile(r"pl_w\s*->\s*catch_no\s*=(?!=)\s*([^;]+?)\s*;")
    own = {pre + "catch_ck", pre + "catch_set", pre + "catch", pre + "hold", *(f for _n, f in command_funcs)}
    for fname, fn in funcs.items():
        if fname in own:
            continue
        for m in direct.finditer(fn.text):
            try:  # `pl_w->catch_no = pl_w->target_w->catch_no = 0xc2`: the last value is the number
                no = c_eval(re.split(r"(?<![=!<>])=(?!=)", m.group(1))[-1], dict(defs)) & _CONSTS["CATCH_NO_MASK"]
            except Exception:  # a number the code computes (a variable): not followed
                continue
            s = spec(no)
            if not s.inputs and not s.command and fname not in s.setters:
                s.setters.append(fname)
                for sp_name in re.findall(r"\bpl_sp_type\s*=(?!=)\s*pl\w\w_(sp_\w+)\s*;", fn.text):
                    if sp_name not in s.hands_to:
                        s.hands_to.append(sp_name)
    for no, s in specs.items():
        run = _Run(funcs, defs, explore=True, tables=itables)
        for fname in (pre + "catch_set", pre + "catch", pre + "hold"):
            run.run_function(fname, {"catch_no": no})
        for fname in s.setters:  # the special that grabs sets states of its own, with the target in reach or not
            for found in (1, 0):
                run.found = found
                run.run_function(fname, {})
        run.found = 1
        s.states = sorted(run.states)
        s.atck_nos = run.atck
        s.partial = run.partial
        s.why = run.why
    return [specs[n] for n in sorted(specs)]


def extract_chain_states(funcs: Dict[str, "object"], defs: Dict[str, int], func: str, case: int, group: int, text: str = "") -> List[int]:
    """The animations of `group` that a normal's move routine (`<func>_move`) sets after the one its start function picked.

    The start function (`crouch_kick`) only picks the first animation; the move routine chains the rest (Strider's
    slide ends with `pl_char_set( pl_w, Char_Crouch_K, 4 )`). `case` is the `nml_no` the command normal is under."""
    move = func + "_move"
    if move not in funcs:
        return []
    itables = _int_tables(text + "\n" + "\n".join(f.text for f in funcs.values()))
    run = _Run(funcs, defs, explore=True, tables=itables)
    run.run_function(move, {"nml_no": case})
    return sorted({n for g, n in run.any_states if g == group})
