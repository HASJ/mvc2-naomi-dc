"""Tests of `editor_data`: the movelist pipeline's rows, built from the editor's in-memory character data.

Run from tools/:  python -m unittest move_editor.test_editor_data
"""

from __future__ import annotations

import sys
import tempfile
import threading
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import gen_movelists as gm  # noqa: E402
from move_editor import c_data, editor_data as ed, frame_data as fd, move_catalog as mc  # noqa: E402

REPO = Path(__file__).resolve().parent.parent.parent
PLAYABLE = [c for c in range(0x3B) if c not in (0x18, 0x19, 0x1A)]  # the 3 Abyss forms are boss-only

_cache: dict = {}


def load(cid: int):
    """(CharSourceData, catalog, moves) of a character, loaded once per run."""
    if cid not in _cache:
        cd = c_data.load_character(REPO, cid)
        cat = mc.build_catalog(REPO, cid)
        _cache[cid] = (cd, cat, ed.build_editor_moves(REPO, cid, cd, cat))
    return _cache[cid]


def signature(row: gm.Row):
    return (row.values(), list(row.props), row.non_attack, row.src)


class AdapterTests(unittest.TestCase):
    def test_adapter_equals_binary_timing(self) -> None:
        """The in-memory view times every animation the way the PLXX_DAT.BIN reader does."""
        for cid in (0x00, 0x05, 0x12, 0x39):
            with self.subTest(char=f"{cid:02x}"):
                binary = fd.load_char_binary(REPO, cid)
                self.assertEqual(binary.source, "binary", "PLXX_DAT.BIN missing: the comparison would be source vs source")
                view = ed.pl_data_from_char(load(cid)[0])
                self.assertEqual(view.source, "source")
                common = sorted(set(binary.anims) & set(view.anims))
                self.assertGreater(len(common), 50)
                for g, a in common:
                    want = fd.compute_sequence_timing(binary.frames(g, a), binary.frame_boxes, fd.HOLD_DUR, count_atk_flag=False)
                    got = fd.compute_sequence_timing(view.frames(g, a), view.frame_boxes, fd.HOLD_DUR, count_atk_flag=False)
                    self.assertEqual(got, want, f"{cid:02x} state {g}:{a}")

    def test_adapter_shares_edited_boxes(self) -> None:
        cd = c_data.load_character(REPO, 0x00)
        view = ed.pl_data_from_char(cd)
        self.assertIs(view.frame_boxes, cd.frame_boxes)
        self.assertIs(view.hit_data, cd.hit_data)


