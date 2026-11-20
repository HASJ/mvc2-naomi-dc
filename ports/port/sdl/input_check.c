/*
 * input_check.c  Headless CLI self-test for extra buttons (--input-check)
 */

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "naomi_host.h"
#include "naomi_input.h"
#include "rd.h"
#include "input_sdl.h"
#include "menu_sdl.h"

static int binding_eq(const BINDING* a, const BINDING* b) {
    return a->type == b->type && a->code == b->code && a->dir == b->dir;
}

static int row_has(const BINDING row[MAX_BINDINGS], const BINDING* b) {
    int i;
    for (i = 0; i < MAX_BINDINGS && row[i].type != BIND_NONE; i++) {
        if (binding_eq(&row[i], b)) {
            return 1;
        }
    }
    return 0;
}

static int row_has_pad(const BINDING row[MAX_BINDINGS]) {
    int i;
    for (i = 0; i < MAX_BINDINGS && row[i].type != BIND_NONE; i++) {
        if (row[i].type == BIND_BUTTON || row[i].type == BIND_AXIS) {
            return 1;
        }
    }
    return 0;
}

static int row_has_key(const BINDING row[MAX_BINDINGS]) {
    int i;
    for (i = 0; i < MAX_BINDINGS && row[i].type != BIND_NONE; i++) {
        if (row[i].type == BIND_KEY) {
            return 1;
        }
    }
    return 0;
}

static void reset_all_defaults(void) {
    int pl, a, s;
    for (pl = 0; pl < 2; pl++) {
        for (a = 0; a < ACTIONS; a++) {
            input_defaults(pl, a);
        }
        for (s = 0; s < INPUT_EXTRAS; s++) {
            input_extra_defaults(pl, s);
        }
    }
}

static int check_table(void) {
    static const uint32_t expected[XA_COUNT] = {
        0u,
        JVS_B1,
        JVS_B4,
        JVS_B2,
        JVS_B5,
        JVS_B3,
        JVS_B6,
        JVS_UP | JVS_B3,
        JVS_DOWN | JVS_B3,
        JVS_UP | JVS_B6,
        JVS_DOWN | JVS_B6,
        HOST_DASH,
        HOST_SJUMP,
        JVS_B1 | JVS_B2,
        JVS_B4 | JVS_B5,
        JVS_B1 | JVS_B4,
        JVS_B2 | JVS_B5,
        JVS_B3 | JVS_B6,
        JVS_START | JVS_B4,
        0u,
    };
    int i;
    for (i = 0; i < XA_COUNT; i++) {
        if (extra_actions[i].bits != expected[i]) {
            host_log("INPUT_CHECK FAIL table: action %d bits=0x%06x expected=0x%06x",
                     i, (unsigned)extra_actions[i].bits, (unsigned)expected[i]);
            return 1;
        }
    }
    host_log("INPUT_CHECK PASS table");
    return 0;
}

static int check_names(void) {
    static const char* const expected[XA_COUNT] = {
        "none", "lp", "lk", "hp", "hk", "a1", "a2",
        "up+a1", "down+a1", "up+a2", "down+a2",
        "dash", "superjump",
        "lp+hp", "lk+hk", "lp+lk", "hp+hk", "a1+a2",
        "taunt", "coin",
    };
    int i;
    for (i = 0; i < XA_COUNT; i++) {
        if (extra_actions[i].name == NULL || strcmp(extra_actions[i].name, expected[i]) != 0) {
            host_log("INPUT_CHECK FAIL names: idx %d got '%s' expected '%s'",
                     i, extra_actions[i].name != NULL ? extra_actions[i].name : "(null)", expected[i]);
            return 1;
        }
        if (extra_action_find(extra_actions[i].name) != i) {
            host_log("INPUT_CHECK FAIL names: find('%s') returned %d expected %d",
                     extra_actions[i].name, extra_action_find(extra_actions[i].name), i);
            return 1;
        }
    }
    if (extra_action_find("bogus") != -1 || extra_action_find(NULL) != -1) {
        host_log("INPUT_CHECK FAIL names: bogus/NULL lookup did not return -1");
        return 1;
    }
    host_log("INPUT_CHECK PASS names");
    return 0;
}

