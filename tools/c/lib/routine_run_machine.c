/* routine_run_machine: Machine.__init__ and every method of Machine in routine_run.py (except Machine.truth, which is in
 * routine_run_value.c): animation stepping, field reads/writes, expression evaluation, calls, statement execution,
 * unknown-if joins, snapshots and main-routine path exploration. */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "code_timing.h"
#include "routine_run.h"
#include "routine_run_priv.h"

/* ---- small helpers ---- */

static void set_cleanup(void *p) { calc_set_free(p); }

static bool type_width(const char *w, int *bits, bool *is_signed)
{
    static const struct {
        const char *name;
        int bits;
        bool is_signed;
    } tbl[] = {
        {"Uint8", 8, false},  {"Sint8", 8, true},   {"Uint16", 16, false},
        {"Sint16", 16, true}, {"Uint32", 32, false}, {"Sint32", 32, true},
    };
    for (size_t i = 0; i < sizeof tbl / sizeof tbl[0]; i++) {
        if (!strcmp(w, tbl[i].name)) {
            *bits = tbl[i].bits;
            *is_signed = tbl[i].is_signed;
            return true;
        }
    }
    return false;
}

/* Strip leading/trailing Python whitespace and return a slice of at most max_len bytes (malloc'ed). */
static char *strip_clip(const char *s, size_t max_len)
{
    char *st = util_py_strip(s);
    if (strlen(st) > max_len) st[max_len] = 0;
    return st;
}

static bool has_word(const CalcSym *words, size_t nwords, const char *w)
{
    for (size_t i = 0; i < nwords; i++)
        if (!strcmp(words[i], w)) return true;
    return false;
}

/* ---- Machine.__init__ / free ---- */

RrMachine *rr_machine_new(const StrMap *funcs, const StrMap *tables, const StrMap *consts, const FdPlDatCharData *data,
                          const RrRunOpts *opts_in, RrHooks *hooks)
{
    RrRunOpts opts = opts_in ? *opts_in : routine_run_opts_default();
    RrMachine *m = util_xcalloc(1, sizeof *m);
    char stem[16], hdr[32];
    const CalcSet *fstatics;
    CalcSet *tlocals;
    size_t it;
    CalcSym sym;
    RrWork *fighter;

    m->arena = calc_arena_new();
    m->file_defs = opts.file_defs;
    m->funcs = funcs;
    m->presses = opts.presses;
    if (opts.main && smap_get(funcs, opts.main, NULL)) {
        m->main = calc_sym(opts.main);
        m->main_writes = routine_run_main_routine_writes(funcs, opts.main);
    } else {
        m->main = NULL;
        m->main_writes = calc_set_new();
    }
    m->pending = util_xmalloc(sizeof *m->pending);
    smap_init(m->pending);
    m->tables = tables;
    m->consts = consts;
    m->data = data;
    m->statics = calc_map_new();
    snprintf(stem, sizeof stem, "s_pl%02x", (unsigned)data->char_id);
    fstatics = routine_run_file_statics(stem);
    it = 0;
    while (calc_set_next(fstatics, &it, &sym)) calc_map_set(m->statics, sym, calc_none());
    m->freeze = opts.has_freeze ? calc_int(opts.freeze) : calc_none();
    m->hooks = hooks;
    m->int_tables = opts.int_tables;

    snprintf(hdr, sizeof hdr, "pl%02x_def.h", (unsigned)data->char_id);
    fighter = routine_run_work_new(m->arena, calc_sym("fighter"), rr_header_types(hdr));
    fighter->foreign = routine_run_foreign_lw_writes((int)data->char_id);
    for (size_t i = 0; i < routine_run_n_start_fields; i++) {
        calc_map_set(fighter->fields, calc_sym(routine_run_start_fields[i].name),
                     calc_int(routine_run_start_fields[i].value));
    }
    calc_map_set(fighter->fields, calc_sym("pl_type"), calc_int(data->char_id));
    if (opts.has_facing) {
        calc_map_set(fighter->fields, calc_sym("pl_dir"), calc_int(opts.facing));
        calc_map_set(fighter->fields, calc_sym("disp_dir"), calc_int(opts.facing));
    }
    if (opts.has_sp_type) calc_map_set(fighter->fields, calc_sym("pl_sp_type"), calc_int(opts.sp_type));
    if (opts.has_act_st) calc_map_set(fighter->fields, calc_sym("act_st"), calc_int(opts.act_st));
    if (opts.has_routine_2) calc_map_set(fighter->fields, calc_sym("routine_2"), calc_int(opts.routine_2));
    if (opts.has_level) calc_map_set(fighter->fields, calc_sym("atck_level"), calc_int(opts.level));
    if (opts.airborne == 1) calc_map_set(fighter->fields, calc_sym("pl_stance"), calc_int(ROUTINE_RUN_STANCE_AIR));
    else if (opts.airborne == 0) calc_map_set(fighter->fields, calc_sym("pl_stance"), routine_run_val_ground());

    m->fighter = fighter;
    m->airborne = opts.airborne;
    m->entry = calc_sym("");
    tlocals = routine_run_tlocal_statics(stem);
    it = 0;
    while (calc_set_next(tlocals, &it, &sym)) {
        calc_map_set(m->statics, sym, routine_run_val_local(routine_run_local_new(m->arena, fighter)));
    }
    calc_set_free(tlocals);

    VEC_PUSH(&m->works, fighter);
    smap_init(&m->inert_memo);
    m->stop_lo = 0;
    m->stop_hi = -1;
    m->flash_tick = calc_none();
    m->cur_func = calc_sym("");
    m->vs = routine_run_vssys_new(m->arena, m, false);
    m->scr = routine_run_vssys_new(m->arena, m, true);
    m->expanding = calc_set_new();
    smap_init(&m->ftabs);
    smap_init(&m->itabs);
    m->main_float_writes = calc_set_new();
    return m;
}

void rr_machine_free(RrMachine *m)
{
    size_t it;
    const char *k;
    SmapVal v;
    if (!m) return;
    VEC_FREE(&m->decisions);
    calc_set_free(m->main_writes);
    free(m->main_failed);
    if (m->pending) {
        it = 0;
        while (smap_next(m->pending, &it, &k, &v)) {
            strlist_free(v.p);
            free(v.p);
        }
        smap_free(m->pending);
        free(m->pending);
    }
    calc_map_free(m->statics);
    VEC_FREE(&m->works);
    VEC_FREE(&m->trace);
    VEC_FREE(&m->uncounted);
    VEC_FREE(&m->spawns);
    smap_free(&m->inert_memo);
    VEC_FREE(&m->spawned);
    VEC_FREE(&m->states);
    VEC_FREE(&m->ticks);
    VEC_FREE(&m->steppers);
    VEC_FREE(&m->hit_reads);
    calc_set_free(m->expanding);
    smap_free(&m->ftabs);
    it = 0;
    while (smap_next(&m->itabs, &it, &k, &v)) {
        csrc_int_tables_free(v.p);
        free(v.p);
    }
    smap_free(&m->itabs);
    calc_set_free(m->main_float_writes);
    VEC_FREE(&m->moved);
    calc_arena_free(m->arena);
    free(m);
}

/* ---- animation ---- */

RrStatus rr_load_row(RrMachine *m, RrWork *w, int32_t idx)
{
    const CGFrame *r;
    if (idx < 0 || (size_t)idx >= m->data->rows.n) return rr_unknown("the animation runs past the character's rows");
    r = &m->data->rows.v[idx];
    w->cur = idx;
    calc_map_set(w->fields, calc_sym("cg_prm"), calc_int(routine_run_wrap(r->prm, 8, true)));
    calc_map_set(w->fields, calc_sym("cg_type"), calc_int(routine_run_wrap(r->ftype, 8, true)));
    calc_map_set(w->fields, calc_sym("cg_ctr"), calc_int(routine_run_wrap(r->ctr, 8, true)));
    calc_map_set(w->fields, calc_sym("cg_end_flag"), calc_int(routine_run_wrap(r->end, 8, true)));
    calc_map_set(w->fields, calc_sym("cg_flag1"), calc_int(r->flag1 & 255));
    calc_map_set(w->fields, calc_sym("cg_atck_flag"), calc_int(r->atck & 255));
    calc_map_set(w->fields, calc_sym("cg_rival"), calc_int(routine_run_wrap(r->rival & 0xFFFF, 16, true)));
    return RS_OK;
}

static RrStatus field_int_sub(const RrWork *w, const char *fname, const char *op, int64_t *out)
{
    CalcVal v;
    if (!calc_map_get(w->fields, calc_sym(fname), &v)) return rr_internal("KeyError", "'%s'", fname);
    if (v.kind != CV_INT) return rr_internal("TypeError", "unsupported operand type(s) for %s: 'NoneType' and 'int'", op);
    *out = v.u.i;
    return RS_OK;
}

static RrStatus rr_next_row(RrMachine *m, const RrWork *w, int32_t *out)
{
    int64_t ef;
    RrStatus st = field_int_sub(w, "cg_end_flag", "&", &ef);
    if (st != RS_OK) return st;
    if (ef & 0x80) {
        int64_t tgt = -1;
        frame_data_map_get(&m->data->loop, w->cur, &tgt);
        if (tgt < 0) return rr_unknown("an END row without a loop target");
        *out = (int32_t)tgt;
        return RS_OK;
    }
    *out = w->cur + 1;
    return RS_OK;
}

static RrStatus rr_check_hold(const RrMachine *m, const RrWork *w)
{
    if ((m->data->rows.v[w->cur].ctr & 255) == 255) return rr_unknown("a hold row (cg_ctr 255)");
    return RS_OK;
}

RrStatus rr_char_set(RrMachine *m, RrWork *w, int64_t grp, int64_t no, int64_t frame)
{
    int64_t g = grp & 255, a = no & 255, start_idx;
    RrStatus st;
    CalcVal ctr;
    RrRunState rs;
    calc_map_set(w->fields, calc_sym("char_no.b.grp"), calc_int(g));
    calc_map_set(w->fields, calc_sym("char_no.b.no"), calc_int(a));
    if (!frame_data_map_get(&m->data->start, frame_data_ga_key(g, a), &start_idx)) {
        return rr_unknown("no animation %lld:%lld", (long long)grp, (long long)no);
    }
    if (frame != 0) {
        if (frame < 0 || start_idx + frame >= (int64_t)m->data->rows.n) {
            return rr_unknown("pl_char_set2 names a row outside the animation");
        }
        for (int64_t k = start_idx; k < start_idx + frame; k++) {
            if (m->data->rows.v[k].end & 0x80) return rr_unknown("pl_char_set2 names a row outside the animation");
        }
    }
    rs.tick = m->tick;
    rs.group = (int32_t)g;
    rs.anim = (int32_t)a;
    rs.first_row = (int32_t)(start_idx + frame);
    VEC_PUSH(&m->states, rs);
    if ((st = rr_load_row(m, w, (int32_t)(start_idx + frame))) != RS_OK) return st;
    if (calc_map_get(w->fields, calc_sym("cg_ctr"), &ctr) && routine_run_val_eq(ctr, calc_int(0))) {
        int n = 0;
        for (;;) {
            int32_t nxt = 0;
            if ((st = rr_next_row(m, w, &nxt)) != RS_OK) return st;
            if ((st = rr_load_row(m, w, nxt)) != RS_OK) return st;
            n++;
            if (!calc_map_get(w->fields, calc_sym("cg_ctr"), &ctr) || !routine_run_val_eq(ctr, calc_int(0))) break;
            if (n > 512) return rr_unknown("rows of ctr 0 without an end");
        }
    }
    return rr_check_hold(m, w);
}

