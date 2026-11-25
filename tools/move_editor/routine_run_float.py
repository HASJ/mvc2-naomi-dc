"""Stage 4.3b of the routine run: positions and speeds in float32, and the landing calls (`routine_run.Hooks.expr`,
`calls`, `inert`, `after_fighter`).

The port compiles the game's C with SSE floats in single precision (`ports/CMakeLists.txt:113-117`), and `Float` is
`float` (`include/types.h:11`). So every float operation here is rounded to float32 after it is made; a constant with an
`f` is a float, one without is a C double, and a sum or product with a double is made in double and rounded where it is
stored. `DOT_X( n )` is `( n ) * 1.6666666f` and `DOT_Y( n )` is `( n ) * 2.142857f` (`include/player.h:53-54`). A float
table of the file (`static Float blade_spd[][4]`, a table of a struct whose members are all floats, `SMR_SPD smr_spd[2]`)
is read item by item, and a pointer into one (`Float *spd = &tbl[i]`, `*spd++`) is followed.

What the run holds at the start of a move (the fighter is P1, `pl_no` 0):

- `ground_y` is 0.0: `pl_restart_set` copies the start height of `pl_start_pos_tbl[pl_no]` into it (`src/pl_sub.c:306`),
  and the table's height for players 0 and 1 is `0.0f` (`src/pl_data_tbl.c:150-152`). Nothing else writes a fighter's
  `ground_y` (`src/pl_sub.c:207,306` are the only writes in the player code).
- `pos.y` is `ground_y` for a move that starts on the ground: a landing sets it to `ground_y` exactly
  (`src/pl_act.c:1059`, `pl_land_ck`), and standing keeps it there. Storm and Magneto float (`FLOAT_CK`,
  `include/pl_def.h:56`): their standing height bobs (`float_y`, `src/pl_main.c:368-392`), so it is not known. An air
  start's height is the harness's (`air:N`): not known either.
- `pos.x`, every speed and every acceleration are not known until the move writes them. `pos.x` stays not known: where
  P1 stands and the walls of the stage decide it (`pl_wall_ck`, `src/pl_sub.c:1074-1104`), so a branch on it gives None.

A value the run does not hold is None, and a branch on None gives None (the core's rule). A routine whose float sums SHC
fused into one rounding (`c + a * b`, `ports/port/data/fmac_dc.tsv`, `ports/port/include/port_prefix.h:25-35`) gives None
at such a sum: which of its sums are fused is in the list, and the run does not count them.
"""

from __future__ import annotations

import math
import re
import struct
from functools import lru_cache
from pathlib import Path
from typing import TYPE_CHECKING, Dict, FrozenSet, Optional, Sequence, Set, Tuple

if TYPE_CHECKING:
    from .routine_run import Hooks, Machine, Work

REPO_ROOT = Path(__file__).resolve().parents[2]

_F32 = struct.Struct("<f")
FLOAT_TYPES = ("Float", "float", "double")
VEC3_MEMBERS = ("pos", "spd", "acc")
# the characters that float on the ground (`FLOAT_CK`, include/pl_def.h:56; PL_STORM 0x2a, PL_MAGNETO 0x2c, include/fighter.h:47,49)
FLOATING_CHARS = frozenset({0x2A, 0x2C})
DOT = {"DOT_X": "1.6666666f", "DOT_Y": "2.142857f"}  # include/player.h:53-54
N_NML_ATCK, N_SPECIAL = 20, 21  # include/pl_def.h:88-89
STANCE_STAND, STANCE_AIR = 0, 2  # include/pl_def.h:7,9


def _unknown(why: str):
    from .routine_run import Unknown

    return Unknown(why)


class Dbl(float):
    """A C double: a constant without `f`, or what a sum or product with one gives."""


def f32(x: float) -> float:
    """`x` rounded to float32, as a store to a `Float` (and every float operation of an SSE build) rounds it."""
    if math.isnan(x) or math.isinf(x):
        raise _unknown("a float that is not a finite number")
    try:
        return _F32.unpack(_F32.pack(x))[0]
    except OverflowError:
        raise _unknown("a float out of float32's range")


def literal(text: str) -> float:
    """The value of a C float literal: `0.75f` is a float, `0.5` a double."""
    t = text.rstrip("lL")
    if t[-1:] in ("f", "F"):
        return f32(float(t[:-1]))
    return Dbl(float(t))


@lru_cache(maxsize=None)
def float_members() -> FrozenSet[str]:
    """The `Float` and `VEC3` members of the work header (`include/pl_work.h`): the fields the run holds as floats."""
    out: Set[str] = set()
    try:
        text = (REPO_ROOT / "include" / "pl_work.h").read_text(encoding="utf-8", errors="replace")
    except OSError:
        return frozenset()
    for m in re.finditer(r"^\s*(Float|VEC3)\s+(\w+)\s*;", text, re.M):
        out.add(m.group(2))
        if m.group(1) == "VEC3":
            out.update(f"{m.group(2)}.{c}" for c in "xyz")
    return frozenset(out)


