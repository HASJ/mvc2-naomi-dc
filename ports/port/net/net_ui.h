/*
 * net_ui.h  Native F4 SDL Netplay Overlay, 6-Input Arcade PIN Pad, Ranked Standby, Lobbies,
 *           Leaderboards, Replay DB Search, Verified Patch Auto-Fetch, and F8 Replay HUD
 */

#ifndef NET_UI_H
#define NET_UI_H

#include <stdint.h>
#include "sdl_front.h"

int  net_ui_init(void);
void net_ui_shutdown(void);

void net_ui_open(void);
void net_ui_return_from_match(const char* msg);    /* open it after a netplay match from it ended, with why */
int  net_ui_is_open(void);
int  net_ui_has_hud(void);
int  net_ui_event(const SDL_Event* e);
int  net_ui_wants_text(void);       /* a text field is being edited: start text input */
void net_ui_tick(void);

void net_ui_draw_overlay(uint32_t* frame, int w, int h);
void net_ui_draw_hud(uint32_t* argb, int w, int h);

void net_ui_handle_join_uri(const char* uri);
void net_ui_toggle_replay_hud(void);
int  net_ui_replay_hud_visible(void);

int  net_ui_start_serverless_p2p_host(uint16_t port, uint32_t seed, int delay);
int  net_ui_is_p2p_hosting(void);

int  net_ui_run_smoke_test(void);

/* the three-letter code of a character id ("---" for none, "???" for an unknown one) */
const char* net_ui_fighter_code(int id);

#endif
