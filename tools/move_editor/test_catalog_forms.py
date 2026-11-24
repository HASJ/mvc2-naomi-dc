"""Tests of the character forms in the move catalog: Sakura's normal and dark form (`obj_flag`).

Run from tools/:  python -m unittest move_editor.test_catalog_forms
"""

from __future__ import annotations

import sys
import unittest
from pathlib import Path
from unittest import mock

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
        # the air. 23,5 (the air ball landing, `:133-138`) stays in both: the walk does not decide `ew->type`. The flight
        # animation `no + 1` with `no = ew->type * 2` (`:78,94`), 23,1 on the ground and 23,3 in the air, reads since task 4.5c
        # stores an assignment that only the spawn's pinned type gives (`FunctionWalker._assigned_value`).
        want = {
            None: [(23, 1), (23, 3), (23, 5), (0, 0), (23, 2), (23, 4)],
            False: [(23, 1), (23, 5), (0, 0), (23, 2)],
            True: [(23, 3), (23, 5), (0, 0), (23, 4)],
        }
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


def _file_move(body: str, commands: str = "") -> mc.MoveEntry:
    """The move `sp_thing` (type 5) of a file that holds `commands` (`com_*` arrays and their check routines) and `body`."""
    src = mc._src_from_text(commands + body)
    defs = mc._parse_defs(REPO, SPIDER)
    return mc._derive_move("sp_thing", ["sp_thing"], src, defs, [5], ("236+P", set(), False, False))


_JMP_ROOT = (
    "static void g_init( PLAYER_WORK *pl_w )\n{\n\tpl_w->routine_3 ++ ;\n\tpl_char_set( pl_w, Char_Special, 0 ) ;\n}\n"
    "static void a_init( PLAYER_WORK *pl_w )\n{\n\tpl_w->routine_3 ++ ;\n\tpl_char_set( pl_w, Char_Special, 2 ) ;\n}\n"
    "static void a_land( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 4 ) ;\n}\n"
    "static void gnd( PLAYER_WORK *pl_w )\n{\n\tstatic void ( *gnd_jmp[])( PLAYER_WORK *pl_w ) = {\n\t\tg_init,\n\t} ;\n\n"
    "\tgnd_jmp[pl_w->routine_3]( pl_w ) ;\n}\n"
    "static void air( PLAYER_WORK *pl_w )\n{\n\tstatic void ( *air_jmp[])( PLAYER_WORK *pl_w ) = {\n\t\ta_init, a_land,\n\t} ;\n\n"
    "\tair_jmp[pl_w->routine_3]( pl_w ) ;\n}\n"
    "static void sp_thing( PLAYER_WORK *pl_w )\n{\n\tstatic void ( *thing_jmp[])( PLAYER_WORK *pl_w ) = {\n\t\tgnd, air,\n\t} ;\n\n"
    "{pre}\tthing_jmp[pl_w->routine_2]( pl_w ) ;\n}\n"
)


def _checks(ground: str, air: str) -> str:
    """A ground command and an air command of type 5, whose check routines set `routine_2` to `ground` and `air`."""
    return (
        "static Uint16 com_a[] = { 3, COM_GROUND, 5, 0, KEY_DOWN, KEY_FORWARD, KEY_PUNCH } ;\n"
        "static Uint16 com_b[] = { 3, COM_AIR, 5, 0, KEY_DOWN, KEY_FORWARD, KEY_PUNCH } ;\n"
        "static Uint8 a_ck( PLAYER_WORK *pl_w )\n{\n"
        "\tif( !com_nml_ck( pl_w, com_a, &pl_w->com_w0 ) ) return 0 ;\n"
        f"\tpl_w->routine_2 = pl_w->routine_3 = {ground} ;\n\treturn 1 ;\n}}\n"
        "static Uint8 b_ck( PLAYER_WORK *pl_w )\n{\n"
        "\tif( !com_nml_ck( pl_w, com_b, &pl_w->com_w1 ) ) return 0 ;\n"
        f"\tpl_w->routine_2 = {air} ;\n\tpl_w->routine_3 = 0 ;\n\treturn 1 ;\n}}\n"
    )


