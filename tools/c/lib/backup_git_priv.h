/* backup_git_priv.h: helpers shared by backup_git.c, backup_git_fs.c and backup_git_git.c. Not part of the public API. */
#ifndef MVC2TOOLS_BACKUP_GIT_PRIV_H
#define MVC2TOOLS_BACKUP_GIT_PRIV_H

#include <stdbool.h>
#include <stddef.h>
#include <wchar.h>

#include "backup_git.h"

/* ---- errors ---- */

void bg_err_set(BackupGitErr *e, const char *type, bool exact, const char *fmt, ...) UTIL_PRINTF(4, 5);
/* An OSError from a Windows error code: the class as CPython maps the code (winerror_to_errno, then the errno's
 * subclass), the text "[WinError N] <what>: '<path>'" (the C's own wording). */
void bg_err_os(BackupGitErr *e, unsigned long winerr, const char *what, const char *path);
const char *bg_oserror_class(unsigned long winerr);

/* ---- text ---- */

wchar_t *bg_wide(const char *s);                /* UTF-8 to wide, malloc'ed */
char *bg_narrow(const wchar_t *w, size_t len);  /* wide to UTF-8, malloc'ed */
/* str.strip() on UTF-8: the ASCII whitespace of util_py_isspace and the Unicode spaces str.isspace() accepts. */
char *bg_ustrip(const char *s);
/* The number of code points of a UTF-8 string, and the byte offset of code point n (or the length). */
size_t bg_ulen(const char *s);
size_t bg_uoffset(const char *s, size_t n);
/* str.lower() for comparisons (ASCII exactly, the rest through CharLowerBuffW), malloc'ed. */
char *bg_lower(const char *s);
/* Python's repr() of a str. */
void bg_repr_str(StrBuf *sb, const char *s, size_t len);
/* str(v) of a loaded JSON value, as Python prints the dict, list, str, int, float, bool or None it loads into. */
char *bg_py_str(const PyJson *v);
/* type(v).__name__ of a loaded JSON value: dict, list, str, int, float, bool or NoneType. */
const char *bg_py_type(const PyJson *v);

/* ---- paths (pathlib on Windows) ---- */

typedef struct {
    char *drv, *root;
    StrList tail; /* the parts, without empty ones and "." */
} BgPath;

void bg_path_parse(const char *s, BgPath *p);
void bg_path_free(BgPath *p);
char *bg_path_str(const BgPath *p); /* str(path), malloc'ed */
char *bg_parent(const char *path);  /* str(path.parent), malloc'ed */
char *bg_name(const char *path);    /* path.name, malloc'ed */

/* ---- the file system (the wide API on UTF-8 paths) ---- */

bool bg_exists(const char *path); /* Path.exists() */
bool bg_is_dir(const char *path); /* Path.is_dir() */
/* Path.mkdir(parents=True, exist_ok=True). */
bool bg_mkdirs(const char *path, BackupGitErr *err);
/* shutil.copy2(src, dst): CopyFile2 as Python 3.15 calls it, and on ERROR_ACCESS_DENIED the copy of the bytes, the
 * times and the read-only flag (copyfile and copystat). */
bool bg_copy2(const char *src, const char *dst, BackupGitErr *err);
/* os.replace(src, dst). */
bool bg_replace(const char *src, const char *dst, BackupGitErr *err);
/* Path.read_text(encoding="utf-8"): strict UTF-8 (an ill-formed file is a UnicodeDecodeError), "\r\n" and "\r" become
 * "\n". NULL on failure, with *err set. */
char *bg_read_text(const char *path, BackupGitErr *err);
/* Path.write_text(text, encoding="utf-8") on Windows: every "\n" is written as "\r\n". */
bool bg_write_text(const char *path, const char *text, BackupGitErr *err);
/* The names in a directory (os.scandir, without "." and ".."), unsorted. False with *err when it cannot be listed. */
bool bg_list_dir(const char *path, StrList *names, BackupGitErr *err);
/* os.path.realpath(path) as Path.resolve() calls it: the final path of an existing file or directory, without "\\?\";
 * for a path that does not exist, its absolute form (GetFullPathNameW) as it is. The Python resolves the longest existing
 * ancestor of such a path instead, which differs only when that ancestor is a link or is spelt in another case.
 * Malloc'ed. */
char *bg_resolve(const char *path);
/* Whether a and b are the same existing directory (both resolved through their final paths, case ignored). */
bool bg_same_dir(const char *a, const char *b);

#endif
