/* routine_run_effects_walk: engine calls of the effects (`work_get`, `work_free`, `EF_WK`, `CHAR_PART_COPY`,
 * `hit_work_set`, `HIT_RESET`, `scr_in_x_ck`, `_wrap_set`) and the hooks (`_on_start`, `_on_spawn`, `_walk`,
 * `_frame`, `_after_fighter`, `_result`). */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "code_timing.h"
#include "pyre.h"
#include "routine_run.h"
#include "routine_run_effects.h"
#include "routine_run_float.h"
#include "routine_run_grav.h"
#include "routine_run_maximum.h"
#include "routine_run_priv.h"
#include "routine_run_coil.h"
#include <math.h>

/* all_move.c: W_DM runs after the ordinary shot lists, not in freeze. */
static const int WALK_FREE[] = {RRX_W_PLS, RRX_W_PLS_ST, RRX_W_SHL, RRX_W_SHL_ST, RRX_W_DM};
static const int WALK_STOP[2] = {RRX_W_PLS_ST, RRX_W_SHL_ST};

static PyRe *re_stem(void)
{
    return pyre_cached("^((?:shl|pls|dm)[0-9a-f]{2}_[0-9a-f]{2})", PYRE_I);
}

static bool is_effect_work(CalcVal v)
{
    return v.kind == CV_WORK && v.u.work->fx != NULL;
}

static RrStatus rrx_int(CalcVal v, const char *what, int64_t *out)
{
    if (v.kind != CV_INT) return rr_unknown("an argument the run does not hold: %s", what);
    *out = v.u.i;
    return RS_OK;
}

/* ---- engine calls ---- */

RrStatus rrx_c_work_get(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out)
{
    RrxFx *fx = rrx_fx(m);
    const RrxFile *f = fx->cur_file;
    int64_t kind = 0, mode = 0;
    RrWork *ew, *base;
    StrBuf wname;
    RrStatus st;
    (void)self;
    (void)w;
    if (!f) return rr_unknown("work_get outside an effect's file");
    if (n < 3) return rr_internal("IndexError", "list index out of range");
    if ((st = rrx_int(args[1], "list", &kind)) != RS_OK) return st;
    bool damage = m->preview && kind == RRX_W_DM &&
        (!strcmp(f->stem,"dm00_01") || !strcmp(f->stem,"dm00_09") ||
         (m->preview_corner_whiff && m->data->char_id == 0x0c && m->entry &&
          !strcmp(m->entry,"sp_maximum") && !strcmp(f->stem,"dm00_05")) ||
         (m->preview_coil && !strcmp(f->stem,"dm00_06")));   /* the coil drain's shake, routine_run_coil.c */
    if (kind != RRX_W_SHL && kind != RRX_W_SHL_ST && kind != RRX_W_PLS && kind != RRX_W_PLS_ST && !damage) {
        return rr_unknown("work_get into list %lld, which the run does not walk", (long long)kind);
    }
    if ((st = rrx_int(args[2], "mode", &mode)) != RS_OK) return st;
    sb_init(&wname);
    sb_printf(&wname, "%s@%ld", f->stem, (long)m->tick);
    ew = rrx_work_new(m, calc_sym(wname.s), f, (int)kind);
    sb_free(&wname);
    base = is_effect_work(args[0]) ? args[0].u.work : NULL;
    if ((st = rrx_link(fx, ew, base, mode)) != RS_OK) return st;
    if (m->preview_lunch_rival_data && !strcmp(f->stem,"shl3a_01")) {
        if(m->preview_lunch_count>=41) return rr_unknown("Lunch Rush allocates more than one line and forty pieces");
        m->preview_lunch_works[m->preview_lunch_count++]=ew;
    }
    *out = routine_run_val_work(ew);
    return RS_OK;
}

RrStatus rrx_c_work_free(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out)
{
    (void)self;
    (void)w;
    if (n < 1) return rr_internal("IndexError", "list index out of range");
    if (is_effect_work(args[0])) {
        RrWork *ew = args[0].u.work;
        RrxFx *fx = rrx_fx(m);
        if (ew->fx->linked)
            rrx_track_close(m, fx, ew, ew->fx->off_screen_tick == m->tick ? RR_SHOT_LEFT_SCREEN : RR_SHOT_FREED, NULL);
        rrx_unlink(fx, ew);
        *out = calc_none();
        return RS_OK;
    }
    return rr_unknown("work_free of a work the run does not hold");
}

RrStatus rrx_c_ef_wk(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out)
{
    (void)self;
    (void)w;
    if (n < 1) return rr_internal("IndexError", "list index out of range");
    if (is_effect_work(args[0])) {
        *out = rrx_efwk_new(m, args[0].u.work);
        return RS_OK;
    }
    return rr_unknown("EF_WK of a work the run does not hold");
}

RrStatus rrx_c_char_part_copy(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out)
{
    RrWork *d, *s;
    const StrMap *offs;
    VEC(CalcSym) keys = {0};
    size_t it = 0;
    CalcSym k;
    (void)self;
    (void)w;
    if (n < 2) return rr_internal("IndexError", "list index out of range");
    if (!routine_run_is_work(args[0]) || !routine_run_is_work(args[1])) {
        return rr_unknown("CHAR_PART_COPY of a work the run does not hold");
    }
    d = args[0].u.work;
    s = args[1].u.work;
    if (s == m->fighter) rrx_sync_master(m);
    offs = routine_run_effects_offsets();
    while (calc_map_next(s->fields, &it, &k, NULL)) VEC_PUSH(&keys, k);
    for (size_t i = 0; i < keys.n; i++) {
        CalcSym key = keys.v[i];
        const char *dot = strchr(key, '.');
        const char *br = strchr(key, '[');
        const char *cut = NULL;
        char *base_owned = NULL;
        const char *base = key;
        SmapVal ov;
        if (dot && br) cut = dot < br ? dot : br;
        else if (dot) cut = dot;
        else if (br) cut = br;
        if (cut) {
            base_owned = util_xstrndup(key, (size_t)(cut - key));
            base = base_owned;
        }
        if (smap_get(offs, base, &ov) && RRX_CHAR_PART_LO <= ov.i && ov.i < RRX_CHAR_PART_HI) {
            if (calc_set_has(s->poisoned, key)) {
                calc_map_set(d->fields, key, calc_none());
            } else {
                CalcVal sv = calc_none();
                calc_map_get(s->fields, key, &sv);
                calc_map_set(d->fields, key, sv);
            }
        }
        free(base_owned);
    }
    VEC_FREE(&keys);
    d->cur = s->cur;
    *out = calc_none();
    return RS_OK;
}

