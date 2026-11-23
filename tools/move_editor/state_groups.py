"""Group the editor's Action / State list by move.

The move catalog (move_catalog.py) already knows which `pl_char_set` calls a move makes; this module turns
that into the rows of the Action / State dropdown: a header per move, then the move's states together, then the
states nothing links, under their raw `Char_<Group> #n` name.

How a state is linked to a move (the rules, in the order they apply):

1. **Walk.** The move's routines are walked from its `pl_sp_tbl` entry (`move_catalog._derive_move`). Every
   `pl_char_set( pl_w, Group, no )` the walk reaches claims `(Group, no)` for the move, with the routine that
   makes the call (`StateInfo.funcs`). The shots and effects the move spawns (`shlXX_YY_set`, `plsXX_YY_set`) are
   walked the same way, so their groups are listed under the move too, marked `[projectile/effect]`.
2. **Ternary targets.** `pl_char_set( pl_w, Char_Super, ( pl_w->pl_stance != STANCE_AIR ) ? 5 : 7 )` has a number the
   walker cannot decide (the stance is not known at edit time), so the catalog skips it. Here the walk is
   repeated with `FunctionWalker(ternary_targets=True)` over the routines the move visited, and both numbers
   are linked, as long as no move claims them by rule 1.
3. **Throws.** The game starts a throw with one state and chains the others in code (`plXX_catch_set`, then the
   throw's routine in `plXX_catch`, by `catch_no`). `throw_states.py` reads that: each throw (ground, crouching,
   air, command) is one entry of the Throws folder with every `Char_Catch` state it plays and the hit rows it gives
   the opponent. A state a special or hyper also plays is listed in both and marked shared.
4. **Chains of a command normal.** The function that picks a command normal's animation (`crouch_kick`) sets only the
   first one; the move routine (`crouch_kick_move`) sets the rest (Strider's slide: state 4 when the timer ends).
   `throw_states.extract_chain_states` reads them, and they join the normal's entry (via "chain").
5. **Nothing else.** A state no rule reaches stays under its raw name, in its group's place in the list. Groups
   below 21 (stand, walk, jump, ...) that a move also uses are shared states: they keep their raw place and
   the catalog's label (`<move>: <state> (common state)`), so they are not copied into a move's block.

A block is placed where its first not-shared state would have been in the plain list, so the list stays in group
order. A state two moves claim (Ryu's `Char_Special #13`, the Hadouken's shot, is shared by the ground and the air
Hadouken) is listed under the first move that claims it only, so each state is one row and one list index.
"""
from __future__ import annotations

import re

from dataclasses import astuple, dataclass, field
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Sequence, Set, Tuple

from . import c_data, move_catalog as mc
from .c_data import ActionEntry
from .constants import ANIM_GROUP_MAP
from .csrc import FunctionWalker
from .throw_states import ThrowSpec

UNASSIGNED_KEY = "__unassigned__"
SHARED_BELOW = 21  # groups under this number are the common states every character has


@dataclass
class ActionRow:
    """One row of the Action / State dropdown: a move header (not selectable) or a state."""

    text: str
    action: Optional[ActionEntry] = None  # None: a header
    move_key: str = ""  # the move the row is listed under, "" for an unlinked state
    via: str = ""  # how the link was derived: "walk", "ternary" or ""

    @property
    def is_header(self) -> bool:
        return self.action is None


def ternary_links(root: Path, char_id: int, cat: "mc.CharCatalog") -> Dict[Tuple[int, int], Tuple[str, str]]:
    """Rule 2: `(group, no)` -> `(move key, routine)` for the states only a `cond ? a : b` number reaches."""
    defs = mc._parse_defs(root, char_id)
    src = mc._load_src(root / "src" / f"s_pl{char_id:02x}.c")
    if src is None:
        return {}
    claimed = {s.ref for m in cat.moves if m.key != UNASSIGNED_KEY for s in m.states}
    out: Dict[Tuple[int, int], Tuple[str, str]] = {}
    for m in cat.moves:
        if m.key == UNASSIGNED_KEY or not m.funcs_seen:
            continue
        combos = [c for v in m.versions for c in v.combos] or [(0, 0)]
        walker = FunctionWalker(defs.values, combos, None, None, None, ternary_targets=True)
        for name in m.funcs_seen:
            fn = src.funcs.get(name)
            if fn is None:
                continue
            for ev in walker.walk(fn):
                if ev.kind != "char" or ev.group < 0 or ev.obj not in ("pl_w", "ew", "pw", "w", ""):
                    continue
                ref = (ev.group, ev.value)
                if ref not in claimed and ref not in out:
                    out[ref] = (m.key, name)
    return out


def raw_label(act: ActionEntry) -> str:
    return act.display_label


def _group_sym(group: int) -> str:
    return ANIM_GROUP_MAP.get(group, (f"Group {group}", ""))[0]


def _state_text(act: ActionEntry, move_name: str, phase: str, via: str) -> str:
    return f"   [{act.group:02d}:{act.anim_idx:02d}] {phase} · {act.seq_name} ({_group_sym(act.group)}) {via}".rstrip()


