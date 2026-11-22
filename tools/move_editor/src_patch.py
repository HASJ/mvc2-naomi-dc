"""Writers that change one gameplay constant in the game's C source.

Each writer reads the file as bytes, replaces only the characters of the value (the surrounding text, spacing,
comments and line endings stay as they were), and returns the list of files it wrote: `[path]`, or `[]` when the
value already was the one asked for (nothing is written then). A value that cannot be changed on its own (two
slots share one assignment, the source has no such number) raises `SrcPatchError` and writes nothing.

What the readers in `frame_data` find, these write back:

- `set_assist` / `set_unison`: the move (`pl_sp_type`) and strength (`atck_level`) of one `pl_personal` slot in
  `plXX_sp_assist` / `plXX_sp_unison` (`src/s_plXX.c`). The same slot of the twin routines (`plXX_sp_zero`, the
  variable counter, and `plXX_sp_gattai`, the joiner's team-hyper move) changes in the same write (`twin=True`, the
  default) when the twin is a copy of the main routine; otherwise the writer refuses.
- `set_counter`: the same for the variable counter's own move (`plXX_sp_zero`) alone.
- `set_entry_offset`: `change_in_ofs_tbl[char][slot]` (`src/chrdef.c`).
- `set_assist_type`: `sel_glow_step_tbl[char][slot]` (`src/sel_light.c`).
- `set_timer_frames`: the length of a `Timer_Gauge_Set` timer (`TimerDuration` from `extract_timer_durations`).

The readers cache a few tables of `src/`; every writer drops that cache after it writes.
"""

from __future__ import annotations

import re
from pathlib import Path
from typing import List, Optional, Tuple, Union

from . import frame_data as fd

SLOT_NAMES = fd.ASSIST_NAMES  # alpha, beta, gamma

_NUM_RE = re.compile(r"-?\d+")


class SrcPatchError(ValueError):
    """The change cannot be made to the source as it stands; nothing was written."""


# ---------------------------------------------------------------------------
# Reading and writing
# ---------------------------------------------------------------------------


def _read(path: Path) -> str:
    """The file's text with its line endings untouched (the parsers read with newline translation, we do not)."""
    try:
        return path.read_bytes().decode("latin-1")
    except OSError as exc:
        raise SrcPatchError(f"cannot read {path}: {exc}") from exc


def _write(path: Path, old: str, new: str) -> List[Path]:
    if new == old:
        return []
    path.write_bytes(new.encode("latin-1"))
    fd.clear_source_caches()
    return [path]


def _slot(slot: Union[str, int]) -> int:
    if isinstance(slot, str):
        if slot not in SLOT_NAMES:
            raise SrcPatchError(f"unknown assist slot {slot!r} (expected one of {', '.join(SLOT_NAMES)})")
        return SLOT_NAMES.index(slot)
    if not 0 <= int(slot) < len(SLOT_NAMES):
        raise SrcPatchError(f"assist slot {slot} is not 0, 1 or 2")
    return int(slot)


def _check_char(char_id: int) -> None:
    if not 0 <= int(char_id) <= 0x3A:
        raise SrcPatchError(f"character id {char_id} is outside 0x00-0x3a")


def _apply(text: str, edits: List[Tuple[int, int, str]]) -> str:
    """Replace the (start, end, new) ranges of `text`, last first so the offsets stay valid."""
    for start, end, new in sorted(edits, reverse=True):
        text = text[:start] + new + text[end:]
    return text


# ---------------------------------------------------------------------------
# Assist and team-hyper moves: plXX_sp_assist / plXX_sp_unison
# ---------------------------------------------------------------------------


def _macro_defined(root: Path, char_id: int, macro: str) -> bool:
    """True when `macro` is a move of this character (a `#define` in include/plXX_def.h). A character without that
    header is not checked."""
    header = root / "include" / f"pl{char_id:02x}_def.h"
    if not header.exists():
        return True
    return re.search(r"^[ \t]*#[ \t]*define[ \t]+%s\b" % re.escape(macro), _read(header), re.M) is not None


