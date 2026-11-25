/* pyre: Python's `re` calls for the C port of the tools, as a thin layer over PCRE2.
 *
 * The matching is PCRE2's. This layer rewrites the places where PCRE2 reads a pattern differently
 * from Python, so a pattern copied as text from the Python source means the same here:
 *   - \Z is the very end of the subject (PCRE2's \z; PCRE2's own \Z also stops before a final newline);
 *   - \s and \S include \x1c to \x1f, as Python's do;
 *   - with PYRE_M (or a leading (?m)), ^ matches at the start and after every newline, even one that
 *     ends the subject (PCRE2's ^ does not match after a final newline);
 *   - \v is the vertical tab (PCRE2's \v is a class), \uXXXX up to ÿ is accepted;
 *   - a [ inside a character class is a plain character (PCRE2 would read [:alpha:] as a POSIX class);
 *   - the global flags (?i) (?m) (?s) at the start of a pattern are read as Python reads them;
 *   - an escape Python rejects (\h, \R, \K, \G, \Q ...) is a compile error here too.
 * {,n} means {0,n} in both. \w \d \b are ASCII in both for the repo's ASCII text. `.` and `$` use
 * LF only as the line end (PCRE2_NEWLINE_LF). Offsets are in bytes, so a subject is expected to be
 * ASCII: a byte above 0x7f is never a word character, a digit or a space here, where Python on
 * decoded text would count the letter it stands for.
 *
 * Subjects are NUL-terminated strings (no embedded NUL). Every pointer returned is malloc'ed and
 * has a matching free function. A match error other than "no match" (a limit hit) stops the program
 * with util_die, so a difference from Python is never silent.
 *
 * pos and endpos are as the methods of Python's compiled patterns take them: ^ (without PYRE_M) still
 * means the real start of the subject at pos > 0; endpos cuts the subject, so $ and \Z match there.
 * Pass PYRE_END as endpos for "no limit". A pos past the end counts as the end. */
#ifndef MVC2TOOLS_PYRE_H
#define MVC2TOOLS_PYRE_H

#include <stddef.h>

#define PYRE_I 2  /* re.I: ASCII case folding */
#define PYRE_M 8  /* re.M */
#define PYRE_S 16 /* re.S */
#define PYRE_END ((size_t)-1) /* endpos: the end of the subject */

typedef struct PyRe PyRe;

/* ---- compiling ---- */

/* Compile pattern with the flags (PYRE_I | PYRE_M | PYRE_S). NULL on a bad pattern; then *err (if err is not
 * NULL) is a malloc'ed message from PCRE2. */
PyRe *pyre_compile(const char *pattern, int flags, char **err);
/* Free a pattern from pyre_compile. */
void pyre_free(PyRe *re);
/* Compile once and keep for the life of the program: the same (pattern, flags) gives the same PyRe. Dies on a bad
 * pattern. Never free what it returns. */
PyRe *pyre_cached(const char *pattern, int flags);
/* The number of capture groups (Python's `pattern.groups`). */
int pyre_groups(PyRe *re);
/* The number of the named group, or -1 when there is none (Python's `pattern.groupindex[name]`). */
int pyre_group_index(PyRe *re, const char *name);

/* ---- matches ---- */

/* One match. span[2*g] and span[2*g+1] are the start and end of group g (group 0 is the whole match),
 * -1 for a group that did not take part. The subject is not copied: it must outlive the match. */
typedef struct {
    PyRe *re;
    const char *subject;
    size_t len; /* the subject's length as the match saw it (endpos applied) */
    int ngroups;
    ptrdiff_t span[]; /* 2 * (ngroups + 1) entries */
} PyReMatch;

void pyre_match_free(PyReMatch *m);
/* Group g's start / end, -1 when it did not take part (m.start(g), m.end(g)). */
ptrdiff_t pyre_m_start(const PyReMatch *m, int g);
ptrdiff_t pyre_m_end(const PyReMatch *m, int g);
/* Group g's text as a malloc'ed string, NULL when it did not take part (m.group(g)). */
char *pyre_m_group(const PyReMatch *m, int g);
/* The named group's text, NULL when it did not take part; dies on an unknown name (m.group(name)). */
char *pyre_m_named(const PyReMatch *m, const char *name);
/* A template in Python's syntax expanded against the match (m.expand(template)). Malloc'ed. */
char *pyre_m_expand(const PyReMatch *m, const char *tpl);

/* ---- searching ---- */

/* pattern.match(s, pos, endpos): a match that starts at pos. NULL when there is none. */
PyReMatch *pyre_match(PyRe *re, const char *s, size_t pos, size_t endpos);
/* pattern.search(s, pos, endpos): the first match at or after pos. NULL when there is none. */
PyReMatch *pyre_search(PyRe *re, const char *s, size_t pos, size_t endpos);
/* pattern.fullmatch(s, pos, endpos): a match from pos that ends at endpos. NULL when there is none. */
PyReMatch *pyre_fullmatch(PyRe *re, const char *s, size_t pos, size_t endpos);

/* pattern.finditer(s, pos, endpos): the iterator follows Python 3.7+ for empty matches (an empty match next to
 * a previous match is found, one at the same place as an empty match is not). */
typedef struct PyReIter PyReIter;
PyReIter *pyre_finditer(PyRe *re, const char *s, size_t pos, size_t endpos);
/* The next match, NULL at the end. The caller frees each match. */
PyReMatch *pyre_iter_next(PyReIter *it);
void pyre_iter_free(PyReIter *it);

/* The result of findall in Python's shape: with no group or one group each item is one string (the whole match, or
 * the group, "" if it did not take part); with several groups each item is `width` strings, one per group. Item i is
 * v[i*width] to v[i*width + width - 1]. */
typedef struct {
    size_t n;     /* the number of items */
    int width;    /* the strings per item */
    char **v;     /* n * width malloc'ed strings */
} PyReFindall;
PyReFindall pyre_findall(PyRe *re, const char *s, size_t pos, size_t endpos);
void pyre_findall_free(PyReFindall *r);

/* ---- substituting and splitting ---- */

/* The callback of a substitution: returns the replacement for a match, malloc'ed (pyre frees it). */
typedef char *(*PyReSubFn)(const PyReMatch *m, void *ctx);
/* pattern.sub(repl, s, count) with repl a template in Python syntax (\g<1>, \g<name>, \1, \n, \t, \\ ...; an unmatched
 * group gives ""). count 0 replaces every match. A bad template stops the program. Malloc'ed result. */
char *pyre_sub(PyRe *re, const char *repl, const char *s, size_t count);
/* pattern.subn: as pyre_sub, and *nsubs (if not NULL) gets the number of replacements. */
char *pyre_subn(PyRe *re, const char *repl, const char *s, size_t count, size_t *nsubs);
/* pattern.sub(callable, s, count): the text for each match comes from fn. */
char *pyre_sub_fn(PyRe *re, PyReSubFn fn, void *ctx, const char *s, size_t count, size_t *nsubs);

/* pattern.split(s, maxsplit): the pieces, with the captured groups between them; a group that did not take part is NULL
 * (Python's None). maxsplit 0 splits at every match. */
typedef struct {
    size_t n;
    char **v; /* n entries, each malloc'ed or NULL */
} PyReSplit;
PyReSplit pyre_split(PyRe *re, const char *s, size_t maxsplit);
void pyre_split_free(PyReSplit *r);

/* ---- escaping ---- */

/* re.escape(s) with the Python 3.7+ rules: only the special characters get a backslash. Malloc'ed. */
char *pyre_escape(const char *s);

#endif
