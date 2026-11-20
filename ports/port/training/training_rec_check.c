/*
 * training_rec_check.c  Headless CLI self-test for training sessions (--session-check)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "training_rec.h"
#include "naomi_host.h"

#define CHECK_PATH "session_check.tmp.mvc2t"

static int fail(const char* name, const char* why) {
    host_log("SESSION_CHECK FAIL %s: %s", name, why);
    remove(CHECK_PATH);
    return 0;
}

static void build_sample(TRSESS* s) {
    uint32_t i;
    trsess_init(s);
    snprintf(s->build_id, sizeof s->build_id, "umvsc2-test-%08x", 0xABCDEF01u);
    s->seed = 0xFFFFFFFFu;
    s->timestamp_utc = 946684800LL;
    s->start_mode = 1;
    for (i = 0; i < 3000u; i++) {
        uint32_t a = (i / 40u) % 7u == 0 ? 0u : (i * 2654435761u);
        uint32_t b = (i % 250u) < 100u ? 0xFFFFFFFFu : (i & 0x3FFu);
        trsess_push_frame(s, a, b);
        if (i == 100u) {
            trsess_push_event(s, TRSESS_EV_SAVE, 0, 0);
        }
        if (i == 700u) {
            trsess_push_event(s, TRSESS_EV_LOAD, 15, 0);
            trsess_push_check(s, 0x0123456789ABCDEFull);
        }
        if (i == 701u) {
            trsess_push_event(s, TRSESS_EV_RESET, 2, 1);
            trsess_push_event(s, TRSESS_EV_RESET, 1, 0);
        }
        if (i % 60u == 59u) {
            trsess_push_check(s, ((uint64_t)i << 40) ^ 0xFEDCBA9876543210ull);
        }
    }
}

static int same(const TRSESS* a, const TRSESS* b) {
    uint32_t i;
    if (strcmp(a->build_id, b->build_id) != 0 || a->seed != b->seed || a->timestamp_utc != b->timestamp_utc ||
        a->start_mode != b->start_mode || a->frame_count != b->frame_count ||
        a->event_count != b->event_count || a->check_count != b->check_count) {
        return 0;
    }
    if (a->frame_count > 0 && (memcmp(a->p1, b->p1, a->frame_count * 4u) != 0 ||
                               memcmp(a->p2, b->p2, a->frame_count * 4u) != 0)) {
        return 0;
    }
    for (i = 0; i < a->event_count; i++) {
        if (a->events[i].frame != b->events[i].frame || a->events[i].kind != b->events[i].kind ||
            a->events[i].a != b->events[i].a || a->events[i].b != b->events[i].b) {
            return 0;
        }
    }
    for (i = 0; i < a->check_count; i++) {
        if (a->checks[i].frame != b->checks[i].frame || a->checks[i].hash != b->checks[i].hash) {
            return 0;
        }
    }
    return 1;
}

static int check_roundtrip(void) {
    TRSESS a, b, empty, e2;
    trsess_init(&b);
    build_sample(&a);
    if (a.event_count != 4u || a.check_count != 51u) {
        trsess_free(&a);
        return fail("roundtrip", "sample has the wrong shape");
    }
    if (!trsess_save(&a, CHECK_PATH) || !trsess_load(&b, CHECK_PATH)) {
        trsess_free(&a);
        return fail("roundtrip", "save or load failed");
    }
    if (!same(&a, &b)) {
        trsess_free(&a);
        trsess_free(&b);
        return fail("roundtrip", "loaded session differs");
    }
    trsess_free(&a);
    trsess_free(&b);
    trsess_init(&empty);
    trsess_init(&e2);
    if (!trsess_save(&empty, CHECK_PATH) || !trsess_load(&e2, CHECK_PATH) || !same(&empty, &e2)) {
        trsess_free(&e2);
        return fail("roundtrip", "empty session failed");
    }
    trsess_free(&e2);
    remove(CHECK_PATH);
    host_log("SESSION_CHECK PASS roundtrip");
    return 1;
}

static int write_bytes(const char* path, const uint8_t* buf, size_t n) {
    FILE* f = fopen(path, "wb");
    int ok;
    if (f == NULL) {
        return 0;
    }
    ok = fwrite(buf, 1, n, f) == n;
    return (fclose(f) == 0) && ok;
}

static int check_reject(void) {
    TRSESS a, b;
    uint8_t* buf;
    long size;
    FILE* f;
    size_t cut;
    static const size_t cuts[] = { 0, 5, 40, 73, 74, 90, 200, 0 };
    size_t i;

    build_sample(&a);
    if (!trsess_save(&a, CHECK_PATH)) {
        trsess_free(&a);
        return fail("reject", "save failed");
    }
    trsess_free(&a);
    f = fopen(CHECK_PATH, "rb");
    if (f == NULL) {
        return fail("reject", "reopen failed");
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (uint8_t*)malloc((size_t)size);
    if (buf == NULL || fread(buf, 1, (size_t)size, f) != (size_t)size) {
        fclose(f);
        free(buf);
        return fail("reject", "read failed");
    }
    fclose(f);
    for (i = 0; i < sizeof cuts / sizeof cuts[0]; i++) {
        cut = i + 1 == sizeof cuts / sizeof cuts[0] ? (size_t)size - 1u : cuts[i];
        if (!write_bytes(CHECK_PATH, buf, cut)) {
            free(buf);
            return fail("reject", "write failed");
        }
        if (trsess_load(&b, CHECK_PATH)) {
            free(buf);
            trsess_free(&b);
            return fail("reject", "a truncated file loaded");
        }
    }
    buf[0] = 'X';
    if (!write_bytes(CHECK_PATH, buf, (size_t)size) || trsess_load(&b, CHECK_PATH)) {
        free(buf);
        return fail("reject", "a bad magic loaded");
    }
    buf[0] = 'M';
    buf[54 + 3] = 0xFF;     /* frame_count beyond the limit */
    if (!write_bytes(CHECK_PATH, buf, (size_t)size) || trsess_load(&b, CHECK_PATH)) {
        free(buf);
        return fail("reject", "an absurd frame count loaded");
    }
    free(buf);
    if (trsess_load(&b, "session_check.missing.mvc2t")) {
        return fail("reject", "a missing file loaded");
    }
    remove(CHECK_PATH);
    host_log("SESSION_CHECK PASS reject");
    return 1;
}

int trsess_run_check_cli(void) {
    if (!check_roundtrip() || !check_reject()) {
        return 1;
    }
    host_log("SESSION_CHECK PASS all");
    return 0;
}