class MoveListTests(unittest.TestCase):
    def test_ryu_has_every_category_it_can(self) -> None:
        moves = load(0x00)[2]
        cats = [m.category for m in moves]
        for c in ("Normals", "Command Normals", "Throws", "Specials", "Hypers", "Assists"):
            self.assertIn(c, cats)
        self.assertEqual(cats, sorted(cats, key=ed.CATEGORIES.index), "grouped by category, in order")
        self.assertEqual(sum(1 for m in moves if m.category == "Assists"), 3)

    def test_every_category_is_covered(self) -> None:
        """Ryu has no target combos or follow-ups; Hayato (12) has the combos and Strider (05) the follow-ups."""
        seen = set()
        for cid in (0x00, 0x05, 0x12):
            seen |= {m.category for m in load(cid)[2]}
        self.assertEqual(seen, set(ed.CATEGORIES))

    def test_strider_wall_cling_followups(self) -> None:
        moves = load(0x05)[2]
        fu = [m for m in moves if m.category == "Follow-ups"]
        self.assertEqual(len(fu), 7)
        parent = {m.catalog_key for m in fu}
        self.assertEqual(len(parent), 1)
        self.assertIsNotNone(next((m for m in moves if m.catalog_key in parent and m.category == "Specials"), None))
        self.assertTrue(all(m.states for m in fu))
        self.assertTrue(all(m.row is not None and m.row.child for m in fu))
        # follow-ups sit between the specials and the hypers
        cats = [m.category for m in moves]
        self.assertLess(cats.index("Specials"), cats.index("Follow-ups"))
        self.assertLess(cats.index("Follow-ups"), cats.index("Hypers"))

    def test_a_command_no_routine_reads_has_no_move(self) -> None:
        """Bone Wolverine's `sp_fatal` and `sp_charge` commands are read by no check routine, so they have no page row and
        no editor move; the catalog keeps them, and the editor lists them under "Other"."""
        _cd, cat, moves = load(0x39)
        dead = {"sp_fatal", "sp_charge"}
        self.assertFalse(dead & {m.catalog_key for m in moves})
        self.assertTrue(dead <= {m.key for m in cat.moves})
        self.assertFalse(any(m.unused for m in moves))

    def test_a_skipped_move_is_unused(self) -> None:
        """Sakura's Air Shououken is marked "skip" by the overrides: its rows are unused and no other row is."""
        moves = load(0x22)[2]
        unused = {m.catalog_key for m in moves if m.unused}
        self.assertEqual(unused, {"sp_jshouou", "sp_jshouou@dark"})
        live = [m for m in moves if m.category in ("Specials", "Hypers") and m.catalog_key not in unused]
        self.assertTrue(live and not any(m.unused for m in live))

    def test_specials_carry_catalog_links(self) -> None:
        cd, cat, moves = load(0x00)
        for m in moves:
            if m.category in ("Specials", "Hypers"):
                self.assertIsNotNone(cat.move_by_key(m.catalog_key), m.label)
                self.assertTrue(m.vkey)
                self.assertTrue(m.states, m.label)
            elif m.category == "Normals":
                self.assertEqual(m.catalog_key, "")
        hado = next(m for m in moves if m.category == "Specials" and m.catalog_key == "sp_hadou" or m.label.startswith("Hadouken"))
        self.assertIn(hado.primary_state, hado.states)

    def test_assists_link_to_moves_and_thc(self) -> None:
        cd, cat, moves = load(0x00)
        assists = [m for m in moves if m.category == "Assists"]
        self.assertEqual([m.assist.slot for m in assists], ["alpha", "beta", "gamma"])
        for m in assists:
            self.assertIsNotNone(cat.move_by_key(m.catalog_key), m.label)
            self.assertTrue(m.states and m.vkey)
            self.assertTrue(m.assist.thc, "every assist has a THC hyper")
            for t in m.assist.thc:
                tm = cat.move_by_key(t.catalog_key)
                self.assertIsNotNone(tm, t.macro)
                self.assertEqual(tm.kind, "Hyper")
                self.assertTrue(t.states and t.vkey)
            with self.assertRaises(ValueError):
                ed.live_row(ed.pl_data_from_char(cd), m, ed.ref_damage(REPO), ed.bounce_rules(REPO))


class LiveRowTests(unittest.TestCase):
    def test_live_row_matches_page_row_for_all_playable(self) -> None:
        """For unchanged data a live row equals the page row: values, properties and the no-hitbox flag."""
        ref, rules = ed.ref_damage(REPO), ed.bounce_rules(REPO)
        total = 0
        for cid in PLAYABLE:
            cd, cat, moves = load(cid)
            pl = ed.pl_data_from_char(cd)
            for m in moves:
                if m.row is None:
                    continue
                total += 1
                self.assertEqual(signature(ed.live_row(pl, m, ref, rules)), signature(m.row), f"{cid:02x} {m.move_id}")
        self.assertGreater(total, 1500)

    def test_live_row_follows_edits(self) -> None:
        cd = c_data.load_character(REPO, 0x00)
        cat = mc.build_catalog(REPO, 0x00)
        moves = ed.build_editor_moves(REPO, 0x00, cd, cat)
        m = next(x for x in moves if x.move_id == "norm_5lp")
        ref, rules = ed.ref_damage(REPO), ed.bounce_rules(REPO)
        before = ed.live_row(ed.pl_data_from_char(cd), m, ref, rules)
        self.assertEqual((before.st, before.act, before.rec), ("4", "3", "8"))
        g, a, _ = m.states[0]
        seq = cd.sequences[cd.group_tables[cd.char_tbl[g]][a]]
        frames = seq.frames()
        frames[0].ctr += 2
        after = ed.live_row(ed.pl_data_from_char(cd), m, ref, rules)
        self.assertEqual(after.st, "6")
        self.assertEqual((after.act, after.rec), (before.act, before.rec))
        # the hit row is edited in place too: more hitstun-affecting data changes the advantage
        hit = cd.hit_data[m.atck_no]
        old_gt = hit.guard_time
        hit.guard_time = old_gt + 3
        again = ed.live_row(ed.pl_data_from_char(cd), m, ref, rules)
        self.assertNotEqual(again.blk, after.blk)
        # and the page row did not move: a live row is a new object
        self.assertEqual(m.row.st, "4")


