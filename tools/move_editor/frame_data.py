"""Frame-data engine: reads a character's PLXX_DAT.BIN and computes SF-convention frame data.

The port never compiles `data/*.c`; character data reaches the game through the disc folder's
`PLXX_DAT.BIN`, so this module reads Parts 5 (animations), 6 (`FrameBox`) and 8 (`HitData`) from that
file, in the layout `c_data.compile_char_bin` writes. `c_data.load_character` is only the fallback for a
missing disc file.

Frame-data convention (identical to `ports/port/training/frame_meter.c`):

* tick 1 is the first frame of the animation; every frame lasts `ctr` ticks (`0` lasts 1, `255` is the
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
`PL00_DAT.BIN`); any other reaction is reported as a tag (`Launch`, `KD`, `HKD`, ...). One-frame engine
quirks show up in the measured-versus-computed mismatch report.
"""

from __future__ import annotations

import re
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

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

SPR_PRM_ROWS_SENTINEL = 32
SPR_PRM_ROWS = 16
SPR_PRM_ROW_BYTES = 16
CG_FRAME_SIZE = 20
EF_FRAME_SIZE = 8
ANIM_GROUPS = 27
GROUP_EFFECT = 23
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
        if GROUP_EFFECT in users[off]:
            # Char_Effect rows may be 8-byte EF_FRAMEs. Prefer the parse that ends on END_OF_DATA and leaves the
            # smaller gap (CG_NEXT words) before the next sequence.
            ef = _read_frames(buf, off, EF_FRAME_SIZE, limit)

            def residual(res: Optional[Tuple[List[CGFrame], int, bool]]) -> Optional[int]:
                if res is None or not res[2] or res[1] > limit:
                    return None
                gap = limit - res[1]
                return gap if gap % 4 == 0 else None

            r_cg, r_ef = residual(cg), residual(ef)
            if r_cg is not None and (r_ef is None or r_cg <= r_ef):
                pick = cg
            elif r_ef is not None:
                pick = ef
            else:
                pick = cg or ef
        parsed[off] = pick[0] if pick else []

    anims: Dict[Tuple[int, int], List[CGFrame]] = {}
    for g, entries in group_tables.items():
        if g >= ANIM_GROUPS:  # char_tbl entries past the 27 animation groups point at other tables
            continue
        for a, v in enumerate(entries):
            if v in parsed and parsed[v]:
                anims[(g, a)] = parsed[v]
    return spr_prm, char_tbl, group_tables, anims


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
    )


