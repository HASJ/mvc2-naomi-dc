"""Tests that the hand copies of game tables in constants.py match the game's source.

Run from tools/: python -m unittest move_editor.test_copied_tables -v
"""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from move_editor import char_props, constants
from move_editor.app import find_repo_root


class CopiedTablesTests(unittest.TestCase):
    """constants.py keeps hand copies of src/chrdef.c tables for the knock-back readout; this fails when one goes stale."""

    def test_knock_back_tables_match_chrdef(self) -> None:
        repo = find_repo_root()

        def src(name: str) -> list:
            return list(char_props._table(repo, "src/chrdef.c", name).values)

        self.assertEqual(src("dm_pow_tbl"), list(constants.DM_POW_TBL))
        self.assertEqual(src("back_spd_tbl"), list(constants.BACK_SPD_TBL))
        self.assertEqual(src("weight_tbl"), list(constants.WEIGHT_TBL))
        self.assertEqual([src(f"back_step_{i}") for i in range(5)], [list(r) for r in constants.BACK_STEP_TBL])


if __name__ == "__main__":
    unittest.main()
