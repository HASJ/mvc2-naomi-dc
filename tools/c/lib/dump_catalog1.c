/* dump_catalog1: the sweep that checks the first half of move_catalog.c against move_catalog.py, and the printers of the results
 * that the replay of the recorded calls shares. `reader_dump --section catalog1` runs the sweep.
 *
 * The replay of the real calls is the scratch program handoff/catalog1_replay.c (untracked, built against libmvc2tools.a). It reads
 * the log that handoff/py/catalog1_record.py writes and prints through the functions of dump_catalog1.h.
 *
 * Result lines (the replay writes `call N name` before the lines of each call):
 *   = "s" | T | F | none | n | ["a" ...] | raised Name        a string, a bool, an optional int, a name list, an exception
 *   = var="v" default="d" n=N  /  form "id" value=n name=".." short=".." enter=".." setup=".."      parse_forms (or `= none`)
 *   = combos=[l,p ...] versions=N  /  version "key" "label" [l,p ...]                                _version_set
 *   = rows=N cmts=[..]  /  row [..]                                                                  _parse_sp_table
 *   = N  /  cmd name=".." kind=".." sp=none|n sym=".." notation=".." pks=[..] hyper=T|F air=T|F func=".." window=n ground=T|F
 *                                                                                                     parse_command_infos
 *   = N alts=none|{n:[..] ...}  /  cmd type=n notation=".." pks=[..] hyper=T|F air=T|F               _parse_commands
 *   = notation=".." pks=[..] hyper=T|F air=T|F alts=[..]                                              _twin_commands
 *   = type=none|n levels=none|{l,p:n ...}                                                             _entry_type_and_levels
 *   = none | stance="s" routine=none|n                                                                assist_start
 *   = {"ground":v "air":v}                                                                            _start_routine_2
 *   = events=N effects=N, then ev/ee lines, `seen [..]`, `text "name" len=N hash=H` (H the FNV-1a 64 of the bytes),
 *     `unread [("fn" n) ...]`, `missing [n ...]`, `open T|F`                                           _dfs_collect
 * The sweep, per file of src named s_plXX.c, shlXX_*.c or plsXX_*.c: the header `# catalog1/sweep/<stem>.txt`, `file <name>`,
 * `functions N walked M`, then for each walked function `C "name"` and the lines of its _Collected (or `= raised Name`). Each
 * function is the only root, with the combos (0,0) (0,1) (1,0) (1,1) and the defaults of every other option.
 * MVC2_DUMP_SAMPLE=K walks every K-th function of a file. */
#include "dump_catalog1.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dump_walk.h"
#include "pyre.h"

static void put_q(StrBuf *sb, const char *s)
{
    dump_walk_put_q(sb, s ? s : "");
}

static const char *tf(bool b)
{
    return b ? "T" : "F";
}

static void put_ints_vec(StrBuf *sb, const int64_t *v, size_t n)
{
    sb_putc(sb, '[');
    for (size_t i = 0; i < n; i++) sb_printf(sb, "%s%lld", i ? " " : "", (long long)v[i]);
    sb_putc(sb, ']');
}

static void put_pks(StrBuf *sb, uint32_t pks)
{
    int64_t v[2];
    size_t n = 0;
    if (pks & 1) v[n++] = 0;
    if (pks & 2) v[n++] = 1;
    put_ints_vec(sb, v, n);
}

static void put_vers(StrBuf *sb, const CVer *v, size_t n)
{
    sb_putc(sb, '[');
    for (size_t i = 0; i < n; i++) sb_printf(sb, "%s%d,%d", i ? " " : "", v[i].level, v[i].pk);
    sb_putc(sb, ']');
}

void dump_catalog1_put_str(StrBuf *sb, const char *s)
{
    sb_puts(sb, "= ");
    put_q(sb, s);
    sb_putc(sb, '\n');
}

void dump_catalog1_put_bool(StrBuf *sb, bool b)
{
    sb_printf(sb, "= %s\n", tf(b));
}

void dump_catalog1_put_optint(StrBuf *sb, bool has, int64_t v)
{
    if (has) sb_printf(sb, "= %lld\n", (long long)v);
    else sb_puts(sb, "= none\n");
}

void dump_catalog1_put_names(StrBuf *sb, const StrList *l)
{
    sb_puts(sb, "= ");
    dump_walk_put_names(sb, l);
    sb_putc(sb, '\n');
}