class StartRoutineStatesTests(unittest.TestCase):
    """A move whose start picks its routine by `routine_2` or by a `switch` on the stance plays that routine's animations alone.

    Morrigan's Soul Fist: `soul_ck` sets `routine_2` 0 and `jsoul_ck` 1 (`src/s_pl03.c:152,170`), and `sp_soul` runs
    `sp_soul_jmp[pl_w->routine_2]` (`:1442-1446`). Doom's Plasma Beam: `sp_plasma` sets `routine_2 = 1` in the air before
    `plasma_jmp[pl_w->routine_2]` (`src/s_pl0f.c:1383-1388`). Mega Man's Mega Buster: `buster_stand_init` switches on the stance
    (`src/s_pl1c.c:1969-1978`) to the crouching (21,1) and air (21,2) routines; standing it plays 21,0 (`:1990`)."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.soul = by_key(mc.build_catalog(REPO, 0x03))["sp_soul"]
        cls.plasma = by_key(mc.build_catalog(REPO, 0x0F))["sp_plasma"]
        cls.buster = by_key(mc.build_catalog(REPO, 0x1C))["sp_buster"]

    @staticmethod
    def fighter(m: mc.MoveEntry, vkey: str, air) -> list:
        return [(s.group, s.anim) for s in m.states_for(vkey, air=air) if not s.effect]

    def test_the_soul_fist_plays_its_stance_routine(self) -> None:
        for vkey, ground, air in (("LP", [(21, 0)], [(21, 2), (21, 4)]), ("HP", [(21, 1)], [(21, 3), (21, 4)])):
            with self.subTest(vkey=vkey):
                self.assertEqual(self.fighter(self.soul, vkey, False), ground)
                self.assertEqual(self.fighter(self.soul, vkey, True), air)

    def test_the_plasma_beam_plays_its_stance_routine(self) -> None:
        for vkey in ("LP", "HP"):
            with self.subTest(vkey=vkey):
                self.assertEqual(self.fighter(self.plasma, vkey, False), [(21, 0)])
                self.assertEqual(self.fighter(self.plasma, vkey, True), [(21, 1), (21, 2)])

    def test_the_buster_plays_its_stance_routine(self) -> None:
        for vkey in [v.key for v in self.buster.versions] or ["*"]:
            with self.subTest(vkey=vkey):
                self.assertEqual(self.fighter(self.buster, vkey, False), [(21, 0)])
                self.assertEqual(self.fighter(self.buster, vkey, True), [(21, 2)])
                self.assertIn((21, 1, "crouch"), [(s.group, s.anim, s.stance) for s in self.buster.states_for(vkey)])

    def test_the_check_sets_the_routine(self) -> None:
        m = _file_move(_JMP_ROOT.replace("{pre}", ""), _checks("0", "1"))
        self.assertEqual(sorted((s.group, s.anim, s.stance) for s in m.states), [(21, 0, "ground"), (21, 2, "air"), (21, 4, "air")])

    def test_the_move_sets_the_routine_in_the_air(self) -> None:
        pre = "\tif( pl_w->pl_stance == STANCE_AIR ) pl_w->routine_2 = 1 ;\n"
        checks = _checks("0", "0").replace("COM_GROUND", "0").replace("COM_AIR", "0")
        m = _file_move(_JMP_ROOT.replace("{pre}", pre), checks)
        self.assertEqual(sorted((s.group, s.anim, s.stance) for s in m.states), [(21, 0, "ground"), (21, 2, "air"), (21, 4, "air")])

    def test_a_switch_on_the_stance_takes_its_case(self) -> None:
        body = (
            "static void sp_thing( PLAYER_WORK *pl_w )\n{\n"
            "\tswitch( pl_w->pl_stance ){\n"
            "\tcase STANCE_CROUCH :\n\t\tpl_char_set( pl_w, Char_Special, 1 ) ;\n\t\treturn ;\n"
            "\tcase STANCE_AIR :\n\t\tpl_char_set( pl_w, Char_Special, 2 ) ;\n\t\treturn ;\n"
            "\t}\n"
            "\tpl_char_set( pl_w, Char_Special, 0 ) ;\n}\n"
        )
        m = _file_move(body)
        self.assertEqual(sorted((s.group, s.anim, s.stance) for s in m.states), [(21, 0, "ground"), (21, 1, "crouch"), (21, 2, "air")])
        self.assertEqual([(s.group, s.anim) for s in m.states_for("*", air=False)], [(21, 0)])
        self.assertEqual([(s.group, s.anim) for s in m.states_for("*", air=True)], [(21, 2)])
        # a break ends the case and the walk goes on after the switch: the air start plays 21,2 and then 21,0, so 21,0 is played by
        # the standing and the air start and belongs to no stance (a `break` read as a `return` would tag it "ground")
        m = _file_move(body.replace("\t\treturn ;\n\t}\n\tpl_char_set", "\t\tbreak ;\n\t}\n\tpl_char_set"))
        self.assertEqual(sorted((s.group, s.anim, s.stance) for s in m.states), [(21, 0, ""), (21, 1, "crouch"), (21, 2, "air")])
        self.assertEqual(sorted((s.group, s.anim) for s in m.states_for("*", air=True)), [(21, 0), (21, 2)])

    def test_a_routine_counter_keeps_todays_states(self) -> None:
        # `routine_2` counts the move's phases (`shienbu_init`, `src/s_pl14.c:1335`): the start's value says nothing of the routine
        root = _JMP_ROOT.replace("{pre}", "").replace("\tpl_w->routine_3 ++ ;\n\tpl_char_set( pl_w, Char_Special, 2 )", "\tpl_w->routine_2 ++ ;\n\tpl_char_set( pl_w, Char_Special, 2 )")
        m = _file_move(root, _checks("0", "1"))
        self.assertEqual(sorted((s.group, s.anim, s.stance) for s in m.states), [(21, 0, ""), (21, 2, ""), (21, 4, "")])

    def test_a_value_the_check_does_not_name_keeps_todays_states(self) -> None:
        m = _file_move(_JMP_ROOT.replace("{pre}", ""), _checks("0", "pl_w->timer0"))
        self.assertEqual(sorted((s.group, s.anim, s.stance) for s in m.states), [(21, 0, ""), (21, 2, ""), (21, 4, "")])

    def test_the_ground_soul_fist_has_its_own_shot(self) -> None:
        # `soul_move` spawns the ground fist in an `if` condition (`src/s_pl03.c:1483`); the shot plays 21,11 (`src/shl03_00.c`)
        for vkey in ("LP", "HP"):
            with self.subTest(vkey=vkey):
                shots = [(s.group, s.anim) for s in self.soul.states_for(vkey, air=False) if s.effect]
                self.assertIn((21, 11), shots)
                self.assertNotIn((21, 13), shots)

    def test_the_spawn_an_if_condition_runs(self) -> None:
        for cond, name in (
            ("shl03_00_set( pl_w, 0, 0 )", "shl03_00"),  # src/s_pl03.c:1483
            ("!shl0f_00_set( pl_w, 0, 0 )", "shl0f_00"),  # src/s_pl0f.c:1843
            ("!( pl_w->ef_w = shl15_02_set( pl_w, 0 ) )", "shl15_02"),  # src/s_pl15.c:1402
            ("( pl_w->ef_w = shl14_02_set( pl_w, pl_w->type ) ) == 0", "shl14_02"),  # src/s_pl14.c:1845
            ("ew = shl04_00_set( pl_w, 0 )", "shl04_00"),  # src/s_pl04.c:1264
            ("vs_sys_work.vs_end_flag && pls24_00_set( pl_w, 1 )", None),  # src/s_pl24.c:936: runs only when the flag is set
            ("shl03_00_set( pl_w, 0, 0 ) + f( x )", None),  # a shape the reader does not know
        ):
            with self.subTest(cond=cond):
                m = csrc.cond_spawn(cond)
                self.assertEqual(m.group(1) if m else None, name)

    def test_every_walk_reads_a_spawn_in_a_condition(self) -> None:
        # the call in the condition runs whenever the `if` is reached, whatever the walk's stance or start (task 4.5b item 1)
        text = "static void g_init( PLAYER_WORK *pl_w )\n{\n\tif( shl05_00_set( pl_w, 0 ) ){\n\t\tpl_w->timer0 = 1 ;\n\t}\n}\n"
        fn = mc._src_from_text(text).funcs["g_init"]
        defs = mc._parse_defs(REPO, SPIDER).values
        for kw in ({"stance": "ground", "start": {"routine_2": 0}}, {"stance": "ground"}, {}):
            with self.subTest(kw=kw):
                events = csrc.FunctionWalker(defs, [(0, 0)], **kw).walk(fn)
                self.assertEqual([e.name for e in events if e.kind == "spawn"], ["shl05_00_set"])

    def test_without_the_readers_the_states_are_todays(self) -> None:
        # the check's value unread (`_start_routine_2` gives nothing) and the switch undecided: the Soul Fist and the Buster
        # keep every state with no stance, as before
        with mock.patch.object(mc, "_start_routine_2", return_value={}), mock.patch.object(csrc, "_stance_switch_skips", return_value=None):
            soul = by_key(mc.build_catalog(REPO, 0x03))["sp_soul"]
            buster = by_key(mc.build_catalog(REPO, 0x1C))["sp_buster"]
        self.assertEqual([(s.group, s.anim, s.stance) for s in soul.states_for("LP") if not s.effect], [(21, 0, ""), (21, 2, ""), (21, 4, "")])
        self.assertEqual([(s.group, s.anim, s.stance) for s in buster.states_for("LP") if not s.effect], [(21, 0, ""), (21, 1, ""), (21, 2, "")])


class ConditionSpawnTests(unittest.TestCase):
    """Task 4.5b item 1: the shot a routine spawns in an `if` condition is read in every walk, and only when the walk reads
    the call's arguments."""

    def _spawns(self, body: str, **kw) -> list:
        text = "static void g_init( PLAYER_WORK *pl_w )\n{\n" + body + "}\n"
        defs = mc._parse_defs(REPO, SPIDER).values
        events = csrc.FunctionWalker(defs, [(0, 0), (1, 0)], **kw).walk(mc._src_from_text(text).funcs["g_init"])
        return [(e.name, e.ver, e.args) for e in events if e.kind == "spawn"]

    def test_the_grenade_launcher_has_its_shot(self) -> None:
        # `grenade_init` spawns the grenade in `if( shl11_02_set( pl_w, 0, 0 ) )` (`src/s_pl11.c:1766`) with no stance test
        # before it; the shot plays 23,20 (`src/shl11_02.c`)
        grenade = by_key(mc.build_catalog(REPO, 0x11))["sp_grenade"]
        for vkey in ("LP", "HP"):
            with self.subTest(vkey=vkey):
                shots = [(s.group, s.anim) for s in grenade.states_for(vkey) if s.effect]
                self.assertIn((23, 20), shots)

    def test_the_vodka_fire_has_its_breath(self) -> None:
        # `vodka_move` spawns the breath in `if( !shl01_01_set( pl_w ) )` (`src/s_pl01.c:3856`); the breath plays 20,1
        # (`src/shl01_01.c:63`)
        vodka = by_key(mc.build_catalog(REPO, 0x01))["sp_vodka"]
        self.assertIn((20, 1), [(s.group, s.anim) for s in vodka.states_for("LP") if s.effect])

    def test_an_argument_the_routine_steps_gives_no_shot(self) -> None:
        # `magic_shot` spawns `shl04_01_set( pl_w, pl_w->timer0 )` in the branch of `if( ++ pl_w->timer0 >= 4 )` that runs for
        # 1 to 3 (`src/s_pl04.c:1508,1523`); the walk does not follow `++`, so it reads no type and adds no shot. The Royal
        # Judgement's 21,19 and 21,20 (`shl04_01_set( pl_w, 0 )`, type 0, `src/shl04_01.c:98`) stay out of Pharaoh Magic.
        magic = by_key(mc.build_catalog(REPO, 0x04))["sp_magic"]
        anims = {(s.group, s.anim) for s in magic.states if s.effect}
        self.assertNotIn((21, 19), anims)
        self.assertNotIn((21, 20), anims)
        self.assertEqual(self._spawns("\tpl_w->timer0 = 0 ;\n\tif( ++ pl_w->timer0 >= 4 ) return ;\n\tif( ew = shl04_01_set( pl_w, pl_w->timer0 ) ) f( ew ) ;\n"), [])

    def test_an_argument_the_walk_cannot_read_gives_no_shot(self) -> None:
        self.assertEqual(self._spawns("\tif( shl05_00_set( pl_w, height ) ) f( ) ;\n"), [])
        self.assertEqual(
            self._spawns("\tif( shl05_00_set( pl_w, pl_w->atck_level ) ) f( ) ;\n"),
            [("shl05_00_set", (0, 0), (0,)), ("shl05_00_set", (1, 0), (1,))],
        )

    def test_a_statement_spawn_with_an_unread_argument_is_as_before(self) -> None:
        # only the condition spawn needs its arguments; a statement keeps its event with no arguments
        self.assertEqual(self._spawns("\tshl05_00_set( pl_w, height ) ;\n"), [("shl05_00_set", (0, 0), ()), ("shl05_00_set", (1, 0), ())])

    def test_without_the_condition_reader_the_states_are_todays(self) -> None:
        with mock.patch.object(csrc, "cond_spawn", return_value=None):
            grenade = by_key(mc.build_catalog(REPO, 0x11))["sp_grenade"]
        self.assertNotIn((23, 20), [(s.group, s.anim) for s in grenade.states_for("LP") if s.effect])