RrStatus rr_char_move(RrMachine *m, RrWork *w, int64_t *out)
{
    int64_t end = 0, ctr, c;
    RrStatus st;
    if (w->cur < 0) return rr_unknown("pl_char_move before any animation is set");
    if ((st = field_int_sub(w, "cg_ctr", "-", &ctr)) != RS_OK) return st;
    c = routine_run_wrap(ctr - 1, 8, true);
    calc_map_set(w->fields, calc_sym("cg_ctr"), calc_int(c));
    if (c == 0) {
        int n = 0;
        for (;;) {
            int64_t ef;
            int32_t nxt = 0;
            CalcVal cur_ctr;
            if ((st = field_int_sub(w, "cg_end_flag", "&", &ef)) != RS_OK) return st;
            end = routine_run_wrap(ef & 0x80, 8, true);
            if ((st = rr_next_row(m, w, &nxt)) != RS_OK) return st;
            if ((st = rr_load_row(m, w, nxt)) != RS_OK) return st;
            n++;
            if (!calc_map_get(w->fields, calc_sym("cg_ctr"), &cur_ctr) || !routine_run_val_eq(cur_ctr, calc_int(0))) break;
            if (n > 512) return rr_unknown("rows of ctr 0 without an end");
        }
        if ((st = rr_check_hold(m, w)) != RS_OK) return st;
    }
    *out = end;
    return RS_OK;
}

RrStatus routine_run_frame_jump(RrMachine *m, RrWork *w)
{
    CalcVal prm = routine_run_work_get(w, calc_sym("cg_prm"));
    int64_t c, dummy, ctr;
    int32_t p, target;
    RrStatus st;
    if (prm.kind != CV_INT || prm.u.i >= 0) return RS_OK;
    c = prm.u.i & 0xFF;
    p = w->cur;
    if ((st = rr_char_move(m, w, &dummy)) != RS_OK) return st;
    if (routine_run_val_eq(calc_int(c), routine_run_work_get(w, calc_sym("cg_prm")))) return RS_OK;
    if (!(c & 0x40)) {
        int64_t off = c & 15;
        if (!off) return RS_OK;
        target = p - (int32_t)(off - 1);
        if (target < 0) return rr_unknown("pl_frame_jump jumps before the animation's rows");
        for (int32_t k = target; k < p; k++) {
            if (m->data->rows.v[k].end & 0x80) return rr_unknown("pl_frame_jump jumps before the animation's rows");
        }
    } else {
        int64_t bytes_fwd = (c & 0x3F) * 4;
        if (bytes_fwd % 20 != 0) return rr_unknown("pl_frame_jump forward offset is not a multiple of sizeof(CHAR_DATA)");
        target = p + (int32_t)(bytes_fwd / 20);
        if (target >= (int32_t)m->data->rows.n) return rr_unknown("pl_frame_jump jumps past the animation's rows");
        for (int32_t k = p; k < target; k++) {
            if (m->data->rows.v[k].end & 0x80) return rr_unknown("pl_frame_jump jumps past the animation's rows");
        }
    }
    if ((st = rr_load_row(m, w, target)) != RS_OK) return st;
    if ((st = field_int_sub(w, "cg_ctr", "+", &ctr)) != RS_OK) return st;
    calc_map_set(w->fields, calc_sym("cg_ctr"), calc_int(routine_run_wrap(ctr + 1, 8, true)));
    return rr_char_move(m, w, &dummy);
}

/* ---- reads and writes ---- */

RrStatus routine_run_read(RrMachine *m, CalcVal obj, CalcSym name, CalcVal *out)
{
    if (routine_run_is_work(obj)) {
        RrWork *w = obj.u.work;
        bool is_press = routine_run_is_button_press(name);
        if (is_press || routine_run_is_button_held(name)) {
            int32_t lim = is_press ? 1 : ROUTINE_RUN_HOLD_TICKS;
            RrTraceRec tr;
            if (m->presses) {
                return rr_unknown("a button read (%s) while the job's input presses buttons during the move", name);
            }
            if (m->tick <= lim) {
                if (m->join_unknown) {
                    *out = calc_none();
                    return RS_OK;
                }
                return rr_unknown("%s (%s) read at tick %d, while the command's press is down",
                                  is_press ? "a press edge" : "a held button", name, m->tick);
            }
            tr.tick = m->tick;
            tr.func = m->cur_func;
            tr.line = m->cur_line;
            tr.field = name;
            VEC_PUSH(&m->trace, tr);
            *out = calc_int(0);
            return RS_OK;
        }
        if (!strcmp(name, "tlocal")) {
            *out = routine_run_val_local(routine_run_local_new(m->arena, w));
            return RS_OK;
        }
        if (routine_run_float_prefix(name) || calc_set_has(m->hooks->float_fields, name)) {
            *out = calc_none();
            return RS_OK;
        }
        if (routine_run_is_engine_field(name)) return routine_run_work_engine_read(m, w, name, out);
        if (calc_set_has(w->poisoned, name)) {
            *out = calc_none();
            return RS_OK;
        }
        *out = routine_run_work_get(w, name);
        return RS_OK;
    }
    if (obj.kind == CV_LOCAL || routine_run_is_scratch(obj) || routine_run_is_vssys(obj)) {
        return routine_run_obj_get(m, obj, name, out);
    }
    return rr_unknown("a field of a pointer the run does not hold");
}

RrStatus routine_run_write(RrMachine *m, CalcVal obj, CalcSym name, CalcVal v)
{
    if (routine_run_is_work(obj)) {
        if (routine_run_float_prefix(name) || calc_set_has(m->hooks->float_fields, name)) return RS_OK;
        return routine_run_work_set(m, obj.u.work, name, v);
    }
    if (obj.kind == CV_LOCAL || routine_run_is_scratch(obj) || routine_run_is_vssys(obj)) {
        return routine_run_obj_set(m, obj, name, v);
    }
    return rr_unknown("a write through a pointer the run does not hold");
}

/* ---- evaluation ---- */

static const StrMap *rr_ftables(RrMachine *m, const CFunc *fn)
{
    SmapVal v;
    const StrMap *hit;
    if (smap_get(&m->ftabs, fn->name, &v)) return v.p;
    if (code_timing_local_tables(fn, &hit) != CT_OK) {
        code_timing_err_clear();
        return NULL;
    }
    smap_set(&m->ftabs, fn->name, smap_val_p((void *)hit));
    return hit;
}

static const StrMap *rr_itables(RrMachine *m, const CFunc *fn)
{
    SmapVal v;
    StrMap *hit;
    char *text;
    if (smap_get(&m->itabs, fn->name, &v)) return v.p;
    text = csrc_func_text(fn);
    hit = util_xmalloc(sizeof *hit);
    *hit = csrc_parse_int_tables(text);
    free(text);
    smap_set(&m->itabs, fn->name, smap_val_p(hit));
    return hit;
}

static RrStatus rr_test(RrMachine *m, CalcVal v, const char *what, bool *out)
{
    if (m->join_unknown && (v.kind == CV_NONE || v.kind == CV_GROUND)) {
        if (m->dpos < m->decisions.n) {
            *out = m->decisions.v[m->dpos++];
            return RS_OK;
        }
        return RS_FORK;
    }
    return routine_run_truth(v, what, out);
}

RrStatus routine_run_ev_text(RrMachine *m, const char *text, CalcMap *vars, const CFunc *fn, CalcVal *out)
{
    RrStatus st = RS_OK;
    bool handled = false;
    for (size_t i = 0; i < m->hooks->expr.n; i++) {
        bool taken = false;
        st = m->hooks->expr.v[i](m, text, vars, fn, &taken, out);
        if (st != RS_OK) break;
        if (taken) {
            handled = true;
            break;
        }
    }
    if (st == RS_OK && !handled) {
        const RrExpr *tree = NULL;
        st = routine_run_parse_expr(text, &tree);
        if (st == RS_OK) st = routine_run_ev(m, tree, vars, fn, out);
    }
    if (st == RS_UNKNOWN && !routine_run_err.has_where && routine_run_err.why && routine_run_err.why[0] &&
        routine_run_is_float_text(text) && !strstr(routine_run_err.why, "float")) {
        char *clip = strip_clip(text, 60);
        StrBuf sb;
        sb_init(&sb);
        sb_printf(&sb, "%s (float: %s)", routine_run_err.why, clip);
        free(routine_run_err.why);
        routine_run_err.why = sb_take(&sb);
        free(clip);
    }
    return st;
}

RrStatus rr_ev_int(RrMachine *m, const char *text, CalcMap *vars, const CFunc *fn, int64_t *out)
{
    CalcVal v;
    RrStatus st = routine_run_ev_text(m, text, vars, fn, &v);
    if (st != RS_OK) return st;
    if (v.kind != CV_INT) {
        char *clip = strip_clip(text, 60);
        st = rr_unknown("a value the run does not hold: %s", clip);
        free(clip);
        return st;
    }
    *out = v.u.i;
    return RS_OK;
}

static CalcVal make_fn_tbl(RrMachine *m, const StrList *rows)
{
    RrTbl *t = calc_arena_alloc(m->arena, sizeof *t);
    t->kind = 'f';
    t->fn_rows = rows;
    return routine_run_val_tbl(t);
}

static CalcVal make_int_tbl(RrMachine *m, const CItem *rows)
{
    RrTbl *t = calc_arena_alloc(m->arena, sizeof *t);
    t->kind = 'i';
    t->int_rows = rows;
    return routine_run_val_tbl(t);
}

