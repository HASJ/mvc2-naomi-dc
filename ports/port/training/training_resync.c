/*
 * training_resync.c  Resync points: the recorder's journal, the points in a session file and the seal (see
 * training_resync.h)
 *
 * Journal file (little endian): "MVC2J\x01", then the byte sizes of the image's regions (ram, data, bss: u32 each);
 * then records: check u32 (0xFFFFFFFF for the base), frame u32, page_count u32, raw_len u32, comp_len u32, and the
 * deflated raw bytes. raw: page_count u32, page_count page indexes u32, then 4096 bytes per page. The pages are those
 * of ram, data and bss, then one of port state (the nlmath random word). The base holds every non-zero page of the
 * state when the journal began; a record holds the pages that differ from the record before.
 * A resync point in a session file has the same raw layout. The journal, the seal and the spawn are generic (trrs_*)
 * and take what differs per kind of file (how to play it, how to write the points back) as arguments; the trsess_*
 * functions are the session's use of them.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include "training_resync.h"
#include "training_rec.h"
#include "training_play.h"
#include "playback.h"
#include "naomi_host.h"
#include "savestate.h"
#include "sdl_front.h"
#include "miniz.h"

extern void nlmath_state_save(unsigned int* rng);
extern void nlmath_state_load(const unsigned int* rng);

#define PAGE 4096u
#define JOURNAL_BASE 0xFFFFFFFFu
#define JOURNAL_LEVEL 1
#define POINT_LEVEL 6
#define RECORD_BYTES 20u

static void put_u32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static uint32_t get_u32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static double now_ms(void) {
    return (double)SDL_GetPerformanceCounter() * 1000.0 / (double)SDL_GetPerformanceFrequency();
}

/* ---- The image ---- */

typedef struct IMG {
    uint8_t* mem;                       /* ram pages, then data pages, then bss pages */
    uint32_t ram_n, data_n, bss_n;      /* the bytes of each region */
    uint32_t ram_pg, data_pg, bss_pg, pages;    /* pages: those of the three regions, then one page of port state */
} IMG;

/* an image's shape from the live program's regions (or from sizes a file or journal gave) */
static void img_shape(IMG* g, uint32_t ram_n, uint32_t data_n, uint32_t bss_n) {
    memset(g, 0, sizeof *g);
    g->ram_n = ram_n;
    g->data_n = data_n;
    g->bss_n = bss_n;
    g->ram_pg = (ram_n + PAGE - 1u) / PAGE;
    g->data_pg = (data_n + PAGE - 1u) / PAGE;
    g->bss_pg = (bss_n + PAGE - 1u) / PAGE;
    g->pages = g->ram_pg + g->data_pg + g->bss_pg + 1u;
}

static int img_shape_live(IMG* g) {
    const HOST_PROGRAM* prog = board_program();

    if (prog == NULL) {
        return 0;
    }
    img_shape(g, (uint32_t)NAOMI_RAM_SIZE, (uint32_t)(prog->span.data_end - prog->span.data),
              (uint32_t)(prog->span.bss_end - prog->span.bss));
    return 1;
}

static int img_same_shape(const IMG* a, const IMG* b) {
    return a->ram_n == b->ram_n && a->data_n == b->data_n && a->bss_n == b->bss_n;
}

/* a zeroed image of the live program's shape */
static int img_alloc(IMG* g) {
    if (!img_shape_live(g)) {
        return 0;
    }
    g->mem = (uint8_t*)calloc(g->pages, PAGE);
    if (g->mem == NULL) {
        memset(g, 0, sizeof *g);
        return 0;
    }
    return 1;
}

static void img_free(IMG* g) {
    free(g->mem);
    memset(g, 0, sizeof *g);
}

/* The last page holds port state outside the hash that the game's results depend on: the nlmath random word (effects
   draw from it, so after a resync the game would otherwise spread them differently from the recording). It is
   pointer-free; the rest of the page is zero. */
static uint32_t extra_page(const IMG* g) {
    return g->pages - 1u;
}

/* where the live bytes of page p are: how many of its PAGE bytes belong to the region, and whether the region's words
   are the program's (a library handle in one is stored as 0) */
typedef struct PGREF {
    uint8_t* live;
    uint32_t len;
    int words;
} PGREF;

static PGREF page_ref(const IMG* g, uint32_t p) {
    const HOST_PROGRAM* prog = board_program();
    PGREF r;
    uint8_t* base;
    uint32_t off, n;

    if (p < g->ram_pg) {
        base = (uint8_t*)(uintptr_t)NAOMI_RAM_BASE;
        off = p * PAGE;
        n = g->ram_n;
        r.words = 0;
    } else if (p < g->ram_pg + g->data_pg) {
        base = (uint8_t*)prog->span.data;
        off = (p - g->ram_pg) * PAGE;
        n = g->data_n;
        r.words = 1;
    } else {
        base = (uint8_t*)prog->span.bss;
        off = (p - g->ram_pg - g->data_pg) * PAGE;
        n = g->bss_n;
        r.words = 1;
    }
    r.live = base + off;
    r.len = n - off > PAGE ? PAGE : n - off;
    return r;
}

static void zero_handles(uint8_t* b, uint32_t n) {
    uint32_t i, w;

    if (host_handle_count() <= 0) {
        return;
    }
    for (i = 0; i + 4u <= n; i += 4u) {
        memcpy(&w, b + i, 4);
        if (w != 0 && host_handle_is(w)) {
            memset(b + i, 0, 4);
        }
    }
}

/* page p as the live game holds it, in the image's form: PAGE bytes, the region's end padded with zeros, handles as 0.
   A whole page of RAM is the live memory itself; any other goes through buf */
static const uint8_t* live_page(const IMG* g, uint32_t p, uint8_t* buf) {
    PGREF r;

    if (p == extra_page(g)) {
        memset(buf, 0, PAGE);
        nlmath_state_save((unsigned int*)buf);
        return buf;
    }
    r = page_ref(g, p);
    if (!r.words && r.len == PAGE) {
        return r.live;
    }
    memset(buf, 0, PAGE);
    memcpy(buf, r.live, r.len);
    if (r.words) {
        zero_handles(buf, r.len);
    }
    return buf;
}

