/* backup_git_cli.c: the command line of backup_tool, over the rest of backup_git, for the comparison with the Python and
 * for the tests, which run the same commands in the same process. See backup_git_cli in backup_git.h. */
#include "backup_git.h"

#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "backup_git_priv.h"

static const char USAGE[] = "usage: backup_tool --root DIR [--time \"YYYY-mm-dd HH:MM:SS\"] COMMAND ...\n";

static void fixed_clock(struct tm *now, void *ctx)
{
    *now = *(const struct tm *)ctx;
}

static void put_json(StrBuf *out, const char *key, const PyJson *v)
{
    char *s = pyjson_dumps(v, -1, false, true);
    sb_printf(out, "%s: %s\n", key, s);
    free(s);
}

static void put_str(StrBuf *out, const char *key, const char *s)
{
    PyJson *v = pyjson_new_cstr(s);
    put_json(out, key, v);
    pyjson_free(v);
}

static void print_info(StrBuf *out, const BackupGitManager *m, const BackupGitInfo *i)
{
    size_t n = strlen(m->repo_root);
    if (strncmp(i->backup_dir, m->repo_root, n) == 0) {
        sb_printf(out, "dir: <ROOT>%s\n", i->backup_dir + n);
    } else {
        sb_printf(out, "dir: %s\n", i->backup_dir);
    }
    put_str(out, "kind", i->kind);
    put_str(out, "timestamp", i->timestamp);
    put_json(out, "char_id", i->char_id);
    put_str(out, "label", i->label);
    put_str(out, "summary", i->summary);
    put_json(out, "files", i->files);
}

static int print_err(StrBuf *out, BackupGitErr *e)
{
    if (e->exact) {
        sb_printf(out, "error: %s: %s\n", e->type, e->msg);
    } else {
        sb_printf(out, "error: %s\n", e->type ? e->type : "Exception");
    }
    backup_git_err_free(e);
    return 1;
}

static bool parse_int(const char *s, int64_t *v)
{
    char *end;
    long long x = strtoll(s, &end, 10);
    if (!s[0] || *end) return false;
    *v = x;
    return true;
}

static bool parse_char(const char *s, BackupGitCharId *c)
{
    c->set = false;
    c->v = 0;
    if (strcmp(s, "none") == 0) return true;
    c->set = true;
    return parse_int(s, &c->v);
}

static void put_pair(StrBuf *out, bool ok, const char *msg)
{
    PyJson *a = pyjson_new_array();
    char *s;
    pyjson_arr_append(a, pyjson_new_bool(ok));
    pyjson_arr_append(a, pyjson_new_cstr(msg));
    s = pyjson_dumps(a, -1, false, true);
    sb_printf(out, "%s\n", s);
    free(s);
    pyjson_free(a);
}

/* The raw bytes of a file, or NULL. */
static char *read_all(const char *path, size_t *len)
{
    wchar_t *w = bg_wide(path);
    FILE *f = _wfopen(w, L"rb");
    StrBuf sb;
    char buf[4096];
    size_t n;
    free(w);
    if (!f) return NULL;
    sb_init(&sb);
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) sb_putn(&sb, buf, n);
    fclose(f);
    *len = sb.len;
    return sb.s;
}

/* list, or restore NAME. */
static int cmd_list(StrBuf *out, const BackupGitManager *m, bool restore, int argc, char **argv, int i)
{
    BackupGitCharId c = {false, 0};
    BackupGitInfoList l;
    BackupGitErr err = {0};
    int rc = 0;
    if (!restore && i < argc && !parse_char(argv[i++], &c)) return 2;
    if (restore && i >= argc) return 2;
    if (!backup_git_list_backups(m, c, &l, &err)) return print_err(out, &err);
    if (!restore) {
        sb_printf(out, "count: %zu\n", l.n);
        for (size_t k = 0; k < l.n; k++) print_info(out, m, &l.v[k]);
    } else {
        const BackupGitInfo *pick = NULL;
        size_t n = strlen(m->backup_root);
        for (size_t k = 0; k < l.n && !pick; k++) {
            const char *d = l.v[k].backup_dir;
            if (strncmp(d, m->backup_root, n) == 0 && d[n] == '\\') {
                char *rel = util_replace(d + n + 1, "\\", "/");
                if (strcmp(rel, argv[i]) == 0) pick = &l.v[k];
                free(rel);
            }
        }
        if (!pick) {
            sb_puts(out, "error: not listed\n");
            rc = 1;
        } else {
            StrList restored;
            bool has_safety;
            BackupGitInfo safety;
            if (backup_git_restore_backup(m, pick, &restored, &has_safety, &safety, &err)) {
                PyJson *a = pyjson_new_array();
                for (size_t k = 0; k < restored.n; k++) pyjson_arr_append(a, pyjson_new_cstr(restored.v[k]));
                put_json(out, "restored", a);
                pyjson_free(a);
                if (has_safety) {
                    sb_puts(out, "safety:\n");
                    print_info(out, m, &safety);
                    backup_git_info_free(&safety);
                } else {
                    sb_puts(out, "safety: none\n");
                }
                strlist_free(&restored);
            } else {
                rc = print_err(out, &err);
            }
        }
    }
    backup_git_info_list_free(&l);
    return rc;
}

