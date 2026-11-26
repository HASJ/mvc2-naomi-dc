/* test_sel_move_names: tools/sel_move_names.py (no Python test covers it). The rendered text against
 * src/sel_move_name.c (the stale check of --check), c_string on fixed strings, and a per-character dump that was compared
 * once with handoff/py/sel_move_names_ref.py: <test_tmp>/sel_move_names/char_XX.txt holds the character's rendered table,
 * then "assist" and its sorted moves (or "assist -" when the Python leaves the character out), then "no name" and the
 * assist moves that no row names. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sel_move_names.h"
#include "test.h"
#include "util.h"

void suite_sel_move_names(void);

static void test_c_string(void)
{
    static const struct {
        const char *in, *want;
    } cases[] = {
        {"Mega Buster", "\"Mega Buster\""},
        {"a\"b", "\"a\\\"b\""},
        {"a\\b", "\"a\\\\b\""},
        {"", "\"\""},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        char *got = sel_move_names_c_string(cases[i].in);
        CHECK_STR_EQ(got, cases[i].want);
        free(got);
    }
}

static void test_render_and_dump(void)
{
    FdSelMoves moves[SEL_MOVE_NAMES_CHARS];
    char *dir = util_path_join(test_tmp(), "sel_move_names");
    char *text, *path, *file_text;
    util_mkdirs(dir);
    for (int ch = 0; ch < SEL_MOVE_NAMES_CHARS; ch++) frame_data_sel_moves(test_root(), ch, &moves[ch]);
    text = sel_move_names_render(moves);
    path = util_path_join(test_root(), "src/sel_move_name.c");
    file_text = util_read_text(path);
    CHECK(file_text != NULL);
    if (file_text && strcmp(file_text, text)) fprintf(stderr, "  src/sel_move_name.c differs from render(read_moves())\n");
    CHECK(file_text && !strcmp(file_text, text));
    free(file_text);
    free(path);
    for (int ch = 0; ch < SEL_MOVE_NAMES_CHARS; ch++) {
        StrBuf sb;
        StrList macros;
        char fname[32], *fpath;
        bool found;
        sb_init(&sb);
        sel_move_names_render_char(&sb, ch, &moves[ch]);
        found = sel_move_names_assist_moves(test_root(), ch, &macros);
        sb_puts(&sb, found ? "assist" : "assist -");
        for (size_t k = 0; k < macros.n; k++) sb_printf(&sb, " %s", macros.v[k]);
        sb_puts(&sb, "\nno name");
        for (size_t k = 0; k < macros.n; k++) {
            bool named = false;
            for (int c = 0; c < SEL_MOVE_NAMES_CHARS && !named; c++)
                for (size_t j = 0; j < moves[c].n && !named; j++) named = !strcmp(moves[c].v[j].macro, macros.v[k]);
            if (!named) sb_printf(&sb, " %s", macros.v[k]);
        }
        sb_puts(&sb, "\n");
        snprintf(fname, sizeof fname, "char_%02x.txt", ch);
        fpath = util_path_join(dir, fname);
        CHECK(util_write_bytes(fpath, sb.s, sb.len));
        free(fpath);
        sb_free(&sb);
        strlist_free(&macros);
    }
    free(text);
    free(dir);
    for (int ch = 0; ch < SEL_MOVE_NAMES_CHARS; ch++) frame_data_sel_moves_free(&moves[ch]);
}

void suite_sel_move_names(void)
{
    test_c_string();
    test_render_and_dump();
}