def _from_source(repo_root: Path, char_id: int) -> PlDatCharData:
    cd = c_data.load_character(repo_root, char_id)
    anims: Dict[Tuple[int, int], List[CGFrame]] = {}
    group_tables: Dict[int, List[int]] = {}
    for g, tsym in enumerate(cd.char_tbl):
        if tsym == "0" or tsym not in cd.group_tables:
            continue
        group_tables[g] = [0] * len(cd.group_tables[tsym])
        for a, ssym in enumerate(cd.group_tables[tsym]):
            if ssym != "0" and ssym in cd.sequences:
                frames = cd.sequences[ssym].frames()
                if frames:
                    anims[(g, a)] = frames
    return PlDatCharData(
        char_id=char_id,
        source="source",
        spr_prm=list(cd.spr_prm),
        char_tbl=[],
        group_tables=group_tables,
        anims=anims,
        frame_boxes=cd.frame_boxes,
        hit_data=cd.hit_data,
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
        return 1, False
    if fr.ctr < 0 or c == 255:
        return hold_dur, True
    return c, False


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
    for i, fr in enumerate(frames):
        dur, hold = frame_duration(fr, hold_dur)
        fb = frame_boxes[fr.box] if 0 <= fr.box < len(frame_boxes) else FrameBox()
        has_hitbox = bool((fb.atck_box & BOX_MASK) or (fb.atck_box2 & BOX_MASK))
        if count_atk_flag and (fr.atck & ATK):
            has_hitbox = True
        is_ate = bool(fr.atck & ATE)
        if has_hitbox and not is_ate:
            seen_active = True
            active_list.append((i, tick, dur))
        elif seen_active or is_ate:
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
    for (pi, ps, pd), (ci, cs, cd) in zip(active_list, active_list[1:]):
        if ci != pi + 1:
            runs += 1
            run_start = cs
    res.run_count = runs
    res.hit_tick = run_start
    first_i = active_list[0][0]
    res.hold_before_active = any(h < first_i for h in holds)
    res.hold_after_active = any(h > last_i for h in holds)
    return res


def _shifted(t: TimingResult, ticks: int) -> TimingResult:
    out = TimingResult(**{k: getattr(t, k) for k in t.__dataclass_fields__})
    if out.startup is not None:
        out.startup += ticks
    out.last_active_end += ticks
    out.hit_tick += ticks
    out.total += ticks
    out.frame_count = t.frame_count
    return out


def compute_move_timing(
    data: PlDatCharData,
    states: Sequence[Tuple[int, int, bool]],
    hold_dur: int = HOLD_DUR,
    has_hit: bool = False,
) -> TimingResult:
    """Timing of a move that spans several animation states.

    `states` lists `(group, anim, effect)` in the order the move uses them (`effect` marks an animation played
    by a spawned projectile or effect object). The rule is deliberately conservative: it never sums states it
    cannot order.

    * The primary state is the first fighter (non-effect) state with an active frame. The fighter states
      directly before it that have no active frame and no hold sentinel are prepended; nothing is appended,
      so the recovery is the primary state's own.
    * With no active fighter state the move is a projectile: the startup is the tick that spawns the effect
      (the first fighter frame with `ftype & 0x80`, else tick 1) plus the effect's startup minus one. The
      projectile's hit is its first active tick, `active` is not defined (`projectile` is set) and the
      fighter keeps recovering for the rest of its own states. A projectile's animation usually has no attack
      box (its hit box comes from the hit row's `range_box`), so with `has_hit` set the first effect state
      with frames counts as the projectile and is active from its first tick.
    * A hold sentinel before the active frame leaves the startup code-defined (`hold_before_active`).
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
        t = _shifted(fighter[prim][3], shift)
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
        return TimingResult(total=total, frame_count=sum(item[3].frame_count for item in fighter))
    # projectile: find the spawn tick in the fighter's own states
    spawn_tick = 1
    elapsed = 0
    found = False
    hold = any(item[3].has_hold for item in fighter)
    for _, _, fr, t in fighter:
        tick = 1
        for f in fr:
            dur, _ = frame_duration(f, hold_dur)
            if f.ftype & 0x80:
                spawn_tick = elapsed + tick
                found = True
                break
            tick += dur
        if found:
            break
        elapsed += t.total
    fighter_total = sum(item[3].total for item in fighter)
    startup = spawn_tick + (eff[3].startup or 1) - 1
    out = TimingResult(
        startup=startup,
        active=0,
        recovery=max(0, fighter_total - startup),
        total=max(fighter_total, startup),
        last_active_end=startup,
        hit_tick=startup,
        run_count=1,
        frame_count=sum(item[3].frame_count for item in fighter),
        has_hold=hold,
        projectile=True,
        chain_note=f"spawn@{spawn_tick}+{eff[0]}:{eff[1]}",
    )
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


def format_signed(v: int) -> str:
    return f"+{v}" if v >= 0 else str(v)


@dataclass
class Advantage:
    blockstun: Optional[int]
    hitstun: Optional[int]
    on_block: str
    on_hit: str
    reaction: Optional[str]


def compute_advantage(timing: TimingResult, hit: Optional[HitData], ref_damage: Dict[int, int], hit_tick: Optional[int] = None) -> Advantage:
    """On-block and on-hit advantage of the last hit (see the module docstring)."""
    if hit is None or not timing.is_attack:
        return Advantage(None, None, "-", "-", None)
    ht = hit_tick if hit_tick else timing.hit_tick
    remaining = timing.total - ht + 1
    phys = compute_move_physics(
        hit.damage, hit.damage_type, hit.atck_kind, hit.damage_kind, hit.vector, hit.power, hit.guard_time, hit.shc, hit.hit_flag
    )
    blockstun = phys.blockstun_frames
    on_block = "-" if (hit.atck_kind & 0x0F) == A_GUARD_NG else format_signed(blockstun - remaining)
    tag = reaction_tag(hit)
    hitstun: Optional[int] = None
    if tag is None:
        hitstun = ref_damage.get(damage_anim_no(hit))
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
        elif dm in (2, 4, 8, 17, 18):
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


def parse_assists(repo_root: Path, char_id: int) -> Dict[str, Tuple[str, str]]:
    """{alpha|beta|gamma: (move macro, display name)} from `plXX_sp_assist` in src/s_plXX.c."""
    p = repo_root / "src" / f"s_pl{char_id:02x}.c"
    if not p.exists():
        return {}
    src = p.read_text(encoding="latin-1")
    m = re.search(r"void\s+pl%02x_sp_assist\s*\([^)]*\)\s*\{" % char_id, src)
    if not m:
        return {}
    depth, i = 1, m.end()
    while depth and i < len(src):
        depth += {"{": 1, "}": -1}.get(src[i], 0)
        i += 1
    body = src[m.end() : i]
    names = _move_names(repo_root, char_id)
    out: Dict[str, Tuple[str, str]] = {}
    parts = re.split(r"\bcase\s+(\d+)\s*:", body)
    if len(parts) > 1:
        for k in range(1, len(parts), 2):
            idx = int(parts[k])
            mm = re.search(r"pl_sp_type\s*=\s*(pl%02x_sp_\w+)" % char_id, parts[k + 1])
            if mm and idx < 3:
                out[ASSIST_NAMES[idx]] = (mm.group(1), names.get(mm.group(1)) or _humanize(mm.group(1)))
    else:
        mm = re.search(r"pl_sp_type\s*=\s*(pl%02x_sp_\w+)" % char_id, body)
        if mm:
            out["alpha"] = (mm.group(1), names.get(mm.group(1)) or _humanize(mm.group(1)))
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
