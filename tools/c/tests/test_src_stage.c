/* Tests of lib/src_stage (tools/move_editor/src_stage.py). The Python has no test file of its own; its cases are in
 * the tests of the modules that use it, ported here with the Python's literals:
 *  - test_char_props.py StageTests.test_20_stage_op_preflight_commit;
 *  - test_frame_data.py UnisonEntriesTests.test_the_stage_reads_its_mirror (a stage on the real tree: it only reads
 *    the tree, and its mirror is under test_tmp());
 *  - test_editor.py test_25_stage_preflight_backup_commit_on_a_scratch_repo, which needs no Tk;
 *  - test_nml_cancels.py StageTests test_01 to test_06 (a stage of Ryu on a copy with the rule region emptied).
 * Added: describe(), the refusals of run_op, stage_files, the mirror's folder, frame_data_timer_source_files, and
 * nml_cancels_normals on a stage's mirror of Ryu against the real root.
 * Every mirror is made under <build>/test_tmp/src_stage, and every write goes to a copy under it. Left in Python: the
 * other cases of test_editor.py and test_char_workspace.py that use a stage reach it through the Tk app
 * (app.src_stage). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "backup_git.h"
#include "char_props.h"
#include "frame_data.h"
#include "nml_cancels.h"
#include "pyre.h"
#include "src_stage.h"
#include "test.h"
#include "util.h"

void suite_src_stage(void);

static StrList W;
static SrcPatchErr E;

static void rm_tree(const char *dir)
{
    char pat[MAX_PATH * 2];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    snprintf(pat, sizeof pat, "%s\\*", dir);
    h = FindFirstFileA(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            char sub[MAX_PATH * 2];
            if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, "..")) continue;
            snprintf(sub, sizeof sub, "%s\\%s", dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) rm_tree(sub);
            else {
                SetFileAttributesA(sub, FILE_ATTRIBUTE_NORMAL);
                DeleteFileA(sub);
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryA(dir);
}

static unsigned char *read_all(const char *path, size_t *len)
{
    unsigned char *b = util_read_bytes(path, len);
    if (!b) util_die("cannot read %s", path);
    return b;
}

static void put_bytes(const char *path, const void *data, size_t len)
{
    if (!util_write_bytes(path, data, len)) util_die("cannot write %s", path);
}

static bool same_file(const char *path, const unsigned char *b, size_t n)
{
    size_t m;
    unsigned char *now = read_all(path, &m);
    bool same = m == n && !memcmp(now, b, n);
    free(now);
    return same;
}

static void copy_rel(const char *tmp, const char *rel)
{
    char *from = backup_git_path_join(test_root(), rel), *to = backup_git_path_join(tmp, rel);
    if (util_file_exists(from)) {
        size_t n;
        unsigned char *b = read_all(from, &n);
        char *dir = util_xstrdup(to), *slash = strrchr(dir, '\\');
        if (slash) *slash = 0;
        util_mkdirs(dir);
        put_bytes(to, b, n);
        free(b);
        free(dir);
    }
    free(from);
    free(to);
}

static char *fresh_dir(const char *name)
{
    char *base = backup_git_path_join(test_tmp(), "src_stage"), *tmp = backup_git_path_join(base, name);
    free(base);
    rm_tree(tmp);
    if (!util_mkdirs(tmp)) util_die("cannot create %s", tmp);
    return tmp;
}

/* test_char_props.py's temp_repo: the character's own files and char_props.files_for */
static char *cp_temp_repo(int cid, const char *name)
{
    char *tmp = fresh_dir(name), own[32], def[32];
    StrList cpf = char_props_files_for(cid);
    snprintf(own, sizeof own, "src/s_pl%02x.c", cid);
    snprintf(def, sizeof def, "include/pl%02x_def.h", cid);
    copy_rel(tmp, own);
    copy_rel(tmp, "src/chrdef.c");
    copy_rel(tmp, "src/sel_light.c");
    copy_rel(tmp, "src/sel_label.c");
    copy_rel(tmp, def);
    for (size_t i = 0; i < cpf.n; i++) copy_rel(tmp, cpf.v[i]);
    strlist_free(&cpf);
    return tmp;
}

/* test_editor.py's _temp_repo: the files of src_stage.stage_files, and every include/plXX_def.h, which the C readers
 * of frame_data take from the copy (the Python's from the real tree) */
static char *ed_temp_repo(int cid, const char *name)
{
    char *tmp = fresh_dir(name);
    StrList rel = src_stage_stage_files(cid);
    for (size_t i = 0; i < rel.n; i++) copy_rel(tmp, rel.v[i]);
    for (int ch = 0; ch < 0x3B; ch++) {
        char hdr[32];
        snprintf(hdr, sizeof hdr, "include/pl%02x_def.h", ch);
        copy_rel(tmp, hdr);
    }
    strlist_free(&rel);
    return tmp;
}

