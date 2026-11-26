"""Tests for `mismatch_triage.py`: the real rows, the buckets, the tags, the gate and the ledger, on hand-made entries.

Run from `tools/`: `python -m unittest test_mismatch_triage`. No disc is needed.
"""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))

import mismatch_triage as mt  # noqa: E402


def entry(char="00", move_id="sp_x:LP", kind="SPEC", air=False, status="OK", note="", computed=None, measured=None, deltas=None, timers=()):
    return {"char": char, "move_id": move_id, "kind": kind, "air": air, "status": status, "note": note,
            "computed": computed or {"st": "7", "act": "3", "rec": "10", "hit": "+1", "blk": "-2"},
            "measured": measured or {}, "deltas": deltas or {}, "code_timers": list(timers)}


class RealRowsTests(unittest.TestCase):
    def test_only_numeric_ok_rows_outside_abyss_are_real(self):
        rows = [entry(deltas={"rec": 5}), entry(deltas={"act": None}), entry(status="SKIP", deltas={"rec": 5}),
                entry(char="19", deltas={"rec": 5}), entry(deltas={})]
        self.assertEqual(len(mt.real_rows(rows)), 1)


class BucketTests(unittest.TestCase):
    def test_each_bucket(self):
        dash = {"st": "7", "act": "-", "rec": "10", "hit": "-4", "blk": "-9"}
        open_ = {"st": "7", "act": "3", "rec": "-", "hit": "KD", "blk": "-"}
        for want, e in (
            ("chain", entry(kind="NORM", note="st_from_hit,keep_act,chain", deltas={"hit": 10, "blk": 10})),
            ("busy", entry(note="non_attack", deltas={"rec": -28})),
            ("adv-proj", entry(computed=dash, deltas={"hit": 7, "blk": 7})),
            ("adv-normal", entry(kind="CMD", deltas={"blk": 4})),
            ("adv-special", entry(deltas={"blk": 7})),
            ("proj-spawn", entry(computed=dash, deltas={"st": 6, "rec": -6})),
            ("proj-hyper", entry(kind="HYPER", computed=dash, deltas={"st": -1, "rec": 77, "blk": 1})),
            ("proj-special", entry(computed=dash, deltas={"rec": -55, "hit": 66})),
            ("open-hyper", entry(kind="HYPER", computed=open_, deltas={"st": 3, "act": 96})),
            ("open-special", entry(computed=open_, deltas={"act": 12})),
            ("startup", entry(deltas={"st": -1})),
            ("startup", entry(deltas={"st": -2, "blk": 73})),
            ("recovery", entry(deltas={"rec": 15, "blk": -15})),
            ("mixed", entry(deltas={"st": -1, "rec": 16, "blk": -16})),
        ):
            self.assertEqual(mt.bucket_of(e), want)

    def test_tags(self):
        self.assertEqual(mt.tags_of(entry(air=True, deltas={"st": -1}, timers=["f:1 timer0 {}"])), {"st-1", "air", "timers"})


class GateTests(unittest.TestCase):
    def test_gate_is_clean_when_rows_leave_or_shrink(self):
        base = [entry(deltas={"rec": 15}), entry(move_id="sp_y:LP", deltas={"st": 2})]
        self.assertEqual(mt.gate(base, [entry(deltas={"rec": 3})]), [])

    def test_gate_reports_a_row_that_entered(self):
        self.assertEqual(len(mt.gate([], [entry(deltas={"rec": 1})])), 1)

    def test_gate_reports_a_new_column(self):
        self.assertEqual(len(mt.gate([entry(deltas={"rec": 5})], [entry(deltas={"rec": 5, "st": 1})])), 1)

    def test_gate_reports_a_number_further_away(self):
        self.assertEqual(len(mt.gate([entry(deltas={"rec": 5})], [entry(deltas={"rec": -6})])), 1)

    def test_gate_reports_a_column_that_went_blank(self):
        base = [entry(deltas={"rec": 5, "st": 1})]
        self.assertEqual(len(mt.gate(base, [entry(deltas={"rec": None})])), 1)
        self.assertEqual(mt.gate(base, [entry(deltas={"rec": None})], allow={"00:sp_x:LP"}), [])

    def test_gate_skips_allowed_keys_and_rows_that_are_not_real(self):
        self.assertEqual(mt.gate([], [entry(deltas={"rec": 1})], allow={"00:sp_x:LP"}), [])
        self.assertEqual(mt.gate([], [entry(deltas={"act": None})]), [])


class LedgerTests(unittest.TestCase):
    def test_ledger_counts_explained_rows(self):
        text = mt.ledger([entry(deltas={"rec": 15}), entry(move_id="sp_y:LP", deltas={"rec": 9})],
                         {"00:sp_x:LP": {"cause": "timer", "source": "s_pl00.c:1"}})["INDEX.md"]
        self.assertIn("| recovery | 2 | 1 | 1 |", text)  # bucket, rows, explained, open


if __name__ == "__main__":
    unittest.main()
