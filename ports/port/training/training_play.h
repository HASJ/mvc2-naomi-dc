/*
 * training_play.h  Playback of a .mvc2t training session with a chapter list, pause, step and seeking
 */

#ifndef TRAINING_PLAY_H
#define TRAINING_PLAY_H

#include <stdint.h>

#define TRPLAY_KEYFRAME_INTERVAL 120u   /* input frames between in-memory keyframes (2 seconds), at least */
/* A keyframe costs about 1.3 MB of address space (a 36,000-frame session held 301 of them in 381 MB, of which the
   snapshot pool's own count was 76 MB), so a long session spaces them further apart to stay near 500 MB. The
   worst seek is then one interval of frames run again. */
#define TRPLAY_MAX_KEYFRAMES 400u

/* called now and then while a session opens; done is the frames run so far, total all of them */
typedef void (*TRPLAY_PROGRESS)(uint32_t done, uint32_t total);

/* Loads the file, boots as it was recorded and runs the whole session once, building the keyframes and the slot
   snapshots and checking every recorded hash. A session that does not re-simulate is refused (0). */
int  trplay_open(const char* path, TRPLAY_PROGRESS progress);
void trplay_close(void);
int  trplay_active(void);

/* one frame of the main loop: runs the next input frame unless paused; returns 1 if a frame ran. The live words are
   the pads' (32-bit, as the game reads them); they are used only for the side being taken over. */
int  trplay_step(uint32_t live_p1, uint32_t live_p2);

/* Takeover, as the replay session's: from the position shown, one side follows the pad instead of the log and the
   other side keeps playing the log. The log's events and checks are not applied while it lasts (the game is no
   longer where the log was). Leaving it, or seeking, goes back to the position it began at. */
int  trplay_enter_takeover(int slot);   /* 0 = P1, 1 = P2; 1 on success */
int  trplay_reset_takeover(void);       /* back to the state it began at, still taken over */
void trplay_exit_takeover(void);
int  trplay_takeover(void);             /* -1 none, else 0 or 1 */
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
uint32_t trplay_interval(void);         /* frames between them in the session that is open */
uint32_t trplay_interval_for(uint32_t frames);
void trplay_set_max_keyframes(uint32_t n);      /* tests; 0 restores TRPLAY_MAX_KEYFRAMES */
uint32_t trplay_mismatches(void);       /* recorded hashes that did not match, over every step and seek */

int  trplay_has_hud(void);
void trplay_draw_hud(uint32_t* argb, int w, int h);

#endif
