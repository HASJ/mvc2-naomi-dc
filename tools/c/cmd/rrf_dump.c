/* rrf_dump: the dumps of routine_run_float part A (FL), compared with handoff/py/rrf_dump.py.
 *
 *   rrf_dump --root <repo> [--cases <dir>] [--out <dir>] [--from I] [--to J]
 *   rrf_dump --root <repo> --tables [--out <dir>] [--from I] [--to J]
 *
 * Reads the cases files the reference script writes (<root>/handoff/out/rrf/cases by default) and writes <out>/global.txt
 * and <out>/char/<cid>.txt for the character ids I to J (hex, both included; 00 to 3a by default). The default out is
 * <root>/handoff/out/rrf/c. With --tables it writes float_tables(m, fn) of every routine into <out>/<cid>.txt instead
 * (default out <root>/handoff/out/rrf_tables). The line formats are in lib/dump_rrf.c. */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "calc_core.h"
#include "dump_rrf.h"
#include "util.h"

static void usage(void) { fputs("usage: rrf_dump --root <repo> [--tables] [--cases <dir>] [--out <dir>] [--from I] [--to J]\n", stderr); }

int main(int argc, char **argv)
{
    const char *root = NULL, *out = NULL, *cases = NULL, *from = NULL, *to = NULL;
    char *defout = NULL, *defcases = NULL;
    int64_t lo = 0, hi = 0x3a;
    int rc;
    bool tables = false;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (i + 1 < argc && !strcmp(a, "--root")) root = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--out")) out = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--cases")) cases = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--from")) from = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--to")) to = argv[++i];
        else if (!strcmp(a, "--tables")) tables = true;
        else {
            usage();
            return 2;
        }
    }
    if (!root || (from && !util_py_int(from, 16, &lo)) || (to && !util_py_int(to, 16, &hi))) {
        usage();
        return 2;
    }
    calc_root_set(root);
    if (tables) {
        if (!out) out = defout = util_path_join(root, "handoff/out/rrf_tables");
        rc = dump_rrf_tables(root, out, (int)lo, (int)hi);
        free(defout);
        return rc;
    }
    if (!out) out = defout = util_path_join(root, "handoff/out/rrf/c");
    if (!cases) cases = defcases = util_path_join(root, "handoff/out/rrf/cases");
    rc = dump_rrf(root, cases, out, (int)lo, (int)hi);
    free(defout);
    free(defcases);
    return rc;
}