static RrStatus rr_lookup(RrMachine *m, CalcSym name, CalcMap *vars, const CFunc *fn, CalcVal *out)
{
    SmapVal sv;
    const StrMap *edefs;
    if (calc_map_get(vars, name, out)) return RS_OK;
    if (calc_map_get(m->statics, name, out)) return RS_OK;
    if (fn) {
        const StrMap *ft = rr_ftables(m, fn);
        const StrMap *it;
        if (ft && smap_get(ft, name, &sv)) {
            *out = make_fn_tbl(m, sv.p);
            return RS_OK;
        }
        it = rr_itables(m, fn);
        if (it && smap_get(it, name, &sv)) {
            *out = make_int_tbl(m, sv.p);
            return RS_OK;
        }
    }
    if (m->consts && smap_get(m->consts, name, &sv)) {
        *out = calc_int(sv.i);
        return RS_OK;
    }
    if (m->int_tables && smap_get(m->int_tables, name, &sv)) {
        *out = make_int_tbl(m, sv.p);
        return RS_OK;
    }
    if (m->tables && smap_get(m->tables, name, &sv)) {
        const CTable *ct = sv.p;
        if (ct && ct->rows.n > 0) {
            *out = make_fn_tbl(m, &ct->rows.v[0]);
            return RS_OK;
        }
    }
    if (m->funcs && smap_get(m->funcs, name, NULL)) {
        *out = routine_run_val_fn(name);
        return RS_OK;
    }
    if (!strcmp(name, "vs_sys_work") || !strcmp(name, "vs_sys_w")) {
        CalcVal v = {0};
        v.kind = CV_VSSYS;
        v.u.vs = m->vs;
        *out = v;
        return RS_OK;
    }
    if (!strcmp(name, "scr_work")) {
        CalcVal v = {0};
        v.kind = CV_SCRWORK;
        v.u.vs = m->scr;
        *out = v;
        return RS_OK;
    }
    if (!strcmp(name, "col_work")) {
        *out = routine_run_val_scratch(routine_run_scratch_new(m->arena));
        return RS_OK;
    }
    if (!strcmp(name, "Sys")) {
        *out = routine_run_val_opaque(routine_run_opaque_new(m->arena, calc_sym("Sys")));
        return RS_OK;
    }
    if (!strcmp(name, "work_rest_cnt")) {
        size_t used = (m->fx && m->fx_ops) ? m->fx_ops->live_count(m) : 0;
        *out = calc_int(246 - (int64_t)used);
        return RS_OK;
    }
    if (m->file_defs && smap_get(m->file_defs, name, &sv) && !calc_set_has(m->expanding, name)) {
        RrStatus st;
        calc_set_add(m->expanding, name);
        st = routine_run_ev_text(m, sv.p, vars, fn, out);
        calc_set_discard(m->expanding, name);
        return st;
    }
    edefs = routine_run_engine_defs();
    if (smap_get(edefs, name, &sv) && !calc_set_has(m->expanding, name)) {
        CalcMap *empty = calc_map_new();
        RrStatus st;
        calc_set_add(m->expanding, name);
        st = routine_run_ev_text(m, sv.p, empty, NULL, out);
        calc_set_discard(m->expanding, name);
        calc_map_free(empty);
        return st;
    }
    if (!strcmp(name, "TRUE")) {
        *out = calc_int(1);
        return RS_OK;
    }
    if (!strcmp(name, "FALSE") || !strcmp(name, "NULL")) {
        *out = calc_int(0);
        return RS_OK;
    }
    return rr_unknown("a name the run does not know: %s", name);
}

static RrStatus rr_index(RrMachine *m, CalcVal base, CalcVal idx, CalcVal *out)
{
    const RrTbl *tbl;
    if (routine_run_is_scratch(base)) {
        *out = base;
        return RS_OK;
    }
    if (idx.kind != CV_INT) return rr_unknown("a table index the run does not hold");
    if (base.kind != CV_TBL) return rr_unknown("an index into something that is not a table");
    tbl = base.u.tbl;
    if (tbl->kind == 'f') {
        if (!tbl->fn_rows || idx.u.i < 0 || (uint64_t)idx.u.i >= tbl->fn_rows->n) return rr_unknown("a table index out of range");
        *out = routine_run_val_fn(calc_sym(tbl->fn_rows->v[idx.u.i]));
        return RS_OK;
    } else {
        const CItem *item;
        CalcMap *empty;
        RrStatus st;
        if (!tbl->int_rows || idx.u.i < 0 || (uint64_t)idx.u.i >= tbl->int_rows->n) return rr_unknown("a table index out of range");
        item = &tbl->int_rows->items[idx.u.i];
        if (!item->text) {
            *out = make_int_tbl(m, item);
            return RS_OK;
        }
        empty = calc_map_new();
        st = routine_run_ev_text(m, item->text, empty, NULL, out);
        calc_map_free(empty);
        return st;
    }
}

RrStatus routine_run_key(RrMachine *m, const RrExpr *node, CalcMap *vars, const CFunc *fn, CalcVal *obj_out,
                         CalcSym *name_out)
{
    RrStatus st;
    if (node->kind == RX_MEM) {
        if ((st = routine_run_ev(m, node->a, vars, fn, obj_out)) != RS_OK) return st;
        *name_out = node->s;
        return RS_OK;
    }
    if (node->kind == RX_IDX) {
        CalcVal obj, iv;
        CalcSym name;
        StrBuf sb;
        if ((st = routine_run_key(m, node->a, vars, fn, &obj, &name)) != RS_OK) return st;
        if ((st = routine_run_ev(m, node->b, vars, fn, &iv)) != RS_OK) return st;
        sb_init(&sb);
        if (iv.kind != CV_INT) {
            if (routine_run_is_scratch(obj) && obj.kind != CV_OPAQUE) {
                sb_printf(&sb, "%s[?]", name);
                *obj_out = obj;
                *name_out = calc_sym(sb.s);
                sb_free(&sb);
                return RS_OK;
            }
            sb_free(&sb);
            return rr_unknown("an array index the run does not hold");
        }
        sb_printf(&sb, "%s[%lld]", name, (long long)iv.u.i);
        *obj_out = obj;
        *name_out = calc_sym(sb.s);
        sb_free(&sb);
        return RS_OK;
    }
    return rr_unknown("an assignment target the run does not read");
}

CalcVal routine_run_cast(const CalcSym *words, size_t nwords, CalcVal v)
{
    if (has_word(words, nwords, "*")) return v;
    for (size_t i = 0; i < nwords; i++) {
        int bits;
        bool is_signed;
        if (type_width(words[i], &bits, &is_signed)) {
            return v.kind == CV_INT ? calc_int(routine_run_wrap(v.u.i, bits, is_signed)) : calc_none();
        }
    }
    if (has_word(words, nwords, "int") || has_word(words, nwords, "long")) {
        return v.kind == CV_INT ? calc_int(routine_run_s32(v.u.i)) : calc_none();
    }
    if (has_word(words, nwords, "short")) {
        return v.kind == CV_INT ? calc_int(routine_run_wrap(v.u.i, 16, true)) : calc_none();
    }
    if (has_word(words, nwords, "char")) {
        return v.kind == CV_INT ? calc_int(routine_run_wrap(v.u.i, 8, !has_word(words, nwords, "unsigned"))) : calc_none();
    }
    if (has_word(words, nwords, "unsigned")) {
        return v.kind == CV_INT ? calc_int((int64_t)((uint64_t)v.u.i & 0xFFFFFFFFu)) : calc_none();
    }
    return calc_none();
}

static RrStatus rr_store(RrMachine *m, const RrExpr *target, CalcVal v, CalcMap *vars, const CFunc *fn)
{
    CalcVal obj;
    CalcSym name;
    RrStatus st;
    if (target->kind == RX_ID) {
        if (!calc_map_get(vars, target->s, NULL) && calc_map_get(m->statics, target->s, NULL)) {
            calc_map_set(m->statics, target->s, v);
        } else {
            calc_map_set(vars, target->s, v);
        }
        return RS_OK;
    }
    if ((st = routine_run_key(m, target, vars, fn, &obj, &name)) != RS_OK) return st;
    return routine_run_write(m, obj, name, v);
}

static RrStatus rr_assign(RrMachine *m, const RrExpr *n, CalcMap *vars, const CFunc *fn, CalcVal *out)
{
    CalcSym op = n->s;
    const RrExpr *lhs = n->a, *rhs = n->b;
    RrStatus st;
    CalcVal v;
    if (lhs->kind == RX_CALL && lhs->a->kind == RX_ID && lhs->n == 1 &&
        (!strcmp(lhs->a->s, "HI_BYTE") || !strcmp(lhs->a->s, "LO_BYTE"))) {
        bool hi = !strcmp(lhs->a->s, "HI_BYTE");
        const RrExpr *target = lhs->items[0];
        CalcVal cur;
        if ((st = routine_run_ev(m, rhs, vars, fn, &v)) != RS_OK) return st;
        if (strcmp(op, "=") != 0) {
            CalcVal old_b;
            CalcSym binop = calc_sym_n(op, strlen(op) - 1);
            if ((st = routine_run_ev(m, lhs, vars, fn, &old_b)) != RS_OK) return st;
            if ((st = routine_run_compound(m, binop, old_b, v, &v)) != RS_OK) return st;
        }
        if ((st = routine_run_ev(m, target, vars, fn, &cur)) != RS_OK) return st;
        if (cur.kind == CV_INT && v.kind == CV_INT) {
            int64_t nv = hi ? ((cur.u.i & 0x00FF) | ((v.u.i & 0xFF) << 8)) : ((cur.u.i & 0xFF00) | (v.u.i & 0xFF));
            if ((st = rr_store(m, target, calc_int(nv), vars, fn)) != RS_OK) return st;
        } else {
            if ((st = rr_store(m, target, calc_none(), vars, fn)) != RS_OK) return st;
        }
        *out = v.kind == CV_INT ? calc_int(routine_run_wrap(v.u.i, 8, true)) : calc_none();
        return RS_OK;
    }
    if (lhs->kind == RX_MEM && (routine_run_float_prefix(lhs->s) || calc_set_has(m->hooks->float_fields, lhs->s))) {
        if ((st = routine_run_skippable(rhs)) != RS_OK) return st;
        if (m->join_unknown) {
            CalcVal owner;
            if ((st = routine_run_ev(m, lhs->a, vars, fn, &owner)) != RS_OK) return st;
            if (owner.kind == CV_WORK && owner.u.work == m->fighter) calc_set_add(m->main_float_writes, lhs->s);
        }
        *out = calc_none();
        return RS_OK;
    }
    if ((st = routine_run_ev(m, rhs, vars, fn, &v)) != RS_OK) return st;
    if (strcmp(op, "=") != 0) {
        CalcVal old;
        CalcSym binop = calc_sym_n(op, strlen(op) - 1);
        if ((st = routine_run_ev(m, lhs, vars, fn, &old)) != RS_OK) return st;
        if ((st = routine_run_compound(m, binop, old, v, &v)) != RS_OK) return st;
    }
    if (lhs->kind == RX_ID) {
        CalcVal cur;
        if (calc_map_get(vars, lhs->s, &cur) && routine_run_is_scratch(cur)) {
            *out = calc_none();
            return RS_OK;
        }
    }
    if ((st = rr_store(m, lhs, v, vars, fn)) != RS_OK) return st;
    *out = v;
    return RS_OK;
}

static RrStatus rr_call_expr(RrMachine *m, const RrExpr *n, CalcMap *vars, const CFunc *fn, CalcVal *out);

