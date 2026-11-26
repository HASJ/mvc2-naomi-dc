/* nc_dump ROOT: what handoff/py/nc_dump.py prints from tools/move_editor/nml_cancels.py, from lib/nml_cancels,
 * on a copy of the repo at ROOT, for the C port's comparison. For each character 0x00-0x3a: the normals,
 * expand_sources of the sources 0x00-0x1f, names_for of 72 rules, rules_from_names of a fixed choice of names, its
 * warnings, an unknown name, and two set_rules writes of those rules. Then a fixed list of writes and reads:
 * format_rule and warnings on made-up rules, rows written by hand into the region (comments, the terminator, bad
 * rows), CRLF, bytes that are not UTF-8, missing markers, a missing file and a directory in its place. A write prints
 * the files written and the FNV-1a 64 hash of src/pl_com.c after it, or the error.
 *
 * It writes into ROOT/src/pl_com.c: never give it a checkout. */
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "backup_git.h"
#include "nml_cancels.h"
#include "util.h"

static const char *ROOT;
static char *PL;

static NmlRule R(int64_t src, int64_t tgt, int64_t dirs, const char *comment)
{
    NmlRule r = {src, tgt, dirs, (char *)comment};
    return r;
}
#define R2(s, t) R(s, t, NML_CANCELS_DIR_ANY, NULL)

static void print_err(const SrcPatchErr *e)
{
    printf("ERR %s: %s", e->type, e->msg);
}

static void put_hash(void)
{
    size_t n;
    unsigned char *b;
    DWORD a = GetFileAttributesA(PL);
    if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_DIRECTORY)) {
        printf("none");
        return;
    }
    b = util_read_bytes(PL, &n);
    if (!b) util_die("cannot read %s", PL);
    printf("%016llx", (unsigned long long)util_fnv1a64(b, n));
    free(b);
}

static void print_rules(const NmlRule *rs, size_t n)
{
    printf("[");
    for (size_t i = 0; i < n; i++)
        printf("%s(%lld,%lld,%lld,|%s|)", i ? ", " : "", (long long)rs[i].src, (long long)rs[i].tgt,
               (long long)rs[i].dirs, rs[i].comment ? rs[i].comment : "");
    printf("]");
}

static void do_write(const char *label, int64_t cid, const NmlRule *rs, size_t n)
{
    StrList w = {0};
    SrcPatchErr e;
    printf("%s S ", label);
    if (nml_cancels_set_rules(ROOT, cid, rs, n, &w, &e)) {
        printf("[");
        for (size_t i = 0; i < w.n; i++) {
            const char *b = strrchr(w.v[i], '\\'), *f = strrchr(w.v[i], '/');
            if (f && (!b || f > b)) b = f;
            printf("%s%s", i ? "," : "", b ? b + 1 : w.v[i]);
        }
        printf("]");
    } else {
        print_err(&e);
        src_patch_err_free(&e);
    }
    printf(" ");
    put_hash();
    printf("\n");
    strlist_free(&w);
}

static void dump_read(const char *tag)
{
    NmlRuleMap m;
    SrcPatchErr e;
    if (!nml_cancels_read_rules(ROOT, &m, &e)) {
        printf("%s ", tag);
        print_err(&e);
        printf("\n");
        src_patch_err_free(&e);
        return;
    }
    for (size_t i = 0; i < m.n; i++) {
        printf("%s %lld ", tag, (long long)m.v[i].pl_type);
        print_rules(m.v[i].rules.v, m.v[i].rules.n);
        printf("\n");
    }
    printf("%s end %zu\n", tag, m.n);
    nml_cancels_rule_map_free(&m);
}

static unsigned char *read_pl(size_t *n)
{
    unsigned char *b = util_read_bytes(PL, n);
    if (!b) util_die("cannot read %s", PL);
    return b;
}

static void write_pl(const void *b, size_t n)
{
    if (!util_write_bytes(PL, b, n)) util_die("cannot write %s", PL);
}

