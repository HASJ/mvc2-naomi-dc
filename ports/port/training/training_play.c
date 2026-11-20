/*
 * training_play.c  Playback of a .mvc2t training session
 *
 * The session is run once when it opens (keyframes, slot snapshots, every recorded hash checked); after that a seek
 * loads the nearest keyframe and runs the frames in between with drawing off. The invariant after any step or seek to
 * frame N: every event tagged <= N has been applied. That is the order the recorder saw: the frame runs, its periodic
 * check is taken, then the events tagged with the next frame happen.
 *
 * Save slots are not in a keyframe, so playback keeps its own snapshot per SAVE event and applies a LOAD from the SAVE
 * event it came from. The training module's slots, tick and keys are not used while a session plays.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include "training_play.h"
#include "training_rec.h"
#include "training.h"
#include "training_archive.h"
#include "menu_sdl.h"
#include "naomi_host.h"
#include "naomi_input.h"
#include "rd.h"
#include "savestate.h"
#include "sdl_front.h"

extern void sdl_audio_notify_rollback(void);
extern void sdl_audio_step_silent(void);

#define MARK_BOOKMARK 4u

typedef struct KEY {
    SAVESTATE* st;
    uint32_t ev_next;       /* the events applied when it was taken */
    uint32_t chk_next;      /* the checks compared */
} KEY;

typedef struct MARK {
    uint32_t frame;
    uint8_t kind;           /* TRSESS_CH_* or MARK_BOOKMARK */
    uint32_t idx;           /* into the chapter or bookmark table */
} MARK;

static struct {
    int active;
    TRSESS s;
    KEY* keys;
    uint32_t key_count;
    SAVESTATE** saves;      /* per event: the snapshot a SAVE took */
    int32_t* load_src;      /* per event: for a LOAD, the SAVE event whose snapshot it restores, else -1 */
    MARK* marks;
    uint32_t mark_count;
    uint32_t cur, ev_next, chk_next;
    uint32_t mismatches;
    uint32_t first_bad;
    int paused, step_once;
    int take_slot;          /* meaningful only while take_on */
    int take_on;
    uint32_t take_mark;     /* the position the takeover began at */
    SAVESTATE* take_cp;     /* and its state */
    uint32_t interval;      /* frames between keyframes */
    uint32_t sel;
    double last_seek_ms;
} P;

static double now_ms(void) {
    return (double)SDL_GetPerformanceCounter() * 1000.0 / (double)SDL_GetPerformanceFrequency();
}

/* address space in use, in MB: the snapshot pool does not count the buffers every snapshot also allocates */
static double used_mb(void) {
#ifdef _WIN32
    MEMORYSTATUSEX m;
    memset(&m, 0, sizeof m);
    m.dwLength = sizeof m;
    if (GlobalMemoryStatusEx(&m)) {
        return (double)(m.ullTotalVirtual - m.ullAvailVirtual) / 1048576.0;
    }
#endif
    return 0.0;
}

static uint32_t max_keys = TRPLAY_MAX_KEYFRAMES;

void trplay_set_max_keyframes(uint32_t n) {
    max_keys = n != 0 ? n : TRPLAY_MAX_KEYFRAMES;
}

uint32_t trplay_interval_for(uint32_t frames) {
    uint32_t iv = (frames + max_keys - 1u) / max_keys;
    return iv > TRPLAY_KEYFRAME_INTERVAL ? iv : TRPLAY_KEYFRAME_INTERVAL;
}

uint32_t trplay_interval(void) {
    return P.interval;
}

static void verify(uint32_t frame) {
    const TRSESS_CHECK* c;
    uint64_t h;

    if (P.chk_next >= P.s.check_count) {
        return;
    }
    c = &P.s.checks[P.chk_next];
    h = trsess_hash();
    if (c->frame != frame || c->hash != h) {
        if (P.mismatches++ == 0) {
            P.first_bad = frame;
            host_log("PLAY DESYNC at frame %u: got %016llX != expected %016llX (check for frame %u)", frame,
                     (unsigned long long)h, (unsigned long long)c->hash, c->frame);
        }
    }
    if (c->frame == frame) {
        P.chk_next++;
    }
}

