/* proc: a hidden child process with captured output. See proc.h. */
#include "proc.h"

#include <string.h>
#include <wchar.h>
#include <windows.h>

static char *fmt_msg(const char *fmt, ...) UTIL_PRINTF(1, 2);

static char *fmt_msg(const char *fmt, ...)
{
    StrBuf sb;
    va_list ap;
    sb_init(&sb);
    va_start(ap, fmt);
    sb_vprintf(&sb, fmt, ap);
    va_end(ap);
    return sb.s; /* the buffer itself: sb_take would allocate a new empty one */
}

/* UTF-8 to a malloc'ed wide string (ill-formed bytes become U+FFFD, as MultiByteToWideChar does without the flag). */
static wchar_t *wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) return util_xcalloc(1, sizeof(wchar_t));
    w = util_xmalloc((size_t)n * sizeof *w);
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

static char *narrow(const wchar_t *w, size_t len)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w, (int)len, NULL, 0, NULL, NULL);
    char *s = util_xmalloc((size_t)(n > 0 ? n : 0) + 1);
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w, (int)len, s, n, NULL, NULL);
    s[n > 0 ? n : 0] = '\0';
    return s;
}

char *proc_cmdline(const char *const *argv, size_t argc)
{
    StrBuf sb;
    sb_init(&sb);
    for (size_t i = 0; i < argc; i++) {
        const char *a = argv[i];
        size_t bs = 0;
        bool needquote = a[0] == '\0' || strchr(a, ' ') != NULL || strchr(a, '\t') != NULL;
        if (i) sb_putc(&sb, ' ');
        if (needquote) sb_putc(&sb, '"');
        for (const char *p = a; *p; p++) {
            if (*p == '\\') {
                bs++;
            } else if (*p == '"') {
                for (size_t k = 0; k < bs * 2; k++) sb_putc(&sb, '\\');
                bs = 0;
                sb_puts(&sb, "\\\"");
            } else {
                for (size_t k = 0; k < bs; k++) sb_putc(&sb, '\\');
                bs = 0;
                sb_putc(&sb, *p);
            }
        }
        for (size_t k = 0; k < bs; k++) sb_putc(&sb, '\\');
        if (needquote) {
            for (size_t k = 0; k < bs; k++) sb_putc(&sb, '\\');
            sb_putc(&sb, '"');
        }
    }
    return sb.s; /* the buffer itself: sb_take would allocate a new empty one */
}

/* ---- the environment ---- */

StrList proc_env_current(void)
{
    StrList l = {0};
    wchar_t *env = GetEnvironmentStringsW();
    if (!env) return l;
    for (const wchar_t *p = env; *p; p += wcslen(p) + 1) {
        char *s = narrow(p, wcslen(p));
        VEC_PUSH(&l, s);
    }
    FreeEnvironmentStringsW(env);
    return l;
}

/* Whether entry is "NAME=..." for name, without ASCII case. An entry that starts with '=' (the "=C:" kind) has its
 * name after that first '='. */
static bool entry_is(const char *entry, const char *name)
{
    size_t i = 0;
    while (name[i]) {
        char a = entry[i], b = name[i];
        if (a >= 'a' && a <= 'z') a = (char)(a - 32);
        if (b >= 'a' && b <= 'z') b = (char)(b - 32);
        if (a != b || a == '\0') return false;
        i++;
    }
    return entry[i] == '=' && (i > 0 || entry[0] != '=');
}

bool proc_env_remove(StrList *env, const char *name)
{
    size_t j = 0;
    bool gone = false;
    for (size_t i = 0; i < env->n; i++) {
        if (entry_is(env->v[i], name)) {
            free(env->v[i]);
            gone = true;
        } else {
            env->v[j++] = env->v[i];
        }
    }
    env->n = j;
    return gone;
}

void proc_env_set(StrList *env, const char *name, const char *value)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%s=%s", name, value);
    for (size_t i = 0; i < env->n; i++) {
        if (entry_is(env->v[i], name)) {
            free(env->v[i]);
            env->v[i] = sb.s;
            return;
        }
    }
    VEC_PUSH(env, sb.s);
}

const char *proc_env_get(const StrList *env, const char *name)
{
    for (size_t i = 0; i < env->n; i++) {
        if (entry_is(env->v[i], name)) return env->v[i] + strlen(name) + 1;
    }
    return NULL;
}

/* A Unicode environment block: the entries, each ended by a NUL, and one more NUL (two for an empty block). */
static wchar_t *env_block(const char *const *env, size_t n)
{
    size_t total = 0, at = 0;
    wchar_t **w = util_xcalloc(n ? n : 1, sizeof *w);
    wchar_t *block;
    for (size_t i = 0; i < n; i++) {
        w[i] = wide(env[i]);
        total += wcslen(w[i]) + 1;
    }
    block = util_xmalloc((total + 2) * sizeof *block);
    for (size_t i = 0; i < n; i++) {
        size_t k = wcslen(w[i]) + 1;
        memcpy(block + at, w[i], k * sizeof *block);
        at += k;
        free(w[i]);
    }
    free(w);
    block[at++] = L'\0';
    if (at == 1) block[at] = L'\0';
    return block;
}

