"""Per-move normal-into-normal cancel rules: the editor side of `NML_CANCEL_RULES_BEGIN/END` in `src/pl_com.c`.

A rule says: when `src` (an `atck_no`) of this character hits or is blocked, the player may cancel it into the
normal(s) named by `tgt` (stance, button, strength; `NML_TGT` in pl_com.c) pressed with a stick direction in `dirs`.
A character's source that has any rule is a whitelist (its `chain_tbl` is ignored); a source with no rule keeps its
vanilla chain. The table ships empty, so nothing changes until a rule is saved.

The C row is `{ PL_RYU, 0x12, NML_TGT( NML_CROUCH, NML_P, NML_H ), NML_DIR_ANY },	/* Ryu 6+HP -> 2HP */`.

What the module does:

* `read_rules` / `set_rules` read and rewrite the region. `set_rules` replaces one character's rows and keeps the
  other characters' rows byte for byte; it is a `src_stage` op (`SrcOp("nml", ...)`), which is why Save backs
  `src/pl_com.c` up and Undo / Redo work like the other source edits.
* `normals` lists a character's normals, which are both the candidate sources and the candidate targets. The plain
  eighteen (stand / crouch / jump x L, M, H x punch, kick) use the shared `atck_no` 0x00..0x11, which is also their
  `NML_TGT` value; the command normals (6+HP, j.2HK, ...) come from `frame_data.extract_command_normals`.
* `names_for` / `rules_from_names` turn a rule's `tgt`/`dirs` into the normals it allows and back, for the panel.
* `warnings` reports what a rule set can't do (the game's mapping of the button to a strength).
"""

from __future__ import annotations

import re
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Sequence, Tuple

from . import frame_data as fd
from . import move_catalog as mc
from .constants import CHAR_BY_ID, CHAR_SYM_TO_ID
from .src_patch import SrcPatchError

# ---- the encoding shared with src/pl_com.c -----------------------------------------------------------------------

STANCES = ("stand", "crouch", "jump")  # NML_STAND, NML_CROUCH, NML_AIR (STANCE_*)
STANCE_SYMS = ("NML_STAND", "NML_CROUCH", "NML_AIR")
PK_SYMS = ("NML_P", "NML_K")
LEVEL_SYMS = ("NML_L", "NML_M", "NML_H")
LEVELS = "LMH"

DIR_N, DIR_F, DIR_B, DIR_U, DIR_D = 0x01, 0x02, 0x04, 0x08, 0x10  # a bit per direction class (nml_dir_cls)
DIR_ANY = 0x1F
DIR_SYMS = (("NML_DIR_N", DIR_N), ("NML_DIR_F", DIR_F), ("NML_DIR_B", DIR_B), ("NML_DIR_U", DIR_U), ("NML_DIR_D", DIR_D))
DIR_LETTERS = {DIR_N: "5", DIR_F: "6", DIR_B: "4", DIR_U: "8", DIR_D: "2"}
GROUND_DIRS = DIR_N | DIR_F | DIR_B  # on the ground the game tells only these three apart (crouching is the stance)

_DIR_OF_KEY = {"KEY_FORWARD": DIR_F, "KEY_BACK": DIR_B, "KEY_UP": DIR_U, "KEY_DOWN": DIR_D}
_KEY_ORDER = ("KEY_FORWARD", "KEY_BACK", "KEY_UP", "KEY_DOWN")  # nml_dir_cls takes the first one held

_REGION_RE = re.compile(r"(/\*\s*NML_CANCEL_RULES_BEGIN\s*\*/)(.*?)(/\*\s*NML_CANCEL_RULES_END\s*\*/)", re.S)
_ROW_RE = re.compile(r"^\s*\{\s*(PL_\w+|0x[0-9a-fA-F]+|\d+)\s*,(.*?)\}\s*,?\s*(?:/\*(.*?)\*/)?\s*$")
_TGT_RE = re.compile(r"NML_TGT\s*\(\s*(\w+)\s*,\s*(\w+)\s*,\s*(\w+)\s*\)")
_AT_SIBLING_RE = re.compile(r"^(.*?)_(\d+)$")


def tgt_value(stance: int, pk: int, level: int) -> int:
    """`NML_TGT( stance, pk, level )`: the shared atck_no of the plain normal."""
    return (stance * 2 + pk) * 3 + level


def tgt_parts(tgt: int) -> Tuple[int, int, int]:
    return tgt // 6, (tgt % 6) // 3, tgt % 3