class ShotSwitchTests(unittest.TestCase):
    """Task 4.5b item 2: a shot walked for the type its spawn gives takes the case of its `switch( ew->type )` and reads its
    own `static` tables; `pl_char_set2` gives a state only when it starts at frame 0."""

    def _chars(self, body: str, extra=None, form=None, tables=False) -> list:
        text = "static void g_init( PLAYER_WORK *ew )\n{\n" + body + "}\n"
        defs = mc._parse_defs(REPO, SAKURA).values
        events = csrc.FunctionWalker(defs, [(0, 0)], extra, form).walk(mc._src_from_text(text).funcs["g_init"])
        return [(e.group, e.value) for e in events if e.kind == "char"]

    SW = (
        "\tstatic Uint8 tbl[] = { 6, 8, 28 } ;\n\tUint8 no ;\n"
        "\tswitch( ew->type ){\n\tcase 0:\n\t\tno = 0 ;\n\t\tif( !ew->disp_dir ) ew->pos.x = 1 ;\n\t\tbreak ;\n"
        "\tcase 1:\n\t\tno = 1 ;\n\t\tbreak ;\n\tdefault:\n\t\tno = 2 ;\n\t\tbreak ;\n\t}\n"
        "\tpl_char_set( ew, 23, tbl[no] ) ;\n"
    )

    def test_the_sakura_hadouken_shots_play_their_attacking_animation(self) -> None:
        moves = by_key(sakura())
        for key, anim in (("sp_hadou", 6), ("sp_jhadou", 8)):
            for vkey in ("LP", "HP"):
                with self.subTest(key=key, vkey=vkey):
                    self.assertIn((23, anim), [(s.group, s.anim) for s in moves[key].states_for(vkey) if s.effect])

    def test_a_switch_on_the_pinned_type_takes_its_case(self) -> None:
        self.assertEqual(self._chars(self.SW, {"type": [0]}), [(23, 6)])
        self.assertEqual(self._chars(self.SW, {"type": [1]}), [(23, 8)])
        self.assertEqual(self._chars(self.SW, {"type": [5]}), [(23, 28)])  # default

    def test_a_switch_the_walk_does_not_pin_is_walked_as_before(self) -> None:
        # two types in one walk, or no type at all: every case runs, `no` keeps the last value, and with no pinned value the
        # function's table is not read
        self.assertEqual(set(self._chars(self.SW, {"type": [0, 1]})), {(23, 28)})  # one event per combo
        self.assertEqual(self._chars(self.SW), [])

    def test_a_switch_the_reader_does_not_understand_is_walked_as_before(self) -> None:
        for bad in (
            self.SW.replace("\t\tno = 1 ;\n", "\t\tno = 1 ; {\n\t\t}\n"),  # a brace inside
            self.SW.replace("case 1:", "case k:"),  # a label it cannot evaluate
            self.SW.replace("\t\tno = 0 ;\n", "\t\tno = 0 ;\n\t\tif( ew->x ) break ;\n"),  # a conditional break in the taken case
        ):
            with self.subTest(bad=bad):
                self.assertEqual(self._chars(bad, {"type": [0]}), [(23, 28)])

    def test_pl_char_set2_counts_only_from_frame_zero(self) -> None:
        self.assertEqual(self._chars("\tpl_char_set2( ew, 23, 3, 0 ) ;\n"), [(23, 3)])
        self.assertEqual(self._chars("\tpl_char_set2( ew, 23, 3, ew->dir / 2 ) ;\n"), [])  # Spiral, `src/shl31_00.c:164`
        self.assertEqual(self._chars("\tpl_char_set2( ew, 23, 3, 12 ) ;\n"), [])

    def test_without_the_switch_reader_the_states_are_todays(self) -> None:
        with mock.patch.object(csrc, "_value_switch_skips", return_value=(set(), None)):
            hadou = by_key(mc.build_catalog(REPO, SAKURA))["sp_hadou"]
        self.assertNotIn((23, 6), [(s.group, s.anim) for s in hadou.states_for("LP") if s.effect])

class UnreadCommandTests(unittest.TestCase):
    """Task 4.5b item 3 (finding R8, cause 2): a `static` command array that no line names but its own definition is read by
    no checker, so no input starts its move through it (`com_chouhatsu`, `src/s_pl08.c:53`; `com_jburaiken`,
    `src/s_pl23.c:66`; `com_slash`, `src/s_pl39.c:45`)."""

    TEXT = (
        "static Uint16 com_a[] = { 3, COM_GROUND, 5, 0, KEY_DOWN, KEY_PUNCH } ;\n"
        "static Uint16 com_b[] = { 3, COM_GROUND, 6, 0, KEY_DOWN, KEY_KICK } ;\n"
        "static Uint8 a_ck( PLAYER_WORK *pl_w )\n{\n\tif( !com_nml_ck( pl_w, com_a, &pl_w->com_w0 ) ) return 0 ;\n\treturn 1 ;\n}\n"
    )

    def _names(self, text: str, with_funcs: bool = True) -> list:
        src = mc._src_from_text(text)
        defs = mc._parse_defs(REPO, SAKURA)
        return [c.name for c in mc.parse_command_infos(src.stripped, defs, src.funcs if with_funcs else None)]

    def test_an_array_nothing_names_is_no_command(self) -> None:
        self.assertEqual(self._names(self.TEXT), ["com_a"])

    def test_an_array_named_elsewhere_or_not_static_stays(self) -> None:
        self.assertEqual(self._names(self.TEXT + "static Uint16 *tbl[] = { com_b } ;\n"), ["com_a", "com_b"])
        self.assertEqual(self._names(self.TEXT.replace("static Uint16 com_b", "Uint16 com_b")), ["com_a", "com_b"])
        self.assertEqual(self._names(self.TEXT, with_funcs=False), ["com_a", "com_b"])  # nothing to tell a reader by

    def test_the_unread_arrays_of_the_game_give_no_command(self) -> None:
        for cid, name in ((0x08, "com_chouhatsu"), (0x23, "com_jburaiken"), (0x39, "com_slash"), (0x1B, "com_shichisei")):
            with self.subTest(char=f"{cid:02x}", name=name):
                src = mc._load_src(REPO / "src" / f"s_pl{cid:02x}.c")
                names = [c.name for c in mc.parse_command_infos(src.stripped, mc._parse_defs(REPO, cid), src.funcs)]
                self.assertNotIn(name, names)
                self.assertTrue(names)

class SpTypeBranchStateTests(unittest.TestCase):
    """Task 4.5b item 4 (finding R9, cause E): a state set under a `pl_sp_type` test that is false for the move walked belongs
    to the other move that shares the routine. Gambit's `slash_init` sets 21:14 only for `pl28_sp_slash2`
    (`src/s_pl28.c:1335-1350`), so Cajun Slash (`pl28_sp_slash`, the entry's command) has no 21:14."""

    TEXT = (
        "static void g_init( PLAYER_WORK *pl_w )\n{\n"
        "\tif( pl_w->pl_sp_type == 8 ){\n\t\tpl_char_set( pl_w, 21, 14 ) ;\n\t} else {\n\t\tpl_char_set( pl_w, 21, 12 ) ;\n\t}\n"
        "\tif( pl_w->pl_sp_type == pl_w->x ) pl_char_set( pl_w, 21, 20 ) ;\n"
        "}\n"
    )

    def _chars(self, sp_type) -> set:
        defs = mc._parse_defs(REPO, SAKURA).values
        events = csrc.FunctionWalker(defs, [(0, 0)], sp_type=sp_type).walk(_fn(self.TEXT))
        return {(e.group, e.value) for e in events if e.kind == "char"}

    def test_the_branch_of_the_move_walked_is_taken(self) -> None:
        self.assertEqual(self._chars(3), {(21, 12), (21, 20)})  # the unknown test keeps its state
        self.assertEqual(self._chars(8), {(21, 14), (21, 20)})

    def test_without_a_move_type_both_branches_stay(self) -> None:
        self.assertEqual(self._chars(None), {(21, 12), (21, 14), (21, 20)})

    def test_gambits_cajun_slash_has_no_two_button_state(self) -> None:
        moves = by_key(mc.build_catalog(REPO, 0x28))
        for vkey in ("LP", "HP"):
            with self.subTest(vkey=vkey):
                self.assertNotIn((21, 14), [(s.group, s.anim) for s in moves["sp_slash"].states_for(vkey)])
        self.assertEqual([(s.group, s.anim) for s in moves["sp_slash"].states_for("LP")][0], (21, 12))

    def test_without_the_test_the_states_are_as_before(self) -> None:
        with mock.patch.object(csrc.FunctionWalker, "_guards_refuted", return_value=False):
            moves = by_key(mc.build_catalog(REPO, 0x28))
        self.assertIn((21, 14), [(s.group, s.anim) for s in moves["sp_slash"].states_for("LP")])

class TwinTypeCommandTests(unittest.TestCase):
    """Task 4.5b item 6 (finding R11, `2f:cmd_214_pp`): 214+P starts `pl2f_sp_elem_p`, which runs `sp_elem_k` as 214+K does
    (`src/s_pl2f.c:82,241,884`); the routine reads the button only to pick the element (`:1671-1674`). The entry takes the
    punch command as a second command of the same move."""

    K, P = ("214+K", {1}, True, False), ("214+P", {0}, True, False)

    def test_the_other_button_group_of_the_same_motion_joins(self) -> None:
        alts: list = []
        self.assertEqual(mc._twin_commands(self.K, [(10, self.K), (11, self.P)], alts, lambda t: False), ("214+K", {0, 1}, True, False))
        self.assertEqual(alts, ["214+P"])

    def test_a_compared_type_another_motion_or_kind_stays_apart(self) -> None:
        for other, compared in (
            (self.P, True),  # the file tests `pl_sp_type == ` that type (`src/s_pl1f.c:2110`)
            (("236+P", {0}, True, False), False),  # another motion
            (("214+P", {0}, False, False), False),  # not a hyper
            (("214+PP", {0}, True, False), False),  # the same button group
        ):
            with self.subTest(other=other, compared=compared):
                alts: list = []
                k = ("214+P", {0}, True, False) if other[0] == "214+PP" else self.K
                self.assertEqual(mc._twin_commands(k, [(10, k), (11, other)], alts, lambda t: compared), k)
                self.assertEqual(alts, [])

    def test_the_game_entries(self) -> None:
        elem = by_key(mc.build_catalog(REPO, 0x2F))["sp_elem_k"]
        self.assertEqual((elem.command, elem.alt_commands), ("214+K", ["214+P"]))
        # B.B. Hood's kick Cheer & Fire and Gambit's jumping Cajun Explosion are tested by their routines: no second command
        self.assertEqual(by_key(mc.build_catalog(REPO, 0x1F))["sp_cheer"].alt_commands, [])
        self.assertEqual(by_key(mc.build_catalog(REPO, 0x28))["sp_explosion"].alt_commands, [])

    def test_a_compared_first_type_joins_nothing(self) -> None:
        # Task 4.5c item 4: the file tests the first command's own type, so the other type runs the `else` branch
        alts: list = []
        self.assertEqual(mc._twin_commands(self.P, [(1, self.P), (7, self.K)], alts, lambda t: t == 1), self.P)
        self.assertEqual(alts, [])

    def test_servbots_engo_kougeki_is_the_punch_command(self) -> None:
        # `sp_engo` sets the punch's pieces under `if( pl_w->pl_sp_type == pl3a_sp_engo )` and the kick's in its `else`
        # (`src/s_pl3a.c:1509-1515`): the kick is not a second command of the punch's row. The name is the command's own
        # comment, "Engo Kougeki, punch" (`src/s_pl3a.c:62`; the kick is "Engo Kougeki, kick", `:65`)
        engo = by_key(mc.build_catalog(REPO, 0x3A))["sp_engo"]
        self.assertEqual((engo.command, engo.alt_commands), ("214+P", []))
        self.assertEqual(engo.name, "Engo Kougeki, punch")


