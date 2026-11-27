#include "movelist_table.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const MlColumn ML_COLUMNS[6] = {
    {"name",       "Name",          190, true,  true},
    {"properties", "Properties",    230, true,  true},
    {"input",      "Measure input", 110, false, true},
    {"setup",      "Setup",         150, false, true},
    {"c",          "[C] st/act/rec", 110, false, false},
    {"m",          "[M]",            90, false, false},
};

enum { COLUMN_COUNT = sizeof ML_COLUMNS / sizeof ML_COLUMNS[0] };

typedef struct {
    MlRow row;
    char iid[24];
} TableRow;

typedef struct {
    const char *path, *var;
    char *original;
    char iid[24];
    const MlColumn *column;
} CellEdit;

struct MovelistTable {
    Tkc *tk;
    const char *path, *view, *scrollbar;
    MlPickFn on_pick;
    MlEditFn on_edit;
    MlBlockedFn on_blocked;
    void *ctx;
    TableRow *rows;
    size_t nrows, seen_selection;
    const MlColumn *column;
    CellEdit edit;
    TkcTimer *advance;
    char *advance_key;
    const MlColumn *advance_column;
    size_t holds;
    bool destroyed;
};

const MlColumn *ml_column(const char *id)
{
    if (id)
        for (size_t i = 0; i < COLUMN_COUNT; ++i)
            if (!strcmp(ML_COLUMNS[i].id, id))
                return &ML_COLUMNS[i];
    return NULL;
}

static MlRow copy_row(const MlRow *row)
{
    MlRow copy = *row;
    copy.key = util_xstrdup(row->key);
    copy.section = util_xstrdup(row->section);
    copy.page_input = util_xstrdup(row->page_input);
    for (size_t i = 0; i < COLUMN_COUNT; ++i)
        copy.values[i] = util_xstrdup(row->values[i] ? row->values[i] : "");
    return copy;
}

static void free_row(MlRow *row)
{
    free((char *)row->key);
    free((char *)row->section);
    free((char *)row->page_input);
    for (size_t i = 0; i < COLUMN_COUNT; ++i)
        free((char *)row->values[i]);
}

static void free_rows(TableRow *rows, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        free_row(&rows[i].row);
    free(rows);
}

static size_t row_index(const MovelistTable *t, const char *iid)
{
    if (!iid || strncmp(iid, "row", 3) || iid[3] < '0' || iid[3] > '9')
        return SIZE_MAX;
    size_t i = strtoul(iid + 3, NULL, 10);
    return i < t->nrows && !strcmp(t->rows[i].iid, iid) ? i : SIZE_MAX;
}

static size_t selection(MovelistTable *t)
{
    TKC(t->tk, t->view, "selection");
    return row_index(t, tkc_result(t->tk));
}

static void set_selection(MovelistTable *t, size_t index, bool scroll, bool notify)
{
    if (!notify)
        t->seen_selection = index;
    const char *iid = index < t->nrows ? t->rows[index].iid : "";
    if (selection(t) != index || index == SIZE_MAX)
        TKC(t->tk, t->view, "selection", "set", iid);
    if (*iid && scroll)
        TKC(t->tk, t->view, "see", iid);
}

static void notify_pick(MovelistTable *t, size_t i)
{
    if (!t->on_pick || i >= t->nrows)
        return;
    MlRow copy = copy_row(&t->rows[i].row);
    t->on_pick(t->ctx, &copy);
    free_row(&copy);
}

static bool on_select(void *ctx, const TkcEvent *event)
{
    (void)event;
    MovelistTable *t = ctx;
    size_t index = selection(t);
    /* Tk queues selection events, so compare against the last acknowledged selection. */
    if (t->seen_selection != index) {
        t->seen_selection = index;
        notify_pick(t, index);
    }
    return false;
}

static bool is_editable(const MlRow *row, const MlColumn *column)
{
    return column->editable && row->editable[column - ML_COLUMNS];
}

