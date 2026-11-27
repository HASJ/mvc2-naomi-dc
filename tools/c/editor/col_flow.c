#include "col_flow.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

struct ColumnFlow {
    Tkc *tk;
    const char *path;
    int min_cell, cols;
    VEC(const char *) cells;
};

struct WrapFlow {
    Tkc *tk;
    const char *path;
    StrList items;
    size_t *row_of;
    size_t rows;
    TkcTimer *pending;
};

static int maximum(int a, int b)
{
    return a > b ? a : b;
}

static int size_now(Tkc *tk, const char *query, const char *widget)
{
    int64_t size = 0;
    TKC(tk, "winfo", query, widget);
    if (!tkc_result_int(tk, &size))
        util_die("tk: winfo %s did not return a widget size", query);
    return (int)size;
}

int flow_columns(int width, int cells, int min_cell)
{
    int fitting = width / maximum(1, min_cell);
    return maximum(1, fitting < cells ? fitting : cells);
}

size_t wrap_rows(const int *widths, size_t n, int available, size_t *row_of)
{
    size_t rows = 0;
    int64_t used = 0;
    for (size_t i = 0; i < n; ++i) {
        if (!rows || used + widths[i] > available) {
            ++rows;
            used = 0;
        }
        row_of[i] = rows - 1;
        used += widths[i];
    }
    return rows;
}

static bool column_configure(void *ctx, const TkcEvent *event)
{
    column_flow_layout(ctx, false, event->width);
    return false;
}

static void destroy_column_flow(void *ctx)
{
    ColumnFlow *f = ctx;
    free(f->cells.v);
    free(f);
}

ColumnFlow *column_flow_new(Tkc *tk, const char *parent, int min_cell)
{
    ColumnFlow *f = util_xcalloc(1, sizeof *f);
    f->tk = tk;
    f->min_cell = min_cell;
    f->path = tkc_widget(tk, "ttk::frame", parent, "columns", NULL);
    TKC(tk, "pack", f->path, "-fill", "x", "-anchor", "n");
    tkc_bind(tk, f->path, "<Configure>", false, column_configure, f);
    tkc_on_destroy(tk, f->path, destroy_column_flow, f);
    return f;
}

const char *column_flow_path(const ColumnFlow *f)
{
    return f->path;
}

const char *column_flow_cell(ColumnFlow *f)
{
    const char *cell = tkc_widget(f->tk, "ttk::frame", f->path, "cell", NULL);
    VEC_PUSH(&f->cells, cell);
    column_flow_layout(f, true, -1);
    return cell;
}

size_t column_flow_n_cells(const ColumnFlow *f)
{
    return f->cells.n;
}

const char *column_flow_cell_at(const ColumnFlow *f, size_t i)
{
    return i < f->cells.n ? f->cells.v[i] : NULL;
}

int column_flow_cols(const ColumnFlow *f)
{
    return f->cols;
}

int column_flow_width_now(ColumnFlow *f)
{
    int width = size_now(f->tk, "width", f->path);
    return width > 1 ? width : size_now(f->tk, "reqwidth", f->path);
}

void column_flow_layout(ColumnFlow *f, bool force, int width)
{
    Tkc *tk = f->tk;
    int want = f->min_cell;
    for (size_t i = 0; i < f->cells.n; ++i)
        want = maximum(want, size_now(tk, "reqwidth", f->cells.v[i]) + 4);

    int cells = f->cells.n > INT_MAX ? INT_MAX : (int)f->cells.n;
    int cols = flow_columns(width < 0 ? column_flow_width_now(f) : width, cells, want);
    if (cols == f->cols && !force)
        return;

    for (size_t i = 0; i < f->cells.n; ++i)
        TKC(tk, "grid", "forget", f->cells.v[i]);
    for (int i = 0; i < maximum(3, maximum(f->cols, cols)); ++i) {
        char column[16];
        snprintf(column, sizeof column, "%d", i);
        TKC(tk, "grid", "columnconfigure", f->path, column, "-weight", i < cols ? "1" : "0",
            "-uniform", i < cols ? "flowcell" : "");
    }
    for (size_t i = 0; i < f->cells.n; ++i) {
        char row[24], column[16];
        snprintf(row, sizeof row, "%zu", i / (size_t)cols);
        snprintf(column, sizeof column, "%zu", i % (size_t)cols);
        TKC(tk, "grid", f->cells.v[i], "-row", row, "-column", column, "-sticky", "new", "-padx", "2");
    }
    f->cols = cols;
}

