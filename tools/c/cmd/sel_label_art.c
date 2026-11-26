/* sel_label_art: the C port of the former tools/sel_label_art.ps1 (deleted after 8441df9), on GDI+ (lib/art_gdip.c). It
 * writes src/sel_label_art.c, the select screen's font of the printable ASCII characters and its 13 assist type
 * symbols, and include/sel_label.h, as the former script did.
 *
 *   sel_label_art [-h] [--preview FILE] [--root DIR] [--out FILE] [--header FILE]
 *
 * --preview is the former script's -Preview: each symbol is saved as icon_<t>.png in its folder. --root is the
 * repository root; without it, the first directory upward from the current one that holds tools/c/CMakeLists.txt. --out
 * is the C file to write (default: src/sel_label_art.c under the root) and --header the header (default:
 * include/sel_label.h under the root). An error prints one line to stderr and exits with status 1; a bad command line
 * exits with status 2. */
#include <direct.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "art_gdip.h"
#include "util.h"

static const char *const USAGE = "usage: sel_label_art [-h] [--preview FILE] [--root DIR] [--out FILE] [--header FILE]\n";

static _Noreturn void usage_error(const char *fmt, const char *arg)
{
    fputs(USAGE, stderr);
    fputs("sel_label_art: error: ", stderr);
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
    static const char *const opts[] = {"--preview", "--root", "--out", "--header"};
    const char *vals[4] = {NULL, NULL, NULL, NULL};
    char *root, *out, *hdr, *c_text, *h_text;
    size_t nbytes;
    const char *at;

    for (int i = 1; i < argc; i++) {
        int k;
        if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            fputs(USAGE, stdout);
            fputs("\noptions:\n"
                  "  -h, --help      show this help message and exit\n"
                  "  --preview FILE  also save each symbol as icon_<t>.png in this file's folder\n"
                  "  --root DIR      the repository root (default: the first directory upward that holds tools/c/CMakeLists.txt)\n"
                  "  --out FILE      the C file to write (default: src/sel_label_art.c under the root)\n"
                  "  --header FILE   the header to write (default: include/sel_label.h under the root)\n",
                  stdout);
            return 0;
        }
        for (k = 0; k < 4; k++)
            if (!strcmp(argv[i], opts[k])) break;
        if (k == 4) usage_error("unrecognized arguments: %s", argv[i]);
        if (i + 1 >= argc) usage_error("argument %s: expected one argument", opts[k]);
        vals[k] = argv[++i];
    }

    if (vals[1]) root = util_xstrdup(vals[1]);
    else if (!(root = find_root())) {
        fputs("error: no --root given and no tools/c/CMakeLists.txt above the current directory\n", stderr);
        return 1;
    }
    out = vals[2] ? util_xstrdup(vals[2]) : util_path_join(root, "src/sel_label_art.c");
    hdr = vals[3] ? util_xstrdup(vals[3]) : util_path_join(root, "include/sel_label.h");

    art_gdip_sel_label(vals[0], &c_text, &h_text);
    if (!util_write_bytes(out, c_text, strlen(c_text))) {
        fprintf(stderr, "error: cannot write %s\n", out);
        return 1;
    }
    if (!util_write_bytes(hdr, h_text, strlen(h_text))) {
        fprintf(stderr, "error: cannot write %s\n", hdr);
        return 1;
    }
    /* the font's byte count, read back from the line "const Uint8 sel_font_bits[N] = {" */
    at = strstr(c_text, "sel_font_bits[");
    nbytes = at ? strtoul(at + 14, NULL, 10) : 0;
    printf("wrote src/sel_label_art.c (%zu font bytes, 13 icons) and include/sel_label.h\n", nbytes);
    free(c_text);
    free(h_text);
    free(hdr);
    free(out);
    free(root);
    return 0;
}