static void set_mirror_base(void)
{
    char *base = backup_git_path_join(test_tmp(), "src_stage");
    if (!util_mkdirs(base)) util_die("cannot create %s", base);
    src_stage_set_temp_dir(base);
    free(base);
}

static bool is_type(const SrcPatchErr *e, const char *type)
{
    return e->type && !strcmp(e->type, type);
}

/* the one path of a list, or "" */
static const char *only(const StrList *l)
{
    return l->n == 1 ? l->v[0] : "";
}

static int64_t prop_value(const CharProps *cp, const char *id)
{
    CharProp *p = char_props_get(cp, id);
    if (!p) util_die("no property %s", id);
    return p->value;
}

static int64_t read_prop(const char *root, int cid, const char *id)
{
    CharProps cp = {0};
    SrcPatchErr e = {0};
    int64_t v;
    if (!char_props_read_character(root, cid, &cp, &e)) util_die("read_character: %s", e.msg);
    v = prop_value(&cp, id);
    char_props_free(&cp);
    return v;
}

static const FdAssistInfo *slot_of(const FdAssists *a, const char *slot)
{
    for (size_t i = 0; i < a->n; i++)
        if (!strcmp(a->v[i].slot, slot)) return &a->v[i];
    util_die("no slot %s", slot);
    return NULL;
}

static const FdPersonalSite *entry_of(const FdPersonalSites *s, int64_t entry)
{
    for (size_t i = 0; i < s->n; i++)
        if (s->v[i].slot == entry) return &s->v[i];
    return NULL;
}

static bool site_same(const FdPersonalSite *a, const FdPersonalSite *b)
{
    return !strcmp(a->macro, b->macro) && a->has_level == b->has_level && (!a->has_level || a->level == b->level);
}

/* ---- test_char_props.py ---- */

static void test_20_stage_op_preflight_commit(void)
{
    char *tmp = cp_temp_repo(0x05, "t20"), *chrmove = backup_git_path_join(tmp, "src/chrmove.c");
    SrcStage stage;
    SrcOp op = SRC_OP("prop", "airjump_n");
    size_t n;
    unsigned char *orig = read_all(chrmove, &n);
    bool kind = false;
    StrList bf;
    CharProps cp = {0};
    CHECK(src_stage_open(&stage, tmp, 0x05, &E));
    for (int i = 0; i < SRC_STAGE_N_KINDS; i++) kind = kind || !strcmp(src_stage_kinds[i], "prop");
    CHECK(kind);
    op.has_value = true;
    op.value = CHAR_PROPS_INT(2);
    CHECK(src_stage_apply(&stage, &op, &W, &E));
    CHECK_INT_EQ(W.n, 1);
    CHECK(src_stage_properties(&stage, &cp, &E));
    CHECK_INT_EQ(prop_value(&cp, "airjump_n"), 2);
    char_props_free(&cp);
    CHECK_INT_EQ(read_prop(tmp, 0x05, "airjump_n"), 1);
    CHECK(same_file(chrmove, orig, n));
    bf = src_stage_backup_files(&stage);
    CHECK_INT_EQ(bf.n, 1);
    CHECK_STR_EQ(only(&bf), chrmove);
    strlist_free(&bf);
    op.value = CHAR_PROPS_INT(9);
    src_patch_err_free(&E);
    CHECK(!src_stage_apply(&stage, &op, &W, &E));
    CHECK(is_type(&E, "SrcPatchError"));
    CHECK_INT_EQ(stage.ops.n, 1);
    src_patch_err_free(&E);
    CHECK(src_stage_preflight(&stage, &E));
    CHECK(src_stage_commit(&stage, &W, &E));
    CHECK_INT_EQ(W.n, 1);
    CHECK_STR_EQ(only(&W), chrmove);
    CHECK_INT_EQ(read_prop(tmp, 0x05, "airjump_n"), 2);
    /* staged on a changed file: preflight still passes (the property is found by name), a missing table is refused */
    CHECK(src_stage_reset(&stage, NULL, 0, &E));
    op = SRC_OP("prop", "walk_fwd");
    op.has_value = true;
    op.value = CHAR_PROPS_INT(900);
    CHECK(src_stage_apply(&stage, &op, &W, &E));
    put_bytes(chrmove, "/* emptied */\n", 14);
    CHECK(!src_stage_preflight(&stage, &E));
    CHECK(is_type(&E, "SrcPatchError"));
    src_patch_err_free(&E);
    src_stage_close(&stage);
    char_props_clear_cache();
    free(orig);
    free(chrmove);
    rm_tree(tmp);
    free(tmp);
}

