"""Frame-data engine: reads a character's PLXX_DAT.BIN and computes SF-convention frame data.

The port never compiles `data/*.c`; character data reaches the game through the disc folder's
`PLXX_DAT.BIN`, so this module reads Parts 5 (animations), 6 (`FrameBox`) and 8 (`HitData`) from that
file, in the layout `c_data.compile_char_bin` writes. `c_data.load_character` is only the fallback for a
missing disc file.

Frame-data convention (identical to `ports/port/training/frame_meter.c`):

* tick 1 is the first frame of the animation; every frame lasts `ctr` ticks (`0` is skipped, `255` is the
  "hold" sentinel and is given `hold_dur` ticks, 30 by default).
* `startup` is the 1-based tick of the first active frame, so it counts that frame: 3 frames of wind-up
  and an attack that connects on the 4th tick is startup 4.
* `active` spans the first to the last active frame inclusive of gaps in between (multi-hit moves);
  `active_hits` sums only the active frames and `active_gaps` is the difference.
* `recovery` is every tick after the last active frame.
* An active frame is one whose frame box has an attack box (`atck_box` / `atck_box2`); the `ATK` flag in
  the animation row also sets on wind-up frames, so it only counts when `count_atk_flag` is set (the
  move editor's own timing line uses it).

Advantage: the last hit connects on the first tick of the last active run (`hit_tick`). The attacker has
`remaining = total - hit_tick + 1` ticks left counting that tick; the defender is stunned for `blockstun`
(`HitData.guard_time`, else 11/14/18 as `pl_dmg.c guard_char_set` picks) or `hitstun` ticks counting that
tick. So `advantage = stun - remaining` and a normal with startup 3, active 2, recovery 8 against a
blockstun of 11 is +1. The hit stop freezes both fighters and drops out. For a ground hit, `hitstun` is
the duration of the Char_Damage animation `pl_dmg.c dm_char_set` picks on the reference defender (Ryu's
`PL00_DAT.BIN`) plus the one init tick of `pl_dm.c dm_zuri_move` (`DM_ZURI_INIT_TICKS`); any other reaction
is reported as a tag (`Launch`, `KD`, `HKD`, ...). One-frame engine quirks show up in the
measured-versus-computed mismatch report.
"""

from __future__ import annotations

import re
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import TYPE_CHECKING, Dict, List, Optional, Sequence, Tuple

from . import c_data
from .c_data import CGFrame, FrameBox, HitData, to_s8
from .constants import (
    AERIAL_FINISH,
    ATE,
    ATK,
    A_GUARD_NG,
    A_HI,
    A_LO,
    BLACK_COMBO,
    BOX_MASK,
    DM_NO_MASK,
    K_LOW,
    K_LV_MASK,
    compute_move_physics,
)
from .pl_dat import PlDatArchive

if TYPE_CHECKING:
    from .flash_call import FlashCall
    from .shot_hit import ShotHit

SPR_PRM_ROWS_SENTINEL = 32
SPR_PRM_ROWS = 16
SPR_PRM_ROW_BYTES = 16
CG_FRAME_SIZE = 20
EF_FRAME_SIZE = 8
ANIM_GROUPS = 29  # char_tbl_XX has groups 0..27 (0..28 for a few characters), then a 0
GROUP_EFFECT = 23
FIRST_EXTRA_GROUP = 27  # groups 27 and 28 hold the effect objects' animations (ef_char_set); only 0a and 0b have 28
EF_GROUPS = (23, 27, 28)  # groups whose sequences may be 8-byte EF_FRAMEs (projectile and effect animations)
GROUP_DAMAGE = 13
MAX_FRAMES = 256
HOLD_DUR = 30
CHAR_SENTINEL = 0x34
SPR_CHAR_IDS = {CHAR_SENTINEL}


# ---------------------------------------------------------------------------
# Binary PLXX_DAT.BIN reader
# ---------------------------------------------------------------------------


@dataclass
class PlDatCharData:
    """The parts of a character's data that frame data needs."""

    char_id: int
    source: str  # "binary" (PLXX_DAT.BIN) or "source" (data/*.c fallback)
    spr_prm: List[Tuple[int, ...]]
    char_tbl: List[int]  # group -> offset into Part 5 (0 = none); empty for the source fallback
    group_tables: Dict[int, List[int]]  # group -> animation offsets
    anims: Dict[Tuple[int, int], List[CGFrame]]  # (group, anim) -> frames
    frame_boxes: List[FrameBox]
    hit_data: List[HitData]
    path: Optional[Path] = None
    # The animation rows as the game holds them (`routine_run`, spec 1.4): `rows` is a flat list in memory order, one
    # run of rows per place a sequence starts or loops to; a row's successor is the next index unless it is an END row, whose
    # `loop` entry is the flat index it jumps to (`pl_char_move`, `src/pl_char.c:97-111`), or -1 where the data gives no target.
    rows: List[CGFrame] = field(default_factory=list)
    start: Dict[Tuple[int, int], int] = field(default_factory=dict)  # (group, anim) -> flat index of the animation's row 0
    loop: Dict[int, int] = field(default_factory=dict)  # flat index of an END row -> flat index of the row it goes on from
    # Part 5 as the game loads it (`char_adrs`), for the hit stop's forward jumps, which land on the next animation's first
    # row past the 4-byte loop word (`hit_stop_gain`); None for the source fallback and for data built in memory
    image: Optional[bytes] = None

    def frames(self, group: int, anim: int) -> List[CGFrame]:
        return self.anims.get((group, anim), [])

    def has_anim(self, group: int, anim: int) -> bool:
        return (group, anim) in self.anims

    def frame_box(self, idx: int) -> FrameBox:
        if 0 <= idx < len(self.frame_boxes):
            return self.frame_boxes[idx]
        return FrameBox()

    def hit(self, atck_no: int) -> Optional[HitData]:
        if 0 <= atck_no < len(self.hit_data):
            return self.hit_data[atck_no]
        return None

    def anim_count(self, group: int) -> int:
        tbl = self.group_tables.get(group)
        return len(tbl) if tbl else 0


def _parse_cg_frame(buf: bytes, pos: int) -> CGFrame:
    prm, ftype, ctr, end, spr, prio, shadow, atck, flag1, se, zoom, unk, flag2, rival, box = struct.unpack_from(
        "<BBBBiBBBBBBBBHH", buf, pos
    )
    return CGFrame(prm, ftype, ctr, end, spr, prio, shadow, atck, flag1, se, zoom, unk, flag2, rival, box)


def _parse_ef_frame(buf: bytes, pos: int) -> CGFrame:
    prm, ftype, ctr, end, spr = struct.unpack_from("<BBBBi", buf, pos)
    return CGFrame(prm, ftype, ctr, end, spr, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, kind="EF_FRAME")


def _read_frames(buf: bytes, off: int, size: int, limit: Optional[int] = None) -> Optional[Tuple[List[CGFrame], int, bool]]:
    """Read frames up to the one with END_OF_DATA, or up to `limit` (the next sequence's offset).

    A sequence need not end with END_OF_DATA: sequences are contiguous arrays in the C source, so one without
    the flag runs into the next. Returns (frames, end position, terminated by END_OF_DATA), or None when the
    buffer or the frame cap ends first.
    """
    frames: List[CGFrame] = []
    pos = off
    parse = _parse_cg_frame if size == CG_FRAME_SIZE else _parse_ef_frame
    while pos + size <= len(buf) and len(frames) < MAX_FRAMES:
        if limit is not None and frames and pos >= limit:
            return frames, pos, False
        fr = parse(buf, pos)
        frames.append(fr)
        pos += size
        if fr.end & 0x80:
            return frames, pos, True
    return None


def _read_char_tbl(buf: bytes, spr_end: int) -> List[int]:
    """char_tbl: uint32 offsets that run up to the lowest offset any entry points at (the first group table)."""
    tbl: List[int] = []
    lo = len(buf)
    pos = spr_end
    while pos + 4 <= len(buf) and pos < lo and len(tbl) < 64:
        v = struct.unpack_from("<I", buf, pos)[0]
        tbl.append(v)
        if pos + 4 <= v < lo:
            lo = v
        pos += 4
    return tbl


def _read_group_tables(buf: bytes, char_tbl: Sequence[int]) -> Dict[int, List[int]]:
    """Group tables are laid out consecutively before the sequences; each ends where the next table or the
    lowest sequence offset seen so far begins."""
    offsets = sorted({v for v in char_tbl if 0 < v < len(buf)})
    by_off: Dict[int, List[int]] = {}
    lo_seq = len(buf)
    for i, off in enumerate(offsets):
        nxt = offsets[i + 1] if i + 1 < len(offsets) else len(buf)
        entries: List[int] = []
        pos = off
        while pos + 4 <= len(buf) and pos < min(nxt, lo_seq):
            v = struct.unpack_from("<I", buf, pos)[0]
            entries.append(v)
            if pos + 4 <= v < lo_seq and v > off:
                lo_seq = v
            pos += 4
        by_off[off] = entries
    return {g: by_off[v] for g, v in enumerate(char_tbl) if v in by_off}


def _is_alias_group(group_tables: Dict[int, List[int]], g: int) -> bool:
    """A group from `FIRST_EXTRA_GROUP` on whose char_tbl entry points at the table of a lower group: padding
    (characters 12, 13, 24 and 26 fill the slots after group 27 with grp27_tbl or stand_tbl), not animations of its own."""
    return g >= FIRST_EXTRA_GROUP and any(group_tables.get(h) is group_tables[g] for h in range(g))


def read_char_part(buf: bytes, char_id: int):
    """Parse Part 5 into (spr_prm, char_tbl, group_tables, anims)."""
    rows = SPR_PRM_ROWS_SENTINEL if char_id in SPR_CHAR_IDS else SPR_PRM_ROWS
    spr_end = rows * SPR_PRM_ROW_BYTES
    spr_prm = [struct.unpack_from("<8H", buf, i * SPR_PRM_ROW_BYTES) for i in range(rows) if (i + 1) * 16 <= len(buf)]
    char_tbl = _read_char_tbl(buf, spr_end)
    group_tables = _read_group_tables(buf, char_tbl)

    # every distinct sequence offset, the groups that use it, and the end bound (next offset)
    users: Dict[int, set] = {}
    for g, entries in group_tables.items():
        if _is_alias_group(group_tables, g):
            continue
        for v in entries:
            if 0 < v < len(buf):
                users.setdefault(v, set()).add(g)
    seq_offsets = sorted(users)
    limits = {off: (seq_offsets[i + 1] if i + 1 < len(seq_offsets) else len(buf)) for i, off in enumerate(seq_offsets)}

    parsed: Dict[int, List[CGFrame]] = {}
    for off in seq_offsets:
        limit = limits[off]
        cg = _read_frames(buf, off, CG_FRAME_SIZE, limit)
        pick = cg
        if users[off] & set(EF_GROUPS):
            # Char_Effect rows may be 8-byte EF_FRAMEs. Prefer the parse that ends on END_OF_DATA and leaves the
            # smaller gap (CG_NEXT words) before the next sequence.
            ef = _read_frames(buf, off, EF_FRAME_SIZE, limit)

            def residual(res: Optional[Tuple[List[CGFrame], int, bool]]) -> Optional[int]:
                if res is None or not res[2] or res[1] > limit:
                    return None
                gap = limit - res[1]
                return gap if gap % 4 == 0 else None

            def runs_into_next(res: Optional[Tuple[List[CGFrame], int, bool]]) -> bool:
                # no END_OF_DATA: the sequence ends where the next one starts (it runs into its `_loop` sequence)
                return res is not None and not res[2] and res[1] == limit

            r_cg, r_ef = residual(cg), residual(ef)
            if r_cg is not None and (r_ef is None or r_cg <= r_ef):
                pick = cg
            elif r_ef is not None:
                pick = ef
            elif runs_into_next(ef) and not runs_into_next(cg):
                pick = ef
            else:
                pick = cg or ef
        parsed[off] = pick[0] if pick else []

    anims: Dict[Tuple[int, int], List[CGFrame]] = {}
    for g, entries in group_tables.items():
        if g >= ANIM_GROUPS or _is_alias_group(group_tables, g):  # past the animation groups: other tables
            continue
        for a, v in enumerate(entries):
            if v in parsed and parsed[v]:
                anims[(g, a)] = parsed[v]
    return spr_prm, char_tbl, group_tables, anims


def _flat_rows(
    chunks: Dict[object, Tuple[List[CGFrame], object]],
    order: Sequence[object],
    starts: Dict[Tuple[int, int], object],
) -> Tuple[List[CGFrame], Dict[Tuple[int, int], int], Dict[int, int]]:
    """Lay `chunks` (key -> (rows up to END, the key the END row goes on from, or None)) out one after the other in
    `order`. Returns (rows, start, loop), see `PlDatCharData`."""
    base: Dict[object, int] = {}
    rows: List[CGFrame] = []
    for key in order:
        base[key] = len(rows)
        rows.extend(chunks[key][0])
    loop: Dict[int, int] = {}
    for key in order:
        frs, tgt = chunks[key]
        if frs and frs[-1].end & 0x80:
            loop[base[key] + len(frs) - 1] = base[tgt] if tgt in base else -1
    start = {ga: base[k] for ga, k in starts.items() if k in base}
    return rows, start, loop


def read_flat_rows_binary(
    buf: bytes, group_tables: Dict[int, List[int]], anims: Dict[Tuple[int, int], List[CGFrame]]
) -> Tuple[List[CGFrame], Dict[Tuple[int, int], int], Dict[int, int]]:
    """The rows of Part 5 as `pl_char_move` walks them (`src/pl_char.c:97-111`): a run of rows from each animation start
    and each loop target up to the END row, with the 4-byte word after the END row as the offset it goes on from
    (`include/char_tbl.h` CG_NEXT). A sequence without END runs on into the bytes after it, as in the game."""
    size_of: Dict[int, int] = {}
    starts: Dict[Tuple[int, int], object] = {}
    for (g, a), frs in anims.items():
        off = group_tables[g][a]
        size_of.setdefault(off, EF_FRAME_SIZE if frs and frs[0].kind == "EF_FRAME" else CG_FRAME_SIZE)
        starts[(g, a)] = off
    chunks: Dict[object, Tuple[List[CGFrame], object]] = {}
    queue = sorted(size_of)
    while queue:
        off = queue.pop()
        if off in chunks:
            continue
        got = _read_frames(buf, off, size_of[off])
        if got is None:
            continue
        frs, pos, ended = got
        tgt: Optional[int] = None
        if ended and pos + 4 <= len(buf):
            v = struct.unpack_from("<I", buf, pos)[0]
            if 0 < v < len(buf):
                tgt = v
                if v not in size_of:
                    size_of[v] = size_of[off]
                if v not in chunks:
                    queue.append(v)
        chunks[off] = (frs, tgt)
    return _flat_rows(chunks, sorted(chunks), starts)


