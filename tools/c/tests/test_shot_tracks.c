/* Shot tracks (stage 1 of the projectiles view): the preview model of a move holds one track per shot it spawns, on the
 * preview's tick clock, and the fighter's position after each pass. Ryu's Shinkuu Hadouken (a hyper with a flash in the
 * middle) has shots; his first modeled normal has none. */
#include "move_preview.h"
#include "editor_data.h"
#include "calc_core.h"
#include "test.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void suite_shot_tracks(void);

typedef struct {
    CharSourceData cd;
    McCatalog *cat;
    EdMoves moves;
    FdPlDatCharData data;
} StRows;

static bool rows_open(StRows *g, int id)
{
    char *err = NULL;
    memset(g, 0, sizeof *g);
    calc_root_set(test_root());
    bool loaded = c_data_load_character(test_root(), id, &g->cd, &err);
    CHECK(loaded);
    free(err);
    err = NULL;
    if (!loaded) return false;
    char *od = move_catalog_override_dir(test_root());
    g->cat = move_catalog_build_catalog(test_root(), id, NULL, true, NULL, od, &err);
    free(od);
    CHECK(g->cat != NULL);
    free(err);
    err = NULL;
    if (!g->cat) { c_data_free(&g->cd); return false; }
    bool built = editor_data_build_editor_moves(test_root(), id, &g->cd, g->cat, NULL, NULL, &g->moves, &err);
    CHECK(built);
    free(err);
    frame_data_from_char_data(id, &g->cd, &g->data);
    return built;
}

static void rows_close(StRows *g)
{
    frame_data_free(&g->data);
    editor_data_moves_free(&g->moves);
    if (g->cat) move_catalog_catalog_free(g->cat);
    c_data_free(&g->cd);
}

static const EdMove *rows_find(const StRows *g, const char *category, const char *label_prefix)
{
    for (size_t i = 0; i < g->moves.n; i++)
        if (!strcmp(g->moves.v[i].category, category) &&
            !strncmp(g->moves.v[i].label, label_prefix, strlen(label_prefix))) return &g->moves.v[i];
    return NULL;
}

static MovePreviewStatus build_row(const StRows *g, const EdMove *m, MovePreview *p)
{
    char *reason = NULL;
    MovePreviewStatus st = move_preview_build_editor_status(test_root(), test_root(), &g->data, m, p, &reason);
    if (reason && st != MOVE_PREVIEW_MODELED) fprintf(stderr, "shot_tracks: %s %s: %s\n", m->category, m->label, reason);
    free(reason);
    return st;
}

/* (a) and (c): Shinkuu Hadouken is modeled, has shots, and every track is well formed and closed. */
static void test_shinkuu(const StRows *g)
{
    const EdMove *m = rows_find(g, "Hypers", "Shinkuu Hadouken");
    CHECK(m != NULL);
    if (!m) return;
    MovePreview p = {0};
    MovePreviewStatus status = build_row(g, m, &p);
    CHECK_INT_EQ(status, MOVE_PREVIEW_MODELED);
    CHECK(p.shots.n >= 1);
    for (size_t i = 0; i < p.shots.n; i++) {
        const MovePreviewShot *s = &p.shots.v[i];
        /* Ryu's own files: the beam (shl00_01) and its pls00_01 effect, which the plan's PLS lists also track. */
        CHECK(s->stem && (!strncmp(s->stem, "shl00_", 6) || !strncmp(s->stem, "pls00_", 6)));
        CHECK(s->ticks.n >= 1);
        if (!s->ticks.n) continue;
        CHECK(s->first_tick >= 0 && s->first_tick < p.total + p.tail);
        CHECK(s->first_tick == s->ticks.v[0].tick);
        CHECK(s->last_tick == s->ticks.v[s->ticks.n - 1].tick);
        for (size_t k = 1; k < s->ticks.n; k++) CHECK(s->ticks.v[k].tick > s->ticks.v[k - 1].tick);
        CHECK((s->end == RR_SHOT_LOST) == (s->why != NULL && s->why[0] != 0));
    }
    CHECK(p.fighter_pos.n >= 1 && p.fighter_pos.n <= (size_t)p.total);
    for (size_t k = 1; k < p.fighter_pos.n; k++) CHECK(p.fighter_pos.v[k].tick > p.fighter_pos.v[k - 1].tick);
    move_preview_free(&p);
}

/* (b) the first modeled move of category "Normals": no shot at all. */
static void test_normal(const StRows *g)
{
    bool found = false;
    for (size_t i = 0; i < g->moves.n && !found; i++) {
        const EdMove *m = &g->moves.v[i];
        if (strcmp(m->category, "Normals")) continue;
        MovePreview q = {0};
        char *reason = NULL;
        MovePreviewStatus st = move_preview_build_editor_status(test_root(), test_root(), &g->data, m, &q, &reason);
        free(reason);
        if (st == MOVE_PREVIEW_MODELED) {
            found = true;
            CHECK_INT_EQ(q.shots.n, 0);
            CHECK_INT_EQ(q.tail, 0);
        }
        move_preview_free(&q);
    }
    CHECK(found);
}

void suite_shot_tracks(void)
{
    StRows ryu;
    if (rows_open(&ryu, 0x00)) {
        test_shinkuu(&ryu);
        test_normal(&ryu);
    }
    rows_close(&ryu);
}
