/* routine_run_grav: Magneto's Hyper Grav (src/s_pl2c.c sp_grav, src/shl2c_03.c, src/pls2c_01.c) through the real capture.
 * See routine_run_grav.h for the scope. Everything here runs only when m->grav is set, and m->grav is set only by
 * rr_grav_setup for character 0x2c, the move sp_grav (or its assist entry pl2c_sp_atck) in a fresh round-opening
 * preview. No other character, move or consumer reaches any function of this file.
 *
 * Scenario inputs (explicit, not game defaults):
 *   - the opponent is a living, neutral, standing Ryu with his real idle body boxes (frame_data of char 0), who does
 *     not guard, press or move (renda_get() == 0, no stick input) and has full health (144);
 *   - the special's strength is the caller's level (opts.level: the preview scenario uses 1, the HK, the tests also 0);
 *     the assist's strength is the one pl2c_sp_assist forces (src/s_pl2c.c:1456-1473, level 1);
 *   - special: Magneto at +-128 dots from the middle facing the opponent at the mirrored place, the round-opening
 *     separation (pl_data_tbl.c:150-152); assist: the Heal precedent (rr_heal_setup in routine_run_run.c): the point
 *     partner (Ryu) stands where the entrance leaves him and the opponent stands at the opposite x of 80 dots;
 *   - the camera starts at the middle and follows scr_x_normal (src/scr.c) from the first pass;
 *   - Rnd() is the preview machine's fixed 1 (routine_run_machine.c).
 *
 * What is native here (each with its source):
 *   - the hit pass of the registered magnets against the opponent's body boxes (src/hit.c hit_ck0 -> hit_ck_side ->
 *     hit_set, src/pl_dmg.c pl_hit_ck -> pl_damage);
 *   - pl_sp_catch_ck, pl_ef_catch_set, hold_renda_set, hold_renda_ck, catch_pos_set (src/pl_act.c, src/pl_sub.c,
 *     src/pl_dm.c), scr_in_x_ck of a magnet (src/o_sub1.c:121-135) and pls2c_01's ground sprite animation;
 *   - the tail that runs the surviving magnets to work_free after the fighter's own move has ended.
 *
 * Unmodeled on the victim's side (the throw model's precedent, routine_run_throw.c rr_ground_throw_damage): hit marks,
 * the hit sound and voice, combo scaling (vital_new is held as 144 minus the hit data's damage, a floor of the real
 * value because scaling only reduces damage, and only its truthiness is read), the victim's reaction pose and animation
 * clock, act_st_set(N_CAUGHT), pl_color_set, pl_char_set(Caught) and pl_rot_ofs_set of catch_pos_set, the prio and rot
 * swaps, dm_elem, sjump_w, catch_dm_cnt, ukemi_flag, the opponent's own processing between the hit and the capture,
 * the dropped dm_hit_w write of the release (a plain work stores no work), catch_ng_time, the Abyss test (Ryu is not
 * Abyss) and the training dummy's guard option. A wall contact of the held opponent is an Unknown. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "c_data.h"
#include "char_props.h"
#include "code_timing.h"
#include "frame_data.h"
#include "pl_dat.h"
#include "routine_run_contact.h"
#include "routine_run_float.h"
#include "routine_run_grav.h"
#include "routine_run_priv.h"

typedef struct GravMag {
    RrWork *w;
    bool seen, freed;
    int64_t r1;
} GravMag;

typedef struct RrGrav {
    bool assist;
    int level;
    RrWork *rival, *partner;
    FdPlDatCharData *rd;   /* Ryu, owned by the arena */
    size_t row, last;      /* his standing animation: first row .. END row */
    int64_t rbox;          /* the one frame box every idle row shares */
    uint8_t grips[1024];   /* Magneto's PL2C_DAT parts[3]: 128 eight-byte records for the Ryu victim */
    float eye, goal;       /* scr_work.eye[0].x and its goal, src/scr.c */
    GravMag mag[RR_GRAV_MAGNETS];
    RrGravFacts f;
    bool grips_ok;
} RrGrav;

static void grav_data_free(void *p) { frame_data_free(p); }

/* ---- field helpers ---- */

static bool gint(const RrWork *w, const char *name, int64_t *out)
{
    CalcSym s = calc_sym(name);
    CalcVal v;
    if (calc_set_has(w->poisoned, s) || !calc_map_get(w->fields, s, &v) || v.kind != CV_INT) return false;
    *out = v.u.i;
    return true;
}

static void gput(RrWork *w, const char *name, int64_t v)
{
    CalcSym s = calc_sym(name);
    calc_set_discard(w->poisoned, s);
    calc_map_set(w->fields, s, calc_int(v));
}

static void gput_work(RrWork *w, const char *name, RrWork *x)
{
    CalcSym s = calc_sym(name);
    calc_set_discard(w->poisoned, s);
    calc_map_set(w->fields, s, routine_run_val_work(x));
}

static bool gwork(const RrWork *w, const char *name, RrWork **out)
{
    CalcSym s = calc_sym(name);
    CalcVal v;
    if (calc_set_has(w->poisoned, s) || !calc_map_get(w->fields, s, &v) || v.kind != CV_WORK) return false;
    *out = v.u.work;
    return true;
}

static bool gfloat(RrMachine *m, RrWork *w, const char *name, float *out)
{
    if (calc_set_has(w->poisoned, calc_sym(name))) return false;
    CalcVal v = rrf_fget(m, w, name);
    if (v.kind != CV_F32 || !isfinite(v.u.f)) return false;
    *out = v.u.f;
    return true;
}

static bool is_magnet(const RrWork *w)
{
    return w && w->fx && w->fx->stem == calc_sym("shl2c_03");
}

static bool is_sprite(const RrWork *w)
{
    return w && w->fx && w->fx->stem == calc_sym("pls2c_01");
}

/* ---- scenario ---- */