RrStatus routine_run_ev(RrMachine *m, const RrExpr *n, CalcMap *vars, const CFunc *fn, CalcVal *out)
{
    RrStatus st;
    switch (n->kind) {
    case RX_NUM: *out = calc_int(n->num); return RS_OK;
    case RX_FLT:
    case RX_STR: *out = calc_none(); return RS_OK;
    case RX_ID: return rr_lookup(m, n->s, vars, fn, out);
    case RX_MEM: {
        CalcVal obj;
        if ((st = routine_run_ev(m, n->a, vars, fn, &obj)) != RS_OK) return st;
        return routine_run_read(m, obj, n->s, out);
    }
    case RX_IDX: {
        const RrExpr *inner = n->a;
        CalcVal base, iv;
        while (inner->kind == RX_IDX) inner = inner->a;
        if (inner->kind == RX_MEM) {
            CalcVal obj;
            CalcSym name;
            if ((st = routine_run_key(m, n, vars, fn, &obj, &name)) != RS_OK) return st;
            if (obj.kind == CV_LOCAL || routine_run_is_vssys(obj) || routine_run_is_scratch(obj)) {
                return routine_run_obj_get(m, obj, name, out);
            }
            if (routine_run_is_work(obj)) return routine_run_read(m, obj, name, out);
        }
        if ((st = routine_run_ev(m, n->a, vars, fn, &base)) != RS_OK) return st;
        if ((st = routine_run_ev(m, n->b, vars, fn, &iv)) != RS_OK) return st;
        return rr_index(m, base, iv, out);
    }
    case RX_UN: {
        CalcVal v;
        if ((st = routine_run_ev(m, n->a, vars, fn, &v)) != RS_OK) return st;
        if (!strcmp(n->s, "!") &&
            (v.kind == CV_WORK || v.kind == CV_LOCAL || v.kind == CV_FN || v.kind == CV_OPAQUE)) {
            *out = calc_int(0);
            return RS_OK;
        }
        if (v.kind != CV_INT) {
            *out = calc_none();
            return RS_OK;
        }
        if (!strcmp(n->s, "!")) *out = calc_int(v.u.i == 0 ? 1 : 0);
        else if (!strcmp(n->s, "~")) *out = calc_int(routine_run_s32((int64_t)(~(uint64_t)v.u.i)));
        else if (!strcmp(n->s, "-")) *out = calc_int(routine_run_s32((int64_t)(-(uint64_t)v.u.i)));
        else *out = v;
        return RS_OK;
    }
    case RX_BIN: return routine_run_bin(m, n, vars, fn, out);
    case RX_TERN: {
        CalcVal c;
        bool cond;
        if ((st = routine_run_ev(m, n->a, vars, fn, &c)) != RS_OK) return st;
        if ((st = rr_test(m, c, "a ?: condition", &cond)) != RS_OK) return st;
        return routine_run_ev(m, cond ? n->b : n->c, vars, fn, out);
    }
    case RX_CAST: {
        CalcVal v;
        if ((st = routine_run_ev(m, n->a, vars, fn, &v)) != RS_OK) return st;
        *out = routine_run_cast(n->words, n->nwords, v);
        return RS_OK;
    }
    case RX_COMMA: {
        CalcVal v = calc_none();
        for (size_t i = 0; i < n->n; i++) {
            if ((st = routine_run_ev(m, n->items[i], vars, fn, &v)) != RS_OK) return st;
        }
        *out = v;
        return RS_OK;
    }
    case RX_ADDR: {
        const RrExpr *inner = n->a;
        CalcVal v;
        if (inner->kind == RX_ID && calc_map_get(vars, inner->s, &v) && routine_run_is_scratch(v)) {
            *out = v;
            return RS_OK;
        }
        if (inner->kind == RX_IDX && inner->a->kind == RX_MEM && !strcmp(inner->a->s, "tlocal") &&
            inner->b->kind == RX_NUM && inner->b->num == 0) {
            return routine_run_ev(m, inner->a, vars, fn, out);
        }
        *out = routine_run_val_scratch(routine_run_scratch_new(m->arena));
        return RS_OK;
    }
    case RX_DEREF: {
        CalcVal v;
        if ((st = routine_run_ev(m, n->a, vars, fn, &v)) != RS_OK) return st;
        if (v.kind == CV_FN) {
            *out = v;
            return RS_OK;
        }
        return rr_unknown("a dereference the run does not read");
    }
    case RX_ASSIGN: return rr_assign(m, n, vars, fn, out);
    case RX_PRE:
    case RX_POST: {
        CalcVal old, nv;
        if ((st = routine_run_ev(m, n->a, vars, fn, &old)) != RS_OK) return st;
        nv = old.kind == CV_INT ? calc_int(util_add(old.u.i, !strcmp(n->s, "++") ? 1 : -1)) : calc_none();
        if ((st = rr_store(m, n->a, nv, vars, fn)) != RS_OK) return st;
        *out = n->kind == RX_PRE ? nv : old;
        return RS_OK;
    }
    case RX_CALL: return rr_call_expr(m, n, vars, fn, out);
    default: return rr_unknown("an expression the run does not read (%s)", routine_run_expr_kind_name(n->kind));
    }
}

static RrStatus bin_int_op(const char *op, int64_t a, int64_t b, CalcVal *out)
{
    uint64_t ua = (uint64_t)a, ub = (uint64_t)b;
    if (!strcmp(op, "+")) {
        *out = calc_int(routine_run_s32((int64_t)(ua + ub)));
        return RS_OK;
    }
    if (!strcmp(op, "-")) {
        *out = calc_int(routine_run_s32((int64_t)(ua - ub)));
        return RS_OK;
    }
    if (!strcmp(op, "*")) {
        *out = calc_int(routine_run_s32((int64_t)(ua * ub)));
        return RS_OK;
    }
    if (!strcmp(op, "/") || !strcmp(op, "%")) {
        uint64_t aa, bb, q;
        int64_t sq;
        if (b == 0) return rr_unknown("a division by zero");
        aa = a < 0 ? 0u - (uint64_t)a : (uint64_t)a;
        bb = b < 0 ? 0u - (uint64_t)b : (uint64_t)b;
        q = aa / bb;
        sq = (a < 0) == (b < 0) ? (int64_t)q : (int64_t)(0u - q);
        if (!strcmp(op, "/")) *out = calc_int(routine_run_s32(sq));
        else *out = calc_int(routine_run_s32((int64_t)(ua - (uint64_t)sq * ub)));
        return RS_OK;
    }
    if (!strcmp(op, "<<")) {
        *out = calc_int(routine_run_s32((int64_t)(ua << (b & 31))));
        return RS_OK;
    }
    if (!strcmp(op, ">>")) {
        *out = calc_int(util_shr(a, b & 31));
        return RS_OK;
    }
    if (!strcmp(op, "&")) {
        *out = calc_int(a & b);
        return RS_OK;
    }
    if (!strcmp(op, "|")) {
        *out = calc_int(a | b);
        return RS_OK;
    }
    if (!strcmp(op, "^")) {
        *out = calc_int(a ^ b);
        return RS_OK;
    }
    if (!strcmp(op, "==")) *out = calc_int(a == b ? 1 : 0);
    else if (!strcmp(op, "!=")) *out = calc_int(a != b ? 1 : 0);
    else if (!strcmp(op, "<")) *out = calc_int(a < b ? 1 : 0);
    else if (!strcmp(op, ">")) *out = calc_int(a > b ? 1 : 0);
    else if (!strcmp(op, "<=")) *out = calc_int(a <= b ? 1 : 0);
    else if (!strcmp(op, ">=")) *out = calc_int(a >= b ? 1 : 0);
    else return rr_internal("KeyError", "'%s'", op);
    return RS_OK;
}

RrStatus routine_run_bin(RrMachine *m, const RrExpr *n, CalcMap *vars, const CFunc *fn, CalcVal *out)
{
    const char *op = n->s;
    RrStatus st;
    CalcVal a, b;
    bool is_and = !strcmp(op, "&&"), is_or = !strcmp(op, "||");
    if ((is_and || is_or) && m->join_unknown) {
        CalcVal lv, rv;
        bool at, bt;
        if ((st = routine_run_ev(m, n->a, vars, fn, &lv)) != RS_OK) return st;
        if ((st = rr_test(m, lv, is_and ? "left of &&" : "left of ||", &at)) != RS_OK) return st;
        if (is_and && !at) {
            *out = calc_int(0);
            return RS_OK;
        }
        if (is_or && at) {
            *out = calc_int(1);
            return RS_OK;
        }
        if ((st = routine_run_ev(m, n->b, vars, fn, &rv)) != RS_OK) return st;
        if ((st = rr_test(m, rv, is_and ? "right of &&" : "right of ||", &bt)) != RS_OK) return st;
        *out = calc_int(bt ? 1 : 0);
        return RS_OK;
    }
    if (is_and || is_or) {
        CalcVal lv, rv;
        bool at, bt;
        st = routine_run_ev(m, n->a, vars, fn, &lv);
        if (st == RS_UNKNOWN) {
            if (!m->has_guard || !(rr_pure_expr(n->a) && rr_pure_expr(n->b))) return st;
            routine_run_err_clear();
            lv = calc_none();
        } else if (st != RS_OK) {
            return st;
        }
        if (lv.kind == CV_NONE && rr_pure_expr(n->b)) {
            if ((st = routine_run_ev(m, n->b, vars, fn, &rv)) != RS_OK) return st;
            if (is_and && routine_run_val_eq(rv, calc_int(0))) {
                *out = calc_int(0);
                return RS_OK;
            }
            if (is_or && rv.kind == CV_INT && rv.u.i != 0) {
                *out = calc_int(1);
                return RS_OK;
            }
        }
        if ((st = routine_run_truth(lv, is_and ? "left of &&" : "left of ||", &at)) != RS_OK) return st;
        if (is_and) {
            if (!at) {
                *out = calc_int(0);
                return RS_OK;
            }
            if ((st = routine_run_ev(m, n->b, vars, fn, &rv)) != RS_OK) return st;
            if ((st = routine_run_truth(rv, "right of &&", &bt)) != RS_OK) return st;
            *out = calc_int(bt ? 1 : 0);
            return RS_OK;
        }
        if (at) {
            *out = calc_int(1);
            return RS_OK;
        }
        if ((st = routine_run_ev(m, n->b, vars, fn, &rv)) != RS_OK) return st;
        if ((st = routine_run_truth(rv, "right of ||", &bt)) != RS_OK) return st;
        *out = calc_int(bt ? 1 : 0);
        return RS_OK;
    }
    if ((st = routine_run_ev(m, n->a, vars, fn, &a)) != RS_OK) return st;
    if ((st = routine_run_ev(m, n->b, vars, fn, &b)) != RS_OK) return st;
    if (a.kind == CV_GROUND || b.kind == CV_GROUND) {
        CalcVal other = a.kind == CV_GROUND ? b : a;
        if ((!strcmp(op, "==") || !strcmp(op, "!=")) && routine_run_val_eq(other, calc_int(ROUTINE_RUN_STANCE_AIR))) {
            *out = calc_int(!strcmp(op, "!=") ? 1 : 0);
            return RS_OK;
        }
        return rr_unknown("pl_stance is stand or crouch on the ground, and the run does not tell which");
    }
    if ((!strcmp(op, "==") || !strcmp(op, "!=")) &&
        (((a.kind == CV_WORK || a.kind == CV_OPAQUE) && routine_run_val_eq(b, calc_int(0))) ||
         ((b.kind == CV_WORK || b.kind == CV_OPAQUE) && routine_run_val_eq(a, calc_int(0))))) {
        *out = calc_int(!strcmp(op, "!=") ? 1 : 0);
        return RS_OK;
    }
    if ((!strcmp(op, "+") || !strcmp(op, "-")) && routine_run_is_scratch(a) && a.kind != CV_OPAQUE && b.kind == CV_INT) {
        *out = a;
        return RS_OK;
    }
    if (a.kind != CV_INT || b.kind != CV_INT) {
        *out = calc_none();
        return RS_OK;
    }
    return bin_int_op(op, a.u.i, b.u.i, out);
}

