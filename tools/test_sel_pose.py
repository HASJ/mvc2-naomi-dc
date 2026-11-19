"""Checks src/sel_pose.c (the select preview's taunt and win pose table) against the character data.

Run from tools/:  python -m unittest test_sel_pose
"""
import os
import re
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# src/sel_pose.c writes the groups as X (Char_Extra), S (Char_Special), W (Char_Win) and N (no taunt)
GROUP_TABLE = {"X": "extra", "S": "special", "W": "win"}
ROW = re.compile(r"/\*\s*0x([0-9a-f]{2})\s*\*/\s*\{\s*(\w+)\s*,\s*(-?\d+)\s*,\s*(\d+)\s*,\s*\{([^}]*)\}\s*\}\s*,(.*)")


def _read(path):
    with open(os.path.join(ROOT, path), encoding="latin-1") as f:
        return f.read()


def _rows():
    rows = []
    for line in _read("src/sel_pose.c").splitlines():
        m = ROW.search(line)
        if not m:
            continue
        listed = [int(x) for x in m.group(5).replace(" ", "").split(",") if x != ""]
        # a row with no wins is padded with a single 0 that the count ignores
        wins = listed[:int(m.group(4))]
        rows.append({
            "listed": listed,
            "id": int(m.group(1), 16),
            "group": m.group(2),
            "no": int(m.group(3)),
            "n": int(m.group(4)),
            "wins": wins,
            "tail": m.group(6),
        })
    return rows


def _anim_table(nn, name):
    """The entries of plNN_<name>_tbl in data/char_NN.c, as source tokens."""
    src = re.sub(r"/\*.*?\*/", "", _read("data/char_%s.c" % nn), flags=re.S)
    m = re.search(r"pl%s_%s_tbl\[\]\s*=\s*\{([^}]*)\}" % (nn, name), src)
    if not m:
        return None
    return [t.strip() for t in m.group(1).split(",") if t.strip()]


def _present(nn, name, idx):
    tbl = _anim_table(nn, name)
    return tbl is not None and 0 <= idx < len(tbl) and tbl[idx] != "0"


class SelPoseTableTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.rows = _rows()

    def test_table_has_all_59_rows(self):
        self.assertEqual([r["id"] for r in self.rows], list(range(0x3b)))

    def test_win_count_matches_list(self):
        for r in self.rows:
            self.assertEqual(r["n"], len(r["wins"]), "char %02x: count is more than the numbers listed" % r["id"])
            self.assertLessEqual(len(r["listed"]), 6, "char %02x: the row holds 6 wins" % r["id"])
            if r["n"]:
                self.assertEqual(r["n"], len(r["listed"]), "char %02x: numbers listed beyond the count" % r["id"])

    def test_taunt_exists_in_character_data(self):
        for r in self.rows:
            if r["group"] == "N":
                continue
            self.assertIn(r["group"], GROUP_TABLE, "char %02x" % r["id"])
            nn = "%02x" % r["id"]
            self.assertTrue(_present(nn, GROUP_TABLE[r["group"]], r["no"]),
                            "char %s: %s %d is not in the character's data" % (nn, r["group"], r["no"]))

    def test_wins_exist_in_character_data(self):
        for r in self.rows:
            nn = "%02x" % r["id"]
            self.assertEqual(len(set(r["wins"])), len(r["wins"]), "char %s: repeated win" % nn)
            for w in r["wins"]:
                self.assertTrue(_present(nn, "win", w), "char %s: Char_Win %d is not in the data" % (nn, w))

    def test_row_without_taunt_says_why(self):
        for r in self.rows:
            if r["group"] == "N":
                self.assertIn("no taunt:", r["tail"], "char %02x" % r["id"])

    def test_row_without_win_says_why(self):
        for r in self.rows:
            if r["n"] == 0:
                self.assertIn("no win:", r["tail"], "char %02x" % r["id"])


if __name__ == "__main__":
    unittest.main()
