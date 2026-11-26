/* dump_sh: the sweep of shot_hit over every src/shl*.c and pls*.c, and the lines handoff/py/sh_sweep.py prints.
 *
 * For each file (the names sorted), "file <name>", then for each group of anchors: every routine of the file that calls
 * pl_char_set or pl_char_set2 alone, in the file's order, then all of them together when there are several (the first
 * routine of the file when none calls it). For each group, with A = q(the anchors joined by ","):
 *
 *   call family A          shot_family
 *   call owner A           shot_owner_stop
 *   call lag A             shot_register_lag, with boxed(g, a) = None if a % 7 == 3 else (g + a) % 4 != 0
 *   call atck_no A none none   shot_atck_no without a target or a level
 *   call atck_no A none 1      with the level 1
 *   call atck_no A G N none    with the target (G, N), the first pl_char_set of the anchors whose arguments are numbers
 *   call rearm A           shot_rearm, with the stripped texts of the character's pls files as aux_texts
 *
 * Each call line is followed by its result line ("= ...", the printers below) and "log <q(name)> <q(text)>" for each
 * entry of unknown_log the call added. consts are those of the generator's _consts_for: _parse_defs(root, cid).values
 * updated with the file's own defines. */
#include "dump_sh.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "calc_core.h"
#include "code_timing_priv.h"
#include "csrc.h"
#include "dump_ct.h"
#include "move_catalog_src.h"

void dump_sh_family(StrBuf *sb, bool found, const StrList *family)
{
    char *j;
    if (!found) {
        sb_puts(sb, "= none\n");
        return;
    }
    j = strlist_join(family, ",");
    sb_puts(sb, "= ");
    dump_ct_q(sb, j);
    sb_putc(sb, '\n');
    free(j);
}

void dump_sh_tri(StrBuf *sb, int v)
{
    sb_puts(sb, v > 0 ? "= T\n" : v == 0 ? "= F\n" : "= none\n");
}

void dump_sh_int(StrBuf *sb, bool found, int64_t v)
{
    if (found) sb_printf(sb, "= %lld\n", (long long)v);
    else sb_puts(sb, "= none\n");
}

void dump_sh_rearm(StrBuf *sb, CtStatus st, bool found, const ShotRearm *r)
{
    if (st != CT_OK) {
        if (st == CT_UNSUPPORTED) {
            sb_puts(sb, "= raised Unsupported ");
            dump_ct_q(sb, code_timing_err.text ? code_timing_err.text : "");
        } else {
            sb_printf(sb, "= raised %s ", code_timing_err.cls ? code_timing_err.cls : "_NoEval");
            dump_ct_q(sb, code_timing_err.repr ? code_timing_err.repr : "_NoEval()");
        }
        sb_putc(sb, '\n');
        code_timing_err_clear();
        return;
    }
    if (!found) sb_puts(sb, "= none\n");
    else sb_printf(sb, "= %lld %lld %s\n", (long long)r->hits, (long long)r->period, r->pre_dec ? "T" : "F");
}

static bool consts_lookup(void *ctx, const char *name, int64_t *out)
{
    SmapVal v;
    if (!smap_get(ctx, name, &v)) return false;
    *out = v.i;
    return true;
}

/* the first pl_char_set( w, g, a ) of fn whose g and a are numbers */
static bool first_set(const CFunc *fn, const StrMap *consts, CtAnim *out)
{
    char *text = csrc_func_text(fn);
    PyReIter *iter = pyre_finditer(pyre_cached("\\bpl_char_set2?\\s*\\(([^;]*)\\)\\s*;", 0), text, 0, PYRE_END);
    PyReMatch *m;
    bool found = false;
    while (!found && (m = pyre_iter_next(iter))) {
        char *g = pyre_m_group(m, 1);
        StrList args = ct_split_top(g, ',');
        if (args.n >= 3) {
            char *a1 = util_py_strip(args.v[1]), *a2 = util_py_strip(args.v[2]);
            if (code_timing_evaluate(a1, consts_lookup, (void *)consts, &out->group) &&
                code_timing_evaluate(a2, consts_lookup, (void *)consts, &out->anim))
                found = true;
            free(a1);
            free(a2);
        }
        strlist_free(&args);
        free(g);
        pyre_match_free(m);
    }
    pyre_iter_free(iter);
    free(text);
    return found;
}