def _fn(text: str):
    return mc._src_from_text(text).funcs["g_init"]


class StanceHitTests(unittest.TestCase):
    """The hit row follows the stance where the routine sets it per stance, and the last value a routine gives `atck_no`
    before it plays the animation.

    Spider-Man's Web Ball: `webball_init` takes 54 on the ground and 57 in the air (`src/s_pl0c.c:1499-1521`). Sakura's air
    Hadouken: `jhadou_init` gives `atck_no` `atck_level + 68` and then `jhadou_atck_tbl[obj_flag][atck_level]` (78, 80) before
    `pl_char_set` (`src/s_pl22.c:1860,1870-1872`)."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.webball = by_key(mc.build_catalog(REPO, 0x0C))["sp_webball"]
        cls.jhadou = by_key(mc.build_catalog(REPO, 0x22))["sp_jhadou"]

    def test_the_web_ball_hit_follows_the_stance(self) -> None:
        for vkey, ground, air in (("LP", 54, 57), ("HP", 55, 58)):
            with self.subTest(vkey=vkey):
                self.assertEqual(self.webball.primary_hit(vkey, air=False), ground)
                self.assertEqual(self.webball.primary_hit(vkey, air=True), air)
                self.assertNotIn(air, [h.atck_no for h in self.webball.hits_for(vkey, air=False)])

    def test_the_air_hadouken_takes_its_table(self) -> None:
        for vkey, want, dead in (("LP", 78, 68), ("HP", 80, 69)):
            with self.subTest(vkey=vkey):
                self.assertEqual(self.jhadou.primary_hit(vkey), want)
                self.assertNotIn(dead, [h.atck_no for h in self.jhadou.hits_for(vkey) if not h.effect])  # the shot's own rows stay

    def test_a_value_given_again_before_the_animation_is_not_the_hit(self) -> None:
        fn = _fn("static void g_init( PLAYER_WORK *pl_w )\n{\n\tpl_w->atck_no = 5 ;\n\tHIT_RESET( pl_w ) ;\n\tpl_gauge_add( pl_w, 4 ) ;\n"
                 "\tpl_w->atck_no = 6 ;\n\tpl_char_set( pl_w, Char_Special, 0 ) ;\n}\n")
        self.assertEqual(mc._overwritten_atck(fn, set()), {fn.lines[1][0]})

    def test_a_shape_the_reader_does_not_know_keeps_both(self) -> None:
        for between in (
            "\tpl_char_set( pl_w, Char_Special, 1 ) ;\n",  # the first value plays an animation
            "\tif( pl_w->timer0 ){\n\t\tpl_w->timer1 = 1 ;\n\t}\n",  # a block between them
            "\tg_next( pl_w ) ;\n",  # a routine of the file, which may read it
            "\tshl05_00_set( pl_w, 0 ) ;\n",  # a shot, which may take it
        ):
            with self.subTest(between=between):
                fn = _fn("static void g_init( PLAYER_WORK *pl_w )\n{\n\tpl_w->atck_no = 5 ;\n" + between
                         + "\tpl_w->atck_no = 6 ;\n\tpl_char_set( pl_w, Char_Special, 0 ) ;\n}\n")
                self.assertEqual(mc._overwritten_atck(fn, {"g_next"}), set())
        # the second value under an `if`: the first stands when the condition is false
        fn = _fn("static void g_init( PLAYER_WORK *pl_w )\n{\n\tpl_w->atck_no = 5 ;\n\tif( pl_w->timer0 ) pl_w->atck_no = 6 ;\n"
                 "\tpl_char_set( pl_w, Char_Special, 0 ) ;\n}\n")
        self.assertEqual(mc._overwritten_atck(fn, set()), set())

    def test_without_the_readers_the_hits_are_todays(self) -> None:
        with mock.patch.object(mc, "_overwritten_atck", return_value=set()):
            jhadou = by_key(mc.build_catalog(REPO, 0x22))["sp_jhadou"]
        self.assertEqual(jhadou.primary_hit("LP"), 68)
        self.assertEqual(jhadou.primary_hit("HP"), 69)
        self.assertEqual(self.webball.primary_hit("LP"), 57)  # no stance given: every hit, the air one first as before


_ASSIST_HEAD = "void pl0c_sp_assist( PLAYER_WORK *pl_w )\n{\n\tpl_w->routine_2 = pl_w->routine_3 = pl_w->routine_1 = PL_NORM ;\n"


def _assist_src(body: str):
    return mc._src_from_text(_ASSIST_HEAD + body + "}\n")


class AssistStartTests(unittest.TestCase):
    """The stance an assist starts its move in (finding R3, item 3).

    `act_change_assist_move` sets `pl_w->pl_stance = STANCE_STAND ;` and calls the character's `plXX_sp_assist` (slot 18,
    `src/pl_main.c:1682,1690`). Spider-Man's gives every slot routine_2 `PL_NORM` (`src/s_pl0c.c:3036`); Hulk's gamma sets
    `pl_w->routine_2 = 1 ;` (`src/s_pl0d.c:2558`)."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.defs = mc._parse_defs(REPO, SPIDER)
        cls.swing = by_key(mc.build_catalog(REPO, SPIDER))["sp_swing"]

    def test_each_case_of_the_slot_switch(self) -> None:
        src = _assist_src(
            "\tswitch( pl_w->pl_personal ){\n\t\tcase 0:\n\t\t\tpl_w->timer0 = 1 ;\n\t\t\tbreak ;\n"
            "\t\tcase 1:\n\t\t\tpl_w->routine_2 = 1 ;\n\t\t\tbreak ;\n"
            "\t\tcase 2:\n\t\t\tpl_w->pl_stance = STANCE_AIR ;\n\t\t\tbreak ;\n\t}\n"
        )
        for personal, want in ((0, ("ground", 0)), (1, ("ground", 1)), (2, ("air", 0))):
            with self.subTest(personal=personal):
                self.assertEqual(mc.assist_start(src, self.defs, SPIDER, personal), want)

    def test_a_shape_the_reader_does_not_know_gives_none(self) -> None:
        for body in (
            "\tif( pl_w->timer0 ) pl_w->routine_2 = 1 ;\n",  # under an `if`
            "\tpl_w->pl_stance = pl_w->timer0 ;\n",  # a stance it does not name
            "\tswitch( pl_w->pl_personal ){\n\t\tcase 1:\n\t\t\tpl_w->routine_2 = 1 ;\n\t\t\tbreak ;\n\t}\n",  # no case for slot 0
        ):
            with self.subTest(body=body):
                self.assertIsNone(mc.assist_start(_assist_src(body), self.defs, SPIDER, 0))
        self.assertIsNone(mc.assist_start(_assist_src(""), self.defs, 0x0D, 0))  # no `pl0d_sp_assist`

    def test_the_real_routines(self) -> None:
        spider = mc._load_src(REPO / "src" / "s_pl0c.c")
        for personal in (0, 1, 2):
            self.assertEqual(mc.assist_start(spider, self.defs, SPIDER, personal), ("ground", 0))
        hulk = mc._load_src(REPO / "src" / "s_pl0d.c")
        self.assertEqual(mc.assist_start(hulk, mc._parse_defs(REPO, 0x0D), 0x0D, 2), ("ground", 1))

    def test_the_stance_is_settled_where_the_command_starts_the_same(self) -> None:
        self.assertEqual(self.swing.start_routine_2.get("ground"), 0)
        self.assertIs(mc.assist_air(self.swing, ("ground", 0)), False)
        self.assertIs(mc.assist_air(self.swing, ("air", 0)), True)
        for start in (None, ("ground", 1), ("ground", None), ("crouch", 0)):
            with self.subTest(start=start):
                self.assertIsNone(mc.assist_air(self.swing, start))

    def test_the_checks_of_the_assists_own_sp_type(self) -> None:
        # Optic Blast groups five sp types; `catch_com_ck` gives no routine_2, `blast_ck` gives 0 (`src/s_pl06.c:177`)
        blast = by_key(mc.build_catalog(REPO, 0x06))["sp_blast"]
        self.assertIsNone(mc.assist_air(blast, ("ground", 0)))
        src, defs = mc._load_src(REPO / "src" / "s_pl06.c"), mc._parse_defs(REPO, 0x06)
        checks = mc._start_routine_2(src, defs, [defs.values["pl06_sp_blast"]])
        self.assertIs(mc.assist_air(blast, ("ground", 0), checks), False)


def _refs(states) -> List[Tuple[int, int]]:
    return [(s.group, s.anim) for s in states]