def group_actions(
    actions: Iterable[ActionEntry],
    cat: Optional["mc.CharCatalog"],
    links: Optional[Dict[Tuple[int, int], Tuple[str, str]]] = None,
) -> List[ActionRow]:
    """The dropdown rows for `actions` (already filtered by category), in the order described in the module doc."""
    acts = list(actions)
    if cat is None:
        return [ActionRow(raw_label(a), a) for a in acts]
    links = links or {}
    by_ref = {(a.group, a.anim_idx): a for a in acts}

    # state -> (move, phase text, how derived), first claiming move wins
    owner: Dict[Tuple[int, int], Tuple["mc.MoveEntry", str, str]] = {}
    for m in cat.moves:
        if m.key == UNASSIGNED_KEY:
            continue
        for s in m.states:
            if s.group < SHARED_BELOW and not s.effect:
                continue  # rule 3: a shared state keeps its raw place
            if s.ref not in owner:
                owner[s.ref] = (m, s.label or "", "walk")
    moves_by_key = {m.key: m for m in cat.moves}
    for ref, (key, fn) in links.items():
        if ref not in owner and key in moves_by_key:
            m = moves_by_key[key]
            owner[ref] = (m, f"{m.name}: {_phase_of(fn, m)}", "ternary")

    rows: List[ActionRow] = []
    emitted: set = set()
    for a in acts:
        ref = (a.group, a.anim_idx)
        got = owner.get(ref)
        if got is None:
            # a common state the code names (STATE_NAMES), else the catalog's own name of a shared state; nothing links the rest
            lbl = common_name(ref) or _shared_label(cat, ref)
            rows.append(ActionRow(f"[{a.group:02d}:{a.anim_idx:02d}] {lbl}  ·  {a.seq_name}" if lbl else raw_label(a), a))
            continue
        move = got[0]
        if move.key in emitted:
            continue
        emitted.add(move.key)
        mine = [r for r, (m, _p, _v) in owner.items() if m is move and r in by_ref]
        rows.append(ActionRow(_header_text(move, mine), None, move.key))
        for r in sorted(mine, key=lambda r: _state_order(move, r)):
            act = by_ref[r]
            _m, phase, via = owner[r]
            funcs = _funcs_of(move, r, links)
            how = f"via {', '.join(funcs)}" + (" (either branch of a ?:)" if via == "ternary" else "") if funcs else ""
            rows.append(ActionRow(_state_text(act, move.name, phase, how), act, move.key, via))
    return rows


def _shared_label(cat: "mc.CharCatalog", ref: Tuple[int, int]) -> str:
    """The catalog's name for a state a move uses but does not own (a common state), never the unassigned entry's."""
    for m in cat.moves:
        if m.key == UNASSIGNED_KEY:
            continue
        for s in m.states:
            if s.ref == ref and s.label:
                return s.label
    return ""


def _phase_of(fn: str, move: "mc.MoveEntry") -> str:
    return mc.phase_label(fn, move.key)


def _funcs_of(move: "mc.MoveEntry", ref: Tuple[int, int], links: Dict[Tuple[int, int], Tuple[str, str]]) -> List[str]:
    for s in move.states:
        if s.ref == ref:
            return list(s.funcs)
    if ref in links:
        return [links[ref][1]]
    return []


def _state_order(move: "mc.MoveEntry", ref: Tuple[int, int]) -> Tuple[int, int]:
    """The fighter's own states in the order the walk reached them (start-up first), then the ternary-only ones,
    then the shots and effects the move spawns, in spawn order."""
    for i, s in enumerate(move.states):
        if s.ref == ref:
            return (1 if s.effect else 0, i)
    return (0, 1000 + ref[0] * 100 + ref[1])


def _header_text(move: "mc.MoveEntry", refs: List[Tuple[int, int]]) -> str:
    groups = sorted({r[0] for r in refs})
    syms = ", ".join(_group_sym(g) for g in groups)
    return f"▼ {move.dropdown_label().strip()}  ({syms})"


# ---------------------------------------------------------------------------------------------------------------------
# The move tree: every animation and hit row of a character, in the folders of the layout spec
# (docs/superpowers/specs/2026-11-22-move-editor-layout.md, "The browser covers every animation").
#
# Plain data, no Tk. `build_move_tree` returns folders -> entries -> items. An item is an animation `(group, anim)`
# or a hit row `(row, 0)`; it carries a display name (words only where the code says what it is), its raw name, how
# it was linked and whether another entry lists it too.
#
# Where each animation goes:
#
# * Groups with a fixed home are listed there whether or not a move also uses them: stand and walk (0), jump (1),
#   dash (2), crouch (3), turn (4) and flight (26) under Movement; block (5) and air block (6) under Blocking; hit
#   reactions (13), dizzy (14), being thrown (16) and wakeup (17) under Getting hit; tag in / out (24) under Assists
#   & tag; intro (18) and win poses (19) under Presentation. A move that also reaches one lists it too, marked shared.
# * Groups 15 (throws) and 20 (launcher, taunt, command normals) are listed in their folder only when no move claims
#   the animation. Groups 23, 27 and 28 (shots and effects) go to Effects when no move claims them.
# * Everything else (the normals 7-12, specials 21, hypers 22, group 25, ...) belongs to the moves that claim it,
#   and to Unlinked, under its raw name, when none does.
# * The moves: Normals, Command normals (with the target combos), Throws and Assists are the movelist's rows
#   (`editor_data.build_editor_moves`: their states and hit row); Specials and Hypers are the catalog's moves, one
#   entry per move, not per version (`move_catalog`: the walk of the routines, rule 1 and 2 above, and the hit rows
#   the walk reaches); a follow-up sits under its parent; a catalog move whose states are all in groups 18-20 (the
#   taunt) goes to Presentation.
# * Hit rows are linked only where the catalog or the movelist names them. The rest are Unlinked, `hit row 0x52`.
#
# The test compares the animations and hit rows of the tree with PLXX_DAT.BIN for every character. An alias group
# (a group from 27 on whose table is a lower group's table, padding in the data of characters 12, 13, 24, 26 and 33)
# and the groups from 29 on are not animations of their own, and are left out as the BIN reader leaves them out.
# ---------------------------------------------------------------------------------------------------------------------

