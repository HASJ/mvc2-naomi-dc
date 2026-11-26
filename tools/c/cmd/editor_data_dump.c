/* editor_data_dump --repo-root ROOT --out DIR [--chars SPEC] [--mem]: for each character, DIR/char_XX.json holds what
 * editor_data gives for it: every editor move (each field, the page row, the assist link) with its live row computed from
 * the unchanged source data, and the temporary page editor_data_render_temp_ml renders. A scratch Python script writes the
 * same JSON from tools/move_editor/editor_data.py, so the two can be compared byte for byte. --mem prints the process's
 * memory after each character to stderr. */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "c_data.h"
#include "calc_core.h"
#include "editor_data.h"
#include "gen_page.h"
#include "move_catalog.h"
#include "pyjson.h"
#include "util.h"

#include <windows.h>
#include <psapi.h>

static PyJson *str_or_null(const char *s)
{
    return s ? pyjson_new_cstr(s) : pyjson_new_null();
}

static PyJson *opt_int(GenOptionalInt v)
{
    return v.present ? pyjson_new_int(v.value) : pyjson_new_null();
}

static PyJson *tri(int v)
{
    return v == MC_NONE ? pyjson_new_null() : pyjson_new_bool(v != 0);
}

static PyJson *strs(const StrList *l)
{
    PyJson *a = pyjson_new_array();
    for (size_t i = 0; i < l->n; i++) pyjson_arr_append(a, pyjson_new_cstr(l->v[i]));
    return a;
}

static PyJson *states(const GenState *v, size_t n)
{
    PyJson *a = pyjson_new_array();
    for (size_t i = 0; i < n; i++) {
        PyJson *s = pyjson_new_array();
        pyjson_arr_append(s, pyjson_new_int(v[i].group));
        pyjson_arr_append(s, pyjson_new_int(v[i].anim));
        pyjson_arr_append(s, pyjson_new_bool(v[i].effect));
        pyjson_arr_append(a, s);
    }
    return a;
}

static PyJson *copy_or_empty(const PyJson *v)
{
    return v ? pyjson_copy(v) : pyjson_new_object();
}

static PyJson *row_json(const GenRow *r)
{
    PyJson *o = pyjson_new_object();
    pyjson_obj_set(o, "sec", pyjson_new_cstr(r->sec));
    pyjson_obj_set(o, "name", pyjson_new_cstr(r->name));
    pyjson_obj_set(o, "input", pyjson_new_cstr(r->input));
    pyjson_obj_set(o, "st", pyjson_new_cstr(r->st));
    pyjson_obj_set(o, "act", pyjson_new_cstr(r->act));
    pyjson_obj_set(o, "rec", pyjson_new_cstr(r->rec));
    pyjson_obj_set(o, "hit", pyjson_new_cstr(r->hit));
    pyjson_obj_set(o, "blk", pyjson_new_cstr(r->blk));
    pyjson_obj_set(o, "src", pyjson_new_cstr(r->src));
    pyjson_obj_set(o, "props", strs(&r->props));
    pyjson_obj_set(o, "move_id", pyjson_new_cstr(r->move_id));
    pyjson_obj_set(o, "measure_input", pyjson_new_cstr(r->measure_input));
    pyjson_obj_set(o, "guard", pyjson_new_cstr(r->guard));
    pyjson_obj_set(o, "setup", pyjson_new_cstr(r->setup));
    pyjson_obj_set(o, "timers", strs(&r->timers));
    pyjson_obj_set(o, "notes", strs(&r->notes));
    pyjson_obj_set(o, "computed", copy_or_empty(r->computed));
    pyjson_obj_set(o, "measured_note", pyjson_new_cstr(r->measured_note));
    pyjson_obj_set(o, "non_attack", pyjson_new_bool(r->non_attack));
    pyjson_obj_set(o, "child", pyjson_new_bool(r->child));
    pyjson_obj_set(o, "states", states(r->states.v, r->states.n));
    pyjson_obj_set(o, "atck_no", opt_int(r->atck_no));
    pyjson_obj_set(o, "spawn", copy_or_empty(r->spawn));
    pyjson_obj_set(o, "unused", pyjson_new_bool(r->unused));
    pyjson_obj_set(o, "form", str_or_null(r->form));
    pyjson_obj_set(o, "recipe", copy_or_empty(r->recipe));
    pyjson_obj_set(o, "adv_dash", strs(&r->adv_dash));
    pyjson_obj_set(o, "run_busy", opt_int(r->run_busy));
    return o;
}