RrStatus rrx_c_hit_work_set(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out)
{
    (void)self;
    (void)w;
    if (n < 1) return rr_internal("IndexError", "list index out of range");
    if (is_effect_work(args[0]) && !rrx_stopped(m)) args[0].u.work->fx->in_hit_list = true;
    *out = calc_none();
    return RS_OK;
}

RrStatus rrx_c_hit_reset(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out)
{
    (void)self;
    (void)w;
    if (n < 1) return rr_internal("IndexError", "list index out of range");
    if (is_effect_work(args[0])) {
        args[0].u.work->fx->hit_zero = true;
    } else if (args[0].kind == CV_WORK && args[0].u.work == m->fighter) {
        RrWork *f = m->fighter;
        RrxFx *fx = rrx_fx(m);
        CalcSym s_ano = calc_sym("atck_no");
        CalcSym s_attr = calc_sym("atck_attr");
        CalcSym s_hf = calc_sym("hit_flag");
        CalcVal ano = calc_none();
        RrHitRec rec;
        if (!calc_set_has(f->poisoned, s_ano)) calc_map_get(f->fields, s_ano, &ano);
        rec.tick = m->tick;
        rec.atck_no.known = ano.kind == CV_INT;
        rec.atck_no.v = ano.kind == CV_INT ? ano.u.i : 0;
        VEC_PUSH(&fx->resets, rec);
        calc_map_set(f->fields, s_attr, calc_int(0));
        calc_set_discard(f->poisoned, s_attr);
        calc_map_set(f->fields, s_hf, calc_int(0));
        calc_set_discard(f->poisoned, s_hf);
    }
    *out = calc_none();
    return RS_OK;
}

