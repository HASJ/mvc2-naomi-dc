#include "move_preview.h"
#include "editor_data.h"
#include "calc_core.h"
#include "test.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void suite_preview_fresh_main(void);

static void test_entry_and_input_context(void)
{
    static const struct { int id; const char *category, *label; int ticks, count; } cases[] = {
        {0x00,"Command Normals","Jumping Kick",34,1},
        {0x1e,"Command Normals","Hop Kick",27,1},
        {0x1e,"Specials","Ashura Senkuu F (PP)",68,1},
        {0x1e,"Specials","Ashura Senkuu F (KK)",61,1},
        {0x1e,"Specials","Ashura Senkuu B (PP)",44,1},
        {0x1e,"Specials","Ashura Senkuu B (KK)",48,1},
        {0x22,"Specials","Ashura Senkuu F (PP)",64,1},
        {0x22,"Specials","Ashura Senkuu F (KK)",57,1},
        {0x2f,"Normals","Stand HP",57,1},
        {0x2f,"Normals","Stand MP",53,1},
        {0x11,"Normals","Crouch HK",36,1},
        {0x1e,"Specials","Tenma Kuujinkyaku (LK)",13,1},
        {0x01,"Specials","Flying Powerbomb (LK)",79,1},
        {0x01,"Specials","Flying Powerbomb (HK)",95,1},
        {0x01,"Specials","Mecha Flying Powerbomb (LK)",95,1},
        {0x01,"Specials","Mecha Flying Powerbomb (HK)",155,1},
        {0x01,"Hypers","Final Atomic Buster",75,1},
        {0x01,"Assists","Flying Powerbomb (L)",79,1},
        {0x05,"Specials","Excalibur (LP)",99,1},
        {0x05,"Specials","Excalibur (HP)",57,1},
        {0x05,"Specials","Excalibur (LK)",22,1},
        {0x05,"Specials","Excalibur (HK)",22,1},
        {0x01,"Specials","Aerial Russian Slam (LK)",28,1},
        {0x01,"Specials","Aerial Russian Slam (HK)",44,1},
        {0x01,"Assists","Aerial Russian Slam (H)",44,1},
        {0x05,"Specials","Warp (Teleport) (LP)",32,1}, {0x05,"Specials","Warp (Teleport) (HP)",32,1},
        {0x05,"Specials","Warp (Teleport) (LK)",61,1}, {0x05,"Specials","Warp (Teleport) (HK)",61,1},
        {0x07,"Normals","Stand MP",24,1}, {0x07,"Normals","Stand MK",25,1},
        {0x07,"Command Normals","Jump Down HK (high)",35,1},
        {0x07,"Hypers","Fatal Claw",181,1},
        {0x07,"Hypers","Weapon X",122,1},
        {0x39,"Hypers","Weapon X",122,1},
        {0x07,"Specials","Berserker Barrage (LP)",42,1},
        {0x07,"Specials","Berserker Barrage (HP)",65,1},
        {0x39,"Specials","Berserker Barrage (LP)",42,1},
        {0x39,"Specials","Berserker Barrage (HP)",48,1},
        {0x07,"Hypers","Berserker Barrage X",175,1},
        {0x39,"Hypers","Berserker Barrage X",175,1},
        {0x09,"Hypers","Arctic Attack",215,1},
        {0x0c,"Hypers","Ultimate Web Throw",166,1},
        {0x1b,"Command Normals","Reishiki Kikou Ken",268,1},
        {0x21,"Hypers","Sonic Break",134,1},
        {0x0c,"Specials","Spider Sting (LP)",48,1},
        {0x0c,"Specials","Spider Sting (HP)",76,1},
        {0x0c,"Assists","Spider Sting (H)",76,1},
        {0x15,"Specials","Daichi no Kodomo (LK)",32,1},
        {0x15,"Specials","Daichi no Kodomo (HK)",32,1},
        {0x17,"Specials","Viper Beam (LP)",75,1},
        {0x17,"Specials","Viper Beam (HP)",102,1},
        {0x17,"Hypers","Hyper Viper Beam",273,1},
        {0x17,"Assists","Viper Beam (L)",75,1},
        {0x28,"Specials","Cajun Slash (LP)",41,1},
        {0x28,"Specials","Cajun Slash (HP)",70,1},
        {0x2d,"Command Normals","Dive Kick",50,1},
        {0x2e,"Command Normals","Dive Kick",24,1},
        {0x33,"Command Normals","Dive Kick",26,1},
        {0x36,"Command Normals","Jump Down HK (high)",21,1},
        {0x37,"Command Normals","Dive Kick",32,1},
        {0x39,"Command Normals","Jump Down HK (high)",36,1},
        {0x39,"Normals","Stand MP",24,1}, {0x39,"Normals","Stand MK",25,1},
        {0x1c,"Specials","Mega Buster (charged)",46,1}, {0x1c,"Assists","Mega Buster",46,2},
        {0x1d,"Specials","Roll Buster",63,1}, {0x1d,"Assists","Roll Buster",63,1},
        {0x2d,"Normals","Stand HP",41,1}, {0x2d,"Normals","Stand HK",65,1},
        {0x2d,"Normals","Crouch HP",46,1}, {0x2d,"Normals","Crouch HK",29,1},
        {0x2d,"Normals","Jump HP",33,1}, {0x2d,"Normals","Jump HK",37,1},
        {0x2d,"Command Normals","Jump HP (stick up)",33,1},
        {0x09,"Specials","Ice Avalanche (LK)",103,1}, {0x09,"Specials","Ice Avalanche (HK)",103,1},
        {0x09,"Specials","Ice Beam (LP)",67,1}, {0x09,"Specials","Ice Beam (HP)",64,1},
        {0x09,"Assists","Ice Beam (L)",67,2}, {0x09,"Assists","Ice Avalanche (L)",103,1},
        {0x17,"Command Normals","Forward HK (step in)",50,1},
        {0x20,"Normals","Jump LP",21,1}, {0x20,"Normals","Jump MP",21,1},
        {0x20,"Normals","Jump HP",24,1}, {0x20,"Normals","Jump LK",22,1},
        {0x20,"Normals","Jump MK",18,1}, {0x20,"Normals","Jump HK",25,1},
        {0x24,"Normals","Jump LP",23,1}, {0x24,"Normals","Jump MP",15,1},
        {0x24,"Normals","Jump HP",31,1}, {0x24,"Normals","Jump LK",21,1},
        {0x24,"Normals","Jump MK",28,1}, {0x24,"Normals","Jump HK",32,1},
        {0x27,"Normals","Jump LP",19,1}, {0x27,"Normals","Jump MP",15,1},
        {0x27,"Normals","Jump HP",26,1}, {0x27,"Normals","Jump LK",17,1},
        {0x27,"Normals","Jump MK",22,1}, {0x27,"Normals","Jump HK",27,1},
        {0x27,"Command Normals","Jump Up MK",30,1}, {0x27,"Command Normals","Jump Up HK",28,1},
        {0x2a,"Normals","Jump MP",47,1}, {0x2a,"Normals","Jump HP",34,1},
        {0x2a,"Normals","Jump MK",25,1}, {0x2a,"Normals","Jump HK",34,1},
        {0x2a,"Command Normals","Jump MP (stick up)",47,1},
        {0x2a,"Command Normals","Jump MP (stick down)",50,1},
    };
    int seen[sizeof cases / sizeof *cases] = {0};
    const int ids[] = {0x00,0x01,0x05,0x07,0x09,0x0c,0x11,0x15,0x17,0x1b,0x1c,0x1d,0x1e,0x20,0x21,0x22,0x24,0x27,0x28,0x2a,0x2d,0x2e,0x2f,0x33,0x36,0x37,0x39};
    for (size_t j = 0; j < sizeof ids / sizeof *ids; j++) {
        int id = ids[j];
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
            for (size_t k = 0; k < sizeof cases / sizeof *cases; k++) {
                if (cases[k].id != id || strcmp(cases[k].label,m->label) || strcmp(cases[k].category,m->category)) continue;
                seen[k]++;
                MovePreview p = {0}; char *reason = NULL;
                MovePreviewStatus status = move_preview_build_editor_status(test_root(),test_root(),&data,m,&p,&reason);
                if (reason) fprintf(stderr,"%02x %s: %s\n",id,m->label,reason);
                CHECK_INT_EQ(status,MOVE_PREVIEW_MODELED);
                CHECK_INT_EQ(p.total,cases[k].ticks);
                if (!strcmp(m->category,"Assists")) CHECK(p.assist_attack);
                else if ((id == 0x09 && strcmp(m->category,"Hypers")) || id == 0x01) CHECK(p.fresh_entry);
                if (id == 0x2a) CHECK(p.neutral_jump && !p.forward);
                if (strstr(m->label,"Ashura Senkuu")) CHECK(p.corner_whiff && p.fresh_entry && !p.forward);
                if (id == 0x01 && (strstr(m->label,"Flying Powerbomb") || !strcmp(m->label,"Final Atomic Buster"))) {
                    CHECK(p.corner_whiff && !p.forward);
                    CHECK(p.zangief_mecha == (strstr(m->label,"Mecha") != NULL));
                }
                if (id == 0x05 && strstr(m->label,"Excalibur"))
                    CHECK(p.corner_whiff && p.neutral_jump && p.fresh_entry && !p.forward);
                if (id == 0x20 || id == 0x24) CHECK(p.directional_jump == 1 && !p.neutral_jump);
                if (id == 0x27) CHECK(p.neutral_jump && !p.directional_jump);
                if (id == 0x0c && strstr(m->label,"Spider Sting") && p.spans.n) {
                    const MovePreviewSpan *last = &p.spans.v[p.spans.n - 1];
                    CHECK_INT_EQ(last->group,21);
                    CHECK_INT_EQ(last->anim,strstr(m->label,"(LP)") ? 5 : 6);
                }
                if ((id == 0x07 || id == 0x39) && !strcmp(m->label,"Weapon X")) {
                    CHECK(p.corner_whiff);
                    CHECK(p.spans.n && p.spans.v[0].group == 22);
                    CHECK(!p.forward);
                }
                if ((id == 0x07 || id == 0x39) && strstr(m->label,"Berserker Barrage")) {
                    bool hyper = !strcmp(m->category, "Hypers");
                    int level = strstr(m->label, "(HP)") != NULL;
                    bool alternate = false;
                    CHECK(p.corner_whiff && p.fresh_entry && !p.forward);
                    CHECK(p.spans.n && p.spans.v[0].group == (hyper ? 22 : 21));
                    CHECK(p.spans.n && p.spans.v[0].anim == (hyper ? 5 : 22 + (id == 0x07 ? level : 0)));
                    for (size_t n = 0; n < p.spans.n; n++)
                        if (p.spans.v[n].group == (hyper ? 22 : 21) &&
                            p.spans.v[n].anim == (hyper ? 8 : 28 + level)) alternate = true;
                    CHECK(alternate);
                }
                if (id == 0x17 && strstr(m->label,"Viper Beam") && p.spans.n) {
                    const MovePreviewSpan *last = &p.spans.v[p.spans.n - 1];
                    bool hyper = !strcmp(m->category,"Hypers");
                    CHECK_INT_EQ(last->group,hyper ? 22 : 21);
                    CHECK_INT_EQ(last->anim,hyper ? 2 : 5);
                }
                if (id == 0x2a && !strcmp(m->category,"Command Normals") && p.spans.n) {
                    CHECK_INT_EQ(p.spans.v[0].group,11);
                    CHECK_INT_EQ(p.spans.v[0].anim,strstr(m->label,"stick up") ? 7 : 6);
                }
                CHECK(move_preview_at(&p,p.total-1) != NULL);
                CHECK(!move_preview_at(&p,p.total));
                free(reason); move_preview_free(&p);
            }
        }
        frame_data_free(&data); editor_data_moves_free(&moves); move_catalog_catalog_free(cat); c_data_free(&cd);
    }
    for (size_t k = 0; k < sizeof cases / sizeof *cases; k++) CHECK_INT_EQ(seen[k],cases[k].count);
}

