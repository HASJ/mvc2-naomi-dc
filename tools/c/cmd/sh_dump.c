/* sh_dump: the sweep of shot_hit, compared with handoff/py/sh_sweep.py.
 *
 *   sh_dump --root <repo> [--out <dir>] [--from I] [--to J]
 *
 * Writes <out>/sweep/<stem>.txt for the src/shl*.c and pls*.c files whose index in their sorted list is from I to J (J
 * excluded; all of them by default). The default out is <root>/handoff/out/sh. The line format is in the header comment
 * of lib/dump_sh.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dump_sh.h"
#include "util.h"

static void usage(void)
{
    fputs("usage: sh_dump --root <repo> [--out <dir>] [--from I] [--to J]\n", stderr);
}

static bool parse_long(const char *s, long *out)
{
    char *end;
    long v = strtol(s, &end, 10);
    if (!*s || *end) return false;
    *out = v;
    return true;
}

int main(int argc, char **argv)
{
    const char *root = NULL, *out = NULL;
    char *defout = NULL;
    long lo = 0, hi = -1;
    int rc;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (i + 1 < argc && !strcmp(a, "--root")) root = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--out")) out = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--from") && parse_long(argv[i + 1], &lo)) i++;
        else if (i + 1 < argc && !strcmp(a, "--to") && parse_long(argv[i + 1], &hi)) i++;
        else {
            usage();
            return 2;
        }
    }
    if (!root) {
        usage();
        return 2;
    }
    if (!out) out = defout = util_path_join(root, "handoff/out/sh");
    if (!util_mkdirs(out)) util_die("cannot create %s", out);
    rc = dump_sh_sweep(root, out, lo, hi);
    free(defout);
    return rc;
}
