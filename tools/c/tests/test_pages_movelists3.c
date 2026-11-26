/* The cases of tools/test_movelists.py that review-TP.md lists as "Still not in C", and CommandRowTests (5 cases), as
 * the suite pages_movelists3.
 *
 * Each case names its Python class and method. The literals are the Python tests'. The 59 pages are built one at a
 * time from the default disc, as test_pages_movelists.c builds them, and freed at once with the caches cleared, so the
 * 32-bit runner keeps one page at a time: what a case needs of a page (its jobs, its .ml text, its written outputs) is
 * kept.
 *
 * The pages are written, one at a time, to one out-root under test_tmp() (tp3_gen) by gen_outputs_write_all, with no
 * measured file: the one generation that the cases reading written pages share. The Python runs
 * gm.main([..., "--check"]) for GeneratorTests and TimerAndAssistTests. check_outputs is in the program
 * (cmd/gen_movelists.c, static), so these cases run tools/c/build/gen_movelists --check on that out-root, and on the
 * repository for TimerAndAssistTests.test_check_passes. CommandRowTests (whose setUpClass runs
 * gm.main(["--out-root", out]) on an out-root with no measured file) reads the docs pages and the job files of the
 * same out-root.
 *
 * Left in Python (mock.patch): SpawnFlagValueTests.test_a_flag_compared_with_a_value_reaches_the_hint. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_data.h"
#include "dump_ct.h"
#include "calc_core.h"
#include "frame_data.h"
#include "frame_data_cmd.h"
#include "gen_build.h"
#include "gen_build_timing.h"
#include "gen_page.h"
#include "move_catalog.h"
#include "proc.h"
#include "pyjson.h"
#include "rearm.h"
#include "test.h"
#include "util.h"

void suite_pages_movelists3(void);

#define N_OF(a) (sizeof(a) / sizeof((a)[0]))

static const int PAGES_C[] = {0x01, 0x02, 0x03, 0x04, 0x07, 0x08, 0x09, 0x0B,
                               0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13};
static const int PAGES_D[] = {0x14, 0x15, 0x16, 0x1B, 0x1C, 0x1D, 0x1F, 0x20, 0x22, 0x23, 0x24, 0x25};
static const int PAGES_E[] = {0x29, 0x2A, 0x2B, 0x2D, 0x2E, 0x2F, 0x30, 0x31,
                               0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x39, 0x3A};

static bool in_list(const int *list, size_t n, int cid)
{
    for (size_t i = 0; i < n; i++)
        if (list[i] == cid) return true;
    return false;
}

static bool has_str(const StrList *l, const char *s)
{
    for (size_t i = 0; i < l->n; i++)
        if (!strcmp(l->v[i], s)) return true;
    return false;
}

/* tok in text.split(",") */
static bool has_tok(const char *text, const char *tok)
{
    StrList parts = util_py_split(text, ",");
    bool found = has_str(&parts, tok);
    strlist_free(&parts);
    return found;
}

static const char *str_at(const PyJson *obj, const char *key)
{
    const PyJson *v = obj ? pyjson_obj_get(obj, key) : NULL;
    return v && pyjson_type(v) == PYJSON_STRING ? pyjson_get_str(v) : NULL;
}

/* The MOVE lines of an .ml text, each split on tabs. */
typedef VEC(StrList) Rows;

static Rows move_rows(const char *ml)
{
    Rows rows = {0};
    StrList lines = util_py_splitlines(ml ? ml : "", false);
    for (size_t i = 0; i < lines.n; i++) {
        if (!util_startswith(lines.v[i], "MOVE\t")) continue;
        StrList f = util_py_split(lines.v[i], "\t");
        VEC_PUSH(&rows, f);
    }
    strlist_free(&lines);
    return rows;
}

static void rows_free(Rows *rows)
{
    for (size_t i = 0; i < rows->n; i++) strlist_free(&rows->v[i]);
    VEC_FREE(rows);
}

static const char *field(const StrList *f, size_t i)
{
    return i < f->n ? f->v[i] : "";
}

/* What the cases keep of the pages, which are built and freed one at a time. */
typedef struct {
    char *ml[GEN_ALL_CHARS]; /* the .ml text of the pages of batches C, D and E */
    StrBuf jobs;             /* the job lines of every page, one per line, as gm.read_jobs(...) without its header */
    char *gen_root, *damage_root;
    bool all_built;
} Built;

/* the folder of the test runner: test_tmp() is <build>/test_tmp */
static char *program_path(const char *name)
{
    char *dir = util_xstrdup(test_tmp());
    size_t n = strlen(dir);
    while (n && (dir[n - 1] == '/' || dir[n - 1] == '\\')) dir[--n] = '\0';
    while (n && dir[n - 1] != '/' && dir[n - 1] != '\\') dir[--n] = '\0';
    char *path = util_path_join(dir, name);
    free(dir);
    return path;
}

/* gm.main(args): the exit code of tools/c/build/gen_movelists with these arguments; -1 when it could not start. */
static int run_gen_movelists(const char *const *args, size_t n, char **out)
{
    char *exe = program_path("gen_movelists.exe");
    const char *argv[8];
    size_t argc = 0;
    argv[argc++] = exe;
    for (size_t i = 0; i < n && argc < N_OF(argv); i++) argv[argc++] = args[i];
    ProcResult res;
    char *err = NULL;
    int code = -1;
    if (proc_run(argv, argc, NULL, &res, &err, NULL)) {
        code = res.code;
        if (out) *out = util_xstrdup(res.out ? res.out : "");
        proc_result_free(&res);
    } else {
        fprintf(stderr, "pages_movelists3: cannot run %s: %s\n", exe, err ? err : "");
        if (out) *out = util_xstrdup("");
        free(err);
    }
    free(exe);
    return code;
}

