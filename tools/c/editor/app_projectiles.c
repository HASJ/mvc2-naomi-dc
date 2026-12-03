/* app_projectiles: the inspector's Projectiles tab, part 4 of docs/superpowers/specs/2026-12-03-move-projectiles-view-design.md.
 *
 * A fourth tab of the inspector notebook, present only while the selected move spawns a shot (a work made through an
 * shlXX_YY_set or plsXX_YY_set routine). A move's shots are found two ways, without running anything:
 *   - the set calls in the bodies of the routines the move catalog walked for the move (McMove.funcs_seen; the bodies
 *     come from src/s_plXX.c, parsed once per character with csrc_parse_functions);
 *   - the fx rows of the move's tree entry (an "anim" item played by an effect object), each tied to the shot file its
 *     functions belong to (SgItem.funcs, else the catalog state's funcs, else ActionEntry.routine_hints).
 * One read-only block per shot: its name, when it appears, its animation, its attack boxes, its properties, and the
 * buttons "Go to shot" and "Show with the move". Every value comes from data the editor or the libraries already hold;
 * what is not known says so. The spawn tick comes from the open "Preview whole move" window of the move (it is never
 * built here): app_open_move_preview refreshes the tab when it opens one. */
#include "app.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "csrc.h"
#include "routine_run.h"

enum { PROJ_FRAME_TYPE_SPAWN = 0x80, /* the spawn flag of a frame's ftype (app_dock.c, app.py:181) */
       PROJ_MAX_TRACKS = 6 };        /* preview spawn ticks listed per shot */

/* One block: a shot, the places of the move's code that set it, and the fx states of the entry it plays. */
typedef struct {
    App *app;
    char *stem;      /* "shl00_01"; NULL when no shl or pls file is tied to the fx state */
    StrList calls;   /* "shinkuu_init (s_pl00.c:1563)" */
    SgRefVec states; /* the fx states, in the entry's order */
    char *entry_key; /* the tree entry's key, for Go to shot */
} ProjShot;
typedef VEC(ProjShot *) ProjShots;

typedef struct AppProjectiles {
    ProjShots shots;
    char *key;                 /* the signature of the blocks shown; NULL: none built */
    ScrollableFrame *scroller; /* the tab's frame while it lives */
    const char *body;          /* the frame the blocks go in */
    bool bound;                /* <<NotebookTabChanged>> is bound on the notebook */
    /* the functions of src/s_plXX.c for (src_char, src_tree): the tree is rebuilt on every load */
    StrMap funcs;
    bool have_funcs;
    int src_char;
    const void *src_tree;
} AppProjectiles;

static void shot_free(ProjShot *s)
{
    if (!s) return;
    free(s->stem);
    strlist_free(&s->calls);
    VEC_FREE(&s->states);
    free(s->entry_key);
    free(s);
}

static void shots_clear(ProjShots *v)
{
    for (size_t i = 0; i < v->n; i++) shot_free(v->v[i]);
    v->n = 0;
}

static AppProjectiles *state(App *app)
{
    if (!app->proj) app->proj = util_xcalloc(1, sizeof *app->proj);
    return app->proj;
}

static void tip(App *app, const char *widget, const char *key)
{
    const char *text = tooltip_field(key);
    if (text) tooltip_attach(app->tips, widget, text);
}

static const ActionEntry *find_action(const App *app, int64_t group, int64_t anim)
{
    if (!app->char_data) return NULL;
    for (size_t i = 0; i < app->char_data->actions.n; i++) {
        const ActionEntry *a = &app->char_data->actions.v[i];
        if (a->group == group && a->anim_idx == anim) return a;
    }
    return NULL;
}

/* s starts with the stem of a shot's file, "shl00_01" or "pls0a_03" (lower-case hex, as the files are named). */
static bool is_shot_stem(const char *s)
{
    static const char hex[] = "0123456789abcdef";
    if (strncmp(s, "shl", 3) && strncmp(s, "pls", 3)) return false;
    return s[3] && strchr(hex, s[3]) && s[4] && strchr(hex, s[4]) && s[5] == '_' && s[6] && strchr(hex, s[6]) &&
           s[7] && strchr(hex, s[7]);
}

