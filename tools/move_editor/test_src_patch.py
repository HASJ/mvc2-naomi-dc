"""Tests of `src_patch` (the writers for assists, counters, entry offsets, assist types and timer lengths) and of
`move_catalog.save_overrides`.

Every test patches a temporary copy of the source files it needs and reads the result back with
`frame_data.parse_assist_details` / `extract_timer_durations`. The real `src/` and `move_overrides/` are never written.

Run from tools/:  python -m unittest move_editor.test_src_patch
"""

from __future__ import annotations

import json
import shutil
import sys
import tempfile
import unittest
from pathlib import Path
from typing import Callable, Dict, Iterable, List, Optional, Tuple
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from move_editor import frame_data as fd, move_catalog as mc, src_patch as sp  # noqa: E402

REPO = Path(__file__).resolve().parent.parent.parent
CHARS = range(0x3B)

ASSIST_SUPPORT = ("chrdef.c", "sel_light.c", "sel_label.c")


def copy_repo(dest: Path, chars: Iterable[int] = (), files: Iterable[str] = ASSIST_SUPPORT) -> Path:
    """A small stand-in for the repo in `dest`: `src/s_plXX.c` and `include/plXX_def.h` of `chars`, plus `files`."""
    (dest / "src").mkdir(parents=True, exist_ok=True)
    (dest / "include").mkdir(parents=True, exist_ok=True)
    for cid in chars:
        shutil.copy2(REPO / "src" / f"s_pl{cid:02x}.c", dest / "src")
        header = REPO / "include" / f"pl{cid:02x}_def.h"
        if header.exists():
            shutil.copy2(header, dest / "include")
    for name in files:
        shutil.copy2(REPO / "src" / name, dest / "src")
    return dest


def routine_sites(root: Path, char_id: int, routine: str) -> Dict[int, Tuple[str, Optional[int]]]:
    """{entry: (macro, level)} of `plXX_sp_<routine>` as the reader sees it (empty when the routine is not there)."""
    text = (root / "src" / f"s_pl{char_id:02x}.c").read_text(encoding="latin-1")
    body = fd._c_function_body(text, f"pl{char_id:02x}_sp_{routine}")
    if body is None:
        return {}
    return {k: (s.macro, s.level) for k, s in fd._personal_sites(body, char_id).items()}


def rewrite_function(path: Path, func: str, edit: Callable[[str], str]) -> None:
    """Applies `edit` to the text of one function of a (temporary) source file; the edit must change it."""
    text = path.read_bytes().decode("latin-1")
    span = fd._c_function_span(text, func)
    assert span is not None, func
    body = text[span[0] : span[1]]
    new = edit(body)
    assert new != body, f"the edit of {func} changed nothing"
    path.write_bytes((text[: span[0]] + new + text[span[1] :]).encode("latin-1"))
    fd.clear_source_caches()


def changed_lines(old: bytes, new: bytes) -> List[int]:
    """The 1-based numbers of the lines that differ (the files must have the same number of lines)."""
    a, b = old.split(b"\n"), new.split(b"\n")
    assert len(a) == len(b), "the line count changed"
    return [i + 1 for i, (x, y) in enumerate(zip(a, b)) if x != y]


