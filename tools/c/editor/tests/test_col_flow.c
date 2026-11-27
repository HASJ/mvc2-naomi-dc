#include "col_flow.h"
#include "fold_group.h"
#include "test.h"

#include <stdlib.h>
#include <string.h>

void suite_col_flow(void);

static void record_error(void *ctx, const char *message)
{
    (void)ctx;
    CHECK_STR_EQ(message, "");
}

static void geometry(Tkc *tk, const char *manager, const char *path, const char *option, const char *expected)
{
    TKC(tk, manager, "info", path);
    StrList args = tkc_result_list(tk);
    const char *value = NULL;
    for (size_t i = 0; i + 1 < args.n; i += 2)
        if (strcmp(args.v[i], option) == 0)
            value = args.v[i + 1];
    CHECK_STR_EQ(value, expected);
    strlist_free(&args);
}

static void column_geometry(Tkc *tk)
{
    ColumnFlow *flow = column_flow_new(tk, ".", COL_FLOW_MIN_CELL_WIDTH);
    const char *path = column_flow_path(flow);
    column_flow_layout(flow, true, 0);
    CHECK_INT_EQ(column_flow_cols(flow), 1);
    const char *a = column_flow_cell(flow);
    const char *b = column_flow_cell(flow);
    const char *c = column_flow_cell(flow);
    CHECK_INT_EQ(column_flow_n_cells(flow), 3);
    CHECK_STR_EQ(column_flow_cell_at(flow, 1), b);
    TKC(tk, "winfo", "children", path);
    StrList children = tkc_result_list(tk);
    CHECK_INT_EQ(children.n, 3);
    if (children.n == 3) {
        CHECK_STR_EQ(children.v[0], a);
        CHECK_STR_EQ(children.v[1], b);
        CHECK_STR_EQ(children.v[2], c);
    }
    strlist_free(&children);
    TKC(tk, "update", "idletasks");
    TKC(tk, "event", "generate", path, "<Configure>", "-width", "880");
    CHECK_INT_EQ(column_flow_cols(flow), 2);
    geometry(tk, "grid", a, "-row", "0");
    geometry(tk, "grid", b, "-column", "1");
    geometry(tk, "grid", c, "-row", "1");
    geometry(tk, "grid", c, "-column", "0");
    geometry(tk, "grid", a, "-sticky", "new");
    geometry(tk, "grid", a, "-padx", "2");
    column_flow_layout(flow, true, 5000);
    CHECK_INT_EQ(column_flow_cols(flow), 3);
    geometry(tk, "grid", c, "-row", "0");
    TKC(tk, "grid", "columnconfigure", path, "2", "-uniform");
    CHECK_STR_EQ(tkc_result(tk), "flowcell");
    TKC(tk, "grid", "columnconfigure", path, "2", "-weight");
    CHECK_STR_EQ(tkc_result(tk), "1");
    column_flow_layout(flow, true, 100);
    CHECK_INT_EQ(column_flow_cols(flow), 1);
    TKC(tk, "grid", "columnconfigure", path, "2", "-uniform");
    CHECK_STR_EQ(tkc_result(tk), "");
    TKC(tk, "grid", "columnconfigure", path, "2", "-weight");
    CHECK_STR_EQ(tkc_result(tk), "0");

    const char *wide = TKW(tk, "ttk::frame", a, "wide", "-width", "600");
    TKC(tk, "pack", wide);
    TKC(tk, "update", "idletasks");
    column_flow_layout(flow, true, 1000);
    CHECK_INT_EQ(column_flow_cols(flow), 1);
    tkc_destroy(tk, path);
}

static void wrap_geometry(Tkc *tk)
{
    WrapFlow *flow = wrap_flow_new(tk, ".");
    const char *path = wrap_flow_path(flow);
    wrap_flow_layout(flow, -1);
    CHECK_INT_EQ(wrap_flow_n_rows(flow), 0);
    TKC(tk, path, "cget", "-height");
    CHECK_STR_EQ(tkc_result(tk), "1");
    for (size_t i = 0; i < 4; i++)
        wrap_flow_add(flow, TKW(tk, "ttk::frame", path, "item", "-width", "200", "-height", "30"));
    CHECK_INT_EQ(wrap_flow_n_items(flow), 4);
    wrap_flow_layout(flow, 100);
    CHECK_INT_EQ(wrap_flow_n_rows(flow), 4);
    for (size_t i = 0; i < 4; i++)
        CHECK_INT_EQ(wrap_flow_row_of(flow, i), i);
    wrap_flow_layout(flow, 5000);
    CHECK_INT_EQ(wrap_flow_n_rows(flow), 1);
    wrap_flow_layout(flow, 700);
    CHECK_INT_EQ(wrap_flow_n_rows(flow), 2);
    const char *xs[] = { "2", "235", "468", "2" };
    for (size_t i = 0; i < 4; i++) {
        const char *item = wrap_flow_item(flow, i);
        CHECK_INT_EQ(wrap_flow_row_of(flow, i), i == 3);
        geometry(tk, "place", item, "-x", xs[i]);
        geometry(tk, "place", item, "-y", i == 3 ? "32" : "0");
        geometry(tk, "place", item, "-width", i == 3 ? "696" : "229");
        geometry(tk, "place", item, "-height", "30");
    }
    TKC(tk, path, "cget", "-height");
    CHECK_STR_EQ(tkc_result(tk), "64");
    tkc_destroy(tk, path);
}

