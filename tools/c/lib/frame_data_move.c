/* frame_data_move: SpawnHint, _flash_match, _flash_tick and compute_move_timing of tools/move_editor/frame_data.py (from
 * `class SpawnHint` to the end of compute_move_timing), in the Python's order. See frame_data.h.
 *
 * The Python's lambdas of the projectile search (`first_tick(lambda f: ...)`) are a field and a mask here: the frame
 * matches when `field & mask` is not zero, and the mask -1 tests the field itself. */
#include <stdlib.h>
#include <string.h>

#include "flash_call.h"
#include "frame_data.h"
#include "util.h"

/* One (g, a, fr, t) of the Python's fighter and effects lists. */
typedef struct {
    int64_t g, a;
    const FdFrames *fr;
    FdTiming t;
} MvItem;
typedef VEC(MvItem) MvItems;

static const char *str_of(const char *s)
{
    return s ? s : "";
}

/* _flash_match */
static bool flash_match(const FcCall *flash, const CGFrame *f)
{
    int64_t x = (!strcmp(flash->flag, "prm") ? f->prm : f->ftype) & 0xFF;
    if (flash->has_value) return x == (flash->value & 0xFF);
    return flash->mask ? (x & flash->mask) != 0 : x != 0;
}

/* _flash_tick over laid[0 .. n): false is None. */
static bool flash_tick(const FcCall *flash, const MvItem *laid, size_t n, int64_t hold_dur, int64_t *out)
{
    int64_t start = 1;
    bool end_same;
    if (!flash) return false;
    end_same = !strcmp(flash->trigger, "end_same");
    if (strcmp(flash->trigger, "type") && !end_same) return false;
    for (size_t i = 0; i < n; i++) {
        const MvItem *it = &laid[i];
        int64_t tick;
        if (it->g != flash->state.group || it->a != flash->state.anim) {
            if (it->t.has_hold) return false; /* a hold before the flash's state: its tick depends on a button or a code timer */
            start = util_add(start, it->t.total);
            continue;
        }
        if (end_same) {
            if (it->t.has_hold) return false;
            *out = util_add(start, it->t.total);
            return true;
        }
        tick = start;
        for (size_t k = 0; k < it->fr->n; k++) {
            const CGFrame *f = &it->fr->v[k];
            bool hold;
            int64_t dur = frame_data_frame_duration(f, hold_dur, &hold);
            if (hold) return false;
            if (dur && flash_match(flash, f)) {
                if (tick == start) return false;
                *out = tick;
                return true;
            }
            tick = util_add(tick, dur);
        }
        return false;
    }
    return false;
}

static bool ga_in(int64_t g, int64_t a, const FdGA *v, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (v[i].group == g && v[i].anim == a) return true;
    return false;
}

