/* dump_rrf: the dumps of routine_run_float part A (FL), compared with handoff/py/rrf_dump.py.
 *
 * The cases files hold one operation a line: "arith <op> <a> <b>", "compare <op> <a> <b>", "f32 <double text>",
 * "toint <a>", "num <a>", "literal <text>", "dim <text>", "isfloat <name>", "fmac <stem>". An operand is n (None), g
 * (GROUND), i:<int>, f:<float32 repr> or d:<Dbl repr>. Each prints as "<line> -> <result>", the result one of
 * "v <value>" (the operand forms, None, GROUND, fptr:<table>+<off>), "unknown <q(why)>", "raised <class> <q(text)>", the
 * 0 or 1 of isfloat, or the sorted routine names of fmac.
 *
 * global.txt:
 *   members <n>, then "  " and float_members sorted and joined by " " when n > 0
 *   cases <n>, then the cases of cases/global.txt
 * char/<cid>.txt:
 *   char <cid>
 *   structs <n>, then "  <name> <members ...>" per struct of _file_tables(cid), in its order
 *   tables <n>, then per name "  <name> <count>" and per table
 *     "   dims [<d,...>] members <names...|-> stride <s> items <n> decay <result of FArr(t, 0, dims).decay()>"
 *     "    <q(item) ...>"
 *   texts <n>: the texts of the file's code_timing trees as in rr_dump --section expr; per text
 *     "t <a><b><p> <q(text)>"  a: touches_float(tree, {}, the file's tables named once), b: touches_float(tree,
 *                             {"$float": the floatvars of the cases file}, {}), p: _pure(tree)
 *     "r <q(text)>"            parse_expr refused it;  "x <q(text)>" it raised ValueError
 *   cases <n>, then the cases of cases/<cid>.txt after its first line ("floatvars <names>"). */
#include "dump_rrf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "calc_core.h"
#include "code_timing.h"
#include "code_timing_priv.h"
#include "csrc.h"
#include "dump_ct.h"
#include "pyfloat.h"
#include "routine_run.h"
#include "routine_run_float.h"
#include "util.h"

static struct {
    size_t chars, tables, texts, cases;
} counts;

static void write_file(const char *dir, const char *name, const StrBuf *sb)
{
    char *path = util_path_join(dir, name);
    if (!util_mkdirs(dir)) util_die("cannot create %s", dir);
    if (!util_write_bytes(path, sb->s ? sb->s : "", sb->len)) util_die("cannot write %s", path);
    free(path);
}

static StrList read_lines(const char *path)
{
    char *text = util_read_text(path);
    StrList l;
    if (!text) util_die("cannot read %s", path);
    l = util_py_split(text, "\n");
    if (l.n && !l.v[l.n - 1][0]) {
        free(l.v[l.n - 1]);
        l.n--;
    }
    free(text);
    return l;
}

static void put_val(StrBuf *sb, CalcVal v)
{
    switch (v.kind) {
    case CV_NONE: sb_puts(sb, "None"); break;
    case CV_GROUND: sb_puts(sb, "GROUND"); break;
    case CV_DBL:
        sb_puts(sb, "d:");
        pyfloat_repr_sb(sb, v.u.d);
        break;
    case CV_F32:
        sb_puts(sb, "f:");
        pyfloat_repr_sb(sb, (double)v.u.f);
        break;
    case CV_INT: sb_printf(sb, "i:%lld", (long long)v.u.i); break;
    case CV_FARR:
    case CV_FPTR:
    case CV_FSTRUCT: routine_run_val_repr(v, sb); break;
    default: util_die("dump_rrf: no format for kind %d", v.kind);
    }
}

static CalcVal parse_val(const char *s)
{
    int64_t i;
    double d;
    char *err = NULL;
    if (!strcmp(s, "n")) return calc_none();
    if (!strcmp(s, "g")) return routine_run_val_ground();
    if (!strncmp(s, "i:", 2) && util_py_int(s + 2, 10, &i)) return calc_int(i);
    if ((!strncmp(s, "f:", 2) || !strncmp(s, "d:", 2)) && pyfloat_from_str(s + 2, &d, &err))
        return s[0] == 'f' ? calc_f32((float)d) : calc_dbl(d);
    util_die("dump_rrf: bad operand %s", s);
    return calc_none();
}

/* the result of a call: "v <value>", "unknown <q>" or "raised <cls> <q>" */
static void put_result(StrBuf *sb, RrStatus st, CalcVal v)
{
    if (st == RS_OK) {
        sb_puts(sb, "v ");
        put_val(sb, v);
    } else if (st == RS_UNKNOWN) {
        sb_puts(sb, "unknown ");
        dump_ct_q(sb, routine_run_err.why ? routine_run_err.why : "");
    } else {
        sb_printf(sb, "raised %s ", routine_run_err.cls ? routine_run_err.cls : "?");
        dump_ct_q(sb, routine_run_err.why ? routine_run_err.why : "");
    }
    routine_run_err_clear();
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }

static void put_sorted(StrBuf *sb, const CalcSet *s)
{
    size_t it = 0, n = 0;
    CalcSym k;
    const char **v = util_xmalloc((calc_set_len(s) + 1) * sizeof *v);
    while (calc_set_next(s, &it, &k)) v[n++] = k;
    qsort(v, n, sizeof *v, cmp_str);
    for (size_t i = 0; i < n; i++) {
        if (i) sb_putc(sb, ' ');
        sb_puts(sb, v[i]);
    }
    free(v);
}

static void run_case(StrBuf *sb, const char *line)
{
    const char *sp = strchr(line, ' ');
    size_t oplen = sp ? (size_t)(sp - line) : strlen(line);
    const char *rest = sp ? sp + 1 : "";
    char op[16];
    CalcVal v = calc_none();
    RrStatus st;
    if (oplen >= sizeof op) util_die("dump_rrf: bad case %s", line);
    memcpy(op, line, oplen);
    op[oplen] = 0;
    sb_puts(sb, line);
    sb_puts(sb, " -> ");
    if (!strcmp(op, "arith") || !strcmp(op, "compare")) {
        StrList p = util_py_split(rest, " ");
        if (p.n != 3) util_die("dump_rrf: bad case %s", line);
        st = (op[0] == 'a' ? rrf_arith : rrf_compare)(p.v[0], parse_val(p.v[1]), parse_val(p.v[2]), &v);
        put_result(sb, st, v);
        strlist_free(&p);
    } else if (!strcmp(op, "f32")) {
        double d;
        char *err = NULL;
        float f = 0;
        if (!pyfloat_from_str(rest, &d, &err)) util_die("dump_rrf: bad case %s", line);
        st = rrf_f32(d, &f);
        put_result(sb, st, calc_f32(f));
    } else if (!strcmp(op, "toint")) {
        st = rrf_to_int(parse_val(rest), &v);
        put_result(sb, st, v);
    } else if (!strcmp(op, "num")) {
        v = parse_val(rest);
        st = rrf_num(v);
        put_result(sb, st, v);
    } else if (!strcmp(op, "literal")) {
        st = rrf_literal(rest, &v);
        put_result(sb, st, v);
    } else if (!strcmp(op, "dim")) {
        int64_t d = 0;
        int r = rrf_dim(rest, &d);
        if (r < 0) {
            char *t = util_py_strip(rest);
            sb_puts(sb, "raised ValueError ");
            dump_ct_q(sb, t);
            free(t);
        } else {
            put_result(sb, RS_OK, r ? calc_int(d) : calc_none());
        }
    } else if (!strcmp(op, "isfloat")) {
        sb_printf(sb, "%d", rrf_is_float_name(rest) ? 1 : 0);
    } else if (!strcmp(op, "fmac")) {
        put_sorted(sb, rrf_fmac_routines(rest));
    } else {
        util_die("dump_rrf: bad case %s", line);
    }
    sb_putc(sb, '\n');
    counts.cases++;
}

static void seen_add(StrMap *seen, const char *t)
{
    if (!smap_get(seen, t, NULL)) smap_set(seen, t, smap_val_i(1));
}

static void collect_texts(const CtNode *n, StrMap *seen)
{
    StrList pieces = ct_split_top(n->text, ';');
    seen_add(seen, n->text);
    for (size_t i = 0; i < pieces.n; i++) seen_add(seen, pieces.v[i]);
    for (size_t i = 0; i <= pieces.n; i++) {
        CtAssign sa = ct_split_assign(i == 0 ? n->text : pieces.v[i - 1]);
        seen_add(seen, sa.rhs);
        ct_assign_free(&sa);
    }
    strlist_free(&pieces);
    if (n->a) collect_texts(n->a, seen);
    if (n->b) collect_texts(n->b, seen);
    for (size_t i = 0; i < n->items.n; i++) collect_texts(n->items.v[i], seen);
}

