"""Tests of the forms in the movelist page, the editor's move list and the shared generated files (Sakura's two forms).

Run from tools/:  python -m unittest move_editor.test_form_pages
"""

from __future__ import annotations

import json
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import gen_movelists as gm  # noqa: E402
from move_editor import editor_data as ed  # noqa: E402
from move_editor import test_editor_data as ted  # noqa: E402

REPO = ted.REPO
SAKURA = 0x22
_cache: dict = {}


def sakura_page() -> gm.CharPage:
    if "page" not in _cache:
        cd, cat, _ = ted.load(SAKURA)
        _cache["page"] = gm.build_page(
            REPO, SAKURA, None, ed.ref_damage(REPO), ed.bounce_rules(REPO), data=ed.pl_data_from_char(cd), cat=cat
        )
    return _cache["page"]


class SakuraPageTests(unittest.TestCase):
    def rows(self) -> dict:
        return {r.move_id: r for r in sakura_page().rows}

    def test_move_ids_and_forms(self) -> None:
        rows = self.rows()
        for mid in ("sp_hadou:LP", "sp_hadou@dark:LP", "sp_shouou@dark:HP", "sp_midare@dark:*", "sp_dshinkuu:*", "sp_shungoku:*"):
            self.assertIn(mid, rows)
        self.assertEqual(len(rows), len(sakura_page().rows))  # no id twice
        self.assertEqual(rows["sp_hadou:LP"].form, "normal")
        self.assertEqual(rows["sp_hadou@dark:LP"].form, "dark")
        self.assertEqual(rows["sp_dshinkuu:*"].form, "dark")
        self.assertIsNone(rows["sp_shunpu:LK"].form)
        self.assertIsNone(rows["norm_5lp"].form)

    def test_dark_rows_are_named_and_set_up_for_the_form(self) -> None:
        rows = self.rows()
        self.assertEqual(rows["sp_hadou:LP"].name, "Hadouken (LP)")
        self.assertEqual(rows["sp_hadou@dark:LP"].name, "Dark Hadouken (LP)")
        self.assertEqual(rows["sp_midare@dark:*"].name, "Dark Midare Zakura")
        self.assertNotIn("Dark Dark", rows["sp_dshinkuu:*"].name)  # no normal-form move of that name to tell it from
        for mid, row in rows.items():
            dark = row.form == "dark" and row.setup != "skip"
            self.assertEqual(row.setup.endswith(",form:dark"), dark, mid)
            self.assertFalse(row.setup.startswith("form:"), mid)
        self.assertIn("gauge:3", rows["sp_dshinkuu:*"].setup)
        self.assertTrue(rows["sp_dshinkuu:*"].setup.endswith(",form:dark"))

    def test_inputs_are_per_form(self) -> None:
        rows = self.rows()
        self.assertEqual(rows["sp_shouou:LP"].input, "236+LP")
        self.assertEqual(rows["sp_shouou@dark:LP"].input, "623+LP")
        self.assertEqual(rows["sp_midare:*"].input, "236+PP")
        self.assertEqual(rows["sp_midare@dark:*"].input, "236+KK")

    def test_order_shared_then_normal_then_dark(self) -> None:
        rank = {None: 0, "normal": 1, "dark": 2}
        for sec in ("SPEC", "HYPER"):
            got = [rank[r.form] for r in sakura_page().rows if r.sec == sec]
            self.assertEqual(got, sorted(got), sec)
        self.assertIn(0, [rank[r.form] for r in sakura_page().rows if r.sec == "HYPER"])

    def test_no_row_listed_twice(self) -> None:
        names = [(r.sec, r.name) for r in sakura_page().rows]
        self.assertEqual(len(names), len(set(names)))

    def test_air_moves_are_measured_in_the_air_and_the_computer_only_one_is_not(self) -> None:
        rows = self.rows()
        self.assertEqual(rows["sp_jhadou:LP"].input, "air 214+LP")
        self.assertIn("air:12", rows["sp_jhadou:LP"].setup)
        self.assertIn("air:12", rows["sp_jhadou@dark:LP"].setup)
        self.assertEqual(rows["sp_jshouou:LP"].setup, "skip")  # only the computer starts it
        self.assertEqual(rows["sp_jshouou@dark:HP"].setup, "skip")

    def test_ashura_needs_both_buttons_of_a_pair(self) -> None:
        rows = self.rows()
        self.assertEqual(rows["sp_ashura_f:LP"].name, "Ashura Senkuu F (PP)")
        self.assertEqual(rows["sp_ashura_f:LP"].input, "623+PP")
        self.assertEqual(rows["sp_ashura_f:LP"].measure_input, "623+PP")
        self.assertEqual(rows["sp_ashura_f:LK"].measure_input, "623+KK")
        self.assertNotIn("sp_ashura_f:HP", rows)  # a single button is the Shououken

    def test_no_name_is_longer_than_the_overlay_shows_but_the_dark_air_shououken(self) -> None:
        long = sorted(r.name for r in sakura_page().rows if len(r.name) > 22)
        self.assertEqual(long, ["Dark Air Shououken (HP)", "Dark Air Shououken (LP)"])

    def test_assist_move_is_the_normal_forms(self) -> None:
        cat = ted.load(SAKURA)[1]
        move = next(m for m in cat.moves if m.key == "sp_hadou")
        sp = sorted(move.sp_types)[0]
        self.assertEqual(cat.move_for_sp(sp).key, "sp_hadou")
        self.assertIsNone(cat.move_for_sp(None))


