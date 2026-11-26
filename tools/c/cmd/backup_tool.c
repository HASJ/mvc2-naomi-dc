/* backup_tool: a command line over lib/backup_git (tools/move_editor/backup_git.py), for the comparison with the Python
 * and for use by hand on a scratch root.
 *
 *   backup_tool --root DIR [--time "YYYY-mm-dd HH:MM:SS"] COMMAND ...
 *
 *   original CHAR [EXTRA...]                 ensure_original_backup(CHAR, [EXTRA...] or None)
 *   snapshot CHAR|none LABEL SUMMARY [--files F...]   create_snapshot (no --files: files=None)
 *   list [CHAR|none]                         list_backups(CHAR or None)
 *   restore NAME                             restore_backup of the listed backup whose folder, relative to
 *                                            backups/move_editor, is NAME ("original/pl00", "snapshots/...")
 *   isrepo | status | diff [--max N] [PATH...] | log [N]
 *   groups FILE [CHAR|none]                  suggest_commit_groups of the [[st, path], ...] in FILE (JSON)
 *   commit MSGFILE PATH...                   commit_files(PATHS, the UTF-8 text of MSGFILE, its bytes as they are)
 *   rebuild [PROGRAM]                        rebuild_pc_port, with PROGRAM in place of cmake
 *
 * --time fixes the clock (every datetime.now() of the command gives it). Each result prints in a fixed text form, its
 * strings through json.dumps (ASCII), with the root's text replaced by <ROOT> in a backup's folder; an exception prints
 * "error: CLASS", followed by ": MESSAGE" when the message is the Python's own. Exit code 0, or 1 after an error, 2 on
 * bad usage. The arguments come from the wide command line as UTF-8. The commands are backup_git_cli's. */
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
#include <shellapi.h>

#include "backup_git.h"
#include "util.h"

static char **utf8_argv(int *argc)
{
    int n = 0;
    LPWSTR *w = CommandLineToArgvW(GetCommandLineW(), &n);
    char **out;
    if (!w) util_die("backup_tool: cannot read the command line");
    out = util_xcalloc((size_t)n + 1, sizeof *out);
    for (int i = 0; i < n; i++) {
        int len = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, NULL, 0, NULL, NULL);
        out[i] = util_xmalloc((size_t)(len > 0 ? len : 1));
        out[i][0] = '\0';
        if (len > 0) WideCharToMultiByte(CP_UTF8, 0, w[i], -1, out[i], len, NULL, NULL);
    }
    LocalFree(w);
    *argc = n;
    return out;
}

int main(void)
{
    int argc, rc;
    char **argv = utf8_argv(&argc);
    StrBuf out, err;
    sb_init(&out);
    sb_init(&err);
    rc = backup_git_cli(argc > 0 ? argc - 1 : 0, argv + (argc > 0 ? 1 : 0), &out, &err);
    _setmode(_fileno(stdout), _O_BINARY);
    fwrite(out.s, 1, out.len, stdout);
    fflush(stdout);
    fputs(err.s, stderr);
    sb_free(&out);
    sb_free(&err);
    for (int k = 0; k < argc; k++) free(argv[k]);
    free(argv);
    return rc;
}
