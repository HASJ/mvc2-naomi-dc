/* The console versus after a fight (a mod addition): each player answers REMATCH, CHARACTER SELECT or QUIT on a
   prompt of their own, above their gauge. Both on REMATCH: the next select gives back the last select's teams,
   assists, colours, handicaps and stage at its first step and goes straight out to the fight. One on REMATCH and the
   other on CHARACTER SELECT: the select runs, the second player chooses freely, and the first keeps their characters
   and colours and only chooses the assists again. QUIT from either player goes back to the mode menu. All of it is
   game state driven by the players' input, so a recorded fight plays its prompt back the same, and a recording that
   starts at the next select (with this carried in, see system.c's dc_match_set_carry) does the same there. */
#include "player.h"
#include "select.h"
#include "vs_menu.h"

#ifdef TARGET_DC
extern void fight_load_start( int no ) ;
extern Sint32 sel_end_bit ;

VS_REMATCH vs_rematch ;

static Sint8 menu_cur[2] ;
static Sint8 menu_answer[2] ;	/* a VS_MENU_ choice, or -1 while the side has not answered */
static Sint16 menu_wait ;

/****************************************************************/
/*			The select is over: its result, for a rematch		*/
/****************************************************************/
void vs_rematch_keep( void )
{
	int i ;

	for( i = 0 ; i < 6 ; i ++ ){
		vs_rematch.type[i] = pl_work[i].load_type ;
		vs_rematch.pl_type[i] = pl_work[i].pl_type ;
		vs_rematch.personal[i] = pl_work[i].pl_personal ;
		vs_rematch.color[i] = pl_work[i].load_color ;
		vs_rematch.order[i] = pl_work[i].team_order ;
		vs_rematch.handicap[i] = pl_work[i].handicap ;
	}
	vs_rematch.stage = stage_no ;
	vs_rematch.kept = 1 ;
	vs_rematch.pending = 0 ;
	vs_rematch.lock[0] = vs_rematch.lock[1] = 0 ;
}

/****************************************************************/
/*			A rematch's select: the teams and the stage as		*/
/*			they were, both sides done, their files read, and	*/
/*			out to the fight as when the last member is chosen	*/
/****************************************************************/
int vs_rematch_take( void )
{
	int i ;

	if( !vs_rematch.pending || !vs_rematch.kept ) return 0 ;
	vs_rematch.pending = 0 ;
	for( i = 0 ; i < 6 ; i ++ ){
		pl_work[i].load_type = vs_rematch.type[i] ;
		pl_work[i].pl_type = vs_rematch.pl_type[i] ;
		pl_work[i].pl_personal = vs_rematch.personal[i] ;
		pl_work[i].load_color = vs_rematch.color[i] ;
		pl_work[i].team_order = vs_rematch.order[i] ;
		pl_work[i].handicap = vs_rematch.handicap[i] ;
	}
	stage_no = vs_rematch.stage ;
	sel_w.pick_flag[0] = sel_w.pick_flag[1] = 0x77 ;
	sel_w.end_flag[0] |= 0x80 ;
	sel_w.end_flag[1] |= 0x80 ;
	sel_end_bit = 3 ;
	fight_load_start( 13 ) ;
	fight_load_start( 14 ) ;
	fight_load_start( 2 ) ;
	Sys->routine_0 = 4 ;
	Sys->routine_1 = 0 ;
	Sys->routine_2 = 0 ;
	return 1 ;
}

/****************************************************************/
/*			A side that asked for the rematch while the other	*/
/*			went to the select: its member's last character,	*/
/*			which the select takes as if it were chosen			*/
/****************************************************************/
int vs_rematch_member( PLAYER_WORK *w, int side, int member )
{
	int i = member * 2 + side ;

	if( !vs_rematch.kept || !vs_rematch.lock[side & 1] || member < 0 || member > 2 ) return 0 ;
	w->load_type = vs_rematch.type[i] ;
	w->pl_type = vs_rematch.pl_type[i] ;
	return 1 ;
}

