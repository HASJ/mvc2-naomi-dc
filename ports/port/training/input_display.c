/*
 * input_display.c  Facing-relative arrows, 3-frame latest-direction merge, and 7x7 arrow rendering
 */

#include <stdio.h>
#include <string.h>

#include "input_display.h"
#include "naomi_input.h"
#include "naomi_host.h"
#include "menu_sdl.h"

#define ID_BTN_MASK (JVS_B1 | JVS_B2 | JVS_B3 | JVS_B4 | JVS_B5 | JVS_B6)

/* 7x7 1bpp arrow bitmaps ordered by numpad 1..9 (bit 6 = leftmost pixel .. bit 0 = rightmost pixel) */
static const uint8_t arrow_glyphs[10][7] = {
    { 0, 0, 0, 0, 0, 0, 0 },
    /* 1: ↙ down-back */
    { 0x03, 0x06, 0x4C, 0x58, 0x70, 0x7E, 0x00 },
    /* 2: ↓ down */
    { 0x08, 0x08, 0x08, 0x49, 0x2A, 0x1C, 0x08 },
    /* 3: ↘ down-forward */
    { 0x60, 0x30, 0x19, 0x0D, 0x07, 0x3F, 0x00 },
    /* 4: ← back */
    { 0x08, 0x18, 0x3F, 0x7F, 0x3F, 0x18, 0x08 },
    /* 5: · neutral dot (not shown for blank dir) */
    { 0x00, 0x00, 0x1C, 0x1C, 0x1C, 0x00, 0x00 },
    /* 6: → forward */
    { 0x08, 0x0C, 0x7E, 0x7F, 0x7E, 0x0C, 0x08 },
    /* 7: ↖ up-back */
    { 0x00, 0x7E, 0x70, 0x58, 0x4C, 0x06, 0x03 },
    /* 8: ↑ up */
    { 0x08, 0x1C, 0x2A, 0x49, 0x08, 0x08, 0x08 },
    /* 9: ↗ up-forward */
    { 0x00, 0x3F, 0x07, 0x0D, 0x19, 0x30, 0x60 },
};

void id_init(ID_STATE* st) {
    if (st != NULL) {
        memset(st, 0, sizeof *st);
        st->sides[0].prev_dir = 5;
        st->sides[1].prev_dir = 5;
    }
}

void id_reset(ID_STATE* st) {
    id_init(st);
}

uint8_t id_rel_dir(uint32_t jvs, int facing_dir) {
    int u = (jvs & JVS_UP) != 0;
    int d = (jvs & JVS_DOWN) != 0;
    int l = (jvs & JVS_LEFT) != 0;
    int r = (jvs & JVS_RIGHT) != 0;
    int vx = r - l;
    int vy = u - d;
    int fx = facing_dir ? vx : -vx;
    return (uint8_t)((vy + 1) * 3 + (fx + 1) + 1);
}

static void side_push(ID_SIDE* sd, const ID_ENTRY* e) {
    int move_n = sd->count < ID_HISTORY ? sd->count : ID_HISTORY - 1;
    if (move_n > 0) {
        memmove(&sd->entries[1], &sd->entries[0], (size_t)move_n * sizeof(ID_ENTRY));
    }
    sd->entries[0] = *e;
    if (sd->count < ID_HISTORY) {
        sd->count++;
    }
}