static void apply_event(uint32_t i) {
    const TRSESS_EVENT* e = &P.s.events[i];

    switch (e->kind) {
    case TRSESS_EV_SAVE:
        if (P.saves[i] == NULL) {
            P.saves[i] = savestate_alloc();
            if (P.saves[i] == NULL || !savestate_save(P.saves[i])) {
                host_log("PLAY could not snapshot the save at frame %u", e->frame);
            }
        }
        verify(e->frame);
        break;
    case TRSESS_EV_LOAD:
        if (P.load_src[i] >= 0 && P.saves[P.load_src[i]] != NULL && savestate_load(P.saves[P.load_src[i]])) {
            sdl_audio_notify_rollback();
        } else {
            host_log("PLAY the load at frame %u has no snapshot to restore", e->frame);
        }
        verify(e->frame);
        break;
    case TRSESS_EV_RESET:
        training_request_reset(e->a, e->b);
        break;
    case TRSESS_EV_RUN:
        training_run_pending_reset();
        verify(e->frame);
        break;
    default:
        break;
    }
}

static void apply_events(void) {
    while (P.ev_next < P.s.event_count && P.s.events[P.ev_next].frame <= P.cur) {
        apply_event(P.ev_next);
        P.ev_next++;
    }
}

static void ensure_key(uint32_t idx) {
    if (idx >= P.key_count || P.keys[idx].st != NULL) {
        return;
    }
    P.keys[idx].st = savestate_alloc();
    if (P.keys[idx].st == NULL || !savestate_save(P.keys[idx].st)) {
        savestate_free(P.keys[idx].st);
        P.keys[idx].st = NULL;
        return;
    }
    P.keys[idx].ev_next = P.ev_next;
    P.keys[idx].chk_next = P.chk_next;
}

static void step_frame(int silent_audio) {
    trsess_set_input(&P.s, P.cur);
    naomi_run_frame();
    if (silent_audio) {
        sdl_audio_step_silent();
    }
    P.cur++;
    if ((P.cur % TRSESS_CHECK_INTERVAL) == 0) {
        verify(P.cur);
    }
    apply_events();
    if ((P.cur % P.interval) == 0) {
        ensure_key(P.cur / P.interval);
    }
}

void trplay_close(void) {
    uint32_t i;

    if (P.keys != NULL) {
        for (i = 0; i < P.key_count; i++) {
            savestate_free(P.keys[i].st);
        }
    }
    if (P.saves != NULL) {
        for (i = 0; i < P.s.event_count; i++) {
            savestate_free(P.saves[i]);
        }
    }
    savestate_free(P.take_cp);
    free(P.keys);
    free(P.saves);
    free(P.load_src);
    free(P.marks);
    if (P.active) {
        tra_unmount();
    }
    trsess_free(&P.s);
    memset(&P, 0, sizeof P);
}

static void build_marks(void) {
    uint32_t n = 0;
    uint32_t a = 0, b = 0;

    P.marks = (MARK*)calloc(P.s.chapter_count + P.s.bookmark_count + 1u, sizeof(MARK));
    if (P.marks == NULL) {
        return;
    }
    while (a < P.s.chapter_count || b < P.s.bookmark_count) {
        MARK m;
        if (b >= P.s.bookmark_count || (a < P.s.chapter_count && P.s.chapters[a].frame <= P.s.bookmarks[b].frame)) {
            m.frame = P.s.chapters[a].frame;
            m.kind = P.s.chapters[a].kind;
            m.idx = a++;
        } else {
            m.frame = P.s.bookmarks[b].frame;
            m.kind = MARK_BOOKMARK;
            m.idx = b++;
        }
        P.marks[n++] = m;
    }
    P.mark_count = n;
}

