/*
 * training_dummy_rec_check.c  Headless self-test for the dummy's recordings (run by --dummy-check)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "training.h"
#include "training_dummy.h"
#include "training_dummy_rec.h"
#include "naomi_host.h"
#include "naomi_input.h"
#include "rd.h"
#include "savestate.h"
#include "sdl_front.h"

extern void sdl_audio_step_silent(void);

#define RC_TMP "dummy_rec_check.tmp.mvc2d"
#define RC_N_NML_ATCK 20
#define RC_N_SPECIAL 21
#define RC_N_SUPER 29

static MVC2_TRAINING_SNAPSHOT rc_snap;
static MVC2_TR_DUMMY_INFO rc_info;

static int rc_fail(const char* name, const char* why) {
    host_log("DUMMY_REC_CHECK FAIL %s: %s", name, why);
    remove(RC_TMP);
    return 1;
}

/* one frame the way the main loop runs it: tick, the dummy's inputs, then the game */
static void rc_frame(uint32_t p1, uint32_t p2, HOST_INPUT* out_in) {
    HOST_INPUT in;
    memset(&in, 0, sizeof in);
    in.player[0] = p1;
    in.player[1] = p2;
    training_tick();
    training_dummy_tick();
    training_dummy_apply_p2_input(&in);
    host_set_input(&in);
    naomi_run_frame();
    sdl_audio_step_silent();
    if (out_in != NULL) {
        *out_in = in;
    }
}

/* the hook's side of a frame only, with the game not advancing: for the logic of the modes */
static void rc_tick_only(uint32_t p1, uint32_t p2, HOST_INPUT* out_in) {
    HOST_INPUT in;
    const MVC2_TRAINING_API* api = training_api();
    if (api != NULL) {
        api->get_snapshot(&rc_snap);
        api->get_dummy_info(&rc_info);
    }
    memset(&in, 0, sizeof in);
    in.player[0] = p1;
    in.player[1] = p2;
    training_dummy_tick();
    training_dummy_apply_p2_input(&in);
    if (out_in != NULL) {
        *out_in = in;
    }
}

static int rc_boot(const HOST_PROGRAM* prog) {
    int boot = 0, k, f;
    const MVC2_TRAINING_API* api;

    if (prog == NULL || prog->match == NULL || prog->training == NULL) {
        host_log("DUMMY_REC_CHECK FAIL boot: no match or training API");
        return 0;
    }
    api = prog->training;
    rd_discard = 1;
    while (!prog->match->is_ready() && boot < 600) {
        rc_frame(0, 0, NULL);
        boot++;
    }
    for (k = 0; k < 10; k++) {
        rc_frame(0, 0, NULL);
    }
    dc_vmu_set_netplay_lock(1);
    host_set_netplay_canonical(1);
    host_clock_set_override(1, 946684800LL);
    prog->match->start_training();
    savestate_reset_pools();
    for (f = 0; f < 3000 && api->state() != MVC2_TRAINING_FIGHT; f++) {
        rc_frame((f % 30) < 2 ? JVS_B1 : 0u, 0u, NULL);
    }
    if (api->state() != MVC2_TRAINING_FIGHT) {
        host_log("DUMMY_REC_CHECK FAIL boot: did not reach the fight");
        return 0;
    }
    training_tick();
    return 1;
}

static int rc_reset(const MVC2_TRAINING_API* api, int place) {
    int f;
    api->request_reset(place, 0);
    training_run_pending_reset();
    for (f = 0; f < 30; f++) {
        rc_frame(0, 0, NULL);
    }
    return api->state() == MVC2_TRAINING_FIGHT && api->reset_pending() == 0;
}

