/*
 * training_rec.c  .mvc2t training session file: input log, events and checksums
 *
 * Layout (little endian):
 *   0   magic "MVC2T" and the version, 1 to 4
 *   6   build_id[32]
 *   38  seed u32
 *   42  timestamp_utc i64
 *   50  start_mode u8, 3 bytes reserved
 *   54  frame_count, event_count, check_count, p1_bytes, p2_bytes, misc_bytes (u32 each)
 *   78  chapter_count, bookmark_count (u32 each)
 *   86  disc_id[16] (no NUL), dll_hash u64
 *   110 version 2 on: the source of a derived session, src_path[260] (NUL-terminated, "" for none),
 *       src_frame u32, src_event u32, src_hash u64 (276 bytes)
 *   386 version 3 on: lead_in u32, carry_len u16, carry[128] (134 bytes)
 *   ..  p1, p2 and misc payloads (mvc2r_encode_payload streams)
 *   ..  events: frame u32, kind u8, a u8, b u8, 1 reserved   (8 bytes each)
 *   ..  checks: frame u32, hash u64                         (12 bytes each)
 *   ..  chapters: frame u32, kind u8, 3 reserved             (8 bytes each)
 *   ..  bookmarks: frame u32, text[96]                       (100 bytes each)
 *   ..  version 4 only (a session with resync points, training_resync.h): point_count, ram_bytes, data_bytes,
 *       bss_bytes (u32 each), then per point: check u32, frame u32, full u8, 3 reserved, raw_len u32, comp_len u32,
 *       the deflated pages (comp_len bytes). raw: page_count u32, page_count page indexes u32, then 4096 bytes per page.
 *       The pages are those of the three regions, then one of port state (training_resync.c)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#define RMDIR(p) _rmdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define MKDIR(p) mkdir(p, 0777)
#define RMDIR(p) rmdir(p)
#endif

#include "training_rec.h"
#include "training.h"
#include "training_archive.h"
#include "training_resync.h"
#include "ed25519_verify.h"
#include "naomi_host.h"
#include "naomi_input.h"
#include "patch_dll.h"
#include "rd.h"
#include "replay.h"
#include "savestate.h"

extern void sdl_audio_step_silent(void);

#define TRSESS_HEADER_BYTES 110u
#define TRSESS_SOURCE_BYTES (TRSESS_SRC_PATH_LEN + 16u)
#define TRSESS_V3_BYTES (6u + TRSESS_CARRY_MAX)
#define TRSESS_MAX_CHAPTERS 100000u
#define TRSESS_MAX_BOOKMARKS 100000u
#define TRSESS_MAX_FRAMES   4000000u
#define TRSESS_MAX_EVENTS   1000000u
#define TRSESS_MAX_CHECKS   1000000u
#define TRSESS_MAX_REGION   0x10000000u     /* bytes of one region of a resync image */

static void put_u32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void put_u64(uint8_t* p, uint64_t v) {
    int i;
    for (i = 0; i < 8; i++) {
        p[i] = (uint8_t)((v >> (i * 8)) & 0xFFu);
    }
}

static uint32_t get_u32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t get_u64(const uint8_t* p) {
    uint64_t v = 0;
    int i;
    for (i = 0; i < 8; i++) {
        v |= (uint64_t)p[i] << (i * 8);
    }
    return v;
}

void trsess_init(TRSESS* s) {
    memset(s, 0, sizeof *s);
}

void trsess_free(TRSESS* s) {
    if (s == NULL) {
        return;
    }
    free(s->p1);
    free(s->p2);
    free(s->misc);
    free(s->events);
    free(s->checks);
    free(s->chapters);
    free(s->bookmarks);
    if (s->resync != NULL) {
        uint32_t i;
        for (i = 0; i < s->resync_count; i++) {
            free(s->resync[i].comp);
        }
        free(s->resync);
    }
    memset(s, 0, sizeof *s);
}

static int grow(void** buf, uint32_t* cap, uint32_t need, size_t elem) {
    uint32_t ncap;
    void* nb;
    if (need <= *cap) {
        return 1;
    }
    ncap = *cap == 0 ? 1024u : *cap * 2u;
    while (ncap < need) {
        ncap *= 2u;
    }
    nb = realloc(*buf, (size_t)ncap * elem);
    if (nb == NULL) {
        return 0;
    }
    *buf = nb;
    *cap = ncap;
    return 1;
}

int trsess_push_frame(TRSESS* s, uint32_t p1, uint32_t p2, uint32_t misc) {
    uint32_t cap1 = s->frame_cap, cap2 = s->frame_cap, cap3 = s->frame_cap;
    void* a = s->p1;
    void* b = s->p2;
    void* m = s->misc;
    if (s->frame_count >= TRSESS_MAX_FRAMES) {
        return 0;
    }
    if (!grow(&a, &cap1, s->frame_count + 1u, sizeof(uint32_t))) {
        return 0;
    }
    s->p1 = (uint32_t*)a;
    if (!grow(&b, &cap2, s->frame_count + 1u, sizeof(uint32_t))) {
        return 0;
    }
    s->p2 = (uint32_t*)b;
    if (!grow(&m, &cap3, s->frame_count + 1u, sizeof(uint32_t))) {
        return 0;
    }
    s->misc = (uint32_t*)m;
    s->frame_cap = cap1;
    s->p1[s->frame_count] = p1;
    s->p2[s->frame_count] = p2;
    s->misc[s->frame_count] = misc;
    s->frame_count++;
    return 1;
}

int trsess_push_event(TRSESS* s, uint8_t kind, uint8_t a, uint8_t b) {
    void* buf = s->events;
    TRSESS_EVENT* e;
    if (s->event_count >= TRSESS_MAX_EVENTS || !grow(&buf, &s->event_cap, s->event_count + 1u, sizeof *e)) {
        return 0;
    }
    s->events = (TRSESS_EVENT*)buf;
    e = &s->events[s->event_count++];
    e->frame = s->frame_count;
    e->kind = kind;
    e->a = a;
    e->b = b;
    return 1;
}

int trsess_push_check(TRSESS* s, uint64_t hash) {
    void* buf = s->checks;
    TRSESS_CHECK* c;
    if (s->check_count >= TRSESS_MAX_CHECKS || !grow(&buf, &s->check_cap, s->check_count + 1u, sizeof *c)) {
        return 0;
    }
    s->checks = (TRSESS_CHECK*)buf;
    c = &s->checks[s->check_count++];
    c->frame = s->frame_count;
    c->hash = hash;
    return 1;
}

