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
#include "savestate.h"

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
    /* the canonical boot's state before the match starts, kept for the session's later matches: one boot per session */
    SAVESTATE* ready;
    int ready_restarts;     /* host_restart_count() when it was taken */
    char ready_patch[32];
    int boots;              /* canonical boots done, for the check */
} V;

static void drop_ready(void) {
    if (V.ready != NULL) {
        savestate_free(V.ready);
        V.ready = NULL;
    }
}

/* the canonical state before the match's start: a boot the first time in a session, the kept snapshot after */
static int reach_ready(const char* id) {
    if (V.ready != NULL && V.ready_restarts == host_restart_count() && strcmp(V.ready_patch, id) == 0 &&
        savestate_load(V.ready)) {
        return 1;
    }
    drop_ready();
    if (!replay_boot_canonical_ready(id, CANON_TIME)) {
        return 0;
    }
    V.boots++;
    V.ready = savestate_alloc();
    if (V.ready != NULL && !savestate_save(V.ready)) {
        drop_ready();
    }
    V.ready_restarts = host_restart_count();
    snprintf(V.ready_patch, sizeof V.ready_patch, "%s", id);
    return 1;
}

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
    char dir[512], stamp[40], id[32];
    time_t now = time(NULL);
    struct tm when;     /* copied now: the boot's clock reuses localtime's buffer */
    uint32_t seed = (uint32_t)now * 2654435761u;
    struct tm* tm = localtime(&now);
    uint8_t carry[MVC2R_CARRY_MAX];
    uint32_t carry_len;

    snprintf(id, sizeof id, "%s", patch_dll_active_id());
    if (tm != NULL) {
        when = *tm;
    } else {
        memset(&when, 0, sizeof when);
    }
    /* the options and the versus record, from the game as it is, before the canonical start forgets them */
    carry_len = replay_carry_get(carry, sizeof carry);
    if (!reach_ready(id) || !replay_canonical_start(seed, MVC2R_START_CHAR_SELECT)) {
        host_log("versus: the canonical boot failed; local versus matches are not recorded");
        drop_ready();
        V.disabled = 1;
        return;
    }
    replay_carry_apply(carry, carry_len);
    snprintf(dir, sizeof dir, "%s", host_config_path("replays"));
    MKDIR(dir);
    strftime(stamp, sizeof stamp, "%Y-%m-%d_%H%M%S", &when);
    snprintf(V.path, sizeof V.path, "%s/local_%s.mvc2r", dir, stamp);
    replay_rec_begin(V.path, id, seed, CANON_TIME, MVC2R_START_CHAR_SELECT, 0, "LOCAL-P1", "LOCAL-P2", "P1", "P2",
                     0, 0);
    replay_rec_set_carry(carry, carry_len);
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
    if (V.seen_fight && mi.in_select) {
        finish();
    } else if (mi.has_home_mode && mi.home_mode != HOME_VERSUS_MODE) {
        finish();
        drop_ready();       /* the session is over: its next one boots again */
    }
}

void versus_rec_stop(void) {
    finish();
    drop_ready();
}

/* ---- check ---- */

/* P1 walks in and chains light to hard attacks at a P2 that does nothing, so that characters fall */
static uint16_t attack_input(int t) {
    int m = t % 40;
    uint32_t p = 0;
    if (m < 4) p = JVS_B1;
    else if (m >= 8 && m < 12) p = JVS_B4;
    else if (m >= 16 && m < 20) p = JVS_B2;
    else if (m >= 24 && m < 28) p = JVS_B5;
    else p = JVS_RIGHT;
    return net_pack_input(p);
}

static void run_frame(uint16_t p1, uint16_t p2) {
    HOST_INPUT in;
    memset(&in, 0, sizeof in);
    in.player[0] = net_unpack_input(p1);
    in.player[1] = net_unpack_input(p2);
    host_set_input(&in);
    versus_rec_before_frame();
    naomi_run_frame();
    versus_rec_after_frame();
}