static void test_coil_drain_staging(void)
{
    char *tmp = cp_temp_repo(0x30,"coil_drain"), *file = backup_git_path_join(tmp,"src/shl30_01.c");
    SrcStage stage;
    SrcOp op = SRC_OP("prop","coil:health_loss");
    size_t n;
    unsigned char *original = read_all(file,&n);
    CharProps cp = {0};
    CHECK(src_stage_open(&stage,tmp,0x30,&E));
    op.has_value = true;
    op.value = CHAR_PROPS_INT(7);
    CHECK(src_stage_apply(&stage,&op,&W,&E));
    CHECK_INT_EQ(stage.ops.n,1);
    CHECK(same_file(file,original,n));
    CHECK(src_stage_properties(&stage,&cp,&E));
    const CharConstant *c = char_props_constant(&cp,"coil:health_loss");
    CHECK(c && c->value == 7);
    char_props_free(&cp);
    StrList backup = src_stage_backup_files(&stage);
    CHECK_INT_EQ(backup.n,1);
    CHECK_STR_EQ(only(&backup),file);
    strlist_free(&backup);
    op.value = CHAR_PROPS_INT(145);
    CHECK(!src_stage_apply(&stage,&op,&W,&E));
    src_patch_err_free(&E);
    CHECK_INT_EQ(stage.ops.n,1);
    CHECK(src_stage_preflight(&stage,&E));
    CHECK(src_stage_commit(&stage,&W,&E));
    CHECK(!same_file(file,original,n));
    CHECK(src_stage_reset(&stage,NULL,0,&E));
    CHECK(src_stage_properties(&stage,&cp,&E));
    c = char_props_constant(&cp,"coil:health_loss");
    CHECK(c && c->value == 7);
    char_props_free(&cp);
    src_stage_close(&stage);
    char_props_clear_cache();
    free(original);
    free(file);
    rm_tree(tmp);
    free(tmp);
}

/* Closing a stage forgets the source files char_props kept from its mirror (a new mirror folder per load) and keeps the
 * ones of every other root. */
static void test_close_forgets_the_mirror_files(void)
{
    char *tmp = cp_temp_repo(0x05, "cache_forget");
    SrcStage stage;
    CharProps cp = {0};
    size_t own;
    char_props_clear_cache();
    CHECK(char_props_read_character(tmp, 0x05, &cp, &E));
    char_props_free(&cp);
    own = char_props_cache_count();
    CHECK(own > 0);
    CHECK(src_stage_open(&stage, tmp, 0x05, &E));
    CHECK(src_stage_properties(&stage, &cp, &E));
    char_props_free(&cp);
    CHECK(char_props_cache_count() > own);
    src_stage_close(&stage);
    CHECK_INT_EQ(char_props_cache_count(), own);
    char_props_clear_cache();
    rm_tree(tmp);
    free(tmp);
}

/* ---- test_frame_data.py ---- */

static void test_the_stage_reads_its_mirror(void)
{
    const int cid = 0x2F;
    const int64_t entry = 3;
    const char *macro = "pl2f_sp_homura"; /* Silver Samurai: one of the entries his third slot picks from */
    FdPersonalSites source = {0}, staged = {0}, again = {0};
    SrcStage stage;
    SrcOp op = SRC_OP("unison", "gamma");
    const FdPersonalSite *se;
    frame_data_unison_entries(test_root(), cid, &source);
    se = entry_of(&source, entry);
    CHECK(se != NULL);
    if (se) CHECK(strcmp(se->macro, macro) != 0);
    CHECK(src_stage_open(&stage, test_root(), cid, &E));
    src_stage_unison_entries(&stage, &staged);
    CHECK_INT_EQ(staged.n, source.n);
    for (size_t i = 0; i < source.n && i < staged.n; i++) {
        CHECK_INT_EQ(staged.v[i].slot, source.v[i].slot);
        CHECK(site_same(&staged.v[i], &source.v[i]));
    }
    op.macro = macro;
    op.entry = SRC_PATCH_INT(entry);
    CHECK(src_stage_apply(&stage, &op, &W, &E));
    CHECK(W.n > 0);
    src_stage_unison_entries(&stage, &staged);
    se = entry_of(&staged, entry);
    CHECK(se != NULL);
    if (se) CHECK_STR_EQ(se->macro, macro);
    CHECK_INT_EQ(staged.n, source.n);
    for (size_t i = 0; i < source.n; i++) {
        const FdPersonalSite *s = entry_of(&staged, source.v[i].slot);
        if (source.v[i].slot == entry) continue;
        CHECK(s != NULL);
        if (s) CHECK(site_same(s, &source.v[i]));
    }
    frame_data_unison_entries(test_root(), cid, &again);
    CHECK_INT_EQ(again.n, source.n);
    for (size_t i = 0; i < source.n && i < again.n; i++) CHECK(site_same(&again.v[i], &source.v[i]));
    src_stage_close(&stage);
    frame_data_personal_sites_free(&source);
    frame_data_personal_sites_free(&staged);
    frame_data_personal_sites_free(&again);
}

/* ---- test_editor.py ---- */

