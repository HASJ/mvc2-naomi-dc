/* mismatch_triage: the library half of the former tools/mismatch_triage.py (deleted after bd9d7e3), the triage of the computed-versus-measured mismatches that
 * gen_movelists.py writes to docs/movelists/mismatches/. The program half (main and its argparse texts) is
 * cmd/mismatch_triage.c.
 *
 * Entries and causes are pyjson values, as json.loads gives them to the Python. The functions follow the Python's quirks: its
 * truth rules, its int and float comparisons, str() and repr() of the JSON scalars and its dict and set orders.
 *
 * Where the Python lets an exception escape (a KeyError, a TypeError or AttributeError on a value of the wrong type, the
 * ValueError of check_causes), the C calls mismatch_triage_raise, which prints the exception's last traceback line and exits
 * with 1, as an uncaught Python exception does. Where the Python would succeed but the port has a limit (str() or repr() of a
 * list or an object, a string that holds a NUL), the C stops with util_die (exit status 2). */
#ifndef MVC2TOOLS_MISMATCH_TRIAGE_H
#define MVC2TOOLS_MISMATCH_TRIAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "pyjson.h"
#include "util.h"

/* ---- the tables, in the Python's order ---- */

#define MISMATCH_TRIAGE_NABYSS 3
#define MISMATCH_TRIAGE_NCOLUMNS 5
#define MISMATCH_TRIAGE_NBUCKETS 13
#define MISMATCH_TRIAGE_NTAGS 3
#define MISMATCH_TRIAGE_NCAUSE_KINDS 2

extern const char *const mismatch_triage_abyss[MISMATCH_TRIAGE_NABYSS];             /* ABYSS: "18", "19", "1a" */
extern const char *const mismatch_triage_columns[MISMATCH_TRIAGE_NCOLUMNS];         /* COLUMNS: st, act, rec, hit, blk */
extern const char *const mismatch_triage_buckets[MISMATCH_TRIAGE_NBUCKETS];         /* BUCKETS */
extern const char *const mismatch_triage_tags[MISMATCH_TRIAGE_NTAGS];               /* TAGS: st-1, air, timers */
extern const char *const mismatch_triage_cause_kinds[MISMATCH_TRIAGE_NCAUSE_KINDS]; /* CAUSE_KINDS */

/* The bits of a tag set (tags_of): bit i is mismatch_triage_tags[i]. */
#define MISMATCH_TRIAGE_TAG_ST1 1u
#define MISMATCH_TRIAGE_TAG_AIR 2u
#define MISMATCH_TRIAGE_TAG_TIMERS 4u

/* ---- exceptions ---- */

/* Called with the exception's line ("ValueError: mismatch cause 'x' has no source") before mismatch_triage_raise prints, when
 * set; it must not return (the tests longjmp out of it). NULL in the program. */
extern void (*mismatch_triage_raise_hook)(const char *line);
/* Raise the Python exception `type` with the message: flush stdout, print "mismatch_triage: a Python exception stopped the
 * program" and then "<type>: <message>" to stderr, and exit with 1. */
_Noreturn void mismatch_triage_raise(const char *type, const char *fmt, ...) UTIL_PRINTF(2, 3);

/* ---- Python helpers the program also uses ---- */

bool mismatch_triage_truthy(const PyJson *v);                       /* bool(v); NULL (an absent key) is None */
void mismatch_triage_str_sb(StrBuf *sb, const PyJson *v);          /* str(v) appended; NULL is None */
void mismatch_triage_repr_sb(StrBuf *sb, const PyJson *v);         /* repr(v) appended */
void mismatch_triage_str_repr_sb(StrBuf *sb, const char *s, size_t n); /* repr() of a str given as UTF-8 */
/* The number of entries of an iterable JSON value as `for e in v` sees them: the items of a list, none for an empty object or
 * an empty string. A non-empty object or string raises AttributeError (the Python's next step is e.get on a str), any other
 * value TypeError. */
size_t mismatch_triage_iter_len(const PyJson *v);
/* The Unicode tables the program also needs: str.isspace() of one code point, the value of a decimal digit (the \d of re) or
 * -1, and one UTF-8 character (a byte that does not start a valid one is returned as itself with length 1). */
bool mismatch_triage_uni_isspace(uint32_t cp);
int mismatch_triage_uni_digit(uint32_t cp);
uint32_t mismatch_triage_utf8_decode(const char *s, size_t avail, size_t *len);

/* ---- the module ---- */

typedef VEC(const PyJson *) MismatchTriageRows; /* borrowed entries */

bool mismatch_triage_is_number(const PyJson *v); /* _is_number: an int or a float, not a bool; NULL is None */
/* number_columns: the columns whose delta is a number other than 0, as a set (in the order of the deltas' keys). */
StrList mismatch_triage_number_columns(const PyJson *entry);
char *mismatch_triage_row_key(const PyJson *entry); /* row_key, malloc'ed */
MismatchTriageRows mismatch_triage_real_rows(const PyJson *entries);
bool mismatch_triage_normal_kind(const PyJson *entry);   /* _normal_kind */
const char *mismatch_triage_bucket_of(const PyJson *entry); /* one of mismatch_triage_buckets */
unsigned mismatch_triage_tags_of(const PyJson *entry);   /* the MISMATCH_TRIAGE_TAG_ bits */
/* gate: one line per problem of new_ against base. allow may be NULL (no key allowed). */
StrList mismatch_triage_gate(const PyJson *base, const PyJson *new_, const StrList *allow);
/* _ordered: page order, unknown columns last and sorted; cols is a set, so a repeated column comes out once */
StrList mismatch_triage_ordered(const StrList *cols);
char *mismatch_triage_fmt_deltas(const PyJson *entry);     /* _fmt_deltas, malloc'ed */
char *mismatch_triage_fmt_values(const PyJson *values);    /* _fmt_values; values may be NULL; malloc'ed */
char *mismatch_triage_cell(const char *text);              /* _cell, malloc'ed */
void mismatch_triage_check_causes(const PyJson *causes);   /* raises ValueError as the Python does */
/* The Markdown ledger as files: names[i] is a file name, texts[i] its malloc'ed text. INDEX.md comes first (the bucket and tag
 * counts and one line per character), then char_XX.md of each character with a real row, in id order. */
typedef struct {
    StrList names;
    StrList texts;
} MismatchTriageFiles;
MismatchTriageFiles mismatch_triage_ledger(const PyJson *entries, const PyJson *causes);
void mismatch_triage_files_free(MismatchTriageFiles *f);

#endif