int vs_rematch_locked( int side )
{
	return vs_rematch.kept && vs_rematch.lock[side & 1] ;
}

void vs_rematch_lock_start( void )
{
	int side ;

	for( side = 0 ; side < 2 ; side ++ ){
		if( vs_rematch_locked( side ) ) pl_work[side].handicap = vs_rematch.handicap[side] ;
	}
}

/* and its colour, given back after the pick has set one from the button */
void vs_rematch_member_color( PLAYER_WORK *w, int side, int member )
{
	if( vs_rematch.kept && vs_rematch.lock[side & 1] && member >= 0 && member <= 2 ){
		w->load_color = vs_rematch.color[member * 2 + side] ;
	}
}

/****************************************************************/
/*			The prompts: each player's above their own gauge;	*/
/*			up and down choose, a button or START answers		*/
/****************************************************************/
void vs_menu_start( void )
{
	menu_cur[0] = menu_cur[1] = 0 ;
	menu_answer[0] = menu_answer[1] = -1 ;
	menu_wait = 30 ;	/* the buttons still mashed as the fight ends do not answer it */
	vs_rematch.pending = 0 ;
	vs_rematch.lock[0] = vs_rematch.lock[1] = 0 ;
}

static void menu_side( int side, Uint16 on )
{
	static const char *const item[3] = { "REMATCH", "CHARACTER SELECT", "QUIT" } ;
	/* the gauge is at the screen's foot: the three lines over it, the left side's from the left edge and the
	   right side's ending at the right edge (a character is 3 units wide) */
	Uint8 x = side ? 100 : 6 ;
	int i ;

	if( menu_answer[side] < 0 ){
		if( on & KEY_UP ){
			menu_cur[side] = ( Sint8 )( ( menu_cur[side] + 2 ) % 3 ) ;
			na_req( 1 ) ;
		}
		if( on & KEY_DOWN ){
			menu_cur[side] = ( Sint8 )( ( menu_cur[side] + 1 ) % 3 ) ;
			na_req( 1 ) ;
		}
		if( on & ( KEY_ATCK | KEY_START ) ){
			na_req( 2 ) ;
			menu_answer[side] = menu_cur[side] ;
		}
	}
	for( i = 0 ; i < 3 ; i ++ ){
		if( menu_answer[side] >= 0 && i != menu_answer[side] ) continue ;	/* answered: only the answer */
		STrPrint( x, ( Uint8 )( 80 + i * 8 ), i == menu_cur[side] ? 19 : 11, "%s%s", i == menu_cur[side] ? "> " : "  ",
			item[i] ) ;
	}
}

int vs_menu_move( void )
{
	Uint16 on[2] ;
	int side ;

	on[0] = pl_work[0].side_sw.on ;
	on[1] = pl_work[1].side_sw.on ;
	if( menu_wait > 0 ){
		menu_wait -- ;
		on[0] = on[1] = 0 ;
	}
	for( side = 0 ; side < 2 ; side ++ ) menu_side( side, on[side] ) ;
	if( menu_answer[0] == VS_MENU_QUIT || menu_answer[1] == VS_MENU_QUIT ) return VS_MENU_QUIT ;
	if( menu_answer[0] < 0 || menu_answer[1] < 0 ) return -1 ;
	if( !vs_rematch.kept ) return VS_MENU_SELECT ;
	if( menu_answer[0] == VS_MENU_REMATCH && menu_answer[1] == VS_MENU_REMATCH ){
		vs_rematch.pending = 1 ;
		return VS_MENU_REMATCH ;
	}
	vs_rematch.lock[0] = ( Uint8 )( menu_answer[0] == VS_MENU_REMATCH ) ;
	vs_rematch.lock[1] = ( Uint8 )( menu_answer[1] == VS_MENU_REMATCH ) ;
	return VS_MENU_SELECT ;
}
#endif