bool rr_grav_scenario(const RrRunOpts *o, const FdPlDatCharData *data, const char *entry)
{
    if (!o->preview || !o->preview_fresh_entry || o->airborne != 0 || !data || data->char_id != 0x2c ||
        !o->has_facing || (o->facing != 0 && o->facing != 1) || !entry)
        return false;
    if (!o->assist_init)
        return o->has_sp_type && o->sp_type == 1 && !strcmp(entry, "sp_grav") && o->has_level &&
               (o->level == 0 || o->level == 1);
    return !strcmp(o->assist_init, "pl2c_sp_assist") && o->assist_personal == 1 && o->assist_sp_type == 1 &&
           !strcmp(entry, "pl2c_sp_atck");
}

/* Ryu, loaded once, with his standing loop proved to keep one frame box. */
static RrStatus grav_load_rival_data(RrMachine *m, RrGrav *g)
{
    CharSourceData cd = {0};
    char *err = NULL;
    if (!c_data_load_character(calc_root(), 0, &cd, &err)) {
        free(err);
        return rr_unknown("Hyper Grav requires Ryu's collision data");
    }
    free(err);
    FdPlDatCharData *d = calc_arena_alloc(m->arena, sizeof *d);
    memset(d, 0, sizeof *d);
    frame_data_from_char_data(0, &cd, d);
    c_data_free(&cd);
    calc_arena_on_free(m->arena, grav_data_free, d);
    g->rd = d;
    int64_t row;
    if (!frame_data_map_get(&d->start, frame_data_ga_key(0, 0), &row) || row < 0 || (uint64_t)row >= d->rows.n)
        return rr_unknown("Hyper Grav opponent has no standing animation");
    int64_t release;
    if (!frame_data_map_get(&d->start, frame_data_ga_key(0, 5), &release) || release != row)
        return rr_unknown("Hyper Grav opponent no longer uses the reviewed standing alias");
    bool loop = false;
    for (size_t i = (size_t)row; i < d->rows.n; i++) {
        if (d->rows.v[i].box != d->rows.v[row].box)
            return rr_unknown("Hyper Grav opponent's idle collision changes during the scenario");
        if (d->rows.v[i].end & 0x80) {
            int64_t next;
            loop = frame_data_map_get(&d->loop, (int64_t)i, &next) && next == row;
            g->last = i;
            break;
        }
    }
    if (!loop) return rr_unknown("Hyper Grav opponent's standing loop is not bounded");
    g->row = (size_t)row;
    g->rbox = d->rows.v[row].box;
    if (g->rbox < 0 || (uint64_t)g->rbox >= d->frame_boxes.n)
        return rr_unknown("Hyper Grav opponent's frame box is unknown");
    return RS_OK;
}

/* Magneto's grip table for the Ryu victim (catch_pos_tbl[0], src/pl_dm.c:43). */
static RrStatus grav_load_grips(RrGrav *g)
{
    PlDatArchive a = {0};
    char *disc = frame_data_default_disc_dir(calc_root());
    char *path = frame_data_pl_dat_path(0x2c, disc);
    char message[256];
    bool ok = pl_dat_open(&a, path, message, sizeof message);
    free(path);
    free(disc);
    if (!ok) return rr_unknown("Hyper Grav needs PL2C_DAT.BIN for the grip table (%s)", message);
    if (a.parts[3].len < sizeof g->grips) {
        pl_dat_close(&a);
        return rr_unknown("Hyper Grav grip table in PL2C_DAT.BIN is shorter than 128 records");
    }
    memcpy(g->grips, a.parts[3].ptr, sizeof g->grips);
    pl_dat_close(&a);
    g->grips_ok = true;
    return RS_OK;
}

static RrWork *grav_new_ryu(RrMachine *m, const char *name, int pl_no, int64_t disp_dir)
{
    RrGrav *g = m->grav;
    RrWork *w = routine_run_work_new(m->arena, calc_sym(name), NULL);
    VEC_PUSH(&m->works, w);
    w->cur = (int32_t)g->row;
    gput(w, "pl_type", 0);
    gput(w, "pl_no", pl_no);
    gput(w, "team_no", 0);
    gput(w, "work_kind", 0);
    gput(w, "disp_dir", disp_dir);
    gput(w, "pl_stance", 0);   /* STANCE_STAND */
    gput(w, "routine_1", 0);   /* PL_NORM */
    gput(w, "routine_2", 0);
    gput(w, "routine_3", 0);
    gput(w, "vital_new", 144);
    gput(w, "vital_red", 144);
    gput(w, "be_flag", 1);
    gput(w, "dm_flag", 0x80);  /* HIT_PL */
    gput(w, "atck_flag", 0);
    gput(w, "hit_flag", 0);
    gput(w, "fly_flag", 0);
    gput(w, "catch_type", 0);
    gput(w, "hit_stop", 0);
    gput(w, "wall_ng_timer", 0);
    gput(w, "wall_wide_timer", 0);
    gput(w, "wall_flag", 0);
    gput(w, "renda_timer", 0);
    return w;
}

static RrStatus grav_place(RrMachine *m, RrWork *w, float x)
{
    RrStatus st = rrf_fset(m, w, "pos.x", calc_f32(x));
    const char *zero[] = {"pos.y", "pos.z", "ground_y"};
    for (size_t i = 0; st == RS_OK && i < 3; i++) st = rrf_fset(m, w, zero[i], calc_f32(0.0f));
    if (st == RS_OK) st = rrf_fset(m, w, "scale.x", calc_f32(1.0f));
    if (st == RS_OK) st = rrf_fset(m, w, "scale.y", calc_f32(1.0f));
    if (st == RS_OK) st = rrf_fset(m, w, "scale.z", calc_f32(1.0f));
    return st;
}