/* writes page p of the image into the live game where it differs; a word the image holds as 0 where the live one is a
   handle stays */
static void apply_page(const IMG* g, uint32_t p) {
    PGREF r;
    const uint8_t* src = g->mem + (size_t)p * PAGE;
    uint32_t i, w, v;

    if (p == extra_page(g)) {
        unsigned int rng;
        memcpy(&rng, src, sizeof rng);
        nlmath_state_load(&rng);
        return;
    }
    r = page_ref(g, p);
    if (!r.words) {
        if (memcmp(r.live, src, r.len) != 0) {
            memcpy(r.live, src, r.len);
        }
        return;
    }
    for (i = 0; i + 4u <= r.len; i += 4u) {
        memcpy(&w, r.live + i, 4);
        memcpy(&v, src + i, 4);
        if (v != w && !(v == 0 && host_handle_is(w))) {
            memcpy(r.live + i, &v, 4);
        }
    }
    for (; i < r.len; i++) {
        r.live[i] = src[i];
    }
}

static void img_apply(const IMG* g) {
    uint32_t p;
    for (p = 0; p < g->pages; p++) {
        apply_page(g, p);
    }
}

/* the hash trsess_hash gives the state the image holds */
static uint64_t img_hash(const IMG* g) {
    const uint8_t* data = g->mem + (size_t)g->ram_pg * PAGE;
    return savestate_game_hash_blocks(g->mem, g->ram_n, data, g->data_n, data + (size_t)g->data_pg * PAGE, g->bss_n);
}

/* the pages of a that differ from b's; idx has room for every page. Returns how many */
static uint32_t img_diff(const IMG* a, const IMG* b, uint32_t* idx) {
    uint32_t p, n = 0;
    for (p = 0; p < a->pages; p++) {
        if (memcmp(a->mem + (size_t)p * PAGE, b->mem + (size_t)p * PAGE, PAGE) != 0) {
            idx[n++] = p;
        }
    }
    return n;
}

/* the raw bytes of a record: the pages idx[0..n) of the image */
static uint8_t* raw_build(const IMG* g, const uint32_t* idx, uint32_t n, uint32_t* raw_len) {
    size_t len = 4u + (size_t)n * (4u + PAGE);
    uint8_t* raw = (uint8_t*)malloc(len);
    uint32_t i;

    if (raw == NULL || len > 0xFFFFFFFFu) {
        free(raw);
        return NULL;
    }
    put_u32(raw, n);
    for (i = 0; i < n; i++) {
        put_u32(raw + 4u + 4u * i, idx[i]);
        memcpy(raw + 4u + 4u * n + (size_t)i * PAGE, g->mem + (size_t)idx[i] * PAGE, PAGE);
    }
    *raw_len = (uint32_t)len;
    return raw;
}

/* puts a record's pages into the image; 0 if its layout is not what raw_build makes for this image */
static int raw_apply(IMG* g, const uint8_t* raw, uint32_t raw_len) {
    uint32_t n, i, p;

    if (raw_len < 4u) {
        return 0;
    }
    n = get_u32(raw);
    if (n > g->pages || (size_t)raw_len != 4u + (size_t)n * (4u + PAGE)) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        p = get_u32(raw + 4u + 4u * i);
        if (p >= g->pages) {
            return 0;
        }
        memcpy(g->mem + (size_t)p * PAGE, raw + 4u + 4u * n + (size_t)i * PAGE, PAGE);
    }
    return 1;
}

static uint8_t* pack(const uint8_t* raw, uint32_t raw_len, int level, uint32_t* comp_len) {
    mz_ulong cap = mz_compressBound(raw_len), got;
    uint8_t* comp = (uint8_t*)malloc(cap);
    uint8_t* small;

    if (comp == NULL) {
        return NULL;
    }
    got = cap;
    if (mz_compress2(comp, &got, raw, raw_len, level) != MZ_OK) {
        free(comp);
        return NULL;
    }
    small = (uint8_t*)realloc(comp, got);
    *comp_len = (uint32_t)got;
    return small != NULL ? small : comp;
}

static uint8_t* unpack(const uint8_t* comp, uint32_t comp_len, uint32_t raw_len) {
    mz_ulong got = raw_len;
    uint8_t* raw = (uint8_t*)malloc(raw_len);

    if (raw == NULL) {
        return NULL;
    }
    if (mz_uncompress(raw, &got, comp, comp_len) != MZ_OK || got != raw_len) {
        free(raw);
        return NULL;
    }
    return raw;
}

/* the most a record of an image can hold */
static uint32_t max_raw(const IMG* g) {
    return 4u + g->pages * (4u + PAGE);
}

/* ---- The journal, while recording ---- */

/* MVC2_JOURNAL_VERIFY=1 (0: off) makes every record also compare every page; by default only in a test run */
static int journal_verify_wanted(void) {
    const char* e = getenv("MVC2_JOURNAL_VERIFY");

    return e != NULL ? atoi(e) != 0 : host_is_headless();
}

/* A record is built on the game thread (the page compare and copy, the raw bytes) and handed to a writer thread, which
   deflates it and writes it. The queue is a FIFO of jobs, bounded by the raw bytes queued; a record is never dropped,
   as the file is a chain of deltas and a missing record would spoil every later one. */
#define JOURNAL_QUEUE_BYTES (128u * 1024u * 1024u)

typedef struct JOB {
    struct JOB* next;
    uint8_t* raw;
    uint32_t check, frame, pages, raw_len;
} JOB;

