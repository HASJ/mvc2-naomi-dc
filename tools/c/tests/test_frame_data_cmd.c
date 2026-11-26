/* test_frame_data_cmd: frame_data_cmd against the values of frame_data.py, on the repo's own source.
 *
 * The cases are those of move_editor/test_frame_data.py (CommandNormalTests) and test_movelists.py (the parts of
 * PlainNormalPickTests and CommandMoveExtractionTests that call these functions directly). Every expected value is in
 * frame_data_cmd_cases.inc, which handoff/py/fd3_cases.py writes from the Python. The loops over characters
 * (test_dispatcher_plain_normals_are_not_rows, test_character_without_redirects_is_unchanged, test_every_character_parses)
 * are the Python tests' own assertions. */
#include <stdlib.h>
#include <string.h>

#include "frame_data_cmd.h"
#include "test.h"
#include "util.h"

void suite_frame_data_cmd(void);

typedef struct {
    const char *cond;
    const char *keys; /* joined by "," */
} Fd3LeverCase;

typedef struct {
    int cid;
    const char *command;
    int found;
    const char *state;
    int has_atck_no;
    long long atck_no;
    const char *atck_sym, *condition, *name;
} Fd3CmdCase;

typedef struct {
    int cid;
    const char *items; /* joined by "\n" */
} Fd3ListCase;

typedef struct {
    int cid;
    long long fgrp, level, group, anim;
    const char *sym;
    int has_atck;
    long long atck;
} Fd3PlainCase;

#include "frame_data_cmd_cases.inc"

#define N_OF(a) (sizeof(a) / sizeof((a)[0]))

static void lever_cases(void)
{
    for (size_t i = 0; i < N_OF(FD3_LEVER); i++) {
        const char *keys[4];
        size_t n = fd_lever_keys(FD3_LEVER[i].cond, keys);
        StrBuf sb;
        sb_init(&sb);
        for (size_t k = 0; k < n; k++) sb_printf(&sb, "%s%s", k ? "," : "", keys[k]);
        char *got = sb_take(&sb);
        CHECK_STR_EQ(got, FD3_LEVER[i].keys);
        free(got);
    }
}

static void cmd_cases(void)
{
    for (size_t i = 0; i < N_OF(FD3_CMD); i++) {
        const Fd3CmdCase *w = &FD3_CMD[i];
        FdCommandNormalVec v = frame_data_extract_command_normals(test_root(), w->cid);
        const FdCommandNormal *cn = NULL;
        for (size_t k = 0; k < v.n && !cn; k++)
            if (!strcmp(v.v[k].command, w->command)) cn = &v.v[k];
        CHECK_INT_EQ(cn != NULL, w->found);
        if (cn && w->found) {
            char *state = frame_data_command_normal_state(cn);
            CHECK_STR_EQ(state, w->state);
            free(state);
            CHECK_INT_EQ(cn->has_atck_no, w->has_atck_no);
            CHECK_INT_EQ(cn->atck_no, w->atck_no);
            CHECK_STR_EQ(cn->atck_sym, w->atck_sym);
            CHECK_STR_EQ(cn->condition, w->condition);
            CHECK_STR_EQ(cn->name, w->name);
        }
        frame_data_command_normals_free(&v);
    }
}

