/* The select preview's poses: each character's taunt, and the win poses it picks from. */
#ifndef SEL_POSE_H
#define SEL_POSE_H

#define SEL_POSE_NONE	( -1 )
#define SEL_POSE_WINS	6

typedef struct {
	Sint8	taunt_grp;		/* the taunt's animation group (Char_Extra, Char_Special or Char_Win), or SEL_POSE_NONE */
	Sint8	taunt_no;
	Uint8	win_cnt;		/* how many win poses (Char_Win numbers) the preview picks from */
	Sint8	win[SEL_POSE_WINS];
} SEL_POSE;

/* the character's row, or NULL for an id with no row */
extern const SEL_POSE *sel_pose_get( Uint8 type );

#endif
