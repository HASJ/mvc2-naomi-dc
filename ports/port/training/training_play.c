/*
 * training_play.c  Playback of a .mvc2t training session on the shared playback engine (net/playback.c)
 *
 * What is the training session's own: it opens on the build and character data it was recorded on, runs once
 * through (the engine's prepass) and is refused if it does not re-simulate; its save, load and reset events; the
 * list of chapters and notes with its keys; the HUD.
 *
 * Save slots are not in a keyframe, so playback keeps its own snapshot per SAVE event and applies a LOAD from the SAVE
 * event it came from. The training module's slots, tick and keys are not used while a session plays.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "training_play.h"
#include "training_rec.h"
#include "training.h"
#include "training_archive.h"
#include "playback.h"
#include "menu_sdl.h"
#include "naomi_host.h"
#include "savestate.h"
#include "sdl_front.h"

extern void sdl_audio_notify_rollback(void);

#define MARK_BOOKMARK 4u

typedef struct MARK {
    uint32_t frame;
    uint8_t kind;           /* TRSESS_CH_* or MARK_BOOKMARK */
    uint32_t idx;           /* into the chapter or bookmark table */
} MARK;

static struct {
    SAVESTATE** saves;      /* per event: the snapshot a SAVE took */
    int32_t* load_src;      /* per event: for a LOAD, the SAVE event whose snapshot it restores, else -1 */
    uint32_t event_count;
    MARK* marks;
    uint32_t mark_count;
    uint32_t sel;
} P;

static int apply_event(const TRSESS* log, uint32_t i) {
    const TRSESS_EVENT* e = &log->events[i];

    switch (e->kind) {
    case TRSESS_EV_SAVE:
        if (P.saves[i] == NULL) {
            P.saves[i] = savestate_alloc();
            if (P.saves[i] == NULL || !savestate_save(P.saves[i])) {
                host_log("PLAY could not snapshot the save at frame %u", e->frame);
            }
        }
        return 1;
    case TRSESS_EV_LOAD:
        if (P.load_src[i] >= 0 && P.saves[P.load_src[i]] != NULL && savestate_load(P.saves[P.load_src[i]])) {
            sdl_audio_notify_rollback();
        } else {
            host_log("PLAY the load at frame %u has no snapshot to restore", e->frame);
        }
        return 1;
    case TRSESS_EV_RESET:
        training_request_reset(e->a, e->b);
        return 0;       /* a request changes nothing until it runs */
    case TRSESS_EV_RUN:
        training_run_pending_reset();
        return 1;
    default:
        return 0;
    }
}

static void on_close(void) {
    uint32_t i;

    if (P.saves != NULL) {
        for (i = 0; i < P.event_count; i++) {
            savestate_free(P.saves[i]);
        }
    }
    free(P.saves);
    free(P.load_src);
    free(P.marks);
    memset(&P, 0, sizeof P);
    tra_unmount();      /* the archive stays mounted while a session plays: every seek runs it again */
}

static const PB_SOURCE session_src = { "PLAY", TRPLAY_KEYFRAME_INTERVAL, TRSESS_CHECK_INTERVAL, trsess_hash,
                                       apply_event, NULL, on_close };

int trplay_active(void) {
    return pb_source() == &session_src;
}

void trplay_close(void) {
    if (trplay_active()) {
        pb_close();
    }
}

static int build_marks(const TRSESS* s) {
    uint32_t n = 0, a = 0, b = 0;

    P.marks = (MARK*)calloc(s->chapter_count + s->bookmark_count + 1u, sizeof(MARK));
    if (P.marks == NULL) {
        return 0;
    }
    while (a < s->chapter_count || b < s->bookmark_count) {
        MARK m;
        if (b >= s->bookmark_count || (a < s->chapter_count && s->chapters[a].frame <= s->bookmarks[b].frame)) {
            m.frame = s->chapters[a].frame;
            m.kind = s->chapters[a].kind;
            m.idx = a++;
        } else {
            m.frame = s->bookmarks[b].frame;
            m.kind = MARK_BOOKMARK;
            m.idx = b++;
        }
        P.marks[n++] = m;
    }
    P.mark_count = n;
    return 1;
}

