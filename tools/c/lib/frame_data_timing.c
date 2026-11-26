/* frame_data_timing: TimingResult, compute_sequence_timing, _first_tick_spent, _shifted, move_chain, invuln_spans,
 * invuln_label and damage_durations of tools/move_editor/frame_data.py. See frame_data.h. */
#include <stdlib.h>
#include <string.h>

#include "constants.h"
#include "frame_data.h"
#include "util.h"

void frame_data_timing_init(FdTiming *t)
{
    memset(t, 0, sizeof *t);
    t->chain_note = util_xstrdup("");
    t->flash_cite = util_xstrdup("");
    t->hit_row = -1;
    t->image_ofs = -1;
}

void frame_data_timing_free(FdTiming *t)
{
    free(t->chain_note);
    free(t->flash_cite);
    VEC_FREE(&t->rows);
    memset(t, 0, sizeof *t);
}

void frame_data_timing_copy(FdTiming *dst, const FdTiming *src)
{
    *dst = *src;
    dst->chain_note = util_xstrdup(src->chain_note);
    dst->flash_cite = util_xstrdup(src->flash_cite);
    dst->rows.v = NULL;
    dst->rows.n = dst->rows.cap = 0;
    for (size_t i = 0; i < src->rows.n; i++) VEC_PUSH(&dst->rows, src->rows.v[i]);
}

bool frame_data_timing_is_attack(const FdTiming *t)
{
    return t->has_startup;
}

int64_t frame_data_timing_remaining(const FdTiming *t)
{
    return t->hit_tick ? util_add(util_sub(t->total, t->hit_tick), 1) : 0;
}

typedef struct {
    size_t i;
    int64_t tick, dur;
} FdActive;

void frame_data_compute_sequence_timing(const CGFrame *frames, size_t n_frames, const FrameBox *frame_boxes, size_t n_boxes,
                                        int64_t hold_dur, bool count_atk_flag, FdTiming *out)
{
    VEC(FdActive) act = {0};
    VEC(size_t) holds = {0};
    int64_t tick = 1;
    bool seen_active = false;
    size_t runs, run_start_i, first_i, last_i;
    int64_t run_start;
    frame_data_timing_init(out);
    out->frame_count = (int64_t)n_frames;
    for (size_t i = 0; i < n_frames; i++) {
        FdRow r;
        r.ticks = frame_data_frame_duration(&frames[i], hold_dur, NULL);
        r.prm = frames[i].prm;
        r.end = frames[i].end;
        VEC_PUSH(&out->rows, r);
    }
    for (size_t i = 0; i < n_frames; i++) {
        const CGFrame *fr = &frames[i];
        bool hold;
        int64_t dur = frame_data_frame_duration(fr, hold_dur, &hold);
        if (dur == 0) continue;
        if (frame_data_frame_is_active(fr, frame_boxes, n_boxes, count_atk_flag)) {
            FdActive a;
            seen_active = true;
            a.i = i;
            a.tick = tick;
            a.dur = dur;
            VEC_PUSH(&act, a);
        } else if (seen_active || (fr->atck & CONST_ATE)) {
            out->recovery_legacy = util_add(out->recovery_legacy, dur);
        }
        if (hold) VEC_PUSH(&holds, i);
        tick = util_add(tick, dur);
    }
    out->total = tick - 1;
    out->has_hold = holds.n > 0;
    if (act.n) {
        int64_t hits = 0;
        out->has_startup = true;
        out->startup = act.v[0].tick;
        last_i = act.v[act.n - 1].i;
        out->last_active_end = util_sub(util_add(act.v[act.n - 1].tick, act.v[act.n - 1].dur), 1);
        out->active = util_add(util_sub(out->last_active_end, out->startup), 1);
        for (size_t k = 0; k < act.n; k++) hits = util_add(hits, act.v[k].dur);
        out->active_hits = hits;
        out->active_gaps = util_sub(out->active, hits);
        out->recovery = util_sub(out->total, out->last_active_end);
        runs = 1;
        run_start = act.v[0].tick;
        run_start_i = act.v[0].i;
        for (size_t k = 1; k < act.n; k++) {
            if (act.v[k].tick != util_add(act.v[k - 1].tick, act.v[k - 1].dur)) {
                runs++;
                run_start = act.v[k].tick;
                run_start_i = act.v[k].i;
            }
        }
        out->run_count = (int64_t)runs;
        out->hit_tick = run_start;
        out->hit_row = (int64_t)run_start_i;
        first_i = act.v[0].i;
        for (size_t k = 0; k < holds.n; k++) {
            if (holds.v[k] < first_i) out->hold_before_active = true;
            if (holds.v[k] > last_i) out->hold_after_active = true;
        }
    }
    VEC_FREE(&act);
    VEC_FREE(&holds);
}

void frame_data_shifted(const FdTiming *t, int64_t ticks, FdTiming *out)
{
    frame_data_timing_copy(out, t);
    if (out->has_startup) out->startup = util_add(out->startup, ticks);
    out->last_active_end = util_add(out->last_active_end, ticks);
    out->hit_tick = util_add(out->hit_tick, ticks);
    out->total = util_add(out->total, ticks);
}

