/* Shared fixtures for the Move workspace suites. The runner puts the source mirrors under test_tmp(). */
#ifndef MVC2EDITOR_APP_TEST_H
#define MVC2EDITOR_APP_TEST_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "app.h"
#include "test.h"

static inline void app_test_on_error(void *ctx, const char *msg)
{
    int *errors = ctx;
    (*errors)++;
    fprintf(stderr, "app_test: callback died: %s\n", msg);
}

static inline TkcMsgResult app_test_answer_no(void *ctx, TkcMsgKind kind, const char *parent, const char *title,
                                              const char *msg)
{
    (void)ctx;
    (void)parent;
    (void)title;
    (void)msg;
    return kind == TKC_MSG_YESNOCANCEL ? TKC_MSG_CANCEL : kind == TKC_MSG_YESNO ? TKC_MSG_NO : TKC_MSG_OK;
}

static inline Tkc *app_test_open_tk(int *errors)
{
    *errors = 0;
    char *err = NULL;
    Tkc *tk = tkc_new(true, &err);
    if (!tk) {
        fprintf(stderr, "app_test: Tk did not start: %s\n", err ? err : "?");
        free(err);
        return NULL;
    }
    tkc_set_error_handler(tk, app_test_on_error, errors);
    tkc_set_msg_hook(tk, app_test_answer_no, NULL);
    return tk;
}

static inline bool app_test_dark(void)
{
    return true;
}

static inline App *app_test_open_app(Tkc *tk)
{
    bool (*saved_theme)(void) = app_theme_uses_dark;
    app_theme_uses_dark = app_test_dark;
    App *app = app_new(tk, test_root());
    app_theme_uses_dark = saved_theme;
    return app;
}

/* errors must live until app_test_close. NULL means Tk could not start. */
static inline App *app_test_open(int *errors)
{
    Tkc *tk = app_test_open_tk(errors);
    return tk ? app_test_open_app(tk) : NULL;
}

static inline bool app_test_load_char(App *app, int char_id)
{
    bool loaded = app_load_char(app, char_id, false);
    if (!loaded) fprintf(stderr, "app_test: %s\n", tkc_var_get(app->tk, app->var_status));
    CHECK(loaded);
    return loaded;
}

static inline bool app_test_pick_state(App *app, int64_t group, int64_t anim)
{
    bool picked = app_jump_to_state(app, group, anim, true);
    if (!picked) fprintf(stderr, "app_test: no state (%lld, %lld)\n", (long long)group, (long long)anim);
    CHECK(picked);
    return picked;
}

/* The same editor key as app->em_by_key (from state_groups_editor_key). */
static inline const EdMove *app_test_pick_move(App *app, const char *key)
{
    SmapVal value;
    bool found = smap_get(&app->em_by_key, key, &value);
    if (!found) fprintf(stderr, "app_test: no editor move %s\n", key);
    CHECK(found);
    if (!found) return NULL;
    const EdMove *move = value.p;
    app_pick_editor_move(app, move);
    CHECK(app->current_editor_move == move);
    return move;
}

/* One fake clock per suite translation unit. Each read advances by the configured step. */
typedef struct {
    double (*saved)(void);
    double next, step;
} AppTestClock;

static inline AppTestClock *app_test_clock_state(void)
{
    static AppTestClock clock;
    return &clock;
}

static inline double app_test_clock_read(void)
{
    AppTestClock *clock = app_test_clock_state();
    double now = clock->next;
    clock->next += clock->step;
    return now;
}

static inline void app_test_clock_set(double t)
{
    AppTestClock *clock = app_test_clock_state();
    if (app_clock != app_test_clock_read) clock->saved = app_clock;
    clock->next = t;
    clock->step = 0.0;
    app_clock = app_test_clock_read;
}

static inline void app_test_clock_step(double dt)
{
    app_test_clock_state()->step = dt;
}

/* As app_run_gui after its main loop: the root is destroyed first, so that every widget's <Destroy> callback runs
 * while the App is alive and frees what the widget owns; then the App, then the bridge. */
static inline void app_test_close(App *app, int *errors)
{
    Tkc *tk = app->tk;
    if (TKC_TRY(tk, "winfo", "exists", ".") && !strcmp(tkc_result(tk), "1")) tkc_destroy(tk, ".");
    app_free(app);
    tkc_free(tk);
    if (app_clock == app_test_clock_read) app_clock = app_test_clock_state()->saved;
    CHECK_INT_EQ(*errors, 0);
}

static inline void app_test_pump(Tkc *tk, unsigned ms)
{
    ULONGLONG start = GetTickCount64();
    tkc_update(tk);
    while (GetTickCount64() - start < ms) {
        Sleep(1);
        tkc_update(tk);
    }
}

/* First matching widget's path, malloc'ed, or NULL. root is included in the search. */
static inline char *app_test_find_by_var(Tkc *tk, const char *root, const char *class_name, const char *var)
{
    if (TKC_TRY(tk, "winfo", "class", root) && !strcmp(tkc_result(tk), class_name)) {
        if ((TKC_TRY(tk, root, "cget", "-textvariable") && !strcmp(tkc_result(tk), var)) ||
            (TKC_TRY(tk, root, "cget", "-variable") && !strcmp(tkc_result(tk), var)))
            return util_xstrdup(root);
    }
    if (!TKC_TRY(tk, "winfo", "children", root)) return NULL;
    StrList children = tkc_result_list(tk);
    char *found = NULL;
    for (size_t i = 0; i < children.n && !found; i++)
        found = app_test_find_by_var(tk, children.v[i], class_name, var);
    strlist_free(&children);
    return found;
}