static int check_wire(void) {
    int i;
    for (i = 0; i < XA_COUNT; i++) {
        uint32_t bits = extra_actions[i].bits;
        uint32_t rt = net_unpack_input(net_pack_input(bits));
        if (rt != bits) {
            host_log("INPUT_CHECK FAIL wire: idx %d roundtrip=0x%06x expected=0x%06x",
                     i, (unsigned)rt, (unsigned)bits);
            return 1;
        }
    }
    host_log("INPUT_CHECK PASS wire");
    return 0;
}

static int check_vertical(void) {
    int held[INPUT_EXTRAS];
    int act[INPUT_EXTRAS];
    int coin;
    uint32_t out;

    memset(held, 0, sizeof held);
    memset(act, 0, sizeof act);
    act[0] = XA_UP_A1;
    act[1] = XA_DOWN_A2;

    held[0] = 1;
    coin = 0;
    out = extra_apply(JVS_DOWN | JVS_LEFT, held, act, &coin);
    if (out != (JVS_UP | JVS_LEFT | JVS_B3)) {
        host_log("INPUT_CHECK FAIL vertical: up+a1 over down-back gave 0x%06x", (unsigned)out);
        return 1;
    }

    held[0] = 0;
    held[1] = 1;
    coin = 0;
    out = extra_apply(JVS_DOWN | JVS_LEFT, held, act, &coin);
    if (out != (JVS_DOWN | JVS_LEFT | JVS_B6)) {
        host_log("INPUT_CHECK FAIL vertical: down+a2 over down-back gave 0x%06x", (unsigned)out);
        return 1;
    }

    coin = 0;
    out = extra_apply(JVS_UP | JVS_LEFT, held, act, &coin);
    if (out != (JVS_DOWN | JVS_LEFT | JVS_B6)) {
        host_log("INPUT_CHECK FAIL vertical: down+a2 over up-back gave 0x%06x", (unsigned)out);
        return 1;
    }

    held[0] = 1;
    held[1] = 1;
    coin = 0;
    out = extra_apply(JVS_DOWN | JVS_LEFT, held, act, &coin);
    if (out != (JVS_LEFT | JVS_B3 | JVS_B6)) {
        host_log("INPUT_CHECK FAIL vertical: up+a1 and down+a2 together gave 0x%06x", (unsigned)out);
        return 1;
    }

    held[0] = 0;
    held[1] = 0;
    coin = 0;
    out = extra_apply(JVS_DOWN | JVS_LEFT, held, act, &coin);
    if (out != (JVS_DOWN | JVS_LEFT)) {
        host_log("INPUT_CHECK FAIL vertical: no held slots gave 0x%06x", (unsigned)out);
        return 1;
    }

    host_log("INPUT_CHECK PASS vertical");
    return 0;
}

static int check_coin(void) {
    int held[INPUT_EXTRAS];
    int act[INPUT_EXTRAS];
    int coin;
    uint32_t out;

    memset(held, 0, sizeof held);
    memset(act, 0, sizeof act);
    act[0] = XA_COIN;
    act[1] = XA_TAUNT;

    held[0] = 1;
    coin = 0;
    out = extra_apply(JVS_LEFT, held, act, &coin);
    if (coin != 1 || out != JVS_LEFT) {
        host_log("INPUT_CHECK FAIL coin: held coin gave coin=%d out=0x%06x", coin, (unsigned)out);
        return 1;
    }

    held[0] = 0;
    held[1] = 1;
    coin = 0;
    out = extra_apply(JVS_RIGHT, held, act, &coin);
    if (coin != 0 || out != (JVS_RIGHT | JVS_START | JVS_B4)) {
        host_log("INPUT_CHECK FAIL coin: held taunt gave coin=%d out=0x%06x", coin, (unsigned)out);
        return 1;
    }

    host_log("INPUT_CHECK PASS coin");
    return 0;
}

