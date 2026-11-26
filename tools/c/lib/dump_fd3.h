/* dump_fd3: the text dump of frame_data_cmd (the plain normals, the range variants, the command normals, the extra throws
 * and the target combos), compared with handoff/py/fd3_dump.py. The line format is in the header comment of
 * lib/dump_fd3.c. */
#ifndef MVC2TOOLS_DUMP_FD3_H
#define MVC2TOOLS_DUMP_FD3_H

#include <stdint.h>

#include "util.h"

/* The dump of one character, appended to sb. */
void dump_fd3_char(StrBuf *sb, const char *root, int64_t char_id);
/* fd3_dump: writes <out>/charXX.txt for every character (0x00 to 0x3a) or for those of chars ("00,1c,3a"). Returns the
 * exit status. */
int dump_fd3(const char *root, const char *out, const char *chars);

#endif