static struct {
    FILE* f;
    char path[260];
    IMG shadow;             /* the state of the record before, to find the pages that changed */
    uint32_t* idx;          /* scratch: the changed pages */
    int use_ww;             /* the RAM pages to compare come from the write watch (else all of them) */
    uint8_t* dirty;         /* scratch: the RAM pages written since the record before, one byte each */
    uint8_t* raw_dbss;      /* the live bytes of the data and bss pages as of the record before (handles not zeroed) */
    uint32_t handles;       /* host_handle_count() at the record before: more handles change what a page reads as */
    int verify;             /* every record also compares every page, to catch one the fast compare missed */
    SDL_AtomicInt bad;      /* a write failed: the file is not usable (set by either thread) */
    /* the queue, under mu */
    SDL_Mutex* mu;
    SDL_Condition* job_cv;  /* the writer waits here for a job */
    SDL_Condition* room_cv; /* the game thread waits here for room in the queue */
    JOB *head, *tail;
    uint64_t queued;        /* raw bytes of the jobs queued and the one being written */
    int closing;            /* no more jobs will come */
    int discard;            /* the file is going to be deleted: drop the jobs without writing them */
    SDL_Thread* th;
    /* game thread statistics */
    uint32_t records, base_frame, last_frame;
    double ms, ms_worst, wait_ms;
    uint64_t ram_compared;  /* RAM pages compared in the records after the base */
    /* writer statistics: read only after the thread is joined */
    uint32_t written;
    uint64_t bytes;
    double w_ms, w_worst;
} J;

int trrs_journal_active(void) {
    return J.f != NULL;
}

static void journal_mark_bad(void) {
    SDL_SetAtomicInt(&J.bad, 1);
}

static int journal_is_bad(void) {
    return SDL_GetAtomicInt(&J.bad) != 0;
}

/* deflates and writes one job */
static int journal_write(const JOB* job) {
    uint8_t hdr[RECORD_BYTES];
    uint32_t comp_len = 0;
    uint8_t* comp = pack(job->raw, job->raw_len, JOURNAL_LEVEL, &comp_len);
    int ok;

    if (comp == NULL) {
        return 0;
    }
    put_u32(hdr, job->check);
    put_u32(hdr + 4, job->frame);
    put_u32(hdr + 8, job->pages);
    put_u32(hdr + 12, job->raw_len);
    put_u32(hdr + 16, comp_len);
    ok = fwrite(hdr, 1, sizeof hdr, J.f) == sizeof hdr && fwrite(comp, 1, comp_len, J.f) == comp_len;
    free(comp);
    J.bytes += RECORD_BYTES + comp_len;
    return ok;
}

static int SDLCALL journal_writer(void* arg) {
    (void)arg;
    for (;;) {
        JOB* job;
        int skip;

        SDL_LockMutex(J.mu);
        while (J.head == NULL && !J.closing) {
            SDL_WaitCondition(J.job_cv, J.mu);
        }
        job = J.head;
        if (job == NULL) {
            SDL_UnlockMutex(J.mu);
            break;
        }
        J.head = job->next;
        if (J.head == NULL) {
            J.tail = NULL;
        }
        skip = J.discard;
        SDL_UnlockMutex(J.mu);

        if (!skip && !journal_is_bad()) {
            double t0 = now_ms(), dt;
            if (!journal_write(job)) {
                journal_mark_bad();
            }
            dt = now_ms() - t0;
            J.written++;
            J.w_ms += dt;
            if (dt > J.w_worst) {
                J.w_worst = dt;
            }
        }
        SDL_LockMutex(J.mu);
        J.queued -= job->raw_len;
        SDL_BroadcastCondition(J.room_cv);
        SDL_UnlockMutex(J.mu);
        free(job->raw);
        free(job);
    }
    return 0;
}

/* queues a record (takes the raw bytes); waits while the queue is full; 0 if it could not be queued */
static int journal_enqueue(uint8_t* raw, uint32_t raw_len, uint32_t check, uint32_t frame, uint32_t pages) {
    JOB* job = (JOB*)malloc(sizeof *job);

    if (job == NULL) {
        free(raw);
        return 0;
    }
    job->next = NULL;
    job->raw = raw;
    job->raw_len = raw_len;
    job->check = check;
    job->frame = frame;
    job->pages = pages;
    SDL_LockMutex(J.mu);
    /* a job is always admitted into an empty queue, even one larger than the bound */
    if (J.queued > 0 && J.queued + raw_len > JOURNAL_QUEUE_BYTES && !journal_is_bad()) {
        double t0 = now_ms();
        while (J.queued > 0 && J.queued + raw_len > JOURNAL_QUEUE_BYTES && !journal_is_bad()) {
            SDL_WaitCondition(J.room_cv, J.mu);
        }
        J.wait_ms += now_ms() - t0;
    }
    if (journal_is_bad()) {
        SDL_UnlockMutex(J.mu);
        free(raw);
        free(job);
        return 0;
    }
    if (J.tail != NULL) {
        J.tail->next = job;
    } else {
        J.head = job;
    }
    J.tail = job;
    J.queued += raw_len;
    SDL_SignalCondition(J.job_cv);
    SDL_UnlockMutex(J.mu);
    return 1;
}

/* does the live page p differ from the shadow's? Then the shadow takes it and the record lists it */
static void journal_page(uint32_t p, uint8_t* tmp, uint32_t* n) {
    const uint8_t* src = live_page(&J.shadow, p, tmp);
    uint8_t* dst = J.shadow.mem + (size_t)p * PAGE;

    if (memcmp(src, dst, PAGE) != 0) {
        memcpy(dst, src, PAGE);
        J.idx[(*n)++] = p;
    }
}

/* the pages of the live state that differ from the shadow (updated to match), as one record for the writer.
   The base compares every page. A later record compares only the RAM pages the write watch says were written since
   the record before, and the data and bss pages whose live bytes differ from those of the record before. */