int trplay_open(const char* path, TRPLAY_PROGRESS progress) {
    TRSESS s;
    uint32_t i;
    int32_t last_save[TR_SLOTS];

    pb_close();         /* whatever is open, a replay too, goes before the boot */
    if (path == NULL || !trsess_load(&s, path)) {
        host_log("PLAY cannot open %s", path != NULL ? path : "(null)");
        return 0;
    }
    if (!trsess_boot(&s)) {     /* mounts the session's character data; on_close unmounts it */
        host_log("PLAY cannot boot %s", path);
        trsess_free(&s);
        return 0;
    }
    memset(&P, 0, sizeof P);
    P.event_count = s.event_count;
    P.saves = (SAVESTATE**)calloc(s.event_count + 1u, sizeof(SAVESTATE*));
    P.load_src = (int32_t*)calloc(s.event_count + 1u, sizeof(int32_t));
    if (P.saves == NULL || P.load_src == NULL || !build_marks(&s)) {
        trsess_free(&s);
        on_close();
        return 0;
    }
    for (i = 0; i < TR_SLOTS; i++) {
        last_save[i] = -1;
    }
    for (i = 0; i < s.event_count; i++) {
        const TRSESS_EVENT* e = &s.events[i];
        P.load_src[i] = -1;
        if (e->kind == TRSESS_EV_SAVE && e->a < TR_SLOTS) {
            last_save[e->a] = (int32_t)i;
        } else if (e->kind == TRSESS_EV_LOAD && e->a < TR_SLOTS) {
            P.load_src[i] = last_save[e->a];
        }
    }
    /* the engine takes the log; a session that does not re-simulate is refused, and on_close cleans up */
    if (!pb_open(&s, &session_src, 1, progress)) {
        trsess_free(&s);
        host_log("PLAY refused %s: it does not re-simulate", path);
        return 0;
    }
    host_log("PLAY opened %s (chapters=%u notes=%u)", path, pb_log()->chapter_count, pb_log()->bookmark_count);
    return 1;
}

/* the mark nearest the position in a direction: -1 back, +1 forward; returns the index or -1 */
static int mark_towards(int dir) {
    int i;
    uint32_t cur = pb_cur();

    if (dir < 0) {
        for (i = (int)P.mark_count - 1; i >= 0; i--) {
            if (P.marks[i].frame + 30u < cur) {        /* half a second of slack, so a second press goes on */
                return i;
            }
        }
    } else {
        for (i = 0; i < (int)P.mark_count; i++) {
            if (P.marks[i].frame > cur) {
                return i;
            }
        }
    }
    return -1;
}

int trplay_key(int scancode) {
    int m;
    uint32_t cur = pb_cur();

    if (!trplay_active()) {
        return 0;
    }
    switch (scancode) {
    case SDL_SCANCODE_SPACE:
    case SDL_SCANCODE_P:
        pb_toggle_pause();
        return 1;
    case SDL_SCANCODE_PERIOD:
        pb_step_once();
        return 1;
    case SDL_SCANCODE_F5:
    case SDL_SCANCODE_F6:
        m = scancode == SDL_SCANCODE_F5 ? 0 : 1;
        if (pb_takeover() == m) {
            pb_exit_takeover();
        } else {
            pb_enter_takeover(m);
        }
        return 1;
    case SDL_SCANCODE_F7:
        pb_reset_takeover();
        return 1;
    case SDL_SCANCODE_LEFT:
        pb_seek(cur > 60u ? cur - 60u : 0u);
        return 1;
    case SDL_SCANCODE_RIGHT:
        pb_seek(cur + 60u);
        return 1;
    case SDL_SCANCODE_UP:
        if (P.sel > 0) {
            P.sel--;
        }
        return 1;
    case SDL_SCANCODE_DOWN:
        if (P.sel + 1u < P.mark_count) {
            P.sel++;
        }
        return 1;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
        if (P.sel < P.mark_count) {
            pb_seek(P.marks[P.sel].frame);
        }
        return 1;
    case SDL_SCANCODE_PAGEUP:
    case SDL_SCANCODE_PAGEDOWN:
        m = mark_towards(scancode == SDL_SCANCODE_PAGEUP ? -1 : 1);
        if (m >= 0) {
            P.sel = (uint32_t)m;
            pb_seek(P.marks[m].frame);
        }
        return 1;
    default:
        return 0;
    }
}

