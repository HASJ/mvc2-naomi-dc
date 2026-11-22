"""Tests of `editor_data`: the movelist pipeline's rows, built from the editor's in-memory character data.

Run from tools/:  python -m unittest move_editor.test_editor_data
"""

from __future__ import annotations

import sys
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

    def test_bone_wolverine_dead_commands_are_unused(self) -> None:
        moves = load(0x39)[2]
        unused = {m.catalog_key for m in moves if m.unused}
        self.assertTrue({"sp_fatal", "sp_charge"} <= unused, unused)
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


if __name__ == "__main__":
    unittest.main()
