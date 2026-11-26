/* mod_version: the former tools/version.py (deleted after bd9d7e3). See mod_version.h.
 *
 * The form ^v0\.(\d+)\.(\d+)\.(\d+)\.(\d+)$ is checked by hand rather than through pyre: the text can hold NUL bytes,
 * which a C string cannot pass to a pattern, and on a stripped ASCII text the pattern means exactly this: "v0.", then four
 * runs of the digits 0 to 9 joined by ".", and nothing after them (`$` could also match before a final "\n", but strip()
 * has removed it).
 *
 * git is started with CreateProcessA and CREATE_NO_WINDOW, so no window appears. The command line is built from the
 * arguments with the quoting rules of the C runtime's argument parser (each argument in double quotes, a backslash run
 * doubled before a quote and at the end), so a root with spaces or with cmd.exe's special characters passes as one
 * argument. cmd.exe is never involved. Standard output and standard error are read on two pipes, the second by a thread,
 * and both are decoded as Python's text mode does (\r\n and a lone \r become \n). git's environment is this process's
 * without GIT_DIR, GIT_WORK_TREE, GIT_COMMON_DIR, GIT_INDEX_FILE and GIT_OBJECT_DIRECTORY (see GIT_REPO_VARS). */
#include "mod_version.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

#include "util.h"

static const char *const KINDS[MOD_VERSION_KINDS] = {"roadmap", "major", "minor", "fix"};

static char *fmt_msg(const char *fmt, ...) UTIL_PRINTF(1, 2);

static char *fmt_msg(const char *fmt, ...)
{
    StrBuf sb;
    va_list ap;
    sb_init(&sb);
    va_start(ap, fmt);
    sb_vprintf(&sb, fmt, ap);
    va_end(ap);
    return sb_take(&sb);
}

static void set_err(char **err, char *msg)
{
    if (err) {
        *err = msg;
    } else {
        free(msg);
    }
}

char *mod_version_repr(const char *s, size_t len)
{
    StrBuf sb;
    bool has_single = memchr(s, '\'', len) != NULL;
    bool has_double = memchr(s, '"', len) != NULL;
    char quote = (has_single && !has_double) ? '"' : '\'';
    sb_init(&sb);
    sb_putc(&sb, quote);
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == (unsigned char)quote || c == '\\') {
            sb_putc(&sb, '\\');
            sb_putc(&sb, (char)c);
        } else if (c == '\t') {
            sb_puts(&sb, "\\t");
        } else if (c == '\n') {
            sb_puts(&sb, "\\n");
        } else if (c == '\r') {
            sb_puts(&sb, "\\r");
        } else if (c < 0x20 || c >= 0x7f) {
            sb_printf(&sb, "\\x%02x", c);
        } else {
            sb_putc(&sb, (char)c);
        }
    }
    sb_putc(&sb, quote);
    return sb_take(&sb);
}

/* Python's text-mode decoding: \r\n and a lone \r become \n. Returns the new length; out holds at least len bytes. */
static size_t text_newlines(const char *in, size_t len, char *out)
{
    size_t n = 0;
    for (size_t i = 0; i < len; i++) {
        if (in[i] == '\r') {
            out[n++] = '\n';
            if (i + 1 < len && in[i + 1] == '\n') i++;
        } else {
            out[n++] = in[i];
        }
    }
    return n;
}

/* str.strip() on [*b, *e). */
static void strip_range(const char *s, size_t *b, size_t *e)
{
    while (*b < *e && util_py_isspace((unsigned char)s[*b])) (*b)++;
    while (*e > *b && util_py_isspace((unsigned char)s[*e - 1])) (*e)--;
}

/* The Python's order: the whole form is matched first, and only then is each group converted with int(), so a text such
 * as "v0.99999999999999999999abc" gets the form's message, not the overflow's. *v is written only on success. */
