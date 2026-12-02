/* Movelist writers and output validation from tools/gen_movelists.py. */
#include <stdio.h>
#include <string.h>

#include "calc_core.h"
#include "gen_build.h"
#include "mod_version.h"
#include "span.h"

typedef struct {
    char *text;
    char *next;
    size_t number;
} Lines;

static Lines read_lines(const char *path)
{
    char *text = util_read_text(path);
    if (!text && util_file_exists(path)) util_die("cannot read %s", path);
    return (Lines){text, text, 0};
}

static char *next_line(Lines *lines)
{
    char *line = lines->next;
    if (!line || !*line) return NULL;
    char *end = line + strcspn(line, "\n\v\f\034\035\036");
    lines->next = *end ? end + 1 : NULL;
    *end = '\0';
    lines->number++;
    return line;
}

/* Record the fields in place, counting every tab even after the field array fills. */
static size_t split_tabs(char *line, char **fields, size_t cap)
{
    size_t count = 0;
    do {
        if (count < cap) fields[count] = line;
        count++;
        char *tab = strchr(line, '\t');
        if (!tab) break;
        *tab = '\0';
        line = tab + 1;
    } while (true);
    return count;
}

static bool valid_section(const char *section)
{
    return !strcmp(section, "NORM") || !strcmp(section, "CMD") ||
           !strcmp(section, "SPEC") || !strcmp(section, "HYPER");
}

static int64_t char_id(const char *text)
{
    int64_t id;
    if (!util_py_int(text, 16, &id)) util_die("invalid hexadecimal character id: %s", text);
    return id;
}

static char *windows_path(const char *base, const char *relative)
{
    char *path = util_path_join(base, relative);
    for (char *p = path; *p; p++)
        if (*p == '/') *p = '\\';
    return path;
}

/* The job file of one character, tools/movelist_measure_jobs/char_XX.txt; a message names it by its folder and name. */
static void check_jobs(const char *jobs_dir, int64_t cid, size_t *errors)
{
    char id[24], name[64];
    gen_page_format_id(cid, id);
    snprintf(name, sizeof name, "movelist_measure_jobs/char_%s.txt", id);
    char *path = windows_path(jobs_dir, name + strlen("movelist_measure_jobs/"));
    Lines lines = read_lines(path);
    if (!lines.text) {
        printf("FAIL missing %s\n", path);
        (*errors)++;
        free(path);
        return;
    }
    free(path);
    char *line = next_line(&lines);
    if (!line || strcmp(line, "MVC2MJOB 1")) {
        printf("FAIL %s: bad header\n", name);
        (*errors)++;
    }
    StrMap seen;
    smap_init(&seen);
    bool in_block = false, duplicate = false;
    while ((line = next_line(&lines))) {
        char *original = util_xstrdup(line);
        char *f[6];
        size_t n = split_tabs(line, f, sizeof f / sizeof *f);
        if (n == 3 && !strcmp(f[0], "CHAR")) {
            in_block = true;
            duplicate = false;
            smap_free(&seen);
            smap_init(&seen);
        } else if (n == 6 && !strcmp(f[0], "JOB") && in_block) {
            if (smap_get(&seen, f[1], NULL)) duplicate = true;
            else smap_set(&seen, f[1], smap_val_i(1));
        } else {
            char *repr = mod_version_repr(original, strlen(original));
            printf("FAIL %s:%zu: bad line %s\n", name, lines.number, repr);
            free(repr);
            (*errors)++;
        }
        free(original);
    }
    if (duplicate) {
        printf("FAIL %s: duplicate move ids\n", name);
        (*errors)++;
    }
    smap_free(&seen);
    free(lines.text);
}

static size_t expected_fields(const char *kind)
{
    if (!strcmp(kind, "CHAR")) return 4;
    if (!strcmp(kind, "ASSIST")) return 6;
    if (!strcmp(kind, "TRAIT") || !strcmp(kind, "NOTE")) return 2;
    if (!strcmp(kind, "MOVE")) return 11;
    return 0;
}

static void check_move(char *const *f, const char *name, size_t line, size_t *errors)
{
    if (!valid_section(f[1])) {
        printf("FAIL %s:%zu: section %s\n", name, line, f[1]);
        (*errors)++;
    }
    if (strcmp(f[9], "M") && strcmp(f[9], "C") && strcmp(f[9], "-")) {
        printf("FAIL %s:%zu: src %s\n", name, line, f[9]);
        (*errors)++;
    }
    for (size_t i = 4; i <= 8; i++) {
        size_t width = gen_page_text_width(f[i]);
        if (width && width <= GEN_MAX_FIELD) continue;
        char *repr = mod_version_repr(f[i], strlen(f[i]));
        printf("FAIL %s:%zu: field %s\n", name, line, repr);
        free(repr);
        (*errors)++;
    }
}

