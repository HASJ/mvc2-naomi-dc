/* state_groups_shots.c: the states of a group only a move's shots play, which the shot's code picks with a computed number
 * (Shinkuu Hadouken's beam: shl00_01.c `pl_char_set( ew, 25, no )`). See state_groups.h. New C, no Python behind it. */
#include "state_groups.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "constants.h"
#include "csrc.h"
#include "routine_run.h"

static bool number_literal(const char *text, int64_t *out)
{
    while (isspace((unsigned char)*text)) text++;
    if (!isdigit((unsigned char)*text)) return false;
    char *end = NULL;
    long long v = strtoll(text, &end, 0);
    while (end && (isspace((unsigned char)*end) || *end == 'u' || *end == 'U' || *end == 'l' || *end == 'L')) end++;
    if (!end || *end) return false;
    *out = v;
    return true;
}

/* The arguments of the call whose "(" is at open, up to its ")": malloc'ed copies; false without a closing ")". */
static bool call_args(const char *open, StrList *args)
{
    int depth = 0;
    const char *q = open;
    for (; *q; q++) {
        if (*q == '(') depth++;
        else if (*q == ')' && !--depth) break;
    }
    if (!*q) return false;
    char *inner = util_xstrndup(open + 1, (size_t)(q - open - 1));
    *args = c_data_split_top_level_commas(inner);
    free(inner);
    return true;
}

/* Calls of `name` in one line (not preceded by a name character, followed by "("): the "(" of each, in order. */
static const char *find_call(const char *text, const char *name, const char *from)
{
    size_t n = strlen(name);
    for (const char *q = strstr(from, name); q; q = strstr(q + 1, name)) {
        if (q > text && (isalnum((unsigned char)q[-1]) || q[-1] == '_')) continue;
        const char *r = q + n;
        if (isalnum((unsigned char)*r) || *r == '_') continue;
        while (*r == ' ' || *r == '\t') r++;
        if (*r == '(') return r;
    }
    return NULL;
}

static char *strip(const char *s)
{
    while (isspace((unsigned char)*s)) s++;
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1])) n--;
    return util_xstrndup(s, n);
}

/* A group argument: a number, or the name of an animation group (Char_Effect). -1 otherwise. */
static int64_t group_value(const char *arg, bool *lit)
{
    int64_t g;
    *lit = number_literal(arg, &g);
    if (*lit) return g;
    char *name = strip(arg);
    g = -1;
    for (size_t i = 0; i < CONSTANTS_N_ANIM_GROUPS && g < 0; i++)
        if (!strcmp(constants_anim_groups[i].name, name)) g = constants_anim_groups[i].id;
    free(name);
    return g;
}

SgShotSets state_groups_shot_sets(const char *stem)
{
    SgShotSets out = {0};
    const RrShotSrc *src = routine_run_shot_src(stem);
    size_t it = 0;
    const char *name;
    SmapVal v;
    while (src && smap_next(&src->funcs, &it, &name, &v)) {
        const CFunc *f = v.p;
        for (size_t l = 0; f && l < f->lines.n; l++) {
            const CLine *ln = &f->lines.v[l];
            for (const char *open = find_call(ln->text, "pl_char_set", ln->text); open; open = find_call(ln->text, "pl_char_set", open)) {
                StrList args = {0};
                if (!call_args(open, &args)) break;
                if (args.n == 3) {
                    SgShotSet s;
                    s.func = f->name;
                    s.line = ln->line;
                    s.group = group_value(args.v[1], &s.group_lit);
                    s.anim_lit = number_literal(args.v[2], &s.anim);
                    if (!s.anim_lit) s.anim = 0;
                    VEC_PUSH(&out, s);
                }
                strlist_free(&args);
            }
        }
    }
    return out;
}

bool state_groups_shot_stem(const char *func, char out[9])
{
    if (strncmp(func, "shl", 3) && strncmp(func, "pls", 3)) return false;
    for (int i = 3; i < 8; i++) { /* lower-case hex, as the files are named */
        if (i == 5 ? func[i] != '_' : !(isdigit((unsigned char)func[i]) || (func[i] >= 'a' && func[i] <= 'f'))) return false;
    }
    if (func[8] && func[8] != '_') return false;
    memcpy(out, func, 8);
    out[8] = '\0';
    return true;
}

