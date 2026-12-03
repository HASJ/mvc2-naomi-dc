/* shot_coverage: how well the move runner knows where a move's shots are (stage 1 of the projectiles view).
 *
 * usage: shot_coverage [--out DIR] [ID ...]
 *
 * For each character (ID in hex; without one, every character but Abyss, 18, 19 and 1a) it builds the preview of every
 * editor move and writes DIR/shot_coverage_<id>.txt, tab-separated, one record per line:
 *   M  category  label  input  total  tail  shots  anchor  anchor_why
 *                                                           a modeled move with at least one shot
 *   S  stem  set_func  first_tick  last_tick  alive  x_known  y_known  both_known  end  why
 *                                                           one per shot, under its move
 *   U  category  label  input  status  reason              a move not modeled with a state played by an effect
 *   T  modeled_moves  moves_with_shots  unmodeled_moves_with_fx  shots  alive  both_known  freed  left_screen  lost  cut
 *      open  anchored  differs  x_known                     the character's totals, last line
 * anchor (MovePreview.shots_anchor) says where the shots' positions come from: "anchored", a second run with the
 * fighter at its round-start x that plays the same move; "differs", that run failed or played another move, so the
 * ordinary run's; "plain", the ordinary run's, because the fighter's x was already known or the runner did not anchor.
 * anchor_why is MovePreview.shots_anchor_why ("-" when none): the reason of "differs" ("total differs", "states
 * differ", "ticks differ", "freeze ticks differ", or the anchored run's own failure), and for "plain" "x known",
 * "x held", "no facing" or "x unknowable". In T, anchored and differs count moves, x_known the shot ticks with x known.
 * Each T line, with the id in front, goes to standard output and to DIR/summary.txt. DIR defaults to
 * tools/c/build/shot_coverage under the repository root. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "calc_core.h"
#include "editor_data.h"
#include "gen_build.h"
#include "gen_page.h"
#include "mod_version.h"
#include "move_preview.h"
#include "util.h"

typedef struct {
    long modeled, with_shots, unmodeled_fx, shots, alive, both, freed, left, lost, cut, open, anchored, differs, x_known;
} Totals;

static const char *end_name(RrShotEnd e)
{
    switch (e) {
    case RR_SHOT_OPEN: return "open";
    case RR_SHOT_FREED: return "freed";
    case RR_SHOT_LEFT_SCREEN: return "left_screen";
    case RR_SHOT_LOST: return "lost";
    case RR_SHOT_CUT: return "cut";
    }
    return "?";
}

static const char *anchor_name(int a)
{
    switch (a) {
    case MOVE_PREVIEW_SHOTS_ANCHORED: return "anchored";
    case MOVE_PREVIEW_SHOTS_DIFFERS: return "differs";
    }
    return "plain";
}

static const char *status_name(MovePreviewStatus s)
{
    switch (s) {
    case MOVE_PREVIEW_MODELED: return "modeled";
    case MOVE_PREVIEW_MISSING_RECIPE: return "missing_recipe";
    case MOVE_PREVIEW_CONTEXT_REQUIRED: return "context_required";
    case MOVE_PREVIEW_INTERPRETER_FAILED: return "interpreter_failed";
    }
    return "?";
}

/* A field of a tab-separated line: tabs and line breaks become spaces, NULL and "" become "-". */
static void field(FILE *f, const char *s)
{
    fputc('\t', f);
    if (!s || !*s) {
        fputc('-', f);
        return;
    }
    for (; *s; s++) fputc(*s == '\t' || *s == '\n' || *s == '\r' ? ' ' : *s, f);
}

static bool has_effect_state(const EdMove *m)
{
    for (size_t i = 0; i < m->states.n; i++)
        if (m->states.v[i].effect) return true;
    return false;
}

static void count_shot(FILE *f, const MovePreviewShot *s, Totals *t)
{
    long x = 0, y = 0, both = 0;
    for (size_t k = 0; k < s->ticks.n; k++) {
        const MovePreviewShotTick *r = &s->ticks.v[k];
        x += r->x_known;
        y += r->y_known;
        both += r->x_known && r->y_known;
    }
    fputs("S", f);
    field(f, s->stem);
    field(f, s->set_func);
    fprintf(f, "\t%d\t%d\t%zu\t%ld\t%ld\t%ld\t%s", s->first_tick, s->last_tick, s->ticks.n, x, y, both, end_name(s->end));
    field(f, s->why);
    fputc('\n', f);
    t->shots++;
    t->alive += (long)s->ticks.n;
    t->both += both;
    t->x_known += x;
    switch (s->end) {
    case RR_SHOT_OPEN: t->open++; break;
    case RR_SHOT_FREED: t->freed++; break;
    case RR_SHOT_LEFT_SCREEN: t->left++; break;
    case RR_SHOT_LOST: t->lost++; break;
    case RR_SHOT_CUT: t->cut++; break;
    }
}

static void totals_line(FILE *f, const Totals *t)
{
    fprintf(f, "T\t%ld\t%ld\t%ld\t%ld\t%ld\t%ld\t%ld\t%ld\t%ld\t%ld\t%ld\t%ld\t%ld\t%ld\n", t->modeled, t->with_shots,
            t->unmodeled_fx, t->shots, t->alive, t->both, t->freed, t->left, t->lost, t->cut, t->open, t->anchored,
            t->differs, t->x_known);
}