/* ---- running ---- */

typedef struct {
    HANDLE h;
    StrBuf buf;
} PipeRead;

static DWORD WINAPI read_thread(LPVOID arg)
{
    PipeRead *r = arg;
    char buf[4096];
    DWORD got;
    while (ReadFile(r->h, buf, sizeof buf, &got, NULL) && got > 0) sb_putn(&r->buf, buf, got);
    return 0;
}

static void close_all(HANDLE *hs, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (hs[i] && hs[i] != INVALID_HANDLE_VALUE) CloseHandle(hs[i]);
        hs[i] = NULL;
    }
}

bool proc_run(const char *const *argv, size_t argc, const ProcOptions *opt, ProcResult *res, char **err,
              unsigned long *winerr)
{
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    /* out_r, out_w, err_r, err_w, nul */
    HANDLE h[5] = {NULL, NULL, NULL, NULL, NULL};
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    PipeRead ro, re;
    HANDLE th[2] = {NULL, NULL};
    DWORD code = 0, last_err = 0, wait;
    BOOL started;
    wchar_t *cmdw, *envw = NULL, *cwdw = NULL;
    char *cmd;
    bool timed_out = false;

    memset(res, 0, sizeof *res);
    if (err) *err = NULL;
    if (argc == 0) {
        if (err) *err = util_xstrdup("no program to run");
        if (winerr) *winerr = ERROR_INVALID_PARAMETER;
        return false;
    }
    if (!CreatePipe(&h[0], &h[1], &sa, 0) || !CreatePipe(&h[2], &h[3], &sa, 0)) {
        last_err = GetLastError();
        close_all(h, 5);
        if (err) *err = fmt_msg("CreatePipe failed (%lu)", (unsigned long)last_err);
        if (winerr) *winerr = last_err;
        return false;
    }
    SetHandleInformation(h[0], HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(h[2], HANDLE_FLAG_INHERIT, 0);
    h[4] = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    cmd = proc_cmdline(argv, argc);
    cmdw = wide(cmd);
    if (opt && opt->env) envw = env_block(opt->env, opt->nenv);
    if (opt && opt->cwd) cwdw = wide(opt->cwd);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    if (opt && opt->use_show_window) {
        si.dwFlags |= STARTF_USESHOWWINDOW;
        si.wShowWindow = (WORD)opt->show_window;
    }
    si.hStdInput = h[4] == INVALID_HANDLE_VALUE ? NULL : h[4];
    si.hStdOutput = h[1];
    si.hStdError = h[3];
    started = CreateProcessW(NULL, cmdw, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, envw, cwdw, &si,
                             &pi);
    last_err = GetLastError(); /* before CloseHandle, which may change it */
    free(cmdw);
    free(envw);
    free(cwdw);
    CloseHandle(h[1]);
    CloseHandle(h[3]);
    h[1] = h[3] = NULL;
    close_all(&h[4], 1);
    if (!started) {
        close_all(h, 4);
        if (err) *err = fmt_msg("CreateProcess failed (%lu) on: %s", (unsigned long)last_err, cmd);
        if (winerr) *winerr = last_err;
        free(cmd);
        return false;
    }
    free(cmd);
    ro.h = h[0];
    re.h = h[2];
    sb_init(&ro.buf);
    sb_init(&re.buf);
    th[0] = CreateThread(NULL, 0, read_thread, &ro, 0, NULL);
    th[1] = CreateThread(NULL, 0, read_thread, &re, 0, NULL);
    if (!th[0]) read_thread(&ro); /* no thread: read here (a full other pipe could then stall the child) */
    if (!th[1]) read_thread(&re);
    wait = WaitForSingleObject(pi.hProcess, (opt && opt->timeout_ms) ? opt->timeout_ms : INFINITE);
    if (wait == WAIT_TIMEOUT) {
        timed_out = true;
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, INFINITE);
    }
    /* The pipes end when every holder of their write ends is gone (the child and anything it started). */
    for (int i = 0; i < 2; i++) {
        if (th[i]) {
            WaitForSingleObject(th[i], INFINITE);
            CloseHandle(th[i]);
        }
    }
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    close_all(h, 4);
    res->timed_out = timed_out;
    res->code = timed_out ? -1 : (int)code;
    res->out_len = ro.buf.len;
    res->err_len = re.buf.len;
    res->out = ro.buf.s;
    res->err = re.buf.s;
    return true;
}