class BinaryPageTests(unittest.TestCase):
    def test_live_row_matches_the_binary_page_for_every_row(self) -> None:
        """The page the pipeline ships is built from PLXX_DAT.BIN; a live row from the source view equals it.
        (Groups 27 and 28, the effect objects' animations, are part of that reader: a shot's move needs them.)"""
        ref, rules = ed.ref_damage(REPO), ed.bounce_rules(REPO)
        differ = []
        total = 0
        for cid in PLAYABLE:
            cd, cat, moves = load(cid)
            pl = ed.pl_data_from_char(cd)
            page = gm.build_page(REPO, cid, None, ref, rules, cat=cat)
            binary = {r.move_id: r for r in page.rows}
            for m in moves:
                if m.row is None:
                    continue
                total += 1
                self.assertIn(m.move_id, binary, f"{cid:02x} {m.move_id}")
                if signature(ed.live_row(pl, m, ref, rules)) != signature(binary[m.move_id]):
                    differ.append((cid, m.move_id))
        self.assertGreater(total, 1700)
        self.assertEqual(differ, [])

    def test_binary_reader_reads_groups_27_and_28_but_not_padding(self) -> None:
        """char_tbl slots after group 27 that repeat another group's table (12, 13, 24, 26, 33) are padding."""

        def anims(cid: int):
            return fd.load_char_binary(REPO, cid).anims

        a07 = anims(0x07)
        self.assertTrue(any(g == 27 for g, _ in a07))  # Berserker Barrage's shot
        self.assertFalse(any(g >= 28 for g, _ in a07))  # entry 28 is the closing 0
        self.assertTrue(any(g == 28 for g, _ in anims(0x0A)))  # a real group 28 (pls0a_02.c)
        for cid in (0x12, 0x13, 0x24, 0x26):
            self.assertFalse(any(g >= 28 for g, _ in anims(cid)), f"{cid:02x}")
        self.assertFalse(any(g == 27 for g, _ in anims(0x33)))  # its group 27 is stand_tbl again


def _page_rows(text: str) -> dict:
    """{move name + input: the MOVE line's fields} of an .ml text."""
    out = {}
    for line in text.splitlines():
        f = line.split("\t")
        if f[0] == "MOVE":
            out[(f[1], f[2], f[3])] = f
    return out