class EditorStanceTests(unittest.TestCase):
    """The move editor's callers of `states_for` and `primary_hit` take the stance of their row (item 4).

    Spider-Man's Web Swing plays 21,11-13 on the ground and 21,14-16 in the air (`swing_init`, `src/s_pl0c.c`); its Web Ball
    takes hit 54 on the ground and 57 in the air (`webball_init`, `src/s_pl0c.c:1499-1521`)."""

    AIR_SWING = {(21, 14), (21, 15), (21, 16)}

    @classmethod
    def setUpClass(cls) -> None:
        from move_editor import editor_data as ed

        cls.ed = ed
        cls.cat = mc.build_catalog(REPO, SPIDER)
        moves = by_key(cls.cat)
        cls.swing, cls.webball = moves["sp_swing"], moves["sp_webball"]
        cls.jhadou = by_key(mc.build_catalog(REPO, 0x22))["sp_jhadou"]

    def em(self, category: str, key: str, air):
        return self.ed.EditorMove(category=category, label="x", input="", move_id="", states=[], atck_no=None, catalog_key=key, air=air)

    def test_the_stance_without_a_row(self) -> None:
        self.assertIs(self.ed.default_air(self.swing), False)  # `214+K`: a ground command
        self.assertIs(self.ed.default_air(self.jhadou), True)  # `air 214+P` only
        self.assertIsNone(self.ed.default_air(mc.MoveEntry("x", "x")))  # no command

    def test_the_stance_of_the_row(self) -> None:
        self.assertIs(self.ed.move_air(self.swing, self.em("Specials", "sp_swing", True)), True)
        self.assertIsNone(self.ed.move_air(self.swing, self.em("Assists", "sp_swing", None)))  # an assist the code does not settle
        self.assertIs(self.ed.move_air(self.swing, self.em("Specials", "sp_other", True)), False)  # another move's row
        self.assertIs(self.ed.move_air(self.swing, self.em("Follow-ups", "sp_swing", True)), False)  # a follow-up's own stance
        hit = next(h for h in self.webball.hits if h.atck_no == 57)
        self.assertIs(self.ed.move_air(self.webball, None, hit), True)  # the hit row picked plays in the air

    def test_the_assist_entry_takes_the_assist_rows_stance(self) -> None:
        import gen_movelists as gm

        rows = [gm.AssistRow("beta", "Web Swing (H)", "Expansion", "Crawler Assault", [], air=False)]
        em = self.ed._assist_moves(REPO, SPIDER, self.cat, rows)[0]
        self.assertIs(em.air, False)
        self.assertFalse(self.AIR_SWING & {(g, a) for g, a, _e in em.states})

    def fake(self, move, vkey: str, action=None):
        f = mock.MagicMock()
        f.current_move, f.current_version_key, f.current_editor_move = move, vkey, None
        f.current_action = None if action is None else mock.Mock(group=action[0], anim_idx=action[1])
        f.char_catalog, f.repo_root, f.char_id, f.editor_moves = self.cat, REPO, SPIDER, []
        f.char_data.hit_data = list(range(256))
        f.char_data.actions = []
        f._pick_primary_state.side_effect = lambda states: states[0]
        return f

    def test_the_app_callers(self) -> None:
        from move_editor import app as app_mod

        App = app_mod.MoveEditorApp
        f = self.fake(None, "*")
        App._select_catalog_move(f, self.swing)  # no row: the ground command
        self.assertFalse(self.AIR_SWING & set(_refs(f._pick_primary_state.call_args[0][0])))
        f = self.fake(self.swing, "HK", action=(21, 15))
        App._set_version(f, "HK")
        self.assertFalse(self.AIR_SWING & set(_refs(f._pick_primary_state.call_args[0][0])))
        f = self.fake(self.webball, "LP")
        App._set_version(f, "LP")
        f._select_atck_no.assert_called_once_with(54, from_sync=True)
        f = self.fake(self.swing, "HK", action=(21, 12))
        App._step_state(f, -1)  # the state before 21,12 among the ground states: none, so no jump
        f._jump_to_state.assert_not_called()
        f = self.fake(None, "LP")
        App._select_atck_no(f, 57)  # the air Web Ball row: the air states
        refs = _refs(f._pick_primary_state.call_args[0][0])
        self.assertEqual(refs[0], (21, 9))
        self.assertNotIn((21, 7), refs)  # the ground LP state
        f = self.fake(None, "*")
        App._jump_to_macro(f, "pl0c_sp_swing", 1)
        self.assertFalse(self.AIR_SWING & set(_refs(f._pick_primary_state.call_args[0][0])))
        f = self.fake(self.swing, "HK")
        with mock.patch.object(app_mod.ttk, "Button"), mock.patch.object(app_mod, "attach_tooltip"):
            App._refresh_move_timeline(f)
        self.assertIn(": 3 main states,", f.var_move_timing.set.call_args[0][0])  # 21,12, 21,13 and 1,3

    def test_without_a_stance_the_callers_are_as_before(self) -> None:
        from move_editor import app as app_mod

        with mock.patch.object(self.ed, "move_air", return_value=None):
            f = self.fake(self.webball, "LP")
            app_mod.MoveEditorApp._set_version(f, "LP")
            f._select_atck_no.assert_called_once_with(57, from_sync=True)
            f = self.fake(self.swing, "HK")
            with mock.patch.object(app_mod.ttk, "Button"), mock.patch.object(app_mod, "attach_tooltip"):
                app_mod.MoveEditorApp._refresh_move_timeline(f)
            self.assertIn(": 5 main states,", f.var_move_timing.set.call_args[0][0])


def _plain_fn(body: str, name: str = "chk"):
    return mc._src_from_text(f"static Uint8 {name}( PLAYER_WORK *pl_w )\n{{\n{body}\n}}\n").funcs[name]


def _walk_events(body: str, **kw):
    fn = _plain_fn(body, "g_init")
    defs = mc._parse_defs(REPO, SPIDER).values
    return csrc.FunctionWalker(defs, [(0, 0)], **kw).walk(fn)


def _lines(*rows: str) -> str:
    """C text of `rows`, one per line, the lines inside a function indented by a tab."""
    return "".join(r + chr(10) if r in ("{", "}") or r.startswith("static ") else chr(9) + r + chr(10) for r in rows)


def _stance_tags(m: mc.MoveEntry) -> list:
    return sorted((s.group, s.anim, s.stance) for s in m.states)


class VariableCounterRowTests(unittest.TestCase):
    """A walk of a standard move or an assist decides `pl_w->team_type == 3` as false: only a Variable Counter has it
    (`src/pl_team.c:822`; an assist has 8, `src/pl_team.c:982`).

    Cyclops's `blast_init` gives `no = pl_w->atck_level + 0x31 ;` and `if( pl_w->team_type == 3 ) no = 0x41 ;` before
    `pl_w->atck_no = no ;` (`src/s_pl06.c:1142-1144`); the air arm gives `pl06_at_jblast`, 0x34 (`:1136`)."""

    def test_the_test_of_team_type_3_is_read_either_way(self) -> None:
        for cond, want in (
            ("pl_w->team_type == 3", True),
            ("( pl_w->team_type != 3 )", False),
            ("3 == pl_w->team_type", True),
            ("ew->master_w->team_type == 3", True),
            ("3 != ew->master_w->team_type", False),
            ("mw->team_type == 3", None),
            ("pl_w->team_type == 8", None),
            ("pl_w->team_type == 3 || pl_w->team_type == 8", None),
        ):
            with self.subTest(cond=cond):
                self.assertEqual(csrc._vc_test(cond), want)

    def test_a_standard_walk_skips_the_variable_counter_arm(self) -> None:
        body = (
            "\tno = pl_w->atck_level + 0x31 ;\n\tif( pl_w->team_type == 3 ) no = 0x41 ;\n\tpl_w->atck_no = no ;\n"
            "\tif( pl_w->team_type != 3 ){\n\t\tpl_char_set( pl_w, Char_Special, 1 ) ;\n\t}else{\n\t\tpl_char_set( pl_w, Char_Special, 2 ) ;\n\t}\n"
        )
        for standard, atck, chars in ((True, 0x31, [1]), (False, 0x41, [1, 2])):
            with self.subTest(standard=standard):
                events = _walk_events(body, standard=standard)
                self.assertEqual({e.value for e in events if e.kind == "atck"}, {atck})
                self.assertEqual(sorted({e.value for e in events if e.kind == "char"}), chars)

    def test_the_optic_blast_takes_the_fighters_row(self) -> None:
        blast = by_key(mc.build_catalog(REPO, 0x06))["sp_blast"]
        for vkey, want in (("LP", 0x31), ("HP", 0x32)):
            with self.subTest(vkey=vkey):
                self.assertEqual(blast.primary_hit(vkey, air=False), want)
                self.assertEqual(blast.primary_hit(vkey, air=True), 0x34)
                self.assertNotIn(0x41, [h.atck_no for h in blast.hits_for(vkey)])

    def test_a_shot_that_reads_its_fighters_team_type_keeps_its_own_row(self) -> None:
        # the Gene Splice's shot gives `no = 66 ;` and `if( ew->master_w->team_type == 3 ) no = 73 ;` (`src/shl06_00.c:135-137`):
        # row 66 is the shot's, row 73 the Variable Counter's; the fighter's rows are 48 and the Variable Counter's 72
        gene = by_key(mc.build_catalog(REPO, 0x06))["sp_gene"]
        self.assertEqual(sorted(h.atck_no for h in gene.hits), [48, 66, 72, 73])
        self.assertEqual({h.atck_no for h in gene.hits if h.vc_only}, {72, 73})

    def test_the_editors_lists_keep_the_variable_counter_row_with_a_mark(self) -> None:
        # the editor edits the rows the game plays when the move comes out as a Variable Counter (`src/s_pl06.c:1143`): row 0x41
        # stays in the move's hit list, marked, and the page rows, `primary_hit` and the timing leave it out
        blast = by_key(mc.build_catalog(REPO, 0x06))["sp_blast"]
        self.assertEqual(sorted(h.atck_no for h in blast.hits), [0x31, 0x32, 0x34, 0x41])
        self.assertEqual({h.atck_no for h in blast.hits if h.vc_only}, {0x41})
        for vkey, want in (("LP", 0x31), ("HP", 0x32)):
            with self.subTest(vkey=vkey):
                self.assertNotIn(0x41, [h.atck_no for h in blast.hits_for(vkey, air=False)])
                self.assertIn(0x41, [h.atck_no for h in blast.hits_for(vkey, air=False, vc=True)])
                self.assertEqual(blast.primary_hit(vkey, air=False), want)

    def test_a_state_and_a_hit_only_the_variable_counter_reaches_keep_a_mark(self) -> None:
        body = _lines(
            "static void sp_thing( PLAYER_WORK *pl_w )", "{", "pl_w->atck_no = 0x31 ;", "pl_char_set( pl_w, Char_Special, 1 ) ;",
            "if( pl_w->team_type == 3 ){", "pl_w->atck_no = 0x41 ;", "pl_char_set( pl_w, Char_Special, 2 ) ;", "}", "}",
        )
        m = _file_move(body)
        self.assertEqual([(h.atck_no, h.vc_only) for h in m.hits], [(0x31, False), (0x41, True)])
        self.assertEqual([(s.ref, s.vc_only) for s in m.states], [((21, 1), False), ((21, 2), True)])
        self.assertEqual([s.ref for s in m.states_for("*")], [(21, 1)])
        self.assertEqual([s.ref for s in m.states_for("*", vc=True)], [(21, 1), (21, 2)])
        self.assertEqual([h.atck_no for h in m.hits_for("*")], [0x31])
        self.assertEqual(m.primary_hit("*"), 0x31)

    def test_a_routine_without_the_test_has_no_mark(self) -> None:
        body = _lines("static void sp_thing( PLAYER_WORK *pl_w )", "{", "pl_w->atck_no = 0x31 ;", "pl_char_set( pl_w, Char_Special, 1 ) ;", "}")
        m = _file_move(body)
        self.assertFalse(any(h.vc_only for h in m.hits) or any(s.vc_only for s in m.states))


