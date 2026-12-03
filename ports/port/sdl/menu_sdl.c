/*
 * menu_sdl.c  The controls screen (F1): each player's keys and buttons, and the renderer, over the paused game
 */

#include <stdio.h>
#include <string.h>

#include "sdl_front.h"

#include "naomi_host.h"
#include "rd.h"
#include "input_sdl.h"
#include "menu_sdl.h"
#include "training.h"
#include "training_displays.h"
#include "training_movelist.h"
#include "training_dummy.h"
#include "training_dummy_rec.h"
#include "utf8.h"
#include "unifont.h"

/* 5 by 7: rows from the top, bit 4 the left column */
static const struct {
    char c;
    unsigned char row[7];
} font[] = {
    { '0', { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E } }, { '1', { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E } },
    { '2', { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F } }, { '3', { 0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E } },
    { '4', { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 } }, { '5', { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E } },
    { '6', { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E } }, { '7', { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 } },
    { '8', { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E } }, { '9', { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C } },
    { 'A', { 0x0E, 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11 } }, { 'B', { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E } },
    { 'C', { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E } }, { 'D', { 0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C } },
    { 'E', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F } }, { 'F', { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 } },
    { 'G', { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F } }, { 'H', { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 } },
    { 'I', { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E } }, { 'J', { 0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C } },
    { 'K', { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 } }, { 'L', { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F } },
    { 'M', { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 } }, { 'N', { 0x11, 0x11, 0x19, 0x15, 0x13, 0x11, 0x11 } },
    { 'O', { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } }, { 'P', { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 } },
    { 'Q', { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D } }, { 'R', { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 } },
    { 'S', { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E } }, { 'T', { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 } },
    { 'U', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E } }, { 'V', { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 } },
    { 'W', { 0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A } }, { 'X', { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 } },
    { 'Y', { 0x11, 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04 } }, { 'Z', { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F } },
    { '-', { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 } }, { '+', { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 } },
    { ':', { 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x0C, 0x00 } }, { '.', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C } },
    { ',', { 0x00, 0x00, 0x00, 0x00, 0x0C, 0x04, 0x08 } }, { '/', { 0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x00 } },
    { '(', { 0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02 } }, { ')', { 0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08 } },
    { '<', { 0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02 } }, { '>', { 0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08 } },
    { '?', { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04 } }, { '!', { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 } },
    { '=', { 0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00 } }, { '_', { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F } },
    { '[', { 0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E } }, { ']', { 0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E } },
    { '\'', { 0x0C, 0x04, 0x08, 0x00, 0x00, 0x00, 0x00 } }, { ';', { 0x00, 0x0C, 0x0C, 0x00, 0x0C, 0x04, 0x08 } },
    { '*', { 0x00, 0x04, 0x15, 0x0E, 0x15, 0x04, 0x00 } }, { '#', { 0x0A, 0x0A, 0x1F, 0x0A, 0x1F, 0x0A, 0x0A } },
    { '\\', { 0x00, 0x10, 0x08, 0x04, 0x02, 0x01, 0x00 } }, { '"', { 0x0A, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x00 } },
    { '%', { 0x18, 0x19, 0x02, 0x04, 0x08, 0x13, 0x03 } }, { '@', { 0x0E, 0x11, 0x17, 0x15, 0x17, 0x10, 0x0E } },
    { '|', { 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 } }, { '&', { 0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D } },
    { '~', { 0x00, 0x00, 0x0C, 0x15, 0x06, 0x00, 0x00 } }, { '$', { 0x04, 0x0F, 0x14, 0x0E, 0x05, 0x1E, 0x04 } },
};

enum { SCALE = 2, CW = 6 * SCALE, CH = 14, LEFT = 32, TOP = 6 };

#define WHITE 0xFFFFFFFFu
#define YELLOW 0xFFFFE040u
#define GREY 0xFFA0A0A0u

static uint32_t* dst;
static int dst_w, dst_h;

static void plot(int x, int y, uint32_t color, int scale) {
    int sy, sx;
    for (sy = 0; sy < scale; sy++) {
        for (sx = 0; sx < scale; sx++) {
            int px = x + sx, py = y + sy;
            if (px >= 0 && px < dst_w && py >= 0 && py < dst_h) {
                dst[py * dst_w + px] = color;
            }
        }
    }
}

static void draw_char(int x, int y, char c, uint32_t color, int scale) {
    size_t i;
    int r, b;
    if (c >= 'a' && c <= 'z') {
        c -= 'a' - 'A';
    }
    for (i = 0; i < sizeof font / sizeof font[0] && font[i].c != c; i++) {
    }
    if (i == sizeof font / sizeof font[0]) {
        return;
    }
    for (r = 0; r < 7; r++) {
        for (b = 0; b < 5; b++) {
            if (font[i].row[r] & (0x10 >> b)) {
                plot(x + b * scale, y + r * scale, color, scale);
            }
        }
    }
}

/* the index of cp's Unifont glyph, or -1 */
static int glyph_of(uint32_t cp) {
    int lo = 0, hi = (int)unifont_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (unifont_cp[mid] == cp) {
            return mid;
        }
        if (unifont_cp[mid] < cp) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return -1;
}

/* a cased letter in upper case, as the 5 by 7 font has it */
static uint32_t upper_of(uint32_t cp) {
    int lo = 0, hi = (int)unifont_upper_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (unifont_upper[mid][0] == cp) {
            return unifont_upper[mid][1];
        }
        if (unifont_upper[mid][0] < cp) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return cp;
}

/* an accented letter's ASCII letter and marks (unifont_decomp's row), or NULL */
static const uint16_t* decomp_of(uint32_t cp) {
    int lo = 0, hi = (int)unifont_decomp_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (unifont_decomp[mid][0] == cp) {
            return unifont_decomp[mid];
        }
        if (unifont_decomp[mid][0] < cp) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return NULL;
}

/* Unifont glyph g, its top row at y: 16 rows, bit 7 of each row's byte the left pixel */
static void draw_glyph(int x, int y, int g, uint32_t color, int scale) {
    const uint8_t* bits = unifont_bits + (unifont_info[g] >> 4);
    int wide = (int)(unifont_info[g] & 1u), r, b;
    for (r = 0; r < 16; r++) {
        unsigned row = wide ? (unsigned)(bits[r * 2] << 8 | bits[r * 2 + 1]) : (unsigned)bits[r] << 8;
        for (b = 0; b < (wide ? 16 : 8); b++) {
            if (row & (0x8000u >> b)) {
                plot(x + b * scale, y + r * scale, color, scale);
            }
        }
    }
}

/* the first and last rows of Unifont glyph g with a pixel set (16 and -1 when it has none) */
static void glyph_rows(int g, int* top, int* bot) {
    const uint8_t* bits = unifont_bits + (unifont_info[g] >> 4);
    int wide = (int)(unifont_info[g] & 1u), r;
    *top = 16, *bot = -1;
    for (r = 0; r < 16; r++) {
        if (wide ? (bits[r * 2] | bits[r * 2 + 1]) != 0 : bits[r] != 0) {
            if (*top == 16) {
                *top = r;
            }
            *bot = r;
        }
    }
}

/* the first row of ASCII c's 5 by 7 glyph with a pixel set, in Unifont's rows (the 5 by 7 font starts at row 7) */
static int ascii_top(char c) {
    size_t i;
    int r;
    if (c >= 'a' && c <= 'z') {
        c -= 'a' - 'A';
    }
    for (i = 0; i < sizeof font / sizeof font[0] && font[i].c != c; i++) {
    }
    for (r = 0; i < sizeof font / sizeof font[0] && r < 7; r++) {
        if (font[i].row[r] != 0) {
            return 7 + r;
        }
    }
    return 7;
}

/* combining glyph g over the character that ends at x (its advance prev): Unifont's shift after its own glyphs,
   the 6 pixels of ASCII less one. A mark above (all in rows 0 to 7) is moved to end one row over *base_top, the top
   row of what is under it, which is lower on the 5 by 7 font than Unifont puts it; then *base_top is the mark's */
static void draw_mark(int x, int y, int g, int prev, int* base_top, uint32_t color, int scale) {
    int comb = (int)(unifont_info[g] >> 1 & 7u), top, bot, down = 0;
    int back = prev == 6 * scale ? 7 * scale : (comb - 1) * 4 * scale;
    glyph_rows(g, &top, &bot);
    if (bot >= 0 && bot < 8) {
        down = *base_top - 2 - bot;
        *base_top = top + down;
    }
    draw_glyph(x - back, y + (down - 7) * scale, g, color, scale);
}

/* s's first n bytes from x, y: ASCII in the 5 by 7 font (6 pixels a character, times scale), any other character
   in Unifont (8 or 16), on the same base line: Unifont's is under its row 13, the 5 by 7 font's under its row 6, so
   a Unifont glyph reaches 7 rows (times scale) above y. An accented Latin letter is its ASCII letter with Unifont's
   marks over or under it, and a combining character goes over the one before it (draw_mark); a byte that is not
   UTF-8, or a character Unifont lacks, is U+FFFD. With draw 0 it only measures. It stops before a character that
   would end past right (right < 0: never), and gives the pen's end; *used: the bytes it took */
