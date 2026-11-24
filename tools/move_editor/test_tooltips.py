"""Every input, label and button of the editor's main window must have a hover tooltip.

Run from tools/:  python -m unittest move_editor.test_tooltips

The window is built withdrawn (never shown, no focus), as the other editor tests do. The fields the game reads must say
where: a "Read by: file:function" line, or plainly that the meaning is not in the source.
"""
from __future__ import annotations

import sys
import tkinter as tk
import unittest
from pathlib import Path
from tkinter import ttk
from typing import Iterator, List

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from move_editor import tooltip
from move_editor.app import MoveEditorApp, ScrollableFrame, find_repo_root
from move_editor.tooltip import FIELD_TOOLTIPS, UNKNOWN_FIELDS, has_tooltip

CHECKED = (
    ttk.Label, tk.Label, ttk.Entry, tk.Entry, ttk.Spinbox, ttk.Combobox, ttk.Checkbutton, tk.Checkbutton,
    ttk.Button, tk.Button, ttk.Scale, tk.Scale, tk.Text, tk.Canvas,
)

# Widgets that are layout, not controls or readouts. Each entry says why; keep this list short.
ALLOWED = (
    # (predicate, reason)
    (lambda w: isinstance(w, tk.Canvas) and isinstance(w.master, ScrollableFrame),
     "the scroll area of a ScrollableFrame: it only holds the panel's widgets, which have their own tips"),
)

# Characters with different panels: Ryu (plain), Mega Man (install timers), Sakura, Morrigan.
CHARS = (0x00, 0x1C, 0x22, 0x0B)

# Tips of editor actions and readouts: no game field, so no "Read by".
EDITOR_ONLY = {
    "hd_kd_preset", "hb_add", "hb_remove", "hb_clone", "hb_share_info", "hb_slot_note", "fr_flag1_label", "fr_flag1_jump",
    "hb_lift_note", "hd_summary", "hd_chip_info", "hd_meter_info", "hd_guard_time_eff", "hd_dm_desc",
    "hd_physics_detail", "hd_block_gain", "cancel_status", "hd_comment",
    # panel summary, jump buttons and a readout: they act on the editor, not on a field of the game
    "assist_panel", "whiff_sp_label", "assist_jump", "thc_jump", "assist_props",
}
GAME_FIELD_PREFIXES = ("fr_", "hd_", "hb_", "cancel_", "whiff_", "assist_", "thc_", "counter_move", "timer_frames")


def walk(w: tk.Misc) -> Iterator[tk.Misc]:
    yield w
    for c in w.winfo_children():
        yield from walk(c)


def describe(w: tk.Misc) -> str:
    try:
        text = str(w.cget("text"))
    except tk.TclError:
        text = ""
    try:
        var = str(w.cget("textvariable"))
    except tk.TclError:
        var = ""
    return f"{type(w).__name__} text={text!r} var={var} path={w}"


class TooltipCoverageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.repo = find_repo_root()
        cls.root = tk.Tk()
        cls.root.withdraw()  # never shown, so it cannot take focus

    @classmethod
    def tearDownClass(cls) -> None:
        cls.root.destroy()

    def missing(self, cid: int) -> List[str]:
        app = MoveEditorApp(self.root, self.repo)
        try:
            app.load_char(cid, prompt_dirty=False)
            self.root.update_idletasks()
            out = []
            for w in walk(self.root):
                if isinstance(w, CHECKED) and not has_tooltip(w) and not any(ok(w) for ok, _why in ALLOWED):
                    out.append(describe(w))
            return out
        finally:
            for c in self.root.winfo_children():
                c.destroy()

    def test_every_widget_has_a_tooltip(self) -> None:
        for cid in CHARS:
            with self.subTest(char=f"{cid:02X}"):
                miss = self.missing(cid)
                self.assertEqual(miss, [], f"{len(miss)} widgets without a tooltip:\n" + "\n".join(miss))

    def test_the_named_fields_are_covered_on_label_and_input(self) -> None:
        app = MoveEditorApp(self.root, self.repo)
        try:
            app.load_char(0x00, prompt_dirty=False)
            self.root.update_idletasks()
            by_text = {}
            for w in walk(self.root):
                if has_tooltip(w):
                    try:
                        by_text.setdefault(str(w.cget("text")), []).append(w)
                    except tk.TclError:
                        pass
            for label in ("HitBox ID:", "Body3 Type:", "FrameBox:", "se:", "flag1:", "zoom:", "prio:", "shadow:",
                          "prm:", "type:", "flag2:", "rival:", "ATK", "ATE", "NG", "Half-W:", "Half-H:", "Slot:",
                          "Lift:", "Turned lift"):
                self.assertIn(label, by_text, f"{label} has no tooltip")
            for attr in ("var_hb_id", "var_hb_body3_type", "var_fr_box", "var_fr_se", "var_fr_flag1", "var_fr_zoom",
                         "var_fr_prio", "var_fr_shadow", "var_fr_prm", "var_fr_type", "var_fr_flag2", "var_fr_rival",
                         "var_hb_w", "var_hb_h", "var_hb_slot_disp", "var_hb_lift"):
                inputs = []
                for w in walk(self.root):
                    try:
                        tv = str(w.cget("textvariable"))
                    except tk.TclError:
                        continue
                    if tv == str(getattr(app, attr)) and isinstance(w, (ttk.Entry, ttk.Spinbox, ttk.Combobox)):
                        inputs.append(w)
                self.assertTrue(inputs, f"no input bound to {attr}")
                for w in inputs:
                    self.assertTrue(has_tooltip(w), f"{attr}: input without a tooltip")
        finally:
            for c in self.root.winfo_children():
                c.destroy()

    def test_assist_rows_and_timer_rows_get_tips_when_rebuilt(self) -> None:
        app = MoveEditorApp(self.root, self.repo)
        try:
            app.load_char(0x1C, prompt_dirty=False)
            app._refresh_assist_panel()  # a rebuild destroys the widgets and makes new ones
            self.root.update_idletasks()
            widgets = [w for box in (app.assist_box, app.timer_box) for w in walk(box) if isinstance(w, CHECKED)]
            self.assertTrue(widgets, "Mega Man has assist or timer rows")
            self.assertEqual([describe(w) for w in widgets if not has_tooltip(w)], [])
        finally:
            for c in self.root.winfo_children():
                c.destroy()

    def test_a_widget_that_is_not_listed_is_reported(self) -> None:
        """The check itself works: a bare entry added to the window is found."""
        app = MoveEditorApp(self.root, self.repo)
        try:
            app.load_char(0x00, prompt_dirty=False)
            stray = ttk.Entry(self.root)
            self.assertFalse(has_tooltip(stray))
            self.assertIn(describe(stray), self.missing_after_stray(stray))
        finally:
            for c in self.root.winfo_children():
                c.destroy()

    def missing_after_stray(self, stray: tk.Misc) -> List[str]:
        return [describe(w) for w in walk(self.root) if isinstance(w, CHECKED) and not has_tooltip(w)]


class TooltipTextTests(unittest.TestCase):
    def test_game_fields_say_where_the_game_reads_them(self) -> None:
        bad = []
        for key, text in FIELD_TOOLTIPS.items():
            if not key.startswith(GAME_FIELD_PREFIXES) or key in EDITOR_ONLY or key in UNKNOWN_FIELDS:
                continue
            if "Read by:" not in text:
                bad.append(key)
        self.assertEqual(bad, [], "tooltips of game fields without a 'Read by: file:function' line")

    def test_read_by_lines_name_a_source_file(self) -> None:
        for key, text in FIELD_TOOLTIPS.items():
            if "Read by:" in text:
                line = text.split("Read by:", 1)[1]
                self.assertRegex(line, r"(src/|include/|docs/|data/)", f"{key}: Read by names no file")

    def test_unknown_fields_say_so_plainly(self) -> None:
        for key in UNKNOWN_FIELDS:
            self.assertIn("not found in the source", FIELD_TOOLTIPS[key], key)

    def test_unknown_fields_name_the_reader_or_say_none(self) -> None:
        for key in UNKNOWN_FIELDS:
            text = FIELD_TOOLTIPS[key]
            self.assertTrue("no routine in src/ reads it" in text or "src/pl_dmg.c" in text, f"{key}: {text}")

    def test_rewritten_hit_box_tips_state_the_game_arithmetic(self) -> None:
        self.assertIn("src/hit.c", FIELD_TOOLTIPS["hb_x"])
        self.assertIn("armor_cnt", FIELD_TOOLTIPS["hd_jug"])
        self.assertIn("0x6000", FIELD_TOOLTIPS["hb_body3"])
        self.assertIn("pl_catch_ck", FIELD_TOOLTIPS["hb_throw"])

    def test_apply_tooltips_never_replaces_an_existing_tip(self) -> None:
        root = tk.Tk()
        root.withdraw()
        try:
            b = ttk.Button(root, text="Reload")
            tooltip.attach_tooltip(b, "mine")
            tooltip.apply_tooltips(root, {})
            self.assertEqual(b._mv_tooltip.text, "mine")
            c = ttk.Button(root, text="Reload")
            c.pack()
            tooltip.apply_tooltips(root, {})
            self.assertEqual(c._mv_tooltip.text, FIELD_TOOLTIPS["btn_reload"])
        finally:
            root.destroy()


if __name__ == "__main__":
    unittest.main()