int trsess_push_chapter(TRSESS* s, uint8_t kind) {
    void* buf = s->chapters;
    TRSESS_CHAPTER* c;
    if (s->chapter_count >= TRSESS_MAX_CHAPTERS || !grow(&buf, &s->chapter_cap, s->chapter_count + 1u, sizeof *c)) {
        return 0;
    }
    s->chapters = (TRSESS_CHAPTER*)buf;
    c = &s->chapters[s->chapter_count++];
    c->frame = s->frame_count;
    c->kind = kind;
    return 1;
}

int trsess_push_bookmark(TRSESS* s, const char* text) {
    void* buf = s->bookmarks;
    TRSESS_BOOKMARK* b;
    if (s->bookmark_count >= TRSESS_MAX_BOOKMARKS ||
        !grow(&buf, &s->bookmark_cap, s->bookmark_count + 1u, sizeof *b)) {
        return 0;
    }
    s->bookmarks = (TRSESS_BOOKMARK*)buf;
    b = &s->bookmarks[s->bookmark_count++];
    memset(b, 0, sizeof *b);
    b->frame = s->frame_count;
    if (text != NULL) {
        snprintf(b->text, sizeof b->text, "%s", text);
    }
    return 1;
}

int trsess_save(const TRSESS* s, const char* path) {
    uint8_t hdr[TRSESS_HEADER_BYTES + TRSESS_SOURCE_BYTES + TRSESS_V3_BYTES];
    uint8_t *pay1 = NULL, *pay2 = NULL, *pay3 = NULL, *rec = NULL;
    uint32_t len1 = 0, len2 = 0, len3 = 0, i;
    FILE* f;
    int ok = 0;

    if (s == NULL || path == NULL) {
        return 0;
    }
    if (!mvc2r_encode_payload(s->p1, s->frame_count, &pay1, &len1) ||
        !mvc2r_encode_payload(s->p2, s->frame_count, &pay2, &len2) ||
        !mvc2r_encode_payload(s->misc, s->frame_count, &pay3, &len3)) {
        free(pay1);
        free(pay2);
        free(pay3);
        return 0;
    }
    memset(hdr, 0, sizeof hdr);
    memcpy(hdr, "MVC2T\x03", 6);
    hdr[5] = s->resync_count > 0 ? 4u : 3u;     /* version 4 adds the resync points */
    memcpy(hdr + 6, s->build_id, TRSESS_BUILD_ID_LEN);
    hdr[6 + TRSESS_BUILD_ID_LEN - 1] = 0;
    put_u32(hdr + 38, s->seed);
    put_u64(hdr + 42, (uint64_t)s->timestamp_utc);
    hdr[50] = s->start_mode;
    put_u32(hdr + 54, s->frame_count);
    put_u32(hdr + 58, s->event_count);
    put_u32(hdr + 62, s->check_count);
    put_u32(hdr + 66, len1);
    put_u32(hdr + 70, len2);
    put_u32(hdr + 74, len3);
    put_u32(hdr + 78, s->chapter_count);
    put_u32(hdr + 82, s->bookmark_count);
    memcpy(hdr + 86, s->disc_id, TRA_ID_LEN);
    put_u64(hdr + 102, s->dll_hash);
    memcpy(hdr + TRSESS_HEADER_BYTES, s->src_path, TRSESS_SRC_PATH_LEN - 1u);
    put_u32(hdr + TRSESS_HEADER_BYTES + TRSESS_SRC_PATH_LEN, s->src_frame);
    put_u32(hdr + TRSESS_HEADER_BYTES + TRSESS_SRC_PATH_LEN + 4u, s->src_event);
    put_u64(hdr + TRSESS_HEADER_BYTES + TRSESS_SRC_PATH_LEN + 8u, s->src_hash);
    {
        uint8_t* v3 = hdr + TRSESS_HEADER_BYTES + TRSESS_SOURCE_BYTES;
        uint16_t n = s->carry_len <= TRSESS_CARRY_MAX ? s->carry_len : 0u;
        put_u32(v3, s->lead_in);
        v3[4] = (uint8_t)(n & 0xFFu);
        v3[5] = (uint8_t)(n >> 8);
        memcpy(v3 + 6, s->carry, n);
    }
    f = fopen(path, "wb");
    if (f == NULL) {
        free(pay1);
        free(pay2);
        free(pay3);
        return 0;
    }
    ok = fwrite(hdr, 1, sizeof hdr, f) == sizeof hdr &&
         (len1 == 0 || fwrite(pay1, 1, len1, f) == len1) &&
         (len2 == 0 || fwrite(pay2, 1, len2, f) == len2) &&
         (len3 == 0 || fwrite(pay3, 1, len3, f) == len3);
    for (i = 0; ok && i < s->event_count; i++) {
        uint8_t r[8];
        memset(r, 0, sizeof r);
        put_u32(r, s->events[i].frame);
        r[4] = s->events[i].kind;
        r[5] = s->events[i].a;
        r[6] = s->events[i].b;
        ok = fwrite(r, 1, sizeof r, f) == sizeof r;
    }
    for (i = 0; ok && i < s->check_count; i++) {
        uint8_t r[12];
        put_u32(r, s->checks[i].frame);
        put_u64(r + 4, s->checks[i].hash);
        ok = fwrite(r, 1, sizeof r, f) == sizeof r;
    }
    for (i = 0; ok && i < s->chapter_count; i++) {
        uint8_t r[8];
        memset(r, 0, sizeof r);
        put_u32(r, s->chapters[i].frame);
        r[4] = s->chapters[i].kind;
        ok = fwrite(r, 1, sizeof r, f) == sizeof r;
    }
    for (i = 0; ok && i < s->bookmark_count; i++) {
        uint8_t r[4 + TRSESS_NOTE_LEN];
        memset(r, 0, sizeof r);
        put_u32(r, s->bookmarks[i].frame);
        memcpy(r + 4, s->bookmarks[i].text, TRSESS_NOTE_LEN - 1u);
        ok = fwrite(r, 1, sizeof r, f) == sizeof r;
    }
    if (ok && s->resync_count > 0) {
        uint8_t h[16];
        put_u32(h, s->resync_count);
        put_u32(h + 4, s->resync_ram);
        put_u32(h + 8, s->resync_data);
        put_u32(h + 12, s->resync_bss);
        ok = fwrite(h, 1, sizeof h, f) == sizeof h;
    }
    for (i = 0; ok && i < s->resync_count; i++) {
        const TRSESS_RESYNC* p = &s->resync[i];
        uint8_t r[20];
        memset(r, 0, sizeof r);
        put_u32(r, p->check);
        put_u32(r + 4, p->frame);
        r[8] = p->full ? 1u : 0u;
        put_u32(r + 12, p->raw_len);
        put_u32(r + 16, p->comp_len);
        ok = fwrite(r, 1, sizeof r, f) == sizeof r &&
             (p->comp_len == 0 || fwrite(p->comp, 1, p->comp_len, f) == p->comp_len);
    }
    ok = (fclose(f) == 0) && ok;
    free(pay1);
    free(pay2);
    free(pay3);
    free(rec);
    return ok;
}

