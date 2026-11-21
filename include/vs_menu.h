/* The console versus's prompt after a fight, and its rematch (vs_menu.c, a mod addition). */
#ifndef VS_MENU_H
#define VS_MENU_H

#ifdef TARGET_DC
#define VS_MENU_REMATCH	0
#define VS_MENU_SELECT	1
#define VS_MENU_QUIT	2

/* the last select's result, which a rematch gives back: each player work's character, assist type, colour, place
   in its team and handicap, and the stage */
typedef struct VS_REMATCH {
	Uint8	kept;		/* a select has ended since the versus began */
	Uint8	pending;	/* both players answered REMATCH: the next select takes all of these */
	Uint8	lock[2];	/* only this side answered REMATCH: the next select keeps its characters and colours */
	Sint8	type[6];
	Uint8	pl_type[6];
	Sint8	personal[6];
	Sint8	color[6];
	Uint8	order[6];
	Uint8	handicap[6];
	Uint8	stage;
} VS_REMATCH;
extern VS_REMATCH vs_rematch;

void vs_rematch_keep( void );	/* the select is over (sel_exit) */
int vs_rematch_take( void );	/* the versus select's first step: nonzero when it gave the teams back and goes out */
int vs_rematch_member( PLAYER_WORK *w, int side, int member );	/* a locked side's member: its character, nonzero */
int vs_rematch_locked( int side );	/* the side keeps its team: only its assists change */
void vs_rematch_lock_start( void );	/* the select's start: a locked side's handicap as it was */
void vs_rematch_member_color( PLAYER_WORK *w, int side, int member );	/* and its colour, after the pick */
void vs_menu_start( void );	/* the versus fight is over */
int vs_menu_move( void );	/* each frame after: once both have answered (or one QUIT), a VS_MENU_ choice, else -1 */
#endif

#endif