/* inject: lines written after the BEGIN marker's comment, each after a "\n" */
static void inject(const char *const *lines, size_t n_lines)
{
    static const char KEY[] = "NML_CANCEL_RULES_BEGIN */";
    size_t n;
    unsigned char *raw = read_pl(&n);
    char *at = strstr((char *)raw, KEY);
    StrBuf sb;
    if (!at) util_die("no marker in %s", PL);
    sb_init(&sb);
    sb_putn(&sb, (char *)raw, (size_t)(at - (char *)raw) + strlen(KEY));
    for (size_t i = 0; i < n_lines; i++) sb_printf(&sb, "\n%s", lines[i]);
    sb_puts(&sb, at + strlen(KEY));
    write_pl(sb.s, sb.len);
    sb_free(&sb);
    free(raw);
}

static void print_warnings(const char *tag, int64_t cid, const NmlRule *rs, size_t n)
{
    StrList w;
    SrcPatchErr e;
    printf("%s ", tag);
    if (nml_cancels_warnings(ROOT, cid, rs, n, &w, &e)) {
        for (size_t i = 0; i < w.n; i++) printf("%s%s", i ? " | " : "", w.v[i]);
        strlist_free(&w);
    } else {
        print_err(&e);
        src_patch_err_free(&e);
    }
    printf("\n");
}

typedef struct {
    int64_t src;
    const char *names[3];
} Allowed3;

static void per_character(int64_t cid)
{
    NmlNormalVec ns = nml_cancels_normals(ROOT, cid);
    size_t L = ns.n;
    VEC(Allowed3) al = {0};
    NmlAllowed *allowed;
    NmlRuleVec rules = {0};
    SrcPatchErr e;
    char tag[24], label[32];
    snprintf(tag, sizeof tag, "%02llx", (long long)cid);
    for (size_t i = 0; i < L; i++) {
        const NmlNormal *n = &ns.v[i];
        printf("%s N %s %lld %lld %lld %lld ", tag, n->name, (long long)n->stance, (long long)n->pk,
               (long long)n->level, (long long)n->dirs);
        for (size_t k = 0; k < n->atck_nos.n; k++) printf("%s%lld", k ? "," : "", (long long)n->atck_nos.v[k]);
        printf(" %d %lld\n", n->command ? 1 : 0, (long long)nml_cancels_source_of(n));
    }
    for (int64_t src = 0; src < 0x20; src++) {
        NmlI64Vec x = nml_cancels_expand_sources(ROOT, cid, src);
        printf("%s X %lld ", tag, (long long)src);
        for (size_t k = 0; k < x.n; k++) printf("%s%lld", k ? "," : "", (long long)x.v[k]);
        printf("\n");
        VEC_FREE(&x);
    }
    for (int64_t t = 0; t < 18; t++) {
        static const int64_t D[4] = {31, 5, 2, 8};
        for (size_t d = 0; d < 4; d++) {
            NmlRule r = R(0, t, D[d], NULL);
            StrList names = nml_cancels_names_for(ROOT, cid, &r);
            printf("%s F %lld %lld ", tag, (long long)t, (long long)D[d]);
            for (size_t k = 0; k < names.n; k++) printf("%s%s", k ? " " : "", names.v[k]);
            printf("\n");
            strlist_free(&names);
        }
    }
    /* allowed[source_of(n)] = [...]: a source listed again keeps its place and takes the later names */
    for (size_t i = 0; i < L; i++) {
        int64_t src = nml_cancels_source_of(&ns.v[i]);
        Allowed3 a = {src, {ns.v[(i + 1) % L].name, ns.v[(i + 7) % L].name, ns.v[(3 * i + 2) % L].name}};
        size_t k = 0;
        while (k < al.n && al.v[k].src != src) k++;
        if (k == al.n) VEC_PUSH(&al, a);
        else al.v[k] = a;
    }
    allowed = util_xmalloc((al.n ? al.n : 1) * sizeof *allowed);
    for (size_t i = 0; i < al.n; i++) {
        allowed[i].src = al.v[i].src;
        allowed[i].names = al.v[i].names;
        allowed[i].n_names = 3;
    }
    printf("%s R ", tag);
    if (nml_cancels_rules_from_names(ROOT, cid, allowed, al.n, &rules, &e)) {
        print_rules(rules.v, rules.n);
    } else {
        print_err(&e);
        src_patch_err_free(&e);
    }
    printf("\n");
    snprintf(label, sizeof label, "%s W", tag);
    print_warnings(label, cid, rules.v, rules.n);
    {
        static const char *const unknown[] = {"5LP", "9ZZ"};
        NmlAllowed u = {0, unknown, 2};
        NmlRuleVec got;
        printf("%s U ", tag);
        if (nml_cancels_rules_from_names(ROOT, cid, &u, 1, &got, &e)) {
            printf("ok");
            nml_cancels_rules_free(&got);
        } else {
            print_err(&e);
            src_patch_err_free(&e);
        }
        printf("\n");
    }
    snprintf(label, sizeof label, "%s 0", tag);
    do_write(label, cid, rules.v, rules.n);
    snprintf(label, sizeof label, "%s 1", tag);
    do_write(label, cid, rules.v, rules.n);
    nml_cancels_rules_free(&rules);
    free(allowed);
    VEC_FREE(&al);
    nml_cancels_normals_free(&ns);
}

