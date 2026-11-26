/* Tests of the FD1 part of frame_data (lib/frame_data_timing.c, frame_data_adv.c and frame_data_assist.c) and of
 * compute_move_timing (lib/frame_data_move.c).
 *
 * They port the cases of tools/move_editor/test_frame_data.py that need only these functions: MoveNamesTests,
 * UnisonEntriesTests (but test_the_stage_reads_its_mirror), AssistTypeNamesTests and FrameJumpTests. The others need
 * what is not ported here: the stage of src_stage, the move editor's app, and the command normals. They also port
 * FlashTickTests of test_flash_call.py, the cases that call compute_move_timing directly. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "flash_call.h"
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

/* ---- Task FD4: compute_move_timing ---- */

/* test_rogue_normals_as_measured (FrameJumpTests): the gain of a 10-tick hit stop on Rogue's normals, as measured in
 * the game, through compute_move_timing's rows and image. */
static void test_rogue_normals_as_measured(void)
{
    static const int64_t cases[][3] = {{7, 2, 7}, {8, 2, -2}, {10, 2, 2}};
    FdPlDatCharData d;
    char *err = NULL;
    if (frame_data_load_char_binary(test_root(), 0x0A, NULL, &d, &err) != FD_OK) {
        free(err);
        return; /* the Python skips: no PL0A_DAT.BIN */
    }
    if (d.has_image) {
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            FdState st = {cases[i][0], cases[i][1], false};
            FdTiming t;
            frame_data_compute_move_timing(&d, &st, 1, FRAME_DATA_HOLD_DUR, false, NULL, NULL, &t);
            CHECK_INT_EQ(frame_data_hit_stop_gain(t.rows.v, t.rows.n, t.hit_row, 10, t.has_image, t.image, t.image_len,
                                                  t.image_ofs),
                         cases[i][2]);
            frame_data_timing_free(&t);
        }
    }
    frame_data_free(&d);
}

/* FlashTickTests of test_flash_call.py: the flash call's tick moves the startup, as the generator passes it. */

static CGFrame ft_frame(int64_t ftype, int64_t ctr, int64_t box) /* the Python's _frame */
{
    CGFrame f;
    memset(&f, 0, sizeof f);
    f.ftype = ftype;
    f.ctr = ctr;
    f.box = box;
    return f;
}

/* A PlDatCharData(0, "source", [], [], {}, anims, boxes, []); the frames are (ftype, ctr, box) triples. */
typedef struct {
    int64_t g, a;
    size_t n;
    int64_t fr[5][3];
} FtAnim;

static void ft_data(const FtAnim *an, size_t n_an, size_t n_boxes, FdPlDatCharData *d)
{
    memset(d, 0, sizeof *d);
    d->source = "source";
    for (size_t i = 0; i < n_an; i++) {
        FdAnim e;
        memset(&e, 0, sizeof e);
        e.group = an[i].g;
        e.anim = an[i].a;
        for (size_t k = 0; k < an[i].n; k++) VEC_PUSH(&e.frames, ft_frame(an[i].fr[k][0], an[i].fr[k][1], an[i].fr[k][2]));
        VEC_PUSH(&d->anims.v, e);
        frame_data_map_set(&d->anims.index, frame_data_ga_key(e.group, e.anim), (int64_t)d->anims.v.n - 1);
    }
    for (size_t i = 0; i < n_boxes; i++) { /* BOXES = [FrameBox(), FrameBox(atck_box=1)] */
        FrameBox b;
        memset(&b, 0, sizeof b);
        b.atck_box = (int64_t)i;
        VEC_PUSH(&d->frame_boxes, b);
    }
}

static FcCall ft_flash(const char *func, int64_t line, const char *trigger, int64_t g, int64_t a, const char *flag,
                       int64_t mask, bool has_value, int64_t value)
{
    FcCall f;
    memset(&f, 0, sizeof f);
    f.func = (char *)func;
    f.line = line;
    f.trigger = trigger;
    f.state.group = g;
    f.state.anim = a;
    f.flag = flag;
    f.mask = mask;
    f.has_value = has_value;
    f.value = value;
    return f;
}

static void ft_run(const FdPlDatCharData *d, const FdState *st, size_t n, bool has_hit, const FcCall *flash, FdTiming *t)
{
    frame_data_compute_move_timing(d, st, n, FRAME_DATA_HOLD_DUR, has_hit, NULL, flash, t);
}

static const FtAnim FT_ATTACK = {22, 0, 5, {{0, 3, 0}, {1, 4, 0}, {0, 2, 0}, {0, 5, 1}, {0, 6, 0}}};
static const FdState FT_ST1[] = {{22, 0, false}};

