/* sel_move_names: tools/sel_move_names.py in C, the generator of src/sel_move_name.c.
 *
 *   sel_move_names [--root DIR]            writes src/sel_move_name.c
 *   sel_move_names [--root DIR] --check    lists the assists' moves with no name; exits 1 if one has none or the file is stale
 *
 * As in the Python, any other argument is ignored. Without --root, the root is the nearest directory, from the current
 * one upward, that holds a file VERSION and an entry .git. */
#include <direct.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mod_version.h"
#include "sel_move_names.h"
#include "util.h"

int main(int argc, char **argv)
{
    const char *root_arg = NULL;
    bool check = false;
    char *root;
    int rc;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--root") && i + 1 < argc) root_arg = argv[++i];
        else if (!strcmp(argv[i], "--check")) check = true;
    }
    if (root_arg) {
        root = util_xstrdup(root_arg);
    } else {
        char *cwd = _getcwd(NULL, 0);
        if (!cwd) {
            fprintf(stderr, "sel_move_names: cannot read the current directory\n");
            return 1;
        }
        root = mod_version_find_root(cwd);
        free(cwd);
        if (!root) {
            fprintf(stderr, "sel_move_names: no --root given and no VERSION with .git above the current directory\n");
            return 1;
        }
    }
    rc = sel_move_names_main(root, check);
    free(root);
    return rc;
}