static void build_all(const GenBuildOptions *opts, Built *b)
{
    GenOutputs gen = gen_outputs_under(b->gen_root);
    GenOutputs dmg = gen_outputs_under(b->damage_root);
    b->all_built = true;
    for (int cid = 0; cid < GEN_ALL_CHARS; cid++) {
        GenPages one = {0};
        GenCharPage page;
        char *err = NULL;
        if (!gen_build_page(opts, cid, NULL, NULL, NULL, &page, &err)) {
            fprintf(stderr, "pages_movelists3: build_page %02x failed: %s\n", (unsigned)cid, err ? err : "");
            free(err);
            CHECK(false);
            b->all_built = false;
            break;
        }
        free(err);
        {
            char *jobs = gen_render_jobs(&page);
            StrList lines = util_py_splitlines(jobs, false);
            for (size_t i = 0; i < lines.n; i++) {
                if (!strcmp(lines.v[i], GEN_JOB_MAGIC)) continue;
                if (b->jobs.len) sb_putc(&b->jobs, '\n');
                sb_puts(&b->jobs, lines.v[i]);
            }
            strlist_free(&lines);
            free(jobs);
        }
        if (in_list(PAGES_C, N_OF(PAGES_C), cid) || in_list(PAGES_D, N_OF(PAGES_D), cid) ||
            in_list(PAGES_E, N_OF(PAGES_E), cid))
            b->ml[cid] = gen_render_ml(&page);
        VEC_PUSH(&one, page);
        /* the first write is a full run, the others a --chars run each: the out-root ends equal to a full run's */
        gen_outputs_write_all(&one, &gen, cid != 0);
        if (cid == 0) gen_outputs_write_all(&one, &dmg, true);
        gen_pages_free(&one);
        gen_build_timing_clear_caches();
        move_catalog_src_cache_clear();
        frame_data_cmd_caches_clear();
        rearm_src_cache_clear();
    code_timing_reader_caches_clear();
        code_timing_reader_caches_clear();
    }
    gen_outputs_free(&gen);
    gen_outputs_free(&dmg);
}

/* ---- GeneratorTests and TimerAndAssistTests: --check ---- */

static void check_runs(const Built *b)
{
    /* GeneratorTests.test_check_passes: gm.main(["--out-root", out, "--check"]) == 0 */
    {
        const char *args[] = {"--out-root", b->gen_root, "--check"};
        char *out = NULL;
        CHECK_INT_EQ(run_gen_movelists(args, N_OF(args), &out), 0);
        CHECK(strstr(out, "CHECK PASS 59 characters") != NULL);
        free(out);
    }
    /* GeneratorTests.test_check_detects_damage: the first tab-C-tab of char_00.ml becomes tab-Z-tab */
    {
        char *ml_dir = util_path_join(b->damage_root, "ports/port/dist/movelists");
        char *path = util_path_join(ml_dir, "char_00.ml");
        char *text = util_read_text(path);
        CHECK(text != NULL);
        if (text) {
            char *at = strstr(text, "\tC\t");
            CHECK(at != NULL);
            if (at) at[1] = 'Z';
            CHECK(util_write_text(path, text));
            free(text);
            const char *args[] = {"--chars", "00", "--out-root", b->damage_root, "--check"};
            CHECK_INT_EQ(run_gen_movelists(args, N_OF(args), NULL), 1);
        }
        free(path);
        free(ml_dir);
    }
    /* TimerAndAssistTests.test_check_passes: gm.main(["--check"]) on the repository */
    {
        const char *args[] = {"--out-root", test_root(), "--check"};
        CHECK_INT_EQ(run_gen_movelists(args, N_OF(args), NULL), 0);
    }
}

/* ---- TimerAndAssistTests ---- */

static void test_timers_and_assist_docs(void)
{
    /* test_timer_durations_from_source */
    static const struct {
        int cid;
        const char *macro, *label;
    } want[] = {
        {0x05, "pl05_sp_ouroboros", "Dur:240F"}, {0x07, "pl07_sp_charge", "Dur:480F"},
        {0x39, "pl39_sp_charge", "Dur:480F"},    {0x12, "pl12_sp_field", "Dur:600F"},
        {0x14, "pl14_sp_enou", "Dur:240F"},      {0x1C, "pl1c_sp_drill", "Dur:180F"},
        {0x1D, "pl1d_sp_drill", "Dur:180F"},     {0x31, "pl31_sp_metamor", "Dur:420F"},
        {0x32, "pl32_sp_armor", "Dur:600F"},     {0x13, "pl13_sp_power", "Dur:300F"},
        {0x15, "pl15_sp_bite", "Dur:360F"},      {0x2D, "pl2d_sp_chaos", "Dur:500F"},
        {0x2F, "pl2f_sp_elem_k", "Dur:1152F"},   {0x3A, "pl3a_sp_king", "Dur:600F"},
    };
    for (size_t i = 0; i < N_OF(want); i++) {
        FdTimers d = {0};
        const FdTimerDuration *t = NULL;
        frame_data_extract_timer_durations(test_root(), want[i].cid, &d);
        for (size_t k = 0; k < d.n; k++)
            if (!strcmp(d.v[k].macro, want[i].macro)) t = &d.v[k];
        CHECK(t != NULL);
        if (t) {
            char *label = frame_data_timer_label(t);
            CHECK_STR_EQ(label, want[i].label);
            free(label);
        }
        frame_data_timers_free(&d);
    }
    {
        FdTimers d = {0};
        const FdTimerDuration *rogue = NULL;
        frame_data_extract_timer_durations(test_root(), 0x0A, &d);
        for (size_t k = 0; k < d.n; k++)
            if (!strcmp(d.v[k].macro, "pl0a_sp_drain")) rogue = &d.v[k];
        CHECK(rogue != NULL && rogue->has_frames_max && rogue->frames_max > rogue->frames);
        frame_data_timers_free(&d);
    }

    /* test_assist_table_in_docs */
    {
        char *path = util_path_join(test_root(), "docs/movelists/char_00_ryu.txt");
        char *text = util_read_text(path);
        CHECK(text != NULL);
        CHECK(text && strstr(text, "Slot  | Assist") != NULL);
        CHECK(text && strstr(text, "THC Hyper") != NULL);
        free(text);
        free(path);
    }
}