RrStatus routine_run_compound(RrMachine *m, CalcSym op, CalcVal a, CalcVal b, CalcVal *out)
{
    (void)m;
    if (a.kind != CV_INT || b.kind != CV_INT) {
        *out = calc_none();
        return RS_OK;
    }
    return bin_int_op(op, a.u.i, b.u.i, out);
}

RrStatus routine_run_skippable(const RrExpr *rhs)
{
    VEC(const RrExpr *) stack = {0};
    RrStatus st = RS_OK;
    VEC_PUSH(&stack, rhs);
    while (stack.n) {
        const RrExpr *x = stack.v[--stack.n];
        if (x->kind == RX_ASSIGN || x->kind == RX_PRE || x->kind == RX_POST) {
            st = rr_unknown("a float write whose right side changes something");
            break;
        }
        if (x->kind == RX_CALL &&
            !(x->a->kind == RX_ID && (!strcmp(x->a->s, "DOT_X") || !strcmp(x->a->s, "DOT_Y") || !strcmp(x->a->s, "DOT_Z")))) {
            st = rr_unknown("a float write whose right side calls a routine");
            break;
        }
        if (x->a) VEC_PUSH(&stack, x->a);
        if (x->b) VEC_PUSH(&stack, x->b);
        if (x->c) VEC_PUSH(&stack, x->c);
        for (size_t i = 0; i < x->n; i++) VEC_PUSH(&stack, x->items[i]);
    }
    VEC_FREE(&stack);
    return st;
}

/* ---- calls ---- */

static RrStatus rr_byte_of(RrMachine *m, const char *name, const RrExpr *arg, CalcMap *vars, const CFunc *fn, CalcVal *out)
{
    CalcVal obj, v;
    CalcSym field_name;
    RrStatus st;
    SmapVal tv;
    bool has_t = false;
    if (arg->kind != RX_MEM) return rr_unknown("%s of a value that is not a field", name);
    if ((st = routine_run_key(m, arg, vars, fn, &obj, &field_name)) != RS_OK) return st;
    if (routine_run_is_work(obj)) {
        has_t = smap_get(rr_header_types("pl_work.h"), field_name, &tv);
    } else if (obj.kind == CV_LOCAL) {
        const char *br = strchr(field_name, '[');
        CalcSym base = br ? calc_sym_n(field_name, (size_t)(br - field_name)) : field_name;
        has_t = obj.u.local->work->ltypes && smap_get(obj.u.local->work->ltypes, base, &tv);
    } else {
        return rr_unknown("%s of a field of a pointer the run does not hold", name);
    }
    if (!has_t || routine_run_width_bits(tv.i) < 16) {
        return rr_unknown("%s of a field the run does not know as 16 bits or more: %s", name, field_name);
    }
    if ((st = routine_run_ev(m, arg, vars, fn, &v)) != RS_OK) return st;
    if (v.kind != CV_INT) {
        *out = calc_none();
        return RS_OK;
    }
    {
        int64_t byte = !strcmp(name, "HI_BYTE") ? (util_shr(v.u.i, 8) & 255) : (v.u.i & 255);
        *out = calc_int(routine_run_wrap(byte, 8, true));
    }
    return RS_OK;
}

static RrStatus eval_args(RrMachine *m, const RrExpr *const *items, size_t n, CalcMap *vars, const CFunc *fn,
                          CalcVal **args_out)
{
    CalcVal *args = n ? util_xmalloc(n * sizeof *args) : NULL;
    for (size_t i = 0; i < n; i++) {
        RrStatus st = routine_run_ev(m, items[i], vars, fn, &args[i]);
        if (st != RS_OK) {
            free(args);
            return st;
        }
    }
    *args_out = args;
    return RS_OK;
}

static RrStatus rr_call_expr(RrMachine *m, const RrExpr *n, CalcMap *vars, const CFunc *fn, CalcVal *out)
{
    const RrExpr *callee = n->a;
    CalcSym name;
    CalcVal *args = NULL;
    RrStatus st;
    if (callee->kind == RX_ID && !calc_map_get(vars, callee->s, NULL)) {
        name = callee->s;
        if (!strcmp(name, "DOT_X") || !strcmp(name, "DOT_Y") || !strcmp(name, "DOT_Z")) {
            *out = calc_none();
            return RS_OK;
        }
        if ((!strcmp(name, "HI_BYTE") || !strcmp(name, "LO_BYTE")) && n->n == 1) {
            return rr_byte_of(m, name, n->items[0], vars, fn, out);
        }
        if (smap_get(&m->hooks->inert, name, NULL) && !smap_get(&m->hooks->calls, name, NULL)) {
            for (size_t i = 0; i < n->n; i++) {
                if ((st = routine_run_skippable(n->items[i])) != RS_OK) return st;
            }
            *out = calc_none();
            return RS_OK;
        }
        if (smap_get(&m->hooks->calls, name, NULL)) {
            if ((st = eval_args(m, n->items, n->n, vars, fn, &args)) != RS_OK) return st;
            st = routine_run_call_named(m, name, args, n->n, out);
            free(args);
            return st;
        }
        {
            PyReMatch *lm = pyre_match(rr_lw_macro_re(), name, 0, PYRE_END);
            if (lm) {
                CalcVal wv;
                pyre_match_free(lm);
                if (n->n < 1) return rr_internal("IndexError", "list index out of range");
                if ((st = routine_run_ev(m, n->items[0], vars, fn, &wv)) != RS_OK) return st;
                if (!routine_run_is_work(wv)) return rr_unknown("a local work of a pointer the run does not hold");
                *out = routine_run_val_local(routine_run_local_new(m->arena, wv.u.work));
                return RS_OK;
            }
        }
        if (!smap_get(m->funcs, name, NULL)) {
            if ((st = eval_args(m, n->items, n->n, vars, fn, &args)) != RS_OK) return st;
            st = routine_run_call_named(m, name, args, n->n, out);
            free(args);
            return st;
        }
    } else {
        CalcVal c;
        const RrExpr *target = callee->kind == RX_DEREF ? callee->a : callee;
        if ((st = routine_run_ev(m, target, vars, fn, &c)) != RS_OK) return st;
        if (c.kind != CV_FN) return rr_unknown("a call through a value the run does not hold");
        name = c.u.fn;
    }
    if ((st = eval_args(m, n->items, n->n, vars, fn, &args)) != RS_OK) return st;
    st = routine_run_call_named(m, name, args, n->n, out);
    free(args);
    return st;
}

static bool sym_list_has(const CalcSym *seen, size_t nseen, CalcSym name)
{
    for (size_t i = 0; i < nseen; i++)
        if (seen[i] == name) return true;
    return false;
}

static bool rr_pure_inert(RrMachine *m, CalcSym name, const CalcSym *seen, size_t nseen)
{
    SmapVal sv;
    const CFunc *fn;
    bool ok;
    if (smap_get(&m->inert_memo, name, &sv)) return sv.i != 0;
    if (sym_list_has(seen, nseen, name)) return false;
    fn = smap_get(m->funcs, name, &sv) ? sv.p : NULL;
    ok = fn != NULL;
    if (ok) {
        char *text = csrc_func_text(fn);
        const char *brace = strchr(text, '{');
        const char *body = brace ? brace : text;
        PyReMatch *am = pyre_search(rr_assign_re(), body, 0, PYRE_END);
        PyReMatch *sm = am ? NULL : pyre_search(rr_step_re(), body, 0, PYRE_END);
        ok = !am && !sm && !strstr(body, "return");
        pyre_match_free(am);
        pyre_match_free(sm);
        if (ok) {
            PyReFindall calls = pyre_findall(rr_ident_call_re(), body, 0, PYRE_END);
            CalcSym *next_seen = util_xmalloc((nseen + 1) * sizeof *next_seen);
            if (nseen) memcpy(next_seen, seen, nseen * sizeof *next_seen);
            next_seen[nseen] = name;
            for (size_t i = 0; i < calls.n; i++) {
                const char *callee = calls.v[i];
                if (rr_is_keyword(callee) || smap_get(&m->hooks->inert, callee, NULL)) continue;
                if (smap_get(m->funcs, callee, NULL) && rr_pure_inert(m, calc_sym(callee), next_seen, nseen + 1)) continue;
                ok = false;
                break;
            }
            free(next_seen);
            pyre_findall_free(&calls);
        }
        free(text);
    }
    smap_set(&m->inert_memo, name, smap_val_i(ok ? 1 : 0));
    return ok;
}

RrStatus routine_run_call_named(RrMachine *m, CalcSym name, const CalcVal *args, size_t n, CalcVal *out)
{
    SmapVal sv;
    PyReMatch *sm;
    if (smap_get(&m->hooks->calls, name, &sv)) {
        const RrCall *c = sv.p;
        RrWork *w = (n > 0 && routine_run_is_work(args[0])) ? args[0].u.work : m->fighter;
        return c->fn(c, m, w, args, n, out);
    }
    if (smap_get(&m->hooks->inert, name, NULL)) {
        *out = calc_none();
        return RS_OK;
    }
    if (smap_get(m->funcs, name, NULL)) {
        if (rr_pure_inert(m, name, NULL, 0)) {
            *out = calc_none();
            return RS_OK;
        }
        return routine_run_call(m, m->fighter, name, args, n, out);
    }
    if (m->fx && m->fx_ops) {
        bool taken = false;
        RrStatus st = m->fx_ops->lw_local(m, name, args, n, &taken, out);
        if (st != RS_OK || taken) return st;
    }
    sm = pyre_match(rr_spawn_re(), name, 0, PYRE_END);
    if (sm) {
        PyReMatch *stem_m;
        RrSpawn sp = {m->tick, name};
        RrWork *stub;
        pyre_match_free(sm);
        VEC_PUSH(&m->spawns, sp);
        stem_m = pyre_match(pyre_cached("^((?:shl|pls)[0-9a-f]{2}_[0-9a-f]{2})", PYRE_I), name, 0, PYRE_END);
        if (stem_m) {
            char *stem = pyre_m_group(stem_m, 1);
            int64_t stype = 0;
            bool has_type;
            const StrMap *writes;
            size_t wi = 0;
            const char *wk;
            SmapVal wv;
            pyre_match_free(stem_m);
            for (char *p = stem; *p; p++) *p = (char)tolower((unsigned char)*p);
            has_type = routine_run_shot_type_of(stem, args, n, &stype);
            writes = routine_run_shot_writes(stem, has_type, stype);
            while (smap_next(writes, &wi, &wk, &wv)) {
                const StrList *src_l = wv.p;
                SmapVal pv;
                StrList *dst_l;
                if (smap_get(m->pending, wk, &pv)) {
                    dst_l = pv.p;
                } else {
                    dst_l = util_xcalloc(1, sizeof *dst_l);
                    smap_set(m->pending, wk, smap_val_p(dst_l));
                }
                for (size_t j = 0; j < src_l->n; j++) strlist_push(dst_l, src_l->v[j]);
            }
            free(stem);
        }
        stub = routine_run_work_new(m->arena, name, NULL);
        VEC_PUSH(&m->spawned, stub);
        for (size_t i = 0; i < m->hooks->on_spawn.n; i++) {
            RrStatus st = m->hooks->on_spawn.v[i](m, name, args, n);
            if (st != RS_OK) return st;
        }
        *out = routine_run_val_work(m->spawned.v[m->spawned.n - 1]);
        return RS_OK;
    }
    return rr_unknown("a call the run does not model: %s", name);
}