static RrStatus rrx_screen_visibility(RrMachine *m, RrWork *ew, bool both_axes, CalcVal *out)
{
    if (ew) {
        if (!both_axes && m->preview_corner_whiff && m->data->char_id == 0x17 &&
            m->entry && !strcmp(m->entry,"sp_timeflip") && !strcmp(ew->fx->stem,"shl17_05")) {
            /* The source shot stays inside the normal camera during
             * its 24-update countdown. o_sub1.c:121-135: at unit
             * scale, Z=0, nonnegative body extents cannot exclude a
             * center inside the horizontal camera bounds. */
            CalcVal x=rrf_fget(m,ew,"pos.x"), z=rrf_fget(m,ew,"pos.z"),
                s=rrf_fget(m,ew,"scale.x"), owner=routine_run_work_get(ew,calc_sym("master_w"));
            if (owner.kind==CV_WORK && owner.u.work==m->fighter &&
                x.kind==CV_F32 && z.kind==CV_F32 && z.u.f==0.0f &&
                s.kind==CV_F32 && s.u.f==1.0f && x.u.f>=m->preview_corner_eye_x-320.0f &&
                x.u.f<=m->preview_corner_eye_x+320.0f) {
                *out=calc_int(1);
                return RS_OK;
            }
            return rr_unknown("Time Flip requires its owned shot inside the camera");
        }
        if (!both_axes && m->preview_corner_whiff && m->data->char_id == 0x0b &&
            !strcmp(ew->fx->stem,"shl0b_00")) {
            CalcVal x = rrf_fget(m,ew,"pos.x"), z = rrf_fget(m,ew,"pos.z");
            CalcVal s = rrf_fget(m,ew,"scale.x");
            /* o_sub1.c:121-135: at unit scale and Z=0 every unsigned
             * body extent satisfies the visibility test while x is
             * inside the normal camera's horizontal bounds. */
            if (x.kind == CV_F32 && z.kind == CV_F32 && z.u.f == 0.0f &&
                s.kind == CV_F32 && s.u.f == 1.0f &&
                x.u.f >= m->preview_corner_eye_x-320.0f &&
                x.u.f <= m->preview_corner_eye_x+320.0f) {
                *out = calc_int(1);
                return RS_OK;
            }
        }
        bool servant = m->data->char_id == 0x3a && !strcmp(ew->fx->stem,"shl3a_01");
        bool escape = m->data->char_id == 0x11 && !strcmp(ew->fx->stem,"shl11_00");
        bool birdie = m->data->char_id == 0x2b && !strcmp(ew->fx->stem,"shl2b_00");
        bool fang = m->data->char_id == 0x0e && !strcmp(ew->fx->stem,"shl0e_00");
        /* shl0e_02.c:56-66: Death Bite's chain links (size 32 by 32). */
        bool bite_line = m->data->char_id == 0x0e && m->entry && !strcmp(m->entry,"sp_bite") &&
            !strcmp(ew->fx->stem,"pls0e_02");
        bool bite = bite_line || (m->data->char_id == 0x0e && m->entry && !strcmp(m->entry,"sp_bite") &&
            !strcmp(ew->fx->stem,"shl0e_02"));
        bool cage = !both_axes && m->data->char_id == 0x0f && m->entry &&
            !strcmp(m->entry,"sp_cage") && !strcmp(ew->fx->stem,"shl0f_00");
        bool explosion = !both_axes && m->data->char_id == 0x26 && m->entry &&
            !strcmp(m->entry,"sp_explosion") && !strcmp(ew->fx->stem,"shl26_00");
        bool okite = !both_axes && m->data->char_id == 0x15 && m->entry &&
            !strcmp(m->entry,"sp_okite") && !strcmp(ew->fx->stem,"shl15_02");
        bool help = !both_axes && m->data->char_id == 0x20 && m->entry &&
            !strcmp(m->entry,"help_main") && !strcmp(ew->fx->stem,"shl20_01");
        /* shl14_02.c:73-110: SonSon's Pow shot (size 80 by 80, side 0) grows from scale 0.04. */
        bool pow = !both_axes && m->data->char_id == 0x14 && m->entry &&
            !strcmp(m->entry,"sp_pow") && !strcmp(ew->fx->stem,"shl14_02");
        if (m->preview_corner_whiff && (fang || bite || servant || escape || birdie || cage || explosion || okite || help || pow)) {
            /* o_sub1.c:121-135, scr.c:318-325,387: the normal camera's
             * horizontal focal length equals its depth at Z=0. */
            CalcVal x = rrf_fget(m,ew,"pos.x"), z = rrf_fget(m,ew,"pos.z");
            CalcVal s = rrf_fget(m,ew,"scale.x");
            CalcVal front = routine_run_work_get(ew,calc_sym("size_front"));
            CalcVal back = routine_run_work_get(ew,calc_sym("size_back"));
            CalcVal dir = routine_run_work_get(ew,calc_sym("disp_dir"));
            int front_size = cage ? 93 : explosion ? 56 : pow ? 80 : escape || birdie ? 64 : bite_line ? 16 : 32;
            int back_size = birdie ? 48 : front_size;
            bool owner = !(cage || explosion || okite || help || pow || bite) ||
                (!calc_set_has(ew->poisoned,calc_sym("master_w")) &&
                 routine_run_val_eq(routine_run_work_get(ew,calc_sym("master_w")),
                                    routine_run_val_work(m->fighter)));
            if (owner && x.kind == CV_F32 && z.kind == CV_F32 && z.u.f == 0.0f &&
                s.kind == CV_F32 && (pow ? s.u.f > 0.0f && s.u.f <= 1.0f : s.u.f == (explosion ? 1.25f : 1.0f)) &&
                routine_run_val_eq(front,calc_int(front_size)) &&
                routine_run_val_eq(back,calc_int(back_size)) &&
                dir.kind == CV_INT && (dir.u.i == 0 || dir.u.i == 1) &&
                !calc_set_has(ew->poisoned,calc_sym("size_front")) &&
                !calc_set_has(ew->poisoned,calc_sym("size_back")) &&
                !calc_set_has(ew->poisoned,calc_sym("disp_dir")) &&
                x.u.f > -30000.0f && x.u.f < 30000.0f) {
                float f = front.u.i * s.u.f * 1.6666666f;
                float b = back.u.i * s.u.f * 1.6666666f;
                float sx = x.u.f - m->preview_corner_eye_x + 320.0f;
                uint16_t at = (uint16_t)(int)(sx + 64.0f * 1.6666666f + (dir.u.i ? f : b));
                uint16_t limit = (uint16_t)(int)(f + b + 128.0f * 1.6666666f + 640.0f);
                bool visible = at <= limit;
                if (both_axes && visible) {
                    /* o_sub1.c:98-114 and scr.c:1455. Both point
                     * fighters stay on the floor in this camera setup. */
                    CalcVal y=rrf_fget(m,ew,"pos.y"), sy=rrf_fget(m,ew,"scale.y");
                    CalcVal my=rrf_fget(m,m->fighter,"pos.y"), gy=rrf_fget(m,m->fighter,"ground_y");
                    CalcVal top=routine_run_work_get(ew,calc_sym("size_top"));
                    CalcVal bottom=routine_run_work_get(ew,calc_sym("size_bottom"));
                    if (y.kind!=CV_F32 || sy.kind!=CV_F32 || sy.u.f!=1.0f ||
                        my.kind!=CV_F32 || gy.kind!=CV_F32 || my.u.f!=0.0f || gy.u.f!=0.0f ||
                        calc_set_has(ew->poisoned,calc_sym("master_w")) ||
                        !routine_run_val_eq(routine_run_work_get(ew,calc_sym("master_w")),
                                            routine_run_val_work(m->fighter)) ||
                        !routine_run_val_eq(top,calc_int(birdie ? 112 : 128)) ||
                        !routine_run_val_eq(bottom,calc_int(birdie ? 0 : 8)) ||
                        calc_set_has(ew->poisoned,calc_sym("size_top")) || calc_set_has(ew->poisoned,calc_sym("size_bottom")) ||
                        !(y.u.f >= -30000.0f && y.u.f <= 30000.0f))
                        return rr_unknown("effect visibility requires an ordinary grounded camera");
                    float screen_y=95.0f+98.4f+240.0f-y.u.f;
                    uint16_t py=(uint16_t)(int)(screen_y+(16.0f+bottom.u.i)*2.142857f);
                    uint16_t ly=(uint16_t)(int)((top.u.i+bottom.u.i+32.0f)*2.142857f+480.0f);
                    visible=py<=ly;
                }
                *out = calc_int(visible);
                return RS_OK;
            }
            if (servant || bite || escape || birdie || cage || explosion || okite || help || pow) return rr_unknown("effect visibility requires known ordinary corner geometry");
        }
        const RrxFile *f = routine_run_effects_file(ew->fx->stem);
        if (!both_axes && f && f->anchored) {
            RrTraceRec tr = {m->tick, m->cur_func, m->cur_line, calc_sym("scr_in_x_ck")};
            VEC_PUSH(&m->trace, tr);
            *out = calc_int(1);
            return RS_OK;
        }
    }
    return rr_unknown("%s of a work whose position the run does not hold",
                      both_axes ? "scr_in_ck" : "scr_in_x_ck");
}