def _set_personal(
    root: Path,
    char_id: int,
    slot: Union[str, int],
    routine: str,
    macro: Optional[str],
    level: Optional[int],
    entry: Optional[int],
    twin_routine: Optional[str] = None,
) -> List[Path]:
    root = Path(root)
    _check_char(char_id)
    idx = _slot(slot)
    if macro is not None and not re.fullmatch(r"pl%02x_sp_\w+" % char_id, macro):
        raise SrcPatchError(f"{macro!r} is not a pl{char_id:02x}_sp_* move")
    if macro is not None and not _macro_defined(root, char_id, macro):
        raise SrcPatchError(f"{macro} is not defined in include/pl{char_id:02x}_def.h")
    if level is not None and not 0 <= int(level) <= 255:
        raise SrcPatchError(f"atck_level {level} does not fit a Uint8")
    path = root / "src" / f"s_pl{char_id:02x}.c"
    text = _read(path)
    func = f"pl{char_id:02x}_sp_{routine}"
    span = fd._c_function_span(text, func)
    if span is None:
        raise SrcPatchError(f"{path.name} has no {func}")
    sites = fd._personal_sites(text[span[0] : span[1]], char_id)
    key = idx if entry is None else int(entry)
    if entry is None and idx == 2 and max(sites, default=0) > 2:
        raise SrcPatchError(
            f"{func}: slot 2 picks one of {max(sites) - 1} moves (entries 2..{max(sites)}); name one with entry="
        )
    site = sites.get(key)
    if site is None:
        raise SrcPatchError(f"{func} names no move for slot {key}")
    edits: List[Tuple[int, int, str]] = []
    if macro is not None and macro != site.macro:
        shared = sorted(n for n, s in sites.items() if n != key and s.macro_span == site.macro_span)
        if shared:
            raise SrcPatchError(f"{func}: slots {[key] + shared} share one `pl_sp_type =`; one slot cannot change alone")
        edits.append((span[0] + site.macro_span[0], span[0] + site.macro_span[1], macro))
    if level is not None and int(level) != site.level:
        if site.level_span is None:
            raise SrcPatchError(f"{func}: slot {key} has no `atck_level` number to change")
        shared = sorted(n for n, s in sites.items() if n != key and s.level_span == site.level_span)
        if shared:
            raise SrcPatchError(f"{func}: slots {[key] + shared} share one `atck_level`; one slot cannot change alone")
        edits.append((span[0] + site.level_span[0], span[0] + site.level_span[1], str(int(level))))
    if twin_routine and edits:
        edits += _twin_edits(text, char_id, key, routine, twin_routine, site, macro, level, edits)
    return _write(path, text, _apply(text, edits))


def _twin_edits(
    text: str,
    char_id: int,
    key: int,
    routine: str,
    twin_routine: str,
    site: fd.PersonalSite,
    macro: Optional[str],
    level: Optional[int],
    main_edits: List[Tuple[int, int, str]],
) -> List[Tuple[int, int, str]]:
    """The edits that give the twin routine's slot the same change as the main routine's slot, or a
    `SrcPatchError` when the twin is not a copy of it: it does not exist, its slot holds another move or strength,
    or it shares an assignment with other slots where the main routine does not."""
    func, tfunc = f"pl{char_id:02x}_sp_{routine}", f"pl{char_id:02x}_sp_{twin_routine}"
    hint = f"; twin=False changes {routine} alone"
    tspan = fd._c_function_span(text, tfunc)
    if tspan is None:
        raise SrcPatchError(f"{tfunc} does not exist{hint}")
    tsites = fd._personal_sites(text[tspan[0] : tspan[1]], char_id)
    tsite = tsites.get(key)
    if tsite is None:
        raise SrcPatchError(f"{tfunc} names no move for slot {key}, {func} does{hint}")
    if (tsite.macro, tsite.level) != (site.macro, site.level):
        raise SrcPatchError(
            f"slot {key}: {func} holds ({site.macro}, {site.level}) but {tfunc} holds ({tsite.macro}, {tsite.level}){hint}"
        )
    out: List[Tuple[int, int, str]] = []
    changes_macro = macro is not None and macro != site.macro
    changes_level = level is not None and int(level) != site.level
    if changes_macro:
        shared = sorted(n for n, s in tsites.items() if n != key and s.macro_span == tsite.macro_span)
        if shared:
            raise SrcPatchError(f"{tfunc}: slots {[key] + shared} share one `pl_sp_type =`, {func} does not{hint}")
        out.append((tspan[0] + tsite.macro_span[0], tspan[0] + tsite.macro_span[1], macro))
    if changes_level:
        if tsite.level_span is None:
            raise SrcPatchError(f"{tfunc}: slot {key} has no `atck_level` number to change{hint}")
        shared = sorted(n for n, s in tsites.items() if n != key and s.level_span == tsite.level_span)
        if shared:
            raise SrcPatchError(f"{tfunc}: slots {[key] + shared} share one `atck_level`, {func} does not{hint}")
        out.append((tspan[0] + tsite.level_span[0], tspan[0] + tsite.level_span[1], str(int(level))))
    return out