static int journal_record(uint32_t check, uint32_t frame) {
    uint8_t tmp[PAGE];
    uint8_t* raw;
    const uint32_t ram_end = J.shadow.ram_pg, dbss_end = J.shadow.ram_pg + J.shadow.data_pg + J.shadow.bss_pg;
    uint32_t p, n = 0, raw_len, handles = (uint32_t)host_handle_count();
    int fast = 0;
    double t0 = now_ms(), dt, verify_ms = 0.0;

    if (J.use_ww) {
        /* taken first, so a write while the compare runs shows in the next record; the base only clears it */
        fast = naomi_ram_dirty_take(NAOMI_DIRTY_JOURNAL, J.dirty) && J.records > 0 && ram_end <= NAOMI_RAM_PAGES;
    }
    for (p = 0; p < ram_end; p++) {
        if (fast && !J.dirty[p]) {
            continue;
        }
        if (J.records > 0) {
            J.ram_compared++;
        }
        journal_page(p, tmp, &n);
    }
    for (; p < dbss_end; p++) {
        PGREF r = page_ref(&J.shadow, p);
        uint8_t* was = J.raw_dbss + (size_t)(p - ram_end) * PAGE;

        if (J.records > 0 && handles == J.handles && memcmp(r.live, was, r.len) == 0) {
            continue;
        }
        memcpy(was, r.live, r.len);     /* the rest of the page stays zero, as in the image */
        journal_page(p, tmp, &n);
    }
    J.handles = handles;
    for (; p < J.shadow.pages; p++) {
        journal_page(p, tmp, &n);
    }
    if (J.verify) {
        /* the shadow now matches the live state, or the fast compare missed a page */
        double v0 = now_ms();
        for (p = 0; p < J.shadow.pages; p++) {
            if (memcmp(live_page(&J.shadow, p, tmp), J.shadow.mem + (size_t)p * PAGE, PAGE) != 0) {
                host_log("JOURNAL fast compare missed page %u at check %u", p, check);
                return 0;
            }
        }
        verify_ms = now_ms() - v0;
    }
    raw = raw_build(&J.shadow, J.idx, n, &raw_len);
    if (raw == NULL || !journal_enqueue(raw, raw_len, check, frame, n)) {
        return 0;
    }
    dt = now_ms() - t0 - verify_ms;
    if (J.records == 0) {
        J.base_frame = frame;
    }
    J.last_frame = frame;
    J.records++;
    J.ms += dt;
    if (dt > J.ms_worst) {
        J.ms_worst = dt;
    }
    return 1;
}

void trrs_journal_note(uint32_t check, uint32_t frame) {
    if (J.f == NULL || journal_is_bad()) {
        return;
    }
    if (!journal_record(check, frame)) {
        journal_mark_bad();
    }
    if (journal_is_bad()) {
        host_log("JOURNAL write failed at check %u", check);
    }
}

/* ends the writer thread, which writes what is queued, or drops it if `discard`; frees the queue */
static void journal_stop_writer(int discard) {
    JOB* job;

    if (J.mu != NULL) {
        SDL_LockMutex(J.mu);
        J.closing = 1;
        J.discard = discard;
        SDL_BroadcastCondition(J.job_cv);
        SDL_UnlockMutex(J.mu);
    }
    if (J.th != NULL) {
        SDL_WaitThread(J.th, NULL);
        J.th = NULL;
    }
    while ((job = J.head) != NULL) {     /* only if the thread never ran */
        J.head = job->next;
        free(job->raw);
        free(job);
    }
    J.tail = NULL;
    if (J.job_cv != NULL) {
        SDL_DestroyCondition(J.job_cv);
    }
    if (J.room_cv != NULL) {
        SDL_DestroyCondition(J.room_cv);
    }
    if (J.mu != NULL) {
        SDL_DestroyMutex(J.mu);
    }
    J.job_cv = NULL;
    J.room_cv = NULL;
    J.mu = NULL;
}

void trrs_journal_close(int keep) {
    if (J.f == NULL) {
        return;
    }
    journal_stop_writer(!keep);
    if (fclose(J.f) != 0) {
        journal_mark_bad();
    }
    if (keep) {
        uint32_t frames = J.last_frame > J.base_frame ? J.last_frame - J.base_frame : 0;
        double mb = (double)J.bytes / 1048576.0;
        double per_min = frames > 0 ? mb / ((double)frames / 3600.0) : 0.0;

        host_log("JOURNAL %s: %u records, %llu bytes (%.1f MB), %.1f MB per minute of fight (%u frames); game thread "
                 "%.1f ms per record (worst %.1f ms, %.0f ms waiting on a full queue); writer %.0f ms (worst %.1f ms "
                 "per record); %.0f of %u RAM pages compared per record after the base (%s)%s",
                 J.path, J.records, (unsigned long long)J.bytes, mb, per_min, frames,
                 J.records > 0 ? J.ms / (double)J.records : 0.0, J.ms_worst, J.wait_ms, J.w_ms, J.w_worst,
                 J.records > 1 ? (double)J.ram_compared / (double)(J.records - 1u) : 0.0, J.shadow.ram_pg,
                 J.use_ww ? "write watch" : "no write watch", journal_is_bad() ? ", FAILED" : "");
    }
    if (!keep || journal_is_bad()) {
        remove(J.path);
    }
    if (J.use_ww) {
        naomi_ram_dirty_disable(NAOMI_DIRTY_JOURNAL);
    }
    img_free(&J.shadow);
    free(J.idx);
    free(J.dirty);
    free(J.raw_dbss);
    memset(&J, 0, sizeof J);
}

