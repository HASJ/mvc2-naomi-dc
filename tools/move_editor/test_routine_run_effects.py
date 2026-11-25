"""Tests of `routine_run_effects` (stage 4.3c): the effect a move spawns runs on the run's executor after the fighter, in
the order of the work lists, and the fighter reads what it writes one tick later.

Run from tools/:  python -m unittest move_editor.test_routine_run_effects
"""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import gen_movelists as gm  # noqa: E402
from move_editor import c_data  # noqa: E402
from move_editor import code_timing as ct  # noqa: E402
from move_editor import frame_data as fd  # noqa: E402
from move_editor import move_catalog as mc  # noqa: E402
from move_editor import routine_run as rr  # noqa: E402
from move_editor import routine_run_effects as fx  # noqa: E402

REPO = Path(__file__).resolve().parent.parent.parent


def _src(char_id):
    return mc._load_src(gm.SRC_ROOT / "src" / f"s_pl{char_id:02x}.c")


def _run(char_id, entry, level, **kw):
    src = _src(char_id)
    data = fd.load_char_binary(REPO, char_id)
    kw.setdefault("main", f"pl{char_id:02x}_main")
    kw.setdefault("facing", 1)
    kw.setdefault("airborne", False)
    return rr.routine_run(src.funcs, src.tables, gm._consts_for(char_id, src), data, entry, level, int_tables=src.int_tables, **kw)


class DhalsimFlameTests(unittest.TestCase):
    """X66 and X67 (spec 4.7, R3 Cause E): `sp_frei_shot` and `sp_brast_shot` make the flame on the shot row and wait in
    `sp_frei_wait` / `sp_brast_wait` until the flame sets `ef_end_flag` (`src/s_pl25.c:1555-1632`); the flame counts
    `timer0 = 20` (light) or 60 (heavy) and goes to its closing animation on the next `type` row (`src/shl25_01.c:74-136`,
    `src/shl25_03.c:73-140`)."""

    def test_yoga_flame_lp(self):
        # the flame leaves on call 25 (st 25); 20:3 ends on call 75 and sets the flag; the fighter sees it on 76 and resumes on
        # 77 from frame 6; frames 6 to 8 are 10 ticks, so pl_char_move steps past END on 87: T = 86 (X67)
        res = _run(0x25, "sp_frei", 0)
        self.assertIsNotNone(res)
        self.assertEqual((res.total, [s.tick for s in res.spawns], res.shot_box_tick), (86, [25], 25))

    def test_yoga_flame_hp(self):
        # timer0 = 60: the closing animation starts on flame tick 73; the flag on 123, seen on 124, resume on 125, T = 138 (X67)
        res = _run(0x25, "sp_frei", 1)
        self.assertIsNotNone(res)
        self.assertEqual((res.total, [s.tick for s in res.spawns], res.shot_box_tick), (138, [31], 31))

    def test_yoga_blast_lk_and_hk(self):
        # X66: busy 66 = 15 + 51 and 119 = 19 + 100
        lk, hk = _run(0x25, "sp_brast", 0), _run(0x25, "sp_brast", 1)
        self.assertEqual((lk.total, lk.shot_box_tick), (66, 15))
        self.assertEqual((hk.total, hk.shot_box_tick), (119, 19))

    def test_the_flame_is_not_a_state_of_the_move(self):
        # the flame's own pl_char_set calls (20:2, 20:3) are not RunStates: the row's checks read the fighter's states only
        res = _run(0x25, "sp_frei", 0)
        self.assertEqual([(s.group, s.anim) for s in res.states], [(21, 1)])

    def test_the_flame_reads_hit_box_no_as_zero_and_the_trace_says_so(self):
        res = _run(0x25, "sp_frei", 0)
        reads = [t for t in res.trace if t[3] == "hit_box_no"]
        self.assertTrue(reads)
        self.assertEqual(reads[0][0], 25)  # the flame's first pass is in the tick of the spawn
        self.assertTrue(all(r[1].startswith("shl25_01") for r in reads))

    def test_the_page_rows_take_the_runs_numbers(self):
        gm.SRC_ROOT = REPO
        ct.SOURCE_ROOT = REPO
        ref = fd.load_char_binary(REPO, 0, None)
        page = gm.build_page(REPO, 0x25, None, bounce_rules=c_data.parse_bounce_rules(REPO), ref_damage=fd.damage_durations(ref))
        got = {r.move_id: (r.st, r.rec) for r in page.rows if r.move_id.startswith(("sp_frei:", "sp_brast:"))}
        self.assertEqual(got["sp_frei:LP"], ("25", "61"))
        self.assertEqual(got["sp_frei:HP"], ("31", "107"))
        self.assertEqual(got["sp_brast:LK"], ("15", "51"))
        self.assertEqual(got["sp_brast:HK"], ("19", "100"))


