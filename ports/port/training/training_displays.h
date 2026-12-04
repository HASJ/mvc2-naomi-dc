/*
 * training_displays.h  Part 3 displays overlay: Hitbox Viewer, Frame Meter, Input Display, Readouts
 */

#ifndef MVC2_TRAINING_DISPLAYS_H
#define MVC2_TRAINING_DISPLAYS_H

#include <stdint.h>

struct SDL_Renderer;

typedef enum TD_FLAG {
    TD_BOXES    = 0,
    TD_METER    = 1,
    TD_INPUTS   = 2,
    TD_READOUTS = 3,
    TD_COUNT    = 4
} TD_FLAG;

void training_displays_init(void);
void training_displays_set_persist(int on);
void training_displays_reset(void);

/* the movelist overlay's own key (tr_disp_movelist): whether the player left it open; the overlay is in training_movelist.c */
int  training_displays_saved_movelist(void);
void training_displays_save_movelist(int on);

int  training_displays_get(TD_FLAG which);
void training_displays_set(TD_FLAG which, int on);
void training_displays_toggle(TD_FLAG which);
const char* training_displays_label(TD_FLAG which);

void training_displays_tick(void);
int  training_displays_has_hud(void);

int  training_displays_key(int scancode, int ctrl_held, int repeat);
int  training_displays_action(const char* name);

void training_displays_draw_hud(uint32_t* argb, int w, int h);
void training_displays_draw_boxes_argb(uint32_t* argb, int w, int h);
void training_displays_draw_boxes_sdl(struct SDL_Renderer* renderer, int aspect_16_9);
/* Composites boxes (with 16:9 wing transform when aspect_16_9!=0) + HUD into an arbitrary view buffer (MVC2_SHOTVIEW). */
void training_displays_draw_view_argb(uint32_t* view_argb, int vw, int vh, const uint32_t* hud_argb, int hw, int hh);

int  training_displays_run_check_cli(void);

#endif
