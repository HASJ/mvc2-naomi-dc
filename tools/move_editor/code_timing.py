"""What a character's routines do with an animation's first tick, read from `src/s_plXX.c` and `src/shlXX_YY.c`.

Every routine the game calls once a frame. A move's init routine sets the first animation with `pl_char_set`, which
shows frame 0 and leaves the frame's counter at its full value. When the same call also runs `pl_char_move` (the init
routine calls the move routine, or goes on into the code that steps the animation), the animation's first tick is
spent in the init frame and every later frame starts one call sooner. A routine that returns after `pl_char_set` does
not step: the first `pl_char_move` is the next call's.

    static void item_sel_init( PLAYER_WORK *pl_w )         static void hadou_init( PLAYER_WORK *pl_w )
    {                                                       {
        ...                                                     ...
        pl_char_set( pl_w, Char_Special, 12 ) ;                 pl_char_set( pl_w, Char_Special, 0 ) ;
        item_sel_move( pl_w ) ;    <- steps                 }                                <- does not step
    }

The reader parses a routine into statements (`if`/`else` with or without braces, `switch` with `case`/`break`, loops,
`return`) and runs every path through it, keeping the values it knows (`pl_w->routine_2 = 1`, a jump table's index
from `type`) and forking on a condition it cannot decide. It follows calls into the other routines of the file and
through the file's jump tables. A path is judged on the animation state the caller asks about: the `pl_char_set` that
sets it, and whether `pl_char_move` runs on the same object after it, before the call returns.

It is a reader for the decompiled style, not a C compiler. A routine with a construct it cannot follow (a `#if`, a
`goto`, a `continue`, a call through a table it cannot find, too many paths) gives **None**, which every caller takes
as "unknown": the row keeps what it had without the rule. So does a state whose paths disagree (some step, some do
not) or that the routine does not set in the call.
"""

from __future__ import annotations

import bisect
import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Mapping, Optional, Sequence, Tuple

from .csrc import CFunc, CTable, parse_functions, parse_tables, strip_comments


class Unsupported(Exception):
    """A construct the reader cannot follow: the answer is "unknown"."""


unknown_log: List[Tuple[str, str]] = []  # (routine, why) of every answer that was "unknown" because of one of these


# ---------------------------------------------------------------------------
# Statements
# ---------------------------------------------------------------------------


@dataclass
class Node:
    kind: str  # block if while for do switch case default break continue return goto label expr empty
    line: int
    text: str = ""  # a condition, the expression, a case label
    a: Optional["Node"] = None  # the then-branch, a loop body, a switch body
    b: Optional["Node"] = None  # the else-branch
    items: List["Node"] = field(default_factory=list)


_WORD_RE = re.compile(r"[A-Za-z_]\w*")


# What the compiler defines for the build the measurements run on (`mvc2dc.exe`: the Dreamcast program of the port,
# `ports/CMakeLists.txt`): a `#if` inside a routine keeps the branch this build compiles.
BUILD_DEFINES: Dict[str, int] = {"TARGET_DC": 1, "HOST_PORT": 1, "BUILD_DATE": 20000529}
# Names the build leaves undefined: `#ifdef` and `defined()` are false for them, and in a `#if` expression they count as 0
# (`ROM_BOARD` is the cartridge board of the arcade build; `ports/CMakeLists.txt` gives the Dreamcast program none).
UNDEFINED: Tuple[str, ...] = ("ROM_BOARD",)


def _directive_value(expr: str) -> bool:
    def defined(m) -> str:
        name = m.group(1) or m.group(2)
        if name not in BUILD_DEFINES and name not in UNDEFINED:
            raise Unsupported(f"defined() of a name the build neither defines nor leaves undefined: {name}")
        return "1" if name in BUILD_DEFINES else "0"

    e = re.sub(r"\bdefined\s*\(\s*(\w+)\s*\)|\bdefined\s+(\w+)", defined, expr)
    v = evaluate(e, lambda n: BUILD_DEFINES.get(n, 0 if n in UNDEFINED else None))
    if v is None:
        raise Unsupported(f"a preprocessor condition the reader cannot evaluate: {expr.strip()}")
    return bool(v)


def _preprocess(lines: Sequence[Tuple[int, str]]) -> List[Tuple[int, str]]:
    """The lines the build compiles: `#if`, `#ifdef`, `#ifndef`, `#elif`, `#else`, `#endif` against `BUILD_DEFINES` and
    `UNDEFINED`. A name in neither (`#ifdef` / `#ifndef` / `defined()` of it) is unknown: the routine is refused."""
    out: List[Tuple[int, str]] = []
    stack: List[List[bool]] = []  # per open #if: [this branch is on, a branch was taken already, the outer text is on]
    for ln, text in lines:
        m = re.match(r"\s*#\s*(\w+)\s*(.*)$", text)
        if not m:
            if all(f[0] and f[2] for f in stack):
                out.append((ln, text))
            continue
        word, rest = m.group(1), m.group(2)
        outer = all(f[0] and f[2] for f in stack)
        if word in ("if", "ifdef", "ifndef"):
            if word == "if":
                on = _directive_value(rest) if outer else False
            else:
                on = False
                if outer:
                    name = rest.split()[0] if rest.split() else ""
                    if name not in BUILD_DEFINES and name not in UNDEFINED:
                        raise Unsupported(f"#{word} of a name the build neither defines nor leaves undefined: {name}")
                    on = (name in BUILD_DEFINES) == (word == "ifdef")
            stack.append([on, on, outer])
        elif word == "elif" and stack:
            f = stack[-1]
            on = (not f[1]) and f[2] and _directive_value(rest)
            f[0], f[1] = on, f[1] or on
        elif word == "else" and stack:
            f = stack[-1]
            f[0], f[1] = (not f[1]) and f[2], True
        elif word == "endif" and stack:
            stack.pop()
        else:
            raise Unsupported(f"a preprocessor line inside the routine: #{word}")
    if stack:
        raise Unsupported("an unclosed #if")
    return out


class _Parser:
    def __init__(self, fn: CFunc):
        self.starts: List[int] = []
        self.file_lines: List[int] = []
        parts = []
        off = 0
        for ln, text in _preprocess(fn.lines):
            self.starts.append(off)
            self.file_lines.append(ln)
            parts.append(text)
            off += len(text) + 1
        self.text = "\n".join(parts)
        self.p = 0

    def line(self, pos: int) -> int:
        return self.file_lines[max(bisect.bisect_right(self.starts, pos) - 1, 0)]

    def ws(self) -> None:
        t = self.text
        while self.p < len(t) and t[self.p].isspace():
            self.p += 1

    def close(self, i: int) -> int:
        """The index of the bracket that closes the one at `i`, skipping string and character literals."""
        t = self.text
        depth = 0
        k = i
        while k < len(t):
            ch = t[k]
            if ch in "\"'":
                k += 1
                while k < len(t) and t[k] != ch:
                    k += 2 if t[k] == "\\" else 1
            elif ch in "([{":
                depth += 1
            elif ch in ")]}":
                depth -= 1
                if depth == 0:
                    return k
            k += 1
        raise Unsupported("unbalanced brackets")

    def paren(self) -> str:
        self.ws()
        if self.p >= len(self.text) or self.text[self.p] != "(":
            raise Unsupported("expected (")
        end = self.close(self.p)
        inner = self.text[self.p + 1 : end]
        self.p = end + 1
        return inner

    def until_semicolon(self) -> str:
        t = self.text
        k = self.p
        while k < len(t):
            ch = t[k]
            if ch in "\"'":
                k += 1
                while k < len(t) and t[k] != ch:
                    k += 2 if t[k] == "\\" else 1
            elif ch in "([{":
                k = self.close(k)
            elif ch in ")]}":
                raise Unsupported("unbalanced brackets")
            elif ch == ";":
                out = t[self.p : k]
                self.p = k + 1
                return out
            k += 1
        raise Unsupported("statement without a semicolon")

    def word_at(self) -> str:
        m = _WORD_RE.match(self.text, self.p)
        return m.group(0) if m else ""

    def block(self) -> Node:
        ln = self.line(self.p)
        self.p += 1  # {
        node = Node("block", ln)
        while True:
            self.ws()
            if self.p >= len(self.text):
                raise Unsupported("unbalanced braces")
            if self.text[self.p] == "}":
                self.p += 1
                return node
            node.items.append(self.stmt())

    def stmt(self) -> Node:
        self.ws()
        t = self.text
        if self.p >= len(t):
            raise Unsupported("unexpected end of the routine")
        ln = self.line(self.p)
        ch = t[self.p]
        if ch == "#":
            raise Unsupported("a preprocessor line inside the routine")
        if ch == "{":
            return self.block()
        if ch == ";":
            self.p += 1
            return Node("empty", ln)
        w = self.word_at()
        if w in ("if", "while", "for", "switch"):
            self.p += len(w)
            cond = self.paren()
            body = self.stmt()
            node = Node(w, ln, cond, body)
            if w == "if":
                self.ws()
                if self.word_at() == "else":
                    self.p += 4
                    node.b = self.stmt()
            return node
        if w == "do":
            self.p += 2
            body = self.stmt()
            self.ws()
            if self.word_at() != "while":
                raise Unsupported("do without while")
            self.p += 5
            cond = self.paren()
            self.ws()
            if self.p < len(t) and t[self.p] == ";":
                self.p += 1
            return Node("do", ln, cond, body)
        if w in ("break", "continue"):
            self.p += len(w)
            self.until_semicolon()
            return Node(w, ln)
        if w == "goto":
            self.p += 4
            return Node("goto", ln, self.until_semicolon().strip())
        if w == "return":
            self.p += 6
            return Node("return", ln, self.until_semicolon())
        if w == "case":
            self.p += 4
            k = self.p
            while k < len(t) and not (t[k] == ":" and t[k + 1 : k + 2] != ":"):
                if t[k] in "([":
                    k = self.close(k)
                k += 1
            label = t[self.p : k]
            self.p = k + 1
            return Node("case", ln, label)
        if w == "default":
            self.p += 7
            self.ws()
            if self.p < len(t) and t[self.p] == ":":
                self.p += 1
                return Node("default", ln)
            raise Unsupported("default without a colon")
        if w:
            q = self.p + len(w)
            while q < len(t) and t[q] in " \t":
                q += 1
            if q < len(t) and t[q] == ":" and t[q + 1 : q + 2] != ":":
                self.p = q + 1
                return Node("label", ln, w)
        return Node("expr", ln, self.until_semicolon())


def parse_body(fn: CFunc) -> Node:
    """The routine's statements: a `block` node whose items are the statements."""
    p = _Parser(fn)
    p.ws()
    if p.p >= len(p.text) or p.text[p.p] != "{":
        raise Unsupported("no body")
    return p.block()


_parse_cache: Dict[int, Tuple[CFunc, object]] = {}


def _tree(fn: CFunc) -> Node:
    hit = _parse_cache.get(id(fn))
    if hit is None or hit[0] is not fn:
        try:
            hit = (fn, parse_body(fn))
        except Unsupported as e:
            hit = (fn, e)
        _parse_cache[id(fn)] = hit
    if isinstance(hit[1], Unsupported):
        raise hit[1]
    return hit[1]  # type: ignore[return-value]


