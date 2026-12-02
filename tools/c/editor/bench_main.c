/* move_editor_bench: loads characters into the move editor and leaves their timing spans (v0.6.70 speed work).
 *
 *     move_editor_bench [--repo DIR] ID [ID ...]
 *     move_editor_bench [--repo DIR] --startup ID
 *
 * Opens the editor withdrawn through app_new, as the editor's tests do (app_new loads character 00 first), calls
 * app_load_char(app, ID, false) for each ID in order (hex, as the editor's character box: 05, 0e, 0x1e), closes the
 * editor and exits 0. A load that fails (or a Tk callback that dies) exits 1 after the status line is printed. With
 * MVC2_TIMING naming a file the spans of span.h (editor.build_ui, load.<id> and its children) are appended there. The
 * wall time of every load goes to stdout, and at exit the peak memory of the process (PeakPagefileUsage and
 * PeakWorkingSetSize, in MB) goes to stderr. --repo names the repository (default: the folder the program is in
 * three levels above, else the current folder, as the editor looks for it).
 *
 * --startup ID runs the editor's real start-up path instead (app_run_gui_startup: Tk, the state file read and the character
 * ID chosen, the repository lock, recovery and that load in app_new_impl, then the DPI sizes and the restore, as "move_editor --repo DIR --char ID" does) with the
 * window forced hidden, and returns at its first idle: the span editor.start (with editor.tk_init, editor.build_ui and
 * the loads) is the time of the real start. The state file is read, never written.
 *
 * No window is ever shown: the Tk root is withdrawn and a message box is answered with No (Cancel or OK), in --startup
 * mode too (app_run_gui_startup installs the same answers and an error handler that writes to stderr). The program is
 * a console program built like move_editor_tests (32-bit, no large-address flag), so its memory is the tests'. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include <psapi.h>

#include "app.h"
#include "span.h"
#include "util.h"

#define USAGE                                                                                                          \
    "usage: move_editor_bench [--repo DIR] ID [ID ...]\n"                                                              \
    "       move_editor_bench [--repo DIR] --startup ID\n"

static void on_error(void *ctx, const char *msg)
{
    int *errors = ctx;
    (*errors)++;
    fprintf(stderr, "move_editor_bench: callback died: %s\n", msg);
}

static TkcMsgResult answer_no(void *ctx, TkcMsgKind kind, const char *parent, const char *title, const char *msg)
{
    (void)ctx;
    (void)parent;
    (void)title;
    (void)msg;
    return kind == TKC_MSG_YESNOCANCEL ? TKC_MSG_CANCEL : kind == TKC_MSG_YESNO ? TKC_MSG_NO : TKC_MSG_OK;
}

static double now_ms(void)
{
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (double)t.QuadPart * 1000.0 / (double)f.QuadPart;
}

static void print_peak_memory(void)
{
    PROCESS_MEMORY_COUNTERS pmc;
    memset(&pmc, 0, sizeof pmc);
    pmc.cb = sizeof pmc;
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc)) {
        fprintf(stderr, "move_editor_bench: peak memory unavailable (error %lu)\n", (unsigned long)GetLastError());
        return;
    }
    fprintf(stderr, "peak memory: PeakPagefileUsage %.1f MB, PeakWorkingSetSize %.1f MB\n",
            (double)pmc.PeakPagefileUsage / (1024.0 * 1024.0), (double)pmc.PeakWorkingSetSize / (1024.0 * 1024.0));
}

int main(int argc, char **argv)
{
    const char *repo = NULL;
    int ids[256];
    int n_ids = 0;
    bool startup = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--repo")) {
            if (++i >= argc) {
                fputs(USAGE, stderr);
                return 2;
            }
            repo = argv[i];
            continue;
        }
        if (!strcmp(argv[i], "--startup")) {
            startup = true;
            continue;
        }
        int64_t v = 0;
        if (!util_py_int(argv[i], 16, &v) || v < 0 || v > 0xff || n_ids == 256) {
            fprintf(stderr, "move_editor_bench: bad character id: %s\n" USAGE, argv[i]);
            return 2;
        }
        ids[n_ids++] = (int)v;
    }
    if (n_ids == 0 || (startup && n_ids != 1)) {
        fputs(USAGE, stderr);
        return 2;
    }

    char full[MAX_PATH * 2];
    if (repo) {
        DWORD n = GetFullPathNameA(repo, sizeof full, full, NULL);
        if (n && n < sizeof full) repo = full;
    }
    char *root = app_find_repo_root(repo);
    if (!root) {
        fprintf(stderr, "move_editor_bench: no repository at %s\n", repo ? repo : "(the program's folders)");
        return 1;
    }

    if (startup) {
        int rc = app_run_gui_startup(repo, ids[0], true);
        print_peak_memory();
        return rc;
    }

    int errors = 0, status = 0;
    char *err = NULL;
    Tkc *tk = tkc_new(true, &err);
    if (!tk) {
        fprintf(stderr, "move_editor_bench: Tk did not start: %s\n", err ? err : "?");
        free(err);
        free(root);
        return 1;
    }
    tkc_set_error_handler(tk, on_error, &errors);
    tkc_set_msg_hook(tk, answer_no, NULL);
    App *app = app_new(tk, root);
    if (!app) {
        fprintf(stderr, "move_editor_bench: the editor did not open\n");
        tkc_free(tk);
        free(root);
        return 1;
    }
    for (int i = 0; i < n_ids; i++) {
        double t0 = now_ms();
        bool ok = app_load_char(app, ids[i], false);
        printf("load %02x: %s in %.1f ms\n", ids[i], ok ? "ok" : "FAILED", now_ms() - t0);
        if (!ok) {
            fprintf(stderr, "move_editor_bench: %s\n", tkc_var_get(tk, app->var_status));
            status = 1;
            break;
        }
    }
    fflush(stdout);
    /* As app_run_gui after its main loop: the root first, so each widget's <Destroy> runs while the App is alive */
    if (TKC_TRY(tk, "winfo", "exists", ".") && !strcmp(tkc_result(tk), "1")) tkc_destroy(tk, ".");
    app_free(app);
    tkc_free(tk);
    free(root);
    print_peak_memory();
    return status ? status : errors ? 1 : 0;
}
