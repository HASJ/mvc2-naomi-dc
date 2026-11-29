#include "move_preview.h"
#include "editor_data.h"
#include "calc_core.h"
#include "test.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void suite_preview_throw_geometry(void);

void suite_preview_throw_geometry(void)
{
    static const struct { int id, button, ticks, spans; const char *input; } cases[]={
        {0x0f,1,77,25,"j.4/6+HP/HK"},
        {0x17,2,46,8,"j.2/4/6+HK"},
        {0x24,1,25,4,"j.4/6+HP/HK"},
        {0x2e,1,62,10,"j.4/6+HP"},
        {0x33,1,74,16,"j.4/6+HP"},
        {0x14,1,51,11,"j.4/6+HP"},
        {0x15,1,132,26,"j.4/6+HP"},
        {0x21,1,66,8,"j.4/6+HP"},
        {0x25,1,50,7,"j.2/4/6+HP"},
        {0x01,2,132,10,"3+HK"},
        {0x06,2,46,6,"1/3+HK"},
        {0x12,2,78,7,"j.4/6+HK"},
    };
    calc_root_set(test_root());
    for (size_t k=0;k<sizeof cases/sizeof *cases;k++) {
        CharSourceData cd={0}; char *err=NULL;
        int id=cases[k].id;
        bool loaded=c_data_load_character(test_root(),id,&cd,&err);
        CHECK(loaded); free(err); err=NULL;
        if (!loaded) continue;
        char *od=move_catalog_override_dir(test_root());
        McCatalog *cat=move_catalog_build_catalog(test_root(),id,NULL,true,NULL,od,&err);
        free(od); CHECK(cat!=NULL); free(err); err=NULL;
        if (!cat) { c_data_free(&cd); continue; }
        EdMoves moves={0}; FdPlDatCharData d={0};
        CHECK(editor_data_build_editor_moves(test_root(),id,&cd,cat,NULL,NULL,&moves,&err));
        free(err); frame_data_from_char_data(id,&cd,&d);
        unsigned found=0;
        for (size_t i=0;i<moves.n;i++) {
            const EdMove *m=&moves.v[i];
            if (!m->row || strcmp(m->category,"Throws") ||
                strcmp(m->row->input,cases[k].input)) continue;
            found++;
            MovePreview p={0}; char *reason=NULL;
            MovePreviewStatus st=move_preview_build_status(test_root(),test_root(),&d,m->row,&p,&reason);
            if (st!=MOVE_PREVIEW_MODELED) fprintf(stderr,"AIR %02x: %s\n",id,reason?reason:"unknown");
            CHECK_INT_EQ(st,MOVE_PREVIEW_MODELED);
            if (st==MOVE_PREVIEW_MODELED) {
                CHECK_INT_EQ(p.total,cases[k].ticks);
                CHECK_INT_EQ(p.spans.n,cases[k].spans);
                if (cases[k].input[0]=='j') {
                    CHECK_INT_EQ(p.air_throw_button,cases[k].button);
                    CHECK(p.fresh_entry);
                }
                CHECK(p.crouch_throw == (cases[k].input[0]!='j'));
                CHECK_INT_EQ(p.spans.v[0].group,15);
                CHECK(move_preview_at(&p,p.total-1)!=NULL);
                CHECK(move_preview_at(&p,p.total)==NULL);
            }
            free(reason); move_preview_free(&p);
            if (id==0x14 || id==0x15 || id==0x21 || id==0x25 || id==1) {
                /* A potentially lethal held hit must not be previewed
                 * as a successful ordinary release. */
                for (size_t j=0;j<d.hit_data.n;j++) d.hit_data.v[j].damage=144;
                reason=NULL;
                CHECK_INT_EQ(move_preview_build_status(test_root(),test_root(),&d,m->row,&p,&reason),
                             MOVE_PREVIEW_INTERPRETER_FAILED);
                CHECK(reason && strstr(reason,"held hit requires additional damage context"));
                CHECK_INT_EQ(p.total,0);
                free(reason); move_preview_free(&p);
            }
            /* A valid input and reviewed catch number alone cannot
             * admit a throw when its actual source reach is removed. */
            for (size_t j=0;j<d.frame_boxes.n;j++) d.frame_boxes.v[j].atck_box2=0;
            reason=NULL;
            CHECK_INT_EQ(move_preview_build_status(test_root(),test_root(),&d,m->row,&p,&reason),
                         MOVE_PREVIEW_INTERPRETER_FAILED);
            CHECK_INT_EQ(p.total,0);
            free(reason); move_preview_free(&p);
        }
        CHECK_INT_EQ(found,1);
        frame_data_free(&d); editor_data_moves_free(&moves); move_catalog_catalog_free(cat); c_data_free(&cd);
    }
}
