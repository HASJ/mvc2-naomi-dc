/* The suite tkc: the core of the Tk bridge (tools/c/editor/tkc.c). Every root is withdrawn; no case runs a main loop
 * or opens a message box. */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <windows.h>

#include "test.h"
#include "tkc.h"
#include "util.h"

void suite_tkc(void);

static void test_starts_from_its_own_folder(void)
{
    static char unset[] = "unset";
    char *err = unset;
    Tkc *tk = tkc_new(true, &err);
    CHECK(tk != NULL);
    CHECK(err == NULL);
    TKC(tk, "info", "library");
    CHECK(strstr(tkc_result(tk), "/tcl/tcl8.6") != NULL && strstr(tkc_result(tk), "msys64") == NULL);
    TKC(tk, "set", "::tk_library");
    CHECK(strstr(tkc_result(tk), "/tcl/tk8.6") != NULL && strstr(tkc_result(tk), "msys64") == NULL);
    TKC(tk, "info", "patchlevel");
    CHECK(!strncmp(tkc_result(tk), "8.6.", 4));
    TKC(tk, "package", "require", "msgcat");
    TKC(tk, "wm", "state", ".");
    CHECK_STR_EQ(tkc_result(tk), "withdrawn");
    TKC(tk, "ttk::style", "theme", "use", "clam");
    tkc_free(tk);
}

static void test_words_are_never_parsed_again(Tkc *tk)
{
    static const char *const texts[] = {"a b", "{", "}", "$x [exit] \\", "\"q\"", "",
                                        "caf\xc3\xa9 \xe6\x97\xa5\xe6\x9c\xac", "-text"};
    for (size_t i = 0; i < 8; i++) {
        const char *v = tkc_var(tk, "t");
        tkc_var_set(tk, v, texts[i]);
        CHECK_STR_EQ(tkc_var_get(tk, v), texts[i]);
        const char *l = TKW(tk, "ttk::label", ".", "l", "-text", texts[i]);
        TKC(tk, l, "cget", "-text");
        CHECK_STR_EQ(tkc_result(tk), texts[i]);
    }
    char *list = tkc_list(texts, 8);
    TKC(tk, "llength", list);
    CHECK_STR_EQ(tkc_result(tk), "8");
    TKC(tk, "lindex", list, "3");
    CHECK_STR_EQ(tkc_result(tk), texts[3]);
    free(list);
    TKC(tk, "list", "a b", "{");
    StrList got = tkc_result_list(tk);
    CHECK(got.n == 2 && !strcmp(got.v[0], "a b") && !strcmp(got.v[1], "{"));
    strlist_free(&got);
}

static void test_paths_results_and_variables(Tkc *tk) /* a fresh Tkc */
{
    int64_t n = 0;
    double d = 0;
    const char *f = tkc_path(tk, ".", "frame");
    CHECK_STR_EQ(f, ".frame1");
    CHECK_STR_EQ(tkc_path(tk, f, "label"), ".frame1.label2");
    TKC(tk, "expr", "6*7");
    CHECK(tkc_result_int(tk, &n) && n == 42);
    TKC(tk, "expr", "1.0/4");
    CHECK(tkc_result_double(tk, &d) && d == 0.25);
    TKC(tk, "set", "::x", "abc");
    CHECK(!tkc_result_int(tk, &n));
    CHECK(!TKC_TRY(tk, "no_such_command") && strstr(tkc_error(tk), "no_such_command") != NULL);
    const char *v = tkc_var(tk, "var_status");
    CHECK_STR_EQ(v, "::mv::var_status");
    CHECK_STR_EQ(tkc_var_get(tk, v), "");
    CHECK_STR_EQ(tkc_var(tk, "var_status"), "::mv::var_status.2");
    tkc_var_set_int(tk, v, -5);
    CHECK(tkc_var_get_int(tk, v, &n) && n == -5);
    tkc_var_set(tk, v, "1");
    CHECK(tkc_var_get_bool(tk, v));
    tkc_var_set(tk, v, "1.5");
    CHECK(tkc_var_get_double(tk, v, &d) && d == 1.5 && !tkc_var_get_int(tk, v, &n));
}

static jmp_buf die_jmp;
static char die_msg[600];

static void on_die(const char *msg)
{
    snprintf(die_msg, sizeof die_msg, "%s", msg);
    longjmp(die_jmp, 1);
}

static void test_a_failed_command_dies_with_its_message(Tkc *tk)
{
    volatile int died = 0;
    die_msg[0] = '\0';
    util_die_hook = on_die;
    if (setjmp(die_jmp) == 0) TKC(tk, "no_such_command");
    else died = 1;
    util_die_hook = NULL;
    CHECK(died);
    CHECK(!strncmp(die_msg, "tk: ", 4) && strstr(die_msg, "no_such_command") != NULL);
}

/* Not in the plan: the encodings are found beside the program too, so the system encoding is Windows' code page
 * and not Tcl's fallback. */
