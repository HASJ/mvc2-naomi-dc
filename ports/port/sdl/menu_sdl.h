/*
 * menu_sdl.h  The controls screen (menu_sdl.c)
 */

#ifndef MENU_SDL_H
#define MENU_SDL_H

#include <stddef.h>
#include <stdint.h>

#include "sdl_front.h"

int menu_active(void);
int menu_event(const SDL_Event* e);         /* 1 when it took the event */
int renderer_gpu(void);                     /* main_sdl.c */
int renderer_set_gpu(int on);
void view_settings(void);                   /* the GPU's picture, from mvc2.cfg */
/* UTF-8 text from x, y, scale times 6 pixels an ASCII character and 8 or 16 any other (GNU Unifont, reaching
   7 times scale above y); a-z and other cased letters drawn upper case */
void menu_text(uint32_t* buf, int w, int h, int x, int y, const char* s, uint32_t color, int scale);
int  menu_text_width(const char* s, int scale);             /* its pixels across */
size_t menu_text_fit(const char* s, int max_w, int scale);  /* the bytes of its longest start that fits max_w */
int  menu_text_run_check_cli(void);         /* --text-check */
void menu_draw(uint32_t* frame, int w, int h);
void menu_test_render(int page, int pl, uint32_t* argb);  /* page 0 controls, 1 extras, 2 displays, 3 dummy; RD_WIDTH x RD_HEIGHT */
void menu_dummy_test_render(int subpage, uint32_t* argb); /* page 3 subpages 0..2 */
int  menu_test_bottom(int page);                          /* bottom pixel row of the page's last text line */
int  menu_dummy_bottom(int subpage);                      /* bottom pixel row of page 3 subpages 0..2 */
int  menu_check_layout(void);                             /* 1 when page 0..2 and all page 3 subpages fit <= 480 */
int  menu_headless_action(const char* name);              /* headless UI capture actions (MVC2_TRAINING_KEYS) */

/* the game's training menu's page of F1's training options (src/pl_sw.c training_menu_5, which keeps the tab and
   row in training_work and reads the pad): tab 0 is page 2 (displays), tabs 1..3 page 3's subpages; row 0 is the
   tab row. Through the training API's menu_page (ABI 7). */
void menu_game_poll(void);                                /* each frame: its rows to the game, its keys acted on */
int  menu_game_shown(void);                               /* 1 while the game shows it (or its first page) */
int  menu_game_page_up(void);                             /* 1 while the game shows it */
void menu_game_draw(uint32_t* argb, int w, int h);        /* on the training HUD layer (training_displays.c) */

#endif
