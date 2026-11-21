/*
 * input_display.h  Facing-relative directional arrows + 3-frame latest-direction-merge input history
 */

#ifndef MVC2_INPUT_DISPLAY_H
#define MVC2_INPUT_DISPLAY_H

#include <stdint.h>

#define ID_HISTORY 24
#define ID_MERGE_WINDOW 3

/* Relative direction numpad index (5 = neutral, 6 = forward ->, 4 = back <-, 8 = up, 2 = down, etc.) */
typedef struct ID_ENTRY {
    uint8_t      rel_dir;    /* 1..9 relative to point facing */
    uint16_t     btns;       /* bitmask of JVS_B1..JVS_B6 */
    uint16_t     frames;     /* held duration in frames [1..999] */
    uint32_t     dir_frame;  /* frame_counter when this entry got its direction */
    uint32_t     btn_frame;  /* frame_counter when this entry got its first button */
    uint8_t      has_dir;    /* 1 if direction step was recorded */
    uint8_t      has_btn;    /* 1 if button press was recorded */
} ID_ENTRY;

typedef struct ID_SIDE {
    ID_ENTRY     entries[ID_HISTORY]; /* entries[0] = newest */
    int          count;
    uint8_t      prev_dir;
    uint16_t     prev_btns;
    uint32_t     last_input_frame;
} ID_SIDE;

typedef struct ID_STATE {
    int          initialized;
    uint32_t     last_frame;
    ID_SIDE      sides[2];
} ID_STATE;

void     id_init(ID_STATE* st);
void     id_reset(ID_STATE* st);

/* Converts raw world JVS directions + facing (dir: 1 = facing right, 0 = facing left) -> rel numpad 1..9 */
uint8_t  id_rel_dir(uint32_t jvs, int facing_dir);

/* Steps one sim frame for both sides (raw JVS input bits + facing dir for P1/P2). */
void     id_step(ID_STATE* st, uint32_t frame_counter, const uint32_t raw_jvs[2], const int facing_dir[2]);

/* Renders crisp 7x7 directional arrow glyphs into ARGB buffer at (x, y) with integer scale. */
void     id_draw_arrow(uint32_t* buf, int bw, int bh, int x, int y, uint8_t rel_dir, uint32_t color, int scale);

/* Formats pressed buttons into dst (e.g. "LP+HP") and returns button count. */
int      id_format_buttons(uint16_t btns, char* dst, int dst_cap);

/* Draws side s (0 = left, 1 = right-aligned) up to max_rows lines inside buf. */
void     id_draw_side(const ID_SIDE* side, uint32_t* buf, int bw, int bh, int x, int y, int align_right,
                      int max_rows);

int      id_run_check_cli(void);

#endif