static const MlColumn *column_at(MovelistTable *t, int x)
{
    char xs[16];
    snprintf(xs, sizeof xs, "%d", x);
    TKC(t->tk, t->view, "identify", "column", xs, "0");
    const char *id = tkc_result(t->tk);
    if (id[0] == '#' && id[1] >= '1' && id[1] <= '0' + COLUMN_COUNT && !id[2])
        return &ML_COLUMNS[id[1] - '1'];
    return NULL;
}

static bool on_click(void *ctx, const TkcEvent *event)
{
    MovelistTable *t = ctx;
    const MlColumn *column = column_at(t, event->x);
    if (column)
        t->column = column;
    return false;
}

static bool on_double(void *ctx, const TkcEvent *event)
{
    MovelistTable *t = ctx;
    char xs[16], ys[16];
    snprintf(xs, sizeof xs, "%d", event->x);
    snprintf(ys, sizeof ys, "%d", event->y);
    TKC(t->tk, t->view, "identify", "region", xs, ys);
    if (strcmp(tkc_result(t->tk), "cell"))
        return false;
    const MlColumn *column = column_at(t, event->x);
    TKC(t->tk, t->view, "identify", "row", "0", ys);
    size_t i = row_index(t, tkc_result(t->tk));
    if (!column || i == SIZE_MAX)
        return false;
    movelist_table_begin_edit(t, t->rows[i].iid, column->id);
    return true;
}

static bool on_enter(void *ctx, const TkcEvent *event)
{
    (void)event;
    MovelistTable *t = ctx;
    size_t i = selection(t);
    if (i != SIZE_MAX)
        movelist_table_begin_edit(t, t->rows[i].iid, t->column->editable ? t->column->id : ML_COLUMNS[0].id);
    return true;
}

static void scroll_view(void *ctx, int argc, const char *const *args)
{
    MovelistTable *t = ctx;
    const char *words[5] = { t->view, "yview" };
    if (argc < 0 || argc > 3)
        util_die("tk: unexpected treeview scroll arguments");
    for (int i = 0; i < argc; ++i)
        words[i + 2] = args[i];
    if (!tkc_try_v(t->tk, words, (size_t)argc + 2))
        util_die("tk: %s", tkc_error(t->tk));
}

static void set_scrollbar(void *ctx, int argc, const char *const *args)
{
    MovelistTable *t = ctx;
    if (argc != 2)
        util_die("tk: unexpected scrollbar range");
    TKC(t->tk, t->scrollbar, "set", args[0], args[1]);
}

static void clear_advance(MovelistTable *t)
{
    tkc_after_cancel(t->tk, &t->advance);
    free(t->advance_key);
    t->advance_key = NULL;
}

static void entry_destroyed(void *ctx)
{
    MovelistTable *t = ctx;
    CellEdit edit = t->edit;
    t->edit = (CellEdit){0};
    if (edit.var)
        tkc_var_drop(t->tk, edit.var);
    free(edit.original);
}

static void table_destroyed(void *ctx)
{
    MovelistTable *t = ctx;
    t->destroyed = true;
    clear_advance(t);
    free_rows(t->rows, t->nrows);
    if (!t->holds)
        free(t);
}

/* Keep the table allocation alive across idle work and callbacks that can destroy its window. */
static bool release(MovelistTable *t)
{
    --t->holds;
    bool alive = !t->destroyed;
    if (!alive && !t->holds)
        free(t);
    return alive;
}

