/*
 * menu_sdl.h  The controls screen (menu_sdl.c)
 */

#ifndef MENU_SDL_H
#define MENU_SDL_H

#include <stdint.h>

#include "sdl_front.h"

int menu_active(void);
int menu_event(const SDL_Event* e);         /* 1 when it took the event */
int renderer_gpu(void);                     /* main_sdl.c */
int renderer_set_gpu(int on);
void view_settings(void);                   /* the GPU's picture, from mvc2.cfg */
void menu_text(uint32_t* buf, int w, int h, int x, int y, const char* s, uint32_t color, int scale);
int  menu_text_run_check_cli(void);         /* --text-check */
void menu_draw(uint32_t* frame, int w, int h);
void menu_test_render(int page, int pl, uint32_t* argb);  /* page 0 controls, 1 extras; RD_WIDTH x RD_HEIGHT */
int  menu_test_bottom(int page);                          /* bottom pixel row of the page's last text line */

#endif
