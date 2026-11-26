/* backup_git_git.c: GitManager and rebuild_pc_port of backup_git.py. See backup_git.h. Every child runs hidden through
 * proc (CreateProcessW, CREATE_NO_WINDOW, standard input NUL). */
#include "backup_git.h"

#include <stdio.h>
#include <string.h>

#include "backup_git_priv.h"
#include "constants.h"
#include "proc.h"
#include "pyre.h"

unsigned long backup_git_timeout_ms = 30000;

static const char *const GIT_VARS[] = {"GIT_DIR", "GIT_WORK_TREE", "GIT_COMMON_DIR", "GIT_INDEX_FILE",
                                       "GIT_OBJECT_DIRECTORY"};

static char *fmt(const char *f, ...) UTIL_PRINTF(1, 2);

static char *fmt(const char *f, ...)
{
    StrBuf sb;
    va_list ap;
    sb_init(&sb);
    va_start(ap, f);
    sb_vprintf(&sb, f, ap);
    va_end(ap);
    return sb.s;
}

static char *hex02(int64_t v)
{
    char digits[32];
    unsigned long long a = v < 0 ? (unsigned long long)0 - (unsigned long long)v : (unsigned long long)v;
    snprintf(digits, sizeof digits, "%llx", a);
    if (v < 0) return fmt("-%s", digits);
    return fmt("%s%s", strlen(digits) < 2 ? "0" : "", digits);
}

/* The decoded output of a git run: Python's text=True, encoding="utf-8", errors="replace". */
typedef struct {
    int code;
    char *out, *err;
} GitRun;

static void git_run_free(GitRun *r)
{
    free(r->out);
    free(r->err);
    memset(r, 0, sizeof *r);
}

/* GitManager._run: git -C ROOT args..., with the 30-second limit. False where subprocess.run raises: the program
 * cannot be started (FileNotFoundError) or the limit passed (TimeoutExpired). */
static bool git_run(const char *root, const char *const *args, size_t nargs, GitRun *r, BackupGitErr *err)
{
    const char **argv = util_xcalloc(nargs + 3, sizeof *argv);
    StrList env = proc_env_current();
    ProcOptions opt;
    ProcResult res;
    char *perr = NULL;
    unsigned long werr = 0;
    bool ok;
    memset(r, 0, sizeof *r);
    argv[0] = "git";
    argv[1] = "-C";
    argv[2] = root;
    for (size_t i = 0; i < nargs; i++) argv[3 + i] = args[i];
    for (size_t i = 0; i < sizeof GIT_VARS / sizeof GIT_VARS[0]; i++) proc_env_remove(&env, GIT_VARS[i]);
    memset(&opt, 0, sizeof opt);
    opt.env = (const char *const *)env.v;
    opt.nenv = env.n;
    opt.timeout_ms = backup_git_timeout_ms;
    ok = proc_run(argv, nargs + 3, &opt, &res, &perr, &werr);
    if (!ok) {
        bg_err_set(err, bg_oserror_class(werr), false, "[WinError %lu] git could not be started: %s", werr,
                   perr ? perr : "");
    } else if (res.timed_out) {
        bg_err_set(err, "TimeoutExpired", false, "git timed out after %lu ms", backup_git_timeout_ms);
        proc_result_free(&res);
        ok = false;
    } else {
        r->code = res.code;
        r->out = proc_text(res.out, res.out_len, NULL);
        r->err = proc_text(res.err, res.err_len, NULL);
        proc_result_free(&res);
    }
    free(perr);
    strlist_free(&env);
    free(argv);
    return ok;
}

/* str.splitlines() on UTF-8 (the line ends of str.splitlines: \n, \r, \r\n, \v, \f, \x1c-\x1e, U+0085, U+2028,
 * U+2029). */