/* The stem of a function of a shot's file ("pls00_01_init" gives "pls00_01"), copied into out[9]; false for another. */
static bool stem_of_func(const char *func, char out[9])
{
    if (!is_shot_stem(func) || (func[8] && func[8] != '_')) return false;
    memcpy(out, func, 8);
    out[8] = '\0';
    return true;
}

/* ---- finding the shots ---- */

static bool strlist_contains(const StrList *l, const char *s)
{
    for (size_t i = 0; i < l->n; i++)
        if (!strcmp(l->v[i], s)) return true;
    return false;
}

static const StrMap *source_funcs(App *app)
{
    AppProjectiles *p = state(app);
    if (p->have_funcs && p->src_char == app->char_id && p->src_tree == (const void *)app->sg_tree) return &p->funcs;
    if (p->have_funcs) csrc_funcs_free(&p->funcs);
    smap_init(&p->funcs);
    p->have_funcs = true;
    p->src_char = app->char_id;
    p->src_tree = app->sg_tree;
    char rel[64];
    snprintf(rel, sizeof rel, "src/s_pl%02x.c", (unsigned)app->char_id);
    char *path = util_path_join(app->repo_root, rel);
    char *raw = util_file_exists(path) ? util_read_text(path) : NULL;
    free(path);
    if (raw) {
        char *text = csrc_strip_comments(raw);
        free(raw);
        csrc_funcs_free(&p->funcs);
        p->funcs = csrc_parse_functions(text);
        free(text);
    }
    return &p->funcs;
}

static ProjShot *shot_get(App *app, ProjShots *out, const char *stem, const SgEntry *e)
{
    for (size_t k = 0; k < out->n; k++)
        if (stem && out->v[k]->stem && !strcmp(out->v[k]->stem, stem)) return out->v[k];
    ProjShot *s = util_xcalloc(1, sizeof *s);
    s->app = app;
    s->stem = stem ? util_xstrdup(stem) : NULL;
    s->entry_key = util_xstrdup(e && e->key ? e->key : "");
    VEC_PUSH(out, s);
    return s;
}

static void shot_add_state(ProjShot *s, int64_t group, int64_t anim)
{
    for (size_t i = 0; i < s->states.n; i++)
        if (s->states.v[i].group == group && s->states.v[i].anim == anim) return;
    SgRef r = {group, anim};
    VEC_PUSH(&s->states, r);
}

/* The set calls in one line: "shl00_01_set (" not preceded by a name character. */
static void scan_calls(App *app, ProjShots *out, const SgEntry *e, const char *func, const CLine *ln)
{
    const char *t = ln->text;
    for (const char *q = t; *q; q++) {
        if (q > t && (isalnum((unsigned char)q[-1]) || q[-1] == '_')) continue;
        if (!is_shot_stem(q) || strncmp(q + 8, "_set", 4)) continue;
        const char *r = q + 12;
        while (*r == ' ' || *r == '\t') r++;
        if (*r != '(') continue;
        char stem[9];
        memcpy(stem, q, 8);
        stem[8] = '\0';
        ProjShot *s = shot_get(app, out, stem, e);
        char call[192];
        snprintf(call, sizeof call, "%s (s_pl%02x.c:%lld)", func, (unsigned)app->char_id, (long long)ln->line);
        if (!strlist_contains(&s->calls, call)) strlist_push(&s->calls, call);
        q += 11;
    }
}

/* The stems an fx item's state is tied to: the item's functions, the catalog state's, else the action's hints. */
static void item_stems(App *app, const SgItem *it, StrList *stems)
{
    char stem[9];
    for (size_t k = 0; k < it->funcs.n; k++)
        if (stem_of_func(it->funcs.v[k], stem) && !strlist_contains(stems, stem)) strlist_push(stems, stem);
    for (size_t i = 0; !stems->n && app->current_move && i < app->current_move->states.n; i++) {
        const McState *st = app->current_move->states.v[i];
        if (st->group != it->ref[0] || st->anim != it->ref[1]) continue;
        for (size_t k = 0; k < st->funcs.n; k++)
            if (stem_of_func(st->funcs.v[k], stem) && !strlist_contains(stems, stem)) strlist_push(stems, stem);
    }
    const ActionEntry *act = stems->n ? NULL : find_action(app, it->ref[0], it->ref[1]);
    for (size_t h = 0; act && h < act->routine_hints.n; h++)
        if (stem_of_func(act->routine_hints.v[h], stem) && !strlist_contains(stems, stem)) strlist_push(stems, stem);
}

