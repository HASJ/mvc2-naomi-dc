/*
 * playback_marks.h  The list of chapters (and notes, and subchapters) of whatever the playback engine has open,
 * shared by match replays and training sessions: selection, jumps, and its drawing
 */

#ifndef PLAYBACK_MARKS_H
#define PLAYBACK_MARKS_H

#include <stdint.h>

#define PBM_LABEL 40

typedef struct PB_MARK {
    uint32_t frame;         /* a jump lands here (pb_seek) */
    uint8_t sub;            /* drawn indented, under the mark before it (a KO under its match) */
    uint8_t chapter;        /* counts as a chapter in "CH n/m" (a training note does not) */
    uint32_t color;         /* ARGB in the list and on the bar */
    char label[PBM_LABEL];
} PB_MARK;

#define PBM_UP   1
#define PBM_DOWN 2
#define PBM_JUMP 3          /* to the selected mark */
#define PBM_PREV 4          /* to the mark before the position (half a second of slack, so a second press goes on) */
#define PBM_NEXT 5

void pbm_set(const PB_MARK* marks, uint32_t count);    /* copies them, in frame order */
void pbm_clear(void);
uint32_t pbm_count(void);
const PB_MARK* pbm_get(uint32_t i);
uint32_t pbm_selected(void);
int  pbm_action(int action);                /* 1 if it was used */
/* the last top-level chapter at or before frame, or -1; nth counts from 1 among top-level chapters */
int  pbm_chapter_at(uint32_t frame, uint32_t* nth, uint32_t* total);

void pbm_draw_list(uint32_t* argb, int w, int h, const char* title);
void pbm_draw_ticks(uint32_t* argb, int w, int h, int bar_x, int bar_y, int bar_w, uint32_t frames);
/* during a takeover, in place of the playback's bar: a tag under the timer naming the side, and a line under it
   (the takeover's keys, a message) unless NULL */
void pbm_draw_takeover(uint32_t* argb, int w, int h, int side, const char* line);

#endif
