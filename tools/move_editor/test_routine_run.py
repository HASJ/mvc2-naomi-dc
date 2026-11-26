"""Tests of `routine_run`: the flat animation rows (both read paths), the run of Hulk's Gamma Charge and Magneto's
Gravity-field routines against the numbers worked out from the code, the counting forms of a code timer, and the
None a routine the run cannot read gives.

Run from tools/:  python -m unittest move_editor.test_routine_run
"""

from __future__ import annotations

import os
import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import gen_movelists as gm  # noqa: E402
from move_editor import c_data  # noqa: E402
from move_editor import code_timing as ct  # noqa: E402
from move_editor import frame_data as fd  # noqa: E402
from move_editor import move_catalog as mc  # noqa: E402
from move_editor import routine_run as rr  # noqa: E402

REPO = Path(__file__).resolve().parent.parent.parent
ABYSS = (0x18, 0x19, 0x1A)  # out of scope (CLAUDE.md)


def _sig(r):
    return (r.prm & 255, r.ftype & 255, r.ctr & 255, r.end & 255, r.spr, r.atck & 255, r.box)


def _walk(d, i, n=300):
    """The rows a cursor on flat row `i` passes: the next row, or the loop target of an END row."""
    out = []
    while len(out) < n:
        if not 0 <= i < len(d.rows):
            out.append(None)
            break
        r = d.rows[i]
        out.append(_sig(r))
        i = d.loop.get(i, -1) if r.end & 0x80 else i + 1
    return out


def _run(char_id, entry, level, source=None, **kw):
    src = source or mc._load_src(gm.SRC_ROOT / "src" / f"s_pl{char_id:02x}.c")
    consts = gm._consts_for(char_id, src)
    data = fd.load_char_binary(REPO, char_id)
    return rr.routine_run(src.funcs, src.tables, consts, data, entry, level, int_tables=src.int_tables, **kw)


def _active(res, data):
    """Ticks of the run on which the row on screen is an attack (the test `compute_sequence_timing` uses without the ATK flag)."""
    return [t.tick for t in res.ticks if fd.frame_is_active(data.rows[t.row], data.frame_boxes, False)]


class FlatRowsTests(unittest.TestCase):
    def test_tenchi_runs_on_into_its_loop_on_both_paths(self):
        """14:sp_tenchi (22:1) has no END_OF_DATA: it runs on into pl14_super_65 and its loop (spec X37)."""
        binary = fd.load_char_binary(REPO, 0x14)
        source = fd._from_source(REPO, 0x14)
        self.assertEqual(binary.source, "binary")
        self.assertEqual(source.source, "source")
        for d in (binary, source):
            i = d.start[(22, 1)]
            seen = []
            while True:
                r = d.rows[i]
                seen.append(i)
                if r.end & 0x80:
                    break
                i += 1
            end = i
            self.assertGreater(len(seen), len(d.anims[(22, 1)]))  # past the 2 rows `anims` keeps
            tgt = d.loop[end]
            self.assertTrue(d.rows[tgt].end & 0x80)  # pl14_super_65_loop is one END row that loops to itself
            self.assertEqual(d.loop[tgt], tgt)

    def test_binary_and_source_hold_the_same_rows_for_every_player_animation(self):
        for cid in range(0x3B):
            if cid in ABYSS:
                continue
            b = fd.load_char_binary(REPO, cid)
            s = fd._from_source(REPO, cid)
            for key in sorted(set(b.start) & set(s.start)):
                if key[0] >= 23:  # effect groups: the padding groups differ between the two read paths
                    continue
                with self.subTest(char=cid, anim=key):
                    self.assertEqual(_walk(b, b.start[key]), _walk(s, s.start[key]))


class GammaChargeTests(unittest.TestCase):
    """X1 (spec 4.1): `charge_g_init` calls `charge_g_start` in call 1; the `type` 1 row sets `timer0 = charge_time[level]`;
    `!--timer0` sets the follow-on on call 10 + 16 (LK) or 10 + 36 (HK); the follow-on is played to its end."""

    def test_lk(self):
        data = fd.load_char_binary(REPO, 0x0D)
        res = _run(0x0D, "charge_ground", 0)
        self.assertIsNotNone(res)
        act = _active(res, data)
        # 21:2 is set on call 26 and is 30 ticks long: END is stepped past on call 56, T = 55
        self.assertEqual([(s.tick, s.group, s.anim) for s in res.states], [(1, 21, 0), (26, 21, 2)])
        self.assertEqual((act[0], act[-1], res.total), (11, 25, 55))

    def test_hk(self):
        data = fd.load_char_binary(REPO, 0x0D)
        res = _run(0x0D, "charge_ground", 1)
        self.assertIsNotNone(res)
        act = _active(res, data)
        # 21:3 is set on call 46 and is 42 ticks long: T = 46 + 42 - 1 = 87
        self.assertEqual([(s.tick, s.group, s.anim) for s in res.states], [(1, 21, 1), (46, 21, 3)])
        self.assertEqual((act[0], act[-1], res.total), (11, 45, 87))

    def test_each_tick_has_its_row_and_box(self):
        res = _run(0x0D, "charge_ground", 0)
        self.assertEqual([t.tick for t in res.ticks], list(range(1, res.total + 1)))
        self.assertEqual(res.box_ticks, tuple((t.tick, t.box_no) for t in res.ticks))
        self.assertEqual(res.uncounted, ())


class GravityFieldTests(unittest.TestCase):
    """X2 (spec 4.1): a non-attack move; `field_init` sets 21:19 without a step, `field_start` reaches the `type` row on
    call 10 and sets `timer0 = 16 + 4` (LK) or 16 (HK), `field_wait` sets 21:21 on its 20th (16th) call, which ends on call 62 (58)."""

    def test_lk(self):
        self.assertEqual(_run(0x2C, "sp_field", 0).total, 10 + 20 + 32 - 1 - 0)

    def test_hk(self):
        self.assertEqual(_run(0x2C, "sp_field", 1).total, 10 + 16 + 32 - 1 - 0 - 0)


class CodeTimerFormsTests(unittest.TestCase):
    """A made-up routine on Hulk's animation 21:0: the timer set in the first call counts from the second."""

    SRC = """
static void sp_a( PLAYER_WORK *pl_w )
{
	static void ( *a_jmp[])( PLAYER_WORK *pl_w ) = { a_init, a_wait, } ;
	a_jmp[pl_w->routine_2]( pl_w ) ;
}
static void a_init( PLAYER_WORK *pl_w )
{
	pl_w->routine_2 ++ ;
	pl_w->timer0 = 5 ;
	pl_char_set( pl_w, Char_Special, 0 ) ;
}
static void a_wait( PLAYER_WORK *pl_w )
{
	pl_char_move( pl_w ) ;
	if( %s ) pl_stand_ret( pl_w ) ;
}
"""

    def _total(self, cond):
        src = mc._src_from_text(self.SRC % cond)
        return _run(0x0D, "sp_a", 0, source=src)

    def test_decrement_forms_that_pass_on_the_nth_call(self):
        for cond in ("!--pl_w->timer0", "--pl_w->timer0 <= 0", "--pl_w->timer0 == 0"):
            with self.subTest(cond=cond):
                # the timer is set on call 1 and counts on calls 2 to 6: the 5th count passes on call 6, T = 5
                self.assertEqual(self._total(cond).total, 5)

    def test_decrement_forms_that_pass_on_the_next_call(self):
        for cond in ("!pl_w->timer0--", "--pl_w->timer0 < 0"):
            with self.subTest(cond=cond):
                self.assertEqual(self._total(cond).total, 6)


