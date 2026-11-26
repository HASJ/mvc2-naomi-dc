/* The cases of tools/test_movelists.py that replace a reader with mock.patch, as the suite pages_movelists5.
 *
 * Each case names its Python class and method; the expected values are the Python tests'. Where the Python patches a
 * reader, the C sets that reader's test override (gen_build_set_spawn_flag_override, move_catalog_set_*_override,
 * csrc_set_*_override) to a function that returns what the mock returns, and restores NULL afterwards. CHECK does not
 * return early, so the restore always runs. The caches of the page build and the readers are cleared before and after
 * each override, so no result built with one is kept, and none built without one is reused.
 *
 * Pages are built here for 03, 0f, 1c, 0c and 22 with an override set: each override changes the page, so no page
 * another suite builds could be shared.
 * OverrideCompatibilityTests.test_unknown_override_keys_are_ignored_by_the_catalog needs no override: build_catalog
 * takes the overrides object. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_data.h"
#include "calc_core.h"
#include "code_timing.h"
#include "csrc.h"
#include "frame_data.h"
#include "frame_data_cmd.h"
#include "gen_build.h"
#include "gen_build_timing.h"
#include "gen_page.h"
#include "move_catalog.h"
#include "pyjson.h"
#include "rearm.h"
#include "test.h"
#include "util.h"

void suite_pages_movelists5(void);

#define N_OF(a) (sizeof(a) / sizeof((a)[0]))

static void clear_caches(void)
{
    gen_build_timing_clear_caches();
    move_catalog_src_cache_clear();
    frame_data_cmd_caches_clear();
    frame_data_clear_source_caches();
    rearm_src_cache_clear();
    code_timing_reader_caches_clear();
}

static PyJson *jloads(const char *s)
{
    PyJson *v = pyjson_loads(s, strlen(s), NULL);
    CHECK(v != NULL);
    return v;
}

static McCatalog *catalog(int cid, const PyJson *overrides)
{
    char *ov_dir = move_catalog_override_dir(test_root());
    char *err = NULL;
    McCatalog *cat = move_catalog_build_catalog(test_root(), cid, NULL, true, overrides, ov_dir, &err);
    if (!cat) fprintf(stderr, "pages_movelists5: build_catalog %02x: %s\n", (unsigned)cid, err ? err : "");
    CHECK(cat != NULL);
    free(err);
    free(ov_dir);
    return cat;
}

static const McMove *by_key(const McCatalog *cat, const char *key)
{
    const McMove *m = cat ? move_catalog_catalog_move_by_key(cat, key) : NULL;
    if (!m) fprintf(stderr, "pages_movelists5: no move %s\n", key);
    CHECK(m != NULL);
    return m;
}

/* _page_rows(cid) and _assist_rows(cid): a page built from the default disc; false when the build failed */
static bool build_page(const GenBuildOptions *opts, int cid, GenCharPage *page)
{
    char *err = NULL;
    bool ok = gen_build_page(opts, cid, NULL, NULL, NULL, page, &err);
    if (!ok) fprintf(stderr, "pages_movelists5: build_page %02x failed: %s\n", (unsigned)cid, err ? err : "");
    CHECK(ok);
    free(err);
    return ok;
}

static const GenRow *find_row(const GenCharPage *p, int cid, const char *mid)
{
    for (size_t i = 0; i < p->rows.n; i++)
        if (!strcmp(p->rows.v[i].move_id, mid)) return &p->rows.v[i];
    fprintf(stderr, "pages_movelists5: %02x has no row %s\n", (unsigned)cid, mid);
    CHECK(false);
    return NULL;
}

static const char *comp_str(const GenRow *r, const char *k)
{
    const PyJson *v = r && r->computed ? pyjson_obj_get(r->computed, k) : NULL;
    return v && pyjson_type(v) == PYJSON_STRING ? pyjson_get_str(v) : "";
}

typedef struct {
    const char *move_id, *st, *rec;
} StRec;

/* check(want): (c["st"], c["rec"]) of each row */
static void check_st_rec(const GenBuildOptions *opts, int cid, const StRec *want, size_t n)
{
    GenCharPage page;
    if (!build_page(opts, cid, &page)) return;
    for (size_t i = 0; i < n; i++) {
        const GenRow *r = find_row(&page, cid, want[i].move_id);
        if (!r) continue;
        if (strcmp(comp_str(r, "st"), want[i].st) || strcmp(comp_str(r, "rec"), want[i].rec))
            fprintf(stderr, "pages_movelists5: %02x %s st %s rec %s, want %s %s\n", (unsigned)cid, want[i].move_id,
                    comp_str(r, "st"), comp_str(r, "rec"), want[i].st, want[i].rec);
        CHECK_STR_EQ(comp_str(r, "st"), want[i].st);
        CHECK_STR_EQ(comp_str(r, "rec"), want[i].rec);
    }
    gen_page_free(&page);
}