def read_flat_rows_source(
    cd: c_data.CharSourceData, anims: Dict[Tuple[int, int], List[CGFrame]]
) -> Tuple[List[CGFrame], Dict[Tuple[int, int], int], Dict[int, int]]:
    """`read_flat_rows_binary` for the editor's source view: sequences in `decl_order`, the loop target from the
    CG_NEXT item after the END row. The rows are the source's own objects, so an edit shows in them."""
    pos_of = {n: i for i, (kind, n) in enumerate(cd.decl_order) if kind == "seq"}
    starts: Dict[Tuple[int, int], object] = {}
    for (g, a) in anims:
        starts[(g, a)] = cd.group_tables[cd.char_tbl[g]][a]
    chunks: Dict[object, Tuple[List[CGFrame], object]] = {}

    def build(sym: str) -> Optional[Tuple[List[CGFrame], object]]:
        out: List[CGFrame] = []
        i = pos_of[sym]
        while True:
            name = cd.decl_order[i][1]
            items = cd.sequences[name].items
            for k, it in enumerate(items):
                if isinstance(it, CGFrame):
                    out.append(it)
                    if it.end & 0x80:
                        nxt = items[k + 1] if k + 1 < len(items) else None
                        tgt = nxt.target if isinstance(nxt, c_data.CGNext) else None
                        return out, (tgt if tgt in pos_of else None)
            i += 1
            if i >= len(cd.decl_order) or cd.decl_order[i][0] != "seq" or cd.decl_order[i][1] not in cd.sequences:
                return out, None

    queue = sorted({k for k in starts.values() if k in pos_of}, key=pos_of.get, reverse=True)
    while queue:
        sym = queue.pop()
        if sym in chunks:
            continue
        frs, tgt = build(sym)
        chunks[sym] = (frs, tgt)
        if tgt is not None and tgt not in chunks:
            queue.append(tgt)
    return _flat_rows(chunks, sorted(chunks, key=pos_of.get), starts)



def read_frame_boxes(buf: bytes) -> List[FrameBox]:
    n = len(buf) // 16
    return [FrameBox(*struct.unpack_from("<8H", buf, i * 16)) for i in range(n)]


def read_hit_data(buf: bytes) -> List[HitData]:
    out: List[HitData] = []
    for i in range(len(buf) // 28):
        v = struct.unpack_from("<28B", buf, i * 28)
        out.append(
            HitData(
                v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], to_s8(v[8]), v[9], v[10], v[11], v[12], v[13],
                v[14], v[15], v[16], v[17], v[18], v[19], v[20], v[21], v[22], v[23], v[24], v[25], v[26], v[27],
            )
        )
    return out


def default_disc_dir(repo_root: Path) -> Path:
    return repo_root / "ports" / "build-dist" / "disc"


def pl_dat_path(char_id: int, disc_dir: Path) -> Path:
    return disc_dir / f"PL{char_id:02X}_DAT.BIN"


def load_char_binary(repo_root: Path, char_id: int, disc_dir: Optional[Path] = None) -> PlDatCharData:
    """Load character `char_id` from `PLXX_DAT.BIN`; fall back to data/*.c only when the file is missing."""
    d = Path(disc_dir) if disc_dir else default_disc_dir(repo_root)
    p = pl_dat_path(char_id, d)
    if not p.exists():
        return _from_source(repo_root, char_id)
    arc = PlDatArchive(p)
    spr_prm, char_tbl, group_tables, anims = read_char_part(arc.parts[5], char_id)
    rows, start, loop = read_flat_rows_binary(arc.parts[5], group_tables, anims)
    return PlDatCharData(
        char_id=char_id,
        source="binary",
        spr_prm=list(spr_prm),
        char_tbl=char_tbl,
        group_tables=group_tables,
        anims=anims,
        frame_boxes=read_frame_boxes(arc.parts[6]),
        hit_data=read_hit_data(arc.parts[8]),
        path=p,
        rows=rows,
        start=start,
        loop=loop,
        image=bytes(arc.parts[5]),
    )


def _from_source(repo_root: Path, char_id: int) -> PlDatCharData:
    return from_char_data(char_id, c_data.load_character(repo_root, char_id))


def from_char_data(char_id: int, cd: c_data.CharSourceData) -> PlDatCharData:
    """Frame-data view of an in-memory `c_data.CharSourceData` (the editor's data, edits included).

    The frame boxes and hit rows are shared with `cd`, not copied, so a later edit shows in the view."""
    anims: Dict[Tuple[int, int], List[CGFrame]] = {}
    group_tables: Dict[int, List[int]] = {}
    # a sequence without END_OF_DATA runs into the next sequence of the C file, up to the next one a group table
    # points at (as `_read_frames` does with `limit` in the binary)
    seq_order = [n for kind, n in cd.decl_order if kind == "seq"]
    seq_pos = {n: i for i, n in enumerate(seq_order)}
    referenced = {s for t in cd.char_tbl if t in cd.group_tables for s in cd.group_tables[t] if s != "0"}

    def run(ssym: str) -> List[CGFrame]:
        out: List[CGFrame] = []
        i = seq_pos.get(ssym)
        cur = ssym
        while True:
            for fr in cd.sequences[cur].frames():
                out.append(fr)
                if fr.end & 0x80:
                    return out
            i = None if i is None else i + 1
            if i is None or i >= len(seq_order) or seq_order[i] in referenced or seq_order[i] not in cd.sequences:
                return out
            cur = seq_order[i]

    for g, tsym in enumerate(cd.char_tbl):
        if tsym == "0" or tsym not in cd.group_tables:
            continue
        group_tables[g] = [0] * len(cd.group_tables[tsym])
        for a, ssym in enumerate(cd.group_tables[tsym]):
            if ssym != "0" and ssym in cd.sequences:
                frames = run(ssym)
                if frames:
                    anims[(g, a)] = frames
    rows, start, loop = read_flat_rows_source(cd, anims)
    return PlDatCharData(
        char_id=char_id,
        source="source",
        spr_prm=list(cd.spr_prm),
        char_tbl=[],
        group_tables=group_tables,
        anims=anims,
        frame_boxes=cd.frame_boxes,
        hit_data=cd.hit_data,
        rows=rows,
        start=start,
        loop=loop,
    )


# ---------------------------------------------------------------------------
# Sequence timing (shared with the move editor's timing line)
# ---------------------------------------------------------------------------


@dataclass
class TimingResult:
    startup: Optional[int] = None  # 1-based tick of the first active frame; None if the sequence never attacks
    active: int = 0  # first to last active frame, gaps included
    active_hits: int = 0  # ticks of active frames only
    active_gaps: int = 0
    recovery: int = 0  # ticks after the last active frame
    total: int = 0
    last_active_end: int = 0  # ticks elapsed when the last active frame ends
    hit_tick: int = 0  # 1-based tick of the first frame of the last active run (where the last hit connects)
    run_count: int = 0  # contiguous active runs
    frame_count: int = 0
    hold_before_active: bool = False  # a hold sentinel (ctr 255) in the start-up: the length is code-defined
    hold_after_active: bool = False
    has_hold: bool = False
    recovery_legacy: int = 0  # the move editor's recovery: every non-active tick after the first active frame
    projectile: bool = False  # the hit comes from a spawned effect, so `active` is not the fighter's own
    chain_note: str = ""  # how a multi-state move was assembled (empty for a single state)
    rows: Tuple[Tuple[int, int, int], ...] = ()  # every animation row as (ticks, prm, end flag); `hit_stop_gain` walks it
    hit_row: int = -1  # the index in `rows` of the frame the last hit connects on
    flash_cite: str = ""  # the routine line that starts the super freeze, when the model took its call off (`flash_call`)
    eff_start: int = 0  # a projectile: the tick of its own animation the box shows on (1 is the spawn tick); 0 for any other move
    raw_recovery: Optional[int] = None  # a projectile: the fighter's total less the startup before the clamp at 0 (it can be negative); None: `recovery`
    # Part 5 of the character (`PlDatCharData.image`) and the offset in it of `rows[0]`, when `rows` is one animation read
    # from it: `hit_stop_gain` follows there a jump that leaves the animation's rows (a forward jump lands on the next
    # animation's first row, past the 4-byte loop word after the END row). None and -1 otherwise.
    image: Optional[bytes] = field(default=None, repr=False, compare=False)
    image_ofs: int = -1

    @property
    def is_attack(self) -> bool:
        return self.startup is not None

    @property
    def remaining(self) -> int:
        """Ticks the attacker still has when the last hit connects, counting the hit tick."""
        return self.total - self.hit_tick + 1 if self.hit_tick else 0


def frame_duration(fr: CGFrame, hold_dur: int = HOLD_DUR) -> Tuple[int, bool]:
    """(ticks, is_hold_sentinel) of one animation row."""
    c = fr.ctr & 0xFF
    if c == 0:
        return 0, False
    if c == 255:  # the C source writes it as -1; any other negative ctr is its unsigned value, as in PLXX_DAT.BIN
        return hold_dur, True
    return c, False


def frame_is_active(fr: CGFrame, frame_boxes: Sequence[FrameBox], count_atk_flag: bool = True) -> bool:
    """Whether the row shows an attack: its frame box has an attack box (or its animation flag says `ATK`, when
    `count_atk_flag`), and its flag is not `ATE`. The one test `compute_sequence_timing` and the routine run share."""
    fb = frame_boxes[fr.box] if 0 <= fr.box < len(frame_boxes) else FrameBox()
    # FRAME_BOX.atck_box2 is a signed Sint16: bit 15 (0x8000) marks a throw/proximity/counter box,
    # not an attack hitbox (src/hit.c:91 only checks atck_box2 > 0).
    atck2_signed = fb.atck_box2 - 0x10000 if fb.atck_box2 >= 0x8000 else fb.atck_box2
    has_hitbox = bool((fb.atck_box & BOX_MASK) or (atck2_signed > 0 and (atck2_signed & BOX_MASK)))
    if count_atk_flag and (fr.atck & ATK):
        has_hitbox = True
    return has_hitbox and not (fr.atck & ATE)


def compute_sequence_timing(
    frames: Sequence[CGFrame],
    frame_boxes: Sequence[FrameBox],
    hold_dur: int = HOLD_DUR,
    count_atk_flag: bool = True,
) -> TimingResult:
    """SF-convention timing of one animation (see the module docstring)."""
    res = TimingResult(frame_count=len(frames))
    active_list: List[Tuple[int, int, int]] = []  # (index, start tick, duration)
    holds: List[int] = []
    tick = 1
    seen_active = False
    res.rows = tuple((frame_duration(fr, hold_dur)[0], fr.prm, fr.end) for fr in frames)
    for i, fr in enumerate(frames):
        dur, hold = frame_duration(fr, hold_dur)
        if dur == 0:
            continue
        if frame_is_active(fr, frame_boxes, count_atk_flag):
            seen_active = True
            active_list.append((i, tick, dur))
        elif seen_active or fr.atck & ATE:
            res.recovery_legacy += dur
        if hold:
            holds.append(i)
        tick += dur
    res.total = tick - 1
    res.has_hold = bool(holds)
    if not active_list:
        return res
    res.startup = active_list[0][1]
    last_i, last_start, last_dur = active_list[-1]
    res.last_active_end = last_start + last_dur - 1
    res.active = res.last_active_end - res.startup + 1
    res.active_hits = sum(d for _, _, d in active_list)
    res.active_gaps = res.active - res.active_hits
    res.recovery = res.total - res.last_active_end
    runs = 1
    run_start = active_list[0][1]
    run_start_i = active_list[0][0]
    for (pi, ps, pd), (ci, cs, cd) in zip(active_list, active_list[1:]):
        if cs != ps + pd:
            runs += 1
            run_start = cs
            run_start_i = ci
    res.run_count = runs
    res.hit_tick = run_start
    res.hit_row = run_start_i
    first_i = active_list[0][0]
    res.hold_before_active = any(h < first_i for h in holds)
    res.hold_after_active = any(h > last_i for h in holds)
    return res


def _first_tick_spent(t: TimingResult) -> TimingResult:
    """`t` when the call that sets the animation also steps it: frame 0 keeps one call less, so it ends a tick sooner
    and every frame after it starts a tick sooner. A start-up past frame 0 and the total lose the tick, the recovery
    stays; an attack that starts on frame 0 starts on tick 1 still and is active one tick less. Left alone when frame 0
    is one call long and is the attack (it would not be seen at all)."""
    first = next((r[0] for r in t.rows if r[0]), 0)
    if t.startup is None or first == 0 or (t.startup == 1 and first == 1):
        return t
    out = _shifted(t, -1)
    out.startup = t.startup if t.startup == 1 else t.startup - 1
    if t.startup == 1:
        out.active = t.active - 1
        out.active_hits = t.active_hits - 1
        out.hit_tick = 1 if t.hit_tick == 1 else t.hit_tick - 1
    rows = list(t.rows)
    i = next(k for k, r in enumerate(rows) if r[0])
    rows[i] = (rows[i][0] - 1,) + tuple(rows[i][1:])
    out.rows = tuple(rows)
    return out


def _shifted(t: TimingResult, ticks: int) -> TimingResult:
    out = TimingResult(**{k: getattr(t, k) for k in t.__dataclass_fields__})
    if out.startup is not None:
        out.startup += ticks
    out.last_active_end += ticks
    out.hit_tick += ticks
    out.total += ticks
    out.frame_count = t.frame_count
    return out