/* The primary state's path of compute_move_timing: fighter[prim] is the first fighter state with an active frame. */
static void attack_timing(const FdPlDatCharData *d, const MvItem *fighter, size_t prim, int64_t hold_dur,
                          const FdSpawnHint *spawn, const FcCall *flash, FdTiming *out)
{
    ptrdiff_t k = (ptrdiff_t)prim - 1;
    bool stopped_on_hold = false, stepped, reduced = false, spent = false, has_ft;
    size_t pre0, n_pre;
    int64_t shift = 0, ft = 0;
    const MvItem *p = &fighter[prim];
    FdTiming t;
    while (k >= 0 && !frame_data_timing_is_attack(&fighter[k].t)) {
        if (fighter[k].t.has_hold) {
            stopped_on_hold = true;
            break;
        }
        k--;
    }
    pre0 = (size_t)(k + 1); /* pre is fighter[pre0 .. prim) */
    n_pre = prim - pre0;
    for (size_t i = pre0; i < prim; i++) shift = util_add(shift, fighter[i].t.total);
    /* the init routine of the move's first state already ran its first tick: every frame starts one call sooner */
    stepped = spawn && spawn->step &&
              (!spawn->has_step_state ||
               (spawn->step_state.group == fighter[0].g && spawn->step_state.anim == fighter[0].a));
    if (stepped && n_pre && k < 0 && !stopped_on_hold && shift > 1) {
        /* chain = pre[1:] + [fighter[prim]] */
        reduced = true;
        for (size_t i = pre0 + 1; i <= prim; i++)
            if (!ga_in(fighter[i].g, fighter[i].a, spawn->end_entered, spawn->n_end_entered)) reduced = false;
    }
    if (reduced) shift--; /* a quiet state before the attack loses the tick, and each state after it follows it when it ends */
    frame_data_shifted(&p->t, shift, out);
    if (d->has_image && p->fr->n && !p->fr->v[0].is_ef && frame_data_group_table(&d->group_tables, p->g)) {
        const IntVec *gt = frame_data_group_table(&d->group_tables, p->g);
        int64_t ix = p->a < 0 ? p->a + (int64_t)gt->n : p->a;
        if (ix < 0 || ix >= (int64_t)gt->n)
            util_die("IndexError: list index out of range (group_tables[%lld][%lld])", (long long)p->g, (long long)p->a);
        out->has_image = true;
        out->image = d->image;
        out->image_len = d->image_len;
        out->image_ofs = gt->v[ix];
    }
    if (stepped && prim == 0) {
        spent = frame_data_first_tick_spent(out, &t);
        frame_data_timing_free(out);
        *out = t;
    }
    has_ft = !stopped_on_hold && flash_tick(flash, &fighter[pre0], n_pre + 1, hold_dur, &ft);
    if (has_ft && ft > 1 && (reduced || spent)) ft--; /* the init routine's step moves every tick after the first one call sooner */
    if (has_ft && out->has_startup && ft < out->startup && !out->hold_before_active) {
        frame_data_shifted(out, -1, &t);
        frame_data_timing_free(out);
        *out = t;
        free(out->flash_cite);
        out->flash_cite = flash_call_cite(flash);
    }
    if (stopped_on_hold) out->hold_before_active = true;
    if (n_pre) {
        StrBuf sb;
        sb_init(&sb);
        for (size_t i = pre0; i <= prim; i++)
            sb_printf(&sb, "%s%lld:%lld", i > pre0 ? "+" : "", (long long)fighter[i].g, (long long)fighter[i].a);
        free(out->chain_note);
        out->chain_note = sb_take(&sb);
    }
}

/* first_tick(signal, skip): the signal is `field & mask` not zero, field 'r' the rival word, else the type. */
static bool first_tick(const MvItem *fighter, size_t n, int64_t hold_dur, char field, int64_t mask, int64_t skip,
                       int64_t *out)
{
    int64_t elapsed = 0;
    for (size_t i = 0; i < n; i++) {
        int64_t tick = 1;
        for (size_t k = 0; k < fighter[i].fr->n; k++) {
            const CGFrame *f = &fighter[i].fr->v[k];
            int64_t dur = frame_data_frame_duration(f, hold_dur, NULL);
            if (dur && ((field == 'r' ? f->rival : f->ftype) & mask)) {
                if (skip <= 0) {
                    *out = util_add(elapsed, tick);
                    return true;
                }
                skip--;
            }
            tick = util_add(tick, dur);
        }
        elapsed = util_add(elapsed, fighter[i].t.total);
    }
    return false;
}

/* _flag_match of compute_move_timing */
static bool flag_match(int64_t v, int64_t mask, bool has_val, int64_t val)
{
    if (has_val) return (v & 0xFF) == (val & 0xFF);
    return mask ? (v & mask) != 0 : (v & 0xFF) != 0;
}

/* _field_of of compute_move_timing */
static int64_t field_of(const CGFrame *f, const char *kind)
{
    if (!strcmp(kind, "flag1")) return f->flag1 & 0xFF;
    if (!strcmp(kind, "prm")) return f->prm & 0xFF;
    if (!strcmp(kind, "rival")) return util_shr(f->rival, 8) & 0xFF;
    return f->ftype & 0xFF;
}