/* ---- a test root: the stage 6 commands start nothing ----
 *
 * app_test_use_test_root points the jobs and Test in Game at an empty folder under test_tmp() (game_root: no
 * mvc2dc.exe, no build), gives Test in Game a launch that refuses and counts, gives the measurement a tool hook that
 * refuses and counts (editor_data_set_tool_argv), and leaves rebuild_cmake NULL, so a rebuild job refuses before it
 * runs cmake (app_jobs.c: a test root without rebuild_cmake). app_test_end_test_root restores the tool hook and checks
 * that nothing was refused: a refusal means a command got further than the test meant it to. */
typedef struct {
    volatile LONG spawns, tools;
} AppTestRefused;

static inline AppTestRefused *app_test_refused(void)
{
    static AppTestRefused refused;
    return &refused;
}

static inline bool app_test_refuse_spawn(const char *const *argv, size_t argc, const ProcSpawnOptions *opt,
                                         ProcChild *child, char **err, unsigned long *winerr)
{
    (void)argv;
    (void)argc;
    (void)opt;
    (void)child;
    (void)winerr;
    InterlockedIncrement(&app_test_refused()->spawns);
    fprintf(stderr, "app_test: the test root refused to start %s\n", argc ? argv[0] : "?");
    *err = util_xstrdup("refused by the test root");
    return false;
}

static inline bool app_test_refuse_tool(void *ctx, const char *repo_root, const char *name, StrList *argv)
{
    (void)ctx;
    (void)repo_root;
    (void)argv;
    InterlockedIncrement(&app_test_refused()->tools);
    fprintf(stderr, "app_test: the test root refused the tool %s\n", name);
    return false;
}

/* test_tmp()/stage6_test_root: a folder with no mvc2dc.exe (removed again on each call) */
static inline const char *app_test_game_root(void)
{
    static char path[MAX_PATH];
    snprintf(path, sizeof path, "%s\\stage6_test_root", test_tmp());
    util_mkdirs(path);
    char exe[MAX_PATH + 40];
    snprintf(exe, sizeof exe, "%s\\ports\\build-dist\\mvc2dc.exe", path);
    DeleteFileA(exe);
    return path;
}

static inline void app_test_use_test_root(App *app)
{
    AppTestRefused *r = app_test_refused();
    r->spawns = r->tools = 0;
    app->game_root = app_test_game_root();
    app->test_spawn = app_test_refuse_spawn;
    app->rebuild_cmake = NULL;
    editor_data_set_tool_argv(app_test_refuse_tool, NULL);
}

static inline void app_test_end_test_root(void)
{
    editor_data_set_tool_argv(NULL, NULL);
    AppTestRefused *r = app_test_refused();
    CHECK_INT_EQ(r->spawns, 0);
    CHECK_INT_EQ(r->tools, 0);
    r->spawns = r->tools = 0;
}

/* ---- the message boxes, recorded ---- */

#define APP_TEST_MSGS 32

typedef struct {
    int count;
    TkcMsgKind kind[APP_TEST_MSGS];
    char title[APP_TEST_MSGS][128];
    char text[APP_TEST_MSGS][1024];
    TkcMsgResult yesno, ync; /* the answers: No and Cancel unless a test sets them */
} AppTestMsgs;

static inline TkcMsgResult app_test_record_msg(void *ctx, TkcMsgKind kind, const char *parent, const char *title,
                                               const char *msg)
{
    AppTestMsgs *m = ctx;
    (void)parent;
    if (m->count < APP_TEST_MSGS) {
        m->kind[m->count] = kind;
        snprintf(m->title[m->count], sizeof m->title[0], "%s", title ? title : "");
        snprintf(m->text[m->count], sizeof m->text[0], "%s", msg ? msg : "");
    }
    m->count++;
    return kind == TKC_MSG_YESNO ? m->yesno : kind == TKC_MSG_YESNOCANCEL ? m->ync : TKC_MSG_OK;
}

/* records every message box of tk in m, answering No and Cancel */
static inline void app_test_record_msgs(Tkc *tk, AppTestMsgs *m)
{
    memset(m, 0, sizeof *m);
    m->yesno = TKC_MSG_NO;
    m->ync = TKC_MSG_CANCEL;
    tkc_set_msg_hook(tk, app_test_record_msg, m);
}

/* count message boxes so far, the last one with this title (and this text, unless text is NULL) */
static inline void app_test_check_msg(const AppTestMsgs *m, int count, const char *title, const char *text)
{
    CHECK_INT_EQ(m->count, count);
    int i = count - 1;
    if (m->count != count || i < 0 || i >= APP_TEST_MSGS) return;
    CHECK_STR_EQ(m->title[i], title);
    if (text) CHECK_STR_EQ(m->text[i], text);
}

/* the refusals only the stage 6 functions show (app_save.c, app_jobs.c, app_test_game.c) */
#define APP_TEST_SAVE_BUSY "A measurement is running in the game folder. Wait for it to finish, then save."
#define APP_TEST_TEST_BUSY "A measurement is running in the game folder. Wait for it to finish, then test."
#define APP_TEST_REBUILD_BUSY "A measurement is using mvc2dc.exe. Wait for it to finish, then rebuild."
#define APP_TEST_MEASURE_BUSY "A measurement is already running."
#define APP_TEST_MEASURE_NO_EXE "Could not find ports/build-dist/mvc2dc.exe.\nBuild and install the PC port first."

#endif
