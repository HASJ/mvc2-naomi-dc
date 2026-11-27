#ifndef MVC2EDITOR_COL_FLOW_H
#define MVC2EDITOR_COL_FLOW_H

#include "tkc.h"

#define COL_FLOW_MIN_CELL_WIDTH 440
#define WRAP_FLOW_PAD 4
int flow_columns(int width, int cells, int min_cell);
/* wrap_rows: row_of[i] is the row of item i; returns the number of rows */
size_t wrap_rows(const int *widths, size_t n, int available, size_t *row_of);
typedef struct ColumnFlow ColumnFlow;
ColumnFlow *column_flow_new(Tkc *tk, const char *parent, int min_cell);  /* packs itself: -fill x -anchor n */
const char *column_flow_path(const ColumnFlow *f);
const char *column_flow_cell(ColumnFlow *f);                             /* cell(): the new frame's path */
size_t column_flow_n_cells(const ColumnFlow *f);
const char *column_flow_cell_at(const ColumnFlow *f, size_t i);
int column_flow_cols(const ColumnFlow *f);
int column_flow_width_now(ColumnFlow *f);
void column_flow_layout(ColumnFlow *f, bool force, int width);           /* width below 0: width_now (None) */
typedef struct WrapFlow WrapFlow;
WrapFlow *wrap_flow_new(Tkc *tk, const char *parent);                    /* not managed */
const char *wrap_flow_path(const WrapFlow *f);
void wrap_flow_add(WrapFlow *f, const char *widget);
size_t wrap_flow_n_items(const WrapFlow *f);
const char *wrap_flow_item(const WrapFlow *f, size_t i);
size_t wrap_flow_n_rows(const WrapFlow *f);
size_t wrap_flow_row_of(const WrapFlow *f, size_t i);
int wrap_flow_width_now(WrapFlow *f);
void wrap_flow_request_layout(WrapFlow *f);
void wrap_flow_layout(WrapFlow *f, int width);   /* width below 0: width_now; the Python's force is never read */

#endif