static int text_run(int x, int y, const char* s, size_t n, uint32_t color, int scale, int draw, int right,
                    size_t* used) {
    size_t i = 0;
    int prev = 0;           /* the advance of the character before, for a combining one */
    int base_top = 7;       /* the top row (in Unifont's rows) of what is drawn there, for a mark above */
    while (i < n && s[i] != 0) {
        int len, g = -1, adv, comb = 0;
        uint32_t cp = utf8_decode(s + i, n - i, &len);
        const uint16_t* dec = cp < 0x80 ? NULL : decomp_of(upper_of(cp));
        if (cp < 0x80 || dec != NULL) {
            adv = 6 * scale;
        } else {
            g = glyph_of(upper_of(cp));
            if (g < 0) {
                g = glyph_of(UTF8_BAD);
            }
            comb = (int)(unifont_info[g] >> 1 & 7u);
            adv = comb != 0 ? 0 : ((unifont_info[g] & 1u) ? 16 : 8) * scale;
        }
        if (right >= 0 && x + adv > right) {
            break;
        }
        if (draw) {
            if (cp < 0x80 || dec != NULL) {
                char c = dec != NULL ? (char)dec[1] : (char)cp;
                int k;
                draw_char(x, y, c, color, scale);
                base_top = ascii_top(c);
                for (k = 2; dec != NULL && k < 4 && dec[k] != 0; k++) {
                    draw_mark(x + adv, y, glyph_of(dec[k]), adv, &base_top, color, scale);
                }
            } else if (comb != 0) {
                draw_mark(x, y, g, prev, &base_top, color, scale);
            } else {
                int bot;
                draw_glyph(x, y - 7 * scale, g, color, scale);
                glyph_rows(g, &base_top, &bot);
                if (bot < 0) {
                    base_top = 7;   /* a blank (a no-break space): a mark goes where it would over a space */
                }
            }
        }
        if (adv != 0) {
            prev = adv;
        }
        x += adv;
        i += (size_t)len;
    }
    if (used != NULL) {
        *used = i;
    }
    return x;
}

static void draw_text(int col, int line, const char* s, uint32_t color) {
    text_run(LEFT + col * CW, TOP + line * CH, s, strlen(s), color, SCALE, 1, dst_w - LEFT / 2, NULL);
}

void menu_text(uint32_t* buf, int w, int h, int x, int y, const char* s, uint32_t color, int scale) {
    dst = buf, dst_w = w, dst_h = h;
    text_run(x, y, s, strlen(s), color, scale, 1, -1, NULL);
}

int menu_text_width(const char* s, int scale) {
    return text_run(0, 0, s, strlen(s), 0, scale, 0, -1, NULL);
}

size_t menu_text_fit(const char* s, int max_w, int scale) {
    size_t used;
    text_run(0, 0, s, strlen(s), 0, scale, 0, max_w < 0 ? 0 : max_w, &used);
    return used;
}

/* --text-check: UTF-8 reading and cutting, the glyphs found and drawn, widths */
int menu_text_run_check_cli(void) {
    static const struct {
        uint32_t cp;
        uint8_t first[4];   /* its first rows, from unifont-18.0.01.hex */
        int wide;
    } glyphs[] = {
        { 0x00C9, { 0x0C, 0x30, 0x00, 0x00 }, 0 }, { 0x0416, { 0x00, 0x00, 0x00, 0x00 }, 0 },
        { 0x3042, { 0x00, 0x00, 0x04, 0x00 }, 1 }, { 0x8A9E, { 0x20, 0x00, 0x13, 0xFC }, 1 },
        { 0xAC00, { 0x00, 0x00, 0x00, 0x00 }, 1 },
    };
    static const struct {
        const char* s;
        int w;
    } widths[] = {
        { "AB", 12 }, { "\xC3\x89", 6 }, { "\xE8\xAA\x9E", 16 }, { "e\xCC\x81", 6 }, { "\xFF", 8 },
        { "\xF0\x9F\x98\x80", 8 }, { "A\xC3\xA9\xE8\xAA\x9E", 28 }, { "\xC5\x81", 8 },
    };
    static uint32_t px[32 * 32], px2[32 * 32];
    size_t i;
    int found = 0;

    if (utf8_run_check() != 0) {
        return 1;
    }
    for (i = 0; i < sizeof glyphs / sizeof glyphs[0]; i++) {
        int g = glyph_of(glyphs[i].cp);
        if (g < 0 || (int)(unifont_info[g] & 1u) != glyphs[i].wide ||
            memcmp(unifont_bits + (unifont_info[g] >> 4), glyphs[i].first, 4) != 0) {
            host_log("TEXT_CHECK FAIL: the glyph of U+%04X", (unsigned)glyphs[i].cp);
            return 1;
        }
    }
    for (i = 0; i < sizeof widths / sizeof widths[0]; i++) {
        if (menu_text_width(widths[i].s, 1) != widths[i].w || menu_text_width(widths[i].s, 2) != widths[i].w * 2) {
            host_log("TEXT_CHECK FAIL: width %d of vector %u, not %d", menu_text_width(widths[i].s, 1), (unsigned)i,
                     widths[i].w);
            return 1;
        }
    }
    if (upper_of(0xE9) != 0xC9 || upper_of(0x0436) != 0x0416 || upper_of(0x3042) != 0x3042 ||
        menu_text_fit("AB\xE8\xAA\x9E" "C", 30, 1) != 5 || menu_text_fit("AB\xE8\xAA\x9E" "C", 27, 1) != 2 ||
        menu_text_fit("e\xCC\x81" "x", 6, 1) != 3) {
        return host_log("TEXT_CHECK FAIL: upper case or fitting"), 1;
    }
    /* drawn: the top row of U+8A9E (its pixel 2) 7 rows above y; the A of the 5 by 7 font from y */
    memset(px, 0, sizeof px);
    menu_text(px, 32, 32, 2, 10, "\xE8\xAA\x9E" "A", 0xFFFFFFFFu, 1);
    found = px[3 * 32 + 2 + 2] != 0 && px[3 * 32 + 2 + 1] == 0 && px[3 * 32 + 2 + 3] == 0 &&
            px[10 * 32 + 18 + 1] != 0 && px[9 * 32 + 18 + 1] == 0;
    if (!found) {
        host_log("TEXT_CHECK FAIL: the glyphs are not where the base line puts them");
        return 1;
    }
    /* a combining accent over an ASCII letter: its last row one row over the letter's top (y), not 7 rows up; and
       E acute drawn just the same, as the E of the 5 by 7 font */
    memset(px, 0, sizeof px);
    menu_text(px, 32, 32, 2, 10, "\xC3\x89", 0xFFFFFFFFu, 1);
    memcpy(px2, px, sizeof px);
    memset(px, 0, sizeof px);
    menu_text(px, 32, 32, 2, 10, "e\xCC\x81", 0xFFFFFFFFu, 1);
    for (i = 0, found = memcmp(px, px2, sizeof px) == 0 && px[10 * 32 + 2] != 0; found && i < 32; i++) {
        if (px[9 * 32 + i] != 0 || px[3 * 32 + i] != 0) {
            found = 0;
        }
    }
    for (i = 0, found = found ? 2 : 0; found == 2 && i < 32; i++) {
        if (px[8 * 32 + i] != 0) {
            found = 1;
        }
    }
    if (found != 1) {
        host_log("TEXT_CHECK FAIL: a combining accent is not just over the letter before it");
        return 1;
    }
    /* over a no-break space (a blank Unifont glyph) the accent goes where it would over a space, not under the line */
    memset(px, 0, sizeof px);
    menu_text(px, 32, 32, 2, 10, "\xC2\xA0\xCC\x81", 0xFFFFFFFFu, 1);
    for (i = 0, found = 0; i < 32 * 32; i++) {
        if (px[i] != 0) {
            found = i / 32 == 8 ? (found | 1) : i / 32 > 8 ? 2 : found;
        }
    }
    if (found != 1) {
        host_log("TEXT_CHECK FAIL: a combining accent over a no-break space");
        return 1;
    }
    host_log("TEXT_CHECK PASS (UTF-8 read strictly and cut between characters; %u Unifont glyphs, upper case, "
             "widths, fitting, drawn on the base line)", (unsigned)unifont_count);
    return 0;
}

static const char* const labels[ACTIONS] = {
    "UP", "DOWN", "LEFT", "RIGHT", "LIGHT PUNCH", "HEAVY PUNCH", "ASSIST 1",
    "LIGHT KICK", "HEAVY KICK", "ASSIST 2", "START", "COIN",
    "DASH", "SUPER JUMP",
};

enum {
    ROW_EXTRAS = ACTIONS,
    ROW_DISPLAYS,
    ROW_DUMMY,
    ROW_RENDERER,
    ROW_PICTURE,
    ROW_SPRITES,
    ROW_HUD,
    ROW_ASPECT,
    ROW_TEX_FILTER,
    ROW_FILTER_TARGET,
    ROW_FILTER_SCALE,
    ROW_ANISO,
    ROW_DEFAULTS,
    ROW_DONE,
    ROWS
};

enum {
    DUMMY_SUB_SCRIPTED = 0,
    DUMMY_SUB_RECORDINGS,
    DUMMY_SUB_CHARS,
    DUMMY_SUBPAGES
};

enum {
    DUMMY_A_SUBPAGE = 0,
    DUMMY_A_OPT0 = 1,
    DUMMY_A_DEFAULTS = DUMMY_A_OPT0 + TDUMMY_OPT_COUNT,
    DUMMY_A_BACK,
    DUMMY_A_ROWS
};

