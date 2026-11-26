/* mismatch_triage: the program half of the former tools/mismatch_triage.py (deleted after bd9d7e3).
 *
 *   mismatch_triage [--root <dir>] ledger
 *   mismatch_triage [--root <dir>] rows BUCKET [--tag TAG]
 *   mismatch_triage [--root <dir>] gate --base BASE [--new NEW] [--allow KEY,KEY]
 *
 * The report (docs/movelists/mismatches/), the causes (docs/movelists/mismatch_causes/) and the ledger
 * (docs/movelists/mismatch_triage/) are folders of per-character files char_XX.json (char_XX.md and INDEX.md for the ledger).
 * A folder reads as its files joined in id order; --base and --new take a folder or one JSON file.
 *
 * The commands, their output, their exit codes and the argparse texts are the Python's (Python 3.15.2, an 80-column fallback
 * terminal, no colour), except that the help names tools/c/build/gen_movelists where the Python named gen_movelists.py. `--root <dir>` as the first two arguments sets the repo root, which is otherwise the first directory
 * upward from the current one that holds tools/c/CMakeLists.txt. It does not appear in the help.
 *
 * The argument parser is a port of the parts of argparse.ArgumentParser._parse_known_args that these three parsers reach:
 * the pattern of O, A and - per argument, abbreviated long options, `--opt=value`, `-hX`, `--`, the negative-number rule, the
 * required arguments, the choices with difflib's close-match suggestion, and the subparser's unrecognized arguments. The
 * arguments come from the wide command line (CommandLineToArgvW) as UTF-8, as Python's sys.argv does. */
#include <direct.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <shellapi.h>

#include "mismatch_triage.h"
#include "pyjson.h"
#include "util.h"

/* ---- the texts of Python's argparse ---- */

#define PROG "mismatch_triage"

static const char MAIN_USAGE[] = "usage: mismatch_triage [-h] {ledger,rows,gate} ...\n";
static const char MAIN_HELP[] =
    "usage: mismatch_triage [-h] {ledger,rows,gate} ...\n"
    "\n"
    "Triage of the computed-versus-measured mismatches that `tools/c/build/gen_movelists`\n"
    "writes to `docs/movelists/mismatches/`.\n"
    "\n"
    "positional arguments:\n"
    "  {ledger,rows,gate}\n"
    "    ledger            write docs/movelists/mismatch_triage\n"
    "    rows              print the real rows of one bucket: key, computed,\n"
    "                      measured, note\n"
    "    gate              compare a base report with the current one\n"
    "\n"
    "options:\n"
    "  -h, --help          show this help message and exit\n";
static const char LEDGER_USAGE[] = "usage: mismatch_triage ledger [-h]\n";
static const char LEDGER_HELP[] =
    "usage: mismatch_triage ledger [-h]\n"
    "\n"
    "options:\n"
    "  -h, --help  show this help message and exit\n";
#define BUCKET_CHOICES                                                                                                        \
    "{chain,busy,adv-proj,adv-normal,adv-special,proj-spawn,proj-hyper,proj-special,open-hyper,open-special,startup,recovery," \
    "mixed}"
static const char ROWS_USAGE[] =
    "usage: mismatch_triage rows [-h] [--tag {st-1,air,timers}]\n"
    "                            " BUCKET_CHOICES "\n";
static const char ROWS_HELP[] =
    "usage: mismatch_triage rows [-h] [--tag {st-1,air,timers}]\n"
    "                            " BUCKET_CHOICES "\n"
    "\n"
    "positional arguments:\n"
    "  " BUCKET_CHOICES "\n"
    "\n"
    "options:\n"
    "  -h, --help            show this help message and exit\n"
    "  --tag {st-1,air,timers}\n";
static const char GATE_USAGE[] = "usage: mismatch_triage gate [-h] --base BASE [--new NEW] [--allow ALLOW]\n";
static const char GATE_HELP[] =
    "usage: mismatch_triage gate [-h] --base BASE [--new NEW] [--allow ALLOW]\n"
    "\n"
    "options:\n"
    "  -h, --help     show this help message and exit\n"
    "  --base BASE\n"
    "  --new NEW      the report to check (default: the current mismatches/)\n"
    "  --allow ALLOW  comma-separated row keys whose changes are expected\n";

/* ---- the parsers ---- */

typedef enum { K_HELP, K_STORE, K_PARSER } Kind;

typedef struct Parser Parser;

typedef struct {
    const char *opts[2]; /* option strings; none for a positional */
    size_t nopts;
    const char *dest; /* the name of a positional in messages */
    Kind kind;
    const char *const *choices;
    size_t nchoices;
    bool required;
    const char **slot;           /* where a K_STORE or K_PARSER action puts its value */
    const Parser *const *subs;   /* K_PARSER: the parser of each choice */
} Action;

struct Parser {
    const char *prog, *usage, *help;
    const Action *actions;
    size_t nactions;
};

static struct {
    const char *cmd, *bucket, *tag, *base, *new_, *allow;
} ns;

static const char *const CMD_CHOICES[] = {"ledger", "rows", "gate"};

