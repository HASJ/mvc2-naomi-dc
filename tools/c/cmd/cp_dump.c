/* cp_dump ROOT: prints everything char_props_read_character finds for every character, and the outcome of a fixed list
 * of writes, one line each: what handoff/py/cp_dump.py prints for tools/move_editor/char_props.py, so the two outputs
 * can be compared byte for byte. Each write that succeeds is undone (the file's old bytes are written back). Never give
 * it a real checkout: it writes into ROOT/src. */
#include <fcntl.h>
#include <io.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "backup_git.h"
#include "char_props.h"
#include "pyfloat.h"
#include "util.h"

static const char *root;

static char *r(double x)
{
    return pyfloat_repr(x);
}

static char *num_s(CharPropsNum v)
{
    char buf[32];
    if (v.is_float) return pyfloat_repr(v.f);
    snprintf(buf, sizeof buf, "%lld", (long long)v.i);
    return util_xstrdup(buf);
}

static const char *base(const char *p)
{
    const char *s = strrchr(p, '\\');
    return s ? s + 1 : p;
}

static const char *pybool(bool b)
{
    return b ? "True" : "False";
}

static void run(const char *label, int cid, const char *ident, CharPropsNum value)
{
    StrList files = char_props_files_for(cid), written = {0};
    VEC(unsigned char *) before = {0};
    VEC(size_t) lens = {0};
    SrcPatchErr err = {0};
    char *vs = num_s(value);
    for (size_t i = 0; i < files.n; i++) {
        char *p = backup_git_path_join(root, files.v[i]);
        size_t n = 0;
        unsigned char *b = util_read_bytes(p, &n);
        VEC_PUSH(&before, b);
        VEC_PUSH(&lens, n);
        free(p);
    }
    if (!char_props_apply_change(root, cid, ident, value, &written, &err)) {
        printf("%s %s %s -> ERR %s: %s\n", label, ident, vs, err.type, err.msg);
        src_patch_err_free(&err);
    } else {
        unsigned long long h = 0;
        printf("%s %s %s -> OK [", label, ident, vs);
        for (size_t i = 0; i < written.n; i++) {
            size_t n = 0;
            unsigned char *a = util_read_bytes(written.v[i], &n);
            h ^= (unsigned long long)util_fnv1a64(a ? a : (unsigned char *)"", a ? n : 0);
            free(a);
            printf("%s%s", i ? "," : "", base(written.v[i]));
        }
        printf("] %016llx\n", h);
        for (size_t i = 0; i < written.n; i++)
            for (size_t k = 0; k < files.n; k++) {
                char *p = backup_git_path_join(root, files.v[k]);
                if (!strcmp(p, written.v[i]) && before.v[k]) util_write_bytes(p, before.v[k], lens.v[k]);
                free(p);
            }
    }
    for (size_t i = 0; i < before.n; i++) free(before.v[i]);
    VEC_FREE(&before);
    VEC_FREE(&lens);
    strlist_free(&files);
    strlist_free(&written);
    free(vs);
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: cp_dump ROOT\n");
        return 2;
    }
    root = argv[1];
    _setmode(_fileno(stdout), _O_BINARY); /* "\n" as the Python writes it */
    for (int cid = 0; cid < 0x3B; cid++) {
        CharProps cp;
        SrcPatchErr err = {0};
        StrList groups;
        char lab[16];
        if (!char_props_read_character(root, cid, &cp, &err)) {
            printf("== %02x ERR %s: %s\n", cid, err.type, err.msg);
            src_patch_err_free(&err);
            continue;
        }
        printf("== %02x %s\n", cid, cp.air_dash_family);
        for (size_t i = 0; i < cp.props.n; i++) {
            CharProp *p = &cp.props.v[i];
            char *sc = p->has_scale ? r(p->scale) : util_xstrdup("None"), *dd, *d;
            double dots;
            dd = char_props_prop_dots(p, &dots) ? r(dots) : util_xstrdup("None");
            printf("P %s|%s|%s|%s|%s|%s|%lld|%lld|%s|%s|%s|%s|%lld|%lld|", p->id, p->group, p->name, p->table,
                   p->subscripts, p->file, (long long)p->index, (long long)p->value, p->unit, sc, p->dots_unit,
                   p->ctype, (long long)p->lo, (long long)p->hi);
            for (size_t k = 0; k < p->read_at.n; k++) printf("%s%s", k ? "," : "", p->read_at.v[k]);
            printf("|%s|%s|%s\n", pybool(p->used), p->note, dd);
            printf("  %s\n", p->description);
            d = char_props_prop_describe(p);
            printf("  D %s\n", d);
            free(d);
            free(sc);
            free(dd);
        }
        for (size_t i = 0; i < cp.jumps.n; i++) {
            CharJump *j = &cp.jumps.v[i];
            char *a = r(j->rise_speed), *b = r(j->gravity), *c = r(j->peak), *e = r(j->peak_dots);
            printf("J %s|%s|%s|%s|%s|%s|%lld|%lld|%s\n", j->kind, j->direction, a, b, c, e, (long long)j->peak_frame,
                   (long long)j->air_frames, j->note);
            free(a);
            free(b);
            free(c);
            free(e);
        }
        for (size_t i = 0; i < cp.constants.n; i++) {
            CharConstant *c = &cp.constants.v[i];
            char *v = c->value_is_int ? num_s(CHAR_PROPS_INT((int64_t)c->value)) : r(c->value);
            char *d = char_props_constant_describe(c);
            printf("C %s|%s|%s|%s|%lld|%s|%s|%s|%s|%s|%s|%s\n", c->id, c->group, c->name, c->file, (long long)c->line,
                   c->function, c->expr, v, c->unit, c->kind, c->axis, pybool(c->shared));
            printf("  %s\n", c->description);
            printf("  D %s\n", d);
            free(d);
            free(v);
        }
        for (size_t i = 0; i < cp.readonly.n; i++) {
            CharReadOnly *o = &cp.readonly.v[i];
            char *d = char_props_readonly_describe(o);
            printf("R %s|%s|%s|%lld|%s|%s|%s\n", o->group, o->name, o->file, (long long)o->line, o->function, o->expr,
                   o->why);
            printf("  D %s\n", d);
            free(d);
        }
        groups = char_props_groups(&cp);
        printf("G ");
        for (size_t i = 0; i < groups.n; i++) printf("%s%s", i ? "," : "", groups.v[i]);
        printf("\n");
        strlist_free(&groups);
        snprintf(lab, sizeof lab, "%02x p", cid);
        for (size_t i = 0; i < cp.props.n; i++) {
            CharProp *p = &cp.props.v[i];
            run(lab, cid, p->id, CHAR_PROPS_INT(p->value));
            run(lab, cid, p->id, CHAR_PROPS_INT(p->value + 1));
            run(lab, cid, p->id, CHAR_PROPS_INT(p->hi + 1));
        }
        {
            CharProp *first = &cp.props.v[0];
            double vs[5] = {2.5, (double)(first->value + 1), INFINITY, NAN, -40000.0};
            for (int k = 0; k < 5; k++) run(lab, cid, first->id, CHAR_PROPS_FLOAT(vs[k]));
            run(lab, cid, "airdash_2", CHAR_PROPS_INT(char_props_get(&cp, "airdash_2")->value + 1));
            run(lab, cid, "airdash_4", CHAR_PROPS_INT(char_props_get(&cp, "airdash_4")->value + 1));
            run(lab, cid, "nope", CHAR_PROPS_INT(1));
        }
        snprintf(lab, sizeof lab, "%02x c", cid);
        for (size_t i = 0; i < cp.constants.n; i++) {
            CharConstant *c = &cp.constants.v[i];
            CharPropsNum v = c->value_is_int ? CHAR_PROPS_INT((int64_t)c->value) : CHAR_PROPS_FLOAT(c->value);
            CharPropsNum more = c->value_is_int ? CHAR_PROPS_INT((int64_t)c->value + 1)
                                                : !strcmp(c->kind, "frames") ? CHAR_PROPS_FLOAT(c->value + 1)
                                                                              : CHAR_PROPS_FLOAT(c->value * 2);
            CharPropsNum extra[7] = {CHAR_PROPS_FLOAT(0.25), CHAR_PROPS_INT(3),         CHAR_PROPS_FLOAT(1.5),
                                     CHAR_PROPS_FLOAT(300.0), CHAR_PROPS_FLOAT(INFINITY), CHAR_PROPS_FLOAT(NAN),
                                     CHAR_PROPS_FLOAT(1e10)};
            run(lab, cid, c->id, v);
            run(lab, cid, c->id, more);
            run(lab, cid, c->id, CHAR_PROPS_INT(-1));
            for (int k = 0; k < 7; k++) run(lab, cid, c->id, extra[k]);
        }
        run(lab, cid, "dash:src/nope.c:1:spd.x", CHAR_PROPS_INT(1));
        char_props_free(&cp);
    }
    return 0;
}
