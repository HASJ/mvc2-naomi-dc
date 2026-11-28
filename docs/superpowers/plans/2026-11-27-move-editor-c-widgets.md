# The move editor in C, stage 2 (the small widgets): implementation plan

> **For the workers:** each task below is one brief from the supervisor (Spindle). A worker never commits, stages or tags: the supervisor commits each task after its report, one commit per task (`tools/c/build/mod_version bump minor`, subject starting with the new version, then `mod_version tag`). Markers: `[]` to do, `[/]` in progress, `[-]` deferred, `[x]` done; the supervisor keeps them current in this file.

**Status (2026-11-27): Stage 2 complete and accepted by the user (`mv-8mk.1.12`); Stage 2 findings recorded and Stage 3 planned (`mv-8mk.1.13`).**

**Goal:** the six small widget modules of the Python editor exist in C on the bridge, each with its suite: the tooltips, the folding group, the two flow layouts, the movelist table, the move tree with its search, and the keyboard commands that need no panel yet. The shell gets its tooltips and its key sheet (F1).

**Architecture:** one C module per Python module, in `tools/c/editor/`. A widget is a heap struct made by `<module>_new` and owned by its Tk widget: the module frees it when the widget is destroyed, so no caller frees one. What the Python keeps on the widget object (`_mv_tooltip`) and in a module global (`TIP_COLORS`) is kept in one object, `Tips`, that the `App` holds. The bridge first gets the four things these modules need and it lacks.

**Tech stack:** as stage 1 (C11, gcc of `C:/msys64/mingw32`, Tcl/Tk 8.6.18, CMake with Ninja, the runner and helpers of `tools/c`).

**Spec:** `docs/superpowers/specs/2026-11-26-move-editor-c-design.md`, step 3 of its order of work. The facts about the six Python modules (every signature, binding, timer and test case, with line numbers) are in Nozzle's inventory N-4, `docs/superpowers/specs/2026-11-27-move-editor-c-widgets-inventory.md`.

## Global constraints

- C11, 0 warnings, no C++, no new Python. Lines stay within 120 columns.
- Tcl/Tk 8.6.18 from the installed MSYS2 packages; no other new dependency. Only `tools/c/editor/tkc.c` includes `tcl.h` or `tk.h`. No Tcl call is made from a second thread.
- No Tcl script text in C: a callback is a command the bridge made, and what C passes to Tk is words.
- Labels, sizes, delays, colours and messages are the Python's: copy each literal from the Python source the task names. A non-ASCII literal (the fold marks U+25BE and U+25B8, the shared mark) is written as the `\x` escapes of its UTF-8 bytes with the code point in a comment. Do not run the Python tests and do not edit a Python file.
- **Who owns a widget's struct:** the widget. `<module>_new` registers one `tkc_on_destroy` on its outermost widget; that function cancels the struct's timers, drops its variables, takes it out of any registry and frees it. After the widget is gone no function of the module may be called with the struct. At `tkc_free` no callback runs, so what is alive then is not freed (the process ends there).
- A callback of the caller (`on_pick`, `on_edit`, `on_change`) may change or destroy the widget that calls it: the module reads nothing of its own state after the call that it has not checked again, and what it hands the callback stays valid until the callback returns.
- A private attribute of the Python that a ported case reaches into (`_rows`, `_editor`, `_win`) has a read function in the C header, named in the task's "Produces". Nothing else is exposed.
- No test shows a window or takes the focus: every test root is made withdrawn (`tkc_new(true, ...)`), and no test opens a message box. An event is made with `event generate`. Where Tk 8.6 gives nothing on a withdrawn root (a `bbox`, an event), the case is reported with what was tried; no window is shown to make it pass.
- Tests write only under `test_tmp()`. No test reads or writes `tools/move_editor/editor_state.json`. The suites use made-up trees and rows, not a real character's (the user's ruling on the tests); where the real data decides, one comparison against the Python is run once and not kept as a test.
- A worker builds only in its own directory outside the repo, writes only the files of its task, and does not edit `tools/c/README.md` or `.agent/knowledge.json` (the README text goes in the report).
- The window tests are written by behaviour: each thing the user can do with the widget, and what they then see or what the caller is told, has one check. A Python case that is ported keeps its method's name and names its class in a comment; one that waits for a later stage is listed in the report with the reason.
- Each code delivery is read once by the reviewer (Ohm) before the commit; the supervisor decides what is corrected, and the writer corrects it.

## Review focus

What the design implies and the Python cases do not exercise, most likely first. Each has its test in the task named.