void dump_catalog1_put_raised(StrBuf *sb, const char *exc)
{
    sb_printf(sb, "= raised %s\n", exc);
}

void dump_catalog1_put_forms(StrBuf *sb, const McForms *f)
{
    if (!f) {
        sb_puts(sb, "= none\n");
        return;
    }
    sb_puts(sb, "= var=");
    put_q(sb, f->var);
    sb_puts(sb, " default=");
    put_q(sb, f->default_form);
    sb_printf(sb, " n=%zu\n", f->forms.n);
    for (size_t i = 0; i < f->forms.n; i++) {
        const McFormInfo *fi = &f->forms.v[i];
        sb_puts(sb, "form ");
        put_q(sb, fi->id);
        sb_printf(sb, " value=%lld name=", (long long)fi->value);
        put_q(sb, fi->name);
        sb_puts(sb, " short=");
        put_q(sb, fi->short_name);
        sb_puts(sb, " enter=");
        put_q(sb, fi->enter);
        sb_puts(sb, " setup=");
        put_q(sb, fi->enter_setup);
        sb_putc(sb, '\n');
    }
}

void dump_catalog1_put_version_set(StrBuf *sb, const McVersionSet *s)
{
    sb_puts(sb, "= combos=");
    put_vers(sb, s->combos.v, s->combos.n);
    sb_printf(sb, " versions=%zu\n", s->versions.n);
    for (size_t i = 0; i < s->versions.n; i++) {
        const McVersion *v = &s->versions.v[i];
        sb_puts(sb, "version ");
        put_q(sb, v->key);
        sb_putc(sb, ' ');
        put_q(sb, v->label);
        sb_putc(sb, ' ');
        put_vers(sb, v->combos.v, v->combos.n);
        sb_putc(sb, '\n');
    }
}

void dump_catalog1_put_sp_table(StrBuf *sb, const McSpTable *t)
{
    sb_printf(sb, "= rows=%zu cmts=", t->rows.n);
    dump_walk_put_names(sb, &t->cmts);
    sb_putc(sb, '\n');
    for (size_t i = 0; i < t->rows.n; i++) {
        sb_puts(sb, "row ");
        dump_walk_put_names(sb, &t->rows.v[i]);
        sb_putc(sb, '\n');
    }
}

void dump_catalog1_put_command_infos(StrBuf *sb, const McCommandInfoVec *v)
{
    sb_printf(sb, "= %zu\n", v->n);
    for (size_t i = 0; i < v->n; i++) {
        const McCommandInfo *c = &v->v[i];
        sb_puts(sb, "cmd name=");
        put_q(sb, c->name);
        sb_puts(sb, " kind=");
        put_q(sb, c->kind);
        if (c->has_sp_type) sb_printf(sb, " sp=%lld sym=", (long long)c->sp_type);
        else sb_puts(sb, " sp=none sym=");
        put_q(sb, c->sp_sym);
        sb_puts(sb, " notation=");
        put_q(sb, c->notation);
        sb_puts(sb, " pks=");
        put_pks(sb, c->pks);
        sb_printf(sb, " hyper=%s air=%s func=", tf(c->is_hyper), tf(c->is_air));
        put_q(sb, c->func);
        sb_printf(sb, " window=%lld ground=%s\n", (long long)c->window, tf(c->is_ground));
    }
}

void dump_catalog1_put_commands(StrBuf *sb, const McCommandMap *m, const McAlts *alts)
{
    sb_printf(sb, "= %zu alts=", m->n);
    if (!alts) {
        sb_puts(sb, "none");
    } else {
        sb_putc(sb, '{');
        for (size_t i = 0; i < alts->n; i++) {
            sb_printf(sb, "%s%lld:", i ? " " : "", (long long)alts->v[i].sp_type);
            dump_walk_put_names(sb, &alts->v[i].list);
        }
        sb_putc(sb, '}');
    }
    sb_putc(sb, '\n');
    for (size_t i = 0; i < m->n; i++) {
        const McCommand *c = &m->v[i].cmd;
        sb_printf(sb, "cmd type=%lld notation=", (long long)m->v[i].sp_type);
        put_q(sb, c->notation);
        sb_puts(sb, " pks=");
        put_pks(sb, c->pks);
        sb_printf(sb, " hyper=%s air=%s\n", tf(c->is_hyper), tf(c->is_air));
    }
}

