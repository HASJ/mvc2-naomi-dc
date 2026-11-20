/*
 * input_extra.c  Extra assignable buttons table and resolve rules, independent of SDL
 */

#include <stddef.h>
#include <string.h>

#include "naomi_input.h"
#include "input_extra.h"

const EXTRA_ACTION extra_actions[XA_COUNT] = {
    { "none",      "-",          0u },
    { "lp",        "LP",         JVS_B1 },
    { "lk",        "LK",         JVS_B4 },
    { "hp",        "HP",         JVS_B2 },
    { "hk",        "HK",         JVS_B5 },
    { "a1",        "A1",         JVS_B3 },
    { "a2",        "A2",         JVS_B6 },
    { "up+a1",     "UP+A1",      JVS_UP | JVS_B3 },
    { "down+a1",   "DOWN+A1",    JVS_DOWN | JVS_B3 },
    { "up+a2",     "UP+A2",      JVS_UP | JVS_B6 },
    { "down+a2",   "DOWN+A2",    JVS_DOWN | JVS_B6 },
    { "dash",      "DASH",       HOST_DASH },
    { "superjump", "SUPER JUMP", HOST_SJUMP },
    { "lp+hp",     "LP+HP",      JVS_B1 | JVS_B2 },
    { "lk+hk",     "LK+HK",      JVS_B4 | JVS_B5 },
    { "lp+lk",     "LP+LK",      JVS_B1 | JVS_B4 },
    { "hp+hk",     "HP+HK",      JVS_B2 | JVS_B5 },
    { "a1+a2",     "A1+A2",      JVS_B3 | JVS_B6 },
    { "taunt",     "TAUNT",      JVS_START | JVS_B4 },
    { "coin",      "COIN",       0u },
};

const char* const extra_slot_names[INPUT_EXTRAS] = {
    "l1", "r1", "l2", "r2", "l3", "r3", "select"
};

const char* const extra_slot_labels[INPUT_EXTRAS] = {
    "L1", "R1", "L2", "R2", "L3", "R3", "SELECT"
};

int extra_action_find(const char* name) {
    int i;
    if (name == NULL) {
        return -1;
    }
    for (i = 0; i < XA_COUNT; i++) {
        if (strcmp(name, extra_actions[i].name) == 0) {
            return i;
        }
    }
    return -1;
}

uint32_t input_socd(uint32_t bits) {
    if ((bits & (JVS_LEFT | JVS_RIGHT)) == (JVS_LEFT | JVS_RIGHT)) {
        bits &= ~(uint32_t)(JVS_LEFT | JVS_RIGHT);
    }
    if ((bits & (JVS_UP | JVS_DOWN)) == (JVS_UP | JVS_DOWN)) {
        bits &= ~(uint32_t)(JVS_UP | JVS_DOWN);
    }
    return bits;
}

uint32_t extra_apply(uint32_t bits, const int held[INPUT_EXTRAS], const int action[INPUT_EXTRAS], int* coin) {
    uint32_t add = 0;
    int i, want_up = 0, want_down = 0;
    for (i = 0; i < INPUT_EXTRAS; i++) {
        int a;
        uint32_t b;
        if (!held[i]) {
            continue;
        }
        a = action[i];
        if (a < 0 || a >= XA_COUNT) {
            continue;
        }
        if (a == XA_COIN) {
            if (coin != NULL) {
                *coin = 1;
            }
            continue;
        }
        b = extra_actions[a].bits;
        add |= b;
        if (b & JVS_UP) {
            want_up = 1;
        }
        if (b & JVS_DOWN) {
            want_down = 1;
        }
    }
    bits |= add;
    if (want_up && want_down) {
        bits &= ~(uint32_t)(JVS_UP | JVS_DOWN);
    } else if (want_up) {
        bits &= ~(uint32_t)JVS_DOWN;
    } else if (want_down) {
        bits &= ~(uint32_t)JVS_UP;
    }
    return bits;
}
