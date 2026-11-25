/* Tests of pyre. The expected values come from running Python 3's re (3.15.2), not from memory: cases[] holds, for each
 * pattern and subject, what Python's search, match, fullmatch, finditer, findall, split and sub(r"<\g<0>>") return, in the
 * text formats below. The API checks after it (pos and endpos, named groups, templates, callbacks, escape, errors) were
 * checked against Python the same way. */
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include "pyre.h"
#include "test.h"
#include "util.h"

void suite_pyre(void);

/* ---- helpers ---- */

static jmp_buf die_jmp;

static void on_die(const char *msg)
{
    (void)msg;
    longjmp(die_jmp, 1);
}

/* Evaluate expr and check that it calls util_die. */
#define DIES(expr)                                             \
    do {                                                       \
        volatile int died_ = 0;                                \
        util_die_hook = on_die;                                \
        if (setjmp(die_jmp) == 0) {                            \
            (void)(expr);                                      \
        } else {                                               \
            died_ = 1;                                         \
        }                                                      \
        util_die_hook = NULL;                                  \
        test_check(__FILE__, __LINE__, died_, "dies: " #expr); \
    } while (0)

/* The spans of a match as "a,b a,b ..." (group 0 first, -1,-1 for a group that did not take part), "-" for no match.
 * Frees the match. */
static char *spans_text(PyReMatch *m)
{
    StrBuf sb;
    sb_init(&sb);
    if (!m) {
        sb_putc(&sb, '-');
    } else {
        for (int g = 0; g <= m->ngroups; g++) {
            if (g) sb_putc(&sb, ' ');
            sb_printf(&sb, "%d,%d", (int)m->span[2 * g], (int)m->span[2 * g + 1]);
        }
        pyre_match_free(m);
    }
    return sb_take(&sb);
}

/* Strings as "<len>:<text>" joined by commas, "N" for NULL. */
static void put_str(StrBuf *sb, const char *s)
{
    if (!s) sb_putc(sb, 'N');
    else sb_printf(sb, "%zu:%s", strlen(s), s);
}

static char *finditer_text(PyRe *re, const char *s, size_t pos, size_t endpos)
{
    StrBuf sb;
    PyReIter *it = pyre_finditer(re, s, pos, endpos);
    PyReMatch *m;
    int first = 1;
    sb_init(&sb);
    while ((m = pyre_iter_next(it)) != NULL) {
        char *t = spans_text(m);
        if (!first) sb_putc(&sb, ';');
        sb_puts(&sb, t);
        free(t);
        first = 0;
    }
    pyre_iter_free(it);
    return sb_take(&sb);
}

static char *findall_text(PyRe *re, const char *s)
{
    StrBuf sb;
    PyReFindall r = pyre_findall(re, s, 0, PYRE_END);
    sb_init(&sb);
    for (size_t i = 0; i < r.n; i++) {
        if (i) sb_putc(&sb, ';');
        for (int k = 0; k < r.width; k++) {
            if (k) sb_putc(&sb, ',');
            put_str(&sb, r.v[i * (size_t)r.width + (size_t)k]);
        }
    }
    pyre_findall_free(&r);
    return sb_take(&sb);
}

static char *split_text(PyRe *re, const char *s, size_t maxsplit)
{
    StrBuf sb;
    PyReSplit r = pyre_split(re, s, maxsplit);
    sb_init(&sb);
    for (size_t i = 0; i < r.n; i++) {
        if (i) sb_putc(&sb, ',');
        put_str(&sb, r.v[i]);
    }
    pyre_split_free(&r);
    return sb_take(&sb);
}

static char *sub_text(PyRe *re, const char *s)
{
    StrBuf sb;
    size_t n = 0;
    char *r = pyre_subn(re, "<\\g<0>>", s, 0, &n);
    sb_init(&sb);
    sb_printf(&sb, "%zu:%s", n, r);
    free(r);
    return sb_take(&sb);
}

/* Check a malloc'ed string against the expected one and free it. */
static void check_free(const char *file, int line, char *got, const char *want, const char *label)
{
    char what[700];
    int ok = strcmp(got, want) == 0;
    snprintf(what, sizeof what, "%s: got \"%.120s\" want \"%.120s\"", label, got, want);
    test_check(file, line, ok, what);
    free(got);
}
#define CHECK_FREE(got, want) check_free(__FILE__, __LINE__, (got), (want), #got)

/* ---- the case table ---- */

typedef struct {
    const char *pat;
    int flags;
    const char *subject;
    const char *search, *match, *fullmatch, *finditer, *findall, *split, *sub;
} Case;

static const Case cases[] = {
    {"\\bfoo\\b", 0, "a foo b", "2,5", "-", "-", "2,5", "3:foo", "2:a ,2: b", "1:a <foo> b"},
    {"\\bfoo\\b", 0, "afoo", "-", "-", "-", "", "", "4:afoo", "0:afoo"},
    {"(\\w+)\\s*=\\s*(\\d+);", 0, "x = 12;", "0,7 0,1 4,6", "0,7 0,1 4,6", "0,7 0,1 4,6", "0,7 0,1 4,6", "1:x,2:12", "0:,1:x,2:12,0:", "1:<x = 12;>"},
    {"#define\\s+(NML_\\w+)\\s+(0x[0-9a-fA-F]+|\\d+)\\b", 0, "#define NML_A 0x1f ", "0,18 8,13 14,18", "0,18 8,13 14,18", "-", "0,18 8,13 14,18", "5:NML_A,4:0x1f", "0:,5:NML_A,4:0x1f,1: ", "1:<#define NML_A 0x1f> "},
    {"[^;{}]+", 0, "ab;cd{ef}", "0,2", "0,2", "-", "0,2;3,5;6,8", "2:ab;2:cd;2:ef", "0:,1:;,1:{,1:}", "3:<ab>;<cd>{<ef>}"},
    {"[\\w.]+", 0, "a.b_c d", "0,5", "0,5", "-", "0,5;6,7", "5:a.b_c;1:d", "0:,1: ,0:", "2:<a.b_c> <d>"},
    {"[A-Za-z_][\\w.]*", 0, "9 pl_w.spd", "2,10", "-", "-", "2,10", "8:pl_w.spd", "2:9 ,0:", "1:9 <pl_w.spd>"},
    {"\\d+", 0, "ab 123 45", "3,6", "-", "-", "3,6;7,9", "3:123;2:45", "3:ab ,1: ,0:", "2:ab <123> <45>"},
    {"\\W+", 0, "a-b_c", "1,2", "-", "-", "1,2", "1:-", "1:a,3:b_c", "1:a<->b_c"},
    {"\\Bb", 0, "ab b", "1,2", "-", "-", "1,2", "1:b", "1:a,2: b", "1:a<b> b"},
    {"[\\]a]+", 0, "x]a]y", "1,4", "-", "-", "1,4", "3:]a]", "1:x,1:y", "1:x<]a]>y"},
    {"[^\\n]*", 0, "ab\ncd", "0,2", "0,2", "-", "0,2;2,2;3,5;5,5", "2:ab;0:;2:cd;0:", "0:,0:,1:\n,0:,0:", "4:<ab><>\n<cd><>"},
    {"[\\t ]*#", 0, " \t#x", "0,3", "0,3", "-", "0,3", "3: \t#", "0:,1:x", "1:< \t#>x"},
    {"a\\.b|c\\(d\\)|e\\[f\\]|g\\\\h|i\\-j|k\\ l|m\\\"n", 0, "a.b c(d) e[f] g\\h i-j k l m\"n", "0,3", "0,3", "-", "0,3;4,8;9,13;14,17;18,21;22,25;26,29", "3:a.b;4:c(d);4:e[f];3:g\\h;3:i-j;3:k l;3:m\"n", "0:,1: ,1: ,1: ,1: ,1: ,1: ,0:", "7:<a.b> <c(d)> <e[f]> <g\\h> <i-j> <k l> <m\"n>"},
    {"a.c", 0, "a\nc", "-", "-", "-", "", "", "3:a\nc", "0:a\nc"},
    {"a.c", PYRE_S, "a\nc", "0,3", "0,3", "0,3", "0,3", "3:a\nc", "0:,0:", "1:<a\nc>"},
    {"a.c", 0, "a\rc", "0,3", "0,3", "0,3", "0,3", "3:a\rc", "0:,0:", "1:<a\rc>"},
    {"a.*c", 0, "a b\nc c", "-", "-", "-", "", "", "7:a b\nc c", "0:a b\nc c"},
    {"^abc$", 0, "abc", "0,3", "0,3", "0,3", "0,3", "3:abc", "0:,0:", "1:<abc>"},
    {"^abc$", 0, "abc\n", "0,3", "0,3", "-", "0,3", "3:abc", "0:,1:\n", "1:<abc>\n"},
    {"^abc$", 0, "abc\n\n", "-", "-", "-", "", "", "5:abc\n\n", "0:abc\n\n"},
    {"^abc$", PYRE_M, "x\nabc\ny", "2,5", "-", "-", "2,5", "3:abc", "2:x\n,2:\ny", "1:x\n<abc>\ny"},
    {"^", PYRE_M, "a\nb\n", "0,0", "0,0", "-", "0,0;2,2;4,4", "0:;0:;0:", "0:,2:a\n,2:b\n,0:", "3:<>a\n<>b\n<>"},
    {"^", 0, "a\nb\n", "0,0", "0,0", "-", "0,0", "0:", "0:,4:a\nb\n", "1:<>a\nb\n"},
    {"$", 0, "a\n", "1,1", "-", "-", "1,1;2,2", "0:;0:", "1:a,1:\n,0:", "2:a<>\n<>"},
    {"$", PYRE_M, "a\nb\n", "1,1", "-", "-", "1,1;3,3;4,4", "0:;0:;0:", "1:a,2:\nb,1:\n,0:", "3:a<>\nb<>\n<>"},
    {"^$", PYRE_M, "a\n\nb", "2,2", "-", "-", "2,2", "0:", "2:a\n,2:\nb", "1:a\n<>\nb"},
    {"(?m)^a$", 0, "b\na\nc", "2,3", "-", "-", "2,3", "1:a", "2:b\n,2:\nc", "1:b\n<a>\nc"},
    {"^\\s*#\\s*define", 0, "  # define X", "0,10", "0,10", "-", "0,10", "10:  # define", "0:,2: X", "1:<  # define> X"},
    {"b\\Z", 0, "ab\n", "-", "-", "-", "", "", "3:ab\n", "0:ab\n"},
    {"b\\Z", 0, "ab", "1,2", "-", "-", "1,2", "1:b", "1:a,0:", "1:a<b>"},
    {"\\Z", 0, "ab\n", "3,3", "-", "-", "3,3", "0:", "3:ab\n,0:", "1:ab\n<>"},
    {"b$", 0, "ab\n", "1,2", "-", "-", "1,2", "1:b", "1:a,1:\n", "1:a<b>\n"},
    {"\\A\\s*a", 0, "  a", "0,3", "0,3", "0,3", "0,3", "3:  a", "0:,0:", "1:<  a>"},
    {"\\s+", 0, "a\034b", "1,2", "-", "-", "1,2", "1:\034", "1:a,1:b", "1:a<\034>b"},
    {"\\S+", 0, "a\034b c", "0,1", "0,1", "-", "0,1;2,3;4,5", "1:a;1:b;1:c", "0:,1:\034,1: ,0:", "3:<a>\034<b> <c>"},
    {"[\\s,]+", 0, "a \035,b", "1,4", "-", "-", "1,4", "3: \035,", "1:a,1:b", "1:a< \035,>b"},
    {"\\s", 0, "\013", "0,1", "0,1", "0,1", "0,1", "1:\013", "0:,0:", "1:<\013>"},
    {"\\s*", 0, "\014\n\r x", "0,4", "0,4", "-", "0,4;4,4;5,5", "4:\014\n\r ;0:;0:", "0:,0:,1:x,0:", "3:<\014\n\r ><>x<>"},
    {"a\\s+b", 0, "a\037\036b", "0,4", "0,4", "0,4", "0,4", "4:a\037\036b", "0:,0:", "1:<a\037\036b>"},
    {"a{,2}", 0, "aaaa", "0,2", "0,2", "-", "0,2;2,4;4,4", "2:aa;2:aa;0:", "0:,0:,0:,0:", "3:<aa><aa><>"},
    {"a{2,}", 0, "a aa aaa", "2,4", "-", "-", "2,4;5,8", "2:aa;3:aaa", "2:a ,1: ,0:", "2:a <aa> <aaa>"},
    {"a{2,3}?", 0, "aaaa", "0,2", "0,2", "-", "0,2;2,4", "2:aa;2:aa", "0:,0:,0:", "2:<aa><aa>"},
    {"a{2}", 0, "aaaaa", "0,2", "0,2", "-", "0,2;2,4", "2:aa;2:aa", "0:,0:,1:a", "2:<aa><aa>a"},
    {"a{,2}b", 0, "aaab", "1,4", "-", "-", "1,4", "3:aab", "1:a,0:", "1:a<aab>"},
    {"a{", 0, "a{", "0,2", "0,2", "0,2", "0,2", "2:a{", "0:,0:", "1:<a{>"},
    {"a{x}", 0, "a{x}", "0,4", "0,4", "0,4", "0,4", "4:a{x}", "0:,0:", "1:<a{x}>"},
    {"<.+?>", 0, "<a><b>", "0,3", "0,3", "0,6", "0,3;3,6", "3:<a>;3:<b>", "0:,0:,0:", "2:<<a>><<b>>"},
    {"<.+>", 0, "<a><b>", "0,6", "0,6", "0,6", "0,6", "6:<a><b>", "0:,0:", "1:<<a><b>>"},
    {"\\(.*?\\)", 0, "f(a)(b)", "1,4", "-", "-", "1,4;4,7", "3:(a);3:(b)", "1:f,0:,0:", "2:f<(a)><(b)>"},
    {"(?:ab)+", 0, "ababab", "0,6", "0,6", "0,6", "0,6", "6:ababab", "0:,0:", "1:<ababab>"},
    {"(?:a|ab)(?:c|bcd)", 0, "abcd", "0,4", "0,4", "0,4", "0,4", "4:abcd", "0:,0:", "1:<abcd>"},
    {"a?", 0, "ba", "0,0", "0,0", "-", "0,0;1,2;2,2", "0:;1:a;0:", "0:,1:b,0:,0:", "3:<>b<a><>"},
    {"(?<=a)b", 0, "ab cb", "1,2", "-", "-", "1,2", "1:b", "1:a,3: cb", "1:a<b> cb"},
    {"(?<!a)b", 0, "ab cb", "4,5", "-", "-", "4,5", "1:b", "4:ab c,0:", "1:ab c<b>"},
    {"a(?=b)", 0, "ac ab", "3,4", "-", "-", "3,4", "1:a", "3:ac ,1:b", "1:ac <a>b"},
    {"a(?!b)", 0, "ab ac", "3,4", "-", "-", "3,4", "1:a", "3:ab ,1:c", "1:ab <a>c"},
    {"(?<![\\w>.])x", 0, "a.x >x x", "7,8", "-", "-", "7,8", "1:x", "7:a.x >x ,0:", "1:a.x >x <x>"},
    {"x(?=(\\+\\+|--))", 0, "x++", "0,1 1,3", "0,1 1,3", "-", "0,1 1,3", "2:++", "0:,2:++,2:++", "1:<x>++"},
    {"(?:case\\s+(\\w+)\\s*:)(.*?)(?=\\bcase\\s|\\bdefault\\s*:|\\Z)", 0, "case A: x; case B: y;", "0,11 5,6 7,11", "0,11 5,6 7,11", "0,21 5,6 7,21", "0,11 5,6 7,11;11,21 16,17 18,21", "1:A,4: x; ;1:B,3: y;", "0:,1:A,4: x; ,0:,1:B,3: y;,0:", "2:<case A: x; ><case B: y;>"},
    {"(?ms)^\\w[^\\n]*\\bf\\([^\\n]+\\)\\n\\{(.*?)^\\}", 0, "void f(int a)\n{\n  x;\n}\n", "0,22 15,21", "0,22 15,21", "-", "0,22 15,21", "6:\n  x;\n", "0:,6:\n  x;\n,1:\n", "1:<void f(int a)\n{\n  x;\n}>\n"},
    {"(?P<x>a)(?P<y>b)?", 0, "ac", "0,1 0,1 -1,-1", "0,1 0,1 -1,-1", "-", "0,1 0,1 -1,-1", "1:a,0:", "0:,1:a,N,1:c", "1:<a>c"},
    {"(a)|(b)", 0, "b", "0,1 -1,-1 0,1", "0,1 -1,-1 0,1", "0,1 -1,-1 0,1", "0,1 -1,-1 0,1", "0:,1:b", "0:,N,1:b,0:", "1:<b>"},
    {"(a)*", 0, "aaa", "0,3 2,3", "0,3 2,3", "0,3 2,3", "0,3 2,3;3,3 -1,-1", "1:a;0:", "0:,1:a,0:,N,0:", "2:<aaa><>"},
    {"(a)?b", 0, "b", "0,1 -1,-1", "0,1 -1,-1", "0,1 -1,-1", "0,1 -1,-1", "0:", "0:,N,0:", "1:<b>"},
    {"((a)|(b))+", 0, "ab", "0,2 1,2 0,1 1,2", "0,2 1,2 0,1 1,2", "0,2 1,2 0,1 1,2", "0,2 1,2 0,1 1,2", "1:b,1:a,1:b", "0:,1:b,1:a,1:b,0:", "1:<ab>"},
    {"(a)(b)?(c)", 0, "ac", "0,2 0,1 -1,-1 1,2", "0,2 0,1 -1,-1 1,2", "0,2 0,1 -1,-1 1,2", "0,2 0,1 -1,-1 1,2", "1:a,0:,1:c", "0:,1:a,N,1:c,0:", "1:<ac>"},
    {"(?P<q>['\\\"]).*?(?P=q)", 0, "x 'a' y", "2,5 2,3", "-", "-", "2,5 2,3", "1:'", "2:x ,1:',2: y", "1:x <'a'> y"},
    {"(a)\\1", 0, "aa", "0,2 0,1", "0,2 0,1", "0,2 0,1", "0,2 0,1", "1:a", "0:,1:a,0:", "1:<aa>"},
    {"(\\w+)\\((\\w*)\\)", 0, "f(x) g()", "0,4 0,1 2,3", "0,4 0,1 2,3", "-", "0,4 0,1 2,3;5,8 5,6 7,7", "1:f,1:x;1:g,0:", "0:,1:f,1:x,1: ,1:g,0:,0:", "2:<f(x)> <g()>"},
    {"abc", PYRE_I, "xABCx", "1,4", "-", "-", "1,4", "3:ABC", "1:x,1:x", "1:x<ABC>x"},
    {"[a-c]+", PYRE_I, "xABCx", "1,4", "-", "-", "1,4", "3:ABC", "1:x,1:x", "1:x<ABC>x"},
    {"k", PYRE_I, "K", "0,1", "0,1", "0,1", "0,1", "1:K", "0:,0:", "1:<K>"},
    {"(?i)abc", 0, "ABC", "0,3", "0,3", "0,3", "0,3", "3:ABC", "0:,0:", "1:<ABC>"},
    {"(?is)a.b", 0, "A\nB", "0,3", "0,3", "0,3", "0,3", "3:A\nB", "0:,0:", "1:<A\nB>"},
    {"x*", 0, "abxd", "0,0", "0,0", "-", "0,0;1,1;2,3;3,3;4,4", "0:;0:;1:x;0:;0:", "0:,1:a,1:b,0:,1:d,0:", "5:<>a<>b<x><>d<>"},
    {"", 0, "ab", "0,0", "0,0", "-", "0,0;1,1;2,2", "0:;0:;0:", "0:,1:a,1:b,0:", "3:<>a<>b<>"},
    {"", 0, "", "0,0", "0,0", "0,0", "0,0", "0:", "0:,0:", "1:<>"},
    {"\\b", 0, "a b", "0,0", "0,0", "-", "0,0;1,1;2,2;3,3", "0:;0:;0:;0:", "0:,1:a,1: ,1:b,0:", "4:<>a<> <>b<>"},
    {"^|$", 0, "a\n", "0,0", "0,0", "-", "0,0;1,1;2,2", "0:;0:;0:", "0:,1:a,1:\n,0:", "3:<>a<>\n<>"},
    {"a|", 0, "ba", "0,0", "0,0", "-", "0,0;1,2;2,2", "0:;1:a;0:", "0:,1:b,0:,0:", "3:<>b<a><>"},
    {"(?=a)", 0, "aa", "0,0", "0,0", "-", "0,0;1,1", "0:;0:", "0:,1:a,1:a", "2:<>a<>a"},
    {"\\w*", 0, "ab cd", "0,2", "0,2", "-", "0,2;2,2;3,5;5,5", "2:ab;0:;2:cd;0:", "0:,0:,1: ,0:,0:", "4:<ab><> <cd><>"},
    {"\\v", 0, "a\013b", "1,2", "-", "-", "1,2", "1:\013", "1:a,1:b", "1:a<\013>b"},
    {"\\v", 0, "a\nb", "-", "-", "-", "", "", "3:a\nb", "0:a\nb"},
    {"[\\v]", 0, "a\013b", "1,2", "-", "-", "1,2", "1:\013", "1:a,1:b", "1:a<\013>b"},
    {"[[:alpha:]]", 0, "a:", "-", "-", "-", "", "", "2:a:", "0:a:"},
    {"[[]", 0, "a[b", "1,2", "-", "-", "1,2", "1:[", "1:a,1:b", "1:a<[>b"},
    {"[]a]", 0, "x]a", "1,2", "-", "-", "1,2;2,3", "1:];1:a", "1:x,0:,0:", "2:x<]><a>"},
    {"[^]a]", 0, "]ab", "2,3", "-", "-", "2,3", "1:b", "2:]a,0:", "1:]a<b>"},
    {"A", 0, "A", "0,1", "0,1", "0,1", "0,1", "1:A", "0:,0:", "1:<A>"},
    {"[A-C]+", 0, "xABCD", "1,4", "-", "-", "1,4", "3:ABC", "1:x,1:D", "1:x<ABC>D"},
    {"\\x41\\x1c", 0, "A\034", "0,2", "0,2", "0,2", "0,2", "2:A\034", "0:,0:", "1:<A\034>"},
    {"\\012", 0, "a\nb", "1,2", "-", "-", "1,2", "1:\n", "1:a,1:b", "1:a<\n>b"},
    {"pl_w->(?P<f>spd\\.x|spd\\.y|acc\\.x|acc\\.y|timer0)\\s*=\\s*(?P<rhs>[^;{}]+?)\\s*;", 0, "pl_w->spd.x = DOT_X(1.5f) ;", "0,27 6,11 14,25", "0,27 6,11 14,25", "0,27 6,11 14,25", "0,27 6,11 14,25", "5:spd.x,11:DOT_X(1.5f)", "0:,5:spd.x,11:DOT_X(1.5f),0:", "1:<pl_w->spd.x = DOT_X(1.5f) ;>"},
    {"\\b(\\w+)\\s*->\\s*cg_(type|prm)\\b", 0, "if (me->cg_type < 0) me -> cg_prm", "4,15 4,6 11,15", "-", "-", "4,15 4,6 11,15;21,33 21,23 30,33", "2:me,4:type;2:me,3:prm", "4:if (,2:me,4:type,6: < 0) ,2:me,3:prm,0:", "2:if (<me->cg_type> < 0) <me -> cg_prm>"},
    {"(?:\\+\\+|--)\\s*(?:\\w+\\s*->\\s*)?hit_flag\\b|\\bhit_flag\\s*(?:\\+\\+|--|(?:<<|>>|[-+*/%&|^])=)", 0, "++pl_w->hit_flag; hit_flag |= 2;", "0,16", "0,16", "-", "0,16;18,29", "16:++pl_w->hit_flag;11:hit_flag |=", "0:,2:; ,3: 2;", "2:<++pl_w->hit_flag>; <hit_flag |=> 2;"},
    {"^[ \\t]*#[ \\t]*define[ \\t]+pl00_sp_hado\\b", PYRE_M, "int x;\n  # define pl00_sp_hado 3\n", "7,30", "-", "-", "7,30", "23:  # define pl00_sp_hado", "7:int x;\n,3: 3\n", "1:int x;\n<  # define pl00_sp_hado> 3\n"},
    {"\\s+$", 0, "abc   \n", "3,7", "-", "-", "3,7", "4:   \n", "3:abc,0:", "1:abc<   \n>"},
    {"\\s+$", PYRE_M, "ab  \ncd \n", "2,4", "-", "-", "2,4;7,9", "2:  ;2: \n", "2:ab,3:\ncd,0:", "2:ab<  >\ncd< \n>"},
};

static void run_cases(void)
{
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const Case *c = &cases[i];
        char *err = NULL;
        char label[300];
        PyRe *re = pyre_compile(c->pat, c->flags, &err);
        if (!re) {
            snprintf(label, sizeof label, "case %zu /%s/ does not compile: %s", i, c->pat, err ? err : "?");
            test_check(__FILE__, __LINE__, 0, label);
            free(err);
            continue;
        }
        snprintf(label, sizeof label, "case %zu /%s/ search", i, c->pat);
        check_free(__FILE__, __LINE__, spans_text(pyre_search(re, c->subject, 0, PYRE_END)), c->search, label);
        snprintf(label, sizeof label, "case %zu /%s/ match", i, c->pat);
        check_free(__FILE__, __LINE__, spans_text(pyre_match(re, c->subject, 0, PYRE_END)), c->match, label);
        snprintf(label, sizeof label, "case %zu /%s/ fullmatch", i, c->pat);
        check_free(__FILE__, __LINE__, spans_text(pyre_fullmatch(re, c->subject, 0, PYRE_END)), c->fullmatch, label);
        snprintf(label, sizeof label, "case %zu /%s/ finditer", i, c->pat);
        check_free(__FILE__, __LINE__, finditer_text(re, c->subject, 0, PYRE_END), c->finditer, label);
        snprintf(label, sizeof label, "case %zu /%s/ findall", i, c->pat);
        check_free(__FILE__, __LINE__, findall_text(re, c->subject), c->findall, label);
        snprintf(label, sizeof label, "case %zu /%s/ split", i, c->pat);
        check_free(__FILE__, __LINE__, split_text(re, c->subject, 0), c->split, label);
        snprintf(label, sizeof label, "case %zu /%s/ sub", i, c->pat);
        check_free(__FILE__, __LINE__, sub_text(re, c->subject), c->sub, label);
        pyre_free(re);
    }
}