/* ---- HitstunInitTickTests.test_the_tick_is_added_to_the_animation_duration_only_for_the_dm_zuri_kinds ---- */

static void test_dm_zuri_tick(void)
{
    FdPlDatCharData data0;
    FdI64Map ref_damage = {0}, again = {0};
    char *err = NULL;
    if (frame_data_load_char_binary(test_root(), 0, NULL, &data0, &err) != FD_OK) {
        free(err);
        CHECK(false);
        return;
    }
    frame_data_damage_durations(&data0, &ref_damage);
    /* DM_ZURI_INIT_TICKS ({0: 1, 13: 1}) is private to frame_data_adv.c: the case checks the tick it adds */
    {
        const FdFrames *frs = frame_data_frames(&data0, 7, 0);
        FdTiming t;
        FdAdvantage adv;
        int64_t ref0 = 0, again0 = -1;
        frame_data_compute_sequence_timing(frs->v, frs->n, data0.frame_boxes.v, data0.frame_boxes.n,
                                           FRAME_DATA_HOLD_DUR,
                                           false, &t);
        frame_data_compute_advantage(&t, frame_data_hit(&data0, 0), &ref_damage, 0, false, 0, NULL, 0, NULL, true,
                                     &adv);
        CHECK(frame_data_map_get(&ref_damage, 0, &ref0));
        CHECK(adv.has_hitstun);
        CHECK_INT_EQ(adv.hitstun, ref0 + 1);
        CHECK(!adv.has_reaction);
        frame_data_timing_free(&t);
        /* the table keeps the animation's own length */
        frame_data_damage_durations(&data0, &again);
        CHECK(frame_data_map_get(&again, 0, &again0));
        CHECK_INT_EQ(again0, ref0);
    }
    frame_data_map_free(&again);
    frame_data_map_free(&ref_damage);
    frame_data_free(&data0);
}

/* ---- BusyTimerRowTests.test_a_mark_started_timer_starts_on_the_pass_that_loads_the_marked_frame ---- */

static const char *base_name(const char *path)
{
    const char *a = strrchr(path, '/'), *b = strrchr(path, '\\');
    const char *s = a > b ? a : b;
    return s ? s + 1 : path;
}

static void test_mark_started_timers(void)
{
    char *ov_dir = move_catalog_override_dir(test_root());
    StrList files = util_list_dir(ov_dir, "char_*.json");
    int checked = 0;
    for (size_t fi = 0; fi < files.n; fi++) {
        const char *base = base_name(files.v[fi]);
        int cid = (int)strtol(base + 5, NULL, 16);
        char *path = util_path_join(ov_dir, base);
        char *text = util_read_text(path);
        PyJson *over = text ? pyjson_loads(text, strlen(text), NULL) : NULL;
        const PyJson *moves = over ? pyjson_obj_get(over, "moves") : NULL;
        FdPlDatCharData data;
        bool loaded = false, failed = false;
        size_t n_moves = moves && pyjson_type(moves) == PYJSON_OBJECT ? pyjson_obj_len(moves) : 0;
        for (size_t mi = 0; !failed && mi < n_moves; mi++) {
            const PyJson *measure = pyjson_obj_get(pyjson_obj_val(moves, mi), "measure");
            size_t n_measure = measure && pyjson_type(measure) == PYJSON_OBJECT ? pyjson_obj_len(measure) : 0;
            for (size_t vi = 0; vi < n_measure; vi++) {
                const PyJson *bt = pyjson_obj_get(pyjson_obj_val(measure, vi), "busy_timer");
                const char *state = str_at(bt, "state");
                const PyJson *from = bt ? pyjson_obj_get(bt, "from") : NULL;
                if (!state || !*state || !from || pyjson_type(from) != PYJSON_INT || !pyjson_get_int(from)) continue;
                if (!loaded) {
                    char *err = NULL;
                    loaded = frame_data_load_char_binary(test_root(), cid, NULL, &data, &err) == FD_OK;
                    free(err);
                    CHECK(loaded);
                    if (!loaded) {
                        failed = true;
                        break;
                    }
                }
                StrList ga = util_py_split(state, ":");
                int64_t g = ga.n > 0 ? strtoll(ga.v[0], NULL, 10) : 0, a = ga.n > 1 ? strtoll(ga.v[1], NULL, 10) : 0;
                strlist_free(&ga);
                const FdFrames *frames = frame_data_frames(&data, g, a);
                int64_t t = 0, want = pyjson_get_int(from);
                bool found = false;
                for (size_t k = 0; k < frames->n; k++) {
                    if (frames->v[k].ftype && t == want) found = true;
                    t += frames->v[k].ctr;
                }
                if (!found)
                    fprintf(stderr, "pages_movelists3: %02x %s %s from %lld\n", (unsigned)cid,
                            pyjson_obj_key(moves, mi),
                            pyjson_obj_key(measure, vi), (long long)want);
                CHECK(found);
                checked++;
            }
        }
        if (loaded) frame_data_free(&data);
        pyjson_free(over);
        free(text);
        free(path);
    }
    CHECK(checked >= 7);
    strlist_free(&files);
    free(ov_dir);
}