class NoneTests(unittest.TestCase):
    def setUp(self):
        ct.unknown_log.clear()

    def test_a_call_the_run_does_not_model_gives_none_and_a_reason(self):
        src = mc._src_from_text(
            "static void sp_b( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 0 ) ;\n\tmystery_call( pl_w ) ;\n}\n"
        )
        self.assertIsNone(_run(0x0D, "sp_b", 0, source=src))
        self.assertTrue(any("mystery_call" in why for _, why in ct.unknown_log))

    def test_a_branch_on_a_value_the_run_does_not_hold_gives_none(self):
        src = mc._src_from_text(
            "static void sp_c( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 0 ) ;\n"
            "\tif( pl_w->catch_flag ) pl_stand_ret( pl_w ) ;\n}\n"
        )
        self.assertIsNone(_run(0x0D, "sp_c", 0, source=src))

    def test_a_move_that_never_ends_gives_none_at_the_limit(self):
        src = mc._src_from_text(
            "static void sp_d( PLAYER_WORK *pl_w )\n{\n\tif( !pl_w->routine_2 ){ pl_w->routine_2 ++ ; pl_char_set( pl_w, Char_Special, 0 ) ; }\n}\n"
        )
        self.assertIsNone(_run(0x0D, "sp_d", 0, source=src))

    def test_a_local_member_another_file_writes_reads_none(self):
        # Hyper Grav's `hold_flag` is set by the magnet shot (src/shl2c_03.c:152), which the run does not follow
        self.assertIn("hold_flag", rr.foreign_lw_writes(0x2C))
        self.assertIsNone(_run(0x2C, "sp_grav", 0, airborne=False))
        self.assertTrue(any("grav_end" in why and "||" in why for _, why in ct.unknown_log))

    def test_a_branch_on_a_float_field_gives_none(self):
        src = mc._src_from_text(
            "static void sp_e( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 0 ) ;\n"
            "\tif( pl_w->pos.x > 0.0f ) pl_stand_ret( pl_w ) ;\n}\n"  # pos.x: the run holds no start position
        )
        self.assertIsNone(_run(0x0D, "sp_e", 0, source=src))
        self.assertTrue(any("float" in why for _, why in ct.unknown_log))


class EntryTests(unittest.TestCase):
    def test_the_innermost_dispatcher_that_reaches_the_setter(self):
        src = mc._load_src(gm.SRC_ROOT / "src" / "s_pl0d.c")
        self.assertEqual(rr.entry_for(src.funcs, ("charge_g_start",)), "charge_ground")  # not sp_charge: it reaches more
        self.assertEqual(rr.entry_for(src.funcs, ("charge_a_start",)), "charge_air")  # the air start enters the other table

    def test_no_dispatcher_and_no_single_setter_gives_none(self):
        src = mc._load_src(gm.SRC_ROOT / "src" / "s_pl0d.c")
        self.assertIsNone(rr.entry_for(src.funcs, ("no_such_routine",)))


class TimingFromRunTests(unittest.TestCase):
    """`timing_from_run` on a made-up run: the shot's box tick, the uncounted flash tick and the busy time."""

    @classmethod
    def setUpClass(cls):
        cls.data = fd.load_char_binary(REPO, 0x0D)
        quiet = next(i for i, r in enumerate(cls.data.rows) if not fd.frame_is_active(r, cls.data.frame_boxes, False))
        cls.row = quiet

    def _run(self, total=40, uncounted=(7,), spawns=(), shot=None):
        ticks = tuple(rr.RunTick(t, 21, 0, self.row, 0) for t in range(1, total + 1))
        return rr.RoutineRun(
            total=total, states=(), ticks=ticks, box_ticks=(), uncounted=uncounted, spawns=tuple(spawns), shot_box_tick=shot
        )

    def _base(self, eff_start=1):
        return fd.TimingResult(startup=5, projectile=True, eff_start=eff_start, total=30, recovery=25)

    def test_a_shot_box_tick_from_the_effect_run_sets_the_startup(self):
        run = self._run(spawns=[rr.Spawn(10, "shl0d_00_set")], shot=15)
        t = rr.timing_from_run(run, self.data, self._base())
        # tick 15 is the 14th counted tick (the flash tick 7 is not counted); the move is 39 counted ticks long
        self.assertEqual((t.startup, t.total, t.recovery), (14, 39, 25))

    def test_without_it_the_spawn_tick_and_the_shots_own_startup_do(self):
        run = self._run(spawns=[rr.Spawn(10, "shl0d_00_set")])
        t = rr.timing_from_run(run, self.data, self._base(eff_start=3))
        self.assertEqual((t.startup, t.recovery), (9 + 3 - 1, 39 - 11))

    def test_a_shot_move_whose_shot_the_run_did_not_see_gives_none(self):
        self.assertIsNone(rr.timing_from_run(self._run(), self.data, self._base()))

    def test_a_non_attack_base_gives_none(self):
        self.assertIsNone(rr.timing_from_run(self._run(shot=15), self.data, fd.TimingResult()))

    def test_busy_adds_the_freeze_for_one_flash_tick_only(self):
        self.assertEqual(rr.busy_from_run(self._run(total=60, uncounted=(7,)), 45), 105)
        self.assertEqual(rr.busy_from_run(self._run(total=60, uncounted=tuple(range(7, 53))), 45), 60)
        self.assertEqual(rr.busy_from_run(self._run(total=60, uncounted=()), 45), 60)


