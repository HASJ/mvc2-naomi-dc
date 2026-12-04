/*
 * training_keys.h  The training mode's keys, in one place
 *
 * Each key the training tools take is named here, and the code that takes it (training.c, training_displays.c,
 * training_dummy.c, training_movelist.c, training_play.c) uses the name, so the KEYBINDS tab of the training menu
 * (menu_sdl.c) lists what the keys really are. A key with ctrl in its note is taken with Ctrl held.
 */

#ifndef TRAINING_KEYS_H
#define TRAINING_KEYS_H

#include "sdl_front.h"

/* the controls screen, and the pause that opens the training menu (the player's "start" binding, input_sdl.c) */
#define TRK_OPTIONS        SDL_SCANCODE_F1

/* the save states (training.c, training_key) */
#define TRK_SAVE           SDL_SCANCODE_INSERT
#define TRK_LOAD           SDL_SCANCODE_HOME
#define TRK_SLOT_PREV      SDL_SCANCODE_PAGEUP
#define TRK_SLOT_NEXT      SDL_SCANCODE_PAGEDOWN

/* the reset: this key alone puts the fighters back where the last reset did, with left, right or down held on the
   first player's pad it puts them at the left, the right or the middle */
#define TRK_RESET          SDL_SCANCODE_DELETE

/* time (training.c, training_key) and the note */
#define TRK_PAUSE          SDL_SCANCODE_P
#define TRK_STEP           SDL_SCANCODE_PERIOD
#define TRK_SLOWER         SDL_SCANCODE_MINUS
#define TRK_FASTER         SDL_SCANCODE_EQUALS
#define TRK_SPEED_NORMAL   SDL_SCANCODE_0
#define TRK_NOTE           SDL_SCANCODE_F6

/* the displays (training_displays.c, training_movelist.c) */
#define TRK_DISP_BOXES_F   SDL_SCANCODE_F12     /* the hitboxes */
#define TRK_DISP_BOXES     SDL_SCANCODE_1       /* ctrl: the same */
#define TRK_DISP_METER     SDL_SCANCODE_2       /* ctrl */
#define TRK_DISP_INPUTS    SDL_SCANCODE_3       /* ctrl */
#define TRK_DISP_READOUTS  SDL_SCANCODE_4       /* ctrl */
#define TRK_MOVELIST       SDL_SCANCODE_5       /* ctrl: the movelist */
#define TRK_MOVELIST_ALT   SDL_SCANCODE_M       /* ctrl: the same */

/* the scripted dummy (training_dummy.c, training_dummy_key); all with ctrl */
#define TRK_REC            SDL_SCANCODE_R
#define TRK_PLAY           SDL_SCANCODE_P
#define TRK_DSLOT_PREV     SDL_SCANCODE_LEFTBRACKET
#define TRK_DSLOT_NEXT     SDL_SCANCODE_RIGHTBRACKET
#define TRK_DGUARD         SDL_SCANCODE_G

/* the takeover in a replayed session (training_play.c) */
#define TRK_TAKE1          SDL_SCANCODE_F5
#define TRK_TAKE2          SDL_SCANCODE_F6
#define TRK_TAKE_RESET     SDL_SCANCODE_F7

#endif
