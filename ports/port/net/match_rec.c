/*
 * match_rec.c  The recorder of one match at a time that local versus and netplay share (see match_rec.h)
 */

#include <stdio.h>
#include <string.h>

#include "match_rec.h"
#include "replay.h"
#include "replay_store.h"
#include "naomi_host.h"

int match_rec_info(MVC2_MATCH_INFO* mi) {
    const HOST_PROGRAM* prog = board_program();
    if (prog == NULL || prog->match == NULL) {
        return 0;
    }
    memset(mi, 0, sizeof *mi);      /* an older patch fills less of it */
    prog->match->get_info(mi);
    return mi->ready;
}

void match_kit_drop(MATCH_KIT* k) {
    if (k->ready != NULL) {
        savestate_free(k->ready);
        k->ready = NULL;
    }
}

int match_kit_reach(MATCH_KIT* k, const char* patch_id) {
    if (k->ready != NULL && k->restarts == host_restart_count() && strcmp(k->patch, patch_id) == 0 &&
        savestate_load(k->ready)) {
        return 1;
    }
    match_kit_drop(k);
    if (!replay_boot_canonical_ready(patch_id, MATCH_CANON_TIME)) {
        return 0;
    }
    k->boots++;
    k->ready = savestate_alloc();
    if (k->ready != NULL && !savestate_save(k->ready)) {
        match_kit_drop(k);
    }
    k->restarts = host_restart_count();
    snprintf(k->patch, sizeof k->patch, "%s", patch_id);
    return 1;
}

int match_kit_end_session(MATCH_KIT* k, int to_menu) {
    int menu = 0;
    if (k->ready != NULL) {
        if (to_menu) {
            menu = 1;
        } else {
            host_set_netplay_canonical(0);
            host_clock_set_override(0, 0);
        }
    }
    match_kit_drop(k);
    return menu;
}

int match_rec_start_state(MATCH_KIT* k, const char* patch_id, uint32_t seed, const uint8_t* carry, uint32_t carry_len) {
    if (!match_kit_reach(k, patch_id) || !replay_canonical_start(seed, MVC2R_START_CHAR_SELECT)) {
        match_kit_drop(k);
        return 0;
    }
    if (!replay_carry_apply(carry, carry_len)) {     /* a carry the game cannot have: refused whole */
        match_kit_drop(k);
        return 0;
    }
    return 1;
}

int match_rec_end_kind(const MVC2_MATCH_INFO* mi, int seen_fight) {
    if (seen_fight && mi->in_select) {
        return MATCH_END_SELECT;
    }
    if ((mi->has_home_mode && mi->home_mode != MATCH_HOME_VERSUS) || (mi->has_carry && mi->task_no != MATCH_TASK_GAME)) {
        return MATCH_END_LEFT;
    }
    return MATCH_END_NONE;
}

int match_rec_save(int fought, const char id[2][16], const char name[2][32], int file_it, char* path, size_t cap) {
    if (!fought) {
        replay_rec_discard();       /* left the select without a fight: nothing worth keeping */
        return 0;
    }
    replay_rec_set_players(id[0], id[1], name[0], name[1]);
    if (!replay_rec_finish_and_save()) {
        return 0;
    }
    if (file_it) {
        replay_store_file(path, path, cap);
    }
    return 1;
}