/* the resync section of a version 4 file; the counts and lengths are bounded before anything is allocated */
static int load_resync(TRSESS* s, FILE* f) {
    uint8_t h[16], r[20];
    uint32_t i, pages, max_raw;

    if (fread(h, 1, sizeof h, f) != sizeof h) {
        return 0;
    }
    s->resync_count = get_u32(h);
    s->resync_ram = get_u32(h + 4);
    s->resync_data = get_u32(h + 8);
    s->resync_bss = get_u32(h + 12);
    if (s->resync_count == 0 || s->resync_count > s->check_count || s->resync_ram > TRSESS_MAX_REGION ||
        s->resync_data > TRSESS_MAX_REGION || s->resync_bss > TRSESS_MAX_REGION) {
        s->resync_count = 0;
        return 0;
    }
    pages = (s->resync_ram + 4095u) / 4096u + (s->resync_data + 4095u) / 4096u + (s->resync_bss + 4095u) / 4096u + 1u;
    max_raw = 4u + pages * 4100u;
    s->resync = (TRSESS_RESYNC*)calloc(s->resync_count, sizeof(TRSESS_RESYNC));
    if (s->resync == NULL) {
        s->resync_count = 0;
        return 0;
    }
    for (i = 0; i < s->resync_count; i++) {
        TRSESS_RESYNC* p = &s->resync[i];
        if (fread(r, 1, sizeof r, f) != sizeof r) {
            return 0;
        }
        p->check = get_u32(r);
        p->frame = get_u32(r + 4);
        p->full = r[8] != 0;
        p->raw_len = get_u32(r + 12);
        p->comp_len = get_u32(r + 16);
        if (p->check >= s->check_count || (i > 0 && p->check <= s->resync[i - 1u].check) || p->raw_len < 4u ||
            p->raw_len > max_raw || p->comp_len == 0 || p->comp_len > max_raw + max_raw / 8u + 1024u) {
            return 0;
        }
        p->comp = (uint8_t*)malloc(p->comp_len);
        if (p->comp == NULL || fread(p->comp, 1, p->comp_len, f) != p->comp_len) {
            return 0;
        }
    }
    return 1;
}

int trsess_load(TRSESS* s, const char* path) {
    uint8_t hdr[TRSESS_HEADER_BYTES];
    uint8_t *pay1 = NULL, *pay2 = NULL, *pay3 = NULL, *rec = NULL;
    uint32_t len1, len2, len3, i;
    uint32_t* f1 = NULL;
    uint32_t* f2 = NULL;
    uint32_t* f3 = NULL;
    FILE* f;
    int ok = 0;

    if (s == NULL || path == NULL) {
        return 0;
    }
    trsess_init(s);
    f = fopen(path, "rb");
    if (f == NULL) {
        return 0;
    }
    if (fread(hdr, 1, sizeof hdr, f) != sizeof hdr || memcmp(hdr, "MVC2T", 5) != 0 || hdr[5] < 1 || hdr[5] > 4) {
        goto done;
    }
    if (hdr[5] >= 2) {
        uint8_t src[TRSESS_SOURCE_BYTES];
        if (fread(src, 1, sizeof src, f) != sizeof src) {
            goto done;
        }
        memcpy(s->src_path, src, TRSESS_SRC_PATH_LEN - 1u);
        s->src_path[TRSESS_SRC_PATH_LEN - 1u] = 0;
        s->src_frame = get_u32(src + TRSESS_SRC_PATH_LEN);
        s->src_event = get_u32(src + TRSESS_SRC_PATH_LEN + 4u);
        s->src_hash = get_u64(src + TRSESS_SRC_PATH_LEN + 8u);
    }
    if (hdr[5] >= 3) {
        uint8_t v3[TRSESS_V3_BYTES];
        if (fread(v3, 1, sizeof v3, f) != sizeof v3) {
            goto done;
        }
        s->lead_in = get_u32(v3);
        s->carry_len = (uint16_t)(v3[4] | (v3[5] << 8));
        if (s->carry_len > TRSESS_CARRY_MAX) {
            goto done;
        }
        memcpy(s->carry, v3 + 6, s->carry_len);
    }
    memcpy(s->build_id, hdr + 6, TRSESS_BUILD_ID_LEN);
    s->build_id[TRSESS_BUILD_ID_LEN - 1] = 0;
    s->seed = get_u32(hdr + 38);
    s->timestamp_utc = (int64_t)get_u64(hdr + 42);
    s->start_mode = hdr[50];
    s->frame_count = get_u32(hdr + 54);
    s->event_count = get_u32(hdr + 58);
    s->check_count = get_u32(hdr + 62);
    len1 = get_u32(hdr + 66);
    len2 = get_u32(hdr + 70);
    len3 = get_u32(hdr + 74);
    s->chapter_count = get_u32(hdr + 78);
    s->bookmark_count = get_u32(hdr + 82);
    memcpy(s->disc_id, hdr + 86, TRA_ID_LEN);
    s->disc_id[TRA_ID_LEN] = 0;
    s->dll_hash = get_u64(hdr + 102);
    if (s->frame_count > TRSESS_MAX_FRAMES || s->event_count > TRSESS_MAX_EVENTS ||
        s->check_count > TRSESS_MAX_CHECKS || s->chapter_count > TRSESS_MAX_CHAPTERS ||
        s->bookmark_count > TRSESS_MAX_BOOKMARKS || len1 > s->frame_count * 5u + 16u ||
        len2 > s->frame_count * 5u + 16u || len3 > s->frame_count * 5u + 16u) {
        goto done;
    }
    pay1 = (uint8_t*)malloc(len1 + 1u);
    pay2 = (uint8_t*)malloc(len2 + 1u);
    pay3 = (uint8_t*)malloc(len3 + 1u);
    if (pay1 == NULL || pay2 == NULL || pay3 == NULL || fread(pay1, 1, len1, f) != len1 ||
        fread(pay2, 1, len2, f) != len2 || fread(pay3, 1, len3, f) != len3) {
        goto done;
    }
    if (!mvc2r_decode_payload(pay1, len1, s->frame_count, &f1) ||
        !mvc2r_decode_payload(pay2, len2, s->frame_count, &f2) ||
        !mvc2r_decode_payload(pay3, len3, s->frame_count, &f3)) {
        goto done;
    }
    s->p1 = f1;
    s->p2 = f2;
    s->misc = f3;
    f1 = f2 = f3 = NULL;
    s->frame_cap = s->frame_count;
    if (s->lead_in > s->frame_count) {
        goto done;
    }
    if (s->event_count > 0) {
        s->events = (TRSESS_EVENT*)malloc((size_t)s->event_count * sizeof(TRSESS_EVENT));
        rec = (uint8_t*)malloc(8u);
        if (s->events == NULL || rec == NULL) {
            goto done;
        }
        s->event_cap = s->event_count;
        for (i = 0; i < s->event_count; i++) {
            if (fread(rec, 1, 8, f) != 8) {
                goto done;
            }
            s->events[i].frame = get_u32(rec);
            s->events[i].kind = rec[4];
            s->events[i].a = rec[5];
            s->events[i].b = rec[6];
            if (s->events[i].frame > s->frame_count || (i > 0 && s->events[i].frame < s->events[i - 1].frame)) {
                goto done;
            }
        }
        free(rec);
        rec = NULL;
    }
    if (s->check_count > 0) {
        s->checks = (TRSESS_CHECK*)malloc((size_t)s->check_count * sizeof(TRSESS_CHECK));
        rec = (uint8_t*)malloc(12u);
        if (s->checks == NULL || rec == NULL) {
            goto done;
        }
        s->check_cap = s->check_count;
        for (i = 0; i < s->check_count; i++) {
            if (fread(rec, 1, 12, f) != 12) {
                goto done;
            }
            s->checks[i].frame = get_u32(rec);
            s->checks[i].hash = get_u64(rec + 4);
            if (s->checks[i].frame > s->frame_count) {
                goto done;
            }
        }
    }
    free(rec);
    rec = NULL;
    if (s->chapter_count > 0) {
        s->chapters = (TRSESS_CHAPTER*)malloc((size_t)s->chapter_count * sizeof(TRSESS_CHAPTER));
        rec = (uint8_t*)malloc(8u);
        if (s->chapters == NULL || rec == NULL) {
            goto done;
        }
        s->chapter_cap = s->chapter_count;
        for (i = 0; i < s->chapter_count; i++) {
            if (fread(rec, 1, 8, f) != 8) {
                goto done;
            }
            s->chapters[i].frame = get_u32(rec);
            s->chapters[i].kind = rec[4];
            if (s->chapters[i].frame > s->frame_count) {
                goto done;
            }
        }
        free(rec);
        rec = NULL;
    }
    if (s->bookmark_count > 0) {
        s->bookmarks = (TRSESS_BOOKMARK*)malloc((size_t)s->bookmark_count * sizeof(TRSESS_BOOKMARK));
        rec = (uint8_t*)malloc(4u + TRSESS_NOTE_LEN);
        if (s->bookmarks == NULL || rec == NULL) {
            goto done;
        }
        s->bookmark_cap = s->bookmark_count;
        for (i = 0; i < s->bookmark_count; i++) {
            if (fread(rec, 1, 4u + TRSESS_NOTE_LEN, f) != 4u + TRSESS_NOTE_LEN) {
                goto done;
            }
            memset(&s->bookmarks[i], 0, sizeof s->bookmarks[i]);
            s->bookmarks[i].frame = get_u32(rec);
            memcpy(s->bookmarks[i].text, rec + 4, TRSESS_NOTE_LEN - 1u);
            if (s->bookmarks[i].frame > s->frame_count) {
                goto done;
            }
        }
    }
    if (hdr[5] >= 4 && !load_resync(s, f)) {
        goto done;
    }
    ok = 1;
done:
    fclose(f);
    free(pay1);
    free(pay2);
    free(pay3);
    free(rec);
    free(f1);
    free(f2);
    free(f3);
    if (!ok) {
        trsess_free(s);
    }
    return ok;
}

