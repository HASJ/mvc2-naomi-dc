#include "move_preview.h"
#include "editor_data.h"
#include "calc_core.h"
#include "test.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void suite_preview_special_dispatch(void);

void suite_preview_special_dispatch(void)
{
    static const struct {
        const char *category, *label;
        int ticks, spans, anim;
        bool assist;
    } cases[] = {
        {"Specials", "Paper Planes (L)", 62, 10, 7, false},
        {"Specials", "Paper Planes (H)", 62, 10, 7, false},
        {"Assists", "Kobun Fire (H)", 85, 13, 4, true},
        {"Assists", "Kobun Fire (L)", 85, 13, 3, true},
    };
    int seen[sizeof cases / sizeof *cases] = {0};
    calc_root_set(test_root());
    CharSourceData cd = {0};
    char *err = NULL;
    bool loaded = c_data_load_character(test_root(), 0x3a, &cd, &err);
    CHECK(loaded);
    free(err);
    err = NULL;
    if (!loaded) return;
    char *od = move_catalog_override_dir(test_root());
    McCatalog *cat = move_catalog_build_catalog(test_root(), 0x3a, NULL, true, NULL, od, &err);
    free(od);
    CHECK(cat != NULL);
    free(err);
    err = NULL;
    if (!cat) { c_data_free(&cd); return; }
    EdMoves moves = {0};
    CHECK(editor_data_build_editor_moves(test_root(), 0x3a, &cd, cat, NULL, NULL, &moves, &err));
    free(err);
    FdPlDatCharData data = {0};
    frame_data_from_char_data(0x3a, &cd, &data);
    for (size_t i = 0; i < moves.n; i++) {
        const EdMove *m = &moves.v[i];
        for (size_t k = 0; k < sizeof cases / sizeof *cases; k++) {
            if (strcmp(cases[k].category, m->category) || strcmp(cases[k].label, m->label)) continue;
            seen[k]++;
            MovePreview p = {0};
            char *reason = NULL;
            MovePreviewStatus status = move_preview_build_editor_status(test_root(), test_root(), &data, m, &p, &reason);
            if (reason) fprintf(stderr, "%s: %s\n", m->label, reason);
            CHECK_INT_EQ(status, MOVE_PREVIEW_MODELED);
            CHECK(!reason);
            CHECK_INT_EQ(p.total, cases[k].ticks);
            CHECK_INT_EQ(p.spans.n, cases[k].spans);
            CHECK(p.assist_attack == cases[k].assist);
            if (!cases[k].assist) CHECK(p.fresh_entry);
            if (p.spans.n) {
                CHECK_INT_EQ(p.spans.v[0].group, 21);
                CHECK_INT_EQ(p.spans.v[0].anim, cases[k].anim);
            }
            CHECK(move_preview_at(&p, p.total - 1) != NULL);
            CHECK(!move_preview_at(&p, p.total));
            free(reason);
            move_preview_free(&p);
        }
    }
    for (size_t k = 0; k < sizeof cases / sizeof *cases; k++) CHECK_INT_EQ(seen[k], 1);
    frame_data_free(&data);
    editor_data_moves_free(&moves);
    move_catalog_catalog_free(cat);
    c_data_free(&cd);
}
