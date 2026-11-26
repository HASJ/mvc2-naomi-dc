/* dump_fc: the sweep of flash_call, compared with handoff/py/fc_dump.py.
 *
 * The consts of a file are the generator's (_consts_for): mc._parse_defs(root, cid).values updated with the file's own
 * defines (cid from the name, 0 for s_play*.c). The states a function sets are the matches of
 * `\bpl_char_set2?\s*\(([^;]*)\)\s*;` in its text whose arguments 1 and 2 (_split_top, stripped) evaluate, distinct, in
 * order. A file's dump is:
 *   file <name>
 *   then per function k of the file, in order:
 *   call <k> <g:a=f1,f2;g:a=...>   the state_funcs passed: each state k sets, with every function of the file that sets
 *                                  it, in file order; when k sets none, 22:0=k
 *   = flash func=<q> line=<n> trigger=<q> state=<g>:<a> flag=<q> mask=<n> value=none|<n>
 *   | = none why=<q>               flash_call(src.funcs, state_funcs, src.tables, consts) and why_none[0]
 *   log <q(name)> <q(text)>        the unknown_log of the call
 * q() is dump_ct_q. Every line ends with "\n". */
#include "dump_fc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "calc_core.h"
#include "code_timing.h"
#include "code_timing_priv.h"
#include "csrc.h"
#include "dump_ct.h"
#include "move_catalog_src.h"

void dump_fc_result(StrBuf *sb, const FcCall *f)
{
    if (!f) {
        sb_puts(sb, "= none why=");
        dump_ct_q(sb, flash_call_why_none ? flash_call_why_none : "");
        sb_putc(sb, '\n');
        return;
    }
    sb_puts(sb, "= flash func=");
    dump_ct_q(sb, f->func);
    sb_printf(sb, " line=%lld trigger=", (long long)f->line);
    dump_ct_q(sb, f->trigger);
    sb_printf(sb, " state=%lld:%lld flag=", (long long)f->state.group, (long long)f->state.anim);
    dump_ct_q(sb, f->flag);
    sb_printf(sb, " mask=%lld value=", (long long)f->mask);
    if (f->has_value) sb_printf(sb, "%lld\n", (long long)f->value);
    else sb_puts(sb, "none\n");
}

static bool consts_lookup(void *ctx, const char *name, int64_t *out)
{
    SmapVal v;
    if (!smap_get(ctx, name, &v)) return false;
    *out = v.i;
    return true;
}

typedef VEC(CtAnim) AnimVec;

static bool anims_has(const AnimVec *l, const CtAnim *s)
{
    for (size_t i = 0; i < l->n; i++)
        if (l->v[i].group == s->group && l->v[i].anim == s->anim) return true;
    return false;
}

/* The distinct states a function sets, in order. */
static AnimVec sets_of(const CFunc *fn, const StrMap *consts)
{
    char *text = csrc_func_text(fn);
    PyReIter *iter = pyre_finditer(pyre_cached("\\bpl_char_set2?\\s*\\(([^;]*)\\)\\s*;", 0), text, 0, PYRE_END);
    PyReMatch *m;
    AnimVec out = {0};
    while ((m = pyre_iter_next(iter))) {
        char *g = pyre_m_group(m, 1);
        StrList args = ct_split_top(g, ',');
        if (args.n >= 3) {
            char *a1 = util_py_strip(args.v[1]), *a2 = util_py_strip(args.v[2]);
            CtAnim s;
            if (code_timing_evaluate(a1, consts_lookup, (void *)consts, &s.group) &&
                code_timing_evaluate(a2, consts_lookup, (void *)consts, &s.anim) && !anims_has(&out, &s))
                VEC_PUSH(&out, s);
            free(a1);
            free(a2);
        }
        strlist_free(&args);
        free(g);
        pyre_match_free(m);
    }
    pyre_iter_free(iter);
    free(text);
    return out;
}