static int count_binding_occurrences_p0(const BINDING* b) {
    int a, s, count = 0;
    for (a = 0; a < ACTIONS; a++) {
        if (row_has(bindings[0][a], b)) {
            count++;
        }
    }
    for (s = 0; s < INPUT_EXTRAS; s++) {
        if (row_has(extra_bindings[0][s], b)) {
            count++;
        }
    }
    return count;
}

static int check_defaults(void) {
    static const SDL_Scancode p1_keys[INPUT_EXTRAS] = {
        SDL_SCANCODE_Q, SDL_SCANCODE_W, SDL_SCANCODE_E,
        SDL_SCANCODE_3, SDL_SCANCODE_4, SDL_SCANCODE_6, SDL_SCANCODE_7
    };
    const BINDING lb = { BIND_BUTTON, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 0 };
    const BINDING rt = { BIND_AXIS, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 1 };
    const BINDING back = { BIND_BUTTON, SDL_GAMEPAD_BUTTON_BACK, 0 };
    const BINDING key_q = { BIND_KEY, SDL_SCANCODE_Q, 0 };
    int s;

    reset_all_defaults();

    if (!row_has(extra_bindings[0][0], &lb) || count_binding_occurrences_p0(&lb) != 1 ||
        extra_action[0][0] != XA_A1) {
        host_log("INPUT_CHECK FAIL defaults: LB not exclusively on slot l1 with XA_A1");
        return 1;
    }
    if (!row_has(extra_bindings[0][3], &rt) || count_binding_occurrences_p0(&rt) != 1 ||
        extra_action[0][3] != XA_A2) {
        host_log("INPUT_CHECK FAIL defaults: RT axis+ not exclusively on slot r2 with XA_A2");
        return 1;
    }
    if (!row_has(extra_bindings[0][6], &back) || count_binding_occurrences_p0(&back) != 1 ||
        extra_action[0][6] != XA_COIN) {
        host_log("INPUT_CHECK FAIL defaults: Back not exclusively on slot select with XA_COIN");
        return 1;
    }
    if (row_has_pad(bindings[0][6]) || row_has_pad(bindings[0][9]) || row_has_pad(bindings[0][11])) {
        host_log("INPUT_CHECK FAIL defaults: b3, b6 or coin still has pad bindings");
        return 1;
    }
    if (!row_has(extra_bindings[0][0], &key_q)) {
        host_log("INPUT_CHECK FAIL defaults: slot l1 missing key Q");
        return 1;
    }
    for (s = 0; s < INPUT_EXTRAS; s++) {
        BINDING k = { BIND_KEY, (int)p1_keys[s], 0 };
        if (!row_has(extra_bindings[0][s], &k)) {
            host_log("INPUT_CHECK FAIL defaults: P1 slot %d missing expected key", s);
            return 1;
        }
        if (row_has_key(extra_bindings[1][s])) {
            host_log("INPUT_CHECK FAIL defaults: P2 slot %d unexpectedly has a key", s);
            return 1;
        }
    }

    host_log("INPUT_CHECK PASS defaults");
    return 0;
}