/* The assist entrance, as rr_heal_setup (src/chrdef.c change_in_ofs_tbl, src/chrmove.c walk_spd_tbl; pl_sub.c:836-855,
 * pl_main.c:499-517): the point partner (Ryu) walks back while the assist drops in; both end where the loop puts them. */
static RrStatus grav_assist_entrance(RrMachine *m, const RrRunOpts *opts, float *x_out, float *point_out)
{
    CharPropsInts table = {0};
    SrcPatchErr te = {0};
    bool ok = char_props_table_values(m->preview_source_root, "src/chrdef.c", "change_in_ofs_tbl", &table, &te) &&
              table.n == 59 * 3 && table.v[0x2c * 3 + 1] >= -384 && table.v[0x2c * 3 + 1] <= 384;
    float offset = ok ? (float)table.v[0x2c * 3 + 1] * 1.6666666f : 0.0f;
    VEC_FREE(&table);
    src_patch_err_free(&te);
    if (!ok) return rr_unknown("Hyper Grav (H) requires the assist entry offset of change_in_ofs_tbl");
    CharPropsInts rates = {0};
    SrcPatchErr re = {0};
    ok = char_props_table_values(m->preview_source_root, "src/chrmove.c", "walk_spd_tbl", &rates, &re) &&
         rates.n == 59 * 2 && rates.v[1] < 0 && rates.v[1] >= INT16_MIN;
    float back = ok ? (float)rates.v[1] * 1.6666666f / 256.0f : 0.0f;
    VEC_FREE(&rates);
    src_patch_err_free(&re);
    if (!ok) return rr_unknown("Hyper Grav (H) requires the point partner's backward walk rate");
    float sign = opts->facing ? 1.0f : -1.0f;
    float point = -80.0f * sign, x = point - sign * (offset + 640.0f);
    float y = 64.0f * 2.142857f, ay = -0.75f * 2.142857f;
    float sy = -y / 20.0f - ay * 20.0f / 2.0f;
    float sx = sign * 640.0f / 21.0f;
    unsigned t = 0;
    do {
        x += sx;
        y += sy;
        sy += ay;
        point += sign * back;
        ++t;
    } while (y > 0 && t < 120);
    if (y > 0 || x < -285.0f || x > 285.0f || point < -285.0f || point > 285.0f)
        return rr_unknown("Hyper Grav (H) assist entry leaves the selected interior-screen scenario");
    *x_out = x;
    *point_out = point;
    return RS_OK;
}

RrStatus rr_grav_setup(RrMachine *m, const RrRunOpts *opts, const char *entry)
{
    (void)entry;
    RrGrav *g = calc_arena_alloc(m->arena, sizeof *g);
    m->grav = g;
    g->assist = opts->assist_init != NULL;
    g->level = g->assist ? 1 : (int)opts->level;
    g->f.present = true;
    g->f.assist = g->assist;
    g->f.level = g->level;
    g->f.hit_tick = g->f.hit_magnet = g->f.capture_tick = g->f.capture_magnet = g->f.release_tick = -1;
    g->f.flags_clear_tick = g->f.fighter_end = g->f.last_tick = -1;
    for (int i = 0; i < RR_GRAV_MAGNETS; i++) g->f.spawn_tick[i] = g->f.end_tick[i] = g->f.free_tick[i] = -1;
    g->f.eye_ok = true;
    g->mag[0].r1 = g->mag[1].r1 = g->mag[2].r1 = g->mag[3].r1 = -1;
    RrStatus st = grav_load_rival_data(m, g);
    if (st == RS_OK) st = grav_load_grips(g);
    if (st != RS_OK) return st;
    float sign = opts->facing ? 1.0f : -1.0f;
    g->rival = grav_new_ryu(m, "grav_rival", 1, opts->facing ^ 1);
    float fighter_x = 0.0f, rival_x = 0.0f, point_x = 0.0f;
    if (g->assist) {
        st = grav_assist_entrance(m, opts, &fighter_x, &point_x);
        if (st != RS_OK) return st;
        rival_x = 80.0f * sign;
        g->partner = grav_new_ryu(m, "grav_point", 0, opts->facing);
        gput(g->partner, "vital_new", 100);
        st = grav_place(m, g->partner, point_x);
        if (st != RS_OK) return st;
    } else {
        fighter_x = (opts->facing ? -128.0f : 128.0f) * 1.6666666f;
        rival_x = -fighter_x;
    }
    st = grav_place(m, g->rival, rival_x);
    if (st == RS_OK) st = grav_place(m, m->fighter, fighter_x);
    if (st != RS_OK) return st;
    calc_map_set(m->fighter->fields, calc_sym("target_w"), routine_run_val_work(g->rival));
    g->f.rival_x0 = rival_x;
    g->f.rival_x1 = rival_x;
    return RS_OK;
}

int rr_grav_level(const RrMachine *m) { return m->grav ? m->grav->level : -1; }

void rr_grav_result(const RrMachine *m, RrGravFacts *out)
{
    RrGrav *g = m->grav;
    if (!g) return;
    *out = g->f;
    float x;
    if (gfloat((RrMachine *)m, g->rival, "pos.x", &x)) out->rival_x1 = x;
}

/* ---- the tracked camera (src/scr.c scr_x_normal, scr_x_limit, scr_eye_x_set(0, 8)) ---- */

static RrStatus grav_camera_step(RrMachine *m, RrGrav *g)
{
    float p1, p2;
    RrWork *w1 = g->assist ? g->partner : m->fighter;
    if (!gfloat(m, w1, "pos.x", &p1) || !gfloat(m, g->rival, "pos.x", &p2))
        return rr_unknown("Hyper Grav camera needs both tracked positions");
    float goal = g->goal;
    float d1 = fabsf(p1 - goal) - 200.0f, d2 = fabsf(p2 - goal) - 200.0f;
    if (d1 < 0.0f) d1 = 0.0f;
    if (d2 < 0.0f) d2 = 0.0f;
    if (fabsf(p1 - p2) > 400.0f) goal = (p1 + p2) / 2.0f;
    else if (d1 >= d2 && d1 > 0.0f) goal += p1 > goal ? d1 : -d1;
    else if (d2 > 0.0f) goal += p2 > goal ? d2 : -d2;
    if (goal + 320.0f > 1280.0f) goal = 1280.0f - 320.0f;
    if (-1280.0f > goal - 320.0f) goal = -1280.0f + 320.0f;
    g->goal = goal;
    g->eye = g->eye + (goal - g->eye) / 8.0f;
    return RS_OK;
}