/* A shot file the move reaches: its stem, whether the catalog's walk entered it (a routine of it is in funcs_seen), and
 * the routines of it the move reaches (a set). */
typedef struct {
    char stem[9];
    bool walked;
    StrList funcs;
} ShotFile;
typedef VEC(ShotFile) ShotFiles;

static ShotFile *shot_file(ShotFiles *files, const char *stem)
{
    for (size_t i = 0; i < files->n; i++)
        if (!strcmp(files->v[i].stem, stem)) return &files->v[i];
    ShotFile f;
    memset(&f, 0, sizeof f);
    memcpy(f.stem, stem, 9);
    VEC_PUSH(files, f);
    return &files->v[files->n - 1];
}

/* A routine name to read: the file ("s_pl00" or a shot's stem) and the name. */
typedef struct {
    char file[9];
    const char *name;
} Todo;
typedef VEC(Todo) TodoVec;

/* The set routines of shot files `fn` calls ("shl00_01_set( ... )", "pls1c_02_part_set( ... )", as the catalog's
 * ATCK_USE_RE reads a spawn): for each one of a file the walk did not enter, the routines its work goes through (the
 * `work_func` the set routine gives the new work, and every routine that one reaches by calls and jump tables). The
 * routines added are queued to be read in turn. */
static void follow_set_calls(const CFunc *fn, ShotFiles *files, TodoVec *todo)
{
    for (size_t l = 0; l < fn->lines.n; l++) {
        const char *t = fn->lines.v[l].text;
        for (const char *q = t; *q; q++) {
            char stem[9];
            if (q > t && (isalnum((unsigned char)q[-1]) || q[-1] == '_')) continue;
            if (!state_groups_shot_stem(q, stem)) continue;
            const char *r = q + 8;
            while (isalnum((unsigned char)*r) || *r == '_') r++;
            const char *end = r;
            while (*r == ' ' || *r == '\t') r++;
            if (*r != '(' || end - q < 12 || strncmp(end - 4, "_set", 4)) continue;
            char *set_name = util_xstrndup(q, (size_t)(end - q));
            q = end - 1;
            const RrShotSrc *src = routine_run_shot_src(stem);
            SmapVal v;
            ShotFile *f = shot_file(files, stem);
            if (f->walked || !src || !smap_get(&src->funcs, set_name, &v)) {
                free(set_name);
                continue;
            }
            CalcSet *reach = routine_run_reach_of(&src->funcs, set_name);
            char *text = csrc_func_text(v.p);
            const char *wf = strstr(text, "work_func");
            while (wf) { /* `ew->work_func = X ;`: the routine the new work runs */
                const char *p = wf + 9;
                while (*p == ' ' || *p == '\t') p++;
                if (*p == '=' && p[1] != '=') {
                    p++;
                    while (*p == ' ' || *p == '\t') p++;
                    const char *s = p;
                    while (isalnum((unsigned char)*p) || *p == '_') p++;
                    char *wfn = util_xstrndup(s, (size_t)(p - s));
                    CalcSet *more = routine_run_reach_of(&src->funcs, wfn);
                    size_t it = 0;
                    CalcSym k;
                    while (calc_set_next(more, &it, &k)) calc_set_add(reach, k);
                    calc_set_free(more);
                    free(wfn);
                }
                wf = strstr(wf + 9, "work_func");
            }
            free(text);
            size_t it = 0;
            CalcSym k;
            while (calc_set_next(reach, &it, &k)) {
                if (move_catalog_strset_has(&f->funcs, k)) continue;
                move_catalog_strset_add(&f->funcs, k);
                Todo td;
                memcpy(td.file, stem, 9);
                td.name = k;
                VEC_PUSH(todo, td);
            }
            calc_set_free(reach);
            free(set_name);
        }
    }
}

/* The shot files `m` reaches: those its walk entered (their routines in funcs_seen), then those whose set routine a
 * reached routine calls (the walk does not follow a set call in a condition, s_pl00.c:1563
 * `if( shl00_01_set( pl_w, no, x, y ) == 0 ){ }`). */
