/* sel_move_names: the writer half of tools/sel_move_names.py. See sel_move_names.h. */
#include "sel_move_names.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pyre.h"

char *sel_move_names_c_string(const char *s)
{
    StrBuf sb;
    sb_init(&sb);
    sb_putc(&sb, '"');
    for (; *s; s++) {
        if (*s == '\\' || *s == '"') sb_putc(&sb, '\\');
        sb_putc(&sb, *s);
    }
    sb_putc(&sb, '"');
    return sb_take(&sb);
}

void sel_move_names_render_char(StrBuf *sb, int ch, const FdSelMoves *rows)
{
    sb_printf(sb, "static const SEL_MOVE_NAME sel_move_name_%02x[] = {\n", ch);
    for (size_t i = 0; i < rows->n; i++) {
        char *lit = sel_move_names_c_string(rows->v[i].name);
        sb_printf(sb, "\t{ %lld, %s },\t/* %s */\n", (long long)rows->v[i].value, lit, rows->v[i].macro);
        free(lit);
    }
    sb_puts(sb, "\t{ -1, 0 }\n} ;\n");
}

char *sel_move_names_render(const FdSelMoves *moves)
{
    StrBuf sb;
    sb_init(&sb);
    sb_puts(&sb,
            "/* The name of each character's special moves (its pl_sp_type), which the select screen's assist\n"
            "   pillars show. Written by tools/c/build/sel_move_names from the comments of include/plXX_def.h: run it\n"
            "   again after adding, renumbering or renaming a move. (The headers can't all be included at once.) */\n"
            "#include \"player.h\"\n"
            "\n"
            "typedef struct SEL_MOVE_NAME {\n"
            "\tSint16\tsp;\t\t/* the move's pl_sp_type, -1 at the end */\n"
            "\tconst char\t*name;\n"
            "} SEL_MOVE_NAME;\n"
            "\n");
    for (int ch = 0; ch < SEL_MOVE_NAMES_CHARS; ch++) sel_move_names_render_char(&sb, ch, &moves[ch]);
    sb_puts(&sb, "\n");
    sb_printf(&sb, "static const SEL_MOVE_NAME *const sel_move_name_tbl[%d] = {\n", SEL_MOVE_NAMES_CHARS);
    for (int ch = 0; ch < SEL_MOVE_NAMES_CHARS; ch += 6) {
        sb_putc(&sb, '\t');
        for (int c = ch; c < ch + 6 && c < SEL_MOVE_NAMES_CHARS; c++) sb_printf(&sb, c > ch ? " sel_move_name_%02x," : "sel_move_name_%02x,", c);
        sb_putc(&sb, '\n');
    }
    sb_puts(&sb, "} ;\n");
    sb_puts(&sb,
            "\n"
            "/****************************************************************/\n"
            "/*\t\t\tThe name of character type's move sp, or 0\t\t\t*/\n"
            "/****************************************************************/\n"
            "const char *sel_move_name( Sint32 type, Sint32 sp )\n"
            "{\n"
            "\tconst SEL_MOVE_NAME *n ;\n"
            "\n");
    sb_printf(&sb, "\tif( type < 0 || type >= %d ) return 0 ;\n", SEL_MOVE_NAMES_CHARS);
    sb_puts(&sb,
            "\tfor( n = sel_move_name_tbl[type] ; n->sp >= 0 ; n ++ ){\n"
            "\t\tif( n->sp == sp ) return n->name ;\n"
            "\t}\n"
            "\treturn 0 ;\n"
            "}\n"
            "\n"
            "/*==============================================================*/\n"
            "/*\tEnd of File.\t\t\t\t\t\t\t\t\t\t\t\t*/\n"
            "/*==============================================================*/\n"
            "/* \"sel_move_name.c\" End of File\t*/\n");
    return sb_take(&sb);
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

bool sel_move_names_assist_moves(const char *repo_root, int ch, StrList *out)
{
    char rel[32], pat[96];
    char *path, *src;
    PyReMatch *m;
    size_t depth = 1, i, len, start;
    memset(out, 0, sizeof *out);
    snprintf(rel, sizeof rel, "src/s_pl%02x.c", ch);
    path = util_path_join(repo_root, rel);
    src = util_read_text(path);
    free(path);
    if (!src) src = util_xstrdup("");
    snprintf(pat, sizeof pat, "void\\s+pl%02x_sp_assist\\s*\\([^)]*\\)\\s*\\{", ch);
    m = pyre_search(pyre_cached(pat, 0), src, 0, PYRE_END);
    if (!m) {
        free(src);
        return false;
    }
    start = (size_t)pyre_m_end(m, 0);
    pyre_match_free(m);
    len = strlen(src);
    for (i = start; depth && i < len; i++) {
        if (src[i] == '{') depth++;
        else if (src[i] == '}') depth--;
    }
    {
        PyReFindall f;
        char *body = util_xstrndup(src + start, i - start);
        snprintf(pat, sizeof pat, "pl%02x_sp_\\w+", ch);
        f = pyre_findall(pyre_cached(pat, 0), body, 0, PYRE_END);
        for (size_t k = 0; k < f.n; k++) {
            bool seen = false;
            for (size_t j = 0; j < out->n && !seen; j++) seen = !strcmp(out->v[j], f.v[k]);
            if (!seen) strlist_push(out, f.v[k]);
        }
        pyre_findall_free(&f);
        free(body);
    }
    if (out->n > 1) qsort(out->v, out->n, sizeof *out->v, cmp_str);
    free(src);
    return true;
}

int sel_move_names_main(const char *repo_root, bool check)
{
    FdSelMoves moves[SEL_MOVE_NAMES_CHARS];
    char *text, *out_path = util_path_join(repo_root, "src/sel_move_name.c");
    int rc = 0;
    size_t total = 0;
    for (int ch = 0; ch < SEL_MOVE_NAMES_CHARS; ch++) {
        frame_data_sel_moves(repo_root, ch, &moves[ch]);
        total += moves[ch].n;
    }
    text = sel_move_names_render(moves);
    if (check) {
        bool missing = false;
        char *old;
        for (int ch = 0; ch < SEL_MOVE_NAMES_CHARS; ch++) {
            StrList macros;
            if (!sel_move_names_assist_moves(repo_root, ch, &macros)) continue;
            for (size_t k = 0; k < macros.n; k++) {
                bool named = false;
                for (int c = 0; c < SEL_MOVE_NAMES_CHARS && !named; c++)
                    for (size_t j = 0; j < moves[c].n && !named; j++) named = !strcmp(moves[c].v[j].macro, macros.v[k]);
                if (!named) {
                    printf("no name: %02x %s\n", ch, macros.v[k]);
                    missing = true;
                }
            }
            strlist_free(&macros);
        }
        old = util_read_text(out_path);
        if (!old || strcmp(old, text) != 0) {
            /* OUT.relative_to(ROOT) prints with the Windows separator */
            printf("src\\sel_move_name.c is out of date: run tools/c/build/sel_move_names\n");
            rc = 1;
        }
        free(old);
        if (missing) rc = 1;
    } else {
        if (!util_write_bytes(out_path, text, strlen(text))) util_die("cannot write %s", out_path);
        printf("wrote src\\sel_move_name.c (%zu moves)\n", total);
    }
    free(text);
    free(out_path);
    for (int ch = 0; ch < SEL_MOVE_NAMES_CHARS; ch++) frame_data_sel_moves_free(&moves[ch]);
    return rc;
}
