/* Suite form_round_trip: an edit the editor's forms make survives a save as C and a load back. Ports the three
 * *_survive_save_and_reload cases of tools/move_editor/test_form_round_trip.py (HitRowFormTests, FramePrioShadowTests,
 * LiftTests). Their Python class builds a window in setUpClass, but these three cases use only c_data, so they are
 * ported here without one. The C form tests (test_app_hit_data.c, test_app_dock.c, test_app_boxes.c) check the forms
 * themselves.
 *
 * As in the Python's save_reload, Ryu (00) is loaded read only from the repo, edited in memory, written with the four
 * savers into a scratch tree under test_tmp() that holds include/pl00_def.h and src/s_pl00.c copied from the repo,
 * and loaded back from that tree. Each run makes a new tree (its name carries the process id, the time and a counter,
 * and _mkdir fails on one that exists), so output a saver left in an earlier run cannot pass a check. Each saver must
 * return the path it wrote, inside that tree. The repo is never written. */
#include <direct.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "c_data.h"
#include "field_bits.h"
#include "test.h"
#include "util.h"

void suite_form_round_trip(void);

static void copy_into(const char *root, const char *rel)
{
    char *from = util_path_join(test_root(), rel);
    char *to = util_path_join(root, rel);
    char *dir = util_xstrdup(to);
    char *cut = NULL;
    for (char *p = dir; *p; p++)
        if (*p == '/' || *p == '\\') cut = p; /* the last separator */
    if (cut) *cut = '\0';
    size_t len = 0;
    unsigned char *b = util_read_bytes(from, &len);
    CHECK(b != NULL);
    CHECK(util_mkdirs(dir));
    CHECK(b && util_write_bytes(to, b, len));
    free(b);
    free(dir);
    free(from);
    free(to);
}

/* a new directory under base, named after sub; NULL (with a failed check) when none could be made */
static char *fresh_root(const char *base, const char *sub)
{
    static unsigned counter;
    CHECK(util_mkdirs(base));
    for (int tries = 0; tries < 100; tries++) {
        char name[160];
        snprintf(name, sizeof name, "%s-%d-%lld-%u", sub, _getpid(), (long long)time(NULL), counter++);
        char *root = util_path_join(base, name);
        if (_mkdir(root) == 0) return root;
        free(root);
    }
    CHECK(0);
    return NULL;
}

/* a saver's result: a path inside root that exists now; the path is freed */
static void check_saved(const char *root, char *path, const char *what)
{
    char expr[160];
    snprintf(expr, sizeof expr, "%s wrote its file in this run's tree", what);
    test_check(__FILE__, __LINE__, path && util_startswith(path, root) && util_file_exists(path), expr);
    free(path);
}

/* save_reload: write d as C into a new scratch tree named after sub and load it back; false (with a failed check)
 * when a saver or the load fails. */
static bool save_reload(const char *sub, const CharSourceData *d, CharSourceData *out)
{
    char *base = util_path_join(test_tmp(), "test_form_round_trip");
    char *root = fresh_root(base, sub);
    free(base);
    if (!root) return false;
    char *data_dir = util_path_join(root, "data");
    CHECK(util_mkdirs(data_dir));
    free(data_dir);
    copy_into(root, "include/pl00_def.h");
    copy_into(root, "src/s_pl00.c");
    int before = test_failures;
    check_saved(root, c_data_save_char_c(root, d), "c_data_save_char_c");
    check_saved(root, c_data_save_frame_box_c(root, d), "c_data_save_frame_box_c");
    check_saved(root, c_data_save_hit_c(root, d), "c_data_save_hit_c");
    check_saved(root, c_data_save_hit_dt_c(root, d), "c_data_save_hit_dt_c");
    if (test_failures != before) {
        free(root);
        return false;
    }
    char *err = NULL;
    bool ok = c_data_load_character(root, d->char_id, out, &err);
    if (!ok) fprintf(stderr, "form_round_trip: load_character: %s\n", err ? err : "?");
    CHECK(ok);
    free(err);
    free(root);
    return ok;
}

static bool load_ryu(CharSourceData *d)
{
    char *err = NULL;
    bool ok = c_data_load_character(test_root(), 0x00, d, &err);
    if (!ok) fprintf(stderr, "form_round_trip: load_character: %s\n", err ? err : "?");
    CHECK(ok);
    free(err);
    return ok;
}

/* compiled bytes equal: both buffers are freed */
static void check_same_bytes(uint8_t *a, size_t la, uint8_t *b, size_t lb)
{
    CHECK(a != NULL && b != NULL);
    CHECK_INT_EQ(la, lb);
    if (a && b && la == lb) CHECK_MEM_EQ(a, b, la);
    free(a);
    free(b);
}