/* A screen check that answered 0 for an effect work: a free in this pass is the shot leaving the screen. */
static RrStatus note_off_screen(RrMachine *m, RrWork *ew, RrStatus st, const CalcVal *out)
{
    if (st == RS_OK && ew && ew->fx && out->kind == CV_INT && out->u.i == 0) ew->fx->off_screen_tick = m->tick;
    return st;
}

RrStatus rrx_preview_scr_in_ck(RrMachine *m, RrWork *work, CalcVal *out)
{
    return note_off_screen(m, work, rrx_screen_visibility(m,work,true,out), out);
}

RrStatus rrx_c_scr_in_x_ck(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out)
{
    RrWork *ew;
    (void)self;
    (void)w;
    (void)rrx_fx(m);
    if (n < 1) return rr_internal("IndexError", "list index out of range");
    ew = is_effect_work(args[0]) ? args[0].u.work : NULL;
    return note_off_screen(m, ew, rrx_screen_visibility(m,ew,false,out), out);
}

RrStatus rrx_c_scr_in_y_ck(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out)
{
    (void)self;
    /* shl34_00 (Rocket Punch, size 32 by 32) and shl14_01.c:60-100 (Tenchi Tsuukan's parts, size 48 by 48). */
    bool tenchi = n == 1 && m->preview_corner_whiff && m->data->char_id == 0x14 && m->entry &&
        !strcmp(m->entry,"sp_tenchi") && m->fx && m->fx->cur_file &&
        !strcmp(m->fx->cur_file->stem,"shl14_01") && is_effect_work(args[0]) && !strcmp(args[0].u.work->fx->stem,"shl14_01");
    int expect = tenchi ? 48 : 32;
    if (!tenchi && (n != 1 || !is_effect_work(args[0]) || !m->preview_corner_whiff ||
        m->data->char_id != 0x34 || !m->fx || !m->fx->cur_file ||
        strcmp(m->fx->cur_file->stem,"shl34_00") || strcmp(w->fx->stem,"shl34_00")))
        return rr_unknown("a call the run does not model: scr_in_y_ck");
    if (tenchi) w = args[0].u.work;
    CalcVal y = rrf_fget(m,w,"pos.y"), z = rrf_fget(m,w,"pos.z");
    CalcVal scale = rrf_fget(m,w,"scale.y");
    CalcVal master_y = rrf_fget(m,m->fighter,"pos.y");
    CalcVal top = routine_run_work_get(w,calc_sym("size_top"));
    CalcVal bottom = routine_run_work_get(w,calc_sym("size_bottom"));
    if (y.kind != CV_F32 || !(y.u.f >= -30000.0f && y.u.f <= 30000.0f) ||
        !routine_run_val_eq(z,calc_f32(0.0f)) || !routine_run_val_eq(scale,calc_f32(1.0f)) ||
        !routine_run_val_eq(master_y,calc_f32(0.0f)) ||
        !routine_run_val_eq(top,calc_int(expect)) || !routine_run_val_eq(bottom,calc_int(expect)) ||
        calc_set_has(w->poisoned,calc_sym("size_top")) || calc_set_has(w->poisoned,calc_sym("size_bottom")) ||
        calc_set_has(w->poisoned,calc_sym("master_w")) ||
        !routine_run_val_eq(routine_run_work_get(w,calc_sym("master_w")),routine_run_val_work(m->fighter)))
        return rr_unknown("Rocket Punch visibility requires an ordinary grounded camera");
    /* o_sub1.c:141-150 and scr.c:1455: unit scale, zero depth and grounded eye. */
    float screen_y = 95.0f + 98.4f + 240.0f - y.u.f;
    float padding = 16.0f * 2.142857f + bottom.u.i * 2.142857f;
    float height = top.u.i * 2.142857f + bottom.u.i * 2.142857f + 32.0f * 2.142857f;
    uint16_t at = (uint16_t)(int)(screen_y + padding);
    uint16_t limit = (uint16_t)(int)(height + 480.0f);
    *out = calc_int(at <= limit);
    return note_off_screen(m, w, RS_OK, out);
}

RrStatus rrx_wrap_set(const RrCall *self, RrMachine *m, RrWork *w, const CalcVal *args, size_t n, CalcVal *out)
{
    const RrCall *orig = self->inner;
    size_t saved_n;
    RrStatus st;
    if (w == m->fighter) return orig->fn(orig, m, w, args, n, out);
    saved_n = m->states.n;
    st = orig->fn(orig, m, w, args, n, out);
    m->states.n = saved_n;
    return st;
}

/* ---- hooks ---- */

static bool work_in(const RrxWorkVec *v, const RrWork *w)
{
    for (size_t i = 0; i < v->n; i++)
        if (v->v[i] == w) return true;
    return false;
}

RrStatus rrx_on_start(RrMachine *m)
{
    rrx_refresh(m, rrx_fx(m));
    return RS_OK;
}

