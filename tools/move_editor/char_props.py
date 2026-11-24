"""A character's movement and body properties in the game's C source: read, explain and patch (no Tk).

Every property is one number of a per-character table in `src/chrmove.c` (walking, jumping, super jumping, air
jumping, braking, air dash) or `src/chrdef.c` (weight, body size, gauge rate, armour). `read_character` returns
them as `Prop` objects. Each one carries

- a name in words and its group,
- the raw table, the subscripts of its number, the unit and what the raw value means in dots,
- the file:line where the game reads it (found in the source when you read, so it follows the code), and
- a description of what it changes.

Jumps also get a derived `JumpInfo` (peak height and air time), worked out by stepping position, speed and
acceleration frame by frame the way `pl_jump_move` does, in float32 as the game does.

Besides the tables, `read_character` lists the speeds the game has as constants in a character's code:

- `Constant`: a number in a routine of `src/s_plXX.c` (the ground dash `plXX_dash`, an own air dash `plXX_air_dash`)
  or in `src/pl_fly.c` (Sentinel's flight), patchable when it is one clean literal;
- `ReadOnly`: a speed that is not a clean constant (a speed from the animation, a formula, a speed shared by every
  flier), reported with its file:line so it can be shown but not edited.

`set_property` and `set_constant` write one value into the source; `apply_change` picks between them by id. They
go through the same file helpers as the other writers of `src_patch` (bytes in, only the number replaced, line
endings kept), and `src_stage.SrcOp("prop", id, value=...)` stages them like the timers, so Save backs the files up
and replays them on the real source.
"""

from __future__ import annotations

import re
import struct
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Sequence, Tuple, Union

from .src_patch import SrcPatchError, _apply, _check_char, _read, _write

Number = Union[int, float]

SRC_FILES = ("src/chrmove.c", "src/chrdef.c", "src/pl_fly.c")
READ_SITE_FILES = ("src/pl_sub.c", "src/pl_act.c", "src/pl_com.c", "src/pl_dmg.c", "src/s_pl27.c", "include/pl_def.h")  # only read, for read_at

DOT_X = 1.6666666  # screen units in one dot sideways
DOT_Y = 2.142857  # and up

# ---------------------------------------------------------------------------
# Reading C
# ---------------------------------------------------------------------------

_COMMENT_RE = re.compile(r"/\*.*?\*/|//[^\n]*", re.S)
_NUM_RE = re.compile(r"-?(?:0[xX][0-9a-fA-F]+|\d+)")


def _mask(text: str) -> str:
    """`text` with every comment turned into spaces (newlines kept), so offsets and line numbers stay the same."""
    return _COMMENT_RE.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), text)


def _line_of(text: str, offset: int) -> int:
    return text.count("\n", 0, offset) + 1


def _int(tok: str) -> int:
    return int(tok, 16) if "0x" in tok.lower() else int(tok)


def _f32(x: float) -> float:
    return struct.unpack("f", struct.pack("f", x))[0]


@dataclass
class _Table:
    """The numbers of one C table: (start, end) offsets in the file's text, and the values."""

    name: str
    path: Path
    text: str
    spans: List[Tuple[int, int]]
    values: List[int]


_CACHE: Dict[Tuple[str, int, int], Tuple[str, str]] = {}


def _file(root: Path, rel: str) -> Tuple[str, str]:
    """(text, masked text) of `root/rel`, re-read when the file changed."""
    path = Path(root) / rel
    try:
        st = path.stat()
    except OSError as exc:
        raise SrcPatchError(f"cannot read {path}: {exc}") from exc
    key = (str(path), st.st_mtime_ns, st.st_size)
    hit = _CACHE.get(key)
    if hit is None:
        text = _read(path)
        hit = (text, _mask(text))
        for k in [k for k in _CACHE if k[0] == key[0]]:
            del _CACHE[k]
        _CACHE[key] = hit
    return hit


def _table(root: Path, rel: str, name: str) -> _Table:
    text, masked = _file(root, rel)
    m = re.search(r"\b%s\s*(?:\[[^\]]*\]\s*)+=\s*\{" % re.escape(name), masked)
    if not m:
        raise SrcPatchError(f"{rel} has no table {name}")
    depth, i = 0, m.end() - 1
    while i < len(masked):
        depth += {"{": 1, "}": -1}.get(masked[i], 0)
        i += 1
        if depth == 0:
            break
    base = m.end()
    spans, values = [], []
    for n in _NUM_RE.finditer(masked, base, i - 1):
        spans.append((n.start(), n.end()))
        values.append(_int(n.group(0)))
    return _Table(name, Path(root) / rel, text, spans, values)


def _site(root: Path, rel: str, pattern: str) -> Optional[str]:
    """`rel:line` of the first line of the file that matches `pattern` and is not a declaration."""
    try:
        text, masked = _file(root, rel)
    except SrcPatchError:
        return None
    for m in re.finditer(pattern, masked):
        ls = masked.rfind("\n", 0, m.start()) + 1
        if masked[ls : m.start()].lstrip().startswith("extern"):
            continue
        return f"{rel}:{_line_of(masked, m.start())}"
    return None


# ---------------------------------------------------------------------------
# Properties
# ---------------------------------------------------------------------------


@dataclass
class Prop:
    """One number of a per-character table."""

    id: str
    group: str
    name: str
    table: str
    subscripts: str  # e.g. "[0x05][1]" for Strider's second number of a [59][2] table
    file: str  # repo-relative file the table is in
    index: int  # position among the table's numbers
    value: int
    unit: str
    scale: Optional[float]  # value * scale is the number in `dots_unit`; None when it is not a length
    dots_unit: str
    ctype: str
    lo: int
    hi: int
    read_at: List[str]
    description: str
    used: bool = True  # False: the game never reads this number for this character
    note: str = ""

    @property
    def dots(self) -> Optional[float]:
        return None if self.scale is None else self.value * self.scale

    def describe(self) -> str:
        bits = [f"{self.name} = {self.value} ({self.unit})"]
        if self.scale is not None:
            bits.append(f"= {self.dots:g} {self.dots_unit}")
        bits.append(f"{self.table}{self.subscripts}")
        if self.read_at:
            bits.append("read at " + ", ".join(self.read_at))
        if not self.used:
            bits.append("NOT READ: " + self.note)
        return "; ".join(bits)


@dataclass
class JumpInfo:
    """What one jump row gives: its peak height above the take-off and the frames in the air."""

    kind: str  # "jump", "super jump", "air jump"
    direction: str  # neutral, forward, back (the stick held when the jump starts)
    rise_speed: float  # game units a frame (as HOP_TRACE prints sy)
    gravity: float
    peak: float  # game units above the take-off (as HOP_TRACE prints y)
    peak_dots: float
    peak_frame: int  # the frame the peak is reached on (1 is the first frame of the jump)
    air_frames: int  # frames until it is back at the take-off height (the landing, for a jump from the ground)
    note: str = ""