1. A widget goes away while something of it is pending: a tip armed, a search typed less than 120 ms ago, a layout waiting for idle, the go-to box closed while its variable is traced. Nothing runs on a freed struct (Tasks 1, 2, 3, 5, 6).
2. A handler destroys the widget whose event it handles: the cell editor on Return, Tab, Escape and on the focus leaving (which also arrives while it is being destroyed), the go-to box on Return and on Escape (the window's own Escape binding is next in the bind tags). Each runs once and no command of a dead widget is called (Tasks 4, 6).
3. The caller's callback changes the widget under it: `on_edit` fills the table again with other rows, `on_pick` sets another tree, `on_change` folds another group (Tasks 3, 4, 5).
4. Text with spaces, braces, `$`, `[`, quotes, a newline or non-ASCII letters in a tooltip, a cell, a move's name, a note or the search: it reaches Tk as one word and is read back unchanged (Tasks 2, 4, 5).
5. Nothing to show and too much: a tree with no folder, a search that matches nothing, a table with no row, a row with no cell that can be edited, more than 200 matches in the go-to box, a flow with no cell or one pixel wide (Tasks 3 to 6).

Also measured once, in Task 1: what a widget that is made and destroyed leaves behind until `tkc_free` (the names of its path and commands). A tip shown, a cell edited and a box opened each make widgets; if one of them costs more than about 1 KB that is never given back, the bridge gets a way to give the names back before Task 2 starts.

## Not in this stage

- The key dispatcher of `app.py` (`_key_actions`, `_bind_shortcuts`, `_on_key_event`, `press_key`, lines 632 to 767): the first task of stage 3, when the tree and the canvas it binds on are in the window. Until then the keys of this stage run from the menus and the tests call the functions.
- The commands of `key_actions.py` that act on a panel the window does not have yet: the inspector's tabs (`key_inspector` and its two), the box keys (`_frame_slots`, `key_box_*`, `_nudge_box`, `_box_undo`), the layers and the zoom. They are added to `key_actions.c` in the stage that builds the inspector and the canvas.
- The panes of the Move workspace that hold the tree, `char_panel`, the tooltips of widgets the shell does not have.
- Message boxes, photo images and the worker thread: the bridge gets each in the stage whose module first needs it.

## Order and writers

Task 1 first (Axle). Then Tasks 2 (Plug), 3 (Abacus) and 4 (Axle) at the same time: they share no file. Task 5 (Plug) after Task 2, Task 6 (Axle) after Tasks 2 and 5, Task 7 last. Nozzle writes and runs the Python side of the two comparisons (Tasks 2 and 5). Ohm reads each delivery once.

---

### Task 1: what the bridge lacks for the widgets

**Files:**
- Modify: `tools/c/editor/tkc.h`, `tools/c/editor/tkc.c`
- Test: `tools/c/editor/tests/test_tkc_events.c` (suite `tkc_events`, new cases)

**Interfaces:**
- Consumes: the bridge of stage 1.
- Produces:

```c
/* As tkc_command, but fn gets the words Tk appends to the command (a scrollbar's first and last). The strings end
 * with the call. */
typedef void (*TkcArgsFn)(void *ctx, int argc, const char *const *argv);
const char *tkc_command_args(Tkc *tk, const char *owner, TkcArgsFn fn, void *ctx);
/* "after idle": fn once, when Tk is next idle. The slot rules of tkc_after; tkc_after_cancel cancels it too. */
void tkc_after_idle(Tkc *tk, TkcTimer **slot, TkcFn fn, void *ctx);
/* Removes the variable's traces (none runs again; one that is running ends its call) and unsets the variable. A name
 * tkc_var did not give is nothing. */
void tkc_var_drop(Tkc *tk, const char *var);
/* fn once when the widget is destroyed, by tkc_destroy of it or of a widget above it, by a Tcl "destroy" or by the
 * window manager; not at tkc_free. Other <Destroy> bindings of the widget stay. For a toplevel, the <Destroy> of a
 * widget inside it does not run fn. fn may not use the widget. */
void tkc_on_destroy(Tkc *tk, const char *path, TkcFn fn, void *ctx);
```

- [x] **Step 1: write the cases.**

```c
/* test_a_command_gets_the_words_tk_appends */
const char *c = tkc_command_args(tk, NULL, note_args, &log);   /* note_args appends "<argc>:" and each word in <> */
TKC(tk, c);                               CHECK_STR_EQ(log, "0:");
TKC(tk, c, "0.25", "0.75");               CHECK_STR_EQ(log, "0:2:<0.25><0.75>");
TKC(tk, c, "a b", "{", "$x [y]", "");     /* four words, each unchanged, the empty one too */

/* test_an_idle_call_runs_once_when_tk_is_idle */
tkc_after_idle(tk, &slot, bump, &n);      CHECK(slot != NULL && n == 0);
TKC(tk, "update", "idletasks");           CHECK(slot == NULL && n == 1);
TKC(tk, "update", "idletasks");           CHECK_INT_EQ(n, 1);
tkc_after_idle(tk, &slot, bump, &n); tkc_after_cancel(tk, &slot); TKC(tk, "update", "idletasks"); CHECK_INT_EQ(n, 1);
/* and: fn arms its own slot again and runs at the next idle, not in a loop inside one "update idletasks";
 * tkc_free with an idle call pending runs nothing and sets the slot to NULL */

/* test_a_dropped_variable_has_no_trace */
const char *v = tkc_var(tk, "goto_var"); tkc_var_trace(tk, v, bump, &n);
tkc_var_set(tk, v, "a");                  CHECK_INT_EQ(n, 1);
tkc_var_drop(tk, v);
TKC(tk, "info", "exists", v);             CHECK_STR_EQ(tkc_result(tk), "0");
TKC(tk, "set", v, "b");                   CHECK_INT_EQ(n, 1);   /* Tcl makes the variable again: no trace on it */
/* and: a trace that drops its own variable; a second trace of the same variable after it does not run;
 * 1,000 rounds of tkc_var, tkc_var_trace, tkc_var_drop leave "info vars ::mv::*" as it was */

/* test_on_destroy_runs_once_however_the_widget_goes */
/* a frame with tkc_destroy; a frame under a frame with tkc_destroy of the outer one; a frame with TKC(tk, "destroy",
 * path); a toplevel holding three frames: its fn runs once, when the toplevel goes; a tkc_bind of <Destroy> made
 * before and one made after tkc_on_destroy both still run; fn that calls tkc_destroy of another widget with its own
 * fn; two tkc_on_destroy on one widget run both; none runs at tkc_free */
```

- [x] **Step 2: build; the suite fails to link.**
- [x] **Step 3: write the four functions.** `tkc_after_idle` is `Tcl_DoWhenIdle` with the timer record of `tkc_after`; `tkc_on_destroy` is a `<Destroy>` binding added with "+" whose handler compares `%W` with the path.
- [x] **Step 4: measure once** (a throwaway program, not kept): 10,000 rounds of a frame made with `TKW`, one `tkc_command` owned by it, one `tkc_bind` on it, one `tkc_on_destroy`, then `tkc_destroy`. Report the private bytes before and after, per round. State the result in `tkc.h` beside "The strings live until tkc_free".
- [x] **Step 5: run** `<build>\move_editor_tests.exe tkc tkc_events`. Expected: `0 failures`.
- [x] **Step 6: report.**

---

### Task 2: `tooltip`

**Files:**
- Create: `tools/c/editor/tooltip.h`, `tools/c/editor/tooltip.c` (the tips and the walk), `tools/c/editor/tooltip_texts.c` (the tables of `tooltip.py` lines 155 to 511)
- Test: `tools/c/editor/tests/test_tooltip.c` (suite `tooltip`)

**Interfaces:**
- Consumes: Task 1 (`tkc_on_destroy`).
- Produces:

```c
typedef struct Tips Tips;             /* TIP_COLORS and every widget's _mv_tooltip, for one Tkc */
typedef struct ToolTip ToolTip;       /* freed with its widget */
typedef struct PointerTip PointerTip; /* freed with its widget */

Tips *tips_new(Tkc *tk);              /* the colours of tooltip.py:9 */
void tips_free(Tips *tips);           /* no Tk call; NULL allowed */
void tips_set_colors(Tips *tips, const char *bg, const char *fg);   /* set_tip_colors */
/* show_tip_window: the path of the new toplevel under master; the caller destroys it. malloc'ed. */
char *tips_show_window(Tips *tips, const char *master, const char *text, int x, int y, int wrap_px);

ToolTip *tooltip_new(Tips *tips, const char *widget, const char *text, int delay_ms, int wrap_px);
ToolTip *tooltip_attach(Tips *tips, const char *widget, const char *text);   /* attach_tooltip: 400 ms, 340 px */
ToolTip *tooltip_of(const Tips *tips, const char *widget);  /* widget._mv_tooltip (the last one made); NULL */
bool tooltip_has(const Tips *tips, const char *widget);     /* has_tooltip: one with a text that is not empty */
const char *tooltip_text(const ToolTip *t);
void tooltip_set_text(ToolTip *t, const char *text);        /* set_text; a tip on the screen is not redrawn */
void tooltip_set_delay(ToolTip *t, int delay_ms);
const char *tooltip_window(const ToolTip *t);               /* _win: NULL while no tip is shown */
void tooltip_hide(ToolTip *t);                              /* _hide */

PointerTip *pointer_tip_new(Tips *tips, const char *widget, int delay_ms, int wrap_px);
/* point(key, text, x_root, y_root); key NULL is the Python's None. The key and the text are copied. */
void pointer_tip_point(PointerTip *p, const char *key, const char *text, int x_root, int y_root);
void pointer_tip_hide(PointerTip *p);
const char *pointer_tip_text(const PointerTip *p);          /* "" when none */
const char *pointer_tip_window(const PointerTip *p);        /* NULL while no tip is shown */
void pointer_tip_set_delay(PointerTip *p, int delay_ms);

const char *tooltip_field(const char *key);                 /* FIELD_TOOLTIPS.get(key), "Read by" lines added; NULL */
extern const char *const TOOLTIP_FIELD_KEYS[];              /* the keys, in the dict's order */
extern const size_t TOOLTIP_N_FIELDS;
bool tooltip_field_unknown(const char *key);                /* key in UNKNOWN_FIELDS */
int tooltips_apply(Tips *tips, const char *container);      /* apply_tooltips: how many tips it added */
```

Where the C differs, to be stated in `tooltip.h`: `apply_tooltips` takes a dict from each variable's Tcl name to its attribute name, which the Python builds from `vars(self)`; the C reads the attribute name from the variable's own name (`::mv::var_x`, also `::mv::var_x.2`, is `var_x`), since `tkc_var` names every variable after its attribute. The walk follows every child `winfo children` lists (tkinter's leaves out the windows tkinter did not make: a menubar's clones, a combobox's drop-down); none of those has a text or a variable the rules give a tip to.

- [x] **Step 1: write the suite.** Ported from `test_tooltips.py`, class `TooltipTextTests` (lines 162 to 192), all six: `test_game_fields_say_where_the_game_reads_them`, `test_read_by_lines_name_a_source_file`, `test_unknown_fields_say_so_plainly`, `test_unknown_fields_name_the_reader_or_say_none`, `test_rewritten_hit_box_tips_state_the_game_arithmetic`, `test_apply_tooltips_never_replaces_an_existing_tip`. The plan's own, by behaviour:

```c
/* test_a_tip_shows_after_its_delay_under_the_widget */
ToolTip *t = tooltip_new(tips, lbl, "two\nlines {x} $y", 0, 340);
TKC(tk, "event", "generate", lbl, "<Enter>"); tkc_update(tk);
const char *w = tooltip_window(t);        CHECK(w != NULL);
TKC(tk, "wm", "overrideredirect", w);     CHECK_STR_EQ(tkc_result(tk), "1");
/* the window is at +(rootx + 14)+(rooty + height + 4) of the widget; its one child is a label with the text
 * unchanged, -justify left, -wraplength 340, -relief solid, -borderwidth 1, -padx 6, -pady 4, -font {{Segoe UI} 9}
 * and the two colours last given to tips_set_colors */

/* test_leave_and_a_button_press_hide_it:        <Leave>, then again <Enter> and <ButtonPress>: tooltip_window NULL */
/* test_an_empty_text_shows_nothing:             text "": <Enter>, update: no window; tooltip_has is false */
/* test_set_text_changes_the_next_tip_only:      the shown label keeps its text; hide, <Enter>: the new text */
/* test_a_delay_is_waited:                       delay 400: <Enter>, update: no window yet */
/* test_a_second_tooltip_is_the_one_found:       tooltip_of gives the second; <Enter> arms both, as the Python */
/* test_a_widget_destroyed_with_a_tip_armed:     delay 30: <Enter>, tkc_destroy, 60 ms of update: no window, no error
 *                                               handler call; tooltip_of is NULL */
/* test_a_widget_destroyed_with_its_tip_shown:   the tip's window is gone with it ("winfo exists" 0) */
/* test_the_pointer_tip_follows_its_key:         point("a", "note", 100, 200): after the delay a window at +114+218;
 *                                               the same key and text again: the same window; point("b", "other"):
 *                                               the first window is gone, pointer_tip_text is "other"; point(NULL, ""):
 *                                               hidden, text "" */
/* test_the_pointer_tip_hides_the_widgets_own_tip: a shown ToolTip of the same widget is hidden by point */
/* test_the_walk_gives_tips_by_variable_text_and_label: one frame per rule of apply_tooltips (lines 543 to 594), each
 *                                               with widgets made for it: an entry on ::mv::var_<a key of the table>;
 *                                               an alias of VAR_ALIASES; a label, a button and a checkbutton with a
 *                                               text of TEXT_TIPS and one with a prefix of PREFIX_TIPS; an entry after
 *                                               a label; a second entry after it when "<key>_2" exists and when not;
 *                                               a frame inside a frame; the count returned; a second run adds 0 */
```

- [x] **Step 2: build; the suite fails to link.**
- [x] **Step 3: write `tooltip.c` and `tooltip_texts.c`** from `tools/move_editor/tooltip.py`. The tables are copied text for text; `_with_read_by` and the six overrides of lines 445 to 450 are applied in the table itself or once at first use.
- [x] **Step 4: compare the texts once.** A throwaway C program prints every key of `TOOLTIP_FIELD_KEYS` with `tooltip_field` of it, then `TEXT_TIPS`, `PREFIX_TIPS`, `VAR_ALIASES` and `UNKNOWN_FIELDS`, one JSON string per line; Nozzle's Python script prints the same from `tooltip.py` (`python -I -B`, an import and a print, no test). Expected: the two outputs are equal byte for byte.
- [x] **Step 5: run** `<build>\move_editor_tests.exe tooltip`. Expected: `0 failures`. If `event generate` of `<Enter>` does nothing on a withdrawn root in Tk 8.6, report it.
- [x] **Step 6: report.**

---

### Task 3: `fold_group` and `col_flow`

**Files:**
- Create: `tools/c/editor/fold_group.h`, `fold_group.c`, `col_flow.h`, `col_flow.c`
- Test: `tools/c/editor/tests/test_fold_group.c` (suite `fold_group`), `test_col_flow.c` (suite `col_flow`)

**Interfaces:**
- Consumes: Task 1 (`tkc_on_destroy`, `tkc_after_idle`).
- Produces:

```c
/* fold_group.h */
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

/* col_flow.h */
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
```

- [x] **Step 1: write the two suites.**

```c
/* suite col_flow */
/* test_flow_columns (the values of test_inspector_cells_reflow_by_width, Polish14Tests, and the edges) */
CHECK_INT_EQ(flow_columns(880, 3, 440), 2);   CHECK_INT_EQ(flow_columns(879, 3, 440), 1);
CHECK_INT_EQ(flow_columns(5000, 3, 440), 3);  CHECK_INT_EQ(flow_columns(5000, 0, 440), 1);
CHECK_INT_EQ(flow_columns(0, 3, 440), 1);     CHECK_INT_EQ(flow_columns(-1, 3, 440), 1);
CHECK_INT_EQ(flow_columns(5, 3, 0), 3);       CHECK_INT_EQ(flow_columns(5000, -2, 440), 1);

/* test_wrap_rows_puts_items_side_by_side_only_while_they_fit (Polish14Tests: its table, and these) */
size_t r[4];
CHECK_INT_EQ(wrap_rows((int[]){100, 100, 100}, 3, 250, r), 2);  /* r is 0 0 1 */
CHECK_INT_EQ(wrap_rows((int[]){100, 100, 100}, 3, 50, r), 3);   /* 0 1 2: an item wider than the row is alone */
CHECK_INT_EQ(wrap_rows((int[]){100, 100, 100}, 3, 300, r), 1);  /* 0 0 0 */
CHECK_INT_EQ(wrap_rows((int[]){10, 400, 10}, 3, 100, r), 3);    /* 0 1 2 */
CHECK_INT_EQ(wrap_rows(NULL, 0, 100, r), 0);

/* test_inspector_cells_reflow_by_width (Polish14Tests): three empty cells; layout(true, 880): cols 2 and "grid info"
 * gives rows 0 0 1, columns 0 1 0, -sticky new, -padx 2; layout(true, 5000): cols 3, one row; layout(true, 100): cols
 * 1; columns 0 to max(old, new, 3) - 1 have -weight 1 -uniform flowcell when used and 0 and "" when not */
/* test_inspector_cells_are_made_in_reading_order (Polish14Tests): "winfo children" is the cells in order */
/* test_inspector_column_width_follows_the_content (Polish14Tests): a cell holding a frame 600 wide: layout(true,
 * 1000) gives 1 column (each cell wants 604) */
/* test_a_configure_event_lays_out_with_its_width: event generate <Configure> -width 880 on the flow: cols 2 */
/* test_frame_field_groups_wrap_with_the_width_and_keep_reading_order (Polish14Tests): four frames 200 by 30 added;
 * wrap_flow_layout(f, 100): rows 0 1 2 3; (f, 5000): one row; (f, 700): rows 0 0 0 1 and, from col_flow.py:117-134,
 * "place info" of the items: -x 2 235 468 2, -y 0 0 0 32, -width 229 229 229 696, -height 30; the flow's -height
 * is 64 */
/* test_folding_groups_lets_more_fit_on_a_row (Polish14Tests): with FoldGroups as items, folding them lowers the
 * number of rows after wrap_flow_request_layout and an "update idletasks" */
/* test_requests_are_one_layout: three wrap_flow_request_layout, one "update idletasks": one layout (count it with a
 * <Configure> of an item, or by the rows changing once) */
/* test_a_flow_destroyed_with_a_layout_waiting: request, tkc_destroy, "update idletasks": no error handler call */
/* test_an_empty_flow: no cell and no item: layout runs, cols 1, rows 0, -height 1 */

/* suite fold_group */
/* test_frame_groups_fold_by_click_enter_and_space (Polish14Tests): the header's text is the open mark, a space and
 * the title; -takefocus 1, -cursor hand2, -style Plain.TLabel; it is the labelframe's -labelwidget; <Button-1> on
 * the header folds: fold_group_folded, the folded mark, "winfo manager" of the body is "" and the stub is packed;
 * <Return>, <KP_Enter> and <space> each toggle; <FocusIn> gives -style Accent.TLabel, <FocusOut> Plain.TLabel */
/* test_the_keys_stop_at_the_header: a binding of <Return> on "all" counts 0 after the header's <Return> ("break") */
/* test_on_change_is_told_once_per_change: set_folded(true, true) twice: one call with the group; (false, false): none */
/* test_on_change_may_fold_another_group_or_destroy_this_one */
```

- [x] **Step 2: build; the suites fail to link.**
- [x] **Step 3: write the two modules** from `tools/move_editor/fold_group.py` and `col_flow.py`, call for call.
- [x] **Step 4: run** `<build>\move_editor_tests.exe fold_group col_flow`. Expected: `0 failures`.
- [x] **Step 5: report.**

---

### Task 4: `movelist_table`

**Files:**
- Create: `tools/c/editor/movelist_table.h`, `movelist_table.c`
- Test: `tools/c/editor/tests/test_movelist_table.c` (suite `movelist_table`)

**Interfaces:**
- Consumes: Task 1 (`tkc_on_destroy`, `tkc_after_idle`, `tkc_var_drop`).
- Produces:

```c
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
```

Not ported, with the reason for `movelist_table.h`: `MlRow.signature` and `_sig` (no caller and no reader in the Python). The row a callback gets is a copy that lives until the callback returns, also when the callback fills the table again.

- [x] **Step 1: write the suite** on made-up rows (two sections, three rows, one of them with a cell that cannot be edited). The six cases of `Polish14Tests` at `test_polish14.py` lines 188 to 268 are the model; what they check of the app (undo, the override, the status line) waits for the Movelist workspace. By behaviour:

```c
/* test_the_view_has_the_six_columns: -columns {name properties input setup c m}, -show {tree headings}, -selectmode
 * browse, -height 14; "#0": -width 150 -minwidth 90 -stretch 0; the six: -width 190 230 110 150 110 90, -minwidth 50,
 * -stretch 1 1 0 0 0 0, -anchor w; the headings are the Python's */
/* test_the_table_lists_every_row_of_the_page: the sections are "sec0", "sec1", open, in the order first seen; the
 * rows "row0" to "row2" under their section, six values each, a missing one "" */
/* test_the_same_keys_are_updated_in_place: set_rows with the same keys in the same order and other values: the iids
 * and the selection stay, the values change, on_pick is not called; other keys: rebuilt, the selection kept by key;
 * no rows: the view is empty */
/* test_picking_a_table_row_selects_the_move_and_the_selection_follows: select_key does not call on_pick; a
 * <<TreeviewSelect>> by the user does, once, with the row; pick(key) selects and calls on_pick; select_key(NULL)
 * clears; an unknown key is nothing */
/* test_enter_on_a_row_opens_the_editor_and_a_cell_without_a_place_is_refused: <Return>, <KP_Enter> and <F2> on the
 * view open "name" (or the column last clicked when it can be edited); begin_edit on "c" or "m", or on a cell the
 * row does not allow: on_blocked once with the row and the column, false, no editor; an unknown row or column: false,
 * no callback */
/* test_editing_a_cell_goes_through_on_edit: begin_edit(row1, "input"): an entry over the cell holding the cell's
 * text, all of it selected; set_entry_text("236 + P {x} $y"); commit: on_edit once with the row, "input" and that
 * text unchanged; the editor is gone */
/* test_esc_cancels_and_an_unchanged_cell_makes_no_call: <Escape> in the entry: no on_edit; commit of the same text:
 * no on_edit */
/* test_tab_goes_to_the_next_cell_of_the_row: <Tab> in "name" commits and, after an "update idletasks", edits
 * "properties", then "input", then "setup", then nothing; a column the row does not allow is passed over */
/* test_the_focus_leaving_commits: <FocusOut> on the entry commits once, also though the destroy sends it again */
/* test_on_edit_may_fill_the_table_again: on_edit calls set_rows with other rows, and with none: the row it was given
 * is still readable inside the call, nothing fails after it, a waiting Tab goes to the row's key when it still exists */
/* test_begin_edit_during_an_edit_drops_the_first: no on_edit for the first (the Python cancels it) */
/* test_the_table_destroyed_during_an_edit: no error handler call; the editor's variable is gone */
/* test_a_double_click_on_a_cell_opens_it: needs "identify region" and "bbox" on a withdrawn root; report if Tk 8.6
 * gives none, with the fallback box the Python has at movelist_table.py:199 */
```

- [x] **Step 2: build; the suite fails to link.**
- [x] **Step 3: write `movelist_table.c`** from `tools/move_editor/movelist_table.py`. The cell editor's variable is made per edit and dropped with it.
- [x] **Step 4: run** `<build>\move_editor_tests.exe movelist_table`. Expected: `0 failures`.
- [x] **Step 5: report.**

---

### Task 5: `move_tree_view`

**Files:**
- Create: `tools/c/editor/move_tree_view.h`, `move_tree_view.c`
- Test: `tools/c/editor/tests/test_move_tree_view.c` (suite `move_tree_view`)

**Interfaces:**
- Consumes: Task 1 (`tkc_command_args` for the tree's `-yscrollcommand`, `tkc_var_drop`, `tkc_on_destroy`), Task 2 (`Tips`, `PointerTip`), `SgTree`, `SgFolder`, `SgEntry`, `SgItem` of `tools/c/lib/state_groups.h`, `Theme`.
- Produces:

```c
/* The matching, with no Tk (the go-to box uses it too). */
StrList mtv_item_terms(const SgItem *item);
StrList mtv_entry_terms(const SgEntry *entry);
typedef struct { const SgEntry *entry; const SgItem **items; size_t n_items; } MtvRow;
typedef struct { const SgFolder *folder; MtvRow *rows; size_t n_rows; } MtvFolder;
typedef struct { MtvFolder *v; size_t n; } MtvFiltered;
MtvFiltered mtv_filter_tree(const SgTree *tree, const char *query);
void mtv_filtered_free(MtvFiltered *f);
typedef struct { char *label; const SgEntry *entry; const SgItem *item; } MtvMatch;   /* item NULL: the entry's row */
typedef struct { MtvMatch *v; size_t n; } MtvMatches;
#define MTV_MATCH_LIMIT 200
MtvMatches mtv_match_list(const SgTree *tree, const char *query, size_t limit);
void mtv_matches_free(MtvMatches *m);

typedef struct MoveTreeView MoveTreeView;
typedef void (*MtvPickFn)(void *ctx, const SgEntry *entry, const SgItem *item);   /* item NULL: an entry row */
MoveTreeView *move_tree_view_new(Tkc *tk, Tips *tips, const char *parent, MtvPickFn on_pick, void *ctx);
const char *move_tree_view_path(const MoveTreeView *v);
const char *move_tree_view_view(const MoveTreeView *v);          /* the ttk::treeview */
const char *move_tree_view_ent_search(const MoveTreeView *v);
const char *move_tree_view_status(const MoveTreeView *v);
const char *move_tree_view_scrollbar(const MoveTreeView *v);     /* _ys */
const char *move_tree_view_var_search(const MoveTreeView *v);
PointerTip *move_tree_view_row_tip(const MoveTreeView *v);
const SgTree *move_tree_view_tree(const MoveTreeView *v);
void move_tree_view_apply_theme(MoveTreeView *v, const Theme *th);   /* NULL: "#7a8699" */
/* The caller keeps the tree alive until the next set_tree or the view's end; NULL allowed. */
void move_tree_view_set_tree(MoveTreeView *v, const SgTree *tree);
void move_tree_view_render(MoveTreeView *v);
void move_tree_view_focus_search(MoveTreeView *v);
void move_tree_view_set_search(MoveTreeView *v, const char *text);
bool move_tree_view_goto(MoveTreeView *v, const SgEntry *entry, const SgItem *item);
void move_tree_view_pick_focused(MoveTreeView *v);
void move_tree_view_fold(MoveTreeView *v, bool opened);
void move_tree_view_pick(MoveTreeView *v, const char *iid);
/* find(key, kind, ref, prefer_entry): each NULL is the Python's None; the iid, or NULL */
const char *move_tree_view_find(const MoveTreeView *v, const char *key, const char *kind, const int64_t *ref,
                                const SgEntry *prefer_entry);
void move_tree_view_highlight(MoveTreeView *v, const char *iid);     /* NULL is nothing */
StrList move_tree_view_iids(const MoveTreeView *v, const char *kind);   /* "entry" or "item" */
/* _rows[iid]: false for a folder or an unknown iid; *item is NULL for an entry row */
bool move_tree_view_row(const MoveTreeView *v, const char *iid, const SgEntry **entry, const SgItem **item);
```

- [x] **Step 1: write the suite** on a made-up tree: two folders; entries with and without an input; items of the three kinds (anim, hit, ver), one with a note, one that is an effect, one shared by two entries. The expected values of the matching are worked out from `move_tree_view.py` lines 19 to 71. The Python cases, all on the widget alone: the two of `MoveTreeViewRowTests` and the twelve of `MoveTreeViewNoteTipTests` (`test_move_tree_view.py`, the names kept); of `test_keyboard2.py` `test_goto_with_a_search_active_clears_it_to_find_the_row`, and the tree's part of `test_tree_keys_select_fold_and_unfold` and `test_enter_in_the_tree_picks_the_move`; of `test_polish14.py` `test_search_matches_version_and_hit_rows` and the tree's part of `test_a_move_with_versions_has_version_rows_that_select_them`; of `test_layout_shell.py` `test_tree_search_narrows`. The plan's own:

```c
/* test_render_writes_the_rows_as_the_python: iids "f0", "f0e0", "f0e0i0"; a folder's text "<name>  (<entries>)",
 * tag folder, open; an entry's text "<name>   [<input>]" (the name alone without an input), value its raw name, open
 * only while a search is set; an item's text with "hit  ", "version  " or "fx  " before the name, the shared mark and
 * a space before that and the tag shared, value "<raw>  (<note>)"; the status line "<n> entries, <m> items", then
 * " match \"<q>\"" while searching, then the shared mark's legend (move_tree_view.py:174-175) */
/* test_typing_renders_after_120_ms: a write of the search variable: the rows are unchanged after an update, changed
 * after 150 ms of updates; set_search renders at once and the waiting render does not run again; <Escape> in the
 * search box empties it */
/* test_a_search_is_trimmed_and_ignores_case: "  STAND  " finds "Standing LP" */
/* test_a_search_that_matches_nothing: no row; the status line says 0 entries, 0 items */
/* test_no_tree_and_an_empty_tree: set_tree(NULL), and a tree with no folder: no row, nothing fails */
/* test_the_match_list_stops_at_its_limit: a tree with 150 entries of two matching items each and limit 200: 200 rows */
/* test_a_row_is_picked_once: a select of the row already picked does not call on_pick again; pick_focused does */
/* test_on_pick_may_set_another_tree: on_pick calls set_tree with a new tree and frees the old one */
/* test_a_scroll_hides_the_tip_and_drives_the_bar: the view's -yscrollcommand called with 0.25 0.75: the scrollbar's
 * "get" is "0.25 0.75" and the row tip is hidden */
/* test_the_shared_colour_follows_the_theme: apply_theme with a light and a dark Theme: "tag configure shared
 * -foreground" is the role muted; NULL: #7a8699; the tag folder has -font {{Segoe UI} 9 bold} */
/* test_a_view_destroyed_while_a_render_waits: write the variable, tkc_destroy, 150 ms of updates: no error handler
 * call; the variable is gone; a second view on the same root works */
```

- [x] **Step 2: build; the suite fails to link.**
- [x] **Step 3: write `move_tree_view.c`** from `tools/move_editor/move_tree_view.py`. Lower-casing: scan once the names, raw names, inputs, keys and notes of every character's tree (but `18`, `19`, `1a`) for a byte above 127; with none, the C lowers the ASCII letters and `move_tree_view.h` says so; with one, stop and report it.
- [x] **Step 4: compare the matching once on the real data.** For every character but `18`, `19` and `1a`, and the queries `""`, `"lp"`, `"grp06"`, `"6:2"`, `"hit"` and `"  STAND "`: a throwaway C program prints `mtv_filter_tree` (folder, entry key, item raw names) and `mtv_match_list` (labels) per character; Nozzle's Python script prints the same from `move_tree_view.py` (`python -I -B`, no test). Expected: equal. Outputs are one file per character.
- [x] **Step 5: run** `<build>\move_editor_tests.exe move_tree_view`. Expected: `0 failures`. Report what Tk 8.6 does on a withdrawn root with `bbox`, `event generate <Motion>` and `<MouseWheel>` (the hover cases rest on them).
- [x] **Step 6: report.**

---

### Task 6: `key_actions` (the commands that need no panel) and the shell's tooltips

**Files:**
- Create: `tools/c/editor/key_actions.h`, `key_actions.c`
- Modify: `tools/c/editor/app.h` (the new fields of `App`), `tools/c/editor/app_shell.c`
- Test: `tools/c/editor/tests/test_key_actions.c` (suite `key_actions`), `tools/c/editor/tests/test_shell.c` (new cases)

**Interfaces:**
- Consumes: Tasks 2 and 5, `keymap_sheet` and `keymap_accel` of `tools/c/lib/keymap.h`.
- Produces:

```c
/* new in App (app.h) */
Tips *tips;
MoveTreeView *move_tree;   /* NULL until the Move workspace is built (stage 3); the tests set one */
const char *goto_win, *goto_var, *goto_entry, *goto_list, *help_win, *help_text;   /* NULL while closed */
MtvMatches goto_rows;      /* _goto_rows */

/* key_actions.h */
void key_actions_init(App *app);             /* _init_key_state */
void key_find(App *app);
void key_workspace(App *app, int n);         /* 1 to 5; anything else is nothing */
void key_tree_pick(App *app);
void key_tree_fold(App *app);
void key_tree_unfold(App *app);
MtvMatches key_goto_results(App *app, const char *query);   /* goto_results; the caller frees */
void key_goto(App *app);
void key_goto_choose(App *app, int index);   /* index below 0: the highlighted row */
void key_goto_close(App *app);
void key_help(App *app);
void key_help_close(App *app);
void key_add_hints(App *app);                /* _add_key_hints */
```

In the shell (`app_shell.c`): `app_new` makes `tips` and calls `key_actions_init`; `_on_theme` gets its line `set_tip_colors(c["tip_bg"], c["tip_fg"])` (`app.py:914`); the `attach_tooltip` calls of `app.py` for the widgets the shell has (the toolbar and the status bar), then `_apply_tooltips` and `_add_key_hints` as at `app.py:1159-1160`; the menu entry of the key sheet runs `key_help`. A menu entry is wired only when everything it needs is in the window: Find, Go to and the tree keys keep "Not built yet: <label>." until stage 3 mounts the tree (their functions are tested here with a tree the test makes). `app.h` lists this.

- [x] **Step 1: write the cases.** From `test_keyboard2.py`, by behaviour, with a view the test makes under `ws_move` on a made-up tree: `test_ctrl_1_to_5_select_the_workspaces` (through `key_workspace`), `test_ctrl_f_shows_the_move_workspace_and_focuses_the_search`, `test_ctrl_p_opens_the_goto_box_and_enter_selects_a_row`, `test_the_goto_box_lists_moves_animations_and_hit_rows`, `test_escape_closes_the_goto_box`, `test_tree_keys_select_fold_and_unfold`, `test_enter_in_the_tree_picks_the_move`, `test_f1_opens_a_window_listing_every_key_by_group`, `test_tooltips_end_with_their_key`. From `test_tooltips.py`, for the shell's widgets: `test_every_widget_has_a_tooltip` with its list of checked classes and its allowed exception, and `test_a_widget_that_is_not_listed_is_reported`. The plan's own:

```c
/* test_the_goto_box_is_built_as_the_python: title "Go to", transient of ".", geometry 720x380; the label, the entry
 * on goto_var, the listbox (-activestyle none, -exportselection 0, the six colours of the theme's roles field_bg,
 * field_fg, select, select_fg, border, focus) and the hint "Enter selects, Up / Down move, Esc closes." in the style
 * Muted.TLabel */
/* test_typing_fills_the_list: a write of goto_var lists the matches, selects and activates row 0, and the hint
 * starts with "<n> match(es). "; spaces alone: the whole list and no count */
/* test_the_arrows_move_the_highlight: <Down>, <Up>, <Next> (8), <Prior> (-8) in the entry, held at both ends; an
 * empty list: nothing */
/* test_enter_goes_to_the_row_and_says_so: <Return> in the entry, in the list, and <Double-Button-1>: the box closes,
 * the tree has the row, the status line is "Went to <entry>." or "Went to <entry> / <item>."; a row the tree does
 * not have: "'<entry>' is not in the tree." */
/* test_escape_runs_once_though_two_bindings_see_it: <Escape> in the entry, whose binding closes the box and whose
 * toplevel's binding is next: no error handler call; the same for the key sheet's <Escape> and <F1> */
/* test_a_second_ctrl_p_shows_the_same_box: goto_win is unchanged; after the window manager's close (WM_DELETE_WINDOW)
 * it is NULL and the next one is new */
/* test_the_box_opened_and_closed_100_times_leaves_no_variable_and_no_trace */
/* test_more_matches_than_the_limit: a tree with 150 entries of two matching items each: the list has 200 rows */
/* test_no_tree: move_tree NULL: goto_results is empty, key_find and the tree keys do nothing and fail nothing */
/* test_the_key_sheet_is_read_only_text: title, transient, geometry 760x640; the text is the groups of keymap_sheet in
 * order, a heading in the tag h (font {{Segoe UI} 11 bold}), each key in the tag k (font {Consolas 10 bold}), -state
 * disabled, -wrap word, -tabs 150 */
/* shell: test_the_toolbar_and_the_status_bar_have_tips; test_the_tip_colours_follow_the_theme (a tip shown after
 * app_set_theme("dark") has the dark roles tip_bg and tip_fg); test_help_opens_from_its_menu_entry;
 * test_find_and_go_to_still_say_not_built_yet */
```

- [x] **Step 2: build; the suite fails to link.**
- [x] **Step 3: write `key_actions.c`** from `tools/move_editor/key_actions.py` lines 26 to 242 and 389 to 408, and the shell's lines. `key_actions.h` lists the Python's methods that wait and the stage each waits for.
- [x] **Step 4: run** `<build>\move_editor_tests.exe key_actions shell`. Expected: `0 failures`.
- [x] **Step 5: report.**

---

### Task 7: the look, and the plan of stage 3

- [x] **Step 1:** the supervisor builds `tools/c/build` and runs `move_editor_tests.exe` once.
- [x] **Step 2:** the supervisor captures each widget as stage 1's shell was captured (a start minimised, shown without activation, `PrintWindow`; the foreground window does not change): a throwaway program in the scratchpad, linked with `mvc2editor` and not kept, puts in one window a folding group open and folded, a column flow and a wrap flow, the movelist table with a cell being edited, the move tree with a folder, a shared row and a note, a tip, the go-to box and the key sheet, on made-up data, in light and in dark.
- [x] **Step 3 (the user's):** in `move_editor.exe` the tooltips of the toolbar and the key sheet (F1 from the Help menu) beside the Python editor's; and the captures of Step 2 beside the same widgets in the Python editor: the tree's bold folders and muted shared rows, the row height, the cell editor's place, the fold marks.
- [x] **Step 4:** the supervisor writes what differed and what was decided into the spec's "Risks", and writes the plan of stage 3 (`docs/superpowers/specs/2026-11-27-move-editor-c-stage3-inventory.md` and `docs/superpowers/plans/2026-11-27-move-editor-c-stage3.md`, following `docs/superpowers/specs/2026-11-27-move-editor-c-port-plan.md`, where `char_panel` moves to Stage 5 and Stage 3 covers Tasks 3.1–3.8: bridge message boxes, snapshot copies, `app_fields`, `app.h`/`.inc`/`app_vars`/stubs, `app_nav`, `app_undo`, `app_tree`, `app_keys`, and Stage 3 captures).

## The supervisor's calls in this plan, open to correction

- A widget's struct is freed by its widget's `<Destroy>`, not by its caller; at `tkc_free` the structs still alive are left to the end of the process.
- `_mv_tooltip` and `TIP_COLORS` live in one `Tips` object of the `App`, not in module globals.
- `apply_tooltips` reads a variable's attribute name from its Tcl name instead of a dict built from the object's attributes.
- `key_actions` is ported in two parts: now what needs only the window, the tree and the key map; the inspector's and the canvas's keys with their panels. The dispatcher of `app.py` waits for stage 3.
- A menu entry stays "Not built yet" until everything it needs is in the window, though its function exists and is tested.
- The suites use made-up trees and rows. Two comparisons against the Python on the real data (the tooltip texts, the matching) are made once with a Python script that imports the module and prints (not a test run), as stage 1 did for `session` and `theme`.
- `MlRow.signature` and `_sig` are not ported (dead in the Python).
- The widgets are shown to the user as captures of a throwaway program, since the window that holds them comes in stage 3.
