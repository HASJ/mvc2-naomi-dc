/* ct_dump: the text dumps of code_timing, compared with the reference scripts in handoff/py/.
 *
 *   ct_dump --root <repo> [--out <dir>] [--section reader|answers] [--from I] [--to J] [--headers]
 *
 * reader (the default) writes <out>/reader/<stem>.txt for the src/<name>.c files whose index in the sorted list is from
 * I to J (J excluded; all of them by default), and with --headers <out>/include/<stem>.txt for every include/<name>.h.
 * answers (CT2) writes <out>/answers/<stem>.txt for the src/s_pl*.c, shl*.c and pls*.c files whose index in their sorted
 * list is from I to J: the five answers on every function (lib/dump_ct.c has the format).
 * The default out is <root>/handoff/out/ct. The line format is in the header comment of lib/dump_ct.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dump_ct.h"
#include "util.h"

static void usage(void)
{
    fputs("usage: ct_dump --root <repo> [--out <dir>] [--section reader|answers] [--from I] [--to J] [--headers]\n", stderr);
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
    const char *root = NULL, *out = NULL, *section = "reader";
    char *defout = NULL;
    long lo = 0, hi = -1;
    int headers = 0, rc;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--headers")) headers = 1;
        else if (i + 1 < argc && !strcmp(a, "--root")) root = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--out")) out = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--section")) section = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--from") && parse_long(argv[i + 1], &lo)) i++;
        else if (i + 1 < argc && !strcmp(a, "--to") && parse_long(argv[i + 1], &hi)) i++;
        else {
            usage();
            return 2;
        }
    }
    if (!root || (strcmp(section, "reader") != 0 && strcmp(section, "answers") != 0)) {
        usage();
        return 2;
    }
    if (!out) out = defout = util_path_join(root, "handoff/out/ct");
    if (!util_mkdirs(out)) util_die("cannot create %s", out);
    if (!strcmp(section, "answers")) rc = dump_ct_answers(root, out, lo, hi);
    else rc = dump_ct_reader(root, out, lo, hi, headers);
    free(defout);
    return rc;
}
