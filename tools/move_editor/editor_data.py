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

    ok, msg = measure_and_sync(root, 0x00, on_line=print)    # re-measure in game (worker thread, no Tk)
    backup = write_temp_ml(root, 0x00, cd)                   # the game's movelist screen shows the in-memory page
    ...
    restore_ml(backup)                                       # put the disk page back

The row builders live in `gen_movelists.py`; each row carries the recipe `gen_movelists.refill` replays, so a
live row equals the page row for unchanged data.
"""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import threading
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple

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


_measured_cache: Dict[Path, Tuple[tuple, Dict[Tuple[int, str], gm.Measured]]] = {}


def load_measured(repo_root: Path) -> Dict[Tuple[int, str], gm.Measured]:
    """{(char_id, move_id): Measured} from the per-character files of `tools/movelist_measured/`, re-read only when a
    file is added, removed or changed."""
    path = Path(repo_root).resolve() / gm.MEASURED_NAME
    try:
        files = gm.char_files(path)
        sig = tuple((p.name, st.st_mtime_ns, st.st_size) for _, p in files for st in (p.stat(),))
    except OSError:
        return {}
    if not files:
        return {}
    hit = _measured_cache.get(path)
    if hit is not None and hit[0] == sig:
        return hit[1]
    table = {(m.char_id, m.move_id): m for m in gm.parse_measured(path)}
    _measured_cache[path] = (sig, table)
    return table


def measured_page_values(m: gm.Measured, computed: Dict[str, str]) -> Dict[str, str]:
    """The measured st/act/rec/hit/blk of an OK result exactly as the movelist page prints them (`act` as `N(hits)`,
    a field the harness did not observe keeps its `computed` value). The one implementation is
    `gen_movelists.measured_page_values`, which `merge_measured` uses to build the page."""
    return gm.measured_page_values(m, computed)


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
    form: Optional[str] = None  # the character's form (`mc.FormsCfg.forms` id: "normal", "dark") it is for; None: every form's
    form_index: Optional[int] = None  # that form's place in the character's forms = its index in `pl_dat.form_labels(char_id)`
    assist: Optional[AssistLink] = None  # set on an assist entry only
    # the stance the row starts the move in: its recipe's `air` (a page row) or the assist row's (`gm.AssistRow.air`); None
    # when the row gives none or the code does not settle it
    air: Optional[bool] = None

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
        form=row.form,
        air=bool(row.recipe["air"]) if "air" in row.recipe else None,
    )


def _move_for_macro(cat: mc.CharCatalog, defs, macro: str) -> Optional[mc.MoveEntry]:
    return cat.move_for_sp(defs.values.get(macro))


def default_air(move: mc.MoveEntry) -> Optional[bool]:
    """The stance a catalog move starts in when no row gives one: the ground for a move with a ground command, the air for a
    move whose commands are all air ones (`air ` in front, as `gm.build_moves` reads them), None for a move with no command.

    Spider-Man's Web Ball has the one command `236+P`, read in both stances, and its ground start takes hit 54
    (`webball_init`, `src/s_pl0c.c:1505`); Sakura's air Hadouken has `air 214+P` alone (`jhadou_init`, `src/s_pl22.c:1860`)."""
    cmds = [c for c in (move.command, *move.alt_commands) if c]
    if not cmds:
        return None
    return all(c.startswith("air ") for c in cmds)


def move_air(move: mc.MoveEntry, em: Optional[EditorMove] = None, hit: Optional[mc.HitInfo] = None) -> Optional[bool]:
    """The `air` argument of `move.states_for` and `move.primary_hit` for the editor: the stance of the hit row `hit` picked,
    when only one stance plays it; else that of the special, hyper or assist row `em` of the move (an assist the code does
    not settle gives None, every stance); else `default_air`. A follow-up row names its parent's key but starts in its own
    stance, so it does not count.

    The air Web Ball hit 57 plays in the air (`webball_init`, `src/s_pl0c.c:1518`); an assist row takes the stance of
    `act_change_assist_move` (`src/pl_main.c:1682`)."""
    if hit is not None and hit.stance in ("ground", "air"):
        return hit.stance == "air"
    if em is not None and em.catalog_key == move.key and em.category in ("Specials", "Hypers", "Assists"):
        return em.air
    return default_air(move)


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
            # the stance the assist routine starts the move in (`gm.build_assists`, `src/pl_main.c:1682,1690`)
            states = [(s.group, s.anim, s.effect) for s in move.states_for(vkey, arow.air)]
            atck_no = move.primary_hit(vkey, arow.air)
        thc: List[ThcLink] = []
        for macro in a.thc_macros:
            tm = _move_for_macro(cat, defs, macro)
            link = ThcLink(macro, macro)
            if tm is not None:
                tv = next((v.key for v in tm.versions), "*")
                link = ThcLink(macro, tm.name, tm.key, tv, [(s.group, s.anim, s.effect) for s in tm.states_for(tv, default_air(tm))])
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
                air=arow.air,
            )
        )
    return out