MovelistTable *movelist_table_new(Tkc *tk, const char *parent, MlPickFn on_pick, MlEditFn on_edit,
                                  MlBlockedFn on_blocked, void *ctx)
{
    MovelistTable *t = util_xcalloc(1, sizeof *t);
    t->tk = tk;
    t->on_pick = on_pick;
    t->on_edit = on_edit;
    t->on_blocked = on_blocked;
    t->ctx = ctx;
    t->column = &ML_COLUMNS[0];
    t->seen_selection = SIZE_MAX;
    t->path = tkc_widget(tk, "ttk::frame", parent, "movelist", NULL);

    const char *ids[COLUMN_COUNT];
    for (size_t i = 0; i < COLUMN_COUNT; ++i)
        ids[i] = ML_COLUMNS[i].id;
    char *columns = tkc_list(ids, COLUMN_COUNT);
    t->view = TKW(tk, "ttk::treeview", t->path, "view", "-columns", columns,
                  "-show", "tree headings", "-selectmode", "browse", "-height", "14");
    free(columns);
    TKC(tk, t->view, "heading", "#0", "-text", "Input");
    TKC(tk, t->view, "column", "#0", "-width", "150", "-minwidth", "90", "-stretch", "0");
    for (size_t i = 0; i < COLUMN_COUNT; ++i) {
        const MlColumn *column = &ML_COLUMNS[i];
        char width[16];
        snprintf(width, sizeof width, "%d", column->width);
        TKC(tk, t->view, "heading", column->id, "-text", column->heading);
        TKC(tk, t->view, "column", column->id, "-width", width,
            "-minwidth", "50", "-stretch", column->stretch ? "1" : "0", "-anchor", "w");
    }
    const char *scroll = tkc_command_args(tk, t->path, scroll_view, t);
    t->scrollbar = TKW(tk, "ttk::scrollbar", t->path, "scroll", "-orient", "vertical", "-command", scroll);
    const char *range = tkc_command_args(tk, t->path, set_scrollbar, t);
    TKC(tk, t->view, "configure", "-yscrollcommand", range);
    TKC(tk, "pack", t->view, "-side", "left", "-fill", "both", "-expand", "1");
    TKC(tk, "pack", t->scrollbar, "-side", "right", "-fill", "y");

    tkc_bind(tk, t->view, "<<TreeviewSelect>>", false, on_select, t);
    tkc_bind(tk, t->view, "<Double-1>", false, on_double, t);
    tkc_bind(tk, t->view, "<Button-1>", true, on_click, t);
    tkc_bind(tk, t->view, "<Return>", false, on_enter, t);
    tkc_bind(tk, t->view, "<KP_Enter>", false, on_enter, t);
    tkc_bind(tk, t->view, "<F2>", false, on_enter, t);
    tkc_on_destroy(tk, t->path, table_destroyed, t);
    return t;
}

const char *movelist_table_path(const MovelistTable *t)
{
    return t->path;
}

const char *movelist_table_view(const MovelistTable *t)
{
    return t->view;
}

void movelist_table_set_rows(MovelistTable *t, const MlRow *rows, size_t n)
{
    movelist_table_cancel_edit(t);
    bool update = n && n == t->nrows;
    TableRow *replacement = n ? util_xcalloc(n, sizeof *replacement) : NULL;
    for (size_t i = 0; i < n; ++i) {
        if (update && strcmp(rows[i].key, t->rows[i].row.key))
            update = false;
        replacement[i].row = copy_row(&rows[i]);
        snprintf(replacement[i].iid, sizeof replacement[i].iid, "row%zu", i);
    }

    Tkc *tk = t->tk;
    char *selected = NULL;
    if (!update) {
        const char *key = movelist_table_selected_key(t);
        if (key)
            selected = util_xstrdup(key);
        TKC(tk, t->view, "children", "");
        char *children = util_xstrdup(tkc_result(tk));
        if (*children)
            TKC(tk, t->view, "delete", children);
        free(children);
    }

    StrMap sections = {0};
    for (size_t i = 0; i < n; ++i) {
        const TableRow *row = &replacement[i];
        char *values = tkc_list(row->row.values, COLUMN_COUNT);
        if (update) {
            TKC(tk, t->view, "item", row->iid, "-text", row->row.page_input, "-values", values);
        } else {
            SmapVal index;
            char section[24];
            if (smap_get(&sections, row->row.section, &index)) {
                snprintf(section, sizeof section, "sec%zu", (size_t)index.i);
            } else {
                size_t next = smap_len(&sections);
                smap_set(&sections, row->row.section, smap_val_i((int64_t)next));
                snprintf(section, sizeof section, "sec%zu", next);
                TKC(tk, t->view, "insert", "", "end", "-id", section, "-text", row->row.section, "-open", "1");
            }
            TKC(tk, t->view, "insert", section, "end", "-id", row->iid,
                "-text", row->row.page_input, "-values", values);
        }
        free(values);
    }
    smap_free(&sections);
    free_rows(t->rows, t->nrows);
    t->rows = replacement;
    t->nrows = n;
    if (!update)
        movelist_table_select_key(t, selected, false);
    free(selected);
}

