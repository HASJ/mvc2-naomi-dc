/*
 * training_check.c  Headless CLI self-test for training mode (--training-check)
 */

#include <math.h>
#include <string.h>

#include "training.h"
#include "naomi_host.h"
#include "naomi_input.h"
#include "rd.h"
#include "savestate.h"

extern void sdl_audio_step_silent(void);

static void step_sim_frame(uint32_t p1, uint32_t p2) {
    HOST_INPUT in;
    memset(&in, 0, sizeof in);
    in.player[0] = p1;
    in.player[1] = p2;
    host_set_input(&in);
    naomi_run_frame();
    sdl_audio_step_silent();
}

static int boot_training(const HOST_PROGRAM* prog) {
    int boot = 0, k;

    if (prog == NULL || prog->match == NULL) {
        host_log("TRAINING_CHECK FAIL bridge: no match API");
        return 0;
    }
    rd_discard = 1;
    while (!prog->match->is_ready() && boot < 600) {
        step_sim_frame(0, 0);
        boot++;
    }
    for (k = 0; k < 10; k++) {
        step_sim_frame(0, 0);
        boot++;
    }
    if (!prog->match->is_ready()) {
        host_log("TRAINING_CHECK FAIL bridge: Dreamcast game did not become ready within %d frames", boot);
        return 0;
    }
    dc_vmu_set_netplay_lock(1);
    host_set_netplay_canonical(1);
    host_clock_set_override(1, 946684800LL);
    prog->match->start_training();
    savestate_reset_pools();
    return 1;
}

static int reach_fight(const MVC2_TRAINING_API* api, int max_frames) {
    int f;
    for (f = 0; f < max_frames; f++) {
        if (api->state() == MVC2_TRAINING_FIGHT) {
            return 1;
        }
        step_sim_frame((f % 30) < 2 ? JVS_B1 : 0u, 0u);
    }
    return api->state() == MVC2_TRAINING_FIGHT;
}

static int check_bridge(const HOST_PROGRAM* prog) {
    const MVC2_TRAINING_API* api;
    MVC2_TRAINING_POINTS pt;

    if (prog == NULL || prog->training == NULL) {
        host_log("TRAINING_CHECK FAIL bridge: no training API");
        return 1;
    }
    api = prog->training;
    if (api->state() == MVC2_TRAINING_OFF) {
        host_log("TRAINING_CHECK FAIL bridge: state is OFF right after start_training");
        return 1;
    }
    if (!reach_fight(api, 3000)) {
        MVC2_MATCH_INFO info;
        prog->match->get_info(&info);
        host_log("TRAINING_CHECK FAIL bridge: did not reach FIGHT within 3000 frames (state=%d r0=%u r1=%u vs=%u sel=%u fight=%u)",
                 api->state(), info.routine_0, info.routine_1, info.vs_st, info.in_select, info.in_fight);
        return 1;
    }
    api->get_points(&pt);
    if (!(pt.x[0] < pt.x[1])) {
        host_log("TRAINING_CHECK FAIL bridge: expected side 0 on left, got %.2f >= %.2f", pt.x[0], pt.x[1]);
        return 1;
    }
    if (!(pt.stage_left < pt.x[0] && pt.x[1] < pt.stage_right)) {
        host_log("TRAINING_CHECK FAIL bridge: points outside stage bounds (%.2f, %.2f, %.2f, %.2f)",
                 pt.stage_left, pt.x[0], pt.x[1], pt.stage_right);
        return 1;
    }
    host_log("TRAINING_CHECK PASS bridge");
    return 0;
}

static int wait_reset(const MVC2_TRAINING_API* api, const char* name, int max_frames, int* out_frames) {
    int f;
    for (f = 0; f < max_frames; f++) {
        if (api->reset_pending() == 0 && api->state() == MVC2_TRAINING_FIGHT) {
            if (out_frames) *out_frames = f;
            return 1;
        }
        step_sim_frame(0u, 0u);
    }
    if (api->reset_pending() == 0 && api->state() == MVC2_TRAINING_FIGHT) {
        if (out_frames) *out_frames = f;
        return 1;
    }
    host_log("TRAINING_CHECK FAIL %s: reset did not finish within %d frames (pending=%d state=%d)",
             name, max_frames, api->reset_pending(), api->state());
    return 0;
}