ANIM_GROUPS = 29  # frame_data.ANIM_GROUPS: groups from here on are other tables
ALIAS_FROM = 27  # frame_data.FIRST_EXTRA_GROUP

FOLDER_NAMES = (
    "Movement", "Blocking", "Normals", "Command normals", "Throws", "Specials", "Hypers", "Assists & tag",
    "Getting hit", "Presentation", "Effects", "Unlinked",
)

# group -> (folder, entry). Always listed here.
HOME_GROUPS: Dict[int, Tuple[str, str]] = {
    0: ("Movement", "Stand and walk"),
    3: ("Movement", "Crouch"),
    4: ("Movement", "Turn"),
    1: ("Movement", "Jump, super jump and landing"),
    2: ("Movement", "Dash"),
    26: ("Movement", "Flight"),
    5: ("Blocking", "Stand and crouch block"),
    6: ("Blocking", "Air block"),
    24: ("Assists & tag", "Tag in / out and assist entry"),
    13: ("Getting hit", "Hit reactions and knockdown"),
    14: ("Getting hit", "Dizzy"),
    16: ("Getting hit", "Being thrown"),
    17: ("Getting hit", "Wakeup and tech"),
    18: ("Presentation", "Intro"),
    19: ("Presentation", "Win poses"),
}
# group -> (folder, entry). Listed here only when no move claims the animation.
# Characters whose catch code is stubbed out or never plays Char_Catch: nothing can play their group 15 animations.
NO_THROW_CODE_CHARS = frozenset({0x04, 0x18, 0x19, 0x1A, 0x34})
UNUSED_THROWS_NAME = "Unused throw animations"
LEFTOVER_GROUPS: Dict[int, Tuple[str, str]] = {
    15: ("Throws", "Other throw animations"),
    20: ("Presentation", "Taunt and the other group 20 animations"),
    23: ("Effects", "Projectile and effect animations (group 23)"),
    27: ("Effects", "Effect animations (group 27)"),
    28: ("Effects", "Effect animations (group 28)"),
}
_CATEGORY_FOLDER = {
    "Normals": "Normals", "Command Normals": "Command normals", "Target Combos": "Command normals",
    "Throws": "Throws", "Assists": "Assists & tag",
}


@dataclass(frozen=True)
class StateName:
    """A word name for an animation of a common group, and where the code says it."""

    name: str
    src: str  # the source file the evidence is in
    func: str  # the function in it
    snippets: Tuple[str, ...]  # whitespace-normalised C text that must be in the function (the drift test)


def _norm(text: str) -> str:
    return " ".join(text.split())


STATE_NAMES: Dict[Tuple[int, int], StateName] = {}


def _name(refs_names: Dict[Tuple[int, int], str], src: str, func: str, *snippets: str) -> None:
    for ref, name in refs_names.items():
        STATE_NAMES[ref] = StateName(name, src, func, tuple(_norm(s) for s in snippets))


# Walk: act_walk keys the animation on the back key, +6 for the heavy armour.
_name({(0, 2): "Walk forward", (0, 3): "Walk back", (0, 8): "Walk forward (heavy armor)", (0, 9): "Walk back (heavy armor)"},
      "src/pl_act.c", "act_walk",
      "no = ( pl_w->pl_sw_new & KEY_BACK ) >> 10 ;", "if( pl_w->armor_flag & ARMOR_HEAVY ) no += 6 ;",
      "pl_char_set( pl_w, Char_Stand, no + 2 ) ;")
_name({(0, 0): "Stand", (0, 1): "Stand (heavy armor)"}, "src/pl_act.c", "act_stand",
      "if( pl_w->armor_flag & ARMOR_HEAVY ) pl_w->char_no.b.no = 1 ;", "else pl_w->char_no.b.no = 0 ;",
      "pl_char_set( pl_w, Char_Stand, pl_w->char_no.b.no ) ;")
# Jump: act_jump picks 0 (no direction), 1 (forward) or 2 (back); act_sjump 6, 7, 8; the landing 3, 4, 5; the air 9, 10, 11.
_name({(1, 0): "Jump, straight up", (1, 1): "Jump, forward", (1, 2): "Jump, back"}, "src/pl_act.c", "act_jump",
      "else if( pl_w->pl_sw_new & KEY_FORWARD ) pl_w->jump_dir = 0 ;",
      "switch( pl_w->jump_dir ){ case 0: no = 1 ; break ; case 1: no = 2 ; break ; default: no = 0 ; break ; }",
      "pl_char_set( pl_w, Char_Jump, no ) ;")
_name({(1, 6): "Super jump, straight up", (1, 7): "Super jump, forward", (1, 8): "Super jump, back"}, "src/pl_act.c", "act_sjump",
      "switch( pl_w->jump_dir ){ case 0: no = 7 ; break ; case 1: no = 8 ; break ; default: no = 6 ; break ; }",
      "pl_char_set( pl_w, Char_Jump, no ) ;")
_name({(1, 3): "Landing (straight jump)", (1, 4): "Landing (forward jump)", (1, 5): "Landing (back jump)"},
      "src/pl_act.c", "pl_land_set",
      "if( pl_w->jump_dir == -1 ) pl_w->char_no.b.no = 3 ;", "if( pl_w->jump_dir == 0 ) pl_w->char_no.b.no = 4 ;",
      "if( pl_w->jump_dir == 1 ) pl_w->char_no.b.no = 5 ;", "pl_char_set( pl_w, Char_Jump, pl_w->char_no.b.no ) ;")
_name({(1, 9): "In the air (straight jump)", (1, 10): "In the air (forward jump)", (1, 11): "In the air (back jump)"},
      "src/pl_act.c", "jump_ret_set",
      "if( pl_w->jump_dir < 0 ) pl_w->char_no.b.no = 9 ;", "else if( pl_w->jump_dir == 1 ) pl_w->char_no.b.no = 11 ;",
      "else pl_w->char_no.b.no = 10 ;", "pl_char_set( pl_w, Char_Jump, pl_w->char_no.b.no ) ;")
