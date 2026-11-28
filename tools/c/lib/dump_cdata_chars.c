/* The character part of the cdata dump: cdata/charXX.txt, cdata/global.txt and cdata/savers.txt, plus the .bin files and
 * the saved trees. The line format is described in the header comment of dump_cdata.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "c_data.h"
#include "constants.h"
#include "dump.h"
#include "dump_cdata.h"
#include "pyfloat.h"
#include "util.h"

/* ---- value rendering ---- */

static void put_q(StrBuf *o, const char *s)
{
    sb_putc(o, '"');
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '\\') sb_puts(o, "\\\\");
        else if (c == '"') sb_puts(o, "\\\"");
        else if (c == '\n') sb_puts(o, "\\n");
        else if (c == '\r') sb_puts(o, "\\r");
        else if (c == '\t') sb_puts(o, "\\t");
        else if (c >= 0x20 && c <= 0x7e) sb_putc(o, (char)c);
        else sb_printf(o, "\\x%02x", c);
    }
    sb_putc(o, '"');
}

static void put_i(StrBuf *o, int64_t v)
{
    sb_printf(o, "%lld", (long long)v);
}

static void put_pad(StrBuf *o, int ind)
{
    for (int i = 0; i < ind; i++) sb_puts(o, "  ");
}

static void put_int_list(StrBuf *o, const IntVec *l)
{
    sb_putc(o, '[');
    for (size_t i = 0; i < l->n; i++) {
        if (i) sb_puts(o, ", ");
        put_i(o, l->v[i]);
    }
    sb_putc(o, ']');
}

static void put_str_list(StrBuf *o, const StrList *l)
{
    sb_putc(o, '[');
    for (size_t i = 0; i < l->n; i++) {
        if (i) sb_puts(o, ", ");
        put_q(o, l->v[i]);
    }
    sb_putc(o, ']');
}

/* path relative to root with / separators: Path.relative_to(root).as_posix() */
static void put_rel_path(StrBuf *o, const char *root, const char *path)
{
    size_t n = strlen(root);
    if (strncmp(path, root, n) != 0) util_die("path %s is not under %s", path, root);
    path += n;
    while (*path == '/' || *path == '\\') path++;
    sb_puts(o, "P\"");
    for (; *path; path++) sb_putc(o, *path == '\\' ? '/' : *path);
    sb_putc(o, '"');
}

/* ---- inline objects ---- */

static void put_cgframe(StrBuf *o, const CGFrame *f)
{
    sb_printf(o,
              "CGFrame(prm=%lld, ftype=%lld, ctr=%lld, end=%lld, spr=%lld, prio=%lld, shadow=%lld, atck=%lld, flag1=%lld, se=%lld, "
              "zoom=%lld, unk=%lld, flag2=%lld, rival=%lld, box=%lld, kind=%s)",
              (long long)f->prm, (long long)f->ftype, (long long)f->ctr, (long long)f->end, (long long)f->spr, (long long)f->prio,
              (long long)f->shadow, (long long)f->atck, (long long)f->flag1, (long long)f->se, (long long)f->zoom, (long long)f->unk,
              (long long)f->flag2, (long long)f->rival, (long long)f->box, f->is_ef ? "\"EF_FRAME\"" : "\"CG_FRAME\"");
}

static void put_frame_box(StrBuf *o, const FrameBox *b)
{
    sb_printf(o, "FrameBox(atck_box=%lld, atck_box2=%lld, body_box0=%lld, body_box1=%lld, body_box2=%lld, body_box3=%lld, catch_box=%lld, catch_box2=%lld)",
              (long long)b->atck_box, (long long)b->atck_box2, (long long)b->body_box0, (long long)b->body_box1, (long long)b->body_box2,
              (long long)b->body_box3, (long long)b->catch_box, (long long)b->catch_box2);
}

static void put_hit_box(StrBuf *o, const HitBox *b)
{
    sb_printf(o, "HitBox(x=%lld, w=%lld, y=%lld, h=%lld)", (long long)b->x, (long long)b->w, (long long)b->y, (long long)b->h);
}

