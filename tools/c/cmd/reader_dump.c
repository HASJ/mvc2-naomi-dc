/* reader_dump: runs the text dumps of the ported readers.
 *
 *   reader_dump --root <repo> --out <dir> [--section csrc|cdata|pldat|walk|throw|catalog1|catalog2|groups|all] [--chars 00,01,...]
 *
 * The walk section is the sweep of the function walker over the .c files of src (walk/sweep/<stem>.txt); --chars has no effect on it. It is part
 * of `all`. MVC2_DUMP_SAMPLE=K makes it walk every K-th function of a file.
 * The throw section is the sweep of throw_states over the s_plXX.c files (throw/sweep/<stem>.txt); --chars has no effect on it. It is part
 * of `all`. MVC2_DUMP_SAMPLE=K makes it use every K-th function of a file.
 * The catalog1 section is the sweep of the first half of move_catalog over the character .c files of src (catalog1/sweep/<stem>.txt); --chars has no
 * effect on it. It is part of `all`. MVC2_DUMP_SAMPLE=K makes it walk every K-th function of a file.
 * The catalog2 section is build_catalog for each character, without and with the override files (catalog2/plain|ovr/charXX.txt). It is not
 * part of `all`.
 * The groups section is state_groups from the source alone (groups/sweep/global.txt without --chars, and charXX.txt). It is not part of
 * `all`.
 */
#include <direct.h>
#include <stdio.h>
#include <string.h>

#include "dump.h"
#include "util.h"

static void usage(void)
{
    fputs("usage: reader_dump --root <repo> --out <dir> [--section csrc|cdata|pldat|walk|throw|catalog1|catalog2|groups|all] [--chars 00,01,...]\n", stderr);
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
    DumpOpts opts = {NULL, NULL, NULL};
    const char *section = "all";
    int rc = 0;
    char *root_found = NULL;
    bool all;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (i + 1 < argc && !strcmp(a, "--root")) opts.root = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--out")) opts.out_dir = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--section")) section = argv[++i];
        else if (i + 1 < argc && !strcmp(a, "--chars")) opts.chars = argv[++i];
        else {
            usage();
            return 2;
        }
    }
    all = !strcmp(section, "all");
    if (!all && strcmp(section, "csrc") && strcmp(section, "cdata") && strcmp(section, "pldat") && strcmp(section, "walk") &&
        strcmp(section, "throw") && strcmp(section, "catalog1") &&
        strcmp(section, "catalog2") && strcmp(section, "groups")) {
        usage();
        return 2;
    }
    if (!opts.out_dir) {
        usage();
        return 2;
    }
    if (!opts.root) {
        root_found = find_root();
        if (!root_found) util_die("no --root given and no tools/c/CMakeLists.txt above the current directory");
        opts.root = root_found;
    }
    if (!util_mkdirs(opts.out_dir)) util_die("cannot create %s", opts.out_dir);
    if (all || !strcmp(section, "csrc")) rc |= dump_csrc(&opts);
    if (all || !strcmp(section, "cdata")) rc |= dump_cdata(&opts);
    if (all || !strcmp(section, "pldat")) rc |= dump_pldat(&opts);
    if (all || !strcmp(section, "walk")) rc |= dump_walk(&opts);
    if (all || !strcmp(section, "throw")) rc |= dump_throw(&opts);
    if (all || !strcmp(section, "catalog1")) rc |= dump_catalog1(&opts);
    if (!strcmp(section, "catalog2")) rc |= dump_catalog2(&opts);
    if (!strcmp(section, "groups")) rc |= dump_groups(&opts);
    free(root_found);
    return rc ? 1 : 0;
}