def _params(fn: CFunc) -> List[str]:
    m = re.search(r"\((.*)\)", fn.head or "")
    return _param_names(m.group(1)) if m else []


def _param_names(text: str) -> List[str]:
    out = []
    for part in text.split(","):
        w = re.findall(r"[A-Za-z_]\w*", part)
        if part.strip() in ("", "void"):
            continue
        out.append(w[-1] if w else "")
    return out


_tables_cache: Dict[int, Tuple[CFunc, Dict[str, List[str]]]] = {}


def _local_tables(fn: CFunc) -> Dict[str, List[str]]:
    hit = _tables_cache.get(id(fn))
    if hit is None or hit[0] is not fn:
        hit = (fn, {n: (t.rows[0] if t.rows else []) for n, t in parse_tables(fn.text).items()})
        _tables_cache[id(fn)] = hit
    return hit[1]


# ---------------------------------------------------------------------------
# Expressions
# ---------------------------------------------------------------------------

_TOK_RE = re.compile(
    r"\s*(?:(0[xX][0-9a-fA-F]+|\d+)[uUlL]*(?![\w.])|([A-Za-z_]\w*(?:\s*->\s*[A-Za-z_]\w*)*)|(==|!=|<=|>=|&&|\|\||<<|>>|[-+*/%&|^~!<>()?:,]))"
)
_TYPE_WORDS = {
    "Uint8", "Sint8", "Uint16", "Sint16", "Uint32", "Sint32", "int", "short", "char", "long", "unsigned", "signed",
}
# `include/types.h`: `signed char Sint8`, `unsigned char Uint8`, `signed short Sint16`, `unsigned short Uint16`, `signed long
# Sint32`, `unsigned long Uint32` (a `long` is 32 bits on the SH-4 and in the 32-bit port): (bits, signed)
_CAST_WIDTH = {"Uint8": (8, False), "Sint8": (8, True), "Uint16": (16, False), "Sint16": (16, True), "Uint32": (32, False), "Sint32": (32, True)}
_LV_RE = re.compile(r"^\s*([A-Za-z_]\w*)\s*->\s*([A-Za-z_]\w*)\s*$")
_ID_RE = re.compile(r"^\s*([A-Za-z_]\w*)\s*$")

_BINARY = [
    ("||",), ("&&",), ("|",), ("^",), ("&",), ("==", "!="), ("<", ">", "<=", ">="), ("<<", ">>"), ("+", "-"), ("*", "/", "%"),
]


class _NoEval(Exception):
    pass


def _no():
    raise _NoEval()


def _tokens(text: str) -> List[str]:
    out: List[str] = []
    pos = 0
    text = text.strip()
    while pos < len(text):
        m = _TOK_RE.match(text, pos)
        if not m:
            raise _NoEval()
        # a number keeps no `U` / `L` suffix (`1U`, `0x10UL`)
        out.append(m.group(1) if m.group(1) else re.sub(r"\s+", "", m.group(0)) if m.group(2) else m.group(0).strip())
        pos = m.end()
    return out


def _number(t: str) -> int:
    """A C integer literal without its suffix: hexadecimal, octal (a leading 0) or decimal."""
    if t[:2] in ("0x", "0X"):
        return int(t, 16)
    if len(t) > 1 and t[0] == "0":
        return int(t, 8)
    return int(t)


def evaluate(text: str, lookup) -> Optional[int]:
    """The integer value of a C expression, or None when it is not known. `lookup(name)` gives the value of an
    identifier or of `obj->field` (a string without spaces), or None. A call, a float and an index give None (a
    call's own value is not known, but `0 && f( )` is still 0 and `1 || f( )` 1). Never raises."""
    try:
        return _evaluate(text, lookup)
    except (_NoEval, ValueError, OverflowError, RecursionError, ArithmeticError, IndexError):
        return None  # IndexError: the expression ends inside a parenthesis ("(1")


