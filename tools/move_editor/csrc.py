"""Tiny, best-effort C source helpers used to understand which animation states belong to which move.

This is not a C parser. It understands exactly the decompiled-source style used by `src/s_plXX.c` and
`src/shlXX_YY.c`: tab-indented one-statement-per-line code, `static void (*tbl[])(...) = {...}` jump tables
and `pl_char_set( pl_w, Group, no )` calls. Anything it cannot evaluate is skipped rather than guessed.
"""

from __future__ import annotations

import itertools
import re
from dataclasses import dataclass, field
from typing import Dict, Iterable, Iterator, List, Optional, Sequence, Set, Tuple

# ---------------------------------------------------------------------------
# Comment stripping
# ---------------------------------------------------------------------------

_BLOCK_RE = re.compile(r"/\*.*?\*/", re.S)
_LINE_RE = re.compile(r"//[^\n]*")


def strip_comments(text: str) -> str:
    """Remove C comments while preserving line numbers (newlines are kept)."""

    def blank(m: "re.Match[str]") -> str:
        return re.sub(r"[^\n]", " ", m.group(0))

    return _LINE_RE.sub(blank, _BLOCK_RE.sub(blank, text))


# ---------------------------------------------------------------------------
# Functions and jump tables
# ---------------------------------------------------------------------------


@dataclass
class CFunc:
    name: str
    line_start: int
    lines: List[Tuple[int, str]]  # (1-based file line, code without comments)
    head: str = ""  # the line with the name and the parameters

    @property
    def text(self) -> str:
        return "\n".join(t for _, t in self.lines)


@dataclass
class CTable:
    name: str
    rows: List[List[str]]  # 1-D tables have a single row
    entry_comments: List[List[str]] = field(default_factory=list)  # raw `/* ... */` after each entry
    pos: int = 0  # character offset of the table definition inside the stripped text
    end: int = 0


_FUNC_HEAD_RE = re.compile(r"^(?:static\s+)?(?:const\s+)?[A-Za-z_][\w \t\*]*?[ \t\*](\w+)\s*\(")
_NOT_FUNC = {"if", "for", "while", "switch", "return", "typedef", "struct", "sizeof"}


def parse_functions(stripped: str) -> Dict[str, CFunc]:
    """Return every function *definition* (not prototype) in the stripped source."""
    lines = stripped.split("\n")
    funcs: Dict[str, CFunc] = {}
    n = len(lines)
    i = 0
    while i < n:
        line = lines[i]
        if line and not line[0].isspace() and line[0] not in "#{}" and not line.rstrip().endswith(";"):
            m = _FUNC_HEAD_RE.match(line)
            if m and m.group(1) not in _NOT_FUNC:
                j = i + 1
                while j < n and not lines[j].strip():
                    j += 1
                if j < n and lines[j].lstrip().startswith("{"):
                    depth = 0
                    body: List[Tuple[int, str]] = []
                    k = j
                    while k < n:
                        t = lines[k]
                        depth += t.count("{") - t.count("}")
                        body.append((k + 1, t))
                        if depth <= 0:
                            break
                        k += 1
                    funcs[m.group(1)] = CFunc(m.group(1), i + 1, body, line)
                    i = k + 1
                    continue
        i += 1
    return funcs


_TABLE_HEAD_RE = re.compile(r"\(\s*\*\s*(\w+)\s*(?:\[[^\]]*\]\s*)+\)\s*\([^)]*\)\s*=\s*\{")


def _match_brace(text: str, open_pos: int) -> int:
    depth = 0
    for idx in range(open_pos, len(text)):
        ch = text[idx]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return idx
    return len(text) - 1


def parse_tables(stripped: str, raw: Optional[str] = None) -> Dict[str, CTable]:
    """Find `(*name[])(...) = { a, b, ... }` function-pointer tables (1-D or 2-D).

    `raw` is the unstripped source (same offsets as `stripped`); when given, the comment trailing each
    entry (e.g. `/* 00 Hadouken */`) is returned in `entry_comments`.
    """
    out: Dict[str, CTable] = {}
    for m in _TABLE_HEAD_RE.finditer(stripped):
        start = m.end() - 1
        end = _match_brace(stripped, start)
        body = stripped[start + 1 : end]
        rows: List[List[str]] = []
        cmts: List[List[str]] = []
        if "{" in body:
            for rm in re.finditer(r"\{([^{}]*)\}", body):
                rows.append([t.strip() for t in rm.group(1).split(",") if t.strip()])
                cmts.append([])
        else:
            rows.append([t.strip() for t in body.split(",") if t.strip()])
            cmts.append([])
            if raw is not None:
                entry_cmts: List[str] = []
                for em in re.finditer(r"/\*(.*?)\*/|([A-Za-z_]\w*)", raw[start + 1 : end], re.S):
                    if em.group(2):
                        entry_cmts.append("")
                    elif entry_cmts:
                        entry_cmts[-1] = f"{entry_cmts[-1]} {em.group(1).strip()}".strip()
                cmts[0] = entry_cmts
        out[m.group(1)] = CTable(m.group(1), rows, cmts, pos=m.start(), end=end)
    return out


_INT_TABLE_RE = re.compile(
    r"(?:static\s+)?(?:const\s+)?(?:Uint8|Uint16|Uint32|Sint8|Sint16|Sint32|int|short|char|long|unsigned(?:\s+\w+)?)"
    r"\s+(\w+)\s*(?:\[[^\]]*\]\s*)+=\s*\{"
)


def _brace_items(body: str) -> list:
    out: list = []
    for part in split_top_level(body):
        if part.startswith("{") and part.endswith("}"):
            out.append(_brace_items(part[1:-1]))
        else:
            out.append(part)
    return out


def parse_int_tables(stripped: str) -> Dict[str, list]:
    """`static Uint8 name[] = { a, b }` and `Sint16 name[][2] = { { a, b }, { c, d } }`: name -> nested lists of the
    entries as C expression text (evaluated on use, so symbols from the character's header work)."""
    out: Dict[str, list] = {}
    for m in _INT_TABLE_RE.finditer(stripped):
        start = m.end() - 1
        end = _match_brace(stripped, start)
        out[m.group(1)] = _brace_items(stripped[start + 1 : end])
    return out


# ---------------------------------------------------------------------------
# Expression evaluation
# ---------------------------------------------------------------------------


TABLES_KEY = "__tables__"  # env entry: the integer tables `name[i][j]` may index (name -> nested lists of C expressions)


class Unknown(Exception):
    """Raised when an expression cannot be evaluated from what is known statically."""


_TOKEN_RE = re.compile(
    r"\s*(0[xX][0-9a-fA-F]+[uUlL]*|\d+\.\d*(?:[eE][-+]?\d+)?f?|\d+[uUlL]*|[A-Za-z_]\w*|<<|>>|<=|>=|==|!=|&&|\|\||[-+*/%&|^~!<>?:(),\[\]])"
)
_CAST_RE = re.compile(r"\(\s*(?:const\s+)?(?:Sint\d+|Uint\d+|int|short|char|long|unsigned)\s*\)")


def normalize_expr(expr: str) -> str:
    """`pl_w->char_no.b.no + 1` -> `char_no_b_no + 1` (object prefixes dropped, member dots flattened)."""
    e = _CAST_RE.sub("", expr)
    e = re.sub(r"\b\w+\s*->\s*", "", e)
    e = re.sub(r"(?<=\w)\s*\.\s*(?=[A-Za-z_])", "_", e)
    return e.strip()


def _tokenize(expr: str) -> List[str]:
    toks: List[str] = []
    pos = 0
    expr = expr.strip()
    while pos < len(expr):
        m = _TOKEN_RE.match(expr, pos)
        if not m:
            raise Unknown(expr)
        toks.append(m.group(1))
        pos = m.end()
    return toks


