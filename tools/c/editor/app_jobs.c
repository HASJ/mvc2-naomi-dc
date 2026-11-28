/* app_jobs: Measure & Update Movelist and Rebuild EXE (tools/move_editor/app.py:5091-5224, and its part of 1072-1093:
 * _set_measure_state, _progress, _elapsed). The two jobs are the only threads of the editor.
 *
 * Each job runs on a thread of its own (_beginthreadex) that gets a heap copy of what it needs (the root, the
 * character, the cmake program) and never sees App, the Tkc or any UI storage. It talks to the Tk thread through a queue with one
 * lock: the newest raw progress line and one terminal (ok, message). The Tk side polls the queue with tkc_after (200 ms
 * for the measurement, 250 ms for the rebuild), as the Python's root.after polls its queue.Queue, and stays busy
 * (measure_pending, rebuild_pending) until a poll has taken the result, so a second start in the gap is refused.
 *
 * Where it differs from app.py, and why:
 *   - a poll takes only the newest line since the last poll (the Python drains every line and keeps the last): the
 *     status shows the same text;
 *   - a die (util_die) on a worker thread is caught by the worker's own recovery point (util_die_hook is per thread)
 *     and becomes the job's failure result, with the die's text as the message (the Python's "Class: message" of an
 *     exception; the library's typed errors keep their class prefix);
 *   - a thread that cannot start is a failure result "RuntimeError: can't start new thread", shown by the next poll
 *     through the usual finish (the Python's Thread.start raises out of the command);
 *   - closing (app_jobs_free) abandons a running job: the timers are cancelled, the queue is marked abandoned, and the
 *     UI's handles and references are dropped without waiting for or ending the worker or its children. The worker
 *     then discards its lines and its result, and a measurement that has not yet copied its page skips the copy and
 *     the measured-cache drop (editor_data_measure_and_sync_gated). The Python's daemon threads die with the process;
 *   - a poll that finds the root window gone abandons its job the same way instead of touching the destroyed widgets;
 *   - the elapsed clock is app_clock (time.monotonic and QueryPerformanceCounter, as app.h says), so tests can fake it;
 *   - str.strip() of a progress line strips the ASCII whitespace of util_py_strip, not every Unicode space;
 *   - btn_measure is NULL until the Movelist workspace is built (stage 5): the button is then left alone;
 *   - game_root (app_jobs_fields.inc) is a test seam: the measurement, the rebuild and the EXE check use it in place of
 *     repo_root when it is set (the tests point it at a scratch root); a rebuild with game_root set and no
 *     rebuild_cmake fails ("RuntimeError: ...") without running anything, so no test can reach the real cmake;
 *   - app_jobs_live_workers (an app.h request) counts the worker threads that have not returned, for the tests. */
#include "app.h"

#include <process.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static volatile LONG live_workers;

int app_jobs_live_workers(void)
{
    return (int)InterlockedCompareExchange(&live_workers, 0, 0);
}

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

/* strdup that never dies: a worker's die hook and its line handler use it */
static char *dup_or_null(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = malloc(n);
    if (d) memcpy(d, s, n);
    return d;
}

/* ---- the queue: one lock, the newest line, one terminal result ---- */

typedef struct {
    CRITICAL_SECTION lock;
    volatile LONG refs; /* the worker's and the Tk side's */
    bool abandoned;     /* the Tk side has gone: the worker publishes nothing */
    char *line;         /* the newest raw line no poll has taken; NULL: none */
    bool done, ok;
    char *msg;          /* the terminal message until the Tk side takes it */
} JobQueue;

struct AppMeasureQueue {
    JobQueue q;
};
struct AppRebuildQueue {
    JobQueue q;
};
/* the UI-side join handle of a worker */
struct AppMeasureThread {
    HANDLE handle;
    unsigned id;
};
struct AppRebuildThread {
    HANDLE handle;
    unsigned id;
};

static void queue_init(JobQueue *q)
{
    memset(q, 0, sizeof *q);
    InitializeCriticalSection(&q->lock);
    q->refs = 2;
}

/* q is the first member of the struct that was allocated: the last reference frees it */
static void queue_release(JobQueue *q)
{
    if (InterlockedDecrement(&q->refs) != 0) return;
    DeleteCriticalSection(&q->lock);
    free(q->line);
    free(q->msg);
    free(q);
}