static void splitlines(const char *s, StrList *out)
{
    size_t start = 0, i = 0;
    memset(out, 0, sizeof *out);
    while (s[i]) {
        const unsigned char *u = (const unsigned char *)s + i;
        size_t n = 0;
        if (u[0] == '\r' && u[1] == '\n') n = 2;
        else if (u[0] == '\n' || u[0] == '\r' || u[0] == '\v' || u[0] == '\f' || (u[0] >= 0x1c && u[0] <= 0x1e)) n = 1;
        else if (u[0] == 0xc2 && u[1] == 0x85) n = 2;
        else if (u[0] == 0xe2 && u[1] == 0x80 && (u[2] == 0xa8 || u[2] == 0xa9)) n = 3;
        if (n) {
            strlist_push_n(out, s + start, i - start);
            i += n;
            start = i;
        } else {
            i++;
        }
    }
    if (i > start) strlist_push_n(out, s + start, i - start);
}

bool backup_git_is_repo(const char *repo_root)
{
    static const char *const args[] = {"rev-parse", "--is-inside-work-tree"};
    char *root = backup_git_path_norm(repo_root);
    GitRun r;
    BackupGitErr e = {0};
    bool yes = false;
    if (git_run(root, args, 2, &r, &e)) {
        char *s = bg_ustrip(r.out);
        yes = r.code == 0 && strcmp(s, "true") == 0;
        free(s);
        git_run_free(&r);
    }
    backup_git_err_free(&e);
    free(root);
    return yes;
}

void backup_git_status_list_free(BackupGitStatusList *l)
{
    for (size_t i = 0; i < l->n; i++) {
        free(l->v[i].st);
        free(l->v[i].path);
    }
    VEC_FREE(l);
}

void backup_git_group_list_free(BackupGitGroupList *l)
{
    for (size_t i = 0; i < l->n; i++) {
        free(l->v[i].title);
        free(l->v[i].msg);
        strlist_free(&l->v[i].paths);
    }
    VEC_FREE(l);
}

bool backup_git_get_status(const char *repo_root, BackupGitStatusList *out, BackupGitErr *err)
{
    static const char *const args[] = {"status", "--porcelain=v1", "-uall"};
    char *root = backup_git_path_norm(repo_root);
    GitRun r;
    StrList lines;
    memset(out, 0, sizeof *out);
    if (!git_run(root, args, 3, &r, err)) {
        free(root);
        return false;
    }
    free(root);
    if (r.code != 0) {
        char *s = bg_ustrip(r.err);
        bg_err_set(err, "RuntimeError", true, "%s", s[0] ? s : "git status failed");
        free(s);
        git_run_free(&r);
        return false;
    }
    splitlines(r.out, &lines);
    for (size_t i = 0; i < lines.n; i++) {
        const char *line = lines.v[i];
        size_t o2, o3, plen;
        char *path, *arrow;
        BackupGitStatus item;
        if (bg_ulen(line) < 4) continue;
        o2 = bg_uoffset(line, 2);
        o3 = bg_uoffset(line, 3);
        path = bg_ustrip(line + o3);
        plen = strlen(path);
        if (plen >= 1 && path[0] == '"' && path[plen - 1] == '"') {
            char *inner = plen >= 2 ? util_xstrndup(path + 1, plen - 2) : util_xstrdup("");
            free(path);
            path = inner;
        }
        arrow = strstr(path, " -> ");
        if (arrow) {
            char *rest = util_xstrdup(arrow + 4);
            free(path);
            path = rest;
        }
        item.st = util_xstrndup(line, o2);
        item.path = path;
        VEC_PUSH(out, item);
    }
    strlist_free(&lines);
    git_run_free(&r);
    return true;
}

bool backup_git_get_diff(const char *repo_root, const StrList *paths, int64_t max_chars, char **out, BackupGitErr *err)
{
    char *root = backup_git_path_norm(repo_root);
    bool have = paths && paths->n > 0;
    size_t n = have ? paths->n : 0;
    const char **args = util_xcalloc(n + 3, sizeof *args);
    GitRun r;
    char *text, *st;
    size_t len;
    bool ok = false;
    *out = NULL;
    args[0] = "diff";
    if (have) {
        args[1] = "--";
        for (size_t i = 0; i < n; i++) args[2 + i] = paths->v[i];
    }
    if (!git_run(root, args, have ? n + 2 : 1, &r, err)) goto done;
    text = r.out;
    r.out = NULL;
    git_run_free(&r);
    st = bg_ustrip(text);
    if (!st[0] && have) {
        args[0] = "diff";
        args[1] = "--cached";
        args[2] = "--";
        for (size_t i = 0; i < n; i++) args[3 + i] = paths->v[i];
        free(text);
        text = NULL;
        if (!git_run(root, args, n + 3, &r, err)) {
            free(st);
            goto done;
        }
        text = r.out;
        r.out = NULL;
        git_run_free(&r);
    }
    free(st);
    len = bg_ulen(text);
    if ((int64_t)len > max_chars) {
        int64_t keep = max_chars >= 0 ? max_chars : (int64_t)len + max_chars;
        size_t cut;
        char *t;
        if (keep < 0) keep = 0;
        cut = bg_uoffset(text, (size_t)keep);
        t = fmt("%.*s\n... [diff truncated for preview] ...\n", (int)cut, text);
        free(text);
        text = t;
    }
    *out = text;
    ok = true;
done:
    free(args);
    free(root);
    return ok;
}