/* The staged search of a flagged hint that names its flag: false is None. */
static bool flag_search(const MvItem *fighter, size_t n, int64_t hold_dur, const FdSpawnHint *hint, int64_t *out)
{
    size_t stage = 0;
    int64_t elapsed = 0;
    const char *kind = str_of(hint->flag_field)[0] ? hint->flag_field : "type";
    for (size_t i = 0; i < n; i++) {
        int64_t tick = 1;
        for (size_t k = 0; k < fighter[i].fr->n; k++) {
            const CGFrame *f = &fighter[i].fr->v[k];
            int64_t dur = frame_data_frame_duration(f, hold_dur, NULL);
            if (dur) {
                if (stage < hint->n_flag_prior) {
                    const FdFlagPrior *pr = &hint->flag_prior[stage];
                    if (flag_match(f->ftype, pr->mask, pr->has_value, pr->value)) stage++;
                } else if (flag_match(field_of(f, kind), hint->type_mask, hint->has_flag_value, hint->flag_value)) {
                    *out = util_add(elapsed, tick);
                    return true;
                }
            }
            tick = util_add(tick, dur);
        }
        elapsed = util_add(elapsed, fighter[i].t.total);
    }
    return false;
}

/* The projectile's path of compute_move_timing: eff is the effect state that counts as the projectile. */
static void projectile_timing(const MvItem *fighter, size_t nf, const MvItem *eff, int64_t hold_dur, const FdSpawnHint *spawn,
                              const FcCall *flash, FdTiming *out)
{
    static const FdSpawnHint no_hint;
    const FdSpawnHint *hint = spawn ? spawn : &no_hint;
    const char *signal = str_of(hint->signal);
    bool hold = false, trusted = hint->flagged, has_found = false, has_ft;
    int64_t step = hint->flagged || signal[0] ? hint->step : 0;
    int64_t spawn_tick, fighter_total = 0, frame_count = 0, eff_start, startup, found = 0, ft = 0;
    for (size_t i = 0; i < nf; i++) {
        if (fighter[i].t.has_hold) hold = true;
        fighter_total = util_add(fighter_total, fighter[i].t.total);
        frame_count = util_add(frame_count, fighter[i].t.frame_count);
    }
    if (!strcmp(signal, "init")) {
        spawn_tick = 1; /* the routine sets the shot in the call that starts the move */
    } else {
        if (!strcmp(signal, "end")) {
            has_found = nf > 0;
            if (has_found) found = util_add(fighter[0].t.total, 1);
        } else if (!strcmp(signal, "type_after_first")) {
            has_found = first_tick(fighter, nf, hold_dur, 't', -1, 1, &found);
        } else if (!strcmp(signal, "rival")) {
            has_found = first_tick(fighter, nf, hold_dur, 'r', hint->rival, 0, &found);
        } else {
            if (hint->flagged && (hint->type_mask || str_of(hint->flag_field)[0] || hint->has_flag_value || hint->n_flag_prior)) {
                has_found = flag_search(fighter, nf, hold_dur, hint, &found);
                trusted = has_found; /* no frame matches the tested flag: the flag is not about these frames */
            }
            if (!has_found) has_found = first_tick(fighter, nf, hold_dur, 't', 0x80, 0, &found);
            if (!has_found) has_found = first_tick(fighter, nf, hold_dur, 't', -1, 0, &found);
            if (!has_found && hint->rival) has_found = first_tick(fighter, nf, hold_dur, 'r', hint->rival, 0, &found);
        }
        /* the routine first looks at the frame in the call after `pl_char_set`, unless the init routine stepped */
        step = trusted || signal[0] ? hint->step : 0;
        if (!has_found) {
            spawn_tick = 1;
        } else {
            spawn_tick = util_sub(found > 2 ? found : 2, step);
            spawn_tick = util_add(spawn_tick, trusted ? hint->late : 0);
            spawn_tick = util_add(spawn_tick, hint->delay);
        }
    }
    fighter_total = util_sub(fighter_total, step);
    eff_start = eff->t.has_startup && eff->t.startup ? eff->t.startup : 1;
    if (eff_start > 1) {
        for (size_t i = 0; i < hint->n_eff_step; i++) {
            const FdEffStep *e = &hint->eff_step[i];
            if (e->group == eff->g && e->anim == eff->a && e->flag) {
                eff_start--; /* the effect's own init routine already ran its animation's first tick */
                break;
            }
        }
    }
    startup = util_sub(util_add(spawn_tick, eff_start), 1);
    has_ft = flash_tick(flash, fighter, nf, hold_dur, &ft);
    frame_data_timing_init(out);
    if (has_ft && util_sub(ft, step) < spawn_tick) {
        startup--; /* the meter does not count the call that starts the super freeze */
        fighter_total--;
        free(out->flash_cite);
        out->flash_cite = flash_call_cite(flash);
    }
    out->eff_start = eff_start;
    out->has_startup = true;
    out->startup = startup;
    out->active = 0;
    out->has_raw_recovery = true;
    out->raw_recovery = util_sub(fighter_total, startup);
    out->recovery = out->raw_recovery > 0 ? out->raw_recovery : 0;
    out->total = fighter_total > startup ? fighter_total : startup;
    out->last_active_end = startup;
    out->hit_tick = startup;
    out->run_count = 1;
    out->frame_count = frame_count;
    out->has_hold = hold;
    out->projectile = true;
    free(out->chain_note);
    {
        StrBuf sb;
        sb_init(&sb);
        sb_printf(&sb, "spawn@%lld+%lld:%lld", (long long)spawn_tick, (long long)eff->g, (long long)eff->a);
        out->chain_note = sb_take(&sb);
    }
}