class _Parser:
    PREC = [
        ["||"],
        ["&&"],
        ["|"],
        ["^"],
        ["&"],
        ["==", "!="],
        ["<", "<=", ">", ">="],
        ["<<", ">>"],
        ["+", "-"],
        ["*", "/", "%"],
    ]

    def __init__(self, toks: List[str]) -> None:
        self.t = toks
        self.i = 0

    def peek(self) -> Optional[str]:
        return self.t[self.i] if self.i < len(self.t) else None

    def eat(self, tok: Optional[str] = None) -> str:
        cur = self.peek()
        if cur is None or (tok is not None and cur != tok):
            raise Unknown("syntax")
        self.i += 1
        return cur

    def parse(self):
        node = self.ternary()
        if self.peek() is not None:
            raise Unknown("trailing")
        return node

    def ternary(self):
        cond = self.binary(0)
        if self.peek() == "?":
            self.eat("?")
            a = self.ternary()
            self.eat(":")
            b = self.ternary()
            return ("tern", cond, a, b)
        return cond

    def binary(self, level: int):
        if level >= len(self.PREC):
            return self.unary()
        node = self.binary(level + 1)
        while self.peek() in self.PREC[level]:
            op = self.eat()
            node = ("bin", op, node, self.binary(level + 1))
        return node

    def unary(self):
        tok = self.peek()
        if tok in ("-", "!", "~", "+"):
            self.eat()
            return ("un", tok, self.unary())
        return self.primary()

    def primary(self):
        tok = self.eat()
        if tok == "(":
            node = self.ternary()
            self.eat(")")
            return node
        # an integer constant's `U` and `L` suffixes do not change its value (`pl_w->atck_level ? 1U : 0U`, `src/s_pl20.c:1124`)
        if re.fullmatch(r"0[xX][0-9a-fA-F]+[uUlL]*", tok):
            return ("num", int(tok.rstrip("uUlL"), 16))
        if re.fullmatch(r"\d+[uUlL]*", tok):
            return ("num", int(tok.rstrip("uUlL")))
        if re.match(r"\d", tok):
            raise Unknown("float")
        if re.fullmatch(r"[A-Za-z_]\w*", tok):
            if self.peek() == "(":
                raise Unknown("call")
            if self.peek() == "[":
                idx = []
                while self.peek() == "[":
                    self.eat("[")
                    idx.append(self.ternary())
                    self.eat("]")
                return ("idx", tok, idx)
            return ("var", tok)
        raise Unknown(tok)


def _eval(node, env: Dict[str, int]) -> int:
    kind = node[0]
    if kind == "num":
        return node[1]
    if kind == "var":
        if node[1] in env:
            return env[node[1]]
        raise Unknown(node[1])
    if kind == "idx":
        cur = (env.get(TABLES_KEY) or {}).get(node[1])
        if cur is None:
            raise Unknown(node[1])
        for ix in node[2]:
            i = _eval(ix, env)
            if not isinstance(cur, list) or not 0 <= i < len(cur):
                raise Unknown("index")
            cur = cur[i]
        if isinstance(cur, list):
            raise Unknown("index")
        return c_eval(cur, env)
    if kind == "un":
        v = _eval(node[2], env)
        return {"-": -v, "!": int(not v), "~": ~v, "+": v}[node[1]]
    if kind == "tern":
        return _eval(node[2], env) if _eval(node[1], env) else _eval(node[3], env)
    op = node[1]
    if op == "&&":
        return int(bool(_eval(node[2], env)) and bool(_eval(node[3], env)))
    if op == "||":
        return int(bool(_eval(node[2], env)) or bool(_eval(node[3], env)))
    a, b = _eval(node[2], env), _eval(node[3], env)
    if op in ("/", "%") and b == 0:
        raise Unknown("div0")
    return {
        "|": a | b,
        "^": a ^ b,
        "&": a & b,
        "==": int(a == b),
        "!=": int(a != b),
        "<": int(a < b),
        "<=": int(a <= b),
        ">": int(a > b),
        ">=": int(a >= b),
        "<<": a << b,
        ">>": a >> b,
        "+": a + b,
        "-": a - b,
        "*": a * b,
        "/": int(a / b) if b else 0,
        "%": a % b if b else 0,
    }[op]


def _split_logic(text: str, op: str) -> List[str]:
    """`text` cut at the `&&` or `||` that are outside any brackets."""
    parts: List[str] = []
    depth = 0
    start = 0
    i = 0
    while i < len(text):
        ch = text[i]
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        elif depth == 0 and text.startswith(op, i):
            parts.append(text[start:i].strip())
            start = i + len(op)
            i += len(op) - 1
        i += 1
    parts.append(text[start:].strip())
    return parts


def c_eval(expr: str, env: Dict[str, int]) -> int:
    """Evaluate an integer C expression with names from `env`. Raises `Unknown` if impossible."""
    text = normalize_expr(expr)
    try:
        toks = _tokenize(text)
        if not toks:
            raise Unknown("empty")
        return _eval(_Parser(toks).parse(), env)
    except Unknown:
        # `0 && f(x)` and `1 || f(x)` are decided by the known operand even when the other cannot be evaluated
        for op, decisive in (("||", 1), ("&&", 0)):
            parts = _split_logic(text, op)
            if len(parts) > 1:
                for part in parts:
                    try:
                        if bool(c_eval(part, env)) == bool(decisive):
                            return decisive
                    except Unknown:
                        pass
        raise


def split_top_level(text: str, sep: str = ",") -> List[str]:
    parts: List[str] = []
    depth = 0
    start = 0
    for i, ch in enumerate(text):
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        elif ch == sep and depth == 0:
            parts.append(text[start:i].strip())
            start = i + 1
    tail = text[start:].strip()
    if tail:
        parts.append(tail)
    return parts


def ternary_branches(expr: str) -> Optional[Tuple[str, str, str]]:
    """Split a top-level `cond ? a : b` into (cond, a, b), or None when `expr` is not one."""
    text = expr.strip()
    while text.startswith("(") and balanced_paren(text, 0) == len(text) - 1:
        text = text[1:-1].strip()
    depth = 0
    q = -1
    nest = 0
    for i, ch in enumerate(text):
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        elif depth == 0 and ch == "?":
            if q < 0:
                q = i
            else:
                nest += 1
        elif depth == 0 and ch == ":" and q >= 0:
            if nest:
                nest -= 1
            else:
                return text[:q].strip(), text[q + 1:i].strip(), text[i + 1:].strip()
    return None


def balanced_paren(text: str, open_idx: int) -> int:
    """Index of the `)` matching the `(` at `open_idx`, or -1."""
    depth = 0
    for i in range(open_idx, len(text)):
        if text[i] == "(":
            depth += 1
        elif text[i] == ")":
            depth -= 1
            if depth == 0:
                return i
    return -1


# ---------------------------------------------------------------------------
# Versions (button strengths) and event extraction
# ---------------------------------------------------------------------------

Ver = Tuple[int, int]  # (atck_level: 0 light / 1 heavy, atck_pk: 0 punch / 1 kick)


@dataclass
class Event:
    kind: str  # "atck" | "char" | "spawn" | "timer" | "vercode"
    func: str
    line: int
    ver: Ver
    value: int = 0  # atck_no, anim number, timer value
    group: int = -1  # char: animation group
    name: str = ""  # spawn: effect function name; timer: field name
    args: Tuple[int, ...] = ()  # spawn: evaluated arguments after the work pointer
    tag: Tuple[Tuple[str, int], ...] = ()  # extra variable bindings used (e.g. sub_type)
    obj: str = ""  # work pointer the event applies to (`pl_w`, `ew`, ...)
    text: str = ""  # original source line, for notes


_IF_RE = re.compile(r"^(?:\}\s*)?(?:else\s+)?if\s*\(")
_ASSIGN_RE = re.compile(r"^(?:(\w+)\s*->\s*)?([A-Za-z_][\w\.]*)\s*(?:->\s*([\w\.]+))?\s*=(?!=)\s*(.+?)\s*;?\s*$")
_COMPOUND_RE = re.compile(r"^(\w+)\s*(<<|>>|[-+*/%&|^])=\s*(.+?)\s*;?\s*$")
# `pl_char_set2( w, group, no, frame )` plays animation `no` from frame `frame` (`src/pl_char.c:141-160`): its state is (group, no)
# when the frame is 0 (`_handle_statement`)
_CHAR_SET_RE = re.compile(r"\b(?:pl_char_set2?|ef_char_set|ef_char_set2)\s*\(\s*(\w+)\s*,\s*(.+)\)\s*;")
_SPAWN_RE = re.compile(r"\b((?:shl|pls)[0-9a-fA-F]{2}_[0-9a-fA-F]{2})(\w*?)_set\s*\(([^;]*)\)\s*;")
_COND_SPAWN_RE = re.compile(r"((?:shl|pls)[0-9a-fA-F]{2}_[0-9a-fA-F]{2})(\w*?)_set\s*\((.*)\)")
_TIMER_RE = re.compile(r"^(?:\w+\s*->\s*)?(timer\d|cancel_timer)\s*=(?!=)\s*(.+?)\s*;")