/* o_sub1.c:121-135 at unit scale: the magnet's 32 by 32 body against the camera, as rrx_screen_visibility does for the
 * shots with a reviewed size. Uses the eye of the end of the previous pass (the camera runs after the shot lists). */
static RrStatus grav_in_x(RrMachine *m, RrWork *mg, CalcVal *out)
{
    RrGrav *g = m->grav;
    float x, z, s;
    int64_t front, back, dir;
    if (!gfloat(m, mg, "pos.x", &x) || !gfloat(m, mg, "pos.z", &z) || !gfloat(m, mg, "scale.x", &s) || z != 0.0f ||
        s != 1.0f || !gint(mg, "size_front", &front) || !gint(mg, "size_back", &back) || front != 32 || back != 32 ||
        !gint(mg, "disp_dir", &dir) || (dir != 0 && dir != 1) || !(x > -30000.0f && x < 30000.0f))
        return rr_unknown("scr_in_x_ck of a Hyper Grav magnet whose size or position the run does not hold");
    float f = (float)front * s * 1.6666666f, b = (float)back * s * 1.6666666f;
    float sx = x - g->eye + 320.0f;
    uint16_t at = (uint16_t)(int)(sx + 64.0f * 1.6666666f + (dir ? f : b));
    uint16_t limit = (uint16_t)(int)(f + b + 128.0f * 1.6666666f + 640.0f);
    *out = calc_int(at <= limit);
    return RS_OK;
}

/* ---- the engine calls ---- */

static RrStatus c_sp_catch_ck(RrMachine *m, RrWork *mg, CalcVal *out)
{
    RrGrav *g = m->grav;
    int64_t hf, v;
    RrWork *em, *dm;
    *out = calc_int(0);
    if (!gint(mg, "hit_flag", &hf)) return rr_unknown("pl_sp_catch_ck of a magnet whose hit_flag the run does not hold");
    if (!(hf & 0x80)) return RS_OK;
    if (!gwork(mg, "em_w", &em) || em != g->rival)
        return rr_unknown("a Hyper Grav magnet hit a work that is not the scenario opponent");
    if (!gint(em, "work_kind", &v)) return rr_unknown("pl_sp_catch_ck: the opponent's work_kind is unknown");
    if (v) return RS_OK;
    if (hf & (0x01 | 0x10)) return RS_OK;
    if (!gwork(em, "dm_hit_w", &dm)) return rr_unknown("pl_sp_catch_ck: the opponent's dm_hit_w is unknown");
    if (dm != mg) return RS_OK;
    if (!gint(em, "team_no", &v)) return rr_unknown("pl_sp_catch_ck: the opponent's team_no is unknown");
    if (v) return RS_OK;
    if (!gint(em, "pl_stance", &v)) return rr_unknown("pl_sp_catch_ck: the opponent's pl_stance is unknown");
    if (v == 3) return RS_OK;
    if (!gint(em, "vital_new", &v)) return rr_unknown("pl_sp_catch_ck: the opponent's vital_new is unknown");
    if (!v) return RS_OK;
    if (!gint(em, "routine_1", &v)) return rr_unknown("pl_sp_catch_ck: the opponent's routine_1 is unknown");
    if (v != 3) return RS_OK;
    if (!gint(m->fighter, "routine_1", &v)) return rr_unknown("pl_sp_catch_ck: the fighter's routine_1 is unknown");
    if (v == 2 || v == 1) return RS_OK;
    *out = calc_int(1);
    return RS_OK;
}

/* pl_act.c:697-720: only the fields the Hyper Grav routines read later are written; the cosmetic rest is listed in the
 * file header. catch_no is the one the interpreted chain assignment just wrote (193). */
static RrStatus c_ef_catch_set(RrMachine *m, RrWork *mg, RrWork *em)
{
    RrGrav *g = m->grav;
    RrWork *f = m->fighter;
    if (em != g->rival) return rr_unknown("pl_ef_catch_set of a work that is not the scenario opponent");
    gput_work(f, "catch_pair.w", em);
    gput_work(f, "catch_w", em);
    gput_work(mg, "catch_pair.w", em);
    gput_work(mg, "catch_w", em);
    gput_work(em, "catch_pair.w", mg);
    gput_work(em, "catch_w", f);
    gput(f, "catch_flag", 1);
    int64_t no;
    if (gint(f, "catch_no", &no)) gput(em, "catch_no", no);
    gput(em, "routine_1", 2); /* PL_CAUGHT */
    gput(em, "dm_flag", 0);
    gput(em, "catch_type", 0);
    gput(em, "routine_2", 0);
    gput(em, "routine_3", 0);
    gput(em, "hit_stop", 0);
    gput(em, "fly_flag", 0);
    return RS_OK;
}

static const int8_t renda_rnd[32] = {3, -2, -1, 0, -3, -2, -1, -1, -1, 4, 3, -2, 4, 2, -4, 1,
                                     -2, 1, -3, 1, -4, 0, 2, 0, 1, 3, 0, -2, 1, 2, 0, -3};

/* pl_sub.c:1264-1270 with the preview machine's Rnd() of 1. */
static RrStatus c_hold_renda_set(RrMachine *m, RrWork *em, int64_t no)
{
    (void)m;
    int64_t t = no + renda_rnd[1 & 31];
    gput(em, "renda_timer", t <= 0 ? 1 : t);
    return RS_OK;
}