static void queue_abandon(JobQueue *q)
{
    EnterCriticalSection(&q->lock);
    q->abandoned = true;
    char *line = q->line, *msg = q->msg;
    q->line = q->msg = NULL;
    q->done = false;
    LeaveCriticalSection(&q->lock);
    free(line);
    free(msg);
}

/* The worker's progress line (EdLineFn): the copy is made before the lock, the old line freed after it. */
static void queue_line(void *ctx, const char *line)
{
    JobQueue *q = ctx;
    char *copy = dup_or_null(line);
    if (!copy) return;
    EnterCriticalSection(&q->lock);
    char *old = NULL;
    if (q->abandoned) old = copy;
    else {
        old = q->line;
        q->line = copy;
    }
    LeaveCriticalSection(&q->lock);
    free(old);
}

/* The worker's single terminal result; msg is taken (freed when nobody will read it). */
static void queue_publish(JobQueue *q, bool ok, char *msg)
{
    EnterCriticalSection(&q->lock);
    if (!q->abandoned) {
        q->done = true;
        q->ok = ok;
        q->msg = msg ? msg : dup_or_null("");
        msg = NULL;
    }
    LeaveCriticalSection(&q->lock);
    free(msg);
}

/* The Tk side's poll: the terminal result (true) or none, and the newest line (NULL: none); both the caller's. */
static bool queue_take(JobQueue *q, bool *ok, char **msg, char **line)
{
    EnterCriticalSection(&q->lock);
    bool done = q->done;
    *ok = q->ok;
    *msg = NULL;
    if (done) {
        *msg = q->msg;
        q->msg = NULL;
        q->done = false;
    }
    *line = q->line;
    q->line = NULL;
    LeaveCriticalSection(&q->lock);
    return done;
}

/* The measurement's final-copy gate (EdBeforeSyncFn): a page is copied only while the editor still waits for it. */
static bool queue_gate(void *ctx)
{
    JobQueue *q = ctx;
    EnterCriticalSection(&q->lock);
    bool go = !q->abandoned;
    LeaveCriticalSection(&q->lock);
    return go;
}

/* ---- the workers ---- */

typedef struct {
    JobQueue *q;
    char *root, *cmake;
    int char_id;
    bool ok;
    char *msg;
    jmp_buf jump; /* the worker's recovery point */
    char *die;    /* the text of a caught die */
    bool refuse;  /* a rebuild of a test root with no fake cmake: fails without running anything */
} Job;

static Job *job_new(JobQueue *q, const char *root, int char_id, const char *cmake)
{
    Job *job = util_xcalloc(1, sizeof *job);
    job->q = q;
    job->root = util_xstrdup(root);
    job->cmake = cmake ? util_xstrdup(cmake) : NULL;
    job->char_id = char_id;
    return job;
}

static void job_free(Job *job)
{
    free(job->root);
    free(job->cmake);
    free(job->msg);
    free(job->die);
    free(job);
}

static _Thread_local Job *worker_job; /* the job of this thread while its recovery point is set */

static void worker_die(const char *msg)
{
    Job *job = worker_job;
    free(job->die);
    job->die = dup_or_null(msg);
    longjmp(job->jump, 1);
}

typedef void (*JobBody)(Job *job);

/* Runs body under the worker's recovery point, publishes the one result, then drops the worker's references. */
static void worker_run(Job *job, JobBody body)
{
    void (*old_hook)(const char *) = util_die_hook;
    Job *old_job = worker_job;
    worker_job = job;
    util_die_hook = worker_die;
    if (!setjmp(job->jump)) {
        body(job);
    } else {
        job->ok = false;
        free(job->msg);
        job->msg = job->die ? job->die : dup_or_null("MemoryError");
        job->die = NULL;
    }
    util_die_hook = old_hook;
    worker_job = old_job;
    queue_publish(job->q, job->ok, job->msg);
    job->msg = NULL;
    queue_release(job->q);
    job_free(job);
    InterlockedDecrement(&live_workers);
}

/* work() of _start_measure (app.py:5128-5133) */
static void measure_body(Job *job)
{
    job->ok = editor_data_measure_and_sync_gated(job->root, job->char_id, queue_line, job->q, 900000, queue_gate,
                                                 job->q, &job->msg);
}

