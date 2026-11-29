/* What editor_data.c and editor_data_run.c share and the header does not declare. */
#ifndef MVC2TOOLS_EDITOR_DATA_PRIV_H
#define MVC2TOOLS_EDITOR_DATA_PRIV_H

#include "editor_data.h"

/* Editor-only row projection; preserves canonical row IDs/recipes and does not mutate the catalog. */
void editor_data_group_hyper_rows(EdMoves *moves, const McCatalog *catalog);

/* Path(p).resolve() as str() prints it on Windows: the full path with backslashes, no trailing separator but after a drive.
 * Malloc'ed. */
char *editor_data_full_path(const char *path);
/* _measured_cache.pop(root / MEASURED_NAME, None): the table moves to the ones editor_data_clear_caches frees. */
void editor_data_drop_measured(const char *repo_root);

#endif