class GeneratorTests(unittest.TestCase):
    """`fill_timing` with the run (spec 7.3 step 4): the exemplars' numbers, the switch, and `refill`."""

    @classmethod
    def setUpClass(cls):
        gm.SRC_ROOT = REPO
        ct.SOURCE_ROOT = REPO
        ref = fd.load_char_binary(REPO, 0, None)
        cls.ref_damage = fd.damage_durations(ref)
        cls.rules = c_data.parse_bounce_rules(REPO)
        cls.pages = {c: gm.build_page(REPO, c, None, bounce_rules=cls.rules, ref_damage=cls.ref_damage) for c in (0x0D, 0x2C)}
        with mock.patch.object(gm, "ROUTINE_RUN", False):
            cls.off = {c: gm.build_page(REPO, c, None, bounce_rules=cls.rules, ref_damage=cls.ref_damage) for c in (0x0D,)}

    def _row(self, cid, move_id):
        return next(r for r in self.pages[cid].rows if r.move_id == move_id)

    def test_x1_gamma_charge_takes_the_runs_numbers(self):
        for vk, want in (("LK", ("11", "15", "30")), ("HK", ("11", "35", "42"))):
            r = self._row(0x0D, f"sp_charge:{vk}")
            self.assertEqual((r.st, r.act, r.rec), want)

    def test_x2_gravity_field_busy_time(self):
        self.assertEqual(self._row(0x2C, "sp_field:LK").rec, "61")
        self.assertEqual(self._row(0x2C, "sp_field:HK").rec, "57")

    def test_the_switch_gives_the_rows_they_had_without_the_run(self):
        r = next(r for r in self.off[0x0D].rows if r.move_id == "sp_charge:LK")
        self.assertEqual((r.st, r.act, r.rec), ("11", "8", "-"))

    def test_no_environment_variable_switches_the_run_off(self):
        # the switch is the module's `ROUTINE_RUN`, which only the tests set: a page built from a shell has the run (review L4)
        data = fd.load_char_binary(REPO, 0x0D)
        row = self._row(0x0D, "sp_charge:LK")
        r = row.recipe
        with mock.patch.dict(os.environ, {"MVC2_NO_ROUTINE_RUN": "1"}):
            run = gm.routine_run_of(data, row.states, row.routines, r["level"], r["air"], r["freeze"], True, r["facing"], r["sp_type"])
        self.assertIsNotNone(run)
        self.assertEqual(run.total, 55)

    def test_refill_gives_the_page_rows_values(self):
        for cid, page in self.pages.items():
            data = fd.load_char_binary(REPO, cid)
            for row in page.rows:
                if row.recipe.get("kind") not in ("spec", "hyper"):
                    continue
                with self.subTest(char=cid, move=row.move_id):
                    again = gm.refill(row, data, self.ref_damage, self.rules)
                    self.assertEqual((again.st, again.act, again.rec, again.hit, again.blk), (row.st, row.act, row.rec, row.hit, row.blk))


class TimerOverrideTests(unittest.TestCase):
    """Part 6.1 and 6.2: Cable's `sp_force` timer (71) and Strider's Wall Dash follow-up timer, through the build and `refill`."""

    @classmethod
    def setUpClass(cls):
        gm.SRC_ROOT = REPO
        ct.SOURCE_ROOT = REPO
        ref = fd.load_char_binary(REPO, 0, None)
        cls.ref_damage = fd.damage_durations(ref)
        cls.rules = c_data.parse_bounce_rules(REPO)
        build = lambda c: gm.build_page(REPO, c, None, bounce_rules=cls.rules, ref_damage=cls.ref_damage)
        cls.strider = build(0x05)
        cls.cable = build(0x34)
        with mock.patch.object(gm, "ROUTINE_RUN", False):
            cls.cable_off = build(0x34)

    def test_wall_dash_lists_its_timer(self):
        row = next(r for r in self.strider.rows if "wall_dash" in r.move_id)
        self.assertEqual(row.rec, "65")
        self.assertEqual(row.recipe.get("busy_timer", {}).get("ticks"), 33)

    def test_wall_dash_refill_replays_the_timer(self):
        row = next(r for r in self.strider.rows if "wall_dash" in r.move_id)
        again = gm.refill(row, fd.load_char_binary(REPO, 0x05), self.ref_damage, self.rules)
        self.assertEqual(again.rec, "65")

    def test_sp_force_takes_the_corrected_timer_without_the_run(self):
        rows = [r for r in self.cable_off.rows if r.move_id.startswith("sp_force:")]
        self.assertTrue(rows)
        for r in rows:
            with self.subTest(move=r.move_id):
                self.assertEqual(r.rec, "70")

    def test_the_run_leaves_the_sp_force_rows_where_the_timer_puts_them(self):
        on = {r.move_id: r.rec for r in self.cable.rows if r.move_id.startswith("sp_force:")}
        off = {r.move_id: r.rec for r in self.cable_off.rows if r.move_id.startswith("sp_force:")}
        self.assertEqual(on.keys(), off.keys())
        self.assertEqual(on, off)
        # the run gave the rows with it their numbers (review L6): without it both sides take the timer's path
        data = fd.load_char_binary(REPO, 0x34)
        for r in self.cable.rows:
            if not r.move_id.startswith("sp_force:"):
                continue
            with self.subTest(move=r.move_id):
                self.assertIsNotNone(r.run_busy)
                rc = r.recipe
                run = gm.routine_run_of(data, r.states, r.routines, rc["level"], rc["air"], rc["freeze"], True, rc["facing"], rc["sp_type"])
                self.assertIsNotNone(run)
                self.assertEqual(run.total, 80)
                self.assertEqual([s.tick for s in run.spawns if s.func.startswith("shl")], [10])
        for r in self.cable_off.rows:
            if r.move_id.startswith("sp_force:"):
                self.assertIsNone(r.run_busy)


class FacingTests(unittest.TestCase):
    """Review M1: P1 on the left of P2 faces right, `pl_dir` 1 (`src/pl_main.c:208`). Magneto's Electromagnetic Disruptor picks its
    second animation on `disp_dir` (`src/s_pl23.c:2494-2498`): the game plays 21:31 (LK) and 21:33 (HK), which the run now plays.
    The numbers are those the other facing gave (the two animations differ in fields the run does not read)."""

    @classmethod
    def setUpClass(cls):
        gm.SRC_ROOT = REPO
        ct.SOURCE_ROOT = REPO
        ref = fd.load_char_binary(REPO, 0, None)
        cls.page = gm.build_page(REPO, 0x23, None, bounce_rules=c_data.parse_bounce_rules(REPO), ref_damage=fd.damage_durations(ref))
        cls.data = fd.load_char_binary(REPO, 0x23)

    def test_the_page_runs_p1_facing_right(self):
        for vk, second, total in (("LK", 31, 111), ("HK", 33, 161)):
            row = next(r for r in self.page.rows if r.move_id == f"sp_sign:{vk}")
            r = row.recipe
            with self.subTest(version=vk):
                self.assertEqual(r["facing"], 1)
                runs = {f: gm.routine_run_of(self.data, row.states, row.routines, r["level"], r["air"], r["freeze"], True, f, r["sp_type"]) for f in (0, 1)}
                self.assertEqual((runs[1].states[1].group, runs[1].states[1].anim), (21, second))
                self.assertEqual(runs[1].total, total)
                self.assertEqual(runs[0].total, runs[1].total)
                self.assertEqual(runs[0].box_ticks, runs[1].box_ticks)


