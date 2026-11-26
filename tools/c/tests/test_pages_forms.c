/* Page tests from tools/move_editor/test_form_pages.py and tools/move_editor/test_dhalsim_variants.py, as the suite
 * pages_forms.
 *
 *   - test_form_pages.py: SubsetWriteTests, on made-up pages (SakuraPageTests is already in test_gen_build.c;
 *     EditorMoveFormTests is editor-only)
 *   - test_dhalsim_variants.py: DhalsimVariantsTests.test_untagged_measurement_does_not_overlay_a_variant, made-up
 *     measurements merged into a copy of Dhalsim's shared page (pages_shared.h)
 *
 * The other three DhalsimVariantsTests pin the rows of Dhalsim's real page and are not ported: the suite
 * pages_generated compares every generated file with the tracked one. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gen_page.h"
#include "pages_shared.h"
#include "pyjson.h"
#include "test.h"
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
            "[{\"char\":\"00\",\"move_id\":\"a\"},{\"char\":\"22\",\"move_id\":\"old\"},"
            "{\"char\":\"30\",\"move_id\":\"b\"}]";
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

/* ---- test_dhalsim_variants.py: DhalsimVariantsTests.test_untagged_measurement_does_not_overlay_a_variant ---- */

static GenMeasured dhalsim_5lp(const char *move_id)
{
    GenMeasured m = {0x25, util_xstrdup(move_id), util_xstrdup("OK"), util_xstrdup("99"), util_xstrdup("1"),
                     util_xstrdup("1"), util_xstrdup("1"), util_xstrdup("+0"), util_xstrdup("+0"), util_xstrdup("")};
    return m;
}

static void test_untagged_measurement_does_not_overlay_a_variant(void)
{
    GenPages plist = {0};
    GenMeasurements ms = {0};
    GenCharPage page;
    const GenRow *near, *far;

    if (!pages_shared_copy(0x25, &page)) return;
    VEC_PUSH(&plist, page);
    near = pages_shared_row(&plist.v[0], "norm_5lp:near");
    far = pages_shared_row(&plist.v[0], "norm_5lp:far");
    CHECK(near && far);
    if (near && far) {
        VEC_PUSH(&ms, dhalsim_5lp("norm_5lp"));
        pyjson_free(gen_merge_measured(&plist, &ms));
        gen_merge_measurements_free(&ms);
        CHECK(!(strcmp(near->st, "99") == 0 && strcmp(far->st, "99") == 0));

        VEC_PUSH(&ms, dhalsim_5lp("norm_5lp:far"));
        pyjson_free(gen_merge_measured(&plist, &ms));
        gen_merge_measurements_free(&ms);
        CHECK_STR_EQ(far->st, "99");
        CHECK(strcmp(near->st, "99") != 0);
    }
    gen_pages_free(&plist);
}

void suite_pages_forms(void)
{
    test_subset_write_jobs_index_and_mismatches();
    test_untagged_measurement_does_not_overlay_a_variant();
}