enum {
    DUMMY_B_SUBPAGE = 0,
    DUMMY_B_SLOT,
    DUMMY_B_REC,
    DUMMY_B_PLAY,
    DUMMY_B_CLEAR,
    DUMMY_B_MODE,
    DUMMY_B_TIMING,
    DUMMY_B_TRIGGER,
    DUMMY_B_WEIGHT,
    DUMMY_B_EXPORT,
    DUMMY_B_IMPORT,
    DUMMY_B_BACK,
    DUMMY_B_ROWS
};

enum {
    DUMMY_C_SUBPAGE = 0,
    DUMMY_C_SIDE,
    DUMMY_C_CS0,
    DUMMY_C_BACK = DUMMY_C_CS0 + 11,
    DUMMY_C_ROWS
};

enum {
    DISP_ROW_BOXES = 0,
    DISP_ROW_METER,
    DISP_ROW_INPUTS,
    DISP_ROW_READOUTS,
    DISP_ROW_MOVELIST,
    DISP_ROW_DEFAULTS,
    DISP_ROW_BACK,
    DISP_ROWS
};

enum {
    EXTRA_ROW_DEFAULTS = INPUT_EXTRAS,
    EXTRA_ROW_BACK,
    EXTRA_ROWS
};

static int row_line(int a) {
    return 2 + a;
}

static const char* const pictures[] = { "exact", "fast", "fast+half" };
enum { PICTURES = sizeof pictures / sizeof pictures[0] };

static const char* picture(void) {
    return config_get("render") != NULL ? config_get("render") : "exact";
}

/* the GPU's: its resolution and aa */
static const struct {
    const char *name, *resolution, *aa;
} gpu_pictures[] = {
    { "auto", "auto", "1" }, { "auto, aa 2x", "auto", "2" }, { "auto, aa 3x", "auto", "3" }, { "auto, aa 4x", "auto", "4" },
    { "1080p (2.25x)", "2.25", "1" }, { "1440p (3x)", "3", "1" }, { "4k (4.5x)", "4.5", "1" },
    { "2688 by 2016", "4.2", "1" }, { "the arcade's 640 by 480", "1", "1" },
};
enum { GPU_PICTURES = sizeof gpu_pictures / sizeof gpu_pictures[0] };

static int gpu_picture(void) {
    const char* r = config_get("resolution") != NULL ? config_get("resolution") : "auto";
    const char* a = config_get("aa") != NULL ? config_get("aa") : "1";
    int i;
    for (i = 0; i < GPU_PICTURES; i++) {
        if (strcmp(r, gpu_pictures[i].resolution) == 0 && strcmp(a, gpu_pictures[i].aa) == 0) {
            return i;
        }
    }
    return -1;
}

/* texel's choices take its grid too */
static const char* const sprite_modes[] = { "sharp", "texel", "texel, own grids", "smooth", "pixel", "arcade" };
enum { SPRITE_MODES = sizeof sprite_modes / sizeof sprite_modes[0], OBJECT_GRID = 2 };

static int sprites(void) {
    const char* s = config_get("sprites") != NULL ? config_get("sprites") : "sharp";
    const char* g = config_get("texel_grid");
    int i;
    for (i = 0; i < SPRITE_MODES; i++) {
        if (strcmp(s, sprite_modes[i]) == 0) {
            return i == 1 && g != NULL && strcmp(g, "object") == 0 ? OBJECT_GRID : i;
        }
    }
    return 0;
}

static void change_sprites(int way) {
    int now = (sprites() + way + SPRITE_MODES) % SPRITE_MODES;
    config_set("sprites", now == OBJECT_GRID ? "texel" : sprite_modes[now]);
    config_set("texel_grid", now == OBJECT_GRID ? "object" : "shared");
#ifdef MVC2_SDL3
    view_settings();
#endif
}

static const char* const hud_modes[] = { "arcade", "smooth", "sharp" };
enum { HUD_MODES = sizeof hud_modes / sizeof hud_modes[0] };

static const char* hud(void) {
    return config_get("hud") != NULL ? config_get("hud") : "arcade";
}

static void change_hud(int way) {
    int i, now = 0;
    for (i = 0; i < HUD_MODES; i++) {
        if (strcmp(hud(), hud_modes[i]) == 0) {
            now = i;
        }
    }
    config_set("hud", hud_modes[(now + way + HUD_MODES) % HUD_MODES]);
#ifdef MVC2_SDL3
    view_settings();
#endif
}

static void change_picture(int way) {
    int i, now = -1;
#ifdef MVC2_SDL3
    if (renderer_gpu()) {
        now = gpu_picture();
        now = now < 0 ? 0 : (now + way + GPU_PICTURES) % GPU_PICTURES;
        config_set("resolution", gpu_pictures[now].resolution);
        config_set("aa", gpu_pictures[now].aa);
        view_settings();
        return;
    }
#endif
    for (i = 0; i < PICTURES; i++) {
        if (strcmp(picture(), pictures[i]) == 0) {
            now = i;
        }
    }
    now = now < 0 ? 0 : (now + way + PICTURES) % PICTURES;
    config_set("render", pictures[now]);
    rd_quality(pictures[now]);
}

static const char* renderer_note;

static void change_renderer(void) {
#ifdef MVC2_SDL3
    int want = !renderer_gpu();
    int now = renderer_set_gpu(want);
    config_set("renderer", now ? "gpu" : "soft");
    renderer_note = now == want ? NULL : "THE GPU COULD NOT START";
#else
    renderer_note = "THE SDL3 BUILD'S";
#endif
}

static const char* const aspect_modes[] = { "4:3", "16:9" };
enum { ASPECT_MODES = sizeof aspect_modes / sizeof aspect_modes[0] };

static const char* const tex_filter_modes[] = { "off", "bilinear", "cubic", "xbr", "nnedi3", "artcnn" };
enum { TEX_FILTER_MODES = sizeof tex_filter_modes / sizeof tex_filter_modes[0] };

static const char* const ftarget_modes[] = { "all", "sprites", "3d" };
enum { FTARGET_MODES = sizeof ftarget_modes / sizeof ftarget_modes[0] };

static const char* const fscale_modes[] = { "2", "4" };
enum { FSCALE_MODES = sizeof fscale_modes / sizeof fscale_modes[0] };

static const char* const aniso_modes[] = { "on", "off" };
enum { ANISO_MODES = sizeof aniso_modes / sizeof aniso_modes[0] };

static int find_mode(const char* key, const char* def, const char* const* list, int n) {
    const char* v = config_get(key);
    int i;
    if (v == NULL) {
        v = def;
    }
    for (i = 0; i < n; i++) {
        if (strcmp(v, list[i]) == 0) {
            return i;
        }
    }
    return 0;
}

static void cycle_mode(const char* key, const char* def, const char* const* list, int n, int way) {
    int now = (find_mode(key, def, list, n) + way + n) % n;
    config_set(key, list[now]);
#ifdef MVC2_SDL3
    view_settings();
#endif
}

static const char* setting(int a, char* buf, size_t size) {
    size_t i;
    if (a == ROW_RENDERER) {
        snprintf(buf, size, "%s%s%s", renderer_gpu() ? "GPU" : "SOFT", renderer_note != NULL ? "  " : "",
                 renderer_note != NULL ? renderer_note : "");
    } else if (a == ROW_SPRITES) {
        snprintf(buf, size, "%s%s", sprite_modes[sprites()], renderer_gpu() ? "" : "  (GPU ONLY)");
    } else if (a == ROW_HUD) {
        snprintf(buf, size, "%s%s", hud(), renderer_gpu() ? "" : "  (GPU ONLY)");
    } else if (a == ROW_ASPECT) {
        snprintf(buf, size, "%s%s", aspect_modes[find_mode("aspect", "4:3", aspect_modes, ASPECT_MODES)],
                 renderer_gpu() ? "" : "  (GPU ONLY)");
    } else if (a == ROW_TEX_FILTER) {
        snprintf(buf, size, "%s%s", tex_filter_modes[find_mode("tex_filter", "off", tex_filter_modes, TEX_FILTER_MODES)],
                 renderer_gpu() ? "" : "  (GPU ONLY)");
    } else if (a == ROW_FILTER_TARGET) {
        snprintf(buf, size, "%s%s", ftarget_modes[find_mode("filter_target", "all", ftarget_modes, FTARGET_MODES)],
                 renderer_gpu() ? "" : "  (GPU ONLY)");
    } else if (a == ROW_FILTER_SCALE) {
        snprintf(buf, size, "%sx%s", fscale_modes[find_mode("filter_scale", "2", fscale_modes, FSCALE_MODES)],
                 renderer_gpu() ? "" : "  (GPU ONLY)");
    } else if (a == ROW_ANISO) {
        snprintf(buf, size, "%s%s", aniso_modes[find_mode("aniso", "on", aniso_modes, ANISO_MODES)],
                 renderer_gpu() ? "" : "  (GPU ONLY)");
    } else if (renderer_gpu()) {
        int i = gpu_picture();
        snprintf(buf, size, "%s", i >= 0 ? gpu_pictures[i].name : "as mvc2.cfg sets it");
    } else {
        snprintf(buf, size, "%s", picture());
    }
    for (i = 0; buf[i] != 0; i++) {
        buf[i] = buf[i] >= 'a' && buf[i] <= 'z' ? buf[i] - 'a' + 'A' : buf[i];
    }
    return buf;
}

static int open_, page, player, row, waiting;
static int dummy_subpage, dummy_char_side;
static char dummy_msg[64];
static int nav_axis[2];     /* so a push moves once */