int trplay_open(const char* path, TRPLAY_PROGRESS progress) {
    uint32_t i, next_report = 0;
    int saved_discard = rd_discard;
    int32_t last_save[TR_SLOTS];
    double t0 = now_ms();
    size_t pool0 = savestate_pool_bytes();
    double used0 = used_mb();

    trplay_close();
    if (path == NULL || !trsess_load(&P.s, path)) {
        host_log("PLAY cannot open %s", path != NULL ? path : "(null)");
        return 0;
    }
    if (!trsess_boot(&P.s)) {
        host_log("PLAY cannot boot %s", path);
        trsess_free(&P.s);
        memset(&P, 0, sizeof P);
        return 0;
    }
    P.active = 1;   /* the archive is mounted from here: close unmounts it */
    P.interval = trplay_interval_for(P.s.frame_count);
    P.key_count = P.s.frame_count / P.interval + 1u;
    P.keys = (KEY*)calloc(P.key_count, sizeof(KEY));
    P.saves = (SAVESTATE**)calloc(P.s.event_count + 1u, sizeof(SAVESTATE*));
    P.load_src = (int32_t*)calloc(P.s.event_count + 1u, sizeof(int32_t));
    if (P.keys == NULL || P.saves == NULL || P.load_src == NULL) {
        trplay_close();
        return 0;
    }
    for (i = 0; i < TR_SLOTS; i++) {
        last_save[i] = -1;
    }
    for (i = 0; i < P.s.event_count; i++) {
        const TRSESS_EVENT* e = &P.s.events[i];
        P.load_src[i] = -1;
        if (e->kind == TRSESS_EV_SAVE && e->a < TR_SLOTS) {
            last_save[e->a] = (int32_t)i;
        } else if (e->kind == TRSESS_EV_LOAD && e->a < TR_SLOTS) {
            P.load_src[i] = last_save[e->a];
        }
    }
    build_marks();

    rd_discard = 1;
    apply_events();
    ensure_key(0);
    while (P.cur < P.s.frame_count) {
        step_frame(1);
        if (progress != NULL && P.cur >= next_report) {
            progress(P.cur, P.s.frame_count);
            next_report = P.cur + 600u;
        }
    }
    rd_discard = saved_discard;
    if (progress != NULL) {
        progress(P.s.frame_count, P.s.frame_count);
    }
    if (P.mismatches > 0) {
        host_log("PLAY refused %s: it does not re-simulate (first mismatch at frame %u, %u in all)", path, P.first_bad,
                 P.mismatches);
        trplay_close();
        return 0;
    }
    if (!trplay_seek(0)) {
        trplay_close();
        return 0;
    }
    P.last_seek_ms = 0.0;
    P.paused = 0;
    host_log("PLAY opened %s (frames=%u events=%u chapters=%u notes=%u keyframes=%u every %u frames, %.0f ms, %.1f MB in "
             "the snapshot pool, %.1f MB of address space more than before)",
             path, P.s.frame_count, P.s.event_count, P.s.chapter_count, P.s.bookmark_count, trplay_keyframes(), P.interval,
             now_ms() - t0, (double)(savestate_pool_bytes() - pool0) / 1048576.0, used_mb() - used0);
    return 1;
}

int trplay_active(void) {
    return P.active;
}

int trplay_seek(uint32_t target) {
    uint32_t k;
    int saved_discard = rd_discard;
    double t0;

    if (!P.active) {
        return 0;
    }
    if (target > P.s.frame_count) {
        target = P.s.frame_count;
    }
    P.take_on = 0;
    t0 = now_ms();
    /* the last frame is drawn, so that a seek while paused shows where it landed; it needs one frame to run */
    k = target > 0 ? (target - 1u) / P.interval : 0u;
    while (k > 0 && P.keys[k].st == NULL) {
        k--;
    }
    if (P.keys[k].st == NULL || !savestate_load(P.keys[k].st)) {
        return 0;
    }
    P.cur = k * P.interval;
    P.ev_next = P.keys[k].ev_next;
    P.chk_next = P.keys[k].chk_next;
    while (P.cur < target) {
        rd_discard = (P.cur + 1u == target) ? saved_discard : 1;
        step_frame(1);
    }
    rd_discard = saved_discard;
    sdl_audio_notify_rollback();
    P.last_seek_ms = now_ms() - t0;
    host_log("PLAY seek to frame %u from keyframe %u: %.1f ms", target, k, P.last_seek_ms);
    return 1;
}