static int rc_files(void) {
    uint32_t fr[10];
    uint8_t* buf;
    FILE* f;
    long size;
    int i;
    char path[64];

    for (i = 0; i < 10; i++) {
        fr[i] = (i & 1) ? (JVS_RIGHT | JVS_B1) : (JVS_DOWN | HOST_DASH);
    }
    training_dummy_rec_slot_clear(2);
    if (!training_dummy_rec_slot_set(2, fr, 10) || training_dummy_rec_slot_frames(2) != 10) {
        return rc_fail("files", "slot_set failed");
    }
    if (training_dummy_rec_slot_set(2, fr, TDREC_MAX_FRAMES + 1) || training_dummy_rec_slot_frames(2) != 10) {
        return rc_fail("files", "an over-long slot_set was taken");
    }
    if (!training_dummy_rec_export_to(2, RC_TMP)) {
        return rc_fail("files", "export_to failed");
    }
    training_dummy_rec_slot_clear(2);
    if (!training_dummy_rec_import_from(2, RC_TMP) || training_dummy_rec_slot_frames(2) != 10 ||
        training_dummy_rec_slot_frame(2, 1) != (uint32_t)(JVS_RIGHT | JVS_B1) ||
        training_dummy_rec_slot_frame(2, 0) != (uint32_t)(JVS_DOWN | HOST_DASH)) {
        return rc_fail("files", "round trip differs");
    }
    f = fopen(RC_TMP, "rb");
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (uint8_t*)malloc((size_t)size);
    if (buf == NULL || fread(buf, 1, (size_t)size, f) != (size_t)size) {
        fclose(f);
        free(buf);
        return rc_fail("files", "reread failed");
    }
    fclose(f);
    {
        /* a bad magic, a bad version, a count past the limit, a cut file, a flipped bit and a longer file */
        int variant;
        for (variant = 0; variant < 6; variant++) {
            size_t n = (size_t)size;
            uint8_t* t = (uint8_t*)malloc(n + 8u);
            FILE* o;
            memcpy(t, buf, n);
            if (variant == 0) { t[0] = 'X'; }
            if (variant == 1) { t[8] = 9; }
            if (variant == 2) { t[12] = 0x11; t[13] = 0x0E; }       /* 3601 */
            if (variant == 3) { n -= 3u; }
            if (variant == 4) { t[20] ^= 0x04; }
            if (variant == 5) { memset(t + n, 0, 8); n += 8u; }
            o = fopen(RC_TMP, "wb");
            fwrite(t, 1, n, o);
            fclose(o);
            free(t);
            if (training_dummy_rec_import_from(2, RC_TMP) || training_dummy_rec_slot_frames(2) != 10) {
                free(buf);
                return rc_fail("files", "a damaged file was taken, or changed the slot");
            }
        }
    }
    free(buf);
    remove(RC_TMP);
    if (!training_dummy_rec_slot_path(0, "scratch", path, sizeof path) || strcmp(path, "scratch/slot_1.mvc2d") != 0 ||
        !training_dummy_rec_slot_path(7, NULL, path, sizeof path) || strcmp(path, "recordings/slot_8.mvc2d") != 0) {
        return rc_fail("files", "slot paths");
    }
    training_dummy_rec_slot_clear(2);
    host_log("DUMMY_REC_CHECK PASS files");
    return 0;
}