static void side_step(ID_SIDE* sd, uint32_t t, uint32_t raw_jvs, int facing_dir) {
    uint8_t dir_now = id_rel_dir(raw_jvs, facing_dir);
    uint16_t btns_now = (uint16_t)(raw_jvs & ID_BTN_MASK);
    uint16_t btn_pressed = (uint16_t)(btns_now & ~sd->prev_btns);
    int dir_changed = (dir_now != sd->prev_dir);
    int new_dir_step = dir_changed && (dir_now != 5);

    if (new_dir_step && btn_pressed != 0) {
        /* Simultaneous direction change + button press on the exact same frame -> single entry */
        ID_ENTRY e;
        memset(&e, 0, sizeof e);
        e.rel_dir = dir_now;
        e.btns = btn_pressed;
        e.frames = 1;
        e.dir_frame = t;
        e.btn_frame = t;
        e.has_dir = 1;
        e.has_btn = 1;
        side_push(sd, &e);
    } else if (new_dir_step) {
        /* If latest entry is a pure button press within 3 frames (no direction yet), merge INTO latest only */
        if (sd->count > 0 && sd->entries[0].has_btn && !sd->entries[0].has_dir &&
            (t - sd->entries[0].btn_frame) <= ID_MERGE_WINDOW) {
            sd->entries[0].rel_dir = dir_now;
            sd->entries[0].has_dir = 1;
            sd->entries[0].dir_frame = t;
            if (sd->entries[0].frames < 999) {
                sd->entries[0].frames++;
            }
        } else {
            ID_ENTRY e;
            memset(&e, 0, sizeof e);
            e.rel_dir = dir_now;
            e.frames = 1;
            e.dir_frame = t;
            e.has_dir = 1;
            side_push(sd, &e);
        }
    } else if (btn_pressed != 0) {
        /* If latest entry is a pure direction within 3 frames (no button yet), merge ONLY with latest direction */
        if (sd->count > 0 && sd->entries[0].has_dir && !sd->entries[0].has_btn &&
            (t - sd->entries[0].dir_frame) <= ID_MERGE_WINDOW) {
            sd->entries[0].btns |= btn_pressed;
            sd->entries[0].has_btn = 1;
            sd->entries[0].btn_frame = t;
            if (sd->entries[0].frames < 999) {
                sd->entries[0].frames++;
            }
        } else if (sd->count > 0 && sd->entries[0].has_btn && (t - sd->entries[0].btn_frame) <= ID_MERGE_WINDOW &&
                   (!sd->entries[0].has_dir || sd->entries[0].rel_dir == dir_now || dir_now == 5)) {
            /* Additional button plinked/pressed within 3f on same direction/neutral also joins latest entry */
            sd->entries[0].btns |= btn_pressed;
            sd->entries[0].btn_frame = t;
            if (sd->entries[0].frames < 999) {
                sd->entries[0].frames++;
            }
        } else {
            ID_ENTRY e;
            memset(&e, 0, sizeof e);
            e.rel_dir = dir_now;
            e.btns = btn_pressed;
            e.frames = 1;
            e.has_dir = (dir_now != 5) ? 1 : 0;
            e.dir_frame = e.has_dir ? t : 0u;
            e.btn_frame = t;
            e.has_btn = 1;
            side_push(sd, &e);
        }
    } else if ((dir_now != 5 || btns_now != 0) && sd->count > 0) {
        /* Continuing hold of the latest entry */
        if ((sd->entries[0].rel_dir == dir_now || (!sd->entries[0].has_dir && dir_now == 5)) &&
            (sd->entries[0].btns == 0 || (btns_now & sd->entries[0].btns) != 0)) {
            if (sd->entries[0].frames < 999) {
                sd->entries[0].frames++;
            }
        }
    }

    sd->prev_dir = dir_now;
    sd->prev_btns = btns_now;
}

void id_step(ID_STATE* st, uint32_t frame_counter, const uint32_t raw_jvs[2], const int facing_dir[2]) {
    int s;
    if (st == NULL || raw_jvs == NULL || facing_dir == NULL) {
        return;
    }
    if (st->initialized) {
        if (frame_counter == st->last_frame) {
            return;
        }
        if (frame_counter < st->last_frame && (st->last_frame - frame_counter) > 1u) {
            id_reset(st);
        }
    }
    st->initialized = 1;
    st->last_frame = frame_counter;
    for (s = 0; s < 2; s++) {
        side_step(&st->sides[s], frame_counter, raw_jvs[s], facing_dir[s]);
    }
}

void id_draw_arrow(uint32_t* buf, int bw, int bh, int x, int y, uint8_t rel_dir, uint32_t color, int scale) {
    int r, c, sy, sx;
    if (buf == NULL || rel_dir < 1 || rel_dir > 9 || scale < 1) {
        return;
    }
    for (r = 0; r < 7; r++) {
        uint8_t row = arrow_glyphs[rel_dir][r];
        for (c = 0; c < 7; c++) {
            if (!((row >> (6 - c)) & 1)) {
                continue;
            }
            for (sy = 0; sy < scale; sy++) {
                int py = y + r * scale + sy;
                if (py < 0 || py >= bh) {
                    continue;
                }
                for (sx = 0; sx < scale; sx++) {
                    int px = x + c * scale + sx;
                    if (px >= 0 && px < bw) {
                        buf[(size_t)py * (size_t)bw + (size_t)px] = color;
                    }
                }
            }
        }
    }
}

