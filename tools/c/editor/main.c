/* move_editor: the program of the move editor (tools/move_editor/__main__.py).
 *
 *     move_editor [-h] [--repo REPO] [--char CHAR]
 *
 * --repo names the repository (else it is looked for as app_find_repo_root does); --char is the character shown
 * first, read as Python's int(s, 0) (0x1e, 30, 0o36). As argparse: an option may be written --repo=DIR or shortened to
 * a unique prefix (--r, --ch); -h prints the help on stdout and exits with 0; a bad argument prints the usage and the
 * error on stderr and exits with 2. The program is built for the GUI subsystem, so it has no console of its own:
 * stdout and stderr are the handles its parent gave (a redirection); without them the text goes to the console of
 * the parent when it has one, else nowhere.
 *
 * Where it differs from argparse: a --char beyond the range of an int is a bad value (Python takes any integer). */
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "util.h"

#define PROG "move_editor"
#define USAGE "usage: " PROG " [-h] [--repo REPO] [--char CHAR]\n"

static const char HELP[] = USAGE "\n"
                           "UMvSC2 Move Property & Hitbox Editor\n"
                           "\n"
                           "options:\n"
                           "  -h, --help   show this help message and exit\n"
                           "  --repo REPO  Path to mvc2-naomi-dc directory\n"
                           "  --char CHAR  Initial character ID (e.g. 0x00, 0x1e)\n";

static int usage_error(const char *fmt, const char *a, const char *b)
{
    app_attach_console(stderr);
    fputs(USAGE, stderr);
    fprintf(stderr, PROG ": error: ");
    fprintf(stderr, fmt, a, b);
    fputc('\n', stderr);
    fflush(stderr);
    return 2;
}

static jmp_buf int_jump;
static void int_die(const char *msg)
{
    (void)msg;
    longjmp(int_jump, 1);
}

/* int(s, 0) into an int; false where Python raises and where the value does not fit */
static bool read_char_id(const char *s, int *out)
{
    void (*old)(const char *) = util_die_hook;
    int64_t v = 0;
    volatile bool ok = false;
    util_die_hook = int_die;
    if (!setjmp(int_jump)) ok = util_py_int(s, 0, &v);
    util_die_hook = old;
    if (!ok || v < INT32_MIN || v > INT32_MAX) return false;
    *out = (int)v;
    return true;
}

/* The long option a name (without "--" and "=value") stands for, whole or a prefix: "help", "repo" or "char"; NULL
 * for none (no two of the three share a first letter, so no prefix is ambiguous) */
static const char *long_option(const char *name, size_t len)
{
    static const char *const names[] = {"help", "repo", "char"};
    for (int i = 0; i < 3; i++)
        if (len && len <= strlen(names[i]) && !strncmp(name, names[i], len)) return names[i];
    return NULL;
}

/* argparse's _negative_number_matcher, '^-\d+$|^-\d*\.\d+$': such a word is a value, not an option */
static bool negative_number(const char *s)
{
    if (s[0] != '-') return false;
    const char *p = s + 1;
    while (*p >= '0' && *p <= '9') p++;
    if (!*p) return p > s + 1;
    if (*p++ != '.') return false;
    const char *d = p;
    while (*p >= '0' && *p <= '9') p++;
    return !*p && p > d;
}

int main(int argc, char **argv)
{
    const char *repo = NULL;
    int char_id = 0;
    bool char_given = false;
    StrList unknown = {0};
    bool options_done = false;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (options_done || a[0] != '-' || !a[1] || negative_number(a)) {
            strlist_push(&unknown, a);
            continue;
        }
        if (!strcmp(a, "--")) {
            options_done = true;
            continue;
        }
        if (!strcmp(a, "-h")) {
            app_attach_console(stdout);
            fputs(HELP, stdout);
            fflush(stdout);
            strlist_free(&unknown);
            return 0;
        }
        if (a[1] != '-') {
            strlist_push(&unknown, a);
            continue;
        }
        const char *name = a + 2;
        const char *eq = strchr(name, '=');
        size_t len = eq ? (size_t)(eq - name) : strlen(name);
        const char *opt = long_option(name, len);
        if (!opt) {
            strlist_push(&unknown, a);
            continue;
        }
        if (!strcmp(opt, "help")) {
            if (eq) {
                strlist_free(&unknown);
                return usage_error("argument -h/--help: ignored explicit argument '%s'%s", eq + 1, "");
            }
            app_attach_console(stdout);
            fputs(HELP, stdout);
            fflush(stdout);
            strlist_free(&unknown);
            return 0;
        }
        const char *value = NULL;
        if (eq) value = eq + 1;
        else if (i + 1 < argc && (argv[i + 1][0] != '-' || !argv[i + 1][1] || negative_number(argv[i + 1])))
            value = argv[++i];
        if (!value) {
            strlist_free(&unknown);
            return usage_error("argument --%s: expected one argument%s", opt, "");
        }
        if (!strcmp(opt, "repo")) {
            repo = value;
        } else if (!read_char_id(value, &char_id)) {
            strlist_free(&unknown);
            return usage_error("argument --char: invalid <lambda> value: '%s'%s", value, "");
        } else {
            char_given = true;
        }
    }
    if (unknown.n) {
        char *joined = strlist_join(&unknown, " ");
        strlist_free(&unknown);
        int rc = usage_error("unrecognized arguments: %s%s", joined, "");
        free(joined);
        return rc;
    }
    strlist_free(&unknown);
    src_stage_sweep_start(); /* orphaned mirror folders of editors that did not exit, removed on a background thread */
    return app_run_gui(repo, char_id, char_given);
}