static ShotFiles move_shot_files(const McMove *m, const StrMap *char_funcs)
{
    ShotFiles files = {0};
    TodoVec todo = {0};
    char stem[9], own[9] = "";
    for (size_t i = 0; i < m->funcs_seen.n; i++)
        if (state_groups_shot_stem(m->funcs_seen.v[i], stem)) {
            ShotFile *f = shot_file(&files, stem);
            f->walked = true;
            move_catalog_strset_add(&f->funcs, m->funcs_seen.v[i]);
        }
    for (size_t i = 0; i < m->funcs_seen.n; i++) {
        Todo td;
        memcpy(td.file, state_groups_shot_stem(m->funcs_seen.v[i], stem) ? stem : own, 9);
        td.name = m->funcs_seen.v[i];
        VEC_PUSH(&todo, td);
    }
    StrList done = {0};
    for (size_t i = 0; i < todo.n; i++) { /* todo grows while it is read */
        Todo td = todo.v[i];
        char key[128];
        snprintf(key, sizeof key, "%s:%s", td.file, td.name);
        if (move_catalog_strset_has(&done, key)) continue;
        move_catalog_strset_add(&done, key);
        /* "" is the fighter's file: its routines are char_funcs */
        const RrShotSrc *src = td.file[0] ? routine_run_shot_src(td.file) : NULL;
        const StrMap *funcs = td.file[0] ? (src ? &src->funcs : NULL) : char_funcs;
        SmapVal v;
        if (funcs && smap_get(funcs, td.name, &v)) follow_set_calls(v.p, &files, &todo);
    }
    strlist_free(&done);
    VEC_FREE(&todo);
    return files;
}

SgShotGroups state_groups_move_shot_groups(const McMove *m, const StrMap *char_funcs)
{
    SgShotGroups out = {0};
    ShotFiles files = move_shot_files(m, char_funcs);
    for (size_t s = 0; s < files.n; s++) {
        const ShotFile *f = &files.v[s];
        SgShotSets sets = state_groups_shot_sets(f->stem);
        for (size_t i = 0; i < sets.n; i++) {
            const SgShotSet *c = &sets.v[i];
            if (c->group < 0 || c->anim_lit || !move_catalog_strset_has(&f->funcs, c->func)) continue;
            SgShotGroup *g = NULL;
            for (size_t k = 0; k < out.n && !g; k++)
                if (out.v[k].group == c->group) g = &out.v[k];
            if (!g) {
                SgShotGroup n = {c->group, {0}, false};
                VEC_PUSH(&out, n);
                g = &out.v[out.n - 1];
            }
            move_catalog_strset_add(&g->funcs, c->func);
            g->walked = g->walked || f->walked;
        }
        VEC_FREE(&sets);
    }
    for (size_t s = 0; s < files.n; s++) strlist_free(&files.v[s].funcs);
    VEC_FREE(&files);
    /* by group, ascending */
    for (size_t i = 1; i < out.n; i++)
        for (size_t k = i; k > 0 && out.v[k - 1].group > out.v[k].group; k--) {
            SgShotGroup t = out.v[k];
            out.v[k] = out.v[k - 1];
            out.v[k - 1] = t;
        }
    return out;
}

void state_groups_shot_groups_free(SgShotGroups *g)
{
    for (size_t i = 0; i < g->n; i++) strlist_free(&g->v[i].funcs);
    VEC_FREE(g);
}

bool state_groups_group_moves_play(SgFolder *const *folders, size_t n, int64_t group)
{
    for (size_t f = 0; f < n; f++)
        for (size_t e = 0; e < folders[f]->entries.n; e++) {
            const SgEntry *en = folders[f]->entries.v[e];
            if (strcmp(en->kind, "move")) continue;
            for (size_t i = 0; i < en->items.n; i++) {
                const SgItem *it = en->items.v[i];
                if (!strcmp(it->kind, "anim") && it->ref[0] == group && !it->effect) return true;
            }
        }
    return false;
}