static const Action LEDGER_ACTIONS[] = {
    {{"-h", "--help"}, 2, "help", K_HELP, NULL, 0, false, NULL, NULL},
};
static const Action ROWS_ACTIONS[] = {
    {{"-h", "--help"}, 2, "help", K_HELP, NULL, 0, false, NULL, NULL},
    {{NULL, NULL}, 0, "bucket", K_STORE, mismatch_triage_buckets, MISMATCH_TRIAGE_NBUCKETS, true, &ns.bucket, NULL},
    {{"--tag", NULL}, 1, "tag", K_STORE, mismatch_triage_tags, MISMATCH_TRIAGE_NTAGS, false, &ns.tag, NULL},
};
static const Action GATE_ACTIONS[] = {
    {{"-h", "--help"}, 2, "help", K_HELP, NULL, 0, false, NULL, NULL},
    {{"--base", NULL}, 1, "base", K_STORE, NULL, 0, true, &ns.base, NULL},
    {{"--new", NULL}, 1, "new", K_STORE, NULL, 0, false, &ns.new_, NULL},
    {{"--allow", NULL}, 1, "allow", K_STORE, NULL, 0, false, &ns.allow, NULL},
};
static const Parser LEDGER_PARSER = {PROG " ledger", LEDGER_USAGE, LEDGER_HELP, LEDGER_ACTIONS, 1};
static const Parser ROWS_PARSER = {PROG " rows", ROWS_USAGE, ROWS_HELP, ROWS_ACTIONS, 3};
static const Parser GATE_PARSER = {PROG " gate", GATE_USAGE, GATE_HELP, GATE_ACTIONS, 4};
static const Parser *const SUBS[] = {&LEDGER_PARSER, &ROWS_PARSER, &GATE_PARSER};
static const Action MAIN_ACTIONS[] = {
    {{"-h", "--help"}, 2, "help", K_HELP, NULL, 0, false, NULL, NULL},
    {{NULL, NULL}, 0, "cmd", K_PARSER, CMD_CHOICES, 3, true, &ns.cmd, SUBS},
};
static const Parser MAIN_PARSER = {PROG, MAIN_USAGE, MAIN_HELP, MAIN_ACTIONS, 2};

/* ---- errors ---- */

static void action_name(StrBuf *sb, const Action *a)
{
    if (a->nopts) {
        for (size_t i = 0; i < a->nopts; i++) {
            if (i) sb_putc(sb, '/');
            sb_puts(sb, a->opts[i]);
        }
    } else {
        sb_puts(sb, a->dest);
    }
}

/* parser.error(str(ArgumentError(action, msg))): the usage and "prog: error: ..." on stderr, exit status 2. */
static _Noreturn void arg_error(const Parser *p, const Action *a, const char *msg)
{
    StrBuf sb;
    sb_init(&sb);
    if (a) {
        sb_puts(&sb, "argument ");
        action_name(&sb, a);
        sb_puts(&sb, ": ");
    }
    sb_puts(&sb, msg);
    fflush(stdout);
    fputs(p->usage, stderr);
    fprintf(stderr, "%s: error: %s\n", p->prog, sb.s);
    fflush(stderr);
    exit(2);
}

static void repr_str(StrBuf *sb, const char *s)
{
    mismatch_triage_str_repr_sb(sb, s, strlen(s));
}

/* ---- difflib.get_close_matches(word, choices, 1) ---- */

typedef VEC(uint32_t) CodePoints;

static CodePoints code_points(const char *s)
{
    CodePoints cp = {0};
    size_t n = strlen(s);
    for (size_t i = 0; i < n;) {
        size_t len;
        uint32_t c = mismatch_triage_utf8_decode(s + i, n - i, &len);
        VEC_PUSH(&cp, c);
        i += len;
    }
    return cp;
}

typedef struct {
    size_t i, j, k;
} Block;

typedef struct {
    const uint32_t *a, *b;
    size_t la, lb;
    const bool *popular_b; /* b[j] is a popular element (autojunk), absent from b2j */
} Matcher;

/* SequenceMatcher.find_longest_match with no junk function; b2j holds every element of b except the popular ones. */
static Block find_longest_match(const Matcher *m, size_t alo, size_t ahi, size_t blo, size_t bhi, size_t *j2len, size_t *newj2len)
{
    size_t besti = alo, bestj = blo, bestsize = 0;
    for (size_t j = 0; j <= m->lb; j++) j2len[j] = 0;
    for (size_t i = alo; i < ahi; i++) {
        for (size_t j = 0; j <= m->lb; j++) newj2len[j] = 0;
        for (size_t j = blo; j < bhi; j++) {
            size_t k;
            if (m->b[j] != m->a[i] || m->popular_b[j]) continue;
            k = newj2len[j + 1] = j2len[j] + 1; /* index j + 1 holds j2len[j], index 0 is j2len[-1] */
            if (k > bestsize) {
                besti = i - k + 1;
                bestj = j - k + 1;
                bestsize = k;
            }
        }
        {
            size_t *t = j2len;
            j2len = newj2len;
            newj2len = t;
        }
    }
    while (besti > alo && bestj > blo && m->a[besti - 1] == m->b[bestj - 1]) {
        besti--;
        bestj--;
        bestsize++;
    }
    while (besti + bestsize < ahi && bestj + bestsize < bhi && m->a[besti + bestsize] == m->b[bestj + bestsize]) bestsize++;
    {
        Block r = {besti, bestj, bestsize};
        return r;
    }
}

