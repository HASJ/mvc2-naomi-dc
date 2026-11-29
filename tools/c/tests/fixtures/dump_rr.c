/* dump_rr: the model and expression dumps of routine_run (RR1), compared with handoff/py/rr_model_dump.py.
 *
 * A name list prints as "<label> <n>", then, when n > 0, "  " and the names sorted and joined by " ".
 *
 * model/global.txt:
 *   header pl_work.h <n>, then "  <field> <bits> s|u" per member (_header_types, in its order)
 *   engine_defs <n>, then "  <NAME> <q(text)>" per define (engine_defs, in its order)
 *
 * model/char/<cid>.txt, for the character's file src/s_pl<cid>.c:
 *   char <cid>
 *   header pl<cid>_def.h <n> ...       as above
 *   foreign, statics, tlocal           name lists: foreign_lw_writes(cid), file_statics, tlocal_statics of s_pl<cid>
 *   src missing                        (and nothing more) where the file is missing
 *   defines <n> ...                    file_defines of the stripped text, as engine_defs
 *   funcs <n>
 *   fw <func> <n> ...                  field_writes of each routine's text, a name list, in the file's order
 *   main <n> ...                       main_routine_writes(funcs, "pl<cid>_main"), a name list
 *   reach <n>                          then per name, "  <name> <n>" and its reach_of as a name list: every routine whose
 *                                      _local_tables is not empty, then every entry of those tables that is a routine of
 *                                      the file, each name once
 *   spawns <n>                         the stems of the shot files the file makes: the _IDENT_CALL_RE names that are not
 *                                      routines of the file and match _SPAWN_RE, cut to `(shl|pls)XX_YY`, sorted; per stem
 *   shot <stem> type_of <v|None>       shot_type_of(stem, [10, .., 17])
 *   writes <stem> <t|None> <n>         _shot_writes(stem, t) for t None, 0 to 7, then "  <field> <stem.c:line ...>" per
 *                                      field in its order
 *
 * expr/<stem>.txt, for one src file:
 *   file <name>
 *   texts <n>                          the distinct texts of the file's code_timing trees, in the order first seen (each
 *                                      node's text, its pieces at a top-level ";", and the last part of _split_assign of
 *                                      the text and of each piece: the texts of CT1's reader dump); per text:
 *   text <q(t)>
 *    pe <tree> | pe refused <q(why)> | pe raised ValueError <q(msg)>      parse_expr
 *    pure <0|1> <0|1>                  _pure and _pure_expr of the tree (only with a tree)
 *    fl <0|1>                          _is_float_text
 *    sc [<q>, ...]                     _split_commas
 *    decl <q(type)> <q(rest)> | decl - _DECL_RE.match
 * A tree prints as an s-expression: (num 5), (flt "1.0f"), (str), (id "x"), (mem <e> "a.b"), (idx <e> <i>),
 * (un|pre|post "<op>" <e>), (bin|assign "<op>" <l> <r>), (tern <c> <x> <y>), (cast ["w" ...] <e>), (comma [<e> ...]),
 * (addr|deref <e>), (call <f> [<arg> ...]). Every line ends with "\n". */
#include "dump_rr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "calc_core.h"
#include "code_timing.h"
#include "code_timing_priv.h"
#include "csrc.h"
#include "dump_ct.h"
#include "frame_data.h"
#include "move_catalog_src.h"
#include "pyjson.h"
#include "routine_run_priv.h"

static int cmp_str(const void *a, const void *b) { return strcmp(*(const char *const *)a, *(const char *const *)b); }

static void names_block(StrBuf *sb, const char *label, const CalcSet *s)
{
    size_t it = 0, n = 0;
    CalcSym k;
    const char **v = util_xmalloc((calc_set_len(s) + 1) * sizeof *v);
    while (calc_set_next(s, &it, &k)) v[n++] = k;
    qsort(v, n, sizeof *v, cmp_str);
    sb_printf(sb, "%s %zu\n", label, n);
    if (n) {
        sb_puts(sb, " ");
        for (size_t i = 0; i < n; i++) sb_printf(sb, " %s", v[i]);
        sb_putc(sb, '\n');
    }
    free(v);
}

static void types_block(StrBuf *sb, const char *name)
{
    const StrMap *t = rr_header_types(name);
    size_t it = 0;
    const char *k;
    SmapVal v;
    sb_printf(sb, "header %s %zu\n", name, smap_len(t));
    while (smap_next(t, &it, &k, &v))
        sb_printf(sb, "  %s %d %s\n", k, routine_run_width_bits(v.i), routine_run_width_signed(v.i) ? "s" : "u");
}

static void defines_block(StrBuf *sb, const char *label, const StrMap *d)
{
    size_t it = 0;
    const char *k;
    SmapVal v;
    sb_printf(sb, "%s %zu\n", label, smap_len(d));
    while (smap_next(d, &it, &k, &v)) {
        sb_printf(sb, "  %s ", k);
        dump_ct_q(sb, v.p);
        sb_putc(sb, '\n');
    }
}

static void writes_block(StrBuf *sb, const char *stem, bool has_type, int64_t t)
{
    const StrMap *w = routine_run_shot_writes(stem, has_type, t);
    size_t it = 0;
    const char *k;
    SmapVal v;
    if (has_type) sb_printf(sb, "writes %s %lld %zu\n", stem, (long long)t, smap_len(w));
    else sb_printf(sb, "writes %s None %zu\n", stem, smap_len(w));
    while (smap_next(w, &it, &k, &v)) {
        const StrList *l = v.p;
        sb_printf(sb, "  %s", k);
        for (size_t i = 0; i < l->n; i++) sb_printf(sb, " %s", l->v[i]);
        sb_putc(sb, '\n');
    }
}