static SgEntry *entry_by_key(SgFolder *const *folders, size_t n, const char *key)
{
    for (size_t f = 0; f < n; f++)
        for (size_t e = 0; e < folders[f]->entries.n; e++)
            if (!strcmp(folders[f]->entries.v[e]->key, key)) return folders[f]->entries.v[e];
    return NULL;
}

/* The sort key (i.kind == "hit", i.effect) of an entry's items, as state_groups_build.c sorts them. */
static int item_hit_effect_cmp(const void *pa, const void *pb, void *ctx)
{
    const SgItem *a = pa, *b = pb;
    int ka = !strcmp(a->kind, "hit") * 2 + a->effect, kb = !strcmp(b->kind, "hit") * 2 + b->effect;
    (void)ctx;
    return ka < kb ? -1 : ka > kb ? 1 : 0;
}

void state_groups_builder_shot_groups(SgBuilder *b)
{
    SgRefVec listed = {0};
    for (int f = 0; f < STATE_GROUPS_N_FOLDERS; f++)
        for (size_t e = 0; e < b->folders[f]->entries.n; e++) {
            const SgEntry *en = b->folders[f]->entries.v[e];
            for (size_t i = 0; i < en->items.n; i++)
                if (!strcmp(en->items.v[i]->kind, "anim")) state_groups_refset_add(&listed, en->items.v[i]->ref[0], en->items.v[i]->ref[1]);
        }
    /* the groups only shots play, as the tree stands before this pass */
    McIntVec moves_play = {0}, checked = {0};
    for (size_t i = 0; i < b->cat->moves.n; i++) {
        const McMove *m = b->cat->moves.v[i];
        if (!strcmp(m->key, STATE_GROUPS_UNASSIGNED_KEY)) continue;
        SgShotGroups gs = state_groups_move_shot_groups(m, b->char_funcs);
        for (size_t k = 0; k < gs.n; k++) {
            int64_t g = gs.v[k].group;
            if (state_groups_intset_has(&checked, g)) continue;
            state_groups_intset_add(&checked, g);
            if (state_groups_group_moves_play(b->folders, STATE_GROUPS_N_FOLDERS, g)) state_groups_intset_add(&moves_play, g);
        }
        state_groups_shot_groups_free(&gs);
    }
    for (size_t i = 0; i < b->cat->moves.n; i++) {
        const McMove *m = b->cat->moves.v[i];
        if (!strcmp(m->key, STATE_GROUPS_UNASSIGNED_KEY)) continue;
        SgShotGroups gs = state_groups_move_shot_groups(m, b->char_funcs);
        SgEntry *e = NULL;
        bool added = false;
        if (gs.n) {
            StrBuf key;
            sb_init(&key);
            sb_printf(&key, "%s@%s", m->key, m->form ? m->form : "");
            e = entry_by_key(b->folders, STATE_GROUPS_N_FOLDERS, key.s);
            sb_free(&key);
        }
        for (size_t k = 0; e && k < gs.n; k++) {
            int64_t g = gs.v[k].group;
            if (state_groups_home_group(g) || state_groups_intset_has(&moves_play, g)) continue;
            StrBuf note;
            sb_init(&note);
            sb_printf(&note, "its shot computes the number: any state of group %lld", (long long)g);
            SgRefVec refs = {0};
            for (size_t a = 0; a < b->acts.n; a++)
                if (b->acts.v[a]->group == g && !state_groups_refset_has(&listed, g, b->acts.v[a]->anim_idx))
                    state_groups_refset_add(&refs, g, b->acts.v[a]->anim_idx);
            for (size_t r = 0; r < refs.n; r++) {
                size_t before = e->items.n;
                state_groups_builder_add(b, e, state_groups_builder_anim_item(b, g, refs.v[r].anim, "shot", "", &gs.v[k].funcs, true, note.s));
                added = added || e->items.n != before;
            }
            VEC_FREE(&refs);
            sb_free(&note);
        }
        if (added) state_groups_stable_sort((void **)e->items.v, e->items.n, item_hit_effect_cmp, NULL);
        state_groups_shot_groups_free(&gs);
    }
    VEC_FREE(&moves_play);
    VEC_FREE(&checked);
    VEC_FREE(&listed);
}