/* ---- Recorder ---- */

static TRSESS rec;
static int rec_on;
static uint32_t rec_serial;
static uint32_t rec_last_mark;     /* the frame of the last chapter mark */
static int rec_fight;              /* the fight has been reached: lead_in is set */

/* the game program's own state: the emulated RAM and the program's .data and .bss. The renderer and audio parts of
   savestate_hash differ between a drawn live run and a headless re-simulation without the game differing, and the
   game coroutine's stack holds the port's own frames (the yield goes through host code), which change with every
   build of the exe; neither is in it */
uint64_t trsess_hash(void) {
    return savestate_game_hash();
}

uint64_t trsess_dll_hash(void) {
    const char* path = patch_dll_active_dll_path();
    uint8_t dig[32];
    uint64_t v = 0;
    int i;
    if (path == NULL || path[0] == 0 || !sha256_file(path, dig)) {
        return 0;
    }
    for (i = 0; i < 8; i++) {
        v |= (uint64_t)dig[i] << (i * 8);
    }
    return v;
}

int trsess_rec_begin(const char* build_id, uint32_t seed, int64_t timestamp_utc, uint8_t start_mode) {
    trrs_journal_close(0);      /* a journal of a recording not kept goes with it */
    trsess_free(&rec);
    trsess_init(&rec);
    snprintf(rec.build_id, sizeof rec.build_id, "%s", build_id != NULL ? build_id : "");
    rec.seed = seed;
    rec.timestamp_utc = timestamp_utc;
    rec.start_mode = start_mode;
    rec_on = 1;
    rec_serial++;
    rec_last_mark = 0;
    rec_fight = 0;
    return 1;
}

int trsess_rec_fight_seen(void) {
    return rec_on && rec_fight;
}

uint32_t trsess_rec_serial(void) {
    return rec_serial;
}

int trsess_rec_point(TRSESS_POINT* out) {
    if (!rec_on || out == NULL) {
        return 0;
    }
    memset(out, 0, sizeof *out);
    out->frame = rec.frame_count;
    out->events = rec.event_count;
    out->hash = trsess_hash();
    memcpy(out->build_id, rec.build_id, sizeof out->build_id);
    memcpy(out->disc_id, rec.disc_id, sizeof out->disc_id);
    out->dll_hash = rec.dll_hash;
    out->seed = rec.seed;
    out->timestamp_utc = rec.timestamp_utc;
    out->start_mode = rec.start_mode;
    return 1;
}

int trsess_rec_active(void) {
    return rec_on;
}

void trsess_rec_frame(void) {
    const HOST_INPUT* in;
    if (!rec_on) {
        return;
    }
    in = host_input();
    trsess_push_frame(&rec, in->player[0], in->player[1],
                      (in->coin ? TRSESS_MISC_COIN : 0u) | (in->test ? TRSESS_MISC_TEST : 0u));
}

static void rec_mark(uint8_t kind) {
    if (trsess_push_chapter(&rec, kind)) {
        rec_last_mark = rec.frame_count;
    }
}