/* The shots of the selected move: first the set calls in the order the catalog walked the routines, then the fx rows. */
static ProjShots collect(App *app, const SgEntry **entry)
{
    ProjShots out = {0};
    const SgEntry *e = app->char_data ? app_current_tree_entry(app) : NULL;
    *entry = e;
    if (!app->char_data) return out;
    const McMove *mv = app->current_move;
    if (mv && mv->funcs_seen.n) {
        const StrMap *funcs = source_funcs(app);
        StrList done = {0};
        for (size_t i = 0; i < mv->funcs_seen.n; i++) {
            const char *name = mv->funcs_seen.v[i];
            if (strlist_contains(&done, name)) continue;
            strlist_push(&done, name);
            const CFunc *f = csrc_func_get(funcs, name);
            for (size_t l = 0; f && l < f->lines.n; l++) scan_calls(app, &out, e, name, &f->lines.v[l]);
        }
        strlist_free(&done);
    }
    for (size_t i = 0; e && i < e->items.n; i++) {
        const SgItem *it = e->items.v[i];
        if (strcmp(it->kind, "anim") || !it->effect) continue;
        StrList stems = {0};
        item_stems(app, it, &stems);
        for (size_t k = 0; k < stems.n; k++) shot_add_state(shot_get(app, &out, stems.v[k], e), it->ref[0], it->ref[1]);
        if (!stems.n) shot_add_state(shot_get(app, &out, NULL, e), it->ref[0], it->ref[1]);
        strlist_free(&stems);
    }
    return out;
}

/* The signature of a list of shots: what the blocks show depends on it. */
static char *signature(const App *app, const SgEntry *e, const ProjShots *shots)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%d|%p|%p|%s|%p", app->char_id, (const void *)app->sg_tree, (const void *)e, e ? e->key : "",
              (const void *)app->current_editor_move);
    for (size_t i = 0; i < shots->n; i++) {
        const ProjShot *s = shots->v[i];
        sb_printf(&sb, "|%s", s->stem ? s->stem : "-");
        for (size_t k = 0; k < s->states.n; k++)
            sb_printf(&sb, ":%lld.%lld", (long long)s->states.v[k].group, (long long)s->states.v[k].anim);
    }
    return sb_take(&sb);
}

/* The fx item of the entry for the state (group, anim), or NULL. */
static const SgItem *fx_item(const SgEntry *e, int64_t group, int64_t anim)
{
    for (size_t i = 0; e && i < e->items.n; i++) {
        const SgItem *it = e->items.v[i];
        if (!strcmp(it->kind, "anim") && it->effect && it->ref[0] == group && it->ref[1] == anim) return it;
    }
    return NULL;
}

/* ---- the buttons ---- */

static void go_to_shot(void *ctx)
{
    ProjShot *s = ctx;
    App *app = s->app;
    if (!app->move_tree || !s->states.n) return;
    /* the tree may have been rebuilt since the block was: look the entry and the row up again */
    const SgEntry *e = app_tree_entry_by_key(app, s->entry_key);
    const SgItem *it = fx_item(e, s->states.v[0].group, s->states.v[0].anim);
    if (!e || !it) {
        app_set_status(app, "Go to shot: the move tree no longer lists this shot.");
        return;
    }
    /* goto picks the row, which may rebuild this tab: s is not used after it */
    move_tree_view_goto(app->move_tree, e, it);
}

static void show_with_move(void *ctx)
{
    ProjShot *s = ctx;
    app_open_move_preview(s->app);
}

/* ---- the blocks ---- */

static void line(App *app, const char *parent, const char *text, const char *key, const char *pady)
{
    Tkc *tk = app->tk;
    const char *w = TKW(tk, "ttk::label", parent, "line", "-text", text, "-justify", "left", "-wraplength", "460");
    TKC(tk, "pack", w, "-anchor", "w", "-pady", pady);
    tip(app, w, key);
}

