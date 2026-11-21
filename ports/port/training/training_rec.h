/*
 * training_rec.h  .mvc2t training session file: input log, events and checksums
 */

#ifndef TRAINING_REC_H
#define TRAINING_REC_H

#include <stddef.h>
#include <stdint.h>

#define TRSESS_BUILD_ID_LEN 32
#define TRSESS_SRC_PATH_LEN 260
#define TRSESS_CARRY_MAX 128
#define TRSESS_CHECK_INTERVAL 60u

#define TRSESS_EV_SAVE  1   /* a = slot */
#define TRSESS_EV_LOAD  2   /* a = slot */
#define TRSESS_EV_RESET 3   /* a = place (MVC2_TRAINING_PLACE_*), b = swap: a request_reset call */
#define TRSESS_EV_RUN   4   /* a pending reset ran to its end (the frames it steps are not input frames) */

#define TRSESS_CH_IDLE  1   /* TRSESS_CHAPTER_GAP frames since the last mark and both sides idle */
#define TRSESS_CH_LOAD  2   /* a slot was loaded */
#define TRSESS_CH_RESET 3   /* a reset ran */
#define TRSESS_CHAPTER_GAP 3600u    /* a minute of frames */
#define TRSESS_NOTE_LEN 96

#define TRSESS_MISC_COIN 1u
#define TRSESS_MISC_TEST 2u

typedef struct TRSESS_EVENT {
    uint32_t frame;         /* applied after this many input frames, before the next one runs */
    uint8_t kind;
    uint8_t a;
    uint8_t b;
} TRSESS_EVENT;

typedef struct TRSESS_CHAPTER {
    uint32_t frame;
    uint8_t kind;
} TRSESS_CHAPTER;

typedef struct TRSESS_BOOKMARK {
    uint32_t frame;
    char text[TRSESS_NOTE_LEN];
} TRSESS_BOOKMARK;

typedef struct TRSESS_CHECK {
    uint32_t frame;         /* input frames run when the hash was taken */
    uint64_t hash;
} TRSESS_CHECK;

/* a resync point (training_resync.h): the game state at one recorded check, kept where a re-run found the log does not
   reproduce it. full: every non-zero page of the image; otherwise the pages that differ from the point before. comp is
   the deflated pages, raw_len their size before it */
typedef struct TRSESS_RESYNC {
    uint32_t check;         /* index in checks */
    uint32_t frame;         /* that check's frame */
    uint8_t full;
    uint32_t raw_len, comp_len;
    uint8_t* comp;
} TRSESS_RESYNC;

typedef struct TRSESS {
    char build_id[TRSESS_BUILD_ID_LEN];
    uint32_t seed;
    int64_t timestamp_utc;
    uint8_t start_mode;
    char disc_id[17];       /* the archived character data it ran on (training_archive.h), or "" */
    uint64_t dll_hash;      /* first 8 bytes of the SHA-256 of the patch's dc_game.dll, 0 for none */
    /* a derived session starts where another session's log reached, not from the canonical boot: the source file
       (src_path, "" for none) run up to input frame src_frame with its first src_event events applied, where
       trsess_hash was src_hash */
    char src_path[TRSESS_SRC_PATH_LEN];
    uint32_t src_frame;
    uint32_t src_event;
    uint64_t src_hash;
    /* the input frames before the fight (the select, the loading and the round's intro): they rebuild it, and the
       session is shown from the frame after them. Every frame stored in a session counts from the boot */
    uint32_t lead_in;
    /* the game's settings put back right after the canonical boot (options, button config, the training menu's), as
       the training bridge gave them (get_settings); none for a session that does not boot */
    uint16_t carry_len;
    uint8_t carry[TRSESS_CARRY_MAX];
    uint32_t frame_count;
    uint32_t* p1;           /* the words the game read, per frame */
    uint32_t* p2;
    uint32_t* misc;         /* TRSESS_MISC_* per frame */
    uint32_t frame_cap;
    TRSESS_EVENT* events;
    uint32_t event_count, event_cap;
    TRSESS_CHECK* checks;
    uint32_t check_count, check_cap;
    TRSESS_CHAPTER* chapters;
    uint32_t chapter_count, chapter_cap;
    TRSESS_BOOKMARK* bookmarks;
    uint32_t bookmark_count, bookmark_cap;
    TRSESS_RESYNC* resync;  /* in check order; none in a session that re-simulates */
    uint32_t resync_count;
    uint32_t resync_ram, resync_data, resync_bss;   /* the bytes of each region of the images in resync */
} TRSESS;