/* a check at the frame the recording stands at; the journal, if one is open, keeps the state it hashes */
static void rec_check(void) {
    if (trsess_push_check(&rec, trsess_hash()) && trrs_journal_active()) {
        trrs_journal_note(rec.check_count - 1u, rec.frame_count);
    }
}

void trsess_rec_frame_done(void) {
    if (rec_on && !rec_fight) {
        const MVC2_TRAINING_API* api = training_api();
        if (api != NULL && api->state() == MVC2_TRAINING_FIGHT) {
            rec_fight = 1;                      /* the session is shown from here */
            rec.lead_in = rec.frame_count;
            rec_last_mark = rec.frame_count;    /* the first idle chapter a minute into the fight */
        }
    }
    if (rec_on && rec_fight && rec.frame_count - rec_last_mark >= TRSESS_CHAPTER_GAP) {
        const MVC2_TRAINING_API* api = training_api();
        if (api != NULL && api->side_idle != NULL && api->side_idle(0) && api->side_idle(1)) {
            rec_mark(TRSESS_CH_IDLE);
        }
    }
    if (rec_on && rec.frame_count > 0 && (rec.frame_count % TRSESS_CHECK_INTERVAL) == 0) {
        rec_check();
    }
}

void trsess_rec_event(uint8_t kind, uint8_t a, uint8_t b) {
    if (!rec_on) {
        return;
    }
    trsess_push_event(&rec, kind, a, b);
    if (kind != TRSESS_EV_RESET) {      /* a request changes nothing until it runs */
        rec_check();
    }
    if (kind == TRSESS_EV_LOAD) {
        rec_mark(TRSESS_CH_LOAD);
    } else if (kind == TRSESS_EV_RUN) {
        rec_mark(TRSESS_CH_RESET);
    }
}

void trsess_rec_set_source(const char* path, uint32_t frame, uint32_t events, uint64_t hash) {
    if (!rec_on) {
        return;
    }
    snprintf(rec.src_path, sizeof rec.src_path, "%s", path != NULL ? path : "");
    rec.src_frame = frame;
    rec.src_event = events;
    rec.src_hash = hash;
    rec.lead_in = 0;
    rec_fight = 1;      /* a derived session starts where its source was, in the fight: no lead-in */
}

static int journal_at_tmp;      /* the journal of a derived session is at the temporary path, not in a folder yet */

int trsess_rec_finish(const char* path) {
    int ok = 1;
    if (!rec_on) {
        return 0;
    }
    if (path != NULL) {
        ok = trsess_save(&rec, path);
    }
    trrs_journal_close(path != NULL);
    journal_at_tmp = 0;
    trsess_free(&rec);
    rec_on = 0;
    return ok;
}

TRSESS* trsess_rec_take(void) {
    TRSESS* s;
    if (!rec_on) {
        return NULL;
    }
    s = (TRSESS*)malloc(sizeof *s);
    if (s == NULL) {
        return NULL;
    }
    *s = rec;
    trsess_init(&rec);
    rec_on = 0;
    trrs_journal_close(1);      /* the session goes on to be saved: its journal stays for the seal */
    return s;
}

/* ---- Live sessions ---- */

#define TRSESS_LIVE_SEED 1u
#define TRSESS_LIVE_TIME 946684800LL

static char live_dir[256];
static char live_stamp[40];

const char* trsess_live_dir(void) {
    return rec_on ? live_dir : "";
}

int trsess_live_next_shot(char* out, size_t cap) {
    if (!rec_on || live_dir[0] == 0) {
        return 0;
    }
    snprintf(out, cap, "%s/note_%u.bmp", live_dir, rec.bookmark_count + 1u);
    return 1;
}

static const char* chapter_name(uint8_t kind) {
    return kind == TRSESS_CH_LOAD ? "load" : (kind == TRSESS_CH_RESET ? "reset" : "idle");
}

/* a frame as the session shows it: counted from the fight's first frame */
static uint32_t shown(const TRSESS* s, uint32_t frame) {
    return frame > s->lead_in ? frame - s->lead_in : 0u;
}

static void put_time(FILE* f, uint32_t frame) {
    fprintf(f, "%u:%02u (frame %u)", frame / 3600u, (frame / 60u) % 60u, frame);
}

/* notes.md: one line per bookmark, with its time in the fight, the chapter it falls in and its screenshot */
static void write_notes(const TRSESS* s) {
    char path[300];
    FILE* f;
    uint32_t i, k, fight;

    if (live_dir[0] == 0 || s == NULL) {
        return;
    }
    fight = shown(s, s->frame_count);
    snprintf(path, sizeof path, "%s/notes.md", live_dir);
    f = fopen(path, "w");
    if (f == NULL) {
        return;
    }
    fprintf(f, "# Training session %s\n\nBuild: %s\n\nLength: %u:%02u (%u frames of fight)\n\n", live_stamp,
            s->build_id, fight / 3600u, (fight / 60u) % 60u, fight);
    if (s->src_path[0] != 0) {
        TRSESS up;
        fprintf(f, "Continues `%s` from ", s->src_path);
        if (trsess_load(&up, s->src_path)) {
            put_time(f, shown(&up, s->src_frame));
            trsess_free(&up);
        } else {
            fprintf(f, "frame %u after its boot", s->src_frame);
        }
        fprintf(f, ".\n\n");
    }
    fprintf(f, "## Notes\n\n");
    if (s->bookmark_count == 0) {
        fprintf(f, "None.\n\n");
    }
    for (i = 0; i < s->bookmark_count; i++) {
        const TRSESS_BOOKMARK* b = &s->bookmarks[i];
        int ch = -1;
        for (k = 0; k < s->chapter_count; k++) {
            if (s->chapters[k].frame <= b->frame) {
                ch = (int)k;
            }
        }
        fprintf(f, "%u. ", i + 1u);
        if (b->frame < s->lead_in) {
            fprintf(f, "before the fight");
        } else {
            put_time(f, shown(s, b->frame));
        }
        if (ch >= 0) {
            fprintf(f, ", chapter %d (%s)", ch + 1, chapter_name(s->chapters[ch].kind));
        }
        fprintf(f, ": %s ![](note_%u.bmp)\n", b->text[0] != 0 ? b->text : "(no text)", i + 1u);
    }
    fprintf(f, "\n## Chapters\n\n");
    if (s->chapter_count == 0) {
        fprintf(f, "None.\n");
    }
    for (i = 0; i < s->chapter_count; i++) {
        fprintf(f, "%u. ", i + 1u);
        put_time(f, shown(s, s->chapters[i].frame));
        fprintf(f, ", %s\n", chapter_name(s->chapters[i].kind));
    }
    fclose(f);
}

unsigned trsess_note_count(void) {
    return rec_on ? rec.bookmark_count : 0u;
}

