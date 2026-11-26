/* proc: one child process, started hidden, with its standard output and standard error captured, for the C port of the
 * tools (subprocess.run(..., capture_output=True, creationflags=CREATE_NO_WINDOW) in the Python).
 *
 * The child is started with CreateProcessW and CREATE_NO_WINDOW, so no window appears and a program, an argument or a
 * directory outside the ANSI code page passes unchanged. Every string here is UTF-8. The command line is built from the
 * arguments as Python's subprocess.list2cmdline builds it (proc_cmdline), and the program is found as CreateProcess finds
 * it from that command line (lpApplicationName NULL), as subprocess does: through this process's PATH, with ".exe"
 * added, and a .bat or .cmd file runs through cmd.exe. Standard input is NUL (subprocess passes the parent's on: the C
 * never lets a child wait on a console). Both outputs are read on their own threads, so neither pipe can fill up and
 * block the child.
 *
 * Windows only. Not a shell: nothing on the command line is expanded. */
#ifndef MVC2TOOLS_PROC_H
#define MVC2TOOLS_PROC_H

#include <stdbool.h>
#include <stddef.h>

#include "util.h"

typedef struct {
    const char *const *env; /* NULL: the child gets this process's environment; else nenv entries "NAME=value" */
    size_t nenv;
    unsigned long timeout_ms; /* 0: wait as long as the child runs */
    const char *cwd;          /* NULL: this process's current directory */
} ProcOptions;

typedef struct {
    int code;       /* the exit code, or -1 when the child was stopped at the timeout */
    bool timed_out; /* the child ran past timeout_ms and was terminated (subprocess.TimeoutExpired) */
    char *out, *err; /* the raw bytes of standard output and standard error, NUL-terminated after the lengths */
    size_t out_len, err_len;
} ProcResult;

/* Run argv[0] with the arguments argv[1..argc-1] and wait for it. opt may be NULL (inherit everything, no timeout).
 * True when the child ran (whatever its exit code, and also after a timeout, with timed_out set and the output read so
 * far). False when it could not be started: then *err (when not NULL) is a malloc'ed message and *winerr (when not NULL)
 * GetLastError() of the failed call (2 when the program is not found, as Python's FileNotFoundError [WinError 2]). */
bool proc_run(const char *const *argv, size_t argc, const ProcOptions *opt, ProcResult *res, char **err,
              unsigned long *winerr);
void proc_result_free(ProcResult *r);

/* subprocess.list2cmdline(argv): an argument is quoted only when it is empty or holds a space or a tab; backslashes are
 * doubled only before a quote. Malloc'ed. */
char *proc_cmdline(const char *const *argv, size_t argc);

/* This process's environment as "NAME=value" entries in its order, UTF-8 (GetEnvironmentStringsW). */
StrList proc_env_current(void);
/* Remove every entry whose name is name, compared without ASCII case as Windows compares names. True when one went. */
bool proc_env_remove(StrList *env, const char *name);
/* Set name to value: the first entry of that name (any case) takes "name=value" in its place, else it is appended. */
void proc_env_set(StrList *env, const char *name, const char *value);
/* The value of the first entry named name (any case), or NULL. Points into env. */
const char *proc_env_get(const StrList *env, const char *name);

/* Python's text mode for a captured stream (text=True, encoding="utf-8", errors="replace"): every ill-formed UTF-8
 * sequence becomes U+FFFD as CPython's decoder replaces it (one per maximal subpart), then "\r\n" and a lone "\r" become
 * "\n". Malloc'ed, NUL-terminated; *out_len (when not NULL) gets the length. */
char *proc_text(const char *data, size_t len, size_t *out_len);

#endif