/* groups FILE [CHAR]. */
static int cmd_groups(StrBuf *out, int argc, char **argv, int i)
{
    size_t len;
    char *text, *jerr = NULL;
    PyJson *items, *a;
    BackupGitStatusList l = {0};
    BackupGitGroupList g;
    BackupGitCharId c = {false, 0};
    if (i >= argc) return 2;
    text = read_all(argv[i++], &len);
    if (!text) return 2;
    if (i < argc && !parse_char(argv[i], &c)) {
        free(text);
        return 2;
    }
    items = pyjson_loads(text, len, &jerr);
    free(text);
    if (!items) {
        free(jerr);
        return 2;
    }
    for (size_t k = 0; k < pyjson_arr_len(items); k++) {
        const PyJson *p = pyjson_arr_get(items, k);
        BackupGitStatus s;
        s.st = util_xstrdup(pyjson_get_str(pyjson_arr_get(p, 0)));
        s.path = util_xstrdup(pyjson_get_str(pyjson_arr_get(p, 1)));
        VEC_PUSH(&l, s);
    }
    pyjson_free(items);
    backup_git_suggest_commit_groups(&l, c, &g);
    a = pyjson_new_array();
    for (size_t k = 0; k < g.n; k++) {
        PyJson *t = pyjson_new_array(), *ps = pyjson_new_array();
        pyjson_arr_append(t, pyjson_new_cstr(g.v[k].title));
        pyjson_arr_append(t, pyjson_new_cstr(g.v[k].msg));
        for (size_t q = 0; q < g.v[k].paths.n; q++) pyjson_arr_append(ps, pyjson_new_cstr(g.v[k].paths.v[q]));
        pyjson_arr_append(t, ps);
        pyjson_arr_append(a, t);
    }
    put_json(out, "groups", a);
    pyjson_free(a);
    backup_git_group_list_free(&g);
    backup_git_status_list_free(&l);
    return 0;
}

