/* Tests of throw_states.c. The cases are in throw_cases.inc, which handoff/py/throw_cases.py writes from the real
 * tools/move_editor/throw_states.py:
 *   - small hand-written routines: a ground and an air throw, a crouch throw, a catch_no set by a ternary, a catch_no taken from a
 *     table, a partial routine, a setter with its hands_to, a command throw and a chain through a table;
 *   - three real characters read from src/ and include/ (01 and 25 with a command throw, 0c without).
 * The result of each case is printed in the format of lib/dump_throw.c and compared with the Python's text. No test reads handoff/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fixtures/dump_throw.h"
#include "move_catalog_src.h"
#include "test.h"
#include "util.h"

#include "throw_cases.inc"

/* The command pairs of a case: `notation func` separated by `;`. The strings belong to `store`. */
static size_t parse_cmds(const char *spec, ThrowCommand *out, char **store)
{
    size_t n = 0;
    char *copy = util_xstrdup(spec);
    char *p = copy;
    *store = copy;
    while (*p) {
        char *end = strchr(p, ';');
        char *sp;
        if (end) *end = '\0';
        sp = strchr(p, ' ');
        if (sp) {
            *sp = '\0';
            out[n].command = p;
            out[n].func = sp + 1;
            n++;
        }
        if (!end) break;
        p = end + 1;
    }
    return n;
}

static void run_case(const ThrowCase *tc)
{
    McSrc *src;
    McDefs *defs = NULL;
    StrMap hand_defs;
    const StrMap *dm;
    ThrowCommand cmds[4];
    char *store = NULL;
    size_t ncmds;
    StrBuf sb;
    bool have_hand = false;

    if (tc->real) {
        char leaf[32], *path;
        snprintf(leaf, sizeof leaf, "src/s_pl%02x.c", tc->char_id);
        path = util_path_join(test_root(), leaf);
        src = move_catalog_src_load(path);
        free(path);
        defs = move_catalog_src_parse_defs(test_root(), tc->char_id);
        dm = &defs->values;
    } else {
        src = move_catalog_src_from_text(tc->source, NULL);
        smap_init(&hand_defs);
        smap_set(&hand_defs, "Char_Catch", smap_val_i(15));
        smap_set(&hand_defs, "Char_Stand_K", smap_val_i(5));
        smap_set(&hand_defs, "Char_Crouch_K", smap_val_i(7));
        smap_set(&hand_defs, "KEY_FORWARD", smap_val_i(0x800));
        smap_set(&hand_defs, "KEY_BACK", smap_val_i(0x400));
        have_hand = true;
        dm = &hand_defs;
    }
    CHECK(src != NULL);
    if (!src) return;
    ncmds = parse_cmds(tc->cmds, cmds, &store);
    sb_init(&sb);
    if (tc->chain_func) {
        ThrowAnimVec res = throw_states_extract_chain_states(&src->funcs, dm, tc->chain_func, tc->chain_case, tc->chain_group, src->stripped);
        dump_throw_put_chain(&sb, tc->chain_func, tc->chain_case, tc->chain_group, &res);
        VEC_FREE(&res);
    } else {
        ThrowSpecVec specs = throw_states_extract_throw_specs(&src->funcs, dm, tc->char_id, cmds, ncmds, src->stripped);
        dump_throw_put_specs(&sb, &specs);
        throw_states_specs_free(&specs);
    }
    if (strcmp(sb.s, tc->expected)) printf("case %s differs\n", tc->name);
    CHECK_STR_EQ(sb.s, tc->expected);
    sb_free(&sb);
    free(store);
    move_catalog_src_free(src);
    if (defs) move_catalog_src_defs_free(defs);
    if (have_hand) smap_free(&hand_defs);
}

static void test_cases(void)
{
    for (size_t i = 0; i < sizeof THROW_CASES / sizeof THROW_CASES[0]; i++) run_case(&THROW_CASES[i]);
}

/* ThrowSpec.stances and buttons for a spec built by hand: the order is ground, crouch, air, and a stance with no input has no buttons. */
static void test_views(void)
{
    ThrowInput ins[] = {{"air", "HK"}, {"ground", "HP"}, {"air", "HP"}};
    ThrowSpec s;
    const char *st[3], *bt[2];
    size_t n;
    memset(&s, 0, sizeof s);
    for (size_t i = 0; i < 3; i++) VEC_PUSH(&s.inputs, ins[i]);
    n = throw_states_stances(&s, st);
    CHECK_INT_EQ(n, 2);
    CHECK_STR_EQ(st[0], "ground");
    CHECK_STR_EQ(st[1], "air");
    n = throw_states_buttons(&s, "air", bt);
    CHECK_INT_EQ(n, 2);
    CHECK_STR_EQ(bt[0], "HP");
    CHECK_STR_EQ(bt[1], "HK");
    n = throw_states_buttons(&s, "crouch", bt);
    CHECK_INT_EQ(n, 0);
    VEC_FREE(&s.inputs);
}

void suite_throw_states(void);
void suite_throw_states(void)
{
    test_cases();
    test_views();
}