int trrs_journal_begin(const char* path, uint32_t frame, uint64_t hash) {
    uint8_t hdr[18];

    trrs_journal_close(0);
    if (path == NULL || !img_alloc(&J.shadow)) {
        return 0;
    }
    J.idx = (uint32_t*)malloc((size_t)J.shadow.pages * sizeof(uint32_t));
    J.dirty = (uint8_t*)malloc(NAOMI_RAM_PAGES);
    J.raw_dbss = (uint8_t*)calloc((size_t)J.shadow.data_pg + J.shadow.bss_pg + 1u, PAGE);
    J.f = J.idx != NULL && J.dirty != NULL && J.raw_dbss != NULL ? fopen(path, "wb") : NULL;
    if (J.f == NULL) {
        img_free(&J.shadow);
        free(J.idx);
        free(J.dirty);
        free(J.raw_dbss);
        memset(&J, 0, sizeof J);
        return 0;
    }
    J.use_ww = naomi_ram_has_write_watch();
    if (J.use_ww) {
        naomi_ram_dirty_enable(NAOMI_DIRTY_JOURNAL);
    }
    J.verify = journal_verify_wanted();
    snprintf(J.path, sizeof J.path, "%s", path);
    memcpy(hdr, "MVC2J\x01", 6);
    put_u32(hdr + 6, J.shadow.ram_n);
    put_u32(hdr + 10, J.shadow.data_n);
    put_u32(hdr + 14, J.shadow.bss_n);
    J.mu = SDL_CreateMutex();
    J.job_cv = SDL_CreateCondition();
    J.room_cv = SDL_CreateCondition();
    if (J.mu == NULL || J.job_cv == NULL || J.room_cv == NULL || fwrite(hdr, 1, sizeof hdr, J.f) != sizeof hdr ||
        (J.th = SDL_CreateThread(journal_writer, "journal", NULL)) == NULL || !journal_record(JOURNAL_BASE, frame)) {
        journal_mark_bad();
        trrs_journal_close(0);
        return 0;
    }
    /* what the image would hash to must be what the recorder hashes, or no record could be matched to a check */
    if (img_hash(&J.shadow) != hash) {
        host_log("JOURNAL the image's hash %016llX is not the recording's %016llX", (unsigned long long)img_hash(&J.shadow),
                 (unsigned long long)hash);
        journal_mark_bad();
        trrs_journal_close(0);
        return 0;
    }
    return 1;
}

int trsess_rec_journal(const char* path) {
    TRSESS_POINT at;

    trrs_journal_close(0);
    if (path == NULL || !trsess_rec_active() || !trsess_rec_point(&at)) {
        return 0;
    }
    return trrs_journal_begin(path, at.frame, at.hash);
}

/* ---- Resync from the journal (the seal) and from the points in the file (playback) ---- */

static struct {
    int on;
    const char* tag;        /* the log prefix of the seal path (SESSION_SEAL, REPLAY_SEAL) */
    /* the journal being read: its image is the state after record `at` (-1: the base) */
    FILE* jf;
    char jpath[260];
    IMG jimg;
    int64_t at;
    /* the points made: each holds the pages that differ from the one before; prev is the image the last one made */
    IMG prev;
    TRSESS_RESYNC* pts;
    uint32_t n, cap;
    uint32_t* idx;
    uint64_t bytes;
} S;

/* playback of a sealed session: the image of the point `at` (-1 for none) */
static struct {
    IMG img;
    int64_t at;
    int refused;
} P = { .at = -1 };

static void seal_clear(void) {
    uint32_t i;

    if (S.jf != NULL) {
        fclose(S.jf);
    }
    img_free(&S.jimg);
    img_free(&S.prev);
    for (i = 0; i < S.n; i++) {
        free(S.pts[i].comp);
    }
    free(S.pts);
    free(S.idx);
    memset(&S, 0, sizeof S);
}

void trrs_play_free(void) {
    img_free(&P.img);
    P.at = -1;
    P.refused = 0;
}

/* reads the next record of the journal into its image; 0 at the end or if it does not read */
static int journal_next(uint32_t* check, uint32_t* frame) {
    uint8_t hdr[RECORD_BYTES];
    uint8_t *comp, *raw;
    uint32_t n, raw_len, comp_len;
    int ok;

    if (fread(hdr, 1, sizeof hdr, S.jf) != sizeof hdr) {
        return 0;
    }
    *check = get_u32(hdr);
    *frame = get_u32(hdr + 4);
    n = get_u32(hdr + 8);
    raw_len = get_u32(hdr + 12);
    comp_len = get_u32(hdr + 16);
    if (n > S.jimg.pages || raw_len > max_raw(&S.jimg) || comp_len == 0 || comp_len > max_raw(&S.jimg) * 2u) {
        return 0;
    }
    comp = (uint8_t*)malloc(comp_len);
    if (comp == NULL || fread(comp, 1, comp_len, S.jf) != comp_len) {
        free(comp);
        return 0;
    }
    raw = unpack(comp, comp_len, raw_len);
    free(comp);
    ok = raw != NULL && raw_apply(&S.jimg, raw, raw_len);
    free(raw);
    return ok;
}

/* opens the journal at its first record (the base) */
static int journal_open(void) {
    uint8_t hdr[18];
    IMG live;
    uint32_t check, frame;

    if (S.jf != NULL) {
        fclose(S.jf);
    }
    S.jf = fopen(S.jpath, "rb");
    if (S.jf == NULL || fread(hdr, 1, sizeof hdr, S.jf) != sizeof hdr || memcmp(hdr, "MVC2J\x01", 6) != 0 ||
        !img_shape_live(&live)) {
        return 0;
    }
    if (live.ram_n != get_u32(hdr + 6) || live.data_n != get_u32(hdr + 10) || live.bss_n != get_u32(hdr + 14)) {
        host_log("%s the journal's regions are not this program's", S.tag);
        return 0;
    }
    if (S.jimg.mem == NULL) {
        S.jimg = live;
        S.jimg.mem = (uint8_t*)calloc(live.pages, PAGE);
        if (S.jimg.mem == NULL) {
            memset(&S.jimg, 0, sizeof S.jimg);
            return 0;
        }
    } else {
        memset(S.jimg.mem, 0, (size_t)S.jimg.pages * PAGE);
    }
    if (!journal_next(&check, &frame) || check != JOURNAL_BASE) {
        return 0;
    }
    S.at = -1;
    return 1;
}

/* the image of the recorder's state at check `check`, or NULL */
static const IMG* seal_image(uint32_t check, uint32_t frame) {
    uint32_t c, f;

    if (S.jf == NULL || (int64_t)check < S.at) {
        if (!journal_open()) {
            return NULL;
        }
    }
    while (S.at < (int64_t)check) {
        if (!journal_next(&c, &f) || (int64_t)c != S.at + 1) {
            host_log("%s the journal has no record for check %u", S.tag, check);
            S.at = (int64_t)check + 1;      /* what it holds is not any check's state */
            return NULL;
        }
        S.at = c;
        if (c == check && f != frame) {
            host_log("%s the journal's check %u is at frame %u, the session's at %u", S.tag, check, f, frame);
            return NULL;
        }
    }
    return S.at == (int64_t)check ? &S.jimg : NULL;
}

