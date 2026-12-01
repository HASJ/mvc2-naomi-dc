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

#endif
