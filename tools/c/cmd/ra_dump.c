/* ra_dump: the sweep of rearm, compared with handoff/py/ra_dump.py.
 *
 *   ra_dump --root <repo> [--out <dir>] [--chars 00,01,...]
 *
 * Writes <out>/<cid>.txt for each character: normal_rearm and normal_prm_clear on every normal group, number and lever
 * the generator can ask (see dump_ra_sweep). The characters are those of <root>/ports/build-dist/disc/PL??_DAT.BIN by
 * default; the default out is <root>/handoff/out/ra/sweep. The line format is in lib/dump_ra.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "calc_core.h"
#include "dump_ra.h"
#include "util.h"

static void usage(void)
{
    fputs("usage: ra_dump --root <repo> [--out <dir>] [--chars 00,01,...]\n", stderr);
}

int main(int argc, char **argv)
{
    const char *root = NULL, *out = NULL, *chars = NULL;
    char *defout = NULL;
    StrList ids = {0};
    size_t calls = 0;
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
    calc_root_set(root);
    if (!out) out = defout = util_path_join(root, "handoff/out/ra/sweep");
    if (chars) {
        ids = util_py_split(chars, ",");
    } else {
        char *disc = util_path_join(root, "ports/build-dist/disc");
        StrList files = util_list_dir(disc, "PL??_DAT.BIN");
        for (size_t i = 0; i < files.n; i++) strlist_push_n(&ids, files.v[i] + 2, 2);
        strlist_free(&files);
        free(disc);
    }
    for (size_t i = 0; i < ids.n; i++) {
        int64_t cid;
        if (!util_py_int(ids.v[i], 16, &cid)) util_die("ra_dump: not a character id: %s", ids.v[i]);
        calls += dump_ra_sweep(root, out, cid);
    }
    printf("chars %zu calls %zu\n", ids.n, calls);
    strlist_free(&ids);
    free(defout);
    return 0;
}
