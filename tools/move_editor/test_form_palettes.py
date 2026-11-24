"""Tests of the mode palettes: Sakura's dark form, Mecha Zangief, giant Son Son and burning Jin.

Every character whose palette changes with a mode is one branch of `get_pl_col_adrs` (src/pl_char.c). The editor
models each as a `pl_dat.CharForms`, and a move that exists in one mode only carries that mode's form so that picking
it previews the move in the mode's palette.

Run from tools/:  python -m unittest move_editor.test_form_palettes
"""

from __future__ import annotations

import re
import struct
import sys
import tkinter as tk
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from move_editor import move_catalog as mc  # noqa: E402
from move_editor import pl_dat  # noqa: E402
from move_editor import test_editor_data as ted  # noqa: E402
from move_editor.app import MoveEditorApp  # noqa: E402

REPO = ted.REPO
DISC = REPO / "ports" / "build-dist" / "disc"

# char id -> (PL_ name in get_pl_col_adrs, the form variable in the override's `forms` block and its value in the
# mode, the mode's form id, moves that exist in that mode only: catalog key -> form)
MODES = {
    0x01: ("PL_ZANGIEF", "armor_flag", 128, "mecha", {"sp_vodka": "mecha", "sp_blizzard": "mecha", "sp_banish": "normal"}),
    0x14: ("PL_SONSON", "armor_flag", 128, "giant", {"sp_enou": "giant", "sp_enou_auto": "giant"}),
    0x22: ("PL_SAKURA", "obj_flag", 1, "dark", {"sp_dshinkuu": "dark", "sp_shungoku": "dark"}),
    0x37: ("PL_JIN", "burning_flag", 1, "burning", {"sp_shine": "burning"}),
}


def _src(name: str) -> str:
    return (REPO / "src" / name).read_text(encoding="utf-8", errors="replace")


def _func_body(src: str, name: str) -> str:
    """The text of `static Uint8 name( PLAYER_WORK *pl_w )` from its opening brace to the closing brace in column 0."""
    start = src.index(f"static Uint8 {name}( PLAYER_WORK *pl_w )\n{{")
    return src[start : src.index("\n}", start)]


def _char_ids() -> dict:
    return {n: int(v, 16) for n, v in re.findall(r"#define\s+(PL_\w+)\s+(0x[0-9a-fA-F]+)", _src_inc("fighter.h"))}


def _src_inc(name: str) -> str:
    return (REPO / "include" / name).read_text(encoding="utf-8", errors="replace")


def _col_cnt(cid: int) -> int:
    tbl = re.search(r"col_cnt_tbl\[60\]\s*=\s*\{([^}]*)\}", _src("pl_data_tbl.c")).group(1)  # type: ignore[union-attr]
    return [int(v) for v in re.findall(r"\d+", tbl)][cid]


def _engine_lines() -> dict:
    """get_pl_col_adrs: PL_ name -> a function of the costume colour giving the EF-block line the mode uses."""
    body = re.search(r"Uint16 \*get_pl_col_adrs\(.*?\n\}", _src("pl_char.c"), re.S).group(0)  # type: ignore[union-attr]
    out = {}
    for name, expr in re.findall(r"case (PL_\w+)\s*:.*?adrs = EF_COL_ADRS\( pl_w \) \+ (.+?) ;", body, re.S):
        expr = re.sub(r"\s*\*\s*16\s*$", "", expr.strip())  # a line is 16 words
        out[name] = (lambda c, e=expr: eval(e.replace("pl_w->pl_color", str(c))))  # noqa: S307 - the engine's own arithmetic
    return out