bool mod_version_parse(const char *data, size_t len, ModVersion *v, char **err)
{
    char *text;
    size_t b = 0, e, i;
    size_t gs[4], ge[4]; /* the groups' spans in text */
    int group = 0;
    bool ok = true;
    ModVersion r;
    for (i = 0; i < len; i++) {
        if ((unsigned char)data[i] >= 0x80) {
            set_err(err, fmt_msg("VERSION is not ASCII: byte 0x%02x at offset %zu", (unsigned char)data[i], i));
            return false;
        }
    }
    text = util_xmalloc(len + 1);
    e = text_newlines(data, len, text);
    strip_range(text, &b, &e);
    i = b;
    if (e - b < 3 || memcmp(text + b, "v0.", 3) != 0) ok = false;
    if (ok) i += 3;
    while (ok && group < 4) {
        gs[group] = i;
        while (i < e && text[i] >= '0' && text[i] <= '9') i++;
        if (i == gs[group]) {
            ok = false;
            break;
        }
        ge[group++] = i;
        if (group < 4) {
            if (i < e && text[i] == '.') {
                i++;
            } else {
                ok = false;
            }
        }
    }
    if (ok && i != e) ok = false;
    if (!ok) {
        char *rp = mod_version_repr(text + b, e - b);
        set_err(err, fmt_msg("VERSION holds %s, not v0.A.B.C.D", rp));
        free(rp);
        free(text);
        return false;
    }
    for (group = 0; group < 4; group++) {
        int64_t n = 0;
        for (i = gs[group]; i < ge[group]; i++) {
            int d = text[i] - '0';
            if (n > (INT64_MAX - d) / 10) {
                set_err(err, fmt_msg("VERSION holds a number above %lld", (long long)INT64_MAX));
                free(text);
                return false;
            }
            n = n * 10 + d;
        }
        r.n[group] = n;
    }
    free(text);
    *v = r;
    return true;
}

bool mod_version_read(const char *root, ModVersion *v, char **err)
{
    char *path = util_path_join(root, "VERSION");
    size_t len;
    unsigned char *data = util_read_bytes(path, &len);
    bool ok;
    if (!data) {
        set_err(err, fmt_msg("cannot read %s", path));
        free(path);
        return false;
    }
    ok = mod_version_parse((const char *)data, len, v, err);
    free(data);
    free(path);
    return ok;
}

char *mod_version_show(const ModVersion *v)
{
    return fmt_msg("v0.%lld.%lld.%lld.%lld", (long long)v->n[0], (long long)v->n[1], (long long)v->n[2],
                   (long long)v->n[3]);
}

int mod_version_kind(const char *name)
{
    for (int i = 0; i < MOD_VERSION_KINDS; i++) {
        if (strcmp(name, KINDS[i]) == 0) return i;
    }
    return -1;
}

bool mod_version_next(const ModVersion *v, int kind, ModVersion *out, char **err)
{
    ModVersion r = *v;
    if (kind < 0 || kind >= MOD_VERSION_KINDS) {
        set_err(err, fmt_msg("no bump of kind %d", kind));
        return false;
    }
    if (r.n[kind] == INT64_MAX) {
        set_err(err, fmt_msg("the bump would take a number above %lld", (long long)INT64_MAX));
        return false;
    }
    r.n[kind]++;
    for (int i = kind + 1; i < 4; i++) r.n[i] = 0;
    *out = r;
    return true;
}

bool mod_version_bump(const char *root, int kind, ModVersion *out, char **err)
{
    ModVersion v, w;
    char *path, *text;
    bool ok;
    if (!mod_version_read(root, &v, err)) return false;
    if (!mod_version_next(&v, kind, &w, err)) return false;
    path = util_path_join(root, "VERSION");
    text = mod_version_show(&w);
    {
        StrBuf sb;
        sb_init(&sb);
        sb_puts(&sb, text);
        sb_putc(&sb, '\n');
        ok = util_write_bytes(path, sb.s, sb.len);
        sb_free(&sb);
    }
    if (!ok) set_err(err, fmt_msg("cannot write %s", path));
    free(text);
    free(path);
    if (ok) *out = w;
    return ok;
}

/* ---- running git ---- */

