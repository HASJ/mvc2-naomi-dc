/* routine_run_run: routine_run, _run_ticks, _guard_hit, _ASSIGN_RE, _STEP_RE, _KEYWORDS, entry_covering, entry_for,
 * timing_from_run and busy_from_run of routine_run.py. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "code_timing.h"
#include "routine_run.h"
#include "routine_run_priv.h"

PyRe *rr_assign_re(void) { return pyre_cached("(?<![=!<>])=(?!=)", 0); }
PyRe *rr_step_re(void) { return pyre_cached("\\+\\+|--", 0); }

bool rr_is_keyword(const char *name)
{
    static const char *const kws[] = {"if", "else", "while", "for", "switch", "sizeof", "do"};
    for (size_t i = 0; i < sizeof kws / sizeof kws[0]; i++)
        if (!strcmp(kws[i], name)) return true;
    return false;
}

RrRunOpts routine_run_opts_default(void)
{
    RrRunOpts o;
    memset(&o, 0, sizeof o);
    o.limit = 600;
    o.airborne = -1;
    return o;
}

static RrStatus rr_guard_hit(RrMachine *m)
{
    RrWork *f = m->fighter;
    CalcSym hf = calc_sym("hit_flag");
    CalcSym hs = calc_sym("hit_stop");
    calc_map_set(f->fields, hf, calc_int(ROUTINE_RUN_HIT_GUARDED));
    calc_set_discard(f->poisoned, hf);
    for (int32_t left = m->guard_stop; left > 0; left--) {
        RrStatus st;
        calc_map_set(f->fields, hs, calc_int(left));
        if ((st = rr_run_main(m)) != RS_OK) return st;
    }
    calc_map_set(f->fields, hs, calc_int(0));
    return RS_OK;
}

static RrStatus rr_run_ticks(RrMachine *m, CalcSym entry, int32_t limit, int32_t *total_out)
{
    RrWork *fighter = m->fighter;
    SmapVal fv;
    StrList params;
    size_t nparams;
    CalcSym s_hs = calc_sym("hit_stop");
    CalcSym s_grp = calc_sym("char_no.b.grp");
    CalcSym s_no = calc_sym("char_no.b.no");
    CalcSym s_hf = calc_sym("hit_flag");
    CalcSym s_prm = calc_sym("cg_prm");

    if (!smap_get(m->funcs, entry, &fv)) return rr_unknown("no routine %s", entry);
    params = code_timing_params(fv.p);
    nparams = params.n;
    strlist_free(&params);

    for (int32_t t = 1; t <= limit; t++) {
        CalcVal args[2];
        size_t nargs = 1;
        RrStatus st;
        m->tick = t;
        if (m->flash_tick.kind != CV_NONE && m->stop_lo <= t && t <= m->stop_hi) {
            VEC_PUSH(&m->uncounted, t);
        }
        {
            size_t it = 0;
            const char *pk;
            SmapVal pv;
            while (smap_next(m->pending, &it, &pk, &pv)) calc_set_add(fighter->poisoned, calc_sym(pk));
        }
        args[0] = routine_run_val_work(fighter);
        if (nparams > 1) {
            args[1] = routine_run_val_local(routine_run_local_new(m->arena, fighter));
            nargs = 2;
        }
        st = rr_run_main(m);
        if (st == RS_OK) {
            CalcVal hs = routine_run_work_get(fighter, s_hs);
            if (calc_set_has(fighter->poisoned, s_hs) || !routine_run_val_eq(hs, calc_int(0))) {
                st = rr_unknown("a hit stop the run does not hold at 0");
            }
        }
        if (st == RS_OK) {
            CalcVal dummy;
            st = routine_run_call(m, fighter, entry, args, nargs, &dummy);
        }
        if (st == RS_MOVE_END) {
            if (m->flash_tick.kind != CV_NONE && m->stop_hi >= t) {
                return rr_unknown("the move ends inside the freeze");
            }
            *total_out = t - 1;
            return RS_OK;
        }
        if (st != RS_OK) return st;
        if (fighter->cur < 0) return rr_unknown("the move sets no animation");
        {
            const CGFrame *row = &m->data->rows.v[fighter->cur];
            CalcVal gv = routine_run_work_get(fighter, s_grp);
            CalcVal nv = routine_run_work_get(fighter, s_no);
            int32_t grp = (gv.kind == CV_INT && gv.u.i) ? (int32_t)gv.u.i : 0;
            int32_t no = (nv.kind == CV_INT && nv.u.i) ? (int32_t)nv.u.i : 0;
            RrRunTick rt = {t, grp, no, fighter->cur, (int32_t)row->box};
            VEC_PUSH(&m->ticks, rt);
        }
        for (size_t i = 0; i < m->hooks->after_fighter.n; i++) {
            if ((st = m->hooks->after_fighter.v[i](m, t)) != RS_OK) return st;
        }
        if (m->has_guard) {
            if (t == m->guard_tick) {
                if ((st = rr_guard_hit(m)) != RS_OK) return st;
            } else if (t > m->guard_tick && !routine_run_val_eq(routine_run_work_get(fighter, s_hf), calc_int(ROUTINE_RUN_HIT_GUARDED))) {
                calc_set_add(fighter->poisoned, s_hf);
            }
        }
        if (m->flash_tick.kind == CV_INT && m->flash_tick.u.i == t && m->stop_hi < t && !m->freeze_stepped) {
            CalcVal prm;
            if (!calc_map_get(fighter->fields, s_prm, &prm)) prm = calc_int(0);
            if (prm.kind != CV_INT) {
                return rr_internal("TypeError", "'<' not supported between instances of 'NoneType' and 'int'");
            }
            if (prm.u.i < 0) {
                if (m->freeze.kind == CV_NONE) return rr_unknown("a flash on a row with cg_prm < 0 and no freeze length");
                for (int64_t k = 0; k < m->freeze.u.i; k++) {
                    if ((st = routine_run_frame_jump(m, fighter)) != RS_OK) return st;
                }
            }
        }
    }
    return rr_unknown("the move does not end in %d ticks", limit);
}

RrStatus routine_run_run(const StrMap *funcs, const StrMap *tables, const StrMap *consts, const FdPlDatCharData *data,
                         const char *entry, const RrRunOpts *opts_in, bool *ok, RrRoutineRun *out)
{
    RrRunOpts opts = opts_in ? *opts_in : routine_run_opts_default();
    RrHooks *hooks = routine_run_hooks();
    RrMachine *m;
    RrStatus st = RS_OK;
    int32_t total = 0;

    *ok = false;
    memset(out, 0, sizeof *out);
    if (!smap_get(funcs, entry, NULL)) {
        code_timing_log(entry, "run: the entry is not a routine of the file");
        return RS_OK;
    }
    m = rr_machine_new(funcs, tables, consts, data, &opts, hooks);
    m->entry = calc_sym(entry);
    if (opts.has_guard) {
        m->has_guard = true;
        m->guard_tick = opts.guard_tick;
        m->guard_stop = opts.guard_stop;
    }
    for (size_t i = 0; i < hooks->on_start.n && st == RS_OK; i++) st = hooks->on_start.v[i](m);
    if (st == RS_OK) st = rr_run_ticks(m, m->entry, opts.limit, &total);

    if (st == RS_UNKNOWN) {
        StrBuf sb;
        sb_init(&sb);
        if (routine_run_err.has_where) {
            sb_printf(&sb, "run: %s:%d: %s", routine_run_err.where_func, routine_run_err.where_line,
                      routine_run_err.why ? routine_run_err.why : "");
        } else {
            sb_printf(&sb, "run: %s: %s", entry, routine_run_err.why ? routine_run_err.why : "");
        }
        code_timing_log(entry, sb.s);
        sb_free(&sb);
        routine_run_err_clear();
        rr_machine_free(m);
        return RS_OK;
    }
    if (st != RS_OK) {
        rr_machine_free(m);
        return st;
    }

    out->total = total;
    for (size_t i = 0; i < m->states.n; i++) VEC_PUSH(&out->states, m->states.v[i]);
    for (size_t i = 0; i < m->ticks.n && (int32_t)i < total; i++) {
        RrRunTick rt = m->ticks.v[i];
        RrBoxTick bt = {rt.tick, rt.box_no};
        VEC_PUSH(&out->ticks, rt);
        VEC_PUSH(&out->box_ticks, bt);
    }
    for (size_t i = 0; i < m->uncounted.n; i++) VEC_PUSH(&out->uncounted, m->uncounted.v[i]);
    for (size_t i = 0; i < m->spawns.n; i++) VEC_PUSH(&out->spawns, m->spawns.v[i]);
    for (size_t i = 0; i < m->trace.n; i++) VEC_PUSH(&out->trace, m->trace.v[i]);
    for (size_t i = 0; i < m->steppers.n; i++) VEC_PUSH(&out->steppers, m->steppers.v[i]);
    for (size_t i = 0; i < m->hit_reads.n; i++) VEC_PUSH(&out->hit_reads, m->hit_reads.v[i]);
    for (size_t i = 0; i < hooks->result.n; i++) hooks->result.v[i](m, out);

    rr_machine_free(m);
    *ok = true;
    return RS_OK;
}

typedef struct {
    size_t len;
    CalcSym name;
} Cand;

static int cmp_cand(const void *a, const void *b)
{
    const Cand *x = a, *y = b;
    if (x->len != y->len) return x->len < y->len ? -1 : 1;
    return strcmp(x->name, y->name);
}

CalcSym routine_run_entry_covering(const StrMap *funcs, const StrList *groups, size_t ngroups)
{
    VEC(Cand) best = {0};
    size_t it = 0;
    const char *name;
    SmapVal fv;
    CalcSym res = NULL;
    while (smap_next(funcs, &it, &name, &fv)) {
        const StrMap *tabs;
        CalcSet *reach;
        bool all = true;
        if (code_timing_local_tables(fv.p, &tabs) != CT_OK) {
            code_timing_err_clear();
            continue;
        }
        if (!smap_len(tabs)) continue;
        reach = routine_run_reach_of(funcs, name);
        for (size_t g = 0; g < ngroups && all; g++) {
            bool any = false;
            for (size_t j = 0; j < groups[g].n; j++) {
                if (calc_set_has(reach, calc_sym(groups[g].v[j]))) {
                    any = true;
                    break;
                }
            }
            all = any;
        }
        if (all) {
            Cand c = {calc_set_len(reach), calc_sym(name)};
            VEC_PUSH(&best, c);
        }
        calc_set_free(reach);
    }
    if (best.n) {
        qsort(best.v, best.n, sizeof best.v[0], cmp_cand);
        if (best.n == 1 || best.v[0].len != best.v[1].len) res = best.v[0].name;
    }
    VEC_FREE(&best);
    return res;
}

CalcSym routine_run_entry_for(const StrMap *funcs, const char *const *setters, size_t nsetters)
{
    StrMap memo;
    VEC(Cand) best = {0};
    size_t it = 0;
    const char *name;
    SmapVal fv;
    CalcSym res = NULL;
    smap_init(&memo);
    while (smap_next(funcs, &it, &name, &fv)) {
        const StrMap *tabs;
        const CalcSet *reach;
        bool any = false;
        if (code_timing_local_tables(fv.p, &tabs) != CT_OK) {
            code_timing_err_clear();
            continue;
        }
        if (!smap_len(tabs)) continue;
        reach = rr_reach(funcs, name, &memo);
        for (size_t i = 0; i < nsetters; i++) {
            if (calc_set_has(reach, calc_sym(setters[i]))) {
                any = true;
                break;
            }
        }
        if (any) {
            Cand c = {calc_set_len(reach), calc_sym(name)};
            VEC_PUSH(&best, c);
        }
    }
    if (best.n) {
        qsort(best.v, best.n, sizeof best.v[0], cmp_cand);
        if (best.n == 1 || best.v[0].len != best.v[1].len) res = best.v[0].name;
    } else if (nsetters == 1 && smap_get(funcs, setters[0], NULL)) {
        res = calc_sym(setters[0]);
    }
    VEC_FREE(&best);
    rr_reach_memo_free(&memo);
    return res;
}

static int cmp_i32(const void *a, const void *b)
{
    int32_t x = *(const int32_t *)a, y = *(const int32_t *)b;
    return x < y ? -1 : x > y;
}

static bool i32_in(const int32_t *v, size_t n, int32_t x)
{
    for (size_t i = 0; i < n; i++)
        if (v[i] == x) return true;
    return false;
}

static int64_t rr_timing_from_run_counted(const int32_t *unc, size_t nunc, int64_t t)
{
    int64_t before = 0;
    for (size_t i = 0; i < nunc; i++)
        if ((int64_t)unc[i] < t) before++;
    return t - before;
}

bool routine_run_timing_from_run(const RrRoutineRun *run, const FdPlDatCharData *data, bool is_attack, bool projectile,
                                 int64_t eff_start, RrTimingPatch *out)
{
    int32_t *unc = NULL;
    size_t nunc = run->uncounted.n;
    int64_t total;
    VEC(int64_t) act = {0};

    memset(out, 0, sizeof *out);
    if (!is_attack) return false;
    if (nunc) {
        unc = util_xmalloc(nunc * sizeof *unc);
        memcpy(unc, run->uncounted.v, nunc * sizeof *unc);
        qsort(unc, nunc, sizeof *unc, cmp_i32);
    }
    total = (int64_t)run->total - (int64_t)nunc;
    for (size_t i = 0; i < run->ticks.n; i++) {
        const RrRunTick *rt = &run->ticks.v[i];
        if (!i32_in(unc, nunc, rt->tick) &&
            frame_data_frame_is_active(&data->rows.v[rt->row], data->frame_boxes.v, data->frame_boxes.n, false)) {
            VEC_PUSH(&act, rt->tick);
        }
    }
    if (act.n) {
        int64_t *cn = util_xmalloc(act.n * sizeof *cn);
        int64_t runs = 1, run_start, start, last;
        for (size_t i = 0; i < act.n; i++) cn[i] = rr_timing_from_run_counted(unc, nunc, act.v[i]);
        run_start = cn[0];
        for (size_t i = 0; i + 1 < act.n; i++) {
            if (cn[i + 1] != cn[i] + 1) {
                runs++;
                run_start = cn[i + 1];
            }
        }
        start = cn[0];
        last = cn[act.n - 1];
        out->shot = false;
        out->startup = start;
        out->active = last - start + 1;
        out->active_hits = (int64_t)act.n;
        out->active_gaps = last - start + 1 - (int64_t)act.n;
        out->recovery = total - last;
        out->total = total;
        out->last_active_end = last;
        out->hit_tick = run_start;
        out->run_count = runs;
        free(cn);
        VEC_FREE(&act);
        free(unc);
        return true;
    }
    VEC_FREE(&act);
    if (!projectile) {
        free(unc);
        return false;
    }
    {
        int64_t st;
        if (run->shot_box_tick.known) {
            st = rr_timing_from_run_counted(unc, nunc, run->shot_box_tick.v);
        } else if (run->shot_box_pending) {
            free(unc);
            return false;
        } else {
            bool found = false;
            int32_t first_tick = 0;
            for (size_t i = 0; i < run->spawns.n; i++) {
                if (util_startswith(run->spawns.v[i].func, "shl")) {
                    first_tick = run->spawns.v[i].tick;
                    found = true;
                    break;
                }
            }
            if (!found || eff_start < 1) {
                free(unc);
                return false;
            }
            st = rr_timing_from_run_counted(unc, nunc, first_tick) + eff_start - 1;
        }
        out->shot = true;
        out->startup = st;
        out->active = 0;
        out->active_hits = 0;
        out->active_gaps = 0;
        out->recovery = total - st > 0 ? total - st : 0;
        out->total = total > st ? total : st;
        out->last_active_end = st;
        out->hit_tick = st;
        out->run_count = 1;
    }
    free(unc);
    return true;
}

int64_t routine_run_busy_from_run(const RrRoutineRun *run, int64_t freeze)
{
    return (int64_t)run->total + (run->uncounted.n == 1 ? freeze : 0);
}