static void model_char(StrBuf *sb, const char *root, int cid)
{
    char stem[16], name[32], buf[64];
    char *dir, *path;
    McSrc *src;
    const StrMap *funcs;
    size_t it = 0;
    const char *fname;
    SmapVal fv;
    StrMap order, stems;
    CalcSet *s;
    snprintf(stem, sizeof stem, "s_pl%02x", cid);
    sb_printf(sb, "char %02x\n", cid);
    snprintf(name, sizeof name, "pl%02x_def.h", cid);
    types_block(sb, name);
    names_block(sb, "foreign", routine_run_foreign_lw_writes(cid));
    names_block(sb, "statics", routine_run_file_statics(stem));
    s = routine_run_tlocal_statics(stem);
    names_block(sb, "tlocal", s);
    calc_set_free(s);
    dir = util_path_join(root, "src");
    snprintf(name, sizeof name, "%s.c", stem);
    path = util_path_join(dir, name);
    src = move_catalog_src_load(path);
    free(path);
    free(dir);
    if (!src) {
        sb_puts(sb, "src missing\n");
        return;
    }
    {
        StrMap d = routine_run_file_defines(src->stripped);
        defines_block(sb, "defines", &d);
        routine_run_defines_free(&d);
    }
    funcs = &src->funcs;
    sb_printf(sb, "funcs %zu\n", smap_len(funcs));
    while (smap_next(funcs, &it, &fname, &fv)) {
        char *text = csrc_func_text(fv.p);
        StrBuf label;
        s = routine_run_field_writes(text);
        sb_init(&label);
        sb_printf(&label, "fw %s", fname);
        names_block(sb, label.s, s);
        sb_free(&label);
        calc_set_free(s);
        free(text);
    }
    snprintf(buf, sizeof buf, "pl%02x_main", cid);
    s = routine_run_main_routine_writes(funcs, buf);
    names_block(sb, "main", s);
    calc_set_free(s);
    /* reach_of: the dispatchers, then the entries of their tables */
    smap_init(&order);
    {
        StrList entries = {0};
        it = 0;
        while (smap_next(funcs, &it, &fname, &fv)) {
            const StrMap *tabs;
            size_t ti = 0;
            const char *tname;
            SmapVal tv;
            if (code_timing_local_tables(fv.p, &tabs) != CT_OK) {
                code_timing_err_clear();
                continue;
            }
            if (!smap_len(tabs)) continue;
            if (!smap_get(&order, fname, NULL)) smap_set(&order, fname, smap_val_i(0));
            while (smap_next(tabs, &ti, &tname, &tv)) {
                const StrList *rows = tv.p;
                for (size_t i = 0; i < rows->n; i++)
                    if (smap_get(funcs, rows->v[i], NULL)) strlist_push(&entries, rows->v[i]);
            }
        }
        for (size_t i = 0; i < entries.n; i++)
            if (!smap_get(&order, entries.v[i], NULL)) smap_set(&order, entries.v[i], smap_val_i(0));
        strlist_free(&entries);
    }
    sb_printf(sb, "reach %zu\n", smap_len(&order));
    it = 0;
    while (smap_next(&order, &it, &fname, &fv)) {
        StrBuf label;
        s = routine_run_reach_of(funcs, fname);
        sb_init(&label);
        sb_printf(&label, "  %s", fname);
        names_block(sb, label.s, s);
        sb_free(&label);
        calc_set_free(s);
    }
    smap_free(&order);
    /* the shot files */
    smap_init(&stems);
    {
        PyReFindall calls = pyre_findall(rr_ident_call_re(), src->stripped, 0, PYRE_END);
        for (size_t i = 0; i < calls.n; i++) {
            const char *c = calls.v[i];
            PyReMatch *m;
            if (smap_get(funcs, c, NULL) || !(m = pyre_match(rr_spawn_re(), c, 0, PYRE_END))) continue;
            pyre_match_free(m);
            m = pyre_match(pyre_cached("^((?:shl|pls)[0-9a-f]{2}_[0-9a-f]{2})", 0), c, 0, PYRE_END);
            if (m) {
                char *g = pyre_m_group(m, 1);
                if (!smap_get(&stems, g, NULL)) smap_set(&stems, g, smap_val_i(0));
                free(g);
                pyre_match_free(m);
            }
        }
        pyre_findall_free(&calls);
    }
    {
        size_t n = 0;
        const char **v = util_xmalloc((smap_len(&stems) + 1) * sizeof *v);
        it = 0;
        while (smap_next(&stems, &it, &fname, &fv)) v[n++] = fname;
        qsort(v, n, sizeof *v, cmp_str);
        sb_printf(sb, "spawns %zu\n", n);
        for (size_t i = 0; i < n; i++) {
            CalcVal args[8];
            int64_t t;
            for (int j = 0; j < 8; j++) args[j] = calc_int(10 + j);
            if (routine_run_shot_type_of(v[i], args, 8, &t)) sb_printf(sb, "shot %s type_of %lld\n", v[i], (long long)t);
            else sb_printf(sb, "shot %s type_of None\n", v[i]);
            writes_block(sb, v[i], false, 0);
            for (int j = 0; j < 8; j++) writes_block(sb, v[i], true, j);
        }
        free(v);
    }
    smap_free(&stems);
    code_timing_reader_caches_clear(); /* before the CFuncs go */
    move_catalog_src_free(src);
}

