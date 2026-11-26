/* Tests of the FD1 part of frame_data (lib/frame_data_timing.c, frame_data_adv.c and frame_data_assist.c).
 *
 * They port the cases of tools/move_editor/test_frame_data.py that need only these functions: MoveNamesTests,
 * UnisonEntriesTests (but test_the_stage_reads_its_mirror), AssistTypeNamesTests and FrameJumpTests (but
 * test_rogue_normals_as_measured). The others need what this part does not port: the stage of src_stage, the
 * compute_move_timing of the next part, the move editor's app, and the command normals. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "frame_data.h"
#include "test.h"
#include "util.h"

void suite_frame_data(void);

/* ---- MoveNamesTests ---- */

static void test_some_characters_have_names(void)
{
    int with = 0;
    for (int64_t c = 0; c < 0x3b; c++) {
        StrMap m;
        frame_data_move_names(test_root(), c, &m);
        if (smap_len(&m)) with++;
        frame_data_move_names_free(&m);
    }
    CHECK(with > 50);
}

static void test_unknown_character_is_empty(void)
{
    StrMap m;
    frame_data_move_names(test_root(), 0x7F, &m);
    CHECK_INT_EQ(smap_len(&m), 0);
    frame_data_move_names_free(&m);
}

static void test_move_names_returns_a_copy(void)
{
    int64_t cid = -1;
    StrMap want, got, again;
    for (int64_t c = 0; c < 0x3b && cid < 0; c++) {
        StrMap m;
        frame_data_move_names(test_root(), c, &m);
        if (smap_len(&m)) cid = c;
        frame_data_move_names_free(&m);
    }
    CHECK(cid >= 0);
    if (cid < 0) return;
    frame_data_move_names(test_root(), cid, &want);
    frame_data_move_names(test_root(), cid, &got);
    smap_set(&got, "zz_test_macro", smap_val_p(util_xstrdup("x")));
    frame_data_move_names_free(&got);
    frame_data_move_names(test_root(), cid, &again);
    CHECK_INT_EQ(smap_len(&again), smap_len(&want));
    {
        size_t it = 0;
        const char *k;
        SmapVal v, w;
        while (smap_next(&want, &it, &k, &v)) {
            CHECK(smap_get(&again, k, &w));
            if (smap_get(&again, k, &w)) CHECK_STR_EQ((const char *)w.p, (const char *)v.p);
        }
    }
    frame_data_move_names_free(&want);
    frame_data_move_names_free(&again);
}

/* ---- UnisonEntriesTests ---- */

static void test_entries_have_macro_and_level(void)
{
    int found = 0;
    for (int64_t c = 0; c < 0x3b; c++) {
        FdPersonalSites un = {0};
        frame_data_unison_entries(test_root(), c, &un);
        for (size_t i = 0; i < un.n; i++) {
            found++;
            CHECK(strncmp(un.v[i].macro, "pl", 2) == 0);
        }
        frame_data_personal_sites_free(&un);
    }
    CHECK(found > 0);
}

static int cmp_i64(const void *a, const void *b)
{
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return x < y ? -1 : x > y;
}

static void check_entries(int64_t cid, const int64_t *want, size_t n)
{
    FdPersonalSites un = {0};
    int64_t keys[16];
    frame_data_unison_entries(test_root(), cid, &un);
    CHECK_INT_EQ(un.n, n);
    if (un.n == n && n <= 16) {
        for (size_t i = 0; i < n; i++) keys[i] = un.v[i].slot;
        qsort(keys, n, sizeof keys[0], cmp_i64);
        for (size_t i = 0; i < n; i++) CHECK_INT_EQ(keys[i], want[i]);
    }
    frame_data_personal_sites_free(&un);
}

static void test_silver_samurai_has_element_entries(void)
{
    static const int64_t ss[] = {0, 1, 2, 3, 4, 5}, sp[] = {0, 1, 2};
    check_entries(0x2F, ss, 6); /* Silver Samurai: slot 2 picks one of entries 2..5 by element */
    check_entries(0x31, sp, 3); /* Spiral: one entry per slot */
}

static void test_missing_file_is_empty(void)
{
    char *dir = util_path_join(test_tmp(), "fd_unison_empty");
    FdPersonalSites un = {0};
    CHECK(util_mkdirs(dir));
    frame_data_unison_entries(dir, 0, &un);
    CHECK_INT_EQ(un.n, 0);
    frame_data_personal_sites_free(&un);
    free(dir);
}

/* ---- AssistTypeNamesTests ---- */