/* ---- the catalog: BusyTimerRowTests, HitRowFromTablesOrAnimationTests, CommandGrabFreezeTests ---- */

static McCatalog *catalog(int cid)
{
    char *ov_dir = move_catalog_override_dir(test_root());
    char *err = NULL;
    McCatalog *cat = move_catalog_build_catalog(test_root(), cid, NULL, true, NULL, ov_dir, &err);
    free(ov_dir);
    free(err);
    CHECK(cat != NULL);
    return cat;
}

static const McMove *by_key(const McCatalog *cat, const char *key)
{
    const McMove *m = cat ? move_catalog_catalog_move_by_key(cat, key) : NULL;
    if (!m) fprintf(stderr, "pages_movelists3: no move %s\n", key);
    CHECK(m != NULL);
    return m;
}

static void test_catalog_marks(void)
{
    /* BusyTimerRowTests.test_the_catalog_marks_the_moves_that_call_the_flash */
    {
        McCatalog *cat = catalog(0x01);
        const McMove *iron = by_key(cat, "sp_iron"), *lariat = by_key(cat, "sp_lariat");
        CHECK(iron && iron->super_freeze);
        CHECK(lariat && !lariat->super_freeze);
        move_catalog_catalog_free(cat);
    }
    /* HitRowFromTablesOrAnimationTests.test_the_catalog_flags_the_move_that_takes_its_row_from_the_mark */
    {
        McCatalog *danku = catalog(0x23);
        const McMove *a = by_key(danku, "sp_danku"), *b = by_key(danku, "sp_jdanku"), *c = by_key(danku, "sp_zenten");
        CHECK(a && a->hit_from_mark);
        CHECK(b && b->hit_from_mark);
        CHECK(c && !c->hit_from_mark);
        move_catalog_catalog_free(danku);
        McCatalog *titan = catalog(0x36);
        const McMove *t = by_key(titan, "sp_titan");
        int64_t hit = -1;
        CHECK(t && !t->hit_from_mark);
        CHECK(t && move_catalog_move_primary_hit(t, "LP", MC_NONE, &hit));
        CHECK_INT_EQ(hit, 48);
        move_catalog_catalog_free(titan);
    }
    /* CommandGrabFreezeTests.test_the_catalog_does_not_mark_the_grabs */
    {
        static const struct {
            int cid;
            const char *key;
        } grabs[] = {{0x22, "sp_shungoku"}, {0x0A, "sp_shungoku"}, {0x1E, "sp_shungoku"}, {0x25, "sp_strike"}};
        for (size_t i = 0; i < N_OF(grabs); i++) {
            McCatalog *cat = catalog(grabs[i].cid);
            const McMove *m = by_key(cat, grabs[i].key);
            CHECK(m && !m->super_freeze);
            if (grabs[i].cid == 0x22) {
                /* a hyper that only flashes still carries it */
                const McMove *dark = by_key(cat, "sp_dark");
                CHECK(dark && dark->super_freeze);
            }
            move_catalog_catalog_free(cat);
        }
    }
    /* HitRowFromTablesOrAnimationTests.test_the_override_files_load_and_save_unchanged */
    {
        static const int cids[] = {0x23, 0x36, 0x1C};
        char *ov_dir = move_catalog_override_dir(test_root());
        for (size_t i = 0; i < N_OF(cids); i++) {
            char *path = move_catalog_override_path(ov_dir, cids[i]);
            char *text = util_read_text(path);
            PyJson *data = move_catalog_load_overrides(ov_dir, cids[i]);
            char *dumped = move_catalog_dump_overrides(data);
            CHECK(text != NULL);
            if (text) CHECK_STR_EQ(text, dumped);
            free(dumped);
            pyjson_free(data);
            free(text);
            free(path);
        }
        free(ov_dir);
    }
}

/* ---- StarterPageTests.test_invuln_label_format ---- */

static void test_invuln_label(void)
{
    static const FdSpan one[] = {{1, 13}}, two[] = {{1, 7}, {12, 20}}, five[] = {{5, 5}};
    char *s;
    s = frame_data_invuln_label(one, N_OF(one));
    CHECK_STR_EQ(s, "Invuln:1-13F");
    free(s);
    s = frame_data_invuln_label(two, N_OF(two));
    CHECK_STR_EQ(s, "Invuln:1-7F;12-20F");
    free(s);
    s = frame_data_invuln_label(five, N_OF(five));
    CHECK_STR_EQ(s, "Invuln:5F");
    free(s);
    s = frame_data_invuln_label(NULL, 0);
    CHECK_STR_EQ(s, "");
    free(s);
}

/* ---- the jobs of every page: StarterPageTests and FullPageBatchCTests ---- */