@dataclass(frozen=True)
class SpawnHint:
    """What the character's code says about the tick a projectile move spawns its shot on (read from `src/s_plXX.c`
    by `code_timing`, or given by a move's `spawn` override with a `source`).

    * `step`: the init routine runs `pl_char_move` in the call that sets the animation, so every frame is reached one
      call sooner (and frame 0 is seen in that same call). A projectile's spawn tick takes it only when `flagged`: the
      code was seen to test a frame flag before it sets the shot (or a `signal` says what it waits for); a shot that leaves
      on a timer or in a later state's routine is left alone.
    * `rival`: the bits of the frame's `rival` high byte the move routine tests before it sets the shot; used when no
      frame has a `type` code.
    * `type_mask`: the bits of a frame's `type` the routine tests (`pl_w->cg_type & N`); 0: any non-zero value. With a
      mask the spawn frame is the first fighter frame with those bits, and when no fighter frame has them the code's
      test is not about these frames: the hint is not trusted for that move (no `step`, no `late`, the usual search).
    * `signal`: `"type_after_first"` (the routine takes frame 0's `type` as a duration and waits for the next one),
      `"rival"` (only the `rival` bits count), `"end"` (the shot leaves when the fighter's first animation ends), `"init"`
      (the init routine sets the shot, tick 1) or `"type"` (the usual search, trusted); empty means the usual `type` /
      `rival` search, trusted when the code is seen to test a flag.
    * `late`: the routine tests the flag before it runs `pl_char_move`, so it sees the frame one call later.
    * `delay`: calls the routine waits after the signal (a code timer or the next call), `0` when it spawns at once.
    * `step_state`: the `(group, anim)` the `step` is about (the first state the move sets); None: the move's first one.
    * `end_entered`: the fighter states the move's code is seen to enter because the animation before them ran out (the
      set sits in an `if( pl_char_move( .. ) < 0 )`); a state entered for another reason (a timer, a speed, a button)
      or not read is not in it. A quiet state before the attack gives its tick to the attack only through such a chain.
    * `eff_step`: `(group, anim, 1)` for each effect animation whose own init routine runs `pl_char_move` in the call
      that sets it (so the effect's frames are reached one call sooner, as for the fighter's `step`).
    """

    step: int = 0
    rival: int = 0
    signal: str = ""
    delay: int = 0
    late: int = 0
    flagged: bool = False
    step_state: Optional[Tuple[int, int]] = None
    eff_step: Tuple[Tuple[int, int, int], ...] = ()
    end_entered: Tuple[Tuple[int, int], ...] = ()
    type_mask: int = 0
    flag_field: str = ""  # "", "type", "flag1", "prm", "rival"
    flag_value: Optional[int] = None
    flag_prior: Tuple[Tuple[int, Optional[int]], ...] = ()


def _flash_match(flash: "FlashCall", f: CGFrame) -> bool:
    x = (f.prm if flash.flag == "prm" else f.ftype) & 0xFF
    if flash.value is not None:
        return x == flash.value & 0xFF
    return bool(x & flash.mask) if flash.mask else x != 0


def _flash_tick(flash: Optional["FlashCall"], laid, hold_dur: int) -> Optional[int]:
    """The model tick of the call that starts the super freeze, over `laid` (the fighter states the model lays end to
    end, frame 0 of the first on tick 1, before any step is taken off). `"type"`: the tick that loads the first frame
    whose code the routine tests. `"end_same"`: the first tick after the state ends (the call that sets the next one).
    None when the flash's state is not laid, a hold sentinel comes first, frame 0 already carries the code (the call
    that tests it is not read) or the trigger takes nothing off (`"end_next"`, see `flash_call`)."""
    if flash is None or flash.trigger not in ("type", "end_same"):
        return None
    start = 1
    for g, a, fr, t in laid:
        if (g, a) != flash.state:
            if t.has_hold:
                return None  # a hold before the flash's state: its tick depends on a button or a code timer
            start += t.total
            continue
        if flash.trigger == "end_same":
            return None if t.has_hold else start + t.total
        tick = start
        for f in fr:
            dur, hold = frame_duration(f, hold_dur)
            if hold:
                return None
            if dur and _flash_match(flash, f):
                return None if tick == start else tick
            tick += dur
        return None
    return None


def compute_move_timing(
    data: PlDatCharData,
    states: Sequence[Tuple[int, int, bool]],
    hold_dur: int = HOLD_DUR,
    has_hit: bool = False,
    spawn: Optional[SpawnHint] = None,
    flash: Optional["FlashCall"] = None,
) -> TimingResult:
    """Timing of a move that spans several animation states.

    `states` lists `(group, anim, effect)` in the order the move uses them (`effect` marks an animation played
    by a spawned projectile or effect object). The rule is deliberately conservative: it never sums states it
    cannot order.

    * The primary state is the first fighter (non-effect) state with an active frame. The fighter states
      directly before it that have no active frame and no hold sentinel are prepended; nothing is appended,
      so the recovery is the primary state's own.
    * With no active fighter state the move is a projectile: the startup is the tick that spawns the effect
      plus the effect's startup minus one. The spawn is the first fighter frame with `ftype & 0x80`, else the first
      with any `ftype`, else tick 1. `cg_type` is a code the character's own routine reads: Ryu's Hadouken and Morrigan's
      Soul Fist spawn on any non-zero value (`s_pl00.c:1052-1054`, `s_pl03.c:1481-1483`), another Morrigan shot
      on exactly 1 (`s_pl03.c:1927`). So no single bit is the signal; 0x80 is the one most characters use and
      wins when present. When the hint is `flagged` and carries a `type_mask` (the routine tests `cg_type & N`), the
      spawn is the first fighter frame with `ftype & N` instead; if no fighter frame has those bits, the code's test is
      not about these frames and the hint is not trusted for that move: the search and the result are those of a hint
      that is not `flagged` (no `step`, no `late`). The projectile's hit is its first active tick, `active` is not defined (`projectile` is set) and the
      fighter keeps recovering for the rest of its own states. A projectile's animation usually has no attack
      box (its hit box comes from the hit row's `range_box`), so with `has_hit` set the first effect state
      with frames counts as the projectile and is active from its first tick.
    * A hold sentinel before the active frame leaves the startup code-defined (`hold_before_active`).
    * `flash` is the call that starts the move's super freeze (`flash_call`). The frame meter does not count that
      call (`src/pl_sub.c:1553-1556` sets the flags in it, `ports/port/training/frame_meter.c:103-108` skips such a
      frame), so when it comes strictly before the first active tick (or the spawn tick) the startup and the total lose
      one tick; the recovery and the advantage stay.
    """
    fighter = []
    effects = []
    for g, a, eff in states:
        fr = data.frames(g, a)
        if not fr:
            continue
        t = compute_sequence_timing(fr, data.frame_boxes, hold_dur, count_atk_flag=False)
        (effects if eff else fighter).append((g, a, fr, t))

    prim = next((k for k, item in enumerate(fighter) if item[3].is_attack), None)
    if prim is not None:
        k = prim - 1
        pre = []
        stopped_on_hold = False
        while k >= 0 and not fighter[k][3].is_attack:
            if fighter[k][3].has_hold:
                stopped_on_hold = True
                break
            pre.insert(0, fighter[k])
            k -= 1
        shift = sum(item[3].total for item in pre)
        # the init routine of the move's first state already ran its first tick: every frame starts one call sooner
        stepped = bool(
            spawn is not None and spawn.step and fighter and spawn.step_state in (None, (fighter[0][0], fighter[0][1]))
        )
        chain = [(g, a) for g, a, _, _ in pre[1:] + [fighter[prim]]]
        reduced = (
            stepped
            and pre
            and k < 0
            and not stopped_on_hold
            and shift > 1
            and all(s in spawn.end_entered for s in chain)
        )
        if reduced:
            shift -= 1  # a quiet state before the attack loses the tick, and each state after it follows it when it ends
        t = _shifted(fighter[prim][3], shift)
        g0, a0, fr0, _ = fighter[prim]
        if data.image is not None and fr0 and fr0[0].kind != "EF_FRAME" and g0 in data.group_tables:
            t.image, t.image_ofs = data.image, data.group_tables[g0][a0]
        spent = False
        if stepped and prim == 0:
            whole, t = t, _first_tick_spent(t)
            spent = t is not whole
        ft = None if stopped_on_hold else _flash_tick(flash, pre + [fighter[prim]], hold_dur)
        if ft is not None and ft > 1 and (reduced or spent):
            ft -= 1  # the init routine's step moves every tick after the first one call sooner
        if ft is not None and t.startup is not None and ft < t.startup and not t.hold_before_active:
            t = _shifted(t, -1)
            t.flash_cite = flash.cite  # type: ignore[union-attr]
        if stopped_on_hold:
            t.hold_before_active = True
        if pre:
            t.chain_note = "+".join(f"{g}:{a}" for g, a, _, _ in pre + [fighter[prim]])
        return t

    eff = next((item for item in effects if item[3].is_attack), None)
    if eff is None and has_hit and effects:
        eff = effects[0]
    if eff is None:
        total = sum(item[3].total for item in fighter)
        return TimingResult(
            total=total,
            frame_count=sum(item[3].frame_count for item in fighter),
            has_hold=any(item[3].has_hold for item in fighter),
        )
    # projectile: find the spawn tick in the fighter's own states
    hold = any(item[3].has_hold for item in fighter)

    hint = spawn or SpawnHint()
    trusted = hint.flagged
    step = hint.step if hint.flagged or hint.signal else 0

    def first_tick(signal, skip: int = 0) -> Optional[int]:
        elapsed = 0
        for _, _, fr, t in fighter:
            tick = 1
            for f in fr:
                dur, _ = frame_duration(f, hold_dur)
                if dur and signal(f):
                    if skip <= 0:
                        return elapsed + tick
                    skip -= 1
                tick += dur
            elapsed += t.total
        return None

    if hint.signal == "init":
        spawn_tick = 1  # the routine sets the shot in the call that starts the move
    else:
        if hint.signal == "end":
            found = fighter[0][3].total + 1 if fighter else None
        elif hint.signal == "type_after_first":
            found = first_tick(lambda f: f.ftype, skip=1)
        elif hint.signal == "rival":
            found = first_tick(lambda f: f.rival & hint.rival)
        else:
            found = None
            if hint.flagged and (hint.type_mask or hint.flag_field or hint.flag_value is not None or hint.flag_prior):
                def _flag_match(v: int, mask: int, val: Optional[int]) -> bool:
                    if val is not None:
                        return (v & 0xFF) == (val & 0xFF)
                    return bool(v & mask) if mask else bool(v & 0xFF)

                def _field_of(f: CGFrame, kind: str) -> int:
                    if kind == "flag1":
                        return f.flag1 & 0xFF
                    if kind == "prm":
                        return f.prm & 0xFF
                    if kind == "rival":
                        return (f.rival >> 8) & 0xFF
                    return f.ftype & 0xFF

                stage = 0
                elapsed = 0
                kind = hint.flag_field or "type"
                for _, _, fr, t in fighter:
                    tick = 1
                    for f in fr:
                        dur, _ = frame_duration(f, hold_dur)
                        if dur:
                            if stage < len(hint.flag_prior):
                                if _flag_match(f.ftype, *hint.flag_prior[stage]):
                                    stage += 1
                            elif _flag_match(_field_of(f, kind), hint.type_mask, hint.flag_value):
                                found = elapsed + tick
                                break
                        tick += dur
                    if found is not None:
                        break
                    elapsed += t.total
                trusted = found is not None  # no frame matches the tested flag: the flag is not about these frames
            if found is None:
                found = first_tick(lambda f: f.ftype & 0x80)
            if found is None:
                found = first_tick(lambda f: f.ftype)
            if found is None and hint.rival:
                found = first_tick(lambda f: f.rival & hint.rival)
        # the routine first looks at the frame in the call after `pl_char_set`, unless the init routine stepped
        step = hint.step if trusted or hint.signal else 0
        spawn_tick = 1 if found is None else max(found, 2) - step + (hint.late if trusted else 0) + hint.delay
    fighter_total = sum(item[3].total for item in fighter) - step
    eff_start = eff[3].startup or 1
    if any(e[:2] == (eff[0], eff[1]) and e[2] for e in hint.eff_step) and eff_start > 1:
        eff_start -= 1  # the effect's own init routine already ran its animation's first tick
    startup = spawn_tick + eff_start - 1
    ft = _flash_tick(flash, fighter, hold_dur)
    flash_cite = ""
    if ft is not None and ft - step < spawn_tick:
        startup -= 1  # the meter does not count the call that starts the super freeze
        fighter_total -= 1
        flash_cite = flash.cite  # type: ignore[union-attr]
    out = TimingResult(
        eff_start=eff_start,
        startup=startup,
        active=0,
        recovery=max(0, fighter_total - startup),
        raw_recovery=fighter_total - startup,
        total=max(fighter_total, startup),
        last_active_end=startup,
        hit_tick=startup,
        run_count=1,
        frame_count=sum(item[3].frame_count for item in fighter),
        has_hold=hold,
        projectile=True,
        chain_note=f"spawn@{spawn_tick}+{eff[0]}:{eff[1]}",
        flash_cite=flash_cite,
    )
    return out


# ---------------------------------------------------------------------------
# Invincibility: frames with no hurtbox
# ---------------------------------------------------------------------------


def _body_free(fb: FrameBox) -> bool:
    """True when all four hurtbox slots are empty: nothing can hit the fighter (src/hit.c:104-122)."""
    return not any((b & BOX_MASK) for b in (fb.body_box0, fb.body_box1, fb.body_box2, fb.body_box3))


def move_chain(data: PlDatCharData, states: Sequence[Tuple[int, int, bool]], hold_dur: int = HOLD_DUR) -> List[Tuple[int, int]]:
    """The fighter states, in order, that `compute_move_timing` puts on the move's clock: the primary state (the
    first with an active frame) and the quiet states right before it; with no attack, all of the fighter's states."""
    fighter = []
    for g, a, eff in states:
        fr = data.frames(g, a)
        if fr and not eff:
            fighter.append((g, a, compute_sequence_timing(fr, data.frame_boxes, hold_dur, count_atk_flag=False)))
    prim = next((k for k, item in enumerate(fighter) if item[2].is_attack), None)
    if prim is None:
        return [(g, a) for g, a, _ in fighter]
    k = prim - 1
    pre: List[Tuple[int, int]] = []
    while k >= 0 and not fighter[k][2].is_attack and not fighter[k][2].has_hold:
        pre.insert(0, (fighter[k][0], fighter[k][1]))
        k -= 1
    return pre + [(fighter[prim][0], fighter[prim][1])]


def invuln_spans(data: PlDatCharData, states: Sequence[Tuple[int, int, bool]], hold_dur: int = HOLD_DUR) -> List[Tuple[int, int]]:
    """Inclusive 1-based `(first, last)` tick spans of the move in which the fighter has no hurtbox."""
    spans: List[Tuple[int, int]] = []
    tick = 1
    for g, a in move_chain(data, states, hold_dur):
        for fr in data.frames(g, a):
            dur, _ = frame_duration(fr, hold_dur)
            fb = data.frame_boxes[fr.box] if 0 <= fr.box < len(data.frame_boxes) else FrameBox()
            if _body_free(fb) and dur > 0:
                if spans and spans[-1][1] == tick - 1:
                    spans[-1] = (spans[-1][0], tick + dur - 1)
                else:
                    spans.append((tick, tick + dur - 1))
            tick += dur
    return spans


def invuln_label(spans: Sequence[Tuple[int, int]]) -> str:
    """`Invuln:1-13F`, or `Invuln:1-7F;12-20F` for several spans (`;` keeps the property list's commas free)."""
    if not spans:
        return ""
    return "Invuln:" + ";".join(f"{a}F" if a == b else f"{a}-{b}F" for a, b in spans)


# ---------------------------------------------------------------------------
# Code-level defence: armour and a cleared dm_flag
# ---------------------------------------------------------------------------