static void test_names_have_no_type_suffix(void)
{
    StrList names = {0};
    frame_data_assist_type_names(test_root(), &names);
    CHECK(names.n > 3);
    for (size_t i = 0; i < names.n; i++) {
        size_t len = strlen(names.v[i]);
        CHECK(!(len >= 5 && strcmp(names.v[i] + len - 5, " Type") == 0));
    }
    strlist_free(&names);
}

static void test_assist_type_names_returns_a_copy(void)
{
    StrList want = {0}, got = {0}, again = {0};
    frame_data_assist_type_names(test_root(), &want);
    frame_data_assist_type_names(test_root(), &got);
    strlist_push(&got, "zz");
    strlist_free(&got);
    frame_data_assist_type_names(test_root(), &again);
    CHECK_INT_EQ(again.n, want.n);
    for (size_t i = 0; i < want.n && i < again.n; i++) CHECK_STR_EQ(again.v[i], want.v[i]);
    strlist_free(&want);
    strlist_free(&again);
}

/* ---- FrameJumpTests: hit_stop_gain runs pl_frame_jump as the game does ---- */

/* Part 5 bytes of 20-byte rows (ticks, prm, end), then a 4-byte loop word, as FrameJumpTests.image builds them. */
static size_t image_of(const FdRow *spec, size_t n, uint8_t *out)
{
    memset(out, 0, n * 20 + 4);
    for (size_t i = 0; i < n; i++) {
        out[i * 20 + 0] = (uint8_t)(spec[i].prm & 0xFF);
        out[i * 20 + 2] = (uint8_t)spec[i].ticks;
        out[i * 20 + 3] = (uint8_t)spec[i].end;
    }
    return n * 20 + 4;
}

static void test_0x81_holds_its_row_at_full_ticks(void)
{
    static const FdRow rows[] = {{6, 0x81, 0}, {4, 0x00, 0x80}};
    static const FdRow left[] = {{3, 0x81, 0}, {4, 0x00, 0x80}}; /* the hit with 3 of the row's 6 ticks left */
    uint8_t img[64];
    size_t len = image_of(rows, 2, img);
    CHECK_INT_EQ(frame_data_hit_stop_gain(rows, 2, 0, 5, false, NULL, 0, -1), 0);
    CHECK_INT_EQ(frame_data_hit_stop_gain(left, 2, 0, 5, true, img, len, 0), -3);
}

static void test_0x82_goes_back_one_row(void)
{
    /* Rogue's 5HP pattern (PL0A_DAT.BIN (7,2)): 0x80 rows run on, the 0x82 row sends the animation back a row */
    static const FdRow spec[] = {{2, 0x80, 0}, {2, 0x80, 0}, {12, 0x82, 0}, {5, 0x00, 0x80}};
    uint8_t img[128];
    size_t len = image_of(spec, 4, img);
    CHECK_INT_EQ(frame_data_hit_stop_gain(spec, 4, 0, 8, true, img, len, 0), 2);
    CHECK_INT_EQ(frame_data_hit_stop_gain(spec, 4, 0, 8, false, NULL, 0, -1), 2);
    CHECK_INT_EQ(frame_data_hit_stop_gain(spec, 4, 0, 10, true, img, len, 0), 4);
}

static void test_a_forward_jump_follows_the_bytes(void)
{
    static const FdRow fwd[] = {{2, 0xC5, 0}, {9, 0x00, 0}, {4, 0x00, 0}, {3, 0x00, 0x80}}; /* 0xC5: one whole row on */
    static const FdRow off[] = {{2, 0xD0, 0}, {9, 0x00, 0}, {4, 0x00, 0}, {3, 0x00, 0x80}}; /* 0xD0: off the image */
    uint8_t img[128];
    size_t len = image_of(fwd, 4, img);
    CHECK_INT_EQ(frame_data_hit_stop_gain(fwd, 4, 0, 1, true, img, len, 0), 2);
    len = image_of(off, 4, img);
    CHECK_INT_EQ(frame_data_hit_stop_gain(off, 4, 0, 3, true, img, len, 0), 0);
}

void suite_frame_data(void)
{
    test_some_characters_have_names();
    test_unknown_character_is_empty();
    test_move_names_returns_a_copy();
    test_entries_have_macro_and_level();
    test_silver_samurai_has_element_entries();
    test_missing_file_is_empty();
    test_names_have_no_type_suffix();
    test_assist_type_names_returns_a_copy();
    test_0x81_holds_its_row_at_full_ticks();
    test_0x82_goes_back_one_row();
    test_a_forward_jump_follows_the_bytes();
}