void frame_data_compute_move_timing(const FdPlDatCharData *d, const FdState *states, size_t n_states, int64_t hold_dur,
                                    bool has_hit, const FdSpawnHint *spawn, const struct FcCall *flash, FdTiming *out)
{
    MvItems fighter = {0}, effects = {0};
    const MvItem *eff = NULL;
    size_t prim;
    for (size_t i = 0; i < n_states; i++) {
        MvItem it;
        it.g = states[i].group;
        it.a = states[i].anim;
        it.fr = frame_data_frames(d, it.g, it.a);
        if (!it.fr->n) continue;
        frame_data_compute_sequence_timing(it.fr->v, it.fr->n, d->frame_boxes.v, d->frame_boxes.n, hold_dur, false, &it.t);
        if (states[i].eff) VEC_PUSH(&effects, it);
        else VEC_PUSH(&fighter, it);
    }
    for (prim = 0; prim < fighter.n; prim++)
        if (frame_data_timing_is_attack(&fighter.v[prim].t)) break;
    if (prim < fighter.n) {
        attack_timing(d, fighter.v, prim, hold_dur, spawn, flash, out);
    } else {
        for (size_t i = 0; i < effects.n && !eff; i++)
            if (frame_data_timing_is_attack(&effects.v[i].t)) eff = &effects.v[i];
        if (!eff && has_hit && effects.n) eff = &effects.v[0];
        if (!eff) {
            frame_data_timing_init(out);
            for (size_t i = 0; i < fighter.n; i++) {
                out->total = util_add(out->total, fighter.v[i].t.total);
                out->frame_count = util_add(out->frame_count, fighter.v[i].t.frame_count);
                if (fighter.v[i].t.has_hold) out->has_hold = true;
            }
        } else {
            /* projectile: find the spawn tick in the fighter's own states */
            projectile_timing(fighter.v, fighter.n, eff, hold_dur, spawn, flash, out);
        }
    }
    for (size_t i = 0; i < fighter.n; i++) frame_data_timing_free(&fighter.v[i].t);
    for (size_t i = 0; i < effects.n; i++) frame_data_timing_free(&effects.v[i].t);
    VEC_FREE(&fighter);
    VEC_FREE(&effects);
}