@dataclass
class Constant:
    """A speed or time written as a literal in a character's routine and clean enough to patch."""

    id: str
    group: str
    name: str
    file: str
    line: int
    function: str
    expr: str  # the statement's right-hand side as written
    value: float
    unit: str
    description: str
    kind: str = "dots"  # "dots" (DOT_X( n )), "raw" (a bare float, shown in dots) or "frames"
    axis: str = "x"
    shared: bool = False  # changes more than this character

    def describe(self) -> str:
        return f"{self.name} = {self.value:g} {self.unit}  [{self.file}:{self.line} {self.function}: {self.expr}]"


@dataclass
class ReadOnly:
    """A speed that is not one clean constant, with where it is."""

    group: str
    name: str
    file: str
    line: int
    function: str
    expr: str
    why: str

    def describe(self) -> str:
        return f"{self.name}: {self.expr}  [{self.file}:{self.line} {self.function}] ({self.why})"


@dataclass
class CharProps:
    char_id: int
    props: List[Prop] = field(default_factory=list)
    jumps: List[JumpInfo] = field(default_factory=list)
    constants: List[Constant] = field(default_factory=list)
    readonly: List[ReadOnly] = field(default_factory=list)
    air_dash_family: str = ""

    def get(self, ident: str) -> Prop:
        for p in self.props:
            if p.id == ident:
                return p
        raise KeyError(ident)

    def constant(self, ident: str) -> Constant:
        for c in self.constants:
            if c.id == ident:
                return c
        raise KeyError(ident)

    def groups(self) -> List[str]:
        seen: List[str] = []
        for p in list(self.props) + list(self.constants):
            if p.group not in seen:
                seen.append(p.group)
        return seen


# -- the families of air dash ------------------------------------------------

AIR_DASH_OWN = (0x03, 0x0C, 0x0E, 0x10, 0x14, 0x27, 0x30)  # their own TBL_AIR_DASH routine
AIR_DASH_FAMILY: Dict[int, str] = {0x0A: "rogue", 0x35: "blackheart"}
AIR_DASH_FAMILY.update({c: "doom" for c in (0x0F, 0x2E, 0x33)})
AIR_DASH_FAMILY.update({c: "storm" for c in (0x25, 0x2A, 0x2C)})


def air_dash_family(char_id: int) -> str:
    """default, rogue, doom, storm, blackheart or own (a routine of the character's own)."""
    if char_id in AIR_DASH_OWN:
        return "own"
    return AIR_DASH_FAMILY.get(char_id, "default")


_FAMILY_TEXT = {
    "default": "the hop back that most characters air dash with (fly_start in pl_fly.c)",
    "rogue": "Rogue's hop back (fly_start2 in pl_fly.c, the default hop with a short lock-out)",
    "doom": "the flight dash of Doom, War Machine and Iron Man (fly_start3 in pl_fly.c)",
    "storm": "the flight dash of Storm, Magneto and Dhalsim (fly_start4 in pl_fly.c)",
    "blackheart": "Blackheart's jump to the side (fly_start5 in pl_fly.c)",
    "own": "a routine of the character's own (TBL_AIR_DASH): this row is not read",
}


@dataclass(frozen=True)
class _Spec:
    prefix: str
    group: str
    table: str
    file: str
    stride: int  # numbers a character has in the table
    ctype: str
    fields: Tuple[Tuple[str, str], ...]  # (id suffix, name) for each number of a row
    unit: str
    scale: Optional[float]
    dots_unit: str
    reads: Tuple[Tuple[str, str], ...]
    desc: str
    rows: int = 59
    lo: Optional[int] = None  # the lowest number the game can use, when that is above the C type's
    hi: Optional[int] = None  # and the highest


_RANGES = {"Sint16": (-32768, 32767), "Uint8": (0, 255), "Sint8": (-128, 127), "Sint32": (-(2**31), 2**31 - 1)}

_X256 = 1.0 / 256.0  # 1/256 dot

# the order of a jump table row: pl_w->jump_dir is -1 (no sideways key), 0 (toward the front) or 1 (away), plus 1
_JUMP_DIRS = (("neutral", "Neutral"), ("fwd", "Forward"), ("back", "Back"))
_JUMP_FIELDS = (
    ("rise", "rise speed", "Sint16", 1 / 256.0, "dots/frame (up)", "1/256 dot per frame"),
    ("grav", "gravity", "Sint16", 1 / 256.0, "dots/frame² (up)", "1/256 dot per frame, each frame"),
    ("dx", "sideways speed", "Sint16", 1 / 256.0, "dots/frame (negative toward the front, positive away from it)", "1/256 dot per frame"),
    ("ddx", "sideways acceleration", "Sint16", 1 / 256.0, "dots/frame²", "1/256 dot per frame, each frame"),
)


def _jump_spec(prefix: str, group: str, table: str, desc: str, reads: Tuple[Tuple[str, str], ...]) -> _Spec:
    fields = []
    for did, dname in _JUMP_DIRS:
        for fid, fname, _t, _s, _du, _u in _JUMP_FIELDS:
            fields.append((f"{did}_{fid}", f"{group}, {dname.lower()}: {fname}"))
    return _Spec(prefix, group, table, "src/chrmove.c", 12, "Sint16", tuple(fields), "1/256 dot per frame (a rate of change per frame for gravity and acceleration)", _X256, "dots per frame", reads, desc)


