/*
 * naomi_board.c  The NAOMI board as the game sees it: main RAM at NAOMI_RAM_BASE (the game keeps fixed
 * addresses there), the program image, the game as a coroutine that yields in nlWaitVSync, interrupts
 */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#elif defined(__linux__)
#include <errno.h>
#include <sys/mman.h>
#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000    /* an older kernel takes it as a hint, checked below */
#endif
#endif

#include "naomi_host.h"
#include "naomi_input.h"
#include "coro.h"
#include "prof.h"
#include "nl_port.h"
#include "snd.h"

typedef int (*INTR_FUNC)(void);

static const HOST_PROGRAM* program;
static coro* host_coro;
static coro* game_coro;
static INTR_FUNC intr[8];
static int render_done;
static unsigned frames;
static int ram_write_watch;
static void (*stop_fn)(void);
static void (*frame_fn)(void);
static int arcade;              /* the cartridge's program, not the Dreamcast's */

/* the dirty-page consumers (see naomi_ram_dirty_take) */
static unsigned dirty_users;                            /* bit per enabled consumer */
#ifdef _WIN32
#define DIRTY_PAGES NAOMI_RAM_PAGES
static void* dirty_addrs[NAOMI_RAM_PAGES];
#else
#define DIRTY_PAGES 1u                  /* no write watch: nothing to hold */
#endif
static uint8_t dirty_map[NAOMI_DIRTY_USERS][DIRTY_PAGES];

static void dirty_fill(int user) {
    memset(dirty_map[user], 1, DIRTY_PAGES);
}

static void dirty_fill_all(void) {
    int u;
    for (u = 0; u < NAOMI_DIRTY_USERS; u++) {
        if (dirty_users & (1u << u)) {
            dirty_fill(u);
        }
    }
}

#ifdef __3DS__
int ctr_log_line(const char* fmt, va_list ap);  /* port/ctr/ctr_log.c: queued for a thread to write */
#endif
#ifdef __PSP__
void psp_log_line(const char* fmt, va_list ap); /* port/psp/psp_log.c: written through to the file */
#endif

void (*host_crumb)(const char* what);

static FILE* log_file;
static int log_init;

void host_log(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
#ifdef __3DS__
    if (ctr_log_line(fmt, ap)) {
        va_end(ap);
        return;
    }
#endif
#ifdef __PSP__
    psp_log_line(fmt, ap);
    va_end(ap);
    return;
#endif
#if !defined(__3DS__) && !defined(__PSP__)
    if (!log_init) {
        /* MVC2_LOG: "0" writes no log file; a value other than "0" and "1" is the path of the log file (a process that
           runs beside the game, like the background seal, keeps its own and leaves mvc2.log alone); otherwise
           mvc2.log in the save folder */
        const char* env = getenv("MVC2_LOG");
        log_init = 1;
        if (env != NULL && env[0] != 0 && strcmp(env, "0") != 0 && strcmp(env, "1") != 0) {
            log_file = fopen(env, "w");
        } else if (env == NULL || strcmp(env, "0") != 0) {
            log_file = fopen(host_save_path("mvc2.log"), "w");
        }
    }
    if (log_file != NULL) {
        va_list ap_file;
        va_copy(ap_file, ap);
        fprintf(log_file, "[%u] ", frames);
        vfprintf(log_file, fmt, ap_file);
        va_end(ap_file);
        fputc('\n', log_file);
        fflush(log_file);
    }
#endif
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    fflush(stderr);
}

/* whether an environment variable is set to something other than "0": the game's own getenv is a stub */
int host_env_on(const char* name) {
    const char* v = getenv(name);
    return v != NULL && strcmp(v, "0") != 0;
}

/* a float returned to a caller expecting an int stays on the x87 stack, which then fills */
static void x87_check(void) {
#if defined(__i386__)
    static int reported;
    /* Keep fnstenv in host .bss so CPU global x87 FIP/FDP pointers never land on game_coro's stack. */
    static unsigned short env[14];
    int i, n = 0;
    __asm__ volatile("fnstenv %0" : "=m"(env));
    __asm__ volatile("fldenv %0" : : "m"(env));
    for (i = 0; i < 8; i++) {
        n += (env[4] >> (i * 2) & 3) != 3;
    }
    if (n != 0) {
        if (reported++ < 10) {
            host_log("x87 stack holds %d at frame %u: a float returned to a caller that takes an int?", n, frames);
        }
        __asm__ volatile("fninit");
    }
#endif
}