def set_assist(
    root: Path,
    char_id: int,
    slot: Union[str, int],
    macro: Optional[str] = None,
    level: Optional[int] = None,
    twin: bool = True,
) -> List[Path]:
    """Sets the move (`macro`, a `plXX_sp_*` name) and the strength (`level`, `atck_level`) the partner does as
    assist `slot` (alpha, beta or gamma; or 0..2) in `plXX_sp_assist`. `None` leaves that value as it is.

    The same slot's move as a variable counter is a second routine, `plXX_sp_zero` (`pl_main.c`
    act_change_zero_move). With `twin=True` (the default) it gets the same change in the same write, so the
    counter keeps pointing at the assist's move. That needs `plXX_sp_zero` to be a copy of the assist for this
    slot: if it does not exist, holds another move or strength, or shares an assignment with other slots where
    `plXX_sp_assist` does not, nothing is written and `SrcPatchError` is raised. (When nothing would change, the
    twin is not looked at.) `twin=False` changes `plXX_sp_assist` alone. Returns the files written."""
    return _set_personal(root, char_id, slot, "assist", macro, level, None, "zero" if twin else None)


def set_unison(
    root: Path,
    char_id: int,
    slot: Union[str, int],
    macro: Optional[str] = None,
    level: Optional[int] = None,
    entry: Optional[int] = None,
    twin: bool = True,
) -> List[Path]:
    """Same as `set_assist` for the hyper the partner does in a team hyper combo (`plXX_sp_unison`). Its twin is
    `plXX_sp_gattai`, the hyper of a partner who joins a team hyper combo (`pl_main.c` act_change_gattai_move):
    with `twin=True` (the default) it gets the same change in the same write, under the same conditions as
    `set_assist`'s. A character whose third slot picks among several hypers by element (Silver Samurai) needs
    `entry`, the index of the one to change (the twin's entry with that index changes too)."""
    return _set_personal(root, char_id, slot, "unison", macro, level, entry, "gattai" if twin else None)


def set_counter(
    root: Path, char_id: int, slot: Union[str, int], macro: Optional[str] = None, level: Optional[int] = None
) -> List[Path]:
    """Sets the move and strength of slot `slot` in `plXX_sp_zero` alone: what the partner does as the variable
    counter (`pl_main.c` act_change_zero_move). For 25 characters this is not the assist's move, and this is the
    way to edit it. `set_assist` changes both routines when they agree; this changes only the counter, whatever
    the assist holds. Same refusals as `set_assist` for a shared assignment. Returns the files written."""
    return _set_personal(root, char_id, slot, "zero", macro, level, None)


# ---------------------------------------------------------------------------
# Tables of numbers: change_in_ofs_tbl (src/chrdef.c) and sel_glow_step_tbl (src/sel_light.c)
# ---------------------------------------------------------------------------