static void test_25_stage_preflight_backup_commit_on_a_scratch_repo(void)
{
    char *tmp = ed_temp_repo(0x00, "t25"), *chrdef = backup_git_path_join(tmp, "src/chrdef.c");
    SrcStage stage;
    SrcOp op = SRC_OP("offset", "beta");
    size_t n;
    unsigned char *orig = read_all(chrdef, &n);
    StrList bf;
    FdAssists a = {0};
    CHECK(src_stage_open(&stage, tmp, 0x00, &E));
    op.has_value = true;
    op.value = CHAR_PROPS_INT(77);
    CHECK(src_stage_apply(&stage, &op, &W, &E));
    bf = src_stage_backup_files(&stage);
    CHECK_INT_EQ(bf.n, 1);
    CHECK_STR_EQ(only(&bf), chrdef);
    strlist_free(&bf);
    CHECK(same_file(chrdef, orig, n)); /* staging wrote nothing real */
    CHECK(src_stage_preflight(&stage, &E));
    CHECK(src_stage_commit(&stage, &W, &E));
    CHECK_INT_EQ(W.n, 1);
    CHECK_STR_EQ(only(&W), chrdef);
    CHECK(!same_file(chrdef, orig, n));
    frame_data_parse_assist_details(tmp, 0x00, &a);
    CHECK_INT_EQ(slot_of(&a, "beta")->offset, 77);
    CHECK(src_stage_reset(&stage, NULL, 0, &E));
    CHECK_INT_EQ(stage.ops.n, 0);
    src_stage_assists(&stage, &a);
    CHECK_INT_EQ(slot_of(&a, "beta")->offset, 77); /* the stage restarts from the saved files */

    /* the source changed since the edit was staged: the slot cannot be found any more */
    op = SRC_OP("offset", "alpha");
    op.has_value = true;
    op.value = CHAR_PROPS_INT(5);
    CHECK(src_stage_apply(&stage, &op, &W, &E));
    put_bytes(chrdef, "/* emptied */\n", 14);
    CHECK(!src_stage_preflight(&stage, &E));
    CHECK(is_type(&E, "SrcPatchError"));
    src_patch_err_free(&E);
    src_stage_close(&stage);
    frame_data_assists_free(&a);
    free(orig);
    free(chrdef);
    rm_tree(tmp);
    free(tmp);
}

/* ---- added ---- */

static void check_describe(const SrcOp *op, const char *want)
{
    char *d = src_stage_op_describe(op);
    CHECK_STR_EQ(d, want);
    free(d);
}

static void test_describe_and_refusals(void)
{
    SrcOp op = SRC_OP("offset", "beta");
    NmlRule rules[2] = {{1, 2, 3, NULL}, {4, 5, 6, NULL}};
    char *tmp = ed_temp_repo(0x07, "refuse");
    check_describe(&op, "offset beta");
    op.has_value = true;
    op.value = CHAR_PROPS_INT(77);
    check_describe(&op, "offset beta value=77");
    op = SRC_OP("unison", "gamma");
    op.macro = "pl2f_sp_homura";
    op.level = SRC_PATCH_INT(2);
    op.entry = SRC_PATCH_INT(3);
    op.twin = false;
    check_describe(&op, "unison gamma macro=pl2f_sp_homura level=2 entry=3 twin=False");
    op = SRC_OP("counter", "alpha");
    op.twin = false;
    check_describe(&op, "counter alpha");
    op = SRC_OP("prop", "gravity");
    op.has_value = true;
    op.value = CHAR_PROPS_FLOAT(0.5);
    check_describe(&op, "prop gravity value=0.5");
    op.value = CHAR_PROPS_FLOAT(2.0);
    check_describe(&op, "prop gravity value=2.0");
    op = SRC_OP("nml", "rules");
    op.has_rules = true;
    op.rules = rules;
    op.n_rules = 2;
    check_describe(&op, "nml rules 2 rule(s)");
    op.n_rules = 0;
    check_describe(&op, "nml rules 0 rule(s)");

    /* run_op: an op with no value, an unknown kind and a timer the source does not have */
    op = SRC_OP("offset", "beta");
    CHECK(!src_stage_run_op(tmp, 0x07, &op, &W, &E));
    CHECK(is_type(&E, "SrcPatchError"));
    CHECK_STR_EQ(E.msg, "cannot apply offset beta: not a known change");
    CHECK_INT_EQ(W.n, 0);
    src_patch_err_free(&E);
    op = SRC_OP("bogus", "x");
    CHECK(!src_stage_run_op(tmp, 0x07, &op, &W, &E));
    CHECK_STR_EQ(E.msg, "cannot apply bogus x: not a known change");
    src_patch_err_free(&E);
    op = SRC_OP("timer", "pl07_sp_nothing");
    op.has_value = true;
    op.value = CHAR_PROPS_INT(10);
    CHECK(!src_stage_run_op(tmp, 0x07, &op, &W, &E));
    CHECK(is_type(&E, "SrcPatchError"));
    CHECK_STR_EQ(E.msg, "pl07_sp_nothing has no timer in the source any more; read the timers again");
    src_patch_err_free(&E);
    rm_tree(tmp);
    free(tmp);
}

