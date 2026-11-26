/* The output validation mode of tools/gen_movelists.py. */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "mod_version.h"
#include "util.h"

#define ALL_CHARS 0x3b
#define MAX_FIELD 7

typedef VEC(int64_t) CharIds;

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

static bool utf8_field_fits(const char *value)
{
    size_t width = 0;
    for (const unsigned char *p = (const unsigned char *)value; *p; p++)
        if ((*p & 0xc0) != 0x80) width++;
    return width && width <= MAX_FIELD;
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

static CharIds parse_chars(const char *spec)
{
    CharIds ids = {0};
    if (!spec || !*spec) {
        for (int64_t id = 0; id < ALL_CHARS; id++) VEC_PUSH(&ids, id);
        return ids;
    }

    char *copy = util_xstrdup(spec);
    char *token = copy;
    for (;;) {
        char *comma = strchr(token, ',');
        if (comma) *comma = '\0';
        if (token[strspn(token, " \t\n\r\v\f")])
            VEC_PUSH(&ids, char_id(token));
        if (!comma) break;
        token = comma + 1;
    }
    free(copy);
    return ids;
}

static void format_id(int64_t id, char buf[24])
{
    uint64_t magnitude = id < 0 ? (uint64_t)(-(id + 1)) + 1 : (uint64_t)id;
    if (id < 0) snprintf(buf, 24, "-%" PRIx64, magnitude);
    else snprintf(buf, 24, "%02" PRIx64, magnitude);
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
    format_id(cid, id);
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
        if (utf8_field_fits(f[i])) continue;
        char *repr = mod_version_repr(f[i], strlen(f[i]));
        printf("FAIL %s:%zu: field %s\n", name, line, repr);
        free(repr);
        (*errors)++;
    }
}

static void check_page(const char *ml_dir, const char *docs_dir, int64_t cid, size_t *errors)
{
    char id[24], name[40], pattern[40];
    format_id(cid, id);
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

static int check_outputs(const char *root, const CharIds *chars)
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

int main(int argc, char **argv)
{
    const char *spec = NULL, *out_root = NULL;
    bool check = false;
    const char *usage = "usage: gen_movelists --check [--chars IDS] [--out-root DIR]\n";

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (!strcmp(arg, "-h") || !strcmp(arg, "--help")) {
            fputs(usage, stdout);
            puts("Validate the generated movelist outputs.");
            return 0;
        }
        if (!strcmp(arg, "--check")) {
            check = true;
            continue;
        }
        const char *eq = strchr(arg, '=');
        size_t len = eq ? (size_t)(eq - arg) : strlen(arg);
        const char **option = NULL;
        if (len == 7 && !strncmp(arg, "--chars", len)) option = &spec;
        if (len == 10 && !strncmp(arg, "--out-root", len)) option = &out_root;
        if (option && eq) *option = eq + 1;
        else if (option && i + 1 < argc && strncmp(argv[i + 1], "--", 2)) *option = argv[++i];
        else {
            fputs(usage, stderr);
            fprintf(stderr, "gen_movelists: invalid argument %s\n", arg);
            return 2;
        }
    }
    if (!check) {
        fputs(usage, stderr);
        return 2;
    }

    char *root = NULL;
    if (!out_root) {
        root = mod_version_find_root(".");
        if (!root) util_die("no repository found above the current directory");
        out_root = root;
    }
    CharIds chars = parse_chars(spec);
    int result = check_outputs(out_root, &chars);
    VEC_FREE(&chars);
    free(root);
    return result;
}
