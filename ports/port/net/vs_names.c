/*
 * vs_names.c  The players' names or player IDs in a local versus (see vs_names.h)
 */

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "vs_names.h"
#include "mvc2_match_api.h"
#include "naomi_host.h"
#include "menu_sdl.h"
#include "utf8.h"

#define NAME_CAP 32             /* a replay header's name, with its end */
#define COLS 10

static const char GRID[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.";
#define CELL_DEL ((int)sizeof GRID - 1)         /* the cells after the letters */
#define CELL_OK (CELL_DEL + 1)
#define CELLS (CELL_OK + 1)

static struct {
    int open;
    int cur;
    char text[NAME_CAP];
    uint32_t last;              /* the bits of the frame before, for presses */
} box[2];
static char kept[2][NAME_CAP];
static int typed = -1;          /* the box the keyboard types in: the one opened last */

static void close_box(int side, int keep) {
    if (keep) {
        memcpy(kept[side], box[side].text, sizeof kept[side]);
    }
    box[side].open = 0;
    if (typed == side) {
        typed = box[!side].open ? !side : -1;
    }
}

static int at_versus_select(void) {
    const HOST_PROGRAM* prog = board_program();
    MVC2_MATCH_INFO mi;
    if (prog == NULL || prog->match == NULL) {
        return 0;
    }
    memset(&mi, 0, sizeof mi);
    prog->match->get_info(&mi);
    return mi.ready && mi.has_home_mode && mi.home_mode == 1 && mi.in_select;
}

static void type_cell(int side) {
    size_t n = strlen(box[side].text);
    if (box[side].cur == CELL_DEL) {
        utf8_pop(box[side].text);
    } else if (box[side].cur == CELL_OK) {
        close_box(side, 1);
    } else if (n + 1 < sizeof box[side].text) {
        box[side].text[n] = GRID[box[side].cur];
        box[side].text[n + 1] = 0;
    }
}

static void move_cursor(int side, int dx, int dy) {
    int rows = (CELLS + COLS - 1) / COLS;
    int col = box[side].cur % COLS, row = box[side].cur / COLS;
    col = (col + dx + COLS) % COLS;
    row = (row + dy + rows) % rows;
    box[side].cur = row * COLS + col;
    if (box[side].cur >= CELLS) {
        box[side].cur = CELLS - 1;
    }
}

void vs_names_frame(HOST_INPUT* in, const int select[2]) {
    int side, here = -1;

    for (side = 0; side < 2; side++) {
        uint32_t now, on;
        if (!box[side].open) {
            if (!select[side]) {
                continue;
            }
            if (here < 0) {
                here = at_versus_select();
            }
            if (!here) {
                continue;
            }
            box[side].open = 1;
            box[side].cur = 0;
            typed = side;
            memcpy(box[side].text, kept[side], sizeof box[side].text);
            box[side].last = in->player[side];  /* what is already held does not type */
            in->player[side] = 0;
            in->coin = 0;                       /* SELECT is the coin by default */
            continue;
        }
        if (select[side] || (here < 0 && !(here = at_versus_select())) || here == 0) {
            close_box(side, 0);                 /* SELECT again, or the select is over: unchanged */
            in->player[side] = 0;
            in->coin = 0;
            continue;
        }
        now = in->player[side];
        on = now & ~box[side].last;
        box[side].last = now;
        if (on & JVS_LEFT) move_cursor(side, -1, 0);
        if (on & JVS_RIGHT) move_cursor(side, 1, 0);
        if (on & JVS_UP) move_cursor(side, 0, -1);
        if (on & JVS_DOWN) move_cursor(side, 0, 1);
        if (on & JVS_B1) type_cell(side);
        if (on & JVS_B2) {
            utf8_pop(box[side].text);
        }
        if (on & JVS_START) {
            box[side].cur = CELL_OK;
            type_cell(side);
        }
        in->player[side] = 0;
        in->coin = 0;
    }
}

int vs_names_has_hud(void) {
    return box[0].open || box[1].open;
}

int vs_names_wants_text(void) {
    return typed >= 0 && box[typed].open;
}

void vs_names_text(const char* utf8) {
    if (vs_names_wants_text() && utf8 != NULL) {
        utf8_append_typed(box[typed].text, sizeof box[typed].text, utf8, 0);
    }
}

int vs_names_key(int key) {
    if (!vs_names_wants_text()) {
        return 0;
    }
    if (key == VS_NAMES_KEY_DEL) {
        utf8_pop(box[typed].text);
    } else {
        close_box(typed, key == VS_NAMES_KEY_OK);
    }
    return 1;
}

static void fill(uint32_t* argb, int w, int h, int x, int y, int rw, int rh, uint32_t color) {
    int xx, yy;
    for (yy = y < 0 ? 0 : y; yy < y + rh && yy < h; yy++) {
        for (xx = x < 0 ? 0 : x; xx < x + rw && xx < w; xx++) {
            argb[yy * w + xx] = color;
        }
    }
}

static void text(uint32_t* argb, int w, int h, int x, int y, const char* s, uint32_t color) {
    menu_text(argb, w, h, x + 1, y + 1, s, 0xFF000000u, 1);
    menu_text(argb, w, h, x, y, s, color, 1);
}

void vs_names_draw(uint32_t* argb, int w, int h) {
    int side;
    for (side = 0; side < 2; side++) {
        int bw = 228, bh = 144, x = side ? w - bw - 16 : 16, y = 150, i;
        char line[NAME_CAP + 8];
        if (!box[side].open) {
            continue;
        }
        fill(argb, w, h, x, y, bw, bh, 0xE00C1222u);
        snprintf(line, sizeof line, "P%d NAME OR PLAYER ID", side + 1);
        text(argb, w, h, x + 8, y + 6, line, 0xFFFFD040u);
        /* the field tall enough for a Unifont glyph, 7 rows above the text's y and 9 below its 7 */
        snprintf(line, sizeof line, "%s_", box[side].text);
        fill(argb, w, h, x + 8, y + 18, bw - 16, 18, side == typed ? 0xFF34466Au : 0xFF28344Cu);
        text(argb, w, h, x + 12, y + 26, line, 0xFFFFFFFFu);
        for (i = 0; i < CELLS; i++) {
            int cx = x + 10 + (i % COLS) * 21, cy = y + 42 + (i / COLS) * 16;
            const char* label;
            char one[2] = { 0, 0 };
            if (i == CELL_DEL) {
                label = "DEL";
            } else if (i == CELL_OK) {
                label = "OK";
            } else {
                one[0] = GRID[i];
                label = one;
            }
            if (i == box[side].cur) {
                fill(argb, w, h, cx - 3, cy - 3, (int)strlen(label) * 8 + 6, 14, 0xFF40C0E0u);
            }
            text(argb, w, h, cx, cy, label, i == box[side].cur ? 0xFF000000u : 0xFFE0E8F0u);
        }
        text(argb, w, h, x + 8, y + bh - 26, "LP TYPE  HP DEL  START OK", 0xFFB0B8C8u);
        if (side == typed) {
            text(argb, w, h, x + 8, y + bh - 14, "OR KEYBOARD: ENTER OK  ESC", 0xFFB0B8C8u);
        }
    }
}

/* a netplay player ID: P- and eight hex digits */
static int is_player_id(const char* s) {
    int i;
    if (s[0] != 'P' || s[1] != '-' || strlen(s) != 10) {
        return 0;
    }
    for (i = 2; i < 10; i++) {
        if (!isxdigit((unsigned char)s[i])) {
            return 0;
        }
    }
    return 1;
}

void vs_names_set(int side, const char* text) {
    memset(kept[side & 1], 0, sizeof kept[0]);
    if (text != NULL) utf8_copy(kept[side & 1], sizeof kept[0], text);
}

int vs_names_kept(int side) {
    return kept[side & 1][0] != 0;
}

void vs_names_for_replay(int side, char* id, size_t id_cap, char* name, size_t name_cap) {
    const char* k = kept[side & 1];
    if (k[0] == 0) {
        snprintf(id, id_cap, "LOCAL-P%d", (side & 1) + 1);
        snprintf(name, name_cap, "P%d", (side & 1) + 1);
    } else if (is_player_id(k)) {
        snprintf(id, id_cap, "%s", k);
        snprintf(name, name_cap, "%s", k);
    } else if (strlen(k) + 3 <= id_cap || id_cap < 9) {
        snprintf(id, id_cap, "L-%s", k);
        utf8_drop_partial(id);
        utf8_copy(name, name_cap, k);
    } else {
        /* a name longer than the ID: its start, cut between characters, and a hash of all of it, so two long
           names that begin alike stay two players */
        char head[16];
        uint32_t hash = 2166136261u;
        const unsigned char* c;
        for (c = (const unsigned char*)k; *c != 0; c++) {
            hash = (hash ^ *c) * 16777619u;
        }
        utf8_copy(head, id_cap - 7 < sizeof head ? id_cap - 7 : sizeof head, k);
        snprintf(id, id_cap, "L-%s~%04X", head, (unsigned)((hash ^ (hash >> 16)) & 0xFFFFu));
        utf8_copy(name, name_cap, k);
    }
}

/* ---- check ---- */

static int press(int side, uint32_t bits, int sel) {
    HOST_INPUT in;
    int s[2] = { 0, 0 };
    memset(&in, 0, sizeof in);
    in.player[side] = bits;
    s[side] = sel;
    vs_names_frame(&in, s);
    return in.player[side] == 0;        /* taken from the game */
}

static int tap(int side, uint32_t bits) {
    int ok = press(side, bits, 0);
    return press(side, 0, 0) && ok;
}

/* at a versus select: P1 types a name, P2 an ID; both kept, their input kept from the game while the box is open,
   and SELECT again closes a box unchanged */
int vs_names_run_check_cli(void) {
    const HOST_PROGRAM* prog = board_program();
    char id[16], name[32];
    int f, i, taken = 1;

    if (prog == NULL || prog->match == NULL) {
        host_log("VS_NAMES FAIL: no match bridge (run the Dreamcast version)");
        return 1;
    }
    for (f = 0; f < 900 && !prog->match->is_ready(); f++) {
        HOST_INPUT in;
        memset(&in, 0, sizeof in);
        host_set_input(&in);
        naomi_run_frame();
    }
    prog->match->start_versus(0x5EEDu);
    for (f = 0; f < 120; f++) {
        HOST_INPUT in;
        memset(&in, 0, sizeof in);
        host_set_input(&in);
        naomi_run_frame();
    }
    if (!at_versus_select()) {
        host_log("VS_NAMES FAIL: not at a versus select");
        return 1;
    }
    /* P1: SELECT, then "BOB": B is right 1, O is right 4 on row 2 (14), B again */
    taken &= press(0, 0, 1);
    taken &= tap(0, JVS_RIGHT);
    taken &= tap(0, JVS_B1);                                    /* B */
    for (i = 0; i < 3; i++) taken &= tap(0, JVS_RIGHT);
    taken &= tap(0, JVS_DOWN);                                  /* O (row 1, col 4) */
    taken &= tap(0, JVS_B1);
    taken &= tap(0, JVS_UP);
    for (i = 0; i < 3; i++) taken &= tap(0, JVS_LEFT);
    taken &= tap(0, JVS_B1);                                    /* B */
    taken &= tap(0, JVS_START);
    /* P2: SELECT, then "P-" and eight hex digits by typing cells directly */
    {
        static const char want[] = "P-0A1B2C3D";
        taken &= press(1, 0, 1);
        for (i = 0; want[i] != 0; i++) {
            box[1].cur = (int)(strchr(GRID, want[i]) - GRID);
            taken &= tap(1, JVS_B1);
        }
        taken &= tap(1, JVS_START);
    }
    /* P1 again: SELECT, a letter, SELECT: unchanged */
    taken &= press(0, 0, 1);
    taken &= tap(0, JVS_B1);
    press(0, 0, 1);
    if (!taken) {
        host_log("VS_NAMES FAIL: an open box let input through to the game");
        return 1;
    }
    if (box[0].open || box[1].open) {
        host_log("VS_NAMES FAIL: a box stayed open");
        return 1;
    }
    /* the keyboard: P2 opens after P1, so P2's box takes the text; ESC keeps P2 unchanged and P1's box takes it */
    taken &= press(0, 0, 1);
    taken &= press(1, 0, 1);
    vs_names_text("X");
    if (!vs_names_key(VS_NAMES_KEY_CANCEL) || !box[0].open || box[1].open) {
        host_log("VS_NAMES FAIL: ESC did not close the box opened last, unchanged");
        return 1;
    }
    box[0].text[0] = 0;
    vs_names_text("Jos\xC3\xA9 \xE8\xAA\x9E\x01!");    /* any language; a control character dropped */
    vs_names_key(VS_NAMES_KEY_DEL);                             /* the "!" */
    vs_names_key(VS_NAMES_KEY_DEL);                             /* the whole of the last character */
    vs_names_text("\xE8\xAA\x9E");
    if (!vs_names_key(VS_NAMES_KEY_OK) || box[0].open || vs_names_wants_text()) {
        host_log("VS_NAMES FAIL: ENTER did not keep the name and close the box");
        return 1;
    }
    vs_names_for_replay(0, id, sizeof id, name, sizeof name);
    if (strcmp(name, "Jos\xC3\xA9 \xE8\xAA\x9E") != 0 || strcmp(id, "L-Jos\xC3\xA9 \xE8\xAA\x9E") != 0) {
        host_log("VS_NAMES FAIL: the typed name is %s / %s", id, name);
        return 1;
    }
    /* a name longer than the ID: cut between characters, with the whole name's hash */
    {
        char id2[16];
        memcpy(kept[0], "\xE8\xAA\x9E\xE8\xAA\x9E\xE8\xAA\x9E\xE8\xAA\x9E\xE8\xAA\x9E", 16);
        vs_names_for_replay(0, id, sizeof id, name, sizeof name);
        kept[0][14] = 'x';
        vs_names_for_replay(0, id2, sizeof id2, name, sizeof name);
        if (strncmp(id, "L-\xE8\xAA\x9E\xE8\xAA\x9E~", 9) != 0 || strlen(id) != 13 || strcmp(id, id2) == 0) {
            host_log("VS_NAMES FAIL: a long name's ID is %s (and %s)", id, id2);
            return 1;
        }
        memcpy(kept[0], "BOB", 4);
    }
    vs_names_for_replay(0, id, sizeof id, name, sizeof name);
    if (strcmp(id, "L-BOB") != 0 || strcmp(name, "BOB") != 0) {
        host_log("VS_NAMES FAIL: P1 is %s / %s (want L-BOB / BOB)", id, name);
        return 1;
    }
    vs_names_for_replay(1, id, sizeof id, name, sizeof name);
    if (strcmp(id, "P-0A1B2C3D") != 0) {
        host_log("VS_NAMES FAIL: P2's ID is %s (want P-0A1B2C3D)", id);
        return 1;
    }
    host_log("VS_NAMES PASS (P1 L-BOB, P2 P-0A1B2C3D, input kept from the game while open, SELECT closes unchanged, "
             "the keyboard types UTF-8 in the box opened last, a long name's ID cut with a hash)");
    return 0;
}