void trsess_live_write_notes(void) {
    if (rec_on) {
        write_notes(&rec);
    }
}

int trsess_live_bookmark(const char* text) {
    if (!rec_on || live_dir[0] == 0 || !trsess_push_bookmark(&rec, text)) {
        return 0;
    }
    write_notes(&rec);
    return 1;
}

/* replays/training/<date_time>/ for the session being recorded, made new: a derived session can begin in the same
   second the one before it was written, so a taken name gets _2, _3 and so on */
static void make_live_dir(void) {
    time_t now = time(NULL);
    struct tm* tm = localtime(&now);
    char stamp[sizeof live_stamp];
    int n;
    live_dir[0] = 0;
    if (tm == NULL) {
        return;
    }
    strftime(stamp, sizeof stamp, "%Y-%m-%d_%H%M%S", tm);
    MKDIR("replays");
    MKDIR("replays/training");
    for (n = 1; n < 100; n++) {
        if (n == 1) {
            snprintf(live_stamp, sizeof live_stamp, "%s", stamp);
        } else {
            snprintf(live_stamp, sizeof live_stamp, "%s_%d", stamp, n);
        }
        snprintf(live_dir, sizeof live_dir, "replays/training/%s", live_stamp);
        if (MKDIR(live_dir) == 0) {
            return;
        }
    }
    live_dir[0] = 0;
}

/* a derived session's folder is not made until it is adopted, so its journal is written to a fixed temporary path and
   moved into the folder when the session is kept (it cannot move while the writer holds it open) */
#define TRSESS_DERIVED_JOURNAL "replays/training/derived.tmp.journal"

static void live_journal_begin(const char* path) {
    if (!trsess_rec_journal(path)) {
        host_log("training: could not start the session journal %s; recording goes on without one", path);
    }
}

/* the canonical boot a live training session starts from; call it instead of booting by hand. Save slots are kept:
   the ones saved in an earlier session load as a derived session (training.c) */
int trsess_live_begin(void) {
    const char* id = patch_dll_active_id();
    char disc[TRA_ID_LEN + 1];
    const MVC2_TRAINING_API* api = training_api();
    uint8_t carry[TRSESS_CARRY_MAX];
    int carry_len = 0;

    /* the player's settings, from the game as it is, before the canonical boot forgets them */
    if (api != NULL && api->get_settings != NULL) {
        carry_len = api->get_settings(carry, (int)sizeof carry);
    }

    /* the character data this session reads is snapshotted first and mounted, so that the session runs on the
       snapshot and plays back on it, whatever the move editor writes in the meantime */
    if (!tra_snapshot(disc) || !tra_mount(disc)) {
        host_log("training: could not archive the character data; recording is off");
        tra_unmount();
        return 0;
    }
    if (!replay_boot_canonical_match(id, TRSESS_LIVE_SEED, TRSESS_LIVE_TIME, MVC2R_START_FIGHT)) {
        tra_unmount();
        return 0;
    }
    api = training_api();       /* the booted program's */
    if (carry_len > 0 && api != NULL && api->set_settings != NULL) {
        api->set_settings(carry, carry_len);
    } else {
        carry_len = 0;
    }
    if (!trsess_rec_begin(id, TRSESS_LIVE_SEED, TRSESS_LIVE_TIME, MVC2R_START_FIGHT)) {
        tra_unmount();
        return 0;
    }
    rec.carry_len = (uint16_t)carry_len;
    memcpy(rec.carry, carry, (size_t)carry_len);
    memcpy(rec.disc_id, disc, sizeof rec.disc_id);
    rec.dll_hash = trsess_dll_hash();
    make_live_dir();
    journal_at_tmp = 0;
    if (live_dir[0] != 0) {
        char jpath[300];
        snprintf(jpath, sizeof jpath, "%s/session.journal", live_dir);
        live_journal_begin(jpath);
    }
    return 1;
}

int trsess_rec_begin_derived(const TRSESS_POINT* from) {
    if (rec_on || from == NULL || from->path[0] == 0 ||
        !trsess_rec_begin(from->build_id, from->seed, from->timestamp_utc, from->start_mode)) {
        return 0;
    }
    memcpy(rec.disc_id, from->disc_id, sizeof rec.disc_id);
    rec.dll_hash = from->dll_hash;
    trsess_rec_set_source(from->path, from->frame, from->events, from->hash);
    /* the journal starts with the recording, not when a takeover is kept: the checks recorded in between need records */
    journal_at_tmp = 0;
    MKDIR("replays");
    MKDIR("replays/training");
    if (trsess_rec_journal(TRSESS_DERIVED_JOURNAL)) {
        journal_at_tmp = 1;
    } else {
        host_log("training: could not start the session journal %s; recording goes on without one",
                 TRSESS_DERIVED_JOURNAL);
    }
    return 1;
}

int trsess_live_adopt(void) {
    if (!rec_on) {
        return 0;
    }
    tra_unmount();
    if (rec.disc_id[0] != 0 && !tra_mount(rec.disc_id)) {
        host_log("training: the character data %s is not in the archive; this is not recorded", rec.disc_id);
        trsess_rec_finish(NULL);
        return 0;
    }
    make_live_dir();
    host_log("training: recording a session derived from %s at frame %u (%u events)", rec.src_path, rec.src_frame,
             rec.src_event);
    return 1;
}

int trsess_live_begin_derived(const TRSESS_POINT* from) {
    return trsess_rec_begin_derived(from) && trsess_live_adopt();
}

/* A crash in the middle of a session leaves its journal (about 23 MB a minute of fight) with no session.mvc2t beside it,
   and a derived one may leave the temporary journal: nothing else ever removes them. A journal beside a session.mvc2t
   stays: a seal that crashed can be run again from it (--session-seal). Another instance may be recording right now; its open journal cannot be
   deleted on Windows (sharing violation), so a refused delete just leaves it. Runs once at startup, not in the seal. */
void trsess_clean_stale_journals(void) {
#ifdef _WIN32
    WIN32_FIND_DATAA fd;
    HANDLE h;
    char path[400], dir[400];

    if (remove(TRSESS_DERIVED_JOURNAL) == 0) {
        host_log("training: removed stale journal %s", TRSESS_DERIVED_JOURNAL);
    }
    h = FindFirstFileA("replays/training/*", &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || strcmp(fd.cFileName, ".") == 0 ||
            strcmp(fd.cFileName, "..") == 0) {
            continue;
        }
        snprintf(dir, sizeof dir, "replays/training/%s", fd.cFileName);
        snprintf(path, sizeof path, "%s/session.mvc2t", dir);
        if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
            continue;       /* saved: its journal is kept for a seal */
        }
        snprintf(path, sizeof path, "%s/session.journal", dir);
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) {
            continue;
        }
        if (remove(path) == 0) {
            host_log("training: removed stale journal %s", path);
            RMDIR(dir);     /* fails while notes or their screenshots are there: they stay */
        } else {
            host_log("training: stale journal %s is in use; left it", path);
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    /* on POSIX an open file can be unlinked, which would destroy another instance's live journal; the seal is
       Windows-only anyway */
#endif
}