@lru_cache(maxsize=None)
def fmac_routines(stem: str) -> FrozenSet[str]:
    """The routines of `src/<stem>.c` with a float sum SHC fused into one FMAC in the Dreamcast program
    (`ports/port/data/fmac_dc.tsv`, written by `ports/port/tools/fmac.py find`; the port rounds those sums once)."""
    try:
        text = (REPO_ROOT / "ports" / "port" / "data" / "fmac_dc.tsv").read_text(encoding="utf-8")
    except OSError:
        return frozenset({"*"})  # no list: every sum with a product may be fused
    return frozenset(l.split("\t")[1] for l in text.splitlines() if "\t" in l and l.split("\t")[0] == stem)


def _is_float_name(name: str) -> bool:
    return name in float_members() or name.split(".")[0] in VEC3_MEMBERS or name == "stage_top"


# ---------------------------------------------------------------------------
# The floats of a work
# ---------------------------------------------------------------------------


def floats(m: "Machine", w: "Work") -> Dict[str, Optional[float]]:
    """The float fields of `w` the run holds (made on the first use; see the module docstring for the fighter's start)."""
    got = w.__dict__.get("floats")
    if got is None:
        got = {}
        if w is m.fighter:
            got["ground_y"] = 0.0
            if getattr(m, "airborne", None) is False and m.data.char_id not in FLOATING_CHARS:
                got["pos.y"] = 0.0
                got["spd.y"] = 0.0  # on the ground vertical speed and gravity are 0 (`src/pl_sub.c:297-298`, `src/pl_act.c:1102-1105`)
                got["acc.y"] = 0.0
        w.__dict__["floats"] = got
    return got


def _not_known(m: "Machine", w: "Work", name: str) -> bool:
    base = name.split(".")[0]
    if name in w.poisoned or base in w.poisoned:
        return True
    # if the main routine could not be run (`m.main_failed`), every float it can write is not known; while it runs, any float
    # write it actually executes is added to `w.poisoned` by `Machine.run_main`
    return w is m.fighter and m.main_failed is not None and (name in m.main_writes or base in m.main_writes)


def fget(m: "Machine", w: "Work", name: str) -> Optional[float]:
    if _not_known(m, w, name):
        return None
    return floats(m, w).get(name)


def fset(m: "Machine", w: "Work", name: str, v) -> None:
    floats(m, w)[name] = None if v is None else f32(float(v))


# ---------------------------------------------------------------------------
# Float tables of the file, and pointers into them
# ---------------------------------------------------------------------------


class FTable:
    """A float table of the file: the item texts in C's row order, the sizes of its dimensions, and the member names of a
    struct element (all of them floats) or None for a plain float."""

    def __init__(self, name: str, items: Sequence[str], dims: Tuple[int, ...], members: Optional[Tuple[str, ...]]):
        self.name, self.items, self.dims, self.members = name, list(items), dims, members
        self.values: Dict[int, float] = {}

    @property
    def stride(self) -> int:
        return len(self.members) if self.members else 1

    def value(self, m: "Machine", i: int) -> float:
        from .routine_run import parse_expr

        if not 0 <= i < len(self.items):
            raise _unknown(f"an index past the end of the float table {self.name}")
        v = self.values.get(i)
        if v is None:
            v = FloatEval(m, {}, None).ev(parse_expr(self.items[i]))
            if not isinstance(v, (int, float)):
                raise _unknown(f"an item of the float table {self.name} the run does not read")
            v = self.values[i] = f32(float(v))
        return v


class FArr:
    """A table, or the part of one that an index leaves (`blade_spd[1]`): an array of `dims` from item `off`."""

    def __init__(self, tab: FTable, off: int, dims: Tuple[int, ...]):
        self.tab, self.off, self.dims = tab, off, dims

    def __eq__(self, o):
        return isinstance(o, FArr) and (o.tab, o.off, o.dims) == (self.tab, self.off, self.dims)

    def decay(self) -> "FPtr":
        """An array used as a value is a pointer to its first element (only one dimension left: else a pointer to an array)."""
        if len(self.dims) != 1:
            raise _unknown(f"a pointer to a row of the float table {self.tab.name}")
        return FPtr(self.tab, self.off)


class FPtr:
    """A pointer to an element of a float table (`Float *spd = &tbl[i]`, `JUMP_SPD *spd = smr_spd`)."""

    def __init__(self, tab: FTable, off: int):
        self.tab, self.off = tab, off

    def __eq__(self, o):
        return isinstance(o, FPtr) and (o.tab, o.off) == (self.tab, self.off)

    def moved(self, k: int) -> "FPtr":
        return FPtr(self.tab, self.off + k * self.tab.stride)


class FStruct:
    """A struct element of a float table (`smr_spd[i]`): its members are read by name."""

    def __init__(self, tab: FTable, off: int):
        self.tab, self.off = tab, off

    def __eq__(self, o):
        return isinstance(o, FStruct) and (o.tab, o.off) == (self.tab, self.off)

    def member(self, m: "Machine", name: str) -> float:
        if name not in (self.tab.members or ()):
            raise _unknown(f"no member {name} in the table {self.tab.name}")
        return self.tab.value(m, self.off + self.tab.members.index(name))  # type: ignore[union-attr]


def element(m: "Machine", tab: FTable, off: int):
    """The element at item `off`: a float, or a `FStruct` for a struct table."""
    if tab.members:
        if not 0 <= off < len(tab.items):
            raise _unknown(f"an index past the end of the float table {tab.name}")
        return FStruct(tab, off)
    return tab.value(m, off)