def build_editor_moves(
    repo_root: Path,
    char_id: int,
    cd: c_data.CharSourceData,
    catalog: mc.CharCatalog,
    bounce: Optional[Sequence] = None,
    overrides: Optional[dict] = None,
) -> List[EditorMove]:
    """Every move the character's movelist page lists, built from the editor's data (edits included), then its
    assists: grouped by `CATEGORIES`, in page order inside a group. `bounce` defaults to the cached disk rules.
    `overrides` replaces the overrides file for the page (`None`: read the file); `catalog` should be built with the same."""
    root = Path(repo_root).resolve()
    data = pl_data_from_char(cd)
    page = gm.build_page(
        root, char_id, None, ref_damage(root), bounce if bounce is not None else bounce_rules(root), data=data, cat=catalog,
        overrides=overrides,
    )
    moves = [_from_row(r) for r in page.rows]
    if catalog.forms is not None:
        order = list(catalog.forms.forms)
        for m in moves:
            m.form_index = order.index(m.form) if m.form in order else None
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


# ---------------------------------------------------------------------------
# The movelist pages in the game folder
# ---------------------------------------------------------------------------

_DIST = ("ports", "build-dist")


def dist_movelist_dir(repo_root: Path) -> Path:
    """Where the installed game reads its movelist pages: `ports/build-dist/movelists/`."""
    return Path(repo_root).resolve().joinpath(*_DIST, "movelists")


def _ml_name(char_id: int) -> str:
    return f"char_{char_id:02x}.ml"


def _hidden_child_kwargs() -> dict:
    """A child process with no console window (Windows) and no focus."""
    if os.name != "nt":
        return {}
    si = subprocess.STARTUPINFO()
    si.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    si.wShowWindow = 7  # SW_SHOWMINNOACTIVE
    return {"creationflags": subprocess.CREATE_NO_WINDOW, "startupinfo": si}


def _run_streaming(cmd: List[str], cwd: Path, on_line: Optional[Callable[[str], None]], timeout: float) -> Tuple[int, List[str]]:
    """Runs `cmd` hidden and hands each output line to `on_line` as it arrives; returns (exit code, all lines).
    The exit code is -1 after `timeout` seconds (the child is killed). Safe to call from a worker thread."""
    env = dict(os.environ)
    env["SDL_WINDOW_ACTIVATE_WHEN_SHOWN"] = "0"  # the measure script starts the game minimized, never activated
    env["PYTHONUNBUFFERED"] = "1"
    env["PYTHONIOENCODING"] = "utf-8"
    proc = subprocess.Popen(
        cmd,
        cwd=str(cwd),
        env=env,
        stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        **_hidden_child_kwargs(),
    )
    timed_out = threading.Event()

    def kill() -> None:
        timed_out.set()
        proc.kill()

    timer = threading.Timer(timeout, kill)
    timer.start()
    lines: List[str] = []
    try:
        assert proc.stdout is not None
        for raw in proc.stdout:
            line = raw.decode("utf-8", "replace").rstrip("\r\n")
            lines.append(line)
            if on_line is not None:
                on_line(line)
        proc.wait()
    finally:
        timer.cancel()
        if proc.stdout is not None:
            proc.stdout.close()
    return (-1 if timed_out.is_set() else proc.returncode), lines


def _tool_argv(root: Path, name: str) -> Optional[List[str]]:
    """The argv prefix that runs the C program `tools/c/build/<name>.exe` of `root`; None when it is not built.
    The tests replace this function to run a stub script instead."""
    exe = Path(root) / "tools" / "c" / "build" / f"{name}.exe"
    return [str(exe)] if exe.exists() else None