static const char* const dummy_sub_labels[DUMMY_SUBPAGES] = {
    "SCRIPTED (1/3)", "RECORDINGS (2/3)", "CHARACTERS (3/3)"
};

static const char* const dummy_cs_labels[DUMMY_C_BACK - DUMMY_C_CS0] = {
    "RUBY BUFF",
    "SENTINEL UNFLY",
    "ROGUE BUFF",
    "STRIDER OUROBOROS",
    "WOLVERINE CHARGE",
    "JUGGERNAUT POWERUP",
    "S.SAMURAI INSTALL",
    "ZANGIEF MECH",
    "COLOSSUS ARMOR",
    "SPIRAL INSTALL",
    "MORRIGAN MIRROR"
};

static const int rogue_presets[8] = { 0, 1, 2, 3, 4, 7, 8, 9 };

static const char* char_state_value_label(int kind, int a) {
    static char buf[24];
    switch (kind) {
    case MVC2_CS_RUBY_BUFF:
        switch (a) {
        case 0: return "OFF";
        case 1: return "ATK UP";
        case 2: return "DEF UP";
        case 3: return "SPD UP";
        case 4: return "ARMOR";
        default: break;
        }
        break;
    case MVC2_CS_ROGUE_BUFF:
        switch (a) {
        case 0: return "OFF";
        case 1: return "ATK";
        case 2: return "DEF";
        case 3: return "SPD";
        case 4: return "ARMOR";
        case 5: return "HEAL";
        case 6: return "METER";
        case 7: return "H.ARMOR";
        case 8: return "S.ARMOR";
        case 9: return "ALL UP";
        default: break;
        }
        break;
    case MVC2_CS_SILVER_SAMURAI_INSTALL:
        switch (a) {
        case 0: return "OFF";
        case 1: return "FIRE";
        case 2: return "ICE";
        case 3: return "THUNDER";
        default: break;
        }
        break;
    case MVC2_CS_SPIRAL_INSTALL:
        switch (a) {
        case 0: return "OFF";
        case 1: return "POWER";
        case 2: return "SPEED";
        case 3: return "MAXSPEED";
        default: break;
        }
        break;
    default:
        return a ? "ON" : "OFF";
    }
    snprintf(buf, sizeof buf, "MODE %d", a);
    return buf;
}

/* the game's training menu's page of these options (menu_game_*): its tabs, F1's page 2 and page 3's three
   subpages, chosen on its row 0 */
enum { GAME_TAB_DISPLAYS = 0, GAME_TAB_DUMMY0, GAME_TABS = GAME_TAB_DUMMY0 + DUMMY_SUBPAGES };

static const char* const game_tab_labels[GAME_TABS] = {
    "TRAINING DISPLAYS", "DUMMY: SCRIPTED", "DUMMY: RECORDINGS", "DUMMY: CHARACTERS"
};

static void draw_game_tab_row(int tab, int on) {
    char line[64];
    snprintf(line, sizeof line, "< %s >", game_tab_labels[tab]);
    draw_text(0, row_line(0), "PAGE", on ? YELLOW : WHITE);
    draw_text(20, row_line(0), line, on ? YELLOW : WHITE);
}

/* page 3's subpage, with that row chosen; game: drawn for the game's training menu (its row 0 is the tab row
   and its keys are the pad's) */
static void draw_dummy_rows(int dummy_subpage, int row, int game) {
    char line[128];
    int i, rows;

    draw_text(0, 0, game ? "TRAINING OPTIONS" : "TRAINING DUMMY", WHITE);
    draw_text(20, 0, game ? "(ALSO IN F1)" : "L1/R1 OR SUBPAGE TO SWITCH", GREY);

    if (dummy_msg[0] != 0) {
        draw_text(0, 1, dummy_msg, YELLOW);
    } else if (dummy_subpage == DUMMY_SUB_SCRIPTED) {
        draw_text(0, 1, "SCRIPTED P2 CONTROLLER (TRAINING FIGHT)", GREY);
    } else if (dummy_subpage == DUMMY_SUB_RECORDINGS) {
        draw_text(0, 1, "CTRL+R REC  CTRL+P PLAY  CTRL+[/] SLOT", GREY);
    } else {
        draw_text(0, 1, "LIVE FIGHT: POINT CHARACTER STATES", GREY);
    }

    if (game) {
        draw_game_tab_row(GAME_TAB_DUMMY0 + dummy_subpage, row == 0);
    } else {
        snprintf(line, sizeof line, "< %s >", dummy_sub_labels[dummy_subpage]);
        draw_text(0, row_line(0), "SUBPAGE", row == 0 ? YELLOW : WHITE);
        draw_text(20, row_line(0), line, row == 0 ? YELLOW : WHITE);
    }

    if (dummy_subpage == DUMMY_SUB_SCRIPTED) {
        for (i = 0; i < TDUMMY_OPT_COUNT; i++) {
            int r = DUMMY_A_OPT0 + i;
            uint32_t col = row == r ? YELLOW : WHITE;
            draw_text(0, row_line(r), training_dummy_opt_name((TDummyOpt)i), col);
            snprintf(line, sizeof line, "< %s >",
                     training_dummy_opt_value_label((TDummyOpt)i, training_dummy_get_opt((TDummyOpt)i)));
            draw_text(20, row_line(r), line, col);
        }
        draw_text(0, row_line(DUMMY_A_DEFAULTS), "SET TO DEFAULT", row == DUMMY_A_DEFAULTS ? YELLOW : WHITE);
        draw_text(0, row_line(DUMMY_A_BACK), "BACK", row == DUMMY_A_BACK ? YELLOW : WHITE);
        rows = DUMMY_A_ROWS;
    } else if (dummy_subpage == DUMMY_SUB_RECORDINGS) {
        int slot = tdrec_cfg.active_slot;
        int frames = training_dummy_rec_slot_frames(slot);
        TDRecState st = training_dummy_rec_state();
        int pslot = training_dummy_rec_playing_slot();
        int pend = training_dummy_rec_trigger_pending();
        char stbuf[48];

        if (st == TDREC_RECORDING && pslot == slot) {
            snprintf(stbuf, sizeof stbuf, "%dF [REC]", frames);
        } else if (st == TDREC_PLAYING && pslot == slot) {
            snprintf(stbuf, sizeof stbuf, "%d/%d [PLAY]", training_dummy_rec_cursor(), training_dummy_rec_play_len());
        } else if (pend) {
            snprintf(stbuf, sizeof stbuf, "%dF [TRIG]", frames);
        } else if (frames > 0) {
            snprintf(stbuf, sizeof stbuf, "%d FRAMES", frames);
        } else {
            snprintf(stbuf, sizeof stbuf, "EMPTY");
        }

        draw_text(0, row_line(DUMMY_B_SLOT), "ACTIVE SLOT", row == DUMMY_B_SLOT ? YELLOW : WHITE);
        snprintf(line, sizeof line, "< %s >", training_dummy_rec_slot_label(slot));
        draw_text(20, row_line(DUMMY_B_SLOT), line, row == DUMMY_B_SLOT ? YELLOW : WHITE);
        draw_text(32, row_line(DUMMY_B_SLOT), stbuf, st != TDREC_IDLE || pend ? YELLOW : GREY);

        draw_text(0, row_line(DUMMY_B_REC), st == TDREC_RECORDING ? "STOP REC" : "RECORD",
                  row == DUMMY_B_REC ? YELLOW : WHITE);
        draw_text(20, row_line(DUMMY_B_REC), st == TDREC_RECORDING ? "[REC ACTIVE]" : "[CTRL+R]",
                  st == TDREC_RECORDING ? YELLOW : GREY);

        draw_text(0, row_line(DUMMY_B_PLAY), st == TDREC_PLAYING ? "STOP PLAY" : "PLAY",
                  row == DUMMY_B_PLAY ? YELLOW : WHITE);
        draw_text(20, row_line(DUMMY_B_PLAY), st == TDREC_PLAYING ? "[PLAY ACTIVE]" : "[CTRL+P]",
                  st == TDREC_PLAYING ? YELLOW : GREY);

        draw_text(0, row_line(DUMMY_B_CLEAR), "CLEAR SLOT", row == DUMMY_B_CLEAR ? YELLOW : WHITE);

        draw_text(0, row_line(DUMMY_B_MODE), "PLAY MODE", row == DUMMY_B_MODE ? YELLOW : WHITE);
        snprintf(line, sizeof line, "< %s >",
                 training_dummy_rec_opt_value_label(TDREC_OPT_MODE, training_dummy_rec_get_opt(TDREC_OPT_MODE)));
        draw_text(20, row_line(DUMMY_B_MODE), line, row == DUMMY_B_MODE ? YELLOW : WHITE);

        draw_text(0, row_line(DUMMY_B_TIMING), "TIMING", row == DUMMY_B_TIMING ? YELLOW : WHITE);
        snprintf(line, sizeof line, "< %s >",
                 training_dummy_rec_opt_value_label(TDREC_OPT_TIMING, training_dummy_rec_get_opt(TDREC_OPT_TIMING)));
        draw_text(20, row_line(DUMMY_B_TIMING), line, row == DUMMY_B_TIMING ? YELLOW : WHITE);

        draw_text(0, row_line(DUMMY_B_TRIGGER), "TRIGGER", row == DUMMY_B_TRIGGER ? YELLOW : WHITE);
        snprintf(line, sizeof line, "< %s >",
                 training_dummy_rec_opt_value_label(TDREC_OPT_TRIGGER, training_dummy_rec_get_opt(TDREC_OPT_TRIGGER)));
        draw_text(20, row_line(DUMMY_B_TRIGGER), line, row == DUMMY_B_TRIGGER ? YELLOW : WHITE);

        draw_text(0, row_line(DUMMY_B_WEIGHT), "SLOT WEIGHT", row == DUMMY_B_WEIGHT ? YELLOW : WHITE);
        snprintf(line, sizeof line, "< %d >", training_dummy_rec_get_weight(slot));
        draw_text(20, row_line(DUMMY_B_WEIGHT), line, row == DUMMY_B_WEIGHT ? YELLOW : WHITE);

        draw_text(0, row_line(DUMMY_B_EXPORT), "EXPORT (.MVC2D)", row == DUMMY_B_EXPORT ? YELLOW : WHITE);
        snprintf(line, sizeof line, "RECORDINGS/SLOT_%d.MVC2D", slot + 1);
        draw_text(20, row_line(DUMMY_B_EXPORT), line, GREY);

        draw_text(0, row_line(DUMMY_B_IMPORT), "IMPORT (.MVC2D)", row == DUMMY_B_IMPORT ? YELLOW : WHITE);
        draw_text(20, row_line(DUMMY_B_IMPORT), line, GREY);

        draw_text(0, row_line(DUMMY_B_BACK), "BACK", row == DUMMY_B_BACK ? YELLOW : WHITE);
        rows = DUMMY_B_ROWS;
    } else {
        draw_text(0, row_line(DUMMY_C_SIDE), "TARGET SIDE", row == DUMMY_C_SIDE ? YELLOW : WHITE);
        draw_text(23, row_line(DUMMY_C_SIDE), dummy_char_side == 0 ? "< P1 >" : "< P2 >",
                  row == DUMMY_C_SIDE ? YELLOW : WHITE);
        for (i = 0; i < DUMMY_C_BACK - DUMMY_C_CS0; i++) {
            int kind = i + 1;
            int r = DUMMY_C_CS0 + i;
            int a = 0, b = 0;
            int avail = training_dummy_query_char_state(dummy_char_side, kind, &a, &b);
            uint32_t col = row == r ? YELLOW : WHITE;
            draw_text(0, row_line(r), dummy_cs_labels[i], col);
            if (!avail) {
                draw_text(23, row_line(r), "[N/A]", row == r ? YELLOW : GREY);
            } else {
                snprintf(line, sizeof line, "< %s >", char_state_value_label(kind, a));
                draw_text(23, row_line(r), line, col);
            }
        }
        draw_text(0, row_line(DUMMY_C_BACK), "BACK", row == DUMMY_C_BACK ? YELLOW : WHITE);
        rows = DUMMY_C_ROWS;
    }

    if (game) {
        draw_text(0, row_line(rows) + 1, "UP/DOWN CHOOSE   LEFT/RIGHT CHANGE", GREY);
        draw_text(0, row_line(rows) + 2, "LK SELECT   HK BACK", GREY);
        return;
    }
    draw_text(0, row_line(rows) + 1, "UP/DOWN CHOOSE   LEFT/RIGHT/ENTER CHANGE", GREY);
    draw_text(0, row_line(rows) + 2, "DEL/X RESET   L1/R1 SUBPAGE   ESC/B BACK", GREY);
}