_TABLE_RE = re.compile(r"(?:\bstatic\s+)?(?:\bconst\s+)?\b(Float|float|[A-Z_][A-Z0-9_]*)\s+(\w+)\s*((?:\[[^\]]*\]\s*)+)=\s*\{")
_STRUCT_RE = re.compile(r"typedef\s+struct\s*\w*\s*\{([^{}]*)\}\s*(\w+)\s*;")


def _dim(text: str) -> Optional[int]:
    t = text.strip()
    if not t:
        return None
    if not re.fullmatch(r"[\d\s*+()-]+", t):
        raise ValueError(t)
    return int(eval(t, {"__builtins__": {}}))  # digits and + - * ( ) only


def float_structs(text: str) -> Dict[str, Tuple[str, ...]]:
    """`typedef struct { Float a, b ; } NAME ;` whose members are all floats: NAME to the member names in order."""
    out: Dict[str, Tuple[str, ...]] = {}
    for m in _STRUCT_RE.finditer(text):
        names: list = []
        ok = True
        for stmt in m.group(1).split(";"):
            stmt = stmt.strip()
            if not stmt:
                continue
            dm = re.fullmatch(r"(?:Float|float)\s+(\w+(?:\s*,\s*\w+)*)", stmt)
            if not dm:
                ok = False
                break
            names += [x.strip() for x in dm.group(1).split(",")]
        if ok and names:
            out[m.group(2)] = tuple(names)
    return out


def tables_in(text: str, structs: Dict[str, Tuple[str, ...]]) -> Dict[str, list]:
    """The float tables a text declares with an initializer: name to every `FTable` of that name."""
    from .routine_run import _split_commas

    out: Dict[str, list] = {}
    for m in _TABLE_RE.finditer(text):
        ty, name = m.group(1), m.group(2)
        members = None
        if ty not in ("Float", "float"):
            if ty not in structs:
                continue
            members = structs[ty]
        i, depth, j = m.end() - 1, 0, -1
        for j in range(i, len(text)):
            if text[j] == "{":
                depth += 1
            elif text[j] == "}":
                depth -= 1
                if depth == 0:
                    break
        if depth != 0:
            continue
        items = [x.strip() for x in _split_commas(re.sub(r"[{}]", " ", text[i:j + 1])) if x.strip()]
        try:
            dims = [_dim(d) for d in re.findall(r"\[([^\]]*)\]", m.group(3))]
        except ValueError:
            continue
        stride = len(members) if members else 1
        rest = 1
        for d in dims[1:]:
            rest = rest * d if d else 0
        if dims and dims[0] is None and rest:
            dims[0] = len(items) // (rest * stride)
        if None in dims or not rest or len(items) != rest * dims[0] * stride:
            continue  # a table the initializer does not fill: its items are not all known
        out.setdefault(name, []).append(FTable(name, items, tuple(dims), members))  # type: ignore[arg-type]
    return out


@lru_cache(maxsize=None)
def _file_tables(char_id: int):
    from . import code_timing as ct

    parts = []
    for p in (REPO_ROOT / "src" / f"s_pl{char_id:02x}.c", REPO_ROOT / "include" / f"pl{char_id:02x}_def.h"):
        try:
            parts.append(ct.strip_comments(p.read_text(encoding="utf-8", errors="replace")))
        except OSError:
            pass
    text = "\n".join(parts)
    structs = float_structs(text)
    return structs, tables_in(text, structs)


_fn_tables: Dict[Tuple[int, str, int], Dict[str, FTable]] = {}


def float_tables(m: "Machine", fn) -> Dict[str, FTable]:
    """The float tables a routine sees: its own static tables first, then the file's (a name the file declares more than
    once, in two routines, is seen only from inside the routine that declares it)."""
    structs, file_tabs = _file_tables(m.data.char_id)
    key = (m.data.char_id, fn.name if fn is not None else "", hash(fn.text) if fn is not None else 0)
    hit = _fn_tables.get(key)
    if hit is None:
        hit = {name: tabs[0] for name, tabs in file_tabs.items() if len(tabs) == 1}
        if fn is not None:
            from . import code_timing as ct

            structs = dict(structs)
            structs.update(float_structs(ct.strip_comments(fn.text)))
            for name, tabs in tables_in(ct.strip_comments(fn.text), structs).items():
                hit[name] = tabs[0]
        _fn_tables[key] = hit
    return hit


# ---------------------------------------------------------------------------
# Which expressions are float ones
# ---------------------------------------------------------------------------


def _float_vars(vars_) -> Set[str]:
    return vars_.get("$float") or set()


def _is_float_value(v) -> bool:
    return isinstance(v, (float, FArr, FPtr, FStruct))


