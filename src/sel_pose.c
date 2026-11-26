/* The select preview's poses. The taunt and the win poses are numbered in each character's own code
   (sp_chouhatsu and the win routines in s_plXX.c), which the preview cannot run, so they are listed here.
   A win list holds the numbers of the character's single-animation KO wins; a character whose win is a
   scene of several animations and effects has none, and stays standing after the taunt.
   The suite sel_pose of tools_c_tests (tools/c/tests/test_sel_pose.c) checks every entry against the character data. */
#include "player.h"
#include "sel_pose.h"

#define X	Char_Extra
#define S	Char_Special
#define W	Char_Win
#define N	SEL_POSE_NONE

static const SEL_POSE sel_pose_tbl[0x3b] = {
	/* 0x00 */ { X, 6, 5, { 0, 1, 2, 3, 6 } },
	/* 0x01 */ { S, 7, 2, { 0, 1 } },
	/* 0x02 */ { X, 5, 4, { 0, 1, 2, 3 } },
	/* 0x03 */ { X, 5, 6, { 0, 1, 2, 3, 4, 5 } },
	/* 0x04 */ { X, 3, 2, { 0, 1 } },
	/* 0x05 */ { X, 16, 4, { 0, 1, 2, 4 } },
	/* 0x06 */ { W, 4, 2, { 0, 1 } },
	/* 0x07 */ { X, 0, 2, { 0, 1 } },
	/* 0x08 */ { X, 5, 4, { 0, 1, 2, 3 } },
	/* 0x09 */ { X, 7, 3, { 0, 1, 2 } },
	/* 0x0a */ { X, 22, 4, { 0, 1, 2, 3 } },
	/* 0x0b */ { N, 0, 0, { 0 } },	/* no taunt: its animation is not labelled in the data. no win: a scene */
	/* 0x0c */ { S, 30, 2, { 0, 1 } },
	/* 0x0d */ { X, 2, 2, { 0, 1 } },
	/* 0x0e */ { X, 2, 2, { 0, 1 } },
	/* 0x0f */ { X, 2, 1, { 1 } },
	/* 0x10 */ { X, 2, 0, { 0 } },	/* no win: a scene */
	/* 0x11 */ { X, 2, 3, { 0, 1, 2 } },
	/* 0x12 */ { S, 7, 0, { 0 } },	/* no win: a scene */
	/* 0x13 */ { S, 31, 0, { 0 } },	/* no win: a scene */
	/* 0x14 */ { W, 9, 4, { 0, 2, 4, 5 } },
	/* 0x15 */ { X, 2, 2, { 0, 1 } },
	/* 0x16 */ { X, 4, 2, { 0, 1 } },
	/* 0x17 */ { X, 2, 0, { 0 } },	/* no win: a scene */
	/* 0x18 */ { N, 0, 1, { 0 } },	/* no taunt: its animation is not labelled in the data */
	/* 0x19 */ { N, 0, 0, { 0 } },	/* no taunt: its animation is not labelled in the data. no win: a scene */
	/* 0x1a */ { N, 0, 0, { 0 } },	/* no taunt: its animation is not labelled in the data. no win: a special move */
	/* 0x1b */ { X, 7, 4, { 0, 1, 2, 3 } },
	/* 0x1c */ { X, 2, 0, { 0 } },	/* no win: a scene */
	/* 0x1d */ { X, 2, 0, { 0 } },	/* no win: a scene */
	/* 0x1e */ { X, 6, 3, { 0, 1, 2 } },
	/* 0x1f */ { X, 3, 3, { 0, 1, 3 } },
	/* 0x20 */ { X, 6, 3, { 0, 1, 2 } },
	/* 0x21 */ { X, 2, 4, { 0, 1, 2, 3 } },
	/* 0x22 */ { X, 0, 6, { 0, 1, 2, 3, 4, 5 } },
	/* 0x23 */ { N, 0, 2, { 0, 1 } },	/* no taunt: its taunts are rolling specials that move him */
	/* 0x24 */ { X, 2, 3, { 0, 2, 3 } },
	/* 0x25 */ { X, 15, 3, { 0, 1, 2 } },
	/* 0x26 */ { S, 29, 2, { 0, 1 } },
	/* 0x27 */ { X, 4, 4, { 0, 1, 2, 5 } },
	/* 0x28 */ { X, 4, 2, { 0, 1 } },
	/* 0x29 */ { S, 17, 4, { 0, 1, 6, 7 } },
	/* 0x2a */ { X, 3, 1, { 0 } },
	/* 0x2b */ { X, 2, 2, { 0, 1 } },
	/* 0x2c */ { W, 1, 2, { 0, 1 } },
	/* 0x2d */ { X, 0, 2, { 0, 1 } },
	/* 0x2e */ { X, 3, 2, { 0, 1 } },
	/* 0x2f */ { S, 37, 2, { 0, 1 } },
	/* 0x30 */ { S, 56, 2, { 0, 6 } },
	/* 0x31 */ { X, 3, 1, { 0 } },
	/* 0x32 */ { X, 2, 2, { 0, 1 } },
	/* 0x33 */ { X, 3, 2, { 0, 1 } },
	/* 0x34 */ { S, 30, 0, { 0 } },	/* no win: its Char_Win group is its appear table */
	/* 0x35 */ { X, 4, 2, { 0, 1 } },
	/* 0x36 */ { W, 0, 2, { 0, 1 } },
	/* 0x37 */ { X, 4, 2, { 0, 3 } },
	/* 0x38 */ { X, 2, 3, { 0, 1, 2 } },
	/* 0x39 */ { X, 0, 2, { 0, 1 } },
	/* 0x3a */ { X, 0, 2, { 0, 1 } },
};

#undef X
#undef S
#undef W
#undef N

const SEL_POSE *sel_pose_get( Uint8 type )
{
	if( type >= 0x3b ) return NULL ;
	return &sel_pose_tbl[type] ;
}