class MainRoutineTests(unittest.TestCase):
    """Review M2: the character's main routine (slot 0) runs before the move's routine in each tick (`src/pl_main.c:255`); a field it
    writes is the run's only where the main routine could be run exactly (the button rule of shape 9 included)."""

    MOVE = """
static void sp_m( PLAYER_WORK *pl_w )
{
	static void ( *m_jmp[])( PLAYER_WORK *pl_w ) = { m_init, m_wait, } ;
	m_jmp[pl_w->routine_2]( pl_w ) ;
}
static void m_init( PLAYER_WORK *pl_w )
{
	pl_w->routine_2 ++ ;
	pl_w->sub_no = 1 ;
	pl_w->timer0 = 5 ;
	pl_char_set( pl_w, Char_Special, 0 ) ;
}
static void m_wait( PLAYER_WORK *pl_w )
{
	pl_char_move( pl_w ) ;
	if( !pl_w->sub_no ) pl_stand_ret( pl_w ) ;
	if( !--pl_w->timer0 ) pl_stand_ret( pl_w ) ;
}
void pl0d_main( PLAYER_WORK *pl_w )
{
%s
}
"""

    def setUp(self):
        ct.unknown_log.clear()

    def _run(self, main_body, main="pl0d_main"):
        src = mc._src_from_text(self.MOVE % main_body)
        return _run(0x0D, "sp_m", 0, source=src, main=main)

    def test_without_the_main_routine_the_timer_ends_the_move(self):
        self.assertEqual(self._run("", main=None).total, 5)

    def test_a_write_from_the_buttons_takes_the_button_rule(self):
        # the kick is not held (shape 9): the main routine writes 0, and the move ends on its second call
        body = "\tif( pl_w->routine_2 ){ if( pl_w->pl_sw_now & KEY_KICK ) pl_w->sub_no = 1 ; else pl_w->sub_no = 0 ; }"
        self.assertEqual(self._run(body).total, 1)

    def test_a_branch_whose_arms_agree_is_joined(self):
        body = "\tif( pl_w->routine_2 ){ pl_w->sub_no = 1 ; if( pl_w->catch_flag & 1 ) pl_w->sub_no = 1 ; }"
        self.assertEqual(self._run(body).total, 5)

    def test_a_branch_whose_arms_differ_makes_the_field_not_known(self):
        body = "\tif( pl_w->routine_2 ){ if( pl_w->catch_flag ) pl_w->sub_no = 0 ; }"
        self.assertIsNone(self._run(body))
        self.assertTrue(any("sub_no" in why for _, why in ct.unknown_log))

    def test_a_main_routine_the_run_cannot_read_makes_its_fields_not_known(self):
        body = "\tmystery_call( pl_w ) ;\n\tpl_w->sub_no = 1 ;"
        self.assertIsNone(self._run(body))

    def test_hulk_charge_lever_ck_keeps_the_charge_numbers(self):
        # `charge_lever_ck` (src/s_pl0d.c:288-312) writes `sub_no` from the kick: not held, 0, the value the move set at :1137;
        # its guard test (:307-309) writes 0 again and is joined
        src = mc._load_src(gm.SRC_ROOT / "src" / "s_pl0d.c")
        self.assertTrue({"sub_no", "type", "sub_type"} <= rr.main_routine_writes(src.funcs, "pl0d_main"))
        # `crush_timer` (:316-323) tests `pl_sp_type`: the run holds the charge's own type, which its command starts
        self.assertEqual(gm.move_sp_type(0x0D, [0, 1, 7, 8]), 0)
        self.assertEqual(_run(0x0D, "charge_ground", 0, main="pl0d_main", sp_type=0).total, 55)
        self.assertEqual(_run(0x0D, "charge_ground", 1, main="pl0d_main", sp_type=0).total, 87)
        # without `sp_type`, `charge_lever_ck` leaves `sub_no == 0` on both arms (with `pl_sw_now` recorded in the unioned trace)
        # while `crush_timer` only touches `wall_ng_timer` and `lw->crush_time`, so `charge_ground` still holds `total == 55`
        no_type = _run(0x0D, "charge_ground", 0, main="pl0d_main")
        self.assertIsNotNone(no_type)
        self.assertEqual(no_type.total, 55)
        self.assertTrue(any(f == "pl_sw_now" for _, _, _, f in no_type.trace))


class ShotWriteTests(unittest.TestCase):
    """Review L1: a shot that writes its fighter's fields on any tick makes them not known from the tick after it is made; a
    write made only on a hit is left out (the harness measures the timing on the whiff pass)."""

    def test_the_rafale_hand_writes_sub_no_only_on_a_hit(self):
        w = rr.shot_master_writes("shl13_00", 6)
        self.assertNotIn("shl13_00.c:1434", w.get("sub_no", []))  # under `if( ew->hit_flag < 0 )`, :1430
        self.assertNotIn("shl13_00.c:1545", w.get("sub_no", []))  # ef_rafale_catch_ck, called from :1431 only
        self.assertNotIn("timer0", w)
        self.assertIn("shl13_00.c:1452", w["cg_type"])  # ef_rafale_reach clears it whenever the fighter's row has a type

    def test_rafale_cannon_reads_the_cg_type_its_hand_clears(self):
        ct.unknown_log.clear()
        self.assertIsNone(_run(0x13, "sp_rafale", 0, airborne=False, facing=1, main="pl13_main"))
        self.assertTrue(any("rafale_shot" in why for _, why in ct.unknown_log))

    def test_the_type_picks_the_shots_routines(self):
        # the type-6 hand does not reach the writes of the other kinds of shl13_00 (`sub_no` at :2147, :2300)
        w = rr.shot_master_writes("shl13_00", 6)
        self.assertFalse({"shl13_00.c:2147", "shl13_00.c:2300"} & set(w.get("sub_no", [])))
        every = rr.shot_master_writes("shl13_00", None)
        self.assertIn("shl13_00.c:2300", every.get("sub_no", []))


def _row_run(char_id, key, vkey, presses=False):
    """The run the generator makes for one version of a catalog move (`gen_movelists.routine_run_of`)."""
    cat = mc.build_catalog(gm.SRC_ROOT, char_id)
    m = next(x for x in cat.moves if x.key == key)
    air = m.command.startswith("air ")
    sts = m.states_for(vkey, air=air)
    states = [(s.group, s.anim, s.effect) for s in sts]
    routines = {(s.group, s.anim): tuple(s.funcs) for s in sts if s.funcs}
    data = fd.load_char_binary(REPO, char_id)
    freeze = gm.super_freeze_ticks(gm.SRC_ROOT) if m.super_freeze else 0
    return gm.routine_run_of(
        data, states, routines, gm.move_level(m, vkey), air, freeze, True, 1, gm.move_sp_type(char_id, m.sp_types), presses,
        gm.move_act_st(char_id, m.sp_types), m.start_routine_2.get("air" if air else "ground"),
    )