def cond_spawn(cond: str) -> Optional[re.Match]:
    """The spawn call an `if` condition always runs: its first operand, read through `!`, brackets, an assignment of the
    returned work and a test against 0 (`if( shl03_00_set( pl_w, 0, 0 ) ){`, `src/s_pl03.c:1483`; `if( !( pl_w->ef_w =
    shl15_02_set( pl_w, 0 ) ) ){`, `src/s_pl15.c:1402`; `if( ( pl_w->ef_w = shl14_02_set( pl_w, pl_w->type ) ) == 0 ){`,
    `src/s_pl14.c:1845`). A call in a later operand runs only when the operands before it let it, so it is not read."""
    e = _split_logic(_split_logic(cond, "||")[0], "&&")[0].strip()
    while True:
        prev = e
        e = re.sub(r"\s*[!=]=\s*0$", "", e).strip()
        if e.startswith("!"):
            e = e[1:].strip()
        if e.startswith("(") and balanced_paren(e, 0) == len(e) - 1:
            e = e[1:-1].strip()
        e = re.sub(r"^[A-Za-z_][\w\.]*(?:\s*->\s*[\w\.]+)?\s*=(?!=)\s*", "", e)
        if e == prev:
            break
    m = _COND_SPAWN_RE.fullmatch(e)
    if m is None or balanced_paren(e, e.index("(")) != len(e) - 1:
        return None
    return m
_VER_NAMES = ("atck_level", "atck_pk")
_RETURN_RE = re.compile(r"\breturn\b")


def _uses_version(expr: str) -> bool:
    return any(v in expr for v in _VER_NAMES)


_STANCE_TEST_RE = re.compile(
    r"^(?:pl_w\s*->\s*pl_stance\s*(==|!=)\s*STANCE_AIR|STANCE_AIR\s*(==|!=)\s*pl_w\s*->\s*pl_stance)$"
)


# include/pl_def.h:7-9. A walk's "ground" is the standing start: a `switch` on the stance (`buster_stand_init`,
# `src/s_pl1c.c:1969-1978`) tells it from the crouching one, and a test against STANCE_AIR takes both for the ground.
_STANCE_OF = {"STANCE_STAND": "ground", "STANCE_CROUCH": "crouch", "STANCE_AIR": "air"}
_STANCE_LABEL = {v: k for k, v in _STANCE_OF.items()}
_STANCE_SWITCH_RE = re.compile(r"^switch\s*\(\s*pl_w\s*->\s*pl_stance\s*\)\s*\{$")
_STANCE_SET_RE = re.compile(r"\bpl_w\s*->\s*pl_stance\s*=(?!=)")
_STANCE_SWITCH_HEADER_RE =re.compile(r"^switch\s*\(\s*pl_w\s*->\s*pl_stance\s*\)$")
_CASE_RE = re.compile(r"^(?:case\s+(\w+)|default)\s*:$")
_DISPATCH_RE = re.compile(r"\b(\w+)\s*\[\s*([^\]]+?)\s*\]\s*\(")


def _stance_switch_skips(fn: "CFunc", stance: str) -> Optional[Tuple[Set[int], Optional[int]]]:
    """For a walk that starts in `stance` ("ground", "crouch" or "air"), the lines of `fn`'s `switch( pl_w->pl_stance ){`
    blocks that do not run, and the line after which nothing more of `fn` runs (the closing line of a switch whose case
    returns), or None.

    The case that runs is the one labelled with the stance (`STANCE_STAND`, `STANCE_CROUCH`, `STANCE_AIR`), else `default`,
    else none; it runs on through the next labels until `break ;` or a `return` (`buster_stand_init`, `src/s_pl1c.c:1969-1978`).
    None when a switch has a brace inside it, a label other than those, a statement on a label's line, a conditional
    statement in the case that runs, a `goto` there, or a `break` that is not a line of its own: the walk then follows every
    case, as before. Also None when a switch is not at the top level of the function (inside any block, after a braceless
    `if`, `else`, `for` or `while` header, or after an assignment of `pl_w->pl_stance`): whether it runs, or with which stance,
    then depends on a condition or an earlier line the reader does not decide."""
    skip: Set[int] = set()
    stop: Optional[int] = None
    lines = [(ln, t.strip()) for ln, t in fn.lines]
    i = 0
    while i < len(lines):
        if not _STANCE_SWITCH_RE.match(lines[i][1]):
            i += 1
            continue
        before = lines[:i]
        if sum(t.count("{") - t.count("}") for _, t in before) != 1:
            return None
        if any(_STANCE_SET_RE.search(t) for _, t in before) or braceless_header_before(fn, lines[i][0]) is not None:
            return None
        body: List[Tuple[int, str]] = []
        j = i + 1
        while j < len(lines) and lines[j][1] != "}":
            if "{" in lines[j][1] or "}" in lines[j][1]:
                return None
            if lines[j][1]:
                body.append(lines[j])
            j += 1
        if j >= len(lines):
            return None
        close = lines[j][0]
        want = _STANCE_LABEL.get(stance)
        labels: Dict[int, str] = {}  # index in body -> the label's stance name, "" for `default`
        for k, (_, t) in enumerate(body):
            m = _CASE_RE.match(t)
            if m is None:
                if t.startswith(("case", "default")):
                    return None
                continue
            if m.group(1) is not None and m.group(1) not in _STANCE_LABEL.values():
                return None
            labels[k] = m.group(1) or ""
        start = next((k for k, lab in labels.items() if lab == want), None)
        if start is None:
            start = next((k for k, lab in labels.items() if lab == ""), None)
        runs: Set[int] = set()
        if start is not None:
            for ln, t in body[start + 1:]:
                if _CASE_RE.match(t):
                    continue
                if re.match(r"^break\s*;$", t):
                    break
                if re.match(r"^(?:if|else|for|while|do|switch)\b", t) or re.search(r"[;{}]\s*(?:if|else|for|while|do|switch)\b", t):
                    return None
                if re.search(r"\bgoto\b", t) or re.search(r"\bbreak\b", t):
                    return None
                runs.add(ln)
                if _RETURN_RE.search(t):
                    stop = close if stop is None else min(stop, close)
                    break
        skip |= {ln for ln, _ in body if ln not in runs}
        i = j + 1
    return skip, stop


_VALUE_SWITCH_RE = re.compile(r"^switch\s*\((.*)\)\s*\{$")


def _value_switch_skips(fn: "CFunc", value_of, defs: Dict[str, int]) -> Tuple[Set[int], Optional[int]]:
    """For each `switch( x ){` at the top level of `fn` whose value `value_of(x)` gives (an int, or None for a switch the walk
    does not decide), the lines of the cases that do not run, and the line after which nothing more of `fn` runs (the closing
    line of a switch whose taken case returns), or None.

    The case that runs is the one whose label `defs` evaluates to the value, else `default`, else none; it runs on through
    the next labels until `break ;` or a `return` (Sakura's `shl22_00_init_shot`, `switch( ew->type ){ case 0: no = 0 ; ...
    break ;`, `src/shl22_00.c:140-182`). A switch the reader does not understand is walked as before (every case): a brace
    inside it, a label it cannot evaluate, a statement on a label's line, a loop, a `goto`, a `continue` or a `break` that is
    not a line of its own in the case that runs, a one-line `if` or `else` there that returns or has its statement on the
    next line, or a switch that is not at the top level of the function. A one-line `if( c ) stmt ;` that stays in the case
    is walked as any other line (`if( !ew->disp_dir ) ew->pos.x -= 130.0f ;`, `:162`)."""
    skip: Set[int] = set()
    stop: Optional[int] = None
    lines = [(ln, t.strip()) for ln, t in fn.lines]
    i = 0
    while i < len(lines):
        m = _VALUE_SWITCH_RE.match(lines[i][1])
        if not m or _STANCE_SWITCH_RE.match(lines[i][1]):
            i += 1
            continue
        j = i + 1
        while j < len(lines) and lines[j][1] != "}":
            j += 1
        nxt = j + 1
        decided = _decide_value_switch(fn, lines, i, j, value_of(m.group(1)), defs)
        if decided is not None:
            s, returns = decided
            skip |= s
            if returns:
                stop = lines[j][0] if stop is None else min(stop, lines[j][0])
        i = nxt
    return skip, stop