int id_format_buttons(uint16_t btns, char* dst, int dst_cap) {
    static const struct {
        uint16_t bit;
        const char* label;
    } map[6] = {
        { JVS_B1, "LP" }, { JVS_B2, "HP" }, { JVS_B4, "LK" },
        { JVS_B5, "HK" }, { JVS_B3, "A1" }, { JVS_B6, "A2" },
    };
    int i, cnt = 0, pos = 0;
    if (dst == NULL || dst_cap <= 0) {
        return 0;
    }
    dst[0] = 0;
    for (i = 0; i < 6; i++) {
        if (btns & map[i].bit) {
            int n = snprintf(dst + pos, (size_t)(dst_cap - pos), "%s%s", cnt > 0 ? "+" : "", map[i].label);
            if (n > 0 && pos + n < dst_cap) {
                pos += n;
            }
            cnt++;
        }
    }
    return cnt;
}

static void fill_rect_argb(uint32_t* buf, int bw, int bh, int x, int y, int w, int h, uint32_t col) {
    int ry, rx;
    if (w <= 0 || h <= 0) {
        return;
    }
    for (ry = y; ry < y + h; ry++) {
        if (ry < 0 || ry >= bh) {
            continue;
        }
        for (rx = x; rx < x + w; rx++) {
            if (rx >= 0 && rx < bw) {
                buf[(size_t)ry * (size_t)bw + (size_t)rx] = col;
            }
        }
    }
}

static uint32_t btn_color(uint16_t bit) {
    if (bit & (JVS_B1 | JVS_B4)) return 0xFF64C8FFu; /* lights: cyan-blue */
    if (bit & (JVS_B2 | JVS_B5)) return 0xFFFF6E6Eu; /* heavies: coral-red */
    return 0xFF8CFF78u;                              /* assists: green */
}

void id_draw_side(const ID_SIDE* side, uint32_t* buf, int bw, int bh, int x, int y, int align_right,
                  int max_rows) {
    static const struct {
        uint16_t bit;
        const char* label;
    } bmap[6] = {
        { JVS_B1, "LP" }, { JVS_B2, "HP" }, { JVS_B4, "LK" },
        { JVS_B5, "HK" }, { JVS_B3, "A1" }, { JVS_B6, "A2" },
    };
    int rows, r;
    int col_w = 88;
    if (side == NULL || buf == NULL || max_rows <= 0) {
        return;
    }
    rows = side->count < max_rows ? side->count : max_rows;
    if (rows <= 0) {
        return;
    }
    fill_rect_argb(buf, bw, bh, align_right ? x - col_w : x, y, col_w, rows * 11 + 4, 0xB010141Cu);
    for (r = 0; r < rows; r++) {
        const ID_ENTRY* e = &side->entries[r];
        char fbuf[8];
        int ry = y + 2 + r * 11;
        int rx = align_right ? (x - col_w + 3) : (x + 3);
        int bx, i;

        snprintf(fbuf, sizeof fbuf, "%3u", (unsigned)e->frames);
        menu_text(buf, bw, bh, rx, ry + 1, fbuf, 0xFFB8C2D4u, 1);

        if (e->rel_dir != 5) {
            id_draw_arrow(buf, bw, bh, rx + 22, ry + 1, e->rel_dir, 0xFFFFE066u, 1);
        }

        bx = rx + 33;
        for (i = 0; i < 6; i++) {
            if (e->btns & bmap[i].bit) {
                if (bx + 14 <= (align_right ? x - 2 : x + col_w - 2)) {
                    menu_text(buf, bw, bh, bx, ry + 1, bmap[i].label, btn_color(bmap[i].bit), 1);
                }
                bx += 15;
            }
        }
    }
}

/* ---- unit tests ---- */