void trplay_inject_keys(unsigned display_tick) {
    static const struct {
        const char* name;
        int scancode;
    } map[] = {
        { "pause", SDL_SCANCODE_SPACE }, { "step", SDL_SCANCODE_PERIOD }, { "left", SDL_SCANCODE_LEFT },
        { "right", SDL_SCANCODE_RIGHT }, { "up", SDL_SCANCODE_UP },       { "down", SDL_SCANCODE_DOWN },
        { "take1", SDL_SCANCODE_F5 }, { "take2", SDL_SCANCODE_F6 }, { "takereset", SDL_SCANCODE_F7 },
        { "enter", SDL_SCANCODE_RETURN }, { "prev", SDL_SCANCODE_PAGEUP }, { "next", SDL_SCANCODE_PAGEDOWN },
    };
    const char* p;

    if (!trplay_active() || !host_is_headless()) {
        return;
    }
    p = getenv("MVC2_PLAY_KEYS");
    while (p != NULL && *p != 0) {
        unsigned at = 0;
        char name[32];
        if (sscanf(p, "%u:%31[^,]", &at, name) == 2 && display_tick == at) {
            size_t i;
            for (i = 0; i < sizeof map / sizeof map[0]; i++) {
                if (strcmp(name, map[i].name) == 0) {
                    trplay_key(map[i].scancode);
                    break;
                }
            }
        }
        p = strchr(p, ',');
        p = p != NULL ? p + 1 : NULL;
    }
}

uint32_t trplay_mark_count(void) {
    return P.mark_count;
}

uint32_t trplay_mark_frame(uint32_t i) {
    return i < P.mark_count ? P.marks[i].frame : 0u;
}

int trplay_mark_is_chapter(uint32_t i) {
    return i < P.mark_count && P.marks[i].kind != MARK_BOOKMARK;
}

uint32_t trplay_selected(void) {
    return P.sel;
}

/* ---- HUD ---- */

#define ROWS 12
#define PANEL_W 264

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

static const char* kind_name(uint8_t kind) {
    return kind == TRSESS_CH_LOAD ? "LOAD" : (kind == TRSESS_CH_RESET ? "RESET" : (kind == TRSESS_CH_IDLE ? "IDLE" : "NOTE"));
}

/* the chapter the position is in: the last chapter mark at or before it, or -1 */
static int chapter_at(uint32_t frame, uint32_t* nth) {
    int found = -1;
    uint32_t i, ch = 0;

    for (i = 0; i < P.mark_count; i++) {
        if (P.marks[i].kind != MARK_BOOKMARK) {
            ch++;
            if (P.marks[i].frame <= frame) {
                found = (int)i;
                *nth = ch;
            }
        }
    }
    return found;
}

int trplay_has_hud(void) {
    return trplay_active();
}

