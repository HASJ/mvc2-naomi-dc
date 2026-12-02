/* Ken's dash cancels out of specials and hypers (s_pl27.c): what one costs, how many a combo or a guard
   string allows, how many Hadoukens in a row may be cancelled on whiff and how many may be chained into each other. Plain C89 with no game header, so tools/c/tests/test_ken_dash_cancel.c builds it too. */
#ifndef PL27_DASH_H
#define PL27_DASH_H

#define	PL27_GAUGE_LEVEL		144	/* the gauge points of a level */
#define	PL27_DASH_SP_COST		( PL27_GAUGE_LEVEL / 3 )	/* out of a special that hit: a third of a level */
#define	PL27_DASH_SP_GUARD_MUL	3	/* out of a guarded special: this many times that, a level */
#define	PL27_DASH_HYPER_COST	PL27_GAUGE_LEVEL	/* out of a hyper, hit or guarded: a level */
#define	PL27_DASH_COMBO_MAX		3	/* dash cancels a combo */
#define	PL27_DASH_GUARD_MAX		1	/* dash cancels a guard string */
#define	PL27_HADOU_ROW_MAX		3	/* Hadoukens in a row that may be dash-cancelled on whiff */
#define	PL27_HADOU_CHAIN_MAX	3	/* Hadoukens chained into each other (a Hadouken cancelled into a Hadouken) in a combo or in a guard string */

/* what a dash cancel is counted under */
#define	PL27_DASH_FREE		0	/* neither (a Hadouken before its shot touches): the price on hit; counted in free_cnt until
								   its shot starts a combo or a guard string, which takes it, or is gone, which drops it */
#define	PL27_DASH_COMBO		1	/* the combo under way */
#define	PL27_DASH_GUARD		2	/* the guard string under way */

/* What a dash cancel is counted under. guard_on: the opponent is in guard stun, or the move touched only as a
   guard. combo_on: a combo of Ken's is under way. The guard string comes first: a blocking opponent makes it one
   even while a partner of his is being hit. */
static int pl27_dash_kind( int guard_on, int combo_on )
{
	if( guard_on ) return PL27_DASH_GUARD ;
	if( combo_on ) return PL27_DASH_COMBO ;
	return PL27_DASH_FREE ;
}

/* Whether one more dash cancel of this kind is allowed, by the dash cancels already in the combo and in the
   guard string. */
static int pl27_dash_ok( int kind, int combo_cnt, int guard_cnt )
{
	if( kind == PL27_DASH_GUARD ) return guard_cnt < PL27_DASH_GUARD_MAX ;
	if( kind == PL27_DASH_COMBO ) return combo_cnt < PL27_DASH_COMBO_MAX ;
	return 1 ;
}

/* Counts a dash cancel of this kind. One counted under neither (a Hadouken cancelled before its shot touches)
   goes into free_cnt, which pl27_dash_free_ck moves to the combo or the guard string its shot starts. */
static void pl27_dash_add( int kind, unsigned char *combo_cnt, unsigned char *guard_cnt, unsigned char *free_cnt )
{
	if( kind == PL27_DASH_GUARD ) ( *guard_cnt ) ++ ;
	else if( kind == PL27_DASH_COMBO ) ( *combo_cnt ) ++ ;
	else ( *free_cnt ) ++ ;
}

/* Whether a Hadouken may be dash-cancelled now, by the Hadoukens already dash-cancelled on whiff in a row (row).
   Only a Hadouken cancelled under neither a combo nor a guard string (PL27_DASH_FREE: its shot is out and
   nothing of his is under way) is on whiff; one inside a combo or a guard string follows their limits, and any
   other move is not limited here. The row ends only when he recovers from a Hadouken without cancelling it. */
static int pl27_hadou_row_ok( int hadou, int kind, int row )
{
	if( !hadou || kind != PL27_DASH_FREE ) return 1 ;
	return row < PL27_HADOU_ROW_MAX ;
}

/* Whether a Hadouken may be cancelled into another Hadouken now, by the Hadouken-into-Hadouken cancels already
   made in the combo under way (combo_chain) and in the guard string under way (guard_chain). A cancel counts
   under the combo or the guard string it is made in (kind, as pl27_dash_kind gives it): three Hadoukens in a
   row are two cancels, so the third cancel is refused. A cancel under neither (PL27_DASH_FREE: nothing of his
   is under way) is neither limited nor counted. Cancels into other moves are not limited here (dash cancels
   have pl27_dash_ok and pl27_hadou_row_ok). */
static int pl27_hadou_chain_ok( int kind, int combo_chain, int guard_chain )
{
	if( kind == PL27_DASH_GUARD ) return guard_chain < PL27_HADOU_CHAIN_MAX - 1 ;
	if( kind == PL27_DASH_COMBO ) return combo_chain < PL27_HADOU_CHAIN_MAX - 1 ;
	return 1 ;
}

/* Counts a Hadouken cancelled into a Hadouken under the combo or the guard string it is made in; under
   neither it is not counted. The counts clear with the combo or the guard string, and a Hadouken that does not
   start by a cancel from a Hadouken clears both (a new row). */