static void draw_dummy_page(void) {
    draw_dummy_rows(dummy_subpage, row, 0);
}

/* page 2 with row sel chosen (-1: the game's tab row); game: drawn for the game's training menu, a line lower */
static void draw_displays_rows(int sel, int game) {
    static const char* const hints[TD_COUNT] = {
        "F12 / CTRL+1", "CTRL+2", "CTRL+3", "CTRL+4"
    };
    int a, off = game ? 1 : 0;
    draw_text(0, 0, game ? "TRAINING OPTIONS" : "TRAINING DISPLAYS", WHITE);
    if (game) {
        draw_text(20, 0, "(ALSO IN F1)", GREY);
        draw_game_tab_row(GAME_TAB_DISPLAYS, sel < 0);
    }
    draw_text(0, 1, "WORK IN TRAINING MODE AND REPLAYS", GREY);
    for (a = 0; a < TD_COUNT; a++) {
        uint32_t color = a == sel ? YELLOW : WHITE;
        int on = training_displays_get((TD_FLAG)a);
        draw_text(0, row_line(a + off), training_displays_label((TD_FLAG)a), color);
        draw_text(20, row_line(a + off), on ? "< ON  >" : "< OFF >", color);
        draw_text(30, row_line(a + off), hints[a], GREY);
    }
    {
        uint32_t color = sel == DISP_ROW_MOVELIST ? YELLOW : WHITE;
        draw_text(0, row_line(DISP_ROW_MOVELIST + off), "MOVELIST", color);
        draw_text(20, row_line(DISP_ROW_MOVELIST + off), training_movelist_is_open() ? "< ON  >" : "< OFF >", color);
        draw_text(30, row_line(DISP_ROW_MOVELIST + off), "CTRL+5 / CTRL+M", GREY);
    }
    draw_text(0, row_line(DISP_ROW_DEFAULTS + off), "SET TO DEFAULT", sel == DISP_ROW_DEFAULTS ? YELLOW : WHITE);
    draw_text(0, row_line(DISP_ROW_BACK + off), "BACK", sel == DISP_ROW_BACK ? YELLOW : WHITE);
    if (game) {
        draw_text(0, row_line(DISP_ROWS + off) + 1, "UP/DOWN CHOOSE   LEFT/RIGHT CHANGE", GREY);
        draw_text(0, row_line(DISP_ROWS + off) + 2, "LK SELECT   HK BACK", GREY);
        return;
    }
    draw_text(0, row_line(DISP_ROWS) + 1, "UP/DOWN CHOOSE   LEFT/RIGHT/ENTER TOGGLE", GREY);
    draw_text(0, row_line(DISP_ROWS) + 2, "DEL/X OFF   ESC/B BACK", GREY);
}

int menu_active(void) {
    return open_;
}

/* a controller's buttons by their usual letters */
static const char* shown(const BINDING* b, char* buf, size_t size) {
    static const char* const buttons[SDL_GAMEPAD_BUTTON_COUNT] = {
        "A", "B", "X", "Y", "BACK", "GUIDE", "START", "L STICK", "R STICK", "LB", "RB",
        "D-UP", "D-DOWN", "D-LEFT", "D-RIGHT",
    };
    static const char* const axes[SDL_GAMEPAD_AXIS_COUNT][2] = {
        { "STICK LEFT", "STICK RIGHT" }, { "STICK UP", "STICK DOWN" },
        { "R STICK LEFT", "R STICK RIGHT" }, { "R STICK UP", "R STICK DOWN" }, { "LT", "LT" }, { "RT", "RT" },
    };
    if (b->type == BIND_KEY) {
        snprintf(buf, size, "%s", SDL_GetScancodeName(b->code));
    } else if (b->type == BIND_BUTTON && b->code < SDL_GAMEPAD_BUTTON_COUNT && buttons[b->code] != NULL) {
        snprintf(buf, size, "PAD %s", buttons[b->code]);
    } else if (b->type == BIND_AXIS && b->code < SDL_GAMEPAD_AXIS_COUNT) {
        snprintf(buf, size, "PAD %s", axes[b->code][b->dir > 0]);
    } else {
        binding_name(b, buf, size);
    }
    return buf;
}

static void draw_bindings_line(int col, int line_num, const BINDING row_bindings[MAX_BINDINGS], uint32_t color) {
    char line[200], one[60];
    int i, n = 0;
    line[0] = 0;
    for (i = 0; i < MAX_BINDINGS && row_bindings[i].type != BIND_NONE; i++) {
        n += snprintf(line + n, sizeof line - n, "%s%s", i > 0 ? ", " : "",
                      shown(&row_bindings[i], one, sizeof one));
    }
    draw_text(col, line_num, n > 0 ? line : "-", color);
}