/* ---- OverrideCompatibilityTests.test_unknown_override_keys_are_ignored_by_the_catalog ---- */

static void test_unknown_override_keys(void)
{
    PyJson *extended = jloads("{\"full_page\": true, \"traits\": [\"x\"], \"assists\": {}, \"command_normals\": [], "
                              "\"normals_extra\": {}}");
    McCatalog *cat = catalog(0x00, extended);
    CHECK(cat && cat->moves.n > 0);
    move_catalog_catalog_free(cat);
    pyjson_free(extended);
    clear_caches();
}

/* ---- SpawnFlagValueTests and SpawnFlagMaskHintTests: mock.patch.object(gm.code_timing, "spawn_flag") ---- */

static struct {
    const char *kind;
    int64_t mask;
    bool has_value;
    int64_t value;
} spawn_mock;

/* return_value=ct.SpawnFlag(kind, mask, False, 1, "kikou_move"[, value]): a new flag at each call, which the caller
 * frees */
static CtStatus mock_spawn_flag(const StrMap *funcs, const char *setter, const StrMap *tables, const StrMap *consts,
                                CtSpawnFlag **out)
{
    (void)funcs, (void)setter, (void)tables, (void)consts;
    CtSpawnFlag *f = calloc(1, sizeof *f);
    if (!f) util_die("out of memory");
    f->kind = spawn_mock.kind;
    f->mask = spawn_mock.mask;
    f->late = false;
    f->line = 1;
    f->func = util_xstrdup("kikou_move");
    f->has_value = spawn_mock.has_value;
    f->value = spawn_mock.value;
    *out = f;
    return CT_OK;
}

static void test_spawn_flags(void)
{
    FdPlDatCharData data;
    char *ferr = NULL;
    if (frame_data_load_char_binary(test_root(), 0x1B, NULL, &data, &ferr) != FD_OK) {
        free(ferr);
        CHECK(false);
        return;
    }
    const GenState states[] = {{21, 0, false}};
    /* s_pl1b.c: kikou_move tests a rival bit before the shot */
    PyJson *routines = jloads("{\"21:0\": [\"kikou_init\", \"kikou_move\"]}");
    GenSpawnHint sh;
    char *err = NULL;

    /* SpawnFlagValueTests.test_a_flag_compared_with_a_value_reaches_the_hint */
    clear_caches();
    CHECK(gen_build_spawn_hint_for(&data, states, N_OF(states), routines, NULL, &sh, &err));
    CHECK(sh.hint.flagged);
    gen_build_spawn_hint_free(&sh);
    free(err);
    err = NULL;
    /* as for "if( pl_w->cg_type == 3 )" */
    spawn_mock.kind = "type", spawn_mock.mask = 0, spawn_mock.has_value = true, spawn_mock.value = 3;
    clear_caches();
    gen_build_set_spawn_flag_override(mock_spawn_flag);
    bool ok = gen_build_spawn_hint_for(&data, states, N_OF(states), routines, NULL, &sh, &err);
    gen_build_set_spawn_flag_override(NULL);
    clear_caches();
    CHECK(ok);
    if (ok) {
        CHECK(sh.hint.flagged);
        CHECK_STR_EQ(sh.hint.flag_field ? sh.hint.flag_field : "", "type");
        CHECK(sh.hint.has_flag_value);
        CHECK_INT_EQ(sh.hint.flag_value, 3);
        gen_build_spawn_hint_free(&sh);
    }
    free(err);

    /* SpawnFlagMaskHintTests.test_the_mask_of_a_type_flag_reaches_the_hint */
    static const struct {
        const char *kind;
        int64_t mask, want_type_mask, want_rival;
    } masks[] = {{"type", 0x10, 0x10, 0}, {"type", 0, 0, 0}, {"rival", 0x0100, 0, 0x0100}};
    for (size_t i = 0; i < N_OF(masks); i++) {
        err = NULL;
        spawn_mock.kind = masks[i].kind, spawn_mock.mask = masks[i].mask, spawn_mock.has_value = false;
        spawn_mock.value = 0;
        clear_caches();
        gen_build_set_spawn_flag_override(mock_spawn_flag);
        ok = gen_build_spawn_hint_for(&data, states, N_OF(states), routines, NULL, &sh, &err);
        gen_build_set_spawn_flag_override(NULL);
        clear_caches();
        CHECK(ok);
        if (ok) {
            CHECK(sh.hint.flagged);
            CHECK_INT_EQ(sh.hint.type_mask, masks[i].want_type_mask);
            CHECK_INT_EQ(sh.hint.rival, masks[i].want_rival);
            gen_build_spawn_hint_free(&sh);
        }
        free(err);
    }
    pyjson_free(routines);
    frame_data_free(&data);
}