/* One character: its report file and its totals. False when it cannot be loaded. */
static bool coverage(const char *root, int cid, const char *dir, Totals *t)
{
    CharSourceData cd = {0};
    char *err = NULL;
    McCatalog *cat = NULL;
    EdMoves moves = {0};
    FdPlDatCharData data = {0};
    bool ok = false;
    memset(t, 0, sizeof *t);
    if (!c_data_load_character(root, cid, &cd, &err)) goto out;
    char *od = move_catalog_override_dir(root);
    cat = move_catalog_build_catalog(root, cid, NULL, true, NULL, od, &err);
    free(od);
    if (!cat || !editor_data_build_editor_moves(root, cid, &cd, cat, NULL, NULL, &moves, &err)) goto out;
    frame_data_from_char_data(cid, &cd, &data);

    char name[64];
    snprintf(name, sizeof name, "shot_coverage_%02x.txt", cid);
    char *path = util_path_join(dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "shot_coverage: cannot write %s\n", path);
        free(path);
        goto out;
    }
    for (size_t i = 0; i < moves.n; i++) {
        const EdMove *m = &moves.v[i];
        MovePreview p = {0};
        char *reason = NULL;
        MovePreviewStatus st = move_preview_build_editor_status(root, root, &data, m, &p, &reason);
        if (st == MOVE_PREVIEW_MODELED) {
            t->modeled++;
            if (p.shots.n) {
                t->with_shots++;
                fputs("M", f);
                field(f, m->category);
                field(f, m->label);
                field(f, m->input);
                fprintf(f, "\t%d\t%d\t%zu\t%s", p.total, p.tail, p.shots.n, anchor_name(p.shots_anchor));
                field(f, p.shots_anchor_why);
                fputc('\n', f);
                t->anchored += p.shots_anchor == MOVE_PREVIEW_SHOTS_ANCHORED;
                t->differs += p.shots_anchor == MOVE_PREVIEW_SHOTS_DIFFERS;
                for (size_t k = 0; k < p.shots.n; k++) count_shot(f, &p.shots.v[k], t);
            }
        } else if (has_effect_state(m)) {
            t->unmodeled_fx++;
            fputs("U", f);
            field(f, m->category);
            field(f, m->label);
            field(f, m->input);
            field(f, status_name(st));
            field(f, reason);
            fputc('\n', f);
        }
        free(reason);
        move_preview_free(&p);
    }
    totals_line(f, t);
    ok = fclose(f) == 0;
    free(path);
out:
    if (!ok) fprintf(stderr, "shot_coverage %02x: %s\n", cid, err ? err : "failed");
    free(err);
    frame_data_free(&data);
    editor_data_moves_free(&moves);
    if (cat) move_catalog_catalog_free(cat);
    c_data_free(&cd);
    return ok;
}

int main(int argc, char **argv)
{
    const char *usage = "usage: shot_coverage [--out DIR] [ID ...]\n";
    const char *out = NULL;
    VEC(int) ids = {0};
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--out") && i + 1 < argc) {
            out = argv[++i];
        } else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            fputs(usage, stdout);
            return 0;
        } else {
            char *end = NULL;
            long id = strtol(argv[i], &end, 16);
            if (!*argv[i] || *end || id < 0 || id >= GEN_ALL_CHARS) {
                fprintf(stderr, "shot_coverage: not a character id: %s\n%s", argv[i], usage);
                return 2;
            }
            VEC_PUSH(&ids, (int)id);
        }
    }
    if (!ids.n)
        for (int id = 0; id < GEN_ALL_CHARS; id++)
            if (id != 0x18 && id != 0x19 && id != 0x1a) VEC_PUSH(&ids, id);

    char *root = mod_version_find_root(".");
    if (!root) {
        fputs("shot_coverage: no repository found above the current directory\n", stderr);
        return 2;
    }
    char *dir = out ? util_xstrdup(out) : util_path_join(root, "tools/c/build/shot_coverage");
    if (!util_mkdirs(dir)) {
        fprintf(stderr, "shot_coverage: cannot make %s\n", dir);
        return 2;
    }
    calc_root_set(root);
    gen_build_set_src_root(root);

    char *spath = util_path_join(dir, "summary.txt");
    FILE *summary = fopen(spath, "wb");
    if (!summary) {
        fprintf(stderr, "shot_coverage: cannot write %s\n", spath);
        return 2;
    }
    int failed = 0;
    for (size_t i = 0; i < ids.n; i++) {
        Totals t;
        if (!coverage(root, ids.v[i], dir, &t)) {
            failed++;
            continue;
        }
        printf("%02x\t", ids.v[i]);
        totals_line(stdout, &t);
        fflush(stdout);
        fprintf(summary, "%02x\t", ids.v[i]);
        totals_line(summary, &t);
    }
    fclose(summary);
    free(spath);
    free(dir);
    free(root);
    VEC_FREE(&ids);
    return failed ? 1 : 0;
}