/* One argument quoted for the C runtime's parser. */
static void quote_arg(StrBuf *sb, const char *a)
{
    size_t slashes = 0;
    sb_putc(sb, '"');
    for (const char *p = a; *p; p++) {
        if (*p == '\\') {
            slashes++;
            continue;
        }
        if (*p == '"') {
            for (size_t k = 0; k < slashes * 2 + 1; k++) sb_putc(sb, '\\');
        } else {
            for (size_t k = 0; k < slashes; k++) sb_putc(sb, '\\');
        }
        slashes = 0;
        sb_putc(sb, *p);
    }
    for (size_t k = 0; k < slashes * 2; k++) sb_putc(sb, '\\');
    sb_putc(sb, '"');
}

typedef struct {
    HANDLE h;
    StrBuf out;
} PipeRead;

static void read_all(PipeRead *r)
{
    char buf[4096];
    DWORD got;
    while (ReadFile(r->h, buf, sizeof buf, &got, NULL) && got > 0) sb_putn(&r->out, buf, got);
}

static DWORD WINAPI read_thread(LPVOID arg)
{
    read_all(arg);
    return 0;
}

/* Text-mode decoding of a captured stream, in place. */
static void decode_text(StrBuf *sb)
{
    if (!sb->s) return;
    sb->len = text_newlines(sb->s, sb->len, sb->s);
    sb->s[sb->len] = '\0';
}

typedef struct {
    int code;
    char *out, *err; /* decoded, malloc'ed */
} GitRun;

/* The variables with which git acts on another repository than the one -C names (GIT_DIR overrides the discovery from
 * -C ROOT, and git sets it inside its hooks and in `git rebase --exec`). They are removed from git's environment. The
 * Python passes them on; the C is stricter on purpose. */
static const char *const GIT_REPO_VARS[] = {"GIT_DIR", "GIT_WORK_TREE", "GIT_COMMON_DIR", "GIT_INDEX_FILE",
                                            "GIT_OBJECT_DIRECTORY"};

/* Whether the environment entry "NAME=value" names one of GIT_REPO_VARS (names compared without case, as Windows does). */
static bool is_repo_var(const wchar_t *entry)
{
    for (size_t k = 0; k < sizeof GIT_REPO_VARS / sizeof GIT_REPO_VARS[0]; k++) {
        const char *name = GIT_REPO_VARS[k];
        size_t i = 0;
        while (name[i]) {
            wchar_t c = entry[i];
            if (c >= L'a' && c <= L'z') c = (wchar_t)(c - 32);
            if (c != (wchar_t)name[i]) break;
            i++;
        }
        if (name[i] == '\0' && entry[i] == L'=') return true;
    }
    return false;
}

/* This process's environment without GIT_REPO_VARS, as a Unicode block for CREATE_UNICODE_ENVIRONMENT, malloc'ed, or NULL
 * when the environment cannot be read. */
static wchar_t *child_env(void)
{
    wchar_t *env = GetEnvironmentStringsW(), *out, *q;
    size_t total = 0;
    if (!env) return NULL;
    for (const wchar_t *p = env; *p; p += wcslen(p) + 1) total += wcslen(p) + 1;
    out = util_xmalloc((total + 2) * sizeof *out);
    q = out;
    for (const wchar_t *p = env; *p; p += wcslen(p) + 1) {
        size_t n = wcslen(p) + 1;
        if (is_repo_var(p)) continue;
        memcpy(q, p, n * sizeof *q);
        q += n;
    }
    *q++ = L'\0';
    if (q == out + 1) *q = L'\0'; /* an empty block is two NULs */
    FreeEnvironmentStringsW(env);
    return out;
}

