/* editor_data_run: measure_and_sync and the hidden child processes it runs (editor_data.py's _run_streaming, _tool_argv and
 * measure_and_sync; see editor_data.h). measure_and_sync_gated is the same pipeline with a gate just before the copy
 * into the game folder, which the Python does not have (the move editor skips that copy once it has closed). */
#include "editor_data.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

#include "editor_data_priv.h"
#include "proc.h"

static char *fmt(const char *f, ...) UTIL_PRINTF(1, 2);
static char *fmt(const char *f, ...)
{
    StrBuf sb;
    sb_init(&sb);
    va_list ap;
    va_start(ap, f);
    sb_vprintf(&sb, f, ap);
    va_end(ap);
    return sb_take(&sb);
}

/* ---- _tool_argv ---- */

static EdToolArgvFn tool_fn = editor_data_tool_argv;
static void *tool_ctx;

bool editor_data_tool_argv(void *ctx, const char *root, const char *name, StrList *argv)
{
    (void)ctx;
    char *exe = fmt("%s\\tools\\c\\build\\%s.exe", root, name);
    bool found = util_file_exists(exe);
    if (found) strlist_push(argv, exe);
    free(exe);
    return found;
}

void editor_data_set_tool_argv(EdToolArgvFn fn, void *ctx)
{
    tool_fn = fn ? fn : editor_data_tool_argv;
    tool_ctx = fn ? ctx : NULL;
}

/* ---- _run_streaming ---- */

static wchar_t *wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = util_xmalloc((size_t)(n > 0 ? n : 1) * sizeof *w);
    if (n <= 0 || !MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n)) w[0] = 0;
    return w;
}

/* The environment of the child: this process's, with the three variables the Python sets. */
static wchar_t *child_env(void)
{
    StrList env = proc_env_current();
    proc_env_set(&env, "SDL_WINDOW_ACTIVATE_WHEN_SHOWN", "0"); /* the measurer starts the game minimized, never activated */
    proc_env_set(&env, "PYTHONUNBUFFERED", "1");
    proc_env_set(&env, "PYTHONIOENCODING", "utf-8");
    size_t total = 1, used = 0;
    wchar_t **parts = util_xcalloc(env.n ? env.n : 1, sizeof *parts);
    for (size_t i = 0; i < env.n; i++) {
        parts[i] = wide(env.v[i]);
        total += wcslen(parts[i]) + 1;
    }
    wchar_t *block = util_xmalloc((total + 1) * sizeof *block);
    for (size_t i = 0; i < env.n; i++) {
        size_t len = wcslen(parts[i]);
        memcpy(block + used, parts[i], (len + 1) * sizeof *block);
        used += len + 1;
        free(parts[i]);
    }
    block[used++] = 0;
    if (used == 1) block[used++] = 0;
    free(parts);
    strlist_free(&env);
    return block;
}

/* The deadline of one run, as the Python's threading.Timer: it fires timeout after the start whether the child has ended or
 * not, and ends the whole job (the child and every process it started), so a grandchild that holds the pipe's write end
 * cannot keep ReadFile waiting. done is set when the reading has ended. */
typedef struct {
    HANDLE job, done;
    DWORD timeout;
    volatile LONG timed_out;
} Watch;

static DWORD WINAPI watch_thread(LPVOID arg)
{
    Watch *w = arg;
    if (WaitForSingleObject(w->done, w->timeout) == WAIT_TIMEOUT) {
        InterlockedExchange(&w->timed_out, 1);
        TerminateJobObject(w->job, 1);
    }
    return 0;
}

/* raw.decode("utf-8", "replace").rstrip("\r\n") of one line. proc_text also turns a lone \r into \n, so the line is decoded
 * between its \r bytes (an ASCII byte ends every ill-formed sequence anyway, so the pieces decode as the whole does). */
static void emit(const char *raw, size_t len, EdLineFn on_line, void *ctx, StrList *lines)
{
    while (len && (raw[len - 1] == '\r' || raw[len - 1] == '\n')) len--;
    StrBuf out;
    sb_init(&out);
    size_t start = 0;
    for (size_t i = 0; i <= len; i++) {
        if (i < len && raw[i] != '\r') continue;
        size_t n = 0;
        char *t = proc_text(raw + start, i - start, &n);
        sb_putn(&out, t, n);
        free(t);
        if (i < len) sb_putc(&out, '\r');
        start = i + 1;
    }
    strlist_push(lines, out.s);
    if (on_line) on_line(ctx, out.s);
    sb_free(&out);
}

