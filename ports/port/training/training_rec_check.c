/*
 * training_rec_check.c  Headless CLI self-test for training sessions (--session-check)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#define RMDIR(p) _rmdir(p)
#else
#include <unistd.h>
#define RMDIR(p) rmdir(p)
#endif

#include "training_rec.h"
#include "training_resync.h"
#include "training_play.h"
#include "playback.h"
#include "playback_marks.h"
#include "training.h"
#include "training_archive.h"
#include "naomi_host.h"
#include "naomi_input.h"
#include "patch_dll.h"
#include "rd.h"
#include "replay.h"
#include "sdl_front.h"

extern void sdl_audio_step_silent(void);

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
    snprintf(s->disc_id, sizeof s->disc_id, "%s", "0123456789abcdef");
    s->dll_hash = 0x1122334455667788ull;
    snprintf(s->src_path, sizeof s->src_path, "%s", "replays/training/2026-11-21_120000/session.mvc2t");
    s->src_frame = 123456u;
    s->src_event = 42u;
    s->src_hash = 0x8877665544332211ull;
    s->lead_in = 1234u;
    s->carry_len = 5u;
    memcpy(s->carry, "þÿ", 5);
    for (i = 0; i < 3000u; i++) {
        uint32_t a = (i / 40u) % 7u == 0 ? 0u : (i * 2654435761u);
        uint32_t b = (i % 250u) < 100u ? 0xFFFFFFFFu : (i & 0x3FFu);
        trsess_push_frame(s, a, b, i % 97u == 0 ? TRSESS_MISC_COIN | TRSESS_MISC_TEST : 0u);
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
        if (i == 1500u) {
            trsess_push_chapter(s, TRSESS_CH_IDLE);
            trsess_push_bookmark(s, "a note");
            trsess_push_bookmark(s, "");
            trsess_push_bookmark(s, "a long note that fills the field right up to the last character it can hold .......... end");
        }
        if (i == 2000u) {
            trsess_push_chapter(s, TRSESS_CH_LOAD);
            trsess_push_chapter(s, TRSESS_CH_RESET);
        }
        if (i % 60u == 59u) {
            trsess_push_check(s, ((uint64_t)i << 40) ^ 0xFEDCBA9876543210ull);
        }
    }
}

static int same(const TRSESS* a, const TRSESS* b) {
    uint32_t i;
    if (strcmp(a->build_id, b->build_id) != 0 || a->seed != b->seed || a->timestamp_utc != b->timestamp_utc ||
        a->start_mode != b->start_mode || strcmp(a->disc_id, b->disc_id) != 0 || a->dll_hash != b->dll_hash ||
        strcmp(a->src_path, b->src_path) != 0 || a->src_frame != b->src_frame || a->src_event != b->src_event ||
        a->src_hash != b->src_hash || a->lead_in != b->lead_in || a->carry_len != b->carry_len ||
        memcmp(a->carry, b->carry, a->carry_len) != 0 || a->frame_count != b->frame_count ||
        a->event_count != b->event_count || a->check_count != b->check_count ||
        a->chapter_count != b->chapter_count || a->bookmark_count != b->bookmark_count) {
        return 0;
    }
    if (a->frame_count > 0 && (memcmp(a->p1, b->p1, a->frame_count * 4u) != 0 ||
                               memcmp(a->p2, b->p2, a->frame_count * 4u) != 0 ||
                               memcmp(a->misc, b->misc, a->frame_count * 4u) != 0)) {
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
    for (i = 0; i < a->chapter_count; i++) {
        if (a->chapters[i].frame != b->chapters[i].frame || a->chapters[i].kind != b->chapters[i].kind) {
            return 0;
        }
    }
    for (i = 0; i < a->bookmark_count; i++) {
        if (a->bookmarks[i].frame != b->bookmarks[i].frame ||
            strcmp(a->bookmarks[i].text, b->bookmarks[i].text) != 0) {
            return 0;
        }
    }
    return 1;
}

static int write_bytes(const char* path, const uint8_t* buf, size_t n);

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
    trsess_free(&b);
    /* a version 1 file (no source block) still loads, as a session with no source */
    {
        FILE* f = fopen(CHECK_PATH, "rb");
        uint8_t* buf = (uint8_t*)malloc(1u << 20);
        size_t n = f != NULL && buf != NULL ? fread(buf, 1, 1u << 20, f) : 0;
        int ok;
        if (f != NULL) {
            fclose(f);
        }
        ok = n > 110u + 410u && buf[5] == 3;     /* version 3 adds 276 bytes, then 134 */
        if (ok) {
            buf[5] = 1;
            memmove(buf + 110, buf + 110 + 410, n - 110u - 410u);
            ok = write_bytes(CHECK_PATH, buf, n - 410u) && trsess_load(&b, CHECK_PATH);
        }
        free(buf);
        a.src_path[0] = 0;
        a.src_frame = a.src_event = 0;
        a.src_hash = 0;
        a.lead_in = 0;
        a.carry_len = 0;
        if (!ok || !same(&a, &b)) {
            trsess_free(&a);
            trsess_free(&b);
            return fail("roundtrip", "a version 1 file does not load as one with no source");
        }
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
    static const size_t cuts[] = { 0, 5, 40, 85, 86, 109, 110, 150, 250, 0 };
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

/* one pass of the main loop's training branch, as it runs with the gate open */
static void live_frame(uint32_t p1, uint32_t p2) {
    HOST_INPUT in;
    memset(&in, 0, sizeof in);
    in.player[0] = p1;
    in.player[1] = p2;
    host_set_input(&in);
    training_tick();
    training_run_pending_reset();
    trsess_rec_frame();
    naomi_run_frame();
    sdl_audio_step_silent();
    trsess_rec_frame_done();
}

static void run_frames(int n, int seed) {
    int i;
    for (i = 0; i < n; i++) {
        int t = (i + seed) % 90;
        uint32_t p1 = t < 20 ? JVS_RIGHT : (t < 24 ? JVS_B1 : (t < 50 ? JVS_LEFT : (t < 56 ? (JVS_DOWN | JVS_B4) : 0u)));
        uint32_t p2 = t < 30 ? 0u : (t < 36 ? JVS_B2 : (t < 60 ? JVS_RIGHT : 0u));
        live_frame(p1, p2);
    }
}

static int count_kind(const TRSESS* s, uint8_t kind) {
    uint32_t i;
    int n = 0;
    for (i = 0; i < s->event_count; i++) {
        n += s->events[i].kind == kind;
    }
    return n;
}

/* records a scripted session through the real key and reset paths */
static int record_script(TRSESS* out) {
    const MVC2_TRAINING_API* api;
    TRSESS* got;
    int f, i;

    if (!replay_boot_canonical_match(patch_dll_active_id(), 1u, 946684800LL, MVC2R_START_FIGHT)) {
        return fail("record", "canonical boot failed");
    }
    api = training_api();       /* the booted program's, which a patch boot replaces */
    training_clear_slots();
    rd_discard = 1;
    trsess_rec_begin(patch_dll_active_id(), 1u, 946684800LL, MVC2R_START_FIGHT);
    for (f = 0; f < 3000 && api->state() != MVC2_TRAINING_FIGHT; f++) {
        live_frame((f % 30) < 2 ? JVS_B1 : 0u, 0u);
    }
    if (api->state() != MVC2_TRAINING_FIGHT) {
        trsess_rec_finish(NULL);
        return fail("record", "never reached the fight");
    }
    run_frames(120, 0);
    training_key(SDL_SCANCODE_INSERT, 0);       /* save slot 1 */
    run_frames(90, 7);
    training_key(SDL_SCANCODE_HOME, 0);         /* load it */
    run_frames(60, 3);
    training_key(SDL_SCANCODE_DELETE, JVS_LEFT);
    run_frames(60, 11);
    training_key(SDL_SCANCODE_PAGEDOWN, 0);
    training_key(SDL_SCANCODE_INSERT, 0);       /* save slot 2 */
    run_frames(40, 5);
    training_key(SDL_SCANCODE_DELETE, JVS_RIGHT);
    for (i = 0; i < 20; i++) {                  /* the hold-to-swap request, 15 ticks later (one is skipped while the reset runs) */
        training_note_held(1);
        live_frame(0u, 0u);
    }
    run_frames(100, 2);
    training_key(SDL_SCANCODE_HOME, 0);         /* load slot 2 */
    run_frames(130, 9);
    got = trsess_rec_take();
    if (got == NULL) {
        return fail("record", "no session");
    }
    *out = *got;
    free(got);
    return 1;
}

static int count_chapters(const TRSESS* s, uint8_t kind) {
    uint32_t i;
    int n = 0;
    for (i = 0; i < s->chapter_count; i++) {
        n += s->chapters[i].kind == kind;
    }
    return n;
}

/* a minute of nothing marks one idle chapter, and the marks are re-simulated */
static int check_idle_chapters(void) {
    const MVC2_TRAINING_API* api;
    TRSESS* got;
    TRSESS a, b;
    int f, bad;

    if (!replay_boot_canonical_match(patch_dll_active_id(), 1u, 946684800LL, MVC2R_START_FIGHT)) {
        return fail("chapters", "canonical boot failed");
    }
    api = training_api();
    training_clear_slots();
    rd_discard = 1;
    trsess_rec_begin(patch_dll_active_id(), 1u, 946684800LL, MVC2R_START_FIGHT);
    for (f = 0; f < 3000 && api->state() != MVC2_TRAINING_FIGHT; f++) {
        live_frame((f % 30) < 2 ? JVS_B1 : 0u, 0u);
    }
    for (f = 0; f < 7400; f++) {
        live_frame(0u, 0u);
    }
    got = trsess_rec_take();
    if (got == NULL) {
        return fail("chapters", "no session");
    }
    a = *got;
    free(got);
    if (count_chapters(&a, TRSESS_CH_IDLE) != 2 || a.chapters[0].frame < TRSESS_CHAPTER_GAP ||
        a.chapters[1].frame - a.chapters[0].frame < TRSESS_CHAPTER_GAP) {
        host_log("SESSION_CHECK chapters: idle=%d first=%u", count_chapters(&a, TRSESS_CH_IDLE),
                 a.chapter_count > 0 ? a.chapters[0].frame : 0u);
        trsess_free(&a);
        return fail("chapters", "expected two idle chapters at least a minute apart");
    }
    bad = trsess_resim(&a, &b);
    trsess_free(&b);
    if (bad != 0) {
        trsess_free(&a);
        return fail("chapters", "re-simulation does not match");
    }
    a.chapters[0].frame += 1u;      /* a moved chapter mark must be caught */
    bad = trsess_resim(&a, &b);
    trsess_free(&b);
    trsess_free(&a);
    if (bad <= 0) {
        return fail("chapters", "a moved chapter was not detected");
    }
    host_log("SESSION_CHECK PASS chapters");
    return 1;
}

/* the notes field: text typed, backspace, keep and cancel, and the pause put back */
static int check_notes(void) {
    const MVC2_TRAINING_API* api;
    TRSESS* got;
    char dir[256], path[300], line[512];
    FILE* f;
    int f2, ok = 0;

    _putenv("MVC2_ARCHIVE=0");       /* this check does not archive the real character data */
    if (!trsess_live_begin()) {
        _putenv("MVC2_ARCHIVE=");
        return fail("notes", "live begin failed");
    }
    _putenv("MVC2_ARCHIVE=");
    snprintf(dir, sizeof dir, "%s", trsess_live_dir());
    api = training_api();
    rd_discard = 1;
    for (f2 = 0; f2 < 3000 && api->state() != MVC2_TRAINING_FIGHT; f2++) {
        live_frame((f2 % 30) < 2 ? JVS_B1 : 0u, 0u);
    }
    run_frames(30, 0);
    if (!training_note_begin() || !training_paused() || training_note_begin()) {
        return fail("notes", "the hotkey did not open the field once and pause");
    }
    training_note_text("ab\xC3\xA9\x01");  /* any language; a control character is dropped */
    training_note_text("\xE8\xAA\x9E");
    training_note_backspace();                 /* the whole character */
    training_note_commit();
    if (training_note_active() || training_paused() || trsess_note_count() != 1u) {
        return fail("notes", "keeping a note did not close the field, resume and keep one bookmark");
    }
    training_toggle_pause();                   /* already paused when the hotkey comes: stays paused */
    if (!training_note_begin()) {
        return fail("notes", "the hotkey did not open while paused");
    }
    training_note_text("never kept");
    training_note_cancel();
    if (training_note_active() || !training_paused() || trsess_note_count() != 1u) {
        return fail("notes", "canceling a note changed the pause or kept a bookmark");
    }
    training_toggle_pause();
    got = trsess_rec_take();
    if (got == NULL || got->bookmark_count != 1u || strcmp(got->bookmarks[0].text, "ab\xC3\xA9") != 0) {
        free(got);
        return fail("notes", "the bookmark does not hold the typed text");
    }
    trsess_live_write_notes();                 /* recorder already taken: nothing to write, must not crash */
    trsess_free(got);
    free(got);
    snprintf(path, sizeof path, "%s/notes.md", dir);
    f = fopen(path, "r");
    ok = f != NULL;
    if (f != NULL) {
        ok = 0;
        while (fgets(line, sizeof line, f) != NULL) {
            ok |= strstr(line, ": ab\xC3\xA9 ![](note_1.bmp)") != NULL;
        }
        fclose(f);
    }
    remove(path);
    snprintf(path, sizeof path, "%s/session.journal", dir);     /* taken, not ended: the journal was kept for a seal */
    remove(path);
    RMDIR(dir);
    if (!ok) {
        return fail("notes", "notes.md is missing or lacks the note");
    }
    host_log("SESSION_CHECK PASS notes");
    return 1;
}

#define ARCH_ROOT "session_check_archive"
#define ARCH_DISC "session_check_disc"

static void rm_tree(const char* dir) {
#ifdef _WIN32
    WIN32_FIND_DATAA fd;
    char pat[400], p[400];
    HANDLE h;
    snprintf(pat, sizeof pat, "%s/*", dir);
    h = FindFirstFileA(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) {
                continue;
            }
            snprintf(p, sizeof p, "%s/%s", dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                rm_tree(p);
            } else {
                remove(p);
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    RMDIR(dir);
#else
    (void)dir;
#endif
}

static void write_fake(const char* name, unsigned char fill, int n) {
    char p[300];
    unsigned char buf[256];
    FILE* f;
    snprintf(p, sizeof p, ARCH_DISC "/%s", name);
    memset(buf, fill, sizeof buf);
    f = fopen(p, "wb");
    if (f != NULL) {
        fwrite(buf, 1, (size_t)n, f);
        fclose(f);
    }
}

static int archive_fail(const char* why) {
    tra_unmount();
    rm_tree(ARCH_ROOT);
    rm_tree(ARCH_DISC);
    return fail("archive", why);
}

/* a snapshot is kept by content: the same files give the same id, a changed file a new one and one more blob,
   and a mounted set stands in front of the disc until it is unmounted */
static int check_archive(void) {
    char id1[TRA_ID_LEN + 1], id2[TRA_ID_LEN + 1], id3[TRA_ID_LEN + 1], p[400], mounted[400];
    unsigned char b = 0;
    FILE* f;

    rm_tree(ARCH_ROOT);
    rm_tree(ARCH_DISC);
    _mkdir(ARCH_DISC);
    tra_set_root(ARCH_ROOT);
    write_fake("PL00_DAT.BIN", 0x11, 200);
    write_fake("PL01_DAT.BIN", 0x22, 150);
    write_fake("PL3A_DAT.BIN", 0x33, 100);
    if (!tra_snapshot_dir(ARCH_DISC, id1) || strlen(id1) != TRA_ID_LEN || tra_count_blobs() != 3) {
        return archive_fail("the first snapshot is wrong");
    }
    if (!tra_snapshot_dir(ARCH_DISC, id2) || strcmp(id1, id2) != 0 || tra_count_blobs() != 3) {
        return archive_fail("the same files did not give the same id and blobs");
    }
    write_fake("PL01_DAT.BIN", 0x23, 150);
    if (!tra_snapshot_dir(ARCH_DISC, id3) || strcmp(id1, id3) == 0 || tra_count_blobs() != 4) {
        return archive_fail("a changed file did not give a new id and exactly one new blob");
    }
    if (!tra_mount(id1)) {
        return archive_fail("mounting the first snapshot failed");
    }
    snprintf(mounted, sizeof mounted, "%s", dc_gd_path("PL01_DAT.BIN"));
    if (strstr(mounted, ARCH_ROOT) == NULL) {
        return archive_fail("the mounted snapshot is not in front of the disc");
    }
    f = fopen(mounted, "rb");
    if (f == NULL || fread(&b, 1, 1, f) != 1 || b != 0x22) {
        if (f != NULL) {
            fclose(f);
        }
        return archive_fail("the mounted file is not the first snapshot's");
    }
    fclose(f);
    tra_unmount();
    snprintf(p, sizeof p, "%s", dc_gd_path("PL01_DAT.BIN"));
    if (strstr(p, ARCH_ROOT) != NULL) {
        return archive_fail("unmounting left the snapshot in front of the disc");
    }
    if (tra_mount("ffffffffffffffff") || tra_mount("../../etc/passwd") || tra_mount("0123456789ABCDEF")) {
        return archive_fail("a missing or malformed id mounted");
    }
    tra_unmount();
    rm_tree(ARCH_ROOT);
    rm_tree(ARCH_DISC);
    tra_set_root(NULL);
    host_log("SESSION_CHECK PASS archive");
    return 1;
}

static int check_resim(void) {
    TRSESS a, loaded, got;
    int bad;

    if (!record_script(&a)) {
        return 0;
    }
    if (count_kind(&a, TRSESS_EV_SAVE) != 2 || count_kind(&a, TRSESS_EV_LOAD) != 2 ||
        count_kind(&a, TRSESS_EV_RESET) < 3 || count_kind(&a, TRSESS_EV_RUN) < 3) {
        host_log("SESSION_CHECK events: save=%d load=%d reset=%d run=%d frames=%u", count_kind(&a, TRSESS_EV_SAVE),
                 count_kind(&a, TRSESS_EV_LOAD), count_kind(&a, TRSESS_EV_RESET), count_kind(&a, TRSESS_EV_RUN),
                 a.frame_count);
        trsess_free(&a);
        return fail("resim", "the script did not produce the expected events");
    }
    if (count_chapters(&a, TRSESS_CH_LOAD) != count_kind(&a, TRSESS_EV_LOAD) ||
        count_chapters(&a, TRSESS_CH_RESET) != count_kind(&a, TRSESS_EV_RUN)) {
        trsess_free(&a);
        return fail("resim", "loads and resets did not each mark a chapter");
    }
    bad = trsess_resim(&a, &got);
    if (bad != 0) {
        trsess_free(&a);
        trsess_free(&got);
        return fail("resim", "re-simulation does not match");
    }
    trsess_free(&got);
    /* through a file */
    if (!trsess_save(&a, CHECK_PATH) || !trsess_load(&loaded, CHECK_PATH)) {
        trsess_free(&a);
        return fail("resim", "file round trip failed");
    }
    bad = trsess_resim(&loaded, &got);
    trsess_free(&got);
    if (bad != 0) {
        trsess_free(&a);
        trsess_free(&loaded);
        return fail("resim", "re-simulation of the loaded file does not match");
    }
    host_log("SESSION_CHECK PASS resim frames=%u events=%u checks=%u", a.frame_count, a.event_count, a.check_count);
    /* a session recorded on another dc_game.dll is refused, not replayed wrong */
    loaded.dll_hash = trsess_dll_hash();
    if (loaded.dll_hash != 0) {
        bad = trsess_resim(&loaded, &got);
        trsess_free(&got);
        if (bad != 0) {
            trsess_free(&a);
            trsess_free(&loaded);
            return fail("dllhash", "a matching dc_game.dll hash did not re-simulate");
        }
        loaded.dll_hash ^= 1u;
        bad = trsess_resim(&loaded, &got);
        trsess_free(&got);
        if (bad >= 0) {
            trsess_free(&a);
            trsess_free(&loaded);
            return fail("dllhash", "a changed dc_game.dll hash was not refused");
        }
        loaded.dll_hash = 0;
        host_log("SESSION_CHECK PASS dllhash");
    }
    /* one changed input must be caught */
    loaded.p1[loaded.frame_count - 110u] = JVS_RIGHT | JVS_B3 | JVS_B6;
    loaded.p2[loaded.frame_count - 110u] = JVS_LEFT | JVS_B1;
    bad = trsess_resim(&loaded, &got);
    trsess_free(&got);
    trsess_free(&a);
    trsess_free(&loaded);
    if (bad <= 0) {
        return fail("diverge", "a changed input was not detected");
    }
    remove(CHECK_PATH);
    host_log("SESSION_CHECK PASS diverge");
    return 1;
}


/* a session that saves slot 1 twice, loads it after each save, and resets: the second save overwrites the first */
static int record_overwrite(TRSESS* out, const char* journal) {
    const MVC2_TRAINING_API* api;
    TRSESS* got;
    int f;

    if (!replay_boot_canonical_match(patch_dll_active_id(), 1u, 946684800LL, MVC2R_START_FIGHT)) {
        return fail("playback", "canonical boot failed");
    }
    api = training_api();
    training_clear_slots();
    rd_discard = 1;
    trsess_rec_begin(patch_dll_active_id(), 1u, 946684800LL, MVC2R_START_FIGHT);
    if (journal != NULL && !trsess_rec_journal(journal)) {
        trsess_rec_finish(NULL);
        return fail("resync", "the journal did not start");
    }
    for (f = 0; f < 3000 && api->state() != MVC2_TRAINING_FIGHT; f++) {
        live_frame((f % 30) < 2 ? JVS_B1 : 0u, 0u);
    }
    if (api->state() != MVC2_TRAINING_FIGHT) {
        trsess_rec_finish(NULL);
        return fail("playback", "never reached the fight");
    }
    run_frames(100, 0);
    training_key(SDL_SCANCODE_INSERT, 0);       /* save slot 1: the first snapshot */
    run_frames(150, 7);
    training_key(SDL_SCANCODE_HOME, 0);         /* load it */
    run_frames(80, 3);
    training_key(SDL_SCANCODE_INSERT, 0);       /* save slot 1 again, somewhere else */
    run_frames(170, 11);
    training_key(SDL_SCANCODE_HOME, 0);         /* load the second one */
    run_frames(90, 5);
    training_key(SDL_SCANCODE_DELETE, JVS_RIGHT);
    run_frames(140, 2);
    training_key(SDL_SCANCODE_HOME, 0);         /* and the second one again, after a reset */
    run_frames(200, 9);
    got = trsess_rec_take();
    if (got == NULL) {
        return fail("playback", "no session");
    }
    *out = *got;
    free(got);
    return 1;
}

/* seeks in a zigzag (the far end, the start, then in from both sides) and backward one target at a time; each must
   land on the state the straight run had */
static int landings_ok(const uint32_t* targets, const uint64_t* want, uint32_t n) {
    uint32_t lo = 0, hi = n - 1u, i;

    while (lo <= hi) {
        for (i = 0; i < 2; i++) {
            uint32_t at = i == 0 ? hi : lo;
            if (i == 1 && lo == hi) {
                break;
            }
            if (!pb_seek(targets[at]) || pb_cur() != targets[at] || trsess_hash() != want[at]) {
                host_log("SESSION_CHECK playback: seek to frame %u landed at %u with the wrong state", targets[at],
                         pb_cur());
                return 0;
            }
        }
        if (hi == 0) {
            break;
        }
        lo++;
        hi--;
    }
    for (i = n; i-- > 0;) {
        if (!pb_seek(targets[i]) || trsess_hash() != want[i]) {
            host_log("SESSION_CHECK playback: a backward seek to frame %u landed with the wrong state", targets[i]);
            return 0;
        }
    }
    return 1;
}

/* takeover: a pad that sends what the log has changes nothing, another input does, and reset and leaving go back */
static int check_takeover(const TRSESS* a) {
    uint32_t s, f, e;
    uint64_t h_end, h_start;
    int clear;

    for (s = 301; s + 70u < a->frame_count; s += 7) {   /* a stretch with no event in it */
        clear = 1;
        for (e = 0; e < a->event_count; e++) {
            clear &= !(a->events[e].frame >= s && a->events[e].frame <= s + 61u);
        }
        if (clear) {
            break;
        }
    }
    if (s + 70u >= a->frame_count) {
        return fail("takeover", "no stretch of the session without an event");
    }
    if (pb_paused()) {
        pb_toggle_pause();
    }
    if (!pb_seek(s) || (h_start = trsess_hash(), !pb_seek(s + 60u))) {
        return fail("takeover", "seek failed");
    }
    h_end = trsess_hash();
    if (!pb_seek(s) || pb_takeover() != -1 || !pb_enter_takeover(0) || pb_takeover() != 0) {
        return fail("takeover", "could not take over P1");
    }
    for (f = 0; f < 60u; f++) {
        if (!pb_step(a->p1[s + f], 0u)) {
            return fail("takeover", "a takeover frame did not run");
        }

    }
    if (pb_cur() != s + 60u || trsess_hash() != h_end) {
        return fail("takeover", "a pad sending the logged inputs did not match the log");
    }
    if (!pb_reset_takeover() || pb_cur() != s || trsess_hash() != h_start || pb_takeover() != 0) {
        return fail("takeover", "reset did not go back to where the takeover began");
    }
    for (f = 0; f < 60u; f++) {
        pb_step(JVS_DOWN | JVS_B2 | JVS_B5, 0u);
    }
    if (trsess_hash() == h_end) {
        return fail("takeover", "other inputs on the pad changed nothing");
    }
    pb_exit_takeover();
    if (pb_takeover() != -1 || pb_cur() != s || trsess_hash() != h_start) {
        return fail("takeover", "leaving did not go back to where the takeover began");
    }
    /* and the log plays on from there without a desync, P2 taken the same way */
    if (!pb_enter_takeover(1)) {
        return fail("takeover", "could not take over P2");
    }
    pb_step(0u, a->p2[s]);
    pb_exit_takeover();
    while (pb_cur() < a->frame_count && pb_step(0, 0)) {
    }
    if (pb_mismatches() != 0 || pb_cur() != a->frame_count) {
        return fail("takeover", "the log did not play on cleanly after a takeover");
    }
    host_log("SESSION_CHECK PASS takeover (frames %u to %u)", s, s + 60u);
    return 1;
}

/* playback: a straight run, then seeks back and forth over the overwrite, to every chapter and note */
static int check_playback(void) {
    TRSESS a, b;
    uint32_t targets[512], hashes_n = 0, i, ti = 0, n = 0;
    uint64_t want[512];
    int saves = 0;

    if (!record_overwrite(&a, NULL)) {
        return 0;
    }
    for (i = 0; i < a.event_count; i++) {
        saves += a.events[i].kind == TRSESS_EV_SAVE && a.events[i].a == 0;
    }
    if (saves != 2 || count_kind(&a, TRSESS_EV_LOAD) != 3 || count_kind(&a, TRSESS_EV_RUN) < 1) {
        trsess_free(&a);
        return fail("playback", "the script did not produce two saves of slot 1, three loads and a reset");
    }
    if (!trsess_save(&a, CHECK_PATH)) {
        trsess_free(&a);
        return fail("playback", "cannot write the session");
    }
    if (!trplay_open(CHECK_PATH, NULL)) {
        trsess_free(&a);
        return fail("playback", "a recorded session did not open");
    }
    /* opening runs only the lead-in: the keyframes after it are taken as playback first runs their frames */
    if (pb_cur() != pb_start() || pb_keyframes() > pb_start() / pb_interval() + 1u ||
        pb_keyframes() * pb_interval() >= a.frame_count) {
        host_log("SESSION_CHECK playback: opened at %u (fight at %u) with %u keyframes every %u frames", pb_cur(),
                 pb_start(), pb_keyframes(), pb_interval());
        trplay_close();
        trsess_free(&a);
        return fail("playback", "opening ran more than the lead-in");
    }
    /* targets: every chapter mark, and every 97 frames */
    for (i = 0; i < pbm_count() && n < 400; i++) {
        targets[n++] = pbm_get(i)->frame;
    }
    for (i = 0; i < a.frame_count && n < 500; i += 97u) {
        targets[n++] = i;
    }
    targets[n++] = a.frame_count;
    for (i = 1; i < n; i++) {       /* sorted, no duplicates */
        uint32_t v = targets[i], j = i;
        while (j > 0 && targets[j - 1] > v) {
            targets[j] = targets[j - 1];
            j--;
        }
        targets[j] = v;
    }
    {
        uint32_t m = 0;
        for (i = 0; i < n; i++) {
            if (m == 0 || targets[m - 1] != targets[i]) {
                targets[m++] = targets[i];
            }
        }
        n = m;
    }
    if (!pb_seek(0) || pb_cur() != 0) {
        trplay_close();
        trsess_free(&a);
        return fail("playback", "seek to the start failed");
    }
    /* straight run: the hash at every target as the session plays through */
    while (ti < n && targets[ti] == 0) {
        want[ti++] = trsess_hash();
    }
    while (pb_cur() < a.frame_count) {
        if (!pb_step(0, 0)) {
            break;
        }
        while (ti < n && targets[ti] == pb_cur()) {
            want[ti++] = trsess_hash();
        }
    }
    hashes_n = ti;
    if (hashes_n != n || pb_mismatches() != 0) {
        host_log("SESSION_CHECK playback: reached %u of %u targets, mismatches=%u", hashes_n, n, pb_mismatches());
        trplay_close();
        trsess_free(&a);
        return fail("playback", "the straight run did not play through cleanly");
    }
    if (pb_interval() != TRPLAY_KEYFRAME_INTERVAL || pb_interval_for(216000u, TRPLAY_KEYFRAME_INTERVAL) < 500u ||
        216000u / pb_interval_for(216000u, TRPLAY_KEYFRAME_INTERVAL) > PB_MAX_KEYFRAMES) {
        trplay_close();
        trsess_free(&a);
        return fail("playback", "the keyframe interval does not grow with the session");
    }
    if (!landings_ok(targets, want, n)) {
        trplay_close();
        trsess_free(&a);
        return fail("playback", "a seek did not land on the recorded state");
    }
    /* seek back before the first load, then play through the later loads by stepping */
    if (!pb_seek(a.frame_count / 3u)) {
        trplay_close();
        trsess_free(&a);
        return fail("playback", "seek failed");
    }
    while (pb_cur() < a.frame_count && pb_step(0, 0)) {
    }
    if (pb_mismatches() != 0) {
        trplay_close();
        trsess_free(&a);
        return fail("playback", "playing on from a keyframe desynced");
    }
    host_log("SESSION_CHECK playback: %u targets, %u keyframes, last seek %.1f ms", n, pb_keyframes(),
             pb_last_seek_ms());
    if (!check_takeover(&a)) {
        trplay_close();
        trsess_free(&a);
        return 0;
    }
    /* the same landings with keyframes a long way apart, as a long session has them */
    trplay_close();
    pb_set_max_keyframes(4u);
    if (!trplay_open(CHECK_PATH, NULL) || pb_interval() < a.frame_count / 4u) {
        pb_set_max_keyframes(0);
        trplay_close();
        trsess_free(&a);
        return fail("playback", "a session did not open with widely spaced keyframes");
    }
    if (!landings_ok(targets, want, n) || pb_mismatches() != 0) {
        pb_set_max_keyframes(0);
        trplay_close();
        trsess_free(&a);
        return fail("playback", "a seek with widely spaced keyframes did not land on the recorded state");
    }
    host_log("SESSION_CHECK playback: %u frames between keyframes, last seek %.1f ms", pb_interval(),
             pb_last_seek_ms());
    trplay_close();
    pb_set_max_keyframes(0);
    trplay_close();
    /* a session that does not re-simulate opens, clean up to the changed frame, and its mismatch is found there */
    if (!trsess_load(&b, CHECK_PATH)) {
        trsess_free(&a);
        return fail("playback", "cannot reload the session");
    }
    b.p1[b.frame_count - 120u] = JVS_LEFT | JVS_B3;
    b.p2[b.frame_count - 120u] = JVS_RIGHT | JVS_B6;
    trsess_save(&b, CHECK_PATH);
    if (!trplay_open(CHECK_PATH, NULL) || pb_mismatches() != 0 || !pb_seek(b.frame_count - 120u) ||
        pb_mismatches() != 0 || !pb_seek(b.frame_count) || pb_mismatches() == 0) {
        host_log("SESSION_CHECK playback: the changed session has %u mismatches at frame %u", pb_mismatches(),
                 pb_cur());
        trplay_close();
        trsess_free(&b);
        trsess_free(&a);
        return fail("playback", "a session that does not re-simulate did not open and show its mismatch where it is");
    }
    trplay_close();
    trsess_free(&b);
    trsess_free(&a);
    remove(CHECK_PATH);
    host_log("SESSION_CHECK PASS playback");
    return 1;
}

/* ---- Resync: a session that does not re-simulate is sealed with recorded states and then plays back clean ---- */

#define CHECK_JOURNAL "session_check.tmp.journal"

static int resync_fail(const char* why) {
    remove(CHECK_JOURNAL);
    return fail("resync", why);
}

/* the targets of a straight run: every 97 frames and the end */
static uint32_t resync_targets(const TRSESS* a, uint32_t* targets, uint32_t cap) {
    uint32_t i, n = 0;
    for (i = 0; i < a->frame_count && n + 1u < cap; i += 97u) {
        targets[n++] = i;
    }
    targets[n++] = a->frame_count;
    return n;
}

/* opens CHECK_PATH, plays it from frame 0 to its end and keeps the hash at every target; the session stays open.
   Returns the targets reached */
static uint32_t resync_run(const TRSESS* a, const uint32_t* targets, uint64_t* got, uint32_t n) {
    uint32_t ti = 0;
    if (!trplay_open(CHECK_PATH, NULL) || !pb_seek(0) || pb_cur() != 0) {
        return 0;
    }
    while (ti < n && targets[ti] == 0) {
        got[ti++] = trsess_hash();
    }
    while (pb_cur() < a->frame_count && pb_step(0, 0)) {
        while (ti < n && targets[ti] == pb_cur()) {
            got[ti++] = trsess_hash();
        }
    }
    return ti;
}

static int copy_file(const char* from, const char* to) {
    FILE* in = fopen(from, "rb");
    FILE* out = in != NULL ? fopen(to, "wb") : NULL;
    char buf[65536];
    size_t n;
    int ok = in != NULL && out != NULL;
    while (ok && (n = fread(buf, 1, sizeof buf, in)) > 0) {
        ok = fwrite(buf, 1, n, out) == n;
    }
    if (in != NULL) {
        fclose(in);
    }
    if (out != NULL) {
        ok = fclose(out) == 0 && ok;
    }
    return ok;
}

/* MVC2_RESYNC_KEEP=<name>: the changed session and its journal, before they are sealed, are copied to <name>.mvc2t and
   <name>.journal, so that the seal process (--session-seal) can be tried on a session that needs points */
static void keep_resync_pair(void) {
    const char* name = getenv("MVC2_RESYNC_KEEP");
    char to[300];
    if (name == NULL || name[0] == 0) {
        return;
    }
    snprintf(to, sizeof to, "%s.mvc2t", name);
    copy_file(CHECK_PATH, to);
    snprintf(to, sizeof to, "%s.journal", name);
    copy_file(CHECK_JOURNAL, to);
    host_log("SESSION_CHECK resync: kept the changed session and its journal as %s.*", name);
}

static int check_resync(void) {
    TRSESS a, b;
    uint32_t targets[512], n, i, x, first_check, k;
    uint64_t want[512], got[512];
    int sealed;

    if (!record_overwrite(&a, CHECK_JOURNAL)) {
        return resync_fail("recording failed");
    }
    if (!trsess_save(&a, CHECK_PATH)) {
        trsess_free(&a);
        return resync_fail("cannot write the session");
    }
    /* the session as recorded: its straight run is what every later one is compared with */
    n = resync_targets(&a, targets, 512);
    if (resync_run(&a, targets, want, n) != n || pb_mismatches() != 0) {
        host_log("SESSION_CHECK resync: the unchanged session: mismatches=%u", pb_mismatches());
        trplay_close();
        trsess_free(&a);
        return resync_fail("the unchanged session did not play through cleanly");
    }
    trplay_close();
    /* an unchanged session needs no point: the file stays as it is (version 3, no resync) */
    sealed = trsess_seal(CHECK_PATH, CHECK_JOURNAL);
    if (sealed != 0) {
        host_log("SESSION_CHECK resync: sealing the unchanged session returned %d", sealed);
        trsess_free(&a);
        return resync_fail("trsess_seal of an unchanged session did not return 0");
    }
    if (!trsess_load(&b, CHECK_PATH) || b.resync_count != 0) {
        trsess_free(&a);
        return resync_fail("sealing an unchanged session changed the file");
    }
    /* one input changed in the middle of the fight: the log no longer reproduces the recorded states */
    x = b.lead_in + (b.frame_count - b.lead_in) / 2u;
    b.p1[x] = JVS_LEFT | JVS_B3;
    b.p2[x] = JVS_RIGHT | JVS_B6;
    if (!trsess_save(&b, CHECK_PATH)) {
        trsess_free(&b);
        trsess_free(&a);
        return resync_fail("cannot write the changed session");
    }
    for (i = 0; i < b.check_count && b.checks[i].frame <= x; i++) {
    }
    if (i == b.check_count) {
        trsess_free(&b);
        trsess_free(&a);
        return resync_fail("no check after the changed frame");
    }
    first_check = b.checks[i].frame;
    trsess_free(&b);
    keep_resync_pair();
    sealed = trsess_seal(CHECK_PATH, CHECK_JOURNAL);
    if (sealed < 1) {
        host_log("SESSION_CHECK resync: sealing the changed session (input at frame %u) returned %d", x, sealed);
        trsess_free(&a);
        return resync_fail("trsess_seal of a changed session found no point");
    }
    if (!trsess_load(&b, CHECK_PATH) || b.resync_count != (uint32_t)sealed) {
        host_log("SESSION_CHECK resync: sealed %d points, the file holds %u", sealed, b.resync_count);
        trsess_free(&b);
        trsess_free(&a);
        return resync_fail("the sealed file does not hold the points sealing returned");
    }
    trsess_free(&b);
    /* plays back with no mismatch, and from the first check after the change on it is the unchanged session's state */
    if (resync_run(&a, targets, got, n) != n || pb_mismatches() != 0 || pb_resyncs() < 1) {
        host_log("SESSION_CHECK resync: sealed session: mismatches=%u resyncs=%u", pb_mismatches(), pb_resyncs());
        trplay_close();
        trsess_free(&a);
        return resync_fail("a sealed session did not play through with a resync and no mismatch");
    }
    for (k = 0; k < n && targets[k] < first_check; k++) {
    }
    for (i = k; i < n; i++) {
        if (got[i] != want[i]) {
            host_log("SESSION_CHECK resync: frame %u (changed input at %u, first check after it %u)", targets[i], x,
                     first_check);
            trplay_close();
            trsess_free(&a);
            return resync_fail("after a resync the state is not the unchanged session's");
        }
    }
    if (k < n && !landings_ok(targets + k, want + k, n - k)) {
        trplay_close();
        trsess_free(&a);
        return resync_fail("a seek after a resync did not land on the unchanged session's state");
    }
    /* back before the change and through it again: it resyncs again, still no mismatch */
    if (!pb_seek(x - 1u)) {
        trplay_close();
        trsess_free(&a);
        return resync_fail("seek to before the change failed");
    }
    while (pb_cur() < a.frame_count && pb_step(0, 0)) {
    }
    if (pb_mismatches() != 0) {
        host_log("SESSION_CHECK resync: mismatches=%u after playing through the change again", pb_mismatches());
        trplay_close();
        trsess_free(&a);
        return resync_fail("playing through the change again showed a mismatch");
    }
    trplay_close();
    trsess_free(&a);
    remove(CHECK_PATH);
    remove(CHECK_JOURNAL);
    host_log("SESSION_CHECK PASS resync");
    return 1;
}

/* a session recorded and opened for playback, for the cases that drive its keys */
static int open_played(const char* name, TRSESS* a) {
    if (!record_overwrite(a, NULL)) {
        return 0;
    }
    if (!trsess_save(a, CHECK_PATH) || !trplay_open(CHECK_PATH, NULL)) {
        trsess_free(a);
        remove(CHECK_PATH);
        return fail(name, "a recorded session did not open");
    }
    return 1;
}

static int played_fail(TRSESS* a, const char* name, const char* why) {
    trplay_close();
    trsess_free(a);
    remove(CHECK_PATH);
    return fail(name, why);
}

/* during a takeover the playback keys are not used (the arrows and the rest are the game's) and the position moves only
   by the frames played; F5 leaves it, and the playback keys work again */
static int check_takeover_keys(void) {
    static const int keys[] = {
        SDL_SCANCODE_LEFT,   SDL_SCANCODE_RIGHT,    SDL_SCANCODE_UP,       SDL_SCANCODE_DOWN,  SDL_SCANCODE_SPACE,
        SDL_SCANCODE_P,      SDL_SCANCODE_PERIOD,   SDL_SCANCODE_COMMA,    SDL_SCANCODE_RETURN, SDL_SCANCODE_PAGEUP,
        SDL_SCANCODE_PAGEDOWN, SDL_SCANCODE_INSERT, SDL_SCANCODE_MINUS,    SDL_SCANCODE_EQUALS, SDL_SCANCODE_0,
    };
    TRSESS a;
    uint32_t at, i;

    if (!open_played("takekeys", &a)) {
        return 0;
    }
    at = pb_start() + (a.frame_count - pb_start()) / 2u;       /* in the fight, which is all a seek key reaches */
    if (!pb_seek(at) || !pb_enter_takeover(0)) {
        return played_fail(&a, "takekeys", "cannot seek or take over");
    }
    for (i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        if (trplay_key(keys[i]) || pb_takeover() != 0 || pb_cur() != at) {
            host_log("SESSION_CHECK takekeys: scancode %d was used during a takeover", keys[i]);
            return played_fail(&a, "takekeys", "a playback key was used during a takeover");
        }
    }
    if (!pb_step(0u, 0u) || pb_cur() != at + 1u) {
        return played_fail(&a, "takekeys", "a takeover frame did not run");
    }
    if (!trplay_key(SDL_SCANCODE_F5) || pb_takeover() != -1 || pb_cur() != at) {
        return played_fail(&a, "takekeys", "F5 did not leave the takeover where it began");
    }
    if (!trplay_key(SDL_SCANCODE_COMMA) || pb_cur() != at - 1u) {
        return played_fail(&a, "takekeys", "the playback keys did not come back after the takeover");
    }
    trplay_close();
    trsess_free(&a);
    remove(CHECK_PATH);
    host_log("SESSION_CHECK PASS takekeys");
    return 1;
}

#define RATE_SPAN 260u

/* the playback speeds: a held Right plays forward, paused or not, at 1x, 1.5x (LP), 3x (HP) and 5x (LP+HP); slow motion
   runs one frame every few ticks; a held Left rewinds one frame a tick through two keyframe intervals, and at 3x; every
   landing has the state the straight run had; frame back steps one; a rewind stops at the fight; a takeover ignores it */
static int check_rate(void) {
    static uint64_t want[RATE_SPAN + 1u];
    static const struct {
        int dir;
        int want;
    } ladder[] = { { 1, 100 }, { -1, 50 }, { -1, 25 }, { -1, 10 }, { -1, 10 }, { 1, 25 } };
    static const struct {
        uint32_t pad;
        uint32_t frames;        /* in two ticks */
    } fwd[] = { { JVS_RIGHT, 2u }, { JVS_RIGHT | JVS_B1, 3u }, { JVS_RIGHT | JVS_B2, 6u },
                { JVS_RIGHT | JVS_B1 | JVS_B2, 10u } };
    TRSESS a;
    uint32_t s, i, t, ran;
    double worst = 0.0, sum = 0.0;

#define RATE_AT(f) ((f) >= s && (f) <= s + RATE_SPAN && trsess_hash() == want[(f) - s])
    if (!open_played("rate", &a)) {
        return 0;
    }
    s = pb_start() + 100u;
    if (s + RATE_SPAN > a.frame_count || pb_interval() * 2u > RATE_SPAN) {
        return played_fail(&a, "rate", "the session is too short for the check");
    }
    for (i = 0; i < sizeof ladder / sizeof ladder[0]; i++) {
        pb_rate_step(ladder[i].dir);
        if (pb_rate() != ladder[i].want) {
            return played_fail(&a, "rate", "slow motion does not go through 10%, 25%, 50% and 100%");
        }
    }
    /* the straight run */
    pb_set_rate(100);
    if (!pb_seek(s)) {
        return played_fail(&a, "rate", "seek failed");
    }
    want[0] = trsess_hash();
    for (i = 1; i <= RATE_SPAN; i++) {
        if (!pb_step(0u, 0u)) {
            return played_fail(&a, "rate", "the straight run stopped");
        }
        want[i] = trsess_hash();
    }
    /* Right held, from a pause */
    pb_seek(s);
    if (!pb_paused()) {
        pb_toggle_pause();
    }
    for (t = 0, i = 0; t < sizeof fwd / sizeof fwd[0]; t++) {
        pb_hold_pad(fwd[t].pad);
        pb_step(0u, 0u);
        pb_step(0u, 0u);
        i += fwd[t].frames;
        if (pb_cur() != s + i || !RATE_AT(pb_cur()) || !pb_sound_done() || pb_rewinding()) {
            host_log("SESSION_CHECK rate: pad %08X held two ticks landed at %u, not %u", fwd[t].pad, pb_cur(), s + i);
            return played_fail(&a, "rate", "Right held did not play the frames of its speed");
        }
    }
    pb_hold_pad(JVS_LEFT | JVS_RIGHT | JVS_B2);     /* both: neither */
    if (pb_step(0u, 0u) || pb_cur() != s + i || !pb_paused()) {
        return played_fail(&a, "rate", "Left and Right held together moved, or a release did not keep the pause");
    }
    pb_hold_pad(0u);
    /* slow motion at 25%: one frame every 4 ticks */
    pb_toggle_pause();
    pb_set_rate(25);
    for (ran = 0, t = 0; t < 16; t++) {
        ran += (uint32_t)pb_step(0u, 0u);
    }
    if (ran != 4 || pb_cur() != s + i + 4u || !RATE_AT(pb_cur()) || !pb_sound_done()) {
        return played_fail(&a, "rate", "slow motion at 25% did not run one frame every 4 ticks");
    }
    pb_set_rate(100);
    /* Left held at 1x from the far end, one frame a tick, through two keyframe intervals */
    pb_seek(s + RATE_SPAN);
    pb_hold_pad(JVS_LEFT);
    for (t = s + RATE_SPAN; t-- > s + 1u;) {
        if (!pb_step(0u, 0u) || pb_cur() != t || !RATE_AT(t) || !pb_rewinding() || !pb_sound_done()) {
            host_log("SESSION_CHECK rate: rewind to frame %u landed at %u", t, pb_cur());
            return played_fail(&a, "rate", "a rewind tick did not land one frame back on the recorded state");
        }
        sum += pb_last_seek_ms();
        if (pb_last_seek_ms() > worst) {
            worst = pb_last_seek_ms();
        }
    }
    /* with HP, 3 frames a tick; released, frame back */
    pb_seek(s + 200u);
    pb_hold_pad(JVS_LEFT | JVS_B2);
    if (!pb_step(0u, 0u) || pb_cur() != s + 197u || !RATE_AT(pb_cur())) {
        return played_fail(&a, "rate", "a rewind with HP did not go 3 frames back");
    }
    pb_hold_pad(0u);
    if (!pb_step_back() || pb_cur() != s + 196u || !RATE_AT(pb_cur()) || !pb_paused()) {
        return played_fail(&a, "rate", "frame back did not go one frame back, paused");
    }
    /* a rewind stops at the fight's start */
    pb_seek(pb_start() + 3u);
    pb_hold_pad(JVS_LEFT);
    for (t = 0; t < 6; t++) {
        pb_step(0u, 0u);
    }
    if (pb_cur() != pb_start() || pb_step(0u, 0u) || pb_step_back()) {
        return played_fail(&a, "rate", "a rewind did not stop at the fight's start");
    }
    /* a takeover plays the pad, not the hold */
    pb_hold_pad(0u);
    pb_seek(s);
    if (!pb_enter_takeover(0)) {
        return played_fail(&a, "rate", "cannot take over");
    }
    pb_hold_pad(JVS_LEFT);
    if (pb_rewinding() || !pb_step(JVS_LEFT, 0u) || pb_cur() != s + 1u) {
        return played_fail(&a, "rate", "a held Left rewound during a takeover");
    }
    pb_exit_takeover();
    pb_hold_pad(0u);
    if (pb_mismatches() != 0) {
        return played_fail(&a, "rate", "the playback desynced");
    }
    host_log("SESSION_CHECK rate: rewind ticks %.2f ms on average, %.1f ms at most (%u frames between keyframes, a "
             "dense snapshot every %u)", sum / (RATE_SPAN - 1u), worst, pb_interval(),
             (pb_interval() + PB_DENSE_MAX) / (PB_DENSE_MAX + 1u));
    trplay_close();
    trsess_free(&a);
    remove(CHECK_PATH);
    host_log("SESSION_CHECK PASS rate");
    return 1;
#undef RATE_AT
}

#define DERIVED_A "session_check_a.tmp.mvc2t"
#define DERIVED_B "session_check_b.tmp.mvc2t"
#define DERIVED_C "session_check_c.tmp.mvc2t"

/* a source session where, at one frame, slot 2 is saved and then slot 1 is loaded; the point between the two is where
   a derived session starts (frame, events applied) */
static int record_source(TRSESS* out, uint32_t* at_frame, uint32_t* at_events) {
    const MVC2_TRAINING_API* api;
    TRSESS* got;
    uint32_t i;
    int f;

    if (!replay_boot_canonical_match(patch_dll_active_id(), 1u, 946684800LL, MVC2R_START_FIGHT)) {
        return fail("derived", "canonical boot failed");
    }
    api = training_api();
    training_clear_slots();
    rd_discard = 1;
    trsess_rec_begin(patch_dll_active_id(), 1u, 946684800LL, MVC2R_START_FIGHT);
    for (f = 0; f < 3000 && api->state() != MVC2_TRAINING_FIGHT; f++) {
        live_frame((f % 30) < 2 ? JVS_B1 : 0u, 0u);
    }
    if (api->state() != MVC2_TRAINING_FIGHT) {
        trsess_rec_finish(NULL);
        return fail("derived", "never reached the fight");
    }
    run_frames(100, 0);
    training_slot_save(0);
    run_frames(90, 7);
    training_slot_save(1);
    training_slot_load(0);
    run_frames(150, 3);
    got = trsess_rec_take();
    if (got == NULL) {
        return fail("derived", "no source session");
    }
    *out = *got;
    free(got);
    for (i = 0; i + 1u < out->event_count; i++) {
        if (out->events[i].kind == TRSESS_EV_SAVE && out->events[i].a == 1 &&
            out->events[i + 1u].kind == TRSESS_EV_LOAD && out->events[i + 1u].frame == out->events[i].frame) {
            *at_frame = out->events[i].frame;
            *at_events = i + 1u;
            return 1;
        }
    }
    trsess_free(out);
    return fail("derived", "the source has no save followed by a load at the same frame");
}

/* a session derived from the one in path at (frame, events): that one booted and run there, then frames with a save and
   a load of its own */
static int record_derived(const char* path, uint32_t frame, uint32_t events, int seed, TRSESS* out) {
    TRSESS src;
    TRSESS* got;

    if (!trsess_load(&src, path)) {
        return fail("derived", "cannot read the source");
    }
    if (!trsess_boot(&src) || !trsess_run_to(&src, frame, events)) {
        trsess_free(&src);
        return fail("derived", "cannot run the source to the point");
    }
    rd_discard = 1;
    trsess_rec_begin(src.build_id, src.seed, src.timestamp_utc, src.start_mode);
    trsess_rec_set_source(path, frame, events, trsess_hash());
    trsess_free(&src);
    run_frames(80, seed);
    training_slot_save(2);
    run_frames(70, seed + 1);
    training_slot_load(2);
    run_frames(90, seed + 2);
    got = trsess_rec_take();
    if (got == NULL) {
        return fail("derived", "no derived session");
    }
    *out = *got;
    free(got);
    return 1;
}

static uint64_t hash_at(const TRSESS* s, uint32_t frame, uint32_t events) {
    if (!trsess_boot(s) || !trsess_run_to(s, frame, events)) {
        return 0;
    }
    return trsess_hash();
}

static int resim_rc(const char* path, const TRSESS* edited) {
    TRSESS s, got;
    int bad;

    if (edited == NULL) {
        if (!trsess_load(&s, path)) {
            return -2;
        }
        bad = trsess_resim(&s, &got);
        trsess_free(&s);
    } else {
        bad = trsess_resim(edited, &got);
    }
    trsess_free(&got);
    return bad;
}

static int derived_fail(TRSESS* a, TRSESS* b, TRSESS* c, const char* why) {
    trsess_free(a);
    trsess_free(b);
    trsess_free(c);
    remove(DERIVED_A);
    remove(DERIVED_B);
    remove(DERIVED_C);
    return fail("derived", why);
}

/* a derived session re-simulates and plays back through its source, a chain of two does too, and a source that is
   missing, changed or does not reach the recorded state is refused */
static int check_derived(void) {
    TRSESS a, b, c, edit;
    uint32_t fa = 0, ea = 0, i, jb = 0;
    uint64_t h_between, h_after;
    int found = 0;

    trsess_init(&b);
    trsess_init(&c);
    if (!record_source(&a, &fa, &ea)) {
        return 0;
    }
    if (!trsess_save(&a, DERIVED_A)) {
        return derived_fail(&a, &b, &c, "cannot write the source");
    }
    h_between = hash_at(&a, fa, ea);
    h_after = hash_at(&a, fa, ea + 1u);
    if (h_between == 0 || h_after == 0 || h_between == h_after) {
        return derived_fail(&a, &b, &c, "the save and the load at one frame leave one state: the point proves nothing");
    }
    if (!record_derived(DERIVED_A, fa, ea, 5, &b) || !trsess_save(&b, DERIVED_B)) {
        return derived_fail(&a, &b, &c, "cannot record the derived session");
    }
    if (b.src_hash != h_between) {
        return derived_fail(&a, &b, &c, "the derived session does not start between the save and the load");
    }
    if (resim_rc(DERIVED_B, NULL) != 0) {
        return derived_fail(&a, &b, &c, "the derived session does not re-simulate");
    }
    /* a chain of two: derived from the derived one, right after its own save */
    for (i = 0; i < b.event_count; i++) {
        if (b.events[i].kind == TRSESS_EV_SAVE) {
            jb = i;
            found = 1;
            break;
        }
    }
    if (!found || !record_derived(DERIVED_B, b.events[jb].frame, jb + 1u, 13, &c) || !trsess_save(&c, DERIVED_C)) {
        return derived_fail(&a, &b, &c, "cannot record the second derived session");
    }
    if (resim_rc(DERIVED_C, NULL) != 0) {
        return derived_fail(&a, &b, &c, "a chain of two derived sessions does not re-simulate");
    }
    if (!trplay_open(DERIVED_C, NULL) || pb_frame_count() != c.frame_count) {
        trplay_close();
        return derived_fail(&a, &b, &c, "a chain of two derived sessions does not open for playback");
    }
    if (!pb_seek(0) || trsess_hash() != c.src_hash) {
        trplay_close();
        return derived_fail(&a, &b, &c, "playback of the derived session does not start where it was recorded");
    }
    trplay_close();
    host_log("SESSION_CHECK derived: source frame %u events %u, chain %u + %u + %u frames", fa, ea, a.frame_count,
             b.frame_count, c.frame_count);
    /* refusals */
    if (!trsess_load(&edit, DERIVED_B)) {
        return derived_fail(&a, &b, &c, "cannot read the derived session back");
    }
    edit.src_hash ^= 1u;
    if (resim_rc(NULL, &edit) >= 0) {
        trsess_free(&edit);
        return derived_fail(&a, &b, &c, "a source state that does not match was not refused");
    }
    edit.src_hash ^= 1u;
    edit.src_event = ea + 1u;   /* past the load: another state */
    if (resim_rc(NULL, &edit) >= 0) {
        trsess_free(&edit);
        return derived_fail(&a, &b, &c, "a point one event late was not refused");
    }
    edit.src_event = ea;
    snprintf(edit.src_path, sizeof edit.src_path, "%s", "session_check_missing.tmp.mvc2t");
    if (resim_rc(NULL, &edit) >= 0) {
        trsess_free(&edit);
        return derived_fail(&a, &b, &c, "a missing source was not refused");
    }
    snprintf(edit.src_path, sizeof edit.src_path, "%s", DERIVED_C);     /* a file that continues itself */
    edit.src_frame = 0;
    edit.src_event = 0;
    if (!trsess_save(&edit, DERIVED_C) || resim_rc(DERIVED_C, NULL) >= 0) {
        trsess_free(&edit);
        return derived_fail(&a, &b, &c, "a session that continues itself was not refused");
    }
    trsess_free(&edit);
    trsess_free(&a);
    trsess_free(&b);
    trsess_free(&c);
    remove(DERIVED_A);
    remove(DERIVED_B);
    remove(DERIVED_C);
    host_log("SESSION_CHECK PASS derived");
    return 1;
}

/* a live session's folder, kept to check and remove its file afterwards */
static int live_dirs_n;
static char live_dirs[8][256];

static void note_live_dir(void) {
    if (live_dirs_n < 8 && trsess_live_dir()[0] != 0) {
        snprintf(live_dirs[live_dirs_n++], sizeof live_dirs[0], "%s", trsess_live_dir());
    }
}

static void remove_live_dirs(void) {
    int i;
    for (i = 0; i < live_dirs_n; i++) {
        rm_tree(live_dirs[i]);
    }
    live_dirs_n = 0;
}

static int path_exists(const char* path) {
    FILE* f = fopen(path, "rb");
    if (f != NULL) {
        fclose(f);
    }
    return f != NULL;
}

/* after a session ended: its journal is <dir>/session.journal if it was kept and gone if it was not, and the
   temporary one a derived session writes first never stays */
static int journal_ok(const char* dir, int kept) {
    char path[300];
    snprintf(path, sizeof path, "%s/session.journal", dir);
    if (path_exists(path) != kept) {
        host_log("SESSION_CHECK journal: %s %s", path, kept ? "is missing" : "was left behind");
        return 0;
    }
    if (path_exists("replays/training/derived.tmp.journal")) {
        host_log("SESSION_CHECK journal: replays/training/derived.tmp.journal was left behind");
        return 0;
    }
    return 1;
}

static int live_fail(const char* why) {
    trsess_live_end();
    remove_live_dirs();
    training_clear_slots();
    return fail("derivedlive", why);
}

static int live_to_fight(void) {
    const MVC2_TRAINING_API* api = training_api();
    int f;
    for (f = 0; f < 3000 && api != NULL && api->state() != MVC2_TRAINING_FIGHT; f++) {
        live_frame((f % 30) < 2 ? JVS_B1 : 0u, 0u);
    }
    return api != NULL && api->state() == MVC2_TRAINING_FIGHT;
}

static int file_resims(const char* dir, TRSESS* keep) {
    char path[300];
    TRSESS s, got;
    int bad;
    snprintf(path, sizeof path, "%s/session.mvc2t", dir);
    if (!trsess_load(&s, path)) {
        host_log("SESSION_CHECK derivedlive: cannot read %s", path);
        return 0;
    }
    bad = trsess_resim(&s, &got);
    trsess_free(&got);
    if (bad != 0) {
        host_log("SESSION_CHECK derivedlive: %s does not re-simulate (%d)", path, bad);
        trsess_free(&s);
        return 0;
    }
    if (keep != NULL) {
        *keep = s;
    } else {
        trsess_free(&s);
    }
    return 1;
}

/* through the live paths: session 1 saves slot 1 and ends; session 2 saves slot 2, then loads slot 1, which writes
   session 2 and begins session 3 derived from session 1; loading slot 1 again is an ordinary load in session 3;
   loading slot 2 (session 2's) begins session 4 derived from session 2. Every file re-simulates through its source */
static int check_derived_live(void) {
    TRSESS s3, s4;
    char p1[300], p2[300];
    uint32_t serial;
    int rc, i;

    live_dirs_n = 0;
    training_clear_slots();
    rd_discard = 1;
    if (!trsess_live_begin() || !live_to_fight()) {
        return live_fail("session 1 did not reach the fight");
    }
    note_live_dir();
    run_frames(100, 0);
    if (training_slot_save(0) != 1) {
        return live_fail("session 1 could not save");
    }
    run_frames(90, 7);
    trsess_live_end();
    snprintf(p1, sizeof p1, "%s/session.mvc2t", live_dirs[0]);
    if (!trsess_live_begin() || !live_to_fight()) {
        return live_fail("session 2 did not reach the fight");
    }
    note_live_dir();
    if (strcmp(live_dirs[0], live_dirs[1]) == 0) {
        return live_fail("session 2 took session 1's folder");
    }
    run_frames(60, 3);
    if (training_slot_save(1) != 1) {
        return live_fail("session 2 could not save");
    }
    run_frames(30, 5);
    if (training_slot_load(1) != TR_LOAD_OK) {
        return live_fail("session 2's own slot did not load as an ordinary load");
    }
    run_frames(40, 9);
    rc = training_slot_load(0);
    if (rc != TR_LOAD_DERIVED || !trsess_rec_active()) {
        host_log("SESSION_CHECK derivedlive: load returned %d", rc);
        return live_fail("session 1's slot did not begin a derived session");
    }
    note_live_dir();
    snprintf(p2, sizeof p2, "%s/session.mvc2t", live_dirs[1]);
    serial = trsess_rec_serial();
    run_frames(80, 11);
    if (training_slot_load(0) != TR_LOAD_OK || trsess_rec_serial() != serial) {
        return live_fail("loading the slot again began another session");
    }
    run_frames(50, 13);
    if (training_slot_load(1) != TR_LOAD_DERIVED) {
        return live_fail("session 2's slot did not begin a derived session after session 2 was written");
    }
    note_live_dir();
    run_frames(70, 17);
    trsess_live_end();
    if (live_dirs_n != 4) {
        return live_fail("four sessions were not written");
    }
    for (i = 0; i < 4; i++) {
        if (!journal_ok(live_dirs[i], 1)) {
            return live_fail("a kept session has no journal in its folder, or a temporary journal was left behind");
        }
    }
    for (i = 0; i < 2; i++) {
        if (!file_resims(live_dirs[i], NULL)) {
            return live_fail("a session does not re-simulate");
        }
    }
    if (!file_resims(live_dirs[2], &s3)) {
        return live_fail("the first derived session does not re-simulate");
    }
    if (!file_resims(live_dirs[3], &s4)) {
        trsess_free(&s3);
        return live_fail("the second derived session does not re-simulate");
    }
    rc = strcmp(s3.src_path, p1) == 0 && strcmp(s4.src_path, p2) == 0 && s3.event_count > 0 &&
         s3.events[0].frame == 0 && s3.events[0].kind == TRSESS_EV_SAVE && s3.events[0].a == 0;
    host_log("SESSION_CHECK derivedlive: %s continues %s at %u, %s continues %s at %u", live_dirs[2], s3.src_path,
             s3.src_frame, live_dirs[3], s4.src_path, s4.src_frame);
    trsess_free(&s3);
    trsess_free(&s4);
    if (!rc) {
        return live_fail("the derived sessions do not name their sources, or do not begin with the slot's save");
    }
    /* a slot saved while nothing was recorded cannot be loaded into a recording */
    training_clear_slots();
    if (training_slot_save(2) != 1) {
        return live_fail("could not save outside a recording");
    }
    trsess_rec_begin(patch_dll_active_id(), 1u, 946684800LL, MVC2R_START_FIGHT);
    rc = training_slot_load(2);
    trsess_rec_finish(NULL);
    if (rc != TR_LOAD_UNRECORDED) {
        return live_fail("a slot saved outside a recording loaded into one");
    }
    remove_live_dirs();
    training_clear_slots();
    host_log("SESSION_CHECK PASS derivedlive");
    return 1;
}

/* in session playback, Insert copies the frame shown into the selected slot (not during a takeover) and Home leaves
   for live training at that slot, recording a session derived from the played one at that frame */
static int check_play_copy(void) {
    TRSESS a, d;
    uint32_t fa = 0, ea = 0, at;
    int ok;

    live_dirs_n = 0;
    if (!record_source(&a, &fa, &ea)) {
        return 0;
    }
    ok = trsess_save(&a, DERIVED_A);
    trsess_free(&a);
    training_clear_slots();
    if (!ok || !trplay_open(DERIVED_A, NULL)) {
        remove(DERIVED_A);
        return fail("playcopy", "the source does not open for playback");
    }
    at = fa + 37u;
    if (!pb_seek(at) || !pb_enter_takeover(0)) {
        trplay_close();
        remove(DERIVED_A);
        return fail("playcopy", "cannot seek or take over");
    }
    trplay_key(SDL_SCANCODE_INSERT);
    if (training_slot_used(0)) {
        trplay_close();
        remove(DERIVED_A);
        return fail("playcopy", "a frame was copied during a takeover");
    }
    pb_seek(at);        /* leaves the takeover, back on the log */
    trplay_key(SDL_SCANCODE_INSERT);
    if (!training_slot_used(0)) {
        trplay_close();
        remove(DERIVED_A);
        return fail("playcopy", "Insert did not copy the frame");
    }
    trplay_key(SDL_SCANCODE_HOME);
    if (trplay_active() || !trsess_rec_active()) {
        trplay_close();
        remove(DERIVED_A);
        return live_fail("Home did not leave playback for a recorded live session");
    }
    note_live_dir();
    run_frames(120, 19);
    trsess_live_end();
    if (live_dirs_n != 1 || !file_resims(live_dirs[0], &d)) {
        remove(DERIVED_A);
        return live_fail("the session trained from the copied frame does not re-simulate");
    }
    if (!journal_ok(live_dirs[0], 1)) {
        trsess_free(&d);
        remove(DERIVED_A);
        return live_fail("the session trained from the copied frame has no journal in its folder");
    }
    ok = strcmp(d.src_path, DERIVED_A) == 0 && d.src_frame == at;
    host_log("SESSION_CHECK playcopy: %s continues %s at frame %u (%u events)", live_dirs[0], d.src_path, d.src_frame,
             d.src_event);
    trsess_free(&d);
    remove(DERIVED_A);
    if (!ok) {
        return live_fail("the derived session does not start at the copied frame of the played file");
    }
    remove_live_dirs();
    training_clear_slots();
    host_log("SESSION_CHECK PASS playcopy");
    return 1;
}

/* a takeover in session playback is kept with Home: F7 starts it again from where it began, and the live session
   that follows is derived from that point, the takeover's frames first */
static int check_keep_takeover(void) {
    TRSESS a, d;
    uint32_t fa = 0, ea = 0, at;
    int ok, i;

    live_dirs_n = 0;
    if (!record_source(&a, &fa, &ea)) {
        return 0;
    }
    ok = trsess_save(&a, DERIVED_A);
    trsess_free(&a);
    training_clear_slots();
    if (!ok || !trplay_open(DERIVED_A, NULL)) {
        remove(DERIVED_A);
        return fail("keeptake", "the source does not open for playback");
    }
    at = fa + 20u;
    pb_seek(at);
    trplay_key(SDL_SCANCODE_F5);
    if (pb_takeover() != 0 || !trsess_rec_active()) {
        trplay_close();
        remove(DERIVED_A);
        return fail("keeptake", "a takeover did not record");
    }
    for (i = 0; i < 50; i++) {
        pb_step((i % 20) < 8 ? JVS_RIGHT : JVS_B2, 0u);
    }
    trplay_key(SDL_SCANCODE_F7);    /* back where it began; the recording starts again */
    for (i = 0; i < 70; i++) {
        pb_step((i % 25) < 10 ? JVS_LEFT : ((i % 25) < 13 ? JVS_B1 : 0u), 0u);
    }
    trplay_key(SDL_SCANCODE_HOME);
    if (trplay_active() || !trsess_rec_active() || trsess_live_dir()[0] == 0) {
        trplay_close();
        remove(DERIVED_A);
        return live_fail("Home during a takeover did not keep it as a live session");
    }
    note_live_dir();
    run_frames(60, 23);
    trsess_live_end();
    if (live_dirs_n != 1 || !file_resims(live_dirs[0], &d)) {
        remove(DERIVED_A);
        return live_fail("the kept takeover does not re-simulate");
    }
    if (!journal_ok(live_dirs[0], 1)) {
        trsess_free(&d);
        remove(DERIVED_A);
        return live_fail("the kept takeover has no journal in its folder, or a temporary journal was left behind");
    }
    ok = strcmp(d.src_path, DERIVED_A) == 0 && d.src_frame == at && d.frame_count == 130u;
    host_log("SESSION_CHECK keeptake: %s continues %s at frame %u, %u frames", live_dirs[0], d.src_path, d.src_frame,
             d.frame_count);
    trsess_free(&d);
    remove(DERIVED_A);
    if (!ok) {
        return live_fail("the kept takeover does not start where the takeover began, or kept the frames before F7");
    }
    /* leaving a takeover drops its recording */
    if (!record_source(&a, &fa, &ea) || !trsess_save(&a, DERIVED_A)) {
        trsess_free(&a);
        return live_fail("cannot record the source again");
    }
    trsess_free(&a);
    if (!trplay_open(DERIVED_A, NULL)) {
        remove(DERIVED_A);
        return live_fail("the source does not open again");
    }
    pb_seek(fa);
    trplay_key(SDL_SCANCODE_F6);
    pb_step(0u, JVS_B3);
    trplay_key(SDL_SCANCODE_F6);    /* leaves it */
    ok = !trsess_rec_active();
    trplay_close();
    remove(DERIVED_A);
    if (!ok || path_exists("replays/training/derived.tmp.journal")) {
        return live_fail("a takeover that was left still records, or left a journal");
    }
    remove_live_dirs();
    training_clear_slots();
    host_log("SESSION_CHECK PASS keeptake");
    return 1;
}

/* a live session's lead-in ends at the fight's first frame; playback opens there, and the player's seeks and jumps
   stop there; a session that never reaches the fight is not kept */
static int check_lead_in(void) {
    const MVC2_TRAINING_API* api;
    TRSESS s;
    char path[300], dir[256];
    uint32_t first_fight = 0, f;
    int ok;

    live_dirs_n = 0;
    training_clear_slots();
    rd_discard = 1;
    if (!trsess_live_begin()) {
        return live_fail("live begin failed");
    }
    note_live_dir();
    api = training_api();
    for (f = 0; f < 3000 && api->state() != MVC2_TRAINING_FIGHT; f++) {
        live_frame((f % 30) < 2 ? JVS_B1 : 0u, 0u);
    }
    first_fight = f;
    if (api->state() != MVC2_TRAINING_FIGHT || !trsess_rec_fight_seen()) {
        return live_fail("the fight was not reached, or the recorder did not see it");
    }
    run_frames(300, 4);
    trsess_live_end();
    snprintf(path, sizeof path, "%s/session.mvc2t", live_dirs[0]);
    if (!trsess_load(&s, path)) {
        return live_fail("the session was not written");
    }
    if (!journal_ok(live_dirs[0], 1)) {
        trsess_free(&s);
        return live_fail("a kept live session has no journal in its folder");
    }
    ok = s.lead_in == first_fight && s.frame_count == first_fight + 300u;
    host_log("SESSION_CHECK leadin: the fight starts at frame %u of %u (state FIGHT after %u)", s.lead_in, s.frame_count,
             first_fight);
    trsess_free(&s);
    if (!ok) {
        return live_fail("the lead-in does not end at the fight's first frame");
    }
    if (!trplay_open(path, NULL)) {
        return live_fail("the session does not open");
    }
    ok = pb_start() == first_fight && pb_cur() == first_fight && api->state() == MVC2_TRAINING_FIGHT;
    trplay_key(SDL_SCANCODE_LEFT);
    ok = ok && pb_cur() == first_fight;
    trplay_key(SDL_SCANCODE_RIGHT);
    trplay_key(SDL_SCANCODE_PAGEUP);
    ok = ok && pb_cur() >= first_fight;
    trplay_close();
    if (!ok) {
        return live_fail("playback does not open at the fight, or a seek went before it");
    }
    remove_live_dirs();
    /* never reaching the fight: nothing is kept */
    if (!trsess_live_begin()) {
        return live_fail("second live begin failed");
    }
    snprintf(dir, sizeof dir, "%s", trsess_live_dir());
    for (f = 0; f < 200; f++) {
        live_frame(0u, 0u);
    }
    trsess_live_end();
    snprintf(path, sizeof path, "%s/session.mvc2t", dir);
    if (path_exists(path) || !journal_ok(dir, 0)) {
        rm_tree(dir);
        return live_fail("a session that never reached the fight was kept, or left its journal");
    }
    rm_tree(dir);
    training_clear_slots();
    host_log("SESSION_CHECK PASS leadin");
    return 1;
}

/* trsess_clean_stale_journals: what a crashed session left behind goes, what a seal may still need stays */
#define STALE_ROOT "replays/training"
#define STALE_DERIVED STALE_ROOT "/derived.tmp.journal"

static const char* const stale_dirs[] = { STALE_ROOT "/stale_check_a", STALE_ROOT "/stale_check_b",
                                          STALE_ROOT "/stale_check_c", STALE_ROOT "/stale_check_d",
                                          STALE_ROOT "/stale_check_e" };

static int stale_put(const char* dir, const char* name, const char* bytes) {
    char path[300];
    FILE* f;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    f = fopen(path, "wb");
    if (f == NULL) {
        return 0;
    }
    fputs(bytes, f);
    fclose(f);
    return 1;
}

static int stale_has(const char* dir, const char* name) {
    char path[300];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    return path_exists(path);
}

static int stale_end(const char* why) {
    size_t i;
    for (i = 0; i < sizeof stale_dirs / sizeof stale_dirs[0]; i++) {
        rm_tree(stale_dirs[i]);
    }
    remove(STALE_DERIVED);
    return why == NULL ? 1 : fail("stale", why);
}

static int check_stale(void) {
#ifdef _WIN32
    char heldpath[300];
    FILE* held;
    size_t i;
    _mkdir("replays");
    _mkdir(STALE_ROOT);
    for (i = 0; i < sizeof stale_dirs / sizeof stale_dirs[0]; i++) {
        rm_tree(stale_dirs[i]);
        if (_mkdir(stale_dirs[i]) != 0) {
            return stale_end("could not plant a folder");
        }
    }
    if (!stale_put(stale_dirs[0], "session.journal", "j") ||
        !stale_put(stale_dirs[1], "session.journal", "j") || !stale_put(stale_dirs[1], "session.mvc2t", "s") ||
        !stale_put(stale_dirs[4], "session.journal", "j") || !stale_put(stale_dirs[4], "notes.md", "n") ||
        !stale_put(STALE_ROOT, "derived.tmp.journal", "d")) {
        return stale_end("could not plant the files");
    }
    snprintf(heldpath, sizeof heldpath, "%s/session.journal", stale_dirs[3]);
    held = fopen(heldpath, "wb");       /* another instance recording: its journal is open */
    if (held == NULL) {
        return stale_end("could not open the held journal");
    }
    fputs("j", held);
    fflush(held);
    trsess_clean_stale_journals();
    if (!path_exists(heldpath)) {
        fclose(held);
        return stale_end("(d) an open journal was deleted");
    }
    fclose(held);
    if (stale_has(stale_dirs[0], "session.journal") ||
        GetFileAttributesA(stale_dirs[0]) != INVALID_FILE_ATTRIBUTES) {
        return stale_end("(a) a lone journal or its folder was kept");
    }
    if (!stale_has(stale_dirs[1], "session.journal") || !stale_has(stale_dirs[1], "session.mvc2t")) {
        return stale_end("(b) a journal beside its session was deleted");
    }
    if (path_exists(STALE_DERIVED)) {
        return stale_end("(c) derived.tmp.journal was kept");
    }
    if (stale_has(stale_dirs[4], "session.journal") || !stale_has(stale_dirs[4], "notes.md")) {
        return stale_end("(e) the journal stayed or notes.md went");
    }
    stale_end(NULL);
    host_log("SESSION_CHECK PASS stale");
    return 1;
#else
    host_log("SESSION_CHECK PASS stale (skipped: Windows only)");
    return 1;
#endif
}

/* the settings a canonical boot would lose (options, button config, the training menu's) are carried into the next
   session's boot, as at a team change, kept in its file, and needed to re-simulate it */
static int check_carry(void) {
    const MVC2_TRAINING_API* api;
    uint8_t got[TRSESS_CARRY_MAX], want[TRSESS_CARRY_MAX];
    int n, n2, tr, f, bad;
    char path[300];
    TRSESS s, out;

    live_dirs_n = 0;
    training_clear_slots();
    rd_discard = 1;
    if (!trsess_live_begin() || !live_to_fight()) {
        return live_fail("session 1 did not reach the fight");
    }
    note_live_dir();
    api = training_api();
    if (api->get_settings == NULL || (n = api->get_settings(want, (int)sizeof want)) <= 0 || want[1] != 1) {
        return live_fail("the bridge gives no training settings in training");
    }
    tr = n - 11;                        /* the training menu's bytes, at the end */
    want[tr + 2] = 2;                   /* the dummy always guards */
    want[tr + 8] = 2;                   /* game speed */
    want[tr + 9] = 1;                   /* the gauges fill themselves */
    {
        uint8_t t0 = want[n - 11 - 24], t1 = want[n - 11 - 24 + 1];      /* P1's first two buttons swapped */
        want[n - 11 - 24] = want[n - 11 - 22];
        want[n - 11 - 24 + 1] = want[n - 11 - 22 + 1];
        want[n - 11 - 22] = t0;
        want[n - 11 - 22 + 1] = t1;
    }
    api->set_settings(want, n);
    n2 = api->get_settings(got, (int)sizeof got);
    if (n2 != n || memcmp(got, want, (size_t)n) != 0) {
        return live_fail("the bridge does not give back the settings it was set");
    }
    run_frames(60, 2);
    trsess_live_end();
    /* the next session, as after a team change: the canonical boot, the settings put back */
    if (!trsess_live_begin()) {
        return live_fail("session 2 did not begin");
    }
    note_live_dir();
    api = training_api();
    n2 = api->get_settings(got, (int)sizeof got);
    if (n2 != n || memcmp(got, want, (size_t)n) != 0) {
        return live_fail("the settings were not carried through the canonical boot");
    }
    for (f = 0; f < 3000 && api->state() != MVC2_TRAINING_FIGHT; f++) {
        live_frame((f % 30) < 2 ? JVS_B1 : 0u, 0u);
    }
    run_frames(200, 6);
    trsess_live_end();
    snprintf(path, sizeof path, "%s/session.mvc2t", live_dirs[1]);
    if (!file_resims(live_dirs[1], &s)) {
        return live_fail("the session with carried settings does not re-simulate");
    }
    if (s.carry_len != (uint16_t)n || memcmp(s.carry, want, (size_t)n) != 0) {
        trsess_free(&s);
        return live_fail("the file does not keep the carried settings");
    }
    s.carry_len = 0;                    /* without them, it must not re-simulate */
    bad = trsess_resim(&s, &out);
    trsess_free(&out);
    trsess_free(&s);
    if (bad == 0) {
        return live_fail("the session re-simulates without its carried settings: the check proves nothing");
    }
    remove_live_dirs();
    training_clear_slots();
    host_log("SESSION_CHECK PASS carry (%d bytes)", n);
    return 1;
}

/* a slot kept through what leaving and coming back to training does (a normal boot to the menu, then the canonical
   boot into training) loads the same state, and the same inputs from it give the same state as before */
static int check_kept_slot(void) {
    const MVC2_TRAINING_API* api;
    uint64_t h0, h1;
    int f;

    if (!replay_boot_canonical_match(patch_dll_active_id(), 1u, 946684800LL, MVC2R_START_FIGHT)) {
        return fail("keptslot", "canonical boot failed");
    }
    api = training_api();
    training_clear_slots();
    rd_discard = 1;
    for (f = 0; f < 3000 && api->state() != MVC2_TRAINING_FIGHT; f++) {
        live_frame((f % 30) < 2 ? JVS_B1 : 0u, 0u);
    }
    if (api->state() != MVC2_TRAINING_FIGHT) {
        return fail("keptslot", "never reached the fight");
    }
    run_frames(100, 0);
    if (training_slot_save(0) != 1) {
        return fail("keptslot", "save failed");
    }
    h0 = trsess_hash();
    run_frames(120, 3);
    h1 = trsess_hash();
    if (training_slot_load(0) != TR_LOAD_OK || trsess_hash() != h0) {
        return fail("keptslot", "the slot does not load in its own boot");
    }
    run_frames(120, 3);
    if (trsess_hash() != h1) {
        return fail("keptslot", "the same inputs from the slot gave another state in its own boot");
    }
    if (!replay_boot_normal_menu()) {
        return fail("keptslot", "the normal boot to the menu failed");
    }
    if (!replay_boot_canonical_match(patch_dll_active_id(), 1u, 946684800LL, MVC2R_START_FIGHT)) {
        return fail("keptslot", "the second canonical boot failed");
    }
    f = training_slot_load(0);
    if (f != TR_LOAD_OK) {
        host_log("SESSION_CHECK keptslot: load returned %d", f);
        return fail("keptslot", "the kept slot does not load after the boots");
    }
    if (trsess_hash() != h0) {
        host_log("SESSION_CHECK keptslot: %016llX != %016llX", (unsigned long long)trsess_hash(),
                 (unsigned long long)h0);
        return fail("keptslot", "the kept slot loads another state after the boots");
    }
    run_frames(120, 3);
    if (trsess_hash() != h1) {
        host_log("SESSION_CHECK keptslot: %016llX != %016llX after 120 frames", (unsigned long long)trsess_hash(),
                 (unsigned long long)h1);
        return fail("keptslot", "the same inputs from the kept slot gave another state after the boots");
    }
    training_clear_slots();
    host_log("SESSION_CHECK PASS keptslot");
    return 1;
}

int trsess_run_check_cli(void) {
    const HOST_PROGRAM* prog = board_program();
    if (!check_roundtrip() || !check_reject()) {
        return 1;
    }
    if (prog == NULL || prog->training == NULL || prog->match == NULL) {
        host_log("SESSION_CHECK FAIL: no training bridge (run with the Dreamcast version)");
        return 1;
    }
    {
        static const struct {
            const char* name;
            int (*run)(void);
        } cases[] = {
            { "archive", check_archive },   { "resim", check_resim },       { "chapters", check_idle_chapters },
            { "notes", check_notes },       { "playback", check_playback }, { "resync", check_resync },
            { "takekeys", check_takeover_keys },
            { "rate", check_rate },
            { "keptslot", check_kept_slot },
            { "derived", check_derived },   { "derivedlive", check_derived_live },
            { "playcopy", check_play_copy }, { "keeptake", check_keep_takeover },
            { "leadin", check_lead_in },     { "carry", check_carry },
            { "stale", check_stale },
        };
        const char* only = getenv("MVC2_SESSION_CHECK_ONLY");     /* one case by name, while working on it */
        size_t i;
        for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            if ((only == NULL || strcmp(only, cases[i].name) == 0) && !cases[i].run()) {
                return 1;
            }
        }
        host_log(only == NULL ? "SESSION_CHECK PASS all" : "SESSION_CHECK PASS (only %s)", only);
    }
    return 0;
}