static void pl27_hadou_chain_add( int kind, unsigned char *combo_chain, unsigned char *guard_chain )
{
	if( kind == PL27_DASH_GUARD ) ( *guard_chain ) ++ ;
	else if( kind == PL27_DASH_COMBO ) ( *combo_chain ) ++ ;
}

/* what pl27_dash_free_ck did */
#define	PL27_FREE_NONE		0	/* nothing: no dash cancel waiting, or the shot is still out with nothing under way */
#define	PL27_FREE_GUARD		1	/* the waiting dash cancels went into the guard string under way */
#define	PL27_FREE_COMBO		2	/* ... into the combo under way */
#define	PL27_FREE_OFF		3	/* ... dropped: the shot is gone and it started neither */

/* Once a frame: what happens to the dash cancels counted under neither (free_cnt) that wait to see what their
   shot starts. guard_on: the opponent is in guard stun. combo_on: a combo of Ken's is under way. shot_on: a
   shot of his is out. A guard string under way takes them (the guard string comes before the combo, as in
   pl27_dash_kind), else a combo under way, else they are dropped once no shot of his is out, else they wait.
   Returns which of these happened, 0 for none. The price was set when each was made: only the count moves. */
static int pl27_dash_free_ck( int combo_on, int guard_on, int shot_on, unsigned char *free_cnt,
  unsigned char *combo_cnt, unsigned char *guard_cnt )
{
	if( !*free_cnt ) return PL27_FREE_NONE ;
	if( guard_on ){
		*guard_cnt += *free_cnt ;
		*free_cnt = 0 ;
		return PL27_FREE_GUARD ;
	}
	if( combo_on ){
		*combo_cnt += *free_cnt ;
		*free_cnt = 0 ;
		return PL27_FREE_COMBO ;
	}
	if( !shot_on ){
		*free_cnt = 0 ;
		return PL27_FREE_OFF ;
	}
	return PL27_FREE_NONE ;
}

/* The gauge points a dash cancel of this kind costs, out of a hyper or out of a special. Only a special costs
   more guarded. */
static int pl27_dash_cost( int hyper, int kind )
{
	if( hyper ) return PL27_DASH_HYPER_COST ;
	if( kind == PL27_DASH_GUARD ) return PL27_DASH_SP_COST * PL27_DASH_SP_GUARD_MUL ;
	return PL27_DASH_SP_COST ;
}

/* The air Shouryuuken's rise (jshouryuu_init in s_pl27.c, and the window of its dash cancel below): the two
   launch speeds and the gravity step, in dots (the game takes DOT_Y of each) */
#define	PL27_JSHOURYUU_UP_LP	10.0f	/* launch speed, LP (atck_level 0) */
#define	PL27_JSHOURYUU_UP_HP	16.0f	/* launch speed, HP (atck_level 1) */
#define	PL27_JSHOURYUU_GRAV		0.5f	/* the speed lost a frame while rising */

/* The launch speed in whole gravity steps: 20 for the LP, 32 for the HP */
#define	PL27_JSHOURYUU_STEPS( hp )	\
	( ( int )( ( ( hp ) ? PL27_JSHOURYUU_UP_HP : PL27_JSHOURYUU_UP_LP ) / PL27_JSHOURYUU_GRAV + 0.5f ) )

/* The height still to climb at a rising speed of n gravity steps: n + ( n - 1 ) + ... + 1 */
static int pl27_rise_left( int n )
{
	return n * ( n + 1 ) / 2 ;
}

/* Whether a rise that started at steps0 gravity steps is still in its first half, at a rising speed of steps:
   the height still to climb is at least half the whole climb. Whole numbers, so every build agrees on the
   last frame. */
static int pl27_rise_half_ck( int steps, int steps0 )
{
	return 2 * pl27_rise_left( steps ) >= pl27_rise_left( steps0 ) ;
}

/* Whether a Shouryuuken may be cancelled into a dash now. touched: the move has hit or been guarded. air: the
   one from a jump. hp: atck_level 1. routine_2: how far the move has got (0 init, 1 start, 2 rising, ...).
   hit_end: its second hit has been set up (the HP's hits: on the ground 55, 56, 57; in the air 56, 57, 57, the
   init's 0x50 has no active frame). steps, steps0: the rising speed now and at launch, in gravity steps (the
   air one's).
   - Never before it has touched.
   - The HP, on the ground and in the air: from its first hit's touch to the frame before the second hit is
     set up.
   - The LP on the ground: until he leaves it. The LP in the air: until half of its rise. */
static int pl27_shouryuu_dash_ok( int touched, int air, int hp, int routine_2, int hit_end, int steps, int steps0 )
{
	if( !touched ) return 0 ;
	if( hp ) return !hit_end ;
	if( routine_2 < 2 ) return 1 ;
	if( air && routine_2 == 2 ) return pl27_rise_half_ck( steps, steps0 ) ;
	return 0 ;
}

#endif