static void count_layout(void *ctx, int argc, const char *const *argv)
{
    (void)argc;
    (void)argv;
    ++*(int *)ctx;
}

static void pending_layout(Tkc *tk)
{
    WrapFlow *flow = wrap_flow_new(tk, ".");
    const char *path = wrap_flow_path(flow);
    FoldGroup *g = fold_group_new(tk, path, "Timing", NULL, NULL);
    const char *wide = TKW(tk, "ttk::frame", fold_group_body(g), "wide", "-width", "300");
    TKC(tk, "pack", wide);
    wrap_flow_add(flow, fold_group_path(g));
    wrap_flow_add(flow, TKW(tk, "ttk::frame", path, "item", "-width", "150", "-height", "30"));
    TKC(tk, "update", "idletasks");
    CHECK(wrap_flow_width_now(flow) > 400);
    wrap_flow_layout(flow, 400);
    CHECK_INT_EQ(wrap_flow_n_rows(flow), 2);
    int layouts = 0;
    const char *trace = tkc_command_args(tk, path, count_layout, &layouts);
    TKC(tk, "trace", "add", "execution", path, "enter", trace);
    fold_group_toggle(g);
    wrap_flow_request_layout(flow);
    wrap_flow_request_layout(flow);
    wrap_flow_request_layout(flow);
    CHECK_INT_EQ(wrap_flow_n_rows(flow), 2);
    TKC(tk, "update", "idletasks");
    CHECK_INT_EQ(layouts, 1);
    CHECK(wrap_flow_width_now(flow) < 400);
    CHECK_INT_EQ(wrap_flow_n_rows(flow), 1);
    wrap_flow_request_layout(flow);
    tkc_destroy(tk, path);
    TKC(tk, "update", "idletasks");
}

void suite_col_flow(void)
{
    CHECK_INT_EQ(flow_columns(880, 3, 440), 2);
    CHECK_INT_EQ(flow_columns(879, 3, 440), 1);
    CHECK_INT_EQ(flow_columns(5000, 3, 440), 3);
    CHECK_INT_EQ(flow_columns(5000, 0, 440), 1);
    CHECK_INT_EQ(flow_columns(0, 3, 440), 1);
    CHECK_INT_EQ(flow_columns(-1, 3, 440), 1);
    CHECK_INT_EQ(flow_columns(5, 3, 0), 3);
    CHECK_INT_EQ(flow_columns(5000, -2, 440), 1);

    size_t rows[3];
    const int equal[] = {100, 100, 100};
    CHECK_INT_EQ(wrap_rows(equal, 3, 250, rows), 2);
    CHECK_MEM_EQ(rows, ((size_t[]){0, 0, 1}), sizeof rows);
    CHECK_INT_EQ(wrap_rows(equal, 3, 50, rows), 3);
    CHECK_MEM_EQ(rows, ((size_t[]){0, 1, 2}), sizeof rows);
    CHECK_INT_EQ(wrap_rows(equal, 3, 300, rows), 1);
    CHECK_MEM_EQ(rows, ((size_t[]){0, 0, 0}), sizeof rows);
    CHECK_INT_EQ(wrap_rows((int[]){10, 400, 10}, 3, 100, rows), 3);
    CHECK_INT_EQ(wrap_rows(NULL, 0, 100, NULL), 0);

    char *error = NULL;
    Tkc *tk = tkc_new(true, &error);
    CHECK_STR_EQ(error, NULL);
    free(error);
    if (!tk)
        return;
    tkc_set_error_handler(tk, record_error, NULL);
    column_geometry(tk);
    wrap_geometry(tk);
    pending_layout(tk);
    tkc_free(tk);
}
