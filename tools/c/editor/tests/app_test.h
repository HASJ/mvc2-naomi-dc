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

#endif