static void test_jobs(const Built *b)
{
    const char *all = b->jobs.s ? b->jobs.s : "";
    StrList jobs = util_py_splitlines(all, false);
    /* StarterPageTests.test_overrides_make_skipped_moves_measurable */
    static const char *const keys[] = {"sp_fire:LP", "sp_corridor:LP", "sp_strike:*",
                                       "sp_sword:*", "sp_disrupt:LP",  "sp_explosion:*"};
    for (size_t k = 0; k < N_OF(keys); k++) {
        char prefix[64];
        size_t rows = 0;
        bool measured = false;
        snprintf(prefix, sizeof prefix, "JOB\t%s\t", keys[k]);
        for (size_t i = 0; i < jobs.n; i++) {
            if (!util_startswith(jobs.v[i], prefix)) continue;
            rows++;
            size_t n = strlen(jobs.v[i]);
            if (!(n >= 4 && !strcmp(jobs.v[i] + n - 4, "skip"))) measured = true;
        }
        if (!rows || !measured) fprintf(stderr, "pages_movelists3: %s rows %zu\n", keys[k], rows);
        CHECK(rows > 0);
        CHECK(measured);
    }
    /* FullPageBatchCTests.test_button_guard_never_doubles_a_pair: the scan of the jobs */
    static const char *const bad[] = {"PLP", "KLK", "KKK", "PPP"};
    for (size_t k = 0; k < N_OF(bad); k++) CHECK(strstr(all, bad[k]) == NULL);
    strlist_free(&jobs);
}

/* ---- FullPageBatchC/D/E: the names on the pages ---- */

static bool names_have_prefix(const Rows *rows, const char *prefix)
{
    for (size_t i = 0; i < rows->n; i++)
        if (util_startswith(field(&rows->v[i], 2), prefix)) return true;
    return false;
}

static bool names_have(const Rows *rows, const char *name)
{
    for (size_t i = 0; i < rows->n; i++)
        if (!strcmp(field(&rows->v[i], 2), name)) return true;
    return false;
}

static bool row_with(const Rows *rows, const char *command, const char *name)
{
    for (size_t i = 0; i < rows->n; i++)
        if (!strcmp(field(&rows->v[i], 3), command) && !strcmp(field(&rows->v[i], 2), name)) return true;
    return false;
}

/* _check_special_names(test, char_id, names) */
static void check_special_names(int cid, const Rows *rows, const PyJson *over)
{
    McCatalog *cat = catalog(cid);
    const PyJson *moves = over ? pyjson_obj_get(over, "moves") : NULL;
    for (size_t i = 0; cat && moves && pyjson_type(moves) == PYJSON_OBJECT && i < pyjson_obj_len(moves); i++) {
        const char *key = pyjson_obj_key(moves, i);
        const char *name = str_at(pyjson_obj_val(moves, i), "name");
        if (!name || !*name) continue;
        bool has_row = names_have_prefix(rows, name);
        const McMove *m = move_catalog_catalog_move_by_key(cat, key);
        bool want = !(m && (!m->command || !*m->command));
        if (has_row != want)
            fprintf(stderr, "pages_movelists3: %02x %s %s row %d\n", (unsigned)cid, key, name, has_row);
        CHECK(has_row == want);
    }
    move_catalog_catalog_free(cat);
}

/* every (command, name) of over[key] is a row with that input and that name */
static void check_named_commands(int cid, const Rows *rows, const PyJson *over, const char *key)
{
    const PyJson *names = over ? pyjson_obj_get(over, key) : NULL;
    for (size_t i = 0; names && pyjson_type(names) == PYJSON_OBJECT && i < pyjson_obj_len(names); i++) {
        const char *command = pyjson_obj_key(names, i);
        const char *name = pyjson_get_str(pyjson_obj_val(names, i));
        bool ok = row_with(rows, command, name);
        if (!ok) fprintf(stderr, "pages_movelists3: %02x %s %s %s\n", (unsigned)cid, key, command, name);
        CHECK(ok);
    }
}

static void check_no_air_name(int cid, const Rows *rows)
{
    for (size_t i = 0; i < rows->n; i++) {
        if (strcmp(field(&rows->v[i], 1), "CMD")) continue;
        bool ok = strstr(field(&rows->v[i], 2), " in the air") == NULL;
        if (!ok) fprintf(stderr, "pages_movelists3: %02x %s\n", (unsigned)cid, field(&rows->v[i], 2));
        CHECK(ok);
    }
}