static const char *const hit_data_names[C_DATA_HIT_DATA_FIELDS] = {
    "damage",   "damage_type", "atck_kind",     "damage_kind", "piyo",   "hit_stop",   "sandbag_time", "sleep_time", "vector",
    "power",    "atck_range",  "hit_mark",      "score",       "hit_se", "shc",        "jug",          "range_box",  "range_box2",
    "hit_flag", "unk_13",      "guard_time",    "unk_15",      "catch_ng_time", "abyss_jug", "hit_cnt", "cpu_answer_no", "unk_1a_0",
    "unk_1a_1"};

static void put_hit_data(StrBuf *o, const HitData *h)
{
    sb_puts(o, "HitData(");
    for (int i = 0; i < C_DATA_HIT_DATA_FIELDS; i++) {
        sb_printf(o, "%s=", hit_data_names[i]);
        put_i(o, h->v[i]);
        sb_puts(o, ", ");
    }
    sb_puts(o, "comment=");
    put_q(o, h->comment);
    sb_putc(o, ')');
}

static void put_sprprm(StrBuf *o, const SprPrm *s)
{
    sb_putc(o, '(');
    for (int i = 0; i < 8; i++) {
        if (i) sb_puts(o, ", ");
        put_i(o, s->row[i]);
    }
    sb_putc(o, ')');
}

/* ---- line emitters ---- */

static void line_i(StrBuf *o, int ind, const char *label, int64_t v)
{
    put_pad(o, ind);
    sb_printf(o, "%s = ", label);
    put_i(o, v);
    sb_putc(o, '\n');
}

static void line_q(StrBuf *o, int ind, const char *label, const char *s)
{
    put_pad(o, ind);
    sb_printf(o, "%s = ", label);
    put_q(o, s);
    sb_putc(o, '\n');
}

static void line_ints(StrBuf *o, int ind, const char *label, const IntVec *l)
{
    put_pad(o, ind);
    sb_printf(o, "%s = ", label);
    put_int_list(o, l);
    sb_putc(o, '\n');
}

static void line_strs(StrBuf *o, int ind, const char *label, const StrList *l)
{
    put_pad(o, ind);
    sb_printf(o, "%s = ", label);
    put_str_list(o, l);
    sb_putc(o, '\n');
}

/* "label: list[n]" for a non-empty list, "label = []" for an empty one */
static bool list_head(StrBuf *o, int ind, const char *label, size_t n)
{
    put_pad(o, ind);
    if (n == 0) {
        sb_printf(o, "%s = []\n", label);
        return false;
    }
    sb_printf(o, "%s: list[%zu]\n", label, n);
    return true;
}

static void dict_head(StrBuf *o, int ind, const char *label, size_t n)
{
    put_pad(o, ind);
    sb_printf(o, "%s: dict[%zu]\n", label, n);
}

static void emit_whiff(StrBuf *o, int ind, const char *label, const char *root, const WhiffGaugeEntry *w)
{
    put_pad(o, ind);
    sb_printf(o, "%s: WhiffGaugeEntry\n", label);
    line_q(o, ind + 1, ".func_name", w->func_name);
    put_pad(o, ind + 1);
    sb_puts(o, ".file_path = ");
    put_rel_path(o, root, w->file_path);
    sb_putc(o, '\n');
    line_i(o, ind + 1, ".line_no", w->line_no);
    line_i(o, ind + 1, ".amount", w->amount);
    line_q(o, ind + 1, ".move_hint", w->move_hint);
    if (w->has_group) line_i(o, ind + 1, ".group", w->group);
    else {
        put_pad(o, ind + 1);
        sb_puts(o, ".group = None\n");
    }
    line_ints(o, ind + 1, ".anim_indices", &w->anim_indices);
}

static void emit_intstr_dict(StrBuf *o, int ind, const char *label, const IntStrMap *m)
{
    dict_head(o, ind, label, m->n);
    for (size_t i = 0; i < m->n; i++) {
        char lb[48];
        snprintf(lb, sizeof lb, "[%lld]", (long long)m->v[i].key);
        line_q(o, ind + 1, lb, m->v[i].val);
    }
}

