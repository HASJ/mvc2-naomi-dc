/* rrx_dump: sweep and replay dumper for routine_run_effects (FX).
 *
 *   rrx_dump --root <repo> --section sweep|replay [--stage fx|core|float|full]
 *            [--logs <dir>] [--out <dir>] [--from I] [--to J] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "calc_core.h"
#include "dump_rrx.h"
#include "util.h"

static void usage(void)
{
    fputs("usage: rrx_dump --root <repo> --section sweep|replay [--stage fx|core|float|full] "
          "[--logs <dir>] [--out <dir>] [--from I] [--to J]\n",
          stderr);
}

int main(int argc, char **argv)
{
    const char *root = NULL, *out = NULL, *section = NULL, *from = NULL, *to = NULL, *stage = "fx", *logs = NULL;
    char *defout = NULL, *deflogs = NULL;
    int64_t lo = 0, hi = 0x3a;
    int rc;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (i + 1 < argc && !strcmp(a, "--root")) root = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--out")) out = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--section")) section = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--from")) from = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--to")) to = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--stage")) stage = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--logs")) logs = argv[++i];
        else {
            usage();
            return 2;
        }
    }
    if (!root || !section) {
        usage();
        return 2;
    }
    if ((from && !util_py_int(from, 16, &lo)) || (to && !util_py_int(to, 16, &hi))) {
        usage();
        return 2;
    }
    calc_root_set(root);
    if (!strcmp(section, "sweep")) {
        if (!out) out = defout = util_path_join(root, "handoff/out/rrx/sweep");
        rc = dump_rrx_sweep(root, out, (int)lo, (int)hi);
    } else if (!strcmp(section, "replay")) {
        StrBuf sb;
        if (!out) {
            sb_init(&sb);
            sb_printf(&sb, "handoff/out/calc/%s", stage);
            out = defout = util_path_join(root, sb.s);
            sb_free(&sb);
        }
        if (!logs) {
            sb_init(&sb);
            sb_printf(&sb, "handoff/calc/%s", stage);
            logs = deflogs = util_path_join(root, sb.s);
            sb_free(&sb);
        }
        rc = dump_rrx_replay(root, stage, logs, out, (int)lo, (int)hi);
    } else {
        usage();
        rc = 2;
    }
    free(defout);
    free(deflogs);
    return rc;
}