static PyJson *assist_json(const EdAssistLink *a)
{
    PyJson *o = pyjson_new_object();
    pyjson_obj_set(o, "slot", pyjson_new_cstr(a->slot));
    PyJson *info = pyjson_new_object();
    const FdAssistInfo *i = &a->info;
    pyjson_obj_set(info, "slot", pyjson_new_cstr(i->slot));
    pyjson_obj_set(info, "macro", pyjson_new_cstr(i->macro));
    pyjson_obj_set(info, "name", pyjson_new_cstr(i->name));
    pyjson_obj_set(info, "level", opt_int((GenOptionalInt){i->has_level, i->level}));
    pyjson_obj_set(info, "kind", pyjson_new_cstr(i->kind));
    pyjson_obj_set(info, "thc_macros", strs(&i->thc_macros));
    pyjson_obj_set(info, "thc", pyjson_new_cstr(i->thc));
    pyjson_obj_set(info, "offset", opt_int((GenOptionalInt){i->has_offset, i->offset}));
    pyjson_obj_set(info, "counter_macro", pyjson_new_cstr(i->counter_macro));
    pyjson_obj_set(info, "counter_name", pyjson_new_cstr(i->counter_name));
    pyjson_obj_set(info, "counter_level", opt_int((GenOptionalInt){i->has_counter_level, i->counter_level}));
    pyjson_obj_set(o, "info", info);
    PyJson *row = pyjson_new_object();
    pyjson_obj_set(row, "slot", pyjson_new_cstr(a->row.slot));
    pyjson_obj_set(row, "name", pyjson_new_cstr(a->row.name));
    pyjson_obj_set(row, "kind", pyjson_new_cstr(a->row.kind));
    pyjson_obj_set(row, "thc", pyjson_new_cstr(a->row.thc));
    pyjson_obj_set(row, "props", strs(&a->row.props));
    pyjson_obj_set(row, "air", a->row.air.present ? pyjson_new_bool(a->row.air.value) : pyjson_new_null());
    pyjson_obj_set(o, "row", row);
    PyJson *thc = pyjson_new_array();
    for (size_t t = 0; t < a->thc.n; t++) {
        const EdThcLink *l = &a->thc.v[t];
        PyJson *x = pyjson_new_object();
        pyjson_obj_set(x, "macro", pyjson_new_cstr(l->macro));
        pyjson_obj_set(x, "name", pyjson_new_cstr(l->name));
        pyjson_obj_set(x, "catalog_key", pyjson_new_cstr(l->catalog_key));
        pyjson_obj_set(x, "vkey", pyjson_new_cstr(l->vkey));
        pyjson_obj_set(x, "states", states(l->states.v, l->states.n));
        pyjson_arr_append(thc, x);
    }
    pyjson_obj_set(o, "thc", thc);
    return o;
}

static PyJson *move_json(const char *root, const FdPlDatCharData *pl, const EdMove *m)
{
    PyJson *o = pyjson_new_object();
    pyjson_obj_set(o, "category", pyjson_new_cstr(m->category));
    pyjson_obj_set(o, "label", pyjson_new_cstr(m->label));
    pyjson_obj_set(o, "input", pyjson_new_cstr(m->input));
    pyjson_obj_set(o, "move_id", pyjson_new_cstr(m->move_id));
    pyjson_obj_set(o, "states", states(m->states.v, m->states.n));
    pyjson_obj_set(o, "atck_no", opt_int(m->atck_no));
    pyjson_obj_set(o, "catalog_key", pyjson_new_cstr(m->catalog_key));
    pyjson_obj_set(o, "vkey", pyjson_new_cstr(m->vkey));
    pyjson_obj_set(o, "unused", pyjson_new_bool(m->unused));
    pyjson_obj_set(o, "setup", pyjson_new_cstr(m->setup));
    pyjson_obj_set(o, "props", strs(&m->props));
    pyjson_obj_set(o, "row", m->row ? row_json(m->row) : pyjson_new_null());
    pyjson_obj_set(o, "form", str_or_null(m->form));
    pyjson_obj_set(o, "form_index", opt_int(m->form_index));
    pyjson_obj_set(o, "assist", m->assist ? assist_json(m->assist) : pyjson_new_null());
    pyjson_obj_set(o, "air", tri(m->air));
    GenState ps;
    if (editor_data_primary_state(m, &ps)) {
        GenState one[1] = {ps};
        PyJson *a = states(one, 1);
        pyjson_obj_set(o, "primary_state", pyjson_copy(pyjson_arr_get(a, 0)));
        pyjson_free(a);
    } else {
        pyjson_obj_set(o, "primary_state", pyjson_new_null());
    }
    char *err = NULL;
    GenRow live;
    const FdI64Map *ref = editor_data_ref_damage(root, &err);
    if (ref && editor_data_live_row(root, pl, m, ref, editor_data_bounce_rules(root), &live, &err)) {
        pyjson_obj_set(o, "live", row_json(&live));
        gen_row_free(&live);
    } else {
        PyJson *e = pyjson_new_object();
        pyjson_obj_set(e, "error", pyjson_new_cstr(err ? err : ""));
        pyjson_obj_set(o, "live", e);
    }
    free(err);
    return o;
}