static void emit_data(StrBuf *o, const char *root, const CharSourceData *d)
{
    char lb[64];
    SmapVal sv;
    const char *key;
    size_t it;
    put_pad(o, 0);
    sb_puts(o, "data: CharSourceData\n");
    line_i(o, 1, ".char_id", d->char_id);
    line_q(o, 1, ".header_comment", d->header_comment);
    if (list_head(o, 1, ".spr_prm", d->spr_prm.n))
        for (size_t i = 0; i < d->spr_prm.n; i++) {
            put_pad(o, 2);
            sb_printf(o, "[%zu] = ", i);
            put_sprprm(o, &d->spr_prm.v[i]);
            sb_putc(o, '\n');
        }
    line_strs(o, 1, ".char_tbl", &d->char_tbl);

    dict_head(o, 1, ".group_tables", smap_len(&d->group_tables));
    it = 0;
    while (smap_next(&d->group_tables, &it, &key, &sv)) {
        StrBuf lab;
        sb_init(&lab);
        sb_putc(&lab, '[');
        put_q(&lab, key);
        sb_putc(&lab, ']');
        line_strs(o, 2, lab.s, sv.p);
        sb_free(&lab);
    }

    dict_head(o, 1, ".sequences", smap_len(&d->sequences));
    it = 0;
    while (smap_next(&d->sequences, &it, &key, &sv)) {
        const CharSequence *seq = sv.p;
        StrBuf lab;
        sb_init(&lab);
        sb_putc(&lab, '[');
        put_q(&lab, key);
        sb_puts(&lab, "]");
        put_pad(o, 2);
        sb_printf(o, "%s: CharSequence\n", lab.s);
        sb_free(&lab);
        line_q(o, 3, ".name", seq->name);
        if (list_head(o, 3, ".items", seq->items.n))
            for (size_t i = 0; i < seq->items.n; i++) {
                const SeqItem *item = &seq->items.v[i];
                put_pad(o, 4);
                sb_printf(o, "[%zu] = ", i);
                if (item->kind == SEQ_ITEM_FRAME) put_cgframe(o, &item->frame);
                else if (item->kind == SEQ_ITEM_NEXT) {
                    sb_puts(o, "CGNext(target=");
                    put_q(o, item->target);
                    sb_putc(o, ')');
                } else {
                    sb_puts(o, "RawWord(value=");
                    put_i(o, item->value);
                    sb_putc(o, ')');
                }
                sb_putc(o, '\n');
            }
        line_q(o, 3, ".comment", seq->comment);
    }

    if (list_head(o, 1, ".decl_order", d->decl_order.n))
        for (size_t i = 0; i < d->decl_order.n; i++) {
            put_pad(o, 2);
            sb_printf(o, "[%zu] = (\"%s\", ", i, d->decl_order.v[i].is_tbl ? "tbl" : "seq");
            put_q(o, d->decl_order.v[i].name);
            sb_puts(o, ")\n");
        }
    if (list_head(o, 1, ".frame_boxes", d->frame_boxes.n))
        for (size_t i = 0; i < d->frame_boxes.n; i++) {
            put_pad(o, 2);
            sb_printf(o, "[%zu] = ", i);
            put_frame_box(o, &d->frame_boxes.v[i]);
            sb_putc(o, '\n');
        }
    if (list_head(o, 1, ".hit_boxes", d->hit_boxes.n))
        for (size_t i = 0; i < d->hit_boxes.n; i++) {
            put_pad(o, 2);
            sb_printf(o, "[%zu] = ", i);
            put_hit_box(o, &d->hit_boxes.v[i]);
            sb_putc(o, '\n');
        }
    if (list_head(o, 1, ".hit_data", d->hit_data.n))
        for (size_t i = 0; i < d->hit_data.n; i++) {
            put_pad(o, 2);
            sb_printf(o, "[%zu] = ", i);
            put_hit_data(o, &d->hit_data.v[i]);
            sb_putc(o, '\n');
        }
    emit_intstr_dict(o, 1, ".atck_names", &d->atck_names);
    emit_intstr_dict(o, 1, ".sp_names", &d->sp_names);
    if (list_head(o, 1, ".whiff_gauges", d->whiff_gauges.n))
        for (size_t i = 0; i < d->whiff_gauges.n; i++) {
            snprintf(lb, sizeof lb, "[%zu]", i);
            emit_whiff(o, 2, lb, root, &d->whiff_gauges.v[i]);
        }
    if (list_head(o, 1, ".actions", d->actions.n))
        for (size_t i = 0; i < d->actions.n; i++) {
            const ActionEntry *a = &d->actions.v[i];
            put_pad(o, 2);
            sb_printf(o, "[%zu]: ActionEntry\n", i);
            line_i(o, 3, ".group", a->group);
            line_i(o, 3, ".anim_idx", a->anim_idx);
            line_q(o, 3, ".seq_name", a->seq_name);
            line_q(o, 3, ".display_label", a->display_label);
            line_ints(o, 3, ".atck_candidates", &a->atck_candidates);
            if (list_head(o, 3, ".whiff_entries", a->whiff_entries.n))
                for (size_t j = 0; j < a->whiff_entries.n; j++) {
                    snprintf(lb, sizeof lb, "[%zu]", j);
                    emit_whiff(o, 4, lb, root, a->whiff_entries.v[j]);
                }
            line_strs(o, 3, ".routine_hints", &a->routine_hints);
        }
    dict_head(o, 1, ".projectile_atck_map", d->projectile_atck_map.n);
    for (size_t i = 0; i < d->projectile_atck_map.n; i++) {
        const PairIntList *p = &d->projectile_atck_map.v[i];
        snprintf(lb, sizeof lb, "[(%lld, %lld)]", (long long)p->a, (long long)p->b);
        line_ints(o, 2, lb, &p->list);
    }
    line_i(o, 1, ".orig_hit_dt_count", d->orig_hit_dt_count);
}