/* pl_sub.c:1294-1302 for a neutral dummy: renda_get() is 0 (no button edge), the fight is running (vs_st < VS_END_WAIT). */
static RrStatus c_hold_renda_ck(RrMachine *m, RrWork *em, CalcVal *out)
{
    (void)m;
    int64_t v, t;
    if (!gint(em, "vital_new", &v)) return rr_unknown("hold_renda_ck: the opponent's vital_new is unknown");
    if (!v) {
        *out = calc_int(1);
        return RS_OK;
    }
    if (!gint(em, "renda_timer", &t)) return rr_unknown("hold_renda_ck: the opponent's renda_timer is unknown");
    *out = calc_int(t > 0 ? 0 : 1);
    return RS_OK;
}

/* pl_dm.c:39-74. The grip is the magnet's own animation row (cg_rival low byte). */
static RrStatus c_catch_pos_set(RrMachine *m, RrWork *mg, RrWork *em)
{
    RrGrav *g = m->grav;
    int64_t grip, dir, wng, wwd;
    float mx, my;
    if (em != g->rival || !is_magnet(mg)) return rr_unknown("catch_pos_set outside the Hyper Grav hold");
    if (!gint(mg, "cg_rival", &grip) || !gint(mg, "disp_dir", &dir) || (dir != 0 && dir != 1) ||
        !gfloat(m, mg, "pos.x", &mx) || !gfloat(m, mg, "pos.y", &my))
        return rr_unknown("catch_pos_set: the magnet's grip row or position is unknown");
    grip &= 255;
    if (grip >= 128) return rr_unknown("catch_pos_set: the magnet's grip row is outside the 128 records");
    const uint8_t *p = g->grips + 8 * grip;
    int64_t gx = routine_run_wrap((uint16_t)(p[0] | p[1] << 8), 16, true);
    int64_t gy = routine_run_wrap((uint16_t)(p[2] | p[3] << 8), 16, true);
    float vx = dir ? mx - (float)gx * 1.6666666f : mx + (float)gx * 1.6666666f;
    float vy = my + (float)gy * 2.142857f;
    if (!gint(em, "wall_ng_timer", &wng) || !gint(em, "wall_wide_timer", &wwd))
        return rr_unknown("catch_pos_set: the opponent's wall timers are unknown");
    if (!wng && !wwd && ((int)vx <= (int)(g->eye - 285.0f) || (int)vx >= (int)(g->eye + 285.0f)))
        return rr_unknown("catch_pos_set holds the opponent against the screen edge (wall push unmodeled)");
    RrStatus st = rrf_fset(m, em, "pos.x", calc_f32(vx));
    if (st == RS_OK) st = rrf_fset(m, em, "pos.y", calc_f32(vy));
    if (st != RS_OK) return st;
    gput(em, "disp_dir", (p[5] & 1) ^ dir);
    gput(em, "catch_grip_old", grip);
    return RS_OK;
}

/* pls2c_01_ground (src/pls2c_01.c:138-158): the magnet's ground sprite plays the short animation 27:4. */
static RrStatus c_sprite(RrMachine *m, bool set, const CalcVal *args, size_t n, CalcVal *out)
{
    if (n != (set ? 3u : 1u) || args[0].kind != CV_WORK || !args[0].u.work->fx || !args[0].u.work->fx->linked ||
        !is_sprite(args[0].u.work))
        return rr_unknown("Hyper Grav ground sprite requires a live effect");
    RrWork *ew = args[0].u.work;
    CalcVal owner = routine_run_work_get(ew, calc_sym("master_w"));
    if (owner.kind != CV_WORK || !is_magnet(owner.u.work) ||
        !routine_run_val_eq(routine_run_work_get(owner.u.work, calc_sym("master_w")), routine_run_val_work(m->fighter)))
        return rr_unknown("Hyper Grav ground sprite owner is not its magnet");
    if (set) {
        int64_t idx;
        if (args[1].kind != CV_INT || args[1].u.i != 27 || args[2].kind != CV_INT || args[2].u.i != 4 ||
            !frame_data_map_get(&m->data->start, frame_data_ga_key(27, 4), &idx) || idx < 0 ||
            (size_t)idx >= m->data->rows.n || !m->data->rows.v[idx].is_ef)
            return rr_unknown("Hyper Grav ground sprite requires group 27:4 short rows");
        size_t saved = m->states.n;
        RrStatus st = rr_char_set(m, ew, 27, 4, 0);
        m->states.n = saved;
        *out = calc_none();
        return st;
    }
    if (ew->cur < 0 || (size_t)ew->cur >= m->data->rows.n || !m->data->rows.v[ew->cur].is_ef)
        return rr_unknown("Hyper Grav ground sprite has no short animation row");
    int64_t end;
    RrStatus st = rr_char_move(m, ew, &end);
    if (st == RS_OK) *out = calc_int(end);
    return st;
}