/* a frame with one side on the pad: no events, no checks, no keyframes */
static void step_taken(uint32_t live_p1, uint32_t live_p2) {
    HOST_INPUT in;
    int logged = P.cur < P.s.frame_count;

    memset(&in, 0, sizeof in);
    in.player[0] = P.take_slot == 0 ? live_p1 : (logged ? P.s.p1[P.cur] : 0u);
    in.player[1] = P.take_slot == 1 ? live_p2 : (logged ? P.s.p2[P.cur] : 0u);
    host_set_input(&in);
    naomi_run_frame();
    if (host_is_headless()) {
        sdl_audio_step_silent();
    }
    P.cur++;
}

int trplay_step(uint32_t live_p1, uint32_t live_p2) {
    if (!P.active) {
        return 0;
    }
    if (P.paused && !P.step_once) {
        return 0;
    }
    P.step_once = 0;
    if (P.take_on) {
        step_taken(live_p1, live_p2);
        return 1;
    }
    if (P.cur >= P.s.frame_count) {
        P.paused = 1;
        return 0;
    }
    step_frame(host_is_headless());
    return 1;
}

int trplay_enter_takeover(int slot) {
    if (!P.active || (slot != 0 && slot != 1)) {
        return 0;
    }
    if (P.take_cp == NULL) {
        P.take_cp = savestate_alloc();
    }
    if (P.take_cp == NULL || !savestate_save(P.take_cp)) {
        return 0;
    }
    P.take_mark = P.cur;
    P.take_slot = slot;
    P.take_on = 1;
    P.paused = 0;
    host_log("PLAY takeover P%d at frame %u", slot + 1, P.cur);
    return 1;
}

int trplay_reset_takeover(void) {
    if (!P.active || !P.take_on || !savestate_load(P.take_cp)) {
        return 0;
    }
    sdl_audio_notify_rollback();
    P.cur = P.take_mark;
    P.paused = 0;
    return 1;
}

void trplay_exit_takeover(void) {
    uint32_t mark = P.take_mark;
    if (P.active && P.take_on) {
        trplay_seek(mark);      /* the game is not where the log was: back to where it began */
    }
}

int trplay_takeover(void) {
    return P.active && P.take_on ? P.take_slot : -1;
}

void trplay_toggle_pause(void) {
    if (P.active) {
        P.paused = !P.paused;
    }
}

void trplay_step_once(void) {
    if (P.active) {
        P.paused = 1;
        P.step_once = 1;
    }
}

/* the mark nearest the position in a direction: -1 back, +1 forward; returns the index or -1 */
static int mark_towards(int dir) {
    int i;

    if (dir < 0) {
        for (i = (int)P.mark_count - 1; i >= 0; i--) {
            if (P.marks[i].frame + 30u < P.cur) {      /* half a second of slack, so a second press goes on */
                return i;
            }
        }
    } else {
        for (i = 0; i < (int)P.mark_count; i++) {
            if (P.marks[i].frame > P.cur) {
                return i;
            }
        }
    }
    return -1;
}