/* ---- files ---- */

/* the directory of out_dir plus "tmp": handoff/out gives handoff/tmp */
static char *tmp_dir(const char *out_dir)
{
    char *d = util_xstrdup(out_dir);
    size_t n = strlen(d);
    char *cut, *res;
    while (n > 0 && (d[n - 1] == '/' || d[n - 1] == '\\')) d[--n] = '\0';
    cut = strrchr(d, '/');
    if (strrchr(d, '\\') > cut) cut = strrchr(d, '\\');
    if (cut) {
        *cut = '\0';
        res = util_path_join(d, "tmp");
    } else res = util_xstrdup("tmp");
    free(d);
    return res;
}

static void write_out(const char *path, const StrBuf *o)
{
    char *dir = util_xstrdup(path);
    char *cut = strrchr(dir, '/');
    if (strrchr(dir, '\\') > cut) cut = strrchr(dir, '\\');
    if (cut) {
        *cut = '\0';
        if (!util_mkdirs(dir)) util_die("cannot create %s", dir);
    }
    free(dir);
    if (!util_write_bytes(path, o->s, o->len)) util_die("cannot write %s", path);
}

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
        for (size_t i = 0; i < CONSTANTS_N_CHARACTERS; i++) VEC_PUSH(&ids, constants_characters[i].id);
    }
    /* sorted(IDS) */
    for (size_t i = 1; i < ids.n; i++) {
        int64_t v = ids.v[i];
        size_t j = i;
        while (j > 0 && ids.v[j - 1] > v) {
            ids.v[j] = ids.v[j - 1];
            j--;
        }
        ids.v[j] = v;
    }
    return ids;
}

static void load_or_die(const char *root, int64_t cid, CharSourceData *d)
{
    char *err = NULL;
    if (!c_data_load_character(root, cid, d, &err)) util_die("load_character(%02llx): %s", (long long)cid, err);
}

static void dump_bin(StrBuf *o, const char *dir, int64_t cid, const char *name, uint8_t *b, size_t len)
{
    char fname[64];
    char *path;
    snprintf(fname, sizeof fname, "%02llx_%s.bin", (long long)cid, name);
    path = util_path_join(dir, fname);
    if (!util_mkdirs(dir)) util_die("cannot create %s", dir);
    if (!util_write_bytes(path, b, len)) util_die("cannot write %s", path);
    sb_printf(o, "bin.%s = len=%zu fnv=%016llx\n", name, len, (unsigned long long)util_fnv1a64(b, len));
    free(path);
    free(b);
}