RrStatus rr_grav_call(RrMachine *m, CalcSym name, const CalcVal *args, size_t n, CalcVal *out, bool *handled)
{
    RrGrav *g = m->grav;
    *handled = false;
    if (!g) return RS_OK;
    if (!strcmp(name, "pl_sp_catch_ck") && n == 1 && args[0].kind == CV_WORK && is_magnet(args[0].u.work)) {
        *handled = true;
        return c_sp_catch_ck(m, args[0].u.work, out);
    }
    if (!strcmp(name, "pl_ef_catch_set") && n == 2 && args[0].kind == CV_WORK && is_magnet(args[0].u.work) &&
        args[1].kind == CV_WORK) {
        *handled = true;
        *out = calc_none();
        return c_ef_catch_set(m, args[0].u.work, args[1].u.work);
    }
    if (!strcmp(name, "hold_renda_set") && n == 2 && args[0].kind == CV_WORK && args[0].u.work == g->rival &&
        args[1].kind == CV_INT && m->cur_func && !strcmp(m->cur_func, "shl2c_03_fly")) {
        *handled = true;
        *out = calc_none();
        return c_hold_renda_set(m, args[0].u.work, args[1].u.i);
    }
    if (!strcmp(name, "hold_renda_ck") && n == 1 && args[0].kind == CV_WORK && args[0].u.work == g->rival &&
        m->cur_func && !strcmp(m->cur_func, "shl2c_03_hold")) {
        *handled = true;
        return c_hold_renda_ck(m, args[0].u.work, out);
    }
    if (!strcmp(name, "catch_pos_set") && n == 2 && args[0].kind == CV_WORK && is_magnet(args[0].u.work) &&
        args[1].kind == CV_WORK) {
        *handled = true;
        *out = calc_none();
        return c_catch_pos_set(m, args[0].u.work, args[1].u.work);
    }
    if (!strcmp(name, "scr_in_x_ck") && n == 1 && args[0].kind == CV_WORK && is_magnet(args[0].u.work)) {
        *handled = true;
        return grav_in_x(m, args[0].u.work, out);
    }
    if (m->cur_func && !strcmp(m->cur_func, "pls2c_01_ground") &&
        (!strcmp(name, "ef_char_set") || !strcmp(name, "ef_char_move"))) {
        *handled = true;
        return c_sprite(m, !strcmp(name, "ef_char_set"), args, n, out);
    }
    return RS_OK;
}

RrStatus rr_grav_team_point(RrMachine *m, const CalcVal *side, CalcVal *out)
{
    RrGrav *g = m->grav;
    if (!g || side->kind != CV_INT || side->u.i != 0)
        return rr_unknown("vs_sys_work.team_w of a side the Hyper Grav scenario does not hold");
    *out = routine_run_val_work(g->assist ? g->partner : m->fighter);
    return RS_OK;
}

RrStatus rr_grav_engine_read(RrMachine *m, RrWork *w, CalcSym name, CalcVal *out, bool *handled)
{
    RrGrav *g = m->grav;
    *handled = false;
    if (!g) return RS_OK;
    if (w == m->fighter && !strcmp(name, "target_w")) {
        *out = routine_run_val_work(g->rival);
        *handled = true;
    } else if (is_magnet(w) && !strcmp(name, "hit_flag")) {
        *out = calc_set_has(w->poisoned, name) ? calc_none() : routine_run_work_get(w, name);
        *handled = true;
    } else if (w == g->rival && (!strcmp(name, "hit_flag") || !strcmp(name, "hit_box_no"))) {
        /* The opponent re-registers every pass before the shot lists run, so hit_box_no reads 0 at the magnets'
         * turn; a hit the hit pass makes is consumed (pl_hit_ck) by the end of the same pass. */
        *out = !strcmp(name, "hit_box_no") ? calc_int(0) : routine_run_work_get(w, name);
        *handled = true;
    }
    return RS_OK;
}

/* ---- the frame hook ---- */

static RrStatus grav_lost(RrMachine *m, RrxFx *fx)
{
    static const char *stems[] = {"shl2c_03", "pls2c_01"};
    (void)m;
    for (size_t i = 0; i < 2; i++) {
        if (!calc_set_has(fx->lost, calc_sym(stems[i]))) continue;
        for (size_t k = code_timing_unknown_log.n; k > 0; k--) {
            const CtLogLine *l = &code_timing_unknown_log.v[k - 1];
            if (!strcmp(l->name, stems[i])) return rr_unknown("Hyper Grav %s: %s", stems[i], l->text);
        }
        return rr_unknown("Hyper Grav effect %s was lost", stems[i]);
    }
    return RS_OK;
}

/* The nearest attack/body pair of two poses, replicating routine_run_contact.c overlap(): x clearance (positive is a
 * miss), whether that pair overlaps vertically, and whether any pair overlaps in both axes. */
static RrStatus grav_clearance(RrMachine *m, RrWork *a, RrWork *b, int64_t af, int64_t bf, float *clearance,
                               bool *y_overlap, bool *any)
{
    RrGrav *g = m->grav;
    float ax, ay, asx, asy, bx, by, bsx, bsy;
    int64_t adir, bdir;
    if (!gfloat(m, a, "pos.x", &ax) || !gfloat(m, a, "pos.y", &ay) || !gfloat(m, a, "scale.x", &asx) ||
        !gfloat(m, a, "scale.y", &asy) || !gfloat(m, b, "pos.x", &bx) || !gfloat(m, b, "pos.y", &by) ||
        !gfloat(m, b, "scale.x", &bsx) || !gfloat(m, b, "scale.y", &bsy) || !gint(a, "disp_dir", &adir) ||
        !gint(b, "disp_dir", &bdir) || (adir != 0 && adir != 1) || (bdir != 0 && bdir != 1))
        return rr_unknown("Hyper Grav contact pose unknown");
    const FrameBox *ab = &m->data->frame_boxes.v[af], *db = &g->rd->frame_boxes.v[bf];
    int64_t attacks[] = {ab->atck_box & 0x1fff, routine_run_wrap(ab->atck_box2, 16, true) > 0 ? ab->atck_box2 & 0x1fff : 0};
    int64_t bodies[] = {db->body_box0 & 0x1fff, db->body_box1 & 0x1fff, db->body_box2 & 0x1fff, db->body_box3 & 0x1fff};
    float best = INFINITY;
    *y_overlap = false;
    *any = false;
    for (size_t i = 0; i < 2; i++) {
        if (!attacks[i]) continue;
        if ((uint64_t)attacks[i] >= m->data->hit_boxes.n) return rr_unknown("Hyper Grav attack box out of bounds");
        const HitBox *h = &m->data->hit_boxes.v[attacks[i]];
        for (size_t j = 0; j < 4; j++) {
            if (!bodies[j]) continue;
            if ((uint64_t)bodies[j] >= g->rd->hit_boxes.n) return rr_unknown("Hyper Grav body box out of bounds");
            const HitBox *d = &g->rd->hit_boxes.v[bodies[j]];
            float d0 = (float)routine_run_wrap(h->x, 16, true) * asx * 1.6666666f;
            float d1 = (float)routine_run_wrap(d->x, 16, true) * bsx * 1.6666666f;
            if (adir) d0 = -d0;
            if (bdir) d1 = -d1;
            d0 += ax;
            d1 += bx;
            float dx = fabsf(d0 - d1);
            float bw = (float)routine_run_wrap(d->w, 16, true) * bsx * 1.6666666f;
            float sum = bw + (float)routine_run_wrap(h->w, 16, true) * asx * 1.6666666f;
            float yd = fabsf((-((float)routine_run_wrap(h->y, 16, true) * asy * 2.142857f) + ay) -
                             (-((float)routine_run_wrap(d->y, 16, true) * bsy * 2.142857f) + by));
            float bh = (float)routine_run_wrap(d->h, 16, true) * bsy * 2.142857f;
            bool yov = bh != 0.0f && bh + (float)routine_run_wrap(h->h, 16, true) * asy * 2.142857f > yd;
            bool xov = bw != 0.0f && sum > dx;
            /* A pair that overlaps on both axes is the one reported; otherwise the pair nearest in x. */
            if (xov && yov && !*any) {
                *any = true;
                best = dx - sum;
                *y_overlap = yov;
            } else if (!*any && dx - sum < best) {
                best = dx - sum;
                *y_overlap = yov;
            }
        }
    }
    *clearance = best;
    return RS_OK;
}