class ProtonCannonTests(unittest.TestCase):
    """X68: War Machine's and Iron Man's Proton Cannon wait in `proton_move` until the cannon (`shl2e_03` / `shl33_03`) has run
    its drop animation and set `lw->ready_flag = 1` through `( PL2E_LOCAL_W * )&pl_w->tlocal[0]` (`src/shl2e_03.c:109-122`).
    The cannon's fall branches on a float position and is given up one tick later; `ready_flag` keeps 1, the only value the
    cannon writes."""

    def test_war_machine(self):
        res = _run(0x2e, "sp_proton", 0)
        self.assertIsNotNone(res)
        # the box on tick 29 is st 29 (measured 29); the page's rec from this run is 199 (measured 199)
        self.assertEqual((res.shot_box_tick, res.total), (29, 229))
        self.assertEqual([s.tick for s in res.spawns], [2, 52, 182])

    def test_iron_man(self):
        res = _run(0x33, "sp_proton", 0)
        self.assertIsNotNone(res)
        self.assertEqual((res.shot_box_tick, res.total), (14, 214))

    def test_a_given_up_file_keeps_a_constant_it_already_wrote(self):
        self.assertEqual(fx.const_writes("shl2e_03", "ready_flag"), frozenset({1}))
        self.assertIsNone(fx.const_writes("shl2e_03", "routine_1"))  # `ew->routine_1 ++` is not a constant

    def _machine(self):
        return rr.Machine({}, {}, {}, fd.load_char_binary(REPO, 0x2e), 0, None, rr.HOOKS)

    def test_the_address_of_tlocal_0_is_the_local_work(self):
        m = self._machine()
        lw = m.ev_text("( PL2E_LOCAL_W * )&pl_w->tlocal[0]", {"pl_w": m.fighter}, None)
        self.assertIsInstance(lw, rr.Local)
        self.assertIs(lw.work, m.fighter)

    def test_not_of_a_held_pointer_is_0(self):
        m = self._machine()
        self.assertEqual(m.ev_text("!ew", {"ew": rr.Work("ew")}, None), 0)


class NoneTests(unittest.TestCase):
    """An effect the run cannot follow gives up the effect: the fighter that waits on it gives None, the reason is logged."""

    def test_an_effect_whose_position_decides_gives_none_and_a_reason(self):
        f = fx._file("shl25_01")
        saved = f.anchored
        try:
            f.anchored = False  # as for a shot that flies: scr_in_x_ck then depends on where it is
            ct.unknown_log.clear()
            self.assertIsNone(_run(0x25, "sp_frei", 0))
            why = " ".join(r for _, r in ct.unknown_log)
            self.assertIn("scr_in_x_ck", why)
            self.assertIn("ef_end_flag", why)  # the fighter's wait reads the flag the lost flame writes
        finally:
            f.anchored = saved

    def test_an_unreadable_effect_routine_gives_none(self):
        f = fx._file("shl25_03")
        saved = dict(f.funcs)
        try:
            f.funcs = {k: v for k, v in saved.items() if k != "shl25_03_move"}
            ct.unknown_log.clear()
            self.assertIsNone(_run(0x25, "sp_brast", 0))
            self.assertTrue(any(w == "shl25_03" for w, _ in ct.unknown_log))
        finally:
            f.funcs = saved

    def test_without_the_effect_run_the_wait_reads_none_as_in_stage_4_3a(self):
        saved = list(rr.HOOKS.on_spawn)
        try:
            rr.HOOKS.on_spawn[:] = [h for h in saved if h is not fx._on_spawn]
            self.assertIsNone(_run(0x25, "sp_frei", 0))
        finally:
            rr.HOOKS.on_spawn[:] = saved


class AnchoredTests(unittest.TestCase):
    def test_the_flames_stand_at_dhalsims_x(self):
        self.assertTrue(fx._file("shl25_01").anchored)
        self.assertTrue(fx._file("shl25_03").anchored)

    def test_a_shot_with_a_speed_is_not_anchored(self):
        self.assertFalse(fx.anchored("ew->pos.x = ew->master_w->pos.x ; ew->spd.x = 4.0f ;"))
        self.assertFalse(fx.anchored("ew->pos.x += ew->spd.x ;"))
        self.assertFalse(fx.anchored("ew->pos.x += DOT_X( 200.0f ) ;"))


class ListTests(unittest.TestCase):
    """`work_get` links a work as `work_set_top` / `_behind` link it (`src/hit_work.c:98-155`), and a walk reads `behind_w`
    after the call (`:60-70`)."""

    def _works(self, n):
        return [fx.EffectWork(f"w{i}", "shl25_01", fx.W_SHL) for i in range(n)]

    def _order(self, f):
        return [w.name for w in fx._alive(f)]

    def test_top_end_behind_before(self):
        f = fx._Fx()
        a, b, c, d = self._works(4)
        fx._link(f, a, None, fx.LIST_TOP)
        fx._link(f, b, None, fx.LIST_TOP)  # b a
        fx._link(f, c, b, fx.LIST_BEHIND)  # b c a
        fx._link(f, d, a, fx.LIST_BEFORE)  # b c d a
        self.assertEqual(self._order(f), ["w1", "w2", "w3", "w0"])
        fx._unlink(f, c)
        self.assertEqual(self._order(f), ["w1", "w3", "w0"])
        self.assertIs(c.behind, d)  # work_free keeps behind_w: a walk that freed c goes on to d


if __name__ == "__main__":
    unittest.main()