static void list_cases(void)
{
    for (size_t i = 0; i < N_OF(FD3_CMD_LISTS); i++) {
        FdCommandNormalVec v = frame_data_extract_command_normals(test_root(), FD3_CMD_LISTS[i].cid);
        StrBuf sb;
        sb_init(&sb);
        for (size_t k = 0; k < v.n; k++) sb_printf(&sb, "%s%s", k ? "\n" : "", v.v[k].command);
        char *got = sb_take(&sb);
        CHECK_STR_EQ(got, FD3_CMD_LISTS[i].items);
        free(got);
        frame_data_command_normals_free(&v);
    }
    for (size_t i = 0; i < N_OF(FD3_THROWS); i++) {
        FdExtraThrowVec v = frame_data_extract_extra_throws(test_root(), FD3_THROWS[i].cid);
        StrBuf sb;
        sb_init(&sb);
        for (size_t k = 0; k < v.n; k++) sb_printf(&sb, "%s%s %s", k ? "\n" : "", v.v[k].command, v.v[k].kind);
        char *got = sb_take(&sb);
        CHECK_STR_EQ(got, FD3_THROWS[i].items);
        free(got);
        frame_data_extra_throws_free(&v);
    }
    for (size_t i = 0; i < N_OF(FD3_COMBOS); i++) {
        FdTargetComboVec v = frame_data_extract_target_combos(test_root(), FD3_COMBOS[i].cid, NULL);
        StrBuf sb;
        sb_init(&sb);
        for (size_t k = 0; k < v.n; k++) sb_printf(&sb, "%s%s", k ? "\n" : "", v.v[k].notation);
        char *got = sb_take(&sb);
        CHECK_STR_EQ(got, FD3_COMBOS[i].items);
        free(got);
        frame_data_target_combos_free(&v);
    }
}

static void plain_cases(void)
{
    for (size_t i = 0; i < N_OF(FD3_PLAIN); i++) {
        const Fd3PlainCase *w = &FD3_PLAIN[i];
        FdPlainNormalVec v = frame_data_extract_plain_normals(test_root(), w->cid);
        const FdPlainNormal *p = NULL;
        for (size_t k = 0; k < v.n && !p; k++)
            if (v.v[k].fgrp == w->fgrp && v.v[k].level == w->level) p = &v.v[k];
        CHECK(p != NULL);
        if (p) {
            CHECK_INT_EQ(p->group, w->group);
            CHECK_INT_EQ(p->anim, w->anim);
            CHECK_STR_EQ(p->atck_sym, w->sym);
            CHECK_INT_EQ(p->has_atck_no, w->has_atck);
            CHECK_INT_EQ(p->atck_no, w->atck);
        }
        frame_data_plain_normals_free(&v);
    }
    /* test_character_without_redirects_is_unchanged: Strider's plain normals are the catalog's own. */
    FdPlainNormalVec v = frame_data_extract_plain_normals(test_root(), 0x05);
    for (size_t k = 0; k < v.n; k++) {
        CHECK_INT_EQ(v.v[k].group, v.v[k].fgrp);
        CHECK_INT_EQ(v.v[k].anim, v.v[k].level);
    }
    frame_data_plain_normals_free(&v);
}

static void loop_cases(void)
{
    /* test_dispatcher_plain_normals_are_not_rows */
    static const int disp[] = {0x22, 0x29, 0x2C, 0x36, 0x0A};
    for (size_t i = 0; i < N_OF(disp); i++) {
        FdCommandNormalVec v = frame_data_extract_command_normals(test_root(), disp[i]);
        for (size_t k = 0; k < v.n; k++) {
            const FdCommandNormal *cn = &v.v[k];
            int64_t natural = (!strcmp(cn->stance, "stand") ? 7 : !strcmp(cn->stance, "crouch") ? 9 : 11) + cn->pk;
            CHECK(!(cn->group == natural && cn->anim == cn->kase));
        }
        frame_data_command_normals_free(&v);
    }
    /* test_every_character_parses */
    for (int cid = 0; cid < 0x3B; cid++) {
        FdCommandNormalVec v = frame_data_extract_command_normals(test_root(), cid);
        for (size_t k = 0; k < v.n; k++) CHECK(v.v[k].command[0] && v.v[k].name[0]);
        frame_data_command_normals_free(&v);
    }
}

void suite_frame_data_cmd(void)
{
    lever_cases();
    cmd_cases();
    list_cases();
    plain_cases();
    loop_cases();
    frame_data_cmd_caches_clear();
}