/* The fighter has no attack box of its own while the magnets fly; if one ever appears it must miss the opponent. */
static RrStatus grav_fighter_contact(RrMachine *m, RrGrav *g)
{
    RrWork *f = m->fighter;
    if (f->cur < 0 || (uint64_t)f->cur >= m->data->rows.n) return RS_OK;
    const CGFrame *r = &m->data->rows.v[f->cur];
    if (!(r->atck & 0x80) || r->box < 0 || (uint64_t)r->box >= m->data->frame_boxes.n) return RS_OK;
    const FrameBox *b = &m->data->frame_boxes.v[r->box];
    if (!(b->atck_box & 0x1fff) && routine_run_wrap(b->atck_box2, 16, true) <= 0) return RS_OK;
    RrContact c;
    RrStatus st = rr_contact_boxes(m, f, g->rival, m->data, r->box, g->rd, g->rbox, &c);
    if (st != RS_OK) return st;
    if (c.body_kind) return rr_unknown("Hyper Grav: the fighter's own attack box overlaps the opponent at tick %d", m->tick);
    return RS_OK;
}

static RrStatus grav_hit_pass(RrMachine *m, RrGrav *g, const RrxWorkVec *alive)
{
    int32_t t = m->tick;
    for (size_t i = alive->n; i-- > 0;) {
        RrWork *w = alive->v[i];
        int64_t af, hf, rdm, type, atck_no;
        if (!is_magnet(w) || !w->fx->in_hit_list) continue;
        if (!gint(w, "atck_flag", &af) || !gint(w, "hit_flag", &hf) || !gint(g->rival, "dm_flag", &rdm) ||
            !gint(w, "type", &type) || type < 0 || type > 3)
            return rr_unknown("Hyper Grav hit pass: the magnet's or the opponent's hit flags are unknown");
        if (!af || hf || !rdm) continue;
        if (w->cur < 0 || (uint64_t)w->cur >= m->data->rows.n)
            return rr_unknown("Hyper Grav hit pass: the magnet's animation row is unknown");
        int64_t af_box = m->data->rows.v[w->cur].box;
        if (af_box < 0 || (uint64_t)af_box >= m->data->frame_boxes.n)
            return rr_unknown("Hyper Grav hit pass: the magnet's frame box is unknown");
        RrContact c;
        RrStatus st = rr_contact_boxes(m, w, g->rival, m->data, af_box, g->rd, g->rbox, &c);
        if (st != RS_OK) return st;
        float clr = 0.0f;
        bool yov = false, any = false;
        st = grav_clearance(m, w, g->rival, af_box, g->rbox, &clr, &yov, &any);
        if (st != RS_OK) return st;
        if (any != (c.body_kind != 0))
            return rr_unknown("Hyper Grav hit pass: the clearance helper disagrees with the contact test");
        if (g->f.check_n < RR_GRAV_CHECK_MAX) {
            RrGravCheck *k = &g->f.check[g->f.check_n];
            k->tick = t;
            k->magnet = (int32_t)type;
            k->hit = c.body_kind != 0;
            k->y_overlap = yov;
            k->clearance = clr;
            gfloat(m, w, "pos.x", &k->x_magnet);
            gfloat(m, w, "pos.y", &k->y_magnet);
        }
        g->f.check_n++;
        if (!c.body_kind) continue;
        /* hit_set (hit.c) and pl_hit_ck -> pl_damage (pl_dmg.c). The first overlapping magnet in reverse registration
         * order wins; the opponent's hit_box_no then blocks the rest of the pass. */
        if (!gint(w, "atck_no", &atck_no)) return rr_unknown("Hyper Grav hit: the magnet's atck_no is unknown");
        const HitData *hd = frame_data_hit(m->data, atck_no & 0x7f);
        if (!hd) return rr_unknown("Hyper Grav hit: attack %d has no hit data", (int)(atck_no & 0x7f));
        if (hd->hit_stop != 0) return rr_unknown("Hyper Grav hit: hit data %d has a hit stop the run does not model", (int)(atck_no & 0x7f));
        if (hd->damage < 0 || hd->damage >= 144) return rr_unknown("Hyper Grav hit: the damage would not leave the opponent alive");
        gput(w, "hit_flag", -128); /* (dm_flag & HIT_PL_ONLY) | HR_HIT, as a Sint8 */
        gput_work(w, "em_w", g->rival);
        gput_work(g->rival, "dm_hit_w", w);
        gput(g->rival, "routine_1", 3); /* PL_DAMAGE */
        gput(g->rival, "vital_new", 144 - hd->damage);
        g->f.hit_tick = t;
        g->f.hit_magnet = (int32_t)type;
        return RS_OK;
    }
    return RS_OK;
}