@dataclass(frozen=True)
class NmlRule:
    """One row: `src` may cancel into the normal `tgt` pressed with a stick direction in `dirs`."""

    src: int
    tgt: int
    dirs: int = DIR_ANY
    comment: str = ""


@dataclass(frozen=True)
class Normal:
    """A move a rule can start from or lead to."""

    name: str  # 5HP, 2LK, j.MK, 6+HP, j.8HK
    stance: int  # 0 stand, 1 crouch, 2 jump
    pk: int  # 0 punch, 1 kick
    level: int  # 0 L, 1 M, 2 H
    dirs: int  # the direction classes that give this normal (a plain normal: the ones no command normal takes)
    atck_nos: Tuple[int, ...]  # the records it runs, in order: a source may be any of them (6+HP is 0x12, then 0x13)
    command: bool = False

    @property
    def tgt(self) -> int:
        return tgt_value(self.stance, self.pk, self.level)

    @property
    def button(self) -> str:
        return LEVELS[self.level] + "PK"[self.pk]


# ---- reading and writing the region -------------------------------------------------------------------------------


def _symbol_values(char_id: int) -> Dict[str, int]:
    from .constants import ATCK_NAME_TO_ID

    return dict(ATCK_NAME_TO_ID)


def _eval(tok: str, values: Dict[str, int]) -> int:
    tok = tok.strip()
    if tok in values:
        return values[tok]
    return int(tok, 0)


def _eval_tgt(text: str, values: Dict[str, int]) -> int:
    m = _TGT_RE.search(text)
    if m:
        st, pk, lv = m.groups()
        return tgt_value(STANCE_SYMS.index(st), PK_SYMS.index(pk), LEVEL_SYMS.index(lv))
    return _eval(text, values)


def _eval_dirs(text: str) -> int:
    text = text.strip()
    if text == "NML_DIR_ANY":
        return DIR_ANY
    out = 0
    for part in text.split("|"):
        part = part.strip()
        syms = dict(DIR_SYMS)
        if part == "NML_DIR_ANY":
            out |= DIR_ANY
        elif part in syms:
            out |= syms[part]
        else:
            out |= int(part, 0)
    return out


def _split_args(body: str) -> List[str]:
    """The comma separated fields of a row, not splitting inside the parentheses of NML_TGT( ... )."""
    out: List[str] = []
    depth = 0
    cur = ""
    for ch in body:
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
        if ch == "," and depth == 0:
            out.append(cur)
            cur = ""
        else:
            cur += ch
    out.append(cur)
    return [x.strip() for x in out if x.strip()]


def _parse_row(line: str) -> Optional[Tuple[int, NmlRule]]:
    """(pl_type, rule) of one table row, or None for a blank line, a comment or the 0xff terminator row."""
    m = _ROW_RE.match(line)
    if not m:
        return None
    pl_s, rest, cmt = m.group(1), m.group(2), (m.group(3) or "").strip()
    pl_type = CHAR_SYM_TO_ID.get(pl_s)
    if pl_type is None:
        pl_type = int(pl_s, 0)
    if pl_type == 0xFF:
        return None
    fields = _split_args(rest)
    if len(fields) < 3:
        return None
    values = _symbol_values(pl_type)
    try:
        src = _eval(fields[0], values)
        tgt = _eval_tgt(fields[1], values)
        dirs = _eval_dirs(fields[2])
    except (ValueError, KeyError) as exc:
        raise SrcPatchError(f"cannot read the NML_CANCEL_RULES row {line.strip()!r}: {exc}")
    return pl_type, NmlRule(src, tgt, dirs, cmt)


def _region(text: str):
    m = _REGION_RE.search(text)
    if not m:
        raise SrcPatchError("src/pl_com.c has no NML_CANCEL_RULES_BEGIN / NML_CANCEL_RULES_END region")
    return m


def read_rules(root: Path) -> Dict[int, List[NmlRule]]:
    """{pl_type: [rule, ...]} of every row between the markers in src/pl_com.c (empty when the table ships empty)."""
    p = Path(root) / "src" / "pl_com.c"
    if not p.exists():
        return {}
    m = _region(p.read_text(encoding="utf-8", errors="replace"))
    out: Dict[int, List[NmlRule]] = {}
    for line in m.group(2).splitlines():
        row = _parse_row(line)
        if row:
            out.setdefault(row[0], []).append(row[1])
    return out


def _tgt_sym(tgt: int) -> str:
    st, pk, lv = tgt_parts(tgt)
    return f"NML_TGT( {STANCE_SYMS[st]}, {PK_SYMS[pk]}, {LEVEL_SYMS[lv]} )"


