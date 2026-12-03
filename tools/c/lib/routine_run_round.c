/* routine_run_round: the fighter's own state at round start, as an ordinary preview reads it.
 *
 * An ordinary preview shows the move as the fighter's first action of a round, against a still opponent: the fight
 * camera already assumes this (routine_run_run.c, the round-start camera). So a value that round start sets or clears
 * and that only the fighter's own earlier actions change reads, in that preview, as its round-start value until the move
 * itself writes it; what the move writes afterwards is followed as usual.
 *
 * Round start is pl_init (src/s_play.c:254) -> pl_work_set (src/pl_sub.c:291-323) -> pl_work_init
 * (src/pl_sub.c:329-409), which clears the character's tlocal (tlocal_clear, src/pl_sub.c:408,433-436) and starts the
 * character's round-start effects (pl_char_init, src/pl_sub.c:409,493-555). Then the entrance runs (pl_move_appear ->
 * TBL_APPEAR, src/pl_main.c:179-194), the fighter stands (appear_wait -> pl_act_set( N_STAND ), src/pl_main.c:199-212)
 * and pl_restart (src/s_play.c:288, src/pl_sub.c:192-226) leaves these values alone. Between that and the first action
 * the character's main (TBL_MAIN, src/pl_main.c:257) runs every frame.
 *
 * So an entry of the table is used for a character only when no function of the character's own file that its entrance
 * or its main reaches, and no effect file that they or pl_char_init start for it, writes a member of that name
 * (rr_round_written) with anything but the round-start value 0 itself. The common code between round start and the first action (pl_main.c:179-212 and pl_act.c's
 * act_stand, act_walk, act_jump and pl_act_set) is checked by hand for each entry, in its comment. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "csrc.h"
#include "routine_run.h"
#include "routine_run_priv.h"
#include "util.h"

typedef struct RrRoundEntry {
    bool local;      /* a member of the character's tlocal struct, else a field of the fighter's work */
    int char_id;     /* the character whose tlocal struct has the member; -1 for a work field */
    const char *name;
    int64_t value;
    const char *also[2]; /* members the value is computed from: the entry is used only when no one of them is written either */
} RrRoundEntry;

static const RrRoundEntry rr_round_table[] = {
    /* pl_w->type = 0 at round start (src/pl_sub.c:297 pl_work_set). The common code before the first action does not
     * write it: pl_act.c writes it only in escape and win (src/pl_act.c:531,545,1687). Read by shl07_00_init
     * (src/shl07_00.c:64) after Berserker Barrage X, which never sets it (src/s_pl07.c, the special barrage writes it at
     * src/s_pl07.c:1906-1924). */
    {false, -1, "type", 0, {NULL, NULL}},
    /* PL25_LOCAL_W.flame_no (include/pl25_def.h:12) is 0 by tlocal_clear (src/pl_sub.c:408,433-436); only Yoga Inferno
     * changes it (src/s_pl25.c:1849-1850), and shl25_04_init reads it (src/shl25_04.c:75,106). */
    {true, 0x25, "flame_no", 0, {NULL, NULL}},
    /* PL35_LOCAL_W.shot_no (include/pl35_def.h:54) is 0 by tlocal_clear (src/pl_sub.c:408,433-436); only shot_init of
     * the heavy normals counts it (src/s_pl35.c:1963-1967), and shl35_04 compares its own copy with it
     * (src/shl35_04.c:1628,1887). */
    {true, 0x35, "shot_no", 0, {NULL, NULL}},
    /* PL13_LOCAL_W.mille_shot_flag (include/pl13_def.h:52) is 0 by tlocal_clear (src/pl_sub.c:408,433-436); only the
     * Mille Fantomes effect sets it (ef_mille_init, src/shl13_00.c:632-646) and clears it (ef_mille_end and
     * ef_mille_vanish, src/shl13_00.c:2628-2658). Read by the Fantome effects (src/shl13_00.c:790,863,2837). */
    {true, 0x13, "mille_shot_flag", 0, {NULL, NULL}},
    /* pl_w->speed_up_flag (include/pl_work.h:221, offset 0x200) and the two timers it is made from (include/pl_work.h:356-357,
     * 0x3ea and 0x3ec) are 0 by pl_work_init's memset( &act_st, 0, 0x238 ) (src/pl_sub.c:354, act_st at 0x1d0);
     * pl_move_fight makes the flag again from the timers every frame (src/pl_main.c:285-288). Of the common code only
     * pl_dmg.c writes them (speed_up_set, src/pl_dmg.c:2607-2615, which nothing calls, and the clears at :2571,2585); the
     * characters that set a timer do it in their own file (src/s_pl07.c:2714-2715, src/s_pl0a.c:364, src/s_pl31.c:1539,
     * src/s_pl39.c:2682). Read by shl09_00_move (src/shl09_00.c:188). */
    {false, -1, "speed_up_flag", 0, {"speed_up_timer", "speed_plus_timer"}},
    /* PL2F_LOCAL_W.elem (include/pl2f_def.h) is 0 by tlocal_clear (src/pl_sub.c:408,433-436); only the element
     * install sets it (src/s_pl2f.c:1680), and pl2f_main's elem_cnt sets it back to 0 when the element runs out
     * (src/s_pl2f.c:361,373-376). Read by shl2f_00_init (src/shl2f_00.c:90). */
    {true, 0x2f, "elem", 0, {NULL, NULL}},
};

