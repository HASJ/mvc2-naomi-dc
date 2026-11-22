"""Tests of the character forms in the move catalog: Sakura's normal and dark form (`obj_flag`).

Run from tools/:  python -m unittest move_editor.test_catalog_forms
"""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from move_editor import csrc, move_catalog as mc  # noqa: E402

REPO = Path(__file__).resolve().parent.parent.parent
SAKURA = 0x22

_cache: dict = {}


def sakura() -> mc.CharCatalog:
    if "sakura" not in _cache:
        _cache["sakura"] = mc.build_catalog(REPO, SAKURA)
    return _cache["sakura"]


def by_key(cat: mc.CharCatalog) -> dict:
    return {m.key: m for m in cat.moves}


class ExpressionTests(unittest.TestCase):
    def test_table_subscripts(self) -> None:
        env = {csrc.TABLES_KEY: {"t": ["1", "2", "3 + 4"], "u": [["5", "6"], ["7", "8"]]}, "i": 1}
        self.assertEqual(csrc.c_eval("t[i]", env), 2)
        self.assertEqual(csrc.c_eval("t[2]", env), 7)
        self.assertEqual(csrc.c_eval("u[i][0]", env), 7)
        for bad in ("t[3]", "u[0]", "missing[0]"):
            with self.assertRaises(csrc.Unknown):
                csrc.c_eval(bad, env)

    def test_parse_int_tables(self) -> None:
        text = "static Uint8 a[] = { 0x44, 0x46 } ;\nstatic Uint8 b[][2] = { { 1, 2 }, { 3, 4 } } ;\nstatic int c = 5 ;"
        tbl = csrc.parse_int_tables(text)
        self.assertEqual(tbl["a"], ["0x44", "0x46"])
        self.assertEqual(tbl["b"], [["1", "2"], ["3", "4"]])
        self.assertNotIn("c", tbl)

    def test_known_operand_decides_logic(self) -> None:
        self.assertEqual(csrc.c_eval("obj_flag && com_seq_ck( pl_w, com_x, &pl_w->w ) && *pl_w->g >= 3", {"obj_flag": 0}), 0)
        self.assertEqual(csrc.c_eval("f( x ) || obj_flag", {"obj_flag": 1}), 1)
        with self.assertRaises(csrc.Unknown):
            csrc.c_eval("obj_flag && f( x )", {"obj_flag": 1})


class WalkerFormTests(unittest.TestCase):
    def setUp(self) -> None:
        self.defs = mc._parse_defs(REPO, SAKURA)
        self.src = mc._load_src(REPO / "src" / "s_pl22.c")

    def events(self, name: str, form: int, kinds=("atck", "char")):
        w = csrc.FunctionWalker(self.defs.values, [(0, 0), (1, 0)], None, {"obj_flag": form}, self.src.int_tables)
        return [(e.kind, e.ver, e.value) for e in w.walk(self.src.funcs[name]) if e.kind in kinds]

    def test_hadouken_follows_the_form(self) -> None:
        normal = self.events("hadou_init", 0)
        dark = self.events("hadou_init", 1)
        self.assertEqual([v for k, _, v in normal if k == "atck"], [0x44, 0x46])
        self.assertEqual([v for k, _, v in dark if k == "atck"], [0x6D, 0x6E])
        self.assertEqual([v for k, _, v in normal if k == "char"], [17, 18])
        self.assertEqual([v for k, _, v in dark if k == "char"], [45, 46])

    def test_the_form_variable_cannot_be_reassigned(self) -> None:
        w = csrc.FunctionWalker(self.defs.values, [(0, 0)], None, {"obj_flag": 0}, self.src.int_tables)
        w.walk(self.src.funcs["sp_dark"])  # `obj_flag ^= 1` must not turn the walk into the other form
        self.assertEqual(w.form_env, {"obj_flag": 0})


class FormsConfigTests(unittest.TestCase):
    def test_parse(self) -> None:
        cfg = mc.parse_forms(mc.load_overrides(SAKURA))
        assert cfg is not None
        self.assertEqual((cfg.var, cfg.default), ("obj_flag", "normal"))
        self.assertEqual(list(cfg.forms), ["normal", "dark"])
        dark = cfg.forms["dark"]
        self.assertEqual((dark.value, dark.name, dark.short, dark.enter, dark.enter_setup), (1, "Dark Sakura", "Dark", "421+LK", "gauge:3"))
        self.assertEqual(cfg.env("dark"), {"obj_flag": 1})

    def test_not_a_forms_block(self) -> None:
        for data in (None, {}, {"forms": 3}, {"forms": {"var": "x", "forms": {"a": {"value": 0}}}},
                     {"forms": {"var": "x", "default": "zz", "forms": {"a": {"value": 0}, "b": {"value": 1}}}}):
            self.assertIsNone(mc.parse_forms(data))