static void dump_char(const DumpOpts *opts, const char *tmp, int64_t cid)
{
    StrBuf o;
    IntStrMap atck = {0}, sp = {0};
    StrMap defs;
    CharSourceData d, fresh;
    char lb[64];
    char *path, *bins;
    char fname[32];
    size_t len, it = 0;
    const char *key;
    SmapVal sv;
    int64_t idx;
    StrMap chains;
    sb_init(&o);
    sb_printf(&o, "# cdata/char%02llx.txt\n", (long long)cid);
    c_data_parse_pl_def_h(opts->root, cid, &atck, &sp, &defs);
    emit_intstr_dict(&o, 0, "pl_def.atck_names", &atck);
    emit_intstr_dict(&o, 0, "pl_def.sp_names", &sp);
    dict_head(&o, 0, "pl_def.defs", smap_len(&defs));
    while (smap_next(&defs, &it, &key, &sv)) {
        StrBuf lab;
        sb_init(&lab);
        sb_putc(&lab, '[');
        put_q(&lab, key);
        sb_putc(&lab, ']');
        line_i(&o, 1, lab.s, sv.i);
        sb_free(&lab);
    }
    c_data_intstr_free(&atck);
    c_data_intstr_free(&sp);
    smap_free(&defs);

    load_or_die(opts->root, cid, &d);
    emit_data(&o, opts->root, &d);
    for (size_t i = 0; i < d.frame_boxes.n; i++) {
        StrList users = c_data_count_frame_box_users(&d, (int64_t)i);
        snprintf(lb, sizeof lb, "fb_users[%zu]", i);
        line_strs(&o, 0, lb, &users);
        strlist_free(&users);
    }
    for (size_t i = 0; i < d.hit_boxes.n; i++) {
        IntVec users = c_data_count_hit_box_users(&d, (int64_t)i);
        snprintf(lb, sizeof lb, "hb_users[%zu]", i);
        line_ints(&o, 0, lb, &users);
        VEC_FREE(&users);
    }
    bins = util_path_join(tmp, "cdata-c");
    {
        uint8_t *b = c_data_compile_char_bin(&d, &len);
        dump_bin(&o, bins, cid, "char", b, len);
        b = c_data_compile_frame_box_bin(d.frame_boxes.v, d.frame_boxes.n, &len);
        dump_bin(&o, bins, cid, "frame_box", b, len);
        b = c_data_compile_hit_box_bin(d.hit_boxes.v, d.hit_boxes.n, &len);
        dump_bin(&o, bins, cid, "hit_box", b, len);
        b = c_data_compile_hit_data_bin(d.hit_data.v, d.hit_data.n, 128, &len);
        dump_bin(&o, bins, cid, "hit_data", b, len);
    }
    free(bins);

    chains = (StrMap){0};
    c_data_parse_chain_tables(opts->root, cid, &chains);
    dict_head(&o, 0, "chain_tables", smap_len(&chains));
    it = 0;
    while (smap_next(&chains, &it, &key, &sv)) {
        StrBuf lab;
        sb_init(&lab);
        sb_putc(&lab, '[');
        put_q(&lab, key);
        sb_putc(&lab, ']');
        line_ints(&o, 1, lab.s, sv.p);
        sb_free(&lab);
    }
    c_data_free_chain_tables(&chains);

    load_or_die(opts->root, cid, &fresh);
    idx = c_data_allocate_hit_box(&fresh, NULL);
    line_i(&o, 0, "alloc.index", idx);
    line_i(&o, 0, "alloc.hit_boxes_len", (int64_t)fresh.hit_boxes.n);
    sb_puts(&o, "alloc.item = ");
    put_hit_box(&o, &fresh.hit_boxes.v[idx]);
    sb_putc(&o, '\n');
    idx = c_data_clone_frame_box(&fresh, 0);
    line_i(&o, 0, "clone.index", idx);
    line_i(&o, 0, "clone.frame_boxes_len", (int64_t)fresh.frame_boxes.n);
    sb_puts(&o, "clone.item = ");
    put_frame_box(&o, &fresh.frame_boxes.v[idx]);
    sb_putc(&o, '\n');

    snprintf(fname, sizeof fname, "cdata/char%02llx.txt", (long long)cid);
    path = util_path_join(opts->out_dir, fname);
    write_out(path, &o);
    free(path);
    sb_free(&o);
    c_data_free(&d);
    c_data_free(&fresh);
}