void suite_preview_fresh_main(void)
{
    static const struct { int id; const char *label; int total; } cases[] = {
        {0x0a,"Stand HP",48}, {0x0a,"Jump LP",15}, {0x0a,"Jump MP",15},
        {0x0a,"Jump HP",26}, {0x0a,"Jump LK",23}, {0x0a,"Jump MK",24},
        {0x0a,"Jump HK",26},
        {0x0b,"Stand HP",47}, {0x0b,"Crouch MP",29}, {0x0b,"Crouch HP",40},
        {0x0b,"Jump HP",41},
        {0x12,"Back + standing HP",21}, {0x12,"Shiden (LP)",64},
        {0x12,"Shiden (HP)",67}, {0x12,"Plasma Field",72},
        {0x37,"Stand MK",48}, {0x37,"Crouch MK",46}, {0x37,"Jump HK",47},
        {0x37,"Saotome Dynamite (LP)",74}, {0x37,"Saotome Dynamite (HP)",74},
    };
    bool seen[sizeof cases / sizeof *cases] = {0};
    const int ids[] = {0x0a,0x0b,0x12,0x37};
    calc_root_set(test_root());
    for (size_t j = 0; j < sizeof ids / sizeof *ids; j++) {
        int id = ids[j];
        CharSourceData cd = {0};
        char *err = NULL;
        bool loaded = c_data_load_character(test_root(), id, &cd, &err);
        CHECK(loaded);
        free(err);
        if (!loaded) continue;
        char *od = move_catalog_override_dir(test_root());
        McCatalog *cat = move_catalog_build_catalog(test_root(), id, NULL, true, NULL, od, &err);
        free(od);
        CHECK(cat != NULL);
        free(err);
        if (!cat) { c_data_free(&cd); continue; }
        EdMoves moves = {0};
        CHECK(editor_data_build_editor_moves(test_root(), id, &cd, cat, NULL, NULL, &moves, &err));
        free(err);
        FdPlDatCharData data = {0};
        frame_data_from_char_data(id, &cd, &data);
        for (size_t i = 0; i < moves.n; i++) {
            const EdMove *m = &moves.v[i];
            if (!m->row) continue;
            size_t k;
            for (k = 0; k < sizeof cases / sizeof *cases; k++)
                if (cases[k].id == id && !strcmp(cases[k].label,m->label)) break;
            if (k == sizeof cases / sizeof *cases) continue;
            CHECK(!seen[k]);
            seen[k] = true;
            MovePreview p = {0};
            char *reason = NULL;
            bool ok = move_preview_build(test_root(), test_root(), &data, m->row, &p, &reason);
            if (reason) fprintf(stderr, "%02x %s: %s\n", id, m->label, reason);
            CHECK(ok && !reason);
            CHECK(p.fresh_entry);
            CHECK_INT_EQ(p.total, cases[k].total);
            CHECK(p.spans.n && move_preview_at(&p, p.total - 1));
            CHECK(!move_preview_at(&p, p.total));
            free(reason);
            move_preview_free(&p);
        }
        frame_data_free(&data);
        editor_data_moves_free(&moves);
        move_catalog_catalog_free(cat);
        c_data_free(&cd);
    }
    for (size_t i = 0; i < sizeof seen / sizeof *seen; i++) CHECK(seen[i]);
    test_entry_and_input_context();
}