void menu_draw(uint32_t* frame, int w, int h) {
    char line[200], one[60];
    SDL_Gamepad* pad = input_pad(player);
    int i, a;
    dst = frame, dst_w = w, dst_h = h;
    for (i = 0; i < w * h; i++) {
        frame[i] = 0xFF000000u | ((frame[i] >> 2) & 0x3F3F3Fu);
    }
    if (page == 3) {
        draw_dummy_page();
        return;
    }
    if (page == 2) {
        draw_displays_rows(row, 0);
        return;
    }
    if (page == 1) {
        snprintf(line, sizeof line, "EXTRA BUTTONS   PLAYER %d", player + 1);
        draw_text(0, 0, line, WHITE);
        draw_text(0, 1, pad != NULL ? SDL_GetGamepadName(pad) : "NO CONTROLLER", GREY);
        for (a = 0; a < INPUT_EXTRAS; a++) {
            uint32_t color = a == row ? YELLOW : WHITE;
            int act_idx = extra_action[player][a];
            if (act_idx < 0 || act_idx >= XA_COUNT) {
                act_idx = XA_NONE;
            }
            draw_text(0, row_line(a), extra_slot_labels[a], color);
            snprintf(line, sizeof line, "< %s >", extra_actions[act_idx].label);
            draw_text(8, row_line(a), line, color);
            if (waiting && a == row) {
                draw_text(24, row_line(a), "PRESS A KEY/BUTTON (ESC)", YELLOW);
            } else {
                draw_bindings_line(24, row_line(a), extra_bindings[player][a], color);
            }
        }
        draw_text(0, row_line(EXTRA_ROW_DEFAULTS), "SET TO DEFAULT", row == EXTRA_ROW_DEFAULTS ? YELLOW : WHITE);
        draw_text(0, row_line(EXTRA_ROW_BACK), "BACK", row == EXTRA_ROW_BACK ? YELLOW : WHITE);
        draw_text(0, row_line(EXTRA_ROWS) + 1, "UP/DOWN CHOOSE   LEFT/RIGHT ACTION", GREY);
        draw_text(0, row_line(EXTRA_ROWS) + 2, "ENTER/A SET   DEL/X DEFAULT   ESC/B BACK", GREY);
        return;
    }
    snprintf(line, sizeof line, "CONTROLS     < PLAYER %d >", player + 1);
    draw_text(0, 0, line, WHITE);
    draw_text(0, 1, pad != NULL ? SDL_GetGamepadName(pad) : "NO CONTROLLER", GREY);
    for (a = 0; a < ROWS; a++) {
        uint32_t color = a == row ? YELLOW : WHITE;
        if (a == ROW_EXTRAS) {
            draw_text(0, row_line(a), "EXTRA BUTTONS >", color);
            continue;
        }
        if (a == ROW_DISPLAYS) {
            draw_text(0, row_line(a), "TRAINING DISPLAYS >", color);
            continue;
        }
        if (a == ROW_DUMMY) {
            draw_text(0, row_line(a), "TRAINING DUMMY >", color);
            continue;
        }
        if (a == ROW_DEFAULTS) {
            draw_text(0, row_line(a), "SET TO DEFAULT", color);
            continue;
        }
        if (a == ROW_DONE) {
            draw_text(0, row_line(a), "DONE", color);
            continue;
        }
        if (a >= ROW_RENDERER && a <= ROW_ANISO) {
            static const char* const opt_names[] = {
                "RENDERER", "PICTURE", "SPRITES", "HUD",
                "ASPECT", "TEX FILTER", "FILTER TARGET", "FILTER SCALE", "3D ANISO"
            };
            draw_text(0, row_line(a), opt_names[a - ROW_RENDERER], color);
            snprintf(line, sizeof line, "< %s >", setting(a, one, sizeof one));
            draw_text(15, row_line(a), line, color);
            continue;
        }
        draw_text(0, row_line(a), labels[a], color);
        if (waiting && a == row) {
            draw_text(15, row_line(a), "PRESS A KEY OR BUTTON (ESC: NO CHANGE)", YELLOW);
            continue;
        }
        draw_bindings_line(15, row_line(a), bindings[player][a], color);
    }
    draw_text(0, row_line(ROWS), "UP/DOWN CHOOSE   LEFT/RIGHT PLAYER OR SETTING", GREY);
    draw_text(0, row_line(ROWS) + 1, "ENTER/A SET   DEL/X DEFAULT   ESC/B DONE", GREY);
    draw_text(0, row_line(ROWS) + 2, "F4 NETPLAY & REPLAYS   F8 REPLAY HUD", YELLOW);
}

static void close_menu(void) {
    open_ = 0;
    page = 0;
    waiting = 0;
    dummy_msg[0] = 0;
    input_save(0);
    input_save(1);
}

static void take(const BINDING* b) {
    if (page == 1) {
        input_extra_set(player, row, b);
    } else {
        input_set(player, row, b);
    }
    waiting = 0;
}

static int dummy_sub_rows(int sub) {
    if (sub == DUMMY_SUB_CHARS) {
        return DUMMY_C_ROWS;
    }
    if (sub == DUMMY_SUB_RECORDINGS) {
        return DUMMY_B_ROWS;
    }
    return DUMMY_A_ROWS;
}

static void switch_dummy_subpage(int delta) {
    dummy_subpage = (dummy_subpage + delta + DUMMY_SUBPAGES) % DUMMY_SUBPAGES;
    row = 0;
    dummy_msg[0] = 0;
}

static int dummy_row_act(int dummy_subpage, int row, int left, int right, int enter, int reset);

static void act_dummy(int up, int down, int left, int right, int enter, int reset, int back) {
    int rows = dummy_sub_rows(dummy_subpage);
    int delta = left ? -1 : 1;

    if (up) {
        row = (row + rows - 1) % rows;
        return;
    }
    if (down) {
        row = (row + 1) % rows;
        return;
    }
    if (back) {
        page = 0;
        row = ROW_DUMMY;
        dummy_msg[0] = 0;
        return;
    }
    if (row == 0 && (left || right || enter)) {
        switch_dummy_subpage(delta);
        return;
    }
    if (dummy_row_act(dummy_subpage, row, left, right, enter, reset)) {
        page = 0;
        row = ROW_DUMMY;
        dummy_msg[0] = 0;
    }
}

/* a row of page 3's subpage other than its row 0, for F1 and the game's training menu alike (menu_game_act);
   1 when it was the BACK row's enter */
static int dummy_row_act(int dummy_subpage, int row, int left, int right, int enter, int reset) {
    int delta = left ? -1 : 1;

    if (dummy_subpage == DUMMY_SUB_SCRIPTED) {
        if (row >= DUMMY_A_OPT0 && row < DUMMY_A_DEFAULTS) {
            TDummyOpt opt = (TDummyOpt)(row - DUMMY_A_OPT0);
            if (left || right || enter) {
                training_dummy_cycle_opt(opt, delta);
                dummy_msg[0] = 0;
            } else if (reset) {
                training_dummy_set_opt(opt, 0);
                snprintf(dummy_msg, sizeof dummy_msg, "%s RESET", training_dummy_opt_name(opt));
            }
        } else if (enter && row == DUMMY_A_DEFAULTS) {
            int i;
            for (i = 0; i < TDUMMY_OPT_COUNT; i++) {
                training_dummy_set_opt((TDummyOpt)i, 0);
            }
            snprintf(dummy_msg, sizeof dummy_msg, "SCRIPTED DUMMY DEFAULTS RESTORED");
        } else if (enter && row == DUMMY_A_BACK) {
            return 1;
        }
        return 0;
    }

    if (dummy_subpage == DUMMY_SUB_RECORDINGS) {
        int slot = tdrec_cfg.active_slot;
        if (row == DUMMY_B_SLOT) {
            if (left || right || enter) {
                training_dummy_rec_cycle_opt(TDREC_OPT_SLOT, delta);
                dummy_msg[0] = 0;
            } else if (reset) {
                training_dummy_rec_slot_clear(slot);
                snprintf(dummy_msg, sizeof dummy_msg, "CLEARED SLOT %d", slot + 1);
            }
        } else if (enter && row == DUMMY_B_REC) {
            TDRecState was = training_dummy_rec_state();
            TDRecState now = (TDRecState)training_dummy_rec_toggle_record();
            if (now == TDREC_RECORDING) {
                snprintf(dummy_msg, sizeof dummy_msg, "RECORDING SLOT %d (F1/ESC TO RESUME)", slot + 1);
            } else if (was == TDREC_RECORDING) {
                snprintf(dummy_msg, sizeof dummy_msg, "STOPPED REC SLOT %d (%d FRAMES)",
                         slot + 1, training_dummy_rec_slot_frames(slot));
            } else {
                snprintf(dummy_msg, sizeof dummy_msg, "RECORD REQUIRES LIVE TRAINING FIGHT");
            }
        } else if (enter && row == DUMMY_B_PLAY) {
            TDRecState was = training_dummy_rec_state();
            TDRecState now = (TDRecState)training_dummy_rec_toggle_play();
            if (now == TDREC_PLAYING) {
                snprintf(dummy_msg, sizeof dummy_msg, "PLAYING SLOT %d (F1/ESC TO RESUME)",
                         training_dummy_rec_playing_slot() + 1);
            } else if (was == TDREC_PLAYING) {
                snprintf(dummy_msg, sizeof dummy_msg, "STOPPED PLAYBACK");
            } else {
                snprintf(dummy_msg, sizeof dummy_msg, "PLAY FAILED (EMPTY SLOT OR NOT IN FIGHT)");
            }
        } else if ((enter || reset) && row == DUMMY_B_CLEAR) {
            training_dummy_rec_slot_clear(slot);
            snprintf(dummy_msg, sizeof dummy_msg, "CLEARED SLOT %d", slot + 1);
        } else if (row == DUMMY_B_MODE) {
            if (left || right || enter) {
                training_dummy_rec_cycle_opt(TDREC_OPT_MODE, delta);
                dummy_msg[0] = 0;
            } else if (reset) {
                training_dummy_rec_set_opt(TDREC_OPT_MODE, 0);
            }
        } else if (row == DUMMY_B_TIMING) {
            if (left || right || enter) {
                training_dummy_rec_cycle_opt(TDREC_OPT_TIMING, delta);
                dummy_msg[0] = 0;
            } else if (reset) {
                training_dummy_rec_set_opt(TDREC_OPT_TIMING, 0);
            }
        } else if (row == DUMMY_B_TRIGGER) {
            if (left || right || enter) {
                training_dummy_rec_cycle_opt(TDREC_OPT_TRIGGER, delta);
                dummy_msg[0] = 0;
            } else if (reset) {
                training_dummy_rec_set_opt(TDREC_OPT_TRIGGER, 0);
            }
        } else if (row == DUMMY_B_WEIGHT) {
            if (left || right || enter) {
                training_dummy_rec_cycle_weight(slot, delta);
                dummy_msg[0] = 0;
            } else if (reset) {
                training_dummy_rec_set_weight(slot, 1);
            }
        } else if (enter && row == DUMMY_B_EXPORT) {
            if (training_dummy_rec_export(slot)) {
                snprintf(dummy_msg, sizeof dummy_msg, "EXPORTED SLOT %d (%dF)",
                         slot + 1, training_dummy_rec_slot_frames(slot));
            } else {
                snprintf(dummy_msg, sizeof dummy_msg, "EXPORT FAILED (SLOT %d EMPTY?)", slot + 1);
            }
        } else if (enter && row == DUMMY_B_IMPORT) {
            if (training_dummy_rec_import(slot)) {
                snprintf(dummy_msg, sizeof dummy_msg, "IMPORTED SLOT %d (%dF)",
                         slot + 1, training_dummy_rec_slot_frames(slot));
            } else {
                snprintf(dummy_msg, sizeof dummy_msg, "IMPORT FAILED (MISSING OR INVALID .MVC2D)");
            }
        } else if (enter && row == DUMMY_B_BACK) {
            return 1;
        }
        return 0;
    }

    /* DUMMY_SUB_CHARS */
    if (row == DUMMY_C_SIDE && (left || right || enter)) {
        dummy_char_side ^= 1;
        dummy_msg[0] = 0;
    } else if (row >= DUMMY_C_CS0 && row < DUMMY_C_BACK) {
        int kind = (row - DUMMY_C_CS0) + 1;
        int cur_a = 0, cur_b = 0;
        if (!training_dummy_query_char_state(dummy_char_side, kind, &cur_a, &cur_b)) {
            if (left || right || enter || reset) {
                snprintf(dummy_msg, sizeof dummy_msg, "%s: N/A FOR P%d POINT CHAR",
                         dummy_cs_labels[kind - 1], dummy_char_side + 1);
            }
            return 0;
        }
        if (reset) {
            training_dummy_apply_char_state(dummy_char_side, kind, 0, 0);
            dummy_msg[0] = 0;
        } else if (left || right || enter) {
            int next_a = 0;
            if (kind == MVC2_CS_RUBY_BUFF) {
                next_a = (cur_a + delta + 5) % 5;
            } else if (kind == MVC2_CS_ROGUE_BUFF) {
                int idx = 0, j;
                for (j = 0; j < 8; j++) {
                    if (rogue_presets[j] == cur_a) {
                        idx = j;
                        break;
                    }
                }
                next_a = rogue_presets[(idx + delta + 8) % 8];
            } else if (kind == MVC2_CS_SILVER_SAMURAI_INSTALL || kind == MVC2_CS_SPIRAL_INSTALL) {
                next_a = (cur_a + delta + 4) % 4;
            } else {
                next_a = cur_a ? 0 : 1;
            }
            if (!training_dummy_apply_char_state(dummy_char_side, kind, next_a, 0)) {
                snprintf(dummy_msg, sizeof dummy_msg, "FAILED TO APPLY %s", dummy_cs_labels[kind - 1]);
            } else {
                dummy_msg[0] = 0;
            }
        }
    } else if (enter && row == DUMMY_C_BACK) {
        return 1;
    }
    return 0;
}