static int rc_modes(void) {
    uint32_t one[4] = { JVS_B1, 0, 0, JVS_B2 };
    uint32_t lead[6] = { 0, 0, 0, JVS_DOWN, 0, 0 };
    int i, counts[TDREC_SLOTS];
    HOST_INPUT in;
    int dummy_side;

    for (i = 0; i < TDREC_SLOTS; i++) {
        training_dummy_rec_slot_clear(i);
        training_dummy_rec_set_weight(i, 1);
    }
    training_dummy_rec_set_opt(TDREC_OPT_TRIGGER, TDREC_TRIG_MANUAL);
    training_dummy_rec_set_opt(TDREC_OPT_SLOT, 0);
    training_dummy_rec_slot_set(0, one, 4);
    training_dummy_rec_slot_set(1, lead, 6);
    training_dummy_rec_slot_set(3, one, 2);

    /* ONCE: four frames, then idle again */
    training_dummy_rec_set_opt(TDREC_OPT_MODE, TDREC_MODE_ONCE);
    training_dummy_rec_set_opt(TDREC_OPT_TIMING, TDREC_TIMING_AS_RECORDED);
    rc_tick_only(0, 0, &in);
    dummy_side = rc_info.dummy_side;
    (void)dummy_side;
    if (!training_dummy_rec_play() || training_dummy_rec_state() != TDREC_PLAYING) {
        return rc_fail("modes", "play did not start");
    }
    for (i = 0; i < 4; i++) {
        rc_tick_only(0, 0, &in);
    }
    if (training_dummy_rec_state() != TDREC_IDLE) {
        return rc_fail("modes", "ONCE did not end after its frames");
    }
    /* LOOP: still playing after three passes */
    training_dummy_rec_set_opt(TDREC_OPT_MODE, TDREC_MODE_LOOP);
    training_dummy_rec_play();
    for (i = 0; i < 13; i++) {
        rc_tick_only(0, 0, &in);
    }
    if (training_dummy_rec_state() != TDREC_PLAYING) {
        return rc_fail("modes", "LOOP ended");
    }
    training_dummy_rec_stop();
    if (training_dummy_rec_state() != TDREC_IDLE) {
        return rc_fail("modes", "stop did not end the loop");
    }
    /* timing: INSTANT starts on the first input, AS_RECORDED on the lead-in */
    training_dummy_rec_set_opt(TDREC_OPT_MODE, TDREC_MODE_ONCE);
    training_dummy_rec_set_opt(TDREC_OPT_SLOT, 1);
    training_dummy_rec_set_opt(TDREC_OPT_TIMING, TDREC_TIMING_INSTANT);
    training_dummy_rec_play();
    rc_tick_only(0, 0, &in);
    if (!(in.player[rc_info.dummy_side] & JVS_DOWN)) {
        return rc_fail("modes", "INSTANT did not start on the first input");
    }
    for (i = 0; i < 2; i++) {
        rc_tick_only(0, 0, &in);
    }
    if (training_dummy_rec_state() != TDREC_IDLE) {
        return rc_fail("modes", "INSTANT kept the lead-in's length");
    }
    training_dummy_rec_set_opt(TDREC_OPT_TIMING, TDREC_TIMING_AS_RECORDED);
    training_dummy_rec_play();
    rc_tick_only(0, 0, &in);
    if (in.player[rc_info.dummy_side] & JVS_DOWN) {
        return rc_fail("modes", "AS_RECORDED skipped the lead-in");
    }
    training_dummy_rec_stop();
    /* an all-neutral slot plays nothing under INSTANT */
    {
        uint32_t zero[5] = { 0, 0, 0, 0, 0 };
        training_dummy_rec_slot_set(4, zero, 5);
        training_dummy_rec_set_opt(TDREC_OPT_SLOT, 4);
        training_dummy_rec_set_opt(TDREC_OPT_TIMING, TDREC_TIMING_INSTANT);
        if (training_dummy_rec_play()) {
            return rc_fail("modes", "an all-neutral slot played under INSTANT");
        }
        training_dummy_rec_slot_clear(4);
    }
    /* RANDOM: uniform among the non-empty slots with weight > 0 (0, 1 and 3 are filled; 3 has weight 0) */
    training_dummy_rec_set_weight(3, 0);
    training_dummy_rec_set_opt(TDREC_OPT_MODE, TDREC_MODE_RANDOM);
    training_dummy_rec_set_opt(TDREC_OPT_TIMING, TDREC_TIMING_AS_RECORDED);
    memset(counts, 0, sizeof counts);
    for (i = 0; i < 600; i++) {
        int s;
        training_dummy_rec_stop();
        if (!training_dummy_rec_play()) {
            return rc_fail("modes", "RANDOM did not play");
        }
        s = training_dummy_rec_playing_slot();
        if (s >= 0 && s < TDREC_SLOTS) {
            counts[s]++;
        }
    }
    training_dummy_rec_stop();
    if (counts[3] != 0 || counts[2] != 0 || counts[0] < 200 || counts[1] < 200) {
        host_log("DUMMY_REC_CHECK counts %d %d %d %d", counts[0], counts[1], counts[2], counts[3]);
        return rc_fail("modes", "RANDOM is not uniform over the weighted non-empty slots");
    }
    /* WEIGHTED 1 : 0 : 3 over slots 0, 1 and 3 */
    training_dummy_rec_set_weight(0, 1);
    training_dummy_rec_set_weight(1, 0);
    training_dummy_rec_set_weight(3, 3);
    training_dummy_rec_set_opt(TDREC_OPT_MODE, TDREC_MODE_WEIGHTED);
    memset(counts, 0, sizeof counts);
    for (i = 0; i < 800; i++) {
        int s;
        training_dummy_rec_stop();
        training_dummy_rec_play();
        s = training_dummy_rec_playing_slot();
        if (s >= 0 && s < TDREC_SLOTS) {
            counts[s]++;
        }
    }
    training_dummy_rec_stop();
    if (counts[1] != 0 || counts[0] < 120 || counts[0] > 280 || counts[3] < 520) {
        host_log("DUMMY_REC_CHECK counts %d %d %d %d", counts[0], counts[1], counts[2], counts[3]);
        return rc_fail("modes", "WEIGHTED does not follow the weights");
    }
    for (i = 0; i < TDREC_SLOTS; i++) {
        training_dummy_rec_slot_clear(i);
        training_dummy_rec_set_weight(i, 1);
    }
    training_dummy_rec_set_opt(TDREC_OPT_MODE, TDREC_MODE_ONCE);
    training_dummy_rec_set_opt(TDREC_OPT_SLOT, 0);
    host_log("DUMMY_REC_CHECK PASS modes");
    return 0;
}