class TableHitRowTests(unittest.TestCase):
    """Omega Strike takes its hit row from a table of its file by the level: `atck = strike_tbl[lw->level][2]` (`src/s_pl30.c:1607`),
    with `lw->level = pl_w->atck_level` (`:1604`) and the command check giving 0 for a light kick and 1 for a heavy one
    (`strike_ck`, `:227-228`). The table is `{ 0x39 }`, `{ 0x3a }`, `{ 0x3b }` in its third column (`:1581-1585`). Only the level 0 and 1 rows
    are versions of the move: the level 2 row is the both-kicks command's (`strike2_ck`, `:239-240`)."""

    def test_omega_strike_takes_the_row_of_its_level(self) -> None:
        strike = by_key(mc.build_catalog(REPO, 0x30))["sp_strike"]
        for vkey, want in (("LK", 0x39), ("HK", 0x3A)):
            with self.subTest(vkey=vkey):
                self.assertEqual(strike.primary_hit(vkey), want)
                self.assertNotIn(70, [h.atck_no for h in strike.hits_for(vkey)])  # row 70 is the Variable Counter's
        self.assertIn(70, [h.atck_no for h in strike.hits_for("LK", vc=True)])

    def test_a_hit_row_override_needs_its_source_and_known_versions(self) -> None:
        move = mc.MoveEntry(key="sp_x", name="x", versions=[mc.Version("LK", "L", ((0, 0),)), mc.Version("HK", "H", ((1, 0),))])
        mc._add_hit_row(move, {"no": "0x39", "versions": ["LK"], "source": "s_pl30.c:1607"})
        mc._add_hit_row(move, {"no": 58, "versions": ["HK"], "source": "s_pl30.c:1607"})
        self.assertEqual([(h.atck_no, sorted(h.versions)) for h in move.hits], [(57, ["LK"]), (58, ["HK"])])
        self.assertEqual(move.primary_hit("HK"), 58)
        with self.assertRaises(ValueError):
            mc._add_hit_row(move, {"no": 59, "versions": ["HK"]})
        with self.assertRaises(ValueError):
            mc._add_hit_row(move, {"no": 59, "versions": ["PP"], "source": "s_pl30.c:1607"})


class StanceSwitchReaderTests(unittest.TestCase):
    """`_stance_switch_skips` decides a `switch( pl_w->pl_stance )` only when it reads it with certainty."""

    SWITCH = (
        "\tswitch( pl_w->pl_stance ){{\n\tcase STANCE_AIR :\n\t\t{air}\n\tcase STANCE_STAND :\n\t\tpl_char_set( pl_w, Char_Special, 0 ) ;\n"
        "\t\tbreak ;\n\t}}\n"
    )

    def skips(self, body: str, stance: str = "air"):
        return csrc._stance_switch_skips(_plain_fn(body, "g_init"), stance)

    def test_a_switch_inside_a_block_is_not_decided(self) -> None:
        # `if( pl_w->timer0 ){ switch(...){ case STANCE_AIR : ... return ; } } pl_char_set( ..., 0 )`: with the stance in the air and
        # timer0 clear the code plays 21,0, so the switch does not stop the function
        body = "\tif( pl_w->timer0 ){\n" + self.SWITCH.format(air="pl_char_set( pl_w, Char_Special, 2 ) ;\n\t\treturn ;") + "\t}\n\tpl_char_set( pl_w, Char_Special, 0 ) ;"
        self.assertIsNone(self.skips(body))
        m = _file_move("static void sp_thing( PLAYER_WORK *pl_w )\n{\n" + body + "\n}\n")
        self.assertEqual(_stance_tags(m), [(21, 0, ""), (21, 2, "")])

    def test_a_switch_after_a_braceless_header_or_a_stance_assignment_is_not_decided(self) -> None:
        sw = self.SWITCH.format(air="pl_char_set( pl_w, Char_Special, 2 ) ;\n\t\treturn ;")
        self.assertIsNone(self.skips("\tif( pl_w->timer0 )\n" + sw))
        self.assertIsNone(self.skips("\tpl_w->pl_stance = STANCE_AIR ;\n" + sw))
        self.assertEqual(self.skips(sw)[1] is not None, True)  # the same switch at the top level of the function is decided

    def test_a_break_that_is_not_a_line_of_its_own_is_not_decided(self) -> None:
        body = self.SWITCH.format(air="pl_char_set( pl_w, Char_Special, 1 ) ; break ;")
        self.assertIsNone(self.skips(body, "air"))
        self.assertIsNone(self.skips(self.SWITCH.format(air="goto done ;"), "air"))
        self.assertIsNone(self.skips(self.SWITCH.format(air="pl_w->timer0 = 1 ; if( pl_w->timer1 ) return ;"), "air"))


class StartFieldWalkTests(unittest.TestCase):
    """The walk gives a `start` field (`routine_2`) a value only where the move gives it for sure."""

    @staticmethod
    def thing(pre: str, air: str = "0") -> mc.MoveEntry:
        body = (
            "static void f0( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 0 ) ;\n}\n"
            "static void f1( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 1 ) ;\n}\n"
            "static void h0( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 10 ) ;\n}\n"
            "static void h1( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 11 ) ;\n}\n"
            "static void sp_thing( PLAYER_WORK *pl_w )\n{\n\tstatic void ( *t_jmp[])( PLAYER_WORK *pl_w ) = {\n\t\tf0, f1,\n\t} ;\n"
            "\tstatic void ( *u_jmp[])( PLAYER_WORK *pl_w ) = {\n\t\th0, h1,\n\t} ;\n\n" + pre + "}\n"
        )
        return _file_move(body, _checks("0", air))

    def test_an_assignment_under_an_undecided_if_leaves_the_routine_open(self) -> None:
        # on the ground with timer0 clear the code plays 21,0; the walk may not drop it
        m = self.thing(
            "\tif( pl_w->pl_stance != STANCE_AIR ){\n\t\tif( pl_w->timer0 ) pl_w->routine_2 = 1 ;\n\t}\n\tt_jmp[pl_w->routine_2]( pl_w ) ;\n"
        )
        self.assertEqual(_stance_tags(m), [(21, 0, ""), (21, 1, "ground")])
        self.assertIn((21, 0), [(s.group, s.anim) for s in m.states_for("*", air=False)])
        # the same assignment under a braceless `if` on the line before
        m = self.thing("\tif( pl_w->timer0 )\n\t\tpl_w->routine_2 = 1 ;\n\tt_jmp[pl_w->routine_2]( pl_w ) ;\n")
        self.assertEqual({s.stance for s in m.states}, {""})

    def test_an_assignment_a_stance_test_decides_still_picks_the_routine(self) -> None:
        # `sp_plasma`, `src/s_pl0f.c:1387-1388`
        m = self.thing("\tif( pl_w->pl_stance == STANCE_AIR ) pl_w->routine_2 = 1 ;\n\tt_jmp[pl_w->routine_2]( pl_w ) ;\n")
        self.assertEqual(_stance_tags(m), [(21, 0, "ground"), (21, 1, "air")])

    def test_two_tables_on_one_line_are_restricted_one_by_one(self) -> None:
        # `u_jmp` is indexed by `routine_3`, which the start does not give: both of its entries run in both stances
        m = self.thing("\tt_jmp[pl_w->routine_2]( pl_w ) ; u_jmp[pl_w->routine_3]( pl_w ) ;\n", air="1")
        self.assertEqual(_stance_tags(m), [(21, 0, "ground"), (21, 1, "air"), (21, 10, ""), (21, 11, "")])