bool editor_data_run_streaming(const StrList *cmd, const char *cwd, EdLineFn on_line, void *ctx, unsigned long timeout_ms,
                               int *code, StrList *lines, char **err)
{
    if (err) *err = NULL;
    *code = -1;
    char *cl = proc_cmdline((const char *const *)cmd->v, cmd->n);
    wchar_t *clw = wide(cl), *cwdw = cwd ? wide(cwd) : NULL, *envw = child_env();
    free(cl);
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE rd = NULL, wr = NULL, job = NULL, watcher = NULL;
    PROCESS_INFORMATION pi;
    memset(&pi, 0, sizeof pi);
    Watch w;
    memset(&w, 0, sizeof w);
    const char *failed_call = NULL; /* a start-up failure: released below, then the die */
    DWORD failed_err = 0;
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    if (!CreatePipe(&rd, &wr, &sa, 0)) {
        failed_call = "CreatePipe";
        failed_err = GetLastError();
        rd = wr = NULL;
        goto start_failed;
    }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si;
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = 7; /* SW_SHOWMINNOACTIVE */
    si.hStdInput = nul;
    si.hStdOutput = wr;
    si.hStdError = wr;
    /* suspended until it is in the job, so every process it starts is in the job too (no kill-on-close: the job ends nothing
     * unless the deadline passes); the watchdog exists before the child runs */
    job = CreateJobObjectW(NULL, NULL);
    if (!job) {
        failed_call = "CreateJobObject";
        failed_err = GetLastError();
        goto start_failed;
    }
    BOOL started = CreateProcessW(NULL, clw, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED,
                                  envw, cwdw, &si, &pi);
    DWORD winerr = started ? 0 : GetLastError();
    if (!started) memset(&pi, 0, sizeof pi);
    CloseHandle(wr);
    wr = NULL;
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    nul = INVALID_HANDLE_VALUE;
    free(clw);
    free(cwdw);
    free(envw);
    clw = cwdw = envw = NULL;
    if (!started) {
        CloseHandle(rd);
        CloseHandle(job);
        if (err) *err = fmt("cannot start %s: [WinError %lu]", cmd->n ? cmd->v[0] : "", (unsigned long)winerr);
        return false;
    }
    if (!AssignProcessToJobObject(job, pi.hProcess)) {
        failed_call = "AssignProcessToJobObject";
        failed_err = GetLastError();
        goto start_failed;
    }
    w.job = job;
    w.timeout = timeout_ms ? (DWORD)timeout_ms : INFINITE;
    w.done = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!w.done) {
        failed_call = "CreateEvent";
        failed_err = GetLastError();
        goto start_failed;
    }
    watcher = CreateThread(NULL, 0, watch_thread, &w, 0, NULL);
    if (!watcher) {
        failed_call = "CreateThread";
        failed_err = GetLastError();
        goto start_failed;
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    StrBuf pending;
    sb_init(&pending);
    char buf[4096];
    DWORD got;
    while (ReadFile(rd, buf, sizeof buf, &got, NULL) && got) {
        for (DWORD i = 0; i < got; i++) {
            sb_putc(&pending, buf[i]);
            if (buf[i] == '\n') {
                emit(pending.s, pending.len, on_line, ctx, lines);
                sb_clear(&pending);
            }
        }
    }
    if (pending.len) emit(pending.s, pending.len, on_line, ctx, lines);
    sb_free(&pending);
    CloseHandle(rd);
    WaitForSingleObject(pi.hProcess, INFINITE);
    SetEvent(w.done);
    WaitForSingleObject(watcher, INFINITE);
    CloseHandle(watcher);
    CloseHandle(w.done);
    CloseHandle(job);
    DWORD exit_code = 0;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hProcess);
    *code = w.timed_out ? -1 : (int)exit_code;
    return true;

start_failed:
    /* the child is still suspended: end it, release every handle and buffer, then report */
    if (pi.hProcess) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 5000);
        CloseHandle(pi.hProcess);
    }
    if (pi.hThread) CloseHandle(pi.hThread);
    if (w.done) CloseHandle(w.done);
    if (job) CloseHandle(job);
    if (rd) CloseHandle(rd);
    if (wr) CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    free(clw);
    free(cwdw);
    free(envw);
    util_die("editor_data: %s failed (%lu)", failed_call, (unsigned long)failed_err);
    return false;
}

/* ---- measure_and_sync ---- */

/* f"{what} failed (exit code {rc}): {lines[-1] if lines else ''}".rstrip(": ") */
static char *failed(const char *what, int rc, const StrList *lines)
{
    char *text = fmt("%s failed (exit code %d): %s", what, rc, lines->n ? lines->v[lines->n - 1] : "");
    char *out = util_py_rstrip_chars(text, ": ");
    free(text);
    return out;
}