/* the author's pad on the dummy, normalized to a dummy facing right, flipped back by the dummy's facing */
static int rc_facing(void) {
    HOST_INPUT in;
    int ds, ps, k, dir_right;
    uint32_t seq[3] = { JVS_LEFT, JVS_LEFT | JVS_UP | JVS_B1, 0 };

    training_dummy_rec_slot_clear(0);
    training_dummy_rec_set_opt(TDREC_OPT_SLOT, 0);
    rc_tick_only(0, 0, &in);
    ds = rc_info.dummy_side;
    ps = rc_info.player_side;
    dir_right = rc_snap.fighters[rc_snap.sides[ds].point_work_no].dir != 0;
    if (!training_dummy_rec_start() || training_dummy_rec_state() != TDREC_RECORDING) {
        return rc_fail("facing", "record did not start");
    }
    for (k = 0; k < 3; k++) {
        HOST_INPUT frame_in;
        HOST_INPUT src;
        memset(&src, 0, sizeof src);
        src.player[ps] = seq[k] | JVS_START;
        training_dummy_tick();
        training_dummy_apply_p2_input(&src);
        frame_in = src;
        if (frame_in.player[ds] != (seq[k] & ~(uint32_t)JVS_START)) {
            host_log("DUMMY_REC_CHECK got 0x%x for 0x%x", frame_in.player[ds], seq[k]);
            return rc_fail("facing", "the pad did not reach the dummy as pressed");
        }
        if ((frame_in.player[ps] & ~(uint32_t)JVS_START) != 0u) {
            return rc_fail("facing", "the player's fighter was not left neutral");
        }
    }
    training_dummy_rec_stop();
    if (training_dummy_rec_slot_frames(0) != 3) {
        return rc_fail("facing", "the recording has the wrong length");
    }
    if (dir_right) {
        if (training_dummy_rec_slot_frame(0, 0) != (uint32_t)JVS_LEFT) {
            return rc_fail("facing", "a right-facing dummy's frames are not stored as pressed");
        }
    } else if (training_dummy_rec_slot_frame(0, 0) != (uint32_t)JVS_RIGHT ||
               training_dummy_rec_slot_frame(0, 1) != (uint32_t)(JVS_RIGHT | JVS_UP | JVS_B1)) {
        return rc_fail("facing", "a left-facing dummy's frames are not normalized to facing right");
    }
    /* playback flips them back: the stored forward (RIGHT) is LEFT on a dummy facing left */
    training_dummy_rec_set_opt(TDREC_OPT_MODE, TDREC_MODE_ONCE);
    training_dummy_rec_set_opt(TDREC_OPT_TIMING, TDREC_TIMING_AS_RECORDED);
    training_dummy_rec_play();
    rc_tick_only(JVS_B3, JVS_START, &in);
    if ((in.player[ds] & (JVS_LEFT | JVS_RIGHT)) != (uint32_t)JVS_LEFT) {
        return rc_fail("facing", "playback did not flip back to the recorded screen direction");
    }
    if (!(in.player[ds] & JVS_START) || in.player[ps] != JVS_B3) {
        return rc_fail("facing", "playback changed Start on the dummy or the player's input");
    }
    training_dummy_rec_stop();
    host_log("DUMMY_REC_CHECK PASS facing (dummy faces %s)", dir_right ? "right" : "left");
    return 0;
}