_FUNC_HEAD_RE = re.compile(r"^(?:static\s+)?(?:void|int|Uint\d+|Sint\d+)\s+(\w+)\s*\([^)]*\)\s*\{", re.M)
_ARMOR_SET_RE = re.compile(r"\b(?:pl_w|em_w)\s*->\s*armor_flag\s*(?:\|=|=)\s*(?!0\b)(ARMOR_\w+|\d+)")
_DM_CLEAR_RE = re.compile(r"\bdm_flag\s*=\s*0\s*;")


def _function_bodies(src: str) -> Dict[str, str]:
    out: Dict[str, str] = {}
    for m in _FUNC_HEAD_RE.finditer(src):
        depth, i = 1, m.end()
        while depth and i < len(src):
            depth += {"{": 1, "}": -1}.get(src[i], 0)
            i += 1
        out[m.group(1)] = src[m.end() : i]
    return out


def code_defense(repo_root: Path, char_id: int, depth: int = 3) -> Dict[str, List[str]]:
    """{move macro: ["Armor", "NoHurt"]}: what the move's own code sets, read from the routine the special-move table
    runs for it (`plXX_sp_atck`) and from the routines it calls, up to `depth` calls down. `Armor` is an
    `armor_flag` set to a non-zero value; `NoHurt` a `dm_flag = 0` (nothing can hit the fighter)."""
    p = repo_root / "src" / f"s_pl{char_id:02x}.c"
    d = repo_root / "include" / f"pl{char_id:02x}_def.h"
    if not p.exists() or not d.exists():
        return {}
    src = p.read_text(encoding="latin-1")
    funcs = _function_bodies(src)
    table = _c_function_body(src, "pl%02x_sp_atck" % char_id) or ""
    tm = re.search(r"pl_sp_tbl\s*\[[^\]]*\][^=]*=\s*\{([^}]*)\}", table)
    if not tm:
        return {}
    entries = [e.strip() for e in tm.group(1).split(",") if e.strip()]
    values: Dict[int, List[str]] = {}
    for line in d.read_text(encoding="utf-8", errors="replace").splitlines():
        m = re.match(r"^\s*#\s*define\s+(pl%02x_sp_\w+)\s+(0x[0-9a-fA-F]+|\d+)" % char_id, line)
        if m:
            values.setdefault(int(m.group(2), 0), []).append(m.group(1))
    out: Dict[str, List[str]] = {}
    for idx, fname in enumerate(entries):
        flags: List[str] = []
        seen = set()
        frontier = [fname]
        for _ in range(depth + 1):
            nxt: List[str] = []
            for f in frontier:
                if f in seen or f not in funcs:
                    continue
                seen.add(f)
                body = funcs[f]
                if _ARMOR_SET_RE.search(body) and "Armor" not in flags:
                    flags.append("Armor")
                if _DM_CLEAR_RE.search(body) and "NoHurt" not in flags:
                    flags.append("NoHurt")
                nxt += [n for n in re.findall(r"\b([A-Za-z_]\w*)\b", body) if n in funcs and n not in seen]
            frontier = nxt
        if flags:
            for macro in values.get(idx, []):
                out[macro] = flags
    return out


# ---------------------------------------------------------------------------
# Advantage, reactions, properties
# ---------------------------------------------------------------------------

REACTION_TAGS: Dict[int, str] = {
    1: "Launch",
    7: "Launch",
    2: "KD",
    4: "KD",
    8: "KD",
    15: "KD",
    17: "KD",
    18: "KD",
    21: "HKD",
    12: "Snap",
    3: "Dizzy",
    16: "Dizzy",
    9: "Freeze",
    10: "Wall",
    11: "Bound",
}


def dm_no_of(hit: HitData) -> int:
    return hit.damage_type & DM_NO_MASK


def reaction_tag(hit: HitData) -> Optional[str]:
    """None for a plain ground hitstun (dm_no 0), else the reaction label."""
    dm = dm_no_of(hit)
    if dm == 0:
        return None
    return REACTION_TAGS.get(dm, f"DM{dm}")


# Ticks the defender is stunned before its Char_Damage animation starts to count down, by `dm_no`.
# `pl_dmg.c:314` zeroes `routine_2` on every hit, and the first `pl_dm_move` tick (`pl_dm.c:259-265`,
# `dm_zuri_move`, the routine of `dm_no` 0 and 13: `pl_dm.c:246-247`) only does `routine_2++` and clears the
# vertical speed, without `pl_char_move`. A ground hit therefore stuns for the animation's duration plus 1.
# `dm_zuri` (`pl_dmg.c:1226`) resets `dm_no` to 0, so 13 takes the same path, but `reaction_tag` reports it as
# "DM13" and no move uses it. Every other `dm_no` has its own routine (`dm_buttobi_move`, `dm_piyo_move`, ...)
# and is reported as a tag, never as a number, so none of them has the tick here. Block stun counts down
# `guard_timer` (`pl_main.c:951`), which has no init tick.
DM_ZURI_INIT_TICKS: Dict[int, int] = {0: 1, 13: 1}


def damage_anim_no(hit: HitData, crouching: bool = False) -> int:
    """The Char_Damage animation `pl_dmg.c dm_char_set` picks for a ground hit."""
    lv = hit.damage_kind & K_LV_MASK
    if crouching:
        no = 6
    else:
        no = 3
        if not (hit.damage_kind & K_LOW) and lv:
            no = 0
    if lv:
        if lv == 0x30:
            no += 2
        elif lv == 0x20:
            no += 1
    else:
        if hit.power >= 5:
            no += 1
        if hit.power >= 12:
            no += 1
    return no


def damage_durations(data: PlDatCharData) -> Dict[int, int]:
    """Duration in ticks of each Char_Damage animation (the reference defender's hitstun)."""
    out: Dict[int, int] = {}
    for (g, a), frames in data.anims.items():
        if g == GROUP_DAMAGE:
            out[a] = sum(frame_duration(f)[0] for f in frames)
    return out


FRAME_JUMP_BIT = 0x80  # bit 7 of a frame's prm: `pl_frame_jump` runs the animation during hit stop (see `hit_stop_gain`)
FRAME_JUMP_FWD = 0x40  # bit 6 as well: the jump goes forward `(prm & 0x3f) * 4` bytes
END_OF_ANIM = 0x80  # a frame's end flag: `pl_char_move` goes on from `loop_ofs`
_JUMP_TICKS_CAP = 4000  # a run to the end flag longer than this is a loop the hit stop has made: not followed


class _JumpLost(Exception):
    """The run left what the rows (or the image) can show: a jump that a table without the image has no row for (every
    forward jump, which lands on the next animation's first row past the 4-byte loop word, and a jump back before row 0),
    a row out of range, or no end flag at all."""


class _JumpEnd(_JumpLost):
    """The run passed the end flag inside the hit stop."""


class _Anim:
    """The work's copy of the current row (`cg_prm`, `cg_ctr`, the end flag) and `cg_adrs`, stepped as `pl_char_move` and
    `pl_frame_jump` step it. `pos` counts bytes from `rows[0]`; a row is read from `image` at `ofs + pos` when the image is
    given, else from `rows` where `pos` is a whole row."""

    def __init__(self, rows, image, ofs, row, left):
        self.rows, self.image, self.ofs = rows, image, ofs
        self.pos = row * CG_FRAME_SIZE
        self.prm, _, self.end = self._row(self.pos)
        self.ctr = left & 0xFF

    def _row(self, pos):
        if self.image is not None:
            at = self.ofs + pos
            if at < 0 or at + CG_FRAME_SIZE > len(self.image):
                raise _JumpLost
            prm, ctr, end = self.image[at], self.image[at + 2], self.image[at + 3]
            return prm, ctr, end
        k, rest = divmod(pos, CG_FRAME_SIZE)
        if rest or not 0 <= k < len(self.rows):
            raise _JumpLost
        r = self.rows[k]
        return r[1] & 0xFF, r[0] & 0xFF, r[2] & 0xFF

    def load(self, pos):
        self.pos = pos
        self.prm, self.ctr, self.end = self._row(pos)

    def char_move(self, in_stop):
        """`pl_char_move` (`pl_char.c:97-111`): True where it passes the end flag. Inside the hit stop that is a loop the
        table does not follow."""
        self.ctr = (self.ctr - 1) & 0xFF
        while not self.ctr:
            if self.end & END_OF_ANIM:
                if in_stop:
                    raise _JumpEnd
                return True
            self.load(self.pos + CG_FRAME_SIZE)
        return False

    def frame_jump(self):
        """`pl_frame_jump` (`pl_sub.c:1591-1613`). `c` is a Uint8 and `cg_prm` a Sint8 (`include/pl_work.h:111`), so the
        test `c == pl_w->cg_prm` (`pl_sub.c:1600`) never holds once bit 7 is set: every call that passes the sign test
        (`pl_sub.c:1597`) goes on to the jump."""
        c = self.prm
        if not c & FRAME_JUMP_BIT:
            return
        p = self.pos
        self.char_move(True)
        if not c & FRAME_JUMP_FWD:
            c &= 15
            if not c:
                return
            p -= (c - 1) * CG_FRAME_SIZE
        else:
            p += (c & 0x3F) * 4
        self.load(p)
        self.ctr = (self.ctr + 1) & 0xFF
        self.char_move(True)

    def ticks_to_end(self):
        n = 0
        while not self.char_move(False):
            n += 1
            if n > _JUMP_TICKS_CAP:
                raise _JumpLost
        return n


def hit_stop_gain(
    rows: Sequence[Tuple[int, int, int]], hit_row: int, stop: int, image: Optional[bytes] = None, image_ofs: int = -1
) -> int:
    """Ticks the attacker's recovery shrinks by while the hit stop runs: the animation does not stand still in it.

    Every tick of a fighter's hit stop `pl_main.c:259-265` calls `pl_frame_jump` (`pl_sub.c:1591-1613`). With bit 7 of the
    current frame's prm clear it returns at once. Otherwise it steps the animation one tick (`pl_char_move`,
    `pl_char.c:97-111`: `ctr--`, and on to the next row with ticks at 0), then compares the prm it saved, a Uint8, with
    `cg_prm`, a Sint8 (`include/pl_work.h:111`): 0x80..0xFF never equals -128..-1, so the code always goes on. With bit 6
    clear and the low nibble N 0 it stops there, so a 0x80 frame steps once per tick. A frame 0x8N (N = 1..15) reloads the
    row N - 1 rows above the one it was on with ctr + 1 and steps again: 0x81 holds its row at its full ticks, and 0x82
    goes back one row on each tick on which it is the current row. A frame with bit 6 jumps forward (prm & 0x3f) * 4
    bytes and steps there. In the data that lands on the first row of the next animation: the jumping animation ends with
    its END row and a 4-byte loop word, so the target is N * 20 + 4 bytes on, past that word.

    `rows` is `(ticks, prm, end flag)` of the animation's rows and `hit_row` the row the hit connects on, its ticks the ones
    the row has left at the hit tick. `image` is Part 5 with `rows[0]` at `image_ofs` (`TimingResult.image`): the run reads
    the bytes there, so a jump out of the animation's rows is followed, and the gain is the free ticks to the end flag
    without the stop less those with it. Without the image (the rows-only fallback) the run refuses a jump that lands where
    the table has no row, which is every forward jump and a jump back before row 0: the animation stands where it was
    before that tick, as the old model did, and the gain is what it stepped until then. A run that passes the end flag
    inside the stop (the routine then times the move, not the table) gives 0."""
    if not 0 <= hit_row < len(rows) or stop <= 0:
        return 0
    left = rows[hit_row][0]
    if image is not None and image_ofs >= 0:
        try:
            free = _Anim(rows, image, image_ofs, hit_row, left).ticks_to_end()
            a = _Anim(rows, image, image_ofs, hit_row, left)
            for _ in range(stop):
                a.frame_jump()
            return free - a.ticks_to_end()
        except _JumpEnd:
            return 0
        except _JumpLost:
            pass
    a = _Anim(rows, None, 0, hit_row, left)
    for _ in range(stop):
        keep = (a.pos, a.prm, a.ctr, a.end)
        try:
            a.frame_jump()
        except _JumpEnd:
            return 0
        except _JumpLost:
            a.pos, a.prm, a.ctr, a.end = keep  # the jump lands where the table has no row: the animation stands from here
            break
    k = a.pos // CG_FRAME_SIZE
    before = left + sum(r[0] for r in rows[hit_row + 1:])
    after = a.ctr + sum(r[0] for r in rows[k + 1:])
    return before - after


def format_signed(v: int) -> str:
    return f"+{v}" if v >= 0 else str(v)


@dataclass
class Advantage:
    blockstun: Optional[int]
    hitstun: Optional[int]
    on_block: str
    on_hit: str
    reaction: Optional[str]


def row_starts(timing: TimingResult) -> Optional[List[int]]:
    """The 1-based tick each row of `timing.rows` starts on, counted from the row the timing's own hit is on; None when
    the timing has no such row (a projectile, a counted loop)."""
    if not 0 <= timing.hit_row < len(timing.rows) or not timing.hit_tick:
        return None
    ticks = [r[0] for r in timing.rows]
    base = timing.hit_tick - sum(ticks[: timing.hit_row])
    out, t = [], base
    for d in ticks:
        out.append(t)
        t += d
    return out


# The reaction the harness reports for a pass, first match wins: any hit of the pass counts (`tm_reaction`,
# `ports/port/training/training_measure.c:1159-1170`).
HARNESS_REACTION_ORDER: Tuple[str, ...] = ("HKD", "Snap", "Dizzy", "Freeze", "KD", "Launch")