static void test_timer_op_and_a_refusal_stages_nothing(void)
{
    char *tmp = ed_temp_repo(0x07, "timer"), *own = backup_git_path_join(tmp, "src/s_pl07.c");
    SrcStage stage;
    SrcOp op = SRC_OP("timer", "pl07_sp_charge");
    FdTimers t = {0};
    int64_t old = -1;
    size_t n;
    unsigned char *orig = read_all(own, &n);
    CHECK(src_stage_open(&stage, tmp, 0x07, &E));
    src_stage_timers(&stage, &t);
    for (size_t i = 0; i < t.n; i++)
        if (!strcmp(t.v[i].macro, "pl07_sp_charge")) old = t.v[i].frames;
    CHECK(old > 0);
    op.has_value = true;
    op.value = CHAR_PROPS_INT(old + 30);
    CHECK(src_stage_apply(&stage, &op, &W, &E));
    CHECK_INT_EQ(stage.ops.n, 1);
    src_stage_timers(&stage, &t);
    for (size_t i = 0; i < t.n; i++)
        if (!strcmp(t.v[i].macro, "pl07_sp_charge")) CHECK_INT_EQ(t.v[i].frames, old + 30);
    /* the same value again changes nothing: not kept */
    CHECK(src_stage_apply(&stage, &op, &W, &E));
    CHECK_INT_EQ(W.n, 0);
    CHECK_INT_EQ(stage.ops.n, 1);
    /* a refusal stages nothing */
    op = SRC_OP("offset", "beta");
    op.has_value = true;
    op.value = CHAR_PROPS_INT(70000);
    CHECK(!src_stage_apply(&stage, &op, &W, &E));
    CHECK(is_type(&E, "SrcPatchError"));
    src_patch_err_free(&E);
    CHECK_INT_EQ(stage.ops.n, 1);
    /* reset with the stage's own ops replays them on a fresh copy */
    CHECK(src_stage_reset(&stage, &stage.ops.v[0].op, 1, &E));
    CHECK_INT_EQ(stage.ops.n, 1);
    CHECK_STR_EQ(stage.ops.v[0].op.key, "pl07_sp_charge");
    CHECK_INT_EQ(stage.touched.n, 1);
    CHECK_STR_EQ(stage.touched.n ? stage.touched.v[0] : "", "src/s_pl07.c");
    CHECK(same_file(own, orig, n));
    src_stage_close(&stage);
    frame_data_timers_free(&t);
    free(orig);
    free(own);
    rm_tree(tmp);
    free(tmp);
}

static void test_stage_files_and_the_mirror(void)
{
    StrList f = src_stage_stage_files(0x1C), g;
    const char *want_head[] = {"src/s_pl1c.c", "src/chrdef.c", "src/sel_light.c", "src/sel_label.c",
                               "include/pl1c_def.h"};
    SrcStage stage;
    char *base = backup_git_path_join(test_tmp(), "src_stage"), *mirror;
    bool pl_com = false;
    CHECK(f.n >= 6);
    for (size_t i = 0; i < 5 && i < f.n; i++) CHECK_STR_EQ(f.v[i], want_head[i]);
    for (size_t i = 0; i < f.n; i++) {
        for (size_t k = i + 1; k < f.n; k++) CHECK(strcmp(f.v[i], f.v[k]) != 0); /* each once */
        pl_com = pl_com || !strcmp(f.v[i], "src/pl_com.c");
    }
    CHECK(pl_com);
    strlist_free(&f);
    f = src_stage_stage_files(0x05);
    g = (StrList){0};
    for (size_t i = 0; i < f.n; i++)
        if (!strcmp(f.v[i], "src/shl05_00.c")) strlist_push(&g, f.v[i]);
    CHECK_INT_EQ(g.n, 1);
    CHECK_INT_EQ(f.n > 5 ? 1 : 0, 1);
    if (f.n > 5) CHECK_STR_EQ(f.v[5], "src/shl05_00.c");
    strlist_free(&g);
    strlist_free(&f);

    CHECK(src_stage_open(&stage, test_root(), 0x1C, &E));
    mirror = util_xstrdup(stage.mirror);
    CHECK(!strncmp(mirror, base, strlen(base)));
    CHECK(!strncmp(mirror + strlen(base), "\\mvc2_src_pl1c_", 15));
    CHECK_INT_EQ(strlen(mirror), strlen(base) + 15 + 8);
    {
        char *p = backup_git_path_join(mirror, "src/s_pl1c.c"), *q = backup_git_path_join(mirror, "src/pl_com.c");
        char *h = backup_git_path_join(mirror, "include/pl3a_def.h");
        CHECK(util_file_exists(p));
        CHECK(util_file_exists(q));
        CHECK(util_file_exists(h)); /* every header, for the C move names */
        free(p);
        free(q);
        free(h);
    }
    src_stage_close(&stage);
    CHECK(!util_file_exists(mirror));
    CHECK(stage.mirror == NULL);
    free(mirror);
    free(base);
}

