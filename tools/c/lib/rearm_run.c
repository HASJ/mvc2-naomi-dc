#include "rearm.h"

#include <string.h>

#define ATR_BACK_POS 0x0010 /* include/pl_work.h */

typedef struct {
    RrHitRec hit;
    size_t order;
} OrderedReset;

static int compare_resets(const void *a, const void *b)
{
    const OrderedReset *x = a, *y = b;
    if (x->hit.tick != y->hit.tick) return (x->hit.tick > y->hit.tick) - (x->hit.tick < y->hit.tick);
    return (x->order > y->order) - (x->order < y->order);
}

static RearmRunFighterHitsFn run_fighter_hits_override;
static RearmRunAdvantageFn run_advantage_override;
static RearmRunOtherHitsFn run_other_hits_override;

void rearm_set_run_fighter_hits_override(RearmRunFighterHitsFn fn) { run_fighter_hits_override = fn; }
void rearm_set_run_advantage_override(RearmRunAdvantageFn fn) { run_advantage_override = fn; }
void rearm_set_run_other_hits_override(RearmRunOtherHitsFn fn) { run_other_hits_override = fn; }

bool rearm_run_fighter_hits(const RrIntVec *active, const RrHitRecVec *resets, RrOptInt first_atck,
                            RrHitRecVec *out)
{
    if (run_fighter_hits_override) return run_fighter_hits_override(active, resets, first_atck, out);
    *out = (RrHitRecVec){0};
    if (!active->n) return false;

    OrderedReset *ordered = NULL;
    if (resets->n) {
        ordered = util_xmalloc(resets->n * sizeof *ordered);
        for (size_t i = 0; i < resets->n; i++) ordered[i] = (OrderedReset){resets->v[i], i};
        qsort(ordered, resets->n, sizeof *ordered, compare_resets);
    }
    if (!resets->n || active->v[0] < ordered[0].hit.tick) {
        RrHitRec first = {active->v[0], first_atck};
        VEC_PUSH(out, first);
    }
    for (size_t i = 0; i < resets->n; i++) {
        const RrHitRec *reset = &ordered[i].hit;
        int64_t stop = i + 1 < resets->n ? (int64_t)ordered[i + 1].hit.tick - 1 : active->v[active->n - 1];
        for (size_t j = 0; j < active->n; j++) {
            int32_t tick = active->v[j];
            if (tick < reset->tick || tick > stop) continue;
            RrHitRec hit = {tick, reset->atck_no};
            VEC_PUSH(out, hit);
            break;
        }
    }
    free(ordered);
    return true;
}

bool rearm_run_moves(const RrMovedVec *moved, int32_t first, int32_t last)
{
    for (size_t i = 0; i < moved->n; i++) {
        const RrMoved *move = &moved->v[i];
        if (move->tick && (move->tick <= first || move->tick > last)) continue;
        if (!strcmp(move->kind, "speed") || !strcmp(move->kind, "set") || !strcmp(move->kind, "main")) return true;
    }
    return false;
}

bool rearm_run_pushes_by_place(const RrHitRecVec *hits, const RrHitRecVec *resets, const RrOptIntVec *attrs)
{
    for (size_t i = 0; i < hits->n; i++) {
        size_t latest = resets->n;
        for (size_t k = 0; k < resets->n; k++) {
            int32_t tick = resets->v[k].tick;
            if (tick > hits->v[i].tick) continue;
            if (latest == resets->n || tick >= resets->v[latest].tick) latest = k;
        }
        if (latest == resets->n || latest >= attrs->n || !attrs->v[latest].known ||
            !(attrs->v[latest].v & ATR_BACK_POS)) return false;
    }
    return true;
}

static bool is_uncounted(const RrRoutineRun *run, int32_t tick)
{
    for (size_t i = 0; i < run->uncounted.n; i++) {
        if (run->uncounted.v[i] == tick) return true;
    }
    return false;
}

static RrStatus run_hits(const FdPlDatCharData *data, const RrRoutineRun *run, const FdTiming *timing,
                         RrOptInt atck_no, RrHitRecVec *hits)
{
    *hits = (RrHitRecVec){0};
    if (!run || !timing || !frame_data_timing_is_attack(timing) || !atck_no.known) return RS_OK;
    if (timing->projectile) {
        if (!run->has_shot_hits) return RS_OK;
        for (size_t i = 0; i < run->shot_hits.n; i++) {
            if (is_uncounted(run, run->shot_hits.v[i].tick)) return RS_OK;
        }
        for (size_t i = 0; i < run->shot_hits.n; i++) VEC_PUSH(hits, run->shot_hits.v[i]);
        return RS_OK;
    }

    RrIntVec active = {0};
    for (size_t i = 0; i < run->ticks.n; i++) {
        const RrRunTick *tick = &run->ticks.v[i];
        if (is_uncounted(run, tick->tick)) continue;
        int64_t row = tick->row;
        if (row < 0) row += (int64_t)data->rows.n; /* Python permits negative indexes in data.rows. */
        if (row < 0 || (uint64_t)row >= data->rows.n) {
            VEC_FREE(&active);
            return rr_internal("IndexError", "list index out of range");
        }
        if (frame_data_frame_is_active(&data->rows.v[row], data->frame_boxes.v, data->frame_boxes.n, false))
            VEC_PUSH(&active, tick->tick);
    }
    rearm_run_fighter_hits(&active, &run->resets, atck_no, hits);
    VEC_FREE(&active);
    return RS_OK;
}

