/* mod_version: the program of the former tools/version.py (deleted after bd9d7e3).
 *
 *   mod_version [--root DIR]                 prints the version
 *   mod_version [--root DIR] bump KIND       writes the next version to VERSION and prints it
 *   mod_version [--root DIR] tag             tags HEAD with the version
 *
 * The output, the messages and the exit codes are the Python's, with the program's name "mod_version:" in place of
 * "version.py:". The usage text is this program's own. Without --root, the root is the nearest directory, from the
 * current one upward, that holds a file VERSION and an entry .git (a directory in a checkout, a file in a worktree). */
#include <direct.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mod_version.h"
#include "util.h"

static const char USAGE[] =
    "The mod's version, v0.A.B.C.D, kept in VERSION at the repository's root and bumped by every commit.\n"
    "\n"
    "  A  the roadmap version (docs/Ultimate Marvel vs Super Capcom 2.md: v0.6 is the training mode)\n"
    "  B  major changes: a new system or roadmap item\n"
    "  C  minor changes: any other feature or change of behaviour\n"
    "  D  everything else: bug fixes, docs, build, refactors, tests and chores\n"
    "\n"
    "A bump sets the numbers after it to 0; none of them carries into the one before.\n"
    "\n"
    "  mod_version [--root DIR]                 prints the version\n"
    "  mod_version [--root DIR] bump KIND       KIND: roadmap, major, minor or fix; writes VERSION and prints it\n"
    "  mod_version [--root DIR] tag             tags HEAD with the version, after checking its subject starts with it\n"
    "\n"
    "A commit bumps VERSION in the same commit, its subject starts with the new version (\"v0.6.16.5.0 feat: ...\"), and\n"
    "after it is made, `tag` gives it the version's tag. A tag that exists already (another branch took the number) is\n"
    "an error: nothing is overwritten.\n"
    "\n"
    "Without --root, the root is the nearest directory, from the current one upward, that holds a file VERSION and an\n"
    "entry .git. `tag` runs git only when ROOT/.git exists and git reports ROOT as the top level of its repository,\n"
    "and git runs without GIT_DIR, GIT_WORK_TREE, GIT_COMMON_DIR, GIT_INDEX_FILE and GIT_OBJECT_DIRECTORY.\n";

static int fail(char *msg)
{
    fflush(stdout);
    fprintf(stderr, "mod_version: %s\n", msg);
    free(msg);
    return 1;
}

int main(int argc, char **argv)
{
    const char *root_arg = NULL;
    char **args = argv + 1;
    int nargs = argc - 1;
    int kind = -1;
    char *root, *err = NULL;
    int rc = 0;

    if (nargs >= 2 && strcmp(args[0], "--root") == 0) {
        root_arg = args[1];
        args += 2;
        nargs -= 2;
    }
    if (nargs == 0) {
        /* show */
    } else if (nargs == 2 && strcmp(args[0], "bump") == 0 && (kind = mod_version_kind(args[1])) >= 0) {
        /* bump */
    } else if (nargs == 1 && strcmp(args[0], "tag") == 0) {
        /* tag */
    } else {
        fputs(USAGE, stderr);
        return 1;
    }

    if (root_arg) {
        root = util_xstrdup(root_arg);
    } else {
        char *cwd = _getcwd(NULL, 0); /* malloc'ed, of any length, so it and mod_version_find_root share no limit */
        if (!cwd) {
            fprintf(stderr, "mod_version: cannot read the current directory\n");
            return 1;
        }
        root = mod_version_find_root(cwd);
        if (!root) {
            fprintf(stderr, "mod_version: no directory from %s upward holds a file VERSION and an entry .git\n", cwd);
            free(cwd);
            return 1;
        }
        free(cwd);
    }

    if (nargs == 0) {
        ModVersion v;
        if (mod_version_read(root, &v, &err)) {
            char *s = mod_version_show(&v);
            printf("%s\n", s);
            free(s);
        } else {
            rc = fail(err);
        }
    } else if (kind >= 0) {
        ModVersion v;
        if (mod_version_bump(root, kind, &v, &err)) {
            char *s = mod_version_show(&v);
            printf("%s\n", s);
            free(s);
        } else {
            rc = fail(err);
        }
    } else {
        char *tagged = NULL;
        if (mod_version_tag(root, &tagged, &err)) {
            printf("%s\n", tagged);
            free(tagged);
        } else {
            rc = fail(err);
        }
    }
    free(root);
    return rc;
}