def compute_advantage(
    timing: TimingResult,
    hit: Optional[HitData],
    ref_damage: Dict[int, int],
    hit_tick: Optional[int] = None,
    hit_row: Optional[int] = None,
    other_hits: Sequence[HitData] = (),
    shot: Optional["ShotHit"] = None,
    stop_steps: bool = True,
) -> Advantage:
    """On-block and on-hit advantage of the last hit (see the module docstring).

    `hit_tick` puts the last hit on another tick than the timing's own. Without `hit_row` the animation stands still in
    the hit stop from there. With `hit_row`, the index in `timing.rows` of the row the hit connects on, the hit stop steps
    the animation from that tick (`hit_stop_gain` on the ticks the row has left). `other_hits` are the move's other hits
    of the pass: the harness reports a reaction of any hit of the pass (`HARNESS_REACTION_ORDER`), so the first one of
    them in that order is the hit column.

    `shot` is what the routines of a projectile say about its hit (`shot_hit.ShotHit`), used only when the timing is a
    projectile's. A shot whose owner is not in the hit stop (`owner_stop` False) leaves the owner recovering while the
    defender stands frozen, so the hit stop comes off `remaining`. A shot whose box shows one tick before the hit check
    can see it (`lag` 1) hits that much later, which comes off `remaining` too. A None field changes nothing.

    `stop_steps` False: the move's routine clears `cg_prm` before the hit stop starts (`rearm.normal_prm_clear`), so the
    animation stands still in it and `hit_stop_gain` is not taken."""
    if hit is None or not timing.is_attack:
        return Advantage(None, None, "-", "-", None)
    ht = hit_tick if hit_tick else timing.hit_tick
    remaining = timing.total - ht + 1
    if shot is not None and timing.projectile:
        if shot.owner_stop is False:
            remaining -= hit.hit_stop
        if shot.lag:
            remaining -= shot.lag
        if shot.rearm_hits and shot.rearm_hits > 1:
            step = max(shot.rearm_period or 0, hit.hit_stop) if shot.rearm_pre_dec else (hit.hit_stop + 1)
            remaining -= (shot.rearm_hits - 1) * step
    if not stop_steps:
        pass
    elif not hit_tick:  # the animation goes on in the hit stop (`hit_stop_gain`)
        remaining -= hit_stop_gain(timing.rows, timing.hit_row, hit.hit_stop, timing.image, timing.image_ofs)
    elif hit_row is not None:
        starts = row_starts(timing)
        if starts is not None and 0 <= hit_row < len(starts):
            rows = list(timing.rows)
            left = starts[hit_row] + rows[hit_row][0] - hit_tick
            if left > 0:
                rows[hit_row] = (left,) + tuple(rows[hit_row][1:])
                remaining -= hit_stop_gain(rows, hit_row, hit.hit_stop, timing.image, timing.image_ofs)
    phys = compute_move_physics(
        hit.damage, hit.damage_type, hit.atck_kind, hit.damage_kind, hit.vector, hit.power, hit.guard_time, hit.shc, hit.hit_flag
    )
    blockstun = phys.blockstun_frames
    on_block = "-" if (hit.atck_kind & 0x0F) == A_GUARD_NG else format_signed(blockstun - remaining)
    tag = reaction_tag(hit)
    tags = {reaction_tag(h) for h in other_hits if h is not None} | {tag}
    tag = next((t for t in HARNESS_REACTION_ORDER if t in tags), tag)
    hitstun: Optional[int] = None
    if tag is None:
        anim = ref_damage.get(damage_anim_no(hit))
        hitstun = None if anim is None else anim + DM_ZURI_INIT_TICKS[dm_no_of(hit)]
        on_hit = format_signed(hitstun - remaining) if hitstun is not None else "-"
    else:
        on_hit = tag
    return Advantage(blockstun, hitstun, on_block, on_hit, tag)


def derive_properties(char_id: int, atck_no: int, hit: Optional[HitData], bounce_rules: Sequence = ()) -> List[str]:
    """Properties the data itself shows (HitData flags and the bounce-rule table)."""
    props: List[str] = []
    if hit is not None:
        guard = hit.atck_kind & 0x0F
        if guard == A_HI:
            props.append("Overhead")
        elif guard == A_LO:
            props.append("Low")
        elif guard == A_GUARD_NG:
            props.append("Unblockable")
        if hit.hit_flag & BLACK_COMBO:
            props.append("Launcher")
        if hit.hit_flag & AERIAL_FINISH:
            props.append("Air Finisher")
        dm = dm_no_of(hit)
        if dm == 21:
            props.append("Hard KD")
        elif dm in (2, 4, 8, 15, 17, 18):
            props.append("Soft KD")
    for r in bounce_rules:
        if r.pl_type == char_id and r.atck_no == atck_no:
            tag = "Ground Bounce" if r.prop in (1, 2) else "Wall Bounce" if r.prop in (3, 4) else ""
            if tag and tag not in props:
                props.append(tag)
    return props


# ---------------------------------------------------------------------------
# Assists (alpha / beta / gamma)
# ---------------------------------------------------------------------------

ASSIST_NAMES = ("alpha", "beta", "gamma")


def _tools_dir() -> Path:
    return Path(__file__).resolve().parent.parent


@dataclass
class AssistInfo:
    """One assist slot of a character, read from the game's source."""

    slot: str  # alpha | beta | gamma
    macro: str  # the move the partner does (pl_sp_type)
    name: str
    level: Optional[int] = None  # atck_level: 0 light, 1 heavy
    kind: str = ""  # the select screen's assist type ("Anti-air", "Projectile", ...)
    thc_macros: List[str] = field(default_factory=list)  # the hypers the partner does in a team hyper combo
    thc: str = ""  # their names, joined with " / "
    offset: Optional[int] = None  # how far in front (+) or behind (-) the partner lands (change_in_ofs_tbl)
    # The same slot as a variable counter (`plXX_sp_zero`, `pl_main.c` act_change_zero_move). Empty when the
    # character has no such routine. For 25 characters it is not the assist's move.
    counter_macro: str = ""
    counter_name: str = ""
    counter_level: Optional[int] = None

    @property
    def strength(self) -> str:
        return {0: "L", 1: "H"}.get(self.level, "") if self.level is not None else ""

    @property
    def counter_strength(self) -> str:
        return {0: "L", 1: "H"}.get(self.counter_level, "") if self.counter_level is not None else ""

    @property
    def counter_differs(self) -> bool:
        """True when the counter is not a copy of the assist for this slot (another move or another strength)."""
        return bool(self.counter_macro) and (self.counter_macro, self.counter_level) != (self.macro, self.level)


_PERSONAL_EVENT_RE = re.compile(
    r"\bcase\s+(\d+)\s*:|\bpl_sp_type\s*=\s*(\w+)|\batck_level\s*=\s*(\d+)|\b(break)\s*;|\bdefault\s*:"
)


def _c_function_span(src: str, name: str) -> Optional[Tuple[int, int]]:
    """(start, end) of a `void name(...)` function's body in `src`: just after its `{`, just after its `}`."""
    m = re.search(r"\bvoid\s*%s\s*\([^)]*\)\s*\{" % re.escape(name), src)
    if not m:
        return None
    depth, i = 1, m.end()
    while depth and i < len(src):
        depth += {"{": 1, "}": -1}.get(src[i], 0)
        i += 1
    return m.end(), i


def _c_function_body(src: str, name: str) -> Optional[str]:
    span = _c_function_span(src, name)
    return src[span[0] : span[1]] if span else None


def _brace_text(text: str, start: int) -> str:
    """The text inside the braces that open at `start` (the index of the `{`)."""
    depth, i = 0, start
    while i < len(text):
        depth += {"{": 1, "}": -1}.get(text[i], 0)
        i += 1
        if depth == 0:
            break
    return text[start + 1 : i - 1]


@dataclass
class PersonalSite:
    """Where a `sp_assist` / `sp_unison` routine names the move and strength of one `pl_personal` slot.

    The spans are (start, end) offsets of the macro name and of the strength digits in the text the routine
    was parsed from. Slots that share one assignment (`case 1: case 2:`, or a single `atck_level` after the
    switch) have the same span."""

    macro: str
    macro_span: Tuple[int, int]
    level: Optional[int] = None
    level_span: Optional[Tuple[int, int]] = None


def _personal_sites(body: str, char_id: int) -> Dict[int, PersonalSite]:
    """pl_personal -> PersonalSite from a `sp_assist` / `sp_unison` routine (the text of `_c_function_body`).

    Two layouts exist: `switch( pl_w->pl_personal )` (cases may fall through, `atck_level` may follow the
    switch) and a static table indexed by `pl_personal` (`{ move, level }` pairs, or bare moves).
    """
    pre = r"pl%02x_sp_\w+" % char_id
    tm = re.search(r"static\s+Uint8\s+\w+\s*\[[^\]]*\](?:\s*\[\s*\d+\s*\])?\s*=\s*\{", body)
    if tm:
        base = tm.end()
        inner = _brace_text(body, tm.end() - 1)
        pairs = list(re.finditer(r"\{\s*(%s)\s*,\s*(\d+)\s*\}" % pre, inner))
        if pairs:
            return {
                i: PersonalSite(
                    m.group(1),
                    (base + m.start(1), base + m.end(1)),
                    int(m.group(2)),
                    (base + m.start(2), base + m.end(2)),
                )
                for i, m in enumerate(pairs)
            }
        macros = list(re.finditer(r"\b(%s)\b" % pre, inner))
        return {i: PersonalSite(m.group(1), (base + m.start(1), base + m.end(1))) for i, m in enumerate(macros)}
    # slot -> [macro, macro span, level, level span]
    out: Dict[int, list] = {}
    pending: List[int] = []
    closed = True
    glob_level: Optional[int] = None
    glob_span: Optional[Tuple[int, int]] = None
    for m in _PERSONAL_EVENT_RE.finditer(body):
        if m.group(1) is not None:
            if closed:
                pending, closed = [], False
            pending.append(int(m.group(1)))
        elif m.group(2) is not None:
            for n in pending:
                cur = out.setdefault(n, ["", (0, 0), None, None])
                cur[0], cur[1] = m.group(2), m.span(2)
        elif m.group(3) is not None:
            if closed or not pending:
                glob_level, glob_span = int(m.group(3)), m.span(3)
            else:
                for n in pending:
                    cur = out.setdefault(n, ["", (0, 0), None, None])
                    cur[2], cur[3] = int(m.group(3)), m.span(3)
        elif m.group(4):
            closed = True
    if out:
        return {
            n: PersonalSite(
                mac,
                mspan,
                lv if lv is not None else glob_level,
                lspan if lv is not None else glob_span,
            )
            for n, (mac, mspan, lv, lspan) in out.items()
            if mac
        }
    mm = re.search(r"pl_sp_type\s*=\s*(%s)" % pre, body)
    if mm:  # one move for every slot (no switch)
        lv = re.search(r"atck_level\s*=\s*(\d+)", body)
        return {
            i: PersonalSite(
                mm.group(1),
                mm.span(1),
                int(lv.group(1)) if lv else None,
                lv.span(1) if lv else None,
            )
            for i in range(3)
        }
    return {}


def _personal_moves(body: str, char_id: int) -> Dict[int, Tuple[str, Optional[int]]]:
    """pl_personal -> (move macro, atck_level) from a `sp_assist` / `sp_unison` routine."""
    return {n: (s.macro, s.level) for n, s in _personal_sites(body, char_id).items()}


_SEL_TYPE_CACHE: Dict[str, object] = {}


def _assist_types(repo_root: Path) -> Tuple[List[int], List[str]]:
    """(sel_glow_step_tbl flattened, sel_type_name) from src/sel_light.c and src/sel_label.c."""
    key = str(repo_root)
    if key not in _SEL_TYPE_CACHE:
        light = (repo_root / "src" / "sel_light.c").read_text(encoding="latin-1")
        m = re.search(r"sel_glow_step_tbl\s*\[\s*\d+\s*\]\s*\[\s*3\s*\]\s*=\s*\{", light)
        steps = [int(x) for x in re.findall(r"-?\d+", _brace_text(light, m.end() - 1))] if m else []
        label = (repo_root / "src" / "sel_label.c").read_text(encoding="latin-1")
        m = re.search(r"sel_type_name\s*\[[^\]]*\]\s*=\s*\{", label)
        names = re.findall(r'"([^"]+)"', _brace_text(label, m.end() - 1)) if m else []
        _SEL_TYPE_CACHE[key] = (steps, [re.sub(r"\s+Type$", "", n) for n in names])
    return _SEL_TYPE_CACHE[key]  # type: ignore[return-value]


def clear_source_caches() -> None:
    """Forget what was read from `src/` (the select-screen tables, the command normals): call it after the source
    files change, so the next read sees them."""
    _SEL_TYPE_CACHE.clear()
    _NML_CACHE.clear()


def _assist_offsets(repo_root: Path) -> List[int]:
    """change_in_ofs_tbl flattened (3 per character) from src/chrdef.c."""
    key = str(repo_root) + "#ofs"
    if key not in _SEL_TYPE_CACHE:
        text = (repo_root / "src" / "chrdef.c").read_text(encoding="latin-1")
        m = re.search(r"change_in_ofs_tbl\s*\[[^\]]*\]\s*\[\s*3\s*\]\s*=\s*\{", text)
        _SEL_TYPE_CACHE[key] = [int(x) for x in re.findall(r"-?\d+", _brace_text(text, m.end() - 1))] if m else []
    return _SEL_TYPE_CACHE[key]  # type: ignore[return-value]


# the move list names these by a sentence ("His part in a team hyper combo"); the hyper itself is
THC_NAME_FIX = {
    "pl01_sp_team": "Team Hyper",
    "pl13_sp_flammeile_team": "Flammeile",
}


def parse_assist_details(repo_root: Path, char_id: int) -> Dict[str, AssistInfo]:
    """{alpha|beta|gamma: AssistInfo}: the assist's move and strength, its select-screen type, its entry
    offset, the hypers it does in a team hyper combo (`plXX_sp_unison`, one per slot) and the move and strength it
    has as a variable counter (`plXX_sp_zero`)."""
    p = repo_root / "src" / f"s_pl{char_id:02x}.c"
    if not p.exists():
        return {}
    src = p.read_text(encoding="latin-1")
    abody = _c_function_body(src, "pl%02x_sp_assist" % char_id)
    if not abody:
        return {}
    names = _move_names(repo_root, char_id)

    def nm(macro: str) -> str:
        if macro in THC_NAME_FIX:
            return THC_NAME_FIX[macro]
        name = names.get(macro) or _humanize(macro)
        return re.sub(r"\s*\((?:team )?hyper(?![a-z])[^)]*\)?\s*$", "", name, flags=re.I) or name

    assists = _personal_moves(abody, char_id)
    ubody = _c_function_body(src, "pl%02x_sp_unison" % char_id) or ""
    unison = _personal_moves(ubody, char_id)
    zbody = _c_function_body(src, "pl%02x_sp_zero" % char_id) or ""
    counters = _personal_moves(zbody, char_id)
    steps, type_names = _assist_types(repo_root)
    offs = _assist_offsets(repo_root)
    out: Dict[str, AssistInfo] = {}
    for idx, slot in enumerate(ASSIST_NAMES):
        if idx not in assists:
            continue
        macro, level = assists[idx]
        info = AssistInfo(slot, macro, nm(macro), level)
        if idx in counters:
            info.counter_macro, info.counter_level = counters[idx]
            info.counter_name = nm(info.counter_macro)
        t = steps[char_id * 3 + idx] if char_id * 3 + idx < len(steps) else -1
        if 0 <= t < len(type_names):
            info.kind = type_names[t]
        if char_id * 3 + idx < len(offs):
            info.offset = offs[char_id * 3 + idx]
        if len(unison) > 3 and idx == 2:  # one slot picks by element (Silver Samurai): all its hypers
            macros = [unison[k][0] for k in sorted(unison) if k >= 2]
        elif idx in unison:
            macros = [unison[idx][0]]
        else:
            macros = []
        for mac in macros:
            if mac not in info.thc_macros:
                info.thc_macros.append(mac)
        info.thc = " / ".join(nm(mac) for mac in info.thc_macros)
        out[slot] = info
    return out