class TempMlTests(unittest.TestCase):
    def test_unchanged_data_equals_disk_for_all_playable(self) -> None:
        """For data that did not change the page is byte for byte the generated one (measured values included)."""
        for cid in PLAYABLE:
            want = (REPO / "ports" / "port" / "dist" / "movelists" / f"char_{cid:02x}.ml").read_bytes()
            cd, cat, _ = load(cid)
            self.assertEqual(ed.render_temp_ml(REPO, cid, cd, cat).encode("utf-8"), want, f"{cid:02x}")

    def test_edited_row_loses_its_measurement_and_others_keep_it(self) -> None:
        cd = c_data.load_character(REPO, 0x00)
        cat = mc.build_catalog(REPO, 0x00)
        moves = ed.build_editor_moves(REPO, 0x00, cd, cat)
        before = _page_rows(ed.render_temp_ml(REPO, 0x00, cd, cat))
        m = next(x for x in moves if x.move_id == "norm_5lp")
        g, a, _ = m.states[0]
        cd.sequences[cd.group_tables[cd.char_tbl[g]][a]].frames()[0].ctr += 2
        after = _page_rows(ed.render_temp_ml(REPO, 0x00, cd, cat))
        self.assertEqual(before.keys(), after.keys())
        key = next(k for k in before if k[2] == "5LP")
        self.assertEqual(before[key][9], "M")
        self.assertEqual(after[key][9], "C")
        self.assertEqual((before[key][4], after[key][4]), ("4", "6"))  # st
        unchanged = [k for k in before if k != key and before[k] == after[k]]
        self.assertGreater(len(unchanged), len(before) * 0.8)
        self.assertTrue(any(after[k][9] == "M" for k in unchanged))

    def test_overrides_none_is_the_file_for_all_playable(self) -> None:
        """`overrides=None` reads `move_overrides/char_XX.json`: the page equals the generated one, and an explicit copy
        of the file gives the same page from the catalog up."""
        for cid in PLAYABLE:
            with self.subTest(char=f"{cid:02x}"):
                want = (REPO / "ports" / "port" / "dist" / "movelists" / f"char_{cid:02x}.ml").read_text(encoding="utf-8")
                cd = c_data.load_character(REPO, cid)
                self.assertEqual(ed.render_temp_ml(REPO, cid, cd, None, overrides=None), want)
                self.assertEqual(ed.render_temp_ml(REPO, cid, cd, None, overrides=mc.load_overrides(cid)), want)

    def test_overrides_argument_renames_a_move_without_touching_the_file(self) -> None:
        """The new name reaches the page (with a catalog built here or one built with the same overrides, and through
        `write_temp_ml`); the file on disk, `load_overrides` and the dict that was passed stay as they were."""
        import copy

        path = mc.override_path(0x00)
        disk = path.read_bytes()
        saved = mc.load_overrides(0x00)
        over = copy.deepcopy(saved)
        over.setdefault("moves", {}).setdefault("sp_hadou", {})["name"] = "Zzz Renamed Hadou"
        passed = copy.deepcopy(over)
        cd = c_data.load_character(REPO, 0x00)
        plain = ed.render_temp_ml(REPO, 0x00, cd)
        self.assertNotIn("Zzz Renamed Hadou", plain)
        self.assertIn("Zzz Renamed Hadou", ed.render_temp_ml(REPO, 0x00, cd, overrides=over))
        cat = mc.build_catalog(REPO, 0x00, overrides=over)
        self.assertEqual(cat.move_by_key("sp_hadou").name, "Zzz Renamed Hadou")
        self.assertIn("Zzz Renamed Hadou", ed.render_temp_ml(REPO, 0x00, cd, cat, overrides=over))
        moves = ed.build_editor_moves(REPO, 0x00, cd, cat, overrides=over)
        self.assertTrue(any("Zzz Renamed Hadou" in m.label for m in moves))
        with tempfile.TemporaryDirectory() as tmp:
            backup = ed.write_temp_ml(REPO, 0x00, cd, dist_dir=Path(tmp), overrides=over)
            self.assertIn("Zzz Renamed Hadou", (Path(tmp) / "char_00.ml").read_text(encoding="utf-8"))
            ed.restore_ml(backup)
        self.assertEqual(over, passed)
        self.assertEqual(path.read_bytes(), disk)
        self.assertEqual(mc.load_overrides(0x00), saved)
        self.assertEqual(ed.render_temp_ml(REPO, 0x00, cd), plain)  # a later call without it reads the file again

    def test_write_and_restore_a_page_that_exists(self) -> None:
        cd, cat, _ = load(0x00)
        with tempfile.TemporaryDirectory() as tmp:
            dist = Path(tmp)
            page = dist / "char_00.ml"
            page.write_bytes(b"MVC2ML 1\r\nold page\r\n")
            backup = ed.write_temp_ml(REPO, 0x00, cd, cat, dist_dir=dist)
            self.assertEqual(backup.path, page)
            self.assertEqual(page.read_bytes(), ed.render_temp_ml(REPO, 0x00, cd, cat).encode("utf-8"))
            self.assertNotEqual(page.read_bytes(), backup.data)
            ed.restore_ml(backup)
            self.assertEqual(page.read_bytes(), b"MVC2ML 1\r\nold page\r\n")

    def test_write_and_restore_a_page_that_is_missing(self) -> None:
        cd, cat, _ = load(0x00)
        with tempfile.TemporaryDirectory() as tmp:
            dist = Path(tmp) / "movelists"  # the folder is created too
            backup = ed.write_temp_ml(REPO, 0x00, cd, cat, dist_dir=dist)
            self.assertIsNone(backup.data)
            self.assertTrue((dist / "char_00.ml").exists())
            ed.restore_ml(backup)
            self.assertFalse((dist / "char_00.ml").exists())

    def test_default_folder_is_the_installed_game(self) -> None:
        self.assertEqual(ed.dist_movelist_dir(REPO), (REPO / "ports" / "build-dist" / "movelists").resolve())


_GEN_STUB = "print('stub gen')\n"
_MEASURE_STUB = """\
import sys
from pathlib import Path
root = Path(sys.argv[sys.argv.index('--repo-root') + 1])
chars = sys.argv[sys.argv.index('--chars') + 1]
print('batch 0: ' + chars + ' ...', flush=True)
out = root / 'ports' / 'port' / 'dist' / 'movelists'
out.mkdir(parents=True, exist_ok=True)
(out / ('char_' + chars + '.ml')).write_text('MVC2ML 1\\nfresh ' + chars + '\\n', encoding='utf-8', newline='\\n')
(root / 'tools' / 'movelist_measured' / 'char_00.txt').write_text('MVC2MRES 1\\n', encoding='utf-8', newline='\\n')
print('measured 3 rows for 1 characters; movelist_measured now holds 3')
%s
sys.exit(%d)
"""