/* a row of page 2, for F1 and the game's training menu alike (menu_game_act); 1 when it was BACK */
static int displays_row_act(int row, int left, int right, int enter, int reset) {
    int a;
    if ((left || right || enter) && row < TD_COUNT) {
        training_displays_toggle((TD_FLAG)row);
    } else if ((left || right || enter) && row == DISP_ROW_MOVELIST) {
        training_movelist_toggle();
    } else if (reset && row < TD_COUNT) {
        training_displays_set((TD_FLAG)row, 0);
    } else if (reset && row == DISP_ROW_MOVELIST) {
        training_movelist_set_open(0);
    } else if (enter && row == DISP_ROW_DEFAULTS) {
        for (a = 0; a < TD_COUNT; a++) {
            training_displays_set((TD_FLAG)a, 0);
        }
        training_movelist_set_open(0);
    } else if (enter && row == DISP_ROW_BACK) {
        return 1;
    }
    return 0;
}

static void act(int up, int down, int left, int right, int enter, int reset, int back) {
    int a;
    if (page == 3) {
        act_dummy(up, down, left, right, enter, reset, back);
        return;
    }
    if (page == 2) {
        if (up) {
            row = (row + DISP_ROWS - 1) % DISP_ROWS;
        } else if (down) {
            row = (row + 1) % DISP_ROWS;
        } else if (back || displays_row_act(row, left, right, enter, reset)) {
            page = 0;
            row = ROW_DISPLAYS;
        }
        return;
    }
    if (page == 1) {
        if (up) {
            row = (row + EXTRA_ROWS - 1) % EXTRA_ROWS;
        } else if (down) {
            row = (row + 1) % EXTRA_ROWS;
        } else if ((left || right) && row < INPUT_EXTRAS) {
            extra_action[player][row] = (extra_action[player][row] + (right ? 1 : -1) + XA_COUNT) % XA_COUNT;
        } else if (back || (enter && row == EXTRA_ROW_BACK)) {
            page = 0;
            row = ROW_EXTRAS;
        } else if (enter && row == EXTRA_ROW_DEFAULTS) {
            for (a = 0; a < INPUT_EXTRAS; a++) {
                input_extra_defaults(player, a);
            }
        } else if (enter && row < INPUT_EXTRAS) {
            waiting = 1;
        } else if (reset && row < INPUT_EXTRAS) {
            input_extra_defaults(player, row);
        }
        return;
    }
    if (up) {
        row = (row + ROWS - 1) % ROWS;
    } else if (down) {
        row = (row + 1) % ROWS;
    } else if ((left || right) && row == ROW_PICTURE) {
        change_picture(right ? 1 : -1);
    } else if ((left || right || enter) && row == ROW_SPRITES) {
        change_sprites(left ? -1 : 1);
    } else if ((left || right || enter) && row == ROW_HUD) {
        change_hud(left ? -1 : 1);
    } else if ((left || right || enter) && row == ROW_ASPECT) {
        cycle_mode("aspect", "4:3", aspect_modes, ASPECT_MODES, left ? -1 : 1);
    } else if ((left || right || enter) && row == ROW_TEX_FILTER) {
        cycle_mode("tex_filter", "off", tex_filter_modes, TEX_FILTER_MODES, left ? -1 : 1);
    } else if ((left || right || enter) && row == ROW_FILTER_TARGET) {
        cycle_mode("filter_target", "all", ftarget_modes, FTARGET_MODES, left ? -1 : 1);
    } else if ((left || right || enter) && row == ROW_FILTER_SCALE) {
        cycle_mode("filter_scale", "2", fscale_modes, FSCALE_MODES, left ? -1 : 1);
    } else if ((left || right || enter) && row == ROW_ANISO) {
        cycle_mode("aniso", "on", aniso_modes, ANISO_MODES, left ? -1 : 1);
    } else if ((left || right || enter) && row == ROW_RENDERER) {
        change_renderer();
    } else if (enter && row == ROW_PICTURE) {
        change_picture(1);
    } else if (left || right) {
        player ^= 1;
    } else if (back) {
        close_menu();
    } else if (enter && row == ROW_EXTRAS) {
        page = 1;
        row = 0;
        waiting = 0;
    } else if (enter && row == ROW_DISPLAYS) {
        page = 2;
        row = 0;
        waiting = 0;
    } else if (enter && row == ROW_DUMMY) {
        page = 3;
        row = 0;
        waiting = 0;
        dummy_msg[0] = 0;
    } else if (enter && row == ROW_DONE) {
        close_menu();
    } else if (enter && row == ROW_DEFAULTS) {
        for (a = 0; a < ACTIONS; a++) {
            input_defaults(player, a);
        }
        for (a = 0; a < INPUT_EXTRAS; a++) {
            input_extra_defaults(player, a);
        }
    } else if (enter) {
        waiting = 1;
    } else if (reset && row < ACTIONS) {
        input_defaults(player, row);
    }
}

void menu_test_render(int p, int pl, uint32_t* argb) {
    int saved_page = page, saved_player = player, saved_row = row, saved_waiting = waiting;
    page = p;
    player = pl;
    row = 0;
    waiting = 0;
    menu_draw(argb, RD_WIDTH, RD_HEIGHT);
    page = saved_page;
    player = saved_player;
    row = saved_row;
    waiting = saved_waiting;
}

void menu_dummy_test_render(int subpage, uint32_t* argb) {
    int saved_page = page, saved_sub = dummy_subpage, saved_row = row, saved_waiting = waiting;
    page = 3;
    dummy_subpage = (subpage >= 0 && subpage < DUMMY_SUBPAGES) ? subpage : 0;
    row = 0;
    waiting = 0;
    menu_draw(argb, RD_WIDTH, RD_HEIGHT);
    page = saved_page;
    dummy_subpage = saved_sub;
    row = saved_row;
    waiting = saved_waiting;
}

int menu_dummy_bottom(int subpage) {
    int rows = dummy_sub_rows((subpage >= 0 && subpage < DUMMY_SUBPAGES) ? subpage : 0);
    int last = row_line(rows) + 2;
    return TOP + last * CH + 7 * SCALE;
}