def touches_float(n, vars_, tables=()) -> bool:
    """Whether the parsed expression `n` has a float in it: a float literal, a float member, a float variable, a float
    table of the file or a pointer into one, `DOT_X`, `DOT_Y` or a cast to a float type."""
    if not isinstance(n, tuple) or not n:
        return False
    k = n[0]
    if k == "flt":
        return True
    if k == "mem" and _is_float_name(n[2]):
        return True
    if k == "id" and (n[1] in _float_vars(vars_) or _is_float_value(vars_.get(n[1])) or (n[1] not in vars_ and n[1] in tables)):
        return True
    if k == "call" and n[1][0] == "id" and n[1][1] in DOT:
        return True
    if k == "cast" and any(w in FLOAT_TYPES for w in n[1]):
        return True
    for x in n[1:]:
        if isinstance(x, tuple) and touches_float(x, vars_, tables):
            return True
        if isinstance(x, list) and any(touches_float(y, vars_, tables) for y in x):
            return True
    return False


# ---------------------------------------------------------------------------
# The evaluator (shape 12)
# ---------------------------------------------------------------------------


def _num(v):
    if v is None or isinstance(v, (int, float)):
        return v
    raise _unknown("a float operation on a value that is not a number")


def arith(op: str, a, b):
    """`a op b` with C's types: a double makes it double, else it is made and rounded in float32."""
    a, b = _num(a), _num(b)
    if a is None or b is None:
        return None
    dbl = isinstance(a, Dbl) or isinstance(b, Dbl)
    x = float(a) if dbl or isinstance(a, float) else f32(float(a))
    y = float(b) if dbl or isinstance(b, float) else f32(float(b))
    if op == "+":
        r = x + y
    elif op == "-":
        r = x - y
    elif op == "*":
        r = x * y
    elif op == "/":
        if y == 0.0:
            raise _unknown("a float division by zero")
        r = x / y
    else:
        raise _unknown(f"a float operation the run does not read ({op})")
    return Dbl(r) if dbl else f32(r)


def compare(op: str, a, b):
    a, b = _num(a), _num(b)
    if a is None or b is None:
        return None
    if isinstance(a, float) != isinstance(b, float):  # the integer side is converted to the float's type
        if not isinstance(a, float):
            a = float(a) if isinstance(b, Dbl) else f32(float(a))
        else:
            b = float(b) if isinstance(a, Dbl) else f32(float(b))
    return int({"==": a == b, "!=": a != b, "<": a < b, ">": a > b, "<=": a <= b, ">=": a >= b}[op])


def to_int(v):
    """A float stored in an integer: C truncates toward zero."""
    if isinstance(v, float):
        if not -2147483648.0 <= v < 2147483648.0:
            raise _unknown("a float out of an integer's range")
        return int(v)
    return v


def _pure(n) -> bool:
    """Whether the expression tree `n` has no call, assignment or increment (it can be skipped without a side effect)."""
    if isinstance(n, list):
        return all(_pure(c) for c in n)
    if not isinstance(n, tuple):
        return True
    if n and n[0] == "call" and n[1] in (("id", "DOT_X"), ("id", "DOT_Y")):  # the scale macros, `include/player.h:53-54`
        return all(_pure(c) for c in n[2])
    if n and n[0] in ("call", "assign", "pre", "post"):
        return False
    return all(_pure(c) for c in n[1:])