/* The block's title: the set routine and its file when known, else the fx state's name as the tree shows it. */
static char *block_title(const ProjShot *s, const SgEntry *e)
{
    StrBuf sb;
    sb_init(&sb);
    if (s->stem) {
        char set[64];
        snprintf(set, sizeof set, "%s_set", s->stem);
        const RrShotSrc *src = routine_run_shot_src(s->stem);
        if (src && smap_get(&src->funcs, set, NULL)) sb_printf(&sb, "%s in %s.c", set, s->stem);
        else if (src) sb_printf(&sb, "%s.c (it has no %s)", s->stem, set);
        else sb_printf(&sb, "%s (no %s.c in src)", set, s->stem);
    } else {
        const SgItem *it = s->states.n ? fx_item(e, s->states.v[0].group, s->states.v[0].anim) : NULL;
        sb_printf(&sb, "fx  %s", it && it->name ? it->name : "(unnamed state)");
    }
    return sb_take(&sb);
}

static const char *end_text(RrShotEnd end)
{
    switch (end) {
    case RR_SHOT_FREED: return "freed by its own code";
    case RR_SHOT_LEFT_SCREEN: return "left the screen";
    case RR_SHOT_LOST: return "lost";
    case RR_SHOT_CUT: return "cut at the tail limit";
    case RR_SHOT_OPEN: default: return "alive when the run stopped";
    }
}

/* 2. When it appears: the spawn frames of the move, the code that sets the shot, and the preview's spawn ticks. */
static char *appears_text(App *app, const ProjShot *s, const SgEntry *e)
{
    StrBuf sb;
    sb_init(&sb);
    size_t n_spawn = 0;
    for (size_t i = 0; e && i < e->items.n; i++) {
        const SgItem *it = e->items.v[i];
        if (!state_groups_item_in_strip(e, it)) continue;
        size_t nf = 0;
        CGFrame **frs = app_anim_frames(app, it->ref[0], it->ref[1], &nf);
        for (size_t f = 0; f < nf; f++) {
            if (!(frs[f]->ftype & PROJ_FRAME_TYPE_SPAWN)) continue;
            sb_puts(&sb, n_spawn++ ? ", " : "Spawn flag (0x80) on: ");
            sb_printf(&sb, "%lld:%02lld step %zu", (long long)it->ref[0], (long long)it->ref[1], f + 1);
        }
        free(frs);
    }
    if (!n_spawn) sb_puts(&sb, "Spawn flag (0x80): not known (no step of the move's states has it)");
    sb_puts(&sb, "\nSet by: ");
    if (s->calls.n) {
        for (size_t i = 0; i < s->calls.n; i++) sb_printf(&sb, "%s%s", i ? ", " : "", s->calls.v[i]);
    } else {
        sb_puts(&sb, "not known (no routine the move catalog walked calls its set routine)");
    }
    sb_puts(&sb, "\nSpawn tick: ");
    const EdMove *em = app->current_editor_move;
    const MovePreview *model = app_move_preview_model_of(app, em);
    if (!em || (!em->row && !em->assist)) {
        sb_puts(&sb, "not known (Preview whole move does not take this move)");
    } else if (!model) {
        sb_puts(&sb, "open Preview whole move");
    } else if (!s->stem) {
        sb_puts(&sb, "not known (no shot file is tied to this state)");
    } else {
        /* one entry per spawn tick: the works made on it, the last tick one is alive, how they ended */
        size_t n = 0, groups = 0;
        for (size_t i = 0; i < model->shots.n; i++) {
            const MovePreviewShot *t = &model->shots.v[i];
            if (!t->stem || strcmp(t->stem, s->stem)) continue;
            n++;
            bool done = false;
            for (size_t j = 0; j < i && !done; j++) {
                const MovePreviewShot *u = &model->shots.v[j];
                done = u->stem && !strcmp(u->stem, s->stem) && u->first_tick == t->first_tick;
            }
            if (done) continue;
            if (groups++ >= PROJ_MAX_TRACKS) continue;
            size_t works = 0, ends[RR_SHOT_CUT + 1] = {0};
            int last = t->last_tick;
            const char *why = NULL;
            for (size_t j = i; j < model->shots.n; j++) {
                const MovePreviewShot *u = &model->shots.v[j];
                if (!u->stem || strcmp(u->stem, s->stem) || u->first_tick != t->first_tick) continue;
                works++;
                if (u->last_tick > last) last = u->last_tick;
                if ((size_t)u->end <= RR_SHOT_CUT) ends[u->end]++;
                if (u->end == RR_SHOT_LOST && u->why && !why) why = u->why;
            }
            sb_printf(&sb, "%s%d (", groups > 1 ? "; " : "", t->first_tick + 1);
            if (works > 1) sb_printf(&sb, "%zu works, the last alive to tick %d", works, last + 1);
            else sb_printf(&sb, "alive to tick %d", last + 1);
            for (int k = 0; k <= RR_SHOT_CUT; k++) {
                if (!ends[k]) continue;
                sb_puts(&sb, "; ");
                if (works > 1) sb_printf(&sb, "%zu ", ends[k]);
                sb_puts(&sb, end_text((RrShotEnd)k));
                if (k == RR_SHOT_LOST && why) sb_printf(&sb, ": %s", why);
            }
            sb_putc(&sb, ')');
        }
        if (groups > PROJ_MAX_TRACKS) sb_printf(&sb, "; %zu more spawn ticks", groups - PROJ_MAX_TRACKS);
        if (!n) sb_puts(&sb, "not known (the preview of this move made no work of this file)");
        else sb_puts(&sb, " [preview ticks, 1 = the move's first]");
    }
    return sb_take(&sb);
}