static void dump_texts(StrBuf *sb, const char *root, int cid, const CalcMap *vars1, const StrMap *tabs1, const CalcMap *vars2)
{
    char rel[32], *path, *raw;
    StrMap seen;
    smap_init(&seen);
    snprintf(rel, sizeof rel, "src/s_pl%02x.c", cid);
    path = util_path_join(root, rel);
    raw = util_read_text(path);
    free(path);
    if (raw) {
        char *stripped = csrc_strip_comments(raw);
        StrMap funcs = csrc_parse_functions(stripped);
        size_t it = 0;
        const char *k;
        SmapVal v;
        while (smap_next(&funcs, &it, &k, &v)) {
            const CtNode *tree;
            if (code_timing_tree(v.p, &tree) == CT_OK) collect_texts(tree, &seen);
            else code_timing_err_clear();
        }
        code_timing_reader_caches_clear(); /* before the CFuncs go */
        csrc_funcs_free(&funcs);
        free(stripped);
        free(raw);
    }
    sb_printf(sb, "texts %zu\n", smap_len(&seen));
    {
        size_t it = 0;
        const char *t;
        SmapVal v;
        while (smap_next(&seen, &it, &t, &v)) {
            const RrExpr *tree = NULL;
            RrStatus st = routine_run_parse_expr(t, &tree);
            counts.texts++;
            if (st == RS_OK)
                sb_printf(sb, "t %d%d%d ", rrf_touches_float(tree, vars1, tabs1) ? 1 : 0,
                          rrf_touches_float(tree, vars2, NULL) ? 1 : 0, rrf_pure(tree) ? 1 : 0);
            else
                sb_puts(sb, st == RS_UNKNOWN ? "r " : "x ");
            routine_run_err_clear();
            dump_ct_q(sb, t);
            sb_putc(sb, '\n');
        }
    }
    smap_free(&seen);
}

static void dump_char(StrBuf *sb, const char *root, int cid, const StrList *cases, CalcArena *arena)
{
    const RrfFileTables *ft = rrf_file_tables(cid);
    size_t it = 0;
    const char *k;
    SmapVal v;
    StrMap single;
    CalcMap *vars1 = calc_map_new(), *vars2 = calc_map_new();
    CalcSet *fvars = calc_set_new();
    CalcVal names = {0};
    sb_printf(sb, "char %02x\nstructs %zu\n", cid, smap_len(&ft->structs));
    while (smap_next(&ft->structs, &it, &k, &v)) {
        const StrList *m = v.p;
        sb_printf(sb, "  %s ", k);
        for (size_t i = 0; i < m->n; i++) sb_printf(sb, i ? " %s" : "%s", m->v[i]);
        sb_putc(sb, '\n');
    }
    sb_printf(sb, "tables %zu\n", smap_len(&ft->tables));
    smap_init(&single);
    it = 0;
    while (smap_next(&ft->tables, &it, &k, &v)) {
        const RrfTableList *l = v.p;
        sb_printf(sb, "  %s %zu\n", k, l->n);
        if (l->n == 1) smap_set(&single, k, smap_val_p(l->v[0]));
        for (size_t i = 0; i < l->n; i++) {
            const RrfTable *t = l->v[i];
            CalcVal arr = rrf_table_arr(arena, t), out = calc_none();
            RrStatus st;
            counts.tables++;
            sb_puts(sb, "   dims [");
            for (int d = 0; d < t->ndims; d++) sb_printf(sb, d ? ",%ld" : "%ld", (long)t->dims[d]);
            sb_puts(sb, "] members ");
            if (t->has_members)
                for (size_t m = 0; m < t->members.n; m++) sb_printf(sb, m ? " %s" : "%s", t->members.v[m]);
            else
                sb_putc(sb, '-');
            sb_printf(sb, " stride %lld items %zu decay ", (long long)rrf_stride(t), t->items.n);
            st = rrf_decay(arena, arr.u.fref, &out);
            put_result(sb, st, out);
            sb_puts(sb, "\n    ");
            for (size_t m = 0; m < t->items.n; m++) {
                if (m) sb_putc(sb, ' ');
                dump_ct_q(sb, t->items.v[m]);
            }
            sb_putc(sb, '\n');
        }
    }
    if (!cases->n || strncmp(cases->v[0], "floatvars", 9)) util_die("dump_rrf: the cases of %02x have no floatvars line", cid);
    {
        StrList p = util_py_split(cases->v[0], " ");
        for (size_t i = 1; i < p.n; i++)
            if (p.v[i][0]) calc_set_add(fvars, calc_sym(p.v[i]));
        strlist_free(&p);
    }
    names.kind = CV_NAMES;
    names.u.names = fvars;
    calc_map_set(vars2, calc_sym("$float"), names);
    dump_texts(sb, root, cid, vars1, &single, vars2);
    sb_printf(sb, "cases %zu\n", cases->n - 1);
    for (size_t i = 1; i < cases->n; i++) run_case(sb, cases->v[i]);
    smap_free(&single);
    calc_map_free(vars1);
    calc_map_free(vars2);
    calc_set_free(fvars);
}