def parse_assists(repo_root: Path, char_id: int) -> Dict[str, Tuple[str, str]]:
    """{alpha|beta|gamma: (move macro, display name)} from `plXX_sp_assist` in src/s_plXX.c."""
    return {slot: (a.macro, a.name) for slot, a in parse_assist_details(repo_root, char_id).items()}


# ---------------------------------------------------------------------------
# Timed buffs and installs: Timer_Gauge_Set
# ---------------------------------------------------------------------------


@dataclass
class TimerDuration:
    """How long the timer bar a move starts (`Timer_Gauge_Set`) lasts, in frames, read from the source."""

    func: str
    file: str
    line: int
    field: str
    frames: int
    frames_max: Optional[int] = None  # set when the buff has several lengths (Rogue's stolen powers)
    # where the number `frames` is written in `file` (src/<file>): its line (1-based) and column (0-based) and its
    # width in characters. value_line is 0 when there is no single number to write (`frames_max` is set).
    value_line: int = 0
    value_col: int = 0
    value_len: int = 0

    @property
    def patchable(self) -> bool:
        """True when `src_patch.set_timer_frames` can change the duration (one number holds it)."""
        return self.value_line > 0

    @property
    def label(self) -> str:
        if self.frames_max and self.frames_max != self.frames:
            return f"Dur:{self.frames}-{self.frames_max}F"
        return f"Dur:{self.frames}F"


# char id -> (source file in src/, function that calls Timer_Gauge_Set, the moves/assists it times)
TIMER_GAUGE_SOURCES: Dict[int, List[Tuple[str, str, Tuple[str, ...]]]] = {
    0x05: [("shl05_00.c", "shl05_00_init", ("pl05_sp_ouroboros",))],  # Ouroboros' installed legion
    0x07: [("s_pl07.c", "charge_wait", ("pl07_sp_charge",))],  # Berserker Charge
    0x39: [("s_pl39.c", "charge_wait", ("pl39_sp_charge",))],  # Berserker Charge
    0x12: [("shl12_00.c", "field_grow", ("pl12_sp_field",))],  # Plasma Field
    0x14: [("s_pl14.c", "enou_grow_end", ("pl14_sp_enou", "pl14_sp_enou_auto"))],  # the giant monkey
    0x1C: [
        ("s_pl1c.c", "drill_charge", ("pl1c_sp_drill",)),
        ("s_pl1c.c", "beat_charge", ("pl1c_sp_beat",)),
    ],
    0x1D: [
        ("s_pl1d.c", "drill_charge", ("pl1d_sp_drill",)),
        ("s_pl1d.c", "beat_charge", ("pl1d_sp_beat",)),
    ],
    0x31: [
        ("s_pl31.c", "sp_power", ("pl31_sp_power",)),
        ("s_pl31.c", "sp_speed", ("pl31_sp_speed",)),
        ("s_pl31.c", "metamor_maxspeed_move", ("pl31_sp_metamor", "pl31_sp_hmetamor")),
    ],
    0x32: [("s_pl32.c", "sp_armor_move", ("pl32_sp_armor",))],  # Super Armor
    0x3A: [("s_pl3a.c", "king_start", ("pl3a_sp_king", "pl3a_sp_rking"))],
    0x2D: [("s_pl2d.c", "chaos_move", ("pl2d_sp_chaos",))],  # Chaos Dimension
    0x13: [("shl13_00.c", "ef_power_move", ("pl13_sp_power",))],  # Ruby Heart's power-up assist
    0x15: [("shl15_00.c", "shl15_00_bite", ("pl15_sp_bite",))],  # Amingo's bite assist
    0x0A: [("s_pl0a.c", "power_set", ("pl0a_sp_drain",))],  # Rogue's stolen powers
    0x2F: [("s_pl2f.c", "elem_k_set", ("pl2f_sp_elem_k",))],  # Silver Samurai's element
}

_TIMER_CALL_RE = re.compile(r"Timer_Gauge_Set\s*\(\s*[^,]+,\s*([^,]+),")
_TIMER_FIELD_RE = re.compile(r"(\w+)\s*\]?\s*$")


def _timer_number(text: str) -> int:
    return int(text, 16) if text.lower().startswith("0x") else int(text)


def _function_span(src: str, name: str) -> Optional[Tuple[int, int]]:
    m = re.search(r"^(?:static\s+)?(?:void|int|Sint\d+)\s+%s\s*\([^)]*\)\s*\{" % re.escape(name), src, re.M)
    if not m:
        return None
    depth, i = 1, m.end()
    while depth and i < len(src):
        depth += {"{": 1, "}": -1}.get(src[i], 0)
        i += 1
    return m.end(), i


def extract_timer_durations(repo_root: Path, char_id: int) -> Dict[str, TimerDuration]:
    """{move macro: TimerDuration} for the timed buffs and installs a character's moves start.

    For each listed routine, the first `Timer_Gauge_Set( pl, &<timer>, bar )` names the timer; its length is the
    last non-zero number assigned to that timer before the call (`x = 240`, `atck_plus_set( p, 300, .. )`,
    `def_plus_set( p, 360, .. )`). A call through a pointer (Rogue's `tm`) takes the range of the `TM_POWER_n`
    values the routine assigns."""
    out: Dict[str, TimerDuration] = {}
    for fname, func, macros in TIMER_GAUGE_SOURCES.get(char_id, []):
        path = repo_root / "src" / fname
        if not path.exists():
            continue
        src = path.read_text(encoding="latin-1")
        span = _function_span(src, func)
        if span is None:
            continue
        body = src[span[0] : span[1]]
        call = _TIMER_CALL_RE.search(body)
        if not call:
            continue
        fm = _TIMER_FIELD_RE.search(call.group(1).strip())
        if not fm:
            continue
        field_name = fm.group(1)
        before = body[: call.start()]
        lo = hi = None
        vline = vcol = vlen = 0
        if field_name == "tm":
            vals = [_timer_number(v) for v in re.findall(r"TM_POWER_\d+\s*\]\s*=\s*(0x[0-9a-fA-F]+|\d+)\s*;", body)]
            vals = [v for v in vals if v]
            if vals:
                lo, hi = min(vals), max(vals)
        else:
            cands: List[Tuple[int, int, int, int]] = []  # (where the statement starts, frames, number span)
            for m in re.finditer(r"\b%s\s*\]?\s*=\s*(0x[0-9a-fA-F]+|\d+)\s*;" % re.escape(field_name), before):
                cands.append((m.start(), _timer_number(m.group(1)), m.start(1), m.end(1)))
            for m in re.finditer(r"\b(?:atck_plus_set|def_plus_set)\s*\(\s*[^,]+,\s*(\d+)\s*,", before):
                cands.append((m.start(), int(m.group(1)), m.start(1), m.end(1)))
            cands = [c for c in cands if c[1]]
            if cands:
                best = max(cands)
                lo = best[1]
                at = span[0] + best[2]  # offset of the number in `src`
                vline = src.count("\n", 0, at) + 1
                vcol = at - (src.rfind("\n", 0, at) + 1)
                vlen = best[3] - best[2]
        if lo is None:
            continue
        line = src.count("\n", 0, span[0] + call.start()) + 1
        for macro in macros:
            out[macro] = TimerDuration(func, fname, line, field_name, lo, hi, vline, vcol, vlen)
    return out


def _humanize(macro: str) -> str:
    return re.sub(r"^pl[0-9a-f]{2}_sp_", "", macro).replace("_", " ").title()


_NAME_CACHE: Dict[int, Dict[str, str]] = {}


def _move_names(repo_root: Path, char_id: int) -> Dict[str, str]:
    """Macro -> clean move name, from tools/sel_move_names.py (comments of plXX_def.h plus its NAMES table)."""
    if not _NAME_CACHE:
        td = str(_tools_dir())
        if td not in sys.path:
            sys.path.insert(0, td)
        import sel_move_names  # noqa: WPS433 (tools/ is not a package)

        for ch, rows in sel_move_names.read_moves().items():
            _NAME_CACHE[ch] = {macro: name for macro, name, _ in rows}
    return _NAME_CACHE.get(char_id, {})


# ---------------------------------------------------------------------------
# Public accessors for the editor's panels (they must not reach into the private helpers above)
# ---------------------------------------------------------------------------


def move_names(repo_root: Path, char_id: int) -> Dict[str, str]:
    """{plXX_sp_* macro: display name} of one character, from the comments of `plXX_def.h` and the NAMES table of
    tools/sel_move_names.py. A copy: the caller may change it."""
    return dict(_move_names(repo_root, char_id))


def unison_entries(repo_root: Path, char_id: int) -> Dict[int, Tuple[str, Optional[int]]]:
    """{entry: (move macro, atck_level)} of `plXX_sp_unison` under `repo_root`: one entry per slot, or entries 2.. for a
    third slot that picks among several hypers (Silver Samurai). Empty when the file or the routine is not there."""
    path = Path(repo_root) / "src" / f"s_pl{char_id:02x}.c"
    if not path.exists():
        return {}
    body = _c_function_body(path.read_text(encoding="latin-1"), f"pl{char_id:02x}_sp_unison") or ""
    return _personal_moves(body, char_id)


def assist_type_names(repo_root: Path) -> List[str]:
    """`sel_type_name` of src/sel_label.c without the trailing " Type": the select-screen assist types by index.
    A copy: the caller may change it."""
    return list(_assist_types(repo_root)[1])


# ---------------------------------------------------------------------------
# Command normals, extra throws and target combos, read from src/s_plXX.c
# ---------------------------------------------------------------------------

# function -> (animation group of the plain normal, stance, atck_pk)
NORMAL_FUNCS = {
    "stand_punch": (7, "stand", 0),
    "stand_kick": (8, "stand", 1),
    "crouch_punch": (9, "crouch", 0),
    "crouch_kick": (10, "crouch", 1),
    "jump_punch": (11, "jump", 0),
    "jump_kick": (12, "jump", 1),
}
_LEVELS = "LMH"
_LEVER_DIGIT = {"KEY_UP": "8", "KEY_DOWN": "2", "KEY_FORWARD": "6", "KEY_BACK": "4"}
_CROUCH_DIGIT = {"KEY_FORWARD": "3", "KEY_BACK": "1", "KEY_UP": "8", "KEY_DOWN": "2"}
_KEY_ORDER = ("KEY_BACK", "KEY_FORWARD", "KEY_UP", "KEY_DOWN")


@dataclass
class CommandNormal:
    """A normal that a stick direction changes: `6+HP`, `j.2HK`, ..."""

    command: str  # numpad notation, e.g. 6+HP / j.8HK
    name: str
    func: str
    case: int  # nml_no: 0 L, 1 M, 2 H
    stance: str  # stand / crouch / jump
    pk: int  # 0 punch, 1 kick
    keys: Tuple[str, ...]  # the KEY_* the lever condition tests
    group: int
    anim: int
    atck_no: Optional[int]
    atck_sym: str = ""
    chain_tbl: str = ""  # the chain table the branch sets ("" when it leaves the default)
    condition: str = ""  # a test besides the stick that the move needs: "high" for a height test on pos.y / ground_y

    @property
    def button(self) -> str:
        return _LEVELS[self.case] + "PK"[self.pk]

    @property
    def state(self) -> str:
        return f"{self.group}:{self.anim}"


@dataclass
class _NmlSource:
    funcs: Dict[str, "object"]
    tables: Dict[str, List[int]]
    defs: "object"
    names: Dict[str, str]
    text: str = ""  # the file without comments


_NML_CACHE: Dict[Tuple[str, int], Optional[_NmlSource]] = {}


def _nml_source(repo_root: Path, char_id: int) -> Optional[_NmlSource]:
    key = (str(repo_root), char_id)
    if key in _NML_CACHE:
        return _NML_CACHE[key]
    from . import move_catalog as mc  # lazy: move_catalog does not import this module
    from .csrc import parse_functions, strip_comments

    p = repo_root / "src" / f"s_pl{char_id:02x}.c"
    out: Optional[_NmlSource] = None
    if p.exists():
        raw = p.read_text(encoding="latin-1")
        stripped = strip_comments(raw)
        tables: Dict[str, List[int]] = {}
        for m in re.finditer(r"\bSint8\s+(\w+)\s*\[\s*4\s*\]\s*=\s*\{([^}]*)\}", stripped):
            try:
                tables[m.group(1)] = [int(x.strip(), 0) for x in m.group(2).split(",") if x.strip()]
            except ValueError:
                continue
        out = _NmlSource(parse_functions(stripped), tables, mc._parse_defs(repo_root, char_id), _move_names(repo_root, char_id), stripped)
    _NML_CACHE[key] = out
    return out


def _balanced(text: str, open_idx: int) -> int:
    """Index just past the `}` that closes the `{` at open_idx."""
    depth = 0
    for i in range(open_idx, len(text)):
        c = text[i]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return i + 1
    return len(text)


_CHAR_SET_RE = re.compile(r"pl_char_set\s*\(\s*pl_w\s*,\s*(\w+)\s*,\s*([\w>.\-]+(?:\s*\+\s*\d+)?)\s*\)")
_IF_LEVER_RE = re.compile(r"\bif\s*\(([^{};]*\batck_lever\b[^{};]*)\)")
_CASE_RE = re.compile(r"\bcase\s+(0x[0-9a-fA-F]+|\d+)\s*:")


def _switch_cases(text: str) -> Dict[int, str]:
    """`case N:` bodies of the first `switch( pl_w->nml_no )` (a body runs to the next case or the switch's end)."""
    m = re.search(r"switch\s*\(\s*pl_w->nml_no\s*\)\s*\{", text)
    if not m:
        return {}
    end = _balanced(text, m.end() - 1)
    body = text[m.end() : end - 1]
    cases: Dict[int, str] = {}
    marks = list(_CASE_RE.finditer(body))
    for i, cm in enumerate(marks):
        stop = marks[i + 1].start() if i + 1 < len(marks) else len(body)
        cases[int(cm.group(1), 0)] = body[cm.end() : stop]
    return cases


def _branch_body(block: str, after: int) -> Tuple[str, int]:
    """The statement or `{...}` block that follows an `if(...)` ending at `after`."""
    i = after
    while i < len(block) and block[i].isspace():
        i += 1
    if i < len(block) and block[i] == "{":
        end = _balanced(block, i)
        return block[i + 1 : end - 1], end
    j = block.find(";", i)
    j = len(block) if j < 0 else j + 1
    return block[i:j], j


def _num_or_sym(tok: str, defs) -> Optional[int]:
    tok = tok.strip()
    if tok in defs.values:
        return defs.values[tok]
    try:
        return int(tok, 0)
    except ValueError:
        return None