void trplay_draw_hud(uint32_t* argb, int w, int h) {
    char line[96];
    uint32_t i, first, ch_total = 0, nth = 0, cur = pb_cur(), frames = pb_frame_count();
    int bar_x = 12, bar_w = w - 24, fill_w = 0, cur_mark, y;
    const TRSESS* log = pb_log();

    if (!trplay_active() || argb == NULL || w <= 0 || h <= 0) {
        return;
    }
    for (i = 0; i < P.mark_count; i++) {
        ch_total += P.marks[i].kind != MARK_BOOKMARK;
    }
    cur_mark = chapter_at(cur, &nth);

    /* bar */
    fill(argb, w, h, 6, h - 48, w - 12, 42, 0xD00C1222u);
    fill(argb, w, h, bar_x, h - 40, bar_w, 6, 0xFF28344Cu);
    if (frames > 0) {
        fill_w = (int)((uint64_t)(cur < frames ? cur : frames) * (uint64_t)bar_w / (uint64_t)frames);
        fill(argb, w, h, bar_x, h - 40, fill_w, 6, 0xFF40C0E0u);
        for (i = 0; i < P.mark_count; i++) {
            int mx = bar_x + (int)((uint64_t)P.marks[i].frame * (uint64_t)bar_w / (uint64_t)frames);
            fill(argb, w, h, mx, h - 43, 2, 12, P.marks[i].kind == MARK_BOOKMARK ? 0xFFFFD040u : 0xFFFFFFFFu);
        }
    }
    snprintf(line, sizeof line, "%u:%02u / %u:%02u  F%u  %s", cur / 3600u, (cur / 60u) % 60u, frames / 3600u,
             (frames / 60u) % 60u, cur, pb_paused() ? "PAUSED" : "PLAYING");
    if (pb_takeover() >= 0) {
        size_t n = strlen(line);
        snprintf(line + n, sizeof line - n, "  TAKEOVER P%d", pb_takeover() + 1);
    }
    if (pb_mismatches() > 0) {
        size_t n = strlen(line);
        snprintf(line + n, sizeof line - n, "  DESYNC");
    }
    if (cur_mark >= 0) {
        size_t n = strlen(line);
        snprintf(line + n, sizeof line - n, "  CH %u/%u %s", nth, ch_total, kind_name(P.marks[cur_mark].kind));
    }
    text(argb, w, h, 12, h - 30, line, pb_mismatches() > 0 ? 0xFFFF6060u : 0xFFFFFFFFu);
    text(argb, w, h, 12, h - 18, "SPACE PAUSE  . STEP  LEFT/RIGHT 1S  UP/DOWN LIST  ENTER JUMP  F5/F6 TAKE P1/P2  F7 RESET", 0xFFB0B8C8u);

    /* the list of chapters and notes */
    if (P.mark_count == 0 || log == NULL) {
        return;
    }
    first = P.sel > ROWS / 2 ? P.sel - ROWS / 2 : 0u;
    if (first + ROWS > P.mark_count) {
        first = P.mark_count > ROWS ? P.mark_count - ROWS : 0u;
    }
    fill(argb, w, h, w - PANEL_W - 6, 6, PANEL_W, 14 + ROWS * 11 + 2, 0xC00C1222u);
    text(argb, w, h, w - PANEL_W, 10, "CHAPTERS AND NOTES", 0xFF40C0E0u);
    y = 24;
    for (i = first; i < P.mark_count && i < first + ROWS; i++) {
        const MARK* m = &P.marks[i];
        char label[64];
        uint32_t color = i == P.sel ? 0xFFFFFF60u : (m->kind == MARK_BOOKMARK ? 0xFFFFD040u : 0xFFE0E6F0u);
        if (m->kind == MARK_BOOKMARK) {
            const char* t = log->bookmarks[m->idx].text;
            snprintf(label, sizeof label, "NOTE %.24s", t[0] != 0 ? t : "(no text)");
        } else {
            snprintf(label, sizeof label, "%s", kind_name(m->kind));
        }
        snprintf(line, sizeof line, "%c%c %2u:%02u %s", i == P.sel ? '>' : ' ', (int)i == cur_mark ? '*' : ' ',
                 m->frame / 3600u, (m->frame / 60u) % 60u, label);
        text(argb, w, h, w - PANEL_W, y, line, color);
        y += 11;
    }
}
