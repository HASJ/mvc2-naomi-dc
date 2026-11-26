/* ss_dump: for every character, a SrcStage on a copy of the repo, a fixed list of ops staged, the readers of the
 * mirror, preflight, reset and commit, printed for comparison with the Python module (handoff/py/ss_dump.py). Every
 * write goes to the copy and its mirrors; the copy's stage files are put back after each character.
 * Usage: ss_dump COPY_ROOT > out.txt */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "backup_git.h"
#include "char_props.h"
#include "frame_data.h"
#include "nml_cancels.h"
#include "pyfloat.h"
#include "src_stage.h"
#include "util.h"

static const char *S(const char *s)
{
    return s ? s : "";
}

static void opt(char *buf, size_t n, bool has, int64_t v)
{
    if (has) snprintf(buf, n, "%lld", (long long)v);
    else snprintf(buf, n, "None");
}

static void readers(const SrcStage *st, const char *tag)
{
    FdAssists a = {0};
    FdTimers t = {0};
    FdPersonalSites u = {0};
    StrList types = {0};
    CharProps cp = {0};
    SrcPatchErr e = {0};
    char b1[32], b2[32], b3[32];
    char *j;
    src_stage_assists(st, &a);
    for (size_t i = 0; i < a.n; i++) {
        const FdAssistInfo *x = &a.v[i];
        opt(b1, sizeof b1, x->has_level, x->level);
        opt(b2, sizeof b2, x->has_offset, x->offset);
        opt(b3, sizeof b3, x->has_counter_level, x->counter_level);
        printf("  %s assist %s %s %s %s [%s] %s [%s] %s [%s]\n", tag, x->slot, S(x->macro), S(x->name), b1, S(x->kind),
               b2, S(x->counter_macro), b3, S(x->thc));
    }
    src_stage_timers(st, &t);
    for (size_t i = 0; i < t.n; i++) {
        const FdTimerDuration *x = &t.v[i];
        opt(b1, sizeof b1, x->has_frames_max, x->frames_max);
        printf("  %s timer %s %s %s %lld %s %lld %s %lld %lld %lld\n", tag, x->macro, x->func, x->file,
               (long long)x->line, S(x->field), (long long)x->frames, b1, (long long)x->value_line,
               (long long)x->value_col, (long long)x->value_len);
    }
    src_stage_unison_entries(st, &u);
    for (size_t i = 0; i < u.n; i++) {
        opt(b1, sizeof b1, u.v[i].has_level, u.v[i].level);
        printf("  %s unison %lld %s %s\n", tag, (long long)u.v[i].slot, u.v[i].macro, b1);
    }
    src_stage_type_names(st, &types);
    j = strlist_join(&types, ",");
    printf("  %s types %s\n", tag, j);
    free(j);
    if (!src_stage_properties(st, &cp, &e)) {
        printf("  %s props ERR %s\n", tag, e.msg);
    } else {
        printf("  %s props ", tag); /* the Python's "props " + " ".join(...) */
        for (size_t i = 0; i < cp.props.n; i++)
            printf("%s%s=%lld", i ? " " : "", cp.props.v[i].id, (long long)cp.props.v[i].value);
        printf("\n  %s consts ", tag);
        for (size_t i = 0; i < cp.constants.n; i++) {
            const CharConstant *c = &cp.constants.v[i];
            if (c->value_is_int) {
                printf("%s%s=%lld", i ? " " : "", c->id, (long long)c->value);
            } else {
                char *r = pyfloat_repr(c->value);
                printf("%s%s=%s", i ? " " : "", c->id, r);
                free(r);
            }
        }
        printf("\n");
        char_props_free(&cp);
    }
    src_patch_err_free(&e);
    frame_data_assists_free(&a);
    frame_data_timers_free(&t);
    frame_data_personal_sites_free(&u);
    strlist_free(&types);
}

static const char *base_name(const char *p)
{
    const char *s = strrchr(p, '\\'), *t = strrchr(p, '/');
    if (t && (!s || t > s)) s = t;
    return s ? s + 1 : p;
}

static void stage_op(SrcStage *st, const SrcOp *op)
{
    StrList w = {0};
    SrcPatchErr e = {0};
    char *d = src_stage_op_describe(op);
    if (!src_stage_apply(st, op, &w, &e)) {
        printf("  %s -> ERR %s: %s\n", d, e.type, e.msg);
    } else {
        printf("  %s -> OK [", d);
        for (size_t i = 0; i < w.n; i++) printf("%s%s", i ? "," : "", base_name(w.v[i]));
        printf("]\n");
    }
    free(d);
    strlist_free(&w);
    src_patch_err_free(&e);
}

