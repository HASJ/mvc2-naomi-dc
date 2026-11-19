/*
 * training.c  Training mode state, save slots, speed gate, pause and frame step
 */

#include <stdlib.h>
#include <string.h>

#include "training.h"
#include "ggpo_glue.h"
#include "naomi_host.h"
#include "rd.h"
#include "replay.h"
#include "savestate.h"

extern void sdl_audio_notify_rollback(void);

typedef struct TR_SLOT {
    SAVESTATE* st;
    const HOST_PROGRAM* prog;
    uint32_t* shot;
    int used;
} TR_SLOT;

static TR_SLOT tr_slots[TR_SLOTS];
static int tr_state = MVC2_TRAINING_OFF;
static int tr_speed = 100;
static int tr_accum = 0;
static int tr_paused = 0;
static int tr_step = 0;
static int tr_selected_slot = 0;
static const uint32_t* tr_still = NULL;

static void clear_slots(void) {
    int i;
    tr_still = NULL;
    for (i = 0; i < TR_SLOTS; i++) {
        if (tr_slots[i].st != NULL) {
            savestate_free(tr_slots[i].st);
            tr_slots[i].st = NULL;
        }
        free(tr_slots[i].shot);
        tr_slots[i].shot = NULL;
        tr_slots[i].prog = NULL;
        tr_slots[i].used = 0;
    }
}

const MVC2_TRAINING_API* training_api(void) {
    const HOST_PROGRAM* prog = board_program();
    return prog != NULL ? prog->training : NULL;
}

void training_note_state(int state) {
    if (tr_state == MVC2_TRAINING_OFF && state != MVC2_TRAINING_OFF) {
        clear_slots();
    }
    if (state == MVC2_TRAINING_OFF) {
        tr_paused = 0;
        tr_step = 0;
        tr_speed = 100;
        tr_accum = 0;
        tr_still = NULL;
    }
    tr_state = state;
}

void training_tick(void) {
    const MVC2_TRAINING_API* api = training_api();
    int state = MVC2_TRAINING_OFF;
    if (api != NULL && !ggpo_glue_is_active() && !replay_session_is_active()) {
        state = api->state();
    }
    training_note_state(state);
}

int training_state(void) {
    return tr_state;
}

int training_gate_frame(void) {
    if (tr_state == MVC2_TRAINING_OFF) {
        tr_still = NULL;
        return 1;
    }
    if (tr_paused) {
        if (tr_step) {
            tr_step = 0;
            tr_still = NULL;
            return 1;
        }
        return 0;
    }
    tr_accum += tr_speed;
    if (tr_accum >= 100) {
        tr_accum -= 100;
        tr_still = NULL;
        return 1;
    }
    return 0;
}

int training_slow(void) {
    return tr_state != MVC2_TRAINING_OFF && (tr_paused || tr_speed < 100);
}

void training_set_speed(int pct) {
    if (pct < 10) {
        pct = 10;
    } else if (pct > 100) {
        pct = 100;
    }
    tr_speed = (pct / 10) * 10;
    tr_accum = 0;
}

int training_speed(void) {
    return tr_speed;
}

void training_toggle_pause(void) {
    tr_paused = !tr_paused;
    if (!tr_paused) {
        tr_step = 0;
    }
}

int training_paused(void) {
    return tr_paused;
}

void training_step(void) {
    if (tr_paused) {
        tr_step = 1;
    }
}

int training_selected_slot(void) {
    return tr_selected_slot;
}

void training_select_slot(int delta) {
    int next = (tr_selected_slot + delta) % TR_SLOTS;
    if (next < 0) {
        next += TR_SLOTS;
    }
    tr_selected_slot = next;
}

int training_slot_save(int slot) {
    const HOST_PROGRAM* prog = board_program();
    TR_SLOT* s;
    if (slot < 0 || slot >= TR_SLOTS || prog == NULL) {
        return 0;
    }
    s = &tr_slots[slot];
    if (s->st == NULL) {
        s->st = savestate_alloc();
        if (s->st == NULL) {
            return 0;
        }
    }
    if (!savestate_save(s->st)) {
        return 0;
    }
    s->prog = prog;
    s->used = 1;
    if (tr_still == s->shot) {
        tr_still = NULL;
    }
    free(s->shot);
    s->shot = NULL;
    return 1;
}

int training_slot_load(int slot) {
    const TR_SLOT* s;
    if (slot < 0 || slot >= TR_SLOTS) {
        return TR_LOAD_FAILED;
    }
    s = &tr_slots[slot];
    if (!s->used || s->st == NULL) {
        return TR_LOAD_EMPTY;
    }
    if (s->prog != board_program()) {
        return TR_LOAD_OTHER_BUILD;
    }
    if (!savestate_load(s->st)) {
        return TR_LOAD_FAILED;
    }
    sdl_audio_notify_rollback();
    tr_still = tr_paused ? s->shot : NULL;
    return TR_LOAD_OK;
}

int training_slot_used(int slot) {
    if (slot < 0 || slot >= TR_SLOTS) {
        return 0;
    }
    return tr_slots[slot].used;
}

void training_slot_attach_shot(int slot, const uint32_t* argb) {
    size_t bytes = (size_t)RD_WIDTH * (size_t)RD_HEIGHT * sizeof(uint32_t);
    TR_SLOT* s;
    if (slot < 0 || slot >= TR_SLOTS) {
        return;
    }
    s = &tr_slots[slot];
    if (argb == NULL) {
        if (tr_still == s->shot) {
            tr_still = NULL;
        }
        free(s->shot);
        s->shot = NULL;
        return;
    }
    if (s->shot == NULL) {
        s->shot = (uint32_t*)malloc(bytes);
        if (s->shot == NULL) {
            return;
        }
    }
    memcpy(s->shot, argb, bytes);
}

const uint32_t* training_still(void) {
    return tr_still;
}

void training_test_forge_slot_program(int slot, const void* prog) {
    if (slot >= 0 && slot < TR_SLOTS) {
        tr_slots[slot].prog = (const HOST_PROGRAM*)prog;
    }
}
