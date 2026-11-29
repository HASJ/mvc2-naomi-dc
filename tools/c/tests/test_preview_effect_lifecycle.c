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
        {0x11,"Grenade Launcher"}, {0x1f,"Cheer & Fire"},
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
            if (strncmp(m->label,cases[k].name,strlen(cases[k].name)) ||
                (strcmp(m->category,"Specials") && strcmp(m->category,"Assists"))) continue;
            seen++;
            MovePreview p = {0}; char *reason = NULL;
            MovePreviewStatus status = move_preview_build_editor_status(test_root(),test_root(),&data,m,&p,&reason);
            if (reason) fprintf(stderr,"%02x %s %s: %s\n",id,m->category,m->label,reason);
            CHECK_INT_EQ(status,MOVE_PREVIEW_MODELED);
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
        CHECK_INT_EQ(seen,3);
        frame_data_free(&data); editor_data_moves_free(&moves); move_catalog_catalog_free(cat); c_data_free(&cd);
    }
}
