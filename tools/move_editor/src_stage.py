"""Stages the editor's changes to the game's C source (assist moves, entry offsets, timer lengths, character properties) until Save.

The writers of `src_patch` change a file on disk at once and make no backup. The editor keeps every other edit in
memory until Save, so these are staged the same way: `SrcStage` keeps the edits as a list of `SrcOp`s and applies
each one to a private mirror of the few source files the writers and readers use. The mirror

- checks the edit at once (a refusal raises `SrcPatchError`, nothing is staged),
- gives the panel the values as they will be after Save (`assists()`, `timers()`), and
- is rebuilt from the real files plus a list of ops, which is how Undo and Redo work.

Save calls `preflight()` (the ops must still apply to the real files), backs up `backup_files()`, then `commit()`
replays the ops on the real source with the same writers, so the bytes outside the changed values stay as they were.
"""

from __future__ import annotations

import atexit
import shutil
import tempfile
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Set, Tuple, Union

from . import char_props
from . import frame_data as fd
from . import nml_cancels
from . import src_patch
from .src_patch import SrcPatchError

_MIRRORS: Set[Path] = set()  # mirror folders still on disk; removed at exit when a window closed without `close()`


@atexit.register
def _remove_mirrors() -> None:
    for m in list(_MIRRORS):
        shutil.rmtree(m, ignore_errors=True)


KINDS = ("assist", "unison", "counter", "offset", "type", "timer", "prop", "nml")


@dataclass(frozen=True)
class SrcOp:
    """One staged change. `key` is the assist slot (alpha, beta, gamma), the move macro of a timer, or the id of a
    character property or constant (`char_props`)."""

    kind: str  # one of KINDS
    key: str
    macro: Optional[str] = None  # assist / unison / counter: the move (a plXX_sp_* name)
    level: Optional[int] = None  # assist / unison / counter: atck_level
    entry: Optional[int] = None  # unison: the entry of a slot that picks among several hypers (Silver Samurai)
    value: Optional[Union[int, float]] = None  # offset, type (sel_type_name index), timer frames or a property
    twin: bool = True  # assist / unison: change the twin routine (plXX_sp_zero / plXX_sp_gattai) in the same write
    rules: Optional[Tuple["nml_cancels.NmlRule", ...]] = None  # nml: the character's whole rule list (key "rules")

    def describe(self) -> str:
        bits = [f"{self.kind} {self.key}"]
        for name in ("macro", "level", "entry", "value"):
            v = getattr(self, name)
            if v is not None:
                bits.append(f"{name}={v}")
        if self.kind in ("assist", "unison") and not self.twin:
            bits.append("twin=False")
        if self.rules is not None:
            bits.append(f"{len(self.rules)} rule(s)")
        return " ".join(bits)


def run_op(root: Path, char_id: int, op: SrcOp) -> List[Path]:
    """Apply `op` to the source under `root` with the matching `src_patch` writer; the files written."""
    if op.kind == "assist":
        return src_patch.set_assist(root, char_id, op.key, op.macro, op.level, op.twin)
    if op.kind == "unison":
        return src_patch.set_unison(root, char_id, op.key, op.macro, op.level, op.entry, op.twin)
    if op.kind == "counter":
        return src_patch.set_counter(root, char_id, op.key, op.macro, op.level)
    if op.kind == "offset" and op.value is not None:
        return src_patch.set_entry_offset(root, char_id, op.key, op.value)
    if op.kind == "type" and op.value is not None:
        return src_patch.set_assist_type(root, char_id, op.key, op.value)
    if op.kind == "timer" and op.value is not None:
        td = fd.extract_timer_durations(Path(root), char_id).get(op.key)
        if td is None:
            raise SrcPatchError(f"{op.key} has no timer in the source any more; read the timers again")
        return src_patch.set_timer_frames(root, td, op.value)
    if op.kind == "prop" and op.value is not None:
        return char_props.apply_change(root, char_id, op.key, op.value)
    if op.kind == "nml" and op.rules is not None:
        return nml_cancels.apply_change(root, char_id, op.rules)
    raise SrcPatchError(f"cannot apply {op.describe()}: not a known change")