/* a reset whose copy fails keeps the staged ops, as the Python's reset raises in _copy_files before it clears them.
 * A source file that is gone is skipped by the copy (the Python's src.exists() test), so the copy's src/chrdef.c
 * becomes a folder: it exists and cannot be copied (the Python's copyfile raises an OSError there too). */
static void test_reset_whose_copy_fails_keeps_the_ops(void)
{
    char *tmp = ed_temp_repo(0x00, "reset_fail"), *chrdef = backup_git_path_join(tmp, "src/chrdef.c");
    SrcStage stage;
    SrcOp op = SRC_OP("offset", "beta");
    CHECK(src_stage_open(&stage, tmp, 0x00, &E));
    op.has_value = true;
    op.value = CHAR_PROPS_INT(77);
    CHECK(src_stage_apply(&stage, &op, &W, &E));
    CHECK(DeleteFileA(chrdef));
    CHECK(CreateDirectoryA(chrdef, NULL));
    CHECK(!src_stage_reset(&stage, NULL, 0, &E));
    CHECK(is_type(&E, "OSError"));
    src_patch_err_free(&E);
    CHECK_INT_EQ(stage.ops.n, 1);
    if (stage.ops.n) CHECK_STR_EQ(stage.ops.v[0].op.key, "beta");
    CHECK_INT_EQ(stage.touched.n, 1);
    CHECK_STR_EQ(stage.touched.n ? stage.touched.v[0] : "", "src/chrdef.c");
    src_stage_close(&stage);
    free(chrdef);
    rm_tree(tmp);
    free(tmp);
}

/* frame_data_timer_source_files, added for src_stage */
static void test_timer_source_files(void)
{
    StrList f = {0};
    frame_data_timer_source_files(0x1C, &f);
    CHECK_INT_EQ(f.n, 2);
    if (f.n == 2) {
        CHECK_STR_EQ(f.v[0], "s_pl1c.c");
        CHECK_STR_EQ(f.v[1], "s_pl1c.c");
    }
    frame_data_timer_source_files(0x05, &f);
    CHECK_INT_EQ(f.n, 1);
    if (f.n == 1) CHECK_STR_EQ(f.v[0], "shl05_00.c");
    frame_data_timer_source_files(0x00, &f); /* Ryu: none */
    CHECK_INT_EQ(f.n, 0);
    strlist_free(&f);
}

/* ---- test_nml_cancels.py StageTests ---- */

/* test_nml_cancels.py's temp_repo(RYU): a copy of stage_files(char_id) with the rule region of src/pl_com.c emptied
 * and its line endings made LF (the Python decodes the bytes as UTF-8 with errors="replace" and encodes them again;
 * src/pl_com.c is ASCII, so the bytes are kept here) */
static char *nml_temp_repo(int cid, const char *name)
{
    char *tmp = fresh_dir(name), *p, *text, *lf;
    StrList rel = src_stage_stage_files(cid);
    PyRe *re = pyre_cached("(/\\*\\s*NML_CANCEL_RULES_BEGIN\\s*\\*/).*?(/\\*\\s*NML_CANCEL_RULES_END\\s*\\*/)", PYRE_S);
    PyReMatch *m;
    size_t n, j = 0;
    StrBuf sb;
    for (size_t i = 0; i < rel.n; i++) copy_rel(tmp, rel.v[i]);
    strlist_free(&rel);
    p = backup_git_path_join(tmp, "src/pl_com.c");
    text = (char *)read_all(p, &n);
    lf = malloc(n + 1);
    if (!lf) util_die("out of memory");
    for (size_t i = 0; i < n; i++)
        if (!(text[i] == '\r' && i + 1 < n && text[i + 1] == '\n')) lf[j++] = text[i];
    lf[j] = 0;
    m = pyre_search(re, lf, 0, PYRE_END);
    if (!m) util_die("no NML_CANCEL_RULES region in %s", p);
    sb_init(&sb);
    sb_printf(&sb, "%.*s", (int)pyre_m_end(m, 1), lf);
    sb_puts(&sb, "\n\t");
    sb_puts(&sb, lf + pyre_m_start(m, 2));
    put_bytes(p, sb.s, sb.len);
    pyre_match_free(m);
    sb_free(&sb);
    free(lf);
    free(text);
    free(p);
    return tmp;
}

/* len(read_rules(root)[cid]); -1 where the Python's [] raises KeyError (no row for cid), and the number of characters
 * with rows in *chars */
static int64_t nml_rows(const char *root, int64_t cid, size_t *chars)
{
    NmlRuleMap map = {0};
    SrcPatchErr e = {0};
    const NmlRuleVec *r;
    int64_t n;
    if (!nml_cancels_read_rules(root, &map, &e)) util_die("read_rules: %s", e.msg);
    r = nml_cancels_rules_of(&map, cid);
    n = r ? (int64_t)r->n : -1;
    if (chars) *chars = map.n;
    nml_cancels_rule_map_free(&map);
    return n;
}

