/* rearm_hit.c: the last hit and the advantage of tools/move_editor/rearm.py (`LastHit`, `last_hit`, `_attacks`,
 * `advantage`, `_advantage`, lines 549 to 677) and the notation helpers at its end (`KEYS`, `lever_of`,
 * `command_group`, `_DIGIT_KEYS`, `command_nml`). See rearm.h. */
#include "rearm.h"

#include <stdlib.h>
#include <string.h>

#include "pyre.h"

/* ---- the last hit on the animation ---- */

void rearm_last_hit_free(RearmLastHit *h)
{
    free(h->atcks);
    h->atcks = NULL;
    h->n_atcks = 0;
}

typedef struct Event {
    int64_t tick, row;
    bool has_atck;
    int64_t atck;
} Event;

typedef struct Hit {
    int64_t at, row, atck;
} Hit;

bool rearm_last_hit(const CGFrame *frames, size_t n_frames, const bool *attacks, size_t n_attacks, const int64_t *starts,
                    size_t n_starts, const int64_t *ticks, size_t n_ticks, const Rearm *rearms, size_t n_rearms,
                    int64_t first_atck, RearmLastHit *out)
{
    size_t n = n_frames;
    VEC(Event) events = {0};
    VEC(Hit) hits = {0};
    int64_t end, cur = first_atck;
    size_t first = n, rearmed = 0;
    memset(out, 0, sizeof *out);
    if (!(n_attacks == n_starts && n_starts == n_ticks && n_ticks == n)) return false;
    for (size_t i = 0; i < n; i++) {
        const Rearm *fired0 = NULL;
        Event ev;
        bool split = false;
        if (ticks[i] <= 0) continue;
        ev.has_atck = false;
        ev.atck = 0;
        for (size_t r = 0; r < n_rearms; r++) {
            const Rearm *x = &rearms[r];
            if (!rearm_fires(x, &frames[i])) continue;
            if (!fired0) fired0 = x;
            else if (x->late != fired0->late) split = true;
            if (x->atck_kind != REARM_ATCK_NONE) {
                ev.has_atck = true;
                ev.atck = x->atck_kind == REARM_ATCK_SIGNAL ? rearm_field_value(&frames[i], x->signal) : x->atck;
            }
        }
        if (!fired0) continue;
        if (split) {
            VEC_FREE(&events);
            return false;
        }
        ev.tick = starts[i] + fired0->late;
        ev.row = (int64_t)i;
        VEC_PUSH(&events, ev);
    }
    if (!events.n) return false;
    end = n ? starts[n - 1] + ticks[n - 1] - 1 : 0;
    for (size_t i = 0; i < n && first == n; i++)
        if (attacks[i] && ticks[i] > 0) first = i;
    if (first < n && starts[first] < events.v[0].tick) {
        Hit h = {starts[first], (int64_t)first, first_atck};
        VEC_PUSH(&hits, h);
    }
    for (size_t k = 0; k < events.n; k++) {
        int64_t tick = events.v[k].tick, stop;
        if (events.v[k].has_atck) cur = events.v[k].atck;
        stop = k + 1 < events.n ? events.v[k + 1].tick - 1 : end;
        for (size_t j = 0; j < n; j++) {
            int64_t lo, hi;
            if (!attacks[j] || ticks[j] <= 0) continue;
            lo = starts[j];
            hi = starts[j] + ticks[j] - 1;
            if (hi >= tick && lo <= stop) {
                int64_t at = tick > lo ? tick : lo;
                if (at <= stop) {
                    Hit h = {at, (int64_t)j, cur};
                    VEC_PUSH(&hits, h);
                }
                break;
            }
        }
    }
    for (size_t i = 0; i < hits.n; i++)
        if (hits.v[i].at >= events.v[0].tick) rearmed++;
    VEC_FREE(&events);
    if (!rearmed) {
        VEC_FREE(&hits);
        return false;
    }
    out->tick = hits.v[hits.n - 1].at;
    out->row = hits.v[hits.n - 1].row;
    out->atck = hits.v[hits.n - 1].atck;
    out->n_atcks = hits.n;
    out->atcks = util_xmalloc(hits.n * sizeof *out->atcks);
    for (size_t i = 0; i < hits.n; i++) out->atcks[i] = hits.v[i].atck;
    VEC_FREE(&hits);
    return true;
}

/* ---- a page row's advantage ---- */