static void check_page(const char *ml_dir, const char *docs_dir, int64_t cid, size_t *errors)
{
    char id[24], name[40], pattern[40];
    gen_page_format_id(cid, id);
    snprintf(name, sizeof name, "char_%s.ml", id);
    char *path = windows_path(ml_dir, name);
    Lines lines = read_lines(path);
    if (!lines.text) {
        printf("FAIL missing %s\n", path);
        (*errors)++;
        free(path);
        return;
    }
    free(path);
    char *line = next_line(&lines);
    if (!line || strcmp(line, "MVC2ML 1")) {
        printf("FAIL %s: bad header\n", name);
        (*errors)++;
        free(lines.text);
        return;
    }

    bool has_char = false;
    while ((line = next_line(&lines))) {
        char *f[11];
        if (!strncmp(line, "CHAR\t", 5)) has_char = true;
        size_t n = split_tabs(line, f, sizeof f / sizeof *f);
        if (n != expected_fields(f[0])) {
            printf("FAIL %s:%zu: bad %s line (%zu fields)\n", name, lines.number, f[0], n);
            (*errors)++;
        } else if (!strcmp(f[0], "CHAR") && char_id(f[1]) != cid) {
            printf("FAIL %s:%zu: id %s != %s\n", name, lines.number, f[1], id);
            (*errors)++;
        } else if (!strcmp(f[0], "MOVE")) {
            check_move(f, name, lines.number, errors);
        }
    }
    free(lines.text);
    if (!has_char) {
        printf("FAIL %s: no CHAR line\n", name);
        (*errors)++;
    }

    snprintf(pattern, sizeof pattern, "char_%s_*.txt", id);
    StrList text_pages = util_list_dir(docs_dir, pattern);
    if (!text_pages.n) {
        printf("FAIL char %s: no text page\n", id);
        (*errors)++;
    }
    strlist_free(&text_pages);
}

static int check_outputs(const char *root, const GenCharIds *chars)
{
    char *jobs = windows_path(root, "tools/movelist_measure_jobs");
    char *ml_dir = windows_path(root, "ports/port/dist/movelists");
    char *docs_dir = windows_path(root, "docs/movelists");
    char *index = windows_path(docs_dir, "INDEX.md");
    size_t errors = 0;

    for (size_t i = 0; i < chars->n; i++) {
        check_jobs(jobs, chars->v[i], &errors);
        check_page(ml_dir, docs_dir, chars->v[i], &errors);
    }
    if (!util_file_exists(index)) {
        puts("FAIL missing INDEX.md");
        errors++;
    }
    if (errors) printf("CHECK FAIL (%zu problems) %zu characters\n", errors, chars->n);
    else printf("CHECK PASS %zu characters\n", chars->n);

    free(index);
    free(docs_dir);
    free(ml_dir);
    free(jobs);
    return errors ? 1 : 0;
}

static GenPages collect_pages(const GenCharIds *chars, const char *page_dir, const char *root, const char *disc)
{
    GenPages pages = {0};
    FdI64Map ref_damage = {0};
    BounceVec bounce = {0};
    GenBuildOptions options = {root, disc, &ref_damage, &bounce};
    if (!page_dir) {
        calc_root_set(root);
        FdPlDatCharData ref;
        char *error = NULL;
        if (frame_data_load_char_binary(root, 0, disc, &ref, &error) != FD_OK)
            util_die("%s", error ? error : "cannot load reference character data");
        frame_data_damage_durations(&ref, &ref_damage);
        frame_data_free(&ref);
        c_data_parse_bounce_rules(root, &bounce);
    }
    for (size_t i = 0; i < chars->n; i++) {
        int64_t id = chars->v[i];
        GenCharPage page;
        if (page_dir) {
            char *path = gen_outputs_char_file(page_dir, id, ".json");
            page = gen_page_read(path);
            free(path);
        } else {
            char *error = NULL;
            char span_name[32];
            snprintf(span_name, sizeof span_name, "gen.char.%02llx", (unsigned long long)id);
            span_begin(span_name);
            bool built = gen_build_page(&options, id, NULL, NULL, NULL, &page, &error);
            span_end();
            if (!built) {
                char hex[24];
                gen_page_format_id(id, hex);
                const char *why = error ? error : "could not build the page";
                fprintf(stderr, "WARN char %s: ValueError: %s\n", hex, why);
                char *name = gen_page_char_name(id);
                page = gen_page_new(id, name);
                free(name);
                StrBuf note;
                sb_init(&note);
                sb_printf(&note, "generation failed: %s", why);
                VEC_PUSH(&page.notes, sb_take(&note));
                free(error);
            }
        }
        VEC_PUSH(&pages, page);
    }
    for (size_t i = 0; i < bounce.n; i++) free(bounce.v[i].comment);
    VEC_FREE(&bounce);
    frame_data_map_free(&ref_damage);
    return pages;
}