/* keeps the state `g` (check `check`, at `frame`) as the next resync point */
static int seal_point(uint32_t check, uint32_t frame, const IMG* g) {
    TRSESS_RESYNC* pt;
    uint8_t* raw;
    uint32_t n, raw_len, i;

    if (S.n > 0 && S.pts[S.n - 1u].check >= check) {
        return 1;       /* the engine met this check again: the point is there */
    }
    if (S.n == S.cap) {
        uint32_t cap = S.cap == 0 ? 16u : S.cap * 2u;
        TRSESS_RESYNC* np = (TRSESS_RESYNC*)realloc(S.pts, (size_t)cap * sizeof *np);
        if (np == NULL) {
            return 0;
        }
        S.pts = np;
        S.cap = cap;
    }
    n = img_diff(g, &S.prev, S.idx);
    raw = raw_build(g, S.idx, n, &raw_len);
    if (raw == NULL) {
        return 0;
    }
    pt = &S.pts[S.n];
    memset(pt, 0, sizeof *pt);
    pt->comp = pack(raw, raw_len, POINT_LEVEL, &pt->comp_len);
    free(raw);
    if (pt->comp == NULL) {
        return 0;
    }
    pt->check = check;
    pt->frame = frame;
    pt->full = S.n == 0;
    pt->raw_len = raw_len;
    for (i = 0; i < n; i++) {
        memcpy(S.prev.mem + (size_t)S.idx[i] * PAGE, g->mem + (size_t)S.idx[i] * PAGE, PAGE);
    }
    S.n++;
    S.bytes += pt->comp_len;
    host_log("%s resync at frame %u (check %u, %u pages, %u bytes)", S.tag, frame, check, n, pt->comp_len);
    return 1;
}

/* the image of point j of the session being played: from the image of an earlier point when no full point lies
   between, else from the last full one */
static const IMG* play_image(const TRSESS* log, uint32_t j) {
    IMG live;
    uint32_t i, start;
    int64_t k;

    if (P.refused || !img_shape_live(&live)) {
        return NULL;
    }
    if (live.ram_n != log->resync_ram || live.data_n != log->resync_data || live.bss_n != log->resync_bss) {
        host_log("PLAY the resync points are for other regions (ram %u data %u bss %u) than this program's (%u %u %u)",
                 log->resync_ram, log->resync_data, log->resync_bss, live.ram_n, live.data_n, live.bss_n);
        P.refused = 1;
        return NULL;
    }
    if (P.img.mem == NULL) {
        P.img = live;
        P.img.mem = (uint8_t*)calloc(live.pages, PAGE);
        if (P.img.mem == NULL) {
            memset(&P.img, 0, sizeof P.img);
            return NULL;
        }
        P.at = -1;
    }
    if (P.at == (int64_t)j) {
        return &P.img;
    }
    start = 0;
    for (k = (int64_t)j; k >= 0; k--) {
        if (log->resync[k].full || k == P.at) {
            break;
        }
    }
    if (k < 0) {
        host_log("PLAY the resync points hold no full state before check %u", log->resync[j].check);
        return NULL;
    }
    start = k == P.at ? (uint32_t)k + 1u : (uint32_t)k;
    P.at = -1;
    for (i = start; i <= j; i++) {
        const TRSESS_RESYNC* pt = &log->resync[i];
        uint8_t* raw = unpack(pt->comp, pt->comp_len, pt->raw_len);
        int ok;

        if (raw == NULL) {
            host_log("PLAY the resync point at frame %u does not inflate", pt->frame);
            return NULL;
        }
        if (pt->full) {
            memset(P.img.mem, 0, (size_t)P.img.pages * PAGE);
        }
        ok = raw_apply(&P.img, raw, pt->raw_len);
        free(raw);
        if (!ok) {
            host_log("PLAY the resync point at frame %u does not fit this program", pt->frame);
            memset(P.img.mem, 0, (size_t)P.img.pages * PAGE);
            return NULL;
        }
    }
    P.at = (int64_t)j;
    return &P.img;
}

int trrs_resync(uint32_t check, uint32_t frame, uint64_t want) {
    const TRSESS* log = pb_log();
    const IMG* g;
    uint32_t j;

    if (S.on) {
        g = seal_image(check, frame);
    } else {
        if (log == NULL || log->resync_count == 0) {
            return 0;
        }
        for (j = 0; j < log->resync_count && log->resync[j].check < check; j++) {
        }
        if (j == log->resync_count || log->resync[j].check != check) {
            return 0;
        }
        g = play_image(log, j);
    }
    if (g == NULL) {
        return 0;
    }
    if (img_hash(g) != want) {
        host_log("%s the recorded state for check %u (frame %u) does not hash to what was recorded",
                 S.on ? S.tag : "PLAY", check, frame);
        return 0;
    }
    img_apply(g);
    return !S.on || seal_point(check, frame, g);
}

/* ---- The seal ---- */

/* replaces the file at `path` with the one at `tmp`; the file may be held open for a moment (a player, a scanner), so
   it tries for a second. 1 if it did; the temporary file is gone if not */
static int replace_file(const char* tmp, const char* path) {
    int ok = 0, tries;

    for (tries = 0; tries < 20 && !ok; tries++) {
#ifdef _WIN32
        ok = MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING) != 0;
        if (!ok) {
            Sleep(50);
        }
#else
        ok = rename(tmp, path) == 0;
#endif
    }
    if (!ok) {
        remove(tmp);
    }
    return ok;
}

/* the session's write step: a copy of the session at `src` with the points as its resync points, at `tmp`. The points
   stay the seal's: they are lent to the struct and taken back before it is freed */