void dump_catalog1_put_twin(StrBuf *sb, const McCommand *c, const StrList *alts)
{
    sb_puts(sb, "= notation=");
    put_q(sb, c->notation);
    sb_puts(sb, " pks=");
    put_pks(sb, c->pks);
    sb_printf(sb, " hyper=%s air=%s alts=", tf(c->is_hyper), tf(c->is_air));
    dump_walk_put_names(sb, alts);
    sb_putc(sb, '\n');
}

static void put_level_text(StrBuf *sb, const McLevelMap *lv)
{
    if (lv->is_none) {
        sb_puts(sb, "none");
        return;
    }
    sb_putc(sb, '{');
    for (size_t i = 0; i < lv->map.n; i++)
        sb_printf(sb, "%s%d,%d:%lld", i ? " " : "", lv->map.v[i].ver.level, lv->map.v[i].ver.pk, (long long)lv->map.v[i].level);
    sb_putc(sb, '}');
}

void dump_catalog1_put_entry_type(StrBuf *sb, bool has_type, int64_t type, const McLevelMap *lv)
{
    if (has_type) sb_printf(sb, "= type=%lld levels=", (long long)type);
    else sb_puts(sb, "= type=none levels=");
    put_level_text(sb, lv);
    sb_putc(sb, '\n');
}

void dump_catalog1_put_level_map(StrBuf *sb, const McLevelMap *lv)
{
    sb_puts(sb, "= ");
    put_level_text(sb, lv);
    sb_putc(sb, '\n');
}

void dump_catalog1_put_assist_start(StrBuf *sb, bool some, const McAssistStart *a)
{
    if (!some) {
        sb_puts(sb, "= none\n");
        return;
    }
    sb_puts(sb, "= stance=");
    put_q(sb, a->stance);
    if (a->has_routine) sb_printf(sb, " routine=%lld\n", (long long)a->routine);
    else sb_puts(sb, " routine=none\n");
}

void dump_catalog1_put_assist_air(StrBuf *sb, int air)
{
    sb_printf(sb, "= %s\n", air == MC_NONE ? "none" : tf(air != 0));
}

void dump_catalog1_put_start_routine_2(StrBuf *sb, const McOptMap *m)
{
    sb_puts(sb, "= {");
    for (size_t i = 0; i < m->n; i++) {
        if (i) sb_putc(sb, ' ');
        put_q(sb, m->v[i].key);
        if (m->v[i].has) sb_printf(sb, ":%lld", (long long)m->v[i].val);
        else sb_puts(sb, ":none");
    }
    sb_puts(sb, "}\n");
}

static void put_event_body(StrBuf *sb, const CEvent *e)
{
    sb_printf(sb, "%s fn=", e->kind);
    put_q(sb, e->func);
    sb_printf(sb, " line=%lld ver=%d,%d value=%lld group=%lld name=", (long long)e->line, e->ver.level, e->ver.pk, (long long)e->value,
              (long long)e->group);
    put_q(sb, e->name);
    sb_puts(sb, " args=");
    put_ints_vec(sb, e->args.v, e->args.n);
    sb_puts(sb, " tag=[");
    for (size_t i = 0; i < e->tag.n; i++) {
        if (i) sb_putc(sb, ' ');
        put_q(sb, e->tag.v[i].name);
        sb_printf(sb, ":%lld", (long long)e->tag.v[i].value);
    }
    sb_puts(sb, "] obj=");
    put_q(sb, e->obj);
    sb_puts(sb, " text=");
    put_q(sb, e->text);
}

