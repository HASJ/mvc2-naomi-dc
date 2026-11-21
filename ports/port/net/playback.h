/*
 * playback.h  The playback engine shared by match replays (.mvc2r, replay.c) and training sessions (.mvc2t,
 * training_play.c): keyframes, seeking, pause, frame step, takeover and the recorded hash checks
 */

#ifndef PLAYBACK_H
#define PLAYBACK_H

#include <stdint.h>
#include "training_rec.h"

/* A keyframe costs about 1.3 MB of address space (a 36,000-frame session held 301 of them in 381 MB, of which the
   snapshot pool's own count was 76 MB), so a long log spaces them further apart to stay near 500 MB. The worst
   seek is then one interval of frames run again. */
#define PB_MAX_KEYFRAMES 400u

/* what differs between the two kinds of log */
typedef struct PB_SOURCE {
    const char* tag;                /* for the log: "REPLAY", "PLAY" */
    uint32_t min_interval;          /* frames between keyframes, at least */
    uint32_t check_interval;        /* the recorder's periodic hash check, in frames */
    uint64_t (*hash)(void);         /* the hash the recorder took */
    /* applies event i of the log; returns 1 when the recorder took a check right after it. NULL: no events */
    int (*apply_event)(const TRSESS* log, uint32_t i);
    void (*on_desync)(uint32_t frame);  /* optional: the first mismatch */
    void (*on_close)(void);             /* optional */
    int take_records;       /* a takeover feeds the session recorder (training_rec.h), which may be on to keep it */
    /* optional: called when check number `check` (taken at `frame`, expecting `want`) does not match, to load the
       state the recorder had there; returns 1 if it did. The engine then counts a resync, not a mismatch, if the
       state hashes to `want` */
    int (*resync)(uint32_t check, uint32_t frame, uint64_t want);
} PB_SOURCE;

/* Takes the log (it is freed on close). The game must already be booted as the log was recorded. It runs only the
   lead-in: keyframes are built and hashes checked as the frames first run, so a log that does not re-simulate opens and
   shows its first mismatch where it is reached (pb_mismatches). */
int  pb_open(TRSESS* log, const PB_SOURCE* src);
void pb_close(void);
int  pb_active(void);
const PB_SOURCE* pb_source(void);   /* which kind is open, or NULL */
const TRSESS* pb_log(void);

/* A rewind runs back from a small set of snapshots taken inside the keyframe interval it is in, PB_DENSE_MAX at most,
   so a rewound frame costs a few frames run again, not an interval; entering the next interval back runs it once. */
#define PB_DENSE_MAX 24u

/* One tick: runs the frames due at the playback rate unless paused, or those of a held direction; returns 1 if a frame
   ran (in a rewind, the frame shown changed). The live words (32-bit, as the game reads them) are used only for the
   side being taken over. At the end of the log it pauses, unless taken over or held; a rewind stops at the fight's
   start. */
int  pb_step(uint32_t live_p1, uint32_t live_p2);
/* 1 when the last pb_step ran its frames' sound itself, silently (headless, or any speed but 1x forward): the caller
   then plays none for it. A takeover always runs at 1x */
int  pb_sound_done(void);
int  pb_ran(void);                  /* what the last pb_step returned */
/* "PAUSED", "PLAYING" or "REWIND", and the speed when it is not 100% ("PLAYING 2X", "REWIND 50%"), for the bars */
const char* pb_state_label(void);
/* The rate of playing, slow motion: 10 to 100 percent of normal speed. pb_rate_step goes to the next of 10, 25, 50 and
   100, up (dir > 0) or down */
void pb_set_rate(int pct);
int  pb_rate(void);
void pb_rate_step(int dir);
/* Called every tick with the pads (both players' words, or'ed; ignored in a takeover): Left held rewinds and Right
   held plays forward, paused or not, at 1x; with LP at 1.5x, with HP at 3x, with LP and HP at 5x */
void pb_hold_pad(uint32_t pad);
int  pb_rewinding(void);            /* Left is held */
/* one frame back, paused; 0 at the fight's start */
int  pb_step_back(void);
/* After a step or a seek to frame N every event tagged <= N has been applied. A seek ends a takeover where it is and
   draws its last frame, so a seek while paused shows where it landed. */
int  pb_seek(uint32_t frame);
/* Called during a seek that runs PB_PROGRESS_MIN frames or more (a jump past the furthest keyframe, into what has not
   been played yet), every few hundred frames, so the window stays alive; kept across opens */
#define PB_PROGRESS_MIN 1200u
typedef void (*PB_PROGRESS)(uint32_t done, uint32_t total);
void pb_set_progress(PB_PROGRESS progress);
void pb_toggle_pause(void);
void pb_step_once(void);
int  pb_paused(void);

/* Takeover: from the position shown, one side follows the pad and the other keeps playing the log; the log's events,
   checks and keyframes are not applied while it lasts. */
int  pb_enter_takeover(int slot);   /* 0 = P1, 1 = P2: saves a checkpoint here */
int  pb_reset_takeover(void);       /* back to the checkpoint, taken over again */
void pb_exit_takeover(void);        /* leaves it and seeks back to where it began */
int  pb_takeover(void);             /* -1 none, else the side */
int32_t pb_takeover_mark(void);     /* where the last takeover began, or -1 */

uint32_t pb_cur(void);
/* The log's lead-in (the select and loading before the fight) runs but is never shown: playback opens at pb_start()
   and the player's seeks stop there (pb_seek_shown). pb_seek itself reaches any frame, for the tests and the engine */
uint32_t pb_start(void);
int  pb_seek_shown(uint32_t frame);
uint32_t pb_events_applied(void);   /* the log's events applied so far: every one tagged <= pb_cur() */
uint32_t pb_frame_count(void);
uint32_t pb_mismatches(void);       /* over every step and seek */
uint32_t pb_resyncs(void);          /* checks that did not match but were put right from a recorded state, over every step
                                       and seek */
uint32_t pb_keyframes(void);        /* held */
uint32_t pb_interval(void);         /* frames between them */
uint32_t pb_interval_for(uint32_t frames, uint32_t min_interval);
void pb_set_max_keyframes(uint32_t n);      /* tests; 0 restores PB_MAX_KEYFRAMES */
double pb_last_seek_ms(void);

#endif
