/* test_frame_data_cmd: frame_data_cmd against the values of frame_data.py, on the repo's own source.
 *
 * The cases are those of move_editor/test_frame_data.py (CommandNormalTests) and test_movelists.py (the parts of
 * PlainNormalPickTests and CommandMoveExtractionTests that call these functions directly). Every expected value is in
 * frame_data_cmd_cases.inc, which handoff/py/fd3_cases.py writes from the Python. The loops over characters
 * (test_dispatcher_plain_normals_are_not_rows, test_character_without_redirects_is_unchanged, test_every_character_parses)
 * are the Python tests' own assertions. source_cache_case checks that frame_data_clear_source_caches forgets the
 * command normals' source, as the Python's clear_source_caches forgets _NML_CACHE. */
#include <stdlib.h>
#include <string.h>

#include "frame_data.h"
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

/* clear_source_caches (frame_data.py): it also forgets the command normals' source (_NML_CACHE). On a copy of what the
 * reader needs under test_tmp(), Ryu's first lever test (src/s_pl00.c, "atck_lever & KEY_FORWARD", 6+HP) becomes
 * KEY_BACK: the cached answer stays 6+HP until frame_data_clear_source_caches, then the reader gives 4+HP. */

static bool has_command(const char *root, const char *command)
{
    FdCommandNormalVec v = frame_data_extract_command_normals(root, 0x00);
    bool found = false;
    for (size_t k = 0; k < v.n && !found; k++) found = !strcmp(v.v[k].command, command);
    frame_data_command_normals_free(&v);
    return found;
}

static void copy_to(const char *from_dir, const char *to_dir, const char *name)
{
    char *from = util_path_join(from_dir, name), *to = util_path_join(to_dir, name);
    size_t n;
    unsigned char *b = util_read_bytes(from, &n);
    if (!b || !util_write_bytes(to, b, n)) util_die("cannot copy %s to %s", from, to);
    free(b);
    free(from);
    free(to);
}

/* The move names of a character, cached by root: Ryu's Shoryuken is renamed in the copy of include/pl00_def.h under
 * root; the cached name stays until frame_data_clear_source_caches. */
static bool shouryu_is(const char *root, const char *want)
{
    StrMap names;
    SmapVal v;
    bool same;
    frame_data_move_names(root, 0x00, &names);
    same = smap_get(&names, "pl00_sp_shouryu", &v) && !strcmp(v.p, want);
    frame_data_move_names_free(&names);
    return same;
}

static void name_cache_case(const char *root, const char *def_dir)
{
    char *path = util_path_join(def_dir, "pl00_def.h"), *text = util_read_text(path), *at;
    frame_data_clear_source_caches();
    CHECK(shouryu_is(root, "Shoryuken"));
    at = text ? strstr(text, "/* Shoryuken */") : NULL;
    CHECK(at != NULL);
    if (at) {
        StrBuf sb;
        char *changed;
        sb_init(&sb);
        sb_putn(&sb, text, (size_t)(at - text));
        sb_puts(&sb, "/* Dragon Punch */");
        sb_puts(&sb, at + strlen("/* Shoryuken */"));
        changed = sb_take(&sb);
        if (!util_write_bytes(path, changed, strlen(changed))) util_die("cannot write %s", path);
        free(changed);
        CHECK(shouryu_is(root, "Shoryuken")); /* the cached names */
        frame_data_clear_source_caches();
        CHECK(shouryu_is(root, "Dragon Punch")); /* read from the changed file */
    }
    frame_data_clear_source_caches();
    free(text);
    free(path);
}

static void source_cache_case(void)
{
    char *root = util_path_join(test_tmp(), "frame_data_cmd_cache");
    char *sd = util_path_join(root, "src"), *id = util_path_join(root, "include");
    char *real_src = util_path_join(test_root(), "src"), *real_inc = util_path_join(test_root(), "include");
    char *path = util_path_join(sd, "s_pl00.c"), *text, *at, *changed;
    StrList hs;
    if (!util_mkdirs(sd) || !util_mkdirs(id)) util_die("cannot create %s", root);
    copy_to(real_src, sd, "s_pl00.c");
    hs = util_list_dir(real_inc, "pl*_def.h"); /* plXX_def.h and pl_def.h */
    for (size_t i = 0; i < hs.n; i++) copy_to(real_inc, id, hs.v[i]);
    strlist_free(&hs);
    frame_data_clear_source_caches();
    CHECK(has_command(root, "6+HP"));
    CHECK(!has_command(root, "4+HP"));
    text = util_read_text(path);
    at = text ? strstr(text, "atck_lever & KEY_FORWARD") : NULL;
    CHECK(at != NULL);
    if (at) {
        StrBuf sb;
        sb_init(&sb);
        sb_putn(&sb, text, (size_t)(at - text));
        sb_puts(&sb, "atck_lever & KEY_BACK");
        sb_puts(&sb, at + strlen("atck_lever & KEY_FORWARD"));
        changed = sb_take(&sb);
        if (!util_write_bytes(path, changed, strlen(changed))) util_die("cannot write %s", path);
        free(changed);
        CHECK(has_command(root, "6+HP")); /* the cached source */
        CHECK(!has_command(root, "4+HP"));
        frame_data_clear_source_caches();
        CHECK(!has_command(root, "6+HP")); /* the changed source */
        CHECK(has_command(root, "4+HP"));
    }
    name_cache_case(root, id);
    frame_data_clear_source_caches();
    free(text);
    free(path);
    free(real_src);
    free(real_inc);
    free(sd);
    free(id);
    free(root);
}

void suite_frame_data_cmd(void)
{
    lever_cases();
    cmd_cases();
    list_cases();
    plain_cases();
    loop_cases();
    frame_data_cmd_caches_clear();
    source_cache_case();
}