/* one match from the select: the select's scripted picks, then the attack until the game is back at a select (the
   recorder has then closed the file); 0 if it never got there */
static int play_match(char* out_path, size_t cap, int* out_fought) {
    int f, fight_t = -1;
    MVC2_MATCH_INFO mi;
    for (f = 0; f < 12000; f++) {
        uint16_t p1 = 0, p2 = 0;
        int was_on;
        if (fight_t < 0 && get_info(&mi) && mi.in_fight) {
            fight_t = 0;
        }
        if (fight_t >= 0) {
            p1 = attack_input(fight_t++);
        } else {
            replay_scripted_match_inputs(f, &p1, &p2);     /* its picks, then the presses that finish the select */
        }
        was_on = V.on;
        run_frame(p1, p2);
        if (f == 0 && !V.on) {
            host_log("VERSUS_REC FAIL: the recorder did not start at the versus select");
            return 0;
        }
        if (was_on && V.on && f > 0) {
            snprintf(out_path, cap, "%s", V.path);
        }
        if (was_on && !V.on) {
            *out_fought = fight_t >= 0;
            host_log("VERSUS_REC: a match ended after %d frames (fight %d frames)", f + 1, fight_t);
            return 1;
        }
    }
    host_log("VERSUS_REC FAIL: the match did not end in %d frames", f);
    return 0;
}

static int resim(const char* path, uint32_t* out_kos, uint8_t* out_carry, uint32_t* out_carry_len) {
    MVC2R_FILE file;
    uint32_t i, mismatches;
    mvc2r_init(&file);
    if (!mvc2r_load(&file, path)) {
        host_log("VERSUS_REC FAIL: %s does not load", path);
        return 0;
    }
    *out_kos = 0;
    for (i = 0; i < file.chapter_count; i++) {
        *out_kos += file.chapters[i].kind == MVC2R_CH_KO;
    }
    memcpy(out_carry, file.carry, file.carry_len);
    *out_carry_len = file.carry_len;
    mvc2r_free(&file);
    if (!replay_session_open(path)) {
        host_log("VERSUS_REC FAIL: the recording %s does not open", path);
        return 0;
    }
    while (pb_cur() < pb_frame_count() && pb_step(0, 0)) {
    }
    mismatches = pb_mismatches();
    replay_session_close();
    if (mismatches != 0) {
        host_log("VERSUS_REC FAIL: %s does not re-simulate (%u mismatches)", path, mismatches);
        return 0;
    }
    return 1;
}

/* the record bytes of a carried state: side 0's wins, losses and draws, then side 1's (after the version and the
   options; see dc_match_get_carry) */
#define CARRY_REC(c, side, k) ((c)[1 + 64 + (side) * 5 + (k)])

/* a versus select reached without the canonical boot (as from the menu), with options and a record already set: the
   recorder boots canonically once, records two matches (the second from the kept snapshot, no boot), carries the
   round time and the record into both, and each file re-simulates with no mismatch */