class AssistReaderShapeTests(unittest.TestCase):
    """`assist_start` and `_check_routine_2` give None for a shape they do not read with certainty."""

    def assist(self, body: str):
        return mc.assist_start(_assist_src(body), mc._parse_defs(REPO, SPIDER), SPIDER, 0)

    def test_a_statement_on_the_label_line(self) -> None:
        self.assertIsNone(self.assist("\tswitch( pl_w->pl_personal ){\n\tcase 0: pl_w->routine_2 = 1 ;\n\t\tpl_w->atck_level = 1 ;\n\t\tbreak ;\n\t}\n"))

    def test_a_break_that_is_not_a_line_of_its_own(self) -> None:
        body = "\tswitch( pl_w->pl_personal ){\n\tcase 0:\n\t\tpl_w->atck_level = 1 ; break ;\n\tcase 1:\n\t\tpl_w->routine_2 = 1 ;\n\t\tbreak ;\n\t}\n"
        self.assertIsNone(self.assist(body))

    def test_a_return_ends_the_routine(self) -> None:
        # the lines after the switch do not run when the case returns
        body = "\tswitch( pl_w->pl_personal ){\n\tcase 0:\n\t\tpl_w->atck_level = 1 ;\n\t\treturn ;\n\t}\n\tpl_w->routine_2 = 1 ;\n"
        self.assertEqual(self.assist(body), ("ground", 0))

    def test_an_assignment_under_a_braceless_header(self) -> None:
        body = "\tswitch( pl_w->pl_personal ){\n\tcase 0:\n\t\tif( pl_w->timer0 )\n\t\t\tpl_w->routine_2 = 1 ;\n\t\tbreak ;\n\t}\n"
        self.assertIsNone(self.assist(body))
        self.assertIsNone(self.assist("\tif( pl_w->timer0 ) pl_w->routine_2 = 1 ;\n"))
        self.assertIsNone(self.assist("\tpl_w->timer0 = 1 ; if( pl_w->timer0 ) pl_w->routine_2 = 1 ;\n"))

    def test_a_conditional_return_leaves_what_follows_open(self) -> None:
        body = "\tswitch( pl_w->pl_personal ){\n\tcase 0:\n\t\tif( pl_w->timer0 ) return ;\n\t\tbreak ;\n\t}\n\tpl_w->routine_2 = 1 ;\n"
        self.assertIsNone(self.assist(body))

    def check(self, body: str):
        defs = mc._parse_defs(REPO, SPIDER)
        return mc._check_routine_2(mc._src_from_text(f"static Uint8 chk( PLAYER_WORK *pl_w )\n{{\n{body}\n}}\n"), defs, "chk")

    def test_a_check_gives_its_plain_assignment(self) -> None:
        self.assertEqual(self.check("\tpl_w->routine_2 = 0 ;\n\treturn 1 ;"), 0)
        self.assertEqual(self.check("\tpl_w->routine_2 = pl_w->routine_3 = 1 ;\n\treturn 1 ;"), 1)

    def test_a_check_gives_none_for_an_assignment_it_cannot_place(self) -> None:
        for body in (
            "\tswitch( pl_w->pl_stance ){\n\tcase STANCE_AIR:\n\t\tpl_w->routine_2 = 1 ;\n\t\tbreak ;\n\t}",  # in a switch
            "\tif( pl_w->timer0 )\n\t\tpl_w->routine_2 = 1 ;",  # under a braceless `if`
            "\tx = 1 ; if( pl_w->timer0 ) pl_w->routine_2 = 1 ;",  # under an `if` on its own line
            "\tfor( x = 0 ; x < 2 ; x ++ )\n\t\tpl_w->routine_2 = 1 ;",
        ):
            with self.subTest(body=body):
                self.assertIsNone(self.check(body))

    def test_an_atck_no_the_next_one_reads_stays(self) -> None:
        fn = _plain_fn("\tpl_w->atck_no = 5 ;\n\tpl_w->atck_no = pl_w->atck_no + 1 ;\n\tpl_char_set( pl_w, Char_Special, 0 ) ;")
        self.assertEqual(mc._overwritten_atck(fn, set()), set())

    def test_an_atck_no_under_a_braceless_if_does_not_drop_the_first(self) -> None:
        fn = _plain_fn("\tpl_w->atck_no = 5 ;\n\tif( pl_w->timer0 )\n\t\tpl_w->atck_no = 6 ;\n\tpl_char_set( pl_w, Char_Special, 0 ) ;")
        self.assertEqual(mc._overwritten_atck(fn, set()), set())


class UnreadCommandArrayTests(unittest.TestCase):
    """A command array no line of the file names but its definition is read by no check (`com_viper_0..2`, `/* not read */`,
    `src/s_pl17.c:35-38`): it does not give the start a second value."""

    def test_cables_viper_beam_starts_with_routine_2_0(self) -> None:
        cable = by_key(mc.build_catalog(REPO, 0x17))["sp_viper"]
        self.assertEqual(cable.start_routine_2, {"ground": 0, "air": 0})
        self.assertIs(mc.assist_air(cable, ("ground", 0)), False)

    def test_an_array_a_routine_names_still_counts(self) -> None:
        text = _checks("0", "0") + "static Uint16 com_c[] = { 3, 0, 5, 0, KEY_DOWN, KEY_FORWARD, KEY_PUNCH } ;\n"
        src = mc._src_from_text(text)
        defs = mc._parse_defs(REPO, SPIDER)
        self.assertEqual(mc._start_routine_2(src, defs, [5]), {"ground": 0, "air": 0})  # `com_c` is named nowhere else: dropped
        text += "static Uint8 c_ck( PLAYER_WORK *pl_w )\n{\n\tif( !com_nml_ck( pl_w, com_c, &pl_w->com_w2 ) ) return 0 ;\n\tpl_w->routine_2 = 1 ;\n\treturn 1 ;\n}\n"
        src = mc._src_from_text(text)
        self.assertEqual(mc._start_routine_2(src, defs, [5]), {"ground": None, "air": None})  # `c_ck` gives 1 where the others give 0


class PinnedFieldAssignTests(unittest.TestCase):
    """Task 4.5c item 1: a field assigned from the type the spawn pins keeps its value, so a `pl_char_set` that reads the field
    gives its state. Psylocke's shot sets `ew->char_no.b.no = ew->type + 2 ;` and plays `pl_char_set( ew, ew->char_no.b.grp,
    ew->char_no.b.no )` (`src/shl08_00.c:102-104`); the ground spawn gives the type `atck_level` (`src/s_pl08.c:1323`)."""

    BODY = "\tew->char_no.b.grp = 21 ;\n\tew->char_no.b.no = ew->type + 2 ;\n\tpl_char_set( ew, ew->char_no.b.grp, ew->char_no.b.no ) ;\n"

    def _chars(self, body: str, extra=None) -> list:
        text = "static void g_init( PLAYER_WORK *ew )\n{\n" + body + "}\n"
        defs = mc._parse_defs(REPO, 0x08).values
        events = csrc.FunctionWalker(defs, [(0, 0)], extra).walk(mc._src_from_text(text).funcs["g_init"])
        return sorted({(e.group, e.value) for e in events if e.kind == "char"})

    def test_a_field_from_the_pinned_type_gives_the_state(self) -> None:
        self.assertEqual(self._chars(self.BODY, {"type": [0]}), [(21, 2)])
        self.assertEqual(self._chars(self.BODY, {"type": [1]}), [(21, 3)])

    def test_a_field_whose_combinations_disagree_gives_no_state(self) -> None:
        # two types in one walk: the field has two values, which the walk does not keep apart
        self.assertEqual(self._chars(self.BODY, {"type": [0, 1]}), [])
        self.assertEqual(self._chars(self.BODY), [])  # no pinned type: unread, as before

    def test_the_psy_blast_shot_plays_its_own_animation(self) -> None:
        blast = by_key(mc.build_catalog(REPO, 0x08))["sp_blast"]
        for vkey, anim in (("LP", 2), ("HP", 3)):
            with self.subTest(vkey=vkey):
                shots = [(s.group, s.anim) for s in blast.states_for(vkey, air=False) if s.effect]
                self.assertIn((21, anim), shots)
                self.assertNotIn((21, 5 - anim), shots)  # the other version's shot

    def test_without_the_reader_the_states_are_todays(self) -> None:
        with mock.patch.object(csrc.FunctionWalker, "_assigned_value", lambda self, rhs, v: csrc.c_eval(rhs, self._env_for(v, {}))):
            blast = by_key(mc.build_catalog(REPO, 0x08))["sp_blast"]
        self.assertNotIn((21, 2), [(s.group, s.anim) for s in blast.states_for("LP", air=False) if s.effect])


class IntegerSuffixTests(unittest.TestCase):
    """Task 4.5c item 5: an integer literal with a `U` or `L` suffix is its number. Character 20's `sp_delta` sets its start
    with `pl_char_set( pl_w, Char_Special, pl_w->atck_level ? 1U : 0U )` (`src/s_pl20.c:1124`) and character 24's `sp_spike` with
    `pl_w->char_no.b.no = pl_w->atck_level ? 2 : 0U` (`src/s_pl24.c:1086-1087`)."""

    def test_suffixed_literals_read(self) -> None:
        self.assertEqual(csrc.c_eval("a ? 1U : 0U", {"a": 1}), 1)
        self.assertEqual(csrc.c_eval("a ? 1U : 0U", {"a": 0}), 0)
        self.assertEqual(csrc.c_eval("0x10UL + 2l", {}), 0x12)

    def test_the_start_animations_join_the_moves(self) -> None:
        for cid, key, starts in ((0x20, "sp_delta", {"LK": 0, "HK": 1}), (0x24, "sp_spike", {"LK": 0, "HK": 2})):
            move = by_key(mc.build_catalog(REPO, cid))[key]
            for vkey, anim in starts.items():
                with self.subTest(cid=cid, vkey=vkey):
                    refs = _refs(move.states_for(vkey, air=False))
                    self.assertEqual(refs[0], (21, anim))