/* ---- CatalogHitRowsTests.test_a_command_check_that_cannot_be_read_leaves_the_table_unread ---- */

/* mock.patch.object(mc, "_ck_level_map", return_value=None) */
static bool mock_ck_level_map(const McSrc *src, const McDefs *defs, const char *ck_name, McLevelMap *out,
                              const char **err)
{
    (void)src, (void)defs, (void)ck_name, (void)err;
    memset(out, 0, sizeof *out);
    out->is_none = true;
    return true;
}

static void test_unread_command_check(void)
{
    clear_caches();
    move_catalog_set_ck_level_map_override(mock_ck_level_map);
    McCatalog *cat = catalog(0x30, NULL);
    move_catalog_set_ck_level_map_override(NULL);
    clear_caches();
    const McMove *coil = by_key(cat, "sp_coil"), *jcoil = by_key(cat, "sp_jcoil");
    int64_t hit = -1;
    CHECK(coil && !move_catalog_move_primary_hit(coil, "LP", MC_NONE, &hit));
    CHECK(jcoil && !move_catalog_move_primary_hit(jcoil, "LK", MC_NONE, &hit));
    move_catalog_catalog_free(cat);
}

/* ---- StartRoutineRowTests.test_without_the_readers_the_rows_are_as_before ---- */

/* mock.patch.object(mc, "_start_routine_2", return_value={}) */
static McOptMap mock_start_routine_2(const McSrc *src, const McDefs *defs, const int64_t *sp_types, size_t ntypes)
{
    (void)src, (void)defs, (void)sp_types, (void)ntypes;
    McOptMap empty = {0};
    return empty;
}

/* mock.patch.object(csrc, "_stance_switch_skips", return_value=None) */
static bool mock_stance_switch_skips(const CFunc *fn, const char *stance, CSkips *out)
{
    (void)fn, (void)stance;
    memset(out, 0, sizeof *out);
    return false;
}

static void test_start_routine_rows(const GenBuildOptions *opts)
{
    /* BASE: what the rows compute at 3f59faf, with every stance's routine summed */
    static const StRec base03[] = {{"sp_soul:LP", "16", "90"}, {"sp_soul:HP", "16", "90"}};
    static const StRec base0f[] = {{"sp_plasma:LP", "20", "93"}, {"sp_plasma:HP", "20", "93"}};
    static const StRec base1c[] = {{"sp_buster:*", "9", "141"}};
    bool routine_run = gen_build_routine_run_enabled();
    clear_caches();
    move_catalog_set_start_routine_2_override(mock_start_routine_2);
    csrc_set_stance_switch_skips_override(mock_stance_switch_skips);
    gen_build_set_routine_run(false); /* mock.patch.object(gm, "ROUTINE_RUN", False) */
    check_st_rec(opts, 0x03, base03, N_OF(base03));
    check_st_rec(opts, 0x0F, base0f, N_OF(base0f));
    check_st_rec(opts, 0x1C, base1c, N_OF(base1c));
    gen_build_set_routine_run(routine_run);
    csrc_set_stance_switch_skips_override(NULL);
    move_catalog_set_start_routine_2_override(NULL);
    clear_caches();
}

/* ---- StanceHitRowTests.test_without_the_readers_the_rows_are_as_before ---- */

/* mock.patch.object(mc, "_overwritten_atck", return_value=set()) */
static CLineSet mock_overwritten_atck(const CFunc *fn, const StrMap *local)
{
    (void)fn, (void)local;
    CLineSet empty = {0};
    return empty;
}

/* mock.patch.object(mc, "_stance_hits", return_value=None): the call does nothing */
static void mock_stance_hits(McHitPtrs *hits, const McStanceWalk *walks, size_t nwalks)
{
    (void)hits, (void)walks, (void)nwalks;
}

static void test_stance_hit_rows(const GenBuildOptions *opts)
{
    static const struct {
        int cid;
        const char *move_id;
        int64_t want;
    } want[] = {{0x0C, "sp_webball:LP", 57}, {0x0C, "sp_webball:HP", 58}, {0x22, "sp_jhadou:LP", 68},
                {0x22, "sp_jhadou:HP", 69}};
    static const int cids[] = {0x0C, 0x22};
    clear_caches();
    move_catalog_set_overwritten_atck_override(mock_overwritten_atck);
    move_catalog_set_stance_hits_override(mock_stance_hits);
    for (size_t c = 0; c < N_OF(cids); c++) {
        GenCharPage page;
        if (!build_page(opts, cids[c], &page)) continue;
        for (size_t i = 0; i < N_OF(want); i++) {
            if (want[i].cid != cids[c]) continue;
            const GenRow *r = find_row(&page, cids[c], want[i].move_id);
            if (!r) continue;
            if (!r->atck_no.present || r->atck_no.value != want[i].want)
                fprintf(stderr, "pages_movelists5: %02x %s atck_no %lld, want %lld\n", (unsigned)want[i].cid,
                        want[i].move_id, r->atck_no.present ? (long long)r->atck_no.value : -1LL,
                        (long long)want[i].want);
            CHECK(r->atck_no.present);
            CHECK_INT_EQ(r->atck_no.value, want[i].want);
        }
        gen_page_free(&page);
    }
    move_catalog_set_stance_hits_override(NULL);
    move_catalog_set_overwritten_atck_override(NULL);
    clear_caches();
}

