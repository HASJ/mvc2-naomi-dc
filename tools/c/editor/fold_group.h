#ifndef MVC2EDITOR_FOLD_GROUP_H
#define MVC2EDITOR_FOLD_GROUP_H

#include "tkc.h"

typedef struct FoldGroup FoldGroup;
typedef void (*FoldGroupFn)(void *ctx, FoldGroup *g);
extern const char FOLD_OPEN_MARK[];    /* U+25BE */
extern const char FOLD_FOLDED_MARK[];  /* U+25B8 */
/* FoldGroup(parent, title, on_change): a ttk::labelframe with padding {4 1}; on_change NULL allowed. Not managed. */
FoldGroup *fold_group_new(Tkc *tk, const char *parent, const char *title, FoldGroupFn on_change, void *ctx);
const char *fold_group_path(const FoldGroup *g);
const char *fold_group_header(const FoldGroup *g);
const char *fold_group_body(const FoldGroup *g);
const char *fold_group_title(const FoldGroup *g);
bool fold_group_folded(const FoldGroup *g);
void fold_group_toggle(FoldGroup *g);
void fold_group_set_folded(FoldGroup *g, bool folded, bool notify);

#endif