/* writes the session into its folder and stops recording */
void trsess_live_end(void) {
    char path[300];
    char jpath[300];
    uint32_t frames;
    int saved, fight, jtmp;
    TRSESS* s;

    if (!rec_on) {
        return;
    }
    fight = rec_fight;
    /* where the journal is, before take closes it (the journal module forgets its path then) */
    jtmp = journal_at_tmp;
    journal_at_tmp = 0;
    if (jtmp) {
        snprintf(jpath, sizeof jpath, "%s", TRSESS_DERIVED_JOURNAL);
    } else if (live_dir[0] != 0) {
        snprintf(jpath, sizeof jpath, "%s/session.journal", live_dir);
    } else {
        jpath[0] = 0;
    }
    s = trsess_rec_take();
    if (s == NULL) {
        if (jpath[0] != 0) {
            remove(jpath);
        }
        return;
    }
    frames = s->frame_count;
    saved = 0;
    if (!fight) {
        host_log("training session not kept: it never reached the fight");
        if (jpath[0] != 0) {
            remove(jpath);
        }
        if (live_dir[0] != 0) {
            RMDIR(live_dir);    /* empty: notes and their screenshots come with the fight */
        }
    } else if (frames > 0 && live_dir[0] != 0) {
        snprintf(path, sizeof path, "%s/session.mvc2t", live_dir);
        if (trsess_save(s, path)) {
            saved = 1;
            write_notes(s);
            host_log("training session saved: %s (frames=%u events=%u checks=%u chapters=%u notes=%u)", path, frames,
                     s->event_count, s->check_count, s->chapter_count, s->bookmark_count);
        } else {
            host_log("training session NOT saved: could not write %s", path);
        }
    }
    if (jpath[0] != 0) {
        if (!saved) {
            remove(jpath);
        } else {
            char dest[300];
            FILE* have;
            snprintf(dest, sizeof dest, "%s/session.journal", live_dir);
            if (jtmp && rename(jpath, dest) != 0) {
                host_log("training: could not move the session journal to %s", dest);
                remove(jpath);
            }
            /* the journal is in the folder: the seal runs in the background, the session as it plays now until it ends */
            have = fopen(dest, "rb");
            if (have != NULL) {
                fclose(have);
                trsess_seal_spawn(path, dest);
            }
        }
    }
    training_slots_session_saved(rec_serial, saved ? path : NULL);
    live_dir[0] = 0;
    tra_unmount();      /* the disc is the live one again */
    trsess_free(s);
    free(s);
}

/* ---- Re-simulation ---- */

static int apply_event(const TRSESS_EVENT* e) {
    switch (e->kind) {
    case TRSESS_EV_SAVE:
        return training_slot_save(e->a);
    case TRSESS_EV_LOAD:
        return training_slot_load(e->a) == TR_LOAD_OK;     /* every slot a log loads was saved in it */
    case TRSESS_EV_RESET:
        training_request_reset(e->a, e->b);
        return 1;
    case TRSESS_EV_RUN:
        training_run_pending_reset();
        return 1;
    default:
        return 0;
    }
}

static int compare(const TRSESS* src, const TRSESS* got, uint32_t* first_frame) {
    uint32_t i, n, bad = 0;
    *first_frame = 0;
    if (got->frame_count != src->frame_count) {
        host_log("SESSION_RESIM frames %u != %u", got->frame_count, src->frame_count);
        bad++;
    }
    if (got->event_count != src->event_count) {
        host_log("SESSION_RESIM events %u != %u", got->event_count, src->event_count);
        bad++;
    }
    /* a file from before version 3 has no lead-in (0), and a derived session none either; only a recorded one is
       checked */
    if (src->lead_in != 0 && got->lead_in != src->lead_in) {
        host_log("SESSION_RESIM the fight starts at frame %u, not %u", got->lead_in, src->lead_in);
        bad++;
    }
    n = got->event_count < src->event_count ? got->event_count : src->event_count;
    for (i = 0; i < n; i++) {
        if (got->events[i].frame != src->events[i].frame || got->events[i].kind != src->events[i].kind ||
            got->events[i].a != src->events[i].a || got->events[i].b != src->events[i].b) {
            host_log("SESSION_RESIM event %u differs (frame %u kind %u)", i, src->events[i].frame,
                     src->events[i].kind);
            bad++;
            break;
        }
    }
    if (got->chapter_count != src->chapter_count) {
        host_log("SESSION_RESIM chapters %u != %u", got->chapter_count, src->chapter_count);
        bad++;
    }
    n = got->chapter_count < src->chapter_count ? got->chapter_count : src->chapter_count;
    for (i = 0; i < n; i++) {
        if (got->chapters[i].frame != src->chapters[i].frame || got->chapters[i].kind != src->chapters[i].kind) {
            host_log("SESSION_RESIM chapter %u differs (frame %u kind %u)", i, src->chapters[i].frame,
                     src->chapters[i].kind);
            bad++;
            break;
        }
    }
    if (got->check_count != src->check_count) {
        host_log("SESSION_RESIM checks %u != %u", got->check_count, src->check_count);
        bad++;
    }
    n = got->check_count < src->check_count ? got->check_count : src->check_count;
    for (i = 0; i < n; i++) {
        if (got->checks[i].frame != src->checks[i].frame || got->checks[i].hash != src->checks[i].hash) {
            if (bad == 0 || *first_frame == 0) {
                *first_frame = src->checks[i].frame;
            }
            host_log("SESSION_RESIM DESYNC at frame %u: got %016llX != expected %016llX",
                     src->checks[i].frame, (unsigned long long)got->checks[i].hash,
                     (unsigned long long)src->checks[i].hash);
            bad++;
            break;
        }
    }
    return (int)bad;
}

static TRSESS_PROGRESS boot_progress;

void trsess_set_boot_progress(TRSESS_PROGRESS progress) {
    boot_progress = progress;
}

/* the point (frame, events applied) is one the recorder passed through */
static int point_ok(const TRSESS* s, uint32_t frame, uint32_t events) {
    if (frame > s->frame_count || events > s->event_count) {
        return 0;
    }
    if (events > 0 && s->events[events - 1u].frame > frame) {
        return 0;
    }
    return events == s->event_count || s->events[events].frame >= frame;
}

