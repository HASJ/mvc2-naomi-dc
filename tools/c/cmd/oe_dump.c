/* oe_dump ROOT IN_DIR OUT_DIR: the outcome of a fixed list of override_edit calls for every character, written per
 * character to OUT_DIR/char_XX.txt, the lines handoff/py/oe_dump.py writes with the Python module. IN_DIR holds the
 * moves handoff/py/oe_in.py extracted (char_XX.json with the character's override file, char_XX_empty.json with an
 * empty one). The override files are only read: every write goes to a copy in memory. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "move_catalog.h"
#include "override_edit.h"
#include "pyjson.h"
#include "sha256.h"
#include "util.h"

#define N_STEPS 3

typedef struct {
    const char *field;
    const char *text[N_STEPS]; /* NULL: a flag field, set to flag[] */
    bool flag[N_STEPS];
} Seq;

static const Seq SEQ[OVERRIDE_EDIT_N_FIELDS] = {
    {"name", {"X  ", "X  ", ""}, {0}},
    {"properties", {"A, ,B", "A,B", ""}, {0}},
    {"input", {"X  ", "X  ", ""}, {0}},
    {"distance", {"mid", "far", ""}, {0}},
    {"setup", {"X  ", "X  ", ""}, {0}},
    {"non_attack", {NULL, NULL, NULL}, {true, true, false}},
    {"attack", {NULL, NULL, NULL}, {true, true, false}},
    {"skip", {NULL, NULL, NULL}, {true, true, false}},
};

static void sha(StrBuf *sb, const PyJson *over)
{
    char *d = move_catalog_dump_overrides(over), hex[65];
    sha256_hex_of(d, strlen(d), hex);
    sb_puts(sb, hex);
    free(d);
}

static void describe(StrBuf *sb, const OeMove *em, const PyJson *over)
{
    OeFieldState f[OVERRIDE_EDIT_N_FIELDS];
    override_edit_describe(em, over, f);
    for (int i = 0; i < OVERRIDE_EDIT_N_FIELDS; i++)
        sb_printf(sb, "d %s %s %s | %s\n", override_edit_fields[i], f[i].enabled ? "E" : "-",
                  f[i].is_flag ? (f[i].flag ? "True" : "False") : f[i].text, f[i].note);
    override_edit_field_states_free(f);
}

/* one set_field; value is a str, or a bool when text is NULL */
static void step(StrBuf *sb, const OeMove *em, PyJson *over, const char *field, const char *text, bool flag)
{
    PyJson *v = text ? pyjson_new_cstr(text) : pyjson_new_bool(flag);
    bool changed;
    char *err = NULL;
    sb_printf(sb, "s %s ", field);
    if (text) move_catalog_repr_str(sb, text, strlen(text));
    else sb_puts(sb, flag ? "True" : "False");
    if (override_edit_set_field(em, over, field, v, &changed, &err)) sb_printf(sb, " -> ok %d ", changed ? 1 : 0);
    else sb_printf(sb, " -> err %s ", err);
    sha(sb, over);
    sb_putc(sb, '\n');
    free(err);
    pyjson_free(v);
}

static const char *str_of(const PyJson *d, const char *key)
{
    const PyJson *v = pyjson_obj_get(d, key);
    if (!v || pyjson_type(v) != PYJSON_STRING) util_die("oe_dump: %s is not a str", key);
    return pyjson_get_str(v);
}