/* ---- the API, one function at a time ---- */

static PyRe *must(const char *pat, int flags)
{
    char *err = NULL;
    PyRe *re = pyre_compile(pat, flags, &err);
    CHECK(re != NULL);
    if (!re) util_die("test pattern %s does not compile: %s", pat, err ? err : "?");
    return re;
}

static void test_pos_endpos(void)
{
    PyRe *re;
    re = must("^b", 0);
    CHECK(pyre_search(re, "ab", 1, PYRE_END) == NULL); /* ^ is the real start, not pos */
    pyre_free(re);
    re = must("^b", PYRE_M);
    CHECK_FREE(spans_text(pyre_search(re, "a\nb", 2, PYRE_END)), "2,3");
    pyre_free(re);
    re = must("b", 0);
    CHECK_FREE(spans_text(pyre_match(re, "ab", 1, PYRE_END)), "1,2");
    CHECK_FREE(spans_text(pyre_fullmatch(re, "abc", 1, 2)), "1,2");
    CHECK_FREE(spans_text(pyre_match(re, "ab", 0, PYRE_END)), "-");
    pyre_free(re);
    re = must("c", 0);
    CHECK_FREE(spans_text(pyre_search(re, "abc", 0, 2)), "-"); /* endpos cuts the subject */
    pyre_free(re);
    re = must("b$", 0);
    CHECK_FREE(spans_text(pyre_search(re, "abc", 0, 2)), "1,2"); /* and $ matches there */
    pyre_free(re);
    re = must("b\\Z", 0);
    CHECK_FREE(spans_text(pyre_search(re, "abc", 0, 2)), "1,2");
    pyre_free(re);
    re = must("b\\b", 0);
    CHECK_FREE(spans_text(pyre_search(re, "abc", 0, 2)), "1,2");
    pyre_free(re);
    re = must("(?<=a)b", 0);
    CHECK_FREE(spans_text(pyre_search(re, "ab", 1, PYRE_END)), "1,2"); /* lookbehind sees before pos */
    pyre_free(re);
    re = must("\\bb", 0);
    CHECK(pyre_search(re, "ab", 1, PYRE_END) == NULL); /* so does \b */
    pyre_free(re);
    re = must("", 0);
    CHECK_FREE(spans_text(pyre_match(re, "ab", 5, PYRE_END)), "2,2"); /* a pos past the end is the end */
    CHECK_FREE(spans_text(pyre_search(re, "ab", 5, PYRE_END)), "2,2");
    pyre_free(re);
    re = must("x*", 0);
    CHECK_FREE(spans_text(pyre_search(re, "abc", 3, PYRE_END)), "3,3");
    pyre_free(re);
    re = must("a|ab", 0);
    CHECK_FREE(spans_text(pyre_fullmatch(re, "ab", 0, PYRE_END)), "0,2"); /* fullmatch backtracks into the other branch */
    pyre_free(re);
    re = must("a*?", 0);
    CHECK_FREE(spans_text(pyre_fullmatch(re, "aaa", 0, PYRE_END)), "0,3");
    pyre_free(re);
    re = must("a*", 0);
    CHECK_FREE(spans_text(pyre_fullmatch(re, "aab", 0, PYRE_END)), "-");
    pyre_free(re);
    re = must("\\w", 0);
    CHECK_FREE(finditer_text(re, "abc", 1, PYRE_END), "1,2;2,3");
    CHECK_FREE(finditer_text(re, "abcd", 1, 3), "1,2;2,3");
    pyre_free(re);
    re = must("^\\w", PYRE_M);
    CHECK_FREE(finditer_text(re, "ab\ncd", 1, PYRE_END), "3,4");
    pyre_free(re);
}