typedef struct RC_TRACE {
    int stun_remain, actionable, in_blockstun, act_st, in_hitstun;
} RC_TRACE;

/* P1 walks into range and attacks; the dummy triggers on blockstun, hitstun, or knockdown wakeup and plays the slot.
   Returns the frame of the first actionable snapshot minus the frame the move shows up. */
static int rc_trigger_test(const MVC2_TRAINING_API* api, const char* name, int place, int trigger, int guard_mode,
                           uint32_t atk_bits, const uint32_t* seq, int n, int timing,
                           int want_act_a, int want_act_b, int* out_delta, int* out_act, int* out_fire) {
    RC_TRACE tr[320];
    int f, ps, ds, wn, k_stun = -1, k_act = -1, k_move = -1, k_fire = -1;

    if (!rc_reset(api, place)) {
        return rc_fail(name, "reset failed");
    }
    training_dummy_rec_cancel();
    training_dummy_rec_slot_set(0, seq, n);
    training_dummy_rec_set_opt(TDREC_OPT_SLOT, 0);
    training_dummy_rec_set_opt(TDREC_OPT_MODE, TDREC_MODE_ONCE);
    training_dummy_rec_set_opt(TDREC_OPT_TIMING, timing);
    training_dummy_rec_set_opt(TDREC_OPT_TRIGGER, trigger);
    training_dummy_set_opt(TDUMMY_OPT_GUARD, guard_mode);
    ps = 0;
    ds = 1;
    for (f = 0; f < 320; f++) {
        uint32_t p1 = 0u;
        const MVC2_TR_FIGHTER* df;
        int in_stun = 0;
        if (!api->get_snapshot(&rc_snap) || !api->get_dummy_info(&rc_info)) {
            return rc_fail(name, "no snapshot");
        }
        ps = rc_info.player_side;
        ds = rc_info.dummy_side;
        wn = rc_snap.sides[ds].point_work_no;
        df = &rc_snap.fighters[wn];
        tr[f].stun_remain = rc_info.fighters[wn].stun_remain;
        tr[f].actionable = df->actionable;
        tr[f].in_blockstun = df->in_blockstun;
        tr[f].in_hitstun = df->in_hitstun;
        tr[f].act_st = df->act_st;
        if (trigger == TDREC_TRIG_ON_BLOCK) {
            in_stun = df->in_blockstun;
        } else if (trigger == TDREC_TRIG_ON_HIT) {
            in_stun = df->in_hitstun;
        } else if (trigger == TDREC_TRIG_ON_WAKEUP) {
            in_stun = (df->routine_1 == 0 && (df->act_st == 23 || df->act_st == 17));
        }
        if (k_stun < 0 && in_stun) {
            k_stun = f;
        }
        if (k_stun >= 0 && k_act < 0 && f > k_stun && df->actionable) {
            k_act = f;
        }
        if (k_stun >= 0 && k_move < 0 && f > k_stun && (df->act_st == want_act_a || df->act_st == want_act_b) &&
            !in_stun) {
            k_move = f;
        }
        if (k_fire < 0 && training_dummy_rec_state() == TDREC_PLAYING) {
            k_fire = f;
        }
        if (k_stun < 0) {
            const MVC2_TR_FIGHTER* pf = &rc_snap.fighters[rc_snap.sides[ps].point_work_no];
            float dist = pf->x > df->x ? pf->x - df->x : df->x - pf->x;
            if (dist > 95.0f) {
                p1 = (pf->x < df->x) ? JVS_RIGHT : JVS_LEFT;
            } else if ((f % 4) == 0) {
                p1 = atk_bits;
            }
        }
        if (k_move >= 0) {
            break;
        }
        {
            HOST_INPUT in;
            rc_frame(ps == 0 ? p1 : 0u, ps == 1 ? p1 : 0u, &in);
        }
    }
    training_dummy_rec_cancel();
    training_dummy_set_opt(TDUMMY_OPT_GUARD, TDUMMY_GUARD_OFF);
    training_dummy_rec_set_opt(TDREC_OPT_TRIGGER, TDREC_TRIG_MANUAL);
    if (k_stun < 0) {
        return rc_fail(name, "the dummy never entered the target stun state");
    }
    if (k_act < 0) {
        host_log("DUMMY_REC_CHECK trace stun@%d never actionable", k_stun);
        return rc_fail(name, "the dummy was never actionable after the stun");
    }
    {
        int i;
        char line[512];
        int pos = 0;
        int start_i = k_act - 8 > k_stun ? k_act - 8 : k_stun;
        for (i = start_i; i <= k_act + 2 && i < 320 && pos < 480; i++) {
            pos += snprintf(line + pos, sizeof line - (size_t)pos, " [%d: s%d a%d b%d h%d act%d]", i - k_stun,
                            tr[i].stun_remain, tr[i].actionable, tr[i].in_blockstun, tr[i].in_hitstun, tr[i].act_st);
        }
        host_log("DUMMY_REC_CHECK trace %s:%s", name, line);
    }
    *out_act = k_act - k_stun;
    *out_fire = k_fire >= 0 ? k_fire - k_stun : -1;
    *out_delta = k_move >= 0 ? k_move - k_act : 99;
    return 0;
}