def measure_and_sync(
    repo_root: Path,
    char_id: int,
    on_line: Optional[Callable[[str], None]] = None,
    timeout: float = 900,
) -> Tuple[bool, str]:
    """Measures one character in game and puts its page in the game folder. Returns (ok, message).

    Runs `tools/c/build/gen_movelists.exe` (the job manifest follows the installed `PLXX_DAT.BIN`), then
    `tools/c/build/measure_movelists.exe --chars XX` (the game starts minimized without focus, the results merge into
    `tools/movelist_measured/char_XX.txt`, and the measurer runs gen_movelists.exe again for the pages), as hidden child
    processes. Each output line goes to `on_line`. Then `ports/port/dist/movelists/char_XX.ml` is copied to
    `ports/build-dist/movelists/` and the `load_measured` cache is dropped. It takes minutes: call it from a worker
    thread. It touches no Tk object, and `on_line` runs on the calling thread."""
    root = Path(repo_root).resolve()
    gen, measure = _tool_argv(root, "gen_movelists"), _tool_argv(root, "measure_movelists")
    for name, argv in (("gen_movelists", gen), ("measure_movelists", measure)):
        if argv is None:
            exe = root / "tools" / "c" / "build" / f"{name}.exe"
            return False, f"{exe} is missing: build tools/c (cmake --build tools/c/build)"
    rc, lines = _run_streaming(gen + ["--repo-root", str(root), "--out-root", str(root)], root, on_line, timeout)
    if rc != 0:
        return False, f"gen_movelists.exe failed (exit code {rc}): {lines[-1] if lines else ''}".rstrip(": ")
    rc, lines = _run_streaming(measure + ["--chars", f"{char_id:02x}", "--repo-root", str(root)], root, on_line, timeout)
    summary = next((ln for ln in reversed(lines) if ln.startswith("measured ")), "")
    problems = [ln[len("PROBLEM "):] for ln in lines if ln.startswith("PROBLEM ")]
    if rc not in (0, 1):  # 1: some jobs had no result; the rest was merged and the pages were generated
        return False, f"measure_movelists.exe failed (exit code {rc}): {lines[-1] if lines else ''}".rstrip(": ")
    src = root / "ports" / "port" / "dist" / "movelists" / _ml_name(char_id)
    if not src.exists():
        return False, f"{src} was not generated"
    dst_dir = dist_movelist_dir(root)
    dst_dir.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(src, dst_dir / src.name)
    _measured_cache.pop(root / gm.MEASURED_NAME, None)
    msg = f"{summary}; {src.name} copied to {dst_dir}".lstrip("; ")
    if problems:
        return False, msg + "; " + "; ".join(problems)
    return True, msg


@dataclass
class MlBackup:
    """What a page in the game folder held before `write_temp_ml`: `restore_ml` puts it back."""

    path: Path
    data: Optional[bytes]  # None: the file did not exist


def render_temp_ml(
    repo_root: Path,
    char_id: int,
    cd: c_data.CharSourceData,
    catalog: Optional[mc.CharCatalog] = None,
    bounce: Optional[Sequence] = None,
    overrides: Optional[dict] = None,
) -> str:
    """The text of `char_XX.ml` for the editor's in-memory character. `overrides` is the editor's working copy of
    `move_overrides/char_XX.json`, used instead of the file for the page and for a catalog built here (`None`: read the
    file); it is not changed.

    The page is built from `cd` (edits included). A measured result stays on a row ([M]) only when the row's computed
    values equal those of the page built from the installed `PLXX_DAT.BIN`, the data the measurement was made on; an
    edited row shows its new computed values ([C]). For unchanged data this is the page on disk, byte for byte."""
    root = Path(repo_root).resolve()
    cat = catalog if catalog is not None else mc.build_catalog(root, char_id, overrides=overrides)
    rules = bounce if bounce is not None else bounce_rules(root)
    ref = ref_damage(root)
    page = gm.build_page(root, char_id, None, ref, rules, data=pl_data_from_char(cd), cat=cat, overrides=overrides)
    base = gm.build_page(root, char_id, None, ref, rules, cat=cat, overrides=overrides)

    def computed(row: gm.Row) -> Dict[str, str]:
        return dict(row.computed) if row.computed else row.values()

    base_vals = {r.move_id: computed(r) for r in base.rows}
    live_vals = {r.move_id: computed(r) for r in page.rows}
    keep = [
        m
        for (cid, move_id), m in load_measured(root).items()
        if cid == char_id and move_id in live_vals and live_vals[move_id] == base_vals.get(move_id)
    ]
    gm.merge_measured([page], keep)
    return gm.render_ml(page)


def write_temp_ml(
    repo_root: Path,
    char_id: int,
    cd: c_data.CharSourceData,
    catalog: Optional[mc.CharCatalog] = None,
    bounce: Optional[Sequence] = None,
    dist_dir: Optional[Path] = None,
    overrides: Optional[dict] = None,
) -> MlBackup:
    """Writes `render_temp_ml` over `char_XX.ml` in the game folder (`dist_dir`, default `ports/build-dist/movelists`),
    so the game's movelist screen shows the editor's data. Returns the backup for `restore_ml`."""
    out_dir = Path(dist_dir) if dist_dir is not None else dist_movelist_dir(repo_root)
    path = out_dir / _ml_name(char_id)
    backup = MlBackup(path, path.read_bytes() if path.exists() else None)
    gm.write_text(path, render_temp_ml(repo_root, char_id, cd, catalog, bounce, overrides))
    return backup


def restore_ml(backup: MlBackup) -> None:
    """Puts back what `write_temp_ml` replaced: the old bytes, or no file when there was none."""
    if backup.data is None:
        backup.path.unlink(missing_ok=True)
    else:
        backup.path.parent.mkdir(parents=True, exist_ok=True)
        backup.path.write_bytes(backup.data)
