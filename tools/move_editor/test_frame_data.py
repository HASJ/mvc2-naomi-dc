"""Tests of the public accessors of `frame_data` (`move_names`, `unison_entries`, `assist_type_names`).

Each one must equal the private helper it wraps, for all 59 characters, and the lists and dicts it returns must be
copies (changing one must not change what the next call sees).

Run from tools/:  python -m unittest move_editor.test_frame_data
"""

from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from move_editor import frame_data as fd  # noqa: E402

REPO = Path(__file__).resolve().parent.parent.parent
CHARS = range(0x3B)


def _private_unison(root: Path, char_id: int):
    """What `SrcStage.unison_entries` did before: `_c_function_body` + `_personal_moves`."""
    path = root / "src" / f"s_pl{char_id:02x}.c"
    if not path.exists():
        return {}
    body = fd._c_function_body(path.read_text(encoding="latin-1"), f"pl{char_id:02x}_sp_unison") or ""
    return fd._personal_moves(body, char_id)


class MoveNamesTests(unittest.TestCase):
    def test_equals_private_for_all_59(self) -> None:
        for cid in CHARS:
            with self.subTest(char=cid):
                self.assertEqual(fd.move_names(REPO, cid), fd._move_names(REPO, cid))

    def test_some_characters_have_names(self) -> None:
        self.assertGreater(sum(1 for c in CHARS if fd.move_names(REPO, c)), 50)

    def test_unknown_character_is_empty(self) -> None:
        self.assertEqual(fd.move_names(REPO, 0x7F), {})

    def test_returns_a_copy(self) -> None:
        cid = next(c for c in CHARS if fd.move_names(REPO, c))
        got = fd.move_names(REPO, cid)
        want = dict(got)
        got["zz_test_macro"] = "x"
        got.clear()
        self.assertEqual(fd.move_names(REPO, cid), want)


class UnisonEntriesTests(unittest.TestCase):
    def test_equals_private_for_all_59(self) -> None:
        for cid in CHARS:
            with self.subTest(char=cid):
                self.assertEqual(fd.unison_entries(REPO, cid), _private_unison(REPO, cid))

    def test_equals_the_stage_for_all_59(self) -> None:
        from move_editor import src_stage

        for cid in CHARS:
            stage = src_stage.SrcStage(REPO, cid)
            try:
                with self.subTest(char=cid):
                    self.assertEqual(fd.unison_entries(REPO, cid), stage.unison_entries())
            finally:
                stage.close()

    def test_entries_have_macro_and_level(self) -> None:
        found = 0
        for cid in CHARS:
            for entry, (macro, level) in fd.unison_entries(REPO, cid).items():
                found += 1
                self.assertIsInstance(entry, int)
                self.assertTrue(macro.startswith("pl"), macro)
                self.assertTrue(level is None or isinstance(level, int))
        self.assertGreater(found, 0)

    def test_silver_samurai_has_element_entries(self) -> None:
        entries = fd.unison_entries(REPO, 0x2F)  # Silver Samurai: slot 2 picks one of entries 2..5 by element
        self.assertEqual(sorted(entries), [0, 1, 2, 3, 4, 5], entries)
        self.assertEqual(sorted(fd.unison_entries(REPO, 0x31)), [0, 1, 2])  # Spiral: one entry per slot

    def test_missing_file_is_empty(self) -> None:
        with tempfile.TemporaryDirectory(prefix="fd_unison_") as tmp:
            self.assertEqual(fd.unison_entries(Path(tmp), 0), {})


class AssistTypeNamesTests(unittest.TestCase):
    def test_equals_private(self) -> None:
        self.assertEqual(fd.assist_type_names(REPO), fd._assist_types(REPO)[1])

    def test_names_have_no_type_suffix(self) -> None:
        names = fd.assist_type_names(REPO)
        self.assertGreater(len(names), 3)
        self.assertFalse(any(n.endswith(" Type") for n in names), names)

    def test_returns_a_copy(self) -> None:
        got = fd.assist_type_names(REPO)
        want = list(got)
        got.append("zz")
        got.clear()
        self.assertEqual(fd.assist_type_names(REPO), want)


if __name__ == "__main__":
    unittest.main()