def _decide_value_switch(fn: "CFunc", lines, i: int, j: int, value: Optional[int], defs: Dict[str, int]) -> Optional[Tuple[Set[int], bool]]:
    """The lines of the switch at `lines[i]` (closing at `lines[j]`) that do not run for `value`, and whether the case that
    runs returns; None when the reader does not decide it (see `_value_switch_skips`)."""
    if value is None or j >= len(lines):
        return None
    if sum(t.count("{") - t.count("}") for _, t in lines[:i]) != 1 or braceless_header_before(fn, lines[i][0]) is not None:
        return None
    body = [(ln, t) for ln, t in lines[i + 1:j] if t]
    if any("{" in t or "}" in t for _, t in body):
        return None
    start: Optional[int] = None
    default: Optional[int] = None
    for k, (_, t) in enumerate(body):
        lm = re.match(r"^(?:case\s+(.+?)|default)\s*:$", t)
        if lm is None:
            if t.startswith(("case", "default")):
                return None
            continue
        if lm.group(1) is None:
            default = k
            continue
        try:
            lab = c_eval(lm.group(1), dict(defs))
        except Unknown:
            return None
        if lab == value and start is None:
            start = k
    if start is None:
        start = default
    runs: Set[int] = set()
    returns = False
    if start is not None:
        for ln, t in body[start + 1:]:
            if re.match(r"^(?:case\s+.+?|default)\s*:$", t):
                continue
            if re.match(r"^break\s*;$", t):
                break
            if re.match(r"^(?:for|while|do|switch)\b", t) or re.search(r"[;{}]\s*(?:for|while|do|switch)\b", t):
                return None
            if re.search(r"\b(?:goto|break|continue)\b", t):
                return None
            conditional = re.match(r"^(?:if|else)\b", t) is not None or re.search(r"[;{}]\s*(?:if|else)\b", t) is not None
            if conditional and (_RETURN_RE.search(t) or is_control_header(t)):
                return None  # a one-line `if( c ) stmt ;` runs or not, but it must not leave the case
            runs.add(ln)
            if _RETURN_RE.search(t):
                returns = True
                break
    return {ln for ln, _ in body if ln not in runs}, returns


_VC_FIGHTER = r"(?:pl_w|ew\s*->\s*master_w)\s*->\s*team_type"
_VC_TEST_RE = re.compile(r"^(?:" + _VC_FIGHTER + r"\s*(==|!=)\s*3|3\s*(==|!=)\s*" + _VC_FIGHTER + r")$")


def _vc_test(cond: str) -> Optional[bool]:
    """For a condition that is `pl_w->team_type == 3` or `!= 3` (either operand order, in any number of parentheses), whether it
    names the Variable Counter fighter: True for `==`, False for `!=`. None for any other condition. A shot reads its fighter
    as `ew->master_w` (`src/shl06_00.c:136`), and that form counts too; a local pointer does not. `team_type` is 3 only in
    a Variable Counter (`src/pl_team.c:822`); an assist has 8 (`src/pl_team.c:982`) and a fighter in play has no such value."""
    c = cond.strip()
    while c.startswith("(") and balanced_paren(c, 0) == len(c) - 1:
        c = c[1:-1].strip()
    m = _VC_TEST_RE.match(c)
    if not m:
        return None
    return (m.group(1) or m.group(2)) == "=="


def _stance_test(cond: str) -> Optional[bool]:
    """For a condition that is `pl_w->pl_stance == STANCE_AIR` or `!= STANCE_AIR` (either operand order, in any number of
    parentheses), whether it holds in the air: True for `==`, False for `!=`. None for any other condition."""
    c = cond.strip()
    while c.startswith("(") and balanced_paren(c, 0) == len(c) - 1:
        c = c[1:-1].strip()
    m = _STANCE_TEST_RE.match(c)
    if not m:
        return None
    return (m.group(1) or m.group(2)) == "=="


_HEADER_RE = re.compile(r"^(else\s+if|if)\s*\(")


def enclosing_guards(fn: CFunc, lineno: int) -> List[Tuple[str, bool]]:
    """The `if` conditions a statement on line `lineno` of `fn` sits under, each with the truth it needs: `[(cond, True)]` inside
    `if( cond ){`, `[(cond, False)]` in its `else {`, and an `else if( c2 ){` adds `(cond, False), (c2, True)`.

    Only block forms are read (`if( c ){ ... } else { ... }`; the one-line `if( c ) stmt ;` is the caller's to give). The lines
    before `lineno` are scanned for `{` `}` and `;`, so a statement after a closed block is not under its condition."""
    stack: List[Tuple[List[Tuple[str, bool]], Optional[List[Tuple[str, bool]]]]] = []  # per open block: its guards, the chain to continue
    chain: Dict[int, List[Tuple[str, bool]]] = {}  # depth -> negated conditions of the `if` chain that closed there
    header: List[str] = []
    paren = 0
    for ln, text in fn.lines:
        if ln >= lineno:
            break
        for ch in text + " ":
            if ch == "(":
                paren += 1
            elif ch == ")":
                paren -= 1
            elif paren <= 0 and ch == ";":
                chain.pop(len(stack), None)
                header = []
                continue
            elif paren <= 0 and ch == "{":
                h = "".join(header).strip()
                depth = len(stack)
                m = _HEADER_RE.match(h)
                guards: List[Tuple[str, bool]] = []
                neg: Optional[List[Tuple[str, bool]]] = None
                if m:
                    end = balanced_paren(h, m.end() - 1)
                    if end > 0:
                        cond = h[m.end(): end].strip()
                        prior = chain.get(depth, []) if m.group(1).startswith("else") else []
                        guards = prior + [(cond, True)]
                        neg = prior + [(cond, False)]
                elif re.fullmatch(r"else", h):
                    guards = chain.get(depth, [])
                chain.pop(depth, None)
                stack.append((guards, neg))
                header = []
                continue
            elif paren <= 0 and ch == "}":
                if stack:
                    _, neg = stack.pop()
                    if neg is not None:
                        chain[len(stack)] = neg
                    else:
                        chain.pop(len(stack), None)
                header = []
                continue
            header.append(ch)
    return [g for guards, _ in stack for g in guards]


_BRACELESS_HEADER_RE = re.compile(r"^(?:\}\s*)?(?:else\s+if\s*\(.*\)|if\s*\(.*\)|else|for\s*\(.*\)|while\s*\(.*\)|do)$")


def enclosing_blocks(fn: CFunc, lineno: int) -> List[str]:
    """The header text of every block (`{ ... }`) that line `lineno` of `fn` sits in, outermost first, the function's own body
    left out: `if( c )` for an `if` block, `else`, `switch( x )`, `for( ... )`, `while( c )`, and "" for a bare `{`. Like
    `enclosing_guards` it scans the lines before `lineno` for `{`, `}` and `;`."""
    stack: List[str] = []
    header: List[str] = []
    paren = 0
    for ln, text in fn.lines:
        if ln >= lineno:
            break
        for ch in text + " ":
            if ch == "(":
                paren += 1
            elif ch == ")":
                paren -= 1
            elif paren <= 0 and ch == ";":
                header = []
                continue
            elif paren <= 0 and ch == "{":
                stack.append("".join(header).strip())
                header = []
                continue
            elif paren <= 0 and ch == "}":
                if stack:
                    stack.pop()
                header = []
                continue
            header.append(ch)
    return stack[1:]


def is_control_header(text: str) -> bool:
    """Whether the line `text` is a control header with no brace and no statement (`if( c )`, `else`, `for( ... )`, `while( c )`,
    `do`): the statement on the next line is its body."""
    return _BRACELESS_HEADER_RE.match(text.strip()) is not None


def braceless_header_before(fn: CFunc, lineno: int) -> Optional[str]:
    """The header (`if( c )`, `else`, `for( ... )`, `while( c )`, `do`) that stands alone on the last line before `lineno` and
    governs the statement on `lineno` without a brace, or None."""
    prev = next((t.strip() for ln, t in reversed(fn.lines) if ln < lineno and t.strip()), "")
    return prev if is_control_header(prev) else None