static void test_the_system_encoding_is_the_code_page(Tkc *tk)
{
    char want[16];
    UINT acp = GetACP();
    if (acp == 65001) snprintf(want, sizeof want, "utf-8");
    else snprintf(want, sizeof want, "cp%u", acp);
    TKC(tk, "encoding", "system");
    CHECK_STR_EQ(tkc_result(tk), want);
}

/* Not in the plan: the text tkc_var_get returned stays as it was when the variable is written again. */
static void test_a_read_value_outlives_a_write(Tkc *tk)
{
    const char *v = tkc_var(tk, "kept");
    tkc_var_set(tk, v, "first value");
    const char *got = tkc_var_get(tk, v);
    tkc_var_set(tk, v, "second");
    tkc_var_set_int(tk, v, 12345);
    CHECK_STR_EQ(got, "first value");
    CHECK_STR_EQ(tkc_var_get(tk, v), "12345");
}

/* Not in the plan: tkc_destroy removes the widget and its children, a path that is gone is nothing, update runs, and
 * tkc_free takes NULL. */
static void test_destroy_update_and_free(Tkc *tk)
{
    const char *f = TKW(tk, "ttk::frame", ".", "f", "-width", "10");
    const char *g = TKW(tk, "ttk::frame", f, "g", "-width", "5");
    tkc_destroy(tk, f);
    TKC(tk, "winfo", "exists", g);
    CHECK_STR_EQ(tkc_result(tk), "0");
    tkc_destroy(tk, f);
    tkc_update(tk);
    TKC(tk, "wm", "state", ".");
    CHECK_STR_EQ(tkc_result(tk), "withdrawn");
    tkc_free(NULL);
}

/* The process that owns the foreground window; 0 when there is none. */
static DWORD foreground_pid(void)
{
    DWORD pid = 0;
    HWND fg = GetForegroundWindow();
    if (fg) GetWindowThreadProcessId(fg, &pid);
    return pid;
}

/* The thread has no active window and no focus window, and the foreground window is neither this process's nor lost:
 * when the user's window was in front before, some window is in front now and it is not ours (a NULL foreground is what
 * Windows leaves when it takes the foreground from the user's window and the activation is refused afterwards). */
static void check_no_foreground_taken(HWND before, DWORD me)
{
    GUITHREADINFO gi = {.cbSize = sizeof gi};
    CHECK(GetGUIThreadInfo(GetCurrentThreadId(), &gi));
    CHECK(gi.hwndActive == NULL);
    CHECK(gi.hwndFocus == NULL);
    CHECK(foreground_pid() != me);
    if (before) CHECK(GetForegroundWindow() != NULL);
}

/* A process that creates the withdrawn root (every test, the bench, the editor started hidden) never takes the user's
 * foreground window or keyboard focus. Tk makes the first wrapper window it creates the active window and gives it the
 * focus; Windows then makes it the foreground window whenever the process may take it (it started from the foreground
 * process, or the foreground lock timeout has run out). Whether Windows lets it is up to the user's desktop, so the
 * check looks at what Tk asks for first: this thread has no active window and no focus window. A few tests show their
 * window with "wm deiconify", whose forced focus Tk turns into SetForegroundWindow: the second part shows the root
 * (off screen, 1x1) and the same must hold. */
static void test_a_withdrawn_root_never_takes_the_foreground(void)
{
    char *err = NULL;
    DWORD me = GetCurrentProcessId();
    HWND before = GetForegroundWindow();
    Tkc *tk = tkc_new(true, &err);
    CHECK(tk != NULL);
    if (!tk) {
        free(err);
        return;
    }
    for (int i = 0; i < 4; i++) {
        tkc_update(tk);
        TKC(tk, "focus", ".");
        Sleep(50);
    }
    check_no_foreground_taken(before, me);
    TKC(tk, "wm", "state", ".");
    CHECK_STR_EQ(tkc_result(tk), "withdrawn");

    TKC(tk, "wm", "geometry", ".", "1x1+-32000+-32000");
    TKC(tk, "wm", "deiconify", ".");
    for (int i = 0; i < 4; i++) {
        tkc_update(tk);
        Sleep(50);
    }
    TKC(tk, "wm", "state", ".");
    CHECK_STR_EQ(tkc_result(tk), "normal");
    check_no_foreground_taken(before, me);
    TKC(tk, "wm", "withdraw", ".");
    tkc_update(tk);
    tkc_free(tk);
}

void suite_tkc(void)
{
    char *err = NULL;
    Tkc *tk;
    test_a_withdrawn_root_never_takes_the_foreground();
    test_starts_from_its_own_folder();

    tk = tkc_new(true, &err);
    CHECK(tk != NULL);
    if (!tk) {
        printf("tkc_new: %s\n", err ? err : "?");
        free(err);
        return;
    }
    test_words_are_never_parsed_again(tk);
    test_a_failed_command_dies_with_its_message(tk);
    test_the_system_encoding_is_the_code_page(tk);
    test_a_read_value_outlives_a_write(tk);
    test_destroy_update_and_free(tk);
    tkc_free(tk);

    tk = tkc_new(true, &err);
    CHECK(tk != NULL);
    if (!tk) return;
    test_paths_results_and_variables(tk);
    tkc_free(tk);
}
