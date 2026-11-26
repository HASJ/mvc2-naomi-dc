/* art_gdip: the two art programs on GDI+, the C ports of the former tools/dm0c_netplay_art.ps1 (deleted after 8441df9)
 *   and of the former tools/sel_label_art.ps1 (deleted after 8441df9).
 *
 * The former scripts drew with System.Drawing, which wraps the Windows library GDI+ (gdiplus.dll). This module calls
 * the same flat GDI+ functions that each .NET call wraps, with the same arguments, modes and order, so its pixels and
 * the C text it writes are those of the former scripts. It draws off screen and opens no window. A GDI+ call that fails
 * stops the program (util_die), as the former script stopped on the exception. */
#ifndef MVC2TOOLS_ART_GDIP_H
#define MVC2TOOLS_ART_GDIP_H

#include <stdbool.h>

/* True when GDI+ finds the font family `name` (ASCII) among the installed fonts. Both programs draw with Arial. */
bool art_gdip_has_family(const char *name);

/* The disc folder that dm0c_netplay_art takes without --disc-dir: the first of ports/build-dist/disc, ports/dist/disc
 * and disc under `root` that holds DM0CPOL.BIN, the folder the former tools/dm0c_netplay_art.ps1 (deleted after
 * 8441df9) took without -DiscDir. Malloc'ed, or NULL when none does. */
char *art_gdip_find_disc(const char *root);

/* The text of src/dc/dm0c_netplay_art.h, built from disc_dir's DM0CPOL.BIN and DM0CTEX.BIN, malloc'ed. NULL, with *err
 * set (malloc'ed), when disc_dir lacks either file or a file is too short. With `preview` not NULL it also saves the
 * former script's 320 x 180 preview there as a PNG, making its folder first. */
char *art_gdip_dm0c_netplay(const char *disc_dir, const char *preview, char **err);

/* The texts of src/sel_label_art.c (*c_text) and include/sel_label.h (*h_text), malloc'ed. With `preview` not NULL it
 * also saves each symbol as icon_<t>.png in preview's folder (the current folder when preview names no folder), as the
 * former script did. */
void art_gdip_sel_label(const char *preview, char **c_text, char **h_text);

#endif
