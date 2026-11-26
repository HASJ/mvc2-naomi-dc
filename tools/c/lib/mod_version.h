/* mod_version: the former tools/version.py (deleted after bd9d7e3), the mod's version v0.A.B.C.D kept in the file VERSION at the repository's root.
 *
 *   A  the roadmap version         B  major changes
 *   C  minor changes               D  everything else
 *
 * A bump sets the numbers after it to 0, and none of them carries into the one before. Every function takes the root
 * directory, so a test can point it at a scratch root. The functions never exit: a failure returns false and gives a
 * malloc'ed message without the program's name (the Python's text after "version.py: "), which the caller frees.
 *
 * Differences from the Python, each a failure with a message where the Python ends with a traceback or keeps going:
 * a VERSION that cannot be read or is not ASCII, a number above INT64_MAX (read or bumped), git that cannot be started,
 * and `tag` on a root that is not the top level of its own git repository (the C refuses when ROOT/.git does not exist,
 * and when the top level `git -C ROOT rev-parse --show-toplevel` reports is not ROOT, so git never tags a parent
 * repository). Two more, where the Python goes on: git runs without the variables GIT_DIR, GIT_WORK_TREE,
 * GIT_COMMON_DIR, GIT_INDEX_FILE and GIT_OBJECT_DIRECTORY, which would point it at another repository than ROOT's (the
 * Python passes them on); and a group of more than 4300 digits, which the Python's int() refuses with a traceback, is
 * read as any other (leading zeros count for nothing, and a value above INT64_MAX is the overflow failure). */
#ifndef MVC2TOOLS_MOD_VERSION_H
#define MVC2TOOLS_MOD_VERSION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The four numbers A, B, C and D. */
typedef struct {
    int64_t n[4];
} ModVersion;

/* The kinds of bump, the Python's KINDS in its order. */
enum { MOD_VERSION_ROADMAP, MOD_VERSION_MAJOR, MOD_VERSION_MINOR, MOD_VERSION_FIX, MOD_VERSION_KINDS };

/* Python's repr() of the ASCII text s of len bytes (which may hold NUL), malloc'ed. */
char *mod_version_repr(const char *s, size_t len);
/* The check of read() on the contents of VERSION (len bytes): newlines translated as text mode reads them, strip(),
 * then ^v0\.(\d+)\.(\d+)\.(\d+)\.(\d+)$ and int() of each group. */
bool mod_version_parse(const char *data, size_t len, ModVersion *v, char **err);
/* read(): ROOT/VERSION through mod_version_parse. */
bool mod_version_read(const char *root, ModVersion *v, char **err);
/* show(): "v0.A.B.C.D", malloc'ed. */
char *mod_version_show(const ModVersion *v);
/* The index of a kind name in KINDS, or -1. */
int mod_version_kind(const char *name);
/* The bump of kind (0 to 3) on v into out. False on an overflow of int64. */
bool mod_version_next(const ModVersion *v, int kind, ModVersion *out, char **err);
/* `bump KIND`: read, bump, write ROOT/VERSION as show(v) + "\n" and give the new version in out. */
bool mod_version_bump(const char *root, int kind, ModVersion *out, char **err);
/* `tag`: read, refuse when ROOT/.git does not exist or ROOT is not the top level git reports, check that HEAD's subject
 * (stripped as the Python's str.strip() strips it, Unicode whitespace included) starts with the version and a space,
 * and run `git -C ROOT tag VERSION`. On success *tagged is the version, malloc'ed. */
bool mod_version_tag(const char *root, char **tagged, char **err);
/* One step of the walk of mod_version_find_root, on the text alone: drops dir's trailing separators (not those of its
 * root part), then makes dir its parent in place and returns true, or returns false when dir is a root: "X:\", a UNC
 * share "\\server\share" (the walk never goes on to "\\server" or "\"), or "\". */
bool mod_version_parent(char *dir);
/* The nearest directory from start upward that holds a file VERSION and an entry .git, malloc'ed, or NULL. The path has
 * no length limit of its own. */
char *mod_version_find_root(const char *start);

#endif