int dump_rrf(const char *root, const char *cases, const char *out, int lo, int hi)
{
    StrBuf sb;
    char *path, *chardir;
    StrList g;
    CalcArena *arena = calc_arena_new();
    const CalcSet *mem = rrf_float_members();
    sb_init(&sb);
    sb_printf(&sb, "members %zu\n", calc_set_len(mem));
    if (calc_set_len(mem)) {
        sb_puts(&sb, "  ");
        put_sorted(&sb, mem);
        sb_putc(&sb, '\n');
    }
    path = util_path_join(cases, "global.txt");
    g = read_lines(path);
    free(path);
    sb_printf(&sb, "cases %zu\n", g.n);
    for (size_t i = 0; i < g.n; i++) run_case(&sb, g.v[i]);
    strlist_free(&g);
    write_file(out, "global.txt", &sb);
    chardir = util_path_join(out, "char");
    for (int cid = lo; cid <= hi; cid++) {
        char name[16];
        StrList c;
        snprintf(name, sizeof name, "%02x.txt", cid);
        path = util_path_join(cases, name);
        c = read_lines(path);
        free(path);
        sb_clear(&sb);
        dump_char(&sb, root, cid, &c, arena);
        write_file(chardir, name, &sb);
        strlist_free(&c);
        counts.chars++;
    }
    printf("chars %zu tables %zu texts %zu cases %zu\n", counts.chars, counts.tables, counts.texts, counts.cases);
    free(chardir);
    sb_free(&sb);
    calc_arena_free(arena);
    return 0;
}

/* ---- the float tables a routine sees (FL part B), compared with handoff/py/calc_record.py --stage float ----
 * <out>/<cid>.txt: "char <cid>", then per routine (None first, then the routines of src/s_pl<cid>.c in order)
 * "fn <name|-> <n>" and per table of float_tables(m, fn), in its order,
 * "  <name> own|file dims [<d,...>] members <names...|-> stride <s> items <n>", and for an own table "    <q(item) ...>". */
int dump_rrf_tables(const char *root, const char *out, int lo, int hi)
{
    size_t nfns = 0, ntabs = 0;
    for (int cid = lo; cid <= hi; cid++) {
        FdPlDatCharData data;
        RrMachine m;
        const RrfFileTables *ft = rrf_file_tables(cid);
        StrBuf sb;
        StrMap funcs;
        char rel[32], name[16], *path, *raw, *stripped = NULL;
        bool have = false;
        memset(&data, 0, sizeof data);
        memset(&m, 0, sizeof m);
        data.char_id = cid;
        m.data = &data;
        sb_init(&sb);
        sb_printf(&sb, "char %02x\n", cid);
        snprintf(rel, sizeof rel, "src/s_pl%02x.c", cid);
        path = util_path_join(root, rel);
        raw = util_read_text(path);
        free(path);
        smap_init(&funcs);
        if (raw) {
            stripped = csrc_strip_comments(raw);
            smap_free(&funcs);
            funcs = csrc_parse_functions(stripped);
            have = true;
        }
        for (size_t it = 0, first = 1;; first = 0) {
            const CFunc *fn = NULL;
            const StrMap *hit;
            size_t jt = 0;
            const char *k;
            SmapVal v;
            if (!first) {
                const char *fk;
                SmapVal fv;
                if (!smap_next(&funcs, &it, &fk, &fv)) break;
                fn = fv.p;
            }
            hit = rrf_float_tables(&m, fn);
            nfns++;
            sb_printf(&sb, "fn %s %zu\n", fn ? fn->name : "-", smap_len(hit));
            while (smap_next(hit, &jt, &k, &v)) {
                const RrfTable *t = v.p;
                SmapVal lv;
                bool own = !(smap_get(&ft->tables, k, &lv) && ((const RrfTableList *)lv.p)->n == 1 &&
                             ((const RrfTableList *)lv.p)->v[0] == t);
                ntabs++;
                sb_printf(&sb, "  %s %s dims [", k, own ? "own" : "file");
                for (int d = 0; d < t->ndims; d++) sb_printf(&sb, d ? ",%ld" : "%ld", (long)t->dims[d]);
                sb_puts(&sb, "] members ");
                if (t->has_members)
                    for (size_t i = 0; i < t->members.n; i++) sb_printf(&sb, i ? " %s" : "%s", t->members.v[i]);
                else
                    sb_putc(&sb, '-');
                sb_printf(&sb, " stride %lld items %zu\n", (long long)rrf_stride(t), t->items.n);
                if (own) {
                    sb_puts(&sb, "    ");
                    for (size_t i = 0; i < t->items.n; i++) {
                        if (i) sb_putc(&sb, ' ');
                        dump_ct_q(&sb, t->items.v[i]);
                    }
                    sb_putc(&sb, '\n');
                }
            }
        }
        snprintf(name, sizeof name, "%02x.txt", cid);
        write_file(out, name, &sb);
        sb_free(&sb);
        if (have) csrc_funcs_free(&funcs);
        else smap_free(&funcs);
        free(stripped);
        free(raw);
    }
    printf("tables chars %d routines %zu tables %zu\n", hi - lo + 1, nfns, ntabs);
    return 0;
}
