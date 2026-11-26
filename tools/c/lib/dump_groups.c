/* dump_groups: the dump that checks state_groups against state_groups.py on what it computes from the source alone. `reader_dump
 * --section groups` writes
 *
 *   groups/sweep/global.txt   (only without --chars) _group_sym, the name table, common_name of the common groups, FOLDER_NAMES
 *   groups/sweep/charXX.txt   ternary_links, group_actions (with the catalog and the links, without the links, without a catalog),
 *                             model_actions, last_hit_row, _same_table_as_lower, common_name and the raw names
 *
 * The catalog is the one build_move_tree builds: build_catalog(root, cid, [(g, a, seq, "") for each action]). The Python side is the
 * scratch script handoff/py/groups_dump.py. Lines (strings in the quoting of dump_walk_put_q):
 *   global.txt: `sym g "name"` for g in -2..31; `names N` and `name g,a "name" src=".." func=".." snippets=[..]`;
 *               `common g,a "name"` for g in 0..7, a in 0..12; `folders [..]`
 *   charXX.txt: `char XX actions=N hit_data=N tbl=N`; `links N` and `link g,a "key" "func"`; `rows N`, `rows_nolinks N` and `rows_raw N`,
 *               each followed by `row text=".." action=i|none move=".." via=".."`; `model [i ...]`; `last_hit_row N`;
 *               `same g h` for g in 0..len(char_tbl)+1; `anim k g,a common=".." raw=".." raw0=".."`; `hit r raw=".." raw0=".."`
 * The tree printers (used by the replay):
 *   tree char=XX folders=N, then `folder "name" entries=N` and the entries with the indent " "
 *   entry key=".." name=".." kind=".." input=".." raw=".." items=N, then the items with one more space of indent
 *   item "kind" r0,r1 name=".." raw=".." via=".." funcs=[..] effect=T|F note=".." shared=T|F with=[..] key=".."   (or `none`) */
#include "dump_groups.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_data.h"
#include "dump_walk.h"
#include "move_catalog.h"

static void put_q(StrBuf *sb, const char *s)
{
    dump_walk_put_q(sb, s ? s : "");
}

static const char *tf(bool b)
{
    return b ? "T" : "F";
}

static void put_names(StrBuf *sb, const StrList *l)
{
    sb_putc(sb, '[');
    for (size_t i = 0; i < l->n; i++) {
        if (i) sb_putc(sb, ' ');
        put_q(sb, l->v[i]);
    }
    sb_putc(sb, ']');
}

void dump_groups_put_item(StrBuf *sb, const char *indent, const SgItem *it)
{
    sb_puts(sb, indent);
    if (!it) {
        sb_puts(sb, "none\n");
        return;
    }
    sb_puts(sb, "item ");
    put_q(sb, it->kind);
    sb_printf(sb, " %lld,%lld name=", (long long)it->ref[0], (long long)it->ref[1]);
    put_q(sb, it->name);
    sb_puts(sb, " raw=");
    put_q(sb, it->raw);
    sb_puts(sb, " via=");
    put_q(sb, it->via);
    sb_puts(sb, " funcs=");
    put_names(sb, &it->funcs);
    sb_printf(sb, " effect=%s note=", tf(it->effect));
    put_q(sb, it->note);
    sb_printf(sb, " shared=%s with=", tf(it->shared));
    put_names(sb, &it->shared_with);
    sb_puts(sb, " key=");
    put_q(sb, it->key);
    sb_putc(sb, '\n');
}

void dump_groups_put_entry(StrBuf *sb, const char *indent, const SgEntry *e)
{
    StrBuf in;
    sb_puts(sb, indent);
    sb_puts(sb, "entry key=");
    put_q(sb, e->key);
    sb_puts(sb, " name=");
    put_q(sb, e->name);
    sb_puts(sb, " kind=");
    put_q(sb, e->kind);
    sb_puts(sb, " input=");
    put_q(sb, e->input);
    sb_puts(sb, " raw=");
    put_q(sb, e->raw);
    sb_printf(sb, " items=%zu\n", e->items.n);
    sb_init(&in);
    sb_printf(&in, "%s ", indent);
    for (size_t i = 0; i < e->items.n; i++) dump_groups_put_item(sb, in.s, e->items.v[i]);
    sb_free(&in);
}

