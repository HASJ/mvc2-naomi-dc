/*
 * versus_rec.c  Recording of local versus matches started from the game's own menu (see versus_rec.h)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MKDIR(p) mkdir(p, 0777)
#endif

#include "versus_rec.h"
#include "replay.h"
#include "playback.h"
#include "ggpo_glue.h"
#include "training_rec.h"
#include "mvc2_match_api.h"
#include "naomi_host.h"
#include "naomi_input.h"
#include "patch_dll.h"
#include "rd.h"

#define HOME_VERSUS_MODE 1u     /* HOME_VERSUS in include/system.h */
#define CANON_TIME 946684800LL

static struct {
    int on;                 /* a match is being recorded */
    int disabled;           /* the canonical boot failed once: leave the menu's versus alone */
    int forced;             /* the check runs it in a headless run */
    int seen_fight;
    uint32_t frame;
    uint16_t p1, p2;        /* this frame's input, as the game reads it */
    char path[600];
} V;

int versus_rec_active(void) {
    return V.on;
}

static int get_info(MVC2_MATCH_INFO* mi) {
    const HOST_PROGRAM* prog = board_program();
    if (prog == NULL || prog->match == NULL) {
        return 0;
    }
    memset(mi, 0, sizeof *mi);      /* an older patch fills less of it */
    prog->match->get_info(mi);
    return mi->ready;
}

static int allowed(void) {
    if (V.disabled || ggpo_glue_is_active() || pb_active() || trsess_rec_active()) {
        return 0;
    }
    return V.forced || !host_is_headless() || getenv("MVC2_RECORD_LOCAL") != NULL;
}

static void start(void) {
    char dir[512], stamp[40];
    time_t now = time(NULL);
    struct tm when;     /* copied now: the boot's clock reuses localtime's buffer */
    uint32_t seed = (uint32_t)now * 2654435761u;
    const char* id = patch_dll_active_id();
    struct tm* tm = localtime(&now);

    if (tm != NULL) {
        when = *tm;
    } else {
        memset(&when, 0, sizeof when);
    }
    if (!replay_boot_canonical_match(id, seed, CANON_TIME, MVC2R_START_CHAR_SELECT)) {
        host_log("versus: the canonical boot failed; local versus matches are not recorded");
        V.disabled = 1;
        return;
    }
    snprintf(dir, sizeof dir, "%s", host_config_path("replays"));
    MKDIR(dir);
    strftime(stamp, sizeof stamp, "%Y-%m-%d_%H%M%S", &when);
    snprintf(V.path, sizeof V.path, "%s/local_%s.mvc2r", dir, stamp);
    replay_rec_begin(V.path, id, seed, CANON_TIME, MVC2R_START_CHAR_SELECT, 0, "LOCAL-P1", "LOCAL-P2", "P1", "P2",
                     0, 0);
    V.on = 1;
    V.seen_fight = 0;
    V.frame = 0;
    host_log("versus: recording %s", V.path);
}

static void finish(void) {
    if (!V.on) {
        return;
    }
    V.on = 0;
    if (V.seen_fight) {
        replay_rec_finish_and_save();
    } else {
        replay_rec_discard();       /* left the select without a fight: nothing worth keeping */
        host_log("versus: no fight in %s; not kept", V.path);
    }
}

void versus_rec_before_frame(void) {
    MVC2_MATCH_INFO mi;
    const HOST_INPUT* in;

    if (!V.on) {
        if (!allowed() || !get_info(&mi) || !mi.has_home_mode || mi.home_mode != HOME_VERSUS_MODE ||
            !mi.in_select) {
            return;
        }
        host_log("versus: a versus select (mode=%u r0=%u r1=%u vs=%u ready=%u)", mi.home_mode, mi.routine_0, mi.routine_1,
                 mi.vs_st, mi.ready);
        start();
        if (!V.on) {
            return;
        }
    }
    in = host_input();
    V.p1 = net_pack_input(in->player[0]);
    V.p2 = net_pack_input(in->player[1]);
}

void versus_rec_after_frame(void) {
    MVC2_MATCH_INFO mi;

    if (!V.on) {
        return;
    }
    replay_rec_push_frame(V.p1, V.p2, 0);
    V.frame++;
    replay_rec_note_live(V.frame);
    if (!get_info(&mi)) {
        finish();
        return;
    }
    if (mi.in_fight) {
        V.seen_fight = 1;
    }
    /* back at the select after a fight, or out of versus: this match is over */
    if ((V.seen_fight && mi.in_select) || (mi.has_home_mode && mi.home_mode != HOME_VERSUS_MODE)) {
        finish();
    }
}

void versus_rec_stop(void) {
    finish();
}

/* ---- check ---- */

/* a versus select reached without the canonical boot (as from the menu): the recorder boots canonically, records a
   scripted match, keeps it, and the file re-simulates with no mismatch */
int versus_rec_run_check_cli(void) {
    const HOST_PROGRAM* prog = board_program();
    MVC2_MATCH_INFO mi;
    int f, fought = 0;
    uint32_t mismatches;
    char path[600];

    if (prog == NULL || prog->match == NULL) {
        host_log("VERSUS_REC FAIL: no match bridge (run the Dreamcast version)");
        return 1;
    }
    for (f = 0; f < 900 && !prog->match->is_ready(); f++) {     /* the game as it starts, not canonical */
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
    if (!get_info(&mi) || !mi.has_home_mode || mi.home_mode != HOME_VERSUS_MODE || !mi.in_select) {
        host_log("VERSUS_REC FAIL: not at a versus select (mode=%u select=%u)", mi.home_mode, mi.in_select);
        return 1;
    }
    V.forced = 1;
    rd_discard = 1;
    for (f = 0; f < 1500; f++) {
        HOST_INPUT in;
        uint16_t p1, p2;
        replay_scripted_match_inputs(f, &p1, &p2);
        memset(&in, 0, sizeof in);
        in.player[0] = net_unpack_input(p1);
        in.player[1] = net_unpack_input(p2);
        host_set_input(&in);
        versus_rec_before_frame();
        if (f == 0 && !V.on) {
            V.forced = 0;
            host_log("VERSUS_REC FAIL: the recorder did not start at the versus select");
            return 1;
        }
        naomi_run_frame();
        versus_rec_after_frame();
        fought |= V.seen_fight;
    }
    snprintf(path, sizeof path, "%s", V.path);
    versus_rec_stop();
    V.forced = 0;
    if (!fought) {
        host_log("VERSUS_REC FAIL: the scripted match never reached the fight");
        return 1;
    }
    if (!replay_session_open(path)) {
        host_log("VERSUS_REC FAIL: the recording %s does not open", path);
        return 1;
    }
    while (pb_cur() < pb_frame_count() && pb_step(0, 0)) {
    }
    mismatches = pb_mismatches();
    replay_session_close();
    if (mismatches != 0) {
        host_log("VERSUS_REC FAIL: the recording does not re-simulate (%u mismatches)", mismatches);
        return 1;
    }
    remove(path);
    host_log("VERSUS_REC PASS (recorded from a non-canonical versus select, re-simulated exactly)");
    return 0;
}