static void test_page_names(const Built *b)
{
    char *ov_dir = move_catalog_override_dir(test_root());
    for (int batch = 0; batch < 3; batch++) {
        const int *pages = batch == 0 ? PAGES_C : batch == 1 ? PAGES_D : PAGES_E;
        size_t n = batch == 0 ? N_OF(PAGES_C) : batch == 1 ? N_OF(PAGES_D) : N_OF(PAGES_E);
        for (size_t pi = 0; pi < n; pi++) {
            int cid = pages[pi];
            Rows rows = move_rows(b->ml[cid]);
            PyJson *over = move_catalog_load_overrides(ov_dir, cid);
            /* test_pages_name_their_specials (C, D and E) */
            check_special_names(cid, &rows, over);
            move_catalog_src_cache_clear();
            if (batch == 2) {
                const PyJson *cns = pyjson_obj_get(over, "command_normals");
                for (size_t i = 0; cns && pyjson_type(cns) == PYJSON_ARRAY && i < pyjson_arr_len(cns); i++) {
                    const char *name = str_at(pyjson_arr_get(cns, i), "name");
                    CHECK(name && names_have(&rows, name));
                }
            }
            /* C: test_command_names_and_combo_name; D and E: test_command_and_throw_names_reach_the_pages */
            check_named_commands(cid, &rows, over, "command_names");
            if (batch == 1) check_named_commands(cid, &rows, over, "throw_names");
            if (batch >= 1) check_no_air_name(cid, &rows);
            if (batch == 2) {
                /* the throw half: a row with that input carries the name (on the built pages, not the installed
                 * ones) */
                const PyJson *throws = pyjson_obj_get(over, "throw_names");
                for (size_t i = 0; throws && pyjson_type(throws) == PYJSON_OBJECT && i < pyjson_obj_len(throws); i++) {
                    const char *command = pyjson_obj_key(throws, i);
                    const char *name = pyjson_get_str(pyjson_obj_val(throws, i));
                    for (size_t r = 0; r < rows.n; r++)
                        if (!strcmp(field(&rows.v[r], 3), command)) CHECK_STR_EQ(field(&rows.v[r], 2), name);
                }
            }
            pyjson_free(over);
            rows_free(&rows);
        }
    }
    /* C: "Plasma Combo" */
    {
        PyJson *over = move_catalog_load_overrides(ov_dir, 0x12);
        Rows rows = move_rows(b->ml[0x12]);
        const char *combo = str_at(over, "combo_name");
        CHECK(combo && !strcmp(combo, "Plasma Combo"));
        CHECK(names_have_prefix(&rows, "Plasma Combo"));
        rows_free(&rows);
        pyjson_free(over);
    }
    free(ov_dir);
}

/* ---- FullPageBatchCTests.test_harness_source_has_the_fixes ---- */

static void test_harness_source(void)
{
    char *path = util_path_join(test_root(), "ports/port/training/training_measure.c");
    char *src = util_read_text(path);
    static const char *const want[] = {"TM_PASS_FRAMES_BUSY 600", "non_attack ? TM_PASS_FRAMES_BUSY : TM_PASS_FRAMES",
                                       "digits[i] == digits[i + 1]", "JVS_START | JVS_B4"};
    CHECK(src != NULL);
    for (size_t i = 0; src && i < N_OF(want); i++) CHECK(strstr(src, want[i]) != NULL);
    free(src);
    free(path);
}

/* ---- the measured results: FullPageBatchETests and FormMoveRowTests ---- */

/* the RES lines of tools/movelist_measured, each split on tabs and padded with 11 empty fields */
static Rows measured_rows(void)
{
    char *dir = util_path_join(test_root(), "tools/movelist_measured");
    GenCharIds ids = gen_outputs_char_files(dir, ".txt");
    Rows rows = {0};
    for (size_t i = 0; i < ids.n; i++) {
        char *path = gen_outputs_char_file(dir, ids.v[i], ".txt");
        char *text = util_read_text(path);
        StrList lines = util_py_splitlines(text ? text : "", false);
        for (size_t k = 0; k < lines.n; k++) {
            if (!util_startswith(lines.v[k], "RES\t")) continue;
            StrList f = util_py_split(lines.v[k], "\t");
            for (int pad = 0; pad < 11; pad++) strlist_push(&f, "");
            VEC_PUSH(&rows, f);
        }
        strlist_free(&lines);
        free(text);
        free(path);
    }
    VEC_FREE(&ids);
    free(dir);
    return rows;
}

static char *join_key(const char *a, const char *b)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%s\t%s", a, b);
    return sb_take(&sb);
}

/* the (char, key) of the tracked air chain jobs: MP or MK in the buttons, air: or air_fwd: in the setup */
static void air_chain_jobs(StrMap *air_chain)
{
    char *dir = util_path_join(test_root(), "tools/movelist_measure_jobs");
    GenCharIds ids = gen_outputs_char_files(dir, ".txt");
    char *cur = util_xstrdup("");
    for (size_t i = 0; i < ids.n; i++) {
        char *path = gen_outputs_char_file(dir, ids.v[i], ".txt");
        char *text = util_read_text(path);
        StrList lines = util_py_splitlines(text ? text : "", false);
        for (size_t k = 0; k < lines.n; k++) {
            StrList f = util_py_split(lines.v[k], "\t");
            if (f.n > 1 && !strcmp(f.v[0], "CHAR")) {
                free(cur);
                cur = util_xstrdup(f.v[1]);
            } else if (f.n > 5 && !strcmp(f.v[0], "JOB") && (strstr(f.v[3], "MP") || strstr(f.v[3], "MK")) &&
                       (strstr(f.v[5], "air:") || strstr(f.v[5], "air_fwd:"))) {
                char *key = join_key(cur, f.v[1]);
                smap_set(air_chain, key, smap_val_i(1));
                free(key);
            }
            strlist_free(&f);
        }
        strlist_free(&lines);
        free(text);
        free(path);
    }
    free(cur);
    VEC_FREE(&ids);
    free(dir);
}

