/* Ken's dash cancels out of specials and hypers (s_pl27.c): what one costs and how many a combo or a guard
   string allows. Plain C89 with no game header, so tools/c/tests/test_ken_dash_cancel.c builds it too. */
#ifndef PL27_DASH_H
#define PL27_DASH_H

#define	PL27_GAUGE_LEVEL		144	/* the gauge points of a level */
#define	PL27_DASH_SP_COST		( PL27_GAUGE_LEVEL / 3 )	/* out of a special that hit: a third of a level */
#define	PL27_DASH_SP_GUARD_MUL	3	/* out of a guarded special: this many times that, a level */
#define	PL27_DASH_HYPER_COST	PL27_GAUGE_LEVEL	/* out of a hyper, hit or guarded: a level */
#define	PL27_DASH_COMBO_MAX		3	/* dash cancels a combo */
#define	PL27_DASH_GUARD_MAX		1	/* dash cancels a guard string */

/* what a dash cancel is counted under */
#define	PL27_DASH_FREE		0	/* neither: no limit, the price on hit */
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

/* Counts a dash cancel of this kind. */
static void pl27_dash_add( int kind, unsigned char *combo_cnt, unsigned char *guard_cnt )
{
	if( kind == PL27_DASH_GUARD ) ( *guard_cnt ) ++ ;
	else if( kind == PL27_DASH_COMBO ) ( *combo_cnt ) ++ ;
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