RrStatus rrx_on_spawn(RrMachine *m, CalcSym name, const CalcVal *args, size_t n)
{
    RrxFx *fx = rrx_fx(m);
    PyReMatch *sm = pyre_match(re_stem(), name, 0, PYRE_END);
    char *stem_buf = m->preview && !strcmp(name, "Shl38_set") ? util_xstrdup("shl38_00") :
                     sm ? pyre_m_group(sm, 1) : util_xstrdup(name);
    CalcSym stem;
    const RrxFile *f;
    int64_t stype = 0;
    bool has_type;
    size_t rec_idx;
    RrxWorkVec before = {0};
    CalcVal ew = calc_none();
    RrStatus st;

    pyre_match_free(sm);
    for (char *p = stem_buf; *p; p++) *p = (char)tolower((unsigned char)*p);
    stem = calc_sym(stem_buf);
    free(stem_buf);
    /* A new line must not inherit a prior line's terminal-state proof. */
    if (fx->preview_released_line == stem) fx->preview_released_line = NULL;

    f = routine_run_effects_file(stem);
    if (m->preview && (!f || !smap_get(f->funcs, name, NULL))) {
        /* A set routine kept in another of the character's effect files (pls06_01.c defines shl06_01_set2):
         * its works are that file's. */
        const RrxFile *home = routine_run_effects_func_home(name);
        if (home) {
            f = home;
            stem = home->stem;
        }
    }
    has_type = routine_run_shot_type_of(stem, args, n, &stype);
    {
        RrxSpawned rec = {m->tick, stem, has_type, stype, false};
        rec_idx = fx->spawned.n;
        VEC_PUSH(&fx->spawned, rec);
    }
    if (!f || !smap_get(f->funcs, name, NULL)) {
        if (!strncmp(stem,"dm",2)) return rr_unknown("missing damage-work constructor: %s",name);
        code_timing_log(name, "effect: the set routine is not in its file");
        calc_set_add(fx->lost, stem);
        if (!fx->has_lost_attack_tick) {
            fx->has_lost_attack_tick = true;
            fx->lost_attack_tick = m->tick;
        }
        rrx_refresh(m, fx);
        return RS_OK;
    }

    rrx_alive(fx, &before);
    if (m->fighter) rrx_sync_master(m);
    {
        CalcSym old_set = fx->cur_set;
        fx->cur_set = name;
        st = rrx_in_file_call(m, fx, f, m->fighter, name, args, n, &ew);
        fx->cur_set = old_set;
    }
    if (st == RS_UNKNOWN) {
        RrxWorkVec after = {0};
        StrBuf msg;
        rrx_alive(fx, &after);
        for (size_t i = 0; i < after.n; i++) {
            if (!work_in(&before, after.v[i])) {
                StrBuf why;
                sb_init(&why);
                if (routine_run_err.has_where)
                    sb_printf(&why, "%s:%d: %s", routine_run_err.where_func, routine_run_err.where_line,
                              routine_run_err.why ? routine_run_err.why : "");
                else
                    sb_printf(&why, "%s: %s", name, routine_run_err.why ? routine_run_err.why : "");
                rrx_track_close(m, fx, after.v[i], RR_SHOT_LOST, why.s);
                sb_free(&why);
                rrx_mark_lost_neighbours(fx, after.v[i]);
                rrx_unlink(fx, after.v[i]);
            }
        }
        VEC_FREE(&after);
        VEC_FREE(&before);
        if (!strncmp(stem,"dm",2)) return st;
        sb_init(&msg);
        if (routine_run_err.has_where) {
            sb_printf(&msg, "effect: %s:%d: %s", routine_run_err.where_func, routine_run_err.where_line,
                      routine_run_err.why ? routine_run_err.why : "");
        } else {
            sb_printf(&msg, "effect: %s: %s", name, routine_run_err.why ? routine_run_err.why : "");
        }
        code_timing_log(name, msg.s);
        sb_free(&msg);
        routine_run_err_clear();
        calc_set_add(fx->lost, stem);
        if (f->attacks && !fx->has_lost_attack_tick) {
            fx->has_lost_attack_tick = true;
            fx->lost_attack_tick = m->tick;
        }
        rrx_refresh(m, fx);
        return RS_OK;
    }
    VEC_FREE(&before);
    if (st != RS_OK) return st;

    fx->spawned.v[rec_idx].exact = true;
    if (is_effect_work(ew)) m->spawned.v[m->spawned.n - 1] = ew.u.work;
    rrx_refresh(m, fx);
    return RS_OK;
}

static RrStatus rrx_walk(RrMachine *m, RrxFx *fx, const int *lists, size_t nlists)
{
    CalcSym s_wf = calc_sym("work_func");
    for (size_t li = 0; li < nlists; li++) {
        RrWork *w = fx->top[lists[li]];
        while (w) {
            if (w->fx->linked) {
                CalcVal fn = routine_run_work_get(w, s_wf);
                const RrxFile *f = routine_run_effects_file(w->fx->stem);
                if (fn.kind != CV_FN || !f || !smap_get(f->funcs, fn.u.fn, NULL)) {
                    if (w->fx->kind == RRX_W_DM) return rr_unknown("unknown damage-work routine");
                    StrBuf why;
                    sb_init(&why);
                    sb_printf(&why, "a work whose routine the run does not hold (%s)", w->name);
                    rrx_lose(m, fx, w, why.s);
                    sb_free(&why);
                } else {
                    CalcVal arg = routine_run_val_work(w);
                    CalcVal dummy = calc_none();
                    RrStatus st = rrx_in_file_call(m, fx, f, w, fn.u.fn, &arg, 1, &dummy);
                    if (st == RS_UNKNOWN) {
                        if (w->fx->kind == RRX_W_DM) return st;
                        StrBuf why;
                        sb_init(&why);
                        if (routine_run_err.has_where) {
                            sb_printf(&why, "%s:%d: %s", routine_run_err.where_func, routine_run_err.where_line,
                                      routine_run_err.why ? routine_run_err.why : "");
                        } else {
                            sb_printf(&why, "%s: %s", fn.u.fn, routine_run_err.why ? routine_run_err.why : "");
                        }
                        routine_run_err_clear();
                        rrx_lose(m, fx, w, why.s);
                        sb_free(&why);
                    } else if (st == RS_MOVE_END) {
                        StrBuf why;
                        sb_init(&why);
                        sb_printf(&why, "%s: an effect calls a routine that ends the fighter's move", fn.u.fn);
                        rrx_lose(m, fx, w, why.s);
                        sb_free(&why);
                    } else if (st != RS_OK) {
                        return st;
                    }
                }
            }
            w = w->fx->behind;
        }
    }
    return RS_OK;
}