class Task43dShapeTests(unittest.TestCase):
    """Task 4.3d: the C shapes the integer run reads since then, each on a made-up routine on Hulk's animation 21:0 (the timer
    form `!--pl_w->timer0` ends the move on the call after the count, so a timer of N gives a total of N)."""

    SRC = """
static void sp_a( PLAYER_WORK *pl_w )
{
	static void ( *a_jmp[])( PLAYER_WORK *pl_w ) = { a_init, a_wait, } ;
	a_jmp[pl_w->routine_2]( pl_w ) ;
}
static void a_init( PLAYER_WORK *pl_w )
{
	pl_w->routine_2 ++ ;
	pl_char_set( pl_w, Char_Special, 0 ) ;
%s
}
static void a_wait( PLAYER_WORK *pl_w )
{
	pl_char_move( pl_w ) ;
%s
	if( !--pl_w->timer0 ) pl_stand_ret( pl_w ) ;
}
"""

    def setUp(self):
        ct.unknown_log.clear()

    def _run(self, init, wait="", **kw):
        return _run(0x0D, "sp_a", 0, source=mc._src_from_text(self.SRC % (init, wait)), **kw)

    def test_hi_byte_and_lo_byte_read_the_signed_bytes_of_a_field(self):
        # include/player.h:57-58: the high and the low byte of a little-endian word, each a signed char; cg_rival is Sint16
        init = "\tpl_w->cg_rival = 0x03FF ;\n\tpl_w->timer0 = HI_BYTE( pl_w->cg_rival ) * 4 + LO_BYTE( pl_w->cg_rival ) ;"
        self.assertEqual(self._run(init).total, 3 * 4 - 1)

    def test_hi_byte_of_a_value_the_run_does_not_hold_gives_none(self):
        init = "\tpl_w->timer0 = 5 ;"
        self.assertIsNone(self._run(init, "\tif( HI_BYTE( pl_w->hit_flag ) ) pl_stand_ret( pl_w ) ;"))

    def test_the_animation_row_loads_cg_rival(self):
        # the row's last word as a Sint16 (include/pl_work.h:124), which HI_BYTE splits into the code and the hold position
        data = fd.load_char_binary(REPO, 0x1B)  # Chun-Li has a row whose word is 0xFF00
        m = rr.Machine({}, {}, {}, data, 0, None, rr.HOOKS)
        idx = next(i for i, r in enumerate(data.rows) if r.rival & 0x8000)
        w = rr.Work()
        m._load_row(w, idx)
        self.assertEqual(w.fields["cg_rival"], (data.rows[idx].rival & 0xFFFF) - 0x10000)

    def test_a_vs_sys_count_the_move_writes_is_kept_nowhere(self):
        # `vs_sys_w->atck_cnt[pl_w->pl_no] ++` (src/s_pl15.c:1689): the run goes on; a read of the member after gives None
        init = "\tpl_w->timer0 = 5 ;\n\tvs_sys_w->atck_cnt[pl_w->pl_no] ++ ;"
        self.assertEqual(self._run(init).total, 5)
        self.assertIsNone(self._run(init, "\tif( vs_sys_w->atck_cnt[0] ) pl_stand_ret( pl_w ) ;"))

    def test_a_screen_write_is_kept_nowhere_and_a_screen_read_gives_none(self):
        init = "\tpl_w->timer0 = 5 ;\n\tscr_work.quake_level = 1 ;\n\tscr_work.quake_flag = 1 ;"
        self.assertEqual(self._run(init).total, 5)
        self.assertIsNone(self._run(init, "\tif( scr_work.quake_flag ) pl_stand_ret( pl_w ) ;"))

    def test_a_macro_of_the_file_is_read_where_the_routine_names_it(self):
        text = "#define LW\t( ( PL29_LOCAL_W * )pl_w->tlocal )\n#define F(x)\t( x )\n#define TEN 10\n"
        self.assertEqual(rr.file_defines(text), {"LW": "( ( PL29_LOCAL_W * )pl_w->tlocal )", "TEN": "10"})
        init = "\tpl_w->timer0 = T5 ;"
        self.assertEqual(self._run(init, file_defs={"T5": "( 2 + 3 )"}).total, 5)
        self.assertIsNone(self._run(init))

    def test_juggernaut_punch_and_quake_read_lw(self):
        # `#define LW ( ( PL29_LOCAL_W * )pl_w->tlocal )` (src/s_pl29.c:24) and the screen quake of punch_end (:1070-1071);
        # the totals are st + act + rec - 1 of the measured rows (docs/movelists/mismatches.json: 23/9/62 and 18/6/56)
        self.assertEqual(_row_run(0x29, "sp_punch", "HP").total, 23 + 9 + 62 - 1)
        self.assertEqual(_row_run(0x29, "sp_quake", "HP").total, 18 + 6 + 56 - 1)

    def test_a_button_read_while_the_input_presses_buttons_gives_none(self):
        init = "\tpl_w->timer0 = 5 ;"
        wait = "\tif( pl_w->pl_sw_now & KEY_KICK ) pl_w->timer0 = 9 ;"
        self.assertEqual(self._run(init, wait).total, 5)
        self.assertIsNone(self._run(init, wait, presses=True))
        self.assertTrue(any("presses buttons" in why for _, why in ct.unknown_log))

    def test_chun_li_hyakuretsukyaku_mashed_gives_none(self):
        # the job mashes LK; the move reads `pl_sw_now & KEY_KICK` in every call (src/s_pl1b.c:1861): measured total 74, not
        # the 38 the button rule gives
        self.assertIsNone(_row_run(0x1B, "sp_hyakuretsu", "LK", presses=True))

    def test_presses_in_move(self):
        self.assertFalse(gm.presses_in_move("236,LP"))
        self.assertFalse(gm.presses_in_move(""))
        self.assertTrue(gm.presses_in_move("LK,LK,LK,LK"))
        self.assertTrue(gm.presses_in_move("236,HP,w:20,HP"))
        self.assertTrue(gm.presses_in_move("[HP]"))

    def test_the_act_st_the_command_sets(self):
        # Ryu's hadou_ck sets N_SPECIAL after its check (src/s_pl00.c:133-139); his Shinkuu Hadouken is a hyper, N_SUPER
        self.assertEqual(gm.move_act_st(0x00, [0]), 21)
        self.assertEqual(gm.move_act_st(0x00, [5]), 29)

    def test_the_run_starts_with_the_act_st_the_main_routine_tests(self):
        main = "void pl0d_main( PLAYER_WORK *pl_w )\n{\n\tif( pl_w->act_st != N_SPECIAL ) pl_w->timer0 = 1 ;\n}\n"
        src = mc._src_from_text(self.SRC % ("\tpl_w->timer0 = 5 ;", "") + main)
        self.assertEqual(_run(0x0D, "sp_a", 0, source=src, main="pl0d_main", act_st=21).total, 5)
        self.assertEqual(_run(0x0D, "sp_a", 0, source=src, main="pl0d_main", act_st=29).total, 1)
        self.assertIsNone(_run(0x0D, "sp_a", 0, source=src, main="pl0d_main"))

    def test_a_hit_stop_the_main_routine_sets_gives_none(self):
        # pl_move_fight calls the move only outside a hit stop (src/pl_main.c:259-267), which the run does not model
        main = "void pl0d_main( PLAYER_WORK *pl_w )\n{\n\tif( pl_w->routine_2 ) pl_w->hit_stop = 3 ;\n}\n"
        src = mc._src_from_text(self.SRC % ("\tpl_w->timer0 = 5 ;", "") + main)
        self.assertIsNone(_run(0x0D, "sp_a", 0, source=src, main="pl0d_main"))
        self.assertTrue(any("hit stop" in why for _, why in ct.unknown_log))