static bool is_lower_hex(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

/* The character id of s_plXX.c; 0 for s_play.c and s_play_ef0.c. */
static int char_id_of(const char *name)
{
    char hex[3];
    hex[0] = name[4];
    hex[1] = hex[0] ? name[5] : 0;
    hex[2] = 0;
    if (!is_lower_hex(hex[0]) || !is_lower_hex(hex[1])) return 0;
    return (int)strtol(hex, NULL, 16);
}

void dump_fc_file(StrBuf *sb, const char *root, const char *name, const char *path)
{
    McSrc *src = move_catalog_src_load(path);
    McDefs *defs;
    StrMap consts, own;
    VEC(AnimVec) sets = {0};
    VEC(const char *) names = {0};
    size_t i = 0;
    const char *k;
    SmapVal v;
    if (!src) util_die("cannot read %s", path);
    defs = move_catalog_src_parse_defs(root, char_id_of(name));
    smap_copy(&consts, &defs->values);
    own = code_timing_parse_defines(src->stripped);
    while (smap_next(&own, &i, &k, &v)) smap_set(&consts, k, v);
    smap_free(&own);
    i = 0;
    while (smap_next(&src->funcs, &i, &k, &v)) {
        AnimVec s = sets_of(v.p, &consts);
        VEC_PUSH(&sets, s);
        VEC_PUSH(&names, k);
    }
    sb_printf(sb, "file %s\n", name);
    for (size_t f = 0; f < names.n; f++) {
        VEC(FcStateFuncs) sf = {0};
        FcCall *r;
        if (!sets.v[f].n) {
            FcStateFuncs e;
            memset(&e, 0, sizeof e);
            e.state.group = 22;
            e.state.anim = 0;
            strlist_push(&e.funcs, names.v[f]);
            VEC_PUSH(&sf, e);
        }
        for (size_t s = 0; s < sets.v[f].n; s++) {
            FcStateFuncs e;
            memset(&e, 0, sizeof e);
            e.state = sets.v[f].v[s];
            for (size_t g = 0; g < names.n; g++)
                if (anims_has(&sets.v[g], &e.state)) strlist_push(&e.funcs, names.v[g]);
            VEC_PUSH(&sf, e);
        }
        sb_printf(sb, "call %s ", names.v[f]);
        for (size_t s = 0; s < sf.n; s++) {
            sb_printf(sb, "%s%lld:%lld=", s ? ";" : "", (long long)sf.v[s].state.group, (long long)sf.v[s].state.anim);
            for (size_t g = 0; g < sf.v[s].funcs.n; g++) sb_printf(sb, "%s%s", g ? "," : "", sf.v[s].funcs.v[g]);
        }
        sb_putc(sb, '\n');
        code_timing_log_clear();
        r = flash_call_find(&src->funcs, sf.v, sf.n, &src->tables, &consts);
        dump_fc_result(sb, r);
        flash_call_free(r);
        dump_ct_log(sb, 0);
        for (size_t s = 0; s < sf.n; s++) strlist_free(&sf.v[s].funcs);
        VEC_FREE(&sf);
    }
    code_timing_log_clear();
    for (size_t f = 0; f < sets.n; f++) VEC_FREE(&sets.v[f]);
    VEC_FREE(&sets);
    VEC_FREE(&names);
    smap_free(&consts);
    code_timing_reader_caches_clear();
    move_catalog_src_free(src);
    move_catalog_src_defs_free(defs);
}

static bool ends_ci(const char *s, const char *ext)
{
    size_t n = strlen(s), e = strlen(ext);
    if (n < e) return false;
    for (size_t i = 0; i < e; i++) {
        char c = s[n - e + i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != ext[i]) return false;
    }
    return true;
}

int dump_fc_sweep(const char *root, const char *out, long lo, long hi)
{
    char *srcdir = util_path_join(root, "src"), *dir = util_path_join(out, "sweep");
    StrList all = util_list_dir(srcdir, "*.c"), names = {0};
    StrBuf sb;
    size_t calls = 0, files = 0, flashes = 0;
    calc_root_set(root);
    if (!util_mkdirs(dir)) util_die("cannot create %s", dir);
    sb_init(&sb);
    for (size_t i = 0; i < all.n; i++)
        if (util_startswith(all.v[i], "s_pl") && ends_ci(all.v[i], ".c")) strlist_push(&names, all.v[i]);
    for (size_t i = 0; i < names.n; i++) {
        char *path, *file, *stem;
        if ((long)i < lo || (hi >= 0 && (long)i >= hi)) continue;
        path = util_path_join(srcdir, names.v[i]);
        sb_clear(&sb);
        dump_fc_file(&sb, root, names.v[i], path);
        for (const char *p = sb.s; (p = strstr(p, "\ncall ")) != NULL; p++) calls++;
        for (const char *p = sb.s; (p = strstr(p, "\n= flash ")) != NULL; p++) flashes++;
        stem = util_xstrndup(names.v[i], strlen(names.v[i]) - 2);
        {
            StrBuf p;
            sb_init(&p);
            sb_printf(&p, "%s.txt", stem);
            file = util_path_join(dir, p.s);
            sb_free(&p);
        }
        if (!util_write_bytes(file, sb.s, sb.len)) util_die("cannot write %s", file);
        files++;
        free(file);
        free(stem);
        free(path);
    }
    printf("files %zu calls %zu flashes %zu\n", files, calls, flashes);
    sb_free(&sb);
    strlist_free(&all);
    strlist_free(&names);
    free(dir);
    free(srcdir);
    return 0;
}