class FloatEval:
    """Evaluates one expression that has a float in it; the parts without one go to the core's integer evaluator."""

    def __init__(self, m: "Machine", vars_, fn):
        self.m = m
        self.vars_ = vars_
        self.fn = fn
        self.tables = float_tables(m, fn)

    def floaty(self, n) -> bool:
        return touches_float(n, self.vars_, self.tables)

    def ev(self, n):
        from .routine_run import Work

        m, vars_, fn = self.m, self.vars_, self.fn
        if not self.floaty(n):
            return m.ev(n, vars_, fn)
        k = n[0]
        if k == "flt":
            return literal(n[1])
        if k == "id":
            if n[1] not in vars_:
                t = self.tables[n[1]]
                return FArr(t, 0, t.dims)
            v = vars_.get(n[1])
            if n[1] in _float_vars(vars_) and isinstance(v, int):
                return f32(float(v))
            return v
        if k == "mem":
            obj = self.ev(n[1])
            if isinstance(obj, Work):
                if n[2] in VEC3_MEMBERS:
                    # a whole VEC3 copied out (`ofs = pl_w->pos ;`, `src/s_pl02.c:1671`) is a value the run does not
                    # hold: it is unknown, and only a branch on it gives None
                    return None
                return fget(m, obj, n[2]) if _is_float_name(n[2]) else m.read(obj, n[2])
            if isinstance(obj, FPtr) and obj.tab.members:  # p->member
                obj = FStruct(obj.tab, obj.off)
            if isinstance(obj, FStruct):
                return obj.member(m, n[2])
            from .routine_run import Scratch, ScrWork

            if isinstance(obj, ScrWork):
                return f32(900.0 + 98.4 + 240.0) if n[2] == "stage_top" else None  # `src/scr.c:364`
            if isinstance(obj, Scratch):
                return None
            raise _unknown(f"a float member of a pointer the run does not hold: {n[2]}")
        if k == "idx":
            arr = self._local_array(n)
            if arr is not None:
                return arr[0].get(arr[1])
            base = self.ev(n[1])
            i = self.ev(n[2])
            return self.index(base, i)
        if k == "deref":
            v = self.ev(n[1])
            if isinstance(v, FArr):
                v = v.decay()
            if isinstance(v, FPtr):
                return element(m, v.tab, v.off)
            raise _unknown("a float dereference the run does not read")
        if k == "addr":
            inner = n[1]
            if inner[0] == "idx":
                base = self.ev(inner[1])
                i = self.ev(inner[2])
                if isinstance(base, FArr) and len(base.dims) == 1 or isinstance(base, FPtr):
                    p = base.decay() if isinstance(base, FArr) else base
                    return p.moved(self._int(i))
            raise _unknown("the address of a float the run does not follow")
        if k == "call":
            return self.call(n)
        if k == "un":
            v = self.ev(n[2])
            if v is None:
                return None
            if n[1] == "!":
                return int(v == 0)
            if n[1] == "+":
                return v
            if n[1] == "-":
                if isinstance(v, Dbl):
                    return Dbl(-v)
                if isinstance(v, float):
                    return -v
                if isinstance(v, int):
                    return m._bin(("bin", "-", ("num", 0), ("num", v)), {}, None)
            raise _unknown(f"a float operation the run does not read ({n[1]})")
        if k == "bin":
            return self.bin(n)
        if k == "tern":
            c = self.ev(n[1])
            if c is None and _pure(n[2]) and _pure(n[3]):
                # a float picked on a value the run does not hold (`pl_w->spd.x = pl_w->pl_dir ? spd : -spd`,
                # `src/s_pl0d.c:1163`) is unknown; only a branch on it gives None
                return None
            return self.ev(n[2] if m.truth(c, "a ?: condition") else n[3])
        if k == "cast":
            v = self.ev(n[2])
            if v is None:
                return None
            if "*" in n[1]:
                raise _unknown("a float cast to a pointer")
            if not isinstance(v, (int, float)):
                raise _unknown("a cast of a value that is not a number")
            if "double" in n[1]:
                return Dbl(float(v))
            if any(w in ("Float", "float") for w in n[1]):
                return f32(float(v))
            return m._cast(n[1], to_int(v))
        if k == "comma":
            v = None
            for item in n[1]:
                v = self.ev(item)
            return v
        if k == "assign":
            return self.assign(n)
        if k in ("pre", "post"):
            old = self.ev(n[2])
            if isinstance(old, FPtr):
                new = old.moved(1 if n[1] == "++" else -1)
            else:
                new = None if old is None else arith("+" if n[1] == "++" else "-", old, 1)
            self.store(n[2], new)
            return new if k == "pre" else old
        raise _unknown(f"a float expression the run does not read ({k})")

    def _local_array(self, n):
        """`spd[i]` of a routine's own `Float spd[2]`: its items by index (a dict in the variable), and the index."""
        if n[1][0] != "id" or n[1][1] not in _float_vars(self.vars_):
            return None
        name = n[1][1]
        cur = self.vars_.get(name)
        if cur is None:
            cur = self.vars_[name] = {}
        if not isinstance(cur, dict):
            raise _unknown(f"an index into the float variable {name}")
        return cur, self._int(self.ev(n[2]))

    @staticmethod
    def _int(i) -> int:
        if not isinstance(i, int):
            raise _unknown("a float table index the run does not hold")
        return i

    def index(self, base, i):
        i = self._int(i)
        if isinstance(base, FArr):
            if not 0 <= i < base.dims[0]:
                raise _unknown(f"an index past the end of the float table {base.tab.name}")
            inner = 1
            for d in base.dims[1:]:
                inner *= d
            off = base.off + i * inner * base.tab.stride
            if len(base.dims) > 1:
                return FArr(base.tab, off, base.dims[1:])
            return element(self.m, base.tab, off)
        if isinstance(base, FPtr):
            p = base.moved(i)
            return element(self.m, p.tab, p.off)
        raise _unknown("a float index into something that is not a table")

    def bin(self, n):
        m = self.m
        op = n[1]
        if op in ("&&", "||"):
            a = m.truth(self.ev(n[2]), "left of " + op)
            if op == "&&":
                return int(m.truth(self.ev(n[3]), "right of &&")) if a else 0
            return 1 if a else int(m.truth(self.ev(n[3]), "right of ||"))
        if op == "+" and (self._product(n[2]) or self._product(n[3])) and self._fused():
            raise _unknown(f"a float sum with a product in {self.fn.name}, a routine with an FMAC site (ports/port/data/fmac_dc.tsv)")
        a = self.ev(n[2])
        b = self.ev(n[3])
        if isinstance(a, FArr):
            a = a.decay()
        if isinstance(a, FPtr) and op in ("+", "-") and isinstance(b, int):
            return a.moved(b if op == "+" else -b)
        if not isinstance(a, float) and not isinstance(b, float):
            if a is None or b is None:
                return None
            if not isinstance(a, int) or not isinstance(b, int):
                raise _unknown(f"a float operation the run does not read ({op})")
            return m._bin(("bin", op, ("num", a), ("num", b)), {}, None)
        if op in ("==", "!=", "<", ">", "<=", ">="):
            return compare(op, a, b)
        if op in ("+", "-", "*", "/"):
            return arith(op, a, b)
        raise _unknown(f"a float operation the run does not read ({op})")

    def _product(self, n) -> bool:
        return isinstance(n, tuple) and n[0] == "bin" and n[1] == "*" and self.floaty(n)

    def _fused(self) -> bool:
        if self.fn is None:
            return False
        names = fmac_routines(f"s_pl{self.m.data.char_id:02x}")
        return "*" in names or self.fn.name in names

    def call(self, n):
        m = self.m
        callee, argn = n[1], n[2]
        if callee[0] != "id":
            raise _unknown("a call through a pointer with a float argument")
        name = callee[1]
        if name in DOT:
            if len(argn) != 1:
                raise _unknown(f"{name} with {len(argn)} arguments")
            return arith("*", self.ev(argn[0]), literal(DOT[name]))
        if name in m.hooks.inert and name not in m.hooks.calls:
            for a in argn:
                m._skippable(a)
            return None
        if name in m.hooks.calls or name in m.funcs:
            args = [self.ev(a) for a in argn]
            args = [a.decay() if isinstance(a, FArr) else a for a in args]
            if any(isinstance(a, Dbl) for a in args):
                raise _unknown(f"a double passed to {name}")
            return m.call_named(name, args)
        raise _unknown(f"a call the run does not model, with a float argument: {name}")

    def assign(self, n):
        op, lhs, rhs = n[1], n[2], n[3]
        v = self.ev(rhs)
        delta = v
        if op != "=":
            if op == "+=" and self._product(rhs) and self._fused():
                raise _unknown(f"a float sum with a product in {self.fn.name}, a routine with an FMAC site (ports/port/data/fmac_dc.tsv)")
            old = self.ev(lhs)
            if isinstance(old, FPtr) and op in ("+=", "-=") and isinstance(v, int):
                v = old.moved(v if op == "+=" else -v)
            elif isinstance(old, float) or isinstance(v, float):
                v = arith(op[:-1], old, v)
            elif old is None or v is None:
                v = None
            elif isinstance(old, int) and isinstance(v, int):
                v = self.m._compound(op[:-1], old, v)
            else:
                raise _unknown(f"a float operation the run does not read ({op})")
        _note_move(self.m, self.vars_, self.fn, op, lhs, rhs, delta)
        return self.store(lhs, v)

    def store(self, lhs, v):
        from .routine_run import Work

        m, vars_ = self.m, self.vars_
        if isinstance(v, FArr):
            v = v.decay()
        if lhs[0] == "id":
            name = lhs[1]
            old = vars_.get(name)
            if isinstance(v, (FPtr, FStruct)):
                pass
            elif name in _float_vars(vars_) or isinstance(old, float):
                v = None if v is None else f32(float(_num(v)))  # type: ignore[arg-type]
            else:
                v = to_int(v)
            vars_[name] = v
            return v
        if isinstance(v, (FPtr, FStruct)):
            raise _unknown("a pointer into a float table stored in a field")
        if lhs[0] == "mem":
            obj = m.ev(lhs[1], vars_, self.fn)
            name = lhs[2]
            if obj is None and lhs[1][0] == "id" and lhs[1][1] in vars_:
                # a part of a local point the run does not hold (`ofs.x = DOT_X( 2.0f ) ;` after `ofs = pl_w->pos ;`,
                # `src/s_pl02.c:1671-1672`): the point stays unknown, and only a branch on it gives None
                return v
            if isinstance(obj, Work) and _is_float_name(name):
                if name in VEC3_MEMBERS:
                    for c in "xyz":  # a whole point stored: its parts are not followed
                        fset(m, obj, f"{name}.{c}", None)
                    return None
                fset(m, obj, name, _num(v))
                return fget(m, obj, name)
            m.write(obj, name, to_int(v))
            return to_int(v)
        if lhs[0] == "idx":
            arr = self._local_array(lhs)
            if arr is not None:
                arr[0][arr[1]] = None if v is None else f32(float(_num(v)))  # type: ignore[arg-type]
                return arr[0][arr[1]]
            obj, name = m._key(lhs, vars_, self.fn)
            m.write(obj, name, to_int(v))
            return to_int(v)
        raise _unknown("a float stored where the run does not read")


