/* Page and variant tests from tools/move_editor/test_form_pages.py and tools/move_editor/test_dhalsim_variants.py.
 *
 * Covers:
 *   - test_form_pages.py: SubsetWriteTests (SakuraPageTests is already in test_gen_build.c; EditorMoveFormTests is editor-only)
 *   - test_dhalsim_variants.py: DhalsimVariantsTests (all 4 tests, including state_groups_build_move_tree) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_data.h"
#include "calc_core.h"
#include "frame_data.h"
#include "frame_data_cmd.h"
#include "gen_build.h"
#include "gen_build_timing.h"
#include "gen_page.h"
#include "move_catalog.h"
#include "pyjson.h"
#include "rearm.h"
#include "state_groups.h"
#include "test.h"
#include "throw_states.h"
#include "util.h"

void suite_pages_forms(void);

#define N_OF(a) (sizeof(a) / sizeof((a)[0]))

static void replace_s(char **dst, const char *s)
{
    char *c = util_xstrdup(s);
    free(*dst);
    *dst = c;
}

static GenCharPage make_stub_page(int64_t cid, const char *src)
{
    char name[32], mname[32], mid[32];
    GenCharPage page;
    GenRow row;

    snprintf(name, sizeof name, "Char %02x", (unsigned)(cid & 0xFF));
    snprintf(mname, sizeof mname, "Move %lld", (long long)cid);
    snprintf(mid, sizeof mid, "sp_x%lld:*", (long long)cid);
    page = gen_page_new(cid, name);
    row = gen_row_new("SPEC", mname, "236+P");
    replace_s(&row.src, src);
    replace_s(&row.move_id, mid);
    replace_s(&row.setup, "close");
    replace_s(&row.guard, "auto");
    VEC_PUSH(&page.rows, row);
    return page;
}

static char *read_all_jobs(const char *jobs_dir)
{
    GenCharIds ids = gen_outputs_char_files(jobs_dir, ".txt");
    StrBuf sb;
    sb_init(&sb);
    sb_puts(&sb, GEN_JOB_MAGIC "\n");
    for (size_t i = 0; i < ids.n; i++) {
        char *path = gen_outputs_char_file(jobs_dir, ids.v[i], ".txt");
        char *text = util_read_text(path);
        const char *p = text;
        free(path);
        if (!text) continue;
        while (*p) {
            const char *nl = strchr(p, '\n');
            size_t len = nl ? (size_t)(nl - p) : strlen(p);
            if (!(len == strlen(GEN_JOB_MAGIC) && !memcmp(p, GEN_JOB_MAGIC, len))) {
                sb_putn(&sb, p, len);
                sb_putc(&sb, '\n');
            }
            p = nl ? nl + 1 : p + len;
        }
        free(text);
    }
    VEC_FREE(&ids);
    return sb_take(&sb);
}

/* text.splitlines(), without the line ends. */
static StrList split_lines(const char *text)
{
    StrList lines = {0};
    const char *p = text;
    while (p && *p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        size_t keep = len && p[len - 1] == '\r' ? len - 1 : len;
        char *line = util_xstrndup(p, keep);
        strlist_push(&lines, line);
        free(line);
        p = nl ? nl + 1 : p + len;
    }
    return lines;
}

static bool has_line(const StrList *lines, const char *want)
{
    for (size_t i = 0; i < lines->n; i++)
        if (!strcmp(lines->v[i], want)) return true;
    return false;
}

/* ---- test_form_pages.py: SubsetWriteTests ---- */