class MainPathTests(unittest.TestCase):
    """Task 4.3d: a test in the main routine on a value the run does not hold is followed both ways (`Machine._main_paths`)."""

    def setUp(self):
        ct.unknown_log.clear()

    def _run(self, body):
        return MainRoutineTests()._run(body)

    def test_both_sides_of_an_and_are_followed(self):
        # every path leaves sub_no at 1: the move's timer ends it
        self.assertEqual(self._run("\tif( pl_w->routine_2 && pl_w->catch_flag ) pl_w->sub_no = 1 ;").total, 5)

    def test_paths_that_leave_a_field_at_two_values_make_it_not_known(self):
        self.assertIsNone(self._run("\tif( pl_w->routine_2 && ( pl_w->wall_flag || pl_w->catch_flag ) ) pl_w->sub_no = 0 ;"))

    def test_a_field_no_path_changes_keeps_its_value(self):
        # Sakura's main routine clears her armour flag on a hit (src/s_pl22.c:431-442): the timer the move set is kept
        body = "\tif( pl_w->catch_flag ){ pl_w->dmg_flag = 0 ; pl_w->sub_no = 1 ; }"
        self.assertEqual(self._run(body).total, 5)

    def test_a_path_that_ends_the_move_makes_the_main_routine_not_known(self):
        # the main routine's writes then read None; sub_no is one of them, and the move reads it
        self.assertIsNone(self._run("\tif( pl_w->routine_2 && pl_w->catch_flag ){ pl_w->sub_no = 0 ; pl_stand_ret( pl_w ) ; }"))