_name({(2, 0): "Dash forward"}, "src/pl_act.c", "act_dash", "pl_char_set( pl_w, Char_Dash, 0 ) ;")
_name({(2, 1): "Dash back"}, "src/pl_act.c", "act_back_dash", "pl_char_set( pl_w, Char_Dash, 1 ) ;")
_name({(3, 0): "Crouch down"}, "src/pl_act.c", "act_crouch", "pl_char_set( pl_w, Char_Crouch, 0 ) ;")
_name({(3, 1): "Crouching"}, "src/pl_act.c", "act_crouching", "pl_char_set( pl_w, Char_Crouch, 1 ) ;")
_name({(3, 2): "Stand up"}, "src/pl_act.c", "act_stand_up", "pl_char_set( pl_w, Char_Crouch, 2 ) ;")
_name({(4, 0): "Turn, standing"}, "src/pl_act.c", "act_turn", "pl_char_set( pl_w, Char_Turn, 0 ) ;")
_name({(4, 1): "Turn, crouching"}, "src/pl_act.c", "act_crouch_turn", "pl_char_set( pl_w, Char_Turn, 1 ) ;")
# Block: act_guard starts it (0 stand, 4 crouch); the hold is 1 / 5, its end 2 / 6, and a blocked hit 3 / 7.
_name({(5, 0): "Block start, standing", (5, 4): "Block start, crouching"}, "src/pl_act.c", "act_guard",
      "pl_w->char_no.b.no = 0 ;", "pl_w->char_no.b.no = 4 ;", "pl_char_set( pl_w, Char_Guard, pl_w->char_no.b.no ) ;")
_name({(5, 1): "Block hold, standing", (5, 5): "Block hold, crouching"}, "src/pl_main.c", "act_guard_start",
      "pl_w->char_no.b.no = pl_w->pl_stance == STANCE_CROUCH ? 5 : 1 ;", "pl_char_set( pl_w, Char_Guard, pl_w->char_no.b.no ) ;")
_name({(5, 2): "Block end, standing", (5, 6): "Block end, crouching"}, "src/pl_main.c", "act_guard_hold",
      "pl_w->char_no.b.no = pl_w->pl_stance == STANCE_CROUCH ? 6 : 2 ;", "pl_char_set( pl_w, Char_Guard, pl_w->char_no.b.no ) ;")
_name({(5, 3): "Block hit, standing", (5, 7): "Block hit, crouching"}, "src/pl_dmg.c", "guard_char_set",
      "no[0] = 3 ;", "no[0] = 7 ;", "pl_char_set( dm_w, Char_Guard, no[0] ) ;")
_name({(6, 0): "Air block start"}, "src/pl_act.c", "act_air_guard", "pl_char_set( pl_w, Char_Air_Guard, 0 ) ;")
_name({(6, 1): "Air block hold"}, "src/pl_main.c", "act_air_guard_start", "pl_char_set( pl_w, Char_Air_Guard, 1 ) ;")
_name({(6, 2): "Air block hit"}, "src/pl_dmg.c", "guard_char_set", "pl_char_set( dm_w, Char_Air_Guard, 2 ) ;")


def common_name(ref: Tuple[int, int]) -> str:
    """The word name the code backs for `(group, anim)`, or "" (the raw name stays alone)."""
    n = STATE_NAMES.get(ref)
    return n.name if n else ""


def anim_raw_name(group: int, anim: int, seq_name: str = "") -> str:
    """`Char_Stand #2 · pl00_stand_02`: the group's symbol, the animation number and the data's own name."""
    return f"{_group_sym(group)} #{anim}" + (f" · {seq_name}" if seq_name else "")


def hit_raw_name(row: int, atck_name: str = "") -> str:
    return f"hit row 0x{row:02X}" + (f" · {atck_name}" if atck_name else "")


@dataclass
class Item:
    """An animation `(group, anim)` or a hit row `(row, 0)` listed in an entry."""

    kind: str  # "anim" | "hit" | "ver" (a version of the move: its ref is (index, 0), its `key` the version key)
    ref: Tuple[int, int]
    name: str  # in words where the code backs them, else the raw name
    raw: str
    via: str = ""  # how the entry got it: "home", "walk", "ternary", "throw", "chain", "continues" (its sequence carries on into another one), "movelist", "catalog", "unlinked"
    funcs: Tuple[str, ...] = ()  # the routines whose pl_char_set call claimed it (walk, ternary)
    effect: bool = False  # played by a projectile or effect object, not the fighter
    note: str = ""
    shared: bool = False  # another entry lists the same item
    shared_with: Tuple[str, ...] = ()  # those entries' names
    key: str = ""  # a "ver" item: the version's key ("LP", "H", ...)


@dataclass
class Entry:
    key: str
    name: str
    kind: str  # "group" (a group of common animations), "move", or "rest" (what is left of a group)
    input: str = ""
    raw: str = ""
    items: List[Item] = field(default_factory=list)

    @property
    def anims(self) -> List[Item]:
        return [i for i in self.items if i.kind == "anim"]

    @property
    def hits(self) -> List[Item]:
        return [i for i in self.items if i.kind == "hit"]


@dataclass
class Folder:
    name: str
    entries: List[Entry] = field(default_factory=list)