class FunctionWalker:
    """Walk one function's lines in order, tracking per-version variable values and branch scopes."""

    def __init__(
        self,
        defs: Dict[str, int],
        versions: Sequence[Ver],
        extra: Optional[Dict[str, Sequence[int]]] = None,
        form_env: Optional[Dict[str, int]] = None,
        tables: Optional[Dict[str, list]] = None,
        refs: bool = False,
        ternary_targets: bool = False,
        atck_tables: Optional[Dict[str, list]] = None,
        sp_type: Optional[int] = None,
        level_map: Optional[Dict[Ver, int]] = None,
        track_level: bool = False,
        stance: Optional[str] = None,
        start: Optional[Dict[str, int]] = None,
        standard: bool = False,
    ) -> None:
        """`ternary_targets` makes a `pl_char_set` whose state number is `cond ? a : b` with an unknown condition
        report both targets (the editor's grouping uses it; the move catalog's claims leave it off).
        `form_env` pins fields of the fighter that never change inside the move (a character's form, `obj_flag`):
        a condition that reads one is decided here instead of being ignored, an assignment to one is not followed,
        and the integer `tables` (plus those the function declares) can be indexed. `refs` makes `walk` also report
        the functions and `com_*` arrays each reachable line names (events `call` / `comref`).

        `atck_tables` are the integer tables a hit row may be read from (`atck_no = titan_atck[atck_level]`): the walk indexes
        them for that assignment whatever the mode (the function's own `static` tables are read too). Such a read happens only
        where the code can reach it for the move being walked: `sp_type` is the move's `pl_sp_type`, and an enclosing `if` that tests
        `pl_sp_type` (Gambit's `if( pl_sp_type == pl28_sp_slash2 )` before `slash_atck[2]`) must be true for it (an unknown
        `sp_type`, or a test the walk cannot evaluate, reads no table: the row stays as it was without tables). `level_map` is the
        `atck_level` the move's command check enters with, per (level, pk) of the button (`coil_ck` turns a heavy punch into 1
        and a light one into 2); a combo it does not name enters with its own level. `track_level` makes the walk report the
        command check's own `atck_level = ...` assignments (events `level`), which is how `level_map` is read.

        `stance` ("ground", "crouch" or "air") is the stance the move starts in. It decides an `if` whose whole condition is
        `pl_w->pl_stance == STANCE_AIR` or `!= STANCE_AIR` (either operand order), and the `cond ? a : b` state of a
        `pl_char_set` whose condition is one (`s_pl35.c:1444`). A line that runs and assigns `pl_w->pl_stance` changes it:
        directly in a branch of a decided test, `STANCE_STAND`, `STANCE_CROUCH` or `STANCE_AIR` gives the stance it names
        (`judgement_init`, `s_pl35.c:1398-1399`); anywhere else the stance is not known from there, and such an `if` is walked
        as any other. "crouch" is the crouching ground start: a `switch( pl_w->pl_stance )` takes the case of the walk's
        stance, "ground" being the standing one (`_stance_switch_skips`). A walk with a stance and a `start` runs the routine
        of one stance, and it also reads the spawn call an `if` condition runs (`cond_spawn`: Morrigan's ground Soul Fist
        leaves from `if( shl03_00_set( pl_w, 0, 0 ) ){`, `s_pl03.c:1483`), so that stance's own shot is among its states.

        `start` gives fields of the fighter their value when the move starts (`{"routine_2": 0}`: the value its command check
        sets). The walk then records, in `dispatch`, the indices each jump-table call indexed by one of them takes ((file line, table, index expression) ->
        indices, None when the walk does not know them), and in `assigned` the values the move gives the field (None for a
        value it cannot read or an increment).

        `standard` says the move is a standard move or an assist, never a Variable Counter: an `if` whose whole condition is
        `pl_w->team_type == 3` or `!= 3` is decided (`_vc_test`), as `mark_hit_row` leaves the `+ 28` a team_type 3 fighter adds
        (`s_pl23.c:1530`). Cyclops's `blast_init` gives `no = pl_w->atck_level + 0x31 ;` and `if( pl_w->team_type == 3 ) no =
        0x41 ;` (`src/s_pl06.c:1142-1143`): the fighter and the assist play row 0x31 or 0x32.

        `unread_chars` collects the `pl_char_set` calls that run for a version and whose state cannot be read.

        `live` collects, per function, the lines that run for at least one version in the walked form."""
        self.defs = defs
        self.versions = list(versions)
        self.extra = dict(extra or {})
        self.form_env = dict(form_env or {})
        self.tables = dict(tables or {})
        self.refs = refs
        self.ternary_targets = ternary_targets
        self.live: Dict[str, Set[int]] = {}
        self._tbl: Dict[str, list] = dict(self.tables)
        self.atck_tables = dict(atck_tables or {})
        self._atck_tbl: Dict[str, list] = dict(self.atck_tables)
        self.sp_type = sp_type
        self.level_map = dict(level_map or {})
        self.track_level = track_level
        self.stance = stance if stance in ("ground", "crouch", "air") else None
        self._stance_direct = False  # the statement being handled sits directly in a branch of a stance test the walk decides
        self.unread_chars: Set[Tuple[str, int]] = set()  # (function, line) of each `pl_char_set` that runs and whose state the walk cannot read
        self._inline_guard: Optional[Tuple[str, bool]] = None  # the `if( c )` of the one-line statement being handled
        self.start = dict(start or {})
        self.standard = standard
        self._switch_decided: Set[str] = set()  # the functions whose `switch( pl_w->pl_stance )` blocks the walk decides
        self._stance_walk = self.stance is not None and bool(self.start)  # the walk reads a spawn in an `if` condition
        self.dispatch: Dict[Tuple[int, str, str], Optional[Set[int]]] = {}
        self.dispatch_fn: Dict[Tuple[int, str, str], str] = {}  # key of a `dispatch` call -> its function
        self.assigned: Dict[str, Set[Optional[int]]] = {}
        self.env: Dict[Ver, Dict[str, int]] = {}
        for v in self.versions:
            self.env[v] = {"atck_level": v[0], "atck_pk": v[1], **self.start}

    def _combos(self) -> List[Dict[str, int]]:
        if not self.extra:
            return [{}]
        keys = list(self.extra)
        return [dict(zip(keys, vals)) for vals in itertools.product(*(self.extra[k] for k in keys))]

    def _env_for(self, v: Ver, combo: Dict[str, int]) -> Dict[str, int]:
        e = dict(self.defs)
        e.update(self.env[v])
        e.update(combo)
        e.update(self.form_env)
        if self._tbl:
            e[TABLES_KEY] = self._tbl  # type: ignore[assignment]
        return e

    def _assigned_value(self, rhs: str, v: Ver) -> int:
        """The value an assignment gives a field in version `v`. A value the walk's own fields give is that value; a value that
        reads a field only the spawn pins (`extra`: a shot's `type` and `sub_type`) is the one every pinned combination gives.
        Psylocke's shot sets `ew->char_no.b.no = ew->type + 2 ;` and plays `pl_char_set( ew, ew->char_no.b.grp,
        ew->char_no.b.no )` (`src/shl08_00.c:102-104`), with the type its spawn gives (`src/s_pl08.c:1322-1323`). Raises
        `Unknown` when the combinations disagree or one cannot be read."""
        try:
            return c_eval(rhs, self._env_for(v, {}))
        except Unknown:
            if not self.extra:
                raise
        vals = {c_eval(rhs, self._env_for(v, combo)) for combo in self._combos()}
        if len(vals) != 1:
            raise Unknown(rhs)
        return vals.pop()

    def _switch_value(self, expr: str) -> Optional[int]:
        """The one value `switch( expr )` has in every version and combination of this walk, or None. Only a switch on the
        values the walk pins (`extra`: a shot's `type` and `sub_type` from its spawn; `form_env`: the form) is decided, so a
        value left over from an earlier function or line cannot decide it."""
        n = normalize_expr(expr)
        names = set(re.findall(r"\b[A-Za-z_]\w*\b", n))
        pinned = set(self.extra) | set(self.form_env)
        if not names or not names <= pinned:
            return None
        vals: Set[int] = set()
        for v in self.versions:
            for combo in self._combos():
                try:
                    vals.add(c_eval(n, self._env_for(v, combo)))
                except Unknown:
                    return None
        return next(iter(vals)) if len(vals) == 1 else None

    def _uses_form(self, expr: str) -> bool:
        if not self.form_env:
            return False
        n = normalize_expr(expr)
        return any(re.search(rf"\b{re.escape(k)}\b", n) for k in self.form_env)

    def _guards(self, fn: CFunc, lineno: int) -> List[Tuple[str, bool]]:
        """The conditions on `pl_sp_type` that the statement being handled sits under (see `enclosing_guards`)."""
        guards = enclosing_guards(fn, lineno)
        if self._inline_guard is not None:
            guards.append(self._inline_guard)
        return [g for g in guards if re.search(r"\bpl_sp_type\b", normalize_expr(g[0]))]

    def _guards_hold(self, guards: Sequence[Tuple[str, bool]], env: Dict[str, int]) -> bool:
        """Whether every `pl_sp_type` condition in `guards` has the truth the statement needs for this move. A condition the walk
        cannot evaluate (the move's `pl_sp_type` is not given, or it names something unknown) does not hold."""
        if not guards:
            return True
        env = dict(env)
        if self.sp_type is not None:
            env["pl_sp_type"] = self.sp_type
        for cond, want in guards:
            try:
                if bool(c_eval(cond, env)) != want:
                    return False
            except Unknown:
                return False
        return True

    def _guards_refuted(self, guards: Sequence[Tuple[str, bool]], env: Dict[str, int]) -> bool:
        """Whether a `pl_sp_type` condition in `guards` evaluates, for the move walked, to the other truth than the statement
        needs. Unlike `_guards_hold`, a condition the walk cannot evaluate refutes nothing."""
        env = {**env, "pl_sp_type": self.sp_type}
        for cond, want in guards:
            try:
                if bool(c_eval(cond, env)) != want:
                    return True
            except Unknown:
                continue
        return False

    def _scan_cond_refs(self, cond: str, lineno: int, fn: CFunc, allowed: Set[Ver], events: List[Event]) -> None:
        """The references in an `if` condition, not counting the operands of `&&` that a false form test skips."""
        if not self.form_env:
            self._scan_refs(cond, lineno, fn, allowed, events)
            return
        env = {**self.form_env}
        for part in _split_logic(normalize_expr(cond), "&&"):
            self._scan_refs(part, lineno, fn, allowed, events)
            try:
                if not c_eval(part, env):
                    return
            except Unknown:
                pass

    def _scan_refs(self, text: str, lineno: int, fn: CFunc, allowed: Set[Ver], events: List[Event]) -> None:
        if not self.refs or not allowed:
            return
        v = min(allowed)
        for m in re.finditer(r"\b(com_\w+)\b", text):
            events.append(Event("comref", fn.name, lineno, v, name=m.group(1), text=text))
        for m in re.finditer(r"\b([A-Za-z_]\w*)\s*\(", text):
            if m.group(1) not in _NOT_FUNC:
                events.append(Event("call", fn.name, lineno, v, name=m.group(1), text=text))

    def _cond_set(self, cond: str) -> Optional[Set[Ver]]:
        """Versions for which `cond` is true, or None if it does not depend on the button (or is unknown).

        A stance test the walk decides (`stance`) is true for every version or for none."""
        on_air = _stance_test(cond) if self.stance is not None else None
        if on_air is not None:
            return set(self.versions) if on_air == (self.stance == "air") else set()
        vc = _vc_test(cond) if self.standard else None
        if vc is not None:
            return set() if vc else set(self.versions)
        if not (_uses_version(cond) or self._uses_form(cond)):
            return None
        out: Set[Ver] = set()
        for v in self.versions:
            try:
                if c_eval(cond, self._env_for(v, {})):
                    out.add(v)
            except Unknown:
                return None
        return out

    def walk(self, fn: CFunc, base_allowed: Optional[Set[Ver]] = None) -> List[Event]:
        events: List[Event] = []
        # a walk with a pinned form, or with pinned `extra` values (a shot walked for the type its spawn gives), reads the function's
        # own `static` tables: Sakura's shot plays `shl22_00_char_tbl[no]` with `no` from its `switch( ew->type )` (`src/shl22_00.c:129,190`)
        self._tbl = {**self.tables, **parse_int_tables(fn.text)} if self.form_env else (parse_int_tables(fn.text) if self.extra else {})
        self._atck_tbl = {**self.atck_tables, **parse_int_tables(fn.text)}
        allowed_base: Set[Ver] = set(base_allowed) if base_allowed is not None else set(self.versions)
        scopes: List[Tuple[int, Optional[Set[Ver]], Optional[Set[Ver]], bool]] = []  # depth, restrict, cond, has_return
        pending_else: Optional[Set[Ver]] = None
        depth = 0
        stance_depths: Set[int] = set()  # the depths of the open blocks of an `if` the walk's `stance` decides
        stance_closed = False  # the block that closed last is one of those
        pending_stance = False  # the `if` that `pending_else` belongs to is a stance test the walk decides
        skip: Set[int] = set()  # the lines of a `switch` on the stance that the walk's stance does not run
        stop: Optional[int] = None  # nothing after this line runs: the case that ran returned
        if self.stance is not None and re.search(r"\bswitch\s*\(\s*pl_w\s*->\s*pl_stance\s*\)", fn.text):
            decided = _stance_switch_skips(fn, self.stance)
            if decided is not None:
                skip, stop = decided
                self._switch_decided.add(fn.name)
        if (self.extra or self.form_env) and re.search(r"\bswitch\s*\(", fn.text):
            vskip, vstop = _value_switch_skips(fn, self._switch_value, self.defs)
            skip |= vskip
            if vstop is not None:
                stop = vstop if stop is None else min(stop, vstop)

        def current_allowed() -> Set[Ver]:
            allowed = set(allowed_base)
            for _, restrict, _, _ in scopes:
                if restrict is not None:
                    allowed &= restrict
            return allowed

        for lineno, raw_line in fn.lines:
            if stop is not None and lineno > stop:
                allowed_base = set()
            if lineno in skip:
                continue
            line = raw_line.strip()
            if not line:
                continue
            opens = line.count("{")
            closes = line.count("}")

            starts_close = line.startswith("}")
            if starts_close:
                for _ in range(closes if closes else 1):
                    depth -= 1
                    popped = None
                    stance_closed = False
                    while scopes and scopes[-1][0] > depth:
                        popped = scopes.pop()
                        stance_closed = popped[0] in stance_depths
                        stance_depths.discard(popped[0])
                    if popped is not None and popped[2] is not None:
                        # block of a version-dependent `if`: remember for an `else` and for an early `return`
                        pending_else = popped[2]
                        pending_stance = stance_closed
                        if popped[3] and depth == 1 and not re.match(r"^\}\s*else", line):
                            allowed_base &= set(self.versions) - popped[2]
                            pending_else = None
                    elif popped is not None:
                        pending_else = None
                rest = line.lstrip("}").strip()
                if rest.startswith("else") and pending_else is not None:
                    restrict_else = set(self.versions) - pending_else
                    body = rest[4:].strip()
                    if pending_stance and body and not body.startswith("{") and not re.match(r"if\s*\(", body):
                        # `} else stmt ;` after a decided stance test: the statement is the whole else branch
                        self._stance_direct = True
                        self._handle_statement_text(body, lineno, fn, restrict_else & current_allowed(), events)
                        self._stance_direct = False
                        pending_else = None
                        continue
                    m_ei = re.match(r"else\s+if\s*\(", rest)
                    if m_ei:
                        cond_end = balanced_paren(rest, rest.index("("))
                        cset = self._cond_set(rest[rest.index("(") + 1 : cond_end]) if cond_end > 0 else None
                        if cond_end > 0 and restrict_else & current_allowed():
                            self.live.setdefault(fn.name, set()).add(lineno)
                            self._scan_cond_refs(rest[rest.index("(") + 1 : cond_end], lineno, fn, restrict_else & current_allowed(), events)
                        restrict_else = restrict_else & cset if cset is not None else restrict_else
                    scopes.append((depth + 1, restrict_else, None, False))
                    depth += 1
                    if pending_stance and not m_ei:
                        stance_depths.add(depth)
                    pending_else = None
                    continue
                if rest.startswith("else"):
                    scopes.append((depth + 1, None, None, False))
                    depth += 1
                    pending_else = None
                    continue
                line = rest
                opens = line.count("{")
                if not line:
                    continue
            else:
                depth_before = depth

            if line.startswith("else") and pending_else is not None and not starts_close:
                restrict_else = set(self.versions) - pending_else
                pending_else = None
                body = line[4:].strip()
                if body.startswith("{") or not body:
                    scopes.append((depth + 1, restrict_else, None, False))
                    depth += 1
                    if pending_stance:
                        stance_depths.add(depth)
                    continue
                self._stance_direct = pending_stance
                self._handle_statement_text(body, lineno, fn, restrict_else & current_allowed(), events)
                self._stance_direct = False
                continue

            m_if = _IF_RE.match(line)
            if m_if:
                open_idx = line.index("(", m_if.start())
                close_idx = balanced_paren(line, open_idx)
                if close_idx > 0:
                    cond = line[open_idx + 1 : close_idx]
                    rest = line[close_idx + 1 :].strip()
                    cset = self._cond_set(cond)
                    if current_allowed():
                        self.live.setdefault(fn.name, set()).add(lineno)
                        self._scan_cond_refs(cond, lineno, fn, current_allowed(), events)
                        spawn = cond_spawn(cond)
                        if spawn is not None:
                            self._spawn_events(spawn, cond, lineno, fn, events, current_allowed(), need_args=True)
                    if rest == "" or rest == "{":
                        scopes.append((depth + 1, cset, cset, False))
                        depth += 1
                        if self.stance is not None and _stance_test(cond) is not None:
                            stance_depths.add(depth)
                        pending_else = None
                        continue
                    # same-line statement(s): `if( c ) A ; [else B ;]`
                    then_txt, else_txt = rest, ""
                    em = re.search(r";\s*else\b", rest)
                    if em:
                        then_txt = rest[: em.start() + 1]
                        else_txt = rest[em.end() :].strip()
                    allowed = current_allowed()
                    decided = self.stance is not None and _stance_test(cond) is not None
                    self._stance_direct = decided
                    if cset is None:
                        self._inline_guard = (cond, True)
                        self._handle_statement_text(then_txt, lineno, fn, allowed, events)
                        if else_txt:
                            self._inline_guard = (cond, False)
                            self._handle_statement_text(else_txt, lineno, fn, allowed, events)
                        self._inline_guard = None
                    else:
                        self._inline_guard = (cond, True)
                        self._handle_statement_text(then_txt, lineno, fn, allowed & cset, events)
                        if else_txt:
                            self._inline_guard = (cond, False)
                            self._handle_statement_text(else_txt, lineno, fn, allowed - cset, events)
                        self._inline_guard = None
                        if not else_txt and _RETURN_RE.search(then_txt) and len(scopes) == 0:
                            allowed_base &= set(self.versions) - cset
                    self._stance_direct = False
                    pending_else = cset if not else_txt else None
                    pending_stance = decided and not else_txt
                    continue

            if line == "{":
                depth += 1
                scopes.append((depth, None, None, False))
                continue

            if re.match(r"^else\b", line):
                # `else stmt ;` after a one-line `if` whose condition did not depend on the button
                line = line[4:].strip()
                pending_else = None
                if not line:
                    continue
                if line.startswith("{"):
                    depth += 1
                    scopes.append((depth, None, None, False))
                    continue

            allowed = current_allowed()
            self._stance_direct = bool(scopes) and scopes[-1][0] in stance_depths
            if _RETURN_RE.search(line) and scopes:
                top = scopes[-1]
                scopes[-1] = (top[0], top[1], top[2], True)
            self._handle_statement_text(line, lineno, fn, allowed, events)
            if opens or closes:
                depth += opens - (closes if not starts_close else 0)
            pending_else = None
        return events

    # -- statement handling ---------------------------------------------------

    def _handle_statement_text(
        self, text: str, lineno: int, fn: CFunc, allowed: Set[Ver], events: List[Event]
    ) -> None:
        if not allowed:
            return
        self.live.setdefault(fn.name, set()).add(lineno)
        for stmt in split_top_level(text, ";"):
            stmt = stmt.strip().lstrip("{}").strip()
            if not stmt:
                continue
            self._handle_statement(stmt + " ;", lineno, fn, allowed, events)

    def _runs_for_sure(self, fn: CFunc, lineno: int) -> bool:
        """Whether the statement being handled on line `lineno` runs in every walk of this function: it sits in no block but
        branches of an `if` whose condition the walk decides (a button test, a stance test, `team_type == 3`), and no
        undecided `if`, `for` or `while` governs it without a brace or on its own line."""
        for header in enclosing_blocks(fn, lineno):
            if _HEADER_RE.match(header) is None and header != "else":
                if _STANCE_SWITCH_HEADER_RE.match(header) and fn.name in self._switch_decided:
                    continue  # the case the walk's stance takes (`_stance_switch_skips`): the lines of the other cases do not reach here
                return False  # another switch, for, while, do, a bare block
        guards = enclosing_guards(fn, lineno)
        if self._inline_guard is not None:
            guards.append(self._inline_guard)
        if any(self._cond_set(cond) is None for cond, _ in guards):
            return False
        loose = braceless_header_before(fn, lineno)
        if loose is not None:
            m = _HEADER_RE.match(loose)
            if m is None or loose.startswith("else"):
                return False
            end = balanced_paren(loose, m.end() - 1)
            if end != len(loose) - 1 or self._cond_set(loose[m.end(): end]) is None:
                return False
        return True

    def _track_start(self, stmt: str, lineno: int, fn: CFunc, allowed: Set[Ver]) -> None:
        """The `start` fields: the indices of a jump-table call indexed by one (`sp_soul_jmp[pl_w->routine_2]`, `src/s_pl03.c:1446`),
        and an increment of one, which leaves its value unknown."""
        for m in _DISPATCH_RE.finditer(stmt):
            idx = normalize_expr(m.group(2))
            if idx not in self.start:
                continue
            vals: Optional[Set[int]] = set()
            for v in sorted(allowed):
                try:
                    vals.add(c_eval(idx, self._env_for(v, {})))  # type: ignore[union-attr]
                except Unknown:
                    vals = None
                    break
            key = (lineno, m.group(1), idx)
            prev = self.dispatch.get(key, set())
            self.dispatch[key] = None if vals is None or prev is None else prev | vals
            self.dispatch_fn[key] = fn.name
        for f in self.start:
            if re.search(rf"\bpl_w\s*->\s*{f}\s*(?:\+\+|--|[-+*/%&|^]=)|(?:\+\+|--)\s*pl_w\s*->\s*{f}\b", stmt):
                for v in allowed:
                    self.env[v].pop(f, None)
                self.assigned.setdefault(f, set()).add(None)

    def _handle_statement(self, stmt: str, lineno: int, fn: CFunc, allowed: Set[Ver], events: List[Event]) -> None:
        self._scan_refs(stmt, lineno, fn, allowed, events)
        if self.start:
            self._track_start(stmt, lineno, fn, allowed)
        m = _CHAR_SET_RE.search(stmt)
        if m:
            obj = m.group(1)
            parts = split_top_level(m.group(2))
            if len(parts) >= 2:
                from_frame = re.search(r"\bpl_char_set2\s*\(", stmt) is not None
                # a state under a `pl_sp_type` test that is false for the move walked belongs to another move that shares the
                # routine (Gambit's `slash_init`, `src/s_pl28.c:1335-1350`); a test the walk cannot evaluate keeps the state
                sp_guards = self._guards(fn, lineno) if self.sp_type is not None else []
                for v in sorted(allowed):
                    for combo in self._combos():
                        env = self._env_for(v, combo)
                        if sp_guards and self._guards_refuted(sp_guards, env):
                            continue
                        if from_frame:
                            # a state starts at its first frame; one that starts at a later frame (a direction sheet, `tbl[ew->dir]`)
                            # is not that state, so only a start frame the walk reads as 0 counts
                            try:
                                if len(parts) != 3 or c_eval(parts[2], env) != 0:
                                    continue
                            except Unknown:
                                continue
                        try:
                            grp = c_eval(parts[0], env)
                            nos = [c_eval(parts[1], env)]
                        except Unknown:
                            # `cond ? a : b` whose condition is not known here (pl_stance, a work field): the
                            # call can go to either state, so claim both (derivation rule "ternary targets").
                            # A stance test the walk decides picks its branch (`s_pl35.c:1444`).
                            tern = ternary_branches(parts[1]) if self.ternary_targets or self.stance is not None else None
                            on_air = _stance_test(tern[0]) if tern is not None and self.stance is not None else None
                            if tern is None or (on_air is None and not self.ternary_targets):
                                self.unread_chars.add((fn.name, lineno))
                                continue
                            try:
                                grp = c_eval(parts[0], env)
                                if on_air is not None:
                                    nos = [c_eval(tern[1] if on_air == (self.stance == "air") else tern[2], env)]
                                else:
                                    nos = [c_eval(tern[1], env), c_eval(tern[2], env)]
                            except Unknown:
                                self.unread_chars.add((fn.name, lineno))
                                continue
                        for no in nos:
                            events.append(
                                Event("char", fn.name, lineno, v, no, grp, obj=obj, tag=_tag(combo, parts, self.extra), text=stmt)
                            )
            return
        m = _SPAWN_RE.search(stmt)
        if m:
            self._spawn_events(m, stmt, lineno, fn, events, allowed)
            return
        m = _TIMER_RE.match(stmt)
        if m:
            for v in sorted(allowed):
                try:
                    val = c_eval(m.group(2), self._env_for(v, {}))
                except Unknown:
                    continue
                events.append(Event("timer", fn.name, lineno, v, val, name=m.group(1), text=stmt))
        if self.form_env:
            mc_ = _COMPOUND_RE.match(stmt)
            if mc_:  # `no <<= 1` is `no = no << 1`
                stmt = f"{mc_.group(1)} = {mc_.group(1)} {mc_.group(2)} ( {mc_.group(3)} ) ;"
        m = _ASSIGN_RE.match(stmt)
        if m and not stmt.lstrip().startswith(("if", "for", "while")):
            obj = m.group(1) or ""
            lhs = m.group(2) if not m.group(3) else f"{m.group(2)}_{m.group(3)}"
            lhs = lhs.replace(".", "_")
            rhs = m.group(4).rstrip(";").strip()
            if lhs == "pl_stance" and obj == "pl_w":
                # the move changes its stance. Directly in a branch the walk's stance decides, the assignment runs whenever the
                # branch does, so the stance is the one it assigns; anywhere else a later test of it is not decided by the start.
                self.stance = _STANCE_OF.get(rhs) if self._stance_direct else None
            if lhs == "atck_no" and obj not in ("em", "em_w", "target_w", "tw"):
                from_table = any(t in self._atck_tbl for t in re.findall(r"\b(\w+)\s*\[", rhs))
                guards = self._guards(fn, lineno) if from_table else []
                for v in sorted(allowed):
                    for combo in self._combos():
                        env = self._env_for(v, combo)
                        if from_table:
                            env[TABLES_KEY] = {**(env.get(TABLES_KEY) or {}), **self._atck_tbl}  # type: ignore[assignment]
                            if v in self.level_map:
                                env["atck_level"] = self.level_map[v]  # the level the command check enters the move with
                            if not self._guards_hold(guards, env):
                                continue
                        try:
                            val = c_eval(rhs, env) & 0x7F
                        except Unknown:
                            continue
                        events.append(Event("atck", fn.name, lineno, v, val, obj=obj or "pl_w", tag=_tag(combo, [rhs], self.extra), text=stmt))
                        self.env[v]["atck_no"] = val
                return
            if lhs in _VER_NAMES:
                if self.track_level and lhs == "atck_level" and obj in ("", "pl_w"):
                    for v in sorted(allowed):
                        try:
                            val: Optional[int] = c_eval(rhs, self._env_for(v, {}))
                        except Unknown:
                            val = None
                        events.append(Event("level", fn.name, lineno, v, -1 if val is None else val, name="" if val is not None else "unknown", text=stmt))
                return
            if _uses_version(rhs) and not re.search(r"\b(?:pl_char_set|pl_)\w*\(", rhs):
                # something other than animation/hit data differs by button (positions, speeds, ...)
                for v in sorted(allowed):
                    events.append(Event("vercode", fn.name, lineno, v, name=lhs, text=stmt))
            if lhs in self.form_env:
                return  # the form is pinned for the whole walk, whatever the move does to it
            sure = not (lhs in self.start and obj == "pl_w") or self._runs_for_sure(fn, lineno)
            for v in sorted(allowed):
                try:
                    self.env[v][lhs] = self._assigned_value(rhs, v)
                except Unknown:
                    self.env[v].pop(lhs, None)
                if lhs in self.start and obj == "pl_w":
                    if not sure:
                        # the move gives the field this value only when a condition the walk does not decide holds: from here on the
                        # field is the start value or this one, so a jump table indexed by it takes every entry
                        self.env[v].pop(lhs, None)
                    self.assigned.setdefault(lhs, set()).add(self.env[v].get(lhs))
            return
        if _uses_version(stmt) and not stmt.startswith(("if", "else", "for", "while")):
            for v in sorted(allowed):
                events.append(Event("vercode", fn.name, lineno, v, name="", text=stmt))

    def _spawn_events(
        self, m: re.Match, stmt: str, lineno: int, fn: CFunc, events: List[Event], allowed: Set[Ver], need_args: bool = False
    ) -> None:
        """One `spawn` event per version and form for the call `m` matched (`shlXX_YY_set( pl_w, args )`).

        `need_args` (a call in an `if` condition) gives no event for a version whose arguments the walk cannot read: the shot's
        type is then unknown, and the walk of an unknown type takes every type the shot's tables name. An argument that reads a
        field the function steps (`++`, `--`, `+=`, ...) is not read either, because the walk does not follow those steps:
        `magic_shot` spawns `shl04_01_set( pl_w, pl_w->timer0 )` in the branch of `if( ++ pl_w->timer0 >= 4 )` that runs for 1
        to 3 (`src/s_pl04.c:1508,1523`), while the walk still holds the 0 `magic_init` gave."""
        prefix, mid, argtxt = m.group(1), m.group(2), m.group(3)
        args_src = split_top_level(argtxt)[1:]  # drop the work pointer
        if need_args and any(_stepped_in(fn, name) for a in args_src for name in _fields_of(a)):
            return
        for v in sorted(allowed):
            for combo in self._combos():
                env = self._env_for(v, combo)
                vals: List[int] = []
                ok = True
                for a in args_src:
                    try:
                        vals.append(c_eval(a, env))
                    except Unknown:
                        ok = False
                        break
                if need_args and not ok:
                    continue
                events.append(
                    Event(
                        "spawn",
                        fn.name,
                        lineno,
                        v,
                        name=f"{prefix}{mid}_set",
                        args=tuple(vals) if ok else (),
                        text=stmt,
                    )
                )