static int cmp_block(const void *x, const void *y)
{
    const Block *a = x, *b = y;
    if (a->i != b->i) return a->i < b->i ? -1 : 1;
    if (a->j != b->j) return a->j < b->j ? -1 : 1;
    if (a->k != b->k) return a->k < b->k ? -1 : 1;
    return 0;
}

/* SequenceMatcher(None, a, b).ratio() */
static double seq_ratio(const CodePoints *a, const CodePoints *b)
{
    Matcher m = {a->v, b->v, a->n, b->n, NULL};
    bool *popular = util_xcalloc(b->n + 1, sizeof *popular);
    size_t *j2len = util_xmalloc((b->n + 1) * sizeof *j2len), *newj2len = util_xmalloc((b->n + 1) * sizeof *newj2len);
    VEC(Block) blocks = {0};
    size_t matches = 0;
    if (b->n >= 200) { /* autojunk */
        size_t ntest = b->n / 100 + 1;
        for (size_t j = 0; j < b->n; j++) {
            size_t count = 0;
            for (size_t t = 0; t < b->n; t++) count += b->v[t] == b->v[j];
            popular[j] = count > ntest;
        }
    }
    m.popular_b = popular;
    { /* get_matching_blocks: the queue of (alo, ahi, blo, bhi), popped from its end */
        typedef struct {
            size_t alo, ahi, blo, bhi;
        } Range;
        VEC(Range) rq = {0};
        Range r0 = {0, a->n, 0, b->n};
        VEC_PUSH(&rq, r0);
        while (rq.n) {
            Range r = rq.v[--rq.n];
            Block x = find_longest_match(&m, r.alo, r.ahi, r.blo, r.bhi, j2len, newj2len);
            if (x.k) {
                VEC_PUSH(&blocks, x);
                if (r.alo < x.i && r.blo < x.j) {
                    Range s = {r.alo, x.i, r.blo, x.j};
                    VEC_PUSH(&rq, s);
                }
                if (x.i + x.k < r.ahi && x.j + x.k < r.bhi) {
                    Range s = {x.i + x.k, r.ahi, x.j + x.k, r.bhi};
                    VEC_PUSH(&rq, s);
                }
            }
        }
        VEC_FREE(&rq);
    }
    if (blocks.n) qsort(blocks.v, blocks.n, sizeof blocks.v[0], cmp_block);
    for (size_t t = 0; t < blocks.n; t++) matches += blocks.v[t].k; /* merging adjacent blocks keeps the sum */
    VEC_FREE(&blocks);
    free(popular);
    free(j2len);
    free(newj2len);
    if (a->n + b->n == 0) return 1.0;
    return 2.0 * (double)matches / (double)(a->n + b->n);
}

/* The best choice whose ratio is at least 0.6, ties to the greater string, or NULL. */
static const char *close_match(const char *word, const char *const *choices, size_t n)
{
    CodePoints w = code_points(word);
    const char *best = NULL;
    double best_ratio = 0.0;
    for (size_t i = 0; i < n; i++) {
        CodePoints c = code_points(choices[i]);
        double r = seq_ratio(&c, &w);
        VEC_FREE(&c);
        if (r < 0.6) continue;
        if (!best || r > best_ratio || (r == best_ratio && strcmp(choices[i], best) > 0)) {
            best = choices[i];
            best_ratio = r;
        }
    }
    VEC_FREE(&w);
    return best;
}

/* ---- _parse_known_args ---- */

typedef struct {
    int act;          /* index of the action, -1 for none */
    const char *opt;  /* the option string */
    int sep;          /* -1 None, 0 '', 1 '=' */
    char *explicit_arg; /* NULL for None */
} OptTuple;

typedef VEC(OptTuple) OptTuples;

typedef struct {
    const Parser *p;
    char **args;
    size_t n;
    char *pattern;
    OptTuples *tuples; /* per argument, n == 0 for a positional */
    bool *is_opt;
    bool *seen;
    size_t next_positional;
    StrList extras;
    StrList *unrecognized; /* the subparser's extras, which the main parser reports */
} Ctx;

static int find_option(const Parser *p, const char *s)
{
    for (size_t a = 0; a < p->nactions; a++) {
        for (size_t k = 0; k < p->actions[a].nopts; k++) {
            if (!strcmp(p->actions[a].opts[k], s)) return (int)a;
        }
    }
    return -1;
}

static void push_tuple(OptTuples *t, int act, const char *opt, int sep, const char *explicit_arg)
{
    OptTuple x = {act, opt, sep, explicit_arg ? util_xstrdup(explicit_arg) : NULL};
    VEC_PUSH(t, x);
}

/* ^-\d+$|^-\d*\.\d+$ with Python's $ (which also matches before a final \n) and Unicode digits. */
static bool negative_number_like(const char *s)
{
    size_t n = strlen(s), i = 1, digits_before = 0, digits_after = 0;
    if (n && s[n - 1] == '\n') n--;
    if (n < 2 || s[0] != '-') return false;
    while (i < n) {
        size_t len;
        uint32_t c = mismatch_triage_utf8_decode(s + i, n - i, &len);
        if (mismatch_triage_uni_digit(c) < 0) break;
        digits_before++;
        i += len;
    }
    if (i == n) return digits_before > 0;
    if (s[i] != '.') return false;
    i++;
    while (i < n) {
        size_t len;
        uint32_t c = mismatch_triage_utf8_decode(s + i, n - i, &len);
        if (mismatch_triage_uni_digit(c) < 0) return false;
        digits_after++;
        i += len;
    }
    return digits_after > 0;
}