/* ---- global.txt ---- */

static const char *const exprs[] = {"",
                                    "   ",
                                    "0",
                                    "0x10",
                                    "-5",
                                    "0b101",
                                    "0o17",
                                    "1_000",
                                    "A_HI | A_SPECIAL",
                                    "K_S|K_BACK_MAX",
                                    " ZU | 0x40 ",
                                    "NO_VEC | | NO_ZU",
                                    "FOO",
                                    "FOO | 4",
                                    "BAR",
                                    "0x",
                                    "12abc",
                                    "(1)",
                                    "1 + 2",
                                    "ATK | ATE | CG_ATCK_NG",
                                    "END_OF_DATA|1",
                                    "0xFFFFFFFF",
                                    "-0x20"};
static const int64_t s_values[] = {-300, -257, -256, -129, -128, -127, -1,    0,      1,      127,    128,
                                   255,  256,  65535, 65536, 32767, 32768, 32769, -32768, -32769, 0x12345678};
static const char *const strip_samples[] = {"", "no comments", "a /* b */ c", "/* one */ /* two */", "/* open", "x /* a\nb */ y\n/* c */",
                                            "/*/ x */ y */", "a/**/b", "1 */ 2 /* 3"};
static const char *const split_samples[] = {"", "a, b, c", "a,,b", "f(a, b), c", "{1, 2}, {3, (4, 5)}, 6,", "  x  ", "(a,b", "a)), b", "p, q ,"};

static void put_eval(StrBuf *o, const char *prefix, const char *expr, const StrMap *extra)
{
    int64_t v;
    sb_printf(o, "%s[", prefix);
    put_q(o, expr);
    sb_puts(o, "] = ");
    if (c_data_eval_c_int_try(expr, extra, &v)) put_i(o, v);
    else sb_puts(o, "error");
    sb_putc(o, '\n');
}