void dump_groups_put_tree(StrBuf *sb, const SgTree *t)
{
    sb_printf(sb, "tree char=%02x folders=%zu\n", (unsigned)t->char_id, t->folders.n);
    for (size_t f = 0; f < t->folders.n; f++) {
        const SgFolder *fo = t->folders.v[f];
        sb_puts(sb, "folder ");
        put_q(sb, fo->name);
        sb_printf(sb, " entries=%zu\n", fo->entries.n);
        for (size_t e = 0; e < fo->entries.n; e++) dump_groups_put_entry(sb, " ", fo->entries.v[e]);
    }
}

void dump_groups_put_row(StrBuf *sb, const SgActionRow *r, const ActionEntry *acts0)
{
    sb_puts(sb, "row text=");
    put_q(sb, r->text);
    if (r->action) sb_printf(sb, " action=%lld", (long long)(r->action - acts0));
    else sb_puts(sb, " action=none");
    sb_puts(sb, " move=");
    put_q(sb, r->move_key);
    sb_puts(sb, " via=");
    put_q(sb, r->via);
    sb_putc(sb, '\n');
}

/* ---- the dump ---- */

static IntVec parse_ids(const DumpOpts *opts)
{
    IntVec ids = {0};
    if (opts->chars) {
        StrList parts = util_py_split(opts->chars, ",");
        for (size_t i = 0; i < parts.n; i++) {
            int64_t v;
            if (!util_py_int(parts.v[i], 16, &v)) util_die("bad character id %s", parts.v[i]);
            VEC_PUSH(&ids, v);
        }
        strlist_free(&parts);
    } else {
        for (int64_t v = 0; v < 0x3B; v++) VEC_PUSH(&ids, v);
    }
    return ids;
}

static void write_file(const char *dir, const char *name, const StrBuf *sb)
{
    char *path = util_path_join(dir, name);
    if (!util_write_bytes(path, sb->s, sb->len)) util_die("cannot write %s", path);
    free(path);
}

static void write_global(const char *dir)
{
    StrBuf sb;
    size_t n;
    const SgStateName *names = state_groups_state_names(&n);
    sb_init(&sb);
    for (int g = -2; g < 32; g++) {
        char *sym = state_groups_group_sym(g);
        sb_printf(&sb, "sym %d ", g);
        put_q(&sb, sym);
        sb_putc(&sb, '\n');
        free(sym);
    }
    sb_printf(&sb, "names %zu\n", n);
    for (size_t i = 0; i < n; i++) {
        sb_printf(&sb, "name %lld,%lld ", (long long)names[i].group, (long long)names[i].anim);
        put_q(&sb, names[i].name);
        sb_puts(&sb, " src=");
        put_q(&sb, names[i].src);
        sb_puts(&sb, " func=");
        put_q(&sb, names[i].func);
        sb_puts(&sb, " snippets=");
        put_names(&sb, &names[i].snippets);
        sb_putc(&sb, '\n');
    }
    for (int g = 0; g < 8; g++)
        for (int a = 0; a < 13; a++) {
            sb_printf(&sb, "common %d,%d ", g, a);
            put_q(&sb, state_groups_common_name(g, a));
            sb_putc(&sb, '\n');
        }
    sb_puts(&sb, "folders [");
    for (int i = 0; i < STATE_GROUPS_N_FOLDERS; i++) {
        if (i) sb_putc(&sb, ' ');
        put_q(&sb, state_groups_folder_names[i]);
    }
    sb_puts(&sb, "]\n");
    write_file(dir, "global.txt", &sb);
    sb_free(&sb);
}

static void put_rows(StrBuf *sb, const char *label, SgActionRows *rows, const ActionEntry *acts0)
{
    sb_printf(sb, "%s %zu\n", label, rows->n);
    for (size_t i = 0; i < rows->n; i++) dump_groups_put_row(sb, &rows->v[i], acts0);
    state_groups_rows_free(rows);
}