/* work() of _on_rebuild_exe (app.py:5192-5197) */
static void rebuild_body(Job *job)
{
    if (job->refuse) {
        job->ok = false;
        job->msg = util_xstrdup("RuntimeError: game_root is a test root and rebuild_cmake is not set; cmake was not run");
        return;
    }
    BackupGitErr err = {0};
    bool ok = false;
    char *msg = NULL;
    if (!backup_git_rebuild_pc_port(job->root, job->cmake, &ok, &msg, &err)) {
        free(msg);
        ok = false;
        msg = err.type ? fmt("%s: %s", err.type, err.msg ? err.msg : "") : util_xstrdup(err.msg ? err.msg : "");
        backup_git_err_free(&err);
    }
    job->ok = ok;
    job->msg = msg;
}

static unsigned __stdcall measure_main(void *arg)
{
    worker_run(arg, measure_body);
    return 0;
}

static unsigned __stdcall rebuild_main(void *arg)
{
    worker_run(arg, rebuild_body);
    return 0;
}

/* Starts the worker; a thread that cannot start publishes a failure result instead, as the worker would. */
static HANDLE start_worker(Job *job, unsigned (__stdcall *fn)(void *), unsigned *id)
{
    InterlockedIncrement(&live_workers);
    uintptr_t h = _beginthreadex(NULL, 0, fn, job, 0, id);
    if (h) return (HANDLE)h;
    *id = 0;
    queue_publish(job->q, false, util_xstrdup("RuntimeError: can't start new thread"));
    queue_release(job->q);
    job_free(job);
    InterlockedDecrement(&live_workers);
    return NULL;
}

static void join_close(HANDLE h)
{
    if (!h) return;
    WaitForSingleObject(h, INFINITE);
    CloseHandle(h);
}

/* ---- the shared parts of app.py:1072-1093 ---- */

static const char *jobs_root(const App *app)
{
    return app->game_root ? app->game_root : app->repo_root;
}

static bool thread_alive(HANDLE h)
{
    return h && WaitForSingleObject(h, 0) == WAIT_TIMEOUT;
}

/* _progress (app.py:1077-1089) */
static void progress(App *app, bool busy)
{
    Tkc *tk = app->tk;
    const char *bar = app->progress_bar;
    if (!bar) return;
    if (busy) {
        app->bg_t0 = app_clock();
        TKC(tk, "winfo", "manager", bar);
        if (!tkc_result(tk)[0]) TKC(tk, "pack", bar, "-side", "right", "-padx", "6 0", "-before", app->status_lbl);
        TKC(tk, bar, "start", "18");
    } else {
        TKC(tk, bar, "stop");
        TKC(tk, "pack", "forget", bar);
    }
}

/* _elapsed (app.py:1091-1093): "m:ss"; the caller frees it */
static char *elapsed(const App *app)
{
    long long sec = (long long)(app_clock() - app->bg_t0);
    if (sec < 0) sec = 0;
    return fmt("%lld:%02lld", sec / 60, sec % 60);
}

/* _set_measure_state (app.py:1072-1075) */
static void set_measure_state(App *app, bool busy)
{
    if (app->btn_measure)
        TKC(app->tk, app->btn_measure, "configure", "-state", busy ? "disabled" : "normal", "-text",
            busy ? "Measuring..." : "Measure & Update Movelist");
    app_menu_state(app, "measure", !busy);
    progress(app, busy);
}

static void error_dialog(App *app, const char *title, const char *msg)
{
    tkc_msg_error(app->tk, NULL, title, msg);
}

/* the root window still exists: a poll after it was destroyed only drops its job */
static bool root_alive(App *app)
{
    Tkc *tk = app->tk;
    return TKC_TRY(tk, "winfo", "exists", ".") && !strcmp(tkc_result(tk), "1");
}

static void drop_measure(App *app)
{
    tkc_after_cancel(app->tk, &app->measure_after_id);
    if (app->measure_queue) {
        queue_abandon(&app->measure_queue->q);
        queue_release(&app->measure_queue->q);
        app->measure_queue = NULL;
    }
    if (app->measure_thread) {
        if (app->measure_thread->handle) CloseHandle(app->measure_thread->handle);
        free(app->measure_thread);
        app->measure_thread = NULL;
    }
    app->measure_pending = false;
}

