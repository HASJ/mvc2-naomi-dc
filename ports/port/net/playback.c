/*
 * playback.c  The playback engine shared by match replays and training sessions
 *
 * The log is a TRSESS: per-frame input words, events, and hash checks. A step runs a frame, takes the recorder's
 * periodic check if one falls on the new frame, then applies the events tagged with it, in that order (the order the
 * recorder saw). A keyframe is taken after those events and remembers the next event and the next check, so a seek
 * loads the keyframe before the target and runs the frames in between with drawing off.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include "playback.h"
#include "naomi_host.h"
#include "naomi_input.h"
#include "rd.h"
#include "savestate.h"
#include "sdl_front.h"

extern void sdl_audio_notify_rollback(void);
extern void sdl_audio_step_silent(void);

typedef struct KEY {
    SAVESTATE* st;
    uint32_t ev_next;       /* the events applied when it was taken */
    uint32_t chk_next;      /* the checks compared */
} KEY;

static struct {
    int active;
    const PB_SOURCE* src;
    TRSESS log;
    KEY* keys;
    uint32_t key_count;
    uint32_t interval;
    uint32_t cur, ev_next, chk_next;
    uint32_t mismatches;
    int paused, step_once;
    int take_on, take_slot;
    int32_t take_mark;      /* -1 until a takeover saves its checkpoint */
    SAVESTATE* take_cp;
    double last_seek_ms;
} E;

static uint32_t max_keys = PB_MAX_KEYFRAMES;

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

void pb_set_max_keyframes(uint32_t n) {
    max_keys = n != 0 ? n : PB_MAX_KEYFRAMES;
}

uint32_t pb_interval_for(uint32_t frames, uint32_t min_interval) {
    uint32_t iv = (frames + max_keys - 1u) / max_keys;
    if (min_interval == 0) {
        min_interval = 1;
    }
    return iv > min_interval ? iv : min_interval;
}

static void verify(uint32_t frame) {
    const TRSESS_CHECK* c;
    uint64_t h;

    if (E.chk_next >= E.log.check_count) {
        return;
    }
    c = &E.log.checks[E.chk_next];
    h = E.src->hash();
    if (c->frame != frame || c->hash != h) {
        if (E.mismatches++ == 0) {
            if (E.src->on_desync != NULL) {
                E.src->on_desync(frame);
            }
        }
        host_log("%s DESYNC at frame=%u: got %016llX != expected %016llX (check for frame %u)", E.src->tag, frame,
                 (unsigned long long)h, (unsigned long long)c->hash, c->frame);
    }
    if (c->frame == frame) {
        E.chk_next++;
    }
}

static void apply_events(void) {
    while (E.ev_next < E.log.event_count && E.log.events[E.ev_next].frame <= E.cur) {
        if (E.src->apply_event != NULL && E.src->apply_event(&E.log, E.ev_next)) {
            verify(E.log.events[E.ev_next].frame);
        }
        E.ev_next++;
    }
}

static void ensure_key(uint32_t idx) {
    if (idx >= E.key_count || E.keys[idx].st != NULL) {
        return;
    }
    E.keys[idx].st = savestate_alloc();
    if (E.keys[idx].st == NULL || !savestate_save(E.keys[idx].st)) {
        savestate_free(E.keys[idx].st);
        E.keys[idx].st = NULL;
        return;
    }
    E.keys[idx].ev_next = E.ev_next;
    E.keys[idx].chk_next = E.chk_next;
}

static void step_frame(int silent_audio) {
    trsess_set_input(&E.log, E.cur);
    naomi_run_frame();
    if (silent_audio) {
        sdl_audio_step_silent();
    }
    E.cur++;
    if (E.src->check_interval > 0 && (E.cur % E.src->check_interval) == 0) {
        verify(E.cur);
    }
    apply_events();
    if ((E.cur % E.interval) == 0) {
        ensure_key(E.cur / E.interval);
    }
}