static bool nml_has_char(const char *root, int64_t cid)
{
    return nml_rows(root, cid, NULL) >= 0;
}

typedef struct {
    char *root;
    SrcStage stage;
    NmlRule rules[2];
    SrcOp op;
} NmlCase;

/* setUp: a scratch repo, a stage of Ryu on it and the op of two rules */
static void nml_setup(NmlCase *c, const char *name)
{
    c->root = nml_temp_repo(0x00, name);
    if (!src_stage_open(&c->stage, c->root, 0x00, &E)) util_die("SrcStage: %s", E.msg);
    c->rules[0] = (NmlRule){0x00, 8, NML_CANCELS_DIR_ANY, NULL};
    c->rules[1] = (NmlRule){0x00, 11, NML_CANCELS_DIR_ANY, NULL};
    c->op = SRC_OP("nml", "rules");
    c->op.has_rules = true;
    c->op.rules = c->rules;
    c->op.n_rules = 2;
}

static void nml_teardown(NmlCase *c)
{
    src_stage_close(&c->stage);
    rm_tree(c->root);
    free(c->root);
}

static void test_nml_01_pl_com_is_in_the_staged_files(void)
{
    NmlCase c;
    StrList f;
    bool in = false;
    nml_setup(&c, "nml01");
    f = src_stage_stage_files(0x00);
    for (size_t i = 0; i < f.n; i++) in = in || !strcmp(f.v[i], "src/pl_com.c");
    CHECK(in);
    strlist_free(&f);
    nml_teardown(&c);
}

static void test_nml_02_staging_changes_the_mirror_only(void)
{
    NmlCase c;
    StrList bf;
    size_t chars = 99;
    char *want;
    nml_setup(&c, "nml02");
    CHECK(src_stage_apply(&c.stage, &c.op, &W, &E));
    CHECK_INT_EQ(nml_rows(c.stage.mirror, 0x00, NULL), 2);
    nml_rows(c.root, 0x00, &chars);
    CHECK_INT_EQ(chars, 0); /* {} */
    bf = src_stage_backup_files(&c.stage);
    want = backup_git_path_join(c.root, "src/pl_com.c");
    CHECK_INT_EQ(bf.n, 1);
    CHECK_STR_EQ(only(&bf), want);
    free(want);
    strlist_free(&bf);
    nml_teardown(&c);
}

static void test_nml_03_commit_writes_the_real_file(void)
{
    NmlCase c;
    nml_setup(&c, "nml03");
    CHECK(src_stage_apply(&c.stage, &c.op, &W, &E));
    CHECK(src_stage_preflight(&c.stage, &E));
    CHECK(src_stage_commit(&c.stage, &W, &E));
    CHECK_INT_EQ(nml_rows(c.root, 0x00, NULL), 2);
    nml_teardown(&c);
}

static void test_nml_04_reset_replays_and_drops(void)
{
    NmlCase c;
    size_t chars = 99;
    nml_setup(&c, "nml04");
    CHECK(src_stage_apply(&c.stage, &c.op, &W, &E));
    CHECK(src_stage_reset(&c.stage, NULL, 0, &E));
    nml_rows(c.stage.mirror, 0x00, &chars);
    CHECK_INT_EQ(chars, 0); /* {} */
    CHECK(src_stage_reset(&c.stage, &c.op, 1, &E));
    CHECK_INT_EQ(nml_rows(c.stage.mirror, 0x00, NULL), 2);
    nml_teardown(&c);
}

static void test_nml_05_commit_keeps_rows_another_character_saved_meanwhile(void)
{
    NmlCase c;
    NmlRule ken = {0x02, 11, NML_CANCELS_DIR_ANY, NULL};
    size_t chars = 99;
    nml_setup(&c, "nml05");
    CHECK(src_stage_apply(&c.stage, &c.op, &W, &E));
    /* saved by another stage after this one was staged */
    CHECK(nml_cancels_set_rules(c.root, 0x01, &ken, 1, &W, &E));
    CHECK(src_stage_commit(&c.stage, &W, &E));
    nml_rows(c.root, 0x00, &chars);
    CHECK_INT_EQ(chars, 2); /* set(got) == {RYU, KEN} */
    CHECK(nml_has_char(c.root, 0x00));
    CHECK(nml_has_char(c.root, 0x01));
    nml_teardown(&c);
}

static void test_nml_06_an_unchanged_op_is_not_kept(void)
{
    NmlCase c;
    nml_setup(&c, "nml06");
    CHECK(src_stage_apply(&c.stage, &c.op, &W, &E));
    CHECK(src_stage_apply(&c.stage, &c.op, &W, &E));
    CHECK_INT_EQ(W.n, 0);
    CHECK_INT_EQ(c.stage.ops.n, 1);
    nml_teardown(&c);
}