static bool wrap_configure(void *ctx, const TkcEvent *event)
{
    wrap_flow_layout(ctx, event->width);
    return false;
}

static void destroy_wrap_flow(void *ctx)
{
    WrapFlow *f = ctx;
    tkc_after_cancel(f->tk, &f->pending);
    strlist_free(&f->items);
    free(f->row_of);
    free(f);
}

WrapFlow *wrap_flow_new(Tkc *tk, const char *parent)
{
    WrapFlow *f = util_xcalloc(1, sizeof *f);
    f->tk = tk;
    f->path = TKW(tk, "ttk::frame", parent, "wrap", "-width", "1");
    TKC(tk, "grid", "propagate", f->path, "0");
    tkc_bind(tk, f->path, "<Configure>", false, wrap_configure, f);
    tkc_on_destroy(tk, f->path, destroy_wrap_flow, f);
    return f;
}

const char *wrap_flow_path(const WrapFlow *f)
{
    return f->path;
}

void wrap_flow_add(WrapFlow *f, const char *widget)
{
    strlist_push(&f->items, widget);
    f->row_of = util_xrealloc(f->row_of, f->items.n * sizeof *f->row_of);
    wrap_flow_layout(f, -1);
}

size_t wrap_flow_n_items(const WrapFlow *f)
{
    return f->items.n;
}

const char *wrap_flow_item(const WrapFlow *f, size_t i)
{
    return i < f->items.n ? f->items.v[i] : NULL;
}

size_t wrap_flow_n_rows(const WrapFlow *f)
{
    return f->rows;
}

size_t wrap_flow_row_of(const WrapFlow *f, size_t i)
{
    return i < f->items.n ? f->row_of[i] : SIZE_MAX;
}

int wrap_flow_width_now(WrapFlow *f)
{
    int width = size_now(f->tk, "width", f->path);
    if (width > 1)
        return width;

    int64_t want = 0;
    for (size_t i = 0; i < f->items.n; ++i)
        want += (int64_t)size_now(f->tk, "reqwidth", f->items.v[i]) + WRAP_FLOW_PAD;
    return want > INT_MAX ? INT_MAX : (int)want;
}

static void pending_layout(void *ctx)
{
    wrap_flow_layout(ctx, -1);
}

void wrap_flow_request_layout(WrapFlow *f)
{
    if (!f->pending)
        tkc_after_idle(f->tk, &f->pending, pending_layout, f);
}

void wrap_flow_layout(WrapFlow *f, int width)
{
    Tkc *tk = f->tk;
    const size_t n = f->items.n;
    const int available = width < 0 ? wrap_flow_width_now(f) : width;
    int *widths = n ? util_xmalloc(n * sizeof *widths) : NULL;
    for (size_t i = 0; i < n; ++i)
        widths[i] = size_now(tk, "reqwidth", f->items.v[i]) + WRAP_FLOW_PAD;
    f->rows = wrap_rows(widths, n, available, f->row_of);

    int y = 0;
    for (size_t first = 0; first < n;) {
        size_t end = first;
        int64_t want = 0;
        int height = 1;
        do {
            want += widths[end];
            height = maximum(height, size_now(tk, "reqheight", f->items.v[end]));
            ++end;
        } while (end < n && f->row_of[end] == f->row_of[first]);

        int extra = want < available ? (int)((available - want) / (int64_t)(end - first)) : 0;
        int x = 0;
        for (size_t i = first; i < end; ++i) {
            char xs[16], ys[16], ws[16], hs[16];
            snprintf(xs, sizeof xs, "%d", x + WRAP_FLOW_PAD / 2);
            snprintf(ys, sizeof ys, "%d", y);
            snprintf(ws, sizeof ws, "%d", widths[i] - WRAP_FLOW_PAD + extra);
            snprintf(hs, sizeof hs, "%d", height);
            TKC(tk, "place", f->items.v[i], "-x", xs, "-y", ys, "-width", ws, "-height", hs);
            x += widths[i] + extra;
        }
        y += height + 2;
        first = end;
    }
    free(widths);

    char height[16];
    snprintf(height, sizeof height, "%d", maximum(1, y));
    TKC(tk, f->path, "configure", "-height", height);
}