int main(int argc, char **argv)
{
    const NmlRule WR[] = {R2(0, 6), R2(0, 7), R2(0, 9), R2(0, 10), R2(1, 0), R2(1, 1), R2(1, 2),
                                 R2(5, 12), R2(5, 13), R2(-3, 15), R2(-3, 16), R2(2, -6), R2(2, -5)};
    static const int64_t FPL[] = {0, 0x3B, -1, 0x1A2};
    NmlRule fr[9];
    if (argc != 2) {
        fprintf(stderr, "usage: nc_dump ROOT\n");
        return 2;
    }
    _setmode(_fileno(stdout), _O_BINARY);
    ROOT = argv[1];
    {
        char *s = backup_git_path_join(ROOT, "src");
        PL = backup_git_path_join(s, "pl_com.c");
        free(s);
    }
    for (int64_t cid = 0; cid < 0x3B; cid++) per_character(cid);
    dump_read("read1");

    print_warnings("warn1", 0, WR, 11);
    print_warnings("warn2", 0, WR, 13);

    fr[0] = R(1, 9, 31, "kept comment");
    fr[1] = R(-1, 2, 3, NULL);
    fr[2] = R(2, -1, 5, "c");
    fr[3] = R(3, -1, 5, NULL);
    fr[4] = R(0, 18, 31, "x");
    fr[5] = R(0, 18, 31, NULL);
    fr[6] = R(0, 8, -1, NULL);
    fr[7] = R(0, 9, 64, NULL);
    fr[8] = R(0x1FF, -7, 0, "z");
    for (size_t p = 0; p < 4; p++)
        for (size_t i = 0; i < 9; i++) {
            char *row;
            SrcPatchErr e;
            printf("fmt %lld ", (long long)FPL[p]);
            if (nml_cancels_format_rule(FPL[p], &fr[i], &row, &e)) {
                printf("%s", row);
                free(row);
            } else {
                print_err(&e);
                src_patch_err_free(&e);
            }
            printf("\n");
        }

    {
        NmlRule w05[3] = {R(0, 8, -1, NULL), R(0, 9, 64, NULL), R(0, 10, 0, NULL)};
        NmlRule one = R2(0, 8), w07 = R(0x10, 1, 2, NULL);
        NmlRule w04 = R(0, 18, 31, NULL);
        struct {
            const char *label;
            int64_t cid;
            const NmlRule *rs;
            size_t n;
        } special[] = {{"w01", 0, fr, 3},       {"w02", 0, &fr[3], 1}, {"w03", 0, &fr[4], 1}, {"w04", 0, &w04, 1},
                       {"w05", 0, w05, 3},      {"w06", 0x3B, &one, 1}, {"w07", 0x100, &w07, 1},
                       {"w08", -1, &one, 1},    {"w09", -2, &one, 1},  {"w10", 0, NULL, 0}};
        for (size_t i = 0; i < sizeof special / sizeof special[0]; i++) { /* each on the same file */
            char tag[16];
            size_t n;
            unsigned char *keep = read_pl(&n);
            do_write(special[i].label, special[i].cid, special[i].rs, special[i].n);
            snprintf(tag, sizeof tag, "%sr", special[i].label);
            dump_read(tag);
            write_pl(keep, n);
            free(keep);
        }
    }

    {
        static const char *const inj[] = {
            "\t/* a comment line */",
            "\t{ PL_KEN, ATCK_STAND_LP, NML_TGT( NML_STAND, NML_K, NML_M ), NML_DIR_F|0x10 },  /* hand */",
            "\t{ 0x05, 3, 4, 0 },",
            "\t{ 0xff, 0, 0, 0 },",
            "\t{ PL_RYU, 0, 0, },",
            "   ",
            "\t{ 7 , 0x2 , 0 , NML_DIR_ANY | NML_DIR_U } , /* a */ b */  "};
        NmlRule r = R(4, 5, 6, NULL);
        inject(inj, 7);
        dump_read("inj1");
        do_write("inj1w", 1, &r, 1);
        dump_read("inj1r");
    }

    {
        static const char *const bad[] = {"\t{ PL_RYU, 0x00, NML_TGT( NML_FOO, NML_P, NML_H ), NML_DIR_ANY },",
                                          "\t{ 010, 0, 0, 0 },",
                                          "\t{ PL_NOBODY, 0, 0, 0 },",
                                          "\t{ PL_RYU, zz, 0, 0 },",
                                          "\t{ PL_RYU, 0, 0, NML_DIR_X | 1 },",
                                          "\t{ PL_RYU, 0, 0, 1 || 2 },",
                                          "\t{ PL_RYU, 0, NML_TGT( NML_AIR, NML_Q, NML_H ), 1 },",
                                          "\t{ PL_RYU, 0, ' x ', 1 },"};
        NmlRule r = R2(0, 8);
        for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            size_t n;
            unsigned char *keep = read_pl(&n);
            char tag[16];
            inject(&bad[i], 1);
            snprintf(tag, sizeof tag, "bad%zu", i);
            dump_read(tag);
            snprintf(tag, sizeof tag, "bad%zuw", i);
            do_write(tag, 0, &r, 1);
            write_pl(keep, n);
            free(keep);
        }
    }

    {
        size_t n;
        unsigned char *raw = read_pl(&n);
        char *lf = util_replace((char *)raw, "\r\n", "\n"), *crlf = util_replace(lf, "\n", "\r\n");
        StrBuf sb;
        NmlRule r8 = R2(0, 8), r9 = R2(0, 9);
        sb_init(&sb);
        sb_puts(&sb, crlf);
        sb_puts(&sb, "/* tail */\n/* cr */\r/* x */\r\n");
        write_pl(sb.s, sb.len);
        sb_free(&sb);
        free(raw);
        free(lf);
        free(crlf);
        do_write("crlf", 0, &r8, 1);
        dump_read("crlfr");

        raw = read_pl(&n);
        sb_init(&sb);
        sb_putn(&sb, (char *)raw, n);
        sb_puts(&sb, "/* \xe9 \xed\xa0\x80 \xf0\x9f\x98 */\n");
        write_pl(sb.s, sb.len);
        sb_free(&sb);
        free(raw);
        do_write("utf", 0, &r9, 1);
        dump_read("utfr");

        raw = read_pl(&n);
        lf = util_replace((char *)raw, "NML_CANCEL_RULES_END", "X");
        write_pl(lf, strlen(lf));
        free(lf);
        free(raw);
        do_write("nomark", 0, &r9, 1);
        dump_read("nomarkr");

        if (!DeleteFileA(PL)) util_die("cannot delete %s", PL);
        dump_read("gone");
        do_write("gonew", 0, &r9, 1);
        if (!CreateDirectoryA(PL, NULL)) util_die("cannot create %s", PL);
        dump_read("dir");
        do_write("dirw", 0, &r9, 1);
        RemoveDirectoryA(PL);
    }
    free(PL);
    return 0;
}