static void test_subset_write_jobs_index_and_mismatches(void)
{
    char *dir = util_path_join(test_tmp(), "tp_subset_write");
    GenOutputs outs = gen_outputs_under(dir);
    GenPages pages = {0};
    char *full_jobs, *after_jobs, *index_path, *index_text;

    VEC_PUSH(&pages, make_stub_page(0x00, "C"));
    VEC_PUSH(&pages, make_stub_page(0x05, "C"));
    VEC_PUSH(&pages, make_stub_page(0x22, "C"));
    gen_outputs_write_all(&pages, &outs, false);
    gen_pages_free(&pages);

    full_jobs = read_all_jobs(outs.jobs);

    {
        GenPages sub = {0};
        VEC_PUSH(&sub, make_stub_page(0x22, "M"));
        gen_outputs_write_all(&sub, &outs, true);
        gen_pages_free(&sub);
    }
    after_jobs = read_all_jobs(outs.jobs);
    CHECK_STR_EQ(after_jobs, full_jobs);
    free(full_jobs);
    free(after_jobs);

    index_path = util_path_join(outs.docs_dir, "INDEX.md");
    index_text = util_read_text(index_path);
    free(index_path);
    CHECK(index_text != NULL);
    if (index_text) {
        StrList rows = {0};
        const char *p = index_text;
        while (*p) {
            const char *nl = strchr(p, '\n');
            size_t len = nl ? (size_t)(nl - p) : strlen(p);
            if (len >= 4 && !memcmp(p, "| ", 2)) {
                char buf[5];
                memcpy(buf, p, 4);
                buf[4] = '\0';
                strlist_push(&rows, buf);
            }
            p = nl ? nl + 1 : p + len;
        }
        CHECK_INT_EQ((int64_t)rows.n, 4);
        if (rows.n == 4) {
            CHECK_STR_EQ(rows.v[1], "| 00");
            CHECK_STR_EQ(rows.v[2], "| 05");
            CHECK_STR_EQ(rows.v[3], "| 22");
        }
        strlist_free(&rows);
        CHECK(strstr(index_text, "| 22 | [Char 22](char_22_char_22.txt) | auto | 1 | 1 | 0 |") != NULL);
        free(index_text);
    }

    /* a changed page of one character leaves the others' blocks alone */
    {
        GenPages sub = {0};
        GenCharPage p22 = make_stub_page(0x22, "C");
        GenRow extra = gen_row_new("SPEC", "More", "214+K");
        char *jobs2;
        replace_s(&extra.move_id, "sp_y:*");
        replace_s(&extra.setup, "close");
        replace_s(&extra.guard, "auto");
        VEC_PUSH(&p22.rows, extra);
        VEC_PUSH(&sub, p22);
        gen_outputs_write_all(&sub, &outs, true);
        gen_pages_free(&sub);

        jobs2 = read_all_jobs(outs.jobs);
        {
            static const char *const want_chars[] = {"CHAR\t00\tChar 00", "CHAR\t05\tChar 05", "CHAR\t22\tChar 22"};
            StrList lines = split_lines(jobs2);
            StrList chars = {0};
            for (size_t i = 0; i < lines.n; i++)
                if (util_startswith(lines.v[i], "CHAR")) strlist_push(&chars, lines.v[i]);
            CHECK_INT_EQ((int64_t)chars.n, (int64_t)N_OF(want_chars));
            for (size_t i = 0; i < chars.n && i < N_OF(want_chars); i++) CHECK_STR_EQ(chars.v[i], want_chars[i]);
            CHECK(has_line(&lines, "JOB\tsp_x5:*\tSPEC\t236+P\tauto\tclose"));
            CHECK(has_line(&lines, "JOB\tsp_y:*\tSPEC\t214+K\tauto\tclose"));
            strlist_free(&chars);
            strlist_free(&lines);
        }
        free(jobs2);
    }

    /* test_merge_mismatches */
    {
        const char *old_s =
            "[{\"char\":\"00\",\"move_id\":\"a\"},{\"char\":\"22\",\"move_id\":\"old\"},{\"char\":\"30\",\"move_id\":\"b\"}]";
        const char *upd_s = "[{\"char\":\"22\",\"move_id\":\"new\"}]";
        const char *upd2_s = "[{\"char\":\"22\",\"move_id\":\"n\"}]";
        PyJson *old_j = pyjson_loads(old_s, strlen(old_s), NULL);
        PyJson *upd_j = pyjson_loads(upd_s, strlen(upd_s), NULL);
        PyJson *upd2_j = pyjson_loads(upd2_s, strlen(upd2_s), NULL);
        PyJson *empty_j = pyjson_new_array();
        PyJson *got, *got2;
        GenCharIds c22 = {0};

        VEC_PUSH(&c22, 0x22);
        got = gen_merge_mismatches(upd_j, old_j, &c22);
        CHECK(got && pyjson_type(got) == PYJSON_ARRAY && pyjson_arr_len(got) == 3);
        if (got && pyjson_arr_len(got) == 3) {
            CHECK_STR_EQ(pyjson_get_str(pyjson_obj_get(pyjson_arr_get(got, 0), "move_id")), "a");
            CHECK_STR_EQ(pyjson_get_str(pyjson_obj_get(pyjson_arr_get(got, 1), "move_id")), "new");
            CHECK_STR_EQ(pyjson_get_str(pyjson_obj_get(pyjson_arr_get(got, 2), "move_id")), "b");
        }
        got2 = gen_merge_mismatches(upd2_j, empty_j, &c22);
        CHECK(got2 && pyjson_equal(got2, upd2_j));
        pyjson_free(got);
        pyjson_free(got2);
        pyjson_free(old_j);
        pyjson_free(upd_j);
        pyjson_free(upd2_j);
        pyjson_free(empty_j);
        VEC_FREE(&c22);
    }

    gen_outputs_free(&outs);
    free(dir);
}