static void test_groups(void)
{
    PyRe *re = must("(?P<x>a)(b)(?P<y>c)", 0);
    PyReMatch *m;
    char *g;
    CHECK_INT_EQ(pyre_groups(re), 3);
    CHECK_INT_EQ(pyre_group_index(re, "x"), 1);
    CHECK_INT_EQ(pyre_group_index(re, "y"), 3);
    CHECK_INT_EQ(pyre_group_index(re, "z"), -1);
    pyre_free(re);

    re = must("(a)|(?P<n>b)", 0);
    m = pyre_search(re, "b", 0, PYRE_END);
    CHECK(m != NULL);
    CHECK_INT_EQ(m->ngroups, 2);
    CHECK_INT_EQ(pyre_m_start(m, 0), 0);
    CHECK_INT_EQ(pyre_m_end(m, 0), 1);
    CHECK_INT_EQ(pyre_m_start(m, 1), -1); /* a group that did not take part */
    CHECK_INT_EQ(pyre_m_end(m, 1), -1);
    CHECK(pyre_m_group(m, 1) == NULL);
    g = pyre_m_named(m, "n");
    CHECK_STR_EQ(g, "b");
    free(g);
    g = pyre_m_group(m, 0);
    CHECK_STR_EQ(g, "b");
    free(g);
    DIES(pyre_m_named(m, "zz"));
    DIES(pyre_m_group(m, 3));
    pyre_match_free(m);
    pyre_free(re);
}