/* git -C root args...; false (with *err set) when git cannot be started. */
static bool run_git(const char *root, const char *const *args, size_t nargs, GitRun *run, char **err)
{
    StrBuf cmd;
    SECURITY_ATTRIBUTES sa = {sizeof sa, NULL, TRUE};
    HANDLE out_r = NULL, out_w = NULL, err_r = NULL, err_w = NULL, nul;
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    PipeRead ro, re;
    HANDLE th;
    DWORD code = 0, last_err;
    BOOL started;
    wchar_t *env;

    sb_init(&cmd);
    sb_puts(&cmd, "git -C ");
    quote_arg(&cmd, root);
    for (size_t i = 0; i < nargs; i++) {
        sb_putc(&cmd, ' ');
        quote_arg(&cmd, args[i]);
    }
    if (!CreatePipe(&out_r, &out_w, &sa, 0)) {
        set_err(err, fmt_msg("could not run git: CreatePipe failed (%lu)", (unsigned long)GetLastError()));
        sb_free(&cmd);
        return false;
    }
    if (!CreatePipe(&err_r, &err_w, &sa, 0)) {
        last_err = GetLastError();
        CloseHandle(out_r);
        CloseHandle(out_w);
        set_err(err, fmt_msg("could not run git: CreatePipe failed (%lu)", (unsigned long)last_err));
        sb_free(&cmd);
        return false;
    }
    env = child_env();
    if (!env) {
        last_err = GetLastError();
        CloseHandle(out_r);
        CloseHandle(out_w);
        CloseHandle(err_r);
        CloseHandle(err_w);
        set_err(err, fmt_msg("could not run git: GetEnvironmentStrings failed (%lu)", (unsigned long)last_err));
        sb_free(&cmd);
        return false;
    }
    SetHandleInformation(out_r, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(err_r, HANDLE_FLAG_INHERIT, 0);
    nul = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    si.hStdOutput = out_w;
    si.hStdError = err_w;
    started = CreateProcessA(NULL, cmd.s, NULL, NULL, TRUE, CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, env, NULL, &si,
                             &pi);
    last_err = GetLastError(); /* before CloseHandle, which may change it */
    free(env);
    CloseHandle(out_w);
    CloseHandle(err_w);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!started) {
        set_err(err, fmt_msg("could not run git: CreateProcess failed (%lu) on: %s", (unsigned long)last_err, cmd.s));
        CloseHandle(out_r);
        CloseHandle(err_r);
        sb_free(&cmd);
        return false;
    }
    sb_free(&cmd);
    ro.h = out_r;
    sb_init(&ro.out);
    re.h = err_r;
    sb_init(&re.out);
    th = CreateThread(NULL, 0, read_thread, &re, 0, NULL);
    read_all(&ro);
    if (th) {
        WaitForSingleObject(th, INFINITE);
        CloseHandle(th);
    } else {
        read_all(&re);
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(out_r);
    CloseHandle(err_r);
    decode_text(&ro.out);
    decode_text(&re.out);
    run->code = (int)code;
    run->out = sb_take(&ro.out);
    run->err = sb_take(&re.out);
    return true;
}

/* The length of the UTF-8 encoding of a character that str.isspace() accepts, starting at s[i] (before e), or 0. The set
 * is that of Python 3.15: the ASCII whitespace of util_py_isspace, U+0085, U+00A0, U+1680, U+2000 to U+200A, U+2028,
 * U+2029, U+202F, U+205F and U+3000. */
static size_t space_at(const char *str, size_t i, size_t e)
{
    const unsigned char *s = (const unsigned char *)str;
    if (i >= e) return 0;
    if (s[i] < 0x80) return util_py_isspace(s[i]) ? 1 : 0;
    if (e - i >= 2 && s[i] == 0xc2 && (s[i + 1] == 0x85 || s[i + 1] == 0xa0)) return 2;
    if (e - i >= 3) {
        unsigned a = s[i], b = s[i + 1], c = s[i + 2];
        if (a == 0xe1 && b == 0x9a && c == 0x80) return 3;
        if (a == 0xe2 && b == 0x80 && ((c >= 0x80 && c <= 0x8a) || c == 0xa8 || c == 0xa9 || c == 0xaf)) return 3;
        if (a == 0xe2 && b == 0x81 && c == 0x9f) return 3;
        if (a == 0xe3 && b == 0x80 && c == 0x80) return 3;
    }
    return 0;
}

/* s.strip() of git's output, malloc'ed. The Python decodes git's output as UTF-8 and str.strip() removes Unicode
 * whitespace, so this strips the characters of space_at in their UTF-8 form. A lead byte (0xc2, 0xe1 to 0xe3) is never a
 * continuation byte, so the test from the end cannot split a character. */
static char *strip_copy(const char *s)
{
    size_t b = 0, e = strlen(s), n;
    while ((n = space_at(s, b, e)) > 0) b += n;
    for (;;) {
        if (e > b && space_at(s, e - 1, e) == 1) {
            e -= 1;
        } else if (e - b >= 2 && space_at(s, e - 2, e) == 2) {
            e -= 2;
        } else if (e - b >= 3 && space_at(s, e - 3, e) == 3) {
            e -= 3;
        } else {
            break;
        }
    }
    return util_xstrndup(s + b, e - b);
}

/* The final path of an existing directory (symbolic links, junctions, short names, case and separators resolved),
 * malloc'ed, or NULL. */
static wchar_t *final_dir(const wchar_t *dir)
{
    HANDLE h = CreateFileW(dir, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS, NULL);
    DWORD n;
    wchar_t *out;
    if (h == INVALID_HANDLE_VALUE) return NULL;
    n = GetFinalPathNameByHandleW(h, NULL, 0, VOLUME_NAME_DOS);
    if (n == 0) {
        CloseHandle(h);
        return NULL;
    }
    out = util_xmalloc((n + 1) * sizeof *out);
    if (GetFinalPathNameByHandleW(h, out, n + 1, VOLUME_NAME_DOS) == 0) {
        free(out);
        out = NULL;
    }
    CloseHandle(h);
    return out;
}

/* A multibyte text (code page cp) as a wide string, malloc'ed, or NULL. */
static wchar_t *to_wide(const char *s, UINT cp)
{
    int n = MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) return NULL;
    w = util_xmalloc((size_t)n * sizeof *w);
    if (MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, s, -1, w, n) <= 0) {
        free(w);
        return NULL;
    }
    return w;
}