def _dirs_sym(dirs: int) -> str:
    if dirs == DIR_ANY:
        return "NML_DIR_ANY"
    parts = [sym for sym, bit in DIR_SYMS if dirs & bit]
    return " | ".join(parts) if parts else "0"


def format_rule(pl_type: int, rule: NmlRule) -> str:
    char_name, char_sym = CHAR_BY_ID.get(pl_type, (f"pl{pl_type:02x}", str(pl_type)))
    cmt = rule.comment or f"{char_name} 0x{rule.src:02x} -> {_tgt_name(rule.tgt)}"
    return f"\t{{ {char_sym}, 0x{rule.src:02x}, {_tgt_sym(rule.tgt)}, {_dirs_sym(rule.dirs)} }},\t/* {cmt} */"


def _tgt_name(tgt: int) -> str:
    st, pk, lv = tgt_parts(tgt)
    btn = LEVELS[lv] + "PK"[pk]
    return {0: "5", 1: "2", 2: "j."}[st] + btn


def set_rules(root: Path, char_id: int, rules: Sequence[NmlRule]) -> List[Path]:
    """Replace character `char_id`'s rows in the region with `rules`; every other row stays as it is.

    A rule with no direction (`dirs` 0) is dropped. Returns [src/pl_com.c] when the file changed, else []."""
    p = Path(root) / "src" / "pl_com.c"
    if not p.exists():
        raise SrcPatchError("src/pl_com.c not found")
    raw = p.read_bytes().decode("utf-8", errors="replace")
    nl = "\r\n" if "\r\n" in raw else "\n"
    text = raw.replace("\r\n", "\n")
    m = _region(text)
    kept: List[Tuple[int, str]] = []
    for line in m.group(2).split("\n"):
        if not line.strip():
            continue
        row = _parse_row(line)
        if row is None:
            kept.append((-1, line.rstrip()))  # a comment line inside the region: keep it where the rows start
        elif row[0] != char_id:
            kept.append((row[0], line.rstrip()))
    for r in rules:
        if r.dirs:
            kept.append((char_id, format_rule(char_id, r)))
    head = [x for x in kept if x[0] == -1]
    rows = sorted((x for x in kept if x[0] != -1), key=lambda x: x[0])  # stable: a character's rows keep their order
    body = "\n".join(l for _, l in head + rows)
    new_region = m.group(1) + ("\n" + body + "\n\t" if body else "\n\t") + m.group(3)
    new_text = text[: m.start()] + new_region + text[m.end() :]
    if new_text == text:
        return []
    p.write_bytes(new_text.replace("\n", nl).encode("utf-8"))
    return [p]


def apply_change(root: Path, char_id: int, rules: Sequence[NmlRule]) -> List[Path]:
    """What a staged `SrcOp("nml", "rules", rules=...)` runs."""
    return set_rules(root, char_id, rules)


def files_for() -> List[str]:
    return ["src/pl_com.c"]


# ---- the normals of a character -----------------------------------------------------------------------------------


def _plain_name(stance: int, pk: int, level: int) -> str:
    return {0: "5", 1: "2", 2: "j."}[stance] + LEVELS[level] + "PK"[pk]


def _dirs_of_keys(stance: int, keys: Iterable[str]) -> int:
    """The class the game files a command normal under: the first of forward, back, up, down that the move tests
    (nml_dir_cls). On the ground only forward and back are told apart."""
    held = [k for k in _KEY_ORDER if k in keys]
    if stance != 2:
        held = [k for k in held if k in ("KEY_FORWARD", "KEY_BACK")]
    return _DIR_OF_KEY[held[0]] if held else 0


def normals(root: Path, char_id: int) -> List[Normal]:
    """The eighteen plain normals, then the command normals, with the direction classes each one is reached by.

    A plain normal takes every direction class that no command normal of the same stance, button and strength takes
    (Ryu 5HP: neutral and back, because 6+HP takes forward)."""
    root = Path(root)
    cmds = [c for c in fd.extract_command_normals(root, char_id) if c.stance in STANCES]
    taken: Dict[Tuple[int, int, int], int] = {}
    cmd_list: List[Normal] = []
    defs = mc._parse_defs(root, char_id)
    for c in cmds:
        stance = STANCES.index(c.stance)
        d = _dirs_of_keys(stance, c.keys)
        if not d:
            continue
        taken[(stance, c.pk, c.case)] = taken.get((stance, c.pk, c.case), 0) | d
        nos: List[int] = []
        if c.atck_no is not None:
            nos.append(c.atck_no)
            nos.extend(_sibling_hits(defs, c.atck_no))
        cmd_list.append(Normal(c.command, stance, c.pk, c.case, d, tuple(nos), True))
    plain: List[Normal] = []
    for stance in range(3):
        mask = DIR_ANY if stance == 2 else GROUND_DIRS
        for pk in range(2):
            for level in range(3):
                d = mask & ~taken.get((stance, pk, level), 0)
                plain.append(Normal(_plain_name(stance, pk, level), stance, pk, level, d, (tgt_value(stance, pk, level),)))
    return plain + cmd_list