@dataclass
class MoveTree:
    char_id: int
    folders: List[Folder]

    def items(self, kind: Optional[str] = None) -> Iterable[Item]:
        for f in self.folders:
            for e in f.entries:
                for i in e.items:
                    if kind is None or i.kind == kind:
                        yield i

    def anims(self) -> set:
        return {i.ref for i in self.items("anim")}

    def hit_rows(self) -> set:
        return {i.ref[0] for i in self.items("hit")}

    def folder(self, name: str) -> Optional[Folder]:
        return next((f for f in self.folders if f.name == name), None)

    def entry(self, folder: str, name_part: str) -> Optional[Entry]:
        f = self.folder(folder)
        return next((e for e in f.entries if name_part in e.name or name_part == e.input), None) if f else None


def editor_key(em) -> str:
    """The key of the tree entry of a movelist-page move (`Entry.key`)."""
    return f"em:{em.move_id or em.label}:{em.input}"


def model_actions(cd: "c_data.CharSourceData") -> List[ActionEntry]:
    """The character's animations that count: those the BIN reader keeps (not the padding alias groups, not groups
    from `ANIM_GROUPS` on)."""
    tbl = list(cd.char_tbl)
    out: List[ActionEntry] = []
    for a in cd.actions:
        g = a.group
        if g >= ANIM_GROUPS:
            continue
        if g >= ALIAS_FROM and g < len(tbl) and any(tbl[h] == tbl[g] for h in range(g)):
            continue
        out.append(a)
    return out


def last_hit_row(hit_data: Sequence) -> int:
    """How many hit rows the character has: up to the last non-empty one (the rest is the BIN's padding)."""
    n = 0
    for i, h in enumerate(hit_data):
        if any(astuple(h)):
            n = i + 1
    return n


def _same_table_as_lower(cd: "c_data.CharSourceData", g: int) -> int:
    """The lower group whose animation table group `g` points at, or -1 (group 26 of a character without flight)."""
    tbl = list(cd.char_tbl)
    if g >= len(tbl):
        return -1
    return next((h for h in range(g) if tbl[h] == tbl[g] and tbl[g] not in ("0", "")), -1)


