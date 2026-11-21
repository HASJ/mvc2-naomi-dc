/*
 * training_play.c  Playback of a .mvc2t training session on the shared playback engine (net/playback.c)
 *
 * What is the training session's own: it opens on the build and character data it was recorded on, runs once
 * through (the engine's prepass) and is refused if it does not re-simulate; its save, load and reset events; its
 * chapters and notes in the shared list (net/playback_marks.c); its keys and HUD bar.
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
#include "playback_marks.h"
#include "menu_sdl.h"
#include "naomi_host.h"
#include "savestate.h"
#include "sdl_front.h"
#include "utf8.h"

extern void sdl_audio_notify_rollback(void);

#define COLOR_CHAPTER 0xFFE0E6F0u
#define COLOR_NOTE    0xFFFFD040u

static char play_path[TRSESS_SRC_PATH_LEN];     /* the file being played, as it was given */
static char play_msg[48];
static uint64_t play_msg_until;

static uint64_t take_hint_until;     /* the takeover's keys are shown for a while after it begins */

static void say(const char* msg) {
    snprintf(play_msg, sizeof play_msg, "%s", msg);
    play_msg_until = (uint64_t)SDL_GetTicks() + 2000u;
}

static struct {
    SAVESTATE** saves;      /* per event: the snapshot a SAVE took */
    int32_t* load_src;      /* per event: for a LOAD, the SAVE event whose snapshot it restores, else -1 */
    uint32_t event_count;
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
    memset(&P, 0, sizeof P);
    pbm_clear();
    tra_unmount();      /* the archive stays mounted while a session plays: every seek runs it again */
}

static const PB_SOURCE session_src = { "PLAY", TRPLAY_KEYFRAME_INTERVAL, TRSESS_CHECK_INTERVAL, trsess_hash,
                                       apply_event, NULL, on_close, 1 };
static void take_rec_stop(void);

int trplay_active(void) {
    return pb_source() == &session_src;
}

void trplay_close(void) {
    take_rec_stop();
    if (trplay_active()) {
        pb_close();
    }
}

static const char* kind_name(uint8_t kind) {
    return kind == TRSESS_CH_LOAD ? "LOAD" : (kind == TRSESS_CH_RESET ? "RESET" : "IDLE");
}