def _specs() -> List[_Spec]:
    walk_unit = "1/256 dot per frame"
    sp: List[_Spec] = []
    walk_fields = (("fwd", "forward"), ("back", "backward"))
    sp.append(
        _Spec(
            "walk", "Walking", "walk_spd_tbl", "src/chrmove.c", 2, "Sint16",
            tuple((i, f"Walk speed, {n}") for i, n in walk_fields), walk_unit, _X256, "dots per frame",
            (("src/pl_sub.c", r"walk_spd_tbl\[0\]"),),
            "The speed of the walk, set when it starts (pl_walk_spd_set). A character who is sped up (Wolverine, Rogue, "
            "Spiral, Bone Wolverine in their speed-up) walks 1.25 times as fast. Index 0 is walking toward the opponent, 1 away.",
        )
    )
    sp.append(
        _Spec(
            "walk_up", "Walking", "walk_spd_up_tbl", "src/chrmove.c", 2, "Sint16",
            tuple((i, f"Walk speed when sped up, {n}") for i, n in walk_fields), walk_unit, _X256, "dots per frame",
            (("src/pl_act.c", r"walk_spd_up_tbl\[pl_w->pl_type\]"),),
            "Only read by the ground brake (pl_brake_set): a sped-up character moving forward is stopped dead once its speed "
            "is no more than this number. The walk itself does not use it: it is walk_spd_tbl times 1.25.",
        )
    )
    sp.append(
        _Spec(
            "walk_armor", "Walking", "walk_spd_armor_tbl", "src/chrmove.c", 2, "Sint16",
            tuple((i, f"Walk speed with heavy armour, {n}") for i, n in walk_fields), walk_unit, _X256, "dots per frame",
            (("src/pl_sub.c", r"walk_spd_armor_tbl\[0\]"), ("src/pl_act.c", r"walk_spd_armor_tbl\[pl_w->pl_type\]")),
            "The walk while the character has heavy armour (ARMOR_HEAVY, a state some hypers and Juggernaut-style moves "
            "give), instead of walk_spd_tbl.",
        )
    )
    sp.append(
        _jump_spec(
            "jump", "Jump", "jump_spd_tbl",
            "A jump's start (pl_jump_spd_set, pl_sub.c): rise speed and gravity (up), sideways speed and acceleration. Each "
            "character has three rows of four numbers, in the order neutral (no sideways key), toward the front, away from "
            "the front; a negative sideways number is toward the front. The jump rises while the speed stays above 0. Only "
            "the first 708 numbers are read (12 for each character); the table's second half is a ROM copy nothing reads.",
            (("src/pl_sub.c", r"jump_spd_from\(\s*pl_w,\s*jump_spd_tbl"),),
        )
    )
    sp.append(
        _jump_spec(
            "sjump", "Super jump", "sjump_spd_tbl",
            "A super jump's start (pl_jump_spd_set with sjump_flag set): the same twelve numbers as a jump. The rise lasts "
            "until the speed reaches 0, then the character falls at sjump_fall_tbl's rate.",
            (("src/pl_sub.c", r"jump_spd_from\(\s*pl_w,\s*sjump_spd_tbl"),),
        )
    )
    sp.append(
        _jump_spec(
            "airjump", "Air jump", "air_jump_spd_tbl",
            "The start of an air jump (pl_air_jump_spd_set, called by pl_air_jump_ck): twelve numbers laid out like a jump's. "
            "After a super jump the air jump keeps the super jump's gravity of -0.375 dot a frame (pl_air_jump_ck overrides "
            "gravity), so for that case the gravity numbers are not used.",
            (("src/pl_sub.c", r"jump_spd_from\(\s*pl_w,\s*air_jump_spd_tbl"),),
        )
    )
    lim = (("min", "limit toward the front"), ("max", "limit away from the front"))
    for prefix, group, table, label in (
        ("jlim", "Jump", "jump_limit_tbl", "Jump"),
        ("jlim_up", "Jump", "jump_limit_up_tbl", "Jump when sped up"),
        ("sjlim", "Super jump", "sjump_limit_tbl", "Super jump"),
        ("sjlim_up", "Super jump", "sjump_limit_up_tbl", "Super jump when sped up"),
    ):
        sp.append(
            _Spec(
                prefix, group, table, "src/chrmove.c", 2, "Sint16",
                tuple((i, f"{label}: sideways speed {n}") for i, n in lim), walk_unit, _X256, "dots per frame",
                (("src/pl_sub.c", r"tbl = %s\b" % table),),
                "The sideways speed in the air is held between these two numbers (pl_jump_move, run every frame of a jump). The "
                "table's sign is the one jump_spd_tbl uses: the first number is the limit toward the front (negative), the "
                "second the limit away from it (positive).",
            )
        )
    sp.append(
        _Spec(
            "sjfall", "Super jump", "sjump_fall_tbl", "src/chrmove.c", 1, "Sint16",
            (("v", "Super jump: gravity after the top"),), "1/256 dot per frame, each frame", _X256, "dots per frame²",
            (("src/pl_sub.c", r"sjump_fall_tbl\[pl_w->pl_type\]"),),
            "Once a super jump's rise speed is spent (pl_sjump_top_ck), gravity becomes this number for the rest of the "
            "jump: a more negative number is a faster fall.",
        )
    )
    sp.append(
        _Spec(
            "sjctrl", "Super jump", "sjump_ctrl_tbl", "src/chrmove.c", 6, "Sint16",
            tuple(
                (f"{d}_{s}", f"Super jump steering, {dn.lower()} jump, stick {sn}")
                for d, dn in (("neutral", "neutral"), ("fwd", "forward"), ("back", "back"))
                for s, sn in (("fwd", "forward"), ("back", "back"))
            ),
            "1/256 dot per frame, added each frame", _X256, "dots per frame²",
            (("src/pl_sub.c", r"sjump_ctrl_tbl\[pl_w->pl_type\]"),),
            "Steering a super jump (pl_sjump_ctrl): from the 8th frame, holding forward or back adds this much to the "
            "sideways speed every frame, by the jump's direction and by whether the stick is held forward or back.",
        )
    )
    sp.append(
        _Spec(
            "hop_min", "Super Hop", "hop_min_rise_tbl", "src/chrmove.c", 1, "Sint16",
            (("v", "Super Hop: lowest height it can stop at"),), "1/256 dot", _X256, "dots above the floor",
            (("src/pl_sub.c", r"hop_min_rise_tbl\[pl_w->pl_type\]"),),
            "A Super Hop (a super jump with down held for 5 frames, pl_hop_ck) can only start to stop once the fighter has "
            "risen this far over the floor: a press made lower waits until then. It sets the lowest hop. The stop itself "
            "(hop_stop) adds to it. The hop's steering (hopctrl, hoplim) starts when the stop does.",
            lo=0,
        )
    )
    sp.append(
        _Spec(
            "hop_stop", "Super Hop", "hop_stop_tbl", "src/chrmove.c", 1, "Uint8",
            (("v", "Super Hop: frames its rise takes to stop"),), "frames (1 to 63)", None, "",
            (("src/pl_sub.c", r"hop_stop_tbl\[pl_w->pl_type\]"),),
            "Once a Super Hop starts to stop (pl_hop_ck), the rise speed is multiplied each frame by (n-1)/n with n counting "
            "down from this number to 1, so 1 stops the rise at once and a bigger number is a longer, gentler stop that "
            "climbs higher. The game keeps 0x40 and 0x80 in the same counter for the hit lock and the wait, so it is 1 to 63.",
            lo=1, hi=63,
        )
    )
    sp.append(
        _Spec(
            "hopctrl", "Super Hop", "hop_ctrl_tbl", "src/chrmove.c", 6, "Sint16",
            tuple(
                (f"{d}_{s}", f"Super Hop steering, {dn.lower()} jump, stick {sn}")
                for d, dn in (("neutral", "neutral"), ("fwd", "forward"), ("back", "back"))
                for s, sn in (("fwd", "forward"), ("back", "back"))
            ),
            "1/256 dot per frame, added each frame", _X256, "dots per frame²",
            (("src/pl_sub.c", r"hop_ctrl_tbl\[pl_w->pl_type\]"),),
            "Steering a Super Hop (pl_sjump_ctrl): laid out like the super jump's (sjctrl) and used in its place from the frame "
            "the hop's stop starts (pl_hop_ck) until the fighter lands or a new jump starts (an air jump or a wall jump is "
            "a new jump and steers like a super jump). From the 8th frame of the jump, holding forward or back adds this "
            "much to the sideways speed every frame. It starts as a copy of the super jump's numbers.",
        )
    )
    for prefix, table, label in (("hoplim", "hop_limit_tbl", "Super Hop"), ("hoplim_up", "hop_limit_up_tbl", "Super Hop when sped up")):
        sp.append(
            _Spec(
                prefix, "Super Hop", table, "src/chrmove.c", 2, "Sint16",
                tuple((i, f"{label}: sideways speed {n}") for i, n in lim), walk_unit, _X256, "dots per frame",
                (("src/pl_sub.c", r"tbl = %s\b" % table),),
                "The sideways speed in the air is held between these two numbers while a Super Hop is under way, in place of "
                "the super jump's (sjlim, pl_jump_move): from the frame the hop's stop starts until the fighter lands or a new "
                "jump starts. The first number is the limit toward the front (negative), the second the limit away from it "
                "(positive). It starts as a copy of the super jump's numbers.",
            )
        )
    sp.append(
        _Spec(
            "brake", "Walking", "brake_acc_tbl", "src/chrmove.c", 1, "Sint16",
            (("v", "Ground brake: slow-down per frame"),), "1/256 dot per frame, each frame", _X256, "dots per frame²",
            (("src/pl_act.c", r"brake_acc_tbl\[pl_w->pl_type\]"),),
            "How fast a character stops after a dash or a slide (pl_brake_set): the sideways speed is cut by this much each "
            "frame until it reaches 0.",
        )
    )
    sp.append(
        _Spec(
            "dash_y", "Air dash", "air_dash_y_tbl", "src/chrmove.c", 1, "Sint16",
            (("v", "Air dash height: lowest height an air dash can start at"),), "1/256 dot", _X256, "dots above the floor",
            (("src/pl_com.c", r"air_dash_y_tbl\[pl_w->pl_type\]"), ("src/s_pl27.c", r"air_dash_y_tbl\[pl_w->pl_type\]")),
            "An air dash only starts above this height over the floor (pl_air_dash_ck, pl_air_dash_sw_ck). 0x3000 is 48 dots; "
            "Storm and Magneto need 56. It does not change the dash's speed.",
            rows=60,
        )
    )
    sp.append(
        _Spec(
            "airjump_n", "Air jump", "air_jump_max_tbl", "src/chrmove.c", 1, "Uint8",
            (("v", "Air jumps allowed"),), "air jumps (0 none, 1 one, 2 two)", None, "",
            (("src/pl_act.c", r"air_jump_max_tbl\[pl_w->pl_type\]"), ("include/pl_def.h", r"air_jump_max_tbl")),
            "How many times the stick can make the character jump again in the air (pl_air_jump_ck, tried by act_jump_air and "
            "act_sjump_air in pl_main.c). 0 means none by the stick; code that calls pl_air_jump_ck itself (Akuma's air "
            "options, the jump cancels of pl_com.c) still allows one.",
        )
    )
    sp.append(
        _Spec(
            "weight", "Body", "weight_tbl", "src/chrdef.c", 1, "Uint8",
            (("v", "Weight"),), "weight class (0 to 7)", None, "",
            (("src/pl_sub.c", r"weight_tbl\[pl_w->pl_type\]"),),
            "Copied to pl_w->weight when the fighter is set up (pl_sub.c). It changes (1) how far a hit knocks the character "
            "back: a hit with no NO_WEIGHT flag adds weight_diff_tbl[victim weight - attacker weight + 7], from +3 (much "
            "lighter) to -3 (much heavier), to the knock-back level (dm_back_no_get in pl_dmg.c, 0 to 15); (2) the screen "
            "shake and the landing sound: 5 or more is heavy, below 5 is light (pl_bounce.c bounce_quake, pl_dm.c "
            "LAND_QUAKE, pl_main.c and sound.c); a weight over 5 also shakes the screen when it lands from a jump "
            "(pl_act.c). It does not change damage, gravity or any speed.",
        )
    )
    sp.append(
        _Spec(
            "size", "Body", "pl_size_tbl", "src/chrdef.c", 4, "Uint8",
            (("top", "Body size: top"), ("bottom", "Body size: bottom"), ("front", "Body size: front"), ("back", "Body size: back")),
            "dots (top and bottom in dots up, front and back in dots sideways)", 1.0, "dots",
            (("src/pl_sub.c", r"pl_size_tbl\[pl_w->pl_type\]\[0\]"),),
            "The body's box copied to the fighter when it is set up (size_top, size_bottom, size_front, size_back). The game "
            "uses it for effects (hit sparks, dash dust), for whether the character is on the screen (scr_in_ck in o_sub1.c: "
            "the camera) and for the computer's spacing. It is not the hit box, so it does not change what hits what.",
        )
    )
    sp.append(
        _Spec(
            "gauge", "Body", "gauge_rate_tbl", "src/chrdef.c", 1, "Sint8",
            (("v", "Meter gain rate"),), "32nds (32 is normal)", 1 / 32.0, "times normal",
            (("src/pl_dmg.c", r"gauge_rate_tbl\[at_w->pl_type\]"),),
            "The meter the character earns when its attack hits is multiplied by this over 32 (dm_gauge_add in pl_dmg.c): "
            "32 is normal, 16 half, 64 double. It is read for the attacker, so it is the character's own attack gain, not "
            "what it gets for being hit.",
        )
    )
    sp.append(
        _Spec(
            "def_rate", "Body", "def_rate_tbl", "src/chrdef.c", 1, "Uint8",
            (("v", "Damage taken"),), "32nds (32 is normal)", 1 / 32.0, "times normal",
            (("src/pl_dmg.c", r"def_rate_tbl\[dm_w->pl_type\]"),),
            "The damage the character takes is multiplied by this over 32 (dm_calc in pl_dmg.c): 32 is normal, 28 takes "
            "7/8 of it, 38 takes 19/16. It is the game's real difference in health between characters. A hit never does "
            "less than 1. For a character the computer plays, cpu_def_rate_tbl multiplies it again by the level of play.",
        )
    )
    sp.append(
        _Spec(
            "armor", "Body", "armor_tbl", "src/chrdef.c", 2, "Sint8",
            (("time", "Armour: frames"), ("max", "Armour: hits it takes")), "frames, hits", None, "",
            (("src/pl_dmg.c", r"armor_tbl\[pl_w->pl_type\]\[0\]"),),
            "The character's own armour (armor_init in pl_dmg.c): armor_time and armor_max, set when it comes in; they "
            "are the armour's time and its hit count for the characters with an armour move.",
        )
    )
    return sp