def stage_files(char_id: int) -> List[str]:
    """The source files (relative to the repo) the writers change and the readers need for one character."""
    hx = f"{char_id:02x}"
    rel = [f"src/s_pl{hx}.c", "src/chrdef.c", "src/sel_light.c", "src/sel_label.c", f"include/pl{hx}_def.h"]
    for fname, _func, _macros in fd.TIMER_GAUGE_SOURCES.get(char_id, []):
        rel.append(f"src/{fname}")
    rel += char_props.files_for(char_id)
    rel += nml_cancels.files_for()
    return list(dict.fromkeys(rel))


class SrcStage:
    """The staged source edits of one character and the mirror they are applied to."""

    def __init__(self, repo_root: Path, char_id: int) -> None:
        self.repo_root = Path(repo_root)
        self.char_id = char_id
        self.mirror = Path(tempfile.mkdtemp(prefix=f"mvc2_src_pl{char_id:02x}_"))
        _MIRRORS.add(self.mirror)
        self.ops: List[SrcOp] = []
        self.touched: Set[str] = set()  # repo-relative files the ops changed
        self._copy_files()

    # -- mirror ---------------------------------------------------------

    def _copy_files(self) -> None:
        for rel in stage_files(self.char_id):
            src = self.repo_root / rel
            if not src.exists():
                continue
            dst = self.mirror / rel
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(src, dst)
        fd.clear_source_caches()

    def reset(self, ops: Tuple[SrcOp, ...] = ()) -> None:
        """Copy the real files again and replay `ops` on them (no ops: drop every staged edit)."""
        self._copy_files()
        self.ops = []
        self.touched = set()
        for op in ops:
            self.apply(op)

    def close(self) -> None:
        shutil.rmtree(self.mirror, ignore_errors=True)
        _MIRRORS.discard(self.mirror)
        fd.clear_source_caches()

    # -- staging --------------------------------------------------------

    def apply(self, op: SrcOp) -> List[Path]:
        """Stage `op`: apply it to the mirror. A refusal raises `SrcPatchError` and stages nothing; an op that
        changes nothing returns [] and is not kept."""
        written = run_op(self.mirror, self.char_id, op)
        for p in written:
            self.touched.add(Path(p).resolve().relative_to(self.mirror.resolve()).as_posix())
        if written:
            self.ops.append(op)
        return written

    # -- what the panel shows -------------------------------------------

    def assists(self) -> Dict[str, fd.AssistInfo]:
        """The assist slots as they will be after Save."""
        return fd.parse_assist_details(self.mirror, self.char_id)

    def timers(self) -> Dict[str, fd.TimerDuration]:
        return fd.extract_timer_durations(self.mirror, self.char_id)

    def unison_entries(self) -> Dict[int, Tuple[str, Optional[int]]]:
        """{entry: (move, atck_level)} of `plXX_sp_unison`: one entry per slot, or entries 2.. for a third slot that
        picks among several hypers (Silver Samurai)."""
        return fd.unison_entries(self.mirror, self.char_id)

    def properties(self) -> "char_props.CharProps":
        """The character's movement and body properties as they will be after Save."""
        return char_props.read_character(self.mirror, self.char_id)

    def type_names(self) -> List[str]:
        return fd.assist_type_names(self.mirror)

    # -- Save -----------------------------------------------------------

    def backup_files(self) -> List[Path]:
        """The real files `commit` will write."""
        return [self.repo_root / rel for rel in sorted(self.touched)]

    def preflight(self) -> None:
        """Replay the ops on a fresh copy of the real files; `SrcPatchError` when one no longer applies (the source
        changed since it was staged). Nothing real is written."""
        check = SrcStage(self.repo_root, self.char_id)
        try:
            for op in self.ops:
                run_op(check.mirror, self.char_id, op)
        finally:
            check.close()

    def commit(self) -> List[Path]:
        """Write every staged op to the real source (after the backup). The files written."""
        written: List[Path] = []
        for op in self.ops:
            for p in run_op(self.repo_root, self.char_id, op):
                if p not in written:
                    written.append(p)
        return written