bool editor_data_measure_and_sync(const char *repo_root, int64_t char_id, EdLineFn on_line, void *ctx, unsigned long timeout_ms,
                                  char **msg)
{
    return editor_data_measure_and_sync_gated(repo_root, char_id, on_line, ctx, timeout_ms, NULL, NULL, msg);
}

bool editor_data_measure_and_sync_gated(const char *repo_root, int64_t char_id, EdLineFn on_line, void *ctx,
                                        unsigned long timeout_ms, EdBeforeSyncFn before_sync, void *sync_ctx,
                                        char **msg)
{
    char *root = editor_data_full_path(repo_root);
    StrList gen = {0}, measure = {0}, lines = {0};
    bool ok = false;
    char *out = NULL;
    bool has_gen = tool_fn(tool_ctx, root, "gen_movelists", &gen);
    bool has_measure = tool_fn(tool_ctx, root, "measure_movelists", &measure);
    if (!has_gen || !has_measure) {
        out = fmt("%s\\tools\\c\\build\\%s.exe is missing: build tools/c (cmake --build tools/c/build)", root,
                  !has_gen ? "gen_movelists" : "measure_movelists");
        goto done;
    }
    strlist_push(&gen, "--repo-root");
    strlist_push(&gen, root);
    strlist_push(&gen, "--out-root");
    strlist_push(&gen, root);
    int rc;
    char *err = NULL;
    if (!editor_data_run_streaming(&gen, root, on_line, ctx, timeout_ms, &rc, &lines, &err)) {
        out = err;
        goto done;
    }
    if (rc != 0) {
        out = failed("gen_movelists.exe", rc, &lines);
        goto done;
    }
    strlist_free(&lines);
    char chars[24];
    snprintf(chars, sizeof chars, "%02" PRIx64, char_id);
    strlist_push(&measure, "--chars");
    strlist_push(&measure, chars);
    strlist_push(&measure, "--repo-root");
    strlist_push(&measure, root);
    if (!editor_data_run_streaming(&measure, root, on_line, ctx, timeout_ms, &rc, &lines, &err)) {
        out = err;
        goto done;
    }
    const char *summary = "";
    for (size_t i = lines.n; i-- > 0;) {
        if (util_startswith(lines.v[i], "measured ")) {
            summary = lines.v[i];
            break;
        }
    }
    StrList problems = {0};
    for (size_t i = 0; i < lines.n; i++)
        if (util_startswith(lines.v[i], "PROBLEM ")) strlist_push(&problems, lines.v[i] + strlen("PROBLEM "));
    if (rc != 0 && rc != 1) { /* 1: some jobs had no result; the rest was merged and the pages were generated */
        out = failed("measure_movelists.exe", rc, &lines);
        strlist_free(&problems);
        goto done;
    }
    char name[32];
    snprintf(name, sizeof name, "char_%02" PRIx64 ".ml", char_id);
    char *src = fmt("%s\\ports\\port\\dist\\movelists\\%s", root, name);
    if (!util_file_exists(src)) {
        out = fmt("%s was not generated", src);
        free(src);
        strlist_free(&problems);
        goto done;
    }
    if (before_sync && !before_sync(sync_ctx)) { /* cancelled: no copy, no cache drop, no message */
        free(src);
        strlist_free(&problems);
        goto done;
    }
    char *dst_dir = editor_data_dist_movelist_dir(root);
    char *dst = fmt("%s\\%s", dst_dir, name);
    if (!util_mkdirs(dst_dir)) {
        out = fmt("OSError: cannot create %s", dst_dir);
    } else if (!CopyFileA(src, dst, FALSE)) {
        out = fmt("OSError: cannot copy %s to %s: [WinError %lu]", src, dst, (unsigned long)GetLastError());
    }
    if (out) { /* the Python's shutil.copyfile raises there */
        free(dst);
        free(dst_dir);
        free(src);
        strlist_free(&problems);
        goto done;
    }
    editor_data_drop_measured(root);
    char *joined = fmt("%s; %s copied to %s", summary, name, dst_dir);
    out = util_py_lstrip_chars(joined, "; ");
    free(joined);
    ok = true;
    if (problems.n) {
        char *list = strlist_join(&problems, "; ");
        char *both = fmt("%s; %s", out, list);
        free(list);
        free(out);
        out = both;
        ok = false;
    }
    strlist_free(&problems);
    free(dst);
    free(dst_dir);
    free(src);
done:
    strlist_free(&gen);
    strlist_free(&measure);
    strlist_free(&lines);
    free(root);
    if (msg) *msg = out;
    else free(out);
    return ok;
}
