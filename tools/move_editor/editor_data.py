"""Frame data for the move editor: the movelist pipeline's view of one character, built from the editor's data.

`gen_movelists.py` turns a character into a page of rows (normals, command normals, specials, ...). This module
builds the same rows from the editor's in-memory `CharSourceData`, so the editor can list every move the page
lists, and re-compute a move's frame data after each edit (`live_row`) without touching the files on disk.

    cd = c_data.load_character(root, 0x00)             # what the editor holds
    cat = move_catalog.build_catalog(root, 0x00)
    moves = build_editor_moves(root, 0x00, cd, cat)     # once per character load
    pl = pl_data_from_char(cd)                          # again after an edit (the views share the edited boxes)
    row = live_row(pl, moves[0], ref_damage(root), bounce_rules(root))   # per edit
    measured = load_measured(root).get((0x00, moves[0].move_id))

The row builders live in `gen_movelists.py`; each row carries the recipe `gen_movelists.refill` replays, so a
live row equals the page row for unchanged data.
"""

from __future__ import annotations

import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

# gen_movelists.py is in tools/, next to this package; tools/ is on sys.path when run from there, not always elsewhere
_TOOLS_DIR = Path(__file__).resolve().parent.parent
if str(_TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(_TOOLS_DIR))

import gen_movelists as gm  # noqa: E402

from . import c_data, frame_data as fd, move_catalog as mc  # noqa: E402

CATEGORIES = ("Normals", "Command Normals", "Target Combos", "Throws", "Specials", "Follow-ups", "Hypers", "Assists")

_KIND_CATEGORY = {
    "norm": "Normals",
    "cmd": "Command Normals",
    "combo": "Target Combos",
    "throw": "Throws",
    "spec": "Specials",
    "followup": "Follow-ups",
    "hyper": "Hypers",
}

State = Tuple[int, int, bool]  # (group, anim, played by an effect object)


# ---------------------------------------------------------------------------
# Data the rows are computed against
# ---------------------------------------------------------------------------


def pl_data_from_char(cd: c_data.CharSourceData) -> fd.PlDatCharData:
    """The frame-data view of the editor's in-memory character (frame boxes and hit rows are shared, not copied)."""
    return fd.from_char_data(cd.char_id, cd)


_ref_damage_cache: Dict[Path, Dict[int, int]] = {}
_bounce_cache: Dict[Path, list] = {}


def ref_damage(repo_root: Path) -> Dict[int, int]:
    """Ryu's hitstun by damage animation (`PL00_DAT.BIN`): the reference every advantage is computed against."""
    key = Path(repo_root).resolve()
    if key not in _ref_damage_cache:
        _ref_damage_cache[key] = fd.damage_durations(fd.load_char_binary(key, 0))
    return _ref_damage_cache[key]


def bounce_rules(repo_root: Path) -> list:
    """The bounce rules of `src/pl_bounce.c`, cached. Pass edited rules to `live_row` instead when the editor has them."""
    key = Path(repo_root).resolve()
    if key not in _bounce_cache:
        _bounce_cache[key] = c_data.parse_bounce_rules(key)
    return _bounce_cache[key]


_measured_cache: Dict[Path, Tuple[Tuple[int, int], Dict[Tuple[int, str], gm.Measured]]] = {}


def load_measured(repo_root: Path) -> Dict[Tuple[int, str], gm.Measured]:
    """{(char_id, move_id): Measured} from `tools/movelist_measured.txt`, re-read only when the file changes."""
    path = Path(repo_root).resolve() / gm.MEASURED_NAME
    try:
        stat = path.stat()
    except OSError:
        return {}
    sig = (stat.st_mtime_ns, stat.st_size)
    hit = _measured_cache.get(path)
    if hit is not None and hit[0] == sig:
        return hit[1]
    table = {(m.char_id, m.move_id): m for m in gm.parse_measured(path)}
    _measured_cache[path] = (sig, table)
    return table


# ---------------------------------------------------------------------------
# The moves of one character
# ---------------------------------------------------------------------------


@dataclass
class ThcLink:
    """A hyper the partner does in a team hyper combo, and where it is in the catalog."""

    macro: str
    name: str
    catalog_key: str = ""  # "" when the catalog has no move for it
    vkey: str = ""
    states: List[State] = field(default_factory=list)


@dataclass
class AssistLink:
    """What an assist entry adds to an `EditorMove`: the slot's data and its team hyper combo hypers."""

    slot: str  # alpha | beta | gamma
    info: fd.AssistInfo
    row: gm.AssistRow  # the page's line: move, type, THC, props
    thc: List[ThcLink] = field(default_factory=list)