static RrStatus rr_exec_node(RrMachine *m, const CtNode *n, CalcMap *vars, const CFunc *fn);

RrStatus routine_run_call(RrMachine *m, RrWork *work, CalcSym name, const CalcVal *args, size_t n, CalcVal *out)
{
    SmapVal fv;
    const CFunc *fn;
    StrList params;
    CalcMap *vars;
    const CtNode *tree = NULL;
    CtStatus ct_st;
    RrStatus st;
    CalcSym saved_func;
    int32_t saved_line;
    (void)work;
    if (!smap_get(m->funcs, name, &fv)) return rr_unknown("no routine %s", name);
    fn = fv.p;
    if (m->depth >= ROUTINE_RUN_MAX_DEPTH) return rr_unknown("calls nested too deep");
    params = code_timing_params(fn);
    vars = calc_map_new();
    for (size_t i = 0; i < params.n; i++) {
        calc_map_set(vars, calc_sym(params.v[i]), i < n ? args[i] : calc_none());
    }
    strlist_free(&params);
    ct_st = code_timing_tree(fn, &tree);
    if (ct_st == CT_UNSUPPORTED) {
        st = rr_unknown("the routine %s cannot be read: %s", name, code_timing_err.text ? code_timing_err.text : "");
        code_timing_err_clear();
        calc_map_free(vars);
        return st;
    }
    if (ct_st != CT_OK) {
        const char *cls = code_timing_err.cls ? code_timing_err.cls : "RuntimeError";
        st = rr_internal(cls, "%s", code_timing_err.repr ? code_timing_err.repr : cls);
        code_timing_err_clear();
        calc_map_free(vars);
        return st;
    }
    m->depth++;
    saved_func = m->cur_func;
    saved_line = m->cur_line;
    st = rr_exec_node(m, tree, vars, fn);
    m->depth--;
    m->cur_func = saved_func;
    m->cur_line = saved_line;
    calc_map_free(vars);
    if (st == RS_OK) {
        *out = calc_none();
        return RS_OK;
    }
    if (st == RS_RETURN) {
        *out = m->ret;
        m->ret = calc_none();
        return RS_OK;
    }
    return st;
}

/* ---- snapshots ---- */

void rr_snapshot(RrMachine *m, const CalcMap *vars, RrSnap *out)
{
    RrWork *f = m->fighter;
    out->fields = calc_map_copy(f->fields);
    out->local = calc_map_copy(f->local);
    out->cur = f->cur;
    out->n_states = m->states.n;
    out->n_spawns = m->spawns.n;
    out->n_trace = m->trace.n;
    out->vars = vars ? calc_map_copy(vars) : calc_map_new();
    out->statics = calc_map_copy(m->statics);
}

void rr_restore(RrMachine *m, const RrSnap *s, CalcMap *vars)
{
    RrWork *f = m->fighter;
    calc_map_assign(f->fields, s->fields);
    calc_map_assign(f->local, s->local);
    f->cur = s->cur;
    calc_map_free(m->statics);
    m->statics = calc_map_copy(s->statics);
    m->states.n = s->n_states;
    m->spawns.n = s->n_spawns;
    m->spawned.n = s->n_spawns;
    m->trace.n = s->n_trace;
    if (vars) calc_map_assign(vars, s->vars);
}

void rr_snap_free(RrSnap *s)
{
    calc_map_free(s->fields);
    calc_map_free(s->local);
    calc_map_free(s->vars);
    calc_map_free(s->statics);
    memset(s, 0, sizeof *s);
}

static void rr_full_snap(RrMachine *m, const CalcMap *vars, RrFullSnap *out)
{
    RrWork *f = m->fighter;
    memset(out, 0, sizeof *out);
    rr_snapshot(m, vars, &out->snap);
    out->had_floats = f->floats != NULL;
    out->floats = f->floats ? calc_map_copy(f->floats) : calc_map_new();
    for (size_t i = 0; i < m->uncounted.n; i++) VEC_PUSH(&out->uncounted, m->uncounted.v[i]);
    out->flash_tick = m->flash_tick;
    out->stop_lo = m->stop_lo;
    out->stop_hi = m->stop_hi;
    for (size_t i = 0; i < m->moved.n; i++) VEC_PUSH(&out->moved, m->moved.v[i]);
    if (m->fx && m->fx_ops) {
        out->has_fx = true;
        m->fx_ops->snap(m, &out->fx);
    }
}

static void rr_full_restore(RrMachine *m, const RrFullSnap *full, CalcMap *vars)
{
    RrWork *f = m->fighter;
    rr_restore(m, &full->snap, vars);
    calc_map_free(f->floats);
    f->floats = full->had_floats ? calc_map_copy(full->floats) : NULL;
    m->uncounted.n = 0;
    for (size_t i = 0; i < full->uncounted.n; i++) VEC_PUSH(&m->uncounted, full->uncounted.v[i]);
    m->flash_tick = full->flash_tick;
    m->stop_lo = full->stop_lo;
    m->stop_hi = full->stop_hi;
    m->moved.n = 0;
    for (size_t i = 0; i < full->moved.n; i++) VEC_PUSH(&m->moved, full->moved.v[i]);
    if (m->fx && m->fx_ops && full->has_fx) m->fx_ops->restore(m, &full->fx);
}

static void rr_full_snap_free(RrFullSnap *full)
{
    rr_snap_free(&full->snap);
    calc_map_free(full->floats);
    VEC_FREE(&full->uncounted);
    VEC_FREE(&full->moved);
    memset(full, 0, sizeof *full);
}

/* ---- statements ---- */

static RrStatus rr_declare(RrMachine *m, const char *text, const PyReMatch *dm_outer, CalcMap *vars, const CFunc *fn)
{
    PyReMatch *st_m = pyre_match(pyre_cached("^\\s*static\\b", 0), text, 0, PYRE_END);
    char *ty, *rest;
    StrList parts;
    bool is_float_ty;
    RrStatus st = RS_OK;
    if (st_m) {
        pyre_match_free(st_m);
        if (strchr(text, '{')) return RS_OK;
    }
    ty = pyre_m_named(dm_outer, "type");
    rest = pyre_m_named(dm_outer, "rest");
    is_float_ty = !strcmp(ty, "Float") || !strcmp(ty, "float") || !strcmp(ty, "double");
    parts = routine_run_split_commas(rest);
    for (size_t i = 0; i < parts.n; i++) {
        const char *part = parts.v[i];
        PyReMatch *dm = pyre_match(pyre_cached("^[\\s*]*([A-Za-z_]\\w*)\\s*(\\[[^\\]]*\\])?\\s*(?:=(.*))?$", PYRE_S), part, 0,
                                   PYRE_END);
        char *name, *init;
        bool has_star, has_init;
        CalcSym nsym;
        if (!dm) {
            st = rr_unknown("a declaration the run does not read: %.50s", text);
            break;
        }
        name = pyre_m_group(dm, 1);
        has_init = pyre_m_start(dm, 3) >= 0;
        init = has_init ? pyre_m_group(dm, 3) : NULL;
        pyre_match_free(dm);
        nsym = calc_sym(name);
        has_star = strchr(part, '*') != NULL;
        if (is_float_ty && !has_star) {
            CalcSym fkey = calc_sym("$float");
            CalcVal fv;
            CalcSet *fset;
            if (calc_map_get(vars, fkey, &fv) && fv.kind == CV_NAMES) {
                fset = fv.u.names;
            } else {
                fset = calc_set_new();
                calc_arena_on_free(m->arena, set_cleanup, fset);
                fv.kind = CV_NAMES;
                fv.u.names = fset;
                calc_map_set(vars, fkey, fv);
            }
            calc_set_add(fset, nsym);
        }
        if (!strcmp(ty, "VEC3") && !has_star) {
            calc_map_set(vars, nsym, routine_run_val_scratch(routine_run_scratch_new(m->arena)));
        } else if (has_init && !strchr(init, '{')) {
            CalcVal v;
            st = routine_run_ev_text(m, init, vars, fn, &v);
            if (st == RS_OK) {
                if (routine_run_is_float(v) && !is_float_ty && !has_star) {
                    double dv = v.kind == CV_F32 ? (double)v.u.f : v.u.d;
                    if (isnan(dv)) st = rr_internal("ValueError", "cannot convert float NaN to integer");
                    else if (isinf(dv)) st = rr_internal("OverflowError", "cannot convert float infinity to integer");
                    else if (dv >= 9223372036854775808.0 || dv < -9223372036854775808.0)
                        util_die("routine_run _declare: float out of int64 range");
                    else v = calc_int((int64_t)dv);
                }
                if (st == RS_OK) {
                    int bits;
                    bool is_signed;
                    if (v.kind == CV_INT && !has_star && type_width(ty, &bits, &is_signed)) {
                        v = calc_int(routine_run_wrap(v.u.i, bits, is_signed));
                    }
                    calc_map_set(vars, nsym, v);
                }
            }
        } else {
            calc_map_set(vars, nsym, calc_none());
        }
        free(name);
        free(init);
        if (st != RS_OK) break;
    }
    strlist_free(&parts);
    free(ty);
    free(rest);
    return st;
}