static bool frame_box_has_atck(const FrameBox *fb)
{
    int64_t a2 = fb->atck_box2 >= 0x8000 ? fb->atck_box2 - 0x10000 : fb->atck_box2;
    return (fb->atck_box & RRX_BOX_MASK) != 0 || (a2 > 0 && (a2 & RRX_BOX_MASK) != 0);
}

static bool val_truthy(CalcVal v)
{
    if (v.kind == CV_NONE) return false;
    if (v.kind == CV_INT) return v.u.i != 0;
    if (v.kind == CV_F32) return v.u.f != 0.0f;
    if (v.kind == CV_DBL) return v.u.d != 0.0;
    return true;
}

static bool rrx_shows_box(const RrMachine *m, const RrWork *w)
{
    int64_t b;
    if (!val_truthy(routine_run_work_get(w, calc_sym("atck_flag"))) || w->cur < 0) return false;
    b = m->data->rows.v[w->cur].box;
    if (m->preview && m->data->char_id == 0x30 && w->fx && !strcmp(w->fx->stem,"shl30_01")) {
        CalcVal box = routine_run_work_get(w,calc_sym("frame_box"));
        if (box.kind != CV_INT || box.u.i != 0x2e) return false;
        b = box.u.i;
    }
    if (b < 0 || (size_t)b >= m->data->frame_boxes.n) return false;
    return frame_box_has_atck(&m->data->frame_boxes.v[b]);
}

static bool rrx_fighter_box(const RrMachine *m)
{
    const RrWork *w = m->fighter;
    int64_t b;
    if (w->cur < 0) return false;
    b = m->data->rows.v[w->cur].box;
    if (b < 0 || (size_t)b >= m->data->frame_boxes.n) return false;
    return frame_box_has_atck(&m->data->frame_boxes.v[b]);
}

/* scr.c:461-473 resets rise_y on every fight-camera frame. Modes 0,3,4
 * select the body height, mode 7 returns to base; all use divisor 4.
 * The corner's stationary rival pins the ordinary X goal at the stage end.
 * all_move.c:34 puts the camera after the shot lists, before W_DM. */
static RrStatus rrx_camera_frame(RrMachine *m, unsigned mode)
{
    CalcVal y=rrf_fget(m,m->fighter,"pos.y");
    if(y.kind!=CV_F32 || !isfinite(y.u.f)) return rr_unknown("camera requires finite fighter height");
    float h=y.u.f+m->preview_camera_self_top;
    float eh=m->preview_camera_rival_top;
    float rise;
    switch(mode) {
        case 0: rise=fmaxf(h,eh); break;
        case 3: rise=h; break;
        case 4: rise=eh; break;
        case 7: rise=350.0f; break;
        default: return rr_unknown("unknown vertical camera mode");
    }
    float goal=fminf(900.0f,95.0f+fmaxf(0.0f,rise-350.0f));
    m->preview_camera_eye_y+=(goal-m->preview_camera_eye_y)/4.0f;
    return RS_OK;
}

static RrStatus rrx_frame(RrMachine *m, RrxFx *fx, bool stopped, bool in_freeze)
{
    int32_t saved_lo = m->stop_lo, saved_hi = m->stop_hi;
    CalcSym s_hs = calc_sym("hit_stop");
    CalcVal saved_hs = calc_none();
    bool had_hs;
    RrStatus st;
    RrxWorkVec alive = {0};

    rrx_sync_master(m);
    fx->fx_stop = stopped;
    if (stopped) m->stop_lo = m->stop_hi = m->tick;
    if (!stopped && rrx_fighter_box(m)) fx->contact = true;

    had_hs = calc_map_get(m->fighter->fields, s_hs, &saved_hs);
    /* The coil capture keeps Omega's real hit stop: shl30_02.c:198 waits on it. */
    if (!m->preview_coil) calc_map_set(m->fighter->fields, s_hs, fx->contact && !m->preview ? calc_none() : calc_int(0));

    if (m->preview_dynamic_camera) {
        st = stopped ? rrx_walk(m,fx,WALK_STOP,2) : rrx_walk(m,fx,WALK_FREE,4);
        if (st==RS_OK) st=m->maximum ? rr_maximum_camera(m, stopped) :
            rrx_camera_frame(m, stopped ? m->preview_camera_stop_y_mode : m->preview_camera_y_mode);
        if (st==RS_OK && !stopped) st=rrx_walk(m,fx,WALK_FREE+4,1);
    } else st = stopped ? rrx_walk(m, fx, WALK_STOP, 2) : rrx_walk(m, fx, WALK_FREE, sizeof WALK_FREE / sizeof *WALK_FREE);

    /* finally */
    m->stop_lo = saved_lo;
    m->stop_hi = saved_hi;
    fx->fx_stop = false;
    if (m->preview_coil) {}
    else if (had_hs) calc_map_set(m->fighter->fields, s_hs, saved_hs);
    else calc_map_del(m->fighter->fields, s_hs);

    if (st != RS_OK) return st;

    if (m->grav && !stopped) {
        /* Hyper Grav: observe the magnets and make the hit pass while in_hit_list is still set. */
        st = rr_grav_frame(m, fx, stopped);
        if (st != RS_OK) return st;
    }
    rrx_alive(fx, &alive);
    if (m->maximum && (st = rr_maximum_hits(m, stopped)) != RS_OK) { VEC_FREE(&alive); return st; }
    if (!stopped && m->preview_camera_rival_data) {
        st=rr_camera_no_contact(m,m->fighter);
        for(size_t i=0;st==RS_OK && i<alive.n;i++) {
            RrWork *w=alive.v[i];
            if(w->fx->in_hit_list) st=rr_camera_no_contact(m,w);
        }
        if(st!=RS_OK) { VEC_FREE(&alive); return st; }
    }
    if (!stopped && m->preview_lunch_rival_data) {
        st=rr_lunch_no_contact(m,m->fighter);
        for(size_t i=0;st==RS_OK && i<alive.n;i++) {
            RrWork *w=alive.v[i];
            if(w->fx->in_hit_list) st=rr_lunch_no_contact(m,w);
        }
        if(st!=RS_OK) { VEC_FREE(&alive); return st; }
    }
    if (m->preview_coil && (st = rr_coil_end_tick(m)) != RS_OK) { VEC_FREE(&alive); return st; }
    if (!stopped && m->preview_coil && (st = rr_coil_contact(m)) != RS_OK) { VEC_FREE(&alive); return st; }
    for (size_t i = 0; i < alive.n; i++) {
        RrWork *w = alive.v[i];
        bool shows = rrx_shows_box(m, w);
        if (!stopped && w->fx->in_hit_list && shows) fx->contact = true;
        if (!fx->has_box_tick && !fx->box_in_freeze && shows) {
            if (in_freeze) {
                fx->box_in_freeze = true;
            } else {
                fx->has_box_tick = true;
                fx->box_tick = m->tick;
            }
        }
        if (!stopped && w->fx->in_hit_list && val_truthy(routine_run_work_get(w, calc_sym("atck_flag"))) && shows) {
            if (w->fx->hit_zero) {
                CalcVal ano = routine_run_work_get(w, calc_sym("atck_no"));
                RrxEffectHit h;
                h.tick = m->tick;
                h.atck_no.known = ano.kind == CV_INT;
                h.atck_no.v = ano.kind == CV_INT ? ano.u.i : 0;
                h.stem = w->fx->stem;
                VEC_PUSH(&fx->hits, h);
            }
            w->fx->hit_zero = false;
        }
        w->fx->in_hit_list = false;
    }
    VEC_FREE(&alive);
    return RS_OK;
}