def _state_of(body: str, fgrp: int, case: int, defs) -> Tuple[int, int]:
    """(group, anim) a branch or a case selects: `char_no.b.grp/no`, then `pl_char_set( pl_w, G, N )` over them."""
    grp, anim = fgrp, case
    mg = re.search(r"char_no\.b\.grp\s*=\s*(\w+)", body)
    ma = re.search(r"char_no\.b\.no\s*=\s*(\w+)", body)
    if mg and _num_or_sym(mg.group(1), defs) is not None:
        grp = _num_or_sym(mg.group(1), defs)
    if ma and _num_or_sym(ma.group(1), defs) is not None:
        anim = _num_or_sym(ma.group(1), defs)
    cs = _CHAR_SET_RE.search(body)
    if cs:
        g, a = _num_or_sym(cs.group(1), defs), _num_or_sym(cs.group(2), defs)
        grp = g if g is not None else grp
        anim = a if a is not None else anim
    return grp, anim


def _without_negated(cond: str) -> str:
    """`cond` without its `!( ... )` groups: a direction tested there means "not this direction"."""
    out, i = [], 0
    while i < len(cond):
        m = re.compile(r"!\s*\(").match(cond, i)
        if not m:
            out.append(cond[i])
            i += 1
            continue
        depth, j = 0, m.end() - 1
        while j < len(cond):
            depth += cond[j] == "("
            depth -= cond[j] == ")"
            j += 1
            if depth == 0:
                break
        i = j
    return "".join(out)


def _lever_keys(cond: str) -> Tuple[str, ...]:
    """The directions a lever condition asks for. `!( lever & KEY_X )` asks for none (it is the plain normal's test);
    a condition that merely starts with `!` (`!pl_w->cpu_flag && ( lever & KEY_BACK )`) still asks for KEY_BACK."""
    cond = _without_negated(cond)
    return tuple(k for k in _KEY_ORDER if re.search(r"\b%s\b" % k, cond))


# A local variable a normal function sets in a branch and reads after its switch (`atck = 19 ; no = 5 ;` ...
# `pl_w->atck_no = atck ; pl_char_set( pl_w, Char_Jump_K, no ) ;`): any plain `name = token ;`, never a field.
_LOCAL_ASSIGN_RE = re.compile(r"(?<![\w.>])(\w+)\s*=\s*(-?\w+)\s*;")
_ATCK_NO_RE = re.compile(r"\batck_no\s*=\s*(\w+)")
_CHAR_GRP_RE = re.compile(r"char_no\.b\.grp\s*=\s*(\w+)")
_CHAR_NO_RE = re.compile(r"char_no\.b\.no\s*=\s*(\w+)")


def _switch_tail(text: str) -> str:
    """What a normal function runs after its `switch( pl_w->nml_no )`: the code every case falls out to."""
    m = re.search(r"switch\s*\(\s*pl_w->nml_no\s*\)\s*\{", text)
    return text[_balanced(text, m.end() - 1) :] if m else ""


@dataclass
class _Pick:
    group: int
    anim: int
    atck_sym: str  # the attack token as written, a local followed to what it was last set to ("" when nothing sets it)
    atck_no: Optional[int]


def _pick(scope: str, tail: str, fgrp: int, case: int, defs) -> _Pick:
    """What `scope` (the code that runs for one case; the last assignment wins) and then `tail` (the code after the
    switch) select. A local variable is followed to the constant it was last assigned."""
    env = {m.group(1): m.group(2) for m in _LOCAL_ASSIGN_RE.finditer(scope)}

    def follow(tok: str) -> str:
        seen = set()
        while tok in env and tok not in seen:
            seen.add(tok)
            tok = env[tok]
        return tok

    def last(rx: "re.Pattern[str]") -> str:
        found = rx.findall(scope)
        return follow(found[-1]) if found else ""

    grp, anim = fgrp, case
    v = _num_or_sym(last(_CHAR_GRP_RE), defs) if last(_CHAR_GRP_RE) else None
    grp = v if v is not None else grp
    v = _num_or_sym(last(_CHAR_NO_RE), defs) if last(_CHAR_NO_RE) else None
    anim = v if v is not None else anim
    cs = list(_CHAR_SET_RE.finditer(scope)) or list(_CHAR_SET_RE.finditer(tail))
    if cs:
        g = _num_or_sym(follow(cs[-1].group(1)), defs)
        expr = cs[-1].group(2).split('+')
        a = _num_or_sym(follow(expr[0].strip()), defs)
        if a is not None and len(expr) == 2:
            a += int(expr[1])
        grp = g if g is not None else grp
        anim = a if a is not None else anim
    sym = last(_ATCK_NO_RE)
    if not sym:
        m = _ATCK_NO_RE.search(tail)
        sym = follow(m.group(1)) if m else ""
    return _Pick(grp, anim, sym, _num_or_sym(sym, defs) if sym else None)


def _digits(stance: str, keys: Sequence[str], diagonal: bool = False) -> str:
    """The numpad digits of the stick directions. `diagonal`: Down plus a side is a diagonal (1 / 3) outside a crouch."""
    table = _CROUCH_DIGIT if stance == "crouch" else _LEVER_DIGIT
    if diagonal and stance != "crouch" and "KEY_DOWN" in keys and any(k in keys for k in ("KEY_BACK", "KEY_FORWARD")):
        return "/".join(sorted(_CROUCH_DIGIT[k] for k in keys if k in ("KEY_BACK", "KEY_FORWARD")))
    return "/".join(sorted(table[k] for k in keys))


# Other names a character gives the six normal functions (Cable: `punch_s`, `kick_c`, ...).
_FUNC_ALIASES = {
    "stand_punch": ("punch_s",),
    "stand_kick": ("kick_s",),
    "crouch_punch": ("punch_c",),
    "crouch_kick": ("kick_c",),
}
# (stance, atck_pk) -> animation group of the plain normal: what a dispatcher's `pl_char_set` formula selects
_PLAIN_GROUP = {("stand", 0): 7, ("stand", 1): 8, ("crouch", 0): 9, ("crouch", 1): 10, ("jump", 0): 11, ("jump", 1): 12}
# Functions that pick the state themselves instead of through a `switch( nml_no )`: `nml_atck`, `jump_atck`
_DISPATCH_FUNCS = ("nml_atck", "jump_atck")
# A branch that does not name a strength is taken by the first press of the light (`nml_no` 0) and of the heavy button (2).
# The medium (1) only comes out as the second press of a chain from a light that hit (`pl_nml_atck_ck`: `chain_tbl` gives
# the next `nml_no`), so a branch the stick already takes on the first press has no medium of its own.
_DIRECT_CASES = {0, 2}
_IF_RE = re.compile(r"\bif\s*\(")
_ELSE_RE = re.compile(r"\s*else\b(?!\s*if\b)\s*")


def _paren_end(text: str, open_idx: int) -> int:
    """Index just past the `)` that closes the `(` at open_idx."""
    depth = 0
    for i in range(open_idx, len(text)):
        depth += text[i] == "("
        depth -= text[i] == ")"
        if depth == 0:
            return i + 1
    return len(text)


def _top_ifs(block: str) -> List[Tuple[int, int, str, str, Optional[str]]]:
    """The `if` statements of `block` that are not inside another `{ }`: (start, end, condition, body, else body or
    None). An `else if` is a following `if` of its own."""
    out = []
    pos = 0
    for m in _IF_RE.finditer(block):
        if m.start() < pos or block.count("{", 0, m.start()) != block.count("}", 0, m.start()):
            continue
        close = _paren_end(block, m.end() - 1)
        body, end = _branch_body(block, close)
        else_body: Optional[str] = None
        em = _ELSE_RE.match(block, end)
        if em:
            else_body, end = _branch_body(block, em.end())
        out.append((m.start(), end, block[m.end() : close - 1], body, else_body))
        pos = end
    return out


def _without_ifs(block: str) -> str:
    """`block` without its top-level `if` statements: the code that runs whichever way they go."""
    out, pos = [], 0
    for start, end, *_ in _top_ifs(block):
        out.append(block[pos:start])
        pos = end
    out.append(block[pos:])
    return "\n".join(out)


@dataclass
class _Leaf:
    conds: List[str]  # the conditions on the way in; an `else` is `!( cond )`
    scope: str  # the code that runs on the way in and inside the branch, the sibling branches left out


def _leaves(block: str, outer: str, conds: List[str], out: List[_Leaf]) -> None:
    """The innermost branches of `block` as `_Leaf`s. `outer` is the straight-line code of the enclosing blocks."""
    here = outer + "\n" + _without_ifs(block)
    for _start, _end, cond, body, else_body in _top_ifs(block):
        for b, c in ((body, cond), (else_body, f"!( {cond} )")):
            if b is None:
                continue
            before = len(out)
            _leaves(b, here, conds + [c], out)
            if len(out) == before:
                out.append(_Leaf(conds + [c], here + "\n" + b))


def _copied_power(leaf: _Leaf) -> bool:
    """True when the branch needs a copied power (`power_type == 0x29`: Rogue holding Juggernaut's): it is not one of
    the character's own normals."""
    return any(re.search(r"\bpower_type\b", _without_negated(c)) for c in leaf.conds)


def _function_body(text: str) -> str:
    i = text.find("{")
    return text[i + 1 : _balanced(text, i) - 1] if i >= 0 else ""


def _constraints(conds: Sequence[str], fn_text: str) -> Tuple[Optional[set], Optional[int], Optional[str]]:
    """(cases, atck_pk, stance) the conditions of a branch pin down, None where they do not. Reads `nml_no == N`,
    `!nml_no`, `atck_pk`, `pl_stance`, and the local `no` (= nml_no + 3 * atck_pk + 6 * crouch) of a function that
    builds it from `nml_no`."""
    text = " && ".join(_without_negated(c) for c in conds)
    cases: Optional[set] = None
    pk: Optional[int] = None
    stance: Optional[str] = None
    if m := re.search(r"\bnml_no\s*==\s*(\d+)", text):
        cases = {int(m.group(1))}
    elif re.search(r"!\s*pl_w->nml_no\b", text):
        cases = {0}
    if re.search(r"!\s*pl_w->atck_pk\b", text):
        pk = 0
    elif m := re.search(r"\batck_pk\s*==\s*(\d+)", text):
        pk = int(m.group(1))
    elif re.search(r"\bpl_w->atck_pk\b", text):
        pk = 1
    if re.search(r"!\s*pl_w->pl_stance\b", text):
        stance = "stand"
    elif re.search(r"\bpl_stance\b", text):
        stance = "crouch"
    if re.search(r"\bno\s*=\s*pl_w->nml_no\b", fn_text):
        if m := re.search(r"(?<![\w>.])no\s*==\s*(\d+)", text):
            k = int(m.group(1))
            cases, pk, stance = {k % 3}, (k % 6) // 3, "crouch" if k >= 6 else "stand"
    return cases, pk, stance


def _indexed_attack(text: str, name: str, index: int) -> str:
    """`atck_no = name[no]`: element `index` of the `static ... name[N] = { ... }` in `text`, or ""."""
    m = re.search(r"\b%s\s*\[[^\]]*\]\s*=\s*\{([^}]*)\}" % re.escape(name), text)
    items = [x.strip() for x in m.group(1).split(",") if x.strip()] if m else []
    return items[index] if 0 <= index < len(items) else ""


def _case_branches(block: str, tail: str, fgrp: int, case: int, defs):
    """One `case` of a normal function: its stick-direction branches `[(keys, body, condition)]`, the code that runs
    whichever way the stick is, and the `_Pick` of the plain normal (no direction held)."""
    pos = 0
    branches: List[Tuple[Tuple[str, ...], str, str]] = []
    common: List[str] = []  # the case's code that runs whichever way the stick is
    plain_only: List[str] = []  # the `else` of a command branch: it runs only when the stick is not that way
    for m in _IF_LEVER_RE.finditer(block):
        if m.start() < pos:
            continue  # nested inside the branch just read
        keys = _lever_keys(m.group(1))
        common.append(block[pos : m.start()])
        body, pos = _branch_body(block, m.end())
        if not keys:
            common.append(body)  # a test for "not this direction": its body is the plain normal
            continue
        branches.append((keys, body, m.group(1)))
        em = _ELSE_RE.match(block, pos)
        if em:
            else_body, pos = _branch_body(block, em.end())
            plain_only.append(else_body)
    common.append(block[pos:])
    common_text = "\n".join(common)
    plain = _pick(common_text + "\n" + "\n".join(plain_only), tail, fgrp, case, defs)
    return branches, common_text, plain


def extract_plain_normals(repo_root: Path, char_id: int) -> Dict[Tuple[int, int], Tuple[int, int, str, Optional[int]]]:
    """The animation each plain normal (no stick direction) plays, as the character's code selects it.

    `{(group of the plain normal, level): (group, anim, atck_sym)}`, the key being what the catalog assumes (7..12, 0..2) and the
    value what `pl_char_set` gets (and the attack token with its number, `atck_no`): Ryu's air LK is `(12, 0)` by the
    catalog but plays `(20, 3)`. Only the six normal
    functions are read; a normal the code does not pick in one of them has no entry (the catalog's own row stands).
    """
    src = _nml_source(repo_root, char_id)
    out: Dict[Tuple[int, int], Tuple[int, int, str, Optional[int]]] = {}
    if src is None:
        return out
    for fname, (fgrp, _stance, _pk) in NORMAL_FUNCS.items():
        fn = next((src.funcs[n] for n in (fname, *_FUNC_ALIASES.get(fname, ())) if n in src.funcs), None)
        if fn is None:
            continue
        tail = _switch_tail(fn.text)
        for case, block in sorted(_switch_cases(fn.text).items()):
            if case > 2:
                continue
            _branches, _common, plain = _case_branches(block, tail, fgrp, case, src.defs)
            out[(fgrp, case)] = (plain.group, plain.anim, plain.atck_sym, plain.atck_no)
    return out


def range_normal_variants(char_id: int, group: int, level: int) -> List[Tuple[str, int, int]]:
    """Range-selected (name, animation, hit row), from Dhalsim's normal dispatch.

    Standing/crouching far animations use rows 3..5; jumping ones use 6..8.
    Attack rows follow the six groups in include/pl25_def.h:0x30..0x41.
    """
    if char_id != 0x25 or group not in range(7, 13) or level not in range(3):
        return []
    base_hit = {7: 0, 8: 3, 9: 6, 10: 9, 11: 12, 12: 15}[group]
    return [('near', level, base_hit + level),
            ('far', level + (6 if group >= 11 else 3), 0x30 + base_hit + level)]