static RrStatus rr_expr_stmt(RrMachine *m, const char *raw, CalcMap *vars, const CFunc *fn)
{
    char *text = util_py_strip(raw);
    RrStatus st = RS_OK;
    if (!*text || (util_startswith(text, "static") && strchr(text, '{'))) {
        free(text);
        return RS_OK;
    }
    {
        PyReMatch *dm = pyre_match(rr_decl_re(), text, 0, PYRE_END);
        if (dm) {
            const char *eq = strchr(text, '=');
            const char *lp = strchr(text, '(');
            bool lp_before_eq = lp && (!eq || lp < eq);
            PyReMatch *call_m = lp_before_eq ? NULL : pyre_match(pyre_cached("^\\s*(?:static\\s+)?\\w+\\s*\\(", 0), text, 0, PYRE_END);
            bool is_decl = !lp_before_eq && !call_m;
            pyre_match_free(call_m);
            if (is_decl) {
                st = rr_declare(m, text, dm, vars, fn);
                pyre_match_free(dm);
                free(text);
                return st;
            }
            pyre_match_free(dm);
        }
    }
    {
        CalcVal dummy;
        st = routine_run_ev_text(m, text, vars, fn, &dummy);
    }
    free(text);
    return st;
}

static bool states_eq(const RrRunStateVec *a, const RrRunStateVec *b)
{
    if (a->n != b->n) return false;
    for (size_t i = 0; i < a->n; i++) {
        if (a->v[i].tick != b->v[i].tick || a->v[i].group != b->v[i].group || a->v[i].anim != b->v[i].anim ||
            a->v[i].first_row != b->v[i].first_row) {
            return false;
        }
    }
    return true;
}

static bool spawns_eq(const RrSpawnVec *a, const RrSpawnVec *b)
{
    if (a->n != b->n) return false;
    for (size_t i = 0; i < a->n; i++) {
        if (a->v[i].tick != b->v[i].tick || a->v[i].func != b->v[i].func) return false;
    }
    return true;
}

static bool trace_eq(const RrTraceVec *a, const RrTraceVec *b)
{
    if (a->n != b->n) return false;
    for (size_t i = 0; i < a->n; i++) {
        if (a->v[i].tick != b->v[i].tick || a->v[i].func != b->v[i].func || a->v[i].line != b->v[i].line ||
            a->v[i].field != b->v[i].field) {
            return false;
        }
    }
    return true;
}

static bool intvec_eq(const RrIntVec *a, const RrIntVec *b)
{
    if (a->n != b->n) return false;
    for (size_t i = 0; i < a->n; i++)
        if (a->v[i] != b->v[i]) return false;
    return true;
}

static void join_maps(CalcMap *dst, const CalcMap *a, const CalcMap *b, bool use_same, CalcSym skip_key)
{
    size_t it = 0;
    CalcSym k;
    CalcVal va, vb;
    while (calc_map_next(a, &it, &k, &va)) {
        if (skip_key && k == skip_key) continue;
        if (!calc_map_get(b, k, &vb)) vb = calc_none();
        calc_map_set(dst, k, (use_same ? routine_run_val_same(va, vb) : routine_run_val_eq(va, vb)) ? va : calc_none());
    }
    it = 0;
    while (calc_map_next(b, &it, &k, &vb)) {
        if (skip_key && k == skip_key) continue;
        if (calc_map_get(a, k, NULL)) continue;
        va = calc_none();
        calc_map_set(dst, k, (use_same ? routine_run_val_same(va, vb) : routine_run_val_eq(va, vb)) ? va : calc_none());
    }
}

static RrStatus rr_exec_unknown_if(RrMachine *m, const CtNode *n, CalcMap *vars, const CFunc *fn)
{
    RrFullSnap full0, out_snap[2];
    RrRunStateVec out_states[2] = {{0}, {0}};
    RrTraceVec out_trace[2] = {{0}, {0}};
    const CtNode *arms[2] = {n->a, n->b};
    RrStatus st = RS_OK;
    bool diverge;
    int taken = 0;

    rr_full_snap(m, vars, &full0);
    m->branch_depth++;
    for (int i = 0; i < 2; i++) {
        rr_full_restore(m, &full0, vars);
        if (arms[i]) {
            st = rr_exec_node(m, arms[i], vars, fn);
            if (st == RS_UNKNOWN || st == RS_MOVE_END || st == RS_BREAK || st == RS_CONTINUE || st == RS_RETURN) {
                char *clip = strip_clip(n->text, 60);
                bool dummy;
                rr_full_restore(m, &full0, vars);
                st = routine_run_truth(calc_none(), clip, &dummy);
                free(clip);
                break;
            }
            if (st != RS_OK) break;
        }
        rr_full_snap(m, vars, &out_snap[i]);
        for (size_t j = full0.snap.n_states; j < m->states.n; j++) VEC_PUSH(&out_states[i], m->states.v[j]);
        for (size_t j = full0.snap.n_trace; j < m->trace.n; j++) VEC_PUSH(&out_trace[i], m->trace.v[j]);
        taken = i + 1;
    }
    m->branch_depth--;
    if (st != RS_OK) {
        for (int i = 0; i < taken; i++) rr_full_snap_free(&out_snap[i]);
        VEC_FREE(&out_states[0]);
        VEC_FREE(&out_states[1]);
        VEC_FREE(&out_trace[0]);
        VEC_FREE(&out_trace[1]);
        rr_full_snap_free(&full0);
        return st;
    }

    {
        const RrFullSnap *a = &out_snap[0], *b = &out_snap[1];
        static const char *const rnames[4] = {"routine_0", "routine_1", "routine_2", "routine_3"};
        bool fx_diff = a->has_fx != b->has_fx ||
                       (a->has_fx && (a->fx.n_resets != b->fx.n_resets || a->fx.n_reset_attrs != b->fx.n_reset_attrs ||
                                      a->fx.n_hits != b->fx.n_hits || a->fx.contact != b->fx.contact));
        diverge = a->snap.cur != b->snap.cur || !states_eq(&out_states[0], &out_states[1]) ||
                  a->snap.n_spawns != full0.snap.n_spawns || b->snap.n_spawns != full0.snap.n_spawns ||
                  !trace_eq(&out_trace[0], &out_trace[1]) || !intvec_eq(&a->uncounted, &b->uncounted) ||
                  !routine_run_val_eq(a->flash_tick, b->flash_tick) || a->stop_lo != b->stop_lo ||
                  a->stop_hi != b->stop_hi || fx_diff;
        for (int r = 0; r < 4 && !diverge; r++) {
            CalcSym rk = calc_sym(rnames[r]);
            CalcVal ra = calc_none(), rb = calc_none();
            calc_map_get(a->snap.fields, rk, &ra);
            calc_map_get(b->snap.fields, rk, &rb);
            if (!routine_run_val_eq(ra, rb)) diverge = true;
        }
        if (diverge) {
            char *clip = strip_clip(n->text, 60);
            bool dummy;
            rr_full_restore(m, &full0, vars);
            st = routine_run_truth(calc_none(), clip, &dummy);
            free(clip);
        } else {
            RrWork *f = m->fighter;
            rr_full_restore(m, a, vars);
            join_maps(f->fields, a->snap.fields, b->snap.fields, true, NULL);
            join_maps(f->local, a->snap.local, b->snap.local, false, NULL);
            join_maps(m->statics, a->snap.statics, b->snap.statics, true, NULL);
            join_maps(vars, a->snap.vars, b->snap.vars, true, calc_sym("$float"));
            if (a->had_floats || b->had_floats) {
                CalcMap *flts = calc_map_new();
                join_maps(flts, a->floats, b->floats, false, NULL);
                calc_map_free(f->floats);
                f->floats = flts;
            }
        }
    }

    rr_full_snap_free(&out_snap[0]);
    rr_full_snap_free(&out_snap[1]);
    VEC_FREE(&out_states[0]);
    VEC_FREE(&out_states[1]);
    VEC_FREE(&out_trace[0]);
    VEC_FREE(&out_trace[1]);
    rr_full_snap_free(&full0);
    return st;
}

typedef struct {
    RrSnap snap;
    RrRunStateVec states;
    RrSpawnVec spawns;
    RrTraceVec trace;
} MainOut;
typedef VEC(MainOut) MainOutVec;
typedef VEC(bool) BoolVec;
typedef VEC(BoolVec) BoolVecStack;

static void main_outs_free(MainOutVec *outs)
{
    for (size_t i = 0; i < outs->n; i++) {
        rr_snap_free(&outs->v[i].snap);
        VEC_FREE(&outs->v[i].states);
        VEC_FREE(&outs->v[i].spawns);
        VEC_FREE(&outs->v[i].trace);
    }
    VEC_FREE(outs);
}

static void todo_free(BoolVecStack *todo)
{
    for (size_t i = 0; i < todo->n; i++) VEC_FREE(&todo->v[i]);
    VEC_FREE(todo);
}

static RrStatus rr_main_paths(RrMachine *m, MainOutVec *outs)
{
    RrWork *f = m->fighter;
    RrSnap snap;
    BoolVecStack todo = {0};
    BoolVec init_dec = {0};
    RrStatus st = RS_OK;

    rr_snapshot(m, NULL, &snap);
    VEC_PUSH(&todo, init_dec);
    while (todo.n) {
        BoolVec dec = todo.v[--todo.n];
        CalcVal arg = routine_run_val_work(f);
        CalcVal dummy;
        rr_restore(m, &snap, NULL);
        m->decisions.n = 0;
        for (size_t i = 0; i < dec.n; i++) VEC_PUSH(&m->decisions, dec.v[i]);
        m->dpos = 0;
        st = routine_run_call(m, f, m->main, &arg, 1, &dummy);
        if (st == RS_FORK) {
            BoolVec d_false = {0}, d_true = {0};
            for (size_t i = 0; i < dec.n; i++) {
                VEC_PUSH(&d_false, dec.v[i]);
                VEC_PUSH(&d_true, dec.v[i]);
            }
            VEC_PUSH(&d_false, false);
            VEC_PUSH(&d_true, true);
            VEC_FREE(&dec);
            VEC_PUSH(&todo, d_false);
            VEC_PUSH(&todo, d_true);
            if (outs->n + todo.n > ROUTINE_RUN_MAX_MAIN_PATHS) {
                rr_restore(m, &snap, NULL);
                st = rr_unknown("the main routine has more than %d paths through values the run does not hold",
                                ROUTINE_RUN_MAX_MAIN_PATHS);
                break;
            }
            st = RS_OK;
            continue;
        }
        VEC_FREE(&dec);
        if (st == RS_UNKNOWN) {
            rr_restore(m, &snap, NULL);
            break;
        }
        if (st == RS_MOVE_END) {
            size_t taken = m->dpos;
            rr_restore(m, &snap, NULL);
            if (taken) {
                st = rr_unknown("a branch of the main routine on a value the run does not hold ends the move");
            }
            break;
        }
        if (st != RS_OK) {
            rr_restore(m, &snap, NULL);
            break;
        }
        {
            MainOut mo;
            memset(&mo, 0, sizeof mo);
            rr_snapshot(m, NULL, &mo.snap);
            for (size_t i = snap.n_states; i < m->states.n; i++) VEC_PUSH(&mo.states, m->states.v[i]);
            for (size_t i = snap.n_spawns; i < m->spawns.n; i++) VEC_PUSH(&mo.spawns, m->spawns.v[i]);
            for (size_t i = snap.n_trace; i < m->trace.n; i++) VEC_PUSH(&mo.trace, m->trace.v[i]);
            VEC_PUSH(outs, mo);
        }
    }
    if (st == RS_OK) rr_restore(m, &snap, NULL);
    todo_free(&todo);
    rr_snap_free(&snap);
    return st;
}