bool rearm_advantage(const FdPlDatCharData *data, const FdState *states, size_t n_states, const FdTiming *timing,
                     bool has_atck, int64_t atck_no, const FdI64Map *ref_damage, const RearmNml *nml, FdAdvantage *out)
{
    const FdFrames *frames = NULL;
    size_t n_own = 0;
    IntVec starts = {0};
    RearmList rearms;
    RearmLastHit last;
    bool *attacks;
    int64_t *ticks;
    const HitData **hits;
    bool ok, steps;
    memset(out, 0, sizeof *out);
    if (!nml || !has_atck || timing->projectile || !frame_data_timing_is_attack(timing)) return false;
    for (size_t i = 0; i < n_states; i++) {
        const FdFrames *f;
        if (states[i].eff) continue;
        f = frame_data_frames(data, states[i].group, states[i].anim);
        if (!f->n) continue;
        frames = f;
        n_own++;
    }
    if (n_own != 1) return false;
    if (!frame_data_row_starts(timing, &starts)) {
        VEC_FREE(&starts);
        return false;
    }
    ok = frames->n == timing->rows.n;
    for (size_t i = 0; ok && i < frames->n; i++)
        if (frames->v[i].prm != timing->rows.v[i].prm) ok = false;
    if (!ok) {
        VEC_FREE(&starts);
        return false;
    }
    if (!rearm_normal_rearm(data->char_id, nml->group, nml->no, nml->lever, NULL, false, &rearms) || !rearms.n) {
        rearm_list_free(&rearms);
        VEC_FREE(&starts);
        return false;
    }
    attacks = util_xmalloc((frames->n ? frames->n : 1) * sizeof *attacks);
    ticks = util_xmalloc((frames->n ? frames->n : 1) * sizeof *ticks);
    for (size_t i = 0; i < frames->n; i++) {
        attacks[i] = frame_data_frame_is_active(&frames->v[i], data->frame_boxes.v, data->frame_boxes.n, false);
        ticks[i] = timing->rows.v[i].ticks;
    }
    ok = rearm_last_hit(frames->v, frames->n, attacks, frames->n, starts.v, starts.n, ticks, frames->n, rearms.v, rearms.n,
                        atck_no, &last);
    free(attacks);
    free(ticks);
    rearm_list_free(&rearms);
    VEC_FREE(&starts);
    if (!ok) return false;
    hits = util_xmalloc(last.n_atcks * sizeof *hits);
    for (size_t i = 0; i < last.n_atcks; i++) {
        hits[i] = frame_data_hit(data, last.atcks[i]);
        if (!hits[i]) ok = false;
    }
    if (ok) {
        steps = !rearm_normal_prm_clear(data->char_id, nml->group, nml->no, nml->lever, NULL);
        frame_data_compute_advantage(timing, hits[last.n_atcks - 1], ref_damage, last.tick, true, last.row, hits,
                                     last.n_atcks - 1, NULL, steps, out);
    }
    free((void *)hits);
    rearm_last_hit_free(&last);
    return ok;
}

/* ---- the notation helpers ---- */

static const struct {
    const char *name;
    int64_t bit;
} KEYS[4] = {{"KEY_UP", 0x2000}, {"KEY_DOWN", 0x1000}, {"KEY_FORWARD", 0x0800}, {"KEY_BACK", 0x0400}};

static int64_t key_bit(const char *k) /* KEYS.get(k, 0) */
{
    for (size_t i = 0; i < 4; i++)
        if (!strcmp(KEYS[i].name, k)) return KEYS[i].bit;
    return 0;
}

static int64_t lever_of_names(int64_t nml_group, const char *const *keys, size_t n)
{
    int64_t out = 0, stance, pk, t;
    for (size_t i = 0; i < n; i++) out |= key_bit(keys[i]);
    if (rearm_nml_group(nml_group, &stance, &pk, &t) && stance == 1) out |= 0x1000; /* STANCE_CROUCH: KEY_DOWN */
    return out;
}

int64_t rearm_lever_of(int64_t nml_group, const StrList *keys)
{
    return lever_of_names(nml_group, keys ? (const char *const *)keys->v : NULL, keys ? keys->n : 0);
}

bool rearm_command_group(const char *stance, int64_t pk, int64_t *out)
{
    static const int64_t groups[6] = {7, 8, 9, 10, 11, 12};
    int64_t want;
    if (!strcmp(stance, "stand")) want = 0;
    else if (!strcmp(stance, "crouch")) want = 1;
    else if (!strcmp(stance, "jump")) want = 2;
    else return false;
    for (size_t i = 0; i < 6; i++) {
        int64_t st, p, t;
        rearm_nml_group(groups[i], &st, &p, &t);
        if (st == want && p == pk) {
            *out = groups[i];
            return true;
        }
    }
    return false;
}

/* _DIGIT_KEYS: the stick of a numpad digit, facing right */
static const char *const DIGIT_KEYS[9][2] = {
    {"KEY_DOWN", "KEY_BACK"}, {"KEY_DOWN", NULL}, {"KEY_DOWN", "KEY_FORWARD"}, {"KEY_BACK", NULL}, {NULL, NULL},
    {"KEY_FORWARD", NULL},    {"KEY_UP", "KEY_BACK"}, {"KEY_UP", NULL},       {"KEY_UP", "KEY_FORWARD"},
};

bool rearm_command_nml(const char *command, RearmNml *out)
{
    char *t = util_py_strip(command);
    PyReMatch *m = pyre_fullmatch(pyre_cached("(j\\.)?([1-9])\\+?([LMH])([PK])", 0), t, 0, PYRE_END);
    const char *const *keys;
    size_t nk = 0;
    bool air, down = false, found;
    char *digit, *strength, *button, *j;
    const char *stance;
    int64_t group;
    memset(out, 0, sizeof *out);
    if (!m) {
        free(t);
        return false;
    }
    j = pyre_m_group(m, 1);
    digit = pyre_m_group(m, 2);
    strength = pyre_m_group(m, 3);
    button = pyre_m_group(m, 4);
    air = j != NULL;
    keys = DIGIT_KEYS[digit[0] - '1'];
    while (nk < 2 && keys[nk]) {
        if (!strcmp(keys[nk], "KEY_DOWN")) down = true;
        nk++;
    }
    stance = air ? "jump" : (down ? "crouch" : "stand");
    found = rearm_command_group(stance, button[0] == 'P' ? 0 : 1, &group);
    if (found) {
        out->group = group;
        out->no = strength[0] == 'L' ? 0 : strength[0] == 'M' ? 1 : 2;
        out->lever = lever_of_names(group, keys, nk);
    }
    free(j);
    free(digit);
    free(strength);
    free(button);
    pyre_match_free(m);
    free(t);
    return found;
}