/* 3. Animation: the shot's states with their steps and ticks. */
static char *anim_text(App *app, const ProjShot *s, const SgEntry *e)
{
    StrBuf sb;
    sb_init(&sb);
    sb_puts(&sb, "Animation:");
    if (!s->states.n)
        sb_printf(&sb, " not known (no fx row of the move tree is tied to %s)", s->stem ? s->stem : "this shot");
    for (size_t i = 0; i < s->states.n; i++) {
        const SgRef *r = &s->states.v[i];
        const SgItem *it = fx_item(e, r->group, r->anim);
        size_t nf = 0;
        CGFrame **frs = app_anim_frames(app, r->group, r->anim, &nf);
        int64_t ticks = 0;
        for (size_t f = 0; f < nf; f++) ticks += app_frame_dur(app, frs[f]);
        free(frs);
        sb_printf(&sb, "\n  %lld:%02lld %s: ", (long long)r->group, (long long)r->anim, it && it->name ? it->name : "");
        if (nf) sb_printf(&sb, "%zu steps, %lldF", nf, (long long)ticks);
        else sb_puts(&sb, "not known (the character has no animation for this state)");
    }
    return sb_take(&sb);
}

/* 4. Hitboxes: every step of the shot's states with an attack box, as the Boxes panel shows the box. */
static char *boxes_text(App *app, const ProjShot *s)
{
    StrBuf sb;
    sb_init(&sb);
    sb_puts(&sb, "Hitboxes:");
    size_t n = 0;
    for (size_t i = 0; i < s->states.n; i++) {
        const SgRef *r = &s->states.v[i];
        size_t nf = 0;
        CGFrame **frs = app_anim_frames(app, r->group, r->anim, &nf);
        for (size_t f = 0; f < nf; f++) {
            FrameBox *fb = app_get_frame_box(app, frs[f]->box);
            if (!app_has_attack_hitbox(fb)) continue;
            FrameBox copy = *fb; /* app_get_frame_box may hand out a scratch row the next call clears */
            for (size_t slot = 0; slot < 2; slot++) {
                HitBox *hb = NULL;
                int64_t idx = app_resolve_box_for_slot(app, &copy, APP_BOX_SLOT_ORDER[slot], &hb);
                if (idx <= 0) continue;
                n++;
                sb_printf(&sb, "\n  %lld:%02lld step %zu, FrameBox#%lld, %s: HitBox ID %lld", (long long)r->group,
                          (long long)r->anim, f + 1, (long long)frs[f]->box, APP_BOX_COLORS[slot].label, (long long)idx);
                if (hb)
                    sb_printf(&sb, "  X %lld  Half-W %lld  Y %lld  Half-H %lld", (long long)hb->x, (long long)hb->w,
                              (long long)hb->y, (long long)hb->h);
                else
                    sb_puts(&sb, "  (not known: no such row in the hit box table)");
            }
        }
        free(frs);
    }
    if (!s->states.n) sb_puts(&sb, " not known (the shot has no fx row, so no frames)");
    else if (!n) sb_puts(&sb, " none (no step of its states has an attack box)");
    return sb_take(&sb);
}