/* a frame with one side on the pad: no events, no checks, no keyframes */
static void step_taken(uint32_t live_p1, uint32_t live_p2) {
    HOST_INPUT in;
    int logged = E.cur < E.log.frame_count;

    memset(&in, 0, sizeof in);
    in.player[0] = E.take_slot == 0 ? live_p1 : (logged ? E.log.p1[E.cur] : 0u);
    in.player[1] = E.take_slot == 1 ? live_p2 : (logged ? E.log.p2[E.cur] : 0u);
    host_set_input(&in);
    if (E.src->take_records) {
        trsess_rec_frame();     /* a takeover that may be kept records itself (training_play.c) */
    }
    naomi_run_frame();
    if (E.src->take_records) {
        trsess_rec_frame_done();
    }
    if (host_is_headless()) {
        sdl_audio_step_silent();
    }
    E.cur++;
}

void pb_close(void) {
    uint32_t i;
    const PB_SOURCE* src = E.src;
    int was = E.active;

    if (E.keys != NULL) {
        for (i = 0; i < E.key_count; i++) {
            savestate_free(E.keys[i].st);
        }
    }
    free(E.keys);
    savestate_free(E.take_cp);
    trsess_free(&E.log);
    memset(&E, 0, sizeof E);
    E.take_mark = -1;
    if (was && src != NULL && src->on_close != NULL) {
        src->on_close();
    }
}

int pb_open(TRSESS* log, const PB_SOURCE* src, int prepass, PB_PROGRESS progress) {
    uint32_t next_report = 0;
    int saved_discard = rd_discard;
    double t0 = now_ms(), used0 = used_mb();
    size_t pool0 = savestate_pool_bytes();

    pb_close();
    if (log == NULL || src == NULL || src->hash == NULL) {
        return 0;
    }
    E.log = *log;
    memset(log, 0, sizeof *log);    /* the engine owns it now */
    E.src = src;
    E.active = 1;
    E.take_mark = -1;
    E.interval = pb_interval_for(E.log.frame_count, src->min_interval);
    E.key_count = E.log.frame_count / E.interval + 1u;
    E.keys = (KEY*)calloc(E.key_count, sizeof(KEY));
    if (E.keys == NULL) {
        pb_close();
        return 0;
    }
    rd_discard = 1;
    apply_events();         /* the ones tagged 0 */
    ensure_key(0);
    if (prepass) {
        while (E.cur < E.log.frame_count) {
            step_frame(1);
            if (progress != NULL && E.cur >= next_report) {
                progress(E.cur, E.log.frame_count);
                next_report = E.cur + 600u;
            }
        }
        if (progress != NULL) {
            progress(E.log.frame_count, E.log.frame_count);
        }
    }
    rd_discard = saved_discard;
    if (prepass && E.mismatches > 0) {
        host_log("%s refused: the log does not re-simulate (%u mismatches)", src->tag, E.mismatches);
        pb_close();
        return 0;
    }
    if ((prepass || pb_start() > 0) && !pb_seek(pb_start())) {     /* opens at the fight */
        pb_close();
        return 0;
    }
    E.last_seek_ms = 0.0;
    host_log("%s opened (frames=%u events=%u keyframes=%u every %u frames, %.0f ms, %.1f MB in the snapshot pool, %.1f "
             "MB of address space more than before)", src->tag, E.log.frame_count, E.log.event_count, pb_keyframes(),
             E.interval, now_ms() - t0, (double)(savestate_pool_bytes() - pool0) / 1048576.0, used_mb() - used0);
    return 1;
}

int pb_active(void) {
    return E.active;
}

const PB_SOURCE* pb_source(void) {
    return E.active ? E.src : NULL;
}

const TRSESS* pb_log(void) {
    return E.active ? &E.log : NULL;
}