static void expected_positions(const MVC2_TRAINING_POINTS* pt, int place, int swap, float* out_x0, float* out_x1) {
    const float gap = 426.6666f;
    float lx, rx;
    if (place == MVC2_TRAINING_PLACE_LEFT) {
        lx = pt->stage_left + 35.0f;
        rx = lx + gap;
    } else if (place == MVC2_TRAINING_PLACE_RIGHT) {
        rx = pt->stage_right - 35.0f;
        lx = rx - gap;
    } else {
        lx = -213.3333f;
        rx = 213.3333f;
    }
    *out_x0 = swap ? rx : lx;
    *out_x1 = swap ? lx : rx;
}

static int assert_positions(const MVC2_TRAINING_API* api, const char* name, int place, int swap, const char* phase) {
    const float tol = 1.0f;
    MVC2_TRAINING_POINTS pt;
    float exp_x0, exp_x1;

    if (api->state() != MVC2_TRAINING_FIGHT) {
        host_log("TRAINING_CHECK FAIL %s: not in FIGHT (%s) state=%d", name, phase, api->state());
        return 1;
    }
    api->get_points(&pt);
    expected_positions(&pt, place, swap, &exp_x0, &exp_x1);
    if (!(fabsf(pt.x[0] - exp_x0) < tol && fabsf(pt.x[1] - exp_x1) < tol)) {
        host_log("TRAINING_CHECK FAIL %s: %s pos (%.4f, %.4f) expected (%.4f, %.4f) bounds=(%.2f, %.2f)",
                 name, phase, pt.x[0], pt.x[1], exp_x0, exp_x1, pt.stage_left, pt.stage_right);
        return 1;
    }
    return 0;
}

static int check_reset_case(const MVC2_TRAINING_API* api, const char* name, int place, int swap, int log_frames) {
    int frames = 0;
    int i;

    api->request_reset(place, swap);
    if (!wait_reset(api, name, 1200, &frames)) {
        return 1;
    }
    if (assert_positions(api, name, place, swap, "initial") != 0) {
        return 1;
    }
    for (i = 0; i < 60; i++) {
        step_sim_frame(0u, 0u);
    }
    if (assert_positions(api, name, place, swap, "after 60f") != 0) {
        return 1;
    }
    if (log_frames) {
        host_log("TRAINING_CHECK PASS %s frames=%d", name, frames);
    } else {
        host_log("TRAINING_CHECK PASS %s", name);
    }
    return 0;
}

static int check_reset_twice(const MVC2_TRAINING_API* api) {
    int pending_between;

    api->request_reset(MVC2_TRAINING_PLACE_LEFT, 0);
    pending_between = api->reset_pending();
    api->request_reset(MVC2_TRAINING_PLACE_RIGHT, 0);
    if (pending_between != 1) {
        host_log("TRAINING_CHECK FAIL reset_twice: expected reset_pending()==1 between calls, got %d",
                 pending_between);
        return 1;
    }
    if (!wait_reset(api, "reset_twice", 1200, NULL)) {
        return 1;
    }
    if (assert_positions(api, "reset_twice", MVC2_TRAINING_PLACE_LEFT, 0, "initial") != 0) {
        return 1;
    }
    host_log("TRAINING_CHECK PASS reset_twice");
    return 0;
}

int training_run_check_cli(void) {
    const HOST_PROGRAM* prog = board_program();
    const MVC2_TRAINING_API* api;

    if (prog == NULL || prog->training == NULL) {
        host_log("TRAINING_CHECK FAIL bridge: no training API");
        return 1;
    }
    if (!boot_training(prog)) {
        return 1;
    }
    if (check_bridge(prog) != 0) {
        return 1;
    }
    api = prog->training;
    if (check_reset_case(api, "reset_left", MVC2_TRAINING_PLACE_LEFT, 0, 1) != 0) {
        return 1;
    }
    if (check_reset_case(api, "reset_right", MVC2_TRAINING_PLACE_RIGHT, 0, 0) != 0) {
        return 1;
    }
    if (check_reset_case(api, "reset_center_swap", MVC2_TRAINING_PLACE_CENTER, 1, 0) != 0) {
        return 1;
    }
    if (check_reset_twice(api) != 0) {
        return 1;
    }
    host_log("TRAINING_CHECK PASS all");
    return 0;
}