static const char* stub_name[512];
static unsigned stub_calls[512];
static int nstubs;

void host_stub(const char* name) {
    int i;
    for (i = 0; i < nstubs; i++) {
        if (stub_name[i] == name) {
            stub_calls[i]++;
            return;
        }
    }
    if (nstubs < 512) {
        stub_name[nstubs] = name;
        stub_calls[nstubs++] = 1;
    }
    host_log("stub: %s (frame %u)", name, frames);
}

void host_stub_report(void) {
    int i;
    for (i = 0; i < nstubs; i++) {
        host_log("calls: %8u %s", stub_calls[i], stub_name[i]);
    }
}

/* first thing in main(), before SDL or a GPU driver takes the addresses */
uint32_t host_ram_size = NAOMI_RAM_SIZE;

int naomi_map_ram(void) {
#ifdef _WIN32
    void* p = VirtualAlloc((void*)(uintptr_t)NAOMI_RAM_BASE, NAOMI_RAM_SIZE,
                           MEM_RESERVE | MEM_COMMIT | MEM_WRITE_WATCH, PAGE_READWRITE);
    if (p == (void*)(uintptr_t)NAOMI_RAM_BASE) {
        ram_write_watch = 1;
        naomi_ram_dirty_enable(NAOMI_DIRTY_SAVESTATE);
    } else {
        p = VirtualAlloc((void*)(uintptr_t)NAOMI_RAM_BASE, NAOMI_RAM_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        ram_write_watch = 0;
    }
    if (NAOMI_RAM_BASE != SH4_RAM_BASE) {
        /* with the RAM moved, an SH-4 address that was not moved faults */
        VirtualAlloc((void*)(uintptr_t)SH4_RAM_BASE, SH4_RAM_SIZE, MEM_RESERVE, PAGE_NOACCESS);
    }
    return p == (void*)(uintptr_t)NAOMI_RAM_BASE;
#elif defined(__3DS__)
    extern int ctr_ram_mapped;      /* mapped before libctru's heaps (port/ctr/main_3ds.c) */
    return ctr_ram_mapped;
#elif defined(__PSP__)
    extern int psp_ram_mapped;      /* taken before newlib's heap (port/psp/psp_mem.c) */
    return psp_ram_mapped;
#elif defined(__linux__)
    void* want = (void*)(uintptr_t)NAOMI_RAM_BASE;
    void* p = mmap(want, NAOMI_RAM_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (p == MAP_FAILED) {
        host_log("main RAM: %s at %08X", strerror(errno), NAOMI_RAM_BASE);
        return 0;
    }
    if (p != want) {
        host_log("main RAM: the kernel gave %p, not %08X", p, NAOMI_RAM_BASE);
        munmap(p, NAOMI_RAM_SIZE);
        return 0;
    }
    return 1;
#else
    return 0;
#endif
}

/* as the boot ROM loads it, from the cartridge header's table */
static int load_program(void) {
    static uint8_t hdr[0x500];
    int i;
    if (!naomi_rom_read(0, hdr, sizeof hdr) || memcmp(hdr, "NAOMI", 5) != 0) {
        host_log("not a NAOMI cartridge");
        return 0;
    }
    for (i = 0; i < 8; i++) {
        uint32_t src, dst, size;
        memcpy(&src, hdr + 0x360 + i * 12, 4);
        memcpy(&dst, hdr + 0x364 + i * 12, 4);
        memcpy(&size, hdr + 0x368 + i * 12, 4);
        if (src == 0xFFFFFFFF) {
            break;
        }
        if (dst < SH4_RAM_BASE || dst + size > SH4_RAM_BASE + NAOMI_RAM_SIZE || !naomi_rom_read(src, HOST_RAM(dst), size)) {
            return 0;
        }
    }
    return 1;
}

/* the data stays where it loaded; its words that point at the C's routines or data are moved */
static void init_data(void) {
    const HOST_RELOC* r;
    for (r = program->reloc; r->at != NULL; r++) {
        uint32_t v = (uint32_t)(uintptr_t)r->to;
        memcpy(r->at, &v, 4);
    }
}

static void game_entry(void* arg) {
    (void)arg;
    HOST_CRUMB("the game's main");
    program->main();
    host_log("the game's main() returned");
    for (;;) {
        coro_switch(host_coro);
    }
}

/* the game's deepest use is about 29 KB */
#if defined(__3DS__) || defined(__PSP__)
#define GAME_STACK (256u << 10)
#else
#define GAME_STACK (1u << 20)
#endif

void board_start(const HOST_PROGRAM* prog) {
    program = prog;
    HOST_CRUMB("init_data");
    init_data();
    host_coro = coro_self();
    HOST_CRUMB("coro_create");
    game_coro = coro_create(game_entry, NULL, GAME_STACK);
    HOST_CRUMB("board started");
}

void board_at_stop(void (*fn)(void)) {
    stop_fn = fn;
}

void board_at_frame(void (*fn)(void)) {
    frame_fn = fn;
}

/* between frames: the game, waiting in nlWaitVSync, is dropped there */
void board_stop(void) {
    if (stop_fn != NULL) {
        stop_fn();
    }
    frame_fn = NULL;
    if (game_coro != NULL) {
        coro_delete(game_coro);
        game_coro = NULL;
    }
    naomi_rom_close();
    nl_tex_free_all();
    snd_free();
    memset((void*)(uintptr_t)NAOMI_RAM_BASE, 0, host_ram_size);
    arcade = 0;
}

/* a restart clears this file's variables: the write watch flag and the dirty consumers are carried across, and a
   restored consumer starts with every page dirty, as RAM was cleared and loaded behind its back */
void board_preserve_restart(int restore, void** out_log, int* out_log_init, int* out_ww, unsigned* out_dirty_users) {
    if (!restore) {
#ifndef __3DS__
        *out_log = log_file;
        *out_log_init = log_init;
#else
        *out_log = NULL;
        *out_log_init = 0;
#endif
        *out_ww = ram_write_watch;
        *out_dirty_users = dirty_users;
    } else {
#ifndef __3DS__
        log_file = (FILE*)(*out_log);
        log_init = *out_log_init;
#endif
        ram_write_watch = *out_ww;
        dirty_users = *out_dirty_users;
        dirty_fill_all();
    }
}

int naomi_init(const HOST_PROGRAM* prog, const char* rom_path) {
    if (host_ram_size < SH4_RAM_SIZE) {
        host_log("the arcade program needs 32 MB of RAM: this build maps %u KB", (unsigned)host_ram_size >> 10);
        return 0;
    }
    if (!naomi_rom_open(rom_path) || !load_program()) {
        return 0;
    }
    arcade = 1;
    board_start(prog);
    return 1;
}

void naomi_run_frame(void) {
    PROF_START(t0);
    frames++;
    render_done = 0;
    nla_frame_input();
    if (frame_fn != NULL) {
        frame_fn();
    }
    PROF_STOP(PZ_GAME_SETUP, t0);
    if (intr[1] != NULL) {
        PROF_START(t1);
        intr[1]();                  /* vertical blank in */
        PROF_STOP(PZ_GAME_IRQ, t1);
    }
    if (frames == 1) {
        HOST_CRUMB("the first switch to the game");
    }
    coro_switch(game_coro);
    host_present();
}

__attribute__((section(".text.nlhot"))) unsigned host_frame(void) {
    return frames;
}

/* the render started at the last nlWaitVSync ends at the game's first poll */
void host_poll(void) {
    if (!render_done) {
        render_done = 1;
        if (intr[0] != NULL) {
            PROF_START(t0);
            intr[0]();
            PROF_STOP(PZ_GAME_IRQ, t0);
        }
    }
}

void nlWaitVSync(void) {
    x87_check();
    nl_tex_frame();
    coro_switch(host_coro);
}

void nlInitInterrupt(void) {
}

void nlSetIntrFunction(int no, INTR_FUNC f) {
    if (no >= 0 && no < 8) {
        intr[no] = f;
    }
}

/* the general timer, which counts the time played: set to 4, it counts 48828 a second; here it
   follows the frames, so that a run is the same every time */
static unsigned tmr_base;

void syTmrGenSetClock(int32_t clock) {
    (void)clock;
}

void syTmrGenStart(void) {
    tmr_base = frames;
}

void syTmrGenSetCount(uint32_t count) {
    (void)count;
    tmr_base = frames;
}

uint32_t syTmrGenGetCount(void) {
    return (uint32_t)((frames - tmr_base) * 48828u / 60u);
}

/* Shinobi's timer, in microseconds: it follows the frames and moves on a little each read, so a run
   is the same every time */
static unsigned frame_polls, polls_frame;

uint32_t syTmrGetCount(void) {
    host_poll();
    if (polls_frame != frames) {
        polls_frame = frames;
        frame_polls = 0;
    }
    if (frame_polls < 16000) {
        frame_polls++;
    }
    return frames * 16683u + frame_polls;
}

uint32_t syTmrDiffCount(uint32_t start, uint32_t end) {
    return end - start;
}

uint32_t syTmrCountToMicro(uint32_t count) {
    return count;
}

/* SHC's interrupt mask built-ins */
static int imask;
static int32_t rom_us;    /* nlSysMetricsCpuPowerGet's: the ROM's reads in the frame */

int host_get_imask(void) {
    return imask;
}

void host_set_imask(int mask) {
    imask = mask;
}

typedef struct {
    INTR_FUNC intr[8];
    int render_done;
    unsigned frames;
    unsigned frame_polls;
    unsigned polls_frame;
    unsigned tmr_base;
    int32_t rom_us;
    int imask;
    uint32_t host_fills;
} NAOMI_BOARD_STATE;

const HOST_PROGRAM* board_program(void) {
    return program;
}

coro* board_game_coro(void) {
    return game_coro;
}

int naomi_ram_has_write_watch(void) {
    return ram_write_watch;
}

/* The OS write watch is one global record: reading it with a reset clears it for everyone. So each consumer has a
   bitmap of its own (one byte per page). A collect reads the OS record, resets it and ORs the pages into the bitmap of
   every enabled consumer; a consumer reads and clears only its own, so none can hide a page from another. */
/* the pages written since the last collect go to every consumer; 0 if the OS would not say (then every page is dirty
   for everyone: nothing is known) */
static int dirty_collect(void) {
#ifdef _WIN32
    ULONG_PTR cnt = NAOMI_RAM_PAGES, i;
    ULONG gran = 0;
    if (!ram_write_watch) {
        return 0;
    }
    if (GetWriteWatch(WRITE_WATCH_FLAG_RESET, (void*)(uintptr_t)NAOMI_RAM_BASE, NAOMI_RAM_SIZE, dirty_addrs, &cnt,
                      &gran) != 0) {
        dirty_fill_all();
        return 0;
    }
    for (i = 0; i < cnt; i++) {
        uintptr_t a = (uintptr_t)dirty_addrs[i];
        if (a >= NAOMI_RAM_BASE && a < NAOMI_RAM_BASE + NAOMI_RAM_SIZE) {
            uint32_t pg = (uint32_t)((a - NAOMI_RAM_BASE) / NAOMI_RAM_PAGE);
            int u;
            for (u = 0; u < NAOMI_DIRTY_USERS; u++) {
                if (dirty_users & (1u << u)) {
                    dirty_map[u][pg] = 1;
                }
            }
        }
    }
    return 1;
#else
    return 0;
#endif
}

void naomi_ram_dirty_enable(int user) {
    dirty_users |= 1u << user;
    dirty_fill(user);                   /* nothing is known about the pages yet */
}

void naomi_ram_dirty_disable(int user) {
    dirty_users &= ~(1u << user);
}

int naomi_ram_dirty_take(int user, uint8_t* out) {
    if (!(dirty_users & (1u << user)) || !ram_write_watch || out == NULL) {
        return 0;
    }
    if (!dirty_collect()) {
        memset(dirty_map[user], 0, DIRTY_PAGES);    /* the caller compares everything, so it is in step */
        return 0;
    }
    memcpy(out, dirty_map[user], DIRTY_PAGES);
    memset(dirty_map[user], 0, DIRTY_PAGES);
    return 1;
}

void naomi_ram_dirty_clear(int user) {
    if ((dirty_users & (1u << user)) && ram_write_watch) {
        dirty_collect();                /* the others keep the pages written until now */
    }
    memset(dirty_map[user], 0, DIRTY_PAGES);
}

size_t naomi_board_state_size(void) {
    return sizeof(NAOMI_BOARD_STATE);
}

void naomi_board_state_save(void* out) {
    NAOMI_BOARD_STATE s;
    memcpy(s.intr, intr, sizeof intr);
    s.render_done = render_done;
    s.frames = frames;
    s.frame_polls = frame_polls;
    s.polls_frame = polls_frame;
    s.tmr_base = tmr_base;
    s.rom_us = rom_us;
    s.imask = imask;
    s.host_fills = host_fills;
    memcpy(out, &s, sizeof s);
}

void naomi_board_state_load(const void* in) {
    NAOMI_BOARD_STATE s;
    memcpy(&s, in, sizeof s);
    memcpy(intr, s.intr, sizeof intr);
    render_done = s.render_done;
    frames = s.frames;
    frame_polls = s.frame_polls;
    polls_frame = s.polls_frame;
    tmr_base = s.tmr_base;
    rom_us = s.rom_us;
    imask = s.imask;
    host_fills = s.host_fills;
}

uint64_t naomi_board_state_hash(void) {
    uint64_t h = 14695981039346656037ULL;
    uint32_t vals[8];
    int i;
    vals[0] = (uint32_t)render_done;
    vals[1] = (uint32_t)frames;
    vals[2] = (uint32_t)frame_polls;
    vals[3] = (uint32_t)polls_frame;
    vals[4] = (uint32_t)tmr_base;
    vals[5] = (uint32_t)rom_us;
    vals[6] = (uint32_t)imask;
    vals[7] = host_fills;
    for (i = 0; i < 8; i++) {
        h ^= vals[i];
        h *= 1099511628211ULL;
    }
    return h;
}

void cache_inv(void* p, int size) {
    (void)p;
    (void)size;
}

void cache_purge(void* p, int size) {
    (void)p;
    (void)size;
}

static int trace_rom(void) {
    static int on = -1;
    if (on < 0) {
        on = getenv("MVC2_TRACE_ROM") != NULL;
    }
    return on;
}

int nlaReadROMDMA(uint32_t offset, char* dst, uint32_t size, int wait) {
    (void)wait;
    rom_us += (int32_t)((uint64_t)size * 104 / 2048);
    if (trace_rom()) {
        host_log("rom %08X -> %08X %X", offset, (uint32_t)(uintptr_t)dst, size);
    }
    host_fills++;
#ifdef __3DS__
    if (ctr_rom_dma(offset, dst, size)) {
        return 0;
    }
#endif
    if (!naomi_rom_read(offset, dst, size)) {
        host_log("ROM read past the end: %08X + %X", offset, size);
        return -1;
    }
    return 0;
}

/* the cartridge unpacks it on the way */
void nlaNRSDecodeRead(uint32_t offset, char* dst, uint32_t size, int wait) {
    (void)wait;
    if (trace_rom()) {
        host_log("packed %08X -> %08X %X", offset, (uint32_t)(uintptr_t)dst, size);
    }
    host_fills++;
#ifdef __3DS__
    if (ctr_rom_packed(offset, dst, size)) {
        return;
    }
#endif
    naomi_m1_read(offset, (uint8_t*)dst, size);
}

int nlaCheckWaitROMDMA(void) {
    return 1;
}

void* host_malloc(uint32_t size) {
    return calloc(1, size);
}

/* The frame's CPU time so far in microseconds, from the board's timer. The load queue reads (15000 - it) / speed blocks
   of 2 KB a frame, speed being the time sys_data_load measured one block's read to take. As Flycast times them: 104 for
   each block read since the frame began, and 6600 for the work before the queue runs (6500 to 7500 there), so it reads
   80 blocks (160 KB) a frame and the first fight's 7.5 MB in 52 frames, as Flycast does; the frames the game waits for
   its loads advance its random numbers. On the 3DS, whose SD card streams the ROM, the queue reads 116 KB a frame
   (speed 256 at 0), or MVC2_LOAD_KB=n. The Dreamcast's program reads its disc apart from it and paces only copies by
   it, so it is given 0. */
void nlSysMetricsCpuPowerStart(void) {
    rom_us = 0;
}
int32_t nlSysMetricsCpuPowerGet(void) {
#ifdef __3DS__
    static int32_t used = -1;
    if (!arcade) {
        return 0;
    }
    if (used < 0) {
        const char* e = getenv("MVC2_LOAD_KB");
        int32_t blocks = e != NULL ? atoi(e) / 2 : 0;
        used = blocks <= 0 || blocks >= 15000 / 256 ? 0 : 15000 - blocks * 256;
        if (used > 0) {
            host_log("load queue: %ld KB a frame (MVC2_LOAD_KB)", (long)blocks * 2);
        }
    }
    return used;
#else
    return arcade ? 6600 + rom_us : 0;
#endif
}