/* _get_option_tuples */
static void get_option_tuples(const Parser *p, const char *s, OptTuples *out)
{
    const char *eq = strchr(s, '=');
    char *prefix = eq ? util_xstrndup(s, (size_t)(eq - s)) : util_xstrdup(s);
    const char *explicit_arg = eq ? eq + 1 : NULL;
    int sep = eq ? 1 : -1;
    if (s[0] == '-' && s[1] == '-') {
        for (size_t a = 0; a < p->nactions; a++) {
            for (size_t k = 0; k < p->actions[a].nopts; k++) {
                if (util_startswith(p->actions[a].opts[k], prefix)) push_tuple(out, (int)a, p->actions[a].opts[k], sep, explicit_arg);
            }
        }
    } else {
        /* s[:2] and s[2:]: the second character may be several bytes, but only an ASCII one can equal an option's */
        size_t l1;
        mismatch_triage_utf8_decode(s + 1, strlen(s + 1), &l1);
        for (size_t a = 0; a < p->nactions; a++) {
            for (size_t k = 0; k < p->actions[a].nopts; k++) {
                const char *o = p->actions[a].opts[k];
                if (strlen(o) == 1 + l1 && !strncmp(o, s, 1 + l1)) push_tuple(out, (int)a, o, 0, s + 1 + l1);
                else if (util_startswith(o, prefix)) push_tuple(out, (int)a, o, sep, explicit_arg);
            }
        }
    }
    free(prefix);
}

/* _parse_optional: false for a positional, else the tuples in out. */
static bool parse_optional(const Parser *p, const char *s, OptTuples *out)
{
    int a;
    if (!s[0] || s[0] != '-') return false;
    a = find_option(p, s);
    if (a >= 0) {
        push_tuple(out, a, p->actions[a].opts[0], -1, NULL);
        /* the option string is the argument itself */
        out->v[out->n - 1].opt = s;
        return true;
    }
    if (!s[1]) return false;
    {
        const char *eq = strchr(s, '=');
        if (eq) {
            char *prefix = util_xstrndup(s, (size_t)(eq - s));
            a = find_option(p, prefix);
            if (a >= 0) {
                for (size_t k = 0; k < p->actions[a].nopts; k++) {
                    if (!strcmp(p->actions[a].opts[k], prefix)) push_tuple(out, a, p->actions[a].opts[k], 1, eq + 1);
                }
                free(prefix);
                return true;
            }
            free(prefix);
        }
    }
    get_option_tuples(p, s, out);
    if (out->n) return true;
    if (negative_number_like(s)) return false;
    if (strchr(s, ' ')) return false;
    push_tuple(out, -1, s, -1, NULL);
    return true;
}

static void parse_known(const Parser *p, char **args, size_t n, StrList *extras_out, StrList *unrecognized);

static void check_value(const Ctx *c, const Action *a, const char *value)
{
    StrBuf msg, choices;
    const char *closest;
    if (!a->choices) return;
    for (size_t i = 0; i < a->nchoices; i++) {
        if (!strcmp(a->choices[i], value)) return;
    }
    sb_init(&msg);
    sb_init(&choices);
    for (size_t i = 0; i < a->nchoices; i++) {
        if (i) sb_puts(&choices, ", ");
        repr_str(&choices, a->choices[i]);
    }
    sb_puts(&msg, "invalid choice: ");
    repr_str(&msg, value);
    closest = close_match(value, a->choices, a->nchoices);
    if (closest) {
        sb_puts(&msg, ", maybe you meant ");
        repr_str(&msg, closest);
        sb_putc(&msg, '?');
    }
    sb_printf(&msg, " (choose from %s)", choices.s);
    arg_error(c->p, a, msg.s);
}

/* take_action: _get_values, then the action. */
static void take_action(Ctx *c, int ai, char **vals, size_t nvals)
{
    const Action *a = &c->p->actions[ai];
    c->seen[ai] = true;
    switch (a->kind) {
    case K_HELP:
        fputs(c->p->help, stdout);
        fflush(stdout);
        exit(0);
    case K_STORE:
        check_value(c, a, vals[0]);
        *a->slot = vals[0];
        return;
    case K_PARSER: {
        size_t k;
        check_value(c, a, vals[0]);
        *a->slot = vals[0];
        for (k = 0; k < a->nchoices; k++) {
            if (!strcmp(a->choices[k], vals[0])) break;
        }
        parse_known(a->subs[k], vals + 1, nvals - 1, c->unrecognized, NULL);
        return;
    }
    }
}

/* _match_argument for an optional: the count of arguments it takes from pat. */
static size_t match_argument(const Ctx *c, int ai, const char *pat)
{
    const Action *a = &c->p->actions[ai];
    if (a->kind == K_HELP) return 0;
    if (pat[0] != 'A') arg_error(c->p, a, "expected one argument");
    return 1;
}

