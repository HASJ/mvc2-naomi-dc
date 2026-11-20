/*
 * training_play.h  Playback of a .mvc2t training session with a chapter list, on the shared playback engine
 *
 * Seeking, pause, frame step and takeover are the engine's (net/playback.h, pb_*); this is what a training session
 * adds: opening it on the data it was recorded on, its events, the list of chapters and notes, its keys and HUD.
 */

#ifndef TRAINING_PLAY_H
#define TRAINING_PLAY_H

#include <stdint.h>

#define TRPLAY_KEYFRAME_INTERVAL 120u   /* input frames between keyframes (2 seconds), at least */

typedef void (*TRPLAY_PROGRESS)(uint32_t done, uint32_t total);

/* Loads the file, boots as it was recorded and runs the whole session once, building the keyframes and the slot
   snapshots and checking every recorded hash. A session that does not re-simulate is refused (0). */
int  trplay_open(const char* path, TRPLAY_PROGRESS progress);
void trplay_close(void);
int  trplay_active(void);               /* a training session is the engine's log */

int  trplay_key(int scancode);          /* 1 if the key was used */
void trplay_inject_keys(unsigned display_tick);     /* MVC2_PLAY_KEYS=tick:name,... in a headless run */

uint32_t trplay_mark_count(void);       /* chapters and bookmarks together, in frame order */
uint32_t trplay_mark_frame(uint32_t i);
int  trplay_mark_is_chapter(uint32_t i);
uint32_t trplay_selected(void);

int  trplay_has_hud(void);
void trplay_draw_hud(uint32_t* argb, int w, int h);

#endif