class EditorMoveFormTests(unittest.TestCase):
    def test_editor_moves_carry_the_form(self) -> None:
        moves = {m.move_id: m for m in ted.load(SAKURA)[2] if m.move_id}
        self.assertEqual((moves["sp_hadou:LP"].form, moves["sp_hadou:LP"].form_index), ("normal", 0))
        self.assertEqual((moves["sp_hadou@dark:LP"].form, moves["sp_hadou@dark:LP"].form_index), ("dark", 1))
        self.assertEqual(moves["sp_hadou@dark:LP"].catalog_key, "sp_hadou@dark")
        self.assertEqual((moves["sp_shunpu:LK"].form, moves["sp_shunpu:LK"].form_index), (None, None))
        self.assertEqual((moves["norm_5lp"].form, moves["norm_5lp"].form_index), (None, None))
        for m in ted.load(SAKURA)[2]:
            if not m.move_id:  # an assist: the partner starts in the normal form
                self.assertIsNone(m.form)

    def test_form_index_is_the_palette_selector_index(self) -> None:
        try:
            from move_editor import pl_dat
        except ImportError:
            self.skipTest("pl_dat needs a library that is not installed")
        cfg = ted.load(SAKURA)[1].forms
        labels = pl_dat.form_labels(SAKURA)
        for i, fid in enumerate(cfg.forms):
            self.assertEqual(labels[i], cfg.forms[fid].name)
        for m in ted.load(SAKURA)[2]:
            if m.form is not None:
                self.assertEqual(labels[m.form_index], cfg.forms[m.form].name)

    def test_other_characters_have_no_form(self) -> None:
        self.assertTrue(all(m.form is None and m.form_index is None for m in ted.load(0x05)[2]))


class SubsetWriteTests(unittest.TestCase):
    """A run on some characters keeps the others' parts of the shared files."""

    def page(self, cid: int, src: str = "C") -> gm.CharPage:
        row = gm.Row("SPEC", f"Move {cid}", "236+P", src=src, move_id=f"sp_x{cid}:*", setup="close", guard="auto")
        return gm.CharPage(cid, f"Char {cid:02x}", rows=[row])

    def test_jobs_index_and_mismatches_merge(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            outs = gm.Outputs.under(Path(d))
            gm.write_all([self.page(0), self.page(5), self.page(0x22)], outs, subset=False)
            full_jobs = outs.jobs.read_text(encoding="utf-8")
            gm.write_all([self.page(0x22, "M")], outs, subset=True)
            self.assertEqual(outs.jobs.read_text(encoding="utf-8"), full_jobs)
            index = (outs.docs_dir / "INDEX.md").read_text(encoding="utf-8")
            self.assertEqual([l[:4] for l in index.splitlines() if l.startswith("| ")][1:], ["| 00", "| 05", "| 22"])
            self.assertIn("| 22 | [Char 22](char_22_char_22.txt) | auto | 1 | 1 | 0 |", index)
            # a changed page of one character leaves the others' blocks alone
            p22 = self.page(0x22)
            p22.rows.append(gm.Row("SPEC", "More", "214+K", move_id="sp_y:*", setup="close", guard="auto"))
            gm.write_all([p22], outs, subset=True)
            lines = outs.jobs.read_text(encoding="utf-8").splitlines()
            self.assertEqual([l for l in lines if l.startswith("CHAR")], ["CHAR\t00\tChar 00", "CHAR\t05\tChar 05", "CHAR\t22\tChar 22"])
            self.assertIn("JOB\tsp_x5:*\tSPEC\t236+P\tauto\tclose", lines)
            self.assertIn("JOB\tsp_y:*\tSPEC\t214+K\tauto\tclose", lines)

    def test_merge_mismatches(self) -> None:
        old = json.dumps([{"char": "00", "move_id": "a"}, {"char": "22", "move_id": "old"}, {"char": "30", "move_id": "b"}])
        merged = gm.merge_mismatches([{"char": "22", "move_id": "new"}], old, [0x22])
        self.assertEqual([e["move_id"] for e in merged], ["a", "new", "b"])
        self.assertEqual(gm.merge_mismatches([{"char": "22", "move_id": "n"}], None, [0x22]), [{"char": "22", "move_id": "n"}])


if __name__ == "__main__":
    unittest.main()