def extract_command_normals(repo_root: Path, char_id: int) -> List[CommandNormal]:
    """Every stick-direction branch of a character's normals that picks another animation than the plain normal.

    * the six normal functions (`stand_punch`, ... or Cable's `punch_s`, ...): `atck_lever` branches inside
      `case 0..2` (L, M, H; the cases from 3 up are chain steps, `extract_target_combos`), and branches before the
      switch, which apply to every strength unless their condition names one (Anakaris's jump kicks);
    * the dispatchers `nml_atck` / `jump_atck` that set the state themselves: the branches that test the stick, with
      the button and the stance read from their conditions (`atck_pk`, `nml_no`, `pl_stance`, `no == N`).
    """
    src = _nml_source(repo_root, char_id)
    if src is None:
        return []
    out: List[CommandNormal] = []
    seen = set()

    def add(fname, case, stance, pk, keys, pick, chain_tbl, height_text, diagonal=False):
        digits = _digits(stance, keys, diagonal)
        btn = _LEVELS[case] + "PK"[pk]
        command = f"j.{digits}{btn}" if stance == "jump" else f"{digits}+{btn}"
        if (command, pick.group, pick.anim) in seen:
            return
        seen.add((command, pick.group, pick.anim))
        condition = "high" if _height_test(height_text) else ""
        out.append(
            CommandNormal(
                command,
                _cmd_name(src, pick.atck_sym, pick.atck_no, stance, keys, btn, condition),
                fname,
                case,
                stance,
                pk,
                keys,
                pick.group,
                pick.anim,
                pick.atck_no,
                pick.atck_sym,
                chain_tbl,
                condition,
            )
        )

    def leaf_height(leaf: _Leaf) -> str:
        return " ".join(f"if( {_without_negated(c)} )" for c in leaf.conds)

    for fname, (fgrp, stance, pk) in NORMAL_FUNCS.items():
        fn = next((src.funcs[n] for n in (fname, *_FUNC_ALIASES.get(fname, ())) if n in src.funcs), None)
        if fn is None:
            continue
        tail = _switch_tail(fn.text)
        for case, block in sorted(_switch_cases(fn.text).items()):
            if case > 2:
                continue
            branches, common_text, plain = _case_branches(block, tail, fgrp, case, src.defs)
            for keys, body, cond in branches:
                # The branch overrides what the case sets for every direction; what it leaves alone stays the same.
                got = _pick(common_text + "\n" + body, tail, fgrp, case, src.defs)
                if (got.group, got.anim, got.atck_sym) == (plain.group, plain.anim, plain.atck_sym):
                    continue  # the plain normal
                tbl = re.search(r"\bchain_tbl\s*=\s*(\w+)", body)
                add(fname, case, stance, pk, keys, got, tbl.group(1) if tbl else "", f"if( {cond} ) {{ {body} }}")
        # Branches before the switch run for every strength unless their condition names one.
        sw = re.search(r"switch\s*\(\s*pl_w->nml_no\s*\)\s*\{", fn.text)
        if sw:
            leaves: List[_Leaf] = []
            _leaves(_function_body(fn.text[: sw.start()] + "}"), "", [], leaves)
            for leaf in leaves:
                keys = _lever_keys(" && ".join(leaf.conds))
                cases, lpk, lstance = _constraints(leaf.conds, fn.text)
                if not keys or _copied_power(leaf) or lpk not in (None, pk) or lstance not in (None, stance):
                    continue
                for case in sorted(cases if cases is not None else _DIRECT_CASES):
                    got = _pick(leaf.scope, "", fgrp, case, src.defs)
                    if (got.group, got.anim) != (fgrp, case):
                        add(fname, case, stance, pk, keys, got, "", leaf_height(leaf), diagonal=True)

    for fname in _DISPATCH_FUNCS:
        fn = src.funcs.get(fname)
        if fn is None or "pl_char_set" not in fn.text:
            continue
        leaves = []
        _leaves(_function_body(fn.text), "", [], leaves)
        for leaf in leaves:
            keys = _lever_keys(" && ".join(leaf.conds))
            cases, pk, stance = _constraints(leaf.conds, fn.text)
            if fname == "jump_atck":
                stance = "jump"
            if not keys or _copied_power(leaf) or pk is None or stance is None:
                continue  # the button or the stance it is for is not in the conditions
            for case in sorted(cases if cases is not None else _DIRECT_CASES):
                natural = (_PLAIN_GROUP[(stance, pk)], case)
                got = _pick(leaf.scope, "", natural[0], case, src.defs)
                if got.atck_no is None and got.atck_sym:  # `atck_no = atck_no[no]`: a table of the function
                    idx = case + 3 * pk + (6 if stance == "crouch" else 0)
                    item = _indexed_attack(fn.text, got.atck_sym, idx) or _indexed_attack(src.text, got.atck_sym, idx)
                    if item:
                        got = _Pick(got.group, got.anim, item, _num_or_sym(item, src.defs))
                if (got.group, got.anim) != natural:
                    add(fname, case, stance, pk, keys, got, "", leaf_height(leaf), diagonal=True)
    return out


_KEY_WORD = {"KEY_FORWARD": "Forward", "KEY_BACK": "Back", "KEY_UP": "Up", "KEY_DOWN": "Down"}
_HEIGHT_IF_RE = re.compile(r"\bif\s*\(([^{};]*)\)")


def _height_test(text: str) -> bool:
    """True when the text has a condition that needs the fighter to be above the ground by some height (`pos.y - ground_y
    > 240`, `pos.y > ground_y + DOT_Y( 64 )`): Wolverine's dive, Doom's hover kick. A clamp to the ground
    (`pos.y < ground_y`) is not one."""
    for m in _HEIGHT_IF_RE.finditer(text):
        c = m.group(1).replace("->", ".")
        if "ground_y" in c and (re.search(r"\bpos\.y\b[^<>]*>", c) or re.search(r"<[^<>]*\bpos\.y\b", c)):
            return True
    return False


def _cmd_name(
    src: _NmlSource, sym: str, value: Optional[int], stance: str, keys: Sequence[str], btn: str, condition: str = ""
) -> str:
    name = src.names.get(sym) if sym else None
    if not name and value is not None and sym:
        cmt = src.defs.at_by_value.get(value)
        if cmt and cmt[1]:
            name = re.sub(r"\s*\(.*", "", re.split(r"[;,:]", cmt[1])[0]).strip()
    if name:
        name = re.split(r"\s+(?:when|but|while|if|so|and then)\s+", name)[0].strip()
    else:
        lever = " / ".join(_KEY_WORD[k] for k in keys)
        name = f"{'Jump ' if stance == 'jump' else 'Crouch ' if stance == 'crouch' else ''}{lever} {btn}".strip()
    return f"{name} ({condition})" if condition and condition not in name.lower() else name


# --- extra throws ------------------------------------------------------------


@dataclass
class ExtraThrow:
    command: str
    name: str
    kind: str  # command / crouch / air
    func: str


def extract_extra_throws(repo_root: Path, char_id: int) -> List[ExtraThrow]:
    """The throws a character has besides the universal `4/6+HP`/`4/6+HK` ground throws.

    * a command throw: a `com_*[]` array read by `com_nml_ck` in a function that goes on to `pl_catch_ck`
      and sets no `pl_sp_type` (Akuma's `63214+HK`, Zangief's `214+LP`);
    * a crouching or an air throw in `plXX_catch_ck` (or the per-stance helpers it dispatches to).
    """
    from . import move_catalog as mc
    from .csrc import parse_functions, strip_comments

    p = repo_root / "src" / f"s_pl{char_id:02x}.c"
    if not p.exists():
        return []
    src = _nml_source(repo_root, char_id)
    stripped = strip_comments(p.read_text(encoding="latin-1"))
    out: List[ExtraThrow] = []
    for c in mc.parse_command_infos(stripped, src.defs, src.funcs):
        fn = src.funcs.get(c.func)
        if c.kind != "nml" or fn is None or "pl_catch_ck" not in fn.text or "pl_sp_type" in fn.text:
            continue
        if not c.name.startswith("com_catch") or not c.notation:
            continue
        out.append(ExtraThrow(c.notation, "Command Throw", "command", c.func))
    catch = src.funcs.get(f"pl{char_id:02x}_catch_ck")
    if catch is None:
        return out
    text = catch.text
    stances: Dict[str, str] = {}
    for m in re.finditer(r"\bcase\s+STANCE_(AIR|CROUCH)\s*:(.*?)(?=\bcase\s|\bdefault\s*:|\Z)", text, re.S):
        stances["air" if m.group(1) == "AIR" else "crouch"] = m.group(2)
    jmp = re.search(r"catch_ck_jmp\s*\[\s*\]\s*\)?\s*\([^)]*\)\s*=\s*\{([^}]*)\}", text)
    if jmp:
        names = [x.strip() for x in jmp.group(1).split(",") if x.strip()]
        for idx, stance in ((1, "crouch"), (2, "air")):
            if idx < len(names) and names[idx] in src.funcs and names[0] != names[idx]:
                stances[stance] = src.funcs[names[idx]].text
    for stance, body in stances.items():
        if "pl_catch_ck" not in body:
            continue
        keys = [k for k in _KEY_ORDER if re.search(r"\b%s\b" % k, body)]
        if stance == "crouch":
            keys = [k for k in keys if k != "KEY_DOWN"]
        pk = _throw_buttons(body)
        if not keys or not pk:
            continue
        digits = _digits("crouch" if stance == "crouch" else "jump", keys)
        out.append(
            ExtraThrow(
                f"j.{digits}+{pk}" if stance == "air" else f"{digits}+{pk}",
                "Air Throw" if stance == "air" else "Crouching Throw",
                stance,
                catch.name,
            )
        )
    return out


def _throw_buttons(body: str) -> str:
    """HP / HK / HP/HK from the `atck_pk` tests of one stance of a catch check."""
    if re.search(r"atck_pk\s*!=\s*0\s*\)\s*return", body):
        return "HP"
    if re.search(r"(?:!\s*pl_w->atck_pk|atck_pk\s*==\s*0)\s*\)\s*return", body):
        return "HK"
    kick = bool(re.search(r"atck_pk\s*==\s*1", body))
    punch = bool(re.search(r"atck_pk\s*==\s*0|!\s*pl_w->atck_pk", body))
    return "HP/HK" if kick and punch else "HK" if kick else "HP" if punch else ""


# --- target combos -----------------------------------------------------------


@dataclass
class ComboStep:
    button: str  # LP / HP / LK / HK
    group: int
    anim: int
    atck_no: Optional[int]
    atck_sym: str


@dataclass
class TargetCombo:
    starter: str  # 4+LP, or LP for a plain normal
    notation: str  # 4LP, LP, LP, LP
    starter_func: str
    steps: List[ComboStep]  # the hits after the starter, in order
    start_group: int
    start_anim: int
    start_atck: Optional[int]

    @property
    def last(self) -> Tuple[int, int, Optional[int]]:
        if self.steps:
            s = self.steps[-1]
            return s.group, s.anim, s.atck_no
        return self.start_group, self.start_anim, self.start_atck


_COLS = ("LP", "HP", "LK", "HK")


def _case_info(src: _NmlSource, fname: str) -> Dict[int, dict]:
    """case >= 3 of a stand function: (group, anim, atck_no, chain_tbl)."""
    fn = src.funcs.get(fname)
    out: Dict[int, dict] = {}
    if fn is None:
        return out
    fgrp = NORMAL_FUNCS[fname][0]
    for case, block in _switch_cases(fn.text).items():
        grp, anim = _state_of(block, fgrp, case, src.defs)
        at = re.search(r"\batck_no\s*=\s*(\w+)", block)
        tbl = re.search(r"\bchain_tbl\s*=\s*(\w+)", block)
        out[case] = {
            "group": grp,
            "anim": anim,
            "atck_sym": at.group(1) if at else "",
            "atck_no": _num_or_sym(at.group(1), src.defs) if at else None,
            "tbl": tbl.group(1) if tbl else "",
        }
    return out


def extract_target_combos(repo_root: Path, char_id: int, commands: Optional[Sequence[CommandNormal]] = None) -> List[TargetCombo]:
    """Every maximal route through the `chain_tbl` graph that uses a chain table entry of 3 or more.

    A chain table is `Sint8 t[4] = { LP, HP, LK, HK }` and an entry is the `nml_no` the next hit runs as:
    0..2 are the ordinary L/M/H normals (the plain chain rules), 3 and up are `case N:` of `stand_punch`
    (the LP and HP columns) or `stand_kick` (LK and HK). A route starts at a normal or a command normal whose
    table has such an entry and runs until no unvisited step is left.
    """
    src = _nml_source(repo_root, char_id)
    if src is None:
        return []
    info = {"P": _case_info(src, "stand_punch"), "K": _case_info(src, "stand_kick")}
    starters: List[Tuple[str, str, str, int, int, Optional[int]]] = []  # (label, table, func, grp, anim, atck)
    for cn in commands if commands is not None else extract_command_normals(repo_root, char_id):
        if cn.chain_tbl and _has_target(src.tables.get(cn.chain_tbl, [])):
            starters.append((cn.command, cn.chain_tbl, cn.func, cn.group, cn.anim, cn.atck_no))
    for fname in ("stand_punch", "stand_kick", "crouch_punch", "crouch_kick"):
        fn = src.funcs.get(fname)
        if fn is None:
            continue
        for case, block in _switch_cases(fn.text).items():
            if case > 2:
                continue
            plain = re.sub(r"\bif\s*\([^{};]*atck_lever[^{};]*\)\s*\{.*?\}", "", block, flags=re.S)
            tbl = re.search(r"\bchain_tbl\s*=\s*(\w+)", plain)
            if tbl and _has_target(src.tables.get(tbl.group(1), [])):
                grp = NORMAL_FUNCS[fname][0]
                pre = "" if fname.startswith("stand") else "2"
                starters.append((f"{pre}{_LEVELS[case]}{'PK'[NORMAL_FUNCS[fname][2]]}", tbl.group(1), fname, grp, case, None))
    combos: List[TargetCombo] = []
    for label, tbl, fname, grp, anim, atck in starters:
        found: List[List[ComboStep]] = []

        def walk(table: str, path: List[ComboStep], visited: Tuple[Tuple[str, int], ...]) -> None:
            moved = False
            for col, val in enumerate(src.tables.get(table, [])):
                if val < 3:
                    continue
                kind = "P" if col < 2 else "K"
                node = (kind, val)
                ci = info[kind].get(val)
                if ci is None or node in visited:
                    continue
                moved = True
                step = ComboStep(_COLS[col], ci["group"], ci["anim"], ci["atck_no"], ci["atck_sym"])
                walk(ci["tbl"], path + [step], visited + (node,))
            if not moved and path:
                found.append(path)

        walk(tbl, [], ())
        for steps in found:
            head = label.replace("+", "") if label[0].isdigit() else label
            notation = ", ".join([head] + [s.button for s in steps])
            combos.append(TargetCombo(label, notation, fname, steps, grp, anim, atck))
    return combos


def _has_target(table: Sequence[int]) -> bool:
    return any(v >= 3 for v in table)