class _Builder:
    def __init__(self, cd: "c_data.CharSourceData", cat: "mc.CharCatalog", moves: Sequence, links: Dict,
                 throws: Sequence[ThrowSpec] = (), throw_kinds: Optional[Dict[str, str]] = None,
                 chains: Optional[Dict[Tuple[int, int], List[Tuple[int, int]]]] = None) -> None:
        self.chains = chains or {}  # a command normal's first state -> the states its move routine chains after it (rule 4)
        self.throws = list(throws)
        self.throw_kinds = throw_kinds or {}  # a movelist throw row's input -> "command" | "crouch" | "air"
        self.grab_owned: Set[str] = set()  # setter functions a catalog move took (special / hyper grabs)
        self.throw_rank: Dict[str, int] = {}  # a throw entry's key -> its place in the folder
        self.cd = cd
        self.cat = cat
        self.moves = list(moves)
        self.links = links
        self.acts = model_actions(cd)
        self.by_ref = {(a.group, a.anim_idx): a for a in self.acts}
        self.n_rows = last_hit_row(cd.hit_data)
        self.folders = {n: Folder(n) for n in FOLDER_NAMES}
        self.claimed_anims: set = set()
        self.claimed_rows: set = set()

    # -- items ----------------------------------------------------------------------------------------------------
    def anim_item(self, ref: Tuple[int, int], via: str, label: str = "", funcs: Sequence[str] = (), effect: bool = False,
                  note: str = "") -> Optional[Item]:
        act = self.by_ref.get(ref)
        if act is None:
            return None
        raw = anim_raw_name(ref[0], ref[1], act.seq_name)
        if ref[0] < SHARED_BELOW and not effect:
            label = ""  # the catalog's label of a common state is the group's description, not a name of this animation
        return Item("anim", ref, common_name(ref) or label or raw, raw, via, tuple(funcs), effect, note)

    def hit_item(self, row: int, via: str, label: str = "", note: str = "") -> Optional[Item]:
        if not 0 <= row < self.n_rows:
            return None
        raw = hit_raw_name(row, self.cd.atck_names.get(row, ""))
        name = f"Hit row {row}" + (f": {label}" if label else "")
        return Item("hit", (row, 0), name, raw, via, note=note)

    def add(self, entry: Entry, item: Optional[Item]) -> None:
        if item is None or any(i.kind == item.kind and i.ref == item.ref for i in entry.items):
            return
        entry.items.append(item)
        (self.claimed_anims if item.kind == "anim" else self.claimed_rows).add(item.ref if item.kind == "anim" else item.ref[0])

    # -- moves ----------------------------------------------------------------------------------------------------
    def editor_entry(self, em) -> Entry:
        e = Entry(editor_key(em), em.label, "move", em.input)
        fighter = [s for s in em.states if not s[2]]
        effects = [s for s in em.states if s[2]]
        for g, a, eff in fighter:
            self.add(e, self.anim_item((g, a), "movelist"))
            for ref in self.chains.get((g, a), ()):
                self.add(e, self.anim_item(ref, "chain"))
        for g, a, eff in effects:
            self.add(e, self.anim_item((g, a), "movelist", effect=True))
        if em.atck_no is not None:
            self.add(e, self.hit_item(em.atck_no, "movelist"))
        return e

    def catalog_entry(self, m: "mc.MoveEntry") -> Entry:
        who = f" [{m.form_label or m.form}]" if m.form else ""
        e = Entry(f"{m.key}@{m.form or ''}", m.name + who, "move", m.command)
        for s in sorted(m.states, key=lambda s: (1 if s.effect else 0)):
            self.add(e, self.anim_item(s.ref, "walk", s.label, s.funcs, s.effect))
        for ref, (key, fn) in self.links.items():
            if key == m.key and not any(s.ref == ref for s in m.states):
                self.add(e, self.anim_item(ref, "ternary", f"{m.name}: {mc.phase_label(fn, m.key)}", (fn,)))
        for h in m.hits:
            self.add(e, self.hit_item(h.atck_no, "catalog", h.label, "projectile / effect" if h.effect else ""))
        for em in self.moves:
            if em.catalog_key == m.key and em.category in ("Specials", "Hypers") and em.form == m.form and em.atck_no is not None:
                self.add(e, self.hit_item(em.atck_no, "movelist"))
        for sp in self.throws:  # a special or hyper that grabs: its throw's states belong to it (rule 3)
            if sp.setters and set(sp.setters) & set(m.funcs_seen):
                self.grab_owned.update(set(sp.setters) & set(m.funcs_seen))
                for ref in sp.states:
                    self.add(e, self.anim_item(ref, "throw"))
                for row in sp.atck_nos:
                    self.add(e, self.hit_item(row, "throw"))
        # the fighter's own states first, then the effects it spawns, then the hit rows
        e.items.sort(key=lambda i: (i.kind == "hit", i.effect))
        # the versions of the move (Light / Heavy, LP / MP / HP ...) come first; a move with one version has nothing to pick
        if len(m.versions) > 1:
            e.items[:0] = [Item("ver", (n, 0), v.label, f"version {v.key}", "catalog", key=v.key) for n, v in enumerate(m.versions)
                           if v.key != "*"]
        return e

    # -- throws ---------------------------------------------------------------------------------------------------
    _CODE_WORDS = {"move", "hold", "set", "catch", "throw", "start", "end", "init", "wait", "main", "sub", "ck", "chk"}

    def setter_throw_name(self, func: str) -> str:
        """A readable name for a grab no catalog move owns, from the function that starts it (`dash_move` -> Dash Throw).

        When a catalog move's name has a word of the function's name (`drain_hold` -> Power Drain), that move's name is used."""
        words = [w for w in re.split(r"[_\d]+", func) if w and w not in self._CODE_WORDS]
        for m in self.cat.moves:
            if m.key != UNASSIGNED_KEY and words and any(w.lower() in re.findall(r"[a-z]+", m.name.lower()) for w in words):
                return re.sub(r"\s*\(.*\)$", "", m.name) + " Throw"
        return (" ".join(w.capitalize() for w in words) + " Throw") if words else "Throw"

    _THROW_ORDER = {"ground": 0, "crouch": 1, "air": 2, "command": 3}

    def throw_entries(self) -> None:
        """Rule 3: one entry per throw input the code can start, with all of the throw's states (see throw_states.py)."""
        free = {e.key: e for e in self.folders["Throws"].entries}
        made: Dict[Tuple, Entry] = {}  # a throw the code numbers several times for one input (Captain Commando's random pick)
        for sp in self.throws:
            for kind in sp.stances or (["command"] if sp.command else []):
                e = self._throw_row(sp, kind, free)
                twin = (kind, tuple(sp.buttons(kind)), tuple(sp.states))
                if e is None and kind != "command" and sp.states and twin in made:
                    e = made[twin]
                elif e is None:
                    e = self._new_throw(sp, kind)
                    made[twin] = e
                    self.folders["Throws"].entries.append(e)
                else:
                    free.pop(e.key, None)
                for ref in sp.states:
                    self.add(e, self.anim_item(ref, "throw"))
                for row in sp.atck_nos:
                    self.add(e, self.hit_item(row, "throw"))
                self.throw_rank[e.key] = min(self.throw_rank.get(e.key, 10**6), self._THROW_ORDER[kind] * 100 + sp.catch_no)

    def _throw_row(self, sp: ThrowSpec, kind: str, free: Dict[str, Entry]) -> Optional[Entry]:
        """The movelist's row of this throw (the extractor found it by its command or stance), or None."""
        if kind == "ground":
            return None  # the universal 4/6+HP and 4/6+HK are not on the movelist
        for e in free.values():
            if kind == "command":
                if e.input == sp.command:
                    return e
            elif self.throw_kinds.get(e.input) == kind and set(sp.buttons(kind)) & set(e.input.split("+")[-1].split("/")):
                return e
        return None

    @staticmethod
    def _new_throw(sp: ThrowSpec, kind: str) -> Entry:
        btn = "/".join(sp.buttons(kind)) if kind != "command" else ""
        key = f"throw:{sp.catch_no}:{kind}"
        if kind == "ground":
            return Entry(key, f"Ground Throw ({btn})", "move", f"4/6+{btn}")
        if kind == "crouch":
            return Entry(key, f"Crouching Throw ({btn})", "move", f"crouching {btn}")
        if kind == "air":
            return Entry(key, f"Air Throw ({btn})", "move", f"jumping {btn}")
        return Entry(key, "Command Throw", "move", sp.command)

    def build(self) -> List[Folder]:
        F = self.folders
        # the movelist's rows
        followups: Dict[str, List[Entry]] = {}
        for em in self.moves:
            if em.category in ("Specials", "Hypers"):
                continue  # one entry per catalog move, below
            e = self.editor_entry(em)
            if em.category == "Follow-ups":
                parent = next((m for m in self.cat.moves if m.key == em.catalog_key), None)
                e.name = f"{parent.name} › {em.label}" if parent else em.label
                followups.setdefault(em.catalog_key, []).append(e)
            elif em.category == "Assists":
                e.name = f"Assist {em.input}: {em.label}"
                e.input = em.input
                F["Assists & tag"].entries.append(e)
            else:
                F[_CATEGORY_FOLDER.get(em.category, "Command normals")].entries.append(e)
        self.throw_entries()
        # the catalog's moves
        taunts: List[Entry] = []
        for m in self.cat.moves:
            if m.key == UNASSIGNED_KEY:
                continue
            e = self.catalog_entry(m)
            states = [i.ref[0] for i in e.anims]
            if states and all(18 <= g <= 20 for g in states):
                taunts.append(e)
                continue
            folder = F["Hypers"] if m.kind == "Hyper" else F["Specials"]
            folder.entries.append(e)
            folder.entries.extend(followups.pop(m.key, []))
        for sp in self.throws:  # a grab no catalog move owns (the dash throw): an entry of its own in Throws
            loose = [f for f in sp.setters if f not in self.grab_owned]
            owner = self._move_it_hands_to(sp) if loose else None
            if owner is not None and (sp.states or sp.atck_nos):  # the grab is a routine of a special: that special's
                for ref in sp.states:
                    self.add(owner, self.anim_item(ref, "throw"))
                for row in sp.atck_nos:
                    self.add(owner, self.hit_item(row, "throw"))
                owner.items.sort(key=lambda i: (i.kind == "hit", i.effect))
            elif loose and (sp.states or sp.atck_nos):
                e = Entry(f"throw:{sp.catch_no}:setter", self.setter_throw_name(loose[0]), "move", "")
                for ref in sp.states:
                    self.add(e, self.anim_item(ref, "throw"))
                for row in sp.atck_nos:
                    self.add(e, self.hit_item(row, "throw"))
                F["Throws"].entries.append(e)
                self.throw_rank[e.key] = 400 + sp.catch_no
        for rest in followups.values():  # a follow-up whose parent is not a catalog move
            F["Specials"].entries.extend(rest)
        self._follow_continuations()
        # the groups with a home, and what no move claimed
        homes: Dict[Tuple[str, str], Entry] = {}

        def home(folder: str, name: str, kind: str, raw: str) -> Entry:
            if (folder, name) not in homes:
                homes[(folder, name)] = Entry(f"{folder}:{name}", name, kind, raw=raw)
            return homes[(folder, name)]

        for act in self.acts:
            g, ref = act.group, (act.group, act.anim_idx)
            alias_of = _same_table_as_lower(self.cd, g)
            if g in HOME_GROUPS and not (g == 26 and alias_of >= 0):
                folder, name = HOME_GROUPS[g]
                e = home(folder, name, "group", f"{_group_sym(g)} (group {g})")
                it = self.anim_item(ref, "home")
                e.items.append(it)
            elif g in LEFTOVER_GROUPS and ref not in self.claimed_anims:
                folder, name = LEFTOVER_GROUPS[g]
                e = home(folder, name, "rest", f"{_group_sym(g)} (group {g})")
                e.items.append(self.anim_item(ref, "home"))
        # the taunt moves and the homes, in the folders' order
        for (folder, name), e in homes.items():
            F[folder].entries.append(e)
        F["Presentation"].entries.extend(taunts)
        self._order_homes()
        if self.cd.char_id in NO_THROW_CODE_CHARS:
            for e in F["Throws"].entries:
                if e.key == f"Throws:{LEFTOVER_GROUPS[15][1]}":
                    e.name = UNUSED_THROWS_NAME
        # unlinked: every animation and hit row nothing above lists
        listed = {i.ref for f in F.values() for e in f.entries for i in e.items if i.kind == "anim"}
        by_group: Dict[int, Entry] = {}
        for act in self.acts:
            ref = (act.group, act.anim_idx)
            if ref in listed:
                continue
            g = act.group
            alias_of = _same_table_as_lower(self.cd, g)
            raw = f"group {g}" + (f", the same table as group {alias_of}" if alias_of >= 0 else "")
            e = by_group.setdefault(g, Entry(f"unlinked:{g}", f"{_group_sym(g)} (group {g})", "rest", raw=raw))
            e.items.append(self.anim_item(ref, "unlinked", note=f"the same table as group {alias_of}" if alias_of >= 0 else ""))
        F["Unlinked"].entries.extend(by_group[g] for g in sorted(by_group))
        rows = Entry("unlinked:hits", "Hit rows no move names", "rest", raw="hit rows")
        for r in range(self.n_rows):
            if r not in self.claimed_rows:
                rows.items.append(self.hit_item(r, "unlinked"))
        if rows.items:
            F["Unlinked"].entries.append(rows)
        folders = [F[n] for n in FOLDER_NAMES]
        self._mark_shared(folders)
        self._note_twins(folders)
        return [f for f in folders if f.entries]

    def _follow_continuations(self) -> None:
        """A throw animation whose last frame carries on into another one (`CG_NEXT( other_sequence )`, not its own loop)
        takes the entry that plays the first: Shuma-Gorath's Power Throw ends each stance's animation in a shared one."""
        base = lambda n: re.sub(r"_loop$", "", n)
        g15 = {}  # a sequence's name -> the group 15 animations that are it, not claimed yet
        for act in self.acts:
            if act.group == 15 and (15, act.anim_idx) not in self.claimed_anims:
                g15.setdefault(base(act.seq_name), []).append((15, act.anim_idx))
        if not g15:
            return
        for f in self.folders.values():
            for e in f.entries:
                todo = [i.ref for i in e.items if i.kind == "anim" and i.ref[0] == 15]
                while todo:
                    ref = todo.pop()
                    act = self.by_ref.get(ref)
                    seq = self.cd.sequences.get(act.seq_name) if act else None
                    if seq is None:
                        continue
                    for it in seq.items:
                        if not isinstance(it, c_data.CGNext) or base(it.target) == base(act.seq_name):
                            continue
                        for nxt in g15.get(base(it.target), []):
                            if not any(i.ref == nxt and i.kind == "anim" for i in e.items):
                                self.add(e, self.anim_item(nxt, "continues"))
                                todo.append(nxt)

    def _move_it_hands_to(self, sp: ThrowSpec) -> Optional[Entry]:
        """The one special or hyper entry that a grab's setter hands the fighter to (`pl_sp_type = pl2d_sp_chaos` -> `sp_chaos`).

        Shuma-Gorath's powered-up attack grabs from a routine no move's walk reaches, then runs Chaos Dimension's catch routines."""
        found = [e for f in ("Specials", "Hypers") for e in self.folders[f].entries if e.key.split("@")[0] in sp.hands_to]
        return found[0] if len(found) == 1 else None

    def _note_twins(self, folders: List[Folder]) -> None:
        """A leftover throw animation that is the very same sequence as a state listed elsewhere gets a note saying
        which: the game plays the other state, so nothing reaches this copy. It stays where it is."""
        rest_key = f"Throws:{LEFTOVER_GROUPS[15][1]}"
        homes: Dict[str, List[Tuple[Entry, Item]]] = {}  # sequence name -> the anim items listed outside the leftovers
        rest: Optional[Entry] = None
        for f in folders:
            for e in f.entries:
                if e.key == rest_key:
                    rest = e
                    continue
                for i in e.items:
                    act = self.by_ref.get(i.ref) if i.kind == "anim" else None
                    if act is not None:
                        homes.setdefault(act.seq_name, []).append((e, i))
        if rest is None:
            return
        for it in rest.items:
            act = self.by_ref.get(it.ref)
            users = [(e, i) for e, i in homes.get(act.seq_name, []) if i.ref != it.ref] if act else []
            # an entry in a real folder says more than one in "Unlinked"
            users.sort(key=lambda u: u[0].key.startswith("unlinked:"))
            if users:
                e, i = users[0]
                it.note = f"same animation as {i.name} in {e.name}"

    def _order_homes(self) -> None:
        """Home entries follow the order of the spec (the groups as listed in HOME_GROUPS / LEFTOVER_GROUPS)."""
        rank = {}
        for pos, (g, (folder, name)) in enumerate(list(HOME_GROUPS.items()) + list(LEFTOVER_GROUPS.items())):
            rank[(folder, name)] = pos
        for folder in ("Movement", "Blocking", "Getting hit", "Assists & tag", "Presentation", "Effects", "Throws"):
            f = self.folders[folder]
            moves = [e for e in f.entries if (folder, e.name) not in rank]
            homes = sorted((e for e in f.entries if (folder, e.name) in rank), key=lambda e: rank[(folder, e.name)])
            if folder == "Presentation":
                f.entries = [e for e in homes if e.name == "Intro"] + [e for e in homes if e.name == "Win poses"] + moves + \
                    [e for e in homes if e.name not in ("Intro", "Win poses")]
            elif folder in ("Throws", "Assists & tag"):
                if folder == "Throws":
                    moves.sort(key=lambda e: self.throw_rank.get(e.key, 1000))  # stable: the unranked keep their order
                f.entries = (homes + moves) if folder == "Assists & tag" else (moves + homes)
            else:
                f.entries = homes + moves

    @staticmethod
    def _mark_shared(folders: List[Folder]) -> None:
        where: Dict[Tuple[str, Tuple[int, int]], List[Tuple[Entry, Item]]] = {}
        for f in folders:
            for e in f.entries:
                for i in e.items:
                    if i.kind == "ver":
                        continue  # a version belongs to its own move: two moves' "Light" are not one item
                    where.setdefault((i.kind, i.ref), []).append((e, i))
        for users in where.values():
            if len(users) > 1:
                for e, i in users:
                    i.shared = True
                    i.shared_with = tuple(o.name for o, _j in users if o is not e)