_AIR_DASH_COLUMNS = {
    "default": ("hop-back speed", "hop-back slow-down", "frames of the hop", None, None),
    "rogue": ("hop-back speed", "hop-back slow-down", "frames of the hop", None, None),
    "doom": ("dash speed", "dash slow-down", "frames of the dash", None, None),
    "storm": ("dash speed", "dash slow-down", "frames of the dash", None, None),
    "blackheart": ("sideways speed", "sideways slow-down", None, "rise speed", "gravity"),
}
_AIR_DASH_UNITS = {
    "default": ("1/256 dot per frame", "1/256 dot per frame, each frame", "frames", "", ""),
    "rogue": ("1/256 dot per frame", "1/256 dot per frame, each frame", "frames", "", ""),
    "doom": ("1/100 dot per frame along the stick's angle", "1/100 dot per frame, each frame", "frames", "", ""),
    "storm": ("1/100 dot per frame along the stick's angle", "1/100 dot per frame, each frame", "frames", "", ""),
    "blackheart": ("1/256 dot per frame", "1/256 dot per frame, each frame", "frames", "1/256 dot per frame", "1/256 dot per frame, each frame"),
}
_AIR_DASH_SCALE = {
    "default": (_X256, _X256, None, None, None),
    "rogue": (_X256, _X256, None, None, None),
    "doom": (0.01, 0.01, None, None, None),
    "storm": (0.01, 0.01, None, None, None),
    "blackheart": (_X256, _X256, None, _X256, _X256),
}