static void dump_pages(const GenPages *pages, const char *folder)
{
    for (size_t i = 0; i < pages->n; i++) {
        const GenCharPage *page = &pages->v[i];
        char *path = gen_outputs_char_file(folder, page->char_id, ".json");
        gen_page_write(page, path);
        free(path);
    }
}

int main(int argc, char **argv)
{
    const char *spec = NULL, *out_root = NULL, *page_dir = NULL, *measured_path = NULL;
    const char *repo_root = NULL, *disc = NULL, *dump_dir = NULL;
    bool check = false, no_measured = false;
    const char *usage = "usage: gen_movelists [--check | --pages DIR | --dump-pages DIR] [--chars IDS] [--out-root DIR]\n"
                        "                     [--merge-measured PATH] [--no-measured] [--disc DIR]\n";

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (!strcmp(arg, "-h") || !strcmp(arg, "--help")) {
            fputs(usage, stdout);
            puts("Write or validate the generated movelist outputs.");
            return 0;
        }
        if (!strcmp(arg, "--check")) {
            check = true;
            continue;
        }
        if (!strcmp(arg, "--no-measured")) {
            no_measured = true;
            continue;
        }

        const char *eq = strchr(arg, '=');
        size_t len = eq ? (size_t)(eq - arg) : strlen(arg);
        const struct { const char *name; const char **value; } options[] = {
            {"--chars", &spec}, {"--out-root", &out_root}, {"--pages", &page_dir},
            {"--merge-measured", &measured_path}, {"--disc", &disc}, {"--repo-root", &repo_root},
            {"--dump-pages", &dump_dir},
        };
        const char **option = NULL;
        for (size_t j = 0; j < sizeof options / sizeof *options; j++) {
            if (strlen(options[j].name) == len && !strncmp(arg, options[j].name, len)) {
                option = options[j].value;
                break;
            }
        }
        if (option && eq) *option = eq + 1;
        else if (option && i + 1 < argc && strncmp(argv[i + 1], "--", 2)) *option = argv[++i];
        else {
            fputs(usage, stderr);
            fprintf(stderr, "gen_movelists: invalid argument %s\n", arg);
            return 2;
        }
    }
    if (dump_dir && (check || page_dir)) {
        fputs(usage, stderr);
        return 2;
    }

    char *root = NULL;
    if ((!out_root && !dump_dir) || (!check && !page_dir && !repo_root)) {
        root = mod_version_find_root(".");
        if (!root) util_die("no repository found above the current directory");
    }
    if (!out_root) out_root = root;
    if (!repo_root) repo_root = root;
    GenCharIds chars = gen_page_parse_chars(spec);
    int result = 0;
    if (check) {
        result = check_outputs(out_root, &chars);
    } else if (dump_dir) {
        GenPages pages = collect_pages(&chars, NULL, repo_root, disc);
        dump_pages(&pages, dump_dir);
        gen_pages_free(&pages);
    } else {
        GenOutputs outs = gen_outputs_under(out_root);
        GenPages pages = collect_pages(&chars, page_dir, repo_root, disc);
        size_t rows = 0;
        for (size_t i = 0; i < pages.n; i++) rows += pages.v[i].rows.n;
        if (!measured_path && !no_measured && util_file_exists(outs.measured)) measured_path = outs.measured;
        PyJson *mismatches = NULL;
        if (measured_path) {
            GenMeasurements measured = gen_merge_parse_measured(measured_path);
            mismatches = gen_merge_measured(&pages, &measured);
            gen_merge_measurements_free(&measured);
        }
        span_begin("gen.outputs");
        gen_outputs_write_all(&pages, &outs, spec && *spec);
        if (mismatches) {
            char *folder = util_path_join(outs.docs_dir, "mismatches");
            gen_outputs_write_mismatches(folder, mismatches, spec && *spec ? &chars : NULL);
            free(folder);
        }
        span_end();
        printf("%zu characters, %zu rows", pages.n, rows);
        if (mismatches) printf(", %zu mismatches", pyjson_arr_len(mismatches));
        putchar('\n');
        pyjson_free(mismatches);
        gen_pages_free(&pages);
        gen_outputs_free(&outs);
    }
    VEC_FREE(&chars);
    free(root);
    return result;
}