bool proc_spawn(const char *const *argv, size_t argc, const ProcSpawnOptions *opt, ProcChild *ch, char **err,
                unsigned long *winerr)
{
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE nul_in = INVALID_HANDLE_VALUE, nul_out = INVALID_HANDLE_VALUE;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD last_err, flags = CREATE_UNICODE_ENVIRONMENT;
    BOOL started, inherit = FALSE;
    wchar_t *cmdw, *envw = NULL, *cwdw = NULL;
    char *cmd;

    memset(ch, 0, sizeof *ch);
    if (err) *err = NULL;
    if (argc == 0) {
        if (err) *err = util_xstrdup("no program to run");
        if (winerr) *winerr = ERROR_INVALID_PARAMETER;
        return false;
    }
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (opt && opt->std_nul) {
        nul_in = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
        nul_out = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
        si.dwFlags |= STARTF_USESTDHANDLES;
        si.hStdInput = nul_in == INVALID_HANDLE_VALUE ? NULL : nul_in;
        si.hStdOutput = nul_out == INVALID_HANDLE_VALUE ? NULL : nul_out;
        si.hStdError = si.hStdOutput;
        inherit = TRUE;
    }
    if (opt && opt->show_window >= 0) {
        si.dwFlags |= STARTF_USESHOWWINDOW;
        si.wShowWindow = (WORD)opt->show_window;
    }
    if (opt) flags |= (DWORD)opt->creation_flags;
    cmd = proc_cmdline(argv, argc);
    cmdw = wide(cmd);
    if (opt && opt->env) envw = env_block(opt->env, opt->nenv);
    if (opt && opt->cwd) cwdw = wide(opt->cwd);
    started = CreateProcessW(NULL, cmdw, NULL, NULL, inherit, flags, envw, cwdw, &si, &pi);
    last_err = GetLastError();
    free(cmdw);
    free(envw);
    free(cwdw);
    if (nul_in != INVALID_HANDLE_VALUE) CloseHandle(nul_in);
    if (nul_out != INVALID_HANDLE_VALUE) CloseHandle(nul_out);
    if (!started) {
        if (err) *err = fmt_msg("CreateProcess failed (%lu) on: %s", (unsigned long)last_err, cmd);
        if (winerr) *winerr = last_err;
        free(cmd);
        return false;
    }
    free(cmd);
    CloseHandle(pi.hThread);
    ch->process = pi.hProcess;
    ch->pid = pi.dwProcessId;
    return true;
}

bool proc_wait(ProcChild *ch, unsigned long timeout_ms)
{
    DWORD code = 0;
    if (ch->exited) return true;
    if (!ch->process) return false;
    if (WaitForSingleObject(ch->process, (DWORD)timeout_ms) != WAIT_OBJECT_0) return false;
    GetExitCodeProcess(ch->process, &code);
    ch->code = (int)code;
    ch->exited = true;
    return true;
}

bool proc_poll(ProcChild *ch)
{
    return proc_wait(ch, 0);
}

void proc_kill(ProcChild *ch)
{
    if (ch->process && !proc_poll(ch)) TerminateProcess(ch->process, 1);
}

void proc_close(ProcChild *ch)
{
    if (ch->process) CloseHandle(ch->process);
    ch->process = NULL;
}

void proc_result_free(ProcResult *r)
{
    free(r->out);
    free(r->err);
    r->out = r->err = NULL;
    r->out_len = r->err_len = 0;
}

/* ---- text mode ---- */

/* The length of the well-formed UTF-8 sequence at s[i], or 0 when it is ill-formed; then *bad gets the length of its
 * maximal subpart (at least 1), which CPython replaces by one U+FFFD. */
static size_t utf8_at(const unsigned char *s, size_t i, size_t len, size_t *bad)
{
    unsigned c = s[i];
    size_t need, k;
    unsigned lo = 0x80, hi = 0xbf;
    if (c < 0x80) return 1;
    if (c >= 0xc2 && c <= 0xdf) {
        need = 1;
    } else if (c >= 0xe0 && c <= 0xef) {
        need = 2;
        if (c == 0xe0) lo = 0xa0;
        if (c == 0xed) hi = 0x9f;
    } else if (c >= 0xf0 && c <= 0xf4) {
        need = 3;
        if (c == 0xf0) lo = 0x90;
        if (c == 0xf4) hi = 0x8f;
    } else {
        *bad = 1;
        return 0;
    }
    for (k = 1; k <= need; k++) {
        unsigned b;
        if (i + k >= len) {
            *bad = k;
            return 0;
        }
        b = s[i + k];
        if (k == 1 ? (b < lo || b > hi) : (b < 0x80 || b > 0xbf)) {
            *bad = k;
            return 0;
        }
    }
    return need + 1;
}

char *proc_text(const char *data, size_t len, size_t *out_len)
{
    const unsigned char *s = (const unsigned char *)data;
    StrBuf sb;
    size_t i = 0;
    sb_init(&sb);
    while (i < len) {
        size_t bad = 0, n = utf8_at(s, i, len, &bad);
        if (n == 0) {
            sb_puts(&sb, "\xef\xbf\xbd");
            i += bad;
        } else if (n == 1 && s[i] == '\r') {
            sb_putc(&sb, '\n');
            i++;
            if (i < len && s[i] == '\n') i++;
        } else {
            sb_putn(&sb, data + i, n);
            i += n;
        }
    }
    if (out_len) *out_len = sb.len;
    return sb.s; /* the buffer itself: sb_take would allocate a new empty one */
}