def _evaluate(text: str, lookup) -> Optional[int]:
    try:
        toks = _tokens(text)
    except _NoEval:
        return None
    pos = 0

    def peek() -> str:
        return toks[pos] if pos < len(toks) else ""

    def take() -> str:
        nonlocal pos
        pos += 1
        return toks[pos - 1]

    def ternary() -> Optional[int]:
        c = binary(0)
        if peek() == "?":
            take()
            a = ternary()
            if peek() != ":":
                raise _NoEval()
            take()
            b = ternary()
            if c is None:
                return a if a is not None and a == b else None
            return a if c else b
        return c

    def binary(level: int) -> Optional[int]:
        if level == len(_BINARY):
            return unary()
        ops = _BINARY[level]
        left = binary(level + 1)
        while peek() in ops:
            op = take()
            right = binary(level + 1)
            if op == "||":
                left = 1 if (left and left != 0) or (right and right != 0) else (0 if left == 0 and right == 0 else None)
            elif op == "&&":
                left = 0 if left == 0 or right == 0 else (1 if left is not None and right is not None else None)
            elif left is None or right is None:
                left = None
            else:
                try:
                    left = {
                        "|": lambda a, b: a | b, "^": lambda a, b: a ^ b, "&": lambda a, b: a & b,
                        "==": lambda a, b: int(a == b), "!=": lambda a, b: int(a != b), "<": lambda a, b: int(a < b),
                        ">": lambda a, b: int(a > b), "<=": lambda a, b: int(a <= b), ">=": lambda a, b: int(a >= b),
                        "<<": lambda a, b: a << b if 0 <= b < 64 else _no(), ">>": lambda a, b: a >> b if 0 <= b < 64 else _no(),
                        "+": lambda a, b: a + b, "-": lambda a, b: a - b, "*": lambda a, b: a * b,
                        "/": lambda a, b: (abs(a) // abs(b)) * (1 if (a < 0) == (b < 0) else -1),
                        "%": lambda a, b: a % b if a >= 0 and b > 0 else _no(),
                    }[op](left, right)
                except (ZeroDivisionError, ValueError, OverflowError, _NoEval):
                    left = None
        return left

    def unary() -> Optional[int]:
        t = peek()
        if t == "!":
            take()
            v = unary()
            return None if v is None else int(not v)
        if t == "-":
            take()
            v = unary()
            return None if v is None else -v
        if t == "+":
            take()
            return unary()
        if t == "~":
            take()
            v = unary()
            return None if v is None else ~v
        return primary()

    def type_ahead() -> bool:
        """Does a cast to a type outside `_TYPE_WORDS` start here (just after a `(`)? The parentheses hold only names, then
        any `*`s (`(Float)`, `(void *)`, `(const Foo)`, `(PLAYER_WORK *)`). A `*` or a second name cannot be a variable,
        so it is a type; a single name could be a parenthesised variable (`( x ) + 5`, `( x ) - 5`, `( x ) * 2`), so it is
        a cast only when an operand follows it, which no variable can be followed by (a name, a number, `(`, `!`, `~`)."""
        i, names, stars = pos, 0, 0
        while i < len(toks) and toks[i] != ")":
            u = toks[i]
            if u == "*":
                if not names:
                    return False
                stars += 1
            elif (u[0].isalpha() or u[0] == "_") and "->" not in u and not stars:
                names += 1
            else:
                return False
            i += 1
        if i >= len(toks) or not names:
            return False
        if names > 1 or stars:
            return True
        nxt = toks[i + 1] if i + 1 < len(toks) else ""
        return bool(nxt) and (nxt[0].isalnum() or nxt[0] == "_" or nxt in ("(", "!", "~"))

    def primary() -> Optional[int]:
        nonlocal pos
        t = take() if pos < len(toks) else ""
        if t == "(":
            if peek() in _TYPE_WORDS:  # a cast
                words = []
                while peek() and peek() != ")":
                    words.append(take())
                take()
                v = unary()
                # only the fixed-width typedefs of `include/types.h` have a width the reader may name; `int`, `char`,
                # `unsigned`, a pointer type and the rest could be any width or signedness
                width = _CAST_WIDTH.get(words[0]) if len(words) == 1 else None
                if width is None:
                    return None
                if v is None:
                    return None
                bits, signed = width
                v &= (1 << bits) - 1
                return v - (1 << bits) if signed and v >> (bits - 1) else v
            if type_ahead():  # a cast to a type the reader does not know: its operand is read, its value is not known
                while peek() != ")":
                    take()
                take()
                unary()
                return None
            v = ternary()
            if take() != ")":
                raise _NoEval()
            return v
        if not t:
            raise _NoEval()
        if t[0].isdigit():
            return _number(t)
        if t[0].isalpha() or t[0] == "_":
            if peek() == "(":  # a call: its arguments are skipped and its value is not known
                depth = 0
                while True:
                    u = take() if pos < len(toks) else ""
                    if not u:
                        raise _NoEval()
                    depth += (u == "(") - (u == ")")
                    if depth == 0:
                        return None
            return lookup(t)
        raise _NoEval()

    try:
        v = ternary()
        if pos != len(toks):
            return None
        return v
    except _NoEval:
        return None


def _split_top(text: str, sep: str = ",") -> List[str]:
    out: List[str] = []
    depth = 0
    cur = []
    for ch in text:
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        if ch == sep and depth == 0:
            out.append("".join(cur))
            cur = []
        else:
            cur.append(ch)
    out.append("".join(cur))
    return out


def _match_close(text: str, i: int) -> int:
    depth = 0
    for k in range(i, len(text)):
        if text[k] in "([{":
            depth += 1
        elif text[k] in ")]}":
            depth -= 1
            if depth == 0:
                return k
    raise Unsupported("unbalanced brackets")


def parse_defines(text: str) -> Dict[str, int]:
    """`#define NAME number` lines of a source file."""
    out: Dict[str, int] = {}
    for m in re.finditer(r"^[ \t]*#[ \t]*define[ \t]+(\w+)[ \t]+(0[xX][0-9a-fA-F]+|\d+)[uUlL]*\b", text, re.M):
        try:
            out[m.group(1)] = _number(m.group(2))
        except ValueError:
            continue  # `08` is no number
    return out


# ---------------------------------------------------------------------------
# Running a routine
# ---------------------------------------------------------------------------

_UNKNOWN = None
_KEYWORDS = {"if", "while", "for", "switch", "return", "sizeof", "case"}
_CALL_RE = re.compile(r"([A-Za-z_]\w*)\s*([(\[])")
_ASSIGN_OPS = ("<<=", ">>=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=")
_MAX_STATES = 4000
_MAX_STEPS = 400_000
_MAX_DEPTH = 8
_OBJ = "O"
_ENGINE_CALLS = ("pl_char_move", "pl_char_set", "pl_char_set2", "pl_char_move2")
_MAX_LOOP = 64  # iterations of a loop the reader follows before it gives up
_END_RE = re.compile(r"^\s*pl_char_move2?\s*\((.+)\)\s*<\s*0\s*$", re.S)


def _unparen(t: str) -> str:
    t = t.strip()
    while t.startswith("(") and t.endswith(")") and _match_close(t, 0) == len(t) - 1:
        t = t[1:-1].strip()
    return t


_PTR_CAST_RE = re.compile(r"^\(\s*[A-Za-z_]\w*(?:\s+[A-Za-z_]\w*)*\s*\*+\s*\)\s*")


def _strip_ptr_cast(text: str) -> str:
    """`( PLAYER_WORK * )pl_w` -> `pl_w`: a cast to a pointer type hands over the same object. A cast to an integer type
    changes the value and is left alone."""
    t = text.strip()
    while True:
        t = _unparen(t) if t.startswith("(") else t  # `((PLAYER_WORK *)pl_w)`: the outer parentheses first
        m = _PTR_CAST_RE.match(t)
        if not m:
            return t
        t = t[m.end() :].strip()


_ALIAS_NAME_RE = re.compile(r"([A-Za-z_]\w*\s*->\s*[A-Za-z_]\w*|[A-Za-z_]\w*)\s*$")


def _paren_segments(text: str) -> List[str]:
    """`text` and the contents of every parenthesis in it, at any depth (for an assignment made inside a condition)."""
    out = [text]
    stack: List[int] = []
    for i, ch in enumerate(text):
        if ch == "(":
            stack.append(i)
        elif ch == ")" and stack:
            out.append(text[stack.pop() + 1 : i])
    return out


def _refuse_alias(text: str, is_obj, deep: bool = False) -> None:
    """Raise `Unsupported` when `text` copies the fighter into a name (`PLAYER_WORK *p = pl_w`, `p = (PLAYER_WORK *)pl_w`,
    `const PLAYER_WORK *p = pl_w`): the reader does not follow a second name for the fighter, so a `pl_char_move( p )` would
    be taken for another object's. `is_obj(name)` says whether a name (after its cast and parentheses are taken off) is
    the fighter. With `deep`, an assignment inside parentheses counts too (`if( (p = pl_w) )`). The pieces of a `for`
    header are read one by one."""
    for piece in _split_top(text, ";"):
        for seg in _paren_segments(piece) if deep else [piece]:
            parts = _split_assign(seg)
            if len(parts) < 2 or not is_obj(_strip_ptr_cast(parts[-1])):
                continue
            for lv, _op in parts[:-1]:
                m = _ALIAS_NAME_RE.search(lv)
                if m and not lv.rstrip().endswith("]") and "->" not in m.group(1):
                    raise Unsupported(f"the fighter is copied into the name {m.group(1)}: {text.strip()}")


def _leaves(n: Optional[Node]) -> bool:
    """Can a statement leave the block it is in (`return`, `goto`, `break`, `continue` somewhere inside it)?"""
    if n is None:
        return False
    if n.kind in ("return", "goto", "break", "continue"):
        return True
    return _leaves(n.a) or _leaves(n.b) or any(_leaves(i) for i in n.items)


def _end_arg(text: str) -> Optional[str]:
    """The object of an `if( pl_char_move( obj ) < 0 )` condition (the whole condition and nothing else), or None."""
    m = _END_RE.match(_unparen(text))
    if not m:
        return None
    arg = _strip_ptr_cast(m.group(1))  # `pl_char_move( (PLAYER_WORK *)pl_w ) < 0`: the same object
    return arg if _ID_RE.match(arg) else None


class _State:
    __slots__ = ("env", "armed", "stepped", "moved", "replaced", "ended", "cond", "econd", "past", "taint")

    def __init__(self, env, armed=None, stepped=None, moved=False, replaced=False, ended=False, cond=False, econd=False, past=False, taint=None):
        self.env = env  # {"O.routine_2": 1, "1:no": 3, ...}: None as a value means "unknown, whatever the default"
        self.armed = armed  # (certain, line, func): the target animation was set
        self.stepped = stepped  # (line, func, stack): `pl_char_move` ran on the object after it was set
        self.moved = moved  # `pl_char_move` ran on the object at all
        self.replaced = replaced  # another animation was set after the target
        self.ended = ended  # the path is inside an `if( pl_char_move( .. ) < 0 )`: the animation ran out
        self.cond = cond  # the path went through an `if` whose outcome is not known (other than the one above)
        self.taint = taint  # why the answer on this path is not known: a call that could change it (`opaque`)
        self.past = past  # the path went through the `if` the run was asked to mark (`mark`)
        self.econd = econd  # ... inside that `if( pl_char_move( .. ) < 0 )`: the end is not the only thing that decides

    def copy(self) -> "_State":
        return _State(dict(self.env), self.armed, self.stepped, self.moved, self.replaced, self.ended, self.cond, self.econd, self.past, self.taint)

    def key(self):
        return (frozenset(self.env.items()), self.armed, self.stepped, self.moved, self.replaced, self.ended, self.cond, self.econd, self.past, self.taint)


class _Frame:
    __slots__ = ("name", "fn", "bind", "depth", "stack", "tables")

    def __init__(self, name, fn, bind, depth, stack, tables):
        self.name, self.fn, self.bind, self.depth, self.stack, self.tables = name, fn, bind, depth, stack, tables


_Out = Tuple[List[_State], List[_State], List[_State]]  # fall through, break, return


class _Interp:
    def __init__(
        self,
        funcs: Mapping[str, CFunc],
        tables: Optional[Mapping[str, CTable]] = None,
        consts: Optional[Mapping[str, int]] = None,
        target: Optional[Tuple[int, int]] = None,
        zero: bool = False,
        unknown_fields: Sequence[str] = (),
        mark: Optional[Node] = None,
    ):
        self.funcs = funcs
        self.file_tables = {n: (t.rows[0] if t.rows else []) for n, t in (tables or {}).items()}
        self.consts = dict(consts or {})
        self.target = target
        self.zero = zero
        self.unknown_fields = set(unknown_fields)
        self.mark = mark  # an `if` node: `marks` collects `moved` of every state that reaches it
        self.marks: set = set()
        self.steps = 0
        self._reach: Dict[str, bool] = {}
        self.jumped: set = set()  # (label, state) already sent back to a label: a loop made of gotos ends here
        self.pending: Dict[str, List[_State]] = {}  # paths that jumped to a label no enclosing sequence has resolved yet

    def reaches(self, name: str, stack: Tuple[str, ...] = ()) -> bool:
        """Can the routine (or what it calls, through its tables too) set the target animation. A cheap reading of the
        text, used to leave out the jump-table entries a path that has not set it yet cannot be in."""
        if name in self._reach:
            return self._reach[name]
        if name in stack or name not in self.funcs:
            return False
        text = self.funcs[name].text
        found = False
        for m in re.finditer(r"\bpl_char_set2?\s*\(([^;]*)\)\s*;", text):
            args = [a.strip() for a in _split_top(m.group(1))]
            if self.target is None or len(args) < 3:
                found = True
                break
            g = evaluate(args[1], lambda n: self.consts.get(n))
            a = evaluate(args[2], lambda n: self.consts.get(n))
            if (g is None or g == self.target[0]) and (a is None or a == self.target[1]):
                found = True
                break
        if not found:
            idents = set(re.findall(r"[A-Za-z_]\w*", text))
            for t in idents & set(self.file_tables):
                idents.update(e.strip().lstrip("&") for e in self.file_tables[t])
            found = any(i != name and self.reaches(i, stack + (name,)) for i in idents if i in self.funcs)
        if not stack:
            self._reach[name] = found
        return found

    # -- values --------------------------------------------------------------

    def key_of(self, text: str, fr: _Frame) -> Optional[str]:
        m = _LV_RE.match(text)
        if m:
            # only the object the question is about is tracked: another object (the master) is not followed
            return f"{_OBJ}.{m.group(2)}" if fr.bind.get(m.group(1)) == _OBJ else None
        m = _ID_RE.match(text)
        if m:
            return f"{fr.depth}:{m.group(1)}"
        return None

    def lookup_in(self, st: _State, fr: _Frame, name: str) -> Optional[int]:
        key = self.key_of(name, fr)
        if key is None:
            return None
        if key in st.env:
            return st.env[key]
        if "->" not in name:
            return self.consts.get(name.strip())
        if self.zero and key.startswith(_OBJ + ".") and key[2:] not in self.unknown_fields and not key[2:].startswith("cg_"):
            return 0
        return None

    def value(self, text: str, st: _State, fr: _Frame) -> Optional[int]:
        return evaluate(text, lambda n: self.lookup_in(st, fr, n))

    # -- running ---------------------------------------------------------------

    def tick(self, n: int = 1) -> None:
        self.steps += n
        if self.steps > _MAX_STEPS:
            raise Unsupported("too many steps")

    @staticmethod
    def uniq(states: List[_State]) -> List[_State]:
        seen = {}
        for s in states:
            seen.setdefault(s.key(), s)
        out = list(seen.values())
        if len(out) > _MAX_STATES:
            raise Unsupported("too many paths")
        return out

    def run_seq(self, items: Sequence[Node], states: List[_State], fr: _Frame) -> _Out:
        fall, brk, ret = states, [], []
        labels = {it.text: j for j, it in enumerate(items) if it.kind == "label"}
        again: List[_State] = []  # paths that jumped back to a label above and ran on from it
        for i, it in enumerate(items):
            if it.kind == "label" and it.text in self.pending:
                fall = fall + self.pending.pop(it.text)  # a forward goto joins the flow at its label
            if fall:
                f, b, r = self.run(it, fall, fr)
                fall = f
                brk += b
                ret += r
            for name in [n for n, j in labels.items() if j <= i and n in self.pending]:
                new = [s for s in self.pending.pop(name) if (name, s.key()) not in self.jumped]
                self.jumped.update((name, s.key()) for s in new)
                if new:
                    f, b, r = self.run_seq(items[labels[name] + 1 :], new, fr)
                    again += f
                    brk += b
                    ret += r
        return self.uniq(fall + again), self.uniq(brk), self.uniq(ret)

    def run(self, n: Node, states: List[_State], fr: _Frame) -> _Out:
        self.tick(len(states))
        k = n.kind
        if k == "block":
            return self.run_seq(n.items, states, fr)
        if k in ("empty", "case", "default", "label"):
            return states, [], []
        if k == "goto":
            self.pending.setdefault(n.text, []).extend(states)
            return [], [], []
        if k == "expr":
            if re.match(r"\s*(?:static|const)\b", n.text):
                _refuse_alias(n.text, lambda name: fr.bind.get(name) == _OBJ)  # `const PLAYER_WORK *p = pl_w ;`
                return states, [], []  # a declaration (a jump table), not a call
            return self.effects(n.text, states, fr, n.line, False)[0], [], []
        if k == "return":
            return [], [], self.effects(n.text, states, fr, n.line, False)[0] if n.text.strip() else states
        if k == "break":
            return [], states, []
        if k == "continue":
            raise Unsupported("continue")
        if k == "if":
            states, text = self.effects(n.text, states, fr, n.line, True)
            if n is self.mark:
                for s in states:
                    if s.taint:
                        raise Unsupported(s.taint)
                    self.marks.add(s.moved)
                    s.past = True
            outer_ended = any(s.ended for s in states)
            outer_cond = any(s.cond for s in states)
            outer_econd = any(s.econd for s in states)
            if _end_arg(text) is not None and fr.bind.get(_end_arg(text)) == _OBJ:
                # `if( pl_char_move( obj ) < 0 )`: the animation ran out. The branch is taken at the end whatever else is
                # true, so the test is no condition (`cond`) of what is set in it; a test inside it is (`econd`). The
                # branch that is not taken is the animation still running: not a condition to the set either. A test the
                # path is already inside (`cond`: an `if` or `switch` around this one, or one above that can leave) is
                # one the end does not decide: it stays a condition (`econd`) of what is set in the branch.
                yes = [self.with_flags(s, ended=True, econd=s.cond or s.econd) for s in states]
                no = [s.copy() for s in states]
            else:
                yes, no = self.split(text, states, fr)
            f1, b1, r1 = self.run(n.a, yes, fr) if yes else ([], [], [])
            if n.b is not None:
                f2, b2, r2 = self.run(n.b, no, fr) if no else ([], [], [])
            else:
                f2, b2, r2 = no, [], []
            out = (f1 + f2, b1 + b2, r1 + r2)
            keep_cond = bool(b1 or b2 or r1 or r2)  # a branch that leaves makes what follows depend on the condition
            for group in out:
                for s in group:
                    s.ended = outer_ended
                    if not keep_cond:
                        s.cond = outer_cond
                        s.econd = outer_econd  # a branch that leaves inside an end branch stays a condition of the rest of it
            return self.uniq(out[0]), self.uniq(out[1]), self.uniq(out[2])
        if k in ("while", "for", "do"):
            return self.run_loop(n, states, fr)
        if k == "switch":
            return self.run_switch(n, states, fr)
        raise Unsupported(k)

    def run_loop(self, n: Node, states: List[_State], fr: _Frame) -> _Out:
        """The loop of `loop_passes`, and then the paths that leave it are as conditional as they were before it: the test
        is no condition of what follows, unless a path returns from inside (then the rest depends on it, as for an `if`)."""
        outer_cond = any(s.cond for s in states)
        outer_econd = any(s.econd for s in states)
        out = self.loop_passes(n, states, fr)
        for group in out:
            for s in group:
                if not out[2]:
                    s.cond = outer_cond
                    s.econd = outer_econd
        return out

    def loop_passes(self, n: Node, states: List[_State], fr: _Frame) -> _Out:
        """`while`, `for` and `do`: the body runs again for every new state a pass leaves behind (a state is new when no
        earlier pass entered the loop with the same values), until no pass leaves one, so a call in the condition or in the
        step of a `for`, and a body that does something only on its second pass, are followed. A loop that keeps
        producing new states (a counter that is not known, or past `_MAX_LOOP` passes) gives None."""
        text, step = n.text, ""
        if n.kind == "for":
            parts = _split_top(text, ";")
            if len(parts) != 3:
                raise Unsupported("for header")
            states = self.effects(parts[0], states, fr, n.line, False)[0]
            text = parts[1] if parts[1].strip() else "1"
            step = parts[2]
        leave: List[_State] = []
        ret: List[_State] = []
        seen: set = set()
        entry = states
        for _ in range(_MAX_LOOP):
            new = [s for s in entry if s.key() not in seen]
            if not new:
                return self.uniq(leave), [], self.uniq(ret)
            seen.update(s.key() for s in new)
            self.tick(len(new))
            if n.kind == "do":
                f, b, r = self.run(n.a, new, fr)
                leave += b
                ret += r
                f, cond = self.effects(text, f, fr, n.line, True)
                again, done = self.split(cond, f, fr)
                leave += done
                entry = again
            else:
                new, cond = self.effects(text, new, fr, n.line, True)
                yes, no = self.split(cond, new, fr)
                leave += no
                f, b, r = self.run(n.a, yes, fr) if yes else ([], [], [])
                leave += b
                ret += r
                for part in _split_top(step, ","):
                    if part.strip():
                        f = self.effects(part, f, fr, n.line, False)[0]
                entry = f
            leave = self.uniq(leave)
        raise Unsupported(f"a loop with more than {_MAX_LOOP} passes")

    def run_switch(self, n: Node, states: List[_State], fr: _Frame) -> _Out:
        if n.a is None or n.a.kind != "block":
            raise Unsupported("switch body")
        states, text = self.effects(n.text, states, fr, n.line, True)
        items = n.a.items
        labels = [i for i, it in enumerate(items) if it.kind in ("case", "default")]
        has_default = any(items[i].kind == "default" for i in labels)
        fall: List[_State] = []
        ret: List[_State] = []
        subject = self.key_of(text, fr) if (_LV_RE.match(text) or _ID_RE.match(text)) else None
        outer_cond = any(s.cond for s in states)
        outer_econd = any(s.econd for s in states)
        for s in states:
            v = self.value(text, s, fr)
            consts = {}
            for i in labels:
                if items[i].kind == "case":
                    consts[i] = self.value(items[i].text, s, fr)
            entries: List[Tuple[int, Optional[int]]] = []  # (item index, value the subject has when it enters there)
            decided = True  # the subject's value and the labels settle where it enters: the switch is no condition
            if v is not None:
                pick = [i for i in labels if items[i].kind == "case" and consts[i] == v]
                if not pick and any(items[i].kind == "case" and consts[i] is None for i in labels):
                    # a label the reader cannot evaluate may be the subject's value (a case that equals it would win,
                    # two cases never share a value): every such label, and what comes when none matches, is a path
                    decided = False
                    pick = [i for i in labels if items[i].kind == "case" and consts[i] is None]
                    pick += [i for i in labels if items[i].kind == "default"]
                    entries = [(i, v if items[i].kind == "case" else None) for i in pick]
                    if not has_default:
                        fall.append(self.with_flags(s, cond=True, econd=True))
                else:
                    if not pick and has_default:
                        pick = [i for i in labels if items[i].kind == "default"]
                    entries = [(i, v) for i in pick]
                    if not pick:
                        fall.append(s)
            else:
                decided = False
                entries = [(i, consts.get(i)) for i in labels]
                if not has_default:
                    fall.append(self.with_flags(s, cond=True, econd=True))
            for i, val in entries:
                s2 = s.copy()
                if subject is not None and val is not None:
                    s2.env[subject] = val
                if not decided:
                    s2.cond = s2.econd = True  # what runs in the case depends on a value the reader does not know
                f, b, r = self.run_seq(items[i + 1 :], [s2], fr)
                fall += f + b
                ret += r
        out = (self.uniq(fall), self.uniq(ret))
        for group in out:
            for s in group:
                if not ret:  # as for an `if`: a path that returns from inside makes the rest depend on it
                    s.cond = outer_cond
                    s.econd = outer_econd
        return out[0], [], out[1]

    @staticmethod
    def with_flags(s: _State, ended: Optional[bool] = None, cond: Optional[bool] = None, econd: Optional[bool] = None) -> _State:
        t = s.copy()
        if ended is not None:
            t.ended = ended
        if cond is not None:
            t.cond = cond
        if econd is not None:
            t.econd = econd
        return t

    def split(self, text: str, states: List[_State], fr: _Frame) -> Tuple[List[_State], List[_State]]:
        yes: List[_State] = []
        no: List[_State] = []
        for s in states:
            v = self.value(text, s, fr)
            if v is None or v:
                t = s.copy() if v is None else s
                if v is None:
                    self.refine(text, t, fr, True)
                    t.cond = t.econd = True
                yes.append(t)
            if v is None or not v:
                f = s.copy() if v is None else s
                if v is None:
                    self.refine(text, f, fr, False)
                    f.cond = f.econd = True
                no.append(f)
        return yes, no

    def refine(self, text: str, st: _State, fr: _Frame, truth: bool) -> None:
        """What a condition's outcome tells about the values it tests."""
        t = text.strip()
        while t.startswith("(") and t.endswith(")") and _match_close(t, 0) == len(t) - 1:
            t = t[1:-1].strip()
        if t.startswith("!"):
            inner = t[1:].strip()
            if truth:
                self.known(st, fr, inner, 0)
            return
        parts = _split_op(t, "&&" if truth else "||")
        if len(parts) > 1:
            for p in parts:
                self.refine(p, st, fr, truth)
            return
        if len(_split_op(t, "||" if truth else "&&")) > 1:
            return  # a true `||` or a false `&&` says that one of its terms holds (or fails), not which one
        m = re.match(r"^(.+?)\s*(==|!=)\s*(.+)$", t)
        if m and (_LV_RE.match(m.group(1)) or _ID_RE.match(m.group(1))):
            c = self.value(m.group(3), st, fr)
            if c is not None and (m.group(2) == "==") == truth:
                self.known(st, fr, m.group(1), c)
            return
        if not truth:
            self.known(st, fr, t, 0)

    def known(self, st: _State, fr: _Frame, name: str, val: int) -> None:
        """Record that a plain variable or `obj->field` has this value on the path. A value the path already holds is the one the
        path computed, so a condition's text does not replace it."""
        if _LV_RE.match(name) or _ID_RE.match(name):
            key = self.key_of(name, fr)
            if key is not None and key not in st.env:
                st.env[key] = val

    # -- expressions -----------------------------------------------------------

    def effects(self, text: str, states: List[_State], fr: _Frame, line: int, is_cond: bool) -> Tuple[List[_State], str]:
        """Run what an expression does: increments, calls (in order), then assignments. Returns the states and the
        text with the increments applied, for the condition to be judged."""
        if not is_cond:
            parts = _split_top(text, ",")
            if len(parts) > 1:  # `a = 1, b = 2` and `i++, step( )`: one after the other
                for part in parts:
                    states = self.effects(part, states, fr, line, False)[0]
                return states, text
        text, states = self.incdec(text, states, fr, is_cond)
        states = self.calls(text, states, fr, line)
        if not is_cond:
            states = self.assign(text, states, fr)
        else:
            # an assignment inside a condition (`if( (p = pl_w) )`) changes no value the reader tracks, but a second name for
            # the fighter is still one it does not follow
            _refuse_alias(text, lambda name: fr.bind.get(name) == _OBJ, deep=True)
        return states, text

    def incdec(self, text: str, states: List[_State], fr: _Frame, is_cond: bool) -> Tuple[str, List[_State]]:
        lv = r"(?:[A-Za-z_]\w*\s*->\s*[A-Za-z_]\w*|[A-Za-z_]\w*)"
        whole = re.match(rf"^\s*(\+\+|--)?\s*({lv})\s*(\+\+|--)?\s*$", text)
        if whole and (whole.group(1) or whole.group(3)) and not is_cond:
            op = whole.group(1) or whole.group(3)
            key = self.key_of(whole.group(2), fr)
            for s in states:
                self.bump(s, fr, whole.group(2), key, 1 if op == "++" else -1)
            return "0", states
        out = text
        for m in list(re.finditer(rf"(\+\+|--)\s*({lv})", out)):
            key = self.key_of(m.group(2), fr)
            for s in states:
                self.bump(s, fr, m.group(2), key, 1 if m.group(1) == "++" else -1)
        out = re.sub(rf"(\+\+|--)\s*({lv})", r"\2", out)
        for m in list(re.finditer(rf"({lv})\s*(\+\+|--)", out)):
            key = self.key_of(m.group(1), fr)
            for s in states:
                if key:
                    s.env[key] = None  # a post-increment inside a bigger expression: the value is no longer known
        out = re.sub(rf"({lv})\s*(\+\+|--)", r"\1", out)
        return out, states

    def bump(self, s: _State, fr: _Frame, name: str, key: Optional[str], delta: int) -> None:
        if key is None:
            return
        v = self.lookup_in(s, fr, name)
        s.env[key] = None if v is None else v + delta

    def assign(self, text: str, states: List[_State], fr: _Frame) -> List[_State]:
        parts = _split_assign(text)
        if len(parts) < 2:
            return states
        *lhs, rhs = parts
        compound = lhs[-1][1] if len(lhs) == 1 else ""
        # `PLAYER_WORK *p = pl_w ;`, `p = ( PLAYER_WORK * )pl_w ;`: a second name for the fighter, which the reader does not
        # follow, so a `pl_char_move( p )` would be taken for another object's
        _refuse_alias(text, lambda name: fr.bind.get(name) == _OBJ)
        for s in states:
            for lv, op in lhs:
                m = re.search(r"([A-Za-z_]\w*\s*->\s*[A-Za-z_]\w*|[A-Za-z_]\w*)\s*$", lv)
                if not m or lv.rstrip().endswith("]"):
                    continue
                name = m.group(1)
                key = self.key_of(name, fr)
                if key is None:
                    continue
                if op:
                    cur = self.lookup_in(s, fr, name)
                    r = self.value(rhs, s, fr)
                    s.env[key] = self.apply_op(op, cur, r)
                else:
                    s.env[key] = self.value(rhs, s, fr)
        return states

    @staticmethod
    def apply_op(op: str, a: Optional[int], b: Optional[int]) -> Optional[int]:
        if a is None or b is None:
            return None
        try:
            return {
                "+=": lambda: a + b, "-=": lambda: a - b, "*=": lambda: a * b, "&=": lambda: a & b, "|=": lambda: a | b,
                "^=": lambda: a ^ b, "<<=": lambda: a << b, ">>=": lambda: a >> b,
            }[op]()
        except (KeyError, ValueError, OverflowError):
            return None

    def calls(self, text: str, states: List[_State], fr: _Frame, line: int) -> List[_State]:
        """Run the calls an expression makes, in order. The right side of `&&`, `||` and the branches of `?:` run only on
        the paths on which the left side lets them (decided when its value is known, forked when it is not). Only a call
        in such a part forks the paths, and only the calls made there are conditional (`fork`): an expression that makes
        no call in its conditional parts, like `x = a ? 1 : 2;`, changes no state and leaves no condition behind."""
        t = _unparen(text)
        q = _top_index(t, "?")
        if q >= 0:
            c = _colon_of(t, q)
            if c < 0:
                raise Unsupported("a conditional expression without its colon")
            states = self.calls(t[:q], states, fr, line)
            if not self.acts(t[q + 1 :], fr):
                return states
            return self.fork(
                t[:q], states, fr,
                lambda yes, no: (self.calls(t[q + 1 : c], yes, fr, line) if yes else []) + (self.calls(t[c + 1 :], no, fr, line) if no else []),
            )
        for op, right_on in (("||", False), ("&&", True)):
            parts = _split_op(t, op)
            if len(parts) > 1:
                states = self.calls(parts[0], states, fr, line)
                left = parts[0]
                for part in parts[1:]:
                    if self.acts(part, fr):
                        def branch(yes, no, part=part, right_on=right_on):
                            go, skip = (yes, no) if right_on else (no, yes)
                            return skip + (self.calls(part, go, fr, line) if go else [])
                        states = self.fork(left, states, fr, branch)
                    left = f"({left}) {op} ({part})"
                return states
        return self.leaf_calls(t, states, fr, line)

    def fork(self, cond: str, states: List[_State], fr: _Frame, branches) -> List[_State]:
        """Split each path on `cond`, run `branches(yes, no)` on the two halves and join them again. The paths are
        conditional while the branches run (what a call sets there is `cond`); once they are joined, they are as
        conditional as they were before: the test is not a condition of what comes after the expression."""
        out: List[_State] = []
        for s in states:
            was = (s.cond, s.econd)
            yes, no = self.split(cond, [s], fr)
            for r in branches(yes, no):
                if (r.cond, r.econd) != was:
                    r = r.copy()
                    r.cond, r.econd = was
                out.append(r)
        return self.uniq(out)

    def acts(self, text: str, fr: _Frame) -> bool:
        """Can a call in the expression change what a run follows? A routine of the file, an engine call, an entry of a
        table, a routine given the fighter, or a macro that returns or jumps does; `DOT_X( 8.0f )` and a call that is not
        given the fighter (`opaque` leaves those out) does not, so a conditional part with only those makes no fork."""
        for m in _CALL_RE.finditer(text):
            name, bracket = m.group(1), m.group(2)
            if name in _KEYWORDS:
                continue
            if bracket == "[":
                close = _match_close(text, m.end() - 1)
                rest = text[close + 1 :].lstrip()
                if rest.startswith(")"):
                    rest = rest[1:].lstrip()
                if rest.startswith("("):
                    return True
                continue
            if name in _ENGINE_CALLS or name in self.funcs:
                return True
            close = _match_close(text, m.end() - 1)
            args = [_strip_ptr_cast(a) for a in _split_top(text[m.end() : close])] if text[m.end() : close].strip() else []
            reach = _repo_touches(name)
            if (reach is not None and -1 in reach) or any(fr.bind.get(a) == _OBJ for a in args):
                return True
        return False

    def leaf_calls(self, text: str, states: List[_State], fr: _Frame, line: int) -> List[_State]:
        for m in _CALL_RE.finditer(text):
            name, bracket = m.group(1), m.group(2)
            if name in _KEYWORDS:
                continue
            conditional = bool(re.search(r"&&|\|\||\?", text[: m.start()]))  # inside an argument: the paths are merged
            if bracket == "(":
                close = _match_close(text, m.end() - 1)
                args = [_strip_ptr_cast(a) for a in _split_top(text[m.end() : close])] if text[m.end() : close].strip() else []
                if name in _ENGINE_CALLS:
                    new = self.engine_call(name, args, states, fr, line)
                elif name in self.funcs:
                    new = self.call_func(name, args, states, fr)  # a call to itself is refused there
                else:
                    states = self.opaque(name, args, states, fr)
                    continue
            else:
                close = _match_close(text, m.end() - 1)
                idx = text[m.end() : close]
                rest = text[close + 1 :].lstrip()
                if rest.startswith(")"):
                    rest = rest[1:].lstrip()
                if not rest.startswith("("):
                    continue
                args_text = rest[: _match_close(rest, 0) + 1][1:-1]
                args = [_strip_ptr_cast(a) for a in _split_top(args_text)] if args_text.strip() else []
                tbl = fr.tables.get(name) if name in fr.tables else self.file_tables.get(name)
                if tbl is None:
                    if any(a in fr.bind for a in args):
                        raise Unsupported(f"a call through {name}[], which is not a table of the file")
                    continue
                new = self.call_table(tbl, idx, args, states, fr)
            states = self.uniq(states + new) if conditional else new
        return states

    def opaque(self, name: str, args: List[str], states: List[_State], fr: _Frame) -> List[_State]:
        """A call to a routine that is not in the file (an engine routine, a macro): it is left out of the run unless it
        could change what the run is asking about. That is a macro with a `return` (or `goto`, `break`) in it, which
        refuses at once, and a routine that runs `pl_char_move` or `pl_char_set` on an object it is given, when it is
        given the one the run follows. A name defined nowhere the reader can read, given that object, could do either.
        These two taint the paths on which they matter (an animation set and not stepped yet; before the test the run
        marks): the answer is refused if such a path is what it is read from, so a call on a path that ends before then
        costs nothing."""
        reach = _repo_touches(name)
        if reach is not None and -1 in reach:
            raise Unsupported(f"{name} hides a return or a jump")
        objs = {i for i, a in enumerate(args) if fr.bind.get(a.strip()) == _OBJ}
        if not objs or (reach is not None and not reach & objs):
            return states
        why = (
            f"{name} is defined nowhere the reader can read and is given the fighter"
            if reach is None
            else f"{name} runs pl_char_move or pl_char_set on the fighter"
        )
        out = []
        for s in states:
            if self.mark is not None:
                matters = not s.past
            elif self.target is None:
                matters = s.armed is not None
            else:
                matters = s.armed is not None and s.stepped is None  # after the step, what it does cannot change the answer
            if matters and s.taint is None:
                s = s.copy()
                s.taint = why
            out.append(s)
        return self.uniq(out)

    def engine_call(self, name: str, args: List[str], states: List[_State], fr: _Frame, line: int) -> List[_State]:
        if not args or fr.bind.get(args[0].strip()) != _OBJ:
            return states
        out: List[_State] = []
        if name in ("pl_char_move", "pl_char_move2"):
            for s in states:
                t = s.copy()
                t.moved = True
                for k in [k for k in t.env if k.startswith(_OBJ + ".cg_")]:
                    del t.env[k]
                if t.armed is not None and t.stepped is None:
                    t.stepped = (line, fr.name, fr.stack)
                out.append(t)
            return out
        for s in states:
            t = s.copy()
            for k in [k for k in t.env if k.startswith(_OBJ + ".cg_")]:
                del t.env[k]
            g = self.value(args[1], s, fr) if len(args) > 1 else None
            a = self.value(args[2], s, fr) if len(args) > 2 else None
            hit = True
            certain = True
            if self.target is not None:
                tg, ta = self.target
                if (g is not None and g != tg) or (a is not None and a != ta):
                    hit = False
                elif g is None or a is None:
                    certain = False
            if hit and not certain and t.armed is not None:
                pass  # a set whose number is computed, after the target was set: it cannot be told apart, so it is left alone
            elif hit:
                t.armed = (certain, line, fr.name, t.ended, t.cond, t.econd)
                t.stepped = None
                t.replaced = False
            elif t.armed is not None and t.stepped is None:
                t.replaced = True  # another animation took the place before any step: the target was never stepped
            out.append(t)
        return out

    def call_func(self, name: str, args: List[str], states: List[_State], fr: _Frame) -> List[_State]:
        if name in fr.stack or fr.depth + 1 > _MAX_DEPTH:
            raise Unsupported(f"{name} is recursive or too deep")
        fn = self.funcs[name]
        tree = _tree(fn)
        params = _params(fn)
        depth = fr.depth + 1
        bind: Dict[str, str] = {}
        for i, p in enumerate(params):
            if not p:
                continue
            a = args[i] if i < len(args) else ""
            if a.strip() in fr.bind:
                bind[p] = fr.bind[a.strip()]
            else:
                bind[p] = f"?{depth}{p}"
        nf = _Frame(name, fn, bind, depth, fr.stack + (name,), _local_tables(fn))
        out: List[_State] = []
        prefix = f"{depth}:"
        for s in states:
            t = s.copy()
            for k in [k for k in t.env if k.startswith(prefix)]:
                del t.env[k]
            for i, p in enumerate(params):
                if p and i < len(args) and args[i].strip() not in fr.bind:
                    t.env[f"{depth}:{p}"] = self.value(args[i], s, fr)
            out.append(t)
        f, _, r = self.run_seq(tree.items, out, nf)
        if self.pending:
            raise Unsupported("a goto to a label the routine does not have")
        res = []
        for t in f + r:
            for k in [k for k in t.env if k.startswith(prefix)]:
                del t.env[k]
            res.append(t)
        return self.uniq(res)

    def call_table(self, entries: List[str], idx: str, args: List[str], states: List[_State], fr: _Frame) -> List[_State]:
        out: List[_State] = []
        subject = self.key_of(idx, fr) if (_LV_RE.match(idx) or _ID_RE.match(idx)) else None
        for s in states:
            v = self.value(idx, s, fr)
            if v is not None:
                if not 0 <= v < len(entries):
                    raise Unsupported("a table index out of its range")
                picks = [(v, entries[v])]
            else:
                picks = list(enumerate(entries))
                if s.armed is None:
                    picks = [(i, e) for i, e in picks if self.reaches(e.strip().lstrip("&"))]
            by_name: Dict[str, List[int]] = {}
            for i, e in picks:
                by_name.setdefault(e.strip().lstrip("&"), []).append(i)
            for e, idxs in by_name.items():
                if e not in self.funcs:
                    out.append(s)
                    continue
                for i in idxs if v is None else idxs[:1]:
                    t = s.copy()
                    if v is None and subject is not None:
                        t.env[subject] = i
                    out += self.call_func(e, args, [t], fr)
        return self.uniq(out)

    # -- entry -----------------------------------------------------------------

    def run_entry(self, name: str, state: Optional[_State] = None) -> List[_State]:
        fn = self.funcs[name]
        tree = _tree(fn)
        params = _params(fn)
        bind = {params[0]: _OBJ} if params and params[0] else {}
        fr = _Frame(name, fn, bind, 0, (name,), _local_tables(fn))
        f, _, r = self.run_seq(tree.items, [state or _State({})], fr)
        if self.pending:
            raise Unsupported("a goto to a label the routine does not have")
        out = self.uniq(f + r)
        if self.mark is None:
            for s in out:
                if s.taint:
                    raise Unsupported(s.taint)
        return out


def _top_index(text: str, ch: str) -> int:
    """The index of the first `ch` outside every bracket, or -1."""
    depth = 0
    for k, c in enumerate(text):
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        elif c == ch and depth == 0:
            return k
    return -1


def _colon_of(text: str, q: int) -> int:
    """The `:` that closes the `?` at `q` (a `?:` inside the middle part is skipped), or -1."""
    depth = level = 0
    for k in range(q + 1, len(text)):
        c = text[k]
        if c in "([{":
            depth += 1
        elif c in ")]}":
            depth -= 1
        elif depth == 0 and c == "?":
            level += 1
        elif depth == 0 and c == ":":
            if level == 0:
                return k
            level -= 1
    return -1


# ---------------------------------------------------------------------------
# What a routine the reader has no source for does with the fighter
# ---------------------------------------------------------------------------

SOURCE_ROOT: Path = Path(__file__).resolve().parents[2]  # the repository whose `src/` and `include/` the reader may look into
# a definition, as the decompiled sources write it: the head at the start of a line, the brace on the next one
_DEF_HEAD_RE = re.compile(
    r"^(?:static\s+|extern\s+|const\s+)*[A-Za-z_][\w \t\*]*?[ \t\*](\w+)\s*\(([^;{}()]*(?:\([^;{}()]*\)[^;{}()]*)*)\)[ \t]*\n\s*\{",
    re.M,
)
_MACRO_RE = re.compile(r"^[ \t]*#[ \t]*define[ \t]+(\w+)\(([^)]*)\)[ \t]*(.*)$", re.M)


class _RepoIndex:
    """Every routine and function-like macro of `src/`, `src/dc/` and `include/`, to say which of the arguments a call hands
    over reach `pl_char_move` / `pl_char_set` (directly or through the routines they are passed to)."""

    def __init__(self, root: Path):
        self.defs: Dict[str, List[Tuple[List[str], str, bool]]] = {}  # name -> [(parameters, body, is a macro)]
        self.memo: Optional[Dict[str, frozenset]] = None
        files = sorted((root / "src").glob("*.c")) + sorted((root / "src" / "dc").glob("*.c"))
        for path in files:
            text = strip_comments(path.read_text(encoding="utf-8", errors="replace"))
            heads = list(_DEF_HEAD_RE.finditer(text))
            for k, m in enumerate(heads):  # a body runs to the next definition: more than it holds, never less
                end = heads[k + 1].start() if k + 1 < len(heads) else len(text)
                if m.group(1) in _KEYWORDS:
                    continue
                self.defs.setdefault(m.group(1), []).append((_param_names(m.group(2)), text[m.end() : end], False))
            self.macros(text)
        for path in sorted((root / "include").glob("*.h")):
            self.macros(strip_comments(path.read_text(encoding="utf-8", errors="replace")))

    def macros(self, text: str) -> None:
        for m in _MACRO_RE.finditer(re.sub(r"\\[ \t]*\n", " ", text)):
            params = [p.strip() for p in m.group(2).split(",")] if m.group(2).strip() else []
            self.defs.setdefault(m.group(1), []).append((params, m.group(3), True))

    def touches(self, name: str) -> Optional[frozenset]:
        """The indexes of the parameters of `name` that reach `pl_char_move` / `pl_char_set` (`-1`: a macro that returns
        or jumps); None when `name` is defined nowhere in the index."""
        if self.memo is None:
            self.solve()
        return self.memo.get(name)

    def solve(self) -> None:
        reach: Dict[str, set] = {}
        edges: List[Tuple[str, str, int, int]] = []  # (routine, callee, callee parameter, routine parameter handed to it)
        for name, defs in self.defs.items():
            out = reach.setdefault(name, set())
            for params, body, is_macro in defs:
                if is_macro and re.search(r"\b(?:return|goto|break|continue)\b", body):
                    out.add(-1)
                for m in re.finditer(r"\bpl_char_(?:set|move)2?\s*\(\s*([^,)]*)", body):
                    first = m.group(1).strip()
                    if first in params:
                        out.add(params.index(first))
                    else:
                        # an object the reader cannot tell from the parameters (a local, a cast, `&table[i]`, a field of one):
                        # it may be one, so every parameter counts as reaching the call
                        out.update(i for i, p in enumerate(params) if p)
                for m in _CALL_RE.finditer(body):
                    callee = m.group(1)
                    if m.group(2) != "(" or callee in _KEYWORDS or callee in _ENGINE_CALLS or callee not in self.defs:
                        continue
                    try:
                        close = _match_close(body, m.end() - 1)
                    except Unsupported:
                        continue
                    for k, a in enumerate(a.strip() for a in _split_top(body[m.end() : close])):
                        if a in params:
                            edges.append((name, callee, k, params.index(a)))
        changed = True
        while changed:
            changed = False
            for name, callee, k, pi in edges:
                if k in reach[callee] and pi not in reach[name]:
                    reach[name].add(pi)
                    changed = True
        self.memo = {n: frozenset(v) for n, v in reach.items()}


_repo_cache: Dict[str, _RepoIndex] = {}


def _repo_touches(name: str) -> Optional[frozenset]:
    key = str(SOURCE_ROOT)
    idx = _repo_cache.get(key)
    if idx is None:
        idx = _repo_cache[key] = _RepoIndex(SOURCE_ROOT)
    return idx.touches(name)


def _split_op(text: str, op: str) -> List[str]:
    out, depth, cur, i = [], 0, [], 0
    while i < len(text):
        ch = text[i]
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        if depth == 0 and text.startswith(op, i):
            out.append("".join(cur))
            cur = []
            i += len(op)
            continue
        cur.append(ch)
        i += 1
    out.append("".join(cur))
    return out


def _split_assign(text: str) -> List:
    """`a = b = 0` -> [("a", ""), ("b", ""), "0"]; `a += 2` -> [("a", "+="), "2"]. Comparisons are not assignments."""
    parts: List = []
    depth = 0
    cur: List[str] = []
    i = 0
    while i < len(text):
        ch = text[i]
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        if depth == 0 and ch == "=":
            prev = "".join(cur)
            nxt = text[i + 1 : i + 2]
            if nxt == "=" or (prev and prev[-1] in "=!<>" and not prev.endswith(("<<", ">>"))):
                cur.append(ch)
                i += 1
                continue
            op = ""
            for cand in _ASSIGN_OPS:
                if prev.endswith(cand[:-1]):
                    op = cand
                    prev = prev[: -len(cand) + 1]
                    break
            parts.append((prev, op))
            cur = []
            i += 1
            continue
        cur.append(ch)
        i += 1
    parts.append("".join(cur))
    return parts


# ---------------------------------------------------------------------------
# Does a routine step the animation it sets
# ---------------------------------------------------------------------------


# What a public function turns into "unknown": the reader's own refusal, and whatever a malformed construct in the
# source can raise (`unknown_log` keeps "internal" for the second kind, so a test can tell them apart).
_REFUSALS = (Unsupported, _NoEval, ValueError, OverflowError, RecursionError, IndexError, KeyError, ArithmeticError)


def _refused(name: str, err: Exception) -> None:
    unknown_log.append((name, str(err) if isinstance(err, Unsupported) else f"internal: {err!r}"))


@dataclass(frozen=True)
class InitStep:
    steps: bool  # `pl_char_move` runs on the fighter in the call that sets the animation
    line: int  # the file line that decides it (the call that steps; the `pl_char_set` when it does not)
    func: str  # the routine that holds that line
    why: str  # one phrase for the report

    @property
    def cite(self) -> str:
        return f"{self.func}:{self.line}"


def _verdict(finals: Sequence[_State]) -> Optional[InitStep]:
    # a path on which another animation took the place before any step never shows the target: it is left out; a set
    # whose animation number is computed only counts when no set names the target
    armed = _paths_of(finals)
    if not armed:
        return None
    stepping = [s for s in armed if s.stepped is not None]
    if stepping and len(stepping) == len(armed):
        line, func, stack = min(s.stepped for s in stepping)
        why = "runs pl_char_move" if len(stack) == 1 else f"calls {stack[-1]}, which runs pl_char_move ({func}:{line})"
        return InitStep(True, line, func, why)
    if stepping:
        return None  # some paths step and some do not: it depends on a condition the reader cannot decide
    s = armed[0]
    return InitStep(False, s.armed[1], s.armed[2], "returns after pl_char_set")


def _paths_of(finals: Sequence[_State]) -> List[_State]:
    """The paths that show the target animation (a certain set wins over a computed one), see `_verdict`."""
    armed = [s for s in finals if s.armed is not None and not s.replaced]
    if any(s.armed[0] for s in armed):
        armed = [s for s in armed if s.armed[0]]
    return armed


def handover_by_end(
    funcs: Mapping[str, CFunc],
    setter: str,
    state: Tuple[int, int],
    tables: Optional[Mapping[str, CTable]] = None,
    consts: Optional[Mapping[str, int]] = None,
) -> Optional[str]:
    """Why the routine `setter` sets animation `state`: `"end"` when the set sits in an
    `if( pl_char_move( .. ) < 0 )` (the animation before it ran out) with no other test inside it, `"cond"` when another
    test decides it (a timer, a speed, a button, a test inside the end's branch, an `if` or `switch` around the end test or
    an `if` above it that can `return`), `"set"` when the routine sets it at once,
    whenever it is called (the routine before it decides when that is, see `bumps_on_end`). None when the routine cannot be
    followed or its paths disagree."""
    if setter not in funcs:
        return None
    try:
        paths = _paths_of(_Interp(funcs, tables, consts, state).run_entry(setter))
    except _REFUSALS as e:
        _refused(setter, e)
        return None
    # armed = (certain, line, func, ended, cond, econd): in the branch of the end, only a test inside it makes it a condition
    kinds = {("cond" if p.armed[5] else "end") if p.armed[3] else "cond" if p.armed[4] else "set" for p in paths}
    return kinds.pop() if len(kinds) == 1 else None


_BUMP_RE = re.compile(
    r"(?:(\+\+|--)\s*(\w+)\s*->\s*routine_2\b)|(?:\b(\w+)\s*->\s*routine_2\s*(?:\+\+|--|[-+*/|&^]?=(?!=)))"
)
_BUMP_DEPTH = 4


def bumps_on_end(funcs: Mapping[str, CFunc], name: str) -> Optional[bool]:
    """Whether the routine `name` hands over to the next stage of the move (`routine_2++`, `routine_2 = ..`, the stage the
    move's jump table runs) only when the animation runs out. It walks the routine's statements and those of the routines
    it calls (down to `_BUMP_DEPTH` calls), and looks at every write of the fighter's `routine_2`:

    * True: every one is inside an `if( pl_char_move( .. ) < 0 )` branch (braces or not) and is decided by that test alone;
    * False: there are some and none is in an end branch;
    * None: some are and some are not (a routine that moves on from its start to a wait routine, which moves on at the end:
      the writes are two different stages and the reader does not tell which one the next routine follows), there is a
      call it cannot follow (through a table), or the routine cannot be read. Also None when a write in the branch sits
      under a further `if`, loop, `switch`, `?:`, `&&` or `||`, or after a test in it that can `return` or `goto`: it
      happens only when the animation has run out and something else holds too, and the reader does not tell where it
      leaves the stage. Alone it may not hand over at all (s_pl00.c shinkuu_tatsu_spin, s_pl0a.c rising_move); next to
      a write the end alone decides it may only move the stage further (s_pl0b.c hcharge_wait: `routine_2 ++`, and once
      more if the shield is off), rewind it (s_pl28.c strike_wall, escape_wall: `routine_2 ++`, then `routine_2 = 2`
      while the timer runs) or skip a stage (s_pl11.c grenade_move). A move whose stages are known to start the same
      way either way says so in its `spawn` override (`end_entered`). Also None when the end test itself sits under an
      `if`, `switch` or loop that is not an end test (in the routine or in the routine that calls this one): the write
      happens only at the end and only when that outer test holds.
    A routine without a write gives False."""
    if name not in funcs:
        return None
    sites: List[object] = []  # per write: False (outside an end branch), True (in one), "nested" (under a further condition)

    # `under`: the statement sits inside an `if`, `switch` or loop that is not an end test (or in a routine called from
    # one): an end test in there is no longer the only thing that decides the write below it
    def walk(fname: str, bound: set, in_end: bool, stack: Tuple[str, ...], under: bool) -> None:
        if fname in stack or len(stack) >= _BUMP_DEPTH:
            raise Unsupported(f"{fname} is recursive or too deep")
        fn = funcs[fname]
        visit(_tree(fn), bound, in_end, stack + (fname,), under)

    def expr(text: str, bound: set, in_end: bool, stack: Tuple[str, ...], under: bool) -> None:
        # a second name for the fighter (`p = pl_w`, `p = (PLAYER_WORK *)pl_w`, `if( (p = pl_w) )`) is not followed: its end test
        # and its writes would be taken for another object's
        _refuse_alias(text, lambda name: name in bound, deep=True)
        for m in _BUMP_RE.finditer(text):
            if (m.group(2) or m.group(3)) in bound:
                sites.append("nested" if in_end is True and re.search(r"\?|&&|\|\|", text[: m.start()]) else in_end)
        for m in _CALL_RE.finditer(text):
            callee, bracket = m.group(1), m.group(2)
            if callee in _KEYWORDS or callee in _ENGINE_CALLS:
                continue
            if bracket == "[":
                rest = text[_match_close(text, m.end() - 1) + 1 :].lstrip()
                if rest.startswith(")"):
                    rest = rest[1:].lstrip()
                if rest.startswith("("):
                    raise Unsupported(f"a call through {callee}[]")
                continue
            if callee in funcs:
                close = _match_close(text, m.end() - 1)
                args = [_strip_ptr_cast(a) for a in _split_top(text[m.end() : close])] if text[m.end() : close].strip() else []
                params = _params(funcs[callee])
                walk(callee, {p for p, a in zip(params, args) if a in bound}, in_end, stack, under)

    def visit(n: Optional[Node], bound: set, in_end: bool, stack: Tuple[str, ...], under: bool) -> None:
        if n is None:
            return
        if n.kind in ("expr", "return", "goto"):
            expr(n.text, bound, in_end, stack, under)
            return
        if n.kind in ("if", "while", "for", "do", "switch"):
            expr(n.text, bound, in_end, stack, under)
        if n.kind == "if":
            arg = _end_arg(n.text)
            if arg is not None and arg in bound:
                # another end test: no further condition (an outer "nested" stays); one under a test that is not an end
                # test is a write the end does not decide alone
                visit(n.a, bound, "nested" if under and not in_end else in_end or True, stack, under)
                visit(n.b, bound, in_end, stack, under)
            else:
                inside = "nested" if in_end else in_end  # a test inside the end branch is a further condition
                visit(n.a, bound, inside, stack, True)
                visit(n.b, bound, inside, stack, True)
            return
        if n.kind in ("while", "for", "do", "switch"):
            under = True
            if in_end:
                in_end = "nested"  # a loop or a `switch` inside the end branch: the write depends on it
        visit(n.a, bound, in_end, stack, under)
        visit(n.b, bound, in_end, stack, under)
        leaving = above = False
        for item in n.items:
            visit(item, bound, "nested" if leaving and in_end is True else in_end, stack, under or above)
            if item.kind in ("if", "while", "for", "do", "switch") and _leaves(item):
                # a test above can leave the routine (`return`, `goto`): what follows runs only if it does not
                if in_end is True:
                    leaving = True
                arg = _end_arg(item.text) if item.kind == "if" else None
                if arg is None or arg not in bound:
                    above = True  # ...and an end test that follows it is not reached on every call (s_pl07.c drill_move)

    try:
        params = _params(funcs[name])
        walk(name, {params[0]} if params and params[0] else set(), False, (), False)
    except _REFUSALS as e:
        _refused(name, e)
        return None
    if not sites:
        return False
    if "nested" in sites:
        # a write under a further condition in the end branch: the reader does not tell which stage the routine leaves
        return None
    if all(sites):
        return True
    return False if not any(sites) else None


def init_step(
    funcs: Mapping[str, CFunc],
    setter: str,
    state: Optional[Tuple[int, int]] = None,
    tables: Optional[Mapping[str, CTable]] = None,
    consts: Optional[Mapping[str, int]] = None,
) -> Optional[InitStep]:
    """Whether the routine `setter` runs `pl_char_move` on the fighter after the `pl_char_set` that sets animation
    `state` (`(group, anim)`; any `pl_char_set` when None), in the same call. None when the routine is not in `funcs`,
    never sets that state, cannot be followed, or its paths disagree."""
    if setter not in funcs:
        return None
    try:
        it = _Interp(funcs, tables, consts, state)
        return _verdict(it.run_entry(setter))
    except _REFUSALS as e:
        _refused(setter, e)
        return None


_WORK_FUNC_RE = re.compile(r"\bwork_func\s*=(?!=)([^;]*);")
_WORK_FUNC_TARGET_RE = re.compile(r"^\s*(?:\(.*\)\s*)?&?\s*(\w+)\s*$")  # `name`, `( void * )name`, `&name`
_FIELD_SET_RE = re.compile(r"->\s*(\w+)\s*(?:=(?!=)|\+\+|--|[-+|&^]=)")
_PRE_FIELD_SET_RE = re.compile(r"(?:\+\+|--)\s*\w+\s*->\s*(\w+)")


def _work_entries(funcs: Mapping[str, CFunc]) -> Dict[str, List[str]]:
    """The routines the file's functions give a work as its `work_func`, each with the functions that give it: `{entry:
    [setter, ..]}`. A `work_func` the reader cannot place (a table, an expression, a routine of another file) is
    refused, since the work it starts is one the reader does not see."""
    out: Dict[str, List[str]] = {}
    for fname, fn in funcs.items():
        for m in _WORK_FUNC_RE.finditer(fn.text):
            t = _WORK_FUNC_TARGET_RE.match(m.group(1))
            if t is None or t.group(1) not in funcs:
                raise Unsupported(f"{fname} gives a work_func the reader cannot place: {m.group(1).strip()}")
            if fname not in out.setdefault(t.group(1), []):
                out[t.group(1)].append(fname)
    return out


def _fields_written(funcs: Mapping[str, CFunc], start: str) -> set:
    """The fields (`->name = ..`, `->name++`) the function `start` and the functions it calls (in the file) write."""
    seen: set = set()
    todo = [start]
    out: set = set()
    while todo:
        cur = todo.pop()
        fn = funcs.get(cur)
        if fn is None or cur in seen:
            continue
        seen.add(cur)
        out.update(_FIELD_SET_RE.findall(fn.text))
        out.update(_PRE_FIELD_SET_RE.findall(fn.text))
        todo.extend(c for c in re.findall(r"\b(\w+)\s*\(", fn.text) if c in funcs)
    return out


def effect_init_step(
    funcs: Mapping[str, CFunc],
    state: Tuple[int, int],
    tables: Optional[Mapping[str, CTable]] = None,
    consts: Optional[Mapping[str, int]] = None,
) -> Optional[InitStep]:
    """The same question for a shot or effect: the call in which its work first runs. The work starts at the routine
    a `..._set` function of the file names as `work_func` (with a cast or not), with every field zero (`work_get` clears
    the work) except the ones that function, and the functions it calls, assign: the fields of each entry are its own.
    Reads the first call only: an animation the effect sets in a later call gives None, and so does a file with a
    `work_func` the reader cannot place."""
    try:
        entries = _work_entries(funcs)
        verdicts = []
        for entry, setters in entries.items():
            assigned: set = set()
            for setter in setters:
                assigned |= _fields_written(funcs, setter)
            it = _Interp(funcs, tables, consts, state, zero=True, unknown_fields=sorted(assigned))
            v = _verdict(it.run_entry(entry))
            if v is not None:
                verdicts.append(v)
    except _REFUSALS as err:
        _refused("effect_init_step", err)
        return None
    if not verdicts or any(v.steps != verdicts[0].steps for v in verdicts):
        return None
    return verdicts[0]


# ---------------------------------------------------------------------------
# The animation flag that spawns a shot
# ---------------------------------------------------------------------------

_RIVAL_RE = re.compile(r"HI_BYTE\(\s*pl_w->cg_rival\s*\)\s*(?:&\s*(0x[0-9a-fA-F]+|\d+))?")
_TYPE_RE = re.compile(r"\bpl_w->cg_type\b")
_FLAG1_RE = re.compile(r"\bpl_w->cg_flag1\b")
_PRM_RE = re.compile(r"\bpl_w->cg_prm\b")
_SPAWN_CALL_RE = re.compile(r"\bshl[0-9a-f]{2}_\w+_set\s*\(")


@dataclass(frozen=True)
class SpawnFlag:
    kind: str  # "rival", "type", "flag1", "prm", or "end" (`if( pl_char_move( pl_w ) < 0 )`)
    mask: int  # the bits tested. "rival": bits of `rival` word; "type"/"flag1"/"prm": N of `flag & N` (0 for any non-zero)
    late: bool  # the routine tests the flag before it runs `pl_char_move`, so it sees a frame one call later
    line: int
    func: str
    value: Optional[int] = None  # the test is `flag == value` (the shot leaves on that value only); None: any non-zero value
    prior: Tuple[Tuple[int, Optional[int]], ...] = ()  # earlier same-anim stages that consume a `cg_type` frame `(mask, value)`
    same_anim: bool = False  # True when `setter`'s jump table reaches `func` without an earlier stage calling `pl_char_set`

    @property
    def cite(self) -> str:
        return f"{self.func}:{self.line}"


def _spawns_inside(n: Optional[Node]) -> bool:
    """A call that sets a shot anywhere in the statement (the block, or the single statement, an `if` controls)."""
    if n is None:
        return False
    if n.kind in ("expr", "return") and _SPAWN_CALL_RE.search(n.text):
        return True
    if n.kind in ("if", "while", "for", "switch", "do") and _SPAWN_CALL_RE.search(n.text):
        return True
    return _spawns_inside(n.a) or _spawns_inside(n.b) or any(_spawns_inside(i) for i in n.items)


_FLAG_NUM = r"(0[xX][0-9a-fA-F]+|\d+)[uUlL]*"


def _and_terms(text: str) -> Optional[List[Tuple[int, int]]]:
    """The spans of the terms of a condition joined by `&&` at its top level; None when it has a `||` or a `?` there."""
    spans: List[Tuple[int, int]] = []
    depth = first = i = 0
    while i < len(text):
        c = text[i]
        if c in "([":
            depth += 1
        elif c in ")]":
            depth -= 1
        elif depth == 0 and (text.startswith("||", i) or c == "?"):
            return None
        elif depth == 0 and text.startswith("&&", i):
            spans.append((first, i))
            first = i + 2
            i += 1
        i += 1
    spans.append((first, len(text)))
    return spans


def _flag_test(text: str, start: int, end: int, masked: bool) -> Tuple[bool, Optional[int], int]:
    """How the flag at `text[start:end]` is tested: `(plain, value, bits)`. The condition is the flag's own term, alone or
    joined to others by `&&`; the term is one of: the flag itself (`(True, None, 0)`: any non-zero value; a rival flag's
    `& mask` is part of the flag), `pl_w->cg_type & n` (`(True, None, n)`: the bits `n` of the flag; `n` of 0 is never
    true, so `(False, None, 0)`), or `flag == n` (`(True, n, 0)`). Anything else is `(False, None, 0)`: a negation,
    another comparison, a compared bit mask (`( flag & 1 ) == 0` is the bit being clear), an `||` or a `?:`, arithmetic,
    the flag as an argument or an index."""
    t = text.strip()
    lead = len(text) - len(text.lstrip())
    while t.startswith("(") and _match_close(t, 0) == len(t) - 1:
        lead += 1 + (len(t[1:]) - len(t[1:].lstrip()))
        t = t[1:-1].strip()
    spans = _and_terms(t)
    if spans is None:
        return False, None, 0
    at = start - lead
    term = next((t[a:b] for a, b in spans if a <= at < b), None)
    if term is None:
        return False, None, 0
    squeeze = lambda x: re.sub(r"\s+", "", x)  # noqa: E731
    term, flag = squeeze(term), squeeze(text[start:end])
    while term.startswith("(") and _match_close(term, 0) == len(term) - 1:
        term = term[1:-1]
    if term == flag:
        return True, None, 0
    if not masked:
        m = re.fullmatch(re.escape(flag) + "&" + _FLAG_NUM, term)
        if m:
            try:
                bits = _number(m.group(1))
            except ValueError:
                return False, None, 0
            return (True, None, bits) if bits else (False, None, 0)  # `& 0` is never true
        m = re.fullmatch(r"\(?" + re.escape(flag) + r"\)?==" + _FLAG_NUM, term)
        if m:
            try:
                return True, _number(m.group(1)), 0
            except ValueError:
                return False, None, 0
    return False, None, 0


def _walk(n: Optional[Node]):
    if n is None:
        return
    yield n
    yield from _walk(n.a)
    yield from _walk(n.b)
    for i in n.items:
        yield from _walk(i)


def _node_text(n: Optional[Node]) -> str:
    if n is None:
        return ""
    parts = [n.text]
    if n.a is not None:
        parts.append(_node_text(n.a))
    if n.b is not None:
        parts.append(_node_text(n.b))
    for i in n.items:
        parts.append(_node_text(i))
    return "\n".join(parts)


def _prior_type_stages(
    funcs: Mapping[str, CFunc], setter: str, target: str
) -> Tuple[Optional[Tuple[Tuple[int, Optional[int]], ...]], bool]:
    """Earlier stages of `setter`'s jump table before `target` that stay on the same animation and advance `routine_2`
    on `cg_type` (`!pl_w->cg_type` -> `(0, 0)`, or a positive `cg_type` test that clears `pl_w->cg_type` -> `(bits, val)`).
    Returns `(None, False)` if an earlier stage switches animations with `pl_char_set` (so `target` does not run on
    `setter`'s animation), `((), False)` if no jump table names both, or `(prior, True)` when proven same animation."""
    order: Optional[List[str]] = None
    for fn in funcs.values():
        for entries in _local_tables(fn).values():
            clean = [e.strip().lstrip("&") for e in entries]
            if clean and clean[0] == setter and target in clean[1:]:
                order = clean
                break
        if order is not None:
            break
    if order is None:
        return (), False
    idx = order.index(target)
    prior: List[Tuple[int, Optional[int]]] = []
    for stage in order[1:idx]:
        s_fn = funcs.get(stage)
        if s_fn is None or re.search(r"\bpl_char_set2?\s*\(", s_fn.text):
            return None, False
        try:
            stree = _tree(s_fn)
        except _REFUSALS:
            continue
        for node in _walk(stree):
            if node.kind != "if" or _spawns_inside(node.a):
                continue
            body = _node_text(node.a)
            if not re.search(r"\bpl_w->routine_2\s*(?:\+\+|\+=|=)", body):
                continue
            squeezed = re.sub(r"\s+", "", node.text)
            if squeezed in ("!pl_w->cg_type", "(!pl_w->cg_type)", "pl_w->cg_type==0"):
                prior.append((0, 0))
                break
            tm = _TYPE_RE.search(node.text)
            if not tm:
                continue
            plain, val, bits = _flag_test(node.text, tm.start(), tm.end(), False)
            if not plain:
                continue
            if re.search(r"\bpl_w->cg_type\s*(?:=\s*0|&=)", body):
                prior.append((bits, val))
                break
    return tuple(prior), True


def spawn_flag(
    funcs: Mapping[str, CFunc],
    setter: str,
    tables: Optional[Mapping[str, CTable]] = None,
    consts: Optional[Mapping[str, int]] = None,
) -> Optional[SpawnFlag]:
    """The shot a move's routine leaves on an animation flag (`cg_rival`, `cg_type`, `cg_flag1`, `cg_prm`) or on the
    end of its first animation (`if( pl_char_move( pl_w ) < 0 )`), whose own block calls a function that sets a shot
    (`shlXX_NN_set`). The routines of a move share their name's stem (`kikou_init`, `kikou_move`), so the flag is looked
    for in the setter's siblings; a routine that is not named `..._init` is its own move routine.
    `late` is whether the routine has not run `pl_char_move` yet when it reaches the test (on every path to it).
    `SpawnFlag.value` is the number the flag must equal when the test is `flag == n`, None for a test of any non-zero
    value (or of a bit mask). `SpawnFlag.mask` of a `type`/`flag1`/`prm` flag is the bits the test reads: `n` for
    `flag & n`, 0 for the flag alone (any non-zero value); `& 0` is never true and gives None. `SpawnFlag.prior` lists
    earlier stages of the same animation that consume a `cg_type` frame before the spawn routine runs (`s_pl1f.c:2272`).
    A negated flag, another comparison (`<`, `!=`, ...), an `||`, and a shot that a further test of the same flag
    decides give None.
    None when there is no such test (the shot leaves on a timer, or in a routine the name does not lead to), or when
    the paths to it disagree on `late`, or the routine cannot be followed."""
    stem = setter[: -len("_init")] + "_" if setter.endswith("_init") else None
    candidates = [n for n in funcs if stem and n != setter and n.startswith(stem)] if stem else [setter]
    any_flag_re = (_RIVAL_RE, _TYPE_RE, _FLAG1_RE, _PRM_RE)
    for name in candidates:
        fn = funcs.get(name)
        if fn is None:
            continue
        try:
            tree = _tree(fn)
        except _REFUSALS:
            continue
        params = _params(fn)
        obj_param = params[0] if params else ""
        for n in _walk(tree):
            if n.kind != "if":
                continue
            if not _spawns_inside(n.a):
                continue
            end_arg = _end_arg(n.text)
            if end_arg and end_arg == obj_param:
                prior, same_anim = _prior_type_stages(funcs, setter, name) if stem else ((), False)
                if prior is None:
                    continue
                try:
                    it = _Interp(funcs, tables, consts, None, mark=n)
                    it.run_entry(name)
                except _REFUSALS as e:
                    _refused(name, e)
                    return None
                if not it.marks:
                    return None
                return SpawnFlag("end", 0, False, n.line, name, None, (), same_anim)
            m_rival = _RIVAL_RE.search(n.text)
            m_type = None if m_rival else _TYPE_RE.search(n.text)
            m_flag1 = None if (m_rival or m_type) else _FLAG1_RE.search(n.text)
            m_prm = None if (m_rival or m_type or m_flag1) else _PRM_RE.search(n.text)
            flag = m_rival or m_type or m_flag1 or m_prm
            if not flag:
                continue
            plain, value, bits = _flag_test(n.text, flag.start(), flag.end(), bool(m_rival and m_rival.group(1)))
            if not plain:
                return None  # a negation or another comparison: the shot leaves on another value than "non-zero"
            if any(
                _spawns_inside(i) and any(rx.search(i.text) for rx in any_flag_re)
                for i in _walk(n.a)
                if i.kind in ("if", "while", "for", "switch", "do")
            ):
                return None  # a further test of the flag decides the shot (`if( HI_BYTE( cg_rival ) ){ if( .. == 2 ) shot }`)
            try:
                it = _Interp(funcs, tables, consts, None, mark=n)
                it.run_entry(name)
            except _REFUSALS as e:
                _refused(name, e)
                return None
            if len(it.marks) != 1:
                return None  # not reached, or reached both after and before a `pl_char_move`
            late = not next(iter(it.marks))
            prior, same_anim = _prior_type_stages(funcs, setter, name) if stem else ((), False)
            if prior is None:
                continue
            if m_rival:
                try:
                    mask = (_number(m_rival.group(1)) << 8) if m_rival.group(1) else 0xFF00
                except ValueError:
                    return None
                return SpawnFlag("rival", mask, late, n.line, name, value, (), same_anim)
            if m_type:
                return SpawnFlag("type", bits, late, n.line, name, value, prior, same_anim)
            kind = "flag1" if m_flag1 else "prm"
            return SpawnFlag(kind, bits, late, n.line, name, value, (), same_anim)
    return None