class SetParamSpawnTests(unittest.TestCase):
    """Task 4.5c item 5: a set function that copies a parameter into `type` or `sub_type` gives the spawn's argument for that
    parameter. Character 0d's charge plays `pls0d_00_set( pl_w, 5, 0 )` and his upward charge `pls0d_00_set( pl_w, 5, 1 )`
    (`src/s_pl0d.c:1169,1417`); the set function does `ew->type = type ; ew->sub_type = no ;` (`src/pls0d_00.c:26-37`) and the
    effect plays `pls0d_00_d_tbl[ew->sub_type][1]` (`src/pls0d_00.c:246`)."""

    def test_set_params_reads_the_header(self) -> None:
        self.assertEqual(mc._set_params("void *shl1b_00_set( PLAYER_WORK *pl_w, Uint8 a, Uint8 b )"), ["a", "b"])
        self.assertEqual(mc._set_params("PLAYER_WORK *pls0d_00_set( PLAYER_WORK *pl_w, Uint8 type, Uint8 no )"), ["type", "no"])
        self.assertEqual(mc._set_params("void x_set( PLAYER_WORK *pl_w )"), [])
        self.assertEqual(mc._set_params(""), [])

    def test_the_sub_type_argument_picks_the_effect(self) -> None:
        moves = by_key(mc.build_catalog(REPO, 0x0D))
        for key, anim, other in (("sp_charge", 5, 6), ("sp_ucharge", 6, 5)):
            with self.subTest(key=key):
                effects = [(s.group, s.anim) for s in moves[key].states_for("LK", air=False) if s.effect]
                self.assertIn((23, anim), effects)
                self.assertNotIn((23, other), effects)


def _lk_hk_move() -> mc.MoveEntry:
    m = mc.MoveEntry("sp_x", "X")
    m.versions = [mc.Version("LK", "Light Kick (LK)", ((0, 1),)), mc.Version("HK", "Heavy Kick (HK)", ((1, 1),))]
    return m


class OverrideEntryTests(unittest.TestCase):
    """Task 4.5c item 2 (review 4.5a-b, findings 3 and 4): a `states_add` entry can name its versions, and a malformed
    `hits_add` or `states_add` entry raises a `ValueError` that names the move."""

    def test_omega_strike_plays_the_reach_of_its_level(self) -> None:
        # `strike_init` plays `strike_tbl[lw->level][0]`: 0x2c (44) for LK, 0x2b (43) for HK (`src/s_pl30.c:1581-1583,1604-1605`)
        strike = by_key(mc.build_catalog(REPO, 0x30))["sp_strike"]
        lk = {(s.group, s.anim) for s in strike.states_for("LK")}
        hk = {(s.group, s.anim) for s in strike.states_for("HK")}
        self.assertIn((21, 44), lk)
        self.assertNotIn((21, 43), lk)
        self.assertIn((21, 43), hk)
        self.assertNotIn((21, 44), hk)

    def test_a_star_is_every_version(self) -> None:
        m = _lk_hk_move()
        mc._add_hit_row(m, {"no": "0x39", "versions": ["*"], "source": "s"})
        self.assertEqual(m.primary_hit("LK"), 0x39)
        self.assertEqual(m.primary_hit("HK"), 0x39)
        mc._add_state(m, {"state": [21, 44], "versions": ["*"], "source": "s"})
        self.assertEqual([(s.group, s.anim) for s in m.states_for("HK")], [(21, 44)])

    def test_a_malformed_entry_names_the_move(self) -> None:
        for bad in (
            {"versions": ["LK"], "source": "s"},  # no `no`
            {"no": "row", "source": "s"},  # not a number
            {"no": 57, "versions": "LK", "source": "s"},  # not a list
            {"no": 57, "versions": [1], "source": "s"},
            {"no": 57, "versions": ["LP"], "source": "s"},  # a version the move lacks
            {"no": 57},  # no source
        ):
            with self.subTest(bad=bad):
                with self.assertRaisesRegex(ValueError, "sp_x"):
                    mc._add_hit_row(_lk_hk_move(), bad)
        for bad in ({"state": [21, 44]}, {"versions": ["LK"], "source": "s"}, {"state": [21, 44], "versions": "HK", "source": "s"}):
            with self.subTest(bad=bad):
                with self.assertRaisesRegex(ValueError, "sp_x"):
                    mc._add_state(_lk_hk_move(), bad)

    def test_the_list_forms_read_as_before(self) -> None:
        m = _lk_hk_move()
        m.states = [mc.StateInfo(21, 1, versions={"LK"})]
        mc._add_state(m, [21, 1, "kept"])  # a state the move lists is left as it is
        mc._add_state(m, [21, 2, "new"])
        self.assertEqual([(s.ref, s.versions) for s in m.states], [((21, 1), {"LK"}), ((21, 2), set())])
        cat = mc.CharCatalog(0x30, moves=[_lk_hk_move()])
        mc.apply_overrides(cat, 0x30, {"moves": {"sp_x": {"hits_add": [[48, "a row"]]}}})
        self.assertEqual(cat.moves[0].primary_hit("HK"), 48)


class VariableCounterSyncTests(unittest.TestCase):
    """Task 4.5c item 2 (review 4.5a-b, finding 5): a state gains a Variable Counter's row only for a version whose own rows it
    already lists, so the editor's hit sync (`app.py`, `_sync_hit_from_action`, the first row) never picks it."""

    def test_the_ryu_fireball_state_lists_no_variable_counter_row(self) -> None:
        # the shot plays row 48 (`src/shl00_00.c:21-26,83,213`); 87 is the Variable Counter's (`src/shl00_00.c:84-85`)
        moves = by_key(mc.build_catalog(REPO, 0x00))
        for key in ("sp_hadou", "sp_jhadou"):
            move = moves[key]
            with self.subTest(key=key):
                st = next(s for s in move.states if s.ref == (21, 13))
                for vkey in ("LP", "HP"):
                    self.assertNotIn(87, st.hits.get(vkey, []))
                self.assertTrue(any(h.atck_no == 87 and h.vc_only for h in move.hits))  # the move keeps the row, marked

    def test_a_version_with_rows_gains_the_variable_counters_after_them(self) -> None:
        own = mc.StateInfo(21, 0, hits={"LP": [49]})
        vc = mc.StateInfo(21, 0, hits={"LP": [70], "HP": [71]})
        mc._add_vc_states([own], [vc])
        self.assertEqual(own.hits, {"LP": [49, 70]})


class RowlessOverrideTests(unittest.TestCase):
    """Task 4.5c item 3: a move whose command no check routine reads has no page row (`gen_movelists.build_moves` leaves out
    a move with no command), so its `skip` and `measure` fields are read by nothing; its name is still read, by the move
    editor's "Other" list (`MoveEntry.dropdown_label`, `app.py:2470-2476`) and its state labels."""

    ROWLESS = {0x1F: ["sp02"], 0x29: ["pl_stand_ret"], 0x2F: ["sp_bushin"], 0x31: ["sp_hmetamor"], 0x39: ["sp_fatal", "sp_charge"]}

    def test_no_row_field_sits_on_a_move_with_no_command(self) -> None:
        for cid in self.ROWLESS:
            moves = by_key(mc.build_catalog(REPO, cid))
            for key, mo in (mc.load_overrides(cid).get("moves") or {}).items():
                if key in moves and ("skip" in mo or "measure" in mo):
                    with self.subTest(char=f"{cid:02x}", key=key):
                        self.assertTrue(moves[key].command, "a page-row field on a move with no row")

    def test_the_rowless_moves_keep_their_names(self) -> None:
        names = {
            (0x1F, "sp02"): "Unused 63214+P (no effect)",  # `com_sp02` is named nowhere else (`src/s_pl1f.c:36`)
            (0x29, "pl_stand_ret"): "Unused 214+KK (no effect)",
            (0x2F, "sp_bushin"): "Bushin (not used)",
            # the gamma type's team hyper: `pl31_sp_unison` gives it to `pl_personal` 2 (`src/s_pl31.c:2748-2750`)
            (0x31, "sp_hmetamor"): "Hyper Metamorphose (gamma team hyper)",
            (0x39, "sp_fatal"): "Fatal Claw (not used)",
            (0x39, "sp_charge"): "Berserker Charge (not used)",
        }
        for cid, keys in self.ROWLESS.items():
            moves = by_key(mc.build_catalog(REPO, cid))
            for key in keys:
                with self.subTest(char=f"{cid:02x}", key=key):
                    self.assertEqual(moves[key].command, "")
                    self.assertEqual(moves[key].name, names[(cid, key)])


class EntrySignatureTests(unittest.TestCase):
    def test_a_hit_that_differs_by_stance_differs(self) -> None:
        a, b = mc.MoveEntry("k", "k"), mc.MoveEntry("k", "k")
        a.hits, b.hits = [mc.HitInfo(5, stance="")], [mc.HitInfo(5, stance="air")]
        self.assertNotEqual(mc._entry_signature(a), mc._entry_signature(b))


if __name__ == "__main__":
    unittest.main()