static char *double_it(const PyReMatch *m, void *ctx)
{
    char *t = pyre_m_group(m, 0);
    char buf[32];
    int *calls = ctx;
    snprintf(buf, sizeof buf, "%d", atoi(t) * 2);
    free(t);
    (*calls)++;
    return util_xstrdup(buf);
}

static char *wrap_it(const PyReMatch *m, void *ctx)
{
    char *t = pyre_m_group(m, 0);
    StrBuf sb;
    (void)ctx;
    sb_init(&sb);
    sb_printf(&sb, "<%s>", t);
    free(t);
    return sb_take(&sb);
}

static void test_sub(void)
{
    PyRe *re;
    size_t n = 99;
    char *r;
    int calls = 0;

    re = must("a", 0);
    r = pyre_subn(re, "-", "aaa", 2, &n);
    CHECK_STR_EQ(r, "--a");
    CHECK_INT_EQ(n, 2);
    free(r);
    r = pyre_subn(re, "-", "aaa", 1, &n);
    CHECK_STR_EQ(r, "-aa");
    CHECK_INT_EQ(n, 1);
    free(r);
    r = pyre_subn(re, "-", "bbb", 0, &n);
    CHECK_STR_EQ(r, "bbb");
    CHECK_INT_EQ(n, 0);
    free(r);
    CHECK_FREE(pyre_sub(re, "-", "aaa", 0), "---");
    pyre_free(re);

    re = must("x*", 0);
    CHECK_FREE(pyre_sub(re, "-", "abxd", 0), "-a-b--d-"); /* Python 3.7+: an empty match next to a match counts */
    CHECK_FREE(pyre_sub_fn(re, wrap_it, NULL, "abxd", 0, NULL), "<>a<>b<x><>d<>");
    pyre_free(re);

    re = must("(a)(?P<n>b)?", 0);
    CHECK_FREE(pyre_sub(re, "[\\g<n>|\\1|\\2|\\g<0>]", "a ab", 0), "[|a||a] [b|a|b|ab]");
    CHECK_FREE(pyre_sub(re, "\\n\\t\\\\", "a ab", 0), "\n\t\\ \n\t\\");
    CHECK_FREE(pyre_sub(re, "\\g<1>0", "a ab", 0), "a0 a0");
    CHECK_FREE(pyre_sub(re, "x\\1\\g<2>y", "a ab", 0), "xay xaby");
    CHECK_FREE(pyre_sub(re, "\\a\\b\\f\\v\\r", "a ab", 0), "\a\b\f\v\r \a\b\f\v\r");
    CHECK_FREE(pyre_sub(re, "\\\"\\.", "a ab", 0), "\\\"\\. \\\"\\.");
    CHECK_FREE(pyre_sub(re, "\\01\\012\\101", "a ab", 0), "\001\nA \001\nA");
    CHECK_FREE(pyre_sub(re, "\\g<n>\\g<1>", "a ab", 0), "a ba");
    DIES(pyre_sub(re, "\\10", "a", 0));      /* invalid group reference */
    DIES(pyre_sub(re, "\\3", "a", 0));
    DIES(pyre_sub(re, "\\q", "a", 0));       /* bad escape */
    DIES(pyre_sub(re, "\\x41", "a", 0));
    DIES(pyre_sub(re, "\\g<zz>", "a", 0));   /* unknown group name */
    DIES(pyre_sub(re, "\\g<", "a", 0));
    DIES(pyre_sub(re, "\\g<-1>", "a", 0));
    DIES(pyre_sub(re, "ab\\", "a", 0));
    DIES(pyre_sub(re, "\\q", "", 0)); /* a bad template is an error even when nothing matches */
    {
        PyReMatch *m = pyre_search(re, "zab", 0, PYRE_END);
        CHECK_FREE(pyre_m_expand(m, "<\\g<n>-\\1>"), "<b-a>");
        pyre_match_free(m);
        m = pyre_search(re, "za", 0, PYRE_END);
        CHECK_FREE(pyre_m_expand(m, "<\\g<n>-\\1>"), "<-a>"); /* an unmatched group is "" */
        pyre_match_free(m);
    }
    pyre_free(re);

    re = must("\\d+", 0);
    CHECK_FREE(pyre_sub_fn(re, double_it, &calls, "a1b22", 0, &n), "a2b44");
    CHECK_INT_EQ(n, 2);
    CHECK_INT_EQ(calls, 2);
    pyre_free(re);
}

