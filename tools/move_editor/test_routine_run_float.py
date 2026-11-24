"""Tests of `routine_run_float`: float32 rounding, the FMAC sites, the landing and brake calls, and the runs of the
exemplar moves of spec Part 5.2 against the measured numbers.

Run from tools/:  python -m unittest move_editor.test_routine_run_float
"""

from __future__ import annotations

import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

import gen_movelists as gm  # noqa: E402
from move_editor import code_timing as ct  # noqa: E402
from move_editor import frame_data as fd  # noqa: E402
from move_editor import move_catalog as mc  # noqa: E402
from move_editor import routine_run as rr  # noqa: E402
from move_editor import routine_run_float as rf  # noqa: E402

REPO = Path(__file__).resolve().parent.parent.parent


def _run(char_id, entry, level, source=None, **kw):
    src = source or mc._load_src(gm.SRC_ROOT / "src" / f"s_pl{char_id:02x}.c")
    data = fd.load_char_binary(REPO, char_id)
    kw.setdefault("facing", 1)
    kw.setdefault("airborne", False)  # a ground start: pos.y is ground_y (`src/pl_sub.c:306`)
    kw.setdefault("main", None if source else f"pl{char_id:02x}_main")
    ct.unknown_log.clear()
    return rr.routine_run(src.funcs, src.tables, gm._consts_for(char_id, src), data, entry, level, int_tables=src.int_tables, **kw)


def _active(res, char_id):
    data = fd.load_char_binary(REPO, char_id)
    act = [t.tick for t in res.ticks if fd.frame_is_active(data.rows[t.row], data.frame_boxes, False)]
    return act[0], act[-1]


SRC = """static void a_init( PLAYER_WORK *pl_w );
static void a_wait( PLAYER_WORK *pl_w );
static void %s( PLAYER_WORK *pl_w )
{
	static void ( *a_jmp[])( PLAYER_WORK *pl_w ) = { a_init, a_wait, } ;
	a_jmp[pl_w->routine_2]( pl_w ) ;
}
static void a_init( PLAYER_WORK *pl_w )
{
	Float a ;
	pl_w->routine_2 ++ ;
%s
	pl_char_set( pl_w, Char_Special, 0 ) ;
}
static void a_wait( PLAYER_WORK *pl_w )
{
	pl_char_move( pl_w ) ;
%s
}
"""


def _synthetic(init, wait, entry="sp_f", char_id=0x0D):
    return _run(char_id, entry, 0, source=mc._src_from_text(SRC % (entry, init, wait)))


class Float32Tests(unittest.TestCase):
    def test_every_operation_rounds_to_float32(self):
        self.assertEqual(rf.arith("+", rf.f32(16777216.0), 1.0), 16777216.0)  # 2**24 + 1 has no float32
        self.assertEqual(rf.f32(0.1), struct.unpack("<f", struct.pack("<f", 0.1))[0])
        self.assertNotEqual(rf.f32(0.1), 0.1)

    def test_a_float32_margin_decides_the_branch(self):
        # in float32 2**24 + 1 is 2**24, so the branch fails and the timer is 5 (T 5); in double it would pass (T 3)
        init = "\ta = 16777216.0f ;\n\ta += 1.0f ;\n\tif( a > 16777216.0f ) pl_w->timer0 = 3 ;\n\telse pl_w->timer0 = 5 ;"
        res = _synthetic(init, "\tif( !--pl_w->timer0 ) pl_stand_ret( pl_w ) ;")
        self.assertEqual(res.total, 5)

    def test_a_landing_the_routine_s_own_speeds_decide(self):
        # pos.y starts at 0 (`src/pl_sub.c:306`): 2, 3.5, 4.5, 5, 5, 4.5, 3.5, 2, 0 on calls 2 to 10; T is 9
        init = "\tpl_w->spd.y = 2.0f ;\n\tpl_w->acc.y = -0.5f ;"
        wait = (
            "\tpl_w->pos.y += pl_w->spd.y ;\n\tpl_w->spd.y += pl_w->acc.y ;\n"
            "\tif( pl_w->pos.y <= pl_w->ground_y ) pl_stand_ret( pl_w ) ;"
        )
        self.assertEqual(_synthetic(init, wait).total, 9)

    def test_a_branch_on_the_start_position_gives_none(self):
        self.assertIsNone(_synthetic("", "\tif( pl_w->pos.x > 0.0f ) pl_stand_ret( pl_w ) ;"))
        self.assertTrue(any("float" in why for _, why in ct.unknown_log))

    def test_a_fused_sum_gives_none(self):
        # `fly_move` of Anakaris has an FMAC site (ports/port/data/fmac_dc.tsv): its rounding is not float32 per operation
        self.assertIn("fly_move", rf.fmac_routines("s_pl04"))
        src = mc._src_from_text(
            "static void fly_move( PLAYER_WORK *pl_w )\n{\n\tFloat a ;\n\tpl_char_set( pl_w, Char_Special, 0 ) ;\n"
            "\ta = 1.0f ;\n\ta += pl_w->timer0 * 0.5f ;\n\tpl_stand_ret( pl_w ) ;\n}\n"
        )
        self.assertIsNone(_run(0x04, "fly_move", 0, source=src))
        self.assertTrue(any("FMAC" in why for _, why in ct.unknown_log))

    def test_an_unreadable_routine_gives_none(self):
        # a member of a pointer the run does not hold: None, and the row keeps the numbers it had before the run
        self.assertIsNone(_synthetic("", "\tif( mystery_ptr->spd.y > 0.0f ) pl_stand_ret( pl_w ) ;"))