class Round9RunTests(unittest.TestCase):
    """Round 9 (task 9a): hit_flag on the whiff pass, press checks with nothing pressed, no-END animations, pl_frame_jump
    during the freeze, and run-start shapes (routine_2, COL_WORK, target_w, convergent unknown if)."""

    def test_hit_flag_reads_zero_on_whiff_for_both_versions(self):
        # 00:sp_shouryu LP and HP: measured 4/14/38 (total 55) and 5/22/59 (total 85)
        lp = _row_run(0x00, "sp_shouryu", "LP")
        hp = _row_run(0x00, "sp_shouryu", "HP")
        self.assertIsNotNone(lp)
        self.assertIsNotNone(hp)
        self.assertEqual((lp.total, hp.total), (55, 85))

    def test_renda_check_reads_zero_when_nothing_pressed_and_none_when_mashed(self):
        # 24:sp_shaft and 27:sp_shinryuu call sw_renda_ck (src/pl_com.c:1486-1492)
        self.assertIsNotNone(_row_run(0x24, "sp_shaft", "*"))
        self.assertIsNotNone(_row_run(0x27, "sp_shinryuu", "*"))
        self.assertIsNone(_row_run(0x24, "sp_shaft", "*", presses=True))

    def test_a_press_edge_is_not_known_on_tick_1_and_a_held_button_until_the_hold_ends(self):
        # pl_sw_set (src/pl_sub.c:766-767): pl_sw_now is the press edge and pl_sw_new the buttons that are down; the harness holds
        # the command's last step for 3 frames (training_measure.c:652). On the made-up routine a_init runs on tick 1 and a_wait
        # from tick 2, where timer0 reads 7 - tick on entry
        ct.unknown_log.clear()
        shapes = Task43dShapeTests()
        init = "\tpl_w->timer0 = 5 ;"
        base = shapes._run(init).total
        edge = "\tif( pl_w->pl_sw_now & KEY_PUNCH ) pl_w->timer0 = 9 ;"
        self.assertIsNone(shapes._run(init + "\n" + edge))
        self.assertEqual(shapes._run(init, edge).total, base)
        held = "\tif( pl_w->timer0 == %d && ( pl_w->pl_sw_new & KEY_PUNCH ) ) pl_w->timer0 = 9 ;"
        self.assertIsNone(shapes._run(init, held % 4))  # tick 3: the button is still down
        self.assertEqual(shapes._run(init, held % 3).total, base)  # tick 4: released
        # sw_renda_ck tests the edge pl_now_lvbt (src/pl_com.c:1490): not known on tick 1, 0 on tick 2 with the button still down
        renda = "\tif( sw_renda_ck( pl_w ) ) pl_w->timer0 = 9 ;"
        self.assertIsNone(shapes._run(init + "\n" + renda))
        self.assertEqual(shapes._run(init, renda).total, base)

    def test_sp_ok_ck_with_a_custom_special_cancel_row_for_the_fighter(self):
        # sp_ok_common_ck (src/pl_com.c:1347-1352): in N_SPECIAL the custom branch is taken when cancel_rules[] gives bit 0x02 and
        # hit_flag or cancel_timer > 0 holds; act_st_set leaves cancel_timer at -1 (src/pl_act.c:1227)
        shapes = Task43dShapeTests()
        init = "\tpl_w->timer0 = 5 ;"
        wait = "\tif( sp_ok_ck( pl_w ) ) pl_w->timer0 = 9 ;"
        base = shapes._run(init).total
        self.assertEqual(shapes._run(init, wait, act_st=21).total, base)
        with mock.patch.object(rr, "custom_sp_types", return_value=frozenset({0x0D})):
            self.assertEqual(shapes._run(init, wait, act_st=21).total, base)  # hit_flag 0 and cancel_timer -1: still 0
            self.assertIsNone(shapes._run(init + "\n\tpl_w->cancel_timer = 16 ;", wait, act_st=21))
        self.assertEqual(shapes._run(init + "\n\tpl_w->cancel_timer = 16 ;", wait, act_st=21).total, base)

    def test_animation_without_end_runs_into_following_rows(self):
        # 20:sp_delta LK and HK: 21:0/21:1 have no END_OF_DATA and run into 21:28/21:29 (data/char_20.c:1567-1600)
        # measured 7/34(30)/34 (total 74) and 7/40(36)/34 (total 80)
        lk = _row_run(0x20, "sp_delta", "LK")
        hk = _row_run(0x20, "sp_delta", "HK")
        self.assertEqual((lk.total, hk.total), (74, 80))

    def test_pl_frame_jump_during_freeze_matches_cyclone_and_rasetsu(self):
        # 37:sp_cyclone: 22:11 rows 4-6 (prm 0x80, 0x80, 0x83) stepped 45 times by pl_frame_jump (src/pl_sub.c:1591-1613)
        # 12:sp_rasetsu: 22:1 rows 2-15 (prm 0x80) stepped 45 times; measured st 26 (cyclone) and 28 (rasetsu)
        ct.unknown_log.clear()
        cyc = _row_run(0x37, "sp_cyclone", "*")
        self.assertIsNotNone(cyc, ct.unknown_log[-5:])
        d37 = fd.load_char_binary(REPO, 0x37)
        t37 = rr.timing_from_run(cyc, d37, fd.TimingResult(startup=1))
        self.assertEqual((t37.startup, t37.active, t37.recovery), (26, 49, 28))
        ct.unknown_log.clear()
        ras = _row_run(0x12, "sp_rasetsu", "*")
        self.assertIsNotNone(ras, ct.unknown_log[-5:])
        d12 = fd.load_char_binary(REPO, 0x12)
        t12 = rr.timing_from_run(ras, d12, fd.TimingResult(startup=1))
        self.assertEqual(t12.startup, 28)

    def test_start_routine_2_col_work_target_w_and_hyper_timer(self):
        # 30:sp_jdestroyer starts at routine_2 = 9 (src/s_pl30.c:257): measured 23/16/12 (total 50 + 1 flash)
        cat30 = mc.build_catalog(gm.SRC_ROOT, 0x30)
        m30 = next(x for x in cat30.moves if x.key == "sp_jdestroyer")
        self.assertEqual(m30.start_routine_2.get("air"), 9)
        jd = _row_run(0x30, "sp_jdestroyer", "*")
        self.assertIsNotNone(jd)
        d30 = fd.load_char_binary(REPO, 0x30)
        t30 = rr.timing_from_run(jd, d30, fd.TimingResult(startup=1))
        self.assertEqual((t30.startup, t30.active, t30.recovery), (23, 16, 12))
        # 12:sp_black: pl12_main (COL_WORK, Sys) + sp_start_set/sp_end_set/black_move on lw->hyper_timer
        blk = _row_run(0x12, "sp_black", "*")
        self.assertIsNotNone(blk)
        # 08:sp_leap: pl08_main shadow_col_set (COL_WORK, src/s_pl08.c:349-369)
        ct.unknown_log.clear()
        self.assertIsNotNone(_row_run(0x08, "sp_leap", "*"), ct.unknown_log[-5:])
        # 02:sp_crossfire: em = pl_w->target_w; lw->em_type = em->pl_type (src/s_pl02.c:1838-1839) does not stop on em->pl_type
        ct.unknown_log.clear()
        _row_run(0x02, "sp_crossfire", "*")
        self.assertFalse(any("1839" in why for _, why in ct.unknown_log))

    def test_unreadable_routine_still_gives_none(self):
        src = mc._src_from_text(
            "static void sp_u( PLAYER_WORK *pl_w )\n{\n\tpl_char_set( pl_w, Char_Special, 0 ) ;\n"
            "\tif( pl_w->catch_flag ) pl_w->timer0 = 1 ;\n\tif( pl_w->timer0 ) pl_stand_ret( pl_w ) ;\n}\n"
        )
        self.assertIsNone(_run(0x0D, "sp_u", 0, source=src))

    def test_item6_rocket_nightmare_storm_flammeile_engetsu(self):
        # 11:sp_rocket: BUTTON_HELD fork in pl11_main + trace union across paths (src/s_pl11.c:366)
        r11 = _row_run(0x11, "sp_rocket", "*")
        self.assertIsNotNone(r11)
        t11 = rr.timing_from_run(r11, fd.load_char_binary(REPO, 0x11), fd.TimingResult(startup=1))
        self.assertEqual((t11.startup, t11.active, t11.recovery), (9, 4, 261))
        # 26:sp_nightmare: pure-RHS && (None && 0 -> 0) and HI_BYTE lvalue (src/s_pl26.c:2147,2201); st/act are the
        # measured 31/65(61) (tools/movelist_measured/char_26.txt:31); rec 22 is the calculator's current value: the measured
        # line carries keep_rec, so its rec column is a copy of the computed one (tools/gen_movelists.py:1978-1980)
        r26 = _row_run(0x26, "sp_nightmare", "*")
        self.assertIsNotNone(r26)
        t26 = rr.timing_from_run(r26, fd.load_char_binary(REPO, 0x26), fd.TimingResult(startup=1))
        self.assertEqual((t26.startup, t26.active, t26.active_hits, t26.recovery), (31, 65, 61, 22))
        # 38:sp_storm: Shl38_01_set, work_rest_cnt, push_bit, work_no, label fall-through (src/s_pl38.c:1094,1261);
        # st/act are the measured 37/10 (tools/movelist_measured/char_38.txt:28); rec 39 is the calculator's current value: the
        # measured line carries keep_rec, so the page shows the computed rec (tools/gen_movelists.py:1978-1980)
        r38 = _row_run(0x38, "sp_storm", "*")
        self.assertIsNotNone(r38)
        t38 = rr.timing_from_run(r38, fd.load_char_binary(REPO, 0x38), fd.TimingResult(startup=1))
        self.assertEqual((t38.startup, t38.active, t38.recovery), (37, 10, 39))
        # 13:sp_flammeile: scr_work.stage_top (src/scr.c:364)
        r13 = _row_run(0x13, "sp_flammeile", "*")
        self.assertIsNotNone(r13)
        t13 = rr.timing_from_run(r13, fd.load_char_binary(REPO, 0x13), fd.TimingResult(startup=1))
        self.assertEqual((t13.startup, t13.active, t13.recovery), (7, 30, 21))
        # 12:sp_engetsu: pl_type/work_kind on fighter (src/pl_sub.c:352,363)
        r12 = _row_run(0x12, "sp_engetsu", "*")
        self.assertIsNotNone(r12)
        t12 = rr.timing_from_run(r12, fd.load_char_binary(REPO, 0x12), fd.TimingResult(startup=1))
        self.assertEqual((t12.startup, t12.active, t12.active_hits, t12.recovery), (16, 5, 3, 113))
        # SHL37_02_LW macro parsed into _File.lw_macros (src/shl37_02.c:155)
        from . import routine_run_effects as fx
        self.assertIn("SHL37_02_LW", fx._file("shl37_02").lw_macros)
        # 26:sp_field: LP box appears at tick 45 (<= 50); HP shot is still flying at tick 50 (box at 105), so shot_box_pending
        lp26 = _row_run(0x26, "sp_field", "LP")
        hp26 = _row_run(0x26, "sp_field", "HP")
        self.assertIsNotNone(lp26)
        self.assertIsNotNone(hp26)
        self.assertEqual(lp26.shot_box_tick, 45)
        self.assertIsNone(hp26.shot_box_tick)
        self.assertTrue(hp26.shot_box_pending)