bool backup_git_get_recent_commits(const char *repo_root, int64_t limit, StrList *out, BackupGitErr *err)
{
    char *root = backup_git_path_norm(repo_root);
    char *n = fmt("-n%lld", (long long)limit);
    const char *args[3];
    GitRun r;
    bool ok;
    memset(out, 0, sizeof *out);
    args[0] = "log";
    args[1] = n;
    args[2] = "--oneline";
    ok = git_run(root, args, 3, &r, err);
    if (ok) {
        if (r.code == 0) splitlines(r.out, out);
        git_run_free(&r);
    }
    free(n);
    free(root);
    return ok;
}

static void add_group(BackupGitGroupList *out, char *title, char *msg, StrList *paths)
{
    BackupGitGroup g;
    g.title = title;
    g.msg = msg;
    g.paths = *paths;
    memset(paths, 0, sizeof *paths);
    VEC_PUSH(out, g);
}

static bool in_groups(const BackupGitGroupList *g, const char *p)
{
    for (size_t i = 0; i < g->n; i++) {
        for (size_t k = 0; k < g->v[i].paths.n; k++) {
            if (strcmp(g->v[i].paths.v[k], p) == 0) return true;
        }
    }
    return false;
}

void backup_git_suggest_commit_groups(const BackupGitStatusList *items, BackupGitCharId active, BackupGitGroupList *out)
{
    StrList sel = {0};
    memset(out, 0, sizeof *out);
    if (active.set) {
        char *hx = hex02(active.v);
        const ConstChar *c = constants_char_by_id(active.v);
        char *name = c ? util_xstrdup(c->name) : fmt("pl%s", hx);
        char *mid = fmt("_%s.", hx), *e1 = fmt("box%s.c", hx), *e2 = fmt("hit_%s.c", hx), *e3 = fmt("hit_dt%s.c", hx);
        char *pat = fmt("^src/(?:s_pl|shl|pls)%s(?:_|\\.)", hx);
        PyRe *re = pyre_cached(pat, 0);
        for (size_t i = 0; i < items->n; i++) {
            const char *p = items->v[i].path;
            if (util_startswith(p, "data/") &&
                (strstr(p, mid) || util_endswith(p, e1) || util_endswith(p, e2) || util_endswith(p, e3)))
                strlist_push(&sel, p);
        }
        if (sel.n)
            add_group(out, fmt("Character data (pl%s %s)", hx, name),
                      fmt("pl%s (%s): update move data and hitboxes", hx, name), &sel);
        for (size_t i = 0; i < items->n; i++) {
            PyReMatch *m = pyre_match(re, items->v[i].path, 0, PYRE_END);
            if (m) {
                strlist_push(&sel, items->v[i].path);
                pyre_match_free(m);
            }
        }
        if (sel.n)
            add_group(out, fmt("Character code (pl%s %s)", hx, name),
                      fmt("pl%s (%s): update move code and meter gain", hx, name), &sel);
        free(pat);
        free(mid);
        free(e1);
        free(e2);
        free(e3);
        free(name);
        free(hx);
    }
    for (size_t i = 0; i < items->n; i++) {
        const char *p = items->v[i].path;
        if (strcmp(p, "src/pl_bounce.c") == 0 || strcmp(p, "include/pl_bounce.h") == 0) strlist_push(&sel, p);
    }
    if (sel.n)
        add_group(out, util_xstrdup("Bounce rules (src/pl_bounce.c)"),
                  util_xstrdup("Combat: update ground/wall bounce rules"), &sel);
    for (size_t i = 0; i < items->n; i++) {
        if (strcmp(items->v[i].path, "src/pl_act.c") == 0) strlist_push(&sel, items->v[i].path);
    }
    if (sel.n)
        add_group(out, util_xstrdup("Global whiff meter (src/pl_act.c)"),
                  util_xstrdup("Combat: adjust normal attack whiff meter gain"), &sel);
    for (size_t i = 0; i < items->n; i++) {
        if (util_startswith(items->v[i].path, "ports/")) strlist_push(&sel, items->v[i].path);
    }
    if (sel.n)
        add_group(out, util_xstrdup("PC port sources"), util_xstrdup("ports: update disc file checks / port integration"),
                  &sel);
    for (size_t i = 0; i < items->n; i++) {
        const char *p = items->v[i].path;
        if (util_startswith(p, "tools/") || strcmp(p, ".gitignore") == 0) strlist_push(&sel, p);
    }
    if (sel.n)
        add_group(out, util_xstrdup("Move Editor tool"), util_xstrdup("tools: add or update move property & hitbox editor"),
                  &sel);
    for (size_t i = 0; i < items->n; i++) {
        if (!in_groups(out, items->v[i].path)) strlist_push(&sel, items->v[i].path);
    }
    if (sel.n) add_group(out, util_xstrdup("Other modified files"), util_xstrdup("Update game data/source files"), &sel);
}

