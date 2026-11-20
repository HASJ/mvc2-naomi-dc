/*
 * training_rec.c  .mvc2t training session file: input log, events and checksums
 *
 * Layout (little endian):
 *   0   magic "MVC2T\x01"
 *   6   build_id[32]
 *   38  seed u32
 *   42  timestamp_utc i64
 *   50  start_mode u8, 3 bytes reserved
 *   54  frame_count, event_count, check_count, p1_bytes, p2_bytes (u32 each)
 *   74  p1 payload, p2 payload (mvc2r_encode_payload streams)
 *   ..  events: frame u32, kind u8, a u8, b u8, 1 reserved   (8 bytes each)
 *   ..  checks: frame u32, hash u64                         (12 bytes each)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "training_rec.h"
#include "naomi_host.h"
#include "replay.h"

#define TRSESS_HEADER_BYTES 74u
#define TRSESS_MAX_FRAMES   4000000u
#define TRSESS_MAX_EVENTS   1000000u
#define TRSESS_MAX_CHECKS   1000000u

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
    free(s->events);
    free(s->checks);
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

int trsess_push_frame(TRSESS* s, uint32_t p1, uint32_t p2) {
    uint32_t cap = s->frame_cap;
    void* a = s->p1;
    void* b = s->p2;
    if (s->frame_count >= TRSESS_MAX_FRAMES) {
        return 0;
    }
    if (!grow(&a, &cap, s->frame_count + 1u, sizeof(uint32_t))) {
        return 0;
    }
    s->p1 = (uint32_t*)a;
    cap = s->frame_cap;
    if (!grow(&b, &cap, s->frame_count + 1u, sizeof(uint32_t))) {
        return 0;
    }
    s->p2 = (uint32_t*)b;
    s->frame_cap = cap;
    s->p1[s->frame_count] = p1;
    s->p2[s->frame_count] = p2;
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

int trsess_save(const TRSESS* s, const char* path) {
    uint8_t hdr[TRSESS_HEADER_BYTES];
    uint8_t *pay1 = NULL, *pay2 = NULL, *rec = NULL;
    uint32_t len1 = 0, len2 = 0, i;
    FILE* f;
    int ok = 0;

    if (s == NULL || path == NULL) {
        return 0;
    }
    if (!mvc2r_encode_payload(s->p1, s->frame_count, &pay1, &len1) ||
        !mvc2r_encode_payload(s->p2, s->frame_count, &pay2, &len2)) {
        free(pay1);
        free(pay2);
        return 0;
    }
    memset(hdr, 0, sizeof hdr);
    memcpy(hdr, "MVC2T\x01", 6);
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
    f = fopen(path, "wb");
    if (f == NULL) {
        free(pay1);
        free(pay2);
        return 0;
    }
    ok = fwrite(hdr, 1, sizeof hdr, f) == sizeof hdr &&
         (len1 == 0 || fwrite(pay1, 1, len1, f) == len1) &&
         (len2 == 0 || fwrite(pay2, 1, len2, f) == len2);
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
    ok = (fclose(f) == 0) && ok;
    free(pay1);
    free(pay2);
    free(rec);
    return ok;
}

int trsess_load(TRSESS* s, const char* path) {
    uint8_t hdr[TRSESS_HEADER_BYTES];
    uint8_t *pay1 = NULL, *pay2 = NULL, *rec = NULL;
    uint32_t len1, len2, i;
    uint32_t* f1 = NULL;
    uint32_t* f2 = NULL;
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
    if (fread(hdr, 1, sizeof hdr, f) != sizeof hdr || memcmp(hdr, "MVC2T\x01", 6) != 0) {
        goto done;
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
    if (s->frame_count > TRSESS_MAX_FRAMES || s->event_count > TRSESS_MAX_EVENTS ||
        s->check_count > TRSESS_MAX_CHECKS || len1 > s->frame_count * 5u + 16u ||
        len2 > s->frame_count * 5u + 16u) {
        goto done;
    }
    pay1 = (uint8_t*)malloc(len1 + 1u);
    pay2 = (uint8_t*)malloc(len2 + 1u);
    if (pay1 == NULL || pay2 == NULL || fread(pay1, 1, len1, f) != len1 || fread(pay2, 1, len2, f) != len2) {
        goto done;
    }
    if (!mvc2r_decode_payload(pay1, len1, s->frame_count, &f1) ||
        !mvc2r_decode_payload(pay2, len2, s->frame_count, &f2)) {
        goto done;
    }
    s->p1 = f1;
    s->p2 = f2;
    f1 = f2 = NULL;
    s->frame_cap = s->frame_count;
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
    ok = 1;
done:
    fclose(f);
    free(pay1);
    free(pay2);
    free(rec);
    free(f1);
    free(f2);
    if (!ok) {
        trsess_free(s);
    }
    return ok;
}