class ExemplarTests(unittest.TestCase):
    """The total is st + act + rec of the measurement (docs/movelists/mismatches.json at the base)."""

    def test_ryu_hurricane_kick_lk_and_hk_read_their_own_speeds(self):
        # 00:sp_tatsu: measured 12/3/25 (LK) and 12/27(9)/25 (HK); the speeds come from tables indexed by atck_level
        lk, hk = _run(0x00, "sp_tatsu", 0), _run(0x00, "sp_tatsu", 1)
        self.assertEqual((lk.total, _active(lk, 0x00)), (39, (12, 14)))
        self.assertEqual((hk.total, _active(hk, 0x00)), (63, (12, 38)))

    def test_akuma_tatsumaki_lk_and_hk(self):
        # 1e:sp_tatsumaki: measured 3/18(6)/20 and 3/36(10)/20; the run replaces the `loops` override's count
        lk, hk = _run(0x1E, "sp_tatsumaki", 0), _run(0x1E, "sp_tatsumaki", 1)
        self.assertEqual(lk.total, 40)
        self.assertEqual(hk.total, 58)

    def test_morrigan_shadow_blade_lp_and_hp(self):
        # 03:sp_blade: measured 4/12/32 (LP) and 4/26/48 (HP)
        lp, hp = _run(0x03, "sp_blade", 0), _run(0x03, "sp_blade", 1)
        self.assertEqual((lp.total, _active(lp, 0x03)), (47, (4, 15)))
        self.assertEqual((hp.total, _active(hp, 0x03)), (77, (4, 29)))

    def test_captain_commando_kick_lands_through_pl_land_ck(self):
        # 38:sp_kick: measured 7/22(13)/31 and 7/24(15)/37; pl_land_ck reads act_st N_SPECIAL (src/pl_act.c)
        lk, hk = _run(0x38, "sp_kick", 0), _run(0x38, "sp_kick", 1)
        self.assertEqual((lk.total, _active(lk, 0x38)), (59, (7, 28)))
        self.assertEqual((hk.total, _active(hk, 0x38)), (67, (7, 30)))

    def test_a_brake_on_a_slide_the_run_does_not_hold_leaves_the_speed_unknown(self):
        # 0b:charge_no_shield: pl_brake_set and pl_brake_stop write floats only (src/pl_act.c:987-1024); the run goes on
        self.assertEqual(_run(0x0B, "charge_no_shield", 0, sp_type=3).total, 56)
        self.assertEqual(_run(0x0B, "charge_no_shield", 1, sp_type=3).total, 74)

    def test_a_whole_point_copied_into_a_local_is_unknown_not_an_error(self):
        # 02:sp_hurricane copies pl_w->pos into a local (src/s_pl02.c:1671-1674) before pl_hyper_start
        self.assertEqual(_run(0x02, "sp_hurricane", 0, freeze=45, sp_type=4).total, 162)


if __name__ == "__main__":
    unittest.main()