/* ---- test_dhalsim_variants.py: DhalsimVariantsTests ---- */
/* The editor tree case builds each EditorMove from a page row as editor_data._from_row does (category, label, input,
 * move_id, states, atck_no, catalog_key, form: the fields state_groups reads). */

static bool contains_ci(const char *hay, const char *needle)
{
    size_t nlen = strlen(needle);
    if (!hay) return false;
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i]) {
            char a = p[i], b = needle[i];
            if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
            if (a != b) break;
            i++;
        }
        if (i == nlen) return true;
    }
    return false;
}

/* str(row.recipe.get(key) or ""): the recipe's string at key, else "". */
static const char *recipe_str(const GenRow *r, const char *key)
{
    const PyJson *v = r->recipe ? pyjson_obj_get(r->recipe, key) : NULL;
    return v && pyjson_type(v) == PYJSON_STRING ? pyjson_get_str(v) : "";
}

/* editor_data._category(row): the recipe's kind first, then the section, "Command Normals" by default. */
static const char *editor_category(const GenRow *r)
{
    static const char *const kinds[][2] = {
        {"norm", "Normals"},  {"cmd", "Command Normals"},  {"combo", "Target Combos"}, {"throw", "Throws"},
        {"spec", "Specials"}, {"followup", "Follow-ups"}, {"hyper", "Hypers"},
    };
    static const char *const secs[][2] = {
        {"NORM", "Normals"}, {"CMD", "Command Normals"}, {"SPEC", "Specials"}, {"HYPER", "Hypers"},
    };
    const char *kind = recipe_str(r, "kind");
    for (size_t i = 0; i < N_OF(kinds); i++)
        if (!strcmp(kind, kinds[i][0])) return kinds[i][1];
    for (size_t i = 0; i < N_OF(secs); i++)
        if (!strcmp(r->sec, secs[i][0])) return secs[i][1];
    return "Command Normals";
}