/* The pattern of a positional on pat, or -1: (-*A-*) for a store, (-*A[-AO]*) for the subparsers. */
static long match_positional(const Action *a, const char *pat)
{
    size_t i = 0;
    while (pat[i] == '-') i++;
    if (pat[i] != 'A') return -1;
    i++;
    if (a->kind == K_PARSER) return (long)strlen(pat);
    while (pat[i] == '-') i++;
    return (long)i;
}

static size_t consume_positionals(Ctx *c, size_t start)
{
    const Action *pos = NULL;
    int ai = -1;
    long count;
    char **vals;
    size_t nvals;
    for (size_t a = c->next_positional; a < c->p->nactions; a++) {
        if (!c->p->actions[a].nopts) {
            pos = &c->p->actions[a];
            ai = (int)a;
            break;
        }
    }
    if (!pos) return start;
    count = match_positional(pos, c->pattern + start);
    if (count < 0) return start;
    vals = util_xmalloc(((size_t)count + 1) * sizeof *vals);
    nvals = 0;
    {
        bool removed = false;
        bool strip = pos->kind == K_PARSER ? c->pattern[start] == '-' : memchr(c->pattern + start, '-', (size_t)count) != NULL;
        for (size_t i = start; i < start + (size_t)count; i++) {
            if (strip && !removed && !strcmp(c->args[i], "--")) {
                removed = true;
                continue;
            }
            vals[nvals++] = c->args[i];
        }
    }
    c->next_positional = (size_t)ai + 1;
    take_action(c, ai, vals, nvals);
    free(vals);
    return start + (size_t)count;
}

static size_t utf8_first_len(const char *s)
{
    size_t len;
    mismatch_triage_utf8_decode(s, strlen(s), &len);
    return len;
}

static size_t consume_optional(Ctx *c, size_t start)
{
    OptTuples *t = &c->tuples[start];
    typedef struct {
        int act;
        size_t from, count; /* arguments taken from c->args */
        char *explicit_arg; /* or the one explicit argument */
    } Pending;
    VEC(Pending) pend = {0}; /* growable: -h may be chained any number of times */
    size_t stop = start + 1;
    int act;
    const char *opt;
    int sep;
    char *explicit_arg;
    char *owned = NULL;
    if (t->n > 1) {
        StrBuf msg;
        sb_init(&msg);
        sb_printf(&msg, "ambiguous option: %s could match ", c->args[start]);
        for (size_t i = 0; i < t->n; i++) {
            if (i) sb_puts(&msg, ", ");
            sb_puts(&msg, t->v[i].opt);
        }
        arg_error(c->p, NULL, msg.s);
    }
    act = t->v[0].act;
    opt = t->v[0].opt;
    sep = t->v[0].sep;
    explicit_arg = t->v[0].explicit_arg;
    for (;;) {
        if (act < 0) {
            strlist_push(&c->extras, c->args[start]);
            return start + 1;
        }
        if (explicit_arg) {
            size_t count = match_argument(c, act, "A");
            if (count == 0 && opt[1] != '-' && explicit_arg[0]) {
                char optbuf[8];
                size_t l = utf8_first_len(explicit_arg);
                int next;
                if (sep == 1 || explicit_arg[0] == '-') {
                    StrBuf msg;
                    sb_init(&msg);
                    sb_puts(&msg, "ignored explicit argument ");
                    repr_str(&msg, explicit_arg);
                    arg_error(c->p, &c->p->actions[act], msg.s);
                }
                {
                    Pending x = {act, 0, 0, NULL};
                    VEC_PUSH(&pend, x);
                }
                optbuf[0] = opt[0];
                memcpy(optbuf + 1, explicit_arg, l);
                optbuf[1 + l] = '\0';
                next = find_option(c->p, optbuf);
                if (next >= 0) {
                    char *rest = util_xstrdup(explicit_arg + l);
                    free(owned);
                    owned = rest;
                    act = next;
                    opt = optbuf[1] == 'h' ? "-h" : c->p->actions[next].opts[0];
                    if (!rest[0]) {
                        sep = -1;
                        explicit_arg = NULL;
                    } else if (rest[0] == '=') {
                        sep = 1;
                        explicit_arg = rest + 1;
                    } else {
                        sep = 0;
                        explicit_arg = rest;
                    }
                } else {
                    StrBuf x;
                    sb_init(&x);
                    sb_putc(&x, opt[0]);
                    sb_puts(&x, explicit_arg);
                    strlist_push(&c->extras, x.s);
                    sb_free(&x);
                    stop = start + 1;
                    break;
                }
            } else if (count == 1) {
                Pending x = {act, 0, 0, util_xstrdup(explicit_arg)};
                VEC_PUSH(&pend, x);
                stop = start + 1;
                break;
            } else {
                StrBuf msg;
                sb_init(&msg);
                sb_puts(&msg, "ignored explicit argument ");
                repr_str(&msg, explicit_arg);
                arg_error(c->p, &c->p->actions[act], msg.s);
            }
        } else {
            size_t from = start + 1;
            size_t count = match_argument(c, act, c->pattern + from);
            Pending x = {act, from, count, NULL};
            VEC_PUSH(&pend, x);
            stop = from + count;
            break;
        }
    }
    for (size_t i = 0; i < pend.n; i++) {
        /* an explicit argument is not freed: the action keeps it in ns */
        if (pend.v[i].explicit_arg) {
            char *v[1] = {pend.v[i].explicit_arg};
            take_action(c, pend.v[i].act, v, 1);
        } else {
            take_action(c, pend.v[i].act, c->args + pend.v[i].from, pend.v[i].count);
        }
    }
    VEC_FREE(&pend);
    free(owned);
    return stop;
}

