/* sel_move_names: the writer half of tools/sel_move_names.py (c_string, render, assist_moves, main), the generator of
 * src/sel_move_name.c, the select screen's names of the assists' moves. The reader half (NAMES, SKIP, clean, read_moves)
 * is frame_data_sel_moves in frame_data_assist.c, which the calculator shares. */
#ifndef MVC2TOOLS_SEL_MOVE_NAMES_H
#define MVC2TOOLS_SEL_MOVE_NAMES_H

#include "frame_data.h"
#include "util.h"

#define SEL_MOVE_NAMES_CHARS 0x3B /* CHARS */

/* c_string: a C string literal, with \\ and \" escaped. Malloc'ed. */
char *sel_move_names_c_string(const char *s);
/* The lines render writes for one character: its static table, from "static const SEL_MOVE_NAME" to "} ;", each line
 * ended by \n. Appended to sb. */
void sel_move_names_render_char(StrBuf *sb, int ch, const FdSelMoves *rows);
/* render(moves): the whole text of src/sel_move_name.c. moves holds SEL_MOVE_NAMES_CHARS entries. Malloc'ed. */
char *sel_move_names_render(const FdSelMoves *moves);
/* assist_moves()[ch]: the sorted pl<ch>_sp_* names in the body of pl<ch>_sp_assist in src/s_plXX.c; false (out empty)
 * when the file or the function is missing, as the Python leaves the character out of its dict. */
bool sel_move_names_assist_moves(const char *repo_root, int ch, StrList *out);
/* main(): with check false it writes src/sel_move_name.c and prints "wrote ..."; with check true it prints the
 * assists' moves with no name and the stale line, and returns 1 when there is one of them. */
int sel_move_names_main(const char *repo_root, bool check);

#endif