class EngineFormulaTests(unittest.TestCase):
    def test_every_engine_branch_is_modelled(self) -> None:
        engine = _engine_lines()
        self.assertEqual(sorted(engine), sorted(m[0] for m in MODES.values()))
        self.assertEqual(sorted(pl_dat.FORM_PALETTES), sorted(MODES))

    def test_formulas_col_cnt_and_labels_match_the_engine(self) -> None:
        engine, ids = _engine_lines(), _char_ids()
        for cid, (pl_name, _var, _val, _fid, _moves) in MODES.items():
            with self.subTest(char=hex(cid)):
                self.assertEqual(ids[pl_name], cid)
                cf = pl_dat.FORM_PALETTES[cid]
                self.assertEqual(cf.col_cnt, _col_cnt(cid))
                self.assertEqual(len(cf.labels), 2)
                self.assertEqual(pl_dat.form_labels(cid), cf.labels)
                for color in range(6):
                    self.assertEqual(cf.ef_line[0](color), engine[pl_name](color), color)

    def test_the_mode_line_is_the_ef_line_of_the_file_and_differs_from_the_costume(self) -> None:
        for cid in MODES:
            with self.subTest(char=hex(cid)):
                cf = pl_dat.FORM_PALETTES[cid]
                arc = pl_dat.PlDatArchive(DISC / f"PL{cid:02X}_DAT.BIN")
                for color in range(6):
                    ef_word = (cf.col_cnt * 128 + 0x300 + cf.ef_line[0](color) * 16) * 2
                    words = struct.unpack_from("<16H", arc.col_adrs, ef_word)
                    want = [(0, 0, 0, 0)] + [pl_dat.argb4444_to_rgba(w) for w in words[1:]]
                    self.assertEqual(arc.form_palette_line(1, color), want, color)
                    self.assertNotEqual(arc.form_palette_line(1, color), arc.form_palette_line(0, color), color)
                    self.assertEqual(arc.form_palette_line(0, color), arc._palette_line(0, color))

    def test_the_mode_replaces_bank_zero_only(self) -> None:
        """pl_color_set copies the EF line to line 0 only: banks 1-7 keep the costume, banks >= 8 are effect lines."""
        for cid in MODES:
            with self.subTest(char=hex(cid)):
                arc = pl_dat.PlDatArchive(DISC / f"PL{cid:02X}_DAT.BIN")
                for bank in (1, 5, 7, 8, 12):
                    self.assertEqual(arc._palette_line(bank << 4, 2, form=1), arc._palette_line(bank << 4, 2), bank)
                self.assertEqual(arc._palette_line(0, 2, form=1), arc.form_palette_line(1, 2))
                self.assertEqual(arc._palette_line(0, 2, form=None), arc._palette_line(0, 2))  # no form: the costume