/* root-relative posix path of p (either separator in either path) */
static void print_rel(const char *root, const char *p)
{
    size_t n = strlen(root), k = 0;
    const char *r;
    while (k < n && (p[k] == root[k] || ((p[k] == '\\' || p[k] == '/') && (root[k] == '\\' || root[k] == '/')))) k++;
    r = k == n && (p[n] == '\\' || p[n] == '/') ? p + n + 1 : p;
    printf(" ");
    for (; *r; r++) putchar(*r == '\\' ? '/' : *r);
}

int main(int argc, char **argv)
{
    const char *root;
    NmlRuleMap rule_map = {0};
    SrcPatchErr e = {0};
    if (argc != 2) {
        fprintf(stderr, "usage: ss_dump COPY_ROOT\n");
        return 2;
    }
    root = argv[1];
    if (!nml_cancels_read_rules(root, &rule_map, &e)) printf("read_rules ERR %s\n", e.msg);
    src_patch_err_free(&e);
    for (int cid = 0; cid < 0x3B; cid++) {
        StrList files = src_stage_stage_files(cid), w = {0};
        VEC(unsigned char *) bytes = {0};
        VEC(size_t) lens = {0};
        SrcStage st;
        FdAssists a = {0};
        FdTimers t = {0};
        CharProps cp = {0};
        VEC(SrcOp) ops = {0};
        VEC(char *) owned = {0};
        NmlRule *rules;
        const NmlRuleVec *have = nml_cancels_rules_of(&rule_map, cid);
        size_t nr = have ? have->n : 0;
        char *first, *last, buf[64], *j = strlist_join(&files, " ");
        int64_t beta_off = 0;
        printf("%02x files %s\n", cid, j);
        free(j);
        for (size_t i = 0; i < files.n; i++) {
            char *p = backup_git_path_join(root, files.v[i]);
            size_t n = 0;
            unsigned char *b = util_file_exists(p) ? util_read_bytes(p, &n) : NULL;
            VEC_PUSH(&bytes, b);
            VEC_PUSH(&lens, n);
            free(p);
        }
        if (!src_stage_open(&st, root, cid, &e)) util_die("open: %s", e.msg);
        readers(&st, "before");
        src_stage_assists(&st, &a);
        snprintf(buf, sizeof buf, "pl%02x_sp_none", cid);
        first = util_xstrdup(a.n ? a.v[0].macro : buf);
        last = util_xstrdup(a.n ? a.v[a.n - 1].macro : first);
        for (size_t i = 0; i < a.n; i++)
            if (!strcmp(a.v[i].slot, "beta") && a.v[i].has_offset) beta_off = a.v[i].offset;
#define ADD(o) VEC_PUSH(&ops, (o))
        {
            SrcOp o = SRC_OP("offset", "beta");
            o.has_value = true;
            o.value = CHAR_PROPS_INT(beta_off + 1);
            ADD(o);
            o = SRC_OP("offset", "alpha");
            o.has_value = true;
            o.value = CHAR_PROPS_INT(70000);
            ADD(o);
            o = SRC_OP("type", "gamma");
            o.has_value = true;
            o.value = CHAR_PROPS_INT(0);
            ADD(o);
            o = SRC_OP("type", "beta");
            o.has_value = true;
            o.value = CHAR_PROPS_INT(1);
            ADD(o);
            o = SRC_OP("assist", "alpha");
            o.macro = last;
            ADD(o);
            o = SRC_OP("assist", "beta");
            o.macro = first;
            o.level = SRC_PATCH_INT(1);
            o.twin = false;
            ADD(o);
            o = SRC_OP("counter", "beta");
            o.macro = first;
            ADD(o);
            o = SRC_OP("unison", "gamma");
            o.macro = first;
            ADD(o);
            o.entry = SRC_PATCH_INT(3);
            ADD(o);
            snprintf(buf, sizeof buf, "pl%02x_sp_nothing", cid);
            VEC_PUSH(&owned, util_xstrdup(buf));
            o = SRC_OP("timer", owned.v[owned.n - 1]);
            o.has_value = true;
            o.value = CHAR_PROPS_INT(5);
            ADD(o);
            o = SRC_OP("prop", "nope");
            o.has_value = true;
            o.value = CHAR_PROPS_INT(1);
            ADD(o);
            ADD(SRC_OP("offset", "beta"));
            ADD(SRC_OP("bogus", "x"));
            src_stage_timers(&st, &t);
            for (size_t i = 0; i < t.n; i++) {
                o = SRC_OP("timer", t.v[i].macro);
                o.has_value = true;
                o.value = CHAR_PROPS_INT(t.v[i].frames + 5);
                ADD(o);
            }
            if (src_stage_properties(&st, &cp, &e)) {
                for (size_t i = 0; i < cp.props.n && i < 3; i++) {
                    o = SRC_OP("prop", cp.props.v[i].id);
                    o.has_value = true;
                    o.value = CHAR_PROPS_INT(cp.props.v[i].value + 1);
                    ADD(o);
                }
                for (size_t i = 0; i < cp.constants.n && i < 2; i++) {
                    const CharConstant *c = &cp.constants.v[i];
                    o = SRC_OP("prop", c->id);
                    o.has_value = true;
                    o.value = c->value_is_int ? CHAR_PROPS_INT((int64_t)c->value + 1) : CHAR_PROPS_FLOAT(c->value + 1);
                    ADD(o);
                }
            }
            src_patch_err_free(&e);
            rules = util_xcalloc(nr + 1, sizeof *rules);
            for (size_t i = 0; i < nr; i++) rules[i] = have->v[i];
            rules[nr] = (NmlRule){0x01, 0x02, NML_CANCELS_DIR_ANY, NULL};
            o = SRC_OP("nml", "rules");
            o.has_rules = true;
            o.rules = rules;
            o.n_rules = nr + 1;
            ADD(o);
            o.n_rules = 0;
            ADD(o);
        }
#undef ADD
        for (size_t i = 0; i < ops.n; i++) stage_op(&st, &ops.v[i]);
        printf("  ops %zu touched", st.ops.n);
        {
            StrList bf = src_stage_backup_files(&st); /* sorted touched, as paths */
            for (size_t i = 0; i < bf.n; i++) print_rel(root, bf.v[i]);
            printf("\n  backup");
            for (size_t i = 0; i < bf.n; i++) print_rel(root, bf.v[i]);
            printf("\n");
            strlist_free(&bf);
        }
        readers(&st, "staged");
        if (src_stage_preflight(&st, &e)) printf("  preflight OK\n");
        else printf("  preflight ERR %s\n", e.msg);
        src_patch_err_free(&e);
        {
            size_t n = st.ops.n ? st.ops.n - 1 : 0;
            SrcOp *keep = util_xcalloc(n + 1, sizeof *keep);
            for (size_t i = 0; i < n; i++) keep[i] = st.ops.v[i].op;
            if (!src_stage_reset(&st, keep, n, &e)) util_die("reset: %s", e.msg);
            free(keep);
        }
        printf("  reset ops %zu touched", st.ops.n);
        {
            StrList bf = src_stage_backup_files(&st);
            for (size_t i = 0; i < bf.n; i++) print_rel(root, bf.v[i]);
            strlist_free(&bf);
        }
        printf("\n");
        readers(&st, "reset");
        if (src_stage_commit(&st, &w, &e)) {
            printf("  commit OK");
            for (size_t i = 0; i < w.n; i++) print_rel(root, w.v[i]);
            printf("\n");
        } else {
            printf("  commit ERR %s\n", e.msg);
        }
        src_patch_err_free(&e);
        if (!src_stage_reset(&st, NULL, 0, &e)) util_die("reset: %s", e.msg);
        readers(&st, "saved");
        src_stage_close(&st);
        for (size_t i = 0; i < files.n; i++)
            if (bytes.v[i]) {
                char *p = backup_git_path_join(root, files.v[i]);
                if (!util_write_bytes(p, bytes.v[i], lens.v[i])) util_die("cannot restore %s", p);
                free(p);
                free(bytes.v[i]);
            }
        frame_data_clear_source_caches();
        char_props_clear_cache();
        VEC_FREE(&bytes);
        VEC_FREE(&lens);
        strlist_free(&files);
        strlist_free(&w);
        frame_data_assists_free(&a);
        frame_data_timers_free(&t);
        char_props_free(&cp);
        for (size_t i = 0; i < owned.n; i++) free(owned.v[i]);
        VEC_FREE(&owned);
        VEC_FREE(&ops);
        free(rules);
        free(first);
        free(last);
        fflush(stdout);
    }
    nml_cancels_rule_map_free(&rule_map);
    return 0;
}