int id_run_check_cli(void) {
    ID_STATE st;
    uint32_t in[2] = { 0u, 0u };
    int dir[2] = { 1, 0 };
    char buf[32];

    /* 1. Facing-relative arrow orientation */
    if (id_rel_dir(JVS_RIGHT, 1) != 6 || id_rel_dir(JVS_LEFT, 1) != 4 ||
        id_rel_dir(JVS_LEFT, 0) != 6 || id_rel_dir(JVS_RIGHT, 0) != 4 ||
        id_rel_dir(JVS_DOWN | JVS_RIGHT, 1) != 3 || id_rel_dir(JVS_DOWN | JVS_LEFT, 0) != 3 ||
        id_rel_dir(JVS_UP | JVS_LEFT, 0) != 9 || id_rel_dir(JVS_UP | JVS_RIGHT, 0) != 7) {
        host_log("DISPLAY_CHECK FAIL id_facing_flip");
        return 1;
    }

    /* 2. 3-frame merge (dir -> btn within 3f) + no merge past 3f */
    id_init(&st);
    in[0] = JVS_RIGHT; id_step(&st, 1, in, dir); /* f1: -> */
    in[0] = JVS_RIGHT; id_step(&st, 2, in, dir);
    in[0] = JVS_RIGHT | JVS_B1; id_step(&st, 4, in, dir); /* f4 - f1 == 3 <= 3 -> merges! */
    if (st.sides[0].count != 1 || st.sides[0].entries[0].rel_dir != 6 || st.sides[0].entries[0].btns != JVS_B1) {
        host_log("DISPLAY_CHECK FAIL id_merge_dir_btn_3f: count=%d dir=%u btns=0x%x",
                 st.sides[0].count, st.sides[0].entries[0].rel_dir, st.sides[0].entries[0].btns);
        return 1;
    }
    in[0] = JVS_LEFT; id_step(&st, 10, in, dir); /* f10: <- */
    in[0] = JVS_LEFT; id_step(&st, 11, in, dir);
    in[0] = JVS_LEFT; id_step(&st, 12, in, dir);
    in[0] = JVS_LEFT; id_step(&st, 13, in, dir);
    in[0] = JVS_LEFT | JVS_B2; id_step(&st, 14, in, dir); /* f14 - f10 == 4 > 3 -> does NOT merge! */
    if (st.sides[0].count != 3 || st.sides[0].entries[0].btns != JVS_B2 || st.sides[0].entries[1].btns != 0) {
        host_log("DISPLAY_CHECK FAIL id_no_merge_4f: count=%d [0].btns=0x%x [1].btns=0x%x",
                 st.sides[0].count, st.sides[0].entries[0].btns, st.sides[0].entries[1].btns);
        return 1;
    }

    /* 3. Reverse order (btn -> dir within 3f) */
    id_init(&st);
    in[0] = JVS_B4; id_step(&st, 1, in, dir);
    in[0] = JVS_B4 | JVS_RIGHT; id_step(&st, 3, in, dir);
    if (st.sides[0].count != 1 || st.sides[0].entries[0].rel_dir != 6 || st.sides[0].entries[0].btns != JVS_B4) {
        host_log("DISPLAY_CHECK FAIL id_merge_btn_dir: count=%d dir=%u btns=0x%x",
                 st.sides[0].count, st.sides[0].entries[0].rel_dir, st.sides[0].entries[0].btns);
        return 1;
    }

    /* 4. QCF motion sequence preservation: down(f1), down-forward(f2), forward(f3), LP(f4) -> only forward merges! */
    id_init(&st);
    in[0] = JVS_DOWN; id_step(&st, 1, in, dir);
    in[0] = JVS_DOWN | JVS_RIGHT; id_step(&st, 2, in, dir);
    in[0] = JVS_RIGHT; id_step(&st, 3, in, dir);
    in[0] = JVS_RIGHT | JVS_B1; id_step(&st, 4, in, dir);
    if (st.sides[0].count != 3 ||
        st.sides[0].entries[0].rel_dir != 6 || st.sides[0].entries[0].btns != JVS_B1 ||
        st.sides[0].entries[1].rel_dir != 3 || st.sides[0].entries[1].btns != 0 ||
        st.sides[0].entries[2].rel_dir != 2 || st.sides[0].entries[2].btns != 0) {
        host_log("DISPLAY_CHECK FAIL id_qcf_latest_only: count=%d [0]=(%u,0x%x) [1]=(%u,0x%x) [2]=(%u,0x%x)",
                 st.sides[0].count,
                 st.sides[0].entries[0].rel_dir, st.sides[0].entries[0].btns,
                 st.sides[0].entries[1].rel_dir, st.sides[0].entries[1].btns,
                 st.sides[0].entries[2].rel_dir, st.sides[0].entries[2].btns);
        return 1;
    }

    id_format_buttons(JVS_B1 | JVS_B2, buf, sizeof buf);
    if (strcmp(buf, "LP+HP") != 0) {
        host_log("DISPLAY_CHECK FAIL id_format_buttons: %s", buf);
        return 1;
    }
    host_log("DISPLAY_CHECK PASS input_display (facing_flip, 3f_merge, reverse_merge, latest_dir_only)");
    return 0;
}
