#include "gen_page.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>

GenOutputs gen_outputs_under(const char *root)
{
    return (GenOutputs){
        .ml_dir = util_path_join(root, "ports/port/dist/movelists"),
        .docs_dir = util_path_join(root, "docs/movelists"),
        .jobs = util_path_join(root, "tools/movelist_measure_jobs"),
        .measured = util_path_join(root, "tools/movelist_measured"),
    };
}

void gen_outputs_free(GenOutputs *outs)
{
    free(outs->ml_dir);
    free(outs->docs_dir);
    free(outs->jobs);
    free(outs->measured);
    *outs = (GenOutputs){0};
}

char *gen_outputs_char_file(const char *folder, int64_t id, const char *ext)
{
    char hex[24];
    gen_page_format_id(id, hex);
    StrBuf name;
    sb_init(&name);
    sb_printf(&name, "char_%s%s", hex, ext);
    char *path = util_path_join(folder, name.s);
    sb_free(&name);
    return path;
}

GenCharIds gen_outputs_char_files(const char *folder, const char *ext)
{
    GenCharIds ids = {0};
    StrBuf pattern;
    sb_init(&pattern);
    sb_printf(&pattern, "char_??%s", ext);
    StrList names = util_list_dir(folder, pattern.s);
    sb_free(&pattern);
    for (size_t i = 0; i < names.n; i++) {
        const char *name = names.v[i];
        if (strlen(name) != 7 + strlen(ext) || strncmp(name, "char_", 5) ||
            strspn(name + 5, "0123456789abcdef") != 2 || strcmp(name + 7, ext)) continue;
        char *path = util_path_join(folder, name);
        DWORD attrs = GetFileAttributesA(path);
        free(path);
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY)) continue;
        char hex[] = {name[5], name[6], '\0'};
        int64_t id;
        if (util_py_int(hex, 16, &id)) VEC_PUSH(&ids, id);
    }
    strlist_free(&names);
    return ids;
}

void gen_outputs_write_text(const char *path, const char *text)
{
    const char *slash = NULL;
    for (const char *p = path; *p; p++) {
        if (*p == '/' || *p == '\\') slash = p;
    }
    if (slash && slash != path) {
        char *dir = util_xstrndup(path, (size_t)(slash - path));
        if (!util_mkdirs(dir)) util_die("cannot create %s", dir);
        free(dir);
    }
    if (!util_write_bytes(path, text, strlen(text))) util_die("cannot write %s", path);
}

static void write_and_free(char *path, char *text)
{
    gen_outputs_write_text(path, text);
    free(text);
    free(path);
}

static bool includes_page(const GenPages *pages, int64_t id)
{
    for (size_t i = 0; i < pages->n; i++) if (pages->v[i].char_id == id) return true;
    return false;
}

void gen_outputs_write_all(const GenPages *pages, const GenOutputs *outs, bool subset)
{
    for (size_t i = 0; i < pages->n; i++) {
        const GenCharPage *page = &pages->v[i];
        write_and_free(gen_outputs_char_file(outs->ml_dir, page->char_id, ".ml"), gen_render_ml(page));
        char *slug = gen_page_slug(page);
        StrBuf suffix;
        sb_init(&suffix);
        sb_printf(&suffix, "_%s.txt", slug);
        write_and_free(gen_outputs_char_file(outs->docs_dir, page->char_id, suffix.s), gen_render_txt(page));
        sb_free(&suffix);
        free(slug);
        write_and_free(gen_outputs_char_file(outs->jobs, page->char_id, ".txt"), gen_render_jobs(page));
    }
    char *index = util_path_join(outs->docs_dir, "INDEX.md");
    char *previous = NULL;
    if (subset && util_file_exists(index)) {
        previous = util_read_text(index);
        if (!previous) util_die("cannot read %s", index);
    } else if (!subset) {
        GenCharIds old = gen_outputs_char_files(outs->jobs, ".txt");
        for (size_t i = 0; i < old.n; i++) {
            if (includes_page(pages, old.v[i])) continue;
            char *path = gen_outputs_char_file(outs->jobs, old.v[i], ".txt");
            if (remove(path)) util_die("cannot remove %s", path);
            free(path);
        }
        VEC_FREE(&old);
    }
    write_and_free(index, gen_render_index(pages, previous));
    free(previous);
}

PyJson *gen_outputs_read_mismatches(const char *folder)
{
    PyJson *out = pyjson_new_array();
    GenCharIds ids = gen_outputs_char_files(folder, ".json");
    for (size_t i = 0; i < ids.n; i++) {
        char *path = gen_outputs_char_file(folder, ids.v[i], ".json");
        char *text = util_read_text(path);
        if (!text) util_die("cannot read %s", path);
        PyJson *data = pyjson_loads(text, strlen(text), NULL);
        if (data && pyjson_type(data) == PYJSON_ARRAY) {
            for (size_t j = 0; j < pyjson_arr_len(data); j++)
                pyjson_arr_append(out, pyjson_copy(pyjson_arr_get(data, j)));
        }
        pyjson_free(data);
        free(text);
        free(path);
    }
    VEC_FREE(&ids);
    return out;
}

static bool requested(const GenCharIds *chars, int64_t id)
{
    if (!chars) return true;
    for (size_t i = 0; i < chars->n; i++) if (chars->v[i] == id) return true;
    return false;
}

static void remove_stale_reports(const char *folder, const PyJson *files, const GenCharIds *chars,
                                 const char *ext)
{
    GenCharIds existing = gen_outputs_char_files(folder, ext);
    for (size_t i = 0; i < existing.n; i++) {
        int64_t id = existing.v[i];
        if (!requested(chars, id)) continue;
        char hex[24], name[40];
        gen_page_format_id(id, hex);
        snprintf(name, sizeof name, "char_%s%s", hex, ext);
        if (pyjson_obj_get(files, name)) continue;
        char *path = util_path_join(folder, name);
        if (remove(path)) util_die("cannot remove %s", path);
        free(path);
    }
    VEC_FREE(&existing);
}

void gen_outputs_write_mismatches(const char *folder, const PyJson *entries, const GenCharIds *chars)
{
    PyJson *shown = NULL;
    if (chars) {
        PyJson *previous = gen_outputs_read_mismatches(folder);
        shown = gen_merge_mismatches(entries, previous, chars);
        pyjson_free(previous);
    }
    PyJson *files = gen_render_mismatch_files(shown ? shown : entries);
    remove_stale_reports(folder, files, chars, ".json");
    remove_stale_reports(folder, files, chars, ".md");
    for (size_t i = 0; i < pyjson_obj_len(files); i++) {
        const char *name = pyjson_obj_key(files, i);
        if (chars && strcmp(name, "INDEX.md")) {
            char key[] = {name[5], name[6], '\0'};
            int64_t id;
            if (!util_py_int(key, 16, &id) || !requested(chars, id)) continue;
        }
        char *path = util_path_join(folder, name);
        gen_outputs_write_text(path, pyjson_get_str(pyjson_obj_val(files, i)));
        free(path);
    }
    pyjson_free(files);
    pyjson_free(shown);
}