int backup_git_cli(int argc, char **argv, StrBuf *out, StrBuf *errout)
{
    int i = 0, rc = 0;
    const char *root = NULL, *cmd;
    BackupGitManager m;
    BackupGitErr err = {0};
    struct tm fixed;
    bool have_time = false;

    while (i < argc && util_startswith(argv[i], "--")) {
        if (strcmp(argv[i], "--root") == 0 && i + 1 < argc) {
            root = argv[i + 1];
            i += 2;
        } else if (strcmp(argv[i], "--time") == 0 && i + 1 < argc) {
            int y, mo, d, h, mi, s;
            if (sscanf(argv[i + 1], "%d-%d-%d %d:%d:%d", &y, &mo, &d, &h, &mi, &s) != 6) goto usage;
            memset(&fixed, 0, sizeof fixed);
            fixed.tm_year = y - 1900;
            fixed.tm_mon = mo - 1;
            fixed.tm_mday = d;
            fixed.tm_hour = h;
            fixed.tm_min = mi;
            fixed.tm_sec = s;
            have_time = true;
            i += 2;
        } else {
            goto usage;
        }
    }
    if (!root || i >= argc) goto usage;
    cmd = argv[i++];
    backup_git_manager_init(&m, root);
    if (have_time) {
        m.clock = fixed_clock;
        m.clock_ctx = &fixed;
    }

    if (strcmp(cmd, "original") == 0) {
        StrList extra = {0};
        BackupGitInfo info;
        int64_t id;
        if (i >= argc || !parse_int(argv[i++], &id)) {
            rc = 2;
        } else {
            for (; i < argc; i++) strlist_push(&extra, argv[i]);
            if (backup_git_ensure_original_backup(&m, id, extra.n ? &extra : NULL, &info, &err)) {
                print_info(out, &m, &info);
                backup_git_info_free(&info);
            } else {
                rc = print_err(out, &err);
            }
        }
        strlist_free(&extra);
    } else if (strcmp(cmd, "snapshot") == 0) {
        StrList files = {0};
        bool have = false;
        BackupGitInfo info;
        BackupGitCharId c;
        if (i + 3 > argc || !parse_char(argv[i], &c)) {
            rc = 2;
        } else {
            const char *label = argv[i + 1], *summary = argv[i + 2];
            i += 3;
            if (i < argc) {
                if (strcmp(argv[i], "--files") != 0) rc = 2;
                have = true;
                for (i++; i < argc; i++) strlist_push(&files, argv[i]);
            }
            if (rc == 0) {
                if (backup_git_create_snapshot(&m, c, label, summary, have ? &files : NULL, &info, &err)) {
                    print_info(out, &m, &info);
                    backup_git_info_free(&info);
                } else {
                    rc = print_err(out, &err);
                }
            }
        }
        strlist_free(&files);
    } else if (strcmp(cmd, "list") == 0 || strcmp(cmd, "restore") == 0) {
        rc = cmd_list(out, &m, cmd[0] == 'r', argc, argv, i);
    } else if (strcmp(cmd, "isrepo") == 0) {
        sb_puts(out, backup_git_is_repo(root) ? "true\n" : "false\n");
    } else if (strcmp(cmd, "status") == 0) {
        BackupGitStatusList l;
        if (backup_git_get_status(root, &l, &err)) {
            PyJson *a = pyjson_new_array();
            for (size_t k = 0; k < l.n; k++) {
                PyJson *p = pyjson_new_array();
                pyjson_arr_append(p, pyjson_new_cstr(l.v[k].st));
                pyjson_arr_append(p, pyjson_new_cstr(l.v[k].path));
                pyjson_arr_append(a, p);
            }
            put_json(out, "status", a);
            pyjson_free(a);
            backup_git_status_list_free(&l);
        } else {
            rc = print_err(out, &err);
        }
    } else if (strcmp(cmd, "diff") == 0) {
        int64_t max = 40000;
        StrList paths = {0};
        char *text;
        if (i + 1 < argc && strcmp(argv[i], "--max") == 0) {
            if (!parse_int(argv[i + 1], &max)) rc = 2;
            i += 2;
        }
        for (; i < argc; i++) strlist_push(&paths, argv[i]);
        if (rc == 0) {
            if (backup_git_get_diff(root, &paths, max, &text, &err)) {
                put_str(out, "diff", text);
                free(text);
            } else {
                rc = print_err(out, &err);
            }
        }
        strlist_free(&paths);
    } else if (strcmp(cmd, "log") == 0) {
        StrList l;
        int64_t n = 8;
        if (i < argc && !parse_int(argv[i], &n)) {
            rc = 2;
        } else if (backup_git_get_recent_commits(root, n, &l, &err)) {
            PyJson *a = pyjson_new_array();
            for (size_t k = 0; k < l.n; k++) pyjson_arr_append(a, pyjson_new_cstr(l.v[k]));
            put_json(out, "log", a);
            pyjson_free(a);
            strlist_free(&l);
        } else {
            rc = print_err(out, &err);
        }
    } else if (strcmp(cmd, "groups") == 0) {
        rc = cmd_groups(out, argc, argv, i);
    } else if (strcmp(cmd, "commit") == 0) {
        size_t len;
        char *msgtext = i < argc ? read_all(argv[i++], &len) : NULL, *msg;
        StrList paths = {0};
        bool ok;
        if (!msgtext) {
            rc = 2;
        } else {
            for (; i < argc; i++) strlist_push(&paths, argv[i]);
            if (backup_git_commit_files(root, &paths, msgtext, &ok, &msg, &err)) {
                put_pair(out, ok, msg);
                free(msg);
            } else {
                rc = print_err(out, &err);
            }
        }
        strlist_free(&paths);
        free(msgtext);
    } else if (strcmp(cmd, "rebuild") == 0) {
        char *msg;
        bool ok;
        if (backup_git_rebuild_pc_port(root, i < argc ? argv[i] : NULL, &ok, &msg, &err)) {
            put_pair(out, ok, msg);
            free(msg);
        } else {
            rc = print_err(out, &err);
        }
    } else {
        rc = 2;
    }
    backup_git_manager_free(&m);
    if (rc != 2) return rc;
usage:
    sb_puts(errout, USAGE);
    return 2;
}