/* added: the normals of Ryu read on a stage's mirror are those of the real root (the C reads the move names of every
 * include/plXX_def.h under the root it is given, and the mirror holds them) */
static void test_nml_normals_on_a_mirror(void)
{
    SrcStage stage;
    NmlNormalVec real, mir;
    CHECK(src_stage_open(&stage, test_root(), 0x00, &E));
    real = nml_cancels_normals(test_root(), 0x00);
    mir = nml_cancels_normals(stage.mirror, 0x00);
    CHECK(real.n >= 18);
    CHECK_INT_EQ(mir.n, real.n);
    for (size_t i = 0; i < real.n && i < mir.n; i++) {
        const NmlNormal *a = &real.v[i], *b = &mir.v[i];
        CHECK_STR_EQ(b->name, a->name);
        CHECK_INT_EQ(b->stance, a->stance);
        CHECK_INT_EQ(b->pk, a->pk);
        CHECK_INT_EQ(b->level, a->level);
        CHECK_INT_EQ(b->dirs, a->dirs);
        CHECK_INT_EQ(b->command, a->command);
        CHECK_INT_EQ(b->atck_nos.n, a->atck_nos.n);
        for (size_t k = 0; k < a->atck_nos.n && k < b->atck_nos.n; k++)
            CHECK_INT_EQ(b->atck_nos.v[k], a->atck_nos.v[k]);
    }
    nml_cancels_normals_free(&real);
    nml_cancels_normals_free(&mir);
    src_stage_close(&stage);
}

static void test_src_stage_ops_copy(void)
{
    NmlCase c;
    nml_setup(&c, "opscopy");
    CHECK(src_stage_apply(&c.stage, &c.op, &W, &E));
    SrcStageOpVec copy = src_stage_ops_copy(c.stage.ops.v, c.stage.ops.n);
    CHECK_INT_EQ(copy.n, 1);
    CHECK(src_stage_ops_equal(c.stage.ops.v, c.stage.ops.n, copy.v, copy.n));
    CHECK(copy.v[0].op.rules[0].comment == NULL && c.op.rules[0].comment == NULL);
    copy.v[0].rules[0].dirs ^= 1;
    CHECK(!src_stage_ops_equal(c.stage.ops.v, c.stage.ops.n, copy.v, copy.n));
    copy.v[0].rules[0].dirs ^= 1;
    CHECK(src_stage_ops_equal(c.stage.ops.v, c.stage.ops.n, copy.v, copy.n));
    CHECK(src_stage_reset(&c.stage, &copy.v[0].op, 1, &E));
    CHECK(src_stage_ops_equal(c.stage.ops.v, c.stage.ops.n, copy.v, copy.n));
    src_stage_ops_free(&copy);
    CHECK_INT_EQ(copy.n, 0);
    {
        char cmt[] = "test cmt";
        NmlRule r = c.op.rules[0];
        r.comment = cmt;
        SrcOp op2 = SRC_OP("nml", "rules");
        op2.macro = "pl00_sp_test";
        op2.has_rules = true;
        op2.rules = &r;
        op2.n_rules = 1;
        SrcStageOp src2 = {.op = op2};
        SrcStageOpVec copy2 = src_stage_ops_copy(&src2, 1);
        CHECK_INT_EQ(copy2.n, 1);
        CHECK(src_stage_ops_equal(&src2, 1, copy2.v, copy2.n));
        CHECK_STR_EQ(copy2.v[0].op.macro, op2.macro);
        CHECK(copy2.v[0].op.macro != op2.macro);
        CHECK_STR_EQ(copy2.v[0].op.rules[0].comment, r.comment);
        CHECK(copy2.v[0].op.rules[0].comment != r.comment);
        src_stage_ops_free(&copy2);
    }
    nml_teardown(&c);
}

void suite_src_stage(void)
{
    set_mirror_base();
    test_timer_source_files();
    test_stage_files_and_the_mirror();
    test_describe_and_refusals();
    test_20_stage_op_preflight_commit();
    test_coil_drain_staging();
    test_close_forgets_the_mirror_files();
    test_the_stage_reads_its_mirror();
    test_25_stage_preflight_backup_commit_on_a_scratch_repo();
    test_timer_op_and_a_refusal_stages_nothing();
    test_reset_whose_copy_fails_keeps_the_ops();
    test_nml_01_pl_com_is_in_the_staged_files();
    test_nml_02_staging_changes_the_mirror_only();
    test_nml_03_commit_writes_the_real_file();
    test_nml_04_reset_replays_and_drops();
    test_nml_05_commit_keeps_rows_another_character_saved_meanwhile();
    test_nml_06_an_unchanged_op_is_not_kept();
    test_nml_normals_on_a_mirror();
    test_src_stage_ops_copy();
    src_stage_set_temp_dir(NULL);
    strlist_free(&W);
    src_patch_err_free(&E);
    char_props_clear_cache();
}