static void append_atck(App *app, StrBuf *sb, int64_t row)
{
    const char *name = c_data_intstr_get(&app->char_data->atck_names, row);
    sb_printf(sb, "%lld", (long long)row);
    if (name) sb_printf(sb, " %s", name);
    if (row >= 0 && (uint64_t)row < app->char_data->hit_data.n) {
        const HitData *hd = &app->char_data->hit_data.v[row];
        sb_printf(sb, " (damage %lld)", (long long)hd->damage);
    }
}

/* 5. Properties: the attack row and the fields the set routine writes. */
static char *props_text(App *app, const ProjShot *s)
{
    StrBuf sb;
    sb_init(&sb);
    IntVec rows = {0};
    for (size_t i = 0; i < s->states.n; i++) {
        const ActionEntry *act = find_action(app, s->states.v[i].group, s->states.v[i].anim);
        for (size_t k = 0; act && k < act->atck_candidates.n; k++) {
            bool have = false;
            for (size_t j = 0; j < rows.n && !have; j++) have = rows.v[j] == act->atck_candidates.v[k];
            if (!have) VEC_PUSH(&rows, act->atck_candidates.v[k]);
        }
    }
    if (rows.n) {
        sb_puts(&sb, "Attack row: ");
        for (size_t j = 0; j < rows.n; j++) {
            if (j) sb_puts(&sb, ", ");
            append_atck(app, &sb, rows.v[j]);
        }
    } else {
        /* the move's own projectile hits, from the catalog: which shot uses which is not known */
        size_t n = 0;
        for (size_t i = 0; app->current_move && i < app->current_move->hits.n; i++) {
            const McHit *h = app->current_move->hits.v[i];
            if (!h->effect) continue;
            sb_puts(&sb, n++ ? ", " : "Attack row: not known for this shot; the move's projectile rows: ");
            append_atck(app, &sb, h->atck_no);
        }
        if (!n) sb_puts(&sb, "Attack row: not known (no attack row is tied to the shot's states or the move's projectiles)");
    }
    VEC_FREE(&rows);
    sb_puts(&sb, "\nFields it writes on its fighter (master_w):");
    if (!s->stem) {
        sb_puts(&sb, " not known (no shot file is tied to this state)");
        return sb_take(&sb);
    }
    const StrMap *w = routine_run_shot_writes(s->stem, false, 0);
    size_t it = 0, n = 0;
    const char *field;
    SmapVal v;
    while (w && smap_next(w, &it, &field, &v)) {
        const StrList *at = v.p;
        sb_printf(&sb, "\n  %s: ", field);
        for (size_t k = 0; at && k < at->n; k++) sb_printf(&sb, "%s%s", k ? ", " : "", at->v[k]);
        n++;
    }
    if (!n) sb_printf(&sb, " none found in %s.c", s->stem);
    return sb_take(&sb);
}

static void build_block(App *app, const char *parent, ProjShot *s, const SgEntry *e)
{
    Tkc *tk = app->tk;
    char *text = block_title(s, e);
    const char *box = TKW(tk, "ttk::labelframe", parent, "shot", "-text", text, "-padding", "5");
    free(text);
    TKC(tk, "pack", box, "-fill", "x", "-padx", "4", "-pady", "3");
    tip(app, box, "proj_block");

    text = appears_text(app, s, e);
    line(app, box, text, "proj_appears", "0");
    free(text);
    text = anim_text(app, s, e);
    line(app, box, text, "proj_anim", "3 0");
    free(text);
    text = boxes_text(app, s);
    line(app, box, text, "proj_boxes", "3 0");
    free(text);
    text = props_text(app, s);
    line(app, box, text, "proj_props", "3 0");
    free(text);

    const char *bar = tkc_widget(tk, "ttk::frame", box, "buttons", (const char *)NULL);
    TKC(tk, "pack", bar, "-fill", "x", "-pady", "4 0");
    const char *go = tkc_path(tk, bar, "go");
    TKC(tk, "ttk::button", go, "-text", "Go to shot", "-command", tkc_command(tk, go, go_to_shot, s));
    TKC(tk, "pack", go, "-side", "left", "-padx", "0 6");
    tip(app, go, "proj_goto");
    if (!s->states.n) TKC(tk, go, "state", "disabled"); /* no fx row to go to */
    const char *show = tkc_path(tk, bar, "show");
    TKC(tk, "ttk::button", show, "-text", "Show with the move", "-command", tkc_command(tk, show, show_with_move, s));
    TKC(tk, "pack", show, "-side", "left");
    tip(app, show, "proj_show");
    const EdMove *em = app->current_editor_move;
    if (!em || (!em->row && !em->assist)) TKC(tk, show, "state", "disabled"); /* as the Preview whole move button */
}