def _air_dash_props(root: Path, char_id: int, tbl: _Table) -> List[Prop]:
    fam = air_dash_family(char_id)
    pl_fly = _site(root, "src/pl_fly.c", r"Sint16 \*p = air_dash_spd_tbl\[pl_w->pl_type\]")
    reads = [pl_fly] if pl_fly else ["src/pl_fly.c"]
    out: List[Prop] = []
    names = ("speed", "slow-down", "frames", "rise speed", "gravity")
    for k in range(5):
        col = _AIR_DASH_COLUMNS.get(fam, (None,) * 5)[k]
        used = col is not None
        label = col or names[k]
        unit = _AIR_DASH_UNITS.get(fam, ("",) * 5)[k] or ("frames" if k == 2 and used else "not read")
        scale = _AIR_DASH_SCALE.get(fam, (None,) * 5)[k]
        note = ""
        if fam == "own":
            note = "this character runs its own air dash routine; the constants of it are listed as Constants"
        elif not used:
            note = f"the {fam} take-off does not read this number"
        idx = char_id * 5 + k
        out.append(
            Prop(
                id=f"airdash_{k}",
                group="Air dash",
                name=f"Air dash: {label}",
                table="air_dash_spd_tbl",
                subscripts=f"[0x{char_id:02x}][{k}]",
                file="src/chrmove.c",
                index=idx,
                value=tbl.values[idx],
                unit=unit,
                scale=scale,
                dots_unit="dots per frame" if scale else "",
                ctype="Sint16",
                lo=-32768,
                hi=32767,
                read_at=reads,
                description=f"Air dash speed of {_FAMILY_TEXT[fam]}. Each character has its own row, so changing it leaves "
                f"the others of its family alone.",
                used=used,
                note=note,
            )
        )
    return out


def _spec_props(root: Path, char_id: int, spec: _Spec) -> List[Prop]:
    tbl = _table(root, spec.file, spec.table)
    reads = [s for s in (_site(root, f, p) for f, p in spec.reads) if s]
    lo, hi = _RANGES[spec.ctype]
    lo = lo if spec.lo is None else spec.lo
    hi = hi if spec.hi is None else spec.hi
    out: List[Prop] = []
    for k, (suffix, name) in enumerate(spec.fields):
        idx = char_id * spec.stride + k
        if idx >= len(tbl.values):
            raise SrcPatchError(f"{spec.table} has {len(tbl.values)} numbers; {spec.prefix} {char_id:#04x} is not there")
        sub = f"[0x{char_id:02x}]" if spec.stride == 1 else f"[0x{char_id:02x}][{k}]"
        if spec.stride == 12:
            sub = f"[0x{char_id:02x}*12+{k}]"
        if spec.stride == 6:
            sub = f"[0x{char_id:02x}][{k // 2}][{k % 2}]"
        out.append(
            Prop(
                id=f"{spec.prefix}_{suffix}" if suffix != "v" else spec.prefix,
                group=spec.group,
                name=name,
                table=spec.table,
                subscripts=sub,
                file=spec.file,
                index=idx,
                value=tbl.values[idx],
                unit=spec.unit,
                scale=spec.scale,
                dots_unit=spec.dots_unit,
                ctype=spec.ctype,
                lo=0 if spec.table == "air_jump_max_tbl" else lo,
                hi=2 if spec.table == "air_jump_max_tbl" else hi,
                read_at=reads,
                description=spec.desc,
            )
        )
    return out


# ---------------------------------------------------------------------------
# Jumps, worked out
# ---------------------------------------------------------------------------


def simulate_jump(
    rise_raw: int, grav_raw: int, fall_raw: Optional[int] = None, ground: bool = True, max_frames: int = 2000
) -> Tuple[float, int, int]:
    """Step a jump as the game does: each frame `pos.y += spd.y; spd.y += acc.y` (pl_jump_move), in float32.

    `rise_raw` and `grav_raw` are the table's numbers (1/256 dot, converted like pl_jump_spd_set: `n * 2.142857f /
    256.0f`). With `fall_raw` the gravity becomes that number as soon as the speed is no longer above 0 (a super jump,
    pl_sjump_top_ck). The jump ends when the character is back at (or under) its take-off height while falling (the
    landing check of pl_land_ck). Returns (peak height in game units, frame of the peak, frames in the air)."""
    k = _f32(2.142857)
    spd = _f32(_f32(rise_raw * k) / 256.0)
    acc = _f32(_f32(grav_raw * k) / 256.0)
    fall = None if fall_raw is None else _f32(_f32(fall_raw * k) / 256.0)
    pos = 0.0
    peak, peak_frame = 0.0, 0
    top_done = fall is None
    for frame in range(1, max_frames + 1):
        pos = _f32(pos + spd)
        spd = _f32(spd + acc)
        if pos > peak:
            peak, peak_frame = pos, frame
        if not top_done and not spd > 0.0:
            top_done = True
            acc = fall  # type: ignore[assignment]
        if spd < 0.0 and pos <= 0.0:
            return peak, peak_frame, frame
    return peak, peak_frame, max_frames