static void write_file(const char *out, const char *sub, const char *name, const StrBuf *sb)
{
    char *dir = util_path_join(out, sub), *path = util_path_join(dir, name);
    if (!util_mkdirs(dir)) util_die("cannot create %s", dir);
    if (!util_write_bytes(path, sb->s ? sb->s : "", sb->len)) util_die("cannot write %s", path);
    free(path);
    free(dir);
}

int dump_rr_model(const char *root, const char *out, int lo, int hi)
{
    StrBuf sb;
    char name[16];
    sb_init(&sb);
    types_block(&sb, "pl_work.h");
    defines_block(&sb, "engine_defs", routine_run_engine_defs());
    write_file(out, "model", "global.txt", &sb);
    for (int cid = lo; cid <= hi; cid++) {
        sb_clear(&sb);
        model_char(&sb, root, cid);
        snprintf(name, sizeof name, "%02x.txt", cid);
        write_file(out, "model/char", name, &sb);
    }
    printf("chars %d\n", hi - lo + 1);
    sb_free(&sb);
    return 0;
}

/* ---- expr ---- */

static struct {
    size_t files, texts, trees, refused, raised;
} counts;

static void put_items(StrBuf *sb, const RrExpr *const *items, size_t n)
{
    sb_putc(sb, '[');
    for (size_t i = 0; i < n; i++) {
        if (i) sb_putc(sb, ' ');
        dump_rr_tree(sb, items[i]);
    }
    sb_putc(sb, ']');
}

void dump_rr_tree(StrBuf *sb, const RrExpr *e)
{
    const char *k = routine_run_expr_kind_name(e->kind);
    sb_printf(sb, "(%s", k);
    switch (e->kind) {
    case RX_NUM: sb_printf(sb, " %lld", (long long)e->num); break;
    case RX_FLT:
    case RX_ID:
        sb_putc(sb, ' ');
        dump_ct_q(sb, e->s);
        break;
    case RX_STR: break;
    case RX_MEM:
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->a);
        sb_putc(sb, ' ');
        dump_ct_q(sb, e->s);
        break;
    case RX_IDX:
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->a);
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->b);
        break;
    case RX_UN:
    case RX_PRE:
    case RX_POST:
        sb_putc(sb, ' ');
        dump_ct_q(sb, e->s);
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->a);
        break;
    case RX_BIN:
    case RX_ASSIGN:
        sb_putc(sb, ' ');
        dump_ct_q(sb, e->s);
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->a);
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->b);
        break;
    case RX_TERN:
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->a);
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->b);
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->c);
        break;
    case RX_CAST:
        sb_puts(sb, " [");
        for (size_t i = 0; i < e->nwords; i++) {
            if (i) sb_putc(sb, ' ');
            dump_ct_q(sb, e->words[i]);
        }
        sb_puts(sb, "] ");
        dump_rr_tree(sb, e->a);
        break;
    case RX_COMMA:
        sb_putc(sb, ' ');
        put_items(sb, e->items, e->n);
        break;
    case RX_ADDR:
    case RX_DEREF:
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->a);
        break;
    case RX_CALL:
        sb_putc(sb, ' ');
        dump_rr_tree(sb, e->a);
        sb_putc(sb, ' ');
        put_items(sb, e->items, e->n);
        break;
    default: util_die("dump_rr_tree: kind %d", e->kind);
    }
    sb_putc(sb, ')');
}

