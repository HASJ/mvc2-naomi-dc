/* dump_walk: the sweep that checks csrc_walk.c against csrc.py (FunctionWalker, referenced_functions), and the printers of the
 * walker's output that the replay of the recorded calls shares. `reader_dump --section walk` runs the sweep.
 *
 * The replay of the real calls is not in the library. It is the scratch program handoff/walk_replay.c (untracked, built against
 * libmvc2tools.a), which reads the log that the scratch script handoff/py/walk_record.py writes and prints through the functions
 * declared in dump_walk.h, so that the replay and the sweep write one format. The log format is described in the header of
 * handoff/walk_replay.c.
 *
 * The output (walk/charXX.txt of the replay, walk/sweep/<stem>.txt of the sweep), in the order of the calls:
 *   walker N                         before each walk (replay only)
 *   W "name" base=none|[(l p) ...]   a walk, then its events (or `raised <ExceptionName>`), then the function's live lines
 *   ev <kind> fn="f" line=n ver=l,p value=n group=n name="s" args=[n ...] tag=["k":n ...] obj="s" text="s"
 *   lf none|[n ...]                  live.get(function)
 *   R "name" [..]                    a referenced_functions result (the sweep: R "name" all=[..] live=[..])
 *   final N                          after the last call, the state of each walker in id order (the sweep: final a|b|c), then
 *   vers [l,p ...]
 *   live "fn" [n ...]                  sorted by function name
 *   disp line "table" "idx" fn="f" vals=none|[n ...]     sorted by key
 *   assigned "field" none=T|F [n ...]  sorted by name
 *   unread [("fn" line) ...]           sorted
 *   env l,p {"k"=n ...}                per version, keys sorted
 *   stance none|"s" direct=T|F inline=none|"cond",T|F decided=["fn" ...]
 *
 * The sweep: every function of every .c file of src is walked once by each of three walkers (a: four versions, refs, ternary targets;
 * b: a plus stance "air", start {routine_2: 0}, standard; c: a plus extra {type: [0, 1]}, form_env {obj_flag: 1}, the file's
 * integer tables as tables and atck_tables, sp_type 1), then referenced_functions is called for each with and without the
 * live lines of walker a. defs are the file's character's constants for s_plXX.c, shlXX_*.c and plsXX_*.c and {} for the rest.
 * The sweep reads only the repo's sources. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dump_walk.h"
#include "move_catalog_src.h"

/* ---- output ---- */

void dump_walk_put_q(StrBuf *sb, const char *s)
{
    sb_putc(sb, '"');
    for (; s && *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '\\') sb_puts(sb, "\\\\");
        else if (c == '"') sb_puts(sb, "\\\"");
        else if (c == '\n') sb_puts(sb, "\\n");
        else if (c == '\r') sb_puts(sb, "\\r");
        else if (c == '\t') sb_puts(sb, "\\t");
        else if (c >= 0x20 && c <= 0x7e) sb_putc(sb, (char)c);
        else sb_printf(sb, "\\x%02x", c);
    }
    sb_putc(sb, '"');
}

static void put_ints(StrBuf *sb, const int64_t *v, size_t n)
{
    sb_putc(sb, '[');
    for (size_t i = 0; i < n; i++) sb_printf(sb, "%s%lld", i ? " " : "", (long long)v[i]);
    sb_putc(sb, ']');
}

void dump_walk_put_lineset(StrBuf *sb, const CLineSet *s)
{
    put_ints(sb, s->v, s->n);
}

static const char *tf(bool b)
{
    return b ? "T" : "F";
}

void dump_walk_put_names(StrBuf *sb, const StrList *l)
{
    sb_putc(sb, '[');
    for (size_t i = 0; i < l->n; i++) {
        if (i) sb_putc(sb, ' ');
        dump_walk_put_q(sb, l->v[i]);
    }
    sb_putc(sb, ']');
}

static void put_event(StrBuf *sb, const CEvent *e)
{
    sb_printf(sb, "ev %s fn=", e->kind);
    dump_walk_put_q(sb, e->func);
    sb_printf(sb, " line=%lld ver=%d,%d value=%lld group=%lld name=", (long long)e->line, e->ver.level, e->ver.pk, (long long)e->value,
              (long long)e->group);
    dump_walk_put_q(sb, e->name);
    sb_puts(sb, " args=");
    put_ints(sb, e->args.v, e->args.n);
    sb_puts(sb, " tag=[");
    for (size_t i = 0; i < e->tag.n; i++) {
        if (i) sb_putc(sb, ' ');
        dump_walk_put_q(sb, e->tag.v[i].name);
        sb_printf(sb, ":%lld", (long long)e->tag.v[i].value);
    }
    sb_puts(sb, "] obj=");
    dump_walk_put_q(sb, e->obj);
    sb_puts(sb, " text=");
    dump_walk_put_q(sb, e->text);
    sb_putc(sb, '\n');
}