static int check_unique(void) {
    const BINDING lb = { BIND_BUTTON, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 0 };
    const BINDING rb = { BIND_BUTTON, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, 0 };
    const BINDING lstick = { BIND_BUTTON, SDL_GAMEPAD_BUTTON_LEFT_STICK, 0 };
    const BINDING key_a = { BIND_KEY, SDL_SCANCODE_A, 0 };
    const BINDING key_q = { BIND_KEY, SDL_SCANCODE_Q, 0 };
    const BINDING key_w = { BIND_KEY, SDL_SCANCODE_W, 0 };

    reset_all_defaults();

    input_set(0, 4, &lb);
    if (row_has(extra_bindings[0][0], &lb) || !row_has(extra_bindings[0][0], &key_q) ||
        !row_has(bindings[0][4], &lb) || !row_has(bindings[0][4], &key_a)) {
        host_log("INPUT_CHECK FAIL unique: input_set(b1, LB) failed to strip l1 or keep other device");
        return 1;
    }

    input_extra_set(0, 4, &key_a);
    if (row_has(bindings[0][4], &key_a) || !row_has(bindings[0][4], &lb) ||
        !row_has(extra_bindings[0][4], &key_a) || !row_has(extra_bindings[0][4], &lstick)) {
        host_log("INPUT_CHECK FAIL unique: input_extra_set(l3, key A) failed to strip b1 or keep other device");
        return 1;
    }

    input_extra_set(0, 0, &rb);
    if (row_has(extra_bindings[0][1], &rb) || !row_has(extra_bindings[0][1], &key_w) ||
        !row_has(extra_bindings[0][0], &rb) || !row_has(extra_bindings[0][0], &key_q)) {
        host_log("INPUT_CHECK FAIL unique: input_extra_set(l1, RB) failed to strip r1 or keep key");
        return 1;
    }

    host_log("INPUT_CHECK PASS unique");
    return 0;
}

static int check_dedupe(void) {
    const BINDING lb = { BIND_BUTTON, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, 0 };
    const BINDING rb = { BIND_BUTTON, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, 0 };
    const BINDING key_d = { BIND_KEY, SDL_SCANCODE_D, 0 };
    const BINDING key_q = { BIND_KEY, SDL_SCANCODE_Q, 0 };
    const BINDING key_w = { BIND_KEY, SDL_SCANCODE_W, 0 };
    int has_line[INPUT_EXTRAS];

    reset_all_defaults();
    bindings[0][6][0] = key_d;
    bindings[0][6][1] = lb;
    bindings[0][6][2] = rb;
    memset(&bindings[0][6][3], 0, sizeof bindings[0][6][3]);

    memset(has_line, 0, sizeof has_line);
    input_extras_dedupe(0, has_line);
    if (row_has(extra_bindings[0][0], &lb) || !row_has(extra_bindings[0][0], &key_q) ||
        row_has(extra_bindings[0][1], &rb) || !row_has(extra_bindings[0][1], &key_w)) {
        host_log("INPUT_CHECK FAIL dedupe: all-zero has_line did not strip LB/RB or lost keys");
        return 1;
    }

    reset_all_defaults();
    bindings[0][6][0] = key_d;
    bindings[0][6][1] = lb;
    bindings[0][6][2] = rb;
    memset(&bindings[0][6][3], 0, sizeof bindings[0][6][3]);

    memset(has_line, 0, sizeof has_line);
    has_line[0] = 1;
    input_extras_dedupe(0, has_line);
    if (!row_has(extra_bindings[0][0], &lb) || !row_has(extra_bindings[0][0], &key_q) ||
        row_has(extra_bindings[0][1], &rb) || !row_has(extra_bindings[0][1], &key_w)) {
        host_log("INPUT_CHECK FAIL dedupe: has_line[l1]=1 did not preserve l1 LB or strip r1 RB");
        return 1;
    }

    host_log("INPUT_CHECK PASS dedupe");
    return 0;
}