static void dump_input(StrBuf *sb, const char *in_dir, int cid, const char *tag, const PyJson *base)
{
    char name[64], *path, *text, *perr = NULL, *t;
    PyJson *ems;
    snprintf(name, sizeof name, "char_%02x%s.json", cid, tag);
    path = util_path_join(in_dir, name);
    text = util_read_text(path);
    if (!text) util_die("oe_dump: cannot read %s", path);
    ems = pyjson_loads(text, strlen(text), &perr);
    if (!ems) util_die("oe_dump: %s: %s", path, perr);
    sb_printf(sb, "== %02x%s %zu ", cid, tag, pyjson_arr_len(ems));
    sha(sb, base);
    sb_putc(sb, '\n');
    for (size_t i = 0; i < pyjson_arr_len(ems); i++) {
        const PyJson *d = pyjson_arr_get(ems, i), *rec = pyjson_obj_get(d, "recipe");
        OeMove em = {str_of(d, "label"), str_of(d, "input"), str_of(d, "move_id"), str_of(d, "catalog_key"),
                     str_of(d, "vkey"), pyjson_get_bool(pyjson_obj_get(d, "assist")),
                     rec && pyjson_type(rec) != PYJSON_NULL ? rec : NULL};
        char *kind = override_edit_kind(&em);
        PyJson *over;
        sb_printf(sb, "em %zu %s|%s|%s\n", i, em.label, em.move_id, kind);
        free(kind);
        describe(sb, &em, base);
        for (int f = 0; f < OVERRIDE_EDIT_N_FIELDS; f++) {
            over = pyjson_copy(base);
            for (int k = 0; k < N_STEPS; k++) step(sb, &em, over, SEQ[f].field, SEQ[f].text[k], SEQ[f].flag[k]);
            pyjson_free(over);
        }
        over = pyjson_copy(base);
        for (int f = 0; f < OVERRIDE_EDIT_N_FIELDS; f++)
            step(sb, &em, over, SEQ[f].field, SEQ[f].text[0], SEQ[f].flag[0]);
        describe(sb, &em, over);
        for (int f = 0; f < OVERRIDE_EDIT_N_FIELDS; f++)
            step(sb, &em, over, SEQ[f].field, SEQ[f].text[2], SEQ[f].flag[2]);
        step(sb, &em, over, "bogus", "x", false);
        pyjson_free(over);
    }
    {
        PyJson *over = pyjson_copy(base);
        const char *texts[4] = {"a\n b \n\n", "a\nb", "a\nb", ""};
        t = override_edit_traits_text(over);
        sb_printf(sb, "t %zu ", strlen(t));
        move_catalog_repr_str(sb, t, strlen(t));
        sb_putc(sb, '\n');
        free(t);
        for (int k = 0; k < 4; k++) {
            bool ch = override_edit_set_traits(over, texts[k]);
            t = override_edit_traits_text(over);
            sb_printf(sb, "t set %s ", ch ? "True" : "False");
            move_catalog_repr_str(sb, t, strlen(t));
            sb_putc(sb, ' ');
            sha(sb, over);
            sb_putc(sb, '\n');
            free(t);
        }
        pyjson_free(over);
    }
    pyjson_free(ems);
    free(text);
    free(perr);
    free(path);
}

int main(int argc, char **argv)
{
    char *dir;
    if (argc != 4) {
        fprintf(stderr, "usage: oe_dump ROOT IN_DIR OUT_DIR\n");
        return 2;
    }
    if (!util_mkdirs(argv[3])) util_die("oe_dump: cannot make %s", argv[3]);
    dir = move_catalog_override_dir(argv[1]);
    for (int cid = 0; cid < 0x3B; cid++) {
        StrBuf sb;
        PyJson *base = move_catalog_load_overrides(dir, cid), *empty = pyjson_new_object();
        char name[32], *path;
        sb_init(&sb);
        dump_input(&sb, argv[2], cid, "", base);
        dump_input(&sb, argv[2], cid, "_empty", empty);
        snprintf(name, sizeof name, "char_%02x.txt", cid);
        path = util_path_join(argv[3], name);
        if (!util_write_bytes(path, sb.s, sb.len)) util_die("oe_dump: cannot write %s", path);
        printf("%02x\n", cid);
        free(path);
        sb_free(&sb);
        pyjson_free(base);
        pyjson_free(empty);
    }
    free(dir);
    return 0;
}