static void dump_global(const DumpOpts *opts)
{
    StrBuf o;
    IntVec vals = {0};
    int64_t line;
    BounceVec bounce = {0};
    CancelVec cancel = {0};
    StrMap extra;
    char *path;
    sb_init(&o);
    sb_puts(&o, "# cdata/global.txt\n");
    line = c_data_parse_atck_gauge_tbl(opts->root, &vals);
    line_ints(&o, 0, "atck_gauge.vals", &vals);
    line_i(&o, 0, "atck_gauge.line", line);
    VEC_FREE(&vals);

    c_data_parse_bounce_rules(opts->root, &bounce);
    if (list_head(&o, 0, "bounce_rules", bounce.n))
        for (size_t i = 0; i < bounce.n; i++) {
            const BounceRule *b = &bounce.v[i];
            put_pad(&o, 1);
            sb_printf(&o, "[%zu] = BounceRule(pl_type=%lld, atck_no=%lld, need_air=%lld, prop=%lld, no_fly_screen=%lld, height=", i,
                      (long long)b->pl_type, (long long)b->atck_no, (long long)b->need_air, (long long)b->prop, (long long)b->no_fly_screen);
            pyfloat_percent_sb(&o, b->height, "%.17g");
            sb_puts(&o, ", comment=");
            put_q(&o, b->comment);
            sb_puts(&o, ")\n");
        }
    c_data_parse_cancel_rules(opts->root, &cancel);
    if (list_head(&o, 0, "cancel_rules", cancel.n))
        for (size_t i = 0; i < cancel.n; i++) {
            const CancelRule *r = &cancel.v[i];
            put_pad(&o, 1);
            sb_printf(&o, "[%zu] = CancelRule(pl_type=%lld, act_kind=%lld, move_id=%lld, flags=%lld, comment=", i, (long long)r->pl_type,
                      (long long)r->act_kind, (long long)r->move_id, (long long)r->flags);
            put_q(&o, r->comment);
            if (r->vers && r->vers != CANCEL_VERS_ALL) sb_printf(&o, ", vers=%u", (unsigned)r->vers);
            sb_puts(&o, ")\n");
        }
    sb_printf(&o, "C_CONSTANTS %d\n", C_DATA_N_C_CONSTANTS);
    for (int i = 0; i < C_DATA_N_C_CONSTANTS; i++) {
        sb_printf(&o, "  %s = %lld eval=%lld\n", c_data_c_constants[i].name, (long long)c_data_c_constants[i].value,
                  (long long)c_data_eval_c_int(c_data_c_constants[i].name, NULL));
    }
    smap_init(&extra);
    smap_set(&extra, "FOO", smap_val_i(7));
    smap_set(&extra, "BAR", smap_val_i(0x10));
    for (size_t i = 0; i < sizeof exprs / sizeof exprs[0]; i++) put_eval(&o, "eval", exprs[i], NULL);
    for (size_t i = 0; i < sizeof exprs / sizeof exprs[0]; i++) put_eval(&o, "eval_extra", exprs[i], &extra);
    smap_free(&extra);
    for (size_t i = 0; i < sizeof s_values / sizeof s_values[0]; i++)
        sb_printf(&o, "ints[%lld] = s8=%lld u8=%lld s16=%lld\n", (long long)s_values[i], (long long)c_data_to_s8(s_values[i]),
                  (long long)c_data_to_u8(s_values[i]), (long long)c_data_to_s16(s_values[i]));
    for (size_t i = 0; i < sizeof strip_samples / sizeof strip_samples[0]; i++) {
        char *s = c_data_strip_c_comments(strip_samples[i]);
        sb_puts(&o, "strip[");
        put_q(&o, strip_samples[i]);
        sb_puts(&o, "] = ");
        put_q(&o, s);
        sb_putc(&o, '\n');
        free(s);
    }
    for (size_t i = 0; i < sizeof split_samples / sizeof split_samples[0]; i++) {
        StrList l = c_data_split_top_level_commas(split_samples[i]);
        sb_puts(&o, "split[");
        put_q(&o, split_samples[i]);
        sb_puts(&o, "] = ");
        put_str_list(&o, &l);
        sb_putc(&o, '\n');
        strlist_free(&l);
    }
    path = util_path_join(opts->out_dir, "cdata/global.txt");
    write_out(path, &o);
    free(path);
    sb_free(&o);
    for (size_t i = 0; i < bounce.n; i++) free(bounce.v[i].comment);
    VEC_FREE(&bounce);
    for (size_t i = 0; i < cancel.n; i++) free(cancel.v[i].comment);
    VEC_FREE(&cancel);
}

/* ---- savers.txt ---- */

static void copy_tree(const char *root, const char *dst)
{
    static const char *const subs[] = {"data", "src", "include"};
    for (int s = 0; s < 3; s++) {
        char *from = util_path_join(root, subs[s]);
        char *to = util_path_join(dst, subs[s]);
        StrList names = util_list_dir(from, "*");
        if (!util_mkdirs(to)) util_die("cannot create %s", to);
        for (size_t i = 0; i < names.n; i++) {
            char *src = util_path_join(from, names.v[i]);
            struct stat st;
            if (stat(src, &st) == 0 && S_ISREG(st.st_mode)) {
                char *dstf = util_path_join(to, names.v[i]);
                size_t len;
                unsigned char *b = util_read_bytes(src, &len);
                if (!b) util_die("cannot read %s", src);
                if (!util_write_bytes(dstf, b, len)) util_die("cannot write %s", dstf);
                free(b);
                free(dstf);
            }
            free(src);
        }
        strlist_free(&names);
        free(from);
        free(to);
    }
}

static const char *py_bool(bool b)
{
    return b ? "True" : "False";
}

