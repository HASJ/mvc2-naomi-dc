/*
 * training_rec.h  .mvc2t training session file: input log, events and checksums
 */

#ifndef TRAINING_REC_H
#define TRAINING_REC_H

#include <stdint.h>

#define TRSESS_BUILD_ID_LEN 32

#define TRSESS_EV_SAVE  1   /* a = slot */
#define TRSESS_EV_LOAD  2   /* a = slot */
#define TRSESS_EV_RESET 3   /* a = place (MVC2_TRAINING_PLACE_*), b = swap */

typedef struct TRSESS_EVENT {
    uint32_t frame;         /* applied after this many input frames, before the next one runs */
    uint8_t kind;
    uint8_t a;
    uint8_t b;
} TRSESS_EVENT;

typedef struct TRSESS_CHECK {
    uint32_t frame;         /* input frames run when the hash was taken */
    uint64_t hash;
} TRSESS_CHECK;

typedef struct TRSESS {
    char build_id[TRSESS_BUILD_ID_LEN];
    uint32_t seed;
    int64_t timestamp_utc;
    uint8_t start_mode;
    uint32_t frame_count;
    uint32_t* p1;           /* the words the game read, per frame */
    uint32_t* p2;
    uint32_t frame_cap;
    TRSESS_EVENT* events;
    uint32_t event_count, event_cap;
    TRSESS_CHECK* checks;
    uint32_t check_count, check_cap;
} TRSESS;

void trsess_init(TRSESS* s);
void trsess_free(TRSESS* s);
int  trsess_push_frame(TRSESS* s, uint32_t p1, uint32_t p2);
int  trsess_push_event(TRSESS* s, uint8_t kind, uint8_t a, uint8_t b);
int  trsess_push_check(TRSESS* s, uint64_t hash);
int  trsess_save(const TRSESS* s, const char* path);
int  trsess_load(TRSESS* s, const char* path);

int  trsess_run_check_cli(void);

#endif