static CalcMap *merge_main_maps(const MainOutVec *outs, int which, bool use_same)
{
    CalcMap *res = calc_map_new();
    for (size_t i = 0; i < outs->n; i++) {
        const CalcMap *src = which == 0 ? outs->v[i].snap.fields : which == 1 ? outs->v[i].snap.local : outs->v[i].snap.statics;
        size_t it = 0;
        CalcSym k;
        while (calc_map_next(src, &it, &k, NULL)) {
            CalcVal v0 = calc_none();
            bool agree = true;
            const CalcMap *m0 = which == 0 ? outs->v[0].snap.fields : which == 1 ? outs->v[0].snap.local : outs->v[0].snap.statics;
            if (calc_map_get(res, k, NULL)) continue;
            calc_map_get(m0, k, &v0);
            for (size_t j = 1; j < outs->n; j++) {
                const CalcMap *mj =
                    which == 0 ? outs->v[j].snap.fields : which == 1 ? outs->v[j].snap.local : outs->v[j].snap.statics;
                CalcVal vj = calc_none();
                calc_map_get(mj, k, &vj);
                if (!(use_same ? routine_run_val_same(vj, v0) : routine_run_val_eq(vj, v0))) {
                    agree = false;
                    break;
                }
            }
            calc_map_set(res, k, agree ? v0 : calc_none());
        }
    }
    return res;
}

static bool trace_has(const RrTraceVec *v, RrTraceRec r)
{
    for (size_t i = 0; i < v->n; i++) {
        if (v->v[i].tick == r.tick && v->v[i].func == r.func && v->v[i].line == r.line && v->v[i].field == r.field) return true;
    }
    return false;
}

RrStatus rr_run_main(RrMachine *m)
{
    RrWork *f = m->fighter;
    MainOutVec outs = {0};
    RrStatus st;
    if (!m->main || m->main_failed) return RS_OK;
    m->join_unknown = true;
    calc_set_free(m->main_float_writes);
    m->main_float_writes = calc_set_new();

    st = rr_main_paths(m, &outs);
    if (st == RS_OK) {
        const MainOut *first = &outs.v[0];
        if (first->spawns.n) {
            st = rr_unknown("the main routine makes a shot");
        } else {
            for (size_t i = 1; i < outs.n; i++) {
                const MainOut *o = &outs.v[i];
                if (o->snap.cur != first->snap.cur || !states_eq(&o->states, &first->states) ||
                    !spawns_eq(&o->spawns, &first->spawns)) {
                    st = rr_unknown("a branch of the main routine on a value the run does not hold steps the animation");
                    break;
                }
            }
        }
        if (st == RS_OK) {
            CalcMap *fields = merge_main_maps(&outs, 0, true);
            CalcMap *local = merge_main_maps(&outs, 1, false);
            CalcMap *statics = merge_main_maps(&outs, 2, true);
            calc_map_free(f->fields);
            calc_map_free(f->local);
            calc_map_free(m->statics);
            f->fields = fields;
            f->local = local;
            f->cur = first->snap.cur;
            calc_set_update(f->poisoned, m->main_float_writes);
            m->statics = statics;
            for (size_t i = 0; i < first->states.n; i++) VEC_PUSH(&m->states, first->states.v[i]);
            for (size_t i = 0; i < outs.n; i++) {
                for (size_t j = 0; j < outs.v[i].trace.n; j++) {
                    RrTraceRec tr = outs.v[i].trace.v[j];
                    if (!trace_has(&m->trace, tr)) VEC_PUSH(&m->trace, tr);
                }
            }
        }
    }
    main_outs_free(&outs);

    if (st == RS_UNKNOWN) {
        m->main_failed = util_xstrdup(routine_run_err.why ? routine_run_err.why : "");
        routine_run_err_clear();
        calc_set_update(f->poisoned, m->main_writes);
        st = RS_OK;
    } else if (st == RS_MOVE_END) {
        st = rr_unknown("the main routine %s ends the move", m->main);
    }
    m->join_unknown = false;
    m->decisions.n = 0;
    m->dpos = 0;
    return st;
}

static RrStatus rr_loop(RrMachine *m, const CtNode *n, CalcMap *vars, const CFunc *fn)
{
    StrList parts = {0};
    const char *init = NULL, *cond = n->text, *step = NULL;
    char *cond_s = NULL, *step_s = NULL;
    int count = 0;
    bool first = n->kind == CTK_DO;
    RrStatus st = RS_OK;

    if (n->kind == CTK_FOR) {
        char *init_s;
        parts = rr_split_semicolons(n->text);
        if (parts.n != 3) {
            strlist_free(&parts);
            return rr_unknown("a for statement the run does not read");
        }
        init = parts.v[0];
        cond = parts.v[1];
        step = parts.v[2];
        init_s = util_py_strip(init);
        if (*init_s) st = rr_expr_stmt(m, init, vars, fn);
        free(init_s);
        if (st != RS_OK) {
            strlist_free(&parts);
            return st;
        }
    }
    cond_s = util_py_strip(cond);
    step_s = step ? util_py_strip(step) : NULL;

    for (;;) {
        if (!first && *cond_s) {
            CalcVal cv;
            bool ok;
            char *clip;
            if ((st = routine_run_ev_text(m, cond, vars, fn, &cv)) != RS_OK) break;
            clip = strip_clip(cond, 60);
            st = rr_test(m, cv, clip, &ok);
            free(clip);
            if (st != RS_OK) break;
            if (!ok) break;
        }
        first = false;
        count++;
        if (count > 100000) {
            st = rr_unknown("a loop that does not end");
            break;
        }
        st = rr_exec_node(m, n->a, vars, fn);
        if (st == RS_BREAK) {
            st = RS_OK;
            break;
        }
        if (st == RS_CONTINUE) st = RS_OK;
        else if (st != RS_OK) break;

        if (n->kind == CTK_DO) {
            CalcVal cv;
            bool ok;
            char *clip;
            if ((st = routine_run_ev_text(m, cond, vars, fn, &cv)) != RS_OK) break;
            clip = strip_clip(cond, 60);
            st = rr_test(m, cv, clip, &ok);
            free(clip);
            if (st != RS_OK) break;
            if (!ok) break;
        }
        if (step && step_s && *step_s) {
            CalcVal dummy;
            if ((st = routine_run_ev_text(m, step, vars, fn, &dummy)) != RS_OK) break;
        }
    }

    free(cond_s);
    free(step_s);
    strlist_free(&parts);
    return st;
}

static RrStatus rr_switch(RrMachine *m, const CtNode *n, CalcMap *vars, const CFunc *fn)
{
    CalcVal v;
    RrStatus st = routine_run_ev_text(m, n->text, vars, fn, &v);
    const CtNode *body;
    bool has_start = false;
    size_t start = 0;
    if (st != RS_OK) return st;
    if (v.kind != CV_INT) {
        char *clip = strip_clip(n->text, 50);
        st = rr_unknown("a switch on a value the run does not hold: %s", clip);
        free(clip);
        return st;
    }
    body = n->a;
    if (!body || body->kind != CTK_BLOCK) return rr_unknown("a switch without a block");
    for (size_t i = 0; i < body->items.n; i++) {
        const CtNode *it = body->items.v[i];
        if (it->kind == CTK_CASE) {
            int64_t cv;
            if ((st = rr_ev_int(m, it->text, vars, fn, &cv)) != RS_OK) return st;
            if (cv == v.u.i) {
                has_start = true;
                start = i;
                break;
            }
        }
    }
    if (!has_start) {
        for (size_t i = 0; i < body->items.n; i++) {
            if (body->items.v[i]->kind == CTK_DEFAULT) {
                has_start = true;
                start = i;
                break;
            }
        }
    }
    if (!has_start) return RS_OK;
    for (size_t i = start; i < body->items.n; i++) {
        st = rr_exec_node(m, body->items.v[i], vars, fn);
        if (st == RS_BREAK) return RS_OK;
        if (st != RS_OK) return st;
    }
    return RS_OK;
}

static RrStatus rr_exec(RrMachine *m, const CtNode *n, CalcMap *vars, const CFunc *fn)
{
    RrStatus st;
    switch (n->kind) {
    case CTK_BLOCK:
        for (size_t i = 0; i < n->items.n; i++) {
            if ((st = rr_exec_node(m, n->items.v[i], vars, fn)) != RS_OK) return st;
        }
        return RS_OK;
    case CTK_EXPR: return rr_expr_stmt(m, n->text, vars, fn);
    case CTK_IF: {
        CalcVal v;
        bool in_effect, cond;
        char *clip;
        if ((st = routine_run_ev_text(m, n->text, vars, fn, &v)) != RS_OK) return st;
        in_effect = m->fx && m->fx_ops && m->fx_ops->in_effect(m);
        if (v.kind == CV_NONE && !m->join_unknown && !in_effect && m->branch_depth < 2) {
            return rr_exec_unknown_if(m, n, vars, fn);
        }
        clip = strip_clip(n->text, 60);
        st = rr_test(m, v, clip, &cond);
        free(clip);
        if (st != RS_OK) return st;
        if (cond) return rr_exec_node(m, n->a, vars, fn);
        if (n->b) return rr_exec_node(m, n->b, vars, fn);
        return RS_OK;
    }
    case CTK_WHILE:
    case CTK_DO:
    case CTK_FOR: return rr_loop(m, n, vars, fn);
    case CTK_SWITCH: return rr_switch(m, n, vars, fn);
    case CTK_BREAK: return RS_BREAK;
    case CTK_CONTINUE: return RS_CONTINUE;
    case CTK_RETURN: {
        char *s = util_py_strip(n->text);
        if (*s) {
            free(s);
            if ((st = routine_run_ev_text(m, n->text, vars, fn, &m->ret)) != RS_OK) return st;
        } else {
            free(s);
            m->ret = calc_none();
        }
        return RS_RETURN;
    }
    case CTK_CASE:
    case CTK_DEFAULT:
    case CTK_EMPTY:
    case CTK_LABEL: return RS_OK;
    default: return rr_unknown("a %s statement", code_timing_kind_name(n->kind));
    }
}

static RrStatus rr_exec_node(RrMachine *m, const CtNode *n, CalcMap *vars, const CFunc *fn)
{
    RrStatus st;
    m->steps++;
    if (m->steps > ROUTINE_RUN_MAX_STEPS) return rr_unknown("too many statements");
    m->cur_func = calc_sym(fn->name);
    m->cur_line = (int32_t)n->line;
    st = rr_exec(m, n, vars, fn);
    if (st == RS_UNKNOWN && !routine_run_err.has_where) {
        routine_run_err.has_where = true;
        routine_run_err.where_func = calc_sym(fn->name);
        routine_run_err.where_line = (int)n->line;
    }
    return st;
}