def _jump_infos(props: Sequence[Prop], fall_raw: int) -> List[JumpInfo]:
    by_id = {p.id: p.value for p in props}
    out: List[JumpInfo] = []
    for kind, prefix, fall in (("jump", "jump", None), ("super jump", "sjump", fall_raw), ("air jump", "airjump", None)):
        for did, dname in _JUMP_DIRS:
            rise = by_id[f"{prefix}_{did}_rise"]
            grav = by_id[f"{prefix}_{did}_grav"]
            peak, pframe, frames = simulate_jump(rise, grav, fall)
            note = ""
            if kind == "air jump":
                note = "from the height the air jump starts at, not the floor; air_frames is until it is back at that height"
                if rise <= 0 or grav >= 0:
                    note = "no rise" if rise <= 0 else "never falls"
            out.append(
                JumpInfo(
                    kind=kind,
                    direction=dname.lower(),
                    rise_speed=_f32(_f32(rise * _f32(2.142857)) / 256.0),
                    gravity=_f32(_f32(grav * _f32(2.142857)) / 256.0),
                    peak=peak,
                    peak_dots=peak / DOT_Y,
                    peak_frame=pframe,
                    air_frames=frames,
                    note=note,
                )
            )
    return out


# ---------------------------------------------------------------------------
# Constants in a character's routines
# ---------------------------------------------------------------------------

_LIT = r"(?:DOT_(?P<ax>[XY])\(\s*(?P<dn>\d+(?:\.\d+)?)f?\s*\)|(?P<fl>\d+\.\d+)f)"
_FIELD_WORDS = {
    "spd.x": "sideways speed",
    "acc.x": "sideways acceleration",
    "spd.y": "vertical speed",
    "acc.y": "vertical acceleration (gravity)",
    "timer0": "frames",
}
_STMT_RE = re.compile(r"pl_w->(?P<f>spd\.x|spd\.y|acc\.x|acc\.y|timer0)\s*=\s*(?P<rhs>[^;{}]+?)\s*;")
_SINGLE_RE = re.compile(r"^-?\s*" + _LIT.replace("(?P<ax>", "(?P<ax1>").replace("(?P<dn>", "(?P<dn1>").replace("(?P<fl>", "(?P<fl1>") + r"$")
_TERN_RE = re.compile(
    r"^!?pl_w->\w+\s*\?\s*-?\s*(?:DOT_[XY]\(\s*(?P<a1>\d+(?:\.\d+)?)f?\s*\)|(?P<a2>\d+\.\d+)f)\s*:\s*-?\s*"
    r"(?:DOT_[XY]\(\s*(?P<b1>\d+(?:\.\d+)?)f?\s*\)|(?P<b2>\d+\.\d+)f)$"
)
_FUNC_RE = re.compile(r"^(?:static\s+)?(?:void|int|Uint8|Sint8|PLAYER_WORK\s*\*)\s*(\w+)\s*\(\s*PLAYER_WORK\s*\*\s*pl_w\s*\)\s*\n\{", re.M)


def _region(masked: str, hx: str, name: str) -> Optional[Tuple[int, int]]:
    """The text of `plXX_<name>` and the static helpers that follow it, up to the next public routine of the file."""
    m = re.search(r"^(?:void|int)\s*pl%s_%s\s*\(\s*PLAYER_WORK\s*\*\s*pl_w\s*\)\s*\n\{" % (hx, name), masked, re.M)
    if not m:
        return None
    nxt = re.compile(r"^(?:void|int|Uint8|PLAYER_WORK\s*\*)\s*pl%s_\w+\s*\(" % hx, re.M)
    n = nxt.search(masked, m.end())
    return m.start(), (n.start() if n else len(masked))


def _function_at(masked: str, region_start: int, pos: int) -> str:
    last = ""
    for m in _FUNC_RE.finditer(masked, region_start, pos):
        last = m.group(1)
    return last or "?"


def _scan_region(
    root: Path, char_id: int, rel: str, routine: str, group: str
) -> Tuple[List[Constant], List[ReadOnly]]:
    hx = f"{char_id:02x}"
    text, masked = _file(root, rel)
    reg = _region(masked, hx, routine)
    consts: List[Constant] = []
    ro: List[ReadOnly] = []
    if reg is None:
        return consts, ro
    start, end = reg
    for m in _STMT_RE.finditer(masked, start, end):
        fld = m.group("f")
        rhs = " ".join(m.group("rhs").split())
        line = _line_of(masked, m.start())
        func = _function_at(masked, start, m.start())
        ident = f"{routine}:{rel}:{line}:{fld}"
        axis = fld[-1] if fld != "timer0" else ""
        word = _FIELD_WORDS[fld]
        name = f"{group}: {word} ({func})"
        if fld == "timer0":
            nm = re.fullmatch(r"(\d+)", rhs)
            if nm:
                consts.append(Constant(ident, group, name, rel, line, func, rhs, int(rhs), "frames", f"How many frames {func} runs for.", "frames", ""))
            elif re.search(r"\d", rhs):
                ro.append(ReadOnly(group, name, rel, line, func, rhs, "the time is not one number"))
            continue
        if not re.search(r"\d", rhs):
            ro.append(ReadOnly(group, name, rel, line, func, rhs, "not a number in the code"))
            continue
        sm = _SINGLE_RE.match(rhs)
        tm = _TERN_RE.match(rhs)
        if sm:
            if sm.group("dn1") is not None:
                val, kind = float(sm.group("dn1")), "dots"
            else:
                val, kind = float(sm.group("fl1")) / (DOT_X if axis == "x" else DOT_Y), "raw"
        elif tm:
            a = tm.group("a1") or tm.group("a2")
            b = tm.group("b1") or tm.group("b2")
            if float(a) != float(b):
                ro.append(ReadOnly(group, name, rel, line, func, rhs, "the two directions use different numbers"))
                continue
            if tm.group("a1") is not None:
                val, kind = float(a), "dots"
            else:
                val, kind = float(a) / (DOT_X if axis == "x" else DOT_Y), "raw"
        else:
            ro.append(ReadOnly(group, name, rel, line, func, rhs, "not one number"))
            continue
        if sm is not None or tm is not None:
            if val == 0:
                continue  # a clearing assignment (spd.y = 0), not a speed
        is_acc = fld.startswith("acc")
        unit = "dots/frame²" if is_acc else "dots/frame"
        consts.append(
            Constant(
                ident, group, name, rel, line, func, rhs, round(val, 6), unit,
                f"{word.capitalize()} in {func}, a number in the code. The sign (the direction the character faces) stays as it is.",
                kind, axis,
            )
        )
    return consts, ro