static void test_measured(void)
{
    Rows rows = measured_rows();

    /* FullPageBatchETests.test_measured_file_has_only_the_abyss_unselectable */
    {
        bool seen[256] = {false};
        size_t bad = 0, not_started = 0;
        bool shungoku = false;
        for (size_t i = 0; i < rows.n; i++) {
            const StrList *f = &rows.v[i];
            int cid = (int)strtol(f->v[1], NULL, 16);
            if (cid >= 0 && cid < 256) seen[cid] = true;
            bool no_attack = !strcmp(f->v[3], "NO_ATTACK");
            if (no_attack && has_tok(f->v[10], "hyper_not_started")) {
                not_started++;
                if (!strcmp(f->v[1], "22") && !strcmp(f->v[2], "sp_shungoku:*")) shungoku = true;
            } else if (no_attack || !strcmp(f->v[3], "TIMEOUT")) {
                fprintf(stderr, "pages_movelists3: measured %s %s %s\n", f->v[1], f->v[2], f->v[3]);
                bad++;
            }
            if (!strcmp(f->v[3], "UNSELECTABLE") && !(cid == 0x18 || cid == 0x19 || cid == 0x1A)) {
                fprintf(stderr, "pages_movelists3: measured %s %s %s\n", f->v[1], f->v[2], f->v[3]);
                bad++;
            }
        }
        for (int cid = 0; cid < 256; cid++) CHECK(seen[cid] == (cid < GEN_ALL_CHARS));
        CHECK_INT_EQ((int64_t)bad, 0);
        CHECK_INT_EQ((int64_t)not_started, 1);
        CHECK(shungoku);
    }

    /* FormMoveRowTests.test_no_chained_normal_is_marked_as_lasting_until_the_landing */
    {
        size_t bad = 0;
        for (size_t i = 0; i < rows.n; i++)
            if (has_tok(rows.v[i].v[10], "until_land") && has_tok(rows.v[i].v[10], "chain")) bad++;
        CHECK_INT_EQ((int64_t)bad, 0);
    }
    /* FormMoveRowTests.test_no_measured_chain_row_is_an_unproven_pass */
    {
        size_t bad = 0;
        for (size_t i = 0; i < rows.n; i++) {
            const StrList *f = &rows.v[i];
            if (!strcmp(f->v[3], "OK") && has_tok(f->v[10], "chain") &&
                (!strcmp(f->v[4], "0") || !strcmp(f->v[4], "-")) &&
                !strcmp(f->v[8], "-") && !strcmp(f->v[9], "-"))
                bad++;
        }
        CHECK_INT_EQ((int64_t)bad, 0);
    }
    /* FormMoveRowTests.test_an_air_chain_row_is_ok_only_with_a_measured_column */
    {
        StrMap air_chain;
        smap_init(&air_chain);
        air_chain_jobs(&air_chain);
        size_t n = 0, bad1 = 0, bad2 = 0;
        bool unproven = false;
        for (size_t i = 0; i < rows.n; i++) {
            const StrList *f = &rows.v[i];
            char *key = join_key(f->v[1], f->v[2]);
            bool in = smap_get(&air_chain, key, NULL);
            free(key);
            if (!in) continue;
            n++;
            if (!strcmp(f->v[3], "OK") && !strcmp(f->v[8], "-") && !strcmp(f->v[9], "-")) bad1++;
            if (!strcmp(f->v[3], "OK") && (!strcmp(f->v[4], "0") || !strcmp(f->v[4], "-")) &&
                !has_tok(f->v[10], "keep_st"))
                bad2++;
            if (!strcmp(f->v[3], "RANGE_UNPROVEN") && util_startswith(f->v[10], "chain_not_air")) unproven = true;
        }
        CHECK(n > 50);
        CHECK_INT_EQ((int64_t)bad1, 0);
        CHECK_INT_EQ((int64_t)bad2, 0);
        CHECK(unproven);
        smap_free(&air_chain);
    }
    rows_free(&rows);
}

/* ---- CommandRowTests: the docs pages and the job files of the out-root tp3_gen ---- */

typedef struct {
    GenOutputs outs;
    StrList jobs; /* gm.read_jobs(outs.jobs).splitlines() */
} CommandRows;

/* self.text(char_id): the first docs file char_XX_*.txt */
static char *page_text(const CommandRows *c, int cid)
{
    char pattern[32];
    snprintf(pattern, sizeof pattern, "char_%02x_*.txt", (unsigned)cid);
    StrList names = util_list_dir(c->outs.docs_dir, pattern);
    char *text = NULL;
    if (names.n) {
        char *path = util_path_join(c->outs.docs_dir, names.v[0]);
        text = util_read_text(path);
        free(path);
    }
    if (!text) fprintf(stderr, "pages_movelists3: no page %s\n", pattern);
    CHECK(text != NULL);
    strlist_free(&names);
    return text ? text : util_xstrdup("");
}

/* gm.read_jobs(folder): the header once, then each file's lines after its header, in id order */
static StrList read_jobs(const char *folder)
{
    StrList out = {0};
    strlist_push(&out, GEN_JOB_MAGIC);
    GenCharIds ids = gen_outputs_char_files(folder, ".txt");
    for (size_t i = 0; i < ids.n; i++) {
        char *path = gen_outputs_char_file(folder, ids.v[i], ".txt");
        char *text = util_read_text(path);
        StrList lines = util_py_splitlines(text ? text : "", false);
        char *head = lines.n ? util_py_strip(lines.v[0]) : util_xstrdup("");
        CHECK_STR_EQ(head, GEN_JOB_MAGIC);
        for (size_t k = 1; k < lines.n; k++) strlist_push(&out, lines.v[k]);
        free(head);
        strlist_free(&lines);
        free(text);
        free(path);
    }
    CHECK(ids.n > 0);
    VEC_FREE(&ids);
    return out;
}