RrStatus rrx_after_fighter(RrMachine *m, int tick)
{
    RrxFx *fx = m->fx;
    RrWork *f;
    bool stopped;
    RrStatus st;
    if (!fx) return RS_OK;
    f = m->fighter;
    {
        CalcSym s_attr = calc_sym("atck_attr");
        while (fx->reset_attrs.n < fx->resets.n) {
            CalcVal av = calc_none();
            RrOptInt oi = {false, 0};
            if (!calc_set_has(f->poisoned, s_attr) && calc_map_get(f->fields, s_attr, &av) && av.kind == CV_INT) {
                oi.known = true;
                oi.v = av.u.i;
            }
            VEC_PUSH(&fx->reset_attrs, oi);
        }
    }
    stopped = (m->flash_tick.kind == CV_INT && m->flash_tick.u.i == tick) || (m->stop_lo <= tick && tick <= m->stop_hi);
    if (calc_set_len(fx->lost) > 0) rrx_refresh(m, fx);
    if (m->preview_dynamic_camera && m->flash_tick.kind==CV_INT && m->flash_tick.u.i==tick)
        m->preview_camera_stop_y_mode=m->preview_camera_y_mode; /* hyper_ef.c:191 */
    if ((st = rrx_frame(m, fx, stopped, false)) != RS_OK) return st;

    if (m->flash_tick.kind == CV_INT && m->flash_tick.u.i == tick && m->stop_hi < tick) {
        RrxWorkVec alive = {0}, st_works = {0};
        CalcVal prm = calc_none();
        bool need_jump;
        rrx_alive(fx, &alive);
        for (size_t i = 0; i < alive.n; i++) {
            int k = alive.v[i]->fx->kind;
            if (k == RRX_W_SHL_ST || k == RRX_W_PLS_ST) VEC_PUSH(&st_works, alive.v[i]);
        }
        VEC_FREE(&alive);
        need_jump = calc_map_get(f->fields, calc_sym("cg_prm"), &prm) && prm.kind == CV_INT && prm.u.i < 0;
        if ((st_works.n > 0 || need_jump) && m->freeze.kind == CV_NONE) {
            if (need_jump) {
                VEC_FREE(&st_works);
                return rr_unknown("a flash on a row with cg_prm < 0 and no freeze length");
            }
            for (size_t i = 0; i < st_works.n; i++) {
                rrx_lose(m, fx, st_works.v[i], "a work in an _ST list through a freeze whose length the run does not hold");
            }
        } else if (st_works.n > 0 || need_jump || (m->preview_dynamic_camera && m->freeze.kind==CV_INT)) {
            m->freeze_stepped = true;
            for (int64_t k = 0; k < m->freeze.u.i; k++) {
                if ((st = routine_run_frame_jump(m, f)) != RS_OK) {
                    VEC_FREE(&st_works);
                    return st;
                }
                if (st_works.n > 0 || m->preview_dynamic_camera) {
                    if ((st = rrx_frame(m, fx, true, true)) != RS_OK) {
                        VEC_FREE(&st_works);
                        return st;
                    }
                }
                if ((st = rr_record_freeze_tick(m)) != RS_OK) {
                    VEC_FREE(&st_works);
                    return st;
                }
            }
        }
        VEC_FREE(&st_works);
    }
    rrx_record_pass(m, fx, true);
    return RS_OK;
}

static bool tracked_alive(const RrxFx *fx)
{
    for (size_t i = 0; i <= RRX_W_DM; i++)
        for (RrWork *w = fx->top[i]; w; w = w->fx->behind)
            if (w->fx->track >= 0 && (size_t)w->fx->track < fx->tracks.n &&
                fx->tracks.v[w->fx->track].end == RR_SHOT_OPEN) return true;
    return false;
}