int trplay_key(int scancode) {
    int m;

    if (!P.active) {
        return 0;
    }
    switch (scancode) {
    case SDL_SCANCODE_SPACE:
    case SDL_SCANCODE_P:
        trplay_toggle_pause();
        return 1;
    case SDL_SCANCODE_PERIOD:
        trplay_step_once();
        return 1;
    case SDL_SCANCODE_F5:
    case SDL_SCANCODE_F6:
        m = scancode == SDL_SCANCODE_F5 ? 0 : 1;
        if (P.take_on && P.take_slot == m) {
            trplay_exit_takeover();
        } else {
            trplay_enter_takeover(m);
        }
        return 1;
    case SDL_SCANCODE_F7:
        trplay_reset_takeover();
        return 1;
    case SDL_SCANCODE_LEFT:
        trplay_seek(P.cur > 60u ? P.cur - 60u : 0u);
        return 1;
    case SDL_SCANCODE_RIGHT:
        trplay_seek(P.cur + 60u);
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
            trplay_seek(P.marks[P.sel].frame);
        }
        return 1;
    case SDL_SCANCODE_PAGEUP:
    case SDL_SCANCODE_PAGEDOWN:
        m = mark_towards(scancode == SDL_SCANCODE_PAGEUP ? -1 : 1);
        if (m >= 0) {
            P.sel = (uint32_t)m;
            trplay_seek(P.marks[m].frame);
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

    if (!P.active || !host_is_headless()) {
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

uint32_t trplay_cur(void) {
    return P.cur;
}

uint32_t trplay_frame_count(void) {
    return P.s.frame_count;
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

int trplay_paused(void) {
    return P.paused;
}

uint32_t trplay_selected(void) {
    return P.sel;
}

double trplay_last_seek_ms(void) {
    return P.last_seek_ms;
}

uint32_t trplay_keyframes(void) {
    uint32_t i, n = 0;
    for (i = 0; i < P.key_count; i++) {
        n += P.keys[i].st != NULL;
    }
    return n;
}

uint32_t trplay_mismatches(void) {
    return P.mismatches;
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
    return P.active;
}

void trplay_draw_hud(uint32_t* argb, int w, int h) {
    char line[96];
    uint32_t i, first, ch_total = 0, nth = 0;
    int bar_x = 12, bar_w = w - 24, fill_w = 0, cur_mark, y;

    if (!P.active || argb == NULL || w <= 0 || h <= 0) {
        return;
    }
    for (i = 0; i < P.mark_count; i++) {
        ch_total += P.marks[i].kind != MARK_BOOKMARK;
    }
    cur_mark = chapter_at(P.cur, &nth);

    /* bar */
    fill(argb, w, h, 6, h - 48, w - 12, 42, 0xD00C1222u);
    fill(argb, w, h, bar_x, h - 40, bar_w, 6, 0xFF28344Cu);
    if (P.s.frame_count > 0) {
        fill_w = (int)((uint64_t)P.cur * (uint64_t)bar_w / (uint64_t)P.s.frame_count);
        fill(argb, w, h, bar_x, h - 40, fill_w, 6, 0xFF40C0E0u);
        for (i = 0; i < P.mark_count; i++) {
            int mx = bar_x + (int)((uint64_t)P.marks[i].frame * (uint64_t)bar_w / (uint64_t)P.s.frame_count);
            fill(argb, w, h, mx, h - 43, 2, 12, P.marks[i].kind == MARK_BOOKMARK ? 0xFFFFD040u : 0xFFFFFFFFu);
        }
    }
    snprintf(line, sizeof line, "%u:%02u / %u:%02u  F%u  %s", P.cur / 3600u, (P.cur / 60u) % 60u,
             P.s.frame_count / 3600u, (P.s.frame_count / 60u) % 60u, P.cur, P.paused ? "PAUSED" : "PLAYING");
    if (P.take_on) {
        size_t n = strlen(line);
        snprintf(line + n, sizeof line - n, "  TAKEOVER P%d", P.take_slot + 1);
    }
    if (P.mismatches > 0) {
        size_t n = strlen(line);
        snprintf(line + n, sizeof line - n, "  DESYNC");
    }
    if (cur_mark >= 0) {
        size_t n = strlen(line);
        snprintf(line + n, sizeof line - n, "  CH %u/%u %s", nth, ch_total, kind_name(P.marks[cur_mark].kind));
    }
    text(argb, w, h, 12, h - 30, line, P.mismatches > 0 ? 0xFFFF6060u : 0xFFFFFFFFu);
    text(argb, w, h, 12, h - 18, "SPACE PAUSE  . STEP  LEFT/RIGHT 1S  UP/DOWN LIST  ENTER JUMP  F5/F6 TAKE P1/P2  F7 RESET", 0xFFB0B8C8u);

    /* the list of chapters and notes */
    if (P.mark_count == 0) {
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
            const char* t = P.s.bookmarks[m->idx].text;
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