/* the session's chapters and notes for the shared list */
static void set_marks(const TRSESS* s) {
    uint32_t i, n = 0;
    PB_MARK* m = (PB_MARK*)calloc(s->chapter_count + s->bookmark_count + 1u, sizeof(PB_MARK));

    if (m == NULL) {
        return;
    }
    for (i = 0; i < s->chapter_count; i++, n++) {
        m[n].frame = s->chapters[i].frame;
        m[n].chapter = 1;
        m[n].color = COLOR_CHAPTER;
        snprintf(m[n].label, sizeof m[n].label, "%s", kind_name(s->chapters[i].kind));
    }
    for (i = 0; i < s->bookmark_count; i++, n++) {
        const char* t = s->bookmarks[i].text;
        m[n].frame = s->bookmarks[i].frame;
        m[n].color = COLOR_NOTE;
        if (t[0] == 0) {
            t = "(no text)";
        }
        snprintf(m[n].label, sizeof m[n].label, "NOTE %.*s", (int)utf8_prefix(t, 28), t);
        utf8_drop_partial(m[n].label);
    }
    pbm_set(m, n);      /* sorted by frame there; a chapter comes before a note at the same frame */
    free(m);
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
    trsess_set_boot_progress(progress);     /* a derived session runs its source first */
    if (!trsess_boot(&s)) {     /* mounts the session's character data; on_close unmounts it */
        trsess_set_boot_progress(NULL);
        host_log("PLAY cannot boot %s", path);
        trsess_free(&s);
        return 0;
    }
    trsess_set_boot_progress(NULL);
    memset(&P, 0, sizeof P);
    P.event_count = s.event_count;
    P.saves = (SAVESTATE**)calloc(s.event_count + 1u, sizeof(SAVESTATE*));
    P.load_src = (int32_t*)calloc(s.event_count + 1u, sizeof(int32_t));
    if (P.saves == NULL || P.load_src == NULL) {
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
    set_marks(&s);
    /* the engine takes the log; a session that does not re-simulate is refused, and on_close cleans up */
    if (!pb_open(&s, &session_src, 1, progress)) {
        trsess_free(&s);
        host_log("PLAY refused %s: it does not re-simulate", path);
        return 0;
    }
    snprintf(play_path, sizeof play_path, "%s", path);
    host_log("PLAY opened %s (chapters=%u notes=%u)", path, pb_log()->chapter_count, pb_log()->bookmark_count);
    return 1;
}

/* the frame shown as a point of the session being played; 0 if it has no file path that fits */
static int point_here(TRSESS_POINT* at) {
    const TRSESS* log = pb_log();

    if (log == NULL || strlen(play_path) >= sizeof at->path - 1u) {
        return 0;
    }
    memset(at, 0, sizeof *at);
    snprintf(at->path, sizeof at->path, "%s", play_path);
    at->frame = pb_cur();
    at->events = pb_events_applied();
    at->hash = trsess_hash();
    memcpy(at->build_id, log->build_id, sizeof at->build_id);
    memcpy(at->disc_id, log->disc_id, sizeof at->disc_id);
    at->dll_hash = log->dll_hash;
    at->seed = log->seed;
    at->timestamp_utc = log->timestamp_utc;
    at->start_mode = log->start_mode;
    return 1;
}

/* A takeover is recorded as a session derived from the point it began at, so that Home can keep it: the recorder runs
   while it lasts (the engine feeds it), F7 starts the recording again, and leaving the takeover drops it. A takeover
   whose side was switched began off the log and cannot be kept */
static int take_rec;
static TRSESS_POINT take_from;

static void take_rec_stop(void) {
    if (take_rec) {
        trsess_rec_finish(NULL);
        take_rec = 0;
    }
}

static void take_rec_start(void) {
    take_rec_stop();
    if (!trsess_rec_active() && trsess_rec_begin_derived(&take_from)) {
        take_rec = 1;
    }
}

/* after any key: a takeover that ended (a seek, F5/F6 again) is not kept */
static void take_rec_sync(void) {
    if (take_rec && pb_takeover() < 0) {
        take_rec_stop();
    }
}

static void keep_takeover(void) {
    char msg[48];
    int side = pb_takeover();

    if (!take_rec) {
        say("THIS TAKEOVER CANNOT BE KEPT");
        return;
    }
    take_rec = 0;       /* the recording is the live session's now */
    pb_close();
    if (!trsess_live_adopt()) {
        training_toast("TAKEOVER NOT RECORDED");
        return;
    }
    snprintf(msg, sizeof msg, "TAKEOVER KEPT: LIVE TRAINING");
    host_log("PLAY kept the takeover of P%d from frame %u as live training", side + 1, take_from.frame);
    training_toast(msg);
}

/* the frame shown, into the selected save slot, as that point of the session: loading it in live training continues
   the session from there as a derived session */
static void copy_frame(void) {
    TRSESS_POINT at;
    char msg[48];
    int slot = training_selected_slot();

    if (pb_takeover() >= 0) {
        say("LEAVE TAKEOVER TO COPY");      /* the game is not on the log */
        return;
    }
    if (!point_here(&at)) {
        say("PATH TOO LONG TO COPY");
        return;
    }
    if (training_slot_copy(slot, &at)) {
        snprintf(msg, sizeof msg, "COPIED TO SLOT %d", slot + 1);
        host_log("PLAY copied frame %u (%u events) of %s to slot %d", at.frame, at.events, play_path, slot + 1);
    } else {
        snprintf(msg, sizeof msg, "COPY FAILED");
    }
    say(msg);
}

/* leaves playback for live training at the selected slot: the slot loads there and a derived session records */
static void train_from_slot(void) {
    int slot = training_selected_slot(), rc;
    char msg[48];

    if (!training_slot_used(slot)) {
        snprintf(msg, sizeof msg, "SLOT %d EMPTY: INSERT COPIES", slot + 1);
        say(msg);
        return;
    }
    pb_close();     /* the game stays where it is shown, and the slot puts it at its own point */
    rc = training_slot_load(slot);
    if (rc == TR_LOAD_DERIVED) {
        snprintf(msg, sizeof msg, "TRAINING FROM SLOT %d", slot + 1);
    } else if (rc == TR_LOAD_OK) {
        snprintf(msg, sizeof msg, "LOADED %d: NOT RECORDED", slot + 1);
    } else {
        snprintf(msg, sizeof msg, "LOAD %d FAILED", slot + 1);
    }
    host_log("PLAY left for live training at slot %d (load %d)", slot + 1, rc);
    training_toast(msg);
}

static int play_key(int scancode);

int trplay_key(int scancode) {
    int used;

    if (!trplay_active()) {
        return 0;
    }
    used = play_key(scancode);
    take_rec_sync();
    return used;
}

/* the keys a takeover keeps: leave or switch it, start it again, keep it */
static int takeover_key(int scancode) {
    return scancode == SDL_SCANCODE_F5 || scancode == SDL_SCANCODE_F6 || scancode == SDL_SCANCODE_F7 ||
           scancode == SDL_SCANCODE_HOME;
}

/* a speed or direction key plays at it, from a pause too (the end of the session pauses) */
static void play_on(void) {
    if (pb_paused()) {
        pb_toggle_pause();
    }
}

static int play_key(int scancode) {
    int m, was;
    uint32_t cur = pb_cur();

    if (pb_takeover() >= 0 && !takeover_key(scancode)) {
        return 0;       /* the playback keys wait until F5/F6 leaves it; the arrows and the rest are the game's */
    }
    switch (scancode) {
    case SDL_SCANCODE_SPACE:
    case SDL_SCANCODE_P:
        pb_toggle_pause();
        return 1;
    case SDL_SCANCODE_PERIOD:
        pb_step_once();
        return 1;
    case SDL_SCANCODE_COMMA:
        pb_step_back();
        return 1;
    case SDL_SCANCODE_MINUS:
    case SDL_SCANCODE_EQUALS:
        pb_rate_step(scancode == SDL_SCANCODE_EQUALS ? 1 : -1);
        play_on();
        return 1;
    case SDL_SCANCODE_0:
        pb_set_rate(100);
        pb_set_rewind(0);
        play_on();
        return 1;
    case SDL_SCANCODE_BACKSPACE:
        pb_set_rewind(!pb_rewinding());
        play_on();
        return 1;
    case SDL_SCANCODE_F5:
    case SDL_SCANCODE_F6:
        m = scancode == SDL_SCANCODE_F5 ? 0 : 1;
        was = pb_takeover();
        take_hint_until = (uint64_t)SDL_GetTicks() + 3000u;
        if (was == m) {
            pb_exit_takeover();
        } else if (was >= 0) {
            take_rec_stop();        /* switched sides: this takeover began off the log */
            pb_enter_takeover(m);
        } else if (point_here(&take_from) && pb_enter_takeover(m)) {
            take_rec_start();
        } else {
            pb_enter_takeover(m);
        }
        return 1;
    case SDL_SCANCODE_F7:
        if (pb_reset_takeover() && take_rec) {
            take_rec_start();       /* back where it began: the recording too */
        }
        return 1;
    case SDL_SCANCODE_INSERT:
        copy_frame();
        return 1;
    case SDL_SCANCODE_HOME:
        if (pb_takeover() >= 0) {
            keep_takeover();
        } else {
            train_from_slot();
        }
        return 1;
    case SDL_SCANCODE_LEFT:
        pb_seek_shown(cur > 60u ? cur - 60u : 0u);
        return 1;
    case SDL_SCANCODE_RIGHT:
        pb_seek_shown(cur + 60u);
        return 1;
    case SDL_SCANCODE_UP:
        return pbm_action(PBM_UP) || 1;
    case SDL_SCANCODE_DOWN:
        return pbm_action(PBM_DOWN) || 1;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
        return pbm_action(PBM_JUMP) || 1;
    case SDL_SCANCODE_PAGEUP:
        return pbm_action(PBM_PREV) || 1;
    case SDL_SCANCODE_PAGEDOWN:
        return pbm_action(PBM_NEXT) || 1;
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
        { "copy", SDL_SCANCODE_INSERT }, { "train", SDL_SCANCODE_HOME }, { "back", SDL_SCANCODE_COMMA },
        { "slower", SDL_SCANCODE_MINUS }, { "faster", SDL_SCANCODE_EQUALS }, { "normal", SDL_SCANCODE_0 },
        { "rewind", SDL_SCANCODE_BACKSPACE },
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

/* ---- HUD ---- */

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

int trplay_has_hud(void) {
    return trplay_active();
}

void trplay_draw_hud(uint32_t* argb, int w, int h) {
    char line[128];
    /* shown from the fight's first frame: the lead-in before it is never on screen */
    uint32_t nth = 0, total = 0, start = pb_start(), cur = pb_cur() - start, frames = pb_frame_count() - start;
    int bar_x = 12, bar_w = w - 24, ch;

    if (!trplay_active() || argb == NULL || w <= 0 || h <= 0) {
        return;
    }
    if (pb_takeover() >= 0) {
        /* the game is the player's: the playback's bar, keys and list are hidden, and a tag under the timer says
           which side is taken; for a while after it begins, and with a message, the takeover's keys too */
        uint64_t now = (uint64_t)SDL_GetTicks();
        int tw;
        snprintf(line, sizeof line, "TAKEOVER P%d", pb_takeover() + 1);
        tw = menu_text_width(line, 1);
        fill(argb, w, h, (w - tw) / 2 - 4, 66, tw + 8, 12, 0xA00C1222u);
        text(argb, w, h, (w - tw) / 2, 68, line, 0xFFFFD040u);
        if (now < take_hint_until || (play_msg[0] != 0 && now < play_msg_until)) {
            snprintf(line, sizeof line, "F%d LEAVE  F7 RESTART  HOME KEEP", pb_takeover() == 0 ? 5 : 6);
            if (play_msg[0] != 0 && now < play_msg_until) {
                snprintf(line, sizeof line, "%s", play_msg);
            }
            tw = menu_text_width(line, 1);
            fill(argb, w, h, (w - tw) / 2 - 4, 80, tw + 8, 12, 0xA00C1222u);
            text(argb, w, h, (w - tw) / 2, 82, line, 0xFFB0B8C8u);
        }
        return;
    }
    ch = pbm_chapter_at(pb_cur(), &nth, &total);
    fill(argb, w, h, 6, h - 60, w - 12, 54, 0xD00C1222u);
    fill(argb, w, h, bar_x, h - 52, bar_w, 6, 0xFF28344Cu);
    if (frames > 0) {
        fill(argb, w, h, bar_x, h - 52, (int)((uint64_t)(cur < frames ? cur : frames) * (uint64_t)bar_w / frames), 6,
             0xFF40C0E0u);
        pbm_draw_ticks(argb, w, h, bar_x, h - 52, bar_w, frames);
    }
    snprintf(line, sizeof line, "%u:%02u / %u:%02u  F%u  %s", cur / 3600u, (cur / 60u) % 60u, frames / 3600u,
             (frames / 60u) % 60u, cur, pb_paused() ? "PAUSED" : (pb_rewinding() ? "REWIND" : "PLAYING"));
    if (pb_rate() != 100) {
        size_t n = strlen(line);
        if (pb_rate() > 100) {
            snprintf(line + n, sizeof line - n, " %dX", pb_rate() / 100);
        } else {
            snprintf(line + n, sizeof line - n, " %d%%", pb_rate());
        }
    }
    if (pb_mismatches() > 0) {
        size_t n = strlen(line);
        snprintf(line + n, sizeof line - n, "  DESYNC");
    }
    if (ch >= 0) {
        size_t n = strlen(line);
        snprintf(line + n, sizeof line - n, "  CH %u/%u %s", nth, total, pbm_get((uint32_t)ch)->label);
    }
    if (play_msg[0] != 0 && (uint64_t)SDL_GetTicks() < play_msg_until) {
        size_t n = strlen(line);
        snprintf(line + n, sizeof line - n, "  %s", play_msg);
    }
    text(argb, w, h, 12, h - 42, line, pb_mismatches() > 0 ? 0xFFFF6060u : 0xFFFFFFFFu);
    text(argb, w, h, 12, h - 30, "SPACE PAUSE  ,/. FRAME BACK/ON  -/= SLOWER/FASTER  0 NORMAL  BKSP REWIND  L/R 1S",
         0xFFB0B8C8u);
    text(argb, w, h, 12, h - 18, "UP/DN LIST  ENTER JUMP  PGUP/PGDN PREV/NEXT  F5/F6 TAKE OVER  INS COPY  HOME TRAIN",
         0xFFB0B8C8u);
    pbm_draw_list(argb, w, h, "CHAPTERS AND NOTES");
}