static int cmp_str(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

/* The keys of a map, sorted. The strings belong to the map. */
static const char **sorted_keys(const StrMap *m, size_t *n)
{
    const char **keys = util_xcalloc(smap_len(m) ? smap_len(m) : 1, sizeof *keys);
    size_t it = 0, k = 0;
    const char *key;
    SmapVal val;
    while (smap_next(m, &it, &key, &val)) keys[k++] = key;
    qsort(keys, k, sizeof *keys, cmp_str);
    *n = k;
    return keys;
}

static const CDispatch *g_disp;

static int cmp_disp(const void *a, const void *b)
{
    const CDispatch *x = &g_disp[*(const size_t *)a], *y = &g_disp[*(const size_t *)b];
    int c;
    if (x->line != y->line) return x->line < y->line ? -1 : 1;
    c = strcmp(x->table, y->table);
    return c ? c : strcmp(x->idx, y->idx);
}

static const CUnread *g_unread;

static int cmp_unread(const void *a, const void *b)
{
    const CUnread *x = &g_unread[*(const size_t *)a], *y = &g_unread[*(const size_t *)b];
    int c = strcmp(x->func, y->func);
    if (c) return c;
    return x->line < y->line ? -1 : (x->line > y->line ? 1 : 0);
}

/* The state block of a walker. */
void dump_walk_put_state(StrBuf *sb, const CWalker *w)
{
    size_t n;
    const char **keys;
    sb_puts(sb, "vers [");
    for (size_t i = 0; i < w->nvers; i++) sb_printf(sb, "%s%d,%d", i ? " " : "", w->vers[i].level, w->vers[i].pk);
    sb_puts(sb, "]\n");
    keys = sorted_keys(&w->live, &n);
    for (size_t i = 0; i < n; i++) {
        SmapVal v;
        smap_get(&w->live, keys[i], &v);
        sb_puts(sb, "live ");
        dump_walk_put_q(sb, keys[i]);
        sb_putc(sb, ' ');
        dump_walk_put_lineset(sb, v.p);
        sb_putc(sb, '\n');
    }
    free(keys);
    if (w->dispatch.n) {
        size_t *idx = util_xcalloc(w->dispatch.n, sizeof *idx);
        for (size_t i = 0; i < w->dispatch.n; i++) idx[i] = i;
        g_disp = w->dispatch.v;
        qsort(idx, w->dispatch.n, sizeof *idx, cmp_disp);
        for (size_t i = 0; i < w->dispatch.n; i++) {
            const CDispatch *d = &w->dispatch.v[idx[i]];
            sb_printf(sb, "disp %lld ", (long long)d->line);
            dump_walk_put_q(sb, d->table);
            sb_putc(sb, ' ');
            dump_walk_put_q(sb, d->idx);
            sb_puts(sb, " fn=");
            dump_walk_put_q(sb, d->fn);
            sb_puts(sb, " vals=");
            if (d->unknown) sb_puts(sb, "none");
            else dump_walk_put_lineset(sb, &d->vals);
            sb_putc(sb, '\n');
        }
        free(idx);
    }
    keys = sorted_keys(&w->assigned, &n);
    for (size_t i = 0; i < n; i++) {
        SmapVal v;
        const CAssigned *a;
        smap_get(&w->assigned, keys[i], &v);
        a = v.p;
        sb_puts(sb, "assigned ");
        dump_walk_put_q(sb, keys[i]);
        sb_printf(sb, " none=%s ", tf(a->has_none));
        dump_walk_put_lineset(sb, &a->vals);
        sb_putc(sb, '\n');
    }
    free(keys);
    sb_puts(sb, "unread [");
    if (w->unread_chars.n) {
        size_t *idx = util_xcalloc(w->unread_chars.n, sizeof *idx);
        for (size_t i = 0; i < w->unread_chars.n; i++) idx[i] = i;
        g_unread = w->unread_chars.v;
        qsort(idx, w->unread_chars.n, sizeof *idx, cmp_unread);
        for (size_t i = 0; i < w->unread_chars.n; i++) {
            const CUnread *u = &w->unread_chars.v[idx[i]];
            if (i) sb_putc(sb, ' ');
            sb_putc(sb, '(');
            dump_walk_put_q(sb, u->func);
            sb_printf(sb, " %lld)", (long long)u->line);
        }
        free(idx);
    }
    sb_puts(sb, "]\n");
    for (size_t vi = 0; vi < w->nvers; vi++) {
        keys = sorted_keys(&w->env[vi], &n);
        sb_printf(sb, "env %d,%d {", w->vers[vi].level, w->vers[vi].pk);
        for (size_t i = 0; i < n; i++) {
            SmapVal v;
            smap_get(&w->env[vi], keys[i], &v);
            if (i) sb_putc(sb, ' ');
            dump_walk_put_q(sb, keys[i]);
            sb_printf(sb, "=%lld", (long long)v.i);
        }
        sb_puts(sb, "}\n");
        free(keys);
    }
    sb_puts(sb, "stance ");
    if (w->stance) dump_walk_put_q(sb, w->stance);
    else sb_puts(sb, "none");
    sb_printf(sb, " direct=%s inline=", tf(w->stance_direct));
    if (w->inline_guard) {
        dump_walk_put_q(sb, w->inline_guard);
        sb_printf(sb, ",%s", tf(w->inline_guard_truth));
    } else {
        sb_puts(sb, "none");
    }
    sb_puts(sb, " decided=");
    {
        StrList d = {0};
        for (size_t i = 0; i < w->switch_decided.n; i++) strlist_push(&d, w->switch_decided.v[i]);
        if (d.n > 1) qsort(d.v, d.n, sizeof *d.v, cmp_str);
        dump_walk_put_names(sb, &d);
        strlist_free(&d);
    }
    sb_putc(sb, '\n');
}

/* One walk: the W header, the events or `raised`, and the live lines of the function. */
void dump_walk_one(StrBuf *sb, CWalker *w, const CFunc *fn, const CVer *base, size_t nbase, bool has_base)
{
    CEventVec evs;
    const char *err = NULL;
    bool ok = csrc_walker_walk(w, fn, has_base ? base : NULL, nbase, &evs, &err);
    const CLineSet *lv;
    sb_puts(sb, "W ");
    dump_walk_put_q(sb, fn->name);
    sb_puts(sb, " base=");
    if (!has_base) {
        sb_puts(sb, "none");
    } else {
        sb_putc(sb, '[');
        for (size_t i = 0; i < nbase; i++) sb_printf(sb, "%s(%d %d)", i ? " " : "", base[i].level, base[i].pk);
        sb_putc(sb, ']');
    }
    sb_putc(sb, '\n');
    if (!ok) {
        sb_printf(sb, "raised %s\n", err);
    } else {
        for (size_t i = 0; i < evs.n; i++) put_event(sb, &evs.v[i]);
        csrc_events_free(&evs);
    }
    lv = csrc_walker_live(w, fn->name);
    sb_puts(sb, "lf ");
    if (lv) dump_walk_put_lineset(sb, lv);
    else sb_puts(sb, "none");
    sb_putc(sb, '\n');
}

/* ---- the sweep ---- */

static int char_of_file(const char *fname)
{
    PyReMatch *m = pyre_match(pyre_cached("^(?:s_pl([0-9a-fA-F]{2})|(?:shl|pls)([0-9a-fA-F]{2})_.*)\\.c$", 0), fname, 0, PYRE_END);
    int64_t v = -1;
    if (m) {
        char *g = pyre_m_group(m, 1);
        if (!g) g = pyre_m_group(m, 2);
        if (!util_py_int(g, 16, &v)) util_die("sweep: bad character id in %s", fname);
        free(g);
        pyre_match_free(m);
    }
    return (int)v;
}

static void sweep_file(const char *root, const char *src_dir, const char *out_dir, const char *fname, int64_t k, McDefs **defs_cache)
{
    char *path = util_path_join(src_dir, fname);
    McSrc *src = move_catalog_src_load(path);
    StrBuf out;
    StrMap empty_defs;
    const StrMap *defs = &empty_defs;
    int cid = char_of_file(fname);
    size_t nfun = 0, nchosen = 0;
    const CFunc **chosen;
    static const CVer all4[4] = {{0, 0}, {0, 1}, {1, 0}, {1, 1}};
    static const int64_t type_vals[2] = {0, 1};
    CNameVals extra;
    StrMap form_env, start;
    CWalkerOpts oa, ob, oc;
    CWalker *ws[3];
    static const char *const labels[3] = {"a", "b", "c"};
    char *stem, *file, *outpath;
    size_t it = 0;
    const char *key;
    SmapVal val;
    smap_init(&empty_defs);
    sb_init(&out);
    stem = util_xstrndup(fname, strlen(fname) - 2);
    sb_printf(&out, "# walk/sweep/%s.txt\nfile %s\n", stem, fname);
    if (src) {
        if (cid >= 0) {
            if (!defs_cache[cid]) defs_cache[cid] = move_catalog_src_parse_defs(root, cid);
            defs = &defs_cache[cid]->values;
        } else {
            defs = &empty_defs;
        }
        nfun = smap_len(&src->funcs);
        chosen = util_xcalloc(nfun ? nfun : 1, sizeof *chosen);
        for (size_t idx = 0; smap_next(&src->funcs, &it, &key, &val); idx++)
            if ((int64_t)idx % k == 0) chosen[nchosen++] = val.p;
        sb_printf(&out, "functions %zu walked %zu\n", nfun, nchosen);
        memset(&oa, 0, sizeof oa);
        oa.defs = defs;
        oa.versions = all4;
        oa.nversions = 4;
        oa.refs = true;
        oa.ternary_targets = true;
        ob = oa;
        ob.stance = "air";
        smap_init(&start);
        smap_set(&start, "routine_2", smap_val_i(0));
        ob.start = &start;
        ob.standard = true;
        oc = oa;
        extra.name = "type";
        extra.vals = type_vals;
        extra.n = 2;
        oc.extra = &extra;
        oc.nextra = 1;
        smap_init(&form_env);
        smap_set(&form_env, "obj_flag", smap_val_i(1));
        oc.form_env = &form_env;
        oc.tables = &src->int_tables;
        oc.atck_tables = &src->int_tables;
        oc.has_sp_type = true;
        oc.sp_type = 1;
        ws[0] = csrc_walker_new(&oa);
        ws[1] = csrc_walker_new(&ob);
        ws[2] = csrc_walker_new(&oc);
        for (int wi = 0; wi < 3; wi++) {
            sb_printf(&out, "walker %s\n", labels[wi]);
            for (size_t i = 0; i < nchosen; i++) dump_walk_one(&out, ws[wi], chosen[i], NULL, 0, false);
            sb_printf(&out, "final %s\n", labels[wi]);
            dump_walk_put_state(&out, ws[wi]);
        }
        for (size_t i = 0; i < nchosen; i++) {
            StrList plain = csrc_referenced_functions(chosen[i], &src->funcs, &src->tables, NULL, 0, NULL, NULL, 0);
            CLineSet none = {0};
            const CLineSet *lv = csrc_walker_live(ws[0], chosen[i]->name);
            StrList withlive = csrc_referenced_functions(chosen[i], &src->funcs, &src->tables, NULL, 0, lv ? lv : &none, NULL, 0);
            sb_puts(&out, "R ");
            dump_walk_put_q(&out, chosen[i]->name);
            sb_puts(&out, " all=");
            dump_walk_put_names(&out, &plain);
            sb_puts(&out, " live=");
            dump_walk_put_names(&out, &withlive);
            sb_putc(&out, '\n');
            strlist_free(&plain);
            strlist_free(&withlive);
        }
        for (int wi = 0; wi < 3; wi++) csrc_walker_free(ws[wi]);
        smap_free(&start);
        smap_free(&form_env);
        free(chosen);
    }
    file = util_xstrndup(fname, strlen(fname) - 2);
    {
        char leaf[512];
        snprintf(leaf, sizeof leaf, "%s.txt", file);
        outpath = util_path_join(out_dir, leaf);
    }
    if (!util_write_bytes(outpath, out.s, out.len)) util_die("cannot write %s", outpath);
    free(outpath);
    free(file);
    free(stem);
    smap_free(&empty_defs);
    sb_free(&out);
    move_catalog_src_free(src);
    free(path);
}

int dump_walk(const DumpOpts *opts)
{
    const char *env = getenv("MVC2_DUMP_SAMPLE");
    int64_t k = 1;
    char *src_dir = util_path_join(opts->root, "src");
    char *out_dir = util_path_join(opts->out_dir, "walk/sweep");
    StrList files;
    McDefs *defs_cache[256];
    if (env && !util_py_int(env, 10, &k)) util_die("MVC2_DUMP_SAMPLE is not an integer: %s", env);
    if (k < 1) util_die("MVC2_DUMP_SAMPLE must be at least 1");
    if (!util_mkdirs(out_dir)) util_die("cannot create %s", out_dir);
    memset(defs_cache, 0, sizeof defs_cache);
    files = util_list_dir(src_dir, "*.c");
    for (size_t i = 0; i < files.n; i++) sweep_file(opts->root, src_dir, out_dir, files.v[i], k, defs_cache);
    for (size_t i = 0; i < 256; i++) move_catalog_src_defs_free(defs_cache[i]);
    strlist_free(&files);
    free(src_dir);
    free(out_dir);
    return 0;
}