static void mem(int64_t cid)
{
    PROCESS_MEMORY_COUNTERS pmc;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc))
        fprintf(stderr, "%02" PRIx64 " private %lu MB\n", cid, (unsigned long)(pmc.PagefileUsage >> 20));
}



int main(int argc, char **argv)
{
    const char *root = ".", *out = NULL, *spec = NULL;
    bool show_mem = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--repo-root") && i + 1 < argc) root = argv[++i];
        else if (!strcmp(argv[i], "--out") && i + 1 < argc) out = argv[++i];
        else if (!strcmp(argv[i], "--chars") && i + 1 < argc) spec = argv[++i];
        else if (!strcmp(argv[i], "--mem")) show_mem = true;
        else util_die("usage: editor_data_dump --repo-root ROOT --out DIR [--chars SPEC] [--mem]");
    }
    if (!out) util_die("usage: editor_data_dump --repo-root ROOT --out DIR [--chars SPEC] [--mem]");
    calc_root_set(root);
    if (!util_mkdirs(out)) util_die("cannot create %s", out);
    GenCharIds ids = gen_page_parse_chars(spec ? spec : "all");
    char *odir = move_catalog_override_dir(root);
    int status = 0;
    for (size_t k = 0; k < ids.n; k++) {
        int64_t cid = ids.v[k];
        CharSourceData cd;
        char *err = NULL;
        if (!c_data_load_character(root, (int)cid, &cd, &err)) util_die("load_character %02" PRIx64 ": %s", cid, err ? err : "");
        McCatalog *cat = move_catalog_build_catalog(root, (int)cid, NULL, true, NULL, odir, &err);
        if (!cat) util_die("build_catalog %02" PRIx64 ": %s", cid, err ? err : "");
        PyJson *doc = pyjson_new_object();
        EdMoves moves;
        if (editor_data_build_editor_moves(root, cid, &cd, cat, NULL, NULL, &moves, &err)) {
            FdPlDatCharData pl;
            editor_data_pl_data_from_char(&cd, &pl);
            PyJson *arr = pyjson_new_array();
            for (size_t i = 0; i < moves.n; i++) pyjson_arr_append(arr, move_json(root, &pl, &moves.v[i]));
            pyjson_obj_set(doc, "moves", arr);
            frame_data_free(&pl);
            editor_data_moves_free(&moves);
        } else {
            pyjson_obj_set(doc, "error", pyjson_new_cstr(err ? err : ""));
            free(err);
            err = NULL;
            status = 1;
        }
        char *ml = editor_data_render_temp_ml(root, cid, &cd, cat, NULL, NULL, &err);
        pyjson_obj_set(doc, "temp_ml", ml ? pyjson_new_cstr(ml) : pyjson_new_null());
        if (!ml) pyjson_obj_set(doc, "temp_ml_error", pyjson_new_cstr(err ? err : ""));
        free(ml);
        free(err);
        char name[32];
        snprintf(name, sizeof name, "char_%02" PRIx64 ".json", cid);
        char *path = util_path_join(out, name);
        char *text = pyjson_dumps(doc, -1, false, true);
        if (!util_write_bytes(path, text, strlen(text))) util_die("cannot write %s", path);
        free(text);
        free(path);
        pyjson_free(doc);
        move_catalog_catalog_free(cat);
        c_data_free(&cd);
        if (show_mem) mem(cid);
    }
    free(odir);
    VEC_FREE(&ids);
    editor_data_clear_caches();
    return status;
}