/* Whether the directory root (in the ANSI code page, as the program's arguments are) and the directory top (git's
 * output, UTF-8) are the same directory, after both are resolved by final_dir. */
static bool same_dir(const char *root, const char *top)
{
    wchar_t *wr = to_wide(root, CP_ACP), *wt = to_wide(top, CP_UTF8), *fr = NULL, *ft = NULL;
    bool same = false;
    if (wr && wt) {
        fr = final_dir(wr);
        ft = final_dir(wt);
    }
    if (fr && ft) same = CompareStringOrdinal(fr, -1, ft, -1, TRUE) == CSTR_EQUAL;
    free(wr);
    free(wt);
    free(fr);
    free(ft);
    return same;
}

/* The check that makes `tag` act on ROOT's own repository and no other: ROOT/.git must exist (the cheap refusal, before
 * git runs at all), and the top level that `git -C ROOT rev-parse --show-toplevel` reports must be ROOT itself. A .git
 * that git does not accept (an empty directory, say) makes git walk upward to an enclosing repository, whose top level is
 * not ROOT. */
static bool check_own_repo(const char *root, char **err)
{
    static const char *const TOP_ARGS[] = {"rev-parse", "--show-toplevel"};
    char *gitdir = util_path_join(root, ".git"), *top;
    GitRun run;
    bool ok;
    if (!util_file_exists(gitdir)) {
        set_err(err, fmt_msg("%s does not exist: the root is not a git repository, so git is not run", gitdir));
        free(gitdir);
        return false;
    }
    free(gitdir);
    if (!run_git(root, TOP_ARGS, 2, &run, err)) return false;
    top = strip_copy(run.out);
    if (run.code != 0 || top[0] == '\0') {
        char *msg = strip_copy(run.err);
        set_err(err, fmt_msg("git finds no repository at %s (%s), so git is not run further", root, msg));
        free(msg);
        ok = false;
    } else if (!same_dir(root, top)) {
        set_err(err, fmt_msg("the repository git finds at %s has its top level at %s, not at the root, so git is not run "
                             "further",
                             root, top));
        ok = false;
    } else {
        ok = true;
    }
    free(top);
    free(run.out);
    free(run.err);
    return ok;
}