int menu_test_bottom(int p) {
    int last;
    if (p == 3) {
        return menu_dummy_bottom(dummy_subpage);
    }
    last = p == 0 ? row_line(ROWS) + 2 : (p == 2 ? row_line(DISP_ROWS) + 2 : row_line(EXTRA_ROWS) + 2);
    return TOP + last * CH + 7 * SCALE;
}

int menu_check_layout(void) {
    int p, s;
    for (p = 0; p < 3; p++) {
        int b = menu_test_bottom(p);
        if (b <= 0 || b > RD_HEIGHT) {
            return 0;
        }
    }
    for (s = 0; s < DUMMY_SUBPAGES; s++) {
        int b = menu_dummy_bottom(s);
        if (b <= 0 || b > RD_HEIGHT) {
            return 0;
        }
    }
    return 1;
}

int menu_headless_action(const char* name) {
    if (name == NULL || !host_is_headless()) {
        return 0;
    }
    if (strcmp(name, "menu0") == 0) {
        open_ = 1;
        page = 0;
        row = ROW_DUMMY;
        waiting = 0;
        dummy_msg[0] = 0;
        return 1;
    }
    if (strcmp(name, "dsub0") == 0) {
        open_ = 1;
        page = 3;
        dummy_subpage = DUMMY_SUB_SCRIPTED;
        row = DUMMY_A_OPT0;
        waiting = 0;
        dummy_msg[0] = 0;
        return 1;
    }
    if (strcmp(name, "dsub1") == 0) {
        open_ = 1;
        page = 3;
        dummy_subpage = DUMMY_SUB_RECORDINGS;
        row = DUMMY_B_SLOT;
        waiting = 0;
        dummy_msg[0] = 0;
        return 1;
    }
    if (strcmp(name, "dsub2") == 0) {
        open_ = 1;
        page = 3;
        dummy_subpage = DUMMY_SUB_CHARS;
        row = DUMMY_C_CS0;
        dummy_char_side = 0;
        waiting = 0;
        dummy_msg[0] = 0;
        return 1;
    }
    if (strcmp(name, "menuclose") == 0) {
        open_ = 0;
        page = 0;
        row = 0;
        waiting = 0;
        dummy_msg[0] = 0;
        return 1;
    }
    return 0;
}

/* The game's training menu's page of F1's training options (src/pl_sw.c, training_menu_5): the game keeps its tab
   and row (training_work) and reads the pad; these rows draw and change the options through the same calls as F1's
   pages 2 and 3, so the two menus show one value. */
static int game_tab = -2, game_row;     /* what the game showed last: -2 nothing, -1 its first page */
static unsigned game_frame;             /* and on which frame */

static int menu_game_rows(int tab) {
    if (tab == GAME_TAB_DISPLAYS) {
        return 1 + DISP_ROWS;
    }
    if (tab >= GAME_TAB_DUMMY0 && tab < GAME_TABS) {
        return dummy_sub_rows(tab - GAME_TAB_DUMMY0);
    }
    return 1;
}

static int menu_game_act(int tab, int r, int left, int right, int enter) {
    if (r <= 0) {
        return 0;
    }
    if (tab == GAME_TAB_DISPLAYS) {
        return displays_row_act(r - 1, left, right, enter, 0);
    }
    if (tab >= GAME_TAB_DUMMY0 && tab < GAME_TABS) {
        return dummy_row_act(tab - GAME_TAB_DUMMY0, r, left, right, enter, 0);
    }
    return 0;
}

static void menu_game_show(int tab, int r) {
    if (tab != game_tab) {
        dummy_msg[0] = 0;
    }
    game_tab = tab;
    game_row = r;
    game_frame = host_frame();
}

void menu_game_poll(void) {
    const MVC2_TRAINING_API* api = training_api();
    int rows[GAME_TABS], t, tab = 0, r = 0, keys = 0, what, back = 0;

    if (api == NULL || api->menu_page == NULL || api->menu_page_set == NULL) {
        return;
    }
    for (t = 0; t < GAME_TABS; t++) {
        rows[t] = menu_game_rows(t);
    }
    what = api->menu_page(&tab, &r, &keys);
    if (what == 1) {
        menu_game_show(-1, 0);
    } else if (what == 2 && tab >= 0 && tab < GAME_TABS) {
        if (keys != 0) {
            back = menu_game_act(tab, r, (keys & MVC2_TR_MENU_LEFT) != 0, (keys & MVC2_TR_MENU_RIGHT) != 0,
                                 (keys & MVC2_TR_MENU_ENTER) != 0);
        }
        menu_game_show(tab, r);
    }
    api->menu_page_set(rows, GAME_TABS, back);
}

int menu_game_shown(void) {
    return game_tab != -2 && host_frame() - game_frame <= 2;
}

int menu_game_page_up(void) {
    return game_tab >= 0 && menu_game_shown();
}

void menu_game_draw(uint32_t* argb, int w, int h) {
    int i;
    if (argb == NULL || !menu_game_shown()) {
        return;
    }
    if (game_tab == -1) {
        static const char hint[] = "RIGHT: MORE TRAINING OPTIONS";
        int tw = menu_text_width(hint, 1), x = (w - tw) / 2, y = h - 22, yy, xx;
        for (yy = y - 3; yy < y + 10 && yy < h; yy++) {
            for (xx = x - 6; xx < x + tw + 6 && xx < w; xx++) {
                if (yy >= 0 && xx >= 0) {
                    argb[yy * w + xx] = 0xC0000000u;
                }
            }
        }
        menu_text(argb, w, h, x, y, hint, YELLOW, 1);
        return;
    }
    for (i = 0; i < w * h; i++) {
        argb[i] = 0xB0000000u;
    }
    dst = argb, dst_w = w, dst_h = h;
    if (game_tab == GAME_TAB_DISPLAYS) {
        draw_displays_rows(game_row - 1, 1);
    } else if (game_tab >= GAME_TAB_DUMMY0 && game_tab < GAME_TABS) {
        draw_dummy_rows(game_tab - GAME_TAB_DUMMY0, game_row, 1);
    }
}

/* 1 when it took the event */
int menu_event(const SDL_Event* e) {
    if (!open_) {
        int pl;
        if (e->type == SDL_EVENT_KEY_DOWN && key_scancode(e) == SDL_SCANCODE_F1 && !e->key.repeat) {
            open_ = 1, page = 0, player = 0, row = 0, waiting = 0;
            return 1;
        }
        if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && (pl = input_pad_player(e->gbutton.which)) >= 0 &&
            input_menu_combo(pl)) {
            open_ = 1, page = 0, player = pl, row = 0, waiting = 0;
            return 1;
        }
        return 0;
    }
    if (waiting) {
        BINDING b = { BIND_NONE, 0, 0 };
        if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat) {
            if (key_scancode(e) == SDL_SCANCODE_ESCAPE) {
                waiting = 0;
                return 1;
            }
            b.type = BIND_KEY, b.code = key_scancode(e);
        } else if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
            b.type = BIND_BUTTON, b.code = e->gbutton.button;
        } else if (e->type == SDL_EVENT_GAMEPAD_AXIS_MOTION && (e->gaxis.value > 24000 || e->gaxis.value < -24000)) {
            b.type = BIND_AXIS, b.code = e->gaxis.axis, b.dir = e->gaxis.value < 0 ? -1 : 1;
        }
        if (b.type != BIND_NONE) {
            take(&b);
        }
        return e->type != SDL_EVENT_QUIT;
    }
    if (e->type == SDL_EVENT_KEY_DOWN) {
        SDL_Scancode k = key_scancode(e);
        if (k == SDL_SCANCODE_F1 && !e->key.repeat) {
            close_menu();
            return 1;
        }
        act(k == SDL_SCANCODE_UP, k == SDL_SCANCODE_DOWN, k == SDL_SCANCODE_LEFT, k == SDL_SCANCODE_RIGHT,
            (k == SDL_SCANCODE_RETURN || k == SDL_SCANCODE_KP_ENTER) && !e->key.repeat,
            k == SDL_SCANCODE_DELETE || k == SDL_SCANCODE_BACKSPACE,
            k == SDL_SCANCODE_ESCAPE && !e->key.repeat);
    } else if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
        int b = e->gbutton.button;
        if (page == 3 && (b == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER || b == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER)) {
            switch_dummy_subpage(b == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER ? -1 : 1);
            return 1;
        }
        act(b == SDL_GAMEPAD_BUTTON_DPAD_UP, b == SDL_GAMEPAD_BUTTON_DPAD_DOWN,
            b == SDL_GAMEPAD_BUTTON_DPAD_LEFT, b == SDL_GAMEPAD_BUTTON_DPAD_RIGHT, b == SDL_GAMEPAD_BUTTON_SOUTH,
            b == SDL_GAMEPAD_BUTTON_WEST, b == SDL_GAMEPAD_BUTTON_EAST);
    } else if (e->type == SDL_EVENT_GAMEPAD_AXIS_MOTION &&
               (e->gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX || e->gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY)) {
        int way = e->gaxis.value > 24000 ? 1 : e->gaxis.value < -24000 ? -1 : 0;
        int* last = &nav_axis[e->gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY];
        if (way != *last && way != 0) {
            int y = e->gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY;
            act(y && way < 0, y && way > 0, !y && way < 0, !y && way > 0, 0, 0, 0);
        }
        *last = way;
    }
    return e->type != SDL_EVENT_QUIT;
}