def _reads_field(node) -> bool:
    """The expression tree reads a member of a work (`pl_w->spd.x`), not only literals."""
    if not isinstance(node, tuple) or not node:
        return False
    if node[0] in ("mem", "id"):
        return True
    return any(_reads_field(c) for c in node[1:])


def _note_move(m: "Machine", vars_, fn, op: str, lhs, rhs, delta) -> None:
    """Record a write to the fighter's position in `m.moved` as (tick, kind), for the advantage (task 4.6, `rearm.run_moves`):
    "speed" adds a value read from a field (`pos.x += pl_w->spd.x`), "speed0" the same with the value known to be 0, "const"
    adds a literal (`pos.y += -0.13392857f`, `src/s_pl00.c:1742`), "set" stores a position."""
    if lhs[0] != "mem" or lhs[1][0] != "id" or not (lhs[2] == "pos" or str(lhs[2]).startswith("pos.")):
        return
    if vars_.get(lhs[1][1]) is not m.fighter:
        return
    if op == "=":
        kind = "set"
    elif not _reads_field(rhs):
        kind = "const"
    elif isinstance(delta, float) and delta == 0.0 or delta == 0:
        kind = "speed0"
    else:
        kind = "speed"
    m.__dict__.setdefault("moved", []).append((m.tick, kind))