static void contains(const char *text, const char *s, int cid)
{
    bool ok = strstr(text, s) != NULL;
    if (!ok) fprintf(stderr, "pages_movelists3: %02x has no %s\n", (unsigned)cid, s);
    CHECK(ok);
}

static void test_command_rows(const Built *b)
{
    CommandRows cr;
    const CommandRows *c = &cr;
    cr.outs = gen_outputs_under(b->gen_root);
    cr.jobs = read_jobs(cr.outs.jobs);
    /* test_rows_in_pages */
    {
        static const struct {
            int cid;
            const char *want[6];
        } pages[] = {
            {0x2E, {"j.8HP", NULL}},
            {0x1E, {"6+HK", "LP, LP, 6, LK, HP", NULL}},
            {0x12, {"Byakkou Hou", "LP, HP, 4, LK, HK", "4+LP", "4+HP", "4HP, LP, HP, LK, HP", NULL}},
            {0x01, {"4+LP", "j.2HP", "3+HK", "360+P", NULL}},
            {0x02, {"[4]6+LP", "[2]8+LK", NULL}},
        };
        for (size_t i = 0; i < N_OF(pages); i++) {
            char *text = page_text(c, pages[i].cid);
            for (size_t k = 0; pages[i].want[k]; k++) contains(text, pages[i].want[k], pages[i].cid);
            free(text);
        }
    }
    /* test_no_720_rotation_exists */
    {
        char *text = page_text(c, 0x01);
        CHECK(strstr(text, "720") == NULL);
        free(text);
    }
    /* test_jobs_for_air_and_charge_moves */
    {
        bool air = false, back = false, down = false;
        for (size_t i = 0; i < c->jobs.n; i++) {
            const char *j = c->jobs.v[i];
            if (util_startswith(j, "JOB\tcmd_j_8hp\tCMD\tj.8HP\t") && util_endswith(j, "close,air:12")) air = true;
            if (strstr(j, "\t[4]6+LP\t") && strstr(j, "charge_back")) back = true;
            if (strstr(j, "\t[2]8+LK\t") && strstr(j, "charge_down")) down = true;
        }
        CHECK(air);
        CHECK(back);
        CHECK(down);
    }
    /* test_target_combos_and_unmeasurable_throws_are_skipped */
    for (size_t i = 0; i < c->jobs.n; i++) {
        StrList f = util_py_split(c->jobs.v[i], "\t");
        if (f.n > 1 && (util_startswith(f.v[1], "combo_") || util_startswith(f.v[1], "throw_"))) {
            bool ok = !strcmp(f.v[f.n - 1], "skip");
            if (!ok) fprintf(stderr, "pages_movelists3: not skipped: %s\n", c->jobs.v[i]);
            CHECK(ok);
        }
        strlist_free(&f);
    }
    /* test_non_attack_specials_are_measured */
    {
        static const char *const prefixes[] = {"JOB\tsp_warp:", "JOB\tsp_ashura:"};
        for (size_t p = 0; p < N_OF(prefixes); p++) {
            size_t rows = 0;
            for (size_t i = 0; i < c->jobs.n; i++) {
                const char *j = c->jobs.v[i];
                if (!util_startswith(j, prefixes[p])) continue;
                rows++;
                bool ok = util_endswith(j, ",non_attack") && strstr(j, "\tnone\t") != NULL;
                if (!ok) fprintf(stderr, "pages_movelists3: %s\n", j);
                CHECK(ok);
            }
            if (!rows) fprintf(stderr, "pages_movelists3: no job %s\n", prefixes[p] + 4);
            CHECK(rows > 0);
        }
        char *text = page_text(c, 0x05);
        contains(text, "Warp (Teleport)", 0x05);
        free(text);
    }
    strlist_free(&cr.jobs);
    gen_outputs_free(&cr.outs);
}

void suite_pages_movelists3(void)
{
    FdPlDatCharData ryu;
    FdI64Map ref_damage = {0};
    BounceVec bounce = {0};
    GenBuildOptions opts = {0};
    Built b;
    char *err = NULL;

    calc_root_set(test_root());
    gen_build_set_src_root(test_root());
    gen_build_set_routine_run(true);

    test_timers_and_assist_docs();
    test_dm_zuri_tick();
    test_mark_started_timers();
    test_catalog_marks();
    test_invuln_label();
    test_harness_source();
    test_measured();
    move_catalog_src_cache_clear();
    frame_data_clear_source_caches();
    code_timing_reader_caches_clear();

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

    memset(&b, 0, sizeof b);
    sb_init(&b.jobs);
    b.gen_root = util_path_join(test_tmp(), "tp3_gen");
    b.damage_root = util_path_join(test_tmp(), "tp3_damage");
    build_all(&opts, &b);
    if (b.all_built) {
        check_runs(&b);
        test_jobs(&b);
        test_page_names(&b);
        test_command_rows(&b);
    }

    for (int i = 0; i < GEN_ALL_CHARS; i++) free(b.ml[i]);
    sb_free(&b.jobs);
    free(b.gen_root);
    free(b.damage_root);
    gen_build_timing_clear_caches();
    move_catalog_src_cache_clear();
    frame_data_cmd_caches_clear();
    frame_data_clear_source_caches();
    rearm_src_cache_clear();
    code_timing_reader_caches_clear();
    for (size_t i = 0; i < bounce.n; i++) free(bounce.v[i].comment);
    VEC_FREE(&bounce);
    frame_data_map_free(&ref_damage);
}
