#include "move_preview.h"
#include "editor_data.h"
#include "calc_core.h"
#include "test.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void suite_preview_effect_lifecycle(void);

void suite_preview_effect_lifecycle(void)
{
    static const struct { int id; const char *name; } cases[] = {
        {0x11,"Grenade Launcher"}, {0x1f,"Cheer & Fire"}, {0x1b,"Kikoushou"},
        {0x0b,"Hyper Charging Star"}, {0x0b,"Charging Star (H)"}, {0x0b,"Stars & Stripes (H)"},
        {0x00,"Shinkuu Hadouken"}, {0x1e,"Messatsu Gou Hadou"}, {0x22,"Dark Shinkuu Hadouken"},
    };
    calc_root_set(test_root());
    for (size_t k = 0; k < sizeof cases / sizeof *cases; k++) {
        int id = cases[k].id, seen = 0;
        CharSourceData cd = {0}; char *err = NULL;
        bool loaded = c_data_load_character(test_root(),id,&cd,&err);
        CHECK(loaded); free(err); err = NULL;
        if (!loaded) continue;
        char *od = move_catalog_override_dir(test_root());
        McCatalog *cat = move_catalog_build_catalog(test_root(),id,NULL,true,NULL,od,&err);
        free(od); CHECK(cat != NULL); free(err); err = NULL;
        if (!cat) { c_data_free(&cd); continue; }
        EdMoves moves = {0};
        CHECK(editor_data_build_editor_moves(test_root(),id,&cd,cat,NULL,NULL,&moves,&err));
        free(err);
        FdPlDatCharData data = {0}; frame_data_from_char_data(id,&cd,&data);
        for (size_t i = 0; i < moves.n; i++) {
            EdMove *m = &moves.v[i];
            bool beam = id == 0x00 || id == 0x1e || id == 0x22;
            if (strncmp(m->label,cases[k].name,strlen(cases[k].name))) continue;
            if ((beam || id == 0x1b || (id == 0x0b && !strcmp(cases[k].name,"Hyper Charging Star"))) ?
                strcmp(m->category,"Hypers") : id == 0x0b ? strcmp(m->category,"Assists") :
                (strcmp(m->category,"Specials") && strcmp(m->category,"Assists"))) continue;
            seen++;
            MovePreview p = {0}; char *reason = NULL;
            MovePreviewStatus status = move_preview_build_editor_status(test_root(),test_root(),&data,m,&p,&reason);
            if (reason) fprintf(stderr,"%02x %s %s: %s\n",id,m->category,m->label,reason);
            CHECK_INT_EQ(status,MOVE_PREVIEW_MODELED);
            if (beam) {
                int total = id == 0x00 ? 184 : id == 0x1e ? 149 : 145;
                int start = id == 0x00 ? 4 : id == 0x1e ? 1 : 12;
                int end = id == 0x00 ? 5 : id == 0x1e ? 2 : 14;
                int change = id == 0x00 ? 136 : id == 0x1e ? 113 : 110;
                const MovePreviewSpan *first = move_preview_at(&p,0);
                const MovePreviewSpan *before = move_preview_at(&p,change-1);
                const MovePreviewSpan *after = move_preview_at(&p,change);
                const MovePreviewSpan *last = move_preview_at(&p,total-1);
                CHECK_INT_EQ(p.total,total);
                CHECK(first && first->group == 22 && first->anim == start);
                CHECK(before && before->group == 22 && before->anim == (id == 0x1e ? 8 : start));
                CHECK(after && after->group == 22 && after->anim == end);
                CHECK(last && last->group == 22 && last->anim == end);
                CHECK(!move_preview_at(&p,total));
                if (id == 0x1e) {
                    const MovePreviewSpan *a = move_preview_at(&p,70);
                    const MovePreviewSpan *b = move_preview_at(&p,71);
                    CHECK(a && a->group == 22 && a->anim == 1);
                    CHECK(b && b->group == 22 && b->anim == 8);
                }
                free(reason); move_preview_free(&p);
                continue;
            }
            if (id == 0x0b) {
                bool hyper = !strcmp(m->category,"Hypers");
                bool stars = !strcmp(m->label,"Stars & Stripes (H)");
                int total = hyper ? 126 : stars ? 73 : 74;
                const MovePreviewSpan *first = move_preview_at(&p,0);
                const MovePreviewSpan *last = move_preview_at(&p,total-1);
                CHECK_INT_EQ(p.total,total);
                CHECK_INT_EQ(p.assist_attack,!hyper);
                CHECK(first && first->group == (hyper ? 22 : 21) &&
                      first->anim == (hyper ? 12 : stars ? 10 : 14));
                CHECK(last && last->group == (hyper ? 22 : 21) &&
                      last->anim == (hyper ? 11 : stars ? 12 : 14));
                if (hyper) {
                    const MovePreviewSpan *a = move_preview_at(&p,64);
                    const MovePreviewSpan *b = move_preview_at(&p,65);
                    const MovePreviewSpan *c = move_preview_at(&p,105);
                    const MovePreviewSpan *d = move_preview_at(&p,106);
                    CHECK(a && a->group == 22 && a->anim == 12);
                    CHECK(b && b->group == 22 && b->anim == 9);
                    CHECK(c && c->group == 22 && c->anim == 9);
                    CHECK(d && d->group == 22 && d->anim == 11);
                } else if (stars) {
                    const MovePreviewSpan *a = move_preview_at(&p,62);
                    const MovePreviewSpan *b = move_preview_at(&p,63);
                    CHECK(a && a->group == 21 && a->anim == 10);
                    CHECK(b && b->group == 21 && b->anim == 12);
                }
                CHECK(!move_preview_at(&p,total));
                free(reason); move_preview_free(&p);
                continue;
            }
            if (id == 0x1b) {
                CHECK_INT_EQ(p.total,208);
                const MovePreviewSpan *start = move_preview_at(&p,71);
                const MovePreviewSpan *shot = move_preview_at(&p,72);
                const MovePreviewSpan *holding = move_preview_at(&p,149);
                const MovePreviewSpan *recover = move_preview_at(&p,150);
                const MovePreviewSpan *last = move_preview_at(&p,207);
                CHECK(start && start->group == 22 && start->anim == 0);
                CHECK(shot && shot->group == 22 && shot->anim == 3);
                CHECK(holding && holding->group == 22 && holding->anim == 3);
                CHECK(recover && recover->group == 22 && recover->anim == 4);
                CHECK(last && last->group == 22 && last->anim == 4);
                CHECK(!move_preview_at(&p,208));
                free(reason); move_preview_free(&p);
                continue;
            }
            bool assist = !strcmp(m->category,"Assists");
            bool light = strstr(m->label,"(LP)") != NULL;
            int start = id == 0x11 ? (light ? 15 : 16) : (light ? 3 : 4);
            int recovery = id == 0x11 ? (light ? 17 : 18) : (light ? 15 : 16);
            int change = id == 0x11 ? 57 : assist ? 32 : light ? 40 : 47;
            int total = id == 0x11 ? 77 : assist ? 58 : light ? 59 : 73;
            CHECK_INT_EQ(p.total,total);
            CHECK_INT_EQ(p.assist_attack,assist);
            if (id == 0x11 && !assist) CHECK(p.immediate_release);
            const MovePreviewSpan *before = move_preview_at(&p,change-1);
            const MovePreviewSpan *after = move_preview_at(&p,change);
            const MovePreviewSpan *last = move_preview_at(&p,total-1);
            CHECK(before && before->group == 21 && before->anim == start);
            CHECK(after && after->group == 21 && after->anim == recovery);
            CHECK(last && last->group == 21 && last->anim == recovery);
            CHECK(!move_preview_at(&p,total));
            free(reason); move_preview_free(&p);
        }
        CHECK_INT_EQ(seen,id == 0x11 || id == 0x1f ? 3 : 1);
        frame_data_free(&data); editor_data_moves_free(&moves); move_catalog_catalog_free(cat); c_data_free(&cd);
    }
}