/* parser.parse_known_args(args): the parser's own extras go to extras_out; unrecognized collects a subparser's extras. */
static void parse_known(const Parser *p, char **args, size_t n, StrList *extras_out, StrList *unrecognized)
{
    Ctx c;
    long max_opt = -1;
    size_t start = 0, stop;
    StrList sub_extras = {0};
    memset(&c, 0, sizeof c);
    c.p = p;
    c.args = args;
    c.n = n;
    c.pattern = util_xcalloc(n + 1, 1);
    c.tuples = util_xcalloc(n + 1, sizeof *c.tuples);
    c.is_opt = util_xcalloc(n + 1, sizeof *c.is_opt);
    c.seen = util_xcalloc(p->nactions, sizeof *c.seen);
    c.unrecognized = &sub_extras;
    for (size_t i = 0; i < n; i++) {
        if (!strcmp(args[i], "--")) {
            c.pattern[i] = '-';
            for (size_t k = i + 1; k < n; k++) c.pattern[k] = 'A';
            break;
        }
        if (parse_optional(p, args[i], &c.tuples[i])) {
            c.pattern[i] = 'O';
            c.is_opt[i] = true;
            max_opt = (long)i;
        } else {
            c.pattern[i] = 'A';
        }
    }
    while ((long)start <= max_opt) {
        size_t next = start;
        while ((long)next <= max_opt && !c.is_opt[next]) next++;
        if (start != next) {
            size_t end = consume_positionals(&c, start);
            if (end > start) {
                start = end;
                continue;
            }
            start = end;
        }
        if (!c.is_opt[start]) {
            for (size_t i = start; i < next; i++) strlist_push(&c.extras, args[i]);
            start = next;
        }
        start = consume_optional(&c, start);
    }
    stop = consume_positionals(&c, start);
    for (size_t i = stop; i < n; i++) strlist_push(&c.extras, args[i]);
    {
        StrBuf req;
        bool any = false;
        sb_init(&req);
        for (size_t a = 0; a < p->nactions; a++) {
            if (c.seen[a] || !p->actions[a].required) continue;
            if (any) sb_puts(&req, ", ");
            action_name(&req, &p->actions[a]);
            any = true;
        }
        if (any) {
            StrBuf msg;
            sb_init(&msg);
            sb_printf(&msg, "the following arguments are required: %s", req.s);
            arg_error(p, NULL, msg.s);
        }
        sb_free(&req);
    }
    for (size_t i = 0; i < c.extras.n; i++) strlist_push(extras_out, c.extras.v[i]);
    for (size_t i = 0; i < sub_extras.n; i++) strlist_push(unrecognized ? unrecognized : extras_out, sub_extras.v[i]);
    strlist_free(&sub_extras);
    strlist_free(&c.extras);
    for (size_t i = 0; i <= n; i++) { /* consume_optional copied every explicit argument it kept */
        for (size_t k = 0; k < c.tuples[i].n; k++) free(c.tuples[i].v[k].explicit_arg);
        VEC_FREE(&c.tuples[i]);
    }
    free(c.tuples);
    free(c.pattern);
    free(c.is_opt);
    free(c.seen);
}

/* ---- the program ---- */

/* The first directory upward from the current one that holds tools/c/CMakeLists.txt, or NULL. Copied from reader_dump. */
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

/* _load(path): json.loads(path.read_text(encoding="utf-8")). */
static PyJson *load(const char *path)
{
    size_t len, j = 0;
    unsigned char *buf = util_read_bytes(path, &len);
    char *err = NULL;
    PyJson *v;
    if (!buf) {
        StrBuf sb;
        sb_init(&sb);
        repr_str(&sb, path);
        if (util_file_exists(path)) mismatch_triage_raise("PermissionError", "[Errno 13] Permission denied: %s", sb.s);
        mismatch_triage_raise("FileNotFoundError", "[Errno 2] No such file or directory: %s", sb.s);
    }
    for (size_t i = 0; i < len; i++) { /* read_text's universal newlines */
        if (buf[i] == '\r') {
            buf[j++] = '\n';
            if (i + 1 < len && buf[i + 1] == '\n') i++;
        } else {
            buf[j++] = buf[i];
        }
    }
    v = pyjson_loads((const char *)buf, j, &err);
    free(buf);
    if (!v) {
        if (util_startswith(err, "Number out of int64 range") || util_startswith(err, "Lone surrogate"))
            util_die("mismatch_triage: %s: %s", path, err);
        if (util_startswith(err, "Invalid UTF-8")) mismatch_triage_raise("UnicodeDecodeError", "%s", err);
        if (util_startswith(err, "maximum recursion")) mismatch_triage_raise("RecursionError", "%s", err);
        mismatch_triage_raise("json.decoder.JSONDecodeError", "%s", err);
    }
    return v;
}