static void drop_rebuild(App *app)
{
    tkc_after_cancel(app->tk, &app->rebuild_after_id);
    if (app->rebuild_queue) {
        queue_abandon(&app->rebuild_queue->q);
        queue_release(&app->rebuild_queue->q);
        app->rebuild_queue = NULL;
    }
    if (app->rebuild_thread) {
        if (app->rebuild_thread->handle) CloseHandle(app->rebuild_thread->handle);
        free(app->rebuild_thread);
        app->rebuild_thread = NULL;
    }
    app->rebuild_pending = false;
}

/* ---- Measure & Update Movelist ---- */

bool app_measure_running(const App *app)
{
    return app->measure_pending || (app->measure_thread && thread_alive(app->measure_thread->handle));
}

void app_measure_movelist(App *app)
{
    if (!app->char_data) return;
    if (app_measure_running(app)) {
        app_set_status(app, "A measurement is already running.");
        return;
    }
    if (app_rebuild_running(app)) {
        error_dialog(app, "Measure & Update Movelist",
                     "A rebuild is replacing mvc2dc.exe. Wait for it to finish, then measure.");
        return;
    }
    if (app_test_game_running(app)) {
        error_dialog(app, "Measure & Update Movelist",
                     "Close the test game first: the measurement starts the game from the same folder.");
        return;
    }
    char *exe = fmt("%s\\ports\\build-dist\\mvc2dc.exe", jobs_root(app));
    bool has_exe = util_file_exists(exe);
    free(exe);
    if (!has_exe) {
        error_dialog(app, "Measure & Update Movelist",
                     "Could not find ports/build-dist/mvc2dc.exe.\nBuild and install the PC port first.");
        return;
    }
    if (app->dirty_data &&
        !tkc_msg_yesno(app->tk, NULL, "Unsaved changes",
                       "The measurement uses the installed PLXX_DAT.BIN, which does not have your unsaved edits.\n\n"
                       "Save first (turn on 'Update movelist (.ml) on Save' to measure after saving). "
                       "Measure the installed data anyway?"))
        return;
    app_start_measure(app, app->char_id);
}

static void poll_measure(void *ctx);

/* _finish_measure (app.py:5163-5173) */
static void finish_measure(App *app, bool ok, const char *msg)
{
    app->measure_pending = false;
    set_measure_state(app, false);
    int cid = app->measure_char;
    char *status = fmt("pl%02x movelist %s: %s", cid, ok ? "updated" : "NOT updated", msg);
    app_set_status(app, status);
    free(status);
    if (cid == app->char_id && app->char_data) app_flush_live_readout(app); /* load_measured dropped its cache */
    char *text = fmt("pl%02x: %s", cid, msg);
    if (ok) tkc_msg_info(app->tk, NULL, "Measure & Update Movelist", text);
    else error_dialog(app, "Measure & Update Movelist", text);
    free(text);
}

/* _poll_measure (app.py:5142-5161) */
static void poll_measure(void *ctx)
{
    App *app = ctx;
    if (!app->measure_queue) return;
    if (!root_alive(app)) {
        drop_measure(app);
        return;
    }
    bool ok;
    char *msg, *line;
    if (queue_take(&app->measure_queue->q, &ok, &msg, &line)) {
        free(line);
        if (!msg) msg = util_xstrdup("");
        /* the worker has published its result: join it, then drop the UI's handle and reference */
        if (app->measure_thread) {
            join_close(app->measure_thread->handle);
            free(app->measure_thread);
            app->measure_thread = NULL;
        }
        queue_release(&app->measure_queue->q);
        app->measure_queue = NULL;
        finish_measure(app, ok, msg);
        free(msg);
        return;
    }
    if (line) {
        char *stripped = util_py_strip(line);
        if (stripped[0]) {
            size_t i = 0, cp = 0; /* [:140], in code points */
            for (; stripped[i]; i++) {
                if (((unsigned char)stripped[i] & 0xC0) == 0x80) continue;
                if (cp == 140) break;
                cp++;
            }
            free(app->measure_last);
            app->measure_last = util_xstrndup(stripped, i);
        }
        free(stripped);
        free(line);
    }
    char *el = elapsed(app);
    char *status = fmt("Measuring pl%02x (%s): %s", app->measure_char, el,
                       app->measure_last ? app->measure_last : "starting...");
    app_set_status(app, status);
    free(status);
    free(el);
    tkc_after(app->tk, &app->measure_after_id, 200, poll_measure, app);
}