static int save_argb_bmp(const char* path, uint32_t* buf) {
#ifdef MVC2_SDL3
    SDL_Surface* surf = SDL_CreateSurfaceFrom(RD_WIDTH, RD_HEIGHT, SDL_PIXELFORMAT_ARGB8888, buf, RD_WIDTH * 4);
    int ok = surf != NULL && SDL_SUCCEEDED(SDL_SaveBMP(surf, path));
    if (surf != NULL) {
        SDL_DestroySurface(surf);
    }
    return ok;
#else
    SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormatFrom(buf, RD_WIDTH, RD_HEIGHT, 32, RD_WIDTH * 4,
                                                          SDL_PIXELFORMAT_ARGB8888);
    int ok = surf != NULL && SDL_SUCCEEDED(SDL_SaveBMP(surf, path));
    if (surf != NULL) {
        SDL_FreeSurface(surf);
    }
    return ok;
#endif
}

static int check_screen_fits(void) {
    int b0 = menu_test_bottom(0);
    int b1 = menu_test_bottom(1);
    if (b0 <= 0 || b0 > RD_HEIGHT || b1 <= 0 || b1 > RD_HEIGHT) {
        host_log("INPUT_CHECK FAIL screen_fits: bottom0=%d bottom1=%d height=%d", b0, b1, RD_HEIGHT);
        return 1;
    }
    host_log("INPUT_CHECK PASS screen_fits");
    return 0;
}

static int check_screen_render(void) {
    size_t count = (size_t)RD_WIDTH * RD_HEIGHT;
    uint32_t* buf = (uint32_t*)malloc(count * sizeof *buf);
    size_t i;
    int ok0, ok1, has_text = 0;

    if (buf == NULL) {
        host_log("INPUT_CHECK FAIL screen_render: out of memory");
        return 1;
    }
    reset_all_defaults();

    for (i = 0; i < count; i++) {
        buf[i] = 0xFF203050u;
    }
    menu_test_render(0, 0, buf);
    ok0 = save_argb_bmp("input_check_controls.bmp", buf);

    for (i = 0; i < count; i++) {
        buf[i] = 0xFF203050u;
    }
    menu_test_render(1, 0, buf);
    for (i = 0; i < count; i++) {
        if (buf[i] == 0xFFFFFFFFu || buf[i] == 0xFFFFE040u) {
            has_text = 1;
            break;
        }
    }
    ok1 = save_argb_bmp("input_check_extras.bmp", buf);
    free(buf);

    if (!has_text || !ok0 || !ok1) {
        host_log("INPUT_CHECK FAIL screen_render: has_text=%d ok0=%d ok1=%d", has_text, ok0, ok1);
        return 1;
    }
    host_log("INPUT_CHECK PASS screen_render");
    return 0;
}

static int check_socd(void) {
    if (input_socd(JVS_DOWN | JVS_LEFT | JVS_RIGHT) != JVS_DOWN) {
        host_log("INPUT_CHECK FAIL socd: down+left+right did not clean to down");
        return 1;
    }
    if (input_socd(JVS_LEFT | JVS_RIGHT) != 0u) {
        host_log("INPUT_CHECK FAIL socd: left+right did not clean to neutral");
        return 1;
    }
    if (input_socd(JVS_UP | JVS_DOWN | JVS_LEFT) != JVS_LEFT) {
        host_log("INPUT_CHECK FAIL socd: up+down+left did not clean to left");
        return 1;
    }
    if (input_socd(JVS_UP | JVS_LEFT | JVS_B4) != (JVS_UP | JVS_LEFT | JVS_B4)) {
        host_log("INPUT_CHECK FAIL socd: non-opposing directions modified");
        return 1;
    }
    host_log("INPUT_CHECK PASS socd");
    return 0;
}

int input_run_check_cli(void) {
    int fails = 0;

    fails += check_table();
    fails += check_names();
    fails += check_wire();
    fails += check_vertical();
    fails += check_coin();
    fails += check_socd();
    fails += check_defaults();
    fails += check_unique();
    fails += check_dedupe();
    fails += check_screen_fits();
    fails += check_screen_render();

    reset_all_defaults();
    if (fails == 0) {
        host_log("INPUT_CHECK PASS all");
        return 0;
    }
    host_log("INPUT_CHECK FAIL (%d cases failed)", fails);
    return 1;
}
