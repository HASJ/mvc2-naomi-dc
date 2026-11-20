/*
 * training_play.h  Playback of a .mvc2t training session with a chapter list, pause, step and seeking
 */

#ifndef TRAINING_PLAY_H
#define TRAINING_PLAY_H

#include <stdint.h>

#define TRPLAY_KEYFRAME_INTERVAL 120u   /* input frames between in-memory keyframes (2 seconds) */

/* called now and then while a session opens; done is the frames run so far, total all of them */
typedef void (*TRPLAY_PROGRESS)(uint32_t done, uint32_t total);

/* Loads the file, boots as it was recorded and runs the whole session once, building the keyframes and the slot
   snapshots and checking every recorded hash. A session that does not re-simulate is refused (0). */
int  trplay_open(const char* path, TRPLAY_PROGRESS progress);
void trplay_close(void);
int  trplay_active(void);

/* one frame of the main loop: runs the next input frame unless paused; returns 1 if a frame ran */
int  trplay_step(void);
int  trplay_seek(uint32_t frame);       /* lands with every event tagged <= frame applied */
void trplay_toggle_pause(void);
void trplay_step_once(void);
int  trplay_key(int scancode);          /* 1 if the key was used */
void trplay_inject_keys(unsigned display_tick);     /* MVC2_PLAY_KEYS=tick:name,... in a headless run */

uint32_t trplay_cur(void);
uint32_t trplay_frame_count(void);
uint32_t trplay_mark_count(void);       /* chapters and bookmarks together, in frame order */
uint32_t trplay_mark_frame(uint32_t i);
int  trplay_mark_is_chapter(uint32_t i);
int  trplay_paused(void);
uint32_t trplay_selected(void);
double trplay_last_seek_ms(void);
uint32_t trplay_keyframes(void);        /* keyframes held */
uint32_t trplay_mismatches(void);       /* recorded hashes that did not match, over every step and seek */

int  trplay_has_hud(void);
void trplay_draw_hud(uint32_t* argb, int w, int h);

#endif