static bool is_dir(const char *path)
{
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

/* char_files: the names char_XX<ext> of dir with XX two lower-case hex digits, in id order. */
static StrList char_files(const char *dir, const char *ext)
{
    StrList all, out = {0};
    StrBuf pat;
    sb_init(&pat);
    sb_printf(&pat, "char_??%s", ext);
    all = util_list_dir(dir, pat.s);
    for (size_t i = 0; i < all.n; i++) {
        const char *n = all.v[i];
        bool hex = true;
        for (int k = 5; k < 7; k++) {
            if (!((n[k] >= '0' && n[k] <= '9') || (n[k] >= 'a' && n[k] <= 'f'))) hex = false;
        }
        if (hex && !strncmp(n, "char_", 5) && !strcmp(n + 7, ext)) strlist_push(&out, n);
    }
    strlist_free(&all);
    sb_free(&pat);
    return out;
}

/* load_report(path): a folder's char_XX.json lists joined in id order, or one JSON file. */
static PyJson *load_report(const char *path)
{
    PyJson *out;
    StrList names;
    if (!is_dir(path)) return load(path);
    out = pyjson_new_array();
    names = char_files(path, ".json");
    for (size_t i = 0; i < names.n; i++) {
        char *p = util_path_join(path, names.v[i]);
        PyJson *part = load(p);
        if (pyjson_type(part) != PYJSON_ARRAY) util_die("mismatch_triage: %s is not a list", p);
        for (size_t j = 0; j < pyjson_arr_len(part); j++) pyjson_arr_append(out, pyjson_copy(pyjson_arr_get(part, j)));
        pyjson_free(part);
        free(p);
    }
    strlist_free(&names);
    return out;
}

/* load_causes(path): a folder's char_XX.json objects merged in id order, one JSON file, or {} when missing. */
static PyJson *load_causes(const char *path)
{
    PyJson *out;
    StrList names;
    if (!is_dir(path)) return util_file_exists(path) ? load(path) : pyjson_new_object();
    out = pyjson_new_object();
    names = char_files(path, ".json");
    for (size_t i = 0; i < names.n; i++) {
        char *p = util_path_join(path, names.v[i]);
        PyJson *part = load(p);
        if (pyjson_type(part) != PYJSON_OBJECT) util_die("mismatch_triage: %s is not an object", p);
        for (size_t j = 0; j < pyjson_obj_len(part); j++)
            pyjson_obj_set_n(out, pyjson_obj_key(part, j), pyjson_obj_keylen(part, j), pyjson_copy(pyjson_obj_val(part, j)));
        pyjson_free(part);
        free(p);
    }
    strlist_free(&names);
    return out;
}

/* Path(s) as open() then sees it: "" is ".", and trailing separators go. */
static char *as_path(const char *s)
{
    size_t n = strlen(s);
    if (!n) return util_xstrdup(".");
    while (n > 1 && (s[n - 1] == '/' || s[n - 1] == '\\') && !(n == 3 && s[1] == ':')) n--;
    return util_xstrndup(s, n);
}

/* k.strip() for str.strip()'s Unicode whitespace. */
static char *py_strip(const char *s)
{
    size_t n = strlen(s), b = 0, e = n;
    while (b < n) {
        size_t len;
        uint32_t c = mismatch_triage_utf8_decode(s + b, n - b, &len);
        if (!mismatch_triage_uni_isspace(c)) break;
        b += len;
    }
    while (e > b) {
        size_t k = e - 1, len;
        uint32_t c;
        while (k > b && ((unsigned char)s[k] & 0xc0) == 0x80) k--;
        c = mismatch_triage_utf8_decode(s + k, e - k, &len);
        if (k + len != e) {
            k = e - 1; /* not a whole character: a single byte */
            c = (unsigned char)s[k];
        }
        if (!mismatch_triage_uni_isspace(c)) break;
        e = k;
    }
    return util_xstrndup(s + b, e - b);
}

static char **utf8_argv(int *argc)
{
    int n = 0;
    LPWSTR *w = CommandLineToArgvW(GetCommandLineW(), &n);
    char **out;
    if (!w) util_die("mismatch_triage: cannot read the command line");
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

static _Noreturn void cannot_write(const char *path)
{
    StrBuf sb;
    sb_init(&sb);
    repr_str(&sb, path);
    mismatch_triage_raise("OSError", "cannot write %s", sb.s);
}

static int cmd_ledger(const char *root)
{
    char *report = util_path_join(root, "docs/movelists/mismatches");
    char *causes_path = util_path_join(root, "docs/movelists/mismatch_causes");
    char *ledger_dir = util_path_join(root, "docs/movelists/mismatch_triage");
    PyJson *entries = load_report(report);
    PyJson *causes = load_causes(causes_path);
    MismatchTriageFiles files = mismatch_triage_ledger(entries, causes);
    MismatchTriageRows rows;
    StrList old;
    size_t explained = 0;
    if (!util_mkdirs(ledger_dir)) cannot_write(ledger_dir);
    old = char_files(ledger_dir, ".md"); /* write_ledger: a character file the ledger no longer has goes */
    for (size_t i = 0; i < old.n; i++) {
        bool kept = false;
        for (size_t j = 0; j < files.names.n; j++) {
            if (!strcmp(old.v[i], files.names.v[j])) kept = true;
        }
        if (!kept) {
            char *p = util_path_join(ledger_dir, old.v[i]);
            if (remove(p) != 0) cannot_write(p);
            free(p);
        }
    }
    strlist_free(&old);
    for (size_t i = 0; i < files.names.n; i++) {
        char *p = util_path_join(ledger_dir, files.names.v[i]);
        if (!util_write_bytes(p, files.texts.v[i], strlen(files.texts.v[i]))) cannot_write(p);
        free(p);
    }
    rows = mismatch_triage_real_rows(entries);
    for (size_t i = 0; i < rows.n; i++) {
        char *key = mismatch_triage_row_key(rows.v[i]);
        if (pyjson_obj_get(causes, key)) explained++;
        free(key);
    }
    printf("%zu real row(s), %zu explained: docs/movelists/mismatch_triage\n", rows.n, explained);
    VEC_FREE(&rows);
    mismatch_triage_files_free(&files);
    pyjson_free(entries);
    pyjson_free(causes);
    free(report);
    free(causes_path);
    free(ledger_dir);
    return 0;
}

static int cmd_rows(const char *root)
{
    char *report = util_path_join(root, "docs/movelists/mismatches");
    PyJson *entries = load_report(report);
    MismatchTriageRows rows = mismatch_triage_real_rows(entries);
    for (size_t i = 0; i < rows.n; i++) {
        const PyJson *e = rows.v[i];
        char *key, *comp, *meas;
        const PyJson *note;
        if (strcmp(mismatch_triage_bucket_of(e), ns.bucket)) continue;
        if (ns.tag) {
            size_t t;
            for (t = 0; t < MISMATCH_TRIAGE_NTAGS; t++) {
                if (!strcmp(mismatch_triage_tags[t], ns.tag)) break;
            }
            if (!(mismatch_triage_tags_of(e) & (1u << t))) continue;
        }
        key = mismatch_triage_row_key(e);
        comp = mismatch_triage_fmt_values(pyjson_obj_get(e, "computed"));
        meas = mismatch_triage_fmt_values(pyjson_obj_get(e, "measured"));
        note = pyjson_obj_get(e, "note");
        if (mismatch_triage_truthy(note) && pyjson_type(note) != PYJSON_STRING)
            mismatch_triage_raise("TypeError", "sequence item 3: expected str instance, %s found",
                                  pyjson_type(note) == PYJSON_ARRAY ? "list" : pyjson_type(note) == PYJSON_OBJECT ? "dict"
                                                                           : pyjson_type(note) == PYJSON_BOOL   ? "bool"
                                                                           : pyjson_type(note) == PYJSON_INT    ? "int"
                                                                                                                : "float");
        {
            StrBuf line;
            sb_init(&line);
            sb_printf(&line, "%s\t%s\t%s\t", key, comp, meas);
            if (mismatch_triage_truthy(note)) mismatch_triage_str_sb(&line, note);
            sb_putc(&line, '\n');
            fputs(line.s, stdout);
            sb_free(&line);
        }
        free(key);
        free(comp);
        free(meas);
    }
    VEC_FREE(&rows);
    pyjson_free(entries);
    free(report);
    return 0;
}

static int cmd_gate(const char *root)
{
    StrList allow = {0}, parts, problems;
    char *report = util_path_join(root, "docs/movelists/mismatches");
    char *base_path = as_path(ns.base);
    char *new_path = ns.new_ ? as_path(ns.new_) : util_xstrdup(report);
    PyJson *base, *new_;
    parts = util_py_split(ns.allow ? ns.allow : "", ",");
    for (size_t i = 0; i < parts.n; i++) {
        char *k = py_strip(parts.v[i]);
        if (k[0]) strlist_push(&allow, k);
        free(k);
    }
    strlist_free(&parts);
    base = load_report(base_path);
    new_ = load_report(new_path);
    problems = mismatch_triage_gate(base, new_, &allow);
    for (size_t i = 0; i < problems.n; i++) printf("%s\n", problems.v[i]);
    fflush(stdout);
    fprintf(stderr, "gate: %zu problem(s)\n", problems.n);
    {
        int rc = problems.n ? 1 : 0;
        strlist_free(&problems);
        strlist_free(&allow);
        pyjson_free(base);
        pyjson_free(new_);
        free(report);
        free(base_path);
        free(new_path);
        return rc;
    }
}

int main(int argc, char **argv)
{
    char **args = utf8_argv(&argc);
    char *root_found = NULL;
    const char *root;
    int first = 1, rc;
    StrList extras = {0};
    (void)argv;
    if (argc >= 3 && !strcmp(args[1], "--root")) {
        root = args[2];
        first = 3;
    } else {
        root_found = find_root();
        if (!root_found) util_die("no --root given and no tools/c/CMakeLists.txt above the current directory");
        root = root_found;
    }
    ns.allow = "";
    parse_known(&MAIN_PARSER, args + first, (size_t)(argc - first), &extras, NULL);
    if (extras.n) {
        char *joined = strlist_join(&extras, " ");
        StrBuf msg;
        sb_init(&msg);
        sb_printf(&msg, "unrecognized arguments: %s", joined);
        arg_error(&MAIN_PARSER, NULL, msg.s);
    }
    if (!strcmp(ns.cmd, "ledger")) rc = cmd_ledger(root);
    else if (!strcmp(ns.cmd, "rows")) rc = cmd_rows(root);
    else rc = cmd_gate(root);
    free(root_found);
    return rc;
}