static void test_split_findall(void)
{
    PyRe *re;
    re = must(",", 0);
    CHECK_FREE(split_text(re, "a,b,c", 1), "1:a,3:b,c");
    CHECK_FREE(split_text(re, "a,b,c", 0), "1:a,1:b,1:c");
    pyre_free(re);
    re = must("(x)|y", 0);
    CHECK_FREE(split_text(re, "axbyc", 0), "1:a,1:x,1:b,N,1:c"); /* None for a group that did not take part */
    pyre_free(re);
    re = must("\\b", 0);
    CHECK_FREE(split_text(re, "a b", 0), "0:,1:a,1: ,1:b,0:");
    pyre_free(re);
    re = must("x*", 0);
    CHECK_FREE(split_text(re, "axbc", 0), "0:,1:a,0:,1:b,1:c,0:");
    pyre_free(re);
    re = must("a", 0);
    CHECK_FREE(split_text(re, "", 0), "0:");
    pyre_free(re);
    re = must("(,)", 0);
    CHECK_FREE(split_text(re, "a,b,c", 1), "1:a,1:,,3:b,c");
    pyre_free(re);

    re = must("a", 0);
    CHECK_FREE(findall_text(re, "aa"), "1:a;1:a"); /* no group: the whole match */
    pyre_free(re);
    re = must("(a)|b", 0);
    CHECK_FREE(findall_text(re, "ab"), "1:a;0:"); /* one group: the group, "" when it did not take part */
    pyre_free(re);
    re = must("(a)(b)?", 0);
    CHECK_FREE(findall_text(re, "aab"), "1:a,0:;1:a,1:b"); /* several: all the groups */
    pyre_free(re);
    re = must("", 0);
    CHECK_FREE(findall_text(re, "ab"), "0:;0:;0:");
    pyre_free(re);
    re = must("(a)(b)", 0);
    CHECK_FREE(findall_text(re, "xy"), "");
    pyre_free(re);
}