/* The result of a failed add or commit: stderr.strip() or stdout.strip(). */
static char *fail_text(const GitRun *r)
{
    char *s = bg_ustrip(r->err);
    if (s[0]) return s;
    free(s);
    return bg_ustrip(r->out);
}

bool backup_git_commit_files(const char *repo_root, const StrList *paths, const char *message, bool *ok, char **msg,
                             BackupGitErr *err)
{
    char *root, *m, *top;
    const char **args;
    GitRun r;
    bool same;
    *ok = false;
    *msg = NULL;
    if (!paths || paths->n == 0) {
        *msg = util_xstrdup("No files selected for commit.");
        return true;
    }
    m = bg_ustrip(message);
    if (!m[0]) {
        free(m);
        *msg = util_xstrdup("Commit message cannot be empty.");
        return true;
    }
    root = backup_git_path_norm(repo_root);
    /* the C's own check: ROOT must be the top level of its repository */
    {
        static const char *const tl[] = {"rev-parse", "--show-toplevel"};
        if (!git_run(root, tl, 2, &r, err)) {
            free(root);
            free(m);
            return false;
        }
        top = bg_ustrip(r.out);
        same = r.code == 0 && top[0] && bg_same_dir(top, root);
        git_run_free(&r);
        if (!same) {
            *msg = fmt("Refused to commit: %s is not the top level of a git repository (git's top level: %s).", root,
                       top[0] ? top : "none");
            free(top);
            free(root);
            free(m);
            return true;
        }
        free(top);
    }
    args = util_xcalloc(paths->n + 4, sizeof *args);
    args[0] = "add";
    args[1] = "--";
    for (size_t i = 0; i < paths->n; i++) args[2 + i] = paths->v[i];
    if (!git_run(root, args, paths->n + 2, &r, err)) goto fail;
    if (r.code != 0) {
        *msg = fail_text(&r);
        git_run_free(&r);
        goto refused;
    }
    git_run_free(&r);
    {
        const char **cargs = util_xcalloc(paths->n + 5, sizeof *cargs);
        bool started;
        cargs[0] = "commit";
        cargs[1] = "--only";
        cargs[2] = "-m";
        cargs[3] = m;
        cargs[4] = "--";
        for (size_t i = 0; i < paths->n; i++) cargs[5 + i] = paths->v[i];
        started = git_run(root, cargs, paths->n + 5, &r, err);
        free(cargs);
        if (!started) goto fail;
    }
    if (r.code != 0) {
        *msg = fail_text(&r);
        git_run_free(&r);
        goto refused;
    }
    {
        char *s = bg_ustrip(r.out);
        if (s[0]) {
            *msg = s;
        } else {
            free(s);
            *msg = util_xstrdup("Committed successfully.");
        }
    }
    git_run_free(&r);
    *ok = true;
refused:
    free(args);
    free(root);
    free(m);
    return true;
fail:
    free(args);
    free(root);
    free(m);
    return false;
}

