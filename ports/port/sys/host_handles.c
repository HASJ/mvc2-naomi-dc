/*
 * host_handles.c  The handles the port's Dreamcast library shims give the game
 *
 * pdGetPeripheral, ADXT_Create, gdFsGetSysHn and gdFsOpen return the addresses of the port's own objects, and the
 * game keeps them in its variables (port_peri, adxt, gd_sys_hn, ...). Those addresses move whenever the exe is
 * rebuilt, though the game is the same, so the hashes that recordings check skip any word equal to one of them
 * (savestate.c). Found on 2026-11-20 by comparing the game's .bss on two builds: those were the only words that
 * differed.
 */

#include <stddef.h>
#include <stdint.h>

#include "naomi_host.h"

#define MAX_HANDLES 128

static uint32_t handles[MAX_HANDLES];
static int handle_count;

void host_handle_note(const void* p) {
    uint32_t v = (uint32_t)(uintptr_t)p;
    int i;

    if (v == 0) {
        return;
    }
    for (i = 0; i < handle_count; i++) {
        if (handles[i] == v) {
            return;
        }
    }
    if (handle_count < MAX_HANDLES) {
        handles[handle_count++] = v;
    }
}

int host_handle_is(uint32_t v) {
    int i;
    for (i = 0; i < handle_count; i++) {
        if (handles[i] == v) {
            return 1;
        }
    }
    return 0;
}

int host_handle_count(void) {
    return handle_count;
}