static void test_escape(void)
{
    CHECK_FREE(pyre_escape("a b-c#d&e~f_g.\011\\()[]{}?*+|^$\012\015\013\014\177/,;:'\"<>=!@%`"),
               "a\\ b\\-c\\#d\\&e\\~f_g\\.\\\011\\\\\\(\\)\\[\\]\\{\\}\\?\\*\\+\\|\\^\\$\\\012\\\015\\\013\\\014\177/,;:'\"<>=!@%`");
    CHECK_FREE(pyre_escape(""), "");
    CHECK_FREE(pyre_escape("abc_123"), "abc_123");
}

static void test_compile_and_cache(void)
{
    char *err = NULL;
    PyRe *a, *b;
    CHECK(pyre_compile("(", 0, &err) == NULL);
    CHECK(err != NULL && err[0] != '\0');
    free(err);
    err = NULL;
    CHECK(pyre_compile("a{2,1}", 0, &err) == NULL);
    CHECK(err != NULL);
    free(err);
    err = NULL;
    CHECK(pyre_compile("[a", 0, &err) == NULL);
    free(err);
    CHECK(pyre_compile("(", 0, NULL) == NULL); /* err may be NULL */
    err = NULL;
    CHECK(pyre_compile("\\h", 0, &err) == NULL); /* Python: bad escape, so is it here */
    CHECK(err != NULL && strstr(err, "bad escape") != NULL);
    free(err);
    err = NULL;
    CHECK(pyre_compile("[\\S]", 0, &err) == NULL);
    free(err);
    err = NULL;
    CHECK(pyre_compile("a(?m:^b)", 0, &err) == NULL); /* a scoped (?m) cannot follow the ^ rewrite */
    free(err);
    err = NULL;
    CHECK(pyre_compile("a", 1 << 20, &err) == NULL);
    free(err);
    err = NULL;
    CHECK(pyre_compile("\\u0100", 0, &err) == NULL);
    free(err);

    a = pyre_cached("a+", 0);
    b = pyre_cached("a+", 0);
    CHECK(a == b);
    CHECK(pyre_cached("a+", PYRE_I) != a);
    CHECK(pyre_cached("a+b", 0) != a);
    DIES(pyre_cached("(", 0));
    CHECK_FREE(spans_text(pyre_search(a, "baab", 0, PYRE_END)), "1,3");
}

static void test_big_subject(void)
{
    /* Long subjects must not fail where Python's engine goes on (the JIT stack grows, and the interpreter takes over). */
    size_t n = 200000;
    char *s = util_xmalloc(n + 2);
    PyRe *re;
    for (size_t i = 0; i < n; i++) s[i] = (i % 2) ? 'b' : 'a';
    s[n] = 'c';
    s[n + 1] = '\0';
    re = must("(?:a|b)*c", 0);
    CHECK_FREE(spans_text(pyre_search(re, s, 0, PYRE_END)), "0,200001");
    pyre_free(re);
    re = must("^(?:\\w|\\s)*$", 0);
    CHECK_FREE(spans_text(pyre_search(re, s, 0, PYRE_END)), "0,200001");
    pyre_free(re);
    re = must("(\\w)*c", 0);
    CHECK_FREE(spans_text(pyre_search(re, s, 0, PYRE_END)), "0,200001 199999,200000");
    pyre_free(re);
    free(s);
}

void suite_pyre(void)
{
    run_cases();
    test_pos_endpos();
    test_groups();
    test_sub();
    test_split_findall();
    test_escape();
    test_compile_and_cache();
    test_big_subject();
}