/* ---- rebuild_pc_port ---- */

/* dict(os.environ) on Windows: the names in upper case, without the "=X:" entries. */
static StrList python_environ(void)
{
    StrList cur = proc_env_current(), out = {0};
    for (size_t i = 0; i < cur.n; i++) {
        const char *e = cur.v[i], *eq;
        char *up, *val;
        if (e[0] == '=') continue;
        eq = strchr(e, '=');
        if (!eq) continue;
        up = util_xstrndup(e, (size_t)(eq - e));
        for (char *p = up; *p; p++) {
            if (*p >= 'a' && *p <= 'z') *p = (char)(*p - 'a' + 'A');
        }
        val = util_xstrdup(eq + 1);
        if (!proc_env_get(&out, up)) proc_env_set(&out, up, val);
        free(up);
        free(val);
    }
    strlist_free(&cur);
    return out;
}

/* One cmake run: true when it ran; *code and *text ((stdout + "\n" + stderr).strip()). */
static bool run_cmake(const char *cmake, const char *const *argv, size_t argc, const StrList *env, int *code, char **text,
                      BackupGitErr *err)
{
    ProcOptions opt;
    ProcResult res;
    char *perr = NULL, *o, *e, *both;
    unsigned long werr = 0;
    const char **av = util_xcalloc(argc + 1, sizeof *av);
    av[0] = cmake;
    for (size_t i = 0; i < argc; i++) av[1 + i] = argv[i];
    memset(&opt, 0, sizeof opt);
    opt.env = (const char *const *)env->v;
    opt.nenv = env->n;
    if (!proc_run(av, argc + 1, &opt, &res, &perr, &werr)) {
        bg_err_set(err, bg_oserror_class(werr), false, "[WinError %lu] %s could not be started: %s", werr, cmake,
                   perr ? perr : "");
        free(perr);
        free(av);
        return false;
    }
    free(av);
    o = proc_text(res.out, res.out_len, NULL);
    e = proc_text(res.err, res.err_len, NULL);
    both = fmt("%s\n%s", o, e);
    *text = bg_ustrip(both);
    *code = res.code;
    free(both);
    free(o);
    free(e);
    proc_result_free(&res);
    return true;
}

bool backup_git_rebuild_pc_port(const char *repo_root, const char *cmake, bool *ok, char **msg, BackupGitErr *err)
{
    char *root = backup_git_path_norm(repo_root);
    char *ports = backup_git_path_join(root, "ports");
    char *build = backup_git_path_join(ports, "build"), *dist = backup_git_path_join(ports, "build-dist");
    StrList env = python_environ();
    const char *path = proc_env_get(&env, "PATH");
    char *newpath = fmt("C:\\msys64\\mingw32\\bin;%s", path ? path : "");
    char *text = NULL;
    int code = 0;
    bool ran = false;
    *ok = false;
    *msg = NULL;
    if (!cmake) cmake = "cmake";
    proc_env_set(&env, "PATH", newpath);
    {
        const char *a1[] = {"--build", build};
        if (!run_cmake(cmake, a1, 2, &env, &code, &text, err)) goto done;
        if (code != 0) {
            *msg = fmt("cmake --build failed:\n%s", text);
            ran = true;
            goto done;
        }
        free(text);
        text = NULL;
    }
    {
        const char *a2[] = {"--install", build, "--prefix", dist};
        if (!run_cmake(cmake, a2, 4, &env, &code, &text, err)) goto done;
        if (code != 0) {
            *msg = fmt("cmake --install failed:\n%s", text);
            ran = true;
            goto done;
        }
    }
    *ok = true;
    *msg = util_xstrdup("Rebuilt and installed mvc2dc.exe (the Dreamcast version) to ports/build-dist/.");
    ran = true;
done:
    free(text);
    free(newpath);
    strlist_free(&env);
    free(build);
    free(dist);
    free(ports);
    free(root);
    return ran;
}