/* `->name = 0 ;`, also at the end of a chain (`a->x = b->y = 0 ;`, src/pl_sub.c:480): the write keeps a member whose
 * round-start value is 0 at 0 (every entry of the table has the value 0), as elem_cnt's `elem = 0`
 * (src/s_pl2f.c:373-376) does. at is the match's end, just past its `=`. */
static bool rr_round_zero_write(const char *text, ptrdiff_t at)
{
    PyReMatch *z;
    if (at < 2 || text[at - 1] != '=' || strchr("+-*/%&|^<>!=", text[at - 2])) return false;
    z = pyre_match(pyre_cached("\\s*(?:\\w+(?:\\s*(?:->|\\.)\\s*\\w+|\\s*\\[[^\\]]*\\])*\\s*=(?!=)\\s*)*0\\s*;", 0), text,
                   (size_t)at, PYRE_END);
    if (!z) return false;
    pyre_match_free(z);
    return true;
}

/* A name the regex's groups give (the first group that took part and is not empty), but not a write of 0
 * (rr_round_zero_write). */
static void rr_round_add_writes(CalcSet *out, const char *text)
{
    PyReIter *it = pyre_finditer(routine_run_foreign_write_re(), text, 0, PYRE_END);
    PyReMatch *mt;
    while ((mt = pyre_iter_next(it))) {
        for (int g = 1; g <= mt->ngroups; g++) {
            ptrdiff_t s = pyre_m_start(mt, g), e = pyre_m_end(mt, g);
            if (s >= 0 && e > s) {
                if (g == 1 && rr_round_zero_write(text, pyre_m_end(mt, 0))) break;
                calc_set_add(out, calc_sym_n(mt->subject + s, (size_t)(e - s)));
                break;
            }
        }
        pyre_match_free(mt);
    }
    pyre_iter_free(it);
}

/* The effect files of the character that text starts (plsXX_YY_set, shlXX_YY_set, with XX the character's id). */
static void rr_round_add_effects(CalcSet *stems, const char *text, int char_id)
{
    PyReIter *it = pyre_finditer(pyre_cached("\\b((?:pls|shl)([0-9a-f]{2})_[0-9a-f]{2})_set\\w*\\s*\\(", 0), text, 0,
                                 PYRE_END);
    PyReMatch *mt;
    while ((mt = pyre_iter_next(it))) {
        char *stem = pyre_m_group(mt, 1), *id = pyre_m_group(mt, 2);
        if (stem && id && strtol(id, NULL, 16) == char_id) calc_set_add(stems, calc_sym(stem));
        free(stem);
        free(id);
        pyre_match_free(mt);
    }
    pyre_iter_free(it);
}

static char *rr_round_read_src(const char *stem)
{
    char rel[64], *path, *raw, *out;
    snprintf(rel, sizeof rel, "src/%s.c", stem);
    path = util_path_join(calc_root(), rel);
    raw = util_read_text(path);
    free(path);
    if (!raw) return NULL;
    out = csrc_strip_comments(raw);
    free(raw);
    return out;
}

/* The member names written before the fighter's first action by the character's own code (see the top), or NULL when
 * that code cannot be read (then no entry is used). Cached per character for the process. */