def _own_air_dash(root: Path, char_id: int) -> Tuple[List[Constant], List[ReadOnly]]:
    hx = f"{char_id:02x}"
    rel = f"src/s_pl{hx}.c"
    consts: List[Constant] = []
    ro: List[ReadOnly] = []
    if char_id in (0x0C, 0x0E):
        text, masked = _file(root, rel)
        m = re.search(r"^(?:void|int)\s*pl%s_web_swing\s*\(" % hx, masked, re.M)
        line = _line_of(masked, m.start()) if m else 0
        ro.append(ReadOnly("Air dash", "Air dash: the web swing", rel, line, f"pl{hx}_web_swing", "a swing along the web",
                           "this character's TBL_AIR_DASH slot is its web swing (an arc, not a constant speed)"))
        return consts, ro
    c, r = _scan_region(root, char_id, rel, "air_dash", "Air dash")
    consts += c
    ro += r
    return consts, ro


def _tables_as_constants(root: Path, char_id: int) -> List[Constant]:
    """Morrigan's air dash table (Sint32, 1/65536 dot) and Ken's (Sint8 dots): numbers in the character's file."""
    out: List[Constant] = []
    if char_id == 0x03:
        rel = "src/s_pl03.c"
        t = _table(root, rel, "air_dash_spd")
        _text, masked = _file(root, rel)
        site = _site(root, rel, r"air_dash_spd\[no\]\[0\]")
        names = (("level", "stick level"), ("down", "stick down"), ("up", "stick up"))
        fields = (("spd.x", "sideways speed", "dots/frame"), ("acc.x", "sideways acceleration", "dots/frame²"),
                  ("spd.y", "vertical speed", "dots/frame"), ("acc.y", "vertical acceleration", "dots/frame²"))
        for i, (_nid, nname) in enumerate(names):
            for j, (f, fname, unit) in enumerate(fields):
                k = i * 4 + j
                out.append(Constant(f"table:{rel}:air_dash_spd:{k}", "Air dash", f"Air dash, {nname}: {fname}", rel,
                                    int(site.split(":")[1]) if site else 0, "air_dash_start", f"air_dash_spd[{i}][{j}]",
                                    round(t.values[k] / 65536.0, 6), unit,
                                    "A number of Morrigan's air dash table (1/65536 dot), by the stick's up/down at the start; "
                                    "a negative speed is toward the front. Her dash reads it when the dash starts.",
                                    "table", f.split(".")[1]))
    if char_id == 0x27:
        rel = "src/s_pl27.c"
        t = _table(root, rel, "air_dash_dir_spd_tbl")
        site = _site(root, rel, r"air_dash_dir_spd_tbl\[dir\]\[0\]")
        dirs = {1: "back", 2: "forward", 4: "down", 5: "down-back", 6: "down-forward", 10: "up-forward"}
        for d, dname in dirs.items():
            for j, (fname, unit) in enumerate((("speed forward", "dots/frame"), ("speed up", "dots/frame"))):
                k = d * 2 + j
                out.append(Constant(f"table:{rel}:air_dash_dir_spd_tbl:{k}", "Air dash", f"Air dash {dname}: {fname}", rel,
                                    int(site.split(":")[1]) if site else 0, "air_dash_init", f"air_dash_dir_spd_tbl[{d}][{j}]",
                                    float(t.values[k]), unit,
                                    "Ken's air dash speed for this direction, in whole dots a frame (a Sint8): the dash runs 16 "
                                    "frames and slows to a stop over 32.", "table", "x" if j == 0 else "y"))
    return out


def _flight_constants(root: Path, char_id: int) -> Tuple[List[Constant], List[ReadOnly]]:
    consts: List[Constant] = []
    ro: List[ReadOnly] = []
    rel = "src/pl_fly.c"
    text, masked = _file(root, rel)
    if char_id != 0x34 and not _flies(root, char_id):
        return consts, ro
    m_sent = re.search(r"case PL_SENTINEL :\s*fly_pos_move\(\s*pl_w,\s*(\d+),\s*ang\s*\)", masked)
    m_def = re.search(r"default :\s*fly_pos_move\(\s*pl_w,\s*(\d+),\s*ang\s*\)", masked)
    desc = ("The speed of flight while the stick is held (pl_fly), in 1/100 dot a frame along the stick's angle (up and "
            "down in 1/125).")
    if char_id == 0x34 and m_sent:
        line = _line_of(masked, m_sent.start())
        consts.append(Constant(f"flight:{rel}:{line}", "Flight", "Flight speed (Sentinel's own)", rel, line, "pl_fly",
                               f"fly_pos_move( pl_w, {m_sent.group(1)}, ang )", float(m_sent.group(1)) / 100.0,
                               "dots/frame", desc + " Sentinel has a case of its own.", "flight", "x"))
    elif m_def:
        line = _line_of(masked, m_def.start())
        ro.append(ReadOnly("Flight", "Flight speed", rel, line, "pl_fly", f"fly_pos_move( pl_w, {m_def.group(1)}, ang )",
                           "one number shared by every flier except Sentinel, so it is not a per-character setting"))
    return consts, ro


def _flies(root: Path, char_id: int) -> bool:
    """True when the character's own code sets fly_flag."""
    rel = f"src/s_pl{char_id:02x}.c"
    if not (Path(root) / rel).exists():
        return False
    return re.search(r"pl_w->fly_flag\s*=\s*1\b", _file(root, rel)[1]) is not None


# ---------------------------------------------------------------------------
# The reader
# ---------------------------------------------------------------------------


def read_character(root: Path, char_id: int) -> CharProps:
    """Every property of one character (`root` is the repo, or a mirror holding the source files)."""
    _check_char(char_id)
    root = Path(root)
    cp = CharProps(char_id=char_id, air_dash_family=air_dash_family(char_id))
    for spec in _specs():
        cp.props += _spec_props(root, char_id, spec)
    cp.props += _air_dash_props(root, char_id, _table(root, "src/chrmove.c", "air_dash_spd_tbl"))
    cp.jumps = _jump_infos(cp.props, cp.get("sjfall").value)
    if (root / "src" / f"s_pl{char_id:02x}.c").exists():
        rel = f"src/s_pl{char_id:02x}.c"
        c, r = _scan_region(root, char_id, rel, "dash", "Dash")
        cp.constants += c
        cp.readonly += r
        if not c and not r:
            text, masked = _file(root, rel)
            m = re.search(r"^(?:void|int)\s*pl%s_dash\s*\(" % f"{char_id:02x}", masked, re.M)
            cp.readonly.append(
                ReadOnly("Dash", "Dash speed", rel, _line_of(masked, m.start()) if m else 0, f"pl{char_id:02x}_dash",
                         "no speed is written in the routine", "the dash speed comes from the animation or another routine, not a number here")
            )
        if char_id in AIR_DASH_OWN:
            c, r = _own_air_dash(root, char_id)
            cp.constants += c
            cp.readonly += r
            cp.constants += _tables_as_constants(root, char_id)
    c, r = _flight_constants(root, char_id)
    cp.constants += c
    cp.readonly += r
    return cp