/* input frames and events from the boot state, recording when the recorder is on */
static void run_log(const TRSESS* src, uint32_t frame, uint32_t events, int report) {
    uint32_t f, ev = 0, next_report = 0;

    for (f = 0;; f++) {
        while (ev < events && src->events[ev].frame == f) {
            if (!apply_event(&src->events[ev])) {
                host_log("SESSION_RESIM event %u (kind %u) did not apply at frame %u", ev, src->events[ev].kind, f);
            }
            ev++;
        }
        if (f >= frame) {
            break;
        }
        trsess_set_input(src, f);
        trsess_rec_frame();
        naomi_run_frame();
        sdl_audio_step_silent();
        trsess_rec_frame_done();
        if (report && boot_progress != NULL && f >= next_report) {
            boot_progress(f, frame);
            next_report = f + 600u;
        }
    }
}

int trsess_run_to(const TRSESS* src, uint32_t frame, uint32_t events) {
    int saved_discard = rd_discard;
    if (src == NULL || !point_ok(src, frame, events)) {
        return 0;
    }
    rd_discard = 1;
    run_log(src, frame, events, 0);
    rd_discard = saved_discard;
    return 1;
}

static int boot_depth(const TRSESS* src, int depth) {
    TRSESS up;
    int saved_discard, same_disc;

    if (src->src_path[0] == 0) {
        tra_unmount();
        if (src->disc_id[0] != 0 && !tra_mount(src->disc_id)) {
            host_log("SESSION_RESIM the character data %s is not in the archive", src->disc_id);
            return 0;
        }
        if (!replay_boot_canonical_match(src->build_id, src->seed, src->timestamp_utc, src->start_mode)) {
            host_log("SESSION_RESIM boot failed for %s", src->build_id);
            tra_unmount();
            return 0;
        }
        if (src->dll_hash != 0 && trsess_dll_hash() != src->dll_hash) {
            host_log("SESSION_RESIM the game changed since this session was recorded: patch %s has a different "
                     "dc_game.dll", src->build_id);
            tra_unmount();
            return 0;
        }
        if (src->carry_len > 0) {       /* the settings the live session put back after its boot */
            const MVC2_TRAINING_API* api = training_api();
            if (api == NULL || api->set_settings == NULL) {
                host_log("SESSION_RESIM this session carries settings its patch cannot take back");
                tra_unmount();
                return 0;
            }
            api->set_settings(src->carry, src->carry_len);
        }
        training_clear_slots();
        return 1;
    }
    /* a derived session: its source first, up to where this one starts */
    if (depth >= TRSESS_MAX_CHAIN) {
        host_log("SESSION_RESIM more than %d sessions in a chain of derived sessions", TRSESS_MAX_CHAIN);
        return 0;
    }
    if (!trsess_load(&up, src->src_path)) {
        host_log("SESSION_RESIM the session this one continues cannot be read: %s", src->src_path);
        return 0;
    }
    if (strcmp(up.build_id, src->build_id) != 0 || up.dll_hash != src->dll_hash) {
        host_log("SESSION_RESIM the session this one continues ran on another build: %s", src->src_path);
        trsess_free(&up);
        return 0;
    }
    if (!point_ok(&up, src->src_frame, src->src_event)) {
        host_log("SESSION_RESIM %s has no frame %u with %u events applied", src->src_path, src->src_frame,
                 src->src_event);
        trsess_free(&up);
        return 0;
    }
    if (!boot_depth(&up, depth + 1)) {
        trsess_free(&up);
        return 0;
    }
    host_log("SESSION_RESIM running %s to frame %u (%u events) first", src->src_path, src->src_frame, src->src_event);
    saved_discard = rd_discard;
    rd_discard = 1;
    run_log(&up, src->src_frame, src->src_event, 1);
    rd_discard = saved_discard;
    same_disc = strcmp(up.disc_id, src->disc_id) == 0;
    trsess_free(&up);
    if (trsess_hash() != src->src_hash) {
        host_log("SESSION_RESIM the session this one continues does not reach the state it starts from (%016llX != "
                 "%016llX): %s", (unsigned long long)trsess_hash(), (unsigned long long)src->src_hash, src->src_path);
        tra_unmount();
        return 0;
    }
    if (!same_disc) {   /* the derived session read its own character data from then on */
        tra_unmount();
        if (src->disc_id[0] != 0 && !tra_mount(src->disc_id)) {
            host_log("SESSION_RESIM the character data %s is not in the archive", src->disc_id);
            return 0;
        }
    }
    training_clear_slots();     /* the source's slots are not this session's */
    return 1;
}

int trsess_boot(const TRSESS* src) {
    return src != NULL && boot_depth(src, 0);
}

void trsess_set_input(const TRSESS* src, uint32_t f) {
    HOST_INPUT in;
    memset(&in, 0, sizeof in);
    in.player[0] = src->p1[f];
    in.player[1] = src->p2[f];
    in.coin = (src->misc[f] & TRSESS_MISC_COIN) != 0;
    in.test = (src->misc[f] & TRSESS_MISC_TEST) != 0;
    host_set_input(&in);
}

int trsess_resim(const TRSESS* src, TRSESS* out) {
    uint32_t first;
    int saved_discard = rd_discard, bad;
    TRSESS* got;

    if (src == NULL || out == NULL) {
        return -1;
    }
    if (!trsess_boot(src)) {
        return -1;
    }
    rd_discard = 1;
    trsess_rec_begin(src->build_id, src->seed, src->timestamp_utc, src->start_mode);
    if (src->src_path[0] != 0) {
        trsess_rec_set_source(src->src_path, src->src_frame, src->src_event, src->src_hash);
    }
    run_log(src, src->frame_count, src->event_count, 0);
    rd_discard = saved_discard;
    tra_unmount();
    got = trsess_rec_take();
    if (got == NULL) {
        return -1;
    }
    bad = compare(src, got, &first);
    *out = *got;
    free(got);
    return bad;
}

int trsess_verify_cli(const char* path) {
    TRSESS src, got;
    int bad;
    if (path == NULL || !trsess_load(&src, path)) {
        host_log("SESSION_VERIFY FAIL: cannot open %s", path != NULL ? path : "(null)");
        return 1;
    }
    bad = trsess_resim(&src, &got);
    if (bad != 0) {
        host_log("SESSION_VERIFY FAIL mismatches=%d path=%s", bad, path);
        trsess_free(&src);
        trsess_free(&got);
        return 1;
    }
    host_log("SESSION_VERIFY PASS frames=%u events=%u checks=%u build=%s", src.frame_count, src.event_count,
             src.check_count, src.build_id);
    trsess_free(&src);
    trsess_free(&got);
    return 0;
}
