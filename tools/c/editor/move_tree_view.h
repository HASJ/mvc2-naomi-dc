/* Move tree widget and search/filter matching, ported from tools/move_editor/move_tree_view.py.
 *
 * Where C differs from move_tree_view.py:
 * - Matching lower-cases ASCII letters ('A'..'Z') only; a scan of all 56 playable character trees confirmed zero cased
 *   non-ASCII characters in folder, entry, item, or note strings (to be verified on Step 4). */
#ifndef MVC2EDITOR_MOVE_TREE_VIEW_H
#define MVC2EDITOR_MOVE_TREE_VIEW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "state_groups.h"
#include "theme.h"
#include "tkc.h"
#include "tooltip.h"
#include "util.h"

#define MTV_SHARED_MARK "\xe2\x87\x84" /* U+21C4 */
#define MTV_MATCH_LIMIT 200

/* The matching, with no Tk (the go-to box uses it too). */
StrList mtv_item_terms(const SgItem *item);
StrList mtv_entry_terms(const SgEntry *entry);

typedef struct {
    const SgEntry *entry;
    const SgItem **items;
    size_t n_items;
} MtvRow;

typedef struct {
    const SgFolder *folder;
    MtvRow *rows;
    size_t n_rows;
} MtvFolder;

typedef struct {
    MtvFolder *v;
    size_t n;
} MtvFiltered;

MtvFiltered mtv_filter_tree(const SgTree *tree, const char *query);
void mtv_filtered_free(MtvFiltered *f);

typedef struct {
    char *label;
    const SgEntry *entry;
    const SgItem *item; /* NULL: the entry's row */
} MtvMatch;

typedef struct {
    MtvMatch *v;
    size_t n;
} MtvMatches;

MtvMatches mtv_match_list(const SgTree *tree, const char *query, size_t limit);
void mtv_matches_free(MtvMatches *m);

typedef struct MoveTreeView MoveTreeView;
typedef void (*MtvPickFn)(void *ctx, const SgEntry *entry, const SgItem *item); /* item NULL: an entry row */

MoveTreeView *move_tree_view_new(Tkc *tk, Tips *tips, const char *parent, MtvPickFn on_pick, void *ctx);
const char *move_tree_view_path(const MoveTreeView *v);
const char *move_tree_view_view(const MoveTreeView *v); /* the ttk::treeview */
const char *move_tree_view_ent_search(const MoveTreeView *v);
const char *move_tree_view_status(const MoveTreeView *v);
const char *move_tree_view_scrollbar(const MoveTreeView *v); /* _ys */
const char *move_tree_view_var_search(const MoveTreeView *v);
PointerTip *move_tree_view_row_tip(const MoveTreeView *v);
const SgTree *move_tree_view_tree(const MoveTreeView *v);
void move_tree_view_apply_theme(MoveTreeView *v, const Theme *th); /* NULL: "#7a8699" */
/* The caller keeps the tree alive until the next set_tree or the view's end; NULL allowed. */
void move_tree_view_set_tree(MoveTreeView *v, const SgTree *tree);
/* The rows of a "move" entry leave out the items its animation strip holds (state_groups_item_in_strip); the entry row stands for them
 * (the shared mark, the tooltip). The items stay in the model, and the filter and the match list still match them. */
void move_tree_view_render(MoveTreeView *v);
void move_tree_view_focus_search(MoveTreeView *v);
void move_tree_view_set_search(MoveTreeView *v, const char *text);
/* An item with no row (in the strip of its move entry) selects the entry row and calls on_pick(entry, item) with that item. */
bool move_tree_view_goto(MoveTreeView *v, const SgEntry *entry, const SgItem *item);
void move_tree_view_pick_focused(MoveTreeView *v);
void move_tree_view_fold(MoveTreeView *v, bool opened);
void move_tree_view_pick(MoveTreeView *v, const char *iid);
/* find(key, kind, ref, prefer_entry): each NULL is the Python's None; the iid, or NULL. */
const char *move_tree_view_find(const MoveTreeView *v, const char *key, const char *kind, const int64_t *ref,
                                const SgEntry *prefer_entry);
/* The "ver" row of `entry` whose item key is `version_key`, or NULL. */
const char *move_tree_view_find_version(const MoveTreeView *v, const SgEntry *entry, const char *version_key);
/* The "branch" row of a split `entry` for SG_BRANCH_GROUND or SG_BRANCH_AIR, or NULL. */
const char *move_tree_view_find_branch(const MoveTreeView *v, const SgEntry *entry, unsigned branch);
void move_tree_view_highlight(MoveTreeView *v, const char *iid);   /* NULL is nothing */
StrList move_tree_view_iids(const MoveTreeView *v, const char *kind); /* "entry" or "item" */
/* _rows[iid]: false for a folder or an unknown iid; *item is NULL for an entry row. */
bool move_tree_view_row(const MoveTreeView *v, const char *iid, const SgEntry **entry, const SgItem **item);

#endif
