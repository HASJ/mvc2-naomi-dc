/* gen_filter_weights: the former ports/port/tools/gen_filter_weights.py (deleted after bd9d7e3) in C. It packs the ArtCNN C4F16 and NNEDI3 (nns32, win8x4)
 * weights of the cached upstream shaders into ports/port/render/rd_gpu_weights.h and, with --verify, checks the packed tables
 * against a direct evaluation of the shaders.
 *
 *   gen_filter_weights [-h] [--verify] [--root DIR] [--out FILE]
 *
 * --root is the repository root (the shaders are read from ports/build-deps/filter_sources/ under it); without it, the first
 * directory upward from the current one that holds tools/c/CMakeLists.txt. --out is the header to write; without it,
 * ports/port/render/rd_gpu_weights.h under the root. Long options may be shortened to a unique prefix, as argparse allows.
 * Where the Python ends with a traceback, the program prints one line to stderr and exits with status 1; a bad command line
 * exits with status 2. */
#include <direct.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "filter_weights.h"
#include "util.h"

static const char *const USAGE = "usage: gen_filter_weights [-h] [--verify] [--root ROOT] [--out OUT]\n";

static _Noreturn void usage_error(const char *fmt, const char *arg)
{
    fputs(USAGE, stderr);
    fputs("gen_filter_weights: error: ", stderr);
    fprintf(stderr, fmt, arg);
    fputc('\n', stderr);
    exit(2);
}

/* The first directory upward from the current one that holds tools/c/CMakeLists.txt, or NULL (as reader_dump finds it). */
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

/* os.path.abspath(p): absolute, with backslashes and no trailing separator (except a drive root). Malloc'ed. */
static char *abspath(const char *p)
{
    char *full = _fullpath(NULL, p, 0);
    size_t n;
    if (!full) full = util_xstrdup(p);
    for (char *c = full; *c; c++)
        if (*c == '/') *c = '\\';
    n = strlen(full);
    while (n > 3 && full[n - 1] == '\\') full[--n] = '\0';
    return full;
}

/* os.path.join(root, a, b, ...) with backslashes. Malloc'ed. */
static char *join(const char *root, const char *rel)
{
    StrBuf sb;
    sb_init(&sb);
    sb_puts(&sb, root);
    if (sb.len && sb.s[sb.len - 1] != '\\') sb_putc(&sb, '\\');
    sb_puts(&sb, rel);
    return sb_take(&sb);
}

static void die1(char *err)
{
    fflush(stdout);
    fprintf(stderr, "error: %s\n", err ? err : "unknown error");
    free(err);
    exit(1);
}

int main(int argc, char **argv)
{
    static const char *const longs[] = {"--help", "--verify", "--root", "--out"};
    bool verify = false;
    const char *root_arg = NULL, *out_arg = NULL;
    char *root, *artcnn_path, *nnedi3_path, *out_path;
    char *err = NULL;
    FilterWeightsArtcnn *a;
    FilterWeightsNnedi3 *n;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        const char *eq;
        size_t len;
        int hit = -1, nhit = 0;
        if (!strcmp(arg, "-h")) hit = 0;
        else if (strncmp(arg, "--", 2) || !arg[2]) usage_error("unrecognized arguments: %s", arg);
        else {
            eq = strchr(arg, '=');
            len = eq ? (size_t)(eq - arg) : strlen(arg);
            for (int k = 0; k < 4; k++) {
                if (strlen(longs[k]) == len && !strncmp(longs[k], arg, len)) {
                    hit = k;
                    nhit = 1;
                    break;
                }
                if (strlen(longs[k]) > len && !strncmp(longs[k], arg, len)) {
                    hit = k;
                    nhit++;
                }
            }
            if (nhit > 1) usage_error("ambiguous option: %s", arg);
            if (hit < 0) usage_error("unrecognized arguments: %s", arg);
            if (hit <= 1 && eq) usage_error("argument %s: ignored explicit argument", longs[hit]);
            if (hit >= 2) {
                const char *val;
                if (eq) val = eq + 1;
                else if (i + 1 < argc) val = argv[++i];
                else usage_error("argument %s: expected one argument", longs[hit]);
                if (hit == 2) root_arg = val;
                else out_arg = val;
            }
        }
        if (hit == 0) {
            fputs(USAGE, stdout);
            fputs("\noptions:\n"
                  "  -h, --help   show this help message and exit\n"
                  "  --verify     Verify packed weights against direct evaluation\n"
                  "  --root ROOT  the repository root (default: the first directory upward that holds tools/c/CMakeLists.txt)\n"
                  "  --out OUT    the header to write (default: ports/port/render/rd_gpu_weights.h under the root)\n",
                  stdout);
            return 0;
        }
        if (hit == 1) verify = true;
    }

    if (root_arg) {
        root = abspath(root_arg);
    } else {
        char *found = find_root();
        if (!found) {
            fputs("error: no --root given and no tools/c/CMakeLists.txt above the current directory\n", stderr);
            return 1;
        }
        root = abspath(found);
        free(found);
    }
    artcnn_path = join(root, "ports\\build-deps\\filter_sources\\ArtCNN_C4F16.glsl");
    nnedi3_path = join(root, "ports\\build-deps\\filter_sources\\nnedi3-nns32-win8x4.hook");
    out_path = out_arg ? abspath(out_arg) : join(root, "ports\\port\\render\\rd_gpu_weights.h");

    a = util_xmalloc(sizeof *a);
    n = util_xmalloc(sizeof *n);
    if (!filter_weights_parse_artcnn(artcnn_path, a, &err)) die1(err);
    if (!filter_weights_parse_nnedi3(nnedi3_path, n, &err)) die1(err);

    if (verify) {
        if (!filter_weights_verify_artcnn(a, stdout, NULL, &err)) die1(err);
        if (!filter_weights_verify_nnedi3(n, stdout, NULL, NULL, &err)) die1(err);
    }

    if (!filter_weights_write_header(a, n, out_path, stdout, &err)) die1(err);

    free(a);
    free(n);
    free(root);
    free(artcnn_path);
    free(nnedi3_path);
    free(out_path);
    return 0;
}