static int rc_reversal(const MVC2_TRAINING_API* api, const char* name, const uint32_t* seq, int n, int timing,
                       int want_act_a, int want_act_b, int* out_delta, int* out_act, int* out_fire) {
    return rc_trigger_test(api, name, MVC2_TRAINING_PLACE_RIGHT, TDREC_TRIG_ON_BLOCK, TDUMMY_GUARD_STAND,
                           JVS_B1, seq, n, timing, want_act_a, want_act_b, out_delta, out_act, out_fire);
}

static int rc_reset_isolation(const MVC2_TRAINING_API* api) {
    uint32_t lp[2] = { JVS_B1, JVS_B1 };
    if (!rc_reset(api, MVC2_TRAINING_PLACE_CENTER)) {
        return rc_fail("isolation", "reset failed");
    }
    training_dummy_rec_slot_set(0, lp, 2);
    training_dummy_rec_set_opt(TDREC_OPT_SLOT, 0);
    training_dummy_rec_set_opt(TDREC_OPT_MODE, TDREC_MODE_LOOP);
    training_dummy_rec_set_opt(TDREC_OPT_TRIGGER, TDREC_TRIG_MANUAL);
    if (!training_dummy_rec_play() || training_dummy_rec_state() != TDREC_PLAYING) {
        return rc_fail("isolation", "play did not start");
    }
    training_dummy_reset_runtime(0);
    if (training_dummy_rec_state() != TDREC_IDLE) {
        return rc_fail("isolation", "reset_runtime(0) did not cancel playback");
    }
    if (!training_dummy_rec_start() || training_dummy_rec_state() != TDREC_RECORDING) {
        return rc_fail("isolation", "record did not start");
    }
    training_dummy_reset_runtime(1);
    if (training_dummy_rec_state() != TDREC_IDLE) {
        return rc_fail("isolation", "reset_runtime(1) did not cancel recording");
    }
    training_dummy_rec_set_opt(TDREC_OPT_MODE, TDREC_MODE_ONCE);
    host_log("DUMMY_REC_CHECK PASS isolation");
    return 0;
}

