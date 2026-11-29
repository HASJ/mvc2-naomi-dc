#include "move_preview.h"
#include "calc_core.h"
#include "src_stage.h"
#include "nml_cancels.h"
#include "test.h"
#include <stdio.h>
#include <stdlib.h>

void suite_preview_combo(void);

void suite_preview_combo(void)
{
    calc_root_set(test_root());
    CharSourceData cd = {0};
    char *err = NULL;
    bool loaded = c_data_load_character(test_root(), 0x12, &cd, &err);
    CHECK(loaded);
    if (err) fprintf(stderr, "%s\n", err);
    free(err);
    if (!loaded) return;
    FdPlDatCharData data = {0};
    frame_data_from_char_data(0x12, &cd, &data);
    const struct { const char *input; size_t n; int total; int anim[6]; } cases[] = {
        {"4LP, LP, LP, LP", 4, 101, {5,6,7,8}},
        {"4LP, LP, LP, HK, LP, LP", 6, 204, {5,6,7,10,11,12}},
        {"4LP, LP, HP, HK, LP, LP", 6, 208, {5,6,9,10,11,12}},
        {"4HP, LP, HP, HP, HP", 5, 143, {13,14,15,16,18}},
        {"4HP, LP, HP, LK, HP", 5, 140, {13,14,15,17,18}},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        GenRow row = gen_row_new("CMD", "Target Combo", cases[i].input);
        pyjson_obj_set(row.recipe, "kind", pyjson_new_cstr("combo"));
        GenState state = {20, cases[i].anim[cases[i].n-1], false};
        VEC_PUSH(&row.states, state);
        MovePreview p = {0};
        char *reason = NULL;
        bool ok = move_preview_build(test_root(), test_root(), &data, &row, &p, &reason);
        if (reason) fprintf(stderr, "%s: %s\n", cases[i].input, reason);
        CHECK(ok);
        if (ok) {
            fprintf(stderr, "%s: %d ticks\n", cases[i].input, p.total);
            CHECK(p.combo_guarded);
            CHECK_INT_EQ(p.total, cases[i].total);
            CHECK_INT_EQ(p.separate_flash, 0);
            size_t n = 0;
            int prev = -1;
            for (size_t j = 0; j < p.spans.n; j++) {
                CHECK_INT_EQ(p.spans.v[j].group, 20);
                int anim = p.spans.v[j].anim;
                if (anim != prev) {
                    CHECK(n < cases[i].n);
                    if (n < cases[i].n) CHECK_INT_EQ(anim, cases[i].anim[n]);
                    n++;
                    prev = anim;
                }
            }
            CHECK_INT_EQ(n, cases[i].n);
        }
        free(reason);
        move_preview_free(&p);
        if (i == 0) {
            /* Hit-stop duration must come from the selected attack data,
             * not the frame's ordinary animation counter. */
            CHECK(data.hit_data.n > 0x44);
            if (data.hit_data.n > 0x44) {
                int saved_stop = data.hit_data.v[0x44].hit_stop;
                data.hit_data.v[0x44].hit_stop++;
                reason = NULL;
                CHECK(move_preview_build(test_root(), test_root(), &data, &row, &p, &reason));
                CHECK_INT_EQ(p.total, cases[i].total + 1);
                free(reason);
                move_preview_free(&p);
                data.hit_data.v[0x44].hit_stop = saved_stop;
            }
            /* A valid route must reject an attack that never becomes active
             * and one whose cancellation window remains closed. */
            const FdFrames *starter = frame_data_frames(&data, 20, 5);
            CHECK(starter && starter->n);
            if (starter && starter->n) {
                int64_t *saved = util_xmalloc(data.rows.n * sizeof *saved);
                for (size_t j = 0; j < data.rows.n; j++) {
                    saved[j] = data.rows.v[j].atck;
                    data.rows.v[j].atck &= ~0x80;
                }
                reason = NULL;
                CHECK_INT_EQ(move_preview_build_status(test_root(), test_root(), &data, &row, &p, &reason),
                             MOVE_PREVIEW_INTERPRETER_FAILED);
                CHECK(reason && !p.total && !p.spans.n);
                free(reason);
                for (size_t j = 0; j < data.rows.n; j++) data.rows.v[j].atck = saved[j] | 0x20;
                reason = NULL;
                CHECK_INT_EQ(move_preview_build_status(test_root(), test_root(), &data, &row, &p, &reason),
                             MOVE_PREVIEW_INTERPRETER_FAILED);
                CHECK(reason && !p.total && !p.spans.n);
                free(reason);
                for (size_t j = 0; j < data.rows.n; j++) data.rows.v[j].atck = saved[j];
                free(saved);
            }
            /* The source mirror must be used; an explicit normal cancel
             * whitelist suppresses the original extended chain. */
            SrcStage stage = {0};
            SrcPatchErr e = {0};
            StrList written = {0};
            bool opened = src_stage_open(&stage, test_root(), 0x12, &e);
            CHECK(opened);
            if (opened) {
                reason = NULL;
                bool staged = move_preview_build(test_root(), stage.mirror, &data, &row, &p, &reason);
                if (reason) fprintf(stderr, "staged combo: %s\n", reason);
                CHECK(staged);
                if (staged) CHECK_INT_EQ(p.total, cases[i].total);
                free(reason);
                move_preview_free(&p);
                NmlRule rule = {0x44, 0, 1, NULL};
                CHECK(nml_cancels_set_rules(stage.mirror, 0x12, &rule, 1, &written, &e));
                reason = NULL;
                CHECK_INT_EQ(move_preview_build_status(test_root(), stage.mirror, &data, &row, &p, &reason),
                             MOVE_PREVIEW_CONTEXT_REQUIRED);
                CHECK(reason && !p.total && !p.spans.n);
                free(reason);
                src_stage_close(&stage);
            }
            strlist_free(&written);
            src_patch_err_free(&e);
        }
        gen_row_free(&row);
    }
    frame_data_free(&data);
    c_data_free(&cd);
}