static void grav_observe(RrMachine *m, RrGrav *g, const RrxWorkVec *alive)
{
    int32_t t = m->tick;
    bool now[RR_GRAV_MAGNETS] = {false, false, false, false};
    for (size_t i = 0; i < alive->n; i++) {
        RrWork *w = alive->v[i];
        int64_t type, r0, r1, t1;
        if (!is_magnet(w) || !gint(w, "type", &type) || type < 0 || type > 3) continue;
        GravMag *mg = &g->mag[type];
        if (!mg->seen) {
            int64_t lv;
            mg->seen = true;
            mg->w = w;
            g->f.spawn_tick[type] = t;
            /* the strength the thrown magnets actually carry (shl2c_03_main copies pl_w->atck_level) */
            if (gint(w, "atck_level", &lv)) g->f.level = (int32_t)lv;
        }
        now[type] = true;
        if (w->fx->in_hit_list) {
            if (g->f.reg_n[type] < RR_GRAV_REG_MAX) g->f.reg_tick[type][g->f.reg_n[type]] = t;
            g->f.reg_n[type]++;
        }
        if (!gint(w, "routine_0", &r0) || !gint(w, "routine_1", &r1)) continue;
        if (r0 == 2 && g->f.end_tick[type] < 0) {
            g->f.end_tick[type] = t;
            if (r1 == 3 && g->f.release_tick < 0) g->f.release_tick = t;
        }
        if (mg->r1 == 1 && r1 == 2 && g->f.capture_tick < 0) {
            g->f.capture_tick = t;
            g->f.capture_magnet = (int32_t)type;
        } else if (r1 == 2 && gint(w, "timer1", &t1) && t1 == 4) {
            if (g->f.refresh_n < RR_GRAV_REFRESH_MAX) g->f.refresh_tick[g->f.refresh_n] = t;
            g->f.refresh_n++;
        }
        mg->r1 = r1;
    }
    for (int i = 0; i < RR_GRAV_MAGNETS; i++)
        if (g->mag[i].seen && !g->mag[i].freed && !now[i]) {
            g->mag[i].freed = true;
            g->f.free_tick[i] = t;
        }
    CalcVal flags;
    if (g->f.flags_clear_tick < 0 && calc_map_get(m->fighter->local, calc_sym("magnet_flag"), &flags) &&
        routine_run_val_eq(flags, calc_int(0)) && g->mag[0].seen)
        g->f.flags_clear_tick = t;
}

RrStatus rr_grav_frame(RrMachine *m, RrxFx *fx, bool stopped)
{
    RrGrav *g = m->grav;
    if (!g || stopped) return RS_OK;
    RrStatus st = grav_lost(m, fx);
    if (st != RS_OK) return st;
    RrxWorkVec alive = {0};
    rrx_alive(fx, &alive);
    g->f.last_tick = m->tick;
    st = grav_fighter_contact(m, g);
    if (st == RS_OK) {
        grav_observe(m, g, &alive);
    }
    if (st == RS_OK) st = grav_hit_pass(m, g, &alive);
    if (st == RS_OK) st = grav_camera_step(m, g);
    VEC_FREE(&alive);
    return st;
}

/* ---- the tail ---- */

static bool grav_live(RrxFx *fx)
{
    RrxWorkVec alive = {0};
    bool live = false;
    rrx_alive(fx, &alive);
    for (size_t i = 0; i < alive.n; i++)
        if (is_magnet(alive.v[i]) || is_sprite(alive.v[i])) live = true;
    VEC_FREE(&alive);
    return live;
}

RrStatus rr_grav_tail(RrMachine *m, int32_t end, int32_t limit)
{
    RrGrav *g = m->grav;
    RrxFx *fx = m->fx;
    if (!g) return RS_OK;
    if (!fx) return rr_unknown("Hyper Grav needs the effect engine");
    g->f.fighter_end = end;
    RrStatus st = grav_lost(m, fx);
    if (st != RS_OK) return st;
    int32_t t = end;
    while (grav_live(fx)) {
        if (t > limit) return rr_unknown("Hyper Grav effects are still live at the run limit");
        m->tick = t;
        st = rrx_after_fighter(m, t);
        if (st != RS_OK) return st;
        t++;
    }
    m->tick = end;
    st = grav_lost(m, fx);
    if (st != RS_OK) return st;
    CalcVal flags;
    if (!calc_map_get(m->fighter->local, calc_sym("magnet_flag"), &flags) || !routine_run_val_eq(flags, calc_int(0)))
        return rr_unknown("Hyper Grav did not clear all magnet flags with modeled effects");
    size_t sprites = 0;
    for (size_t i = 0; i < fx->spawned.n; i++) {
        const RrxSpawned *r = &fx->spawned.v[i];
        if (r->stem == calc_sym("pls2c_01") && r->exact && r->has_shot_type && r->shot_type == 2) sprites++;
    }
    if (sprites != 4) return rr_unknown("Hyper Grav requires four magnet ground sprites");
    for (int i = 0; i < RR_GRAV_MAGNETS; i++)
        if (!g->mag[i].seen || !g->mag[i].freed)
            return rr_unknown("Hyper Grav magnet %d was not seen to spawn and be freed", i);
    return RS_OK;
}