def _result(m: "Machine") -> Dict[str, object]:
    """The fighter's position writes (`_note_move`); a position the character's main routine writes is not followed (the core
    runs that routine without floats), so it is recorded as (0, "main")."""
    moved = list(m.__dict__.get("moved", ()))
    if any(k == "pos" or str(k).startswith("pos.") for k in getattr(m, "main_writes", ())):
        moved.insert(0, (0, "main"))
    return {"moved": tuple(moved)}


_STRUCT_DECL_RE = re.compile(r"^\s*(?:const\s+)?([A-Z_][A-Z0-9_]*)\s+(\*?\s*\w+(?:\s*,\s*\*?\s*\w+)*)\s*(?:=(.*))?$", re.S)


def float_expr(m: "Machine", text: str, vars_, fn) -> Optional[Tuple[object]]:
    """`Hooks.expr`: the value of `text` when it has a float in it, as a 1-tuple; None (decline) otherwise. A declaration
    of a pointer to a float struct of the file (`JUMP_SPD *spd ;`) is read here too. In the character's main routine
    (`Machine.join_unknown`) it declines: the core runs that routine without floats, and `_not_known` makes the floats it
    writes not known."""
    from .routine_run import Unknown, parse_expr

    if m.join_unknown:
        return None
    dm = _STRUCT_DECL_RE.match(text)
    if dm and dm.group(1) in _file_tables(m.data.char_id)[0]:
        names = [x.strip().lstrip("*").strip() for x in dm.group(2).split(",")]
        if any("*" not in x for x in dm.group(2).split(",")):
            raise Unknown(f"a float struct held by value: {text.strip()[:50]}")
        for x in names:
            vars_[x] = None
        if dm.group(3) is not None:
            if len(names) != 1:
                raise Unknown(f"a declaration the run does not read: {text.strip()[:50]}")
            FloatEval(m, vars_, fn).store(("id", names[0]), FloatEval(m, vars_, fn).ev(parse_expr(dm.group(3))))
        return (None,)
    tree = parse_expr(text)
    ev = FloatEval(m, vars_, fn)
    if not ev.floaty(tree):
        return None
    return (ev.ev(tree),)


# ---------------------------------------------------------------------------
# The engine calls (shape 10)
# ---------------------------------------------------------------------------


def _ground(m: "Machine", w: "Work") -> float:
    g = fget(m, w, "ground_y")
    if g is None:
        raise _unknown("a landing test on a ground_y the run does not hold")
    return g


def _land(m: "Machine", w: "Work") -> None:
    """The writes of a landing that `pl_land_ck`, `pl_land_y_ck` and `pl_land_ck3` share (`src/pl_act.c:1059-1063`)."""
    fset(m, w, "pos.y", _ground(m, w))
    for k in ("sjump_flag", "hop_stop_cnt", "air_guard_cnt"):
        w.fields[k] = 0


def is_special(m: "Machine") -> bool:
    """Whether the move's dispatcher is in the character's table of specials (`plXX_sp_atck`, `src/s_pl00.c:994-1010`):
    `act_special` calls it through `pl_tbl[TBL_SP_ATCK]` (`src/pl_main.c:1168-1172`), the act of state N_SPECIAL
    (`act_jmp[21]`, `src/pl_main.c:327-334`)."""
    from . import code_timing as ct

    fn = m.funcs.get(f"pl{m.data.char_id:02x}_sp_atck")
    entry = getattr(m, "entry", "")
    if fn is None or not entry:
        return False
    return any(entry in names for names in ct._local_tables(fn).values())


def _c_rate_clr_x(m: "Machine", w: "Work", a: Sequence[object]):
    """`RATE_CLR_X( pl )` (`include/pl_def.h:29`): `spd.x` and `acc.x` become 0."""
    fset(m, w, "spd.x", 0.0)
    fset(m, w, "acc.x", 0.0)
    return None


def _c_land_ck(m: "Machine", w: "Work", a: Sequence[object]):
    """`pl_land_ck` (`src/pl_act.c:1043-1065`). A normal attack (`act_st` N_NML_ATCK) that has not hit lands 20 dots early
    when the opponent is not guarding: that reads `hit_flag` and the opponent's `guard_cnt`, which the run does not hold."""
    act = w.fields.get("act_st")
    if act is None and "act_st" not in w.fields and is_special(m):
        act = N_SPECIAL  # the move has not set its state: it is the one `act_special` runs in
    if act is None:
        raise _unknown("pl_land_ck reads act_st, which the run does not hold")
    if act == N_NML_ATCK:
        raise _unknown("pl_land_ck of a normal attack reads hit_flag and the opponent's guard_cnt")
    y = fget(m, w, "pos.y")
    if y is None:
        raise _unknown("a landing test on a height the run does not hold (pl_land_ck)")
    if compare(">", y, _ground(m, w)):
        w.fields["pl_stance"] = STANCE_AIR
        return 0
    fset(m, w, "pos.y", _ground(m, w))
    fly = w.fields.get("fly_flag", 0)
    if fly is None:
        raise _unknown("pl_land_ck reads fly_flag, which the run does not hold")
    if fly:
        return 0
    _land(m, w)
    w.fields["pl_stance"] = STANCE_STAND
    return 1


