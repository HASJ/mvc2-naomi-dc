/* fd3_dump: the sweep of frame_data_cmd over the characters, compared with handoff/py/fd3_dump.py.
 *
 *   fd3_dump --root <repo> [--out <dir>] [--chars 00,01,...]
 *
 * It writes <out>/charXX.txt for every character (or those of --chars). The default out is <root>/handoff/out/fd3. The
 * line format is in the header comment of lib/dump_fd3.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dump_fd3.h"
#include "util.h"

static void usage(void)
{
    fputs("usage: fd3_dump --root <repo> [--out <dir>] [--chars 00,01,...]\n", stderr);
}

int main(int argc, char **argv)
{
    const char *root = NULL, *out = NULL, *chars = NULL;
    char *defout = NULL;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (i + 1 < argc && !strcmp(a, "--root")) root = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--out")) out = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--chars")) chars = argv[++i];
        else {
            usage();
            return 2;
        }
    }
    if (!root) {
        usage();
        return 2;
    }
    if (!out) out = defout = util_path_join(root, "handoff/out/fd3");
    if (!util_mkdirs(out)) util_die("cannot create %s", out);
    int rc = dump_fd3(root, out, chars);
    free(defout);
    return rc;
}