bool mod_version_tag(const char *root, char **tagged, char **err)
{
    ModVersion v;
    char *ver, *subject, *prefix;
    GitRun run;
    bool ok;
    static const char *const LOG_ARGS[] = {"log", "-1", "--format=%s"};
    const char *tag_args[2];

    if (!mod_version_read(root, &v, err)) return false;
    if (!check_own_repo(root, err)) return false;
    ver = mod_version_show(&v);
    if (!run_git(root, LOG_ARGS, 3, &run, err)) {
        free(ver);
        return false;
    }
    subject = strip_copy(run.out);
    free(run.out);
    free(run.err);
    prefix = fmt_msg("%s ", ver);
    ok = util_startswith(subject, prefix);
    free(prefix);
    if (!ok) {
        set_err(err, fmt_msg("HEAD's subject does not start with %s: %s", ver, subject));
        free(subject);
        free(ver);
        return false;
    }
    free(subject);
    tag_args[0] = "tag";
    tag_args[1] = ver;
    if (!run_git(root, tag_args, 2, &run, err)) {
        free(ver);
        return false;
    }
    ok = run.code == 0;
    if (!ok) {
        char *msg = strip_copy(run.err);
        set_err(err, fmt_msg("could not tag %s: %s", ver, msg));
        free(msg);
    }
    free(run.out);
    free(run.err);
    if (!ok) {
        free(ver);
        return false;
    }
    *tagged = ver;
    return true;
}

/* ---- the root ---- */

static bool is_file(const char *path)
{
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static bool is_root(const char *dir)
{
    char *ver = util_path_join(dir, "VERSION");
    char *git = util_path_join(dir, ".git");
    bool ok = is_file(ver) && util_file_exists(git);
    free(ver);
    free(git);
    return ok;
}

static bool is_sep(char c)
{
    return c == '\\' || c == '/';
}

/* The length of the part of a full path that the walk never goes above: "X:\" (or "X:"), "\\server\share" (also
 * "\\?\X:" and "\\.\device"), or "\". 0 for a relative path. */
static size_t root_len(const char *p)
{
    if (((p[0] | 0x20) >= 'a' && (p[0] | 0x20) <= 'z') && p[1] == ':') return is_sep(p[2]) ? 3 : 2;
    if (is_sep(p[0]) && is_sep(p[1])) {
        size_t i = 2;
        while (p[i] && !is_sep(p[i])) i++; /* the server */
        if (!p[i]) return i;
        i++;
        while (p[i] && !is_sep(p[i])) i++; /* the share */
        return i;
    }
    return is_sep(p[0]) ? 1 : 0;
}

/* Drops the separators at the end of dir, except those of its root part. */
static void trim_seps(char *dir)
{
    size_t r = root_len(dir), n = strlen(dir);
    while (n > r && is_sep(dir[n - 1])) dir[--n] = '\0';
}

bool mod_version_parent(char *dir)
{
    size_t r, n, i;
    trim_seps(dir);
    r = root_len(dir);
    n = strlen(dir);
    if (n <= r) return false;
    i = n;
    while (i > r && !is_sep(dir[i - 1])) i--;
    if (i == r) {
        dir[r] = '\0'; /* "X:\name" to "X:\" */
        return true;
    }
    i--; /* dir[i] is the separator before the last name; drop it with any separators before it */
    while (i > r && is_sep(dir[i - 1])) i--;
    dir[i] = '\0';
    return true;
}

char *mod_version_find_root(const char *start)
{
    DWORD need = GetFullPathNameA(start, 0, NULL, NULL), n;
    char *full;
    if (need == 0) return NULL;
    full = util_xmalloc(need + 1);
    n = GetFullPathNameA(start, need + 1, full, NULL);
    if (n == 0 || n > need) {
        free(full);
        return NULL;
    }
    for (;;) {
        trim_seps(full);
        if (is_root(full)) return full;
        if (!mod_version_parent(full)) {
            free(full);
            return NULL;
        }
    }
}