def _set_table_entry(
    root: Path, filename: str, table_re: str, table_name: str, index: int, value: int, lo: int, hi: int
) -> List[Path]:
    if not lo <= int(value) <= hi:
        raise SrcPatchError(f"{table_name} entry {value} is outside {lo}..{hi}")
    path = Path(root) / "src" / filename
    text = _read(path)
    m = re.search(table_re, text)
    if not m:
        raise SrcPatchError(f"{filename} has no {table_name}")
    inner = fd._brace_text(text, m.end() - 1)
    nums = list(_NUM_RE.finditer(inner))
    if index >= len(nums):
        raise SrcPatchError(f"{table_name} has {len(nums)} numbers; entry {index} is not there")
    hit = nums[index]
    base = m.end()
    return _write(path, text, _apply(text, [(base + hit.start(), base + hit.end(), str(int(value)))]))


def set_entry_offset(root: Path, char_id: int, slot: Union[str, int], value: int) -> List[Path]:
    """Sets `change_in_ofs_tbl[char_id][slot]` in `src/chrdef.c`: how far in front (+) or behind (-) the partner
    lands when it comes in as that assist (a Sint16)."""
    _check_char(char_id)
    return _set_table_entry(
        root,
        "chrdef.c",
        r"change_in_ofs_tbl\s*\[[^\]]*\]\s*\[\s*3\s*\]\s*=\s*\{",
        "change_in_ofs_tbl",
        char_id * 3 + _slot(slot),
        value,
        -32768,
        32767,
    )


def set_assist_type(root: Path, char_id: int, slot: Union[str, int], value: int) -> List[Path]:
    """Sets `sel_glow_step_tbl[char_id][slot]` in `src/sel_light.c`: the assist type the select screen shows
    (an index of `sel_type_name`)."""
    _check_char(char_id)
    fd.clear_source_caches()
    _, names = fd._assist_types(Path(root))
    hi = len(names) - 1 if names else 127
    return _set_table_entry(
        root,
        "sel_light.c",
        r"sel_glow_step_tbl\s*\[\s*\d+\s*\]\s*\[\s*3\s*\]\s*=\s*\{",
        "sel_glow_step_tbl",
        char_id * 3 + _slot(slot),
        value,
        0,
        hi,
    )


# ---------------------------------------------------------------------------
# Timer lengths: Timer_Gauge_Set
# ---------------------------------------------------------------------------

_TIMER_NUM_RE = re.compile(r"0[xX][0-9a-fA-F]+|\d+")


def set_timer_frames(root: Path, td: fd.TimerDuration, frames: int) -> List[Path]:
    """Sets the length of the timer `td` (from `extract_timer_durations`) to `frames` frames, by rewriting the
    number at `td.value_line` / `td.value_col` in `src/<td.file>`. A hexadecimal number stays hexadecimal. `td.frames`
    is updated. The number must still be there with the old value (else the source changed since it was read:
    read the timers again). Moves that share one timer routine (Enou and its auto version) share the number, so the
    other `TimerDuration` objects of that routine are stale after this call. Rogue's stolen powers (`frames_max`
    set) have no single number and raise `SrcPatchError`."""
    if not td.patchable:
        raise SrcPatchError(f"{td.func} ({td.file}) has no single number to change ({td.label})")
    if not 1 <= int(frames) <= 32767:
        raise SrcPatchError(f"a timer of {frames} frames does not fit a Sint16 (1..32767)")
    path = Path(root) / "src" / td.file
    text = _read(path)
    lines = text.split("\n")  # a "\r" stays at the end of its line
    if not 1 <= td.value_line <= len(lines):
        raise SrcPatchError(f"{td.file} has no line {td.value_line}; read the timers again")
    line = lines[td.value_line - 1]
    m = _TIMER_NUM_RE.match(line, td.value_col)
    if not m or m.end() - m.start() != td.value_len or fd._timer_number(m.group(0)) != td.frames:
        raise SrcPatchError(
            f"{td.file}:{td.value_line} no longer holds {td.frames} at column {td.value_col}; read the timers again"
        )
    old = m.group(0)
    if old.lower().startswith("0x"):
        digits = old[2:]
        new = old[:2] + (("%x" if digits.lower() == digits and any(c.isalpha() for c in digits) else "%X") % int(frames))
    else:
        new = str(int(frames))
    lines[td.value_line - 1] = line[: m.start()] + new + line[m.end() :]
    touched = _write(path, text, "\n".join(lines))
    td.frames = int(frames)
    td.value_len = len(new)
    return touched
