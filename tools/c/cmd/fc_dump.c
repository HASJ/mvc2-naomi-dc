/* fc_dump: the sweep of flash_call over every src/s_pl*.c, compared with handoff/py/fc_dump.py.
 *
 *   fc_dump --root <repo> [--out <dir>] [--from I] [--to J]
 *
 * It writes <out>/sweep/<stem>.txt for the files whose index in the sorted list is from I to J (J excluded; all of them
 * by default). The default out is <root>/handoff/out/fc. The line format is in the header comment of lib/dump_fc.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dump_fc.h"
#include "util.h"

static void usage(void)
{
    fputs("usage: fc_dump --root <repo> [--out <dir>] [--from I] [--to J]\n", stderr);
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
    if (!out) out = defout = util_path_join(root, "handoff/out/fc");
    if (!util_mkdirs(out)) util_die("cannot create %s", out);
    rc = dump_fc_sweep(root, out, lo, hi);
    free(defout);
    return rc;
}