static int sweep_boxed(void *ctx, int64_t g, int64_t a)
{
    (void)ctx;
    if (util_py_mod(a, 7) == 3) return -1;
    return util_py_mod(util_add(g, a), 4) != 0;
}

static bool is_lower_hex(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

/* the character id of shlXX_YY.c and plsXX_YY.c; 0 when the name holds none */
static int char_id_of(const char *name)
{
    char hex[3];
    hex[0] = name[3];
    hex[1] = hex[0] ? name[4] : 0;
    hex[2] = 0;
    if (!is_lower_hex(hex[0]) || !is_lower_hex(hex[1])) return 0;
    return (int)strtol(hex, NULL, 16);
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

static void call_head(StrBuf *sb, const char *kind, const char *anchors)
{
    code_timing_log_clear();
    sb_printf(sb, "call %s ", kind);
    dump_ct_q(sb, anchors);
}

static void dump_group(StrBuf *sb, McSrc *src, const StrList *anchors, const StrMap *consts, const StrList *aux)
{
    char *a = strlist_join(anchors, ",");
    StrList fam;
    bool found;
    int64_t v;
    int64_t level = 1;
    CtAnim target;
    bool has_target = false;
    ShotRearm r;
    CtStatus st;
    for (size_t i = 0; i < anchors->n && !has_target; i++) {
        const CFunc *fn = csrc_func_get(&src->funcs, anchors->v[i]);
        if (fn) has_target = first_set(fn, consts, &target);
    }
    call_head(sb, "family", a);
    sb_putc(sb, '\n');
    found = shot_hit_family(&src->funcs, anchors, &src->tables, &fam);
    dump_sh_family(sb, found, &fam);
    strlist_free(&fam);
    dump_ct_log(sb, 0);
    call_head(sb, "owner", a);
    sb_putc(sb, '\n');
    dump_sh_tri(sb, shot_hit_owner_stop(&src->funcs, anchors, &src->tables));
    dump_ct_log(sb, 0);
    call_head(sb, "lag", a);
    sb_putc(sb, '\n');
    found = shot_hit_register_lag(&src->funcs, anchors, sweep_boxed, NULL, &src->tables, consts, src->stripped, &v);
    dump_sh_int(sb, found, v);
    dump_ct_log(sb, 0);
    call_head(sb, "atck_no", a);
    sb_puts(sb, " none none\n");
    found = shot_hit_atck_no(&src->funcs, anchors, NULL, NULL, &src->tables, consts, src->stripped, &v);
    dump_sh_int(sb, found, v);
    dump_ct_log(sb, 0);
    call_head(sb, "atck_no", a);
    sb_puts(sb, " none 1\n");
    found = shot_hit_atck_no(&src->funcs, anchors, NULL, &level, &src->tables, consts, src->stripped, &v);
    dump_sh_int(sb, found, v);
    dump_ct_log(sb, 0);
    if (has_target) {
        call_head(sb, "atck_no", a);
        sb_printf(sb, " %lld %lld none\n", (long long)target.group, (long long)target.anim);
        found = shot_hit_atck_no(&src->funcs, anchors, &target, NULL, &src->tables, consts, src->stripped, &v);
        dump_sh_int(sb, found, v);
        dump_ct_log(sb, 0);
    }
    call_head(sb, "rearm", a);
    sb_putc(sb, '\n');
    st = shot_hit_rearm(&src->funcs, anchors, &src->tables, aux, &found, &r);
    dump_sh_rearm(sb, st, found, &r);
    dump_ct_log(sb, 0);
    code_timing_log_clear();
    free(a);
}

void dump_sh_file(StrBuf *sb, const char *root, const char *name, const char *path)
{
    McSrc *src = move_catalog_src_load(path);
    int cid = char_id_of(name);
    McDefs *defs = move_catalog_src_parse_defs(root, cid);
    StrMap consts, own;
    StrList cands = {0}, aux = {0}, all, group;
    VEC(McSrc *) aux_srcs = {0};
    char *srcdir = util_path_join(root, "src");
    char prefix[16];
    size_t i = 0;
    const char *k;
    SmapVal v;
    if (!src) util_die("cannot read %s", path);
    smap_copy(&consts, &defs->values);
    own = code_timing_parse_defines(src->stripped);
    while (smap_next(&own, &i, &k, &v)) smap_set(&consts, k, v);
    smap_free(&own);
    snprintf(prefix, sizeof prefix, "pls%02x_", (unsigned)cid);
    all = util_list_dir(srcdir, "*.c");
    for (size_t j = 0; j < all.n; j++) {
        if (util_startswith(all.v[j], prefix) && ends_ci(all.v[j], ".c")) {
            char *p = util_path_join(srcdir, all.v[j]);
            McSrc *s = move_catalog_src_load(p);
            if (s) {
                strlist_push(&aux, s->stripped);
                VEC_PUSH(&aux_srcs, s);
            }
            free(p);
        }
    }
    strlist_free(&all);
    sb_printf(sb, "file %s\n", name);
    i = 0;
    while (smap_next(&src->funcs, &i, &k, &v)) {
        char *text = csrc_func_text(v.p);
        PyReMatch *m = pyre_search(pyre_cached("\\bpl_char_set2?\\s*\\(", 0), text, 0, PYRE_END);
        if (m) strlist_push(&cands, k);
        pyre_match_free(m);
        free(text);
    }
    if (!cands.n && smap_len(&src->funcs)) {
        i = 0;
        smap_next(&src->funcs, &i, &k, &v);
        strlist_push(&cands, k);
    }
    for (size_t j = 0; j < cands.n; j++) {
        memset(&group, 0, sizeof group);
        strlist_push(&group, cands.v[j]);
        dump_group(sb, src, &group, &consts, &aux);
        strlist_free(&group);
    }
    if (cands.n > 1) dump_group(sb, src, &cands, &consts, &aux);
    strlist_free(&cands);
    strlist_free(&aux);
    smap_free(&consts);
    code_timing_reader_caches_clear();
    for (size_t j = 0; j < aux_srcs.n; j++) move_catalog_src_free(aux_srcs.v[j]);
    VEC_FREE(&aux_srcs);
    move_catalog_src_free(src);
    move_catalog_src_defs_free(defs);
    free(srcdir);
}

static bool sweep_file(const char *name)
{
    return (util_startswith(name, "shl") || util_startswith(name, "pls")) && ends_ci(name, ".c");
}

int dump_sh_sweep(const char *root, const char *out, long lo, long hi)
{
    char *srcdir = util_path_join(root, "src"), *dir = util_path_join(out, "sweep");
    StrList all = util_list_dir(srcdir, "*.c"), names = {0};
    StrBuf sb;
    size_t calls = 0, files = 0;
    calc_root_set(root);
    sb_init(&sb);
    if (!util_mkdirs(dir)) util_die("cannot create %s", dir);
    for (size_t i = 0; i < all.n; i++)
        if (sweep_file(all.v[i])) strlist_push(&names, all.v[i]);
    for (size_t i = 0; i < names.n; i++) {
        char *path, *stem, *file, *dot;
        StrBuf p;
        if ((long)i < lo || (hi >= 0 && (long)i >= hi)) continue;
        path = util_path_join(srcdir, names.v[i]);
        sb_clear(&sb);
        dump_sh_file(&sb, root, names.v[i], path);
        for (const char *c = sb.s; (c = strstr(c, "\ncall ")) != NULL; c++) calls++;
        stem = util_xstrdup(names.v[i]);
        dot = strrchr(stem, '.');
        if (dot) *dot = '\0';
        sb_init(&p);
        sb_printf(&p, "%s.txt", stem);
        file = util_path_join(dir, p.s);
        if (!util_write_bytes(file, sb.s, sb.len)) util_die("cannot write %s", file);
        sb_free(&p);
        free(file);
        free(stem);
        free(path);
        files++;
    }
    printf("files %zu calls %zu\n", files, calls);
    sb_free(&sb);
    strlist_free(&all);
    strlist_free(&names);
    free(dir);
    free(srcdir);
    return 0;
}