const MlRow *movelist_table_row(const MovelistTable *t, const char *iid)
{
    size_t i = row_index(t, iid);
    return i == SIZE_MAX ? NULL : &t->rows[i].row;
}

const char *movelist_table_row_iid(const MovelistTable *t, const char *key)
{
    if (key)
        for (size_t i = 0; i < t->nrows; ++i)
            if (!strcmp(t->rows[i].row.key, key))
                return t->rows[i].iid;
    return NULL;
}

const char *movelist_table_selected_key(MovelistTable *t)
{
    size_t i = selection(t);
    return i == SIZE_MAX ? NULL : t->rows[i].row.key;
}

void movelist_table_select_key(MovelistTable *t, const char *key, bool scroll)
{
    set_selection(t, row_index(t, movelist_table_row_iid(t, key)), scroll, false);
}

void movelist_table_pick(MovelistTable *t, const char *key)
{
    size_t i = row_index(t, movelist_table_row_iid(t, key));
    if (i != SIZE_MAX) {
        set_selection(t, i, true, false);
        notify_pick(t, i);
    }
}

static void advance_edit(void *ctx)
{
    MovelistTable *t = ctx;
    char *key = t->advance_key;
    const MlColumn *column = t->advance_column;
    t->advance_key = NULL;
    const char *iid = movelist_table_row_iid(t, key);
    free(key);
    if (iid)
        movelist_table_begin_edit(t, iid, column->id);
}

static void finish(MovelistTable *t, bool apply, bool advance)
{
    CellEdit edit = t->edit;
    if (!edit.path)
        return;

    char *text = apply ? util_xstrdup(tkc_var_get(t->tk, edit.var)) : NULL;
    const MlRow *row = movelist_table_row(t, edit.iid);
    bool edit_changed = apply && row && strcmp(text, edit.original) && t->on_edit;
    char *key = advance && row ? util_xstrdup(row->key) : NULL;
    MlRow copy = edit_changed ? copy_row(row) : (MlRow){0};

    ++t->holds;
    t->edit = (CellEdit){0}; /* A FocusOut during destruction has no active edit to commit. */
    tkc_destroy(t->tk, edit.path);
    tkc_var_drop(t->tk, edit.var);
    free(edit.original);
    if (!t->destroyed)
        TKC(t->tk, "focus", t->view);
    if (!t->destroyed && edit_changed)
        t->on_edit(t->ctx, &copy, edit.column->id, text);
    if (edit_changed)
        free_row(&copy);
    free(text);

    if (!t->destroyed && !t->edit.path && key) {
        const MlRow *next = movelist_table_row(t, movelist_table_row_iid(t, key));
        size_t i = (size_t)(edit.column - ML_COLUMNS) + 1;
        while (next && i < COLUMN_COUNT && !is_editable(next, &ML_COLUMNS[i]))
            ++i;
        if (next && i < COLUMN_COUNT) {
            clear_advance(t);
            t->advance_key = key;
            key = NULL;
            t->advance_column = &ML_COLUMNS[i];
            tkc_after_idle(t->tk, &t->advance, advance_edit, t);
        }
    }
    free(key);
    release(t);
}