def _c_land_y_ck(m: "Machine", w: "Work", a: Sequence[object]):
    """`pl_land_y_ck( pl_w, y )` (`src/pl_act.c:1070-1082`)."""
    y = a[1] if len(a) > 1 else None
    if y is None or not isinstance(y, (int, float)):
        raise _unknown("a landing test on a height the run does not hold (pl_land_y_ck)")
    if compare(">", f32(float(y)), _ground(m, w)):
        w.fields["pl_stance"] = STANCE_AIR
        return 0
    _land(m, w)
    w.fields["pl_stance"] = STANCE_STAND
    return 1


def _c_land_ck3(m: "Machine", w: "Work", a: Sequence[object]):
    """`pl_land_ck3` (`src/pl_act.c:1087-1095`): `pl_stance` is left as it is."""
    y = fget(m, w, "pos.y")
    if y is None:
        raise _unknown("a landing test on a height the run does not hold (pl_land_ck3)")
    if compare(">", y, _ground(m, w)):
        return 0
    _land(m, w)
    return 1


def _c_land_set(m: "Machine", w: "Work", a: Sequence[object]):
    """`pl_land_set` (`src/pl_act.c:1100-1120`) hands the fighter to the engine's landing state: `act_st_set( N_LAND )`,
    `routine_2 = 2`, and the landing animation `Char_Jump` 3 to 5 by `jump_dir`. The next ticks run `act_land`, not the
    move's routine, and the run does not play that state."""
    raise _unknown("pl_land_set hands the fighter to the engine's landing state (N_LAND), which the run does not play")


def _c_brake_stop(m: "Machine", w: "Work", a: Sequence[object]):
    """`pl_brake_stop` (`src/pl_act.c:1020-1024`): once the brake has turned the slide round, speed and brake are 0. It
    writes floats only: where the run does not hold `acc.x` or `spd.x`, both become unknown, and only a branch on them gives
    None."""
    ax, sx = fget(m, w, "acc.x"), fget(m, w, "spd.x")
    if ax is not None and ax == 0.0:
        return None
    if ax is None or sx is None:
        fset(m, w, "spd.x", None)
        fset(m, w, "acc.x", None)
        return None
    if compare(">", arith("*", ax, sx), 0.0):
        fset(m, w, "spd.x", 0.0)
        fset(m, w, "acc.x", 0.0)
    return None


def _c_brake_set(m: "Machine", w: "Work", a: Sequence[object]):
    """`pl_brake_set` (`src/pl_act.c:987-1017`) writes floats only. The fall is cancelled (`spd.y`, `acc.y` 0, `:1002-1003`).
    A fighter that is not sliding (`spd.x` 0) keeps its `spd.x` and `acc.x` (`:991`, `:1006`). With a slide, or a `spd.x` the
    run does not hold, the new `spd.x` and `acc.x` come from the walk and brake tables by `pl_type` (`:992-1013`), which the
    run does not read: both become unknown, and only a branch on them gives None."""
    sx = fget(m, w, "spd.x")
    if sx is None or sx != 0.0:
        fset(m, w, "spd.x", None)
        fset(m, w, "acc.x", None)
    fset(m, w, "spd.y", 0.0)
    fset(m, w, "acc.y", 0.0)
    return None


def _after_fighter(m: "Machine", tick: int) -> None:
    """After the move's routine, `pl_move_fight` runs `pl_wall_ck` (`src/pl_main.c:293-298`): it moves a flying fighter's
    height (`fly_flag`, `src/pl_sub.c:1082-1092`) and keeps `pos.x` on the screen (`:1093-1103`). The run holds no `pos.x`;
    a flying fighter's height is not known from then on."""
    w = m.fighter
    if w.fields.get("fly_flag", 0) != 0:
        fset(m, w, "pos.y", None)
        m.__dict__.setdefault("moved", []).append((tick, "set"))


INERT: Dict[str, str] = {
    "pl_land_ef_set": "copies the position into a local point and makes the landing dust and its sound; writes nothing of the fighter; src/pl_sub.c:1633-1641, src/ef_dust.c:92-98",
    "pl_smoke_set": "reads the frame counter, spd.x and the height, and makes slide dust in W_EF (slide_dust_set); writes nothing of the fighter; src/pl_sub.c:1648-1654, src/ef_dust.c:148-165",
    "pl_smoke_set2": "reads the frame counter and makes slide dust in W_EF; writes nothing of the fighter; src/pl_sub.c:1659-1663, src/ef_dust.c:148-165",
}


def install(h: "Hooks") -> None:
    """Add the float32 evaluator, the landing calls, the brake calls (no longer inert: their writes are floats this stage
    holds) and the inert entries to `h`."""
    h.expr.append(float_expr)
    h.float_fields |= set(float_members())
    h.calls["pl_land_ck"] = _c_land_ck
    h.calls["pl_land_ck3"] = _c_land_ck3
    h.calls["pl_land_y_ck"] = _c_land_y_ck
    h.calls["pl_land_set"] = _c_land_set
    h.calls["pl_brake_set"] = _c_brake_set
    h.calls["pl_brake_stop"] = _c_brake_stop
    h.calls["RATE_CLR_X"] = _c_rate_clr_x
    for name in ("pl_brake_set", "pl_brake_stop"):
        h.inert.pop(name, None)
    h.inert.update(INERT)
    h.after_fighter.append(_after_fighter)
    h.result.append(_result)