# ---------------------------------------------------------------------------
# Writing
# ---------------------------------------------------------------------------


def _format_like(old: str, new: int) -> str:
    if "0x" in old.lower():
        digits = old.lstrip("-")[2:]
        width = len(digits)
        body = ("%0*x" if digits.lower() == digits and any(c.isalpha() for c in digits) else "%0*X") % (width, abs(new))
        return ("-" if new < 0 else "") + old.lstrip("-")[:2] + body
    return str(new)


def set_property(root: Path, char_id: int, prop_id: str, value: Number) -> List[Path]:
    """Sets the property `prop_id` of one character to `value` (a whole number in the table's own unit). Returns
    the files written (`[]` when it already was that). Raises `SrcPatchError` for an unknown property, a number
    outside the table's C type, a number the game never reads for this character, or a table that has changed."""
    _check_char(char_id)
    root = Path(root)
    cp = read_character(root, char_id)
    try:
        p = cp.get(prop_id)
    except KeyError:
        raise SrcPatchError(f"character {char_id:#04x} has no property {prop_id!r}") from None
    if int(value) != value:
        raise SrcPatchError(f"{p.name} is a whole number of {p.unit}; {value} is not")
    value = int(value)
    if not p.lo <= value <= p.hi:
        raise SrcPatchError(f"{p.name} {value} is outside {p.lo}..{p.hi} ({p.ctype})")
    if not p.used and p.note and p.table == "air_dash_spd_tbl":
        raise SrcPatchError(f"{p.name}: {p.note}")
    tbl = _table(root, p.file, p.table)
    start, end = tbl.spans[p.index]
    old = tbl.text[start:end]
    return _write(tbl.path, tbl.text, _apply(tbl.text, [(start, end, _format_like(old, value))]))


def _fmt_float(x: float, like: str) -> str:
    s = ("%.8f" % x).rstrip("0")
    if s.endswith("."):
        s += "0"
    return s


def set_constant(root: Path, char_id: int, const_id: str, value: Number) -> List[Path]:
    """Sets one `Constant` of a character to `value` (in the constant's unit: dots a frame, or frames)."""
    _check_char(char_id)
    root = Path(root)
    cp = read_character(root, char_id)
    try:
        c = cp.constant(const_id)
    except KeyError:
        raise SrcPatchError(f"character {char_id:#04x} has no constant {const_id!r}") from None
    path = root / c.file
    text, masked = _file(root, c.file)
    if c.kind == "table":
        tname = const_id.split(":")[2]
        idx = int(const_id.split(":")[3])
        tbl = _table(root, c.file, tname)
        scale = 65536 if tname == "air_dash_spd" else 1
        raw = round(float(value) * scale)
        lo, hi = (-(2**31), 2**31 - 1) if scale == 65536 else (-128, 127)
        if not lo <= raw <= hi:
            raise SrcPatchError(f"{c.name} {value} does not fit the table")
        start, end = tbl.spans[idx]
        return _write(tbl.path, tbl.text, _apply(tbl.text, [(start, end, _format_like(tbl.text[start:end], raw))]))
    if c.kind == "flight":
        m = re.search(r"case PL_SENTINEL :\s*fly_pos_move\(\s*pl_w,\s*(\d+),\s*ang\s*\)", masked)
        if not m:
            raise SrcPatchError("pl_fly.c no longer has Sentinel's flight speed")
        raw = round(float(value) * 100)
        if not 1 <= raw <= 32767:
            raise SrcPatchError(f"flight speed {value} does not fit a Sint16")
        return _write(path, text, _apply(text, [(m.start(1), m.end(1), str(raw))]))
    lines = masked.split("\n")
    if not 1 <= c.line <= len(lines):
        raise SrcPatchError(f"{c.file} has no line {c.line}; read the properties again")
    ls = sum(len(x) + 1 for x in lines[: c.line - 1])
    fld = c.id.rsplit(":", 1)[1]
    m = re.compile(r"pl_w->%s\s*=\s*(?P<rhs>[^;{}]+?)\s*;" % re.escape(fld)).search(masked, ls, ls + len(lines[c.line - 1]) + 1)
    if not m or " ".join(m.group("rhs").split()) != c.expr:
        raise SrcPatchError(f"{c.file}:{c.line} no longer reads `{c.expr}`; read the properties again")
    if c.kind == "frames":
        if int(value) != value or not 1 <= int(value) <= 32767:
            raise SrcPatchError(f"{c.name}: {value} is not 1..32767 frames")
        return _write(path, text, _apply(text, [(m.start("rhs"), m.end("rhs"), str(int(value)))]))
    mag = float(value)
    if mag < 0:
        raise SrcPatchError(f"{c.name}: give the size of the speed; its direction stays as it is")
    edits: List[Tuple[int, int, str]] = []
    rhs0 = m.start("rhs")
    for lit in re.finditer(_LIT, m.group("rhs")):
        if lit.group("dn") is not None:
            s, e = rhs0 + lit.start("dn"), rhs0 + lit.end("dn")
            edits.append((s, e, repr(round(mag, 6)) if "." in lit.group("dn") or mag != int(mag) else "%.1f" % mag))
            # keep the trailing f of DOT_X( 8.0f ) as it is
        else:
            s, e = rhs0 + lit.start("fl"), rhs0 + lit.end("fl")
            raw = mag * (DOT_X if c.axis == "x" else DOT_Y)
            edits.append((s, e, _fmt_float(raw, lit.group("fl"))))
    if not edits:
        raise SrcPatchError(f"{c.file}:{c.line} has no number to change")
    return _write(path, text, _apply(text, edits))


def apply_change(root: Path, char_id: int, ident: str, value: Number) -> List[Path]:
    """Sets the property or constant called `ident`: what a staged `SrcOp("prop", ident, value=...)` runs."""
    if ":" in ident:
        return set_constant(root, char_id, ident, value)
    return set_property(root, char_id, ident, value)


def files_for(char_id: int) -> List[str]:
    """The source files (relative to the repo) that reading and patching one character's properties use."""
    hx = f"{char_id:02x}"
    return list(SRC_FILES) + list(READ_SITE_FILES) + [f"src/s_pl{hx}.c"]