class TempRepoCase(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory(prefix="srcpatch_")
        self.addCleanup(self._tmp.cleanup)
        self.root = Path(self._tmp.name)
        fd.clear_source_caches()
        self.addCleanup(fd.clear_source_caches)

    def repo(self, chars: Iterable[int] = (), files: Iterable[str] = ASSIST_SUPPORT) -> Path:
        return copy_repo(self.root, chars, files)

    def src(self, name: str) -> Path:
        return self.root / "src" / name


class AssistWriterTests(TempRepoCase):
    def test_switch_layout_changes_move_and_strength(self) -> None:
        """Ryu's alpha is `case 0: pl_sp_type = ...; atck_level = 1;`."""
        self.repo([0x00])
        p = self.src("s_pl00.c")
        before = p.read_bytes()
        det0 = fd.parse_assist_details(self.root, 0)
        self.assertEqual((det0["alpha"].macro, det0["alpha"].level), ("pl00_sp_shouryu", 1))
        touched = sp.set_assist(self.root, 0, "alpha", "pl00_sp_hadou", 0, twin=False)
        self.assertEqual(touched, [p])
        det = fd.parse_assist_details(self.root, 0)
        self.assertEqual((det["alpha"].macro, det["alpha"].level), ("pl00_sp_hadou", 0))
        self.assertEqual((det["beta"].macro, det["gamma"].macro), (det0["beta"].macro, det0["gamma"].macro))
        # two numbers/names changed in two lines; with twin=False plXX_sp_zero (the same text) is untouched
        self.assertEqual(len(changed_lines(before, p.read_bytes())), 2)
        after = p.read_text(encoding="latin-1")
        zero = fd._c_function_body(after, "pl00_sp_zero")
        self.assertEqual(zero, fd._c_function_body(before.decode("latin-1"), "pl00_sp_zero"))

    def test_only_the_value_changes(self) -> None:
        """Everything but the macro name and the digit stays byte for byte."""
        self.repo([0x00])
        p = self.src("s_pl00.c")
        before = p.read_bytes()
        sp.set_assist(self.root, 0, 1, "pl00_sp_tatsu", 0, twin=False)  # beta: pl00_sp_hadou, 1
        after = p.read_bytes()
        lines_before, lines_after = before.split(b"\n"), after.split(b"\n")
        changed = changed_lines(before, after)
        self.assertEqual(len(changed), 2)
        macro_line, level_line = changed
        self.assertEqual(lines_before[macro_line - 1].replace(b"pl00_sp_hadou", b"pl00_sp_tatsu"), lines_after[macro_line - 1])
        self.assertEqual(lines_before[level_line - 1].replace(b"atck_level = 1", b"atck_level = 0"), lines_after[level_line - 1])

    def test_noop_writes_nothing(self) -> None:
        self.repo([0x00])
        p = self.src("s_pl00.c")
        before = p.read_bytes()
        mtime = p.stat().st_mtime_ns
        self.assertEqual(sp.set_assist(self.root, 0, "alpha", "pl00_sp_shouryu", 1), [])
        self.assertEqual(sp.set_assist(self.root, 0, "alpha"), [])
        self.assertEqual(sp.set_unison(self.root, 0, "alpha"), [])
        self.assertEqual(p.read_bytes(), before)
        self.assertEqual(p.stat().st_mtime_ns, mtime)

    def test_table_layout_with_pairs(self) -> None:
        """A table of `{ move, level }` pairs (Silver Samurai's assist)."""
        self.repo([0x2F])
        p = self.src("s_pl2f.c")
        before = p.read_bytes()
        det0 = fd.parse_assist_details(self.root, 0x2F)
        sp.set_assist(self.root, 0x2F, "beta", "pl2f_sp_rapid", 0, twin=False)
        det = fd.parse_assist_details(self.root, 0x2F)
        self.assertEqual((det["beta"].macro, det["beta"].level), ("pl2f_sp_rapid", 0))
        self.assertEqual(det["alpha"].macro, det0["alpha"].macro)
        self.assertEqual(det["gamma"].macro, det0["gamma"].macro)
        self.assertEqual(len(changed_lines(before, p.read_bytes())), 1)  # the three pairs share a line

    def test_bare_table_has_no_level(self) -> None:
        """Rogue's unison table lists moves only: the move changes, a level cannot."""
        self.repo([0x0A])
        sp.set_unison(self.root, 0x0A, "beta", "pl0a_sp_rising")
        det = fd.parse_assist_details(self.root, 0x0A)
        self.assertIn("pl0a_sp_rising", det["beta"].thc_macros)
        with self.assertRaisesRegex(sp.SrcPatchError, "no `atck_level`"):
            sp.set_unison(self.root, 0x0A, "gamma", None, 1)

    def test_unison_switch_layout(self) -> None:
        self.repo([0x00])
        sp.set_unison(self.root, 0, "gamma", "pl00_sp_shinkuu")
        det = fd.parse_assist_details(self.root, 0)
        self.assertEqual(det["gamma"].thc_macros, ["pl00_sp_shinkuu"])
        self.assertEqual(det["alpha"].thc_macros, ["pl00_sp_shinkuu"])  # unchanged (was already shinkuu)

    def test_shared_assignment_is_refused(self) -> None:
        """Psylocke's beta and gamma are one `case 1: case 2:` group, and one `atck_level` follows the switch for
        all three slots."""
        self.repo([0x08])
        p = self.src("s_pl08.c")
        before = p.read_bytes()
        with self.assertRaisesRegex(sp.SrcPatchError, "share one `pl_sp_type"):
            sp.set_assist(self.root, 8, "beta", "pl08_sp_spin")
        with self.assertRaisesRegex(sp.SrcPatchError, "share one `atck_level`"):
            sp.set_assist(self.root, 8, "alpha", None, 0)
        self.assertEqual(p.read_bytes(), before)
        # a slot that owns its assignment still works
        sp.set_assist(self.root, 8, "alpha", "pl08_sp_blast", twin=False)
        self.assertEqual(fd.parse_assist_details(self.root, 8)["alpha"].macro, "pl08_sp_blast")

    def test_element_slot_needs_an_entry(self) -> None:
        """Silver Samurai's third hyper depends on the element: four entries; `entry` picks one."""
        self.repo([0x2F])
        with self.assertRaisesRegex(sp.SrcPatchError, "entry="):
            sp.set_unison(self.root, 0x2F, "gamma", "pl2f_sp_homura")
        sp.set_unison(self.root, 0x2F, "gamma", "pl2f_sp_homura", entry=3)
        det = fd.parse_assist_details(self.root, 0x2F)
        # entries 2..5 were raimei, raimei, hyouga, homura; entry 3 is homura now (the list has no repeats)
        self.assertEqual(det["gamma"].thc_macros, ["pl2f_sp_raimei", "pl2f_sp_homura", "pl2f_sp_hyouga"])
        sp.set_unison(self.root, 0x2F, "alpha", "pl2f_sp_hshuriken")
        self.assertEqual(fd.parse_assist_details(self.root, 0x2F)["alpha"].thc_macros, ["pl2f_sp_hshuriken"])

    def test_bad_input(self) -> None:
        self.repo([0x00, 0x01])
        p = self.src("s_pl00.c")
        before = p.read_bytes()
        bad = [
            (("nope", "pl00_sp_hadou", 1), "unknown assist slot"),
            ((3, "pl00_sp_hadou", 1), "not 0, 1 or 2"),
            (("alpha", "pl01_sp_x", 1), "not a pl00_sp_"),
            (("alpha", "pl00_sp_doesnotexist", 1), "not defined in include/pl00_def.h"),
            (("alpha", "pl00_sp_hadou", 256), "does not fit a Uint8"),
        ]
        for args, msg in bad:
            with self.subTest(args=args):
                with self.assertRaisesRegex(sp.SrcPatchError, msg):
                    sp.set_assist(self.root, 0, *args)
                with self.assertRaisesRegex(sp.SrcPatchError, msg):
                    sp.set_unison(self.root, 0, *args, twin=False)
        with self.assertRaisesRegex(sp.SrcPatchError, "outside 0x00-0x3a"):
            sp.set_assist(self.root, 0x40, "alpha", None, 1)
        with self.assertRaisesRegex(sp.SrcPatchError, "cannot read"):
            sp.set_assist(self.root, 2, "alpha", None, 1)  # s_pl02.c is not in the copy
        self.assertEqual(p.read_bytes(), before)

    def test_crlf_files_keep_their_line_endings(self) -> None:
        self.repo([0x00])
        p = self.src("s_pl00.c")
        p.write_bytes(p.read_bytes().replace(b"\n", b"\r\n"))
        before = p.read_bytes()
        sp.set_assist(self.root, 0, "alpha", "pl00_sp_hadou", 0)
        after = p.read_bytes()
        self.assertEqual(after.count(b"\r\n"), before.count(b"\r\n"))
        self.assertEqual(after.count(b"\n"), after.count(b"\r\n"))
        self.assertEqual(fd.parse_assist_details(self.root, 0)["alpha"].macro, "pl00_sp_hadou")


class TwinWriterTests(TempRepoCase):
    """`twin=True`: `plXX_sp_zero` (the counter) follows `plXX_sp_assist`, `plXX_sp_gattai` follows `plXX_sp_unison`."""

    def test_assist_change_reaches_the_counter(self) -> None:
        self.repo([0x00])
        p = self.src("s_pl00.c")
        before = p.read_bytes()
        self.assertEqual(routine_sites(self.root, 0, "zero"), routine_sites(self.root, 0, "assist"))
        with mock.patch.object(sp, "_write", wraps=sp._write) as write:
            touched = sp.set_assist(self.root, 0, "alpha", "pl00_sp_hadou", 0)
        self.assertEqual(touched, [p])
        self.assertEqual(write.call_count, 1)  # both routines go out in one write
        for routine in ("assist", "zero"):
            sites = routine_sites(self.root, 0, routine)
            self.assertEqual(sites[0], ("pl00_sp_hadou", 0), routine)
            self.assertEqual((sites[1], sites[2]), (("pl00_sp_hadou", 1), ("pl00_sp_tatsu", 1)), routine)
        self.assertEqual(len(changed_lines(before, p.read_bytes())), 4)  # macro and level, in each routine
        fd.clear_source_caches()
        det = fd.parse_assist_details(self.root, 0)
        self.assertEqual((det["alpha"].macro, det["alpha"].level), ("pl00_sp_hadou", 0))

    def test_unison_change_reaches_gattai(self) -> None:
        self.repo([0x00])
        p = self.src("s_pl00.c")
        before = routine_sites(self.root, 0, "unison")
        self.assertEqual(routine_sites(self.root, 0, "gattai"), before)
        self.assertEqual(sp.set_unison(self.root, 0, "beta", "pl00_sp_shin_shouryu"), [p])
        for routine in ("unison", "gattai"):
            sites = routine_sites(self.root, 0, routine)
            self.assertEqual(sites[1][0], "pl00_sp_shin_shouryu", routine)
            self.assertEqual((sites[0], sites[2]), (before[0], before[2]), routine)

    def test_element_entry_reaches_the_same_entry_of_gattai(self) -> None:
        """Silver Samurai's third hyper: `entry` names the element's entry in both routines."""
        self.repo([0x2F])
        before = routine_sites(self.root, 0x2F, "gattai")
        self.assertEqual(before, routine_sites(self.root, 0x2F, "unison"))
        sp.set_unison(self.root, 0x2F, "gamma", "pl2f_sp_homura", entry=3)
        for routine in ("unison", "gattai"):
            sites = routine_sites(self.root, 0x2F, routine)
            self.assertEqual(sites[3][0], "pl2f_sp_homura", routine)
            self.assertEqual({k: v for k, v in sites.items() if k != 3}, {k: v for k, v in before.items() if k != 3})

    def test_twin_false_leaves_the_twin_alone(self) -> None:
        self.repo([0x00])
        zero = routine_sites(self.root, 0, "zero")
        gattai = routine_sites(self.root, 0, "gattai")
        sp.set_assist(self.root, 0, "alpha", "pl00_sp_hadou", 0, twin=False)
        sp.set_unison(self.root, 0, "alpha", "pl00_sp_tatsu", twin=False)
        self.assertEqual(routine_sites(self.root, 0, "assist")[0], ("pl00_sp_hadou", 0))
        self.assertEqual(routine_sites(self.root, 0, "zero"), zero)
        self.assertEqual(routine_sites(self.root, 0, "gattai"), gattai)

    def test_diverging_twin_is_refused(self) -> None:
        """Slot 02 gamma is Sonic Wave in the assist and Super Mega Rate in the counter; 01 beta is the same move
        with strength 0 in the assist and 1 in the counter. Any change is refused and nothing is written;
        twin=False still changes the assist."""
        self.repo([0x01, 0x02])
        self.assertEqual(routine_sites(self.root, 2, "assist")[2], ("pl02_sp_sonic", 1))
        self.assertEqual(routine_sites(self.root, 2, "zero")[2], ("pl02_sp_smr", 1))
        self.assertEqual(routine_sites(self.root, 1, "assist")[1], ("pl01_sp_powerbomb", 0))
        self.assertEqual(routine_sites(self.root, 1, "zero")[1], ("pl01_sp_powerbomb", 1))
        cases = [
            (2, "gamma", {"macro": "pl02_sp_smr"}, r"holds \(pl02_sp_smr, 1\)"),
            (2, "gamma", {"level": 0}, r"holds \(pl02_sp_smr, 1\)"),
            (1, "beta", {"level": 1}, r"holds \(pl01_sp_powerbomb, 1\)"),
            (1, "beta", {"macro": "pl01_sp_lariat"}, r"holds \(pl01_sp_powerbomb, 1\)"),
        ]
        for cid, slot, kw, holds in cases:
            with self.subTest(char=cid, slot=slot, **kw):
                p = self.src(f"s_pl{cid:02x}.c")
                before = p.read_bytes()
                with self.assertRaisesRegex(sp.SrcPatchError, rf"pl{cid:02x}_sp_zero {holds}"):
                    sp.set_assist(self.root, cid, slot, **kw)
                self.assertEqual(p.read_bytes(), before)
        sp.set_assist(self.root, 2, "gamma", "pl02_sp_smr", twin=False)
        self.assertEqual(routine_sites(self.root, 2, "assist")[2][0], "pl02_sp_smr")
        self.assertEqual(routine_sites(self.root, 2, "zero")[2][0], "pl02_sp_smr")

    def test_noop_does_not_look_at_the_twin(self) -> None:
        self.repo([0x02])
        a, z = routine_sites(self.root, 2, "assist")[2], routine_sites(self.root, 2, "zero")[2]
        self.assertNotEqual(a, z)
        self.assertEqual(sp.set_assist(self.root, 2, "gamma", a[0], a[1]), [])

    def test_missing_twin_is_refused(self) -> None:
        self.repo([0x00])
        p = self.src("s_pl00.c")
        p.write_bytes(p.read_bytes().replace(b"pl00_sp_zero", b"pl00_sp_nada").replace(b"pl00_sp_gattai", b"pl00_sp_nada2"))
        fd.clear_source_caches()
        before = p.read_bytes()
        with self.assertRaisesRegex(sp.SrcPatchError, "pl00_sp_zero does not exist"):
            sp.set_assist(self.root, 0, "alpha", "pl00_sp_hadou")
        with self.assertRaisesRegex(sp.SrcPatchError, "pl00_sp_gattai does not exist"):
            sp.set_unison(self.root, 0, "alpha", "pl00_sp_tatsu")
        self.assertEqual(p.read_bytes(), before)
        sp.set_assist(self.root, 0, "alpha", "pl00_sp_hadou", twin=False)
        sp.set_unison(self.root, 0, "alpha", "pl00_sp_tatsu", twin=False)
        self.assertEqual(routine_sites(self.root, 0, "assist")[0][0], "pl00_sp_hadou")
        self.assertEqual(routine_sites(self.root, 0, "unison")[0][0], "pl00_sp_tatsu")

    def test_twin_sharing_where_the_main_routine_does_not(self) -> None:
        """Ryu with a counter whose slots 1 and 2 are one `case 1: case 2:` group (and the assist's beta and gamma
        hold the same move): the assist's slot owns its assignment, the counter's does not."""
        self.repo([0x00])
        p = self.src("s_pl00.c")
        rewrite_function(p, "pl00_sp_assist", lambda b: b.replace("pl00_sp_tatsu", "pl00_sp_hadou"))
        rewrite_function(
            p,
            "pl00_sp_zero",
            lambda b: b.replace(
                "\tcase 1:\n\t\tpl_w->pl_sp_type = pl00_sp_hadou ;\n\t\tpl_w->atck_level = 1 ;\n\t\tbreak ;\n"
                "\tcase 2:\n\t\tpl_w->pl_sp_type = pl00_sp_tatsu ;\n\t\tpl_w->atck_level = 1 ;\n\t\tbreak ;\n",
                "\tcase 1:\n\tcase 2:\n\t\tpl_w->pl_sp_type = pl00_sp_hadou ;\n\t\tpl_w->atck_level = 1 ;\n\t\tbreak ;\n",
            ),
        )
        self.assertEqual(routine_sites(self.root, 0, "assist"), routine_sites(self.root, 0, "zero"))
        before = p.read_bytes()
        with self.assertRaisesRegex(sp.SrcPatchError, r"pl00_sp_zero: slots \[1, 2\] share one `pl_sp_type =`"):
            sp.set_assist(self.root, 0, "beta", "pl00_sp_tatsu")
        with self.assertRaisesRegex(sp.SrcPatchError, r"pl00_sp_zero: slots \[1, 2\] share one `atck_level`"):
            sp.set_assist(self.root, 0, "beta", None, 0)
        self.assertEqual(p.read_bytes(), before)
        sp.set_assist(self.root, 0, "beta", "pl00_sp_tatsu", 0, twin=False)
        self.assertEqual(routine_sites(self.root, 0, "assist")[1], ("pl00_sp_tatsu", 0))

    def test_crlf_and_spacing_survive_in_both_routines(self) -> None:
        self.repo([0x00])
        p = self.src("s_pl00.c")
        p.write_bytes(p.read_bytes().replace(b"\n", b"\r\n"))
        before = p.read_bytes()
        sp.set_assist(self.root, 0, "gamma", "pl00_sp_hadou", 0)
        after = p.read_bytes()
        self.assertEqual(after.count(b"\r\n"), before.count(b"\r\n"))
        self.assertEqual(after.count(b"\n"), after.count(b"\r\n"))
        self.assertEqual(len(changed_lines(before, after)), 4)
        for routine in ("assist", "zero"):
            self.assertEqual(routine_sites(self.root, 0, routine)[2], ("pl00_sp_hadou", 0), routine)

    def _sweep(
        self,
        main: str,
        twin: str,
        call: Callable[..., List[Path]],
        key: str,
        newvalue: Callable[[int, Tuple[str, Optional[int]], List[str]], Optional[object]],
    ) -> Dict[str, int]:
        """Changes `key` (macro or level) of every entry of `plXX_sp_<main>` of every character with twin=True and
        checks the outcome against what the reader says about the two routines: it works only when the twin holds the
        same (macro, level) and shares nothing the main routine does not; a success shows in both routines and
        changes nothing else; every refusal leaves the file as it was."""
        count = {"changed": 0, "main shared": 0, "twin shared": 0, "diverges": 0}
        for cid in CHARS:
            self.repo([cid])
            fm, ft = f"pl{cid:02x}_sp_{main}", f"pl{cid:02x}_sp_{twin}"
            msites = routine_sites(self.root, cid, main)
            if not msites:
                continue
            tsites = routine_sites(self.root, cid, twin)
            self.assertEqual(set(msites), set(tsites), f"{cid:02x}: {main} and {twin} have different entries")
            header = (self.root / "include" / f"pl{cid:02x}_def.h").read_text(encoding="latin-1").splitlines()
            macros = [
                ln.split()[1]
                for ln in header
                if ln.lstrip().startswith("#define") and len(ln.split()) > 1 and ln.split()[1].startswith(f"pl{cid:02x}_sp_")
            ]
            for k, cur in sorted(msites.items()):
                new = newvalue(cid, cur, macros)
                if new is None:
                    continue  # e.g. a level on a slot without one
                with self.subTest(char=f"{cid:02x}", entry=k, change=key):
                    p = self.src(f"s_pl{cid:02x}.c")
                    before = p.read_bytes()
                    args = {key: new}
                    try:
                        files = call(cid, k, **args)
                    except sp.SrcPatchError as exc:
                        msg = str(exc)
                        self.assertEqual(p.read_bytes(), before, msg)
                        if "share one" in msg and msg.startswith(fm + ":"):
                            count["main shared"] += 1
                        elif "share one" in msg and msg.startswith(ft + ":"):
                            count["twin shared"] += 1
                            self.assertEqual(cur, tsites[k])
                        elif msg.startswith("slot ") and ft in msg and "holds" in msg:
                            count["diverges"] += 1
                            self.assertNotEqual(cur, tsites[k])
                        elif "no `atck_level` number" in msg:
                            self.assertIsNone(cur[1])
                        else:
                            self.fail(f"{cid:02x} entry {k}: unexpected refusal: {msg}")
                        continue
                    count["changed"] += 1
                    self.assertEqual(files, [p])
                    self.assertEqual(cur, tsites[k], "a twin that differed must have been refused")
                    for routine in (main, twin):
                        now = routine_sites(self.root, cid, routine)
                        old = msites if routine == main else tsites
                        expect = dict(old)
                        expect[k] = (new, cur[1]) if key == "macro" else (cur[0], new)
                        self.assertEqual(now, expect, f"{cid:02x} {routine} after changing entry {k}")
                    p.write_bytes(before)
                    fd.clear_source_caches()
        return count

    @staticmethod
    def _other_macro(cid: int, cur: Tuple[str, Optional[int]], macros: List[str]) -> Optional[str]:
        return next((m for m in macros if m != cur[0]), None)

    @staticmethod
    def _other_level(cid: int, cur: Tuple[str, Optional[int]], macros: List[str]) -> Optional[int]:
        return None if cur[1] is None else (cur[1] + 1) % 5

    def test_sweep_assist_against_zero(self) -> None:
        """All 59 characters, every assist entry: a new move, then a new strength."""
        def call(cid, k, **kw):
            return sp.set_assist(self.root, cid, min(k, 2), **kw)

        macro = self._sweep("assist", "zero", call, "macro", self._other_macro)
        level = self._sweep("assist", "zero", call, "level", self._other_level)
        self.assertGreater(macro["changed"], 100)
        self.assertGreater(level["changed"], 100)
        self.assertGreater(macro["diverges"], 15)  # the counter often differs from the assist
        self.assertGreater(level["diverges"], 10)
        self.assertGreater(macro["main shared"], 0)

    def test_sweep_unison_against_gattai(self) -> None:
        """All 59 characters, every unison entry: the partner's team hyper and the joiner's hyper never differ in the
        source, so nothing is refused for that."""
        def call(cid, k, **kw):
            return sp.set_unison(self.root, cid, min(k, 2), entry=k, **kw)

        macro = self._sweep("unison", "gattai", call, "macro", self._other_macro)
        level = self._sweep("unison", "gattai", call, "level", self._other_level)
        for name, c in (("macro", macro), ("level", level)):
            self.assertEqual(c["diverges"], 0, name)
            self.assertEqual(c["twin shared"], 0, name)
            self.assertGreater(c["changed"], 0, name)


class CounterWriterTests(TempRepoCase):
    """`set_counter` edits `plXX_sp_zero` alone; `AssistInfo.counter_*` shows it."""

    def test_reader_shows_the_counter(self) -> None:
        self.repo([0x00, 0x02])
        ryu = fd.parse_assist_details(self.root, 0)["beta"]
        self.assertEqual((ryu.counter_macro, ryu.counter_level), (ryu.macro, ryu.level))
        self.assertFalse(ryu.counter_differs)
        self.assertEqual(ryu.counter_name, ryu.name)
        g = fd.parse_assist_details(self.root, 2)["gamma"]
        self.assertEqual((g.macro, g.counter_macro), ("pl02_sp_sonic", "pl02_sp_smr"))
        self.assertTrue(g.counter_differs)
        self.assertNotEqual(g.counter_name, g.name)
        self.assertEqual(g.counter_strength, "H")

    def test_counter_edit_leaves_the_assist(self) -> None:
        self.repo([0x02])
        p = self.src("s_pl02.c")
        before = p.read_bytes()
        assist = routine_sites(self.root, 2, "assist")
        self.assertEqual(sp.set_counter(self.root, 2, "gamma", "pl02_sp_sonic", 0), [p])
        self.assertEqual(routine_sites(self.root, 2, "assist"), assist)
        self.assertEqual(routine_sites(self.root, 2, "zero")[2], ("pl02_sp_sonic", 0))
        self.assertEqual(len(changed_lines(before, p.read_bytes())), 2)
        det = fd.parse_assist_details(self.root, 2)["gamma"]
        self.assertEqual((det.counter_macro, det.counter_level), ("pl02_sp_sonic", 0))
        self.assertEqual((det.macro, det.level), tuple(assist[2]))

    def test_editing_the_counter_to_match_unlocks_the_twin(self) -> None:
        """02 gamma diverges, so `set_assist` refuses; once the counter is brought back to the assist's value the
        assist and the counter change together."""
        self.repo([0x02])
        with self.assertRaisesRegex(sp.SrcPatchError, "pl02_sp_zero holds"):
            sp.set_assist(self.root, 2, "gamma", "pl02_sp_jsmr")
        sp.set_counter(self.root, 2, "gamma", "pl02_sp_sonic")
        self.assertFalse(fd.parse_assist_details(self.root, 2)["gamma"].counter_differs)
        sp.set_assist(self.root, 2, "gamma", "pl02_sp_jsmr")
        for routine in ("assist", "zero"):
            self.assertEqual(routine_sites(self.root, 2, routine)[2][0], "pl02_sp_jsmr", routine)

    def test_level_only_counter_difference(self) -> None:
        self.repo([0x01])
        a = fd.parse_assist_details(self.root, 1)["beta"]
        self.assertEqual((a.level, a.counter_level), (0, 1))
        self.assertTrue(a.counter_differs)
        sp.set_counter(self.root, 1, "beta", None, 0)
        self.assertFalse(fd.parse_assist_details(self.root, 1)["beta"].counter_differs)

    def test_noop_and_refusals(self) -> None:
        self.repo([0x02, 0x08, 0x00])
        p2, p8 = self.src("s_pl02.c"), self.src("s_pl08.c")
        b2, b8 = p2.read_bytes(), p8.read_bytes()
        self.assertEqual(sp.set_counter(self.root, 2, "gamma", "pl02_sp_smr", 1), [])
        self.assertEqual(p2.read_bytes(), b2)
        # 08's counter shares one `pl_sp_type =` between slots 0 and 2
        with self.assertRaisesRegex(sp.SrcPatchError, r"pl08_sp_zero: slots \[0, 2\] share one `pl_sp_type =`"):
            sp.set_counter(self.root, 8, "alpha", "pl08_sp_blast")
        self.assertEqual(p8.read_bytes(), b8)
        with self.assertRaisesRegex(sp.SrcPatchError, "not a pl02_sp_"):
            sp.set_counter(self.root, 2, "gamma", "pl00_sp_hadou")
        with self.assertRaisesRegex(sp.SrcPatchError, "unknown assist slot"):
            sp.set_counter(self.root, 2, "delta", "pl02_sp_smr")
        # a character without the routine
        p = self.src("s_pl00.c")
        p.write_bytes(p.read_bytes().replace(b"pl00_sp_zero", b"pl00_sp_nada"))
        fd.clear_source_caches()
        with self.assertRaisesRegex(sp.SrcPatchError, "no pl00_sp_zero"):
            sp.set_counter(self.root, 0, "alpha", "pl00_sp_hadou")
        self.assertEqual(fd.parse_assist_details(self.root, 0)["alpha"].counter_macro, "")
        self.assertFalse(fd.parse_assist_details(self.root, 0)["alpha"].counter_differs)

    def test_all_59_characters(self) -> None:
        """The reader finds 34 slots on 25 characters whose counter is not the assist (the survey of the source).
        `set_counter` can change every slot of every character, or refuses because the counter shares an
        assignment; it never touches `plXX_sp_assist`."""
        differing, chars, changed, refused = 0, set(), 0, 0
        for cid in CHARS:
            self.repo([cid])
            det0 = fd.parse_assist_details(self.root, cid)
            if not det0:
                continue
            for slot, info in det0.items():
                self.assertTrue(info.counter_macro, f"{cid:02x} {slot} has no counter")
                if info.counter_differs:
                    differing += 1
                    chars.add(cid)
            header = (self.root / "include" / f"pl{cid:02x}_def.h").read_text(encoding="latin-1").splitlines()
            macros = [
                ln.split()[1]
                for ln in header
                if ln.lstrip().startswith("#define") and len(ln.split()) > 1 and ln.split()[1].startswith(f"pl{cid:02x}_sp_")
            ]
            for slot, info in det0.items():
                new = next(m for m in macros if m != info.counter_macro)
                with self.subTest(char=f"{cid:02x}", slot=slot):
                    p = self.src(f"s_pl{cid:02x}.c")
                    before = p.read_bytes()
                    assist = routine_sites(self.root, cid, "assist")
                    try:
                        sp.set_counter(self.root, cid, slot, new)
                    except sp.SrcPatchError as exc:
                        self.assertIn("share one", str(exc))
                        self.assertEqual(p.read_bytes(), before)
                        refused += 1
                        continue
                    changed += 1
                    det = fd.parse_assist_details(self.root, cid)
                    self.assertEqual(det[slot].counter_macro, new)
                    self.assertEqual(routine_sites(self.root, cid, "assist"), assist)
                    for other in det0:
                        if other != slot:
                            self.assertEqual(det[other].counter_macro, det0[other].counter_macro)
                    p.write_bytes(before)
                    fd.clear_source_caches()
        self.assertEqual((differing, len(chars)), (34, 25))
        self.assertGreater(changed, 150)
        self.assertGreater(refused, 0)


class TableWriterTests(TempRepoCase):
    def test_entry_offset(self) -> None:
        self.repo([0x00])
        p = self.src("chrdef.c")
        before = p.read_bytes()
        det0 = fd.parse_assist_details(self.root, 0)
        touched = sp.set_entry_offset(self.root, 0, "beta", -100)
        self.assertEqual(touched, [p])
        det = fd.parse_assist_details(self.root, 0)
        self.assertEqual(det["beta"].offset, -100)
        self.assertEqual((det["alpha"].offset, det["gamma"].offset), (det0["alpha"].offset, det0["gamma"].offset))
        self.assertEqual(len(changed_lines(before, p.read_bytes())), 1)
        # the last character's last slot is the table's last number
        sp.set_entry_offset(self.root, 0x3A, 2, 7)
        self.assertEqual(fd._assist_offsets(self.root)[0x3A * 3 + 2], 7)
        self.assertEqual(len(fd._assist_offsets(self.root)), 59 * 3)

    def test_entry_offset_bounds(self) -> None:
        self.repo()
        p = self.src("chrdef.c")
        before = p.read_bytes()
        for v in (32768, -32769):
            with self.assertRaisesRegex(sp.SrcPatchError, "outside"):
                sp.set_entry_offset(self.root, 0, 0, v)
        self.assertEqual(sp.set_entry_offset(self.root, 0, 0, fd._assist_offsets(self.root)[0]), [])
        self.assertEqual(p.read_bytes(), before)

    def test_assist_type(self) -> None:
        self.repo([0x00])
        p = self.src("sel_light.c")
        before = p.read_bytes()
        _, names = fd._assist_types(self.root)
        sp.set_assist_type(self.root, 0, "alpha", 5)
        det = fd.parse_assist_details(self.root, 0)
        self.assertEqual(det["alpha"].kind, names[5])
        self.assertEqual(len(changed_lines(before, p.read_bytes())), 1)
        with self.assertRaisesRegex(sp.SrcPatchError, "outside"):
            sp.set_assist_type(self.root, 0, "alpha", len(names))
        with self.assertRaisesRegex(sp.SrcPatchError, "outside"):
            sp.set_assist_type(self.root, 0, "alpha", -1)
        # a two-digit value in place of a one-digit one: spacing around it stays
        sp.set_assist_type(self.root, 0, "beta", 12)
        self.assertEqual(fd._assist_types(self.root)[0][1], 12)
        self.assertEqual(len(fd._assist_types(self.root)[0]), 60 * 3)


def timer_chars() -> List[int]:
    return sorted(fd.TIMER_GAUGE_SOURCES)


class TimerWriterTests(TempRepoCase):
    def timer_repo(self, cid: int) -> Path:
        files = {fname for fname, _, _ in fd.TIMER_GAUGE_SOURCES[cid]}
        return self.repo(files=files)

    def test_locations_point_at_the_number(self) -> None:
        """Every timer of the real source names the exact place of its number (except Rogue's range)."""
        patchable = 0
        for cid in timer_chars():
            for macro, td in fd.extract_timer_durations(REPO, cid).items():
                with self.subTest(char=f"{cid:02x}", macro=macro):
                    if td.frames_max:
                        self.assertFalse(td.patchable)
                        continue
                    self.assertTrue(td.patchable)
                    line = (REPO / "src" / td.file).read_text(encoding="latin-1").split("\n")[td.value_line - 1]
                    token = line[td.value_col : td.value_col + td.value_len]
                    self.assertEqual(fd._timer_number(token), td.frames)
                    patchable += 1
        self.assertEqual(patchable, 21)

    def test_change_every_timer_and_restore(self) -> None:
        """Set each timer to a new length (more digits, and fewer), read it back, then set the old length: the file
        is the original again, byte for byte."""
        for cid in timer_chars():
            for macro, td0 in fd.extract_timer_durations(REPO, cid).items():
                if not td0.patchable:
                    continue
                with self.subTest(char=f"{cid:02x}", macro=macro):
                    self.timer_repo(cid)
                    p = self.src(td0.file)
                    original = p.read_bytes()
                    for new in (1234, 7):
                        td = fd.extract_timer_durations(self.root, cid)[macro]
                        before = p.read_bytes()
                        self.assertEqual(sp.set_timer_frames(self.root, td, new), [p])
                        self.assertEqual(td.frames, new)
                        self.assertEqual(len(changed_lines(before, p.read_bytes())), 1)
                        again = fd.extract_timer_durations(self.root, cid)[macro]
                        self.assertEqual(again.frames, new)
                        self.assertEqual((again.value_line, again.value_col), (td.value_line, td.value_col))
                        for other, otd in fd.extract_timer_durations(self.root, cid).items():
                            if (otd.file, otd.value_line) != (td0.file, td0.value_line):
                                self.assertEqual(otd.frames, fd.extract_timer_durations(REPO, cid)[other].frames)
                    td = fd.extract_timer_durations(self.root, cid)[macro]
                    sp.set_timer_frames(self.root, td, td0.frames)
                    self.assertEqual(p.read_bytes(), original)

    def test_noop(self) -> None:
        self.timer_repo(0x12)
        td = fd.extract_timer_durations(self.root, 0x12)["pl12_sp_field"]
        p = self.src(td.file)
        before = p.read_bytes()
        self.assertEqual(sp.set_timer_frames(self.root, td, td.frames), [])
        self.assertEqual(p.read_bytes(), before)

    def test_hex_stays_hex(self) -> None:
        """Silver Samurai's element timer is written `0x480`."""
        self.timer_repo(0x2F)
        td = fd.extract_timer_durations(self.root, 0x2F)["pl2f_sp_elem_k"]
        self.assertEqual(td.frames, 0x480)
        sp.set_timer_frames(self.root, td, 1500)
        line = self.src(td.file).read_text(encoding="latin-1").split("\n")[td.value_line - 1]
        self.assertIn("= 0x5DC ;", line)
        self.assertEqual(fd.extract_timer_durations(self.root, 0x2F)["pl2f_sp_elem_k"].frames, 1500)

    def test_range_timer_is_refused(self) -> None:
        """Rogue's stolen powers last 600-900 frames: there is no one number."""
        self.timer_repo(0x0A)
        td = fd.extract_timer_durations(self.root, 0x0A)["pl0a_sp_drain"]
        self.assertEqual((td.frames, td.frames_max), (600, 900))
        p = self.src(td.file)
        before = p.read_bytes()
        with self.assertRaisesRegex(sp.SrcPatchError, "no single number"):
            sp.set_timer_frames(self.root, td, 500)
        self.assertEqual(p.read_bytes(), before)

    def test_bad_values(self) -> None:
        self.timer_repo(0x12)
        td = fd.extract_timer_durations(self.root, 0x12)["pl12_sp_field"]
        p = self.src(td.file)
        before = p.read_bytes()
        for v in (0, -5, 32768):
            with self.assertRaisesRegex(sp.SrcPatchError, "Sint16"):
                sp.set_timer_frames(self.root, td, v)
        self.assertEqual(p.read_bytes(), before)
        self.assertEqual(td.frames, 600)

    def test_stale_location_is_refused(self) -> None:
        """Moves that share a timer routine share its number: after one is patched, the other object is stale."""
        self.timer_repo(0x14)
        timers = fd.extract_timer_durations(self.root, 0x14)
        a, b = timers["pl14_sp_enou"], timers["pl14_sp_enou_auto"]
        self.assertEqual((a.value_line, a.value_col), (b.value_line, b.value_col))
        sp.set_timer_frames(self.root, a, 300)
        p = self.src(a.file)
        after_first = p.read_bytes()
        with self.assertRaisesRegex(sp.SrcPatchError, "no longer holds 240"):
            sp.set_timer_frames(self.root, b, 360)
        self.assertEqual(p.read_bytes(), after_first)
        # read again and it works
        fresh = fd.extract_timer_durations(self.root, 0x14)["pl14_sp_enou_auto"]
        self.assertEqual(fresh.frames, 300)
        sp.set_timer_frames(self.root, fresh, 360)
        self.assertEqual(fd.extract_timer_durations(self.root, 0x14)["pl14_sp_enou"].frames, 360)

    def test_source_moved_under_us(self) -> None:
        self.timer_repo(0x12)
        td = fd.extract_timer_durations(self.root, 0x12)["pl12_sp_field"]
        p = self.src(td.file)
        p.write_bytes(b"\n" + p.read_bytes())  # everything is one line lower now
        with self.assertRaisesRegex(sp.SrcPatchError, "read the timers again"):
            sp.set_timer_frames(self.root, td, 700)

    def test_crlf(self) -> None:
        self.timer_repo(0x12)
        td = fd.extract_timer_durations(self.root, 0x12)["pl12_sp_field"]
        p = self.src(td.file)
        p.write_bytes(p.read_bytes().replace(b"\n", b"\r\n"))
        before = p.read_bytes()
        td = fd.extract_timer_durations(self.root, 0x12)["pl12_sp_field"]
        sp.set_timer_frames(self.root, td, 450)
        after = p.read_bytes()
        self.assertEqual(after.count(b"\r\n"), before.count(b"\r\n"))
        self.assertEqual(after.count(b"\n"), after.count(b"\r\n"))
        self.assertEqual(fd.extract_timer_durations(self.root, 0x12)["pl12_sp_field"].frames, 450)


class OverridesTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory(prefix="overrides_")
        self.addCleanup(self._tmp.cleanup)
        self.dir = Path(self._tmp.name)
        self._old_dir = mc.OVERRIDE_DIR
        mc.OVERRIDE_DIR = self.dir  # never the real move_overrides/
        self.addCleanup(setattr, mc, "OVERRIDE_DIR", self._old_dir)

    def real_files(self) -> List[Path]:
        return sorted(self._old_dir.glob("char_*.json"))

    def test_there_are_56_files(self) -> None:
        self.assertEqual(len(self.real_files()), 56)

    def test_load_and_save_unchanged_is_byte_identical_for_all_56(self) -> None:
        for src in self.real_files():
            cid = int(src.stem.split("_")[1], 16)
            with self.subTest(char=f"{cid:02x}"):
                dst = self.dir / src.name
                dst.write_bytes(src.read_bytes())
                before = dst.read_bytes()
                mtime = dst.stat().st_mtime_ns
                data = mc.load_overrides(cid)
                self.assertTrue(data)
                self.assertEqual(mc.save_overrides(cid, data), [])
                self.assertEqual(dst.read_bytes(), before)
                self.assertEqual(dst.stat().st_mtime_ns, mtime)
                self.assertEqual(sorted(p.name for p in self.dir.iterdir()), sorted(p.name for p in self.dir.glob("char_*.json")))

    def test_the_dump_layout_is_the_files_layout(self) -> None:
        """What `save_overrides` writes after a real change has the layout of the files: 55 of the 56 are byte for byte
        what `dump_overrides` makes of their content; only the hand-formatted char_00.json is not."""
        odd = []
        for src in self.real_files():
            raw = src.read_bytes()
            if mc.dump_overrides(json.loads(raw.decode("utf-8"))).encode("utf-8") != raw:
                odd.append(src.name)
        self.assertEqual(odd, ["char_00.json"])

    def test_changed_data_is_written_and_read_back(self) -> None:
        src = self._old_dir / "char_05.json"
        (self.dir / src.name).write_bytes(src.read_bytes())
        data = mc.load_overrides(5)
        data["traits"] = list(data.get("traits", [])) + ["A new line, with an accent: é, and a quote \"."]
        touched = mc.save_overrides(5, data)
        self.assertEqual(touched, [self.dir / "char_05.json"])
        self.assertEqual(mc.load_overrides(5), data)
        raw = (self.dir / "char_05.json").read_bytes()
        self.assertTrue(raw.endswith(b"}\n"))
        self.assertNotIn(b"\r", raw)
        self.assertIn("é".encode("utf-8"), raw)  # not \u-escaped
        self.assertEqual(raw.decode("utf-8"), mc.dump_overrides(data))
        self.assertEqual([p.name for p in self.dir.iterdir()], ["char_05.json"])  # no temp file left

    def test_new_file_and_empty_data(self) -> None:
        self.assertEqual(mc.save_overrides(0x20, {}), [])
        self.assertFalse((self.dir / "char_20.json").exists())
        self.assertEqual(mc.save_overrides(0x20, {"moves": {"sp_x": {"name": "X"}}}), [self.dir / "char_20.json"])
        self.assertEqual(mc.load_overrides(0x20), {"moves": {"sp_x": {"name": "X"}}})
        # emptying an existing file writes `{}`
        self.assertEqual(mc.save_overrides(0x20, {}), [self.dir / "char_20.json"])
        self.assertEqual(mc.load_overrides(0x20), {})

    def test_broken_file_is_replaced(self) -> None:
        (self.dir / "char_21.json").write_text("{ not json", encoding="utf-8")
        self.assertEqual(mc.save_overrides(0x21, {"full_page": True}), [self.dir / "char_21.json"])
        self.assertEqual(mc.load_overrides(0x21), {"full_page": True})

    def test_bad_data_touches_nothing(self) -> None:
        (self.dir / "char_22.json").write_text('{"full_page": true}\n', encoding="utf-8")
        before = (self.dir / "char_22.json").read_bytes()
        with self.assertRaises(TypeError):
            mc.save_overrides(0x22, [1, 2])  # type: ignore[arg-type]
        with self.assertRaises(TypeError):
            mc.save_overrides(0x22, {"x": {1, 2}})
        self.assertEqual((self.dir / "char_22.json").read_bytes(), before)
        self.assertEqual([p.name for p in self.dir.iterdir()], ["char_22.json"])


class MissingFileTests(unittest.TestCase):
    def test_no_fallback_to_another_tree(self) -> None:
        """A writer given a repo without the file refuses (it never falls back to this checkout's `src/`)."""
        with tempfile.TemporaryDirectory() as d:
            with self.assertRaises(sp.SrcPatchError):
                sp.set_assist(Path(d), 0, "alpha", "pl00_sp_hadou", 1)


if __name__ == "__main__":
    unittest.main()