static void test_a_type_flash_before_the_hitbox_takes_one_tick_off(void)
{
    FdPlDatCharData d;
    FdTiming base, t;
    FcCall f = ft_flash("a_wait", 10, "type", 22, 0, "type", 0, false, 0);
    ft_data(&FT_ATTACK, 1, 2, &d);
    ft_run(&d, FT_ST1, 1, false, NULL, &base);
    CHECK_INT_EQ(base.startup, 10);
    CHECK_INT_EQ(base.total, 20);
    ft_run(&d, FT_ST1, 1, false, &f, &t);
    CHECK_INT_EQ(t.startup, 9);
    CHECK_INT_EQ(t.active, 5);
    CHECK_INT_EQ(t.recovery, 6);
    CHECK_INT_EQ(t.total, 19);
    CHECK_STR_EQ(t.flash_cite, "a_wait:10");
    frame_data_timing_free(&base);
    frame_data_timing_free(&t);
    frame_data_free(&d);
}

static void test_end_next_changes_nothing(void)
{
    FdPlDatCharData d;
    FdTiming t;
    FcCall f = ft_flash("a_wait", 10, "end_next", 22, 0, "", 0, false, 0);
    ft_data(&FT_ATTACK, 1, 2, &d);
    ft_run(&d, FT_ST1, 1, false, &f, &t);
    CHECK_INT_EQ(t.startup, 10);
    CHECK_INT_EQ(t.total, 20);
    frame_data_timing_free(&t);
    frame_data_free(&d);
}

static void test_a_code_on_frame_zero_or_after_the_hitbox_changes_nothing(void)
{
    static const FtAnim first = {22, 0, 3, {{1, 3, 0}, {0, 4, 1}, {0, 2, 0}}};
    FdPlDatCharData d;
    FdTiming t;
    FcCall seven = ft_flash("a_wait", 10, "type", 22, 0, "type", 0, true, 7);
    FcCall f = ft_flash("a_wait", 10, "type", 22, 0, "type", 0, false, 0);
    ft_data(&FT_ATTACK, 1, 2, &d);
    ft_run(&d, FT_ST1, 1, false, &seven, &t);
    CHECK_INT_EQ(t.startup, 10); /* the value test: no frame has type 7 */
    frame_data_timing_free(&t);
    frame_data_free(&d);
    ft_data(&first, 1, 2, &d);
    ft_run(&d, FT_ST1, 1, false, &f, &t);
    CHECK_INT_EQ(t.startup, 4); /* the code on frame 0 */
    frame_data_timing_free(&t);
    frame_data_free(&d);
}

static void test_an_end_same_flash_is_the_first_call_of_the_next_state(void)
{
    static const FtAnim an[] = {{22, 0, 1, {{0, 6, 0}}}, {22, 1, 3, {{0, 3, 0}, {0, 2, 1}, {0, 4, 0}}}};
    static const FdState st[] = {{22, 0, false}, {22, 1, false}};
    FdPlDatCharData d;
    FdTiming base, t;
    FcCall f = ft_flash("a_wait", 10, "end_same", 22, 0, "", 0, false, 0);
    ft_data(an, 2, 2, &d);
    ft_run(&d, st, 2, false, NULL, &base);
    CHECK_INT_EQ(base.startup, 10);
    ft_run(&d, st, 2, false, &f, &t);
    CHECK_INT_EQ(t.startup, 9);
    CHECK_INT_EQ(t.recovery, 4);
    CHECK_INT_EQ(t.total, 14);
    CHECK_STR_EQ(t.flash_cite, "a_wait:10");
    frame_data_timing_free(&base);
    frame_data_timing_free(&t);
    frame_data_free(&d);
}

static void test_a_projectile_loses_the_tick_only_before_the_spawn(void)
{
    static const FtAnim an[] = {{22, 0, 4, {{0, 3, 0}, {1, 4, 0}, {0x80, 2, 0}, {0, 5, 0}}}, {23, 1, 1, {{0, 4, 0}}}};
    static const FdState st[] = {{22, 0, false}, {23, 1, true}};
    FdPlDatCharData d;
    FdTiming base, before, same;
    FcCall f1 = ft_flash("w", 1, "type", 22, 0, "type", 1, false, 0);
    FcCall f80 = ft_flash("w", 1, "type", 22, 0, "type", 0x80, false, 0);
    ft_data(an, 2, 1, &d);
    ft_run(&d, st, 2, true, NULL, &base);
    CHECK_INT_EQ(base.startup, 8);
    CHECK_INT_EQ(base.recovery, 6);
    CHECK_INT_EQ(base.total, 14);
    ft_run(&d, st, 2, true, &f1, &before);
    CHECK_INT_EQ(before.startup, 7);
    CHECK_INT_EQ(before.recovery, 6);
    CHECK_INT_EQ(before.total, 13);
    ft_run(&d, st, 2, true, &f80, &same); /* the flash on the spawn's own frame changes nothing */
    CHECK_INT_EQ(same.startup, 8);
    CHECK_INT_EQ(same.total, 14);
    frame_data_timing_free(&base);
    frame_data_timing_free(&before);
    frame_data_timing_free(&same);
    frame_data_free(&d);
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
    test_rogue_normals_as_measured();
    test_a_type_flash_before_the_hitbox_takes_one_tick_off();
    test_end_next_changes_nothing();
    test_a_code_on_frame_zero_or_after_the_hitbox_changes_nothing();
    test_an_end_same_flash_is_the_first_call_of_the_next_state();
    test_a_projectile_loses_the_tick_only_before_the_spawn();
}