void rrx_shot_tail(RrMachine *m, int32_t t)
{
    RrxFx *fx = m->fx;
    if (!m->preview || !fx || m->grav || m->bee || m->maximum || m->preview_coil || m->preview_heal_partner ||
        m->preview_throw_target || m->preview_combo_target || !tracked_alive(fx)) return;
    /* What the result is made of: the tail must change none of it. */
    bool has_box_tick = fx->has_box_tick, box_in_freeze = fx->box_in_freeze, contact = fx->contact;
    bool has_lost_attack_tick = fx->has_lost_attack_tick;
    int32_t box_tick = fx->box_tick, lost_attack_tick = fx->lost_attack_tick;
    size_t n_hits = fx->hits.n, n_resets = fx->resets.n, n_reset_attrs = fx->reset_attrs.n, n_fx_spawned = fx->spawned.n;
    CalcSym released = fx->preview_released_line;
    size_t n_trace = m->trace.n, n_spawns = m->spawns.n, n_uncounted = m->uncounted.n, n_states = m->states.n;
    size_t n_ticks = m->ticks.n, n_freeze = m->freeze_ticks.n, n_steppers = m->steppers.n, n_hit_reads = m->hit_reads.n;
    size_t n_moved = m->moved.n, n_countdowns = m->countdowns.n, n_spawned = m->spawned.n;
    size_t n_log = code_timing_unknown_log.n;
    int32_t stop_lo = m->stop_lo, stop_hi = m->stop_hi;
    CalcVal flash_tick = m->flash_tick;

    for (int32_t k = 0; k < RRX_TAIL_LIMIT && tracked_alive(fx); k++) {
        RrStatus st;
        m->tick = t + k;
        st = rrx_frame(m, fx, false, false);
        if (st != RS_OK) {
            /* The stage cannot go on: every shot still alive is lost, for the reason the stage gave. */
            RrxWorkVec alive = {0};
            StrBuf why;
            sb_init(&why);
            if (routine_run_err.has_where)
                sb_printf(&why, "tail: %s:%d: %s", routine_run_err.where_func, routine_run_err.where_line,
                          routine_run_err.why ? routine_run_err.why : "");
            else
                sb_printf(&why, "tail: %s", routine_run_err.why ? routine_run_err.why : "the effects stage stopped");
            routine_run_err_clear();
            rrx_alive(fx, &alive);
            for (size_t i = 0; i < alive.n; i++) rrx_lose(m, fx, alive.v[i], why.s);
            VEC_FREE(&alive);
            sb_free(&why);
            break;
        }
        rrx_record_pass(m, fx, false);
    }
    for (size_t i = 0; i < fx->tracks.n; i++) {
        RrShotTrack *tr = &fx->tracks.v[i];
        if (tr->end == RR_SHOT_OPEN) {
            tr->end = RR_SHOT_CUT;
            tr->end_tick = m->tick;
        }
    }

    fx->has_box_tick = has_box_tick;
    fx->box_in_freeze = box_in_freeze;
    fx->contact = contact;
    fx->has_lost_attack_tick = has_lost_attack_tick;
    fx->box_tick = box_tick;
    fx->lost_attack_tick = lost_attack_tick;
    fx->hits.n = n_hits;
    fx->resets.n = n_resets;
    fx->reset_attrs.n = n_reset_attrs;
    fx->spawned.n = n_fx_spawned;
    fx->preview_released_line = released;
    m->trace.n = n_trace;
    m->spawns.n = n_spawns;
    m->uncounted.n = n_uncounted;
    m->states.n = n_states;
    m->ticks.n = n_ticks;
    m->freeze_ticks.n = n_freeze;
    m->steppers.n = n_steppers;
    m->hit_reads.n = n_hit_reads;
    m->moved.n = n_moved;
    m->countdowns.n = n_countdowns;
    m->spawned.n = n_spawned;
    while (code_timing_unknown_log.n > n_log) {
        CtLogLine *l = &code_timing_unknown_log.v[--code_timing_unknown_log.n];
        free(l->name);
        free(l->text);
    }
    m->stop_lo = stop_lo;
    m->stop_hi = stop_hi;
    m->flash_tick = flash_tick;
    m->tick = t;
}

void rrx_result(RrMachine *m, RrRoutineRun *res)
{
    RrxFx *fx = m->fx;
    if (!fx) return;
    /* Move the shot tracks and the fighter's positions (preview only; empty otherwise). */
    for (size_t i = 0; i < res->shot_tracks.n; i++) VEC_FREE(&res->shot_tracks.v[i].ticks);
    VEC_FREE(&res->shot_tracks);
    VEC_FREE(&res->fighter_pos);
    res->shot_tracks = fx->tracks;
    res->fighter_pos = fx->fighter_pos;
    memset(&fx->tracks, 0, sizeof fx->tracks);
    memset(&fx->fighter_pos, 0, sizeof fx->fighter_pos);
    for (size_t i = 0; i < fx->resets.n; i++) VEC_PUSH(&res->resets, fx->resets.v[i]);
    for (size_t i = 0; i < fx->reset_attrs.n; i++) VEC_PUSH(&res->reset_attrs, fx->reset_attrs.v[i]);
    if (!fx->has_lost_attack_tick && fx->hits.n > 0) {
        bool all_anchored = true;
        for (size_t i = 0; i < fx->hits.n; i++) {
            const RrxFile *f = routine_run_effects_file(fx->hits.v[i].stem);
            if (!f || !f->anchored) {
                all_anchored = false;
                break;
            }
        }
        if (all_anchored) {
            res->has_shot_hits = true;
            for (size_t i = 0; i < fx->hits.n; i++) {
                RrHitRec hr = {fx->hits.v[i].tick, fx->hits.v[i].atck_no};
                VEC_PUSH(&res->shot_hits, hr);
            }
        }
    }
    if (!fx->has_box_tick) {
        if (!fx->has_lost_attack_tick && !fx->box_in_freeze) {
            for (size_t i = 0; i < fx->spawned.n; i++) {
                const RrxFile *f = routine_run_effects_file(fx->spawned.v[i].stem);
                if (f && f->attacks) {
                    res->shot_box_pending = true;
                    break;
                }
            }
        }
        return;
    }
    if (fx->has_lost_attack_tick && fx->lost_attack_tick <= fx->box_tick) return;
    res->shot_box_tick.known = true;
    res->shot_box_tick.v = fx->box_tick;
}