def _sibling_hits(defs, atck_no: int) -> List[int]:
    """The later hits of a multi-hit record: `pl00_at_fwd_hp_1` (0x12) is followed by `pl00_at_fwd_hp_2` (0x13)."""
    sym = defs.at_by_value.get(atck_no, ("", ""))[0]
    m = _AT_SIBLING_RE.match(sym)
    if not m or m.group(2) != "1":
        return []
    out: List[int] = []
    n = 2
    by_sym = {s: v for v, (s, _c) in defs.at_by_value.items()}
    while f"{m.group(1)}_{n}" in by_sym:
        out.append(by_sym[f"{m.group(1)}_{n}"])
        n += 1
    return out


def sources(root: Path, char_id: int) -> List[Normal]:
    """The moves a rule can start from: every normal (the same list as the targets)."""
    return normals(root, char_id)


def source_of(normal: Normal) -> int:
    """The first record of a normal: the one the editor lists a rule under."""
    return normal.atck_nos[0] if normal.atck_nos else normal.tgt


def expand_sources(root: Path, char_id: int, src: int) -> List[int]:
    """Every atck_no a rule from `src` must be written for: a multi-hit move cancels from each of its hits, so
    6+HP's rule is written for 0x12 and 0x13 (the game reads `atck_no` at the moment of the press)."""
    for n in normals(root, char_id):
        if src in n.atck_nos:
            return list(n.atck_nos)
    return [src]


# ---- rules <-> the names the panel shows --------------------------------------------------------------------------


def names_for(root: Path, char_id: int, rule: NmlRule) -> List[str]:
    """The normals a rule allows: every normal of the rule's stance, button and strength whose directions the rule
    covers."""
    out: List[str] = []
    for n in normals(root, char_id):
        if n.tgt == rule.tgt and n.dirs & rule.dirs:
            out.append(n.name)
    return out


def rules_from_names(root: Path, char_id: int, allowed: Dict[int, Sequence[str]]) -> List[NmlRule]:
    """{source: [target names]} -> rows. A source that cancels into 6+HP and 5HP gets two rows for the same
    `tgt` merged into one; a multi-hit source is written once for each of its hits. A name that is not a normal of
    the character raises `SrcPatchError`."""
    by_name = {n.name: n for n in normals(root, char_id)}
    rules: List[NmlRule] = []
    for src in sorted(allowed):
        merged: Dict[int, int] = {}
        for name in allowed[src]:
            n = by_name.get(name)
            if n is None:
                raise SrcPatchError(f"{name} is not a normal of {CHAR_BY_ID.get(char_id, (hex(char_id),))[0]}")
            merged[n.tgt] = merged.get(n.tgt, 0) | n.dirs
        for hit in expand_sources(root, char_id, src):
            for tgt in sorted(merged):
                rules.append(NmlRule(hit, tgt, merged[tgt]))
    return rules


def warnings(root: Path, char_id: int, rules: Sequence[NmlRule]) -> List[str]:
    """What a rule set can't do as written. The game maps the button to the strength like a chain does: a heavy
    button gives H only, a light button gives M when a rule allows M and L otherwise, so a source that allows both
    L and M on the same stance and button can never reach L."""
    out: List[str] = []
    by_src: Dict[int, Dict[Tuple[int, int], set]] = {}
    for r in rules:
        st, pk, lv = tgt_parts(r.tgt)
        by_src.setdefault(r.src, {}).setdefault((st, pk), set()).add(lv)
    for src, groups in sorted(by_src.items()):
        for (st, pk), lvs in sorted(groups.items()):
            if 0 in lvs and 1 in lvs:
                out.append(
                    f"0x{src:02x}: {_plain_name(st, pk, 0)} is unreachable because {_plain_name(st, pk, 1)} is allowed "
                    f"too (the light button gives the medium whenever a rule allows it)"
                )
    return out