void dump_catalog1_put_collected(StrBuf *sb, const McCollected *c)
{
    size_t it = 0;
    const char *key;
    SmapVal val;
    sb_printf(sb, "= events=%zu effects=%zu\n", c->events.n, c->effect_events.n);
    for (size_t i = 0; i < c->events.n; i++) {
        sb_puts(sb, "ev ");
        put_event_body(sb, &c->events.v[i]);
        sb_putc(sb, '\n');
    }
    for (size_t i = 0; i < c->effect_events.n; i++) {
        sb_puts(sb, "ee ");
        put_q(sb, c->effect_events.v[i].prefix);
        sb_putc(sb, ' ');
        put_event_body(sb, &c->effect_events.v[i].ev);
        sb_putc(sb, '\n');
    }
    sb_puts(sb, "seen ");
    dump_walk_put_names(sb, &c->funcs_seen);
    sb_putc(sb, '\n');
    while (smap_next(&c->texts, &it, &key, &val)) {
        const char *t = val.p;
        sb_puts(sb, "text ");
        put_q(sb, key);
        sb_printf(sb, " len=%zu hash=%016llx\n", strlen(t), (unsigned long long)util_fnv1a64(t, strlen(t)));
    }
    sb_puts(sb, "unread [");
    for (size_t i = 0; i < c->unread_chars.n; i++) {
        sb_printf(sb, "%s(", i ? " " : "");
        put_q(sb, c->unread_chars.v[i].func);
        sb_printf(sb, " %lld)", (long long)c->unread_chars.v[i].line);
    }
    sb_puts(sb, "]\nmissing ");
    put_ints_vec(sb, c->missing_idx.v, c->missing_idx.n);
    sb_printf(sb, "\nopen %s\n", tf(c->open_dispatch));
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
    int cid = char_of_file(fname);
    char *path, *stem, *outpath;
    StrBuf out;
    McSrc *src;
    static const CVer all4[4] = {{0, 0}, {0, 1}, {1, 0}, {1, 1}};
    if (cid < 0) return; /* only the character files are swept */
    path = util_path_join(src_dir, fname);
    src = move_catalog_src_load(path);
    sb_init(&out);
    stem = util_xstrndup(fname, strlen(fname) - 2);
    sb_printf(&out, "# catalog1/sweep/%s.txt\nfile %s\n", stem, fname);
    if (src) {
        size_t nfun = smap_len(&src->funcs), nchosen = 0, it = 0;
        const char *key;
        SmapVal val;
        McDefs *defs;
        const char **chosen = util_xcalloc(nfun ? nfun : 1, sizeof *chosen);
        if (!defs_cache[cid]) defs_cache[cid] = move_catalog_src_parse_defs(root, cid);
        defs = defs_cache[cid];
        for (size_t idx = 0; smap_next(&src->funcs, &it, &key, &val); idx++)
            if ((int64_t)idx % k == 0) chosen[nchosen++] = key;
        sb_printf(&out, "functions %zu walked %zu\n", nfun, nchosen);
        for (size_t i = 0; i < nchosen; i++) {
            McCollectOpts o;
            McCollected col;
            const char *err = NULL;
            bool ok;
            move_catalog_collect_opts_init(&o);
            move_catalog_collected_init(&col);
            ok = move_catalog_dfs_collect(&chosen[i], 1, src, defs, all4, 4, &o, &col, &err);
            sb_puts(&out, "C ");
            put_q(&out, chosen[i]);
            sb_putc(&out, '\n');
            if (ok) dump_catalog1_put_collected(&out, &col);
            else dump_catalog1_put_raised(&out, err);
            move_catalog_collected_free(&col);
        }
        free(chosen);
    }
    {
        char leaf[512];
        snprintf(leaf, sizeof leaf, "%s.txt", stem);
        outpath = util_path_join(out_dir, leaf);
    }
    if (!util_write_bytes(outpath, out.s, out.len)) util_die("cannot write %s", outpath);
    free(outpath);
    free(stem);
    sb_free(&out);
    move_catalog_src_free(src);
    free(path);
}

int dump_catalog1(const DumpOpts *opts)
{
    const char *env = getenv("MVC2_DUMP_SAMPLE");
    int64_t k = 1;
    char *src_dir = util_path_join(opts->root, "src");
    char *out_dir = util_path_join(opts->out_dir, "catalog1/sweep");
    StrList files;
    McDefs *defs_cache[256];
    if (env && !util_py_int(env, 10, &k)) util_die("MVC2_DUMP_SAMPLE is not an integer: %s", env);
    if (k < 1) util_die("MVC2_DUMP_SAMPLE must be at least 1");
    if (!util_mkdirs(out_dir)) util_die("cannot create %s", out_dir);
    memset(defs_cache, 0, sizeof defs_cache);
    files = util_list_dir(src_dir, "*.c");
    for (size_t i = 0; i < files.n; i++) sweep_file(opts->root, src_dir, out_dir, files.v[i], k, defs_cache);
    for (size_t i = 0; i < 256; i++) move_catalog_src_defs_free(defs_cache[i]);
    move_catalog_src_cache_clear();
    strlist_free(&files);
    free(src_dir);
    free(out_dir);
    return 0;
}
