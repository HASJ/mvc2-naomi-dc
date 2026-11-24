/*
 * vs_names.h  The players' names or player IDs in a local versus (Dreamcast)
 *
 * At the versus character select, a player's SELECT opens a box over their side to enter a name or a netplay player
 * ID (P-XXXXXXXX) on a letter grid with their own controls: the stick moves, LP types, HP deletes, START keeps it and
 * SELECT again closes the box unchanged. The keyboard types too, in any language, in the box opened last: ENTER keeps
 * it, ESC closes it unchanged, BACKSPACE deletes; while a box is open the keyboard is no player's. While it is open
 * that player's input is kept from the game (the select and any recording see none). The names last for the run and go into each local replay: an ID as the player's ID, a
 * name as "L-" and the name (so the replay list's sets keep two named players apart), with the name shown.
 */

#ifndef VS_NAMES_H
#define VS_NAMES_H

#include <stddef.h>
#include "naomi_input.h"

/* each frame before the game's: select[pl] is nonzero on the frame a player's SELECT goes down. Opens, drives and
   closes the boxes, and takes from in what an open box uses */
void vs_names_frame(HOST_INPUT* in, const int select[2]);
int  vs_names_has_hud(void);
/* the keyboard: whether a box takes it, the text typed (UTF-8), and ENTER, ESC and BACKSPACE (1 when taken) */
enum { VS_NAMES_KEY_OK, VS_NAMES_KEY_CANCEL, VS_NAMES_KEY_DEL };
int  vs_names_wants_text(void);
void vs_names_text(const char* utf8);
int  vs_names_key(int key);
void vs_names_draw(uint32_t* argb, int w, int h);
/* the replay's ID and name for a side: "LOCAL-P1" and "P1" until one is entered */
void vs_names_for_replay(int side, char* id, size_t id_cap, char* name, size_t name_cap);
/* 1 when a name or ID was entered for the side (netplay: the local player's, sent to the other peer) */
int  vs_names_kept(int side);
/* a name or ID for the side as if typed in its box (--net-name) */
void vs_names_set(int side, const char* text);
int  vs_names_run_check_cli(void);      /* --vs-names-check */

#endif