int pb_seek(uint32_t target) {
    uint32_t k;
    int saved_discard = rd_discard;
    double t0;

    if (!E.active) {
        return 0;
    }
    if (target > E.log.frame_count) {
        target = E.log.frame_count;
    }
    E.take_on = 0;
    t0 = now_ms();
    k = target > 0 ? (target - 1u) / E.interval : 0u;
    while (k > 0 && E.keys[k].st == NULL) {
        k--;
    }
    if (E.keys[k].st == NULL || !savestate_load(E.keys[k].st)) {
        return 0;
    }
    E.cur = k * E.interval;
    E.ev_next = E.keys[k].ev_next;
    E.chk_next = E.keys[k].chk_next;
    while (E.cur < target) {
        rd_discard = (E.cur + 1u == target) ? saved_discard : 1;
        step_frame(1);
    }
    rd_discard = saved_discard;
    sdl_audio_notify_rollback();
    E.last_seek_ms = now_ms() - t0;
    if (E.last_seek_ms > 1000.0) {
        host_log("%s slow seek to frame %u from keyframe %u: %.0f ms", E.src->tag, target, k, E.last_seek_ms);
    }
    return 1;
}

int pb_step(uint32_t live_p1, uint32_t live_p2) {
    if (!E.active) {
        return 0;
    }
    if (E.paused && !E.step_once) {
        return 0;
    }
    E.step_once = 0;
    if (E.take_on) {
        step_taken(live_p1, live_p2);
        return 1;
    }
    if (E.cur >= E.log.frame_count) {
        E.paused = 1;
        return 0;
    }
    step_frame(host_is_headless());
    return 1;
}

void pb_toggle_pause(void) {
    if (E.active) {
        E.paused = !E.paused;
    }
}

void pb_step_once(void) {
    if (E.active) {
        E.paused = 1;
        E.step_once = 1;
    }
}

int pb_paused(void) {
    return E.paused;
}

int pb_enter_takeover(int slot) {
    if (!E.active || (slot != 0 && slot != 1)) {
        return 0;
    }
    if (E.take_cp == NULL) {
        E.take_cp = savestate_alloc();
    }
    if (E.take_cp == NULL || !savestate_save(E.take_cp)) {
        return 0;
    }
    E.take_mark = (int32_t)E.cur;
    E.take_slot = slot;
    E.take_on = 1;
    E.paused = 0;
    host_log("%s takeover P%d at frame %u", E.src->tag, slot + 1, E.cur);
    return 1;
}

int pb_reset_takeover(void) {
    if (!E.active || E.take_mark < 0 || !savestate_load(E.take_cp)) {
        return 0;
    }
    sdl_audio_notify_rollback();
    E.cur = (uint32_t)E.take_mark;
    E.take_on = 1;
    E.paused = 0;
    return 1;
}

void pb_exit_takeover(void) {
    if (E.active && E.take_on) {
        pb_seek((uint32_t)E.take_mark);     /* the game is not where the log was: back to where it began */
    }
}

int pb_takeover(void) {
    return E.active && E.take_on ? E.take_slot : -1;
}

int32_t pb_takeover_mark(void) {
    return E.active ? E.take_mark : -1;
}

uint32_t pb_events_applied(void) {
    return E.ev_next;
}

uint32_t pb_start(void) {
    if (!E.active) {
        return 0;
    }
    return E.log.lead_in < E.log.frame_count ? E.log.lead_in : E.log.frame_count;
}

int pb_seek_shown(uint32_t frame) {
    return pb_seek(frame > pb_start() ? frame : pb_start());
}

uint32_t pb_cur(void) {
    return E.cur;
}

uint32_t pb_frame_count(void) {
    return E.log.frame_count;
}

uint32_t pb_mismatches(void) {
    return E.mismatches;
}

uint32_t pb_keyframes(void) {
    uint32_t i, n = 0;
    for (i = 0; i < E.key_count; i++) {
        n += E.keys[i].st != NULL;
    }
    return n;
}

uint32_t pb_interval(void) {
    return E.interval;
}

double pb_last_seek_ms(void) {
    return E.last_seek_ms;
}
