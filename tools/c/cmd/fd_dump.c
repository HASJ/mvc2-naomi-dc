/* fd_dump: the text dumps of frame_data, compared with handoff/py/fd_load_dump.py.
 *
 *   fd_dump --root <repo> --out <dir> [--section load|fail|fd1|fd4] [--chars 00,01,...]
 *
 * load (the default) writes <out>/load/charXX.txt for every character (or those of --chars). fail reads the scratch
 * root that handoff/fd_fail_setup.sh makes (pass it as --root) and writes <out>/fail/cases.txt. The line format is in
 * the header comment of lib/dump_fd.c. fd1 writes <out>/fd1/charXX.txt (Task FD1), compared with handoff/py/fd1_dump.py;
 * its format is in the comment above dump_fd1 in lib/dump_fd.c. fd4 writes <out>/fd4/charXX.txt (Task FD4), compared
 * with handoff/py/fd4_dump.py; its format is in the comment above dump_fd4. */
#include <stdio.h>
#include <string.h>

#include "dump_fd.h"
#include "util.h"

static void usage(void)
{
    fputs("usage: fd_dump --root <repo> --out <dir> [--section load|fail|fd1|fd4] [--chars 00,01,...]\n", stderr);
}

int main(int argc, char **argv)
{
    const char *root = NULL, *out = NULL, *section = "load", *chars = NULL;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (i + 1 < argc && !strcmp(a, "--root")) root = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--out")) out = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--section")) section = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--chars")) chars = argv[++i];
        else {
            usage();
            return 2;
        }
    }
    if (!root || !out) {
        usage();
        return 2;
    }
    if (!util_mkdirs(out)) util_die("cannot create %s", out);
    if (!strcmp(section, "load")) return dump_fd_load(root, out, chars);
    if (!strcmp(section, "fail")) return dump_fd_fail(root, out);
    if (!strcmp(section, "fd1")) return dump_fd1(root, out, chars);
    if (!strcmp(section, "fd4")) return dump_fd4(root, out, chars);
    usage();
    return 2;
}