class ModeMovesTests(unittest.TestCase):
    def test_forms_block_and_mode_only_moves(self) -> None:
        for cid, (_pl, var, value, fid, moves) in MODES.items():
            with self.subTest(char=hex(cid)):
                _cd, cat, _ems = ted.load(cid)
                self.assertIsNotNone(cat.forms)
                self.assertEqual(cat.forms.var, var)  # type: ignore[union-attr]
                self.assertEqual(cat.forms.forms[fid].value, value)  # type: ignore[union-attr]
                self.assertEqual(len(cat.forms.forms), 2)  # type: ignore[union-attr]
                for key, form in moves.items():
                    got = [m.form for m in cat.moves if m.key.split("@")[0] == key]
                    self.assertIn(form, got, key)

    def test_a_mode_only_move_selects_the_mode_line_and_renders_in_its_colour(self) -> None:
        """Every mode-only move that has editor entries: its form_index is the mode's place in the selector, and a frame
        of its states is drawn in other colours in the mode than in the normal form (effect sprites keep theirs)."""
        for cid, (_pl, _var, _val, fid, moves) in MODES.items():
            with self.subTest(char=hex(cid)):
                cd, cat, ems = ted.load(cid)
                order = list(cat.forms.forms)  # type: ignore[union-attr]
                arc = pl_dat.PlDatArchive(DISC / f"PL{cid:02X}_DAT.BIN")
                acts = {(a.group, a.anim_idx): a for a in cd.actions}
                checked = 0
                for key, form in moves.items():
                    mine = [m for m in cat.moves if m.key.split("@")[0] == key and m.form == form]
                    if form != fid:
                        continue
                    self.assertTrue(mine, key)
                    checked += 1
                    for e in (e for e in ems if e.catalog_key == key and e.form == form):
                        self.assertEqual(e.form_index, order.index(form), key)
                        self.assertEqual(pl_dat.form_labels(cid)[e.form_index], cat.forms.forms[form].name)  # type: ignore[union-attr]
                    differs = False
                    for m in mine:
                        for st in m.states:
                            act = acts.get(st.ref)
                            for fr in cd.sequences[act.seq_name].frames() if act else ():
                                a, b = arc.render_sprite(fr.spr, 0, form=0), arc.render_sprite(fr.spr, 0, form=order.index(form))
                                differs = differs or (a is not None and b is not None and a[2] != b[2])
                    self.assertTrue(differs, f"{key}: no frame changes colour in the {fid} form")
                self.assertGreater(checked, 0)

    def test_the_app_previews_a_mode_only_move_in_the_mode_palette(self) -> None:
        """Picking a mode-only move, from the move list or from "Other" (a move with no command), sets the Form selector."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        self.addCleanup(tk_root.destroy)
        app = MoveEditorApp(tk_root, REPO)
        for cid, (_pl, _var, _val, fid, moves) in MODES.items():
            with self.subTest(char=hex(cid)):
                app.load_char(cid, prompt_dirty=False)
                self.assertEqual(app.frm_form.winfo_manager(), "pack")
                self.assertEqual(app.form_idx, 0)
                want_idx = list(app.char_catalog.forms.forms).index(fid)  # type: ignore[union-attr]
                self.assertEqual(want_idx, 1)
                for key, form in moves.items():
                    if form != fid:
                        continue
                    app.set_form(0)
                    em = next((m for m in app.editor_moves if m.catalog_key == key and m.form == form and m.states), None)
                    if em is not None:
                        app._pick_editor_move(em)
                    else:  # a move with no command is listed under "Other"
                        idx = next(i for i, (k, p) in enumerate(app._move_dd) if k == "other" and p.key == key)
                        app.cb_move.current(idx)
                        app._on_move_selected()
                    self.assertEqual(app.form_idx, want_idx, key)
                    self.assertEqual(app.cb_form.current(), want_idx, key)



class MechaLariatTests(unittest.TestCase):
    """Mecha Zangief's lariats are their own entries: mecha_lariat_ck / mecha_qlariat_ck start the same routines
    (pl01_sp_lariat / pl01_sp_qlariat), but only on the ground, so the air version is the normal form's alone."""

    # key -> (ground states, air states, ground hit, air hit)
    LARIATS = {"sp_lariat": ({(21, 0)}, {(21, 1)}, 0x32, 0x34), "sp_qlariat": ({(21, 2)}, {(21, 3)}, 0x33, 0x35)}

    def _cat(self):
        return ted.load(0x01)[1]

    def test_the_mecha_checkers_start_the_same_routine_on_the_ground_only(self) -> None:
        src = _src("s_pl01.c")
        for normal, mecha, sp in (("lariat_ck", "mecha_lariat_ck", "pl01_sp_lariat"), ("qlariat_ck", "mecha_qlariat_ck", "pl01_sp_qlariat")):
            body = _func_body(src, mecha)
            self.assertIn(f"pl_w->pl_sp_type = {sp}", body)
            self.assertRegex(body, r"STANCE_AIR\s*\)\s*return 0")
            nbody = _func_body(src, normal)
            self.assertIn(f"pl_w->pl_sp_type = {sp}", nbody)
            self.assertNotRegex(nbody, r"STANCE_AIR\s*\)\s*return 0")

    def test_each_lariat_has_a_normal_and_a_mecha_entry(self) -> None:
        cat = self._cat()
        for key, (ground, air, ghit, ahit) in self.LARIATS.items():
            with self.subTest(key=key):
                n, m = cat.move_by_key(key), cat.move_by_key(f"{key}@mecha")
                self.assertIsNotNone(n)
                self.assertIsNotNone(m)
                self.assertEqual((n.form, m.form), ("normal", "mecha"))  # type: ignore[union-attr]
                self.assertEqual(m.form_label, "Mecha Zangief")  # type: ignore[union-attr]
                self.assertEqual(m.name, n.name)  # type: ignore[union-attr]
                self.assertEqual({s.ref for s in n.states}, ground | air)  # type: ignore[union-attr]
                self.assertEqual({h.atck_no for h in n.hits}, {ghit, ahit})  # type: ignore[union-attr]
                self.assertEqual({s.ref for s in m.states}, ground)  # type: ignore[union-attr]
                self.assertEqual({h.atck_no for h in m.hits}, {ghit})  # type: ignore[union-attr]
                keys = [x.key for x in cat.moves]
                self.assertEqual(keys.index(f"{key}@mecha"), keys.index(key) + 1)

    def test_the_mecha_ground_lariat_is_the_normal_ground_lariat(self) -> None:
        """What the mecha entry keeps is the normal entry's: same states, labels and hit rows (they do not differ)."""
        cat = self._cat()
        for key in self.LARIATS:
            with self.subTest(key=key):
                n, m = cat.move_by_key(key), cat.move_by_key(f"{key}@mecha")
                ns = {s.ref: (s.label, tuple(s.funcs)) for s in n.states}  # type: ignore[union-attr]
                for s in m.states:  # type: ignore[union-attr]
                    self.assertEqual(ns[s.ref], (s.label, tuple(s.funcs)))
                nh = {h.atck_no: h.label for h in n.hits}  # type: ignore[union-attr]
                for h in m.hits:  # type: ignore[union-attr]
                    self.assertEqual(nh[h.atck_no], h.label)

    def test_the_editor_picks_the_mecha_palette_for_the_mecha_lariat(self) -> None:
        """The mecha lariats are listed with their command (PP, KK), like the normal ones; picking one sets the Form
        selector."""
        tk_root = tk.Tk()
        tk_root.withdraw()
        self.addCleanup(tk_root.destroy)
        app = MoveEditorApp(tk_root, REPO)
        app.load_char(0x01, prompt_dirty=False)
        for key in self.LARIATS:
            ck = f"{key}@mecha"
            with self.subTest(entry=ck):
                app.set_form(0)
                idx = next(i for i, (k, p) in enumerate(app._move_dd) if k == "move" and p.catalog_key == ck)
                app.cb_move.current(idx)
                app._on_move_selected()
                self.assertEqual(app.form_idx, 1)
                self.assertEqual(app.cb_form.current(), 1)


if __name__ == "__main__":
    unittest.main()