/* ---- ShotAnimationRowTests.test_without_the_switch_reader_the_rows_are_as_before ---- */

/* mock.patch.object(csrc, "_value_switch_skips", return_value=(set(), None)) */
static bool mock_value_switch_skips(const CFunc *fn, CValueOf value_of, void *ctx, const CEnv *defs, CSkips *out,
                                    const char **err)
{
    (void)fn, (void)value_of, (void)ctx, (void)defs, (void)err;
    memset(out, 0, sizeof *out);
    return true;
}

static void test_shot_animation_rows(const GenBuildOptions *opts)
{
    static const StRec base[] = {{"sp_hadou:LP", "2", "60"}, {"sp_hadou:HP", "2", "76"},
                                 {"sp_jhadou:LP", "5", "45"}, {"sp_jhadou:HP", "9", "55"}};
    clear_caches();
    csrc_set_value_switch_skips_override(mock_value_switch_skips);
    check_st_rec(opts, 0x22, base, N_OF(base));
    csrc_set_value_switch_skips_override(NULL);
    clear_caches();
}

/* ---- AssistStanceRowTests.test_without_the_reader_the_rows_are_as_before ---- */

/* mock.patch.object(mc, "assist_start", return_value=None) */
static bool mock_assist_start(const McSrc *src, const McDefs *defs, int char_id, int64_t personal, McAssistStart *out)
{
    (void)src, (void)defs, (void)char_id, (void)personal;
    memset(out, 0, sizeof *out);
    return false;
}

static bool has_str(const StrList *l, const char *s)
{
    for (size_t i = 0; i < l->n; i++)
        if (!strcmp(l->v[i], s)) return true;
    return false;
}

static const GenAssistRow *find_assist(const GenCharPage *p, const char *slot)
{
    for (size_t i = 0; i < p->assists.n; i++)
        if (!strcmp(p->assists.v[i].slot, slot)) return &p->assists.v[i];
    fprintf(stderr, "pages_movelists5: no assist %s\n", slot);
    CHECK(false);
    return NULL;
}

static void test_assist_rows(const GenBuildOptions *opts)
{
    /* _assist_rows: build_page(..., ref_damage={}) */
    FdI64Map no_damage = {0};
    GenBuildOptions o = *opts;
    o.ref_damage = &no_damage;
    GenCharPage page;
    clear_caches();
    move_catalog_set_assist_start_override(mock_assist_start);
    bool ok = build_page(&o, 0x0C, &page);
    move_catalog_set_assist_start_override(NULL);
    clear_caches();
    if (!ok) return;
    const GenAssistRow *beta = find_assist(&page, "beta"), *alpha = find_assist(&page, "alpha");
    CHECK(beta && has_str(&beta->props, "Invuln:1-14F"));
    CHECK(alpha && has_str(&alpha->props, "Dmg:14"));
    gen_page_free(&page);
}

void suite_pages_movelists5(void)
{
    FdPlDatCharData ryu;
    FdI64Map ref_damage = {0};
    BounceVec bounce = {0};
    GenBuildOptions opts = {0};
    char *err = NULL;

    calc_root_set(test_root());
    gen_build_set_src_root(test_root());
    gen_build_set_routine_run(true);

    test_unknown_override_keys();
    test_spawn_flags();
    test_unread_command_check();

    if (frame_data_load_char_binary(test_root(), 0, NULL, &ryu, &err) != FD_OK) {
        free(err);
        CHECK(false);
        return;
    }
    frame_data_damage_durations(&ryu, &ref_damage);
    frame_data_free(&ryu);
    c_data_parse_bounce_rules(test_root(), &bounce);
    opts.root = test_root();
    opts.ref_damage = &ref_damage;
    opts.bounce = &bounce;

    test_start_routine_rows(&opts);
    test_stance_hit_rows(&opts);
    test_shot_animation_rows(&opts);
    test_assist_rows(&opts);

    clear_caches();
    for (size_t i = 0; i < bounce.n; i++) free(bounce.v[i].comment);
    VEC_FREE(&bounce);
    frame_data_map_free(&ref_damage);
}