static void write_char(const char *root, const char *dir, const char *odir, int cid)
{
    CharSourceData cd;
    char *lerr = NULL, *err = NULL, name[32];
    McActions acts = {0};
    McCatalog *cat;
    SgLinks links;
    SgActs model;
    const ActionEntry **ap;
    SgActionRows rows;
    StrBuf sb;
    if (!c_data_load_character(root, cid, &cd, &lerr)) util_die("load_character(%02x): %s", (unsigned)cid, lerr ? lerr : "");
    for (size_t a = 0; a < cd.actions.n; a++) {
        McAction ma;
        ma.group = cd.actions.v[a].group;
        ma.anim = cd.actions.v[a].anim_idx;
        ma.seq_name = util_xstrdup(cd.actions.v[a].seq_name);
        ma.comment = util_xstrdup("");
        VEC_PUSH(&acts, ma);
    }
    cat = move_catalog_build_catalog(root, cid, &acts, true, NULL, odir, &err);
    if (!cat) util_die("build_catalog(%02x): %s", (unsigned)cid, err ? err : "");
    move_catalog_actions_free(&acts);
    sb_init(&sb);
    sb_printf(&sb, "char %02x actions=%zu hit_data=%zu tbl=%zu\n", (unsigned)cid, cd.actions.n, cd.hit_data.n, cd.char_tbl.n);
    links = state_groups_ternary_links(root, cid, cat);
    sb_printf(&sb, "links %zu\n", links.n);
    for (size_t i = 0; i < links.n; i++) {
        sb_printf(&sb, "link %lld,%lld ", (long long)links.v[i].group, (long long)links.v[i].anim);
        put_q(&sb, links.v[i].key);
        sb_putc(&sb, ' ');
        put_q(&sb, links.v[i].func);
        sb_putc(&sb, '\n');
    }
    ap = util_xcalloc(cd.actions.n ? cd.actions.n : 1, sizeof *ap);
    for (size_t a = 0; a < cd.actions.n; a++) ap[a] = &cd.actions.v[a];
    rows = state_groups_group_actions(ap, cd.actions.n, cat, &links);
    put_rows(&sb, "rows", &rows, cd.actions.v);
    rows = state_groups_group_actions(ap, cd.actions.n, cat, NULL);
    put_rows(&sb, "rows_nolinks", &rows, cd.actions.v);
    rows = state_groups_group_actions(ap, cd.actions.n, NULL, NULL);
    put_rows(&sb, "rows_raw", &rows, cd.actions.v);
    free(ap);
    model = state_groups_model_actions(&cd);
    sb_puts(&sb, "model [");
    for (size_t i = 0; i < model.n; i++) sb_printf(&sb, "%s%lld", i ? " " : "", (long long)(model.v[i] - cd.actions.v));
    sb_puts(&sb, "]\n");
    VEC_FREE(&model);
    sb_printf(&sb, "last_hit_row %lld\n", (long long)state_groups_last_hit_row(cd.hit_data.v, cd.hit_data.n));
    for (int64_t g = 0; g < (int64_t)cd.char_tbl.n + 2; g++)
        sb_printf(&sb, "same %lld %lld\n", (long long)g, (long long)state_groups_same_table_as_lower(&cd, g));
    for (size_t k = 0; k < cd.actions.n; k++) {
        const ActionEntry *a = &cd.actions.v[k];
        char *raw = state_groups_anim_raw_name(a->group, a->anim_idx, a->seq_name), *raw0 = state_groups_anim_raw_name(a->group, a->anim_idx, NULL);
        sb_printf(&sb, "anim %zu %lld,%lld common=", k, (long long)a->group, (long long)a->anim_idx);
        put_q(&sb, state_groups_common_name(a->group, a->anim_idx));
        sb_puts(&sb, " raw=");
        put_q(&sb, raw);
        sb_puts(&sb, " raw0=");
        put_q(&sb, raw0);
        sb_putc(&sb, '\n');
        free(raw);
        free(raw0);
    }
    for (size_t r = 0; r < cd.hit_data.n; r++) {
        char *raw = state_groups_hit_raw_name((int64_t)r, c_data_intstr_get(&cd.atck_names, (int64_t)r)), *raw0 = state_groups_hit_raw_name((int64_t)r, NULL);
        sb_printf(&sb, "hit %zu raw=", r);
        put_q(&sb, raw);
        sb_puts(&sb, " raw0=");
        put_q(&sb, raw0);
        sb_putc(&sb, '\n');
        free(raw);
        free(raw0);
    }
    snprintf(name, sizeof name, "char%02x.txt", (unsigned)cid);
    write_file(dir, name, &sb);
    sb_free(&sb);
    state_groups_links_free(&links);
    move_catalog_catalog_free(cat);
    c_data_free(&cd);
}

int dump_groups(const DumpOpts *opts)
{
    IntVec ids = parse_ids(opts);
    char *dir = util_path_join(opts->out_dir, "groups/sweep");
    char *odir = move_catalog_override_dir(opts->root);
    if (!util_mkdirs(dir)) util_die("cannot create %s", dir);
    if (!opts->chars) write_global(dir);
    for (size_t i = 0; i < ids.n; i++) write_char(opts->root, dir, odir, (int)ids.v[i]);
    move_catalog_src_cache_clear();
    VEC_FREE(&ids);
    free(dir);
    free(odir);
    return 0;
}
