/* dm0c_netplay_art: the C port of the former tools/dm0c_netplay_art.ps1 (deleted after 8441df9), on GDI+
 * (lib/art_gdip.c). It writes src/dc/dm0c_netplay_art.h, the art of the Dreamcast main menu's Netplay item and banner
 * description, from DM0CPOL.BIN and DM0CTEX.BIN and two drawn lines.
 *
 *   dm0c_netplay_art [-h] [--disc-dir DIR] [--preview FILE] [--root DIR] [--out FILE]
 *
 * --disc-dir is the former script's -DiscDir; without it, the first of ports/build-dist/disc, ports/dist/disc and disc
 * under the root that holds DM0CPOL.BIN. --preview is the former script's -Preview (a PNG). --root is the repository
 * root; without it, the first directory upward from the current one that holds tools/c/CMakeLists.txt. --out is the
 * header to write; without it, src/dc/dm0c_netplay_art.h under the root. An error prints one line to stderr and exits
 * with status 1; a bad command line exits with status 2. */
#include <direct.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "art_gdip.h"
#include "util.h"

static const char *const USAGE = "usage: dm0c_netplay_art [-h] [--disc-dir DIR] [--preview FILE] [--root DIR] [--out FILE]\n";

static _Noreturn void usage_error(const char *fmt, const char *arg)
{
    fputs(USAGE, stderr);
    fputs("dm0c_netplay_art: error: ", stderr);
    fprintf(stderr, fmt, arg);
    fputc('\n', stderr);
    exit(2);
}

/* The first directory upward from the current one that holds tools/c/CMakeLists.txt, or NULL. */
static char *find_root(void)
{
    char *dir = _getcwd(NULL, 0);
    while (dir && dir[0]) {
        char *probe = util_path_join(dir, "tools/c/CMakeLists.txt");
        bool found = util_file_exists(probe);
        char *cut;
        free(probe);
        if (found) return dir;
        cut = strrchr(dir, '\\');
        if (!cut || cut == dir || cut[-1] == ':') break;
        *cut = '\0';
    }
    free(dir);
    return NULL;
}

int main(int argc, char **argv)
{
    static const char *const opts[] = {"--disc-dir", "--preview", "--root", "--out"};
    const char *vals[4] = {NULL, NULL, NULL, NULL};
    char *root, *disc, *out, *text, *err = NULL;

    for (int i = 1; i < argc; i++) {
        int k;
        if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            fputs(USAGE, stdout);
            fputs("\noptions:\n"
                  "  -h, --help      show this help message and exit\n"
                  "  --disc-dir DIR  the folder of DM0CPOL.BIN and DM0CTEX.BIN (default: the first of ports/build-dist/disc,\n"
                  "                  ports/dist/disc and disc under the root that holds DM0CPOL.BIN)\n"
                  "  --preview FILE  also save a 320 x 180 preview there (PNG)\n"
                  "  --root DIR      the repository root (default: the first directory upward that holds tools/c/CMakeLists.txt)\n"
                  "  --out FILE      the header to write (default: src/dc/dm0c_netplay_art.h under the root)\n",
                  stdout);
            return 0;
        }
        for (k = 0; k < 4; k++)
            if (!strcmp(argv[i], opts[k])) break;
        if (k == 4) usage_error("unrecognized arguments: %s", argv[i]);
        if (i + 1 >= argc) usage_error("argument %s: expected one argument", opts[k]);
        vals[k] = argv[++i];
    }

    if (vals[2]) root = util_xstrdup(vals[2]);
    else if (!(root = find_root())) {
        fputs("error: no --root given and no tools/c/CMakeLists.txt above the current directory\n", stderr);
        return 1;
    }
    disc = vals[0] ? util_xstrdup(vals[0]) : art_gdip_find_disc(root);
    if (!disc) {
        fputs("error: Could not find DM0CPOL.BIN and DM0CTEX.BIN (checked ''). Pass -DiscDir <path>.\n", stderr);
        return 1;
    }
    out = vals[3] ? util_xstrdup(vals[3]) : util_path_join(root, "src/dc/dm0c_netplay_art.h");

    text = art_gdip_dm0c_netplay(disc, vals[1], &err);
    if (!text) {
        fprintf(stderr, "error: %s\n", err);
        return 1;
    }
    if (!util_write_bytes(out, text, strlen(text))) {
        fprintf(stderr, "error: cannot write %s\n", out);
        return 1;
    }
    printf("wrote src/dc/dm0c_netplay_art.h (ring 112x24, desc 240x22 x2)\n");
    free(text);
    free(out);
    free(disc);
    free(root);
    return 0;
}