class SakuraCatalogTests(unittest.TestCase):
    def test_form_moves_are_split(self) -> None:
        m = by_key(sakura())
        expect = {
            "sp_hadou": ("normal", "214+P"), "sp_hadou@dark": ("dark", "236+P"),
            "sp_shouou": ("normal", "236+P"), "sp_shouou@dark": ("dark", "623+P"),
            "sp_jshouou": ("normal", "air 236+P"), "sp_jshouou@dark": ("dark", "air 623+P"),
            "sp_jhadou": ("normal", "air 214+P"), "sp_jhadou@dark": ("dark", "air 236+P"),
            "sp_midare": ("normal", "236+PP"), "sp_midare@dark": ("dark", "236+KK"),
        }
        for key, (form, cmd) in expect.items():
            self.assertIn(key, m)
            self.assertEqual((m[key].form, m[key].command), (form, cmd), key)

    def test_form_only_moves_keep_their_key(self) -> None:
        m = by_key(sakura())
        self.assertEqual((m["sp_shinkuu"].form, m["sp_shinkuu"].command), ("normal", "214+PP"))
        self.assertEqual((m["sp_dshinkuu"].form, m["sp_dshinkuu"].command), ("dark", "236+PP"))
        self.assertEqual(m["sp_ashura_f"].form, "dark")
        self.assertEqual(m["sp_shungoku"].form, "dark")  # the dark form's hyper: the normal form never reads its input
        self.assertNotIn("sp_shinkuu@dark", m)
        self.assertNotIn("sp_dshinkuu@dark", m)

    def test_shared_moves_stay_single(self) -> None:
        m = by_key(sakura())
        for key in ("sp_shunpu", "sp_jshunpu", "sp_haru", "sp_dark", "sp_chouhatsu", "sp_snapback"):
            self.assertIn(key, m)
            self.assertIsNone(m[key].form, key)
            self.assertNotIn(key + "@dark", m)

    def test_every_form_move_has_a_label(self) -> None:
        for mv in sakura().moves:
            self.assertEqual(bool(mv.form), bool(mv.form_label), mv.key)
        self.assertEqual(by_key(sakura())["sp_hadou@dark"].form_label, "Dark Sakura")

    def test_hadouken_states_and_hits_differ_by_form(self) -> None:
        m = by_key(sakura())
        n, d = m["sp_hadou"], m["sp_hadou@dark"]
        self.assertEqual([s.ref for s in n.states if not s.effect], [(21, 17), (21, 18), (21, 19), (21, 20)])
        self.assertEqual([s.ref for s in d.states if not s.effect], [(21, 45), (21, 46), (21, 47), (21, 48)])
        self.assertEqual([h.atck_no for h in n.hits if not h.effect][:2], [0x44, 0x46])
        self.assertEqual([h.atck_no for h in d.hits if not h.effect][:2], [0x6D, 0x6E])
        # the shot she throws is a different effect
        self.assertIn("shl22_00_shot_fly", [f for s in n.states if s.effect for f in s.funcs])
        self.assertIn("shl22_00_fire_fly", [f for s in d.states if s.effect for f in s.funcs])

    def test_dark_shinkuu_is_not_midare(self) -> None:
        m = by_key(sakura())
        self.assertNotEqual([s.ref for s in m["sp_dshinkuu"].states], [s.ref for s in m["sp_midare@dark"].states])

    def test_no_forms_without_the_block(self) -> None:
        cat = mc.build_catalog(REPO, SAKURA, overrides={})
        self.assertIsNone(cat.forms)
        self.assertTrue(all(mv.form is None for mv in cat.moves))
        self.assertTrue(all("@" not in mv.key for mv in cat.moves))

    def test_other_characters_have_no_forms(self) -> None:
        for cid in (0x00, 0x05):
            cat = mc.build_catalog(REPO, cid)
            self.assertIsNone(cat.forms)
            self.assertTrue(all(mv.form is None and "@" not in mv.key for mv in cat.moves), cid)

    def test_override_can_tag_a_move(self) -> None:
        data = {**mc.load_overrides(SAKURA)}
        data["moves"] = {**data["moves"], "sp_haru": {"form": "dark"}}
        cat = mc.build_catalog(REPO, SAKURA, overrides=data)
        haru = by_key(cat)["sp_haru"]
        self.assertEqual((haru.form, haru.form_label), ("dark", "Dark Sakura"))


if __name__ == "__main__":
    unittest.main()