@dataclass
class EditorMove:
    category: str  # one of CATEGORIES
    label: str
    input: str
    move_id: str  # the key the page, the measure jobs and `load_measured` use ("" for an assist)
    states: List[State]  # (group, anim, played by an effect object): the move's animation states
    atck_no: Optional[int]  # the hit row the damage and advantage come from
    catalog_key: str = ""  # the `MoveEntry.key` of a special, hyper, follow-up (its parent) or assist; "" otherwise
    vkey: str = ""  # the version of that move ("LP", "H", "*", ...)
    unused: bool = False  # the override file marks it "skip": the game never starts the move
    setup: str = ""  # the measure setup recipe of the page
    props: List[str] = field(default_factory=list)  # the page row's properties
    row: Optional[gm.Row] = None  # the page row ([C] values); None for an assist
    assist: Optional[AssistLink] = None  # set on an assist entry only

    @property
    def primary_state(self) -> Optional[State]:
        """The state to open when the move is picked: the first fighter state, else the first state."""
        return next((s for s in self.states if not s[2]), self.states[0] if self.states else None)


def _category(row: gm.Row) -> str:
    kind = str(row.recipe.get("kind") or "")
    if kind in _KIND_CATEGORY:
        return _KIND_CATEGORY[kind]
    return {"NORM": "Normals", "CMD": "Command Normals", "SPEC": "Specials", "HYPER": "Hypers"}.get(row.sec, "Command Normals")


def _from_row(row: gm.Row) -> EditorMove:
    return EditorMove(
        category=_category(row),
        label=row.name,
        input=row.input,
        move_id=row.move_id,
        states=list(row.states),
        atck_no=row.atck_no,
        catalog_key=str(row.recipe.get("key") or ""),
        vkey=str(row.recipe.get("vkey") or ""),
        unused=row.unused,
        setup=row.setup,
        props=list(row.props),
        row=row,
    )


def _move_for_macro(cat: mc.CharCatalog, defs, macro: str) -> Optional[mc.MoveEntry]:
    sp = defs.values.get(macro)
    return next((m for m in cat.moves if sp is not None and sp in m.sp_types), None)


def _assist_moves(
    repo_root: Path, char_id: int, cat: mc.CharCatalog, assists: Sequence[gm.AssistRow]
) -> List[EditorMove]:
    info = fd.parse_assist_details(repo_root, char_id)
    if not info:
        return []
    defs = mc._parse_defs(repo_root, char_id)
    rows = {a.slot: a for a in assists}
    out: List[EditorMove] = []
    for slot, a in info.items():
        arow = rows.get(slot)
        if arow is None:
            continue
        move = _move_for_macro(cat, defs, a.macro)
        vkey = gm._assist_version(move, a.level) if move is not None else ""
        states: List[State] = []
        atck_no: Optional[int] = None
        if move is not None:
            states = [(s.group, s.anim, s.effect) for s in move.states_for(vkey)]
            atck_no = move.primary_hit(vkey)
        thc: List[ThcLink] = []
        for macro in a.thc_macros:
            tm = _move_for_macro(cat, defs, macro)
            link = ThcLink(macro, macro)
            if tm is not None:
                tv = next((v.key for v in tm.versions), "*")
                link = ThcLink(macro, tm.name, tm.key, tv, [(s.group, s.anim, s.effect) for s in tm.states_for(tv)])
            else:
                link.name = mc.humanize(macro)
            thc.append(link)
        out.append(
            EditorMove(
                category="Assists",
                label=arow.name,
                input=slot,
                move_id="",
                states=states,
                atck_no=atck_no,
                catalog_key=move.key if move is not None else "",
                vkey=vkey,
                props=list(arow.props),
                assist=AssistLink(slot, a, arow, thc),
            )
        )
    return out


def build_editor_moves(
    repo_root: Path,
    char_id: int,
    cd: c_data.CharSourceData,
    catalog: mc.CharCatalog,
    bounce: Optional[Sequence] = None,
) -> List[EditorMove]:
    """Every move the character's movelist page lists, built from the editor's data (edits included), then its
    assists: grouped by `CATEGORIES`, in page order inside a group. `bounce` defaults to the cached disk rules."""
    root = Path(repo_root).resolve()
    data = pl_data_from_char(cd)
    page = gm.build_page(
        root, char_id, None, ref_damage(root), bounce if bounce is not None else bounce_rules(root), data=data, cat=catalog
    )
    moves = [_from_row(r) for r in page.rows]
    moves.sort(key=lambda m: CATEGORIES.index(m.category))  # stable: the page order is kept inside a category
    return moves + _assist_moves(root, char_id, catalog, page.assists)


def live_row(
    pl_data: fd.PlDatCharData, move: EditorMove, ref_damage: Dict[int, int], bounce_rules: Sequence
) -> gm.Row:
    """The move's row computed again from `pl_data` (`pl_data_from_char` of the edited character): [C] st / act /
    rec / hit / blk and the properties (Invuln, Projectile, Dur, Armor, ...). Equal to `move.row` for unchanged data."""
    if move.row is None:
        raise ValueError(f"{move.label!r} is an assist entry: it has no frame data row of its own")
    return gm.refill(move.row, pl_data, ref_damage, bounce_rules)