int training_dummy_rec_run_check_cli(void) {
    const HOST_PROGRAM* prog = board_program();
    const MVC2_TRAINING_API* api;
    int delta, act, fire, rc = 0;
    uint32_t lp[1] = { JVS_B1 };
    uint32_t lead_lp[5] = { 0, 0, 0, 0, JVS_B1 };
    /* the Ruby Heart's 236+K, which the training check's P1 uses (down, down-forward, forward + light kick) */
    uint32_t motion[4] = { JVS_DOWN, JVS_DOWN | JVS_RIGHT, JVS_RIGHT, JVS_RIGHT | JVS_B4 };

    if (!rc_boot(prog)) {
        return 1;
    }
    api = prog->training;
    api->get_snapshot(&rc_snap);
    api->get_dummy_info(&rc_info);
    host_log("DUMMY_REC_CHECK INFO dummy side=%d char=%d player char=%d", rc_info.dummy_side,
             rc_snap.fighters[rc_snap.sides[rc_info.dummy_side].point_work_no].char_no,
             rc_snap.fighters[rc_snap.sides[rc_info.player_side].point_work_no].char_no);
    if (rc_files() != 0 || rc_modes() != 0 || rc_facing() != 0 || rc_reset_isolation(api) != 0) {
        return 1;
    }
    /* the light punch reversal, instantly: the move shows up in the snapshot right after the first actionable one */
    if (rc_reversal(api, "reversal_lp_instant", lp, 1, TDREC_TIMING_INSTANT, RC_N_NML_ATCK, RC_N_NML_ATCK, &delta, &act,
                    &fire) != 0) {
        return 1;
    }
    host_log("DUMMY_REC_CHECK INFO lp instant: actionable@%d fire@%d move-after-actionable=%d", act, fire, delta);
    if (delta != 1) {
        rc = rc_fail("reversal_lp_instant", "the punch did not start on the first actionable frame");
    } else {
        host_log("DUMMY_REC_CHECK PASS reversal_lp_instant");
    }
    /* with a lead-in of four frames recorded, INSTANT drops it: same frame; AS_RECORDED waits for it */
    if (rc_reversal(api, "reversal_lp_lead_instant", lead_lp, 5, TDREC_TIMING_INSTANT, RC_N_NML_ATCK, RC_N_NML_ATCK,
                    &delta, &act, &fire) != 0) {
        return 1;
    }
    if (delta != 1) {
        rc = rc_fail("reversal_lp_lead_instant", "INSTANT with a lead-in did not start on the first actionable frame");
    } else {
        host_log("DUMMY_REC_CHECK PASS reversal_lp_lead_instant");
    }
    if (rc_reversal(api, "reversal_lp_lead_recorded", lead_lp, 5, TDREC_TIMING_AS_RECORDED, RC_N_NML_ATCK, RC_N_NML_ATCK,
                    &delta, &act, &fire) != 0) {
        return 1;
    }
    if (delta != 5) {
        host_log("DUMMY_REC_CHECK INFO lead recorded: move-after-actionable=%d", delta);
        rc = rc_fail("reversal_lp_lead_recorded", "AS_RECORDED did not wait out the recorded lead-in");
    } else {
        host_log("DUMMY_REC_CHECK PASS reversal_lp_lead_recorded");
    }
    /* a motion special: the directions are read during the tail of the stun, the button on the first actionable
       frame (a character that has not this move just does not do it: reported, not failed) */
    if (rc_reversal(api, "reversal_motion", motion, 4, TDREC_TIMING_INSTANT, RC_N_SPECIAL, RC_N_SUPER, &delta, &act,
                    &fire) != 0) {
        return 1;
    }
    host_log("DUMMY_REC_CHECK INFO motion instant: actionable@%d fire@%d special-after-actionable=%d", act, fire, delta);
    if (delta == 99) {
        host_log("DUMMY_REC_CHECK INFO reversal_motion: the dummy's character has no 236+K here");
    } else if (delta != 1) {
        rc = rc_fail("reversal_motion", "the special did not start on the first actionable frame");
    } else {
        host_log("DUMMY_REC_CHECK PASS reversal_motion");
    }
    /* ON_HIT reversal (even with LOOP game_status: trigger plays once per recovery) */
    if (rc_trigger_test(api, "reversal_on_hit", MVC2_TRAINING_PLACE_LEFT, TDREC_TRIG_ON_HIT, TDUMMY_GUARD_OFF,
                        JVS_B1, lp, 1, TDREC_TIMING_INSTANT, RC_N_NML_ATCK, RC_N_NML_ATCK, &delta, &act, &fire) != 0) {
        return 1;
    }
    if (delta != 1) {
        rc = rc_fail("reversal_on_hit", "ON_HIT LP did not start on the first actionable frame");
    } else {
        host_log("DUMMY_REC_CHECK PASS reversal_on_hit");
    }
    /* ON_WAKEUP 1-frame LP reversal after sweep (Down + HK) */
    if (rc_trigger_test(api, "reversal_on_wakeup_lp", MVC2_TRAINING_PLACE_RIGHT, TDREC_TRIG_ON_WAKEUP, TDUMMY_GUARD_OFF,
                        JVS_DOWN | JVS_B5, lp, 1, TDREC_TIMING_INSTANT, RC_N_NML_ATCK, RC_N_NML_ATCK, &delta, &act, &fire) != 0) {
        return 1;
    }
    if (delta != 1) {
        rc = rc_fail("reversal_on_wakeup_lp", "ON_WAKEUP LP did not start on the first actionable frame");
    } else {
        host_log("DUMMY_REC_CHECK PASS reversal_on_wakeup_lp");
    }
    /* ON_WAKEUP 236+K motion reversal after sweep (Down + HK) */
    if (rc_trigger_test(api, "reversal_on_wakeup", MVC2_TRAINING_PLACE_RIGHT, TDREC_TRIG_ON_WAKEUP, TDUMMY_GUARD_OFF,
                        JVS_DOWN | JVS_B5, motion, 4, TDREC_TIMING_INSTANT, RC_N_SPECIAL, RC_N_SUPER, &delta, &act, &fire) != 0) {
        return 1;
    }
    if (delta != 1) {
        rc = rc_fail("reversal_on_wakeup", "ON_WAKEUP 236+K did not start on the first actionable frame");
    } else {
        host_log("DUMMY_REC_CHECK PASS reversal_on_wakeup");
    }
    remove(RC_TMP);
    if (rc == 0) {
        host_log("DUMMY_REC_CHECK PASS all");
    }
    return rc;
}