def _fields_of(expr: str) -> List[str]:
    """The names an expression reads: `pl_w->timer0` gives `timer0`, a local `height` gives `height`."""
    return re.findall(r"(?:\b\w+\s*->\s*)?\b([A-Za-z_]\w*)\b(?!\s*\()", normalize_expr(expr))


def _stepped_in(fn: CFunc, name: str) -> bool:
    """Whether `fn` steps the field or variable `name` with `++`, `--` or a compound assignment anywhere in its text."""
    n = re.escape(name)
    pat = rf"(?:\+\+|--)\s*(?:\w+\s*->\s*)?{n}\b|\b{n}\s*(?:\+\+|--|(?:<<|>>|[-+*/%&|^])=)"
    return re.search(pat, fn.text) is not None


def _tag(combo: Dict[str, int], parts: Sequence[str], extra: Dict[str, Sequence[int]]) -> Tuple[Tuple[str, int], ...]:
    used = [(k, combo[k]) for k in combo if any(re.search(rf"\b{re.escape(k)}\b", normalize_expr(p)) for p in parts)]
    return tuple(used)


# ---------------------------------------------------------------------------
# Function reachability
# ---------------------------------------------------------------------------


def referenced_functions(
    fn: CFunc,
    funcs: Dict[str, CFunc],
    tables: Dict[str, CTable],
    bindings: Optional[Dict[str, Sequence[int]]] = None,
    live: Optional[Set[int]] = None,
    indices: Optional[Dict[Tuple[int, str, str], Set[int]]] = None,
) -> List[str]:
    """Same-file functions that `fn` calls or dispatches to, in order of first appearance.

    With `live` (file line numbers) only the references on those lines count. `indices` ((file line, table, index expression)
    -> indices) limits that jump-table call to those entries (`FunctionWalker.dispatch`): another table, or the same table
    indexed by another field, on the same line keeps all its entries.

    A jump table indexed by a variable with known candidate values (e.g. `init_jmp[ew->type]`) only yields
    the matching entries; any other index yields the whole table.
    """
    bindings = bindings or {}
    text = fn.text
    found: List[Tuple[int, str]] = []

    local_tables: Dict[str, CTable] = {}
    local_ranges: List[Tuple[int, int]] = []
    for m in _TABLE_HEAD_RE.finditer(text):
        end = _match_brace(text, m.end() - 1)
        local_tables[m.group(1)] = CTable(m.group(1), [[t.strip() for t in text[m.end() : end].split(",") if t.strip()]])
        local_ranges.append((m.start(), end))
    all_tables = dict(tables)
    all_tables.update(local_tables)

    def in_table_def(pos: int) -> bool:
        return any(a <= pos <= b for a, b in local_ranges)

    # table dispatches
    dispatch_spans: List[Tuple[int, int]] = []
    for m in re.finditer(r"\b(\w+)\s*\[\s*([^\]]+?)\s*\]\s*\(", text):
        tname = m.group(1)
        if tname not in all_tables or in_table_def(m.start()):
            continue
        dispatch_spans.append((m.start(), m.end()))
        idx_expr = normalize_expr(m.group(2))
        row_names: List[str] = []
        table = all_tables[tname]
        cand: Optional[Sequence[int]] = None
        if re.fullmatch(r"\w+", idx_expr) and idx_expr in bindings:
            cand = bindings[idx_expr]
        if indices:
            at = (fn.lines[text.count("\n", 0, m.start())][0], tname, idx_expr)
            if at in indices:
                cand = sorted(indices[at])
        for row in table.rows:
            if cand is None:
                row_names.extend(row)
            else:
                for c in cand:
                    if 0 <= c < len(row):
                        row_names.append(row[c])
        for nm in row_names:
            if nm in funcs and nm != fn.name:
                found.append((m.start(), nm))

    # direct references outside table definitions/dispatches
    for m in re.finditer(r"\b([A-Za-z_]\w*)\b", text):
        nm = m.group(1)
        if nm == fn.name or nm not in funcs or in_table_def(m.start()):
            continue
        if any(a <= m.start() < b for a, b in dispatch_spans):
            continue
        # skip the bare identifier of a table dispatch (`xxx_jmp[...]`)
        found.append((m.start(), nm))

    found.sort(key=lambda p: p[0])
    if live is not None:
        # keep only the references on lines that run (file line numbers, as `FunctionWalker.live` has them)
        found = [(pos, nm) for pos, nm in found if fn.lines[text.count("\n", 0, pos)][0] in live]
    seen: Set[str] = set()
    ordered: List[str] = []
    for _, nm in found:
        if nm not in seen:
            seen.add(nm)
            ordered.append(nm)
    return ordered
