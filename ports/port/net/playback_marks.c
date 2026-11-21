/*
 * playback_marks.c  The chapter list both kinds of playback share
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "playback_marks.h"
#include "playback.h"
#include "menu_sdl.h"

#define ROWS 12
#define PANEL_W 264

static PB_MARK* marks;
static uint32_t mark_count;
static uint32_t sel;

void pbm_clear(void) {
    free(marks);
    marks = NULL;
    mark_count = 0;
    sel = 0;
}

void pbm_set(const PB_MARK* in, uint32_t count) {
    uint32_t i, j;

    pbm_clear();
    if (in == NULL || count == 0) {
        return;
    }
    marks = (PB_MARK*)malloc(count * sizeof *marks);
    if (marks == NULL) {
        return;
    }
    memcpy(marks, in, count * sizeof *marks);
    mark_count = count;
    for (i = 1; i < mark_count; i++) {      /* frame order, stable */
        PB_MARK m = marks[i];
        for (j = i; j > 0 && marks[j - 1].frame > m.frame; j--) {
            marks[j] = marks[j - 1];
        }
        marks[j] = m;
    }
}

uint32_t pbm_count(void) {
    return mark_count;
}

const PB_MARK* pbm_get(uint32_t i) {
    return i < mark_count ? &marks[i] : NULL;
}

uint32_t pbm_selected(void) {
    return sel;
}

static int towards(int dir) {
    int i;
    uint32_t cur = pb_cur();

    if (dir < 0) {
        for (i = (int)mark_count - 1; i >= 0; i--) {
            if (marks[i].frame + 30u < cur) {
                return i;
            }
        }
    } else {
        for (i = 0; i < (int)mark_count; i++) {
            if (marks[i].frame > cur) {
                return i;
            }
        }
    }
    return -1;
}

int pbm_action(int action) {
    int m;

    if (mark_count == 0 || !pb_active()) {
        return 0;
    }
    switch (action) {
    case PBM_UP:
        if (sel > 0) {
            sel--;
        }
        return 1;
    case PBM_DOWN:
        if (sel + 1u < mark_count) {
            sel++;
        }
        return 1;
    case PBM_JUMP:
        pb_seek_shown(marks[sel].frame);
        return 1;
    case PBM_PREV:
    case PBM_NEXT:
        m = towards(action == PBM_PREV ? -1 : 1);
        if (m >= 0) {
            sel = (uint32_t)m;
            pb_seek_shown(marks[m].frame);
        }
        return 1;
    default:
        return 0;
    }
}

int pbm_chapter_at(uint32_t frame, uint32_t* nth, uint32_t* total) {
    int found = -1;
    uint32_t i, ch = 0;

    *nth = 0;
    for (i = 0; i < mark_count; i++) {
        if (marks[i].chapter && !marks[i].sub) {
            ch++;
            if (marks[i].frame <= frame) {
                found = (int)i;
                *nth = ch;
            }
        }
    }
    *total = ch;
    return found;
}

static void fill(uint32_t* argb, int w, int h, int x, int y, int rw, int rh, uint32_t color) {
    int xx, yy;
    for (yy = y; yy < y + rh && yy < h; yy++) {
        for (xx = x; xx < x + rw && xx < w; xx++) {
            if (xx >= 0 && yy >= 0) {
                argb[yy * w + xx] = color;
            }
        }
    }
}

static void text(uint32_t* argb, int w, int h, int x, int y, const char* s, uint32_t color) {
    menu_text(argb, w, h, x + 1, y + 1, s, 0xFF000000u, 1);
    menu_text(argb, w, h, x, y, s, color, 1);
}

void pbm_draw_takeover(uint32_t* argb, int w, int h, int side, const char* line) {
    char tag[16];
    int tw;

    snprintf(tag, sizeof tag, "TAKEOVER P%d", side + 1);
    tw = menu_text_width(tag, 1);
    fill(argb, w, h, (w - tw) / 2 - 4, 66, tw + 8, 12, 0xA00C1222u);
    text(argb, w, h, (w - tw) / 2, 68, tag, 0xFFFFD040u);
    if (line != NULL) {
        tw = menu_text_width(line, 1);
        fill(argb, w, h, (w - tw) / 2 - 4, 80, tw + 8, 12, 0xA00C1222u);
        text(argb, w, h, (w - tw) / 2, 82, line, 0xFFB0B8C8u);
    }
}

void pbm_draw_ticks(uint32_t* argb, int w, int h, int bar_x, int bar_y, int bar_w, uint32_t frames) {
    uint32_t i, start = pb_start();
    if (frames == 0) {
        return;
    }
    for (i = 0; i < mark_count; i++) {
        uint32_t at = marks[i].frame > start ? marks[i].frame - start : 0u;
        int mx = bar_x + (int)((uint64_t)at * (uint64_t)bar_w / (uint64_t)frames);
        fill(argb, w, h, mx, bar_y - (marks[i].sub ? 1 : 3), 2, marks[i].sub ? 8 : 12, marks[i].color);
    }
}

void pbm_draw_list(uint32_t* argb, int w, int h, const char* title) {
    char line[96];
    uint32_t i, first, cur = pb_cur();
    int at = -1, y, lh = 11;

    if (mark_count == 0 || argb == NULL) {
        return;
    }
    for (i = 0; i < mark_count; i++) {      /* the mark the position is in */
        if (marks[i].frame <= cur) {
            at = (int)i;
        }
    }
    first = sel > ROWS / 2 ? sel - ROWS / 2 : 0u;
    if (first + ROWS > mark_count) {
        first = mark_count > ROWS ? mark_count - ROWS : 0u;
    }
    /* rows 11 pixels apart, or 16 when a label shown has a character past ASCII (a Unifont glyph is 16 tall) */
    for (i = first; i < mark_count && i < first + ROWS; i++) {
        const unsigned char* c = (const unsigned char*)marks[i].label;
        for (; *c != 0 && *c < 0x80; c++) {
        }
        if (*c != 0) {
            lh = 16;
        }
    }
    fill(argb, w, h, w - PANEL_W - 6, 6, PANEL_W, 14 + ROWS * lh + 2, 0xC00C1222u);
    text(argb, w, h, w - PANEL_W, 10, title, 0xFF40C0E0u);
    y = lh == 16 ? 28 : 24;
    for (i = first; i < mark_count && i < first + ROWS; i++) {
        const PB_MARK* m = &marks[i];
        uint32_t t = m->frame > pb_start() ? m->frame - pb_start() : 0u;    /* from the fight */
        snprintf(line, sizeof line, "%c%c%s %2u:%02u %s", i == sel ? '>' : ' ', (int)i == at ? '*' : ' ',
                 m->sub ? "  " : "", t / 3600u, (t / 60u) % 60u, m->label);
        line[menu_text_fit(line, PANEL_W - 12, 1)] = 0;     /* cut between characters to the panel */
        text(argb, w, h, w - PANEL_W, y, line, i == sel ? 0xFFFFFF60u : m->color);
        y += lh;
    }
}