void dump_rr_text(StrBuf *sb, const char *t)
{
    const RrExpr *tree = NULL;
    RrStatus st = routine_run_parse_expr(t, &tree);
    StrList sc;
    PyReMatch *m;
    counts.texts++;
    sb_puts(sb, "text ");
    dump_ct_q(sb, t);
    sb_putc(sb, '\n');
    if (st == RS_OK) {
        counts.trees++;
        sb_puts(sb, " pe ");
        dump_rr_tree(sb, tree);
        sb_printf(sb, "\n pure %d %d\n", rr_pure(tree) ? 1 : 0, rr_pure_expr(tree) ? 1 : 0);
    } else {
        if (st == RS_UNKNOWN) {
            counts.refused++;
            sb_puts(sb, " pe refused ");
        } else {
            counts.raised++;
            sb_printf(sb, " pe raised %s ", routine_run_err.cls ? routine_run_err.cls : "?");
        }
        dump_ct_q(sb, routine_run_err.why ? routine_run_err.why : "");
        sb_putc(sb, '\n');
        routine_run_err_clear();
    }
    sb_printf(sb, " fl %d\n sc [", routine_run_is_float_text(t) ? 1 : 0);
    sc = routine_run_split_commas(t);
    for (size_t i = 0; i < sc.n; i++) {
        if (i) sb_puts(sb, ", ");
        dump_ct_q(sb, sc.v[i]);
    }
    strlist_free(&sc);
    sb_puts(sb, "]\n");
    m = pyre_match(rr_decl_re(), t, 0, PYRE_END);
    if (m) {
        char *ty = pyre_m_named(m, "type"), *rest = pyre_m_named(m, "rest");
        sb_puts(sb, " decl ");
        dump_ct_q(sb, ty);
        sb_putc(sb, ' ');
        dump_ct_q(sb, rest);
        sb_putc(sb, '\n');
        free(ty);
        free(rest);
        pyre_match_free(m);
    } else {
        sb_puts(sb, " decl -\n");
    }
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

static bool ends_c(const char *s)
{
    size_t n = strlen(s);
    return n >= 2 && s[n - 2] == '.' && (s[n - 1] == 'c' || s[n - 1] == 'C');
}

int dump_rr_expr(const char *root, const char *out, long lo, long hi)
{
    char *srcdir = util_path_join(root, "src");
    StrList all = util_list_dir(srcdir, "*.c"), names = {0};
    StrBuf sb;
    sb_init(&sb);
    for (size_t i = 0; i < all.n; i++)
        if (ends_c(all.v[i])) strlist_push(&names, all.v[i]);
    for (size_t i = 0; i < names.n; i++) {
        char *path, *raw, *stripped, *stem;
        StrMap funcs, seen;
        size_t it = 0;
        const char *k;
        SmapVal v;
        if ((long)i < lo || (hi >= 0 && (long)i >= hi)) continue;
        path = util_path_join(srcdir, names.v[i]);
        raw = util_read_text(path);
        if (!raw) util_die("cannot read %s", path);
        stripped = csrc_strip_comments(raw);
        funcs = csrc_parse_functions(stripped);
        smap_init(&seen);
        while (smap_next(&funcs, &it, &k, &v)) {
            const CtNode *tree;
            if (code_timing_tree(v.p, &tree) == CT_OK) collect_texts(tree, &seen);
            else code_timing_err_clear();
        }
        sb_clear(&sb);
        sb_printf(&sb, "file %s\ntexts %zu\n", names.v[i], smap_len(&seen));
        it = 0;
        while (smap_next(&seen, &it, &k, &v)) dump_rr_text(&sb, k);
        counts.files++;
        stem = util_xstrndup(names.v[i], strlen(names.v[i]) - 2);
        {
            StrBuf fname;
            sb_init(&fname);
            sb_printf(&fname, "%s.txt", stem);
            write_file(out, "expr", fname.s, &sb);
            sb_free(&fname);
        }
        free(stem);
        code_timing_reader_caches_clear(); /* before the CFuncs go */
        smap_free(&seen);
        csrc_funcs_free(&funcs);
        free(stripped);
        free(raw);
        free(path);
    }
    printf("files %zu texts %zu trees %zu refused %zu raised %zu\n", counts.files, counts.texts, counts.trees, counts.refused,
           counts.raised);
    sb_free(&sb);
    strlist_free(&all);
    strlist_free(&names);
    free(srcdir);
    return 0;
}

/* ---- RR2: result printers and call-log replay (Part 9) ---- */

void dump_rr_q(StrBuf *sb, const char *s)
{
    PyJson *j;
    char *d;
    if (!s) {
        sb_puts(sb, "none");
        return;
    }
    j = pyjson_new_cstr(s);
    d = pyjson_dumps(j, -1, false, true);
    sb_puts(sb, d);
    free(d);
    pyjson_free(j);
}

static void put_opt_int(StrBuf *sb, RrOptInt x)
{
    if (!x.known) sb_puts(sb, "none");
    else sb_printf(sb, "%lld", (long long)x.v);
}

void dump_rr_run(StrBuf *sb, bool ok, const RrRoutineRun *r)
{
    if (!ok) {
        sb_puts(sb, "= none\n");
        return;
    }
    sb_printf(sb, "= run total=%ld\n", (long)r->total);
    sb_printf(sb, "states %zu\n", r->states.n);
    for (size_t i = 0; i < r->states.n; i++) {
        const RrRunState *s = &r->states.v[i];
        sb_printf(sb, "state %ld %ld %ld %ld\n", (long)s->tick, (long)s->group, (long)s->anim, (long)s->first_row);
    }
    sb_printf(sb, "ticks %zu\n", r->ticks.n);
    for (size_t i = 0; i < r->ticks.n; i++) {
        const RrRunTick *t = &r->ticks.v[i];
        sb_printf(sb, "tick %ld %ld %ld %ld %ld\n", (long)t->tick, (long)t->group, (long)t->anim, (long)t->row,
                  (long)t->box_no);
    }
    sb_printf(sb, "box_ticks %zu\n", r->box_ticks.n);
    for (size_t i = 0; i < r->box_ticks.n; i++) {
        sb_printf(sb, "box %ld %ld\n", (long)r->box_ticks.v[i].tick, (long)r->box_ticks.v[i].box_no);
    }
    sb_puts(sb, "uncounted [");
    for (size_t i = 0; i < r->uncounted.n; i++) {
        if (i) sb_putc(sb, ' ');
        sb_printf(sb, "%ld", (long)r->uncounted.v[i]);
    }
    sb_puts(sb, "]\n");
    sb_printf(sb, "spawns %zu\n", r->spawns.n);
    for (size_t i = 0; i < r->spawns.n; i++) {
        sb_printf(sb, "spawn %ld ", (long)r->spawns.v[i].tick);
        dump_rr_q(sb, r->spawns.v[i].func);
        sb_putc(sb, '\n');
    }
    sb_puts(sb, "shot_box_tick ");
    put_opt_int(sb, r->shot_box_tick);
    sb_printf(sb, "\nshot_box_pending %s\n", r->shot_box_pending ? "T" : "F");
    sb_printf(sb, "trace %zu\n", r->trace.n);
    for (size_t i = 0; i < r->trace.n; i++) {
        const RrTraceRec *tr = &r->trace.v[i];
        sb_printf(sb, "tr %ld ", (long)tr->tick);
        dump_rr_q(sb, tr->func);
        sb_printf(sb, " %ld ", (long)tr->line);
        dump_rr_q(sb, tr->field);
        sb_putc(sb, '\n');
    }
    sb_printf(sb, "resets %zu\n", r->resets.n);
    for (size_t i = 0; i < r->resets.n; i++) {
        sb_printf(sb, "reset %ld ", (long)r->resets.v[i].tick);
        put_opt_int(sb, r->resets.v[i].atck_no);
        sb_putc(sb, '\n');
    }
    sb_puts(sb, "reset_attrs [");
    for (size_t i = 0; i < r->reset_attrs.n; i++) {
        if (i) sb_putc(sb, ' ');
        put_opt_int(sb, r->reset_attrs.v[i]);
    }
    sb_puts(sb, "]\n");
    if (!r->has_shot_hits) {
        sb_puts(sb, "shot_hits none\n");
    } else {
        sb_printf(sb, "shot_hits %zu\n", r->shot_hits.n);
        for (size_t i = 0; i < r->shot_hits.n; i++) {
            sb_printf(sb, "hit %ld ", (long)r->shot_hits.v[i].tick);
            put_opt_int(sb, r->shot_hits.v[i].atck_no);
            sb_putc(sb, '\n');
        }
    }
    sb_printf(sb, "moved %zu\n", r->moved.n);
    for (size_t i = 0; i < r->moved.n; i++) {
        sb_printf(sb, "moved %ld ", (long)r->moved.v[i].tick);
        dump_rr_q(sb, r->moved.v[i].kind);
        sb_putc(sb, '\n');
    }
    sb_printf(sb, "steppers %zu\n", r->steppers.n);
    for (size_t i = 0; i < r->steppers.n; i++) {
        sb_printf(sb, "stepper %ld ", (long)r->steppers.v[i].tick);
        dump_rr_q(sb, r->steppers.v[i].routine);
        sb_putc(sb, '\n');
    }
    sb_puts(sb, "hit_reads [");
    for (size_t i = 0; i < r->hit_reads.n; i++) {
        if (i) sb_putc(sb, ' ');
        sb_printf(sb, "%ld", (long)r->hit_reads.v[i]);
    }
    sb_puts(sb, "]\n");
}

void dump_rr_opt_str(StrBuf *sb, const char *s)
{
    sb_puts(sb, "= ");
    dump_rr_q(sb, s);
    sb_putc(sb, '\n');
}

void dump_rr_reach(StrBuf *sb, const CalcSet *s)
{
    size_t it = 0, n = 0;
    CalcSym k;
    const char **v = util_xmalloc((calc_set_len(s) + 1) * sizeof *v);
    while (calc_set_next(s, &it, &k)) v[n++] = k;
    qsort(v, n, sizeof *v, cmp_str);
    sb_puts(sb, "= [");
    for (size_t i = 0; i < n; i++) {
        if (i) sb_putc(sb, ' ');
        dump_rr_q(sb, v[i]);
    }
    sb_puts(sb, "]\n");
    free(v);
}

void dump_rr_logs(StrBuf *sb, size_t from)
{
    for (size_t i = from; i < code_timing_unknown_log.n; i++) {
        sb_puts(sb, "log ");
        dump_rr_q(sb, code_timing_unknown_log.v[i].name);
        sb_putc(sb, ' ');
        dump_rr_q(sb, code_timing_unknown_log.v[i].text);
        sb_putc(sb, '\n');
    }
}

typedef struct {
    const McSrc *mc;
    const RrShotSrc *shot;
} ReplaySrc;

typedef struct {
    StrMap map;
    bool is_str;
} ReplayMap;

typedef struct {
    bool ok;
    RrRoutineRun run;
} ReplayRun;

static const StrMap *resolve_src(const ReplaySrc *srcs, size_t nsrcs, const PyJson *ref)
{
    const PyJson *id_j, *part_j;
    size_t id;
    const char *part;
    if (!ref || pyjson_type(ref) == PYJSON_NULL) return NULL;
    id_j = pyjson_obj_get(ref, "src");
    id = (size_t)pyjson_get_int(id_j);
    if (id < 1 || id > nsrcs) util_die("replay: bad src id %zu", id);
    part_j = pyjson_obj_get(ref, "part");
    part = part_j ? pyjson_get_str(part_j) : "funcs";
    if (srcs[id - 1].mc) {
        if (!strcmp(part, "funcs")) return &srcs[id - 1].mc->funcs;
        if (!strcmp(part, "tables")) return &srcs[id - 1].mc->tables;
        if (!strcmp(part, "int_tables")) return &srcs[id - 1].mc->int_tables;
        util_die("replay: unknown src part %s", part);
    }
    if (srcs[id - 1].shot && !strcmp(part, "funcs")) return &srcs[id - 1].shot->funcs;
    util_die("replay: bad src ref %zu/%s", id, part);
}

static const StrMap *resolve_map(const ReplayMap *maps, size_t nmaps, const PyJson *ref)
{
    size_t id;
    if (!ref || pyjson_type(ref) == PYJSON_NULL) return NULL;
    id = (size_t)pyjson_get_int(pyjson_obj_get(ref, "map"));
    if (id < 1 || id > nmaps) util_die("replay: bad map id %zu", id);
    return &maps[id - 1].map;
}

static const FdPlDatCharData *resolve_data(const FdPlDatCharData *const *datas, size_t ndatas, const PyJson *ref)
{
    size_t id;
    if (!ref || pyjson_type(ref) == PYJSON_NULL) return NULL;
    id = (size_t)pyjson_get_int(pyjson_obj_get(ref, "data"));
    if (id < 1 || id > ndatas) util_die("replay: bad data id %zu", id);
    return datas[id - 1];
}

static void apply_timing_patch(PyJson *obj, const RrTimingPatch *p)
{
    pyjson_obj_set(obj, "startup", pyjson_new_int(p->startup));
    pyjson_obj_set(obj, "active", pyjson_new_int(p->active));
    pyjson_obj_set(obj, "active_hits", pyjson_new_int(p->active_hits));
    pyjson_obj_set(obj, "active_gaps", pyjson_new_int(p->active_gaps));
    pyjson_obj_set(obj, "recovery", pyjson_new_int(p->recovery));
    pyjson_obj_set(obj, "total", pyjson_new_int(p->total));
    pyjson_obj_set(obj, "last_active_end", pyjson_new_int(p->last_active_end));
    pyjson_obj_set(obj, "hit_tick", pyjson_new_int(p->hit_tick));
    pyjson_obj_set(obj, "run_count", pyjson_new_int(p->run_count));
    pyjson_obj_set(obj, "hold_before_active", pyjson_new_bool(false));
    pyjson_obj_set(obj, "hold_after_active", pyjson_new_bool(false));
    pyjson_obj_set(obj, "has_hold", pyjson_new_bool(false));
    if (!p->shot) pyjson_obj_set(obj, "projectile", pyjson_new_bool(false));
}

int dump_rr_replay(const char *root, const char *stage, const char *log_dir, const char *out_dir, int lo, int hi)
{
    RrStage stg;
    RrHooks hooks;
    StrMap loaded_srcs;
    FdPlDatCharData *loaded_datas[256] = {0};
    StrBuf sb;
    size_t total_calls = 0;
    clock_t t0 = clock();

    if (!strcmp(stage, "core")) stg = RR_STAGE_CORE;
    else if (!strcmp(stage, "float")) stg = RR_STAGE_FLOAT;
    else if (!strcmp(stage, "full")) stg = RR_STAGE_FULL;
    else util_die("replay: unknown stage %s", stage);

    if (!util_mkdirs(out_dir)) util_die("cannot create %s", out_dir);
    routine_run_hooks_init(&hooks, stg);
    routine_run_set_hooks(&hooks);
    smap_init(&loaded_srcs);
    sb_init(&sb);

    for (int cid = lo; cid <= hi; cid++) {
        char lname[32], oname[32];
        char *lpath, *opath, *text, *line, *next;
        VEC(ReplaySrc) srcs = {0};
        VEC(ReplayMap) maps = {0};
        VEC(const FdPlDatCharData *) datas = {0};
        VEC(ReplayRun) runs = {0};

        snprintf(lname, sizeof lname, "log_%02x.txt", cid);
        lpath = util_path_join(log_dir, lname);
        text = util_read_text(lpath);
        if (!text) util_die("replay: cannot read %s", lpath);
        free(lpath);
        sb_clear(&sb);

        for (line = text; *line; line = next) {
            char *err = NULL;
            PyJson *o;
            const char *t;
            next = strchr(line, '\n');
            if (next) *next++ = 0;
            else next = line + strlen(line);
            if (!*line) continue;
            o = pyjson_loads(line, strlen(line), &err);
            if (!o) util_die("replay: bad json in %s: %s", lname, err ? err : "?");
            t = pyjson_get_str(pyjson_obj_get(o, "t"));
            if (!strcmp(t, "char")) {
                /* header */
            } else if (!strcmp(t, "src")) {
                size_t id = (size_t)pyjson_get_int(pyjson_obj_get(o, "id"));
                const char *via = pyjson_get_str(pyjson_obj_get(o, "via"));
                ReplaySrc rs = {0};
                if (!strcmp(via, "load_src")) {
                    const char *rel = pyjson_get_str(pyjson_obj_get(o, "path"));
                    SmapVal sv;
                    if (smap_get(&loaded_srcs, rel, &sv)) {
                        rs.mc = sv.p;
                    } else {
                        char *full = util_path_join(root, rel);
                        McSrc *mc = move_catalog_src_load(full);
                        if (!mc) util_die("replay: cannot load %s", full);
                        free(full);
                        smap_set(&loaded_srcs, rel, smap_val_p(mc));
                        rs.mc = mc;
                    }
                } else if (!strcmp(via, "shot_src")) {
                    const char *stem = pyjson_get_str(pyjson_obj_get(o, "stem"));
                    rs.shot = routine_run_shot_src(stem);
                    if (!rs.shot) util_die("replay: cannot load shot_src %s", stem);
                } else {
                    util_die("replay: unknown src via %s", via);
                }
                while (srcs.n < id) {
                    ReplaySrc z = {0};
                    VEC_PUSH(&srcs, z);
                }
                srcs.v[id - 1] = rs;
            } else if (!strcmp(t, "map")) {
                size_t id = (size_t)pyjson_get_int(pyjson_obj_get(o, "id"));
                const char *kind = pyjson_get_str(pyjson_obj_get(o, "kind"));
                const PyJson *vobj = pyjson_obj_get(o, "v");
                ReplayMap rm;
                smap_init(&rm.map);
                rm.is_str = strcmp(kind, "consts") != 0;
                for (size_t i = 0; i < pyjson_obj_len(vobj); i++) {
                    const char *k = pyjson_obj_key(vobj, i);
                    const PyJson *v = pyjson_obj_val(vobj, i);
                    if (rm.is_str) smap_set(&rm.map, k, smap_val_p(util_xstrdup(pyjson_get_str(v))));
                    else smap_set(&rm.map, k, smap_val_i(pyjson_get_int(v)));
                }
                while (maps.n < id) {
                    ReplayMap z = {0};
                    VEC_PUSH(&maps, z);
                }
                maps.v[id - 1] = rm;
            } else if (!strcmp(t, "data")) {
                size_t id = (size_t)pyjson_get_int(pyjson_obj_get(o, "id"));
                int64_t dcid;
                if (!util_py_int(pyjson_get_str(pyjson_obj_get(o, "char")), 16, &dcid) || dcid < 0 || dcid > 255)
                    util_die("replay: bad data char");
                if (!loaded_datas[dcid]) {
                    char *derr = NULL;
                    loaded_datas[dcid] = util_xcalloc(1, sizeof *loaded_datas[dcid]);
                    if (frame_data_load_char_binary(root, dcid, NULL, loaded_datas[dcid], &derr) != FD_OK)
                        util_die("replay: load_char_binary %02x: %s", (unsigned)dcid, derr ? derr : "?");
                }
                while (datas.n < id) VEC_PUSH(&datas, NULL);
                datas.v[id - 1] = loaded_datas[dcid];
            } else if (!strcmp(t, "call")) {
                size_t cn = (size_t)pyjson_get_int(pyjson_obj_get(o, "n"));
                const char *f = pyjson_get_str(pyjson_obj_get(o, "f"));
                const PyJson *a = pyjson_obj_get(o, "a");
                size_t c0 = code_timing_unknown_log.n;
                sb_printf(&sb, "call %zu %s\n", cn, f);
                if (!strcmp(f, "entry_for")) {
                    const StrMap *funcs = resolve_src(srcs.v, srcs.n, pyjson_obj_get(a, "funcs"));
                    const PyJson *js = pyjson_obj_get(a, "setters");
                    size_t ns = pyjson_arr_len(js);
                    const char **setters = util_xmalloc((ns + 1) * sizeof *setters);
                    for (size_t i = 0; i < ns; i++) setters[i] = pyjson_get_str(pyjson_arr_get(js, i));
                    dump_rr_opt_str(&sb, routine_run_entry_for(funcs, setters, ns));
                    free(setters);
                } else if (!strcmp(f, "reach_of")) {
                    const StrMap *funcs = resolve_src(srcs.v, srcs.n, pyjson_obj_get(a, "funcs"));
                    CalcSet *r = routine_run_reach_of(funcs, pyjson_get_str(pyjson_obj_get(a, "name")));
                    dump_rr_reach(&sb, r);
                    calc_set_free(r);
                } else if (!strcmp(f, "entry_covering")) {
                    const StrMap *funcs = resolve_src(srcs.v, srcs.n, pyjson_obj_get(a, "funcs"));
                    const PyJson *jg = pyjson_obj_get(a, "groups");
                    size_t ng = pyjson_arr_len(jg);
                    StrList *groups = util_xcalloc(ng + 1, sizeof *groups);
                    for (size_t i = 0; i < ng; i++) {
                        const PyJson *g = pyjson_arr_get(jg, i);
                        for (size_t j = 0; j < pyjson_arr_len(g); j++) strlist_push(&groups[i], pyjson_get_str(pyjson_arr_get(g, j)));
                    }
                    dump_rr_opt_str(&sb, routine_run_entry_covering(funcs, groups, ng));
                    for (size_t i = 0; i < ng; i++) strlist_free(&groups[i]);
                    free(groups);
                } else if (!strcmp(f, "routine_run")) {
                    const StrMap *funcs = resolve_src(srcs.v, srcs.n, pyjson_obj_get(a, "funcs"));
                    const StrMap *tables = resolve_src(srcs.v, srcs.n, pyjson_obj_get(a, "tables"));
                    const StrMap *consts = resolve_map(maps.v, maps.n, pyjson_obj_get(a, "consts"));
                    const FdPlDatCharData *data = resolve_data(datas.v, datas.n, pyjson_obj_get(a, "data"));
                    const char *entry = pyjson_get_str(pyjson_obj_get(a, "entry"));
                    RrRunOpts opts = routine_run_opts_default();
                    const PyJson *jv;
                    bool ok = false;
                    RrRoutineRun rr_res;
                    RrStatus st;
                    jv = pyjson_obj_get(a, "level");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) {
                        opts.has_level = true;
                        opts.level = pyjson_get_int(jv);
                    }
                    jv = pyjson_obj_get(a, "limit");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) opts.limit = (int32_t)pyjson_get_int(jv);
                    jv = pyjson_obj_get(a, "freeze");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) {
                        opts.has_freeze = true;
                        opts.freeze = pyjson_get_int(jv);
                    }
                    opts.int_tables = resolve_src(srcs.v, srcs.n, pyjson_obj_get(a, "int_tables"));
                    jv = pyjson_obj_get(a, "airborne");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) opts.airborne = pyjson_get_bool(jv) ? 1 : 0;
                    jv = pyjson_obj_get(a, "facing");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) {
                        opts.has_facing = true;
                        opts.facing = pyjson_get_int(jv);
                    }
                    jv = pyjson_obj_get(a, "main");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) opts.main = pyjson_get_str(jv);
                    jv = pyjson_obj_get(a, "sp_type");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) {
                        opts.has_sp_type = true;
                        opts.sp_type = pyjson_get_int(jv);
                    }
                    jv = pyjson_obj_get(a, "presses");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) opts.presses = pyjson_get_bool(jv);
                    jv = pyjson_obj_get(a, "act_st");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) {
                        opts.has_act_st = true;
                        opts.act_st = pyjson_get_int(jv);
                    }
                    opts.file_defs = resolve_map(maps.v, maps.n, pyjson_obj_get(a, "file_defs"));
                    jv = pyjson_obj_get(a, "routine_2");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) {
                        opts.has_routine_2 = true;
                        opts.routine_2 = pyjson_get_int(jv);
                    }
                    jv = pyjson_obj_get(a, "guard");
                    if (jv && pyjson_type(jv) != PYJSON_NULL) {
                        opts.has_guard = true;
                        opts.guard_tick = (int32_t)pyjson_get_int(pyjson_arr_get(jv, 0));
                        opts.guard_stop = (int32_t)pyjson_get_int(pyjson_arr_get(jv, 1));
                    }
                    st = routine_run_run(funcs, tables, consts, data, entry, &opts, &ok, &rr_res);
                    if (st == RS_INTERNAL) {
                        sb_printf(&sb, "= raised %s\n", routine_run_err.cls ? routine_run_err.cls : "Exception");
                        routine_run_err_clear();
                    } else {
                        dump_rr_run(&sb, ok, &rr_res);
                        if (ok) {
                            while (runs.n < cn) {
                                ReplayRun z = {0};
                                VEC_PUSH(&runs, z);
                            }
                            runs.v[cn - 1].ok = true;
                            runs.v[cn - 1].run = rr_res;
                        }
                    }
                } else if (!strcmp(f, "timing_from_run")) {
                    size_t rid = (size_t)pyjson_get_int(pyjson_obj_get(a, "run"));
                    const FdPlDatCharData *data = resolve_data(datas.v, datas.n, pyjson_obj_get(a, "data"));
                    const PyJson *base = pyjson_obj_get(a, "base");
                    bool is_attack = pyjson_type(pyjson_obj_get(base, "startup")) != PYJSON_NULL;
                    bool projectile = pyjson_get_bool(pyjson_obj_get(base, "projectile"));
                    int64_t eff_start = pyjson_get_int(pyjson_obj_get(base, "eff_start"));
                    RrTimingPatch patch;
                    if (rid < 1 || rid > runs.n || !runs.v[rid - 1].ok) util_die("replay: bad run id %zu", rid);
                    if (routine_run_timing_from_run(&runs.v[rid - 1].run, data, is_attack, projectile, eff_start, &patch)) {
                        PyJson *patched = pyjson_copy(base);
                        char *js;
                        apply_timing_patch(patched, &patch);
                        js = pyjson_dumps(patched, -1, false, true);
                        sb_printf(&sb, "= %s\n", js);
                        free(js);
                        pyjson_free(patched);
                    } else {
                        sb_puts(&sb, "= none\n");
                    }
                } else if (!strcmp(f, "busy_from_run")) {
                    size_t rid = (size_t)pyjson_get_int(pyjson_obj_get(a, "run"));
                    int64_t freeze = pyjson_get_int(pyjson_obj_get(a, "freeze"));
                    if (rid < 1 || rid > runs.n || !runs.v[rid - 1].ok) util_die("replay: bad run id %zu", rid);
                    sb_printf(&sb, "= %lld\n", (long long)routine_run_busy_from_run(&runs.v[rid - 1].run, freeze));
                } else {
                    util_die("replay: unknown call %s", f);
                }
                dump_rr_logs(&sb, c0);
                total_calls++;
            } else {
                util_die("replay: unknown record type %s", t);
            }
            pyjson_free(o);
        }

        snprintf(oname, sizeof oname, "char%02x.txt", cid);
        opath = util_path_join(out_dir, oname);
        if (!util_write_bytes(opath, sb.s ? sb.s : "", sb.len)) util_die("cannot write %s", opath);
        free(opath);
        free(text);

        for (size_t i = 0; i < runs.n; i++)
            if (runs.v[i].ok) routine_run_result_free(&runs.v[i].run);
        VEC_FREE(&runs);
        for (size_t i = 0; i < maps.n; i++) {
            if (maps.v[i].is_str) routine_run_defines_free(&maps.v[i].map);
            else smap_free(&maps.v[i].map);
        }
        VEC_FREE(&maps);
        VEC_FREE(&srcs);
        VEC_FREE(&datas);
    }

    printf("replay stage=%s chars=%d calls=%zu time=%.2fs\n", stage, hi - lo + 1, total_calls,
           (double)(clock() - t0) / CLOCKS_PER_SEC);
    sb_free(&sb);
    routine_run_set_hooks(NULL);
    routine_run_hooks_free(&hooks);
    code_timing_reader_caches_clear();
    {
        size_t it = 0;
        const char *k;
        SmapVal v;
        while (smap_next(&loaded_srcs, &it, &k, &v)) move_catalog_src_free(v.p);
        smap_free(&loaded_srcs);
    }
    for (int i = 0; i < 256; i++) {
        if (loaded_datas[i]) {
            frame_data_free(loaded_datas[i]);
            free(loaded_datas[i]);
        }
    }
    return 0;
}