class StopGainRuleTests(unittest.TestCase):
    """Task 9e, Rule A (`gen_movelists.leave_kind`, `stop_gain_rule`): the gain of the hit stop is taken only where the state
    that holds the hit leaves on its animation's END. Each branch on a made-up routine."""

    def kind(self, body, hit_flag=0, extra=""):
        text = "static void b_move( PLAYER_WORK *pl_w )\n{\n%s\n}\n%s" % (body, extra)
        return gm.leave_kind(mc._src_from_text(text).funcs, "b_move", hit_flag)

    def test_end(self):
        self.assertEqual(self.kind("\tif( pl_char_move( pl_w ) < 0 ) pl_stand_ret( pl_w ) ;"), ("end", True))

    def test_a_counter_the_routine_counts(self):
        self.assertEqual(self.kind("\tpl_char_move( pl_w ) ;\n\tif( !--pl_w->timer0 ) pl_w->routine_2 ++ ;"), ("counter", True))

    def test_a_position_a_called_routine_moves(self):
        mover = "static void b_fly( PLAYER_WORK *pw )\n{\n\tpw->pos.y += pw->spd.y ;\n}\n"
        body = "\tb_fly( pl_w ) ;\n\tpl_char_move( pl_w ) ;\n\tif( pl_w->pos.y <= pl_w->ground_y ) pl_w->routine_2 ++ ;"
        self.assertEqual(self.kind(body, extra=mover), ("counter", True))

    def test_a_leave_in_a_called_routine_is_read_in_place(self):
        lander = ("static void b_land( PLAYER_WORK *pw )\n{\n\tpw->pos.y += pw->spd.y ;\n"
                  "\tif( pw->pos.y <= pw->ground_y ) pw->routine_2 ++ ;\n}\n")
        self.assertEqual(self.kind("\tpl_char_move( pl_w ) ;\n\tb_land( pl_w ) ;", extra=lander), ("counter", True))

    def test_an_early_return_guards_what_follows(self):
        body = "\tpl_char_move( pl_w ) ;\n\tpl_w->pos.y += pl_w->spd.y ;\n\tif( pl_w->pos.y > pl_w->ground_y ) return ;\n\tpl_w->routine_2 ++ ;"
        self.assertEqual(self.kind(body), ("counter", True))
        self.assertEqual(self.kind("\tpl_char_move( pl_w ) ;\n\tpl_w->routine_2 ++ ;"), (None, False))

    def test_cg_type(self):
        self.assertEqual(self.kind("\tpl_char_move( pl_w ) ;\n\tif( pl_w->cg_type ) pl_w->routine_2 ++ ;"), ("type", True))
        body = "\tpl_char_move( pl_w ) ;\n\tif( pl_w->cg_type ){ pl_w->routine_2 ++ ; pl_char_set( pl_w, Char_Special, 3 ) ; }"
        self.assertEqual(self.kind(body), ("type", False))

    def test_a_hit_test_picks_a_branch(self):
        # the hit decides which write a counter times (`src/s_pl2b.c:1443-1475`); a branch the pass does not take is left out
        body = ("\tpl_char_move( pl_w ) ;\n\tif( !--pl_w->timer0 ){\n\t\tif( pl_w->hit_flag & HR_GUARD ) pl_w->routine_2 = 3 ;\n"
                "\t\telse pl_w->routine_2 ++ ;\n\t}\n\tif( pl_w->hit_flag & HR_GUARD ) pl_stand_ret( pl_w ) ;")
        self.assertEqual(self.kind(body, gm.HIT_ON_HIT), ("counter", True))
        # with the guard bit the second test leaves at once: a leave the hit times alone has no kind
        self.assertEqual(self.kind(body, rr.HIT_GUARDED), (None, False))

    def test_kinds_that_differ_give_none(self):
        body = "\tif( pl_char_move( pl_w ) < 0 ) pl_stand_ret( pl_w ) ;\n\tif( !--pl_w->timer0 ) pl_w->routine_2 ++ ;"
        self.assertEqual(self.kind(body), (None, False))

    def test_stop_gain_rule(self):
        src = mc._src_from_text(
            "static void c_a( PLAYER_WORK *pl_w )\n{\n\tpl_char_move( pl_w ) ;\n\tif( pl_w->cg_type ) pl_w->routine_2 ++ ;\n}\n"
            "static void c_b( PLAYER_WORK *pl_w )\n{\n\tif( pl_char_move( pl_w ) < 0 ) pl_stand_ret( pl_w ) ;\n}\n"
            "static void c_c( PLAYER_WORK *pl_w )\n{\n\tpl_char_move( pl_w ) ;\n\tif( !--pl_w->timer0 ) pl_stand_ret( pl_w ) ;\n}\n"
        )
        run = mock.Mock(steppers=((5, "c_a"), (6, "c_a"), (7, "c_b")))
        rows = [(0, 0, 0)] * 4
        # a cg_type state that sets no animation hands its animation on: the next state's END decides
        self.assertTrue(gm.stop_gain_rule(src.funcs, run, 4, 0, rows, 0))
        # a row whose cg_prm makes the step skip a row (src/pl_sub.c:1597-1612): not decided
        self.assertIsNone(gm.stop_gain_rule(src.funcs, run, 4, 0, [(0, 0x81, 0)] * 4, 0))
        self.assertFalse(gm.stop_gain_rule(src.funcs, mock.Mock(steppers=((5, "c_c"),)), 4, 0, rows, 0))
        # no state steps the animation on the tick after the stop
        self.assertIsNone(gm.stop_gain_rule(src.funcs, mock.Mock(steppers=((6, "c_c"),)), 4, 0, rows, 0))


class GuardedPassTests(unittest.TestCase):
    """Task 9e, Rule B: the guarded pass (`routine_run(..., guard=(T, S))`) sets `hit_flag` to HR_HIT | HR_GUARD after the
    move's call of tick T, runs the main routine alone through the S ticks of the stop, and goes on to the end. Made-up routines
    on Hulk's animation 21:0, as `Task43dShapeTests` (a timer of N gives a total of N)."""

    SRC = Task43dShapeTests.SRC

    def setUp(self):
        ct.unknown_log.clear()

    def _run(self, wait, **kw):
        return _run(0x0D, "sp_a", 0, source=mc._src_from_text(self.SRC % ("\tpl_w->timer0 = 20 ;", wait)), **kw)

    def test_hit_guarded_is_the_sint8_of_0x81(self):
        self.assertEqual(rr.HIT_GUARDED, -127)

    def test_a_guard_test_cuts_the_timer(self):
        wait = "\tif( pl_w->hit_flag & HR_GUARD ) pl_w->timer0 = 1 ;"
        whiff = self._run(wait)
        self.assertEqual(whiff.total, 20)
        self.assertTrue(any(t > 5 for t in whiff.hit_reads))  # the routine reads hit_flag after the hit tick
        # ticks 2 to 5 count 20 down to 16; on tick 6, the first after the stop, the test sets 1 and the count ends the move
        self.assertEqual(self._run(wait, guard=(5, 3)).total, 5)
        self.assertEqual(self._run(wait, guard=(9, 3)).total, 9)

    def test_a_test_of_the_hit_bit_alone_takes_the_hit_branch_too(self):
        # a guarded hit holds HR_HIT as well (`src/hit.c:146`, `src/pl_dmg.c:561`)
        self.assertEqual(self._run("\tif( pl_w->hit_flag & HR_HIT ) pl_w->timer0 = 1 ;", guard=(5, 3)).total, 5)

    def test_without_a_test_of_hit_flag_the_pass_is_the_whiff_pass(self):
        whiff = self._run("")
        self.assertEqual(whiff.hit_reads, ())
        self.assertEqual(self._run("", guard=(5, 3)).total, whiff.total)

    def test_a_re_arm_after_the_guard_makes_hit_flag_not_known(self):
        # `HIT_RESET` (include/pl_def.h:22-26) arms the attack again: a later box may touch the guard or not
        wait = "\tif( pl_w->hit_flag ){ HIT_RESET( pl_w ) ; }\n\tif( pl_w->timer0 == 10 && pl_w->hit_flag ) pl_w->timer0 = 1 ;"
        self.assertEqual(self._run(wait).total, 20)
        self.assertIsNone(self._run(wait, guard=(5, 3)))


if __name__ == "__main__":
    unittest.main()