static bool commit_cell(void *ctx, const TkcEvent *event)
{
    (void)event;
    finish(ctx, true, false);
    return true;
}

static bool cancel_cell(void *ctx, const TkcEvent *event)
{
    (void)event;
    finish(ctx, false, false);
    return true;
}

static bool next_cell(void *ctx, const TkcEvent *event)
{
    (void)event;
    finish(ctx, true, true);
    return true;
}

bool movelist_table_begin_edit(MovelistTable *t, const char *iid, const char *id)
{
    size_t index = row_index(t, iid);
    const MlColumn *column = ml_column(id);
    clear_advance(t);
    movelist_table_cancel_edit(t);
    if (index == SIZE_MAX || !column)
        return false;

    if (column->editable)
        t->column = column;
    const MlRow *row = &t->rows[index].row;
    if (!is_editable(row, column)) {
        if (t->on_blocked) {
            MlRow copy = copy_row(row);
            t->on_blocked(t->ctx, &copy, column->id);
            free_row(&copy);
        }
        return false;
    }

    char *key = util_xstrdup(row->key);
    set_selection(t, index, true, true);
    Tkc *tk = t->tk;
    ++t->holds;
    TKC(tk, "update", "idletasks");
    if (!t->destroyed)
        index = row_index(t, movelist_table_row_iid(t, key));
    free(key);
    if (!release(t) || t->edit.path || index == SIZE_MAX)
        return false;
    const TableRow *target = &t->rows[index];
    if (!is_editable(&target->row, column))
        return false;

    TKC(tk, t->view, "bbox", target->iid, column->id);
    StrList box = tkc_result_list(tk);
    const char *var = tkc_var(tk, "ml_cell");
    const char *value = target->row.values[column - ML_COLUMNS];
    tkc_var_set(tk, var, value);
    const char *entry = TKW(tk, "ttk::entry", t->view, "edit", "-textvariable", var);
    t->edit = (CellEdit){ .path = entry, .var = var, .original = util_xstrdup(value), .column = column };
    snprintf(t->edit.iid, sizeof t->edit.iid, "%s", target->iid);
    tkc_on_destroy(tk, entry, entry_destroyed, t);
    const char *fallback[] = {"0", "0", "120", "22"};
    const char *const *rect = box.n == 4 ? (const char *const *)box.v : fallback;
    TKC(tk, "place", entry, "-x", rect[0], "-y", rect[1], "-width", rect[2], "-height", rect[3]);
    strlist_free(&box);
    TKC(tk, "focus", entry);
    TKC(tk, entry, "selection", "range", "0", "end");
    TKC(tk, entry, "icursor", "end");
    tkc_bind(tk, entry, "<Return>", false, commit_cell, t);
    tkc_bind(tk, entry, "<KP_Enter>", false, commit_cell, t);
    tkc_bind(tk, entry, "<Escape>", false, cancel_cell, t);
    tkc_bind(tk, entry, "<Tab>", false, next_cell, t);
    tkc_bind(tk, entry, "<FocusOut>", false, commit_cell, t);
    return true;
}

bool movelist_table_editing(const MovelistTable *t, const char **iid, const char **col)
{
    if (iid)
        *iid = t->edit.path ? t->edit.iid : NULL;
    if (col)
        *col = t->edit.column ? t->edit.column->id : NULL;
    return t->edit.path != NULL;
}

const char *movelist_table_editor(const MovelistTable *t)
{
    return t->edit.path;
}

const char *movelist_table_entry_text(MovelistTable *t)
{
    return t->edit.path ? tkc_var_get(t->tk, t->edit.var) : "";
}

void movelist_table_set_entry_text(MovelistTable *t, const char *text)
{
    if (t->edit.path)
        tkc_var_set(t->tk, t->edit.var, text);
}

void movelist_table_cancel_edit(MovelistTable *t)
{
    finish(t, false, false);
}

void movelist_table_commit_edit(MovelistTable *t)
{
    finish(t, true, false);
}