def _fake_repo(tmp: str, extra: str = "", code: int = 0) -> Path:
    root = Path(tmp)
    (root / "stubs").mkdir()
    (root / "stubs" / "gen_movelists.py").write_text(_GEN_STUB, encoding="utf-8")
    (root / "stubs" / "measure_movelists.py").write_text(_MEASURE_STUB % (extra, code), encoding="utf-8")
    (root / "tools" / "movelist_measured").mkdir(parents=True)
    (root / "tools" / "movelist_measured" / "char_00.txt").write_text("MVC2MRES 1\n", encoding="utf-8")
    return root


def _stub_argv(root: Path, name: str) -> list:
    """Stands in for editor_data._tool_argv: the stub script of `name` instead of tools/c/build/<name>.exe."""
    return [sys.executable, "-u", str(Path(root) / "stubs" / f"{name}.py")]


class MeasureAndSyncTests(unittest.TestCase):
    """The game is not started: stub scripts in a temp folder stand in for the C programs."""

    def setUp(self) -> None:
        self._tool_argv = ed._tool_argv
        ed._tool_argv = _stub_argv
        self.addCleanup(setattr, ed, "_tool_argv", self._tool_argv)

    def test_streams_lines_copies_the_page_and_drops_the_cache(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = _fake_repo(tmp)
            self.assertEqual(ed.load_measured(root), {})
            self.assertIn(root.resolve() / gm.MEASURED_NAME, ed._measured_cache)
            lines: list = []
            threads: set = set()
            result: list = []

            def work() -> None:  # a worker thread, as the editor calls it
                def on_line(s: str) -> None:
                    threads.add(threading.current_thread().name)
                    lines.append(s)

                result.append(ed.measure_and_sync(root, 0x00, on_line))

            t = threading.Thread(target=work, name="worker")
            t.start()
            t.join(60)
            ok, msg = result[0]
            self.assertTrue(ok, msg)
            self.assertIn("stub gen", lines)
            self.assertIn("batch 0: 00 ...", lines)
            self.assertLess(lines.index("stub gen"), lines.index("batch 0: 00 ..."))
            self.assertEqual(threads, {"worker"})
            self.assertIn("measured 3 rows", msg)
            self.assertEqual((root / "ports" / "build-dist" / "movelists" / "char_00.ml").read_text(encoding="utf-8"), "MVC2ML 1\nfresh 00\n")
            self.assertNotIn(root.resolve() / gm.MEASURED_NAME, ed._measured_cache)

    def test_problem_lines_make_it_not_ok_but_the_page_is_still_copied(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = _fake_repo(tmp, extra="print('PROBLEM character 00: no results')", code=1)
            ok, msg = ed.measure_and_sync(root, 0x00)
            self.assertFalse(ok)
            self.assertIn("character 00: no results", msg)
            self.assertTrue((root / "ports" / "build-dist" / "movelists" / "char_00.ml").exists())

    def test_a_failed_script_copies_nothing(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = _fake_repo(tmp, extra="print('FAIL no exe')", code=2)
            ok, msg = ed.measure_and_sync(root, 0x00)
            self.assertFalse(ok)
            self.assertIn("exit code 2", msg)
            self.assertIn("FAIL no exe", msg)
            self.assertFalse((root / "ports" / "build-dist").exists())

    def test_a_missing_program_is_reported(self) -> None:
        ed._tool_argv = self._tool_argv  # the real lookup, on a folder with no tools/c/build
        with tempfile.TemporaryDirectory() as tmp:
            ok, msg = ed.measure_and_sync(Path(tmp), 0x00)
            self.assertFalse(ok)
            self.assertIn("gen_movelists.exe is missing", msg)
            self.assertIn("cmake --build tools/c/build", msg)


class MeasuredTests(unittest.TestCase):
    def test_ryu_5lp_joins_measured(self) -> None:
        m = next(x for x in load(0x00)[2] if x.input == "5LP")
        res = ed.load_measured(REPO)[(0x00, m.move_id)]
        self.assertEqual((res.st, res.act, res.rec, res.hit, res.blk), ("4", "3", "8", "+4", "+3"))

    def test_measured_cache_is_reused(self) -> None:
        self.assertIs(ed.load_measured(REPO), ed.load_measured(REPO))
        self.assertIs(ed.ref_damage(REPO), ed.ref_damage(REPO))

    def test_measured_covers_the_pages_rows(self) -> None:
        """Most rows of a character the pipeline measured join to a result."""
        table = ed.load_measured(REPO)
        rows = [m for m in load(0x00)[2] if m.row is not None and m.row.setup != "skip"]
        joined = sum(1 for m in rows if (0x00, m.move_id) in table)
        self.assertGreater(joined, len(rows) * 0.8)


class MeasuredPageValuesTests(unittest.TestCase):
    """`measured_page_values` is the one place that turns a measured result into the numbers the page prints."""

    @staticmethod
    def res(**kw) -> gm.Measured:
        base = dict(char_id=0, move_id="x", status="OK", st="4", act="3", act_hits="", rec="8", hit="+4", blk="+3", note="")
        base.update(kw)
        return gm.Measured(**base)

    COMPUTED = {"st": "5", "act": "2", "rec": "9", "hit": "+1", "blk": "-1"}

    def test_plain_row(self) -> None:
        out = ed.measured_page_values(self.res(), self.COMPUTED)
        self.assertEqual(out, {"st": "4", "act": "3", "rec": "8", "hit": "+4", "blk": "+3"})

    def test_gapped_multi_hit_shows_hits(self) -> None:
        self.assertEqual(ed.measured_page_values(self.res(act="27", act_hits="9"), self.COMPUTED)["act"], "27(9)")
        # all hits on the first frame, or no hit count: plain
        self.assertEqual(ed.measured_page_values(self.res(act="3", act_hits="3"), self.COMPUTED)["act"], "3")
        self.assertEqual(ed.measured_page_values(self.res(act="3", act_hits="-"), self.COMPUTED)["act"], "3")

    def test_unobserved_fields_keep_the_computed_value(self) -> None:
        out = ed.measured_page_values(self.res(note="keep_st,keep_act,keep_rec,chain"), self.COMPUTED)
        self.assertEqual((out["st"], out["act"], out["rec"]), ("5", "2", "9"))
        self.assertEqual((out["hit"], out["blk"]), ("+4", "+3"))
        out = ed.measured_page_values(self.res(hit="", blk="-", note="whiffed,unblocked"), self.COMPUTED)
        self.assertEqual((out["hit"], out["blk"]), ("+1", "-1"))
        # nothing computed either: a dash
        self.assertEqual(ed.measured_page_values(self.res(hit="", note="keep_st"), {})["hit"], "-")
        self.assertEqual(ed.measured_page_values(self.res(note="keep_st"), {})["st"], "-")

    def test_empty_values_are_dashes_and_long_ones_are_cut(self) -> None:
        out = ed.measured_page_values(self.res(rec="", act="123456", act_hits="999"), self.COMPUTED)
        self.assertEqual(out["rec"], "-")
        self.assertEqual(out["act"], "123456(")  # 7 = MAX_FIELD
        self.assertLessEqual(max(len(v) for v in out.values()), gm.MAX_FIELD)

    def test_equals_what_merge_measured_puts_on_the_page(self) -> None:
        """Every OK result of the real `tools/movelist_measured/` of the 56 playable characters: the row that
        `merge_measured` fills holds exactly the helper's values (computed before the merge)."""
        ref = ed.ref_damage(REPO)
        rules = c_data.parse_bounce_rules(REPO)
        pages = [gm.build_page(REPO, cid, None, ref, rules) for cid in PLAYABLE]
        results = [r for r in gm.parse_measured(REPO / gm.MEASURED_NAME) if r.status == "OK"]
        by_page = {pg.char_id: pg for pg in pages}
        expected = {}
        for r in results:
            row = next((x for x in by_page[r.char_id].rows if x.move_id == r.move_id), None) if r.char_id in by_page else None
            if row is None:
                continue
            computed = dict(row.computed) if row.computed else row.values()
            expected[(r.char_id, r.move_id)] = (row, ed.measured_page_values(r, computed))
        self.assertGreater(len(expected), 1000)
        gm.merge_measured(pages, results)
        for (cid, mid), (row, want) in expected.items():
            self.assertEqual(row.src, "M", f"{cid:02x} {mid}")
            self.assertEqual(row.values(), want, f"{cid:02x} {mid}")


if __name__ == "__main__":
    unittest.main()
