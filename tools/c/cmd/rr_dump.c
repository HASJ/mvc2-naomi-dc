/* rr_dump: the dumps of routine_run's model and expression reader (RR1), compared with handoff/py/rr_model_dump.py.
 *
 *   rr_dump --root <repo> --section model|expr [--out <dir>] [--from I] [--to J]
 *
 * model: <out>/model/global.txt and <out>/model/char/<cid>.txt for the character ids I to J (hex, both included; 00 to 3a
 * by default). expr: <out>/expr/<stem>.txt for the C files of src/ from index I to J of their sorted list (J excluded;
 * all by default). The default out is <root>/handoff/out/rr/c. The line format is in lib/dump_rr.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "calc_core.h"
#include "dump_rr.h"
#include "util.h"

static void usage(void)
{
    fputs("usage: rr_dump --root <repo> --section model|expr [--out <dir>] [--from I] [--to J]\n", stderr);
}

int main(int argc, char **argv)
{
    const char *root = NULL, *out = NULL, *section = NULL, *from = NULL, *to = NULL;
    char *defout = NULL;
    int rc;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (i + 1 < argc && !strcmp(a, "--root")) root = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--out")) out = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--section")) section = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--from")) from = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--to")) to = argv[++i];
        else {
            usage();
            return 2;
        }
    }
    if (!root || !section) {
        usage();
        return 2;
    }
    calc_root_set(root);
    if (!out) out = defout = util_path_join(root, "handoff/out/rr/c");
    if (!strcmp(section, "model")) {
        int64_t lo = 0, hi = 0x3a;
        if ((from && !util_py_int(from, 16, &lo)) || (to && !util_py_int(to, 16, &hi))) {
            usage();
            return 2;
        }
        rc = dump_rr_model(root, out, (int)lo, (int)hi);
    } else if (!strcmp(section, "expr")) {
        int64_t lo = 0, hi = -1;
        if ((from && !util_py_int(from, 10, &lo)) || (to && !util_py_int(to, 10, &hi))) {
            usage();
            return 2;
        }
        rc = dump_rr_expr(root, out, (long)lo, (long)hi);
    } else {
        usage();
        rc = 2;
    }
    free(defout);
    return rc;
}
