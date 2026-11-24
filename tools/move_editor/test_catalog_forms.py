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


SPIDER = 0x0C


def _routine_move(cond: str, body: str = "") -> mc.MoveEntry:
    """A move whose one routine sets a variable in both branches of `if( cond )` and plays the state it names (or runs `body`)."""
    body = body or (
        f"\tif( {cond} ){{\n"
        "\t\tno = 7 ;\n"
        "\t} else {\n"
        "\t\tno = 9 ;\n"
        "\t}\n"
        "\tpl_char_set( pl_w, Char_Special, no ) ;\n"
    )
    text = "static void sp_thing( PLAYER_WORK *pl_w )\n{\n\tUint8 no ;\n\n" + body + "}\n"
    src = mc._src_from_text(text)
    defs = mc._parse_defs(REPO, SPIDER)
    return mc._derive_move("sp_thing", ["sp_thing"], src, defs, [0], ("236+P", set(), False, False))


class GroundOrAirStatesTests(unittest.TestCase):
    """A move that starts on the ground or in the air has both animations: Spider-Man's Web Ball, `webball_init`
    (`src/s_pl0c.c:1494-1521`), plays `atck_level + 7` when `pl_w->pl_stance != STANCE_AIR` and `atck_level + 9` otherwise."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.webball = by_key(mc.build_catalog(REPO, SPIDER))["sp_webball"]

    def fighter(self, vkey: str, air) -> list:
        return [(s.group, s.anim, s.stance) for s in self.webball.states_for(vkey, air=air) if not s.effect]

    def effects(self, vkey: str, air) -> list:
        return [(s.group, s.anim) for s in self.webball.states_for(vkey, air=air) if s.effect]

    def test_each_stance_has_its_own_animation(self) -> None:
        self.assertEqual(self.fighter("LP", False), [(21, 7, "ground")])
        self.assertEqual(self.fighter("LP", True), [(21, 9, "air")])
        self.assertEqual(self.fighter("HP", False), [(21, 8, "ground")])
        self.assertEqual(self.fighter("HP", True), [(21, 10, "air")])

    def test_no_stance_gives_both(self) -> None:
        self.assertEqual(sorted(self.fighter("LP", None)), [(21, 7, "ground"), (21, 9, "air")])
        self.assertEqual(sorted(self.fighter("HP", None)), [(21, 8, "ground"), (21, 10, "air")])

    def test_each_stance_spawns_its_own_ball(self) -> None:
        # `webball_shot` (`src/s_pl0c.c:1531-1549`) spawns the ball with `air` 0 on the ground (`init` keeps STANCE_STAND, :1500)
        # and 1 in the air; the ball's type picks its animations (`src/shl0c_00.c:78-94`, `:187`): 23,2 on the ground, 23,4 in
        # the air. 23,5 (the air ball landing, `:133-138`) stays in both: the walk does not decide `ew->type`.
        want = {None: [(23, 5), (0, 0), (23, 2), (23, 4)], False: [(23, 5), (0, 0), (23, 2)], True: [(23, 5), (0, 0), (23, 4)]}
        for vkey in ("LP", "HP"):
            for air, states in want.items():
                with self.subTest(vkey=vkey, air=air):
                    self.assertEqual(self.effects(vkey, air), states)

    def test_a_stance_branch_gives_two_states(self) -> None:
        for cond in ("pl_w->pl_stance != STANCE_AIR", "STANCE_AIR != pl_w->pl_stance"):
            with self.subTest(cond=cond):
                m = _routine_move(cond)
                self.assertEqual(sorted((s.group, s.anim, s.stance) for s in m.states_for("*")), [(21, 7, "ground"), (21, 9, "air")])
                self.assertEqual([(s.group, s.anim) for s in m.states_for("*", air=False)], [(21, 7)])
                self.assertEqual([(s.group, s.anim) for s in m.states_for("*", air=True)], [(21, 9)])
        m = _routine_move("pl_w->pl_stance == STANCE_AIR")
        self.assertEqual([(s.group, s.anim) for s in m.states_for("*", air=False)], [(21, 9)])
        self.assertEqual([(s.group, s.anim) for s in m.states_for("*", air=True)], [(21, 7)])

    def test_an_else_statement_on_the_closing_line_ends_the_branch(self) -> None:
        # `kaze_init` (`src/s_pl15.c:1071-1078`): `} else stmt ;` is the whole else branch, and the state after it plays in both stances
        body = (
            "\tif( pl_w->pl_stance != STANCE_AIR ){\n"
            "\t\tpl_w->pos.y = pl_w->ground_y ;\n"
            "\t} else pl_w->spd.y = 0.0f ;\n"
            "\tpl_char_set( pl_w, Char_Special, 6 ) ;\n"
        )
        m = _routine_move("", body)
        self.assertEqual([(s.group, s.anim, s.stance) for s in m.states], [(21, 6, "")])

    def test_a_state_the_other_walk_cannot_read_keeps_no_stance(self) -> None:
        # `fang_init` (`src/s_pl0e.c:927-937`): the ground branch sets `no` in a chained assignment the walk cannot read, so the walk
        # that starts on the ground never knows its state, and the air state is not taken for the air start's alone
        body = (
            "\tif( pl_w->pl_stance != STANCE_AIR ){\n"
            "\t\tno = pl_w->pl_stance = STANCE_STAND ;\n"
            "\t} else {\n"
            "\t\tno = 2 ;\n"
            "\t}\n"
            "\tpl_char_set( pl_w, Char_Special, no ) ;\n"
        )
        m = _routine_move("", body)
        self.assertEqual([(s.group, s.anim, s.stance) for s in m.states], [(21, 2, "")])

    def test_a_stance_assigned_in_a_decided_branch_is_kept(self) -> None:
        # `judgement_init` (`src/s_pl35.c:1397-1400`) sets STANCE_STAND in the ground branch: a later test is still decided.
        # An assignment under another condition leaves the stance unknown, and the later test is walked both ways.
        tail = (
            "\tif( pl_w->pl_stance == STANCE_AIR ){\n"
            "\t\tpl_char_set( pl_w, Char_Special, 9 ) ;\n"
            "\t} else {\n"
            "\t\tpl_char_set( pl_w, Char_Special, 7 ) ;\n"
            "\t}\n"
        )
        direct = "\tif( pl_w->pl_stance != STANCE_AIR ){\n\t\tpl_w->pl_stance = STANCE_STAND ;\n\t}\n"
        nested = "\tif( pl_w->pl_stance != STANCE_AIR ){\n\t\tif( pl_w->timer0 ){\n\t\t\tpl_w->pl_stance = STANCE_STAND ;\n\t\t}\n\t}\n"
        m = _routine_move("", direct + tail)
        self.assertEqual(sorted((s.group, s.anim, s.stance) for s in m.states), [(21, 7, "ground"), (21, 9, "air")])
        m = _routine_move("", nested + tail)
        self.assertEqual(sorted((s.group, s.anim, s.stance) for s in m.states), [(21, 7, "ground"), (21, 9, "")])

    def test_a_stance_ternary_picks_its_branch(self) -> None:
        # `judgement_move` (`src/s_pl35.c:1444`): the walk of both branches cannot read the state, each stance's walk reads its own
        body = "\tpl_char_set( pl_w, Char_Special, pl_w->pl_stance == STANCE_AIR ? 16 : 14 ) ;\n"
        m = _routine_move("", body)
        self.assertEqual(sorted((s.group, s.anim, s.stance) for s in m.states), [(21, 14, "ground"), (21, 16, "air")])
        # any other condition: no state, as before
        m = _routine_move("", "\tpl_char_set( pl_w, Char_Special, pl_w->timer0 ? 16 : 14 ) ;\n")
        self.assertEqual(m.states, [])

    def test_another_condition_keeps_todays_result(self) -> None:
        # the walk does not decide `if( pl_w->timer0 )`: the later assignment wins, as before
        m = _routine_move("pl_w->timer0")
        self.assertEqual([(s.group, s.anim, s.stance) for s in m.states], [(21, 9, "")])
        for air in (None, False, True):
            self.assertEqual([(s.group, s.anim) for s in m.states_for("*", air=air)], [(21, 9)])


if __name__ == "__main__":
    unittest.main()