int versus_rec_run_check_cli(void) {
    const HOST_PROGRAM* prog = board_program();
    MVC2_MATCH_INFO mi;
    int f, fought1 = 0, fought2 = 0, ok = 0;
    uint8_t live[MVC2R_CARRY_MAX], c1[MVC2R_CARRY_MAX], c2[MVC2R_CARRY_MAX];
    uint32_t live_len, c1_len = 0, c2_len = 0, kos1 = 0, kos2 = 0;
    char path1[600] = "", path2[600] = "";

    if (prog == NULL || prog->match == NULL) {
        host_log("VERSUS_REC FAIL: no match bridge (run the Dreamcast version)");
        return 1;
    }
    for (f = 0; f < 900 && !prog->match->is_ready(); f++) {     /* the game as it starts, not canonical */
        run_frame(0, 0);
    }
    prog->match->start_versus(0x5EEDu);
    for (f = 0; f < 120; f++) {
        HOST_INPUT in;
        memset(&in, 0, sizeof in);
        host_set_input(&in);
        naomi_run_frame();
    }
    if (!get_info(&mi) || !mi.has_home_mode || mi.home_mode != HOME_VERSUS_MODE || !mi.in_select || !mi.has_carry) {
        host_log("VERSUS_REC FAIL: not at a versus select (mode=%u select=%u carry=%u)", mi.home_mode, mi.in_select,
                 mi.has_carry);
        return 1;
    }
    /* as a player might have them: a 30-second round, and a record of 2 wins and 1 loss for side 0 */
    live_len = replay_carry_get(live, sizeof live);
    if (live_len < 1 + 64 + 10) {
        host_log("VERSUS_REC FAIL: the game gives no carried state (%u bytes)", live_len);
        return 1;
    }
    live[1 + 1] = 0;                    /* option_w.round_time: 30 seconds */
    CARRY_REC(live, 0, 0) = 2;
    CARRY_REC(live, 0, 1) = 1;
    CARRY_REC(live, 1, 0) = 1;
    CARRY_REC(live, 1, 1) = 2;
    replay_carry_apply(live, live_len);

    V.forced = 1;
    V.boots = 0;
    rd_discard = 1;
    if (play_match(path1, sizeof path1, &fought1) && play_match(path2, sizeof path2, &fought2)) {
        ok = 1;
    }
    versus_rec_stop();
    V.forced = 0;
    if (!ok) {
        return 1;
    }
    if (!fought1 || !fought2) {
        host_log("VERSUS_REC FAIL: a scripted match never reached the fight (%d %d)", fought1, fought2);
        return 1;
    }
    if (V.boots != 1) {
        host_log("VERSUS_REC FAIL: %d canonical boots for two matches (want 1)", V.boots);
        return 1;
    }
    if (!resim(path1, &kos1, c1, &c1_len) || !resim(path2, &kos2, c2, &c2_len)) {
        return 1;
    }
    if (c1_len != live_len || c1[2] != 0 || CARRY_REC(c1, 0, 0) != 2 || CARRY_REC(c1, 0, 1) != 1) {
        host_log("VERSUS_REC FAIL: the first file does not carry the options and the record (len=%u time=%u rec=%u-%u)",
                 c1_len, c1_len > 2 ? c1[2] : 0, CARRY_REC(c1, 0, 0), CARRY_REC(c1, 0, 1));
        return 1;
    }
    /* the second starts from the first's record and its result: one more win, loss or draw for each side */
    if (c2_len != live_len || c2[2] != 0 ||
        CARRY_REC(c2, 0, 0) + CARRY_REC(c2, 0, 1) + CARRY_REC(c2, 0, 2) != 4 ||
        CARRY_REC(c2, 1, 0) + CARRY_REC(c2, 1, 1) + CARRY_REC(c2, 1, 2) != 4) {
        host_log("VERSUS_REC FAIL: the second file's record is not the first's plus its result "
                 "(P1 %u-%u-%u, P2 %u-%u-%u)", CARRY_REC(c2, 0, 0), CARRY_REC(c2, 0, 1), CARRY_REC(c2, 0, 2),
                 CARRY_REC(c2, 1, 0), CARRY_REC(c2, 1, 1), CARRY_REC(c2, 1, 2));
        return 1;
    }
    host_log("VERSUS_REC: KO chapters %u and %u; second match's record P1 %u-%u-%u", kos1, kos2, CARRY_REC(c2, 0, 0),
             CARRY_REC(c2, 0, 1), CARRY_REC(c2, 0, 2));
    if (kos1 + kos2 == 0) {
        host_log("VERSUS_REC FAIL: no KO was captured in either match");
        return 1;
    }
    remove(path1);
    remove(path2);
    host_log("VERSUS_REC PASS (one boot for two matches, options and record carried, KOs captured, both re-simulate)");
    return 0;
}