static void test_dhalsim_variants(void)
{
    static const char *const inputs[18] = {
        "5LP", "5MP", "5HP", "5LK", "5MK", "5HK",
        "2LP", "2MP", "2HP", "2LK", "2MK", "2HK",
        "j.LP", "j.MP", "j.HP", "j.LK", "j.MK", "j.HK",
    };
    CharSourceData cd = {0};
    FdPlDatCharData data = {0}, ryu = {0};
    FdI64Map ref_damage = {0};
    BounceVec bounce = {0};
    McCatalog *cat = NULL;
    GenCharPage page = {0};
    char *err = NULL, *ov_dir = NULL;
    GenBuildOptions opts;
    VEC(const GenRow *) norms = {0};

    CHECK(c_data_load_character(test_root(), 0x25, &cd, &err));
    free(err);
    frame_data_from_char_data(0x25, &cd, &data);

    err = NULL;
    CHECK_INT_EQ(frame_data_load_char_binary(test_root(), 0, NULL, &ryu, &err), FD_OK);
    free(err);
    frame_data_damage_durations(&ryu, &ref_damage);
    frame_data_free(&ryu);
    c_data_parse_bounce_rules(test_root(), &bounce);

    ov_dir = move_catalog_override_dir(test_root());
    err = NULL;
    cat = move_catalog_build_catalog(test_root(), 0x25, NULL, true, NULL, ov_dir, &err);
    free(ov_dir);
    free(err);
    CHECK(cat != NULL);
    if (!cat) goto cleanup;

    opts.root = test_root();
    opts.disc = NULL;
    opts.ref_damage = &ref_damage;
    opts.bounce = &bounce;
    err = NULL;
    CHECK(gen_build_page(&opts, 0x25, &data, cat, NULL, &page, &err));
    free(err);

    for (size_t i = 0; i < page.rows.n; i++) {
        if (!strcmp(page.rows.v[i].sec, "NORM")) VEC_PUSH(&norms, &page.rows.v[i]);
    }

    /* test_all_normals_have_adjacent_range_variants */
    CHECK_INT_EQ((int64_t)norms.n, 36);
    if (norms.n == 36) {
        StrMap seen;
        const GenRow *near = norms.v[0], *far = norms.v[1];
        char *jobs;
        smap_init(&seen);
        for (size_t i = 0; i < 18; i++) {
            char exp_near[32], exp_far[32];
            snprintf(exp_near, sizeof exp_near, "%s (near)", inputs[i]);
            snprintf(exp_far, sizeof exp_far, "%s (far)", inputs[i]);
            CHECK_STR_EQ(norms.v[i * 2]->name, exp_near);
            CHECK_STR_EQ(norms.v[i * 2 + 1]->name, exp_far);
        }
        for (size_t i = 0; i < norms.n; i++) {
            CHECK(!smap_get(&seen, norms.v[i]->move_id, NULL));
            smap_set(&seen, norms.v[i]->move_id, smap_val_i(1));
        }
        smap_free(&seen);
        CHECK(near->states.n >= 1 && near->states.v[0].group == 7 && near->states.v[0].anim == 0);
        CHECK(far->states.n >= 1 && far->states.v[0].group == 7 && far->states.v[0].anim == 3);
        CHECK(near->atck_no.present && near->atck_no.value == 0);
        CHECK(far->atck_no.present && far->atck_no.value == 0x30);
        CHECK(strstr(near->setup, "range:near") != NULL);
        CHECK(strstr(far->setup, "range:far") != NULL);
        jobs = gen_render_jobs(&page);
        CHECK(strstr(jobs, "JOB\tnorm_5lp:near\tNORM\t5LP\t") != NULL);
        CHECK(strstr(jobs, "range:near") != NULL);
        CHECK(strstr(jobs, "JOB\tnorm_5lp:far\tNORM\t5LP\t") != NULL);
        free(jobs);
    }

    /* test_far_crouch_kick_includes_code_driven_followup */
    {
        const GenRow *row = NULL;
        for (size_t i = 0; i < norms.n; i++) {
            if (!strcmp(norms.v[i]->move_id, "norm_2lk:far")) {
                row = norms.v[i];
                break;
            }
        }
        CHECK(row != NULL);
        if (row) {
            bool has_code_note = false, has_page_note = false;
            GenRow refilled = {0};
            PyJson *v1, *v2;
            CHECK_INT_EQ((int64_t)row->states.n, 2);
            if (row->states.n == 2) {
                CHECK_INT_EQ(row->states.v[0].group, 10);
                CHECK_INT_EQ(row->states.v[0].anim, 3);
                CHECK_INT_EQ(row->states.v[1].group, 10);
                CHECK_INT_EQ(row->states.v[1].anim, 6);
            }
            CHECK_STR_EQ(row->rec, "-");
            CHECK_STR_EQ(row->blk, "-");
            for (size_t i = 0; i < row->notes.n; i++)
                if (contains_ci(row->notes.v[i], "code")) has_code_note = true;
            for (size_t i = 0; i < page.notes.n; i++)
                if (strstr(page.notes.v[i], "2LK (far)") && contains_ci(page.notes.v[i], "code")) has_page_note = true;
            CHECK(has_code_note);
            CHECK(has_page_note);

            err = NULL;
            CHECK(gen_build_refill(&opts, &data, row, &refilled, &err));
            free(err);
            v1 = gen_build_row_values(row);
            v2 = gen_build_row_values(&refilled);
            CHECK(pyjson_equal(v1, v2));
            pyjson_free(v1);
            pyjson_free(v2);
            gen_row_free(&refilled);
        }
    }

    /* test_editor_tree_has_distinct_variants (using state_groups_build_move_tree from page.rows) */
    {
        VEC(SgEditorMove) ems = {0};
        SgLinks links = state_groups_ternary_links(test_root(), 0x25, cat);
        char *src_path = util_path_join(test_root(), "src/s_pl25.c");
        const McSrc *src25 = gen_build_load_src(src_path);
        StrMap consts25 = src25 ? gen_build_consts_for(0x25, src25) : (StrMap){0};
        ThrowSpecVec throws = src25 ? throw_states_extract_throw_specs(&src25->funcs, &consts25, 0x25, NULL, 0, src25->stripped)
                                    : (ThrowSpecVec){0};
        SgTree *tree;
        SgFolder *folder;
        free(src_path);

        for (size_t i = 0; i < page.rows.n; i++) {
            const GenRow *r = &page.rows.v[i];
            SgEditorMove em;
            memset(&em, 0, sizeof em);
            em.category = util_xstrdup(editor_category(r));
            em.label = util_xstrdup(r->name);
            em.input = util_xstrdup(r->input);
            em.move_id = util_xstrdup(r->move_id);
            for (size_t si = 0; si < r->states.n; si++) {
                SgEmState s = {r->states.v[si].group, r->states.v[si].anim, r->states.v[si].effect};
                VEC_PUSH(&em.states, s);
            }
            em.has_atck_no = r->atck_no.present;
            em.atck_no = r->atck_no.value;
            em.catalog_key = util_xstrdup(recipe_str(r, "key"));
            em.form = r->form ? util_xstrdup(r->form) : NULL;
            VEC_PUSH(&ems, em);
        }
        tree = state_groups_build_move_tree(0x25, &cd, cat, ems.v, ems.n, &links, throws.v, throws.n, NULL, NULL);
        folder = state_groups_tree_folder(tree, "Normals");
        CHECK(folder != NULL);
        if (folder) {
            VEC(const SgEntry *) entries = {0};
            for (size_t i = 0; i < folder->entries.n; i++) {
                if (!strcmp(folder->entries.v[i]->input, "5LP")) VEC_PUSH(&entries, folder->entries.v[i]);
            }
            CHECK_INT_EQ((int64_t)entries.n, 2);
            if (entries.n == 2) {
                bool has_7_0 = false, has_7_3 = false, has_hit_30 = false;
                CHECK_STR_EQ(entries.v[0]->name, "5LP (near)");
                CHECK_STR_EQ(entries.v[1]->name, "5LP (far)");
                CHECK(strcmp(entries.v[0]->key, entries.v[1]->key) != 0);
                for (size_t i = 0; i < entries.v[0]->items.n; i++) {
                    const SgItem *it = entries.v[0]->items.v[i];
                    if (!strcmp(it->kind, "anim") && it->ref[0] == 7 && it->ref[1] == 0) has_7_0 = true;
                }
                for (size_t i = 0; i < entries.v[1]->items.n; i++) {
                    const SgItem *it = entries.v[1]->items.v[i];
                    if (!strcmp(it->kind, "anim") && it->ref[0] == 7 && it->ref[1] == 3) has_7_3 = true;
                    if (!strcmp(it->kind, "hit") && it->ref[0] == 0x30 && it->ref[1] == 0) has_hit_30 = true;
                }
                CHECK(has_7_0);
                CHECK(has_7_3);
                CHECK(has_hit_30);
            }
            VEC_FREE(&entries);
        }
        state_groups_tree_free(tree);
        throw_states_specs_free(&throws);
        if (src25) smap_free(&consts25);
        state_groups_links_free(&links);
        for (size_t i = 0; i < ems.n; i++) state_groups_editor_move_free(&ems.v[i]);
        VEC_FREE(&ems);
    }

    /* test_untagged_measurement_does_not_overlay_a_variant (mutates page, so runs last) */
    if (norms.n >= 2) {
        GenPages plist = {0};
        GenMeasurements ms = {0};
        GenMeasured m1 = {0x25, util_xstrdup("norm_5lp"), util_xstrdup("OK"), util_xstrdup("99"), util_xstrdup("1"),
                          util_xstrdup("1"), util_xstrdup("1"), util_xstrdup("+0"), util_xstrdup("+0"), util_xstrdup("")};
        GenMeasured m2 = {0x25, util_xstrdup("norm_5lp:far"), util_xstrdup("OK"), util_xstrdup("99"), util_xstrdup("1"),
                          util_xstrdup("1"), util_xstrdup("1"), util_xstrdup("+0"), util_xstrdup("+0"), util_xstrdup("")};
        PyJson *mm;

        VEC_PUSH(&plist, page);
        VEC_PUSH(&ms, m1);
        mm = gen_merge_measured(&plist, &ms);
        pyjson_free(mm);
        gen_merge_measurements_free(&ms);
        CHECK(!(strcmp(plist.v[0].rows.v[0].st, "99") == 0 && strcmp(plist.v[0].rows.v[1].st, "99") == 0));

        VEC_PUSH(&ms, m2);
        mm = gen_merge_measured(&plist, &ms);
        pyjson_free(mm);
        gen_merge_measurements_free(&ms);
        {
            const GenRow *near = NULL, *far = NULL;
            for (size_t i = 0; i < plist.v[0].rows.n; i++) {
                if (!strcmp(plist.v[0].rows.v[i].move_id, "norm_5lp:near")) near = &plist.v[0].rows.v[i];
                if (!strcmp(plist.v[0].rows.v[i].move_id, "norm_5lp:far")) far = &plist.v[0].rows.v[i];
            }
            CHECK(near && far);
            if (near && far) {
                CHECK_STR_EQ(far->st, "99");
                CHECK(strcmp(near->st, "99") != 0);
            }
        }
        page = plist.v[0];
        VEC_FREE(&plist);
    }

cleanup:
    VEC_FREE(&norms);
    gen_page_free(&page);
    move_catalog_catalog_free(cat);
    for (size_t i = 0; i < bounce.n; i++) free(bounce.v[i].comment);
    VEC_FREE(&bounce);
    frame_data_map_free(&ref_damage);
    frame_data_free(&data);
    c_data_free(&cd);
}

void suite_pages_forms(void)
{
    calc_root_set(test_root());
    gen_build_set_src_root(test_root());
    gen_build_set_routine_run(true);

    test_subset_write_jobs_index_and_mismatches();
    test_dhalsim_variants();

    gen_build_timing_clear_caches();
    move_catalog_src_cache_clear();
    frame_data_cmd_caches_clear();
    frame_data_clear_source_caches();
    rearm_src_cache_clear();
}