/* ---- the tab ---- */

static void forget_tab(void *ctx)
{
    App *app = ctx;
    AppProjectiles *p = app->proj;
    app->proj_tab = NULL;
    if (!p) return;
    AppScrollers *all = &app->scrollers;
    for (size_t i = 0; i < all->n; i++) {
        if (all->v[i] != p->scroller) continue; /* the frame is freed: its pointer is only compared */
        memmove(&all->v[i], &all->v[i + 1], (all->n - i - 1) * sizeof all->v[0]);
        all->n--;
        break;
    }
    p->scroller = NULL;
    p->body = NULL;
    free(p->key);
    p->key = NULL;
}

static bool tab_selected(App *app)
{
    return app->proj_tab && TKC_TRY(app->tk, app->insp, "select") && !strcmp(tkc_result(app->tk), app->proj_tab);
}

static bool tab_changed(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    App *app = ctx;
    if (tab_selected(app)) app_refresh_projectiles(app, true);
    return false;
}

static void remove_tab(App *app)
{
    if (!app->proj_tab) return;
    Tkc *tk = app->tk;
    bool selected = tab_selected(app);
    tkc_destroy(tk, app->proj_tab); /* forget_tab runs */
    app->proj_tab = NULL;
    if (selected) TKC_TRY(tk, app->insp, "select", "0");
}

static void add_tab(App *app)
{
    Tkc *tk = app->tk;
    AppProjectiles *p = state(app);
    ScrollableFrame *sf = scrollable_frame_new(tk, app->insp);
    const char *path = scrollable_frame_path(sf);
    TKC(tk, app->insp, "add", path, "-text", "Projectiles");
    VEC_PUSH(&app->scrollers, sf);
    if (app->theme) scrollable_frame_recolor(sf, theme_c(app->theme, "bg"));
    tkc_on_destroy(tk, path, forget_tab, app);
    p->scroller = sf;
    p->body = scrollable_frame_inner(sf);
    app->proj_tab = path;
    if (!p->bound) {
        tkc_bind(tk, app->insp, "<<NotebookTabChanged>>", true, tab_changed, app);
        p->bound = true;
    }
}

void app_refresh_projectiles(App *app, bool force)
{
    if (!app->insp) return;
    Tkc *tk = app->tk;
    const SgEntry *e = NULL;
    ProjShots shots = collect(app, &e);
    if (!shots.n) {
        VEC_FREE(&shots);
        remove_tab(app);
        if (app->proj) shots_clear(&app->proj->shots);
        return;
    }
    if (!app->proj_tab) add_tab(app);
    AppProjectiles *p = state(app);
    char *key = signature(app, e, &shots);
    if (!force && p->key && !strcmp(p->key, key) && !tab_selected(app)) {
        free(key);
        shots_clear(&shots);
        VEC_FREE(&shots);
        return;
    }
    /* the old blocks go first: their buttons hold the old shots */
    if (TKC_TRY(tk, "winfo", "children", p->body)) {
        StrList children = tkc_result_list(tk);
        for (size_t i = 0; i < children.n; i++) tkc_destroy(tk, children.v[i]);
        strlist_free(&children);
    }
    shots_clear(&p->shots);
    VEC_FREE(&p->shots);
    p->shots = shots;
    free(p->key);
    p->key = key;
    for (size_t i = 0; i < p->shots.n; i++) build_block(app, p->body, p->shots.v[i], e);
}

void app_projectiles_free(App *app)
{
    AppProjectiles *p = app->proj;
    if (!p) return;
    shots_clear(&p->shots);
    VEC_FREE(&p->shots);
    free(p->key);
    if (p->have_funcs) csrc_funcs_free(&p->funcs);
    free(p);
    app->proj = NULL;
}