static const CalcSet *rr_round_written(const StrMap *funcs, CalcSym main, int char_id)
{
    static CalcSet *cache[256];
    static bool done[256];
    char appear[32];
    CalcSet *out, *stems;
    if (char_id < 0 || char_id > 255) return NULL;
    if (done[char_id]) return cache[char_id];
    done[char_id] = true;
    snprintf(appear, sizeof appear, "pl%02x_appear", char_id);
    if (!main || !smap_get(funcs, appear, NULL) || !smap_get(funcs, main, NULL)) return NULL;
    out = calc_set_new();
    stems = calc_set_new();
    {
        const char *roots[2] = {appear, main};
        for (size_t r = 0; r < 2; r++) {
            CalcSet *reach = routine_run_reach_of(funcs, roots[r]);
            size_t it = 0;
            CalcSym n;
            while (calc_set_next(reach, &it, &n)) {
                SmapVal fv;
                char *text;
                if (!smap_get(funcs, n, &fv)) continue;
                text = csrc_func_text(fv.p);
                rr_round_add_writes(out, text);
                rr_round_add_effects(stems, text, char_id);
                free(text);
            }
            calc_set_free(reach);
        }
    }
    {
        /* pl_char_init (src/pl_sub.c:493-555): the round-start effects. */
        char *sub = rr_round_read_src("pl_sub");
        const char *b = sub ? strstr(sub, "void pl_char_init(") : NULL;
        const char *e = b ? strstr(b, "\n}") : NULL;
        if (!b || !e) {
            free(sub);
            calc_set_free(stems);
            calc_set_free(out);
            return NULL;
        }
        char *body = util_xstrndup(b, (size_t)(e - b));
        rr_round_add_effects(stems, body, char_id);
        free(body);
        free(sub);
    }
    {
        size_t it = 0;
        CalcSym s;
        while (calc_set_next(stems, &it, &s)) {
            char *text = rr_round_read_src(s);
            if (!text) {
                calc_set_free(stems);
                calc_set_free(out);
                return NULL;
            }
            rr_round_add_writes(out, text);
            free(text);
        }
    }
    calc_set_free(stems);
    cache[char_id] = out;
    return out;
}

static void rr_round_set_cleanup(void *p) { calc_set_free(p); }

void rr_round_start_setup(RrMachine *m)
{
    RrWork *f = m->fighter;
    CalcSet *foreign = NULL;
    const CalcSet *written = rr_round_written(m->funcs, m->main, m->data->char_id);
    if (!written) return;
    for (size_t i = 0; i < sizeof rr_round_table / sizeof rr_round_table[0]; i++) {
        const RrRoundEntry *e = &rr_round_table[i];
        CalcSym name = calc_sym(e->name);
        CalcVal held;
        if (e->local && e->char_id != m->data->char_id) continue;
        if (calc_set_has(written, name)) continue;
        if ((e->also[0] && calc_set_has(written, calc_sym(e->also[0]))) ||
            (e->also[1] && calc_set_has(written, calc_sym(e->also[1]))))
            continue;
        /* A value the run was given (the catalog's recipe) or made unknown stays as it is. */
        if (e->local ? !calc_map_get(f->local, name, NULL)
                     : !(calc_map_get(f->fields, name, NULL) || calc_set_has(f->poisoned, name)))
            calc_map_set(e->local ? f->local : f->fields, name, calc_int(e->value));
        /* The fighter's foreign set (routine_run_foreign_lw_writes) says an effect file of the character may have
         * written the member. Before the move's first effect the only effects that ran are the round-start ones, which
         * rr_round_written has checked do not write it; rrx_refresh (routine_run_effects.c) recomputes the set from the
         * whole lexical one once the move starts an effect. Only for the round-start value itself. */
        if (e->local && f->foreign && calc_set_has(f->foreign, name) && !m->fx &&
            calc_map_get(f->local, name, &held) && held.kind == CV_INT && held.u.i == e->value) {
            if (!foreign) {
                foreign = calc_set_copy(f->foreign);
                calc_arena_on_free(m->arena, rr_round_set_cleanup, foreign);
            }
            calc_set_discard(foreign, name);
        }
    }
    if (foreign) f->foreign = foreign;
}