static void dump_savers(const DumpOpts *opts, const char *tmp, const IntVec *ids)
{
    StrBuf o;
    char *tree = util_path_join(tmp, "tree-c");
    char *path;
    BounceVec bounce = {0};
    CancelVec cancel = {0};
    static const int64_t gauge[4] = {3, 7, 9, 9};
    static const int64_t whiff_ids[3] = {0x00, 0x1c, 0x28};
    sb_init(&o);
    copy_tree(opts->root, tree);
    sb_puts(&o, "# cdata/savers.txt\n");
    for (size_t k = 0; k < ids->n; k++) {
        int64_t cid = ids->v[k];
        CharSourceData d;
        char *p;
        load_or_die(tree, cid, &d);
        p = c_data_save_hit_c(tree, &d);
        sb_printf(&o, "save_hit_c[%02llx] = ", (long long)cid);
        put_rel_path(&o, tree, p);
        sb_putc(&o, '\n');
        free(p);
        p = c_data_save_frame_box_c(tree, &d);
        sb_printf(&o, "save_frame_box_c[%02llx] = ", (long long)cid);
        put_rel_path(&o, tree, p);
        sb_putc(&o, '\n');
        free(p);
        p = c_data_save_hit_dt_c(tree, &d);
        sb_printf(&o, "save_hit_dt_c[%02llx] = ", (long long)cid);
        put_rel_path(&o, tree, p);
        sb_putc(&o, '\n');
        free(p);
        p = c_data_save_char_c(tree, &d);
        sb_printf(&o, "save_char_c[%02llx] = ", (long long)cid);
        put_rel_path(&o, tree, p);
        sb_putc(&o, '\n');
        free(p);
        c_data_free(&d);
    }
    sb_printf(&o, "save_atck_gauge_tbl = %s\n", py_bool(c_data_save_atck_gauge_tbl(tree, gauge, 4)));
    c_data_parse_bounce_rules(tree, &bounce);
    if (bounce.n == 0) util_die("no bounce rules in the tree");
    bounce.v[0].height = 1.25;
    sb_printf(&o, "save_bounce_rules = %s\n", py_bool(c_data_save_bounce_rules(tree, bounce.v, bounce.n)));
    c_data_parse_cancel_rules(tree, &cancel);
    if (cancel.n == 0) util_die("no cancel rules in the tree");
    cancel.v[0].flags ^= 1;
    sb_printf(&o, "save_cancel_rules = %s\n", py_bool(c_data_save_cancel_rules(tree, cancel.v, cancel.n)));
    for (int w = 0; w < 3; w++) {
        bool present = false;
        CharSourceData d;
        for (size_t k = 0; k < ids->n; k++)
            if (ids->v[k] == whiff_ids[w]) present = true;
        if (!present) continue;
        load_or_die(tree, whiff_ids[w], &d);
        if (d.whiff_gauges.n == 0) sb_printf(&o, "save_whiff_gauge_entry[%02llx] = none\n", (long long)whiff_ids[w]);
        else {
            WhiffGaugeEntry *e = &d.whiff_gauges.v[0];
            bool res = c_data_save_whiff_gauge_entry(e, e->amount + 1);
            sb_printf(&o, "save_whiff_gauge_entry[%02llx] = %s amount=%lld line=%lld\n", (long long)whiff_ids[w], py_bool(res),
                      (long long)e->amount, (long long)e->line_no);
        }
        c_data_free(&d);
    }
    path = util_path_join(opts->out_dir, "cdata/savers.txt");
    write_out(path, &o);
    free(path);
    free(tree);
    sb_free(&o);
    for (size_t i = 0; i < bounce.n; i++) free(bounce.v[i].comment);
    VEC_FREE(&bounce);
    for (size_t i = 0; i < cancel.n; i++) free(cancel.v[i].comment);
    VEC_FREE(&cancel);
}

int dump_cdata_chars(const DumpOpts *opts)
{
    char *tmp = tmp_dir(opts->out_dir);
    IntVec ids = parse_ids(opts);
    for (size_t i = 0; i < ids.n; i++) dump_char(opts, tmp, ids.v[i]);
    dump_global(opts);
    dump_savers(opts, tmp, &ids);
    VEC_FREE(&ids);
    free(tmp);
    return 0;
}