static int session_write(const char* src, const char* tmp, TRSESS_RESYNC* pts, uint32_t n, uint32_t ram, uint32_t data,
                         uint32_t bss) {
    TRSESS s;
    int ok;

    if (!trsess_load(&s, src)) {
        host_log("SESSION_SEAL cannot read %s", src);
        return 0;
    }
    if (s.resync != NULL) {
        uint32_t i;
        for (i = 0; i < s.resync_count; i++) {
            free(s.resync[i].comp);
        }
        free(s.resync);
    }
    s.resync = pts;
    s.resync_count = n;
    s.resync_ram = ram;
    s.resync_data = data;
    s.resync_bss = bss;
    ok = trsess_save(&s, tmp);
    s.resync = NULL;        /* the points stay the seal's, which frees them */
    s.resync_count = 0;
    trsess_free(&s);
    if (!ok) {
        host_log("SESSION_SEAL cannot write %s", tmp);
        remove(tmp);
    }
    return ok;
}

int trrs_seal_run(const char* tag, const char* path, const char* journal_path, int (*open_fn)(const char* path),
                  void (*close_fn)(void), TRRS_WRITE_FN write_fn) {
    uint32_t mism, count;
    double t0 = now_ms();
    int ok;

    if (path == NULL || journal_path == NULL) {
        return -1;
    }
    seal_clear();
    S.tag = tag;
    snprintf(S.jpath, sizeof S.jpath, "%s", journal_path);
    if (!img_shape_live(&S.prev)) {
        return -1;
    }
    S.prev.mem = (uint8_t*)calloc(S.prev.pages, PAGE);
    S.idx = (uint32_t*)malloc((size_t)S.prev.pages * sizeof(uint32_t));
    if (S.prev.mem == NULL || S.idx == NULL || !journal_open()) {
        host_log("%s cannot read the journal %s", tag, journal_path);
        seal_clear();
        return -1;
    }
    S.on = 1;
    ok = open_fn(path) && pb_seek(pb_frame_count());
    mism = pb_mismatches();
    close_fn();     /* also after an open that failed: the closers do nothing when nothing is open */
    S.on = 0;
    if (!ok) {
        host_log("%s could not play %s", tag, path);
        seal_clear();
        return -1;
    }
    if (mism > 0) {
        host_log("%s %s: %u mismatches the journal could not put right", tag, path, mism);
        seal_clear();
        return -1;
    }
    count = S.n;
    if (count > 0) {
        char tmp[300];

        snprintf(tmp, sizeof tmp, "%s.tmp", path);
        if (!write_fn(path, tmp, S.pts, S.n, S.jimg.ram_n, S.jimg.data_n, S.jimg.bss_n)) {
            seal_clear();
            return -1;
        }
        if (!replace_file(tmp, path)) {
            host_log("%s cannot replace %s", tag, path);
            seal_clear();
            return -1;
        }
    }
    host_log("%s %s: %u points, %llu bytes, %.0f ms", tag, path, count, (unsigned long long)S.bytes, now_ms() - t0);
    seal_clear();
    return (int)count;
}

static int open_session(const char* path) {
    return trplay_open(path, NULL);
}

int trsess_seal(const char* path, const char* journal_path) {
    return trrs_seal_run("SESSION_SEAL", path, journal_path, open_session, trplay_close, session_write);
}

/* ---- The seal as a process of its own ---- */

/* `--session-seal <session> --journal <journal>` (and a replay's): seals the file (the caller has booted the game, as
   any run does) and deletes the journal when it did. 0 when sealed (also with no point: a file that matched throughout
   needs none), 1 when not; a journal that could not be used stays */
int trrs_seal_cli(const char* tag, const char* usage, int (*seal_fn)(const char* path, const char* journal_path),
                  const char* path, const char* journal_path) {
    int points;

    if (path == NULL || path[0] == 0 || journal_path == NULL || journal_path[0] == 0) {
        host_log("%s FAIL: needs %s", tag, usage);
        return 1;
    }
    points = seal_fn(path, journal_path);
    if (points < 0) {
        host_log("%s FAIL path=%s journal=%s (the journal stays)", tag, path, journal_path);
        return 1;
    }
    if (remove(journal_path) != 0) {
        host_log("%s could not delete the journal %s", tag, journal_path);
    }
    host_log("%s PASS points=%d", tag, points);
    return 0;
}

int trsess_seal_cli(const char* path, const char* journal_path) {
    return trrs_seal_cli("SESSION_SEAL", "--session-seal <session.mvc2t> --journal <session.journal>", trsess_seal,
                         path, journal_path);
}

int trrs_playcheck_cli(const char* tag, const char* path, int (*open_fn)(const char* path), void (*close_fn)(void)) {
    uint32_t mism, resyncs;
    int ok;

    ok = path != NULL && open_fn(path) && pb_seek(pb_frame_count());
    mism = ok ? pb_mismatches() : 0u;
    resyncs = ok ? pb_resyncs() : 0u;
    if (ok) {
        close_fn();
    }
    if (!ok || mism != 0) {
        host_log("%s FAIL %s: %s mismatches=%u", tag, path != NULL ? path : "(null)",
                 ok ? "played with" : "could not play;", mism);
        return 1;
    }
    host_log("%s PASS mismatches=0 resyncs=%u", tag, resyncs);
    return 0;
}

int trsess_playcheck_cli(const char* path) {
    return trrs_playcheck_cli("SESSION_PLAYCHECK", path, open_session, trplay_close);
}

#ifdef _WIN32
/* appends one argument to a command line, quoted as CommandLineToArgvW reads it back */
static void quote_arg(wchar_t* out, size_t cap, const wchar_t* arg) {
    size_t n = wcslen(out), i, slashes = 0;
    if (n + 2 >= cap) {
        return;
    }
    out[n++] = L'"';
    for (i = 0; arg[i] != 0 && n + 4 < cap; i++) {
        if (arg[i] == L'\\') {
            slashes++;
            out[n++] = L'\\';
            continue;
        }
        if (arg[i] == L'"') {
            for (; slashes > 0 && n + 4 < cap; slashes--) {
                out[n++] = L'\\';
            }
            out[n++] = L'\\';
        }
        slashes = 0;
        out[n++] = arg[i];
    }
    for (; slashes > 0 && n + 4 < cap; slashes--) {
        out[n++] = L'\\';
    }
    out[n++] = L'"';
    out[n] = 0;
}

static int widen(wchar_t* out, size_t cap, const char* utf8) {
    return MultiByteToWideChar(CP_UTF8, 0, utf8, -1, out, (int)cap) > 0;
}