/* _start_measure (app.py:5119-5140) */
void app_start_measure(App *app, int char_id)
{
    if (app_measure_running(app)) return;
    app->measure_char = char_id;
    free(app->measure_last);
    app->measure_last = util_xstrdup("");
    struct AppMeasureQueue *mq = util_xcalloc(1, sizeof *mq);
    queue_init(&mq->q);
    app->measure_queue = mq;
    Job *job = job_new(&mq->q, jobs_root(app), char_id, NULL);

    app->measure_pending = true;
    set_measure_state(app, true);
    char *status = fmt("Measuring pl%02x in the game (takes minutes; the game window stays minimized)...", char_id);
    app_set_status(app, status);
    free(status);
    struct AppMeasureThread *th = util_xcalloc(1, sizeof *th);
    th->handle = start_worker(job, measure_main, &th->id);
    app->measure_thread = th;
    tkc_after(app->tk, &app->measure_after_id, 200, poll_measure, app);
}

/* ---- Rebuild EXE ---- */

bool app_rebuild_running(const App *app)
{
    return app->rebuild_pending || (app->rebuild_thread && thread_alive(app->rebuild_thread->handle));
}

/* _poll_rebuild (app.py:5207-5223) */
static void poll_rebuild(void *ctx)
{
    App *app = ctx;
    if (!app->rebuild_queue) return;
    if (!root_alive(app)) {
        drop_rebuild(app);
        return;
    }
    bool ok;
    char *msg, *line;
    bool done = queue_take(&app->rebuild_queue->q, &ok, &msg, &line);
    free(line);
    if (done && !msg) msg = util_xstrdup("");
    if (!done) {
        char *el = elapsed(app);
        char *status = fmt("Rebuilding mvc2dc.exe (%s)...", el);
        app_set_status(app, status);
        free(status);
        free(el);
        tkc_after(app->tk, &app->rebuild_after_id, 250, poll_rebuild, app);
        return;
    }
    if (app->rebuild_thread) {
        join_close(app->rebuild_thread->handle);
        free(app->rebuild_thread);
        app->rebuild_thread = NULL;
    }
    queue_release(&app->rebuild_queue->q);
    app->rebuild_queue = NULL;
    app->rebuild_pending = false;
    app_menu_state(app, "rebuild", true);
    progress(app, false);
    if (ok) {
        app->dirty_src_c = false;
        app_set_status(app, msg);
        tkc_msg_info(app->tk, NULL, "Build Complete", msg);
    } else {
        app_set_status(app, "Build failed (see error dialog).");
        tkc_msg_error(app->tk, NULL, "Build Failed", msg);
    }
    free(msg);
}

/* _on_rebuild_exe (app.py:5180-5205) */
void app_on_rebuild_exe(App *app)
{
    if (app_measure_running(app)) {
        error_dialog(app, "Rebuild EXE", "A measurement is using mvc2dc.exe. Wait for it to finish, then rebuild.");
        return;
    }
    if (app_rebuild_running(app)) {
        app_set_status(app, "A rebuild is already running.");
        return;
    }
    struct AppRebuildQueue *rq = util_xcalloc(1, sizeof *rq);
    queue_init(&rq->q);
    app->rebuild_queue = rq;
    Job *job = job_new(&rq->q, jobs_root(app), 0, app->rebuild_cmake);
    job->refuse = app->game_root && !app->rebuild_cmake;

    app->rebuild_pending = true;
    app_menu_state(app, "rebuild", false);
    progress(app, true);
    app_set_status(app, "Rebuilding mvc2dc.exe (0:00)...");
    struct AppRebuildThread *th = util_xcalloc(1, sizeof *th);
    th->handle = start_worker(job, rebuild_main, &th->id);
    app->rebuild_thread = th;
    tkc_after(app->tk, &app->rebuild_after_id, 250, poll_rebuild, app);
}

/* ---- closing ---- */

void app_jobs_free(App *app)
{
    if (!app) return;
    drop_measure(app);
    drop_rebuild(app);
    free(app->measure_last);
    app->measure_last = NULL;
}