bool frame_data_first_tick_spent(const FdTiming *t, FdTiming *out)
{
    int64_t first = 0;
    size_t i;
    for (i = 0; i < t->rows.n; i++) {
        if (t->rows.v[i].ticks) {
            first = t->rows.v[i].ticks;
            break;
        }
    }
    if (!t->has_startup || first == 0 || (t->startup == 1 && first == 1)) {
        frame_data_timing_copy(out, t);
        return false;
    }
    frame_data_shifted(t, -1, out);
    out->startup = t->startup == 1 ? t->startup : t->startup - 1;
    if (t->startup == 1) {
        out->active = util_sub(t->active, 1);
        out->active_hits = util_sub(t->active_hits, 1);
        out->hit_tick = t->hit_tick == 1 ? 1 : util_sub(t->hit_tick, 1);
    }
    out->rows.v[i].ticks = util_sub(out->rows.v[i].ticks, 1);
    return true;
}

bool frame_data_body_free(const FrameBox *fb)
{
    return !((fb->body_box0 & CONST_BOX_MASK) || (fb->body_box1 & CONST_BOX_MASK) || (fb->body_box2 & CONST_BOX_MASK) ||
             (fb->body_box3 & CONST_BOX_MASK));
}

typedef struct {
    int64_t g, a;
    bool is_attack, has_hold;
} FdChainItem;

void frame_data_move_chain(const FdPlDatCharData *d, const FdState *states, size_t n_states, int64_t hold_dur, FdGAVec *out)
{
    VEC(FdChainItem) fighter = {0};
    size_t prim = 0;
    bool found = false;
    out->n = 0;
    for (size_t i = 0; i < n_states; i++) {
        const FdFrames *fr = frame_data_frames(d, states[i].group, states[i].anim);
        if (fr->n && !states[i].eff) {
            FdTiming t;
            FdChainItem it;
            frame_data_compute_sequence_timing(fr->v, fr->n, d->frame_boxes.v, d->frame_boxes.n, hold_dur, false, &t);
            it.g = states[i].group;
            it.a = states[i].anim;
            it.is_attack = t.has_startup;
            it.has_hold = t.has_hold;
            frame_data_timing_free(&t);
            VEC_PUSH(&fighter, it);
        }
    }
    for (size_t k = 0; k < fighter.n; k++) {
        if (fighter.v[k].is_attack) {
            prim = k;
            found = true;
            break;
        }
    }
    if (!found) {
        for (size_t k = 0; k < fighter.n; k++) {
            FdGA ga = {fighter.v[k].g, fighter.v[k].a};
            VEC_PUSH(out, ga);
        }
    } else {
        size_t k = prim;
        while (k > 0 && !fighter.v[k - 1].is_attack && !fighter.v[k - 1].has_hold) k--;
        for (; k <= prim; k++) {
            FdGA ga = {fighter.v[k].g, fighter.v[k].a};
            VEC_PUSH(out, ga);
        }
    }
    VEC_FREE(&fighter);
}

void frame_data_invuln_spans(const FdPlDatCharData *d, const FdState *states, size_t n_states, int64_t hold_dur,
                             FdSpanVec *out)
{
    FdGAVec chain = {0};
    int64_t tick = 1;
    out->n = 0;
    frame_data_move_chain(d, states, n_states, hold_dur, &chain);
    for (size_t c = 0; c < chain.n; c++) {
        const FdFrames *fr = frame_data_frames(d, chain.v[c].group, chain.v[c].anim);
        for (size_t i = 0; i < fr->n; i++) {
            int64_t dur = frame_data_frame_duration(&fr->v[i], hold_dur, NULL);
            FrameBox fb = frame_data_frame_box(d, fr->v[i].box);
            if (frame_data_body_free(&fb) && dur > 0) {
                if (out->n && out->v[out->n - 1].last == tick - 1) {
                    out->v[out->n - 1].last = util_sub(util_add(tick, dur), 1);
                } else {
                    FdSpan s = {tick, util_sub(util_add(tick, dur), 1)};
                    VEC_PUSH(out, s);
                }
            }
            tick = util_add(tick, dur);
        }
    }
    VEC_FREE(&chain);
}

char *frame_data_invuln_label(const FdSpan *spans, size_t n)
{
    StrBuf sb;
    if (!n) return util_xstrdup("");
    sb_init(&sb);
    sb_puts(&sb, "Invuln:");
    for (size_t i = 0; i < n; i++) {
        if (i) sb_putc(&sb, ';');
        if (spans[i].first == spans[i].last) sb_printf(&sb, "%lldF", (long long)spans[i].first);
        else sb_printf(&sb, "%lld-%lldF", (long long)spans[i].first, (long long)spans[i].last);
    }
    return sb_take(&sb);
}

void frame_data_damage_durations(const FdPlDatCharData *d, FdI64Map *out)
{
    for (size_t i = 0; i < d->anims.v.n; i++) {
        const FdAnim *an = &d->anims.v.v[i];
        if (an->group == FRAME_DATA_GROUP_DAMAGE) {
            int64_t sum = 0;
            for (size_t k = 0; k < an->frames.n; k++)
                sum = util_add(sum, frame_data_frame_duration(&an->frames.v[k], FRAME_DATA_HOLD_DUR, NULL));
            frame_data_map_set(out, an->anim, sum);
        }
    }
}