/* HitRowFormTests.test_level_0x40_survives_save_and_reload (tools/move_editor/test_form_round_trip.py) */
static void test_level_0x40_survives_save_and_reload(void)
{
    CharSourceData d, r;
    if (!load_ryu(&d)) return;
    CHECK(d.hit_data.n > 0);
    if (d.hit_data.n == 0) {
        c_data_free(&d);
        return;
    }
    d.hit_data.v[0].damage_kind = 0x41; /* level 0x40 and an element, on Ryu's 5LP row, which never had the level */
    if (save_reload("level_0x40", &d, &r)) {
        CHECK(r.hit_data.n > 0);
        if (r.hit_data.n > 0) CHECK_INT_EQ(r.hit_data.v[0].damage_kind, 0x41);
        size_t la = 0, lb = 0;
        uint8_t *a = c_data_compile_hit_data_bin(r.hit_data.v, r.hit_data.n, 128, &la);
        uint8_t *b = c_data_compile_hit_data_bin(d.hit_data.v, d.hit_data.n, 128, &lb);
        check_same_bytes(a, la, b, lb);
        c_data_free(&r);
    }
    c_data_free(&d);
}

/* the first n CG_FRAME items of every sequence, in the sequences' order (the Python's frames()) */
static size_t cg_frames(CharSourceData *d, CGFrame **out, size_t n)
{
    size_t got = 0, it = 0;
    const char *key = NULL;
    SmapVal sv;
    while (got < n && smap_next(&d->sequences, &it, &key, &sv)) {
        CharSequence *seq = sv.p;
        for (size_t i = 0; i < seq->items.n && got < n; i++) {
            SeqItem *item = &seq->items.v[i];
            if (item->kind == SEQ_ITEM_FRAME && !item->frame.is_ef) out[got++] = &item->frame;
        }
    }
    return got;
}

/* FramePrioShadowTests.test_prio_and_shadow_survive_save_and_reload (tools/move_editor/test_form_round_trip.py) */
static void test_prio_and_shadow_survive_save_and_reload(void)
{
    CharSourceData d, r;
    if (!load_ryu(&d)) return;
    CGFrame *f[2] = {NULL, NULL};
    CHECK_INT_EQ(cg_frames(&d, f, 2), 2);
    if (!f[1]) {
        c_data_free(&d);
        return;
    }
    f[0]->prio = 0x80; /* -128 */
    f[0]->shadow = 0xFF; /* no shadow */
    f[1]->prio = 0x7F;
    f[1]->shadow = 0x1F;
    if (save_reload("prio_shadow", &d, &r)) {
        CGFrame *g[2] = {NULL, NULL};
        CHECK_INT_EQ(cg_frames(&r, g, 2), 2);
        if (g[1]) {
            CHECK_INT_EQ(g[0]->prio, 0x80);
            CHECK_INT_EQ(g[0]->shadow, 0xFF);
            CHECK_INT_EQ(g[1]->prio, 0x7F);
            CHECK_INT_EQ(g[1]->shadow, 0x1F);
        }
        size_t la = 0, lb = 0;
        uint8_t *a = c_data_compile_char_bin(&r, &la);
        uint8_t *b = c_data_compile_char_bin(&d, &lb);
        check_same_bytes(a, la, b, lb);
        c_data_free(&r);
    }
    c_data_free(&d);
}

/* LiftTests.test_lift_word_survives_save_and_reload (tools/move_editor/test_form_round_trip.py) */
static void test_lift_word_survives_save_and_reload(void)
{
    CharSourceData d, r;
    if (!load_ryu(&d)) return;
    CHECK(d.frame_boxes.n > 1);
    if (d.frame_boxes.n < 2) {
        c_data_free(&d);
        return;
    }
    int64_t before = 0;
    CHECK(!field_bits_catch2_lift(d.frame_boxes.v[1].catch_box2, &before)); /* Ryu's row 1 has no lift */
    d.frame_boxes.v[1].catch_box2 = field_bits_with_catch2_lift(d.frame_boxes.v[1].catch_box2, true, 255);
    if (save_reload("lift", &d, &r)) {
        CHECK(r.frame_boxes.n > 1);
        if (r.frame_boxes.n > 1) {
            int64_t lift = -1;
            CHECK(field_bits_catch2_lift(r.frame_boxes.v[1].catch_box2, &lift));
            CHECK_INT_EQ(lift, 255);
        }
        size_t la = 0, lb = 0;
        uint8_t *a = c_data_compile_frame_box_bin(r.frame_boxes.v, r.frame_boxes.n, &la);
        uint8_t *b = c_data_compile_frame_box_bin(d.frame_boxes.v, d.frame_boxes.n, &lb);
        check_same_bytes(a, la, b, lb);
        c_data_free(&r);
    }
    c_data_free(&d);
}

void suite_form_round_trip(void)
{
    test_level_0x40_survives_save_and_reload();
    test_prio_and_shadow_survive_save_and_reload();
    test_lift_word_survives_save_and_reload();
}