static void log_run_error(const char *name)
{
    if (routine_run_err.cls && routine_run_err.why) {
        StrBuf msg;
        sb_init(&msg);
        char *why = code_timing_py_repr_str(routine_run_err.why);
        sb_printf(&msg, "internal: %s(%s)", routine_run_err.cls, why);
        rearm_log(name, msg.s);
        free(why);
        sb_free(&msg);
    }
    routine_run_err_clear();
}

static RearmHitRows hit_rows(const FdPlDatCharData *data, const RrHitRecVec *hits)
{
    RearmHitRows rows = {0};
    for (size_t i = 0; i < hits->n; i++) {
        RrOptInt atck = hits->v[i].atck_no;
        const HitData *hit = atck.known ? frame_data_hit(data, atck.v) : NULL;
        if (!hit) {
            VEC_FREE(&rows);
            break;
        }
        VEC_PUSH(&rows, hit);
    }
    return rows;
}

RearmHitRows rearm_run_other_hits(const FdPlDatCharData *data, const RrRoutineRun *run, const FdTiming *timing,
                                 RrOptInt atck_no)
{
    RrHitRecVec hits;
    if (run_other_hits_override) return run_other_hits_override(data, run, timing, atck_no);
    if (run_hits(data, run, timing, atck_no, &hits) != RS_OK) {
        log_run_error("run_other_hits");
        return (RearmHitRows){0};
    }
    RearmHitRows rows = hit_rows(data, &hits);
    VEC_FREE(&hits);
    return rows;
}

static bool run_advantage(const FdPlDatCharData *data, const RrRoutineRun *run, const FdTiming *timing,
                          const RrHitRecVec *hits, const FdI64Map *ref_damage, const ShotHit *shot,
                          FdAdvantage *out)
{
    if (!hits->n) return false;
    int32_t first = hits->v[0].tick, last = hits->v[hits->n - 1].tick;
    if (!timing->projectile) {
        if (hits->n < 2 || last <= first) return false;
        if (rearm_run_moves(&run->moved, first, last)) {
            rearm_log("run_advantage", "the fighter moves by a speed between its first and last hit");
            return false;
        }
        RrHitRecVec earlier = *hits;
        earlier.n--;
        if (!rearm_run_pushes_by_place(&earlier, &run->resets, &run->reset_attrs)) {
            rearm_log("run_advantage", "a guarded hit before the last slides the defender by its facing");
            return false;
        }
    }
    RearmHitRows rows = hit_rows(data, hits);
    if (!rows.n) return false;

    int64_t counted = last;
    for (size_t i = 0; i < run->uncounted.n; i++) counted -= run->uncounted.v[i] < last;
    FdShotHit model = {0};
    if (shot) {
        model.owner_stop = shot->owner_stop;
        if (!timing->projectile) {
            model.has_lag = shot->has_lag;
            model.lag = shot->lag;
            model.has_rearm_hits = shot->has_rearm_hits;
            model.rearm_hits = shot->rearm_hits;
            model.has_rearm_period = shot->has_rearm_period;
            model.rearm_period = shot->rearm_period;
            model.rearm_pre_dec = shot->rearm_pre_dec;
        }
    }
    frame_data_compute_advantage(timing, rows.v[rows.n - 1], ref_damage, counted, false, 0,
                                 rows.v, rows.n - 1, shot ? &model : NULL, true, out);
    VEC_FREE(&rows);
    return true;
}

bool rearm_run_advantage(const FdPlDatCharData *data, const RrRoutineRun *run, const FdTiming *timing,
                         RrOptInt atck_no, const FdI64Map *ref_damage, const ShotHit *shot, FdAdvantage *out)
{
    RrHitRecVec hits;
    if (run_advantage_override) return run_advantage_override(data, run, timing, atck_no, ref_damage, shot, out);
    if (run_hits(data, run, timing, atck_no, &hits) != RS_OK) {
        log_run_error("run_advantage");
        return false;
    }
    bool found = run_advantage(data, run, timing, &hits, ref_damage, shot, out);
    VEC_FREE(&hits);
    return found;
}