void trsess_init(TRSESS* s);
void trsess_free(TRSESS* s);
int  trsess_push_frame(TRSESS* s, uint32_t p1, uint32_t p2, uint32_t misc);
int  trsess_push_event(TRSESS* s, uint8_t kind, uint8_t a, uint8_t b);
int  trsess_push_check(TRSESS* s, uint64_t hash);
int  trsess_push_chapter(TRSESS* s, uint8_t kind);
int  trsess_push_bookmark(TRSESS* s, const char* text);
int  trsess_save(const TRSESS* s, const char* path);
int  trsess_load(TRSESS* s, const char* path);

/* a point in a session's log: the file (path, "" while it is the one being recorded), the input frame, the events
   applied and the state's hash there, with what a session continuing from it runs on */
typedef struct TRSESS_POINT {
    char path[TRSESS_SRC_PATH_LEN];
    uint32_t frame;
    uint32_t events;
    uint64_t hash;
    char build_id[TRSESS_BUILD_ID_LEN];
    char disc_id[17];
    uint64_t dll_hash;
    uint32_t seed;
    int64_t timestamp_utc;
    uint8_t start_mode;
} TRSESS_POINT;

/* the recorder: one session at a time, fed by the main loop and the training module */
struct HOST_INPUT;
int  trsess_rec_begin(const char* build_id, uint32_t seed, int64_t timestamp_utc, uint8_t start_mode);
int  trsess_rec_active(void);
int  trsess_rec_fight_seen(void);           /* the recording has reached the fight (its lead-in is over) */
void trsess_rec_frame(void);                /* before naomi_run_frame: records host_input() */
void trsess_rec_frame_done(void);           /* after it: a checksum every TRSESS_CHECK_INTERVAL frames */
void trsess_rec_event(uint8_t kind, uint8_t a, uint8_t b);
/* makes the session being recorded a derived one: it starts at frame `frame` of the session in `path`, with `events`
   of its events applied, where the state hashed to `hash` */
void trsess_rec_set_source(const char* path, uint32_t frame, uint32_t events, uint64_t hash);
int  trsess_rec_finish(const char* path);   /* saves (path may be NULL) and frees */
TRSESS* trsess_rec_take(void);              /* hands the session to the caller, who frees it */
uint32_t trsess_rec_serial(void);           /* changes with every recording begun */
int  trsess_rec_point(TRSESS_POINT* out);   /* where the recording stands now (path ""); 0 when off */
uint64_t trsess_hash(void);
uint64_t trsess_dll_hash(void);             /* of the active patch's dc_game.dll */

int  trsess_live_begin(void);               /* canonical boot through the patch id, then start recording */
/* the game stands at `from` (a point in a written session): records a derived session from there, on that session's
   build and character data, in a new folder; no boot. 0 while recording, or if its character data is missing */
int  trsess_live_begin_derived(const TRSESS_POINT* from);
/* records a session derived from `from` without mounting or a folder (a takeover in session playback); 0 while
   recording */
int  trsess_rec_begin_derived(const TRSESS_POINT* from);
/* the recording becomes the live session: its character data mounted and its folder made (a kept takeover) */
int  trsess_live_adopt(void);
void trsess_live_end(void);
void trsess_clean_stale_journals(void);     /* startup: journals a crashed session left, Windows only */
const char* trsess_live_dir(void);          /* the folder of the session being recorded, or "" */
int  trsess_live_next_shot(char* out, size_t cap);   /* path of the screenshot the next bookmark will own */
int  trsess_live_bookmark(const char* text);         /* keeps a bookmark at this frame and rewrites notes.md */
void trsess_live_write_notes(void);
unsigned trsess_note_count(void);                     /* bookmarks kept so far */                 /* save replays/training/<stamp>/session.mvc2t and stop */

/* canonical boot, then the log run again through the same training code; returns the number of
   mismatches against src (0 = exact) and fills out with the new recording */
int  trsess_resim(const TRSESS* src, TRSESS* out);
/* what a re-simulation and a playback both start from: the archived character data mounted, the canonical boot
   through the session's patch, the dc_game.dll hash checked, the slots cleared; 0 (and unmounted) on failure */
int  trsess_boot(const TRSESS* src);
/* A derived session's boot runs its source (and that one's, up to TRSESS_MAX_CHAIN) up to the point it starts from,
   checks the state there against src_hash, and refuses (0) a source that is missing, on another build or does not
   reach that state. The progress callback, if set, sees each source run */
#define TRSESS_MAX_CHAIN 16
typedef void (*TRSESS_PROGRESS)(uint32_t done, uint32_t total);
void trsess_set_boot_progress(TRSESS_PROGRESS progress);
/* runs src's log from the state its boot left, to input frame `frame` with its first `events` events applied (at
   that frame, events stop at that count): where the recorder was then. 0 if that point is not in the log */
int  trsess_run_to(const TRSESS* src, uint32_t frame, uint32_t events);
void trsess_set_input(const TRSESS* src, uint32_t f);      /* the host input the game read at input frame f */
int  trsess_verify_cli(const char* path);

int  trsess_run_check_cli(void);

#endif
