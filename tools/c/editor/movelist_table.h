#ifndef MVC2EDITOR_MOVELIST_TABLE_H
#define MVC2EDITOR_MOVELIST_TABLE_H

#include "tkc.h"

typedef struct { const char *id, *heading; int width; bool stretch, editable; } MlColumn;
extern const MlColumn ML_COLUMNS[6];          /* COLUMNS: name, properties, input, setup, c, m */
const MlColumn *ml_column(const char *id);    /* COLUMNS_BY_ID.get: NULL when unknown */
typedef struct {                              /* MlRow; the table copies what it is given */
    const char *key, *section, *page_input;
    const char *values[6];                    /* by ML_COLUMNS; NULL is "" */
    bool editable[6];
    void *ref;                                /* the caller's (the editor's move) */
} MlRow;
typedef struct MovelistTable MovelistTable;
typedef void (*MlPickFn)(void *ctx, const MlRow *row);
typedef void (*MlEditFn)(void *ctx, const MlRow *row, const char *col, const char *text);
typedef void (*MlBlockedFn)(void *ctx, const MlRow *row, const char *col);
/* MovelistTable(parent, on_pick, on_edit, on_blocked); on_blocked NULL allowed. Not managed. */
MovelistTable *movelist_table_new(Tkc *tk, const char *parent, MlPickFn on_pick, MlEditFn on_edit,
                                  MlBlockedFn on_blocked, void *ctx);
const char *movelist_table_path(const MovelistTable *t);
const char *movelist_table_view(const MovelistTable *t);                      /* the ttk::treeview */
void movelist_table_set_rows(MovelistTable *t, const MlRow *rows, size_t n);
/* Borrowed rows, keys and iids last until set_rows or destruction. */
const MlRow *movelist_table_row(const MovelistTable *t, const char *iid);     /* rows[iid]; NULL */
const char *movelist_table_row_iid(const MovelistTable *t, const char *key);  /* NULL */
const char *movelist_table_selected_key(MovelistTable *t);                    /* NULL */
void movelist_table_select_key(MovelistTable *t, const char *key, bool scroll); /* key NULL: no selection */
void movelist_table_pick(MovelistTable *t, const char *key);
bool movelist_table_begin_edit(MovelistTable *t, const char *iid, const char *col);
bool movelist_table_editing(const MovelistTable *t, const char **iid, const char **col); /* the property editing */
const char *movelist_table_editor(const MovelistTable *t);                    /* _editor: the entry's path; NULL */
const char *movelist_table_entry_text(MovelistTable *t);
void movelist_table_set_entry_text(MovelistTable *t, const char *text);
void movelist_table_cancel_edit(MovelistTable *t);
void movelist_table_commit_edit(MovelistTable *t);

#endif