static int env_name_is(const wchar_t* entry, const wchar_t* name) {
    size_t n = wcslen(name);
    return _wcsnicmp(entry, name, n) == 0 && entry[n] == L'=';
}

/* the current environment without the variables the seal sets itself, MVC2_FRAMES (the seal is not a test run of a
   length) and MVC2_SEAL_AFTER, and with the three the seal needs: a block of strings ending in an empty one. Free it */
static wchar_t* seal_env(const wchar_t* log_path) {
    static const wchar_t* const own[] = { L"MVC2_HEADLESS", L"SDL_WINDOW_ACTIVATE_WHEN_SHOWN", L"MVC2_LOG",
                                          L"MVC2_FRAMES", L"MVC2_SEAL_AFTER" };
    wchar_t* cur = GetEnvironmentStringsW();
    wchar_t* block;
    wchar_t* p;
    size_t total = 0, add, i;
    wchar_t extra[3][1200];

    if (cur == NULL) {
        return NULL;
    }
    swprintf(extra[0], 1200, L"MVC2_HEADLESS=1");
    swprintf(extra[1], 1200, L"SDL_WINDOW_ACTIVATE_WHEN_SHOWN=0");
    swprintf(extra[2], 1200, L"MVC2_LOG=%ls", log_path);
    for (p = cur; *p != 0; p += wcslen(p) + 1) {
        total += wcslen(p) + 1;
    }
    add = wcslen(extra[0]) + wcslen(extra[1]) + wcslen(extra[2]) + 3;
    block = (wchar_t*)malloc((total + add + 1) * sizeof(wchar_t));
    if (block == NULL) {
        FreeEnvironmentStringsW(cur);
        return NULL;
    }
    total = 0;
    for (p = cur; *p != 0; p += wcslen(p) + 1) {
        int skip = 0;
        if (*p != L'=') {   /* an entry that starts with '=' is a drive's current directory: it stays */
            for (i = 0; i < sizeof own / sizeof own[0]; i++) {
                skip |= env_name_is(p, own[i]);
            }
        }
        if (!skip) {
            size_t n = wcslen(p) + 1;
            memcpy(block + total, p, n * sizeof(wchar_t));
            total += n;
        }
    }
    FreeEnvironmentStringsW(cur);
    for (i = 0; i < 3; i++) {
        size_t n = wcslen(extra[i]) + 1;
        memcpy(block + total, extra[i], n * sizeof(wchar_t));
        total += n;
    }
    block[total] = 0;
    return block;
}
#endif

/* Starts the seal of a saved file as a process of its own: the same program run as `<mode_flag> <file> --journal
   <journal>`, hidden, with no focus and no sound, and a log of its own (`log_name` beside the file), below the game in
   priority. `what` names the kind of file in the log lines (training). Not started in a test run, where the folders are
   the test's own (MVC2_SEAL_AFTER=1 starts it there too, for the check of this very thing). 1 if it was started; it is
   not waited for */
int trrs_seal_spawn(const char* mode_flag, const char* what, const char* file_path, const char* journal_path,
                    const char* log_name) {
#ifdef _WIN32
    wchar_t exe[1100], cwd[1100], sess[1100], jour[1100], log_path[1100], cmd[4400], tmp[1100], flag[64], logw[64];
    wchar_t* env;
    wchar_t* slash;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    const char* cfg;
    DWORD n;

    if (mode_flag == NULL || what == NULL || file_path == NULL || journal_path == NULL || log_name == NULL) {
        return 0;
    }
    if (host_is_headless() && !host_env_on("MVC2_SEAL_AFTER")) {
        return 0;
    }
    n = GetModuleFileNameW(NULL, exe, 1100);
    if (n == 0 || n >= 1100 || GetCurrentDirectoryW(1100, cwd) == 0 || !widen(tmp, 1100, file_path) ||
        GetFullPathNameW(tmp, 1100, sess, NULL) == 0 || !widen(tmp, 1100, journal_path) ||
        GetFullPathNameW(tmp, 1100, jour, NULL) == 0 || !widen(flag, 64, mode_flag) || !widen(logw, 64, log_name)) {
        host_log("%s: could not start the seal of %s (its paths); the journal stays", what, file_path);
        return 0;
    }
    wcscpy(log_path, sess);
    slash = wcsrchr(log_path, L'\\');
    if (slash == NULL || slash + 1 + wcslen(logw) + 1 >= log_path + 1100) {
        return 0;
    }
    wcscpy(slash + 1, logw);
    cmd[0] = 0;
    quote_arg(cmd, 4400, exe);
    wcscat(cmd, game_is_dc() ? L" --dc" : L" --arcade");
    cfg = cli_get_opt("config");
    if (cfg != NULL && cfg[0] != 0 && widen(tmp, 1100, cfg)) {
        wcscat(cmd, L" --config ");
        quote_arg(cmd, 4400, tmp);
    }
    wcscat(cmd, L" ");
    wcscat(cmd, flag);
    wcscat(cmd, L" ");
    quote_arg(cmd, 4400, sess);
    wcscat(cmd, L" --journal ");
    quote_arg(cmd, 4400, jour);
    env = seal_env(log_path);
    if (env == NULL) {
        return 0;
    }
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    memset(&pi, 0, sizeof pi);
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE,
                        CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | BELOW_NORMAL_PRIORITY_CLASS, env, cwd, &si,
                        &pi)) {
        host_log("%s: could not start the seal of %s (error %lu); the journal stays", what, file_path,
                 (unsigned long)GetLastError());
        free(env);
        return 0;
    }
    free(env);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    host_log("%s: sealing %s in the background (process %lu)", what, file_path, (unsigned long)pi.dwProcessId);
    return 1;
#else
    (void)mode_flag;
    (void)file_path;
    (void)journal_path;
    (void)log_name;
    host_log("%s: the background seal is not started on this system; the journal stays", what);
    return 0;
#endif
}

int trsess_seal_spawn(const char* session_path, const char* journal_path) {
    return trrs_seal_spawn("--session-seal", "training", session_path, journal_path, "seal.log");
}
