/*
 * host_handles.c  The handles the port's Dreamcast library shims give the game
 *
 * pdGetPeripheral, ADXT_Create, gdFsGetSysHn and gdFsOpen return the addresses of the port's own objects, and the
 * game keeps them in its variables (port_peri, adxt, gd_sys_hn, ...). Those addresses move whenever the exe is
 * rebuilt, though the game is the same, so the hashes that recordings check skip any word equal to one of them
 * (savestate.c). Found on 2026-11-20 by comparing the game's .bss on two builds: those were the only words that
 * differed.
 *
 * Skipping by value has a cost: game data that happens to hold a handle's value is skipped too. With the objects at
 * exe addresses, that made the hash depend on the build: on 2026-11-21 a build whose pad info sat at 0x00786400
 * skipped a word of the select screen's character data holding that value, and a session recorded on another build
 * failed to verify. So on Windows and Linux the objects live in slots at fixed addresses (HOST_HANDLE_BASE), the
 * same on every build, and a word is skipped on every build alike. The 3DS and the PSP keep them in the exe.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__) && !defined(__3DS__) && !defined(__PSP__)
#include <errno.h>
#include <sys/mman.h>
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000    /* an older kernel takes it as a hint, checked below */
#endif
#define HANDLES_MMAP 1
#endif

#include "naomi_host.h"

#define SLOT_SIZE 0x20000u
#define ARENA_SIZE (HOST_SLOTS * SLOT_SIZE)
/* each object this far into its slot: the handles' values are then irregular words, which game data is unlikely to
   hold. A round one is not: at 0x1F000000, the pad info's value was in the game's .bss by frame 180. */
#define SLOT_SKEW 0x6D48u

/* linked outside the host's span (restart.c), so a restart keeps it: the mapping outlives restarts too */
static uint8_t* arena;

void host_handles_map(void) {
    void* want = (void*)(uintptr_t)HOST_HANDLE_BASE;
    void* p = NULL;
    if (arena != NULL) {
        return;
    }
#ifdef _WIN32
    p = VirtualAlloc(want, ARENA_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
#elif defined(HANDLES_MMAP)
    p = mmap(want, ARENA_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED) {
        p = NULL;
    } else if (p != want) {
        munmap(p, ARENA_SIZE);
        p = NULL;
    }
#else
    (void)want;
    return;
#endif
    if (p != want) {
        host_log("host handles: %08X is taken; they stay in the exe, and recordings' hashes depend on its build",
                 HOST_HANDLE_BASE);
        return;
    }
    arena = (uint8_t*)p;
}

void* host_handle_slot(int slot, size_t size, void* fallback) {
    void* p;
    if (arena == NULL || slot < 0 || slot >= HOST_SLOTS) {
        p = fallback;
    } else if (size > SLOT_SIZE - SLOT_SKEW) {
        host_log("host handles: slot %d needs %u bytes, more than %u", slot, (unsigned)size, SLOT_SIZE - SLOT_SKEW);
        p = fallback;
    } else {
        p = arena + (size_t)slot * SLOT_SIZE + SLOT_SKEW;
    }
    memset(p, 0, size);
    return p;
}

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