def build_move_tree(
    root: Path,
    char_id: int,
    cd: Optional["c_data.CharSourceData"] = None,
    cat: Optional["mc.CharCatalog"] = None,
    moves: Optional[Sequence] = None,
    links: Optional[Dict[Tuple[int, int], Tuple[str, str]]] = None,
) -> MoveTree:
    """Every animation and hit row of the character, in the folders of the layout spec. Plain data, no Tk.

    The arguments default to what the editor loads for `char_id`; pass the ones already in hand (the editor's
    `cd`, `cat`, movelist rows `moves` and `links` from `ternary_links`) to reuse them."""
    from . import editor_data as ed  # imported here: editor_data needs the catalog, not this module

    if cd is None:
        cd = c_data.load_character(root, char_id)
    if cat is None:
        cat = mc.build_catalog(root, char_id, [(a.group, a.anim_idx, a.seq_name, "") for a in cd.actions])
    if moves is None:
        moves = ed.build_editor_moves(root, char_id, cd, cat)
    if links is None:
        links = ternary_links(root, char_id, cat)
    from . import frame_data as fd, throw_states

    src = fd._nml_source(root, char_id)
    extras = fd.extract_extra_throws(root, char_id) if src else []
    specs = (
        throw_states.extract_throw_specs(src.funcs, src.defs.values, char_id, [(x.command, x.func) for x in extras if x.kind == "command"], src.text)
        if src
        else []
    )
    kinds = {x.command: x.kind for x in extras}
    chains: Dict[Tuple[int, int], List[Tuple[int, int]]] = {}
    for c in fd.extract_command_normals(root, char_id) if src else []:
        rest = [n for n in throw_states.extract_chain_states(src.funcs, src.defs.values, c.func, c.case, c.group, src.text) if n != c.anim]
        if rest:
            chains.setdefault((c.group, c.anim), []).extend((c.group, n) for n in rest if (c.group, n) not in chains.get((c.group, c.anim), []))
    return MoveTree(char_id, _Builder(cd, cat, moves, links, specs, kinds, chains).build())
