# N-4 inventory: the six small widgets of tools/move_editor (head e4a6101)

Read-only. Nothing was built, run or started.

Line references: inside a module's section, L12 means line 12 of that section's file. Lines of other files are written file:line.
All paths are under mvc2-naomi-dc/tools/move_editor/ unless they start with tools/c/ (tkc.h and tkc.c are in tools/c/editor/).
"Outside use" means a use in a non-test *.py of tools/move_editor, found by grep for the names below.
"unsure" marks what the sources do not settle.

## 0. The bridge, as it concerns all six

- TkcEvent (tools/c/editor/tkc.h:77-84) carries: widget (%W), x, y, x_root, y_root, state, keycode, keysym, text (%K %A), delta, width, height. "??" reads as 0 or "". It has no %b (num), %T (type), %t (time), %d (detail).
- TkcEventFn returns true for "break" (tkc.h:85; TCL_BREAK at tkc.c:647).
- tkc_command takes a TkcFn(void *ctx) (tkc.h:76, 96). cmd_proc passes only ctx to a TkcFn: words Tk appends to the command are not read (tkc.c:638-640).
- tkc_bind (tkc.h:101; tkc.c:672-698): tag is a path, a class or "all"; add flag; a tag starting with "." owns the command (tkc.c:674). The script always passes the 12 % fields (tkc.c:679).
- tkc_var_trace (tkc.h:102) fires after every write and lasts until tkc_free. tkc.h has no function to remove a trace or to unset a variable. tkc_var makes ::mv::<name>, with ".2", ".3" for a name in use (tkc.h:55).
- tkc_after / tkc_after_cancel (tkc.h:107-108; tkc.c:758-769) use Tcl_CreateTimerHandler. A timer has no owner widget: tkc_destroy deletes only the commands owned under the path (tkc.c:318-335). A script "after cancel/info" does not see these timers.
- There is no after_idle function. It can be composed from tkc_command + TKC(tk, "after", "idle", cmd), with the id read through tkc_result.
- There is no wm protocol helper (compose: tkc_command + TKC "wm" "protocol" ...). There is no canvas or tree tag_bind helper; none of the six uses tag_bind.
- tkc.h has no function that attaches data to a widget path or looks data up by path.
- Everything else is reachable as Tcl words: tkc_try / tkc_cmd / TKC (tkc.h:25-29), tkc_result, _int, _double, _list (tkc.h:35-39), tkc_list for list words (tkc.h:40), tkc_widget / TKW (tkc.h:46-47), tkc_destroy (tkc.h:51), tkc_var_set / _get* (tkc.h:56-63). Pairs such as "-yscrollcommand {sb set}" and "-command {view yview}" stay inside Tcl and need no C callback.
- Theme: theme_c(th, role) and theme_listen (tools/c/editor/theme.h). None of the six calls theme.listen. The option database lines for *Text.* and *Listbox.* (theme.py:254-262) apply to widgets made after them.
- C types already ported that move_tree_view and key_actions read: SgItem (tools/c/lib/state_groups.h:148-160; kind is "anim"/"hit"/"ver", ref[2] int64, key, note, shared, effect), SgEntry (168-172), SgFolder (179-183), SgTree (188-191). keymap_accel, keymap_sheet, keymap_sheet_free: tools/c/lib/keymap.h:46, 68-69. CONST_BOX_MASK: tools/c/lib/constants.h:20.
- None of the six uses: tkinter.font, canvas item calls, event_generate (tests do), grab, clipboard, tk.call, eval, ttk.Style, theme.listen (grep, no hit).

Dependencies among the six: move_tree_view -> tooltip (PointerTip, L13); key_actions -> move_tree_view (match_list, L17). The other four import none of the six.

## 1. tooltip.py (594 lines)

### 1.1 Purpose and imports
Delayed hover tooltips, plus a table of tooltip texts and a walk that gives every widget its tip by variable name, label text or the preceding label.
Imports: tkinter only (L5). No editor module, not app, theme or keymap. Users: app.py:123 (FIELD_TOOLTIPS, apply_tooltips, attach_tooltip), app.py:125 (module as _tip), char_panel.py:16 (FIELD_TOOLTIPS, attach_tooltip), move_tree_view.py:13 (PointerTip).

### 1.2 Classes and functions
- set_tip_colors(bg: str, fg: str) -> None (L12-14): writes TIP_COLORS. Outside: app.py:914 in _on_theme, with c["tip_bg"], c["tip_fg"].
- show_tip_window(master, text: str, x: int, y: int, wrap_px: int = 340) -> tk.Toplevel (L17-40). Outside: none; used at L83 and L126.
- class ToolTip (L43-92)
  - __init__(widget, text: str, delay_ms: int = 400, wrap_px: int = 340) (L46-56). Attributes: widget, text, delay_ms, wrap_px, _after_id, _win. Sets widget._mv_tooltip = self (L53).
  - set_text(text) -> None (L58-59). Outside: app.py:3097, 3106 on app._tip_flag1_jump (kept at app.py:1828). It changes only .text; a tip already shown is not redrawn.
  - _schedule(_evt=None) -> None (L61-65): cancels; returns if text is empty; arms after(delay_ms, _show).
  - _cancel() -> None (L67-73).
  - _show() -> None (L75-83): nothing if a window exists or text is empty; place = (rootx+14, rooty+height+4); a failing winfo call returns (L78-82). It does not clear _after_id.
  - _hide(_evt=None) -> None (L85-92): cancel, destroy the window.
  - Read or written outside: .text is read and written by key_actions.py:403-408; _hide is called by PointerTip (L117-119).
  - Outside use of the class: only through attach_tooltip, apply_tooltips (L561) and tests.
- class PointerTip (L95-141): one widget, the text depends on the pointer's place.
  - __init__(widget, delay_ms: int = 400, wrap_px: int = 340) (L100-108). Attributes: widget, delay_ms, wrap_px, text = "", _key, _at, _after_id, window.
  - point(key: object, text: str, x_root: int, y_root: int) -> None (L110-121): empty text hides; same key and same text keeps; else hide, call _hide() on the widget's _mv_tooltip if any (L117-119), store (x_root+14, y_root+18), arm after (L121). It does not set _mv_tooltip itself.
  - _show() -> None (L123-126). hide() -> None (L128-141): cancel, destroy, _key = None, text = "".
  - Outside: move_tree_view.py:110 (made), 112, 113, 127, 132, 151.
- attach_tooltip(widget, text: str) -> ToolTip (L144-145). Outside: app.py:1171, 1184, 1192, 1196, 1199, 1204, 1215, 1218, 1221 (literal text), 1253, 1254, 1288, 1293, 1297, 1300, 1305, 1331, 1340, 1343, 1363, 1364, 1373, 1396, 1399, 1482, 1483, 1490, 1504, 1541, 1549, 1561, 1609, 1619, 1646, 1662, 1674, 1693, 1696, 1702, 1789, 1800, 1828 (result kept), 1835, 1857 (literal), 1872, 1877, 1914, 1925, 1928, 1937, 1942, 1947, 1967, 1972, 1980, 2008, 2017, 2829 (computed text), 4558, 4612, 4621; char_panel.py:139, 147, 165, 177, 352. char_panel passes FIELD_TOOLTIPS entries to its label helper at 196, 212, 226, 231, 239, 249, 257, 279, 293, 345, 347, 354; its own texts come from prop_tip (char_panel.py:57) and const_tip (char_panel.py:70).
- has_tooltip(widget) -> bool (L148-151): a _mv_tooltip with non-empty text. Outside: none in the editor (L559 inside; tests).
- _with_read_by() -> None (L453-459), run once at L462: appends "\nRead by: <where>" to each FIELD_TOOLTIPS text that has a READ_BY entry and lacks "Read by:".
- _text_of(w) -> str (L516-520): cget("text"), "" on TclError. _var_of(w) -> str (L523-531): cget("textvariable"), else cget("variable"), first non-empty. _tip_for_text(text) -> str (L534-540): TEXT_TIPS exact, then PREFIX_TIPS prefix, else "".
- apply_tooltips(container, variables: Optional[Dict[str, str]] = None) -> int (L543-594): number added. variables maps str(var) -> the attribute name "var_x". Inner attach(w, key) -> bool (L557-562): no text for the key or has_tooltip(w) -> False. Inner walk(parent) (L564-591): last_key and n_inputs are local to one parent; a child with children is walked first (L569-570) and is then itself considered; key rules in order: variable (L572-578, "var_" stripped, VAR_ALIASES), label/button/checkbutton text (L579-580), input after a label (L581-583, "<key>_2" for the second input if it exists); then labels set last_key (L586-589) and inputs count (L590-591).
  - Outside: app.py:1233 (in _apply_tooltips, app.py:1229-1233, names = {str(v): k for vars(self) starting var_ that are tk.Variable}); _apply_tooltips is called at app.py:1159 and 4514.

### 1.3 Data (copy from the source)
TIP_COLORS L9; FIELD_TOOLTIPS dict L155-287, .update L291-387, six overrides L445-450; READ_BY L390-441; UNKNOWN_FIELDS L444; TEXT_TIPS L466-498; PREFIX_TIPS L501-504; VAR_ALIASES L507-511; _INPUT_CLASSES L513.
Readers of FIELD_TOOLTIPS outside: app.py (the attach_tooltip calls, 3097, 3103) and char_panel.py. No file outside tooltip.py writes it (grep).

### 1.4 Tk surface
- Widgets: tk.Toplevel(master) L19. tk.Label(win) L26-38: text, justify left, wraplength, background, foreground, relief solid, borderwidth 1, padx 6, pady 4, font ("Segoe UI", 9).
- wm: wm_overrideredirect(True) L20; wm_geometry("+x+y") L21; attributes("-topmost", True) L23, any exception ignored L22-25.
- Geometry: lbl.pack() L39.
- Bindings, all add="+": widget <Enter> -> _schedule L54; <Leave> -> _hide L55; <ButtonPress> -> _hide L56.
- Timers: after(delay_ms, _show) L65, L121; after_cancel L70, L131 (errors ignored). No after_idle.
- winfo: winfo_rootx L79; winfo_rooty, winfo_height L80; winfo_children L567, L569; winfo_class L568. No focus call.
- cget: "text" L518; "textvariable", "variable" L526.
- destroy: L89, L137 (errors ignored).
- Tk variables: none made; apply_tooltips compares variable names. Traces: none.
- ttk styles: none. Theme: colours only through set_tip_colors (roles tip_bg, tip_fg: tools/c/editor/theme.c:39-40).
- winfo_class names tested: TLabel, Label, TButton, Button, TCheckbutton, Checkbutton (L579, L586) and _INPUT_CLASSES (L513).
- Note: tkinter's winfo_children() leaves out children that tkinter did not make; Tcl "winfo children" lists all (the same difference theme.h states for recolor). Which such children exist under the editor's root was not checked: unsure.

### 1.5 Event handlers
_schedule and _hide (L61, L85) take the event and read nothing; return None. No other handler.

### 1.6 State
Module: TIP_COLORS (L9, mutated by set_tip_colors); FIELD_TOOLTIPS (mutated at import: L291, L445-450, L462). Per widget: the attribute _mv_tooltip, which is the only registry (read at L117, L150, key_actions.py:403). A second ToolTip on one widget replaces the attribute while the first one's bindings stay (follows from L53-56; whether the editor ever does this: unsure). Per instance: one timer id and one window. ToolTip has no <Destroy> binding: an armed timer can outlive its widget, and _show then returns through L81-82.

### 1.7 What the bridge lacks
- No per-widget data or lookup by path (for _mv_tooltip, has_tooltip, key_actions' text edit).
- Timers are not tied to widgets (tkc.c:318-335), so a destroyed widget's pending tip is not cancelled by tkc_destroy.
- Everything else (toplevel, wm, attributes, winfo, after, three "+" bindings) is reachable.

### 1.8 Particular to Tk 9
None seen.

## 2. fold_group.py (64 lines)

### 2.1 Purpose and imports
A titled group (ttk.LabelFrame) whose header label folds and unfolds its body.
Imports: tkinter, ttk (L8-9). No editor module.

### 2.2 Classes
- OPEN_MARK L12, FOLDED_MARK L13 (non-ASCII characters; copy from the source).
- class FoldGroup(ttk.LabelFrame) (L16-64)
  - __init__(parent, title: str, on_change: Optional[Callable[[FoldGroup], None]] = None, padding=(4, 1)) (L17-34). Attributes: title, on_change, folded = False, header (ttk.Label), body (ttk.Frame), _stub (ttk.Frame).
  - _text() -> str (L36-37): "<mark> <title>".
  - _click(_e=None) -> "break" (L39-42): header.focus_set (L40), toggle.
  - _key(_e=None) -> "break" (L44-46): toggle.
  - toggle() -> None (L48-49).
  - set_folded(folded: bool, notify: bool = True) -> None (L51-64): nothing when unchanged; body.pack_forget + _stub.pack, or the reverse; header text; on_change(self) when notify.
- Outside: app.py:128 import; 440 frame_groups: Dict[str, FoldGroup]; 1797 FoldGroup(fields, title, on_change=app._on_frame_group_folded); 1798 fields.add(lf) (WrapFlow); 1799 frame_groups[title]; 1800 tooltip on lf.header; 1802 lf.set_folded(True, notify=False); 1803 lf.body; 5672-5678 _on_frame_group_folded reads .folded, .title; 5683-5684 set_folded(title in set, notify=False). Not used by char_panel.py.
- Tests call _click, _key, set_folded and read folded, body, header, title.

### 2.3 Tk surface
- Widgets: ttk.LabelFrame (self, padding) L19; ttk.Label header(self, text, style "Plain.TLabel", takefocus True, cursor "hand2") L23; configure(labelwidget=header) L24; ttk.Frame body L25; ttk.Frame stub(width 1, height 1) L29.
- Geometry: body.pack(fill both, expand) L26, L61; body.pack_forget L57; stub.pack() L58; stub.pack_forget L60. The group itself is not managed here.
- Bindings on header, none with add: <Button-1> -> _click L30; <Return>, <KP_Enter>, <space> -> _key L31-32; <FocusIn> -> style "Accent.TLabel" L33; <FocusOut> -> style "Plain.TLabel" L34.
- focus_set L40. configure: L24, L33, L34, L62.
- No timers, winfo, variables or theme calls. Styles used: Plain.TLabel, Accent.TLabel (made by theme: tools/c/editor/theme.c:351-352), TLabelframe (theme.py:221-223).

### 2.4 Event handlers
_click, _key read nothing; return "break". The two focus lambdas read nothing; return None.

### 2.5 State
Per instance: folded. Nothing module-level beyond the two marks. The remembered set is app._folded_groups (app.py:439, 5672-5683), not the widget's.

### 2.6 What the bridge lacks
Nothing.

### 2.7 Particular to Tk 9
None seen.

## 3. col_flow.py (134 lines)

### 3.1 Purpose and imports
Two layout frames: ColumnFlow grids equal columns by the width (inspector cells); WrapFlow places items like words in a paragraph (frame-field groups).
Imports: tkinter, ttk (L10-11). No editor module.

### 3.2 Classes and functions
- MIN_CELL_WIDTH = 440 (L14).
- flow_columns(width: int, cells: int, min_cell: int = MIN_CELL_WIDTH) -> int (L17-22): 1 when cells <= 0; else max(1, min(cells, width // max(1, min_cell))). Python floor division (L22). Outside: none (L48; tests).
- class ColumnFlow(ttk.Frame) (L25-60)
  - __init__(parent, min_cell: int = MIN_CELL_WIDTH) (L26-32): min_cell, cells = [], cols = 0; packs itself pack(fill x, anchor n) (L31); binds <Configure> (L32).
  - cell() -> ttk.Frame (L34-39): new child frame, appended, layout(force=True).
  - width_now() -> int (L41-43): winfo_width if > 1 else winfo_reqwidth.
  - layout(force: bool = False, width: Optional[int] = None) -> None (L45-57): want = max(min_cell, each cell's reqwidth+4) (L47); cols = flow_columns(width, len(cells), want); nothing if unchanged and not force; grid_forget all; columnconfigure(i, weight 1|0, uniform "flowcell"|"") for i in range(max(old cols, cols, 3)) (L53-54); grid(row i//cols, column i%cols, sticky "new", padx 2) (L56); cols stored.
  - _on_configure(event) -> None (L59-60): layout(width=event.width).
  - Outside: app.py:127 import; 1462 app._insp_flows; 1470 ColumnFlow(sf.inner) (sf: ScrollableFrame, app.py:1467); 1471 appended; cell() at app.py:1495, 1532, 1588, 1652, 1678, 1707, 1721.
- wrap_rows(widths: List[int], available: int) -> List[List[int]] (L63-75): item indexes by row; the first item of a row is always taken. Outside: none (L122; tests).
- class WrapFlow(ttk.Frame) (L78-134)
  - PAD = 4 (L82).
  - __init__(parent) (L84-94): items = [], rows = [], _pending = None; grid_propagate(False) (L92); configure(width=1) (L93); binds <Configure> (L94). Does not pack itself.
  - add(widget) -> widget (L96-99): append, layout().
  - width_now() -> int (L101-103): winfo_width if > 1 else sum(reqwidth+PAD).
  - request_layout() -> None (L105-108): after_idle(_do_pending) unless one is pending.
  - _do_pending() -> None (L110-115): layout(force=True), TclError ignored.
  - layout(force: bool = False, width: Optional[int] = None) -> None (L117-134): force is not read. rows = wrap_rows(reqwidth+PAD, avail); per row extra = max(0, avail - sum(want)) // len, h = max reqheight; place(x = x + PAD//2, y, width = w - PAD + extra, height = h) (L130); x += w + extra; y += h + 2; configure(height=max(1, y)) (L134).
  - Outside: app.py:1792 WrapFlow(anim_frame); 1793 pack(fill x); 1794 app.frame_flow; 1798 add; 1838, 5678, 5685 request_layout. items, rows, PAD are read by tests only.

### 3.3 Tk surface
- Widgets: ttk.Frame (the two classes L27, L85; cells L36).
- Geometry: self.pack L31; grid_forget L52; columnconfigure L54; grid L56; grid_propagate(False) L92; configure(width=1) L93; place L130; configure(height) L134.
- Bindings, no add: <Configure> -> _on_configure L32; <Configure> -> lambda e: layout(width=e.width) L94.
- Timers: after_idle L108; never cancelled.
- winfo: winfo_width L42, L102; winfo_reqwidth L43, L47, L103, L122, L125; winfo_reqheight L127.
- No focus, fonts, variables, styles or theme.

### 3.4 Event handlers
_on_configure and the L94 lambda read event.width only (TkcEvent has width); return None.

### 3.5 State
Per instance: cells, cols; items, rows, _pending. The module has only constants. The app keeps _insp_flows and frame_flow.

### 3.6 What the bridge lacks
- No after_idle function (L108). It is composable (section 0). A pending idle call has no owner, so tkc_destroy of the flow does not drop it; the Python relies on the TclError catch (L112-115).

### 3.7 Particular to Tk 9
None seen. (The comment at L27-28 of fold_group.py and L89-93 here rest on Tk geometry behaviour; whether 8.6 differs was not tested.)

## 4. movelist_table.py (267 lines)

### 4.1 Purpose and imports
The Movelist workspace's table: a Treeview with section rows and one row per move, cells edited in place with an Entry placed over them.
Imports: tkinter, dataclasses, ttk, typing (L11-14). No editor module.

### 4.2 Classes
- COLUMNS (L17-24): (id, heading, width, stretch, editable): name 190 T T; properties 230 T T; input 110 F T; setup 150 F T; c 110 F F; m 90 F F (heading texts in the source). EDITABLE (L25). COLUMNS_BY_ID (L267, defined after the class).
- @dataclass MlRow (L28-38): key: str; section: str; page_input: str; values: Dict[str, str]; editable: Dict[str, bool] = {}; ref: object = None (app: the EditorMove). signature() -> tuple (L37-38): no caller (grep of tools/move_editor, tests included).
  - Outside: app.py:129 import; 4821, 4836 MlRow(editor_key(em), em.category, em.input, vals, can, em); read in 4841-4870 (row.ref, row.key, row.values).
- class MovelistTable(ttk.Frame) (L41-264)
  - __init__(parent, on_pick: Callable[[MlRow], None], on_edit: Callable[[MlRow, str, str], None], on_blocked: Optional[Callable[[MlRow, str], None]] = None) (L42-73). Attributes: on_pick, on_edit, on_blocked, rows (iid -> MlRow, in insertion order), _sig = [] (L52, never read or written again), _sections (section -> iid), _syncing, _editor, _edit_target, _closing, _col = "name", view.
  - set_rows(rows) -> None (L77-104): same key list in the same order and rows not empty: cancel_edit, update each item's text and values in place (L81-86). Else cancel_edit, remember selected_key, delete all, insert sections "sec<n>" open (L96) and rows "row<i>" (L99), select_key(sel, scroll=False); _syncing set around it.
  - static _cells(r) -> List[str] (L106-108): values in COLUMNS order, "" missing.
  - row_iid(key: str) -> Optional[str] (L110-111). selected_key() -> Optional[str] (L113-116).
  - select_key(key: Optional[str], scroll: bool = True) -> None (L118-130): selection_set(()) or selection_set(iid) when it differs; see if scroll; _syncing around.
  - _on_select(_e=None) -> None (L132-140): nothing while _syncing; on_pick(row) of the first selected row.
  - pick(key: str) -> None (L142-153): select, see, on_pick (the docstring says tests use it).
  - _on_click(event) -> None (L157-160): _col = _column_at(event.x) when not None.
  - _column_at(x: int) -> Optional[str] (L162-167): identify_column; "#0" or no "#" -> None; "#n" -> COLUMNS[n-1].
  - _on_double(event) -> Optional[str] (L169-177).
  - _on_enter_key(_e=None) -> "break" (L179-183): begin_edit(selected row, _col if editable else "name").
  - begin_edit(iid: str, col: str) -> bool (L185-214): cancel_edit first; unknown row or column -> False; _col updated if col editable (L191); read-only or not row.editable[col] -> on_blocked(row, col), False; else selection_set (L196), see, update_idletasks (L198), bbox(iid, col) or (0, 0, 120, 22) (L199), new StringVar, new ttk.Entry, place, ent.var and ent.original set on the widget (L203-204), focus, select all, cursor end, five bindings.
  - property editing -> Optional[Tuple[str, str]] (L216-218). entry_text() -> str (L220-221). set_entry_text(text) (L223-225). cancel_edit() -> None (L227-228). commit_edit() -> None (L230-231).
  - _finish(apply: bool, advance: bool = False) -> "break" (L233-255): nothing without an editor or while _closing; _closing around L237-246: read text and original, clear _editor and _edit_target, place_forget, destroy, view.focus_set; then on_edit(row, col, text) when apply and the text changed (L249-250); advance: after_idle(begin_edit(row_iid(r.key) or iid, next)) (L254), the id is not kept.
  - _next_editable(iid, col) -> Optional[str] (L257-264): the next of the row's editable columns, no wrap.
- Outside (the class): app.py:1978 MovelistTable(f_tbl, app._on_ml_pick, app._on_ml_edit, app._on_ml_blocked); 1979 pack(fill both, expand); 1980 tooltip on .view; _refresh_movelist_table app.py:4815-4839 (getattr(app, "ml_table", None) 4818; set_rows 4837; select_key 4839). Callbacks: app.py:4841-4850, 4852-4857, 4859-4870 (_on_ml_edit calls _on_ml_pick, then sets app.ov_vars[field] and applies it, which calls back into set_rows through the app: the path from 4869-4870 to 4837 was not traced line by line, unsure).

### 4.3 Tk surface
- Widgets: ttk.Frame (self); ttk.Treeview(self, columns = the six ids, show "tree headings", selectmode "browse", height 14) L59; ttk.Scrollbar(self, vertical, command view.yview) L65; ttk.Entry(view, textvariable=var) L201.
- Geometry: view.pack(side left, fill both, expand) L67; sb.pack(side right, fill y) L68; ent.place(x, y, width, height) L202; ent.place_forget L242.
- Treeview: heading("#0", text) L60; column("#0", width 150, minwidth 90, stretch False) L61; heading and column(width, minwidth 50, stretch, anchor "w") per column L63-64; configure(yscrollcommand=sb.set) L66; item(iid, text, values) L85; get_children(""), delete L91; insert(parent, "end", iid, text, open True) L96; insert(parent, "end", iid, text, values) L99; selection L114, L125, L137, L180; selection_set L124, L126, L149, L196; see L128, L150, L197; identify_column L163; identify_region(x, y) == "cell" L170; identify_row(y) L172; bbox(iid, col) L199. No tags.
- Bindings: view <<TreeviewSelect>> -> _on_select L69; <Double-1> -> _on_double L70; <Button-1> add="+" -> _on_click L71; <Return>, <KP_Enter>, <F2> -> _on_enter_key L72-73. The Entry (per edit): <Return> L208, <KP_Enter> L209 -> commit; <Escape> L210 -> cancel; <Tab> L211 -> commit and advance; <FocusOut> L212 -> commit. No add.
- Timers and idle: update_idletasks L198; after_idle L254.
- Focus: ent.focus_set L205; view.focus_set L244. Entry selection_range(0, end) L206, icursor(end) L207.
- destroy L243: it runs inside the entry's own key or focus binding. tkc.h:89-95 covers commands deleted during a callback.
- Variables: a new StringVar per edit L200; no trace.
- No styles named, no theme, no fonts, no winfo.

### 4.4 Event handlers
| handler | reads | returns |
|---|---|---|
| _on_select L132 | nothing | None |
| _on_click L157 | event.x (TkcEvent has x) | None |
| _on_double L169 | event.x, event.y (has both) | "break" when it opened an editor (L174-176), else None |
| _on_enter_key L179 | nothing | "break" |
| the five Entry lambdas L208-212 | nothing | "break" (_finish's value, also on its early return L236) |

### 4.5 State
Per instance only (see __init__). _closing guards re-entry while the entry goes (a FocusOut during L242-244 would call _finish again). The widget attributes ent.var and ent.original live with the entry. COLUMNS, EDITABLE, COLUMNS_BY_ID are constants.

### 4.6 What the bridge lacks
- No after_idle function (L254).
- No way to unset a variable: one ::mv:: variable per edit stays if tkc_var is used for L200.
- identify, bbox ("" when there is no box), selection, item: Tcl words with tkc_result / tkc_result_list.

### 4.7 Particular to Tk 9
Nothing seen in the options or commands (ttk::treeview identify region exists in Tk 8.6). unsure: what bbox returns on a withdrawn or never-mapped window under 8.6 (the comment at L199 expects no box).

## 5. move_tree_view.py (304 lines)

### 5.1 Purpose and imports
The Move workspace's search box over a Treeview of a state_groups MoveTree; also the pure matching used by the go-to box.
Imports: tkinter, ttk (L8-9); .state_groups Entry, Folder, Item, MoveTree (L12); .tooltip PointerTip (L13).

### 5.2 Classes and functions
- SHARED_MARK (L15, non-ASCII). PickFn = Callable[[Entry, Optional[Item]], None] (L16).
- item_terms(item) -> List[str] (L19-29): name, raw, then by kind: anim six more forms (L24); ver three, with item.key (L26); else (hit) five (L28); all lower-cased (L29). item.ref is (g, a) (L21). Outside: none.
- entry_terms(entry) -> List[str] (L32-33): non-empty of name, input, raw, lower-cased. Outside: none.
- filter_tree(tree, query: str) -> List[Tuple[Folder, List[Tuple[Entry, List[Item]]]]] (L36-52): query stripped and lower-cased; an empty query, an entry term or the folder name matching keeps all items (L44-45); else only matching items; empty folders dropped. Outside: none (L59, L158).
- match_list(tree, query: str, limit: int = 200) -> List[Tuple[str, Entry, Optional[Item]]] (L55-71): per entry a row (label, entry, None), then its items that match when the query is not empty; the limit is checked after each entry's items (L69) and cut again at L71. Labels L61-62, L67-68 (copy). Outside: key_actions.py:17, 93.
- Python str.lower() works on all of Unicode (L29, L33, L39, L44, L63); whether any name has non-ASCII letters was not checked: unsure.
- class MoveTreeView(ttk.Frame) (L74-304)
  - __init__(parent, on_pick: PickFn) (L77-115). Attributes: on_pick, tree = None, var_search, _rows (iid -> ("entry"|"item", entry, item|None), insertion ordered), _last, _after, ent_search, view, _ys, row_tip, status. Does not pack itself.
  - apply_theme(theme) -> None (L117-119): tag "shared" foreground theme.c["muted"], "#7a8699" for None. Outside: app.py:923.
  - _on_motion(event) (L122-127); _on_scroll(first: str, last: str) (L129-132).
  - set_tree(tree) -> None (L135-137). Outside: app.py:2032 (app.py:2031 builds the tree anew each time).
  - _schedule() (L139-145): cancel the pending one, after(120, render).
  - render() -> None (L147-175): _after = None, _last = None, hide tip, delete all, clear _rows; iids f<fi>, f<fi>e<ei>, f<fi>e<ei>i<ii>; folder rows tag "folder", open (L159); entry rows values (raw,), open when searching (L163); item rows: prefix by kind or effect (L167), SHARED_MARK and tag "shared" (L169-171), values (raw + note,) (L172); status text (L174-175). It does not cancel a pending after(); it only forgets the id (L149).
  - focus_search() (L178-182). Outside: key_actions.py:48.
  - set_search(text) (L184-193): set the variable (its trace arms the delayed render), cancel it, render now. Outside: app.py:5659.
  - goto(entry, item=None) -> bool (L195-210): find by entry.key, or by item kind+ref preferring entry; if not found and the search is not empty, set_search("") and try again; see, pick. Outside: key_actions.py:179.
  - pick_focused() (L212-222): view.focus() or first selected; a row not in _rows (folder) toggles open; else _last = None, selection_set, _on_select(). Outside: key_actions.py:81.
  - fold(opened: bool) (L224-245). Outside: key_actions.py:84, 87.
  - _go(iid) (L247-253). _on_select(_evt=None) (L256-264): iid equal to _last is skipped; after _dispatch, _last = the selection then current, else iid (L264: on_pick may change the selection or rebuild).
  - _dispatch(iid) (L266-271): on_pick(entry, item) for a row in _rows.
  - pick(iid) (L273-278). Outside: only goto (L209) and tests.
  - find(key=None, kind=None, ref=None, prefer_entry=None) -> Optional[str] (L280-293): walks _rows in insertion order; an entry row matches key when kind is None; an item row matches kind and ref (tuple equality), first one under prefer_entry, else the first found. Outside: app.py:2102.
  - highlight(iid: Optional[str]) (L295-301): nothing when None, unknown or already the selection; sets _last, selects, sees. Outside: app.py:2103.
  - iids(kind: str = "entry") -> List[str] (L303-304). Outside: none (tests).
- Outside, attributes: view: app.py:687 and 695 (tree-scope keys bound on it with add="+"), 757 (press_key), 772 (_panes, focus target), 1253 (tooltip). status: app.py:1254 (tooltip). ent_search: key_actions.py:397 (key hint). var_search: app.py:5602. tree: key_actions.py:92. Constructor: app.py:1250 MoveTreeView(app._pane_tree, app._on_tree_pick), pack(fill both, expand, padx (0,3)) at 1251; app.py:1282 packs the foot with before=app.move_tree. on_pick target: app.py:2064-2089.

### 5.3 Tk surface
- Widgets: ttk.Frame bar L86; ttk.Label(bar, text) L88; ttk.Entry(bar, textvariable=var_search) L89; ttk.Frame body L94; ttk.Treeview(body, columns ("raw",), show "tree headings", selectmode "browse") L96; ttk.Scrollbar(body, vertical, command view.yview) L101; ttk.Label(self, text "", style "Muted.TLabel") L114.
- Geometry (pack only): bar(fill x, pady (0,3)) L87; label(side left) L88; entry(side left, fill x, expand, padx (3,0)) L90; body(fill both, expand) L95; view(side left, fill both, expand) L104; ys(side right, fill y) L105; status(fill x, pady (3,0)) L115.
- Treeview: heading L97-98; column "#0"(width 240, minwidth 140, stretch True) L99; "raw"(170, 60, False) L100; configure(yscrollcommand=self._on_scroll) L102; tag_configure("folder", font ("Segoe UI", 9, "bold")) L106; tag_configure("shared", foreground) L119; identify_row L124; delete, get_children L152; insert with iid, text, open, tags, values L159, L163, L172; see L208, L250, L301; focus() get L214, L227; focus(iid) L249, L277; selection L214, L227, L257, L264, L297; selection_set L221, L252, L276, L300; item(iid, "open") get and set L218, L235-241; get_children(iid) L229, L233; parent(iid) L243.
- Scrollbar: _ys.set(first, last) L131.
- Entry: focus_set L180, selection_range(0, end) L181, icursor(end) L182.
- Bindings: ent_search <Escape> -> var_search.set("") L91 (no add); view <<TreeviewSelect>> -> _on_select L108 (no add); <Motion> add="+" -> _on_motion L111; <Leave> add="+" -> row_tip.hide L112; <MouseWheel> add="+" -> row_tip.hide L113.
- Timers: after(120, render) L145; after_cancel L142, L189 (TclError ignored). No after_idle.
- Variable: StringVar var_search L81; trace_add("write") -> _schedule L92.
- Callback with arguments: yscrollcommand L102 gets first and last.
- Styles: Muted.TLabel. Theme: role "muted" (L119). The tip's colours come through tooltip.
- No winfo.

### 5.4 Event handlers
| handler | reads | returns |
|---|---|---|
| _on_motion L122 | event.y, event.x_root, event.y_root (TkcEvent has all three) | None |
| _on_select L256 | nothing | None |
| L91, L112, L113 lambdas | nothing | None |
| _on_scroll L129 (not an event: a scroll command) | the two strings first, last | None |

### 5.5 State
Per instance only: _rows, _last, _after, tree, row_tip (with its own timer and window). The tree object and its entries and items are the caller's; _rows holds references to them, and tests compare identity. No module registry.

### 5.6 What the bridge lacks
- A command callback with arguments: L102 needs first and last in C (to forward them to the scrollbar and hide the tip). tkc_command's TkcFn gets no words (tkc.c:638-640). tkc.h has no other callback kind that receives them.
- The trace cannot be removed (L92): it lasts until tkc_free, also after the view is destroyed (the tests make more than one view per root).

### 5.7 Particular to Tk 9
unsure, three points, none shown by the code to differ: whether Tk 8.6 (clam) draws a tag foreground (L119) over the style map of Treeview (theme.py:230-235); what bbox and event_generate do on a withdrawn root under 8.6 (the tests rely on both); <MouseWheel> delivery.

## 6. key_actions.py (408 lines)

### 6.1 Purpose and imports
A mixin of MoveEditorApp with the keyboard commands: find, workspaces, inspector tabs, tree keys, the go-to box, the F1 sheet, the canvas box keys, layers, zoom, key hints.
Imports: time, tkinter, ttk (L10-12); . keymap (L15); .constants BOX_MASK (L16); .move_tree_view match_list (L17); lazily from .app BOX_SLOT_ORDER (L251, L361; defined at app.py:161). No import of theme or tooltip: it uses app.theme.c (L112, L209) and the _mv_tooltip attribute (L403).

### 6.2 Constants and the class
- BURST_SECONDS 1.0 (L19), STEP 1 (L20), STEP_BIG 8 (L21), ZOOM_MIN, ZOOM_MAX = 1, 8 (L22), ARROW_DELTA (L23). No module-level function.
- class KeyActionsMixin (L26-408), mixed in at app.py:332 (class MoveEditorApp(KeyActionsMixin, CharacterPanelMixin); import app.py:132).

| method | lines | returns | outside use (non-test) |
|---|---|---|---|
| _init_key_state(self) | 31-35: _key_ctx = ("", 0), _box_burst = None, goto_win = None, help_win = None | None | app.py:434 |
| _key_shift(self) | 37-38 (state & 1) | bool | none |
| _show_move_workspace(self) | 41-43 | None | none |
| key_find(self) | 45-49 | None | app.py:653, 983 |
| key_workspace(self, n: int) | 51-57 (out of range: nothing) | None | none (through key_workspace_n) |
| key_inspector(self, delta: int) | 59-68 | None | none (through next/prev) |
| key_inspector_next / _prev(self) | 70-74 | None | app.py:655-656, 1003-1004 |
| key_workspace_n(self, n: int) | 76-77 | Callable[[], None] | app.py:670, 1000 |
| key_tree_pick / _fold / _unfold(self) | 80-87 | None | app.py:658-660, 1011-1013 |
| goto_results(self, query: str) | 90-93 (empty without a tree) | list | none |
| key_goto(self) | 95-168 | None | app.py:654, 984 |
| goto_choose(self, index: Optional[int] = None) | 170-183 | "break" always | none |
| goto_close(self) | 185-191 | None | none |
| key_help(self) | 194-234 | None | app.py:657, 1060 |
| help_close(self) | 236-242 | None | none |
| _frame_slots(self) | 245-252 | List[str] | none |
| key_box_cycle(self, delta: int) | 254-267 | None | none (through next/prev) |
| key_box_next / _prev(self) | 269-273 | None | app.py:661-662, 1038-1039 |
| _box_undo(self, what: str) | 275-285 | None | none |
| _nudge_box(self, dx, dy, dw, dh: int, what: str) | 287-319 | bool | app.py:1046, 1049 (menu lambdas, "move" / "resize") |
| key_box_move(self) | 321-327 | None | app.py:663 |
| key_box_resize(self) | 329-336 | None | app.py:664 |
| key_box_delete(self) | 338-350 | None | app.py:665, 1041 |
| key_box_add(self) | 352-357 | None | app.py:666, 1040 |
| toggle_layer(self, n: int) | 359-368 (1..len(BOX_SLOT_ORDER)) | None | app.py:1055 |
| key_layer(self) | 370-374 (digit keysym) | None | app.py:667 |
| _zoom(self, delta: int) | 376-380: max(1, min(8, int(var_zoom.get() or 3) + delta)) | None | none |
| key_zoom_in / _out(self) | 382-386 | None | app.py:668-669, 1028-1029 |
| _add_key_hints(self) | 389-408 | None | app.py:1160 (after _apply_tooltips, app.py:1159) |

- _box_undo (L275-285): now = time.monotonic(); key = (current_frame_idx, selected_box_slot, what); one snapshot is kept for a burst only when undo_stack[-1] is the very object stored (identity, L281), the key is equal and now - last < BURST_SECONDS.
- _nudge_box (L287-319): False without a frame or char_data (L291-292) or without a box (L296-298, status); _box_undo; _drag_cloned_done False around _ensure_unshared_for_drag (L300-302); reads the box again; x sign flips with var_face_right (L308), y for push_box (L310); w, h not below 1; dirty_data, field sync, redraw, status.
- _add_key_hints (L389-408): for btn_undo, btn_redo, btn_save, btn_test_game, btn_measure, move_tree.ent_search, move_tree.view, canvas: skip without a _mv_tooltip, an empty hint, "Key: " already in the text or the hint already in it; else tip.text = rstrip + "\nKey: <hint>". Literals L397-400. The tips exist because app attaches them and apply_tooltips ran: ent_search gets its tip from apply_tooltips by the label before it ("Find:", tooltip.py:468, key tree_search, tooltip.py:359).
- Attributes other code reads or writes: _key_ctx is written by app._on_key_event (app.py:745, 749). goto_win, goto_var, goto_entry, goto_list, _goto_rows, help_win, help_text, _box_burst: only this file and tests.

Members the mixin needs from the app (app.py line of the definition or assignment where noted): root; workspaces; ws_move (1134, workspaces 1132); insp (1459); move_tree (1250); canvas (1370); theme (430); selected_box_slot (420); var_hb_slot (527); var_face_right (493); var_zoom (491, IntVar 3); var_show_layer (497-498, slot -> BooleanVar); char_data; current_frame_idx; undo_stack (396); dirty_data (390); _drag_cloned_done (427); btn_undo (1194), btn_redo (1197), btn_save (1200), btn_test_game (1202), btn_measure (1923). Methods: set_status (5558), _push_undo (2182), _current_frame (2930), _get_frame_box (3401), _get_slot_raw (3406), _resolve_box_for_slot (3415), _redraw_canvas (3431), _ensure_unshared_for_drag (3682), _sync_hitbox_fields_to_ui (3798), _add_box_to_slot (3850), _remove_box_from_slot (3871).

The dispatcher that runs these commands is in app.py, not here: _key_actions dict 632-671, _CLASS_OVERRIDES 676-682, _bind_shortcuts 684-725, _on_key_event 734-750, press_key 752-767; menus through _mcmd 975-1060. _on_key_event reads event.widget (737), event.state (739), event.keysym (745) and returns "break" when a command ran (TkcEvent has all three).

### 6.3 Tk surface
- Notebooks: workspaces.select() L42, L43, L56; tabs() L53; tab(t, "text") L57; insp.tabs() L62; select L65, L67; tab(nxt, "text") L68.
- Go-to box widgets: tk.Toplevel(root) L107; ttk.Frame(win, padding 8) L113; ttk.Label(text) L115; ttk.Entry(textvariable) L118; ttk.Frame body L121; tk.Listbox L123-125 (activestyle "none", exportselection False, bg, fg, selectbackground, selectforeground, highlightthickness 1, highlightbackground, highlightcolor, borderwidth 0); ttk.Scrollbar(vertical, command lst.yview) L126; lst.configure(yscrollcommand=ys.set) L127; ttk.Label hint(style "Muted.TLabel") L131.
- Help widgets: tk.Toplevel(root) L204; ttk.Frame(padding 6) L210; tk.Text L212-214 (wrap "word", font ("Segoe UI", 10), bg, fg, borderwidth 0, highlightthickness 1, highlightbackground, highlightcolor, padx 10, pady 8, tabs ("150",), spacing1 2); ttk.Scrollbar(command txt.yview) L215; yscrollcommand L216.
- Geometry (pack): top(fill both, expand) L114; label(anchor w) L115; entry(fill x, pady (2,6)) L119; body(fill both, expand) L122; listbox(side left, fill both, expand) L128; scrollbar(side right, fill y) L129; hint(anchor w, pady (4,0)) L132; help frame(fill both, expand) L211; help scrollbar(side right, fill y) L217 BEFORE the text(side left, fill both, expand) L218.
- wm: title L108, L205; transient(root) L109, L206; geometry("720x380") L110, ("760x640") L207; deiconify L100, L198; lift L101, L199; protocol("WM_DELETE_WINDOW") L166 -> goto_close, L233 -> help_close. A TclError on reuse drops the stored window (L104-105, L202-203).
- Focus: goto_entry.focus_set L102; ent.focus_set L168; help_win.focus_set L200; txt.focus_set L234; move_tree.focus_search L48.
- destroy: L189, L240 (TclError ignored).
- Listbox calls: delete(0, end) L137; insert(end, label) L139; selection_set(0), activate(0) L141-142; size L146; curselection L148, L173; selection_clear(0, end), selection_set, activate, see L150-153.
- Text calls: tag_configure "h" (font ("Segoe UI", 11, "bold"), spacing1 12, spacing3 3) L219, "k" (font ("Consolas", 10, "bold")) L220; insert(end, text, tag) L222, L224, L225, L226; configure(state "disabled") L228. Literals L226-227.
- Label configure(text) L143.
- Bindings (no add anywhere): ent <Up> L157, <Down> L158, <Prior> L159, <Next> L160 -> move(-1, 1, -8, 8); ent <Return> L161, lst <Return> L162, lst <Double-Button-1> L163 -> goto_choose(); <Escape> on win, ent, lst L164-165 -> goto_close(); <Escape> L231 and <F1> L232 on win and txt -> help_close().
- Variables: StringVar goto_var, new at every open of the box (L116-117); trace_add("write", refill) L156.
- Theme: c = theme.c at the time of opening (L112, L209), roles field_bg, field_fg, select, select_fg, border, focus (L123-125) and field_bg, field_fg, border, focus (L212-213). Style Muted.TLabel L131. The widgets also get the option database lines of theme.py:254-262 first.
- App variables read or set: var_hb_slot.set L262; var_face_right.get L306; var_show_layer[slot] get/set L365-366; var_zoom get/set L377-378.
- No timers (time.monotonic L277 only), no winfo, no event_generate.

### 6.4 Event handlers
| handler | reads | returns |
|---|---|---|
| the Up/Down/Prior/Next lambdas L157-160 (move L145-154) | nothing | "break" |
| the Return / Double-Button-1 lambdas L161-163 (goto_choose L170-183) | nothing | "break" (all paths) |
| Escape lambdas L165 (goto_close) | nothing | None |
| Escape / F1 lambdas L231-232 (help_close) | nothing | None |
| refill(*_a) L135-143 (trace) | nothing | None |
| key_* commands | no event; keysym and state from _key_ctx (L38, L323, L332, L372) | None |
The toplevel is in the bind tags of its children, so after an Entry's or Listbox's Escape (which returns None) the toplevel's own Escape binding is also a candidate, by then for a destroyed window; goto_close does nothing the second time (L186-187). unsure: whether Tk runs the later tags once the window is gone. The same holds for the help text's Escape and F1.

### 6.5 State
All on the app instance: _key_ctx (set only while a command runs), _box_burst (undo snapshot object, time, (frame index, slot, what)), goto_win, help_win, goto_var, goto_entry, goto_list, _goto_rows, help_text. The widgets other than the two windows are left set after a close. refill and move are closures over this opening's var, listbox and hint.

### 6.6 What the bridge lacks
- The trace on goto_var cannot be removed and the variable cannot be unset (L116, L156): each open of the box would add one ::mv:: variable and, with tkc_var_trace, one trace that lasts until tkc_free.
- wm protocol: composition only (tkc_command + TKC).
- Listbox, Text, wm and notebook calls: Tcl words. The tag font lists are list words (tkc_list).
- Reading the widget-wide tooltip of a widget and changing its text (L403-408): no per-widget lookup in tkc.h.

### 6.7 Particular to Tk 9
None seen (activestyle, text -tabs and spacing, <Prior>/<Next> exist in 8.6).

## 7. Tests

Scope: every test_*.py of tools/move_editor (27 files) was grepped for the names of the six modules and of their members; the cases below were then read. Aliased uses the grep cannot see may exist.
Every Tk case runs on a withdrawn root. No case maps a window or uses the real pointer.
Columns: needs = NONE (no Tk), W (widget alone), APP (whole MoveEditorApp); u = update(), ui = update_idletasks(). alone: "is" = already against the module alone; "could" = what it asserts belongs to the widget, though it uses the app now; "part" = only some asserts do; "no" = needs app behaviour. This column is a reading of the asserts, not a tried rewrite.
Modules: TT tooltip, FG fold_group, CF col_flow, ML movelist_table, MT move_tree_view, KA key_actions.

### 7.1 test_move_tree_view.py (all 14 cases)
Trees come from tree_for(0x1F) (test_state_groups.py:233-236: sg.build_move_tree on the real repo). MoveTreeViewRowTests: one view per class, not packed, u (L13-18). MoveTreeViewNoteTipTests: one view per class, packed, u (L44-51); setUp sets row_tip.delay_ms = 0 and hides (L57-59). Helper hover (L68-74): see, u, bbox, event_generate <Motion> x, y, u. It writes no x_root / y_root.

| line | case | mod | checks | needs | patches / private | alone |
|---|---|---|---|---|---|---|
| 28 | RowTests.test_a_noted_item_shows_its_note_after_the_raw_name | MT | raw cell starts with item.raw and holds the note | W | _rows; view.set(iid, "raw") | is |
| 36 | RowTests.test_an_item_without_a_note_shows_only_its_raw_name | MT | raw cell == item.raw | W | _rows | is |
| 76 | NoteTipTests.test_hovering_a_noted_row_gives_the_whole_note | MT TT | row_tip.text == note | W, u, bbox | _rows | is |
| 81 | NoteTipTests.test_hovering_a_row_without_a_note_gives_none | MT TT | text "" and window None | W, u | _rows | is |
| 87 | NoteTipTests.test_an_entry_row_gives_none | MT TT | text "" on an entry row | W, u | _rows | is |
| 92 | NoteTipTests.test_moving_to_another_noted_row_updates_the_text | MT TT | text follows the second row | W, u | _rows | is |
| 99 | NoteTipTests.test_the_tip_shows_the_note_after_the_delay | MT TT | after a 0 ms delay and u, the window's label has the note | W, u, 0 ms timer | row_tip.window | is |
| 108 | NoteTipTests.test_the_tip_uses_the_theme_tip_colours | MT TT | label colours follow set_tip_colors | W, u | TIP_COLORS (restored) | is |
| 122 | NoteTipTests.test_leaving_the_tree_hides_the_tip | MT TT | <Leave> hides | W, u, event_generate | row_tip | is |
| 130 | NoteTipTests.test_the_mouse_wheel_hides_the_tip | MT TT | <MouseWheel> delta -120 hides | W, u, event_generate | row_tip | is |
| 138 | NoteTipTests.test_a_scroll_of_the_tree_hides_the_tip_and_still_drives_the_scrollbar | MT TT | _on_scroll hides and sets the bar to (0.25, 0.75) | W, u | calls _on_scroll; _ys.get() | is |
| 147 | NoteTipTests.test_a_noted_row_replaces_the_widget_wide_tip | MT TT | with a delay-0 ToolTip on the tree, only the row tip shows | W (second view), u | wide._win | is |
| 170 | NoteTipTests.test_the_note_stays_in_the_raw_column | MT | raw cell holds the note | W | _rows | is |
| 174 | NoteTipTests.test_hovering_does_not_change_the_selection | MT TT | no selection, no pick on hover | W, u | replaces view.on_pick (not restored) | is |

### 7.2 test_tooltips.py (10 cases)
TooltipCoverageTests: one withdrawn root per class; each case builds a whole app on it and destroys all root children after (L68-90).

| line | case | mod | checks | needs | patches / private | alone |
|---|---|---|---|---|---|---|
| 92 | TooltipCoverageTests.test_every_widget_has_a_tooltip | TT | for characters 00, 1C, 22, 0B every widget of the CHECKED classes (L23-26) has a tip, one allowed case (L29-33) | APP, ui | has_tooltip | no |
| 98 | TooltipCoverageTests.test_the_named_fields_are_covered_on_label_and_input | TT | listed label texts and var-bound inputs have tips | APP, ui | app.var_* | no |
| 132 | TooltipCoverageTests.test_assist_rows_and_timer_rows_get_tips_when_rebuilt | TT | rebuilt assist and timer rows have tips | APP, ui | app._refresh_assist_panel, assist_box, timer_box | no |
| 145 | TooltipCoverageTests.test_a_widget_that_is_not_listed_is_reported | TT | a bare entry is reported as missing | APP | none | no (it checks the test's own walk) |
| 162 | TooltipTextTests.test_game_fields_say_where_the_game_reads_them | TT | game-field texts hold "Read by:" except listed keys | NONE | FIELD_TOOLTIPS, UNKNOWN_FIELDS | is |
| 171 | TooltipTextTests.test_read_by_lines_name_a_source_file | TT | the text after "Read by:" names src/, include/, docs/ or data/ | NONE | FIELD_TOOLTIPS | is |
| 177 | TooltipTextTests.test_unknown_fields_say_so_plainly | TT | unknown fields say "not found in the source" | NONE | FIELD_TOOLTIPS | is |
| 181 | TooltipTextTests.test_unknown_fields_name_the_reader_or_say_none | TT | they name src/pl_dmg.c or say none reads them | NONE | FIELD_TOOLTIPS | is |
| 186 | TooltipTextTests.test_rewritten_hit_box_tips_state_the_game_arithmetic | TT | four texts hold given substrings | NONE | FIELD_TOOLTIPS | is |
| 192 | TooltipTextTests.test_apply_tooltips_never_replaces_an_existing_tip | TT | an attached tip stays; a new "Reload" button gets btn_reload | W (own root) | _mv_tooltip.text | is |

### 7.3 test_char_workspace.py (3 of 17)
setUp: whole app (class), load_char 00, u, and the character's real src files are compared before and after (L29-51).

| line | case | mod | checks | needs | patches / private | alone |
|---|---|---|---|---|---|---|
| 114 | CharacterWorkspaceTests.test_every_widget_has_a_tooltip_and_the_game_ones_say_read_by | TT | every Label, Spinbox, Entry in char_box has a tip; every field's tip says "Read by:" | APP | _mv_tooltip.text, app.char_fields | no |
| 121 | CharacterWorkspaceTests.test_shared_multipliers_are_read_only_with_a_note | TT (only L125) | the note label's tip says "Read by:" | APP | _mv_tooltip.text | no |
| 151 | CharacterWorkspaceTests.test_super_hop_steering_and_limits_show_values_and_support_undo | TT (only L163) | each field's tip holds the prop's unit (the rest is char_panel and undo) | APP, u | _mv_tooltip.text, app.undo | no |

### 7.4 test_keyboard2.py
_AppCase (L45-64): one withdrawn whole app per class, u; tearDownClass asserts the repo fingerprint is unchanged; setUp: state_path None, goto_close, help_close. app.press_key (app.py:752-767) is the app's dispatcher; it needs the app.

| line | case | mod | checks | needs | patches / private | alone |
|---|---|---|---|---|---|---|
| 68 | KeyTableTests.test_every_key_has_a_handler_a_binding_and_a_menu_entry | KA | every keymap key has a handler, a menu entry, a binding in its scope (canvas, move_tree.view) | APP | _key_handlers, _menu_keys | no |
| 95 | KeyTableTests.test_menu_entries_run_their_commands | KA | menu ws_3 selects the third workspace | APP | _menu_items | no |
| 110 | KeyTableTests.test_a_key_with_a_control_held_never_reaches_a_plain_canvas_key | KA (not run) | Ctrl+1 / Ctrl+Tab do not run the layer or box command | APP | var_show_layer | no |
| 118 | KeyTableTests.test_plain_canvas_keys_are_not_global | KA (not run) | Tab, Delete elsewhere run nothing | APP | move_tree.ent_search as the widget | no |
| 124 | NavigationKeyTests.test_ctrl_1_to_5_select_the_workspaces | KA | key_workspace | APP | none | no |
| 132 | NavigationKeyTests.test_ctrl_1_to_5_work_inside_a_text_field | KA | same from the search entry | APP | none | no |
| 138 | NavigationKeyTests.test_ctrl_tab_cycles_the_inspector_tabs_both_ways | KA | key_inspector wraps; Move shown first | APP | none | no |
| 159 | NavigationKeyTests.test_ctrl_f_shows_the_move_workspace_and_focuses_the_search | KA MT | key_find: workspace, focus_set on ent_search, status | APP | mock.patch.object(ent_search, "focus_set") | part |
| 168 | NavigationKeyTests.test_ctrl_f_also_works_with_focus_in_a_field | KA MT | press_key returns True | APP | none | no |
| 171 | NavigationKeyTests.test_ctrl_p_opens_the_goto_box_and_enter_selects_a_row | KA MT | box opens, lists, goto_choose(idx) closes it and selects in the tree | APP, u | goto_win, goto_var, _goto_rows, goto_list, move_tree.tree, move_tree._rows | no |
| 190 | NavigationKeyTests.test_the_goto_box_lists_moves_animations_and_hit_rows | KA MT | goto_results finds items and entries by name | APP | goto_results (match_list) | could (match_list is a function of MT) |
| 207 | NavigationKeyTests.test_goto_with_a_search_active_clears_it_to_find_the_row | MT | goto clears the search | APP | none | could |
| 218 | NavigationKeyTests.test_escape_closes_the_goto_box | KA | goto_close clears goto_win (calls it directly, no Esc event) | APP | goto_win | no |
| 225 | NavigationKeyTests.test_tree_keys_select_fold_and_unfold | KA MT | Left / Right fold, unfold, child, parent | APP | none | could (fold) |
| 244 | NavigationKeyTests.test_enter_in_the_tree_picks_the_move | KA MT | Return picks the focused entry row once | APP | sets move_tree._last; replaces on_pick; _rows | could (pick_focused) |
| 349 | BoxKeyTests.test_tab_and_shift_tab_cycle_the_boxes_of_the_frame | KA | key_box_cycle, _frame_slots order and wrap | APP | _frame_slots, var_hb_slot | no |
| 365 | BoxKeyTests.test_arrows_move_the_box_one_unit_in_the_screen_direction | KA | directions, x flip by facing | APP | _get_frame_box, _resolve_box_for_slot | no |
| 380 | BoxKeyTests.test_shift_arrows_move_eight_units | KA | STEP_BIG | APP | key_actions.STEP_BIG | no |
| 387 | BoxKeyTests.test_the_pushbox_moves_with_the_inverted_y | KA | push_box y sign | APP | same helpers | no |
| 394 | BoxKeyTests.test_alt_arrows_resize_by_half_width_and_half_height | KA | resize, Shift 8 | APP | same helpers | no |
| 409 | BoxKeyTests.test_a_box_cannot_be_resized_below_one | KA | w, h stop at 1 (500 presses each) | APP | same helpers | no |
| 418 | BoxKeyTests.test_a_burst_of_arrow_presses_is_one_undo_step | KA | 12 presses, one snapshot (relies on real time under 1 s between presses) | APP | undo_stack, app.undo, redo | no |
| 431 | BoxKeyTests.test_a_different_kind_of_edit_or_a_pause_starts_a_new_undo_step | KA | another kind or a pause starts a step | APP, patched clock | mock.patch.object(key_actions.time, "monotonic") | no |
| 440 | BoxKeyTests.test_arrow_keys_mark_the_character_unsaved | KA | dirty_data | APP | _unsaved_areas | no |
| 448 | BoxKeyTests.test_arrows_clone_a_shared_box_like_a_drag_does | KA | a shared box is cloned first | APP | var_clone_shared, c_data.count_hit_box_users | no |
| 464 | BoxKeyTests.test_delete_removes_the_selected_box_and_undo_brings_it_back | KA | key_box_delete | APP | _get_slot_raw | no |
| 475 | BoxKeyTests.test_delete_on_the_pushbox_or_an_empty_slot_changes_nothing | KA | refusals, status, no dialog | APP | mock.patch("move_editor.app.messagebox.showinfo") | no |
| 490 | BoxKeyTests.test_insert_adds_a_box_in_an_empty_slot_and_undo_removes_it | KA | key_box_add | APP | _get_slot_raw, BOX_SLOT_ORDER | no |
| 502 | BoxKeyTests.test_number_keys_toggle_the_layers_in_the_layer_bar_order | KA | key_layer / toggle_layer | APP | var_show_layer | no |
| 513 | BoxKeyTests.test_plus_and_minus_zoom_within_the_spinbox_range | KA | zoom keys and limits | APP | var_zoom, ZOOM_MIN, ZOOM_MAX | no |
| 533 | BoxKeyTests.test_box_keys_do_nothing_without_a_character | KA | nothing raises | APP | sets app.char_data None | no |
| 555 | HelpSheetTests.test_f1_opens_a_window_listing_every_key_by_group | KA | sheet text, order, read-only, reuse, close | APP | help_win, help_text, winfo_exists | part (needs the mixin's host: root, theme) |
| 574 | HelpSheetTests.test_f1_works_from_inside_a_text_field | KA | F1 runs from the search entry | APP | none | no |
| 580 | TooltipHintTests.test_tooltips_end_with_their_key | KA TT | tips hold their key; a second _add_key_hints adds nothing | APP | _mv_tooltip.text, _add_key_hints | no |
| 685 | RememberedStateTests.test_state_round_trips_through_the_editor (own app per case, L665-678) | MT (set_search, var_search) | the tree search is saved and restored | APP, u | state_path to a temp file; wraps root.geometry | part |
BoxKeyTests.setUp (L317-342): load_char 00, Move workspace, facing right, _box_burst None, a frame with an attack box and a hurtbox, selected_box_slot atck_box, cleared undo and redo stacks, _drag_cloned_done False.
Not counted: 79 and 103 (keymap and app menus), 153 (app class bindings), 270-313 and the BackgroundCommandTests (app commands; 310 only uses the search entry as the widget), 544 (keymap), SessionTests, CloseTests.

### 7.5 test_polish14.py
Polish14Tests: one withdrawn whole app, u; setUp load_char 00, u (L26-41). Helper _tree_items (L126-128) uses move_tree.iids and _rows. Helper _find_state_with_late_box (L276-292) uses app._frame_slots.

| line | case | mod | checks | needs | patches / private | alone |
|---|---|---|---|---|---|---|
| 82 | test_frame_groups_fold_by_click_enter_and_space | FG | the six groups; _click and _key fold and unfold; body manager; header mark, bindings, takefocus | APP | _click, _key, app._folded_groups | could (but L84 lists the app's groups) |
| 103 | test_folded_groups_are_remembered | FG | folded set in state_snapshot, set_folded_groups, restore_state | APP | _key; session.clean_state | no |
| 130 | test_a_move_with_versions_has_version_rows_that_select_them | MT | LP / HP version rows; pick selects the version | APP, u | _rows, iids | part |
| 144 | test_a_hit_row_of_the_tree_selects_that_row | MT | picking a hit row sets the app's row | APP, u | _rows | no |
| 154 | test_the_hit_row_box_reaches_a_row_the_tree_does_not_list | MT (only to list rows) | the app's hit-row box | APP | app._on_hit_row_spin | no |
| 169 | test_search_matches_version_and_hit_rows | MT | after var_search.set and u, ver / hit rows are present | APP, u | _rows. u does not wait the 120 ms of L145; unsure whether render had run; both kinds are in the unfiltered tree too | could |
| 188 | test_the_table_lists_every_row_of_the_page | ML | one row per editor move, in order, six values | APP | ml_table.rows | no |
| 197 | test_picking_a_table_row_selects_the_move_and_the_selection_follows | ML | pick and selected_key both ways | APP, u | app._pick_editor_move | part |
| 210 | test_editing_a_cell_goes_through_the_override_and_undo_path | ML | begin_edit, entry_text, set_entry_text, commit_edit, then undo / redo | APP, u | app.ov_vars, undo_stack | part |
| 233 | test_esc_cancels_and_an_unchanged_cell_makes_no_undo_step | ML | cancel and unchanged commit make no step; Entry bindings exist | APP | tbl._editor.bind | could |
| 253 | test_enter_on_a_row_opens_the_editor_and_a_cell_without_a_place_is_refused | ML | _on_enter_key opens "name"; blocked and read-only cells refused; status | APP | _on_enter_key, app.var_status | part |
| 268 | test_traits_stay_on_the_left_of_the_table | ML (placement only) | grid column 0 / 1 in the app's page | APP, ui | ml_table.master.master | no |
| 294 | test_undo_and_redo_keep_the_selected_box_and_frame | KA (only _frame_slots, in the helper) | undo / redo keep box and frame | APP, u | _push_undo, _sync_frame_to_ui | no |
| 315 | test_inspector_has_three_merged_tabs_with_every_old_section | CF | cells per flow [2, 2, 3] | APP | _insp_flows | no |
| 327 | test_inspector_cells_reflow_by_width | CF | flow_columns values; layout(force, width) gives rows and columns | APP, u | _insp_flows[2], grid_info | could (flow_columns part is: no Tk) |
| 344 | test_inspector_cells_are_made_in_reading_order | CF | winfo_children == cells | APP | _insp_flows | could |
| 364 | test_ctrl_tab_cycles_the_three_tabs | KA | key_inspector(1) four times (calls it directly) | APP | none | no |
| 375 | test_wrap_rows_puts_items_side_by_side_only_while_they_fit | CF | wrap_rows table | NONE (the class still builds the app) | none | is |
| 384 | test_frame_field_groups_wrap_with_the_width_and_keep_reading_order | CF FG | WrapFlow at widths 100, 5000, 700: rows, place order, one y per row | APP | frame_flow.items, rows, place_info; FoldGroup.title | could |
| 409 | test_folding_groups_lets_more_fit_on_a_row | CF FG | folded groups need fewer rows | APP, u | frame_flow, set_folded(notify=False), PAD | could |
| 430 | test_inspector_column_width_follows_the_content | CF | a wide cell forces one column | W on app.root (ColumnFlow packs itself), u | cols, cells | is (uses app.root only as a parent) |
Case 103 also covers the app's remembered set. 348 (old tab names) uses session and restore_state, none of the six. Lines 44-79 and 120 are char_panel / session.

### 7.6 test_layout_shell.py
LayoutShellTests: one withdrawn whole app, u; setUp load_char 00, u (L32-47).

| line | case | mod | checks | needs | patches / private | alone |
|---|---|---|---|---|---|---|
| 61 | test_picking_a_tree_item_selects_that_state | MT | picking an anim item jumps the app there | APP, u | iids("item"), _rows, pick | no |
| 75 | test_tree_search_narrows | MT | var_search + render() narrows and restores | APP | iids("entry") | could |
| 129 | test_tab_order_of_each_pane_follows_reading_order | CF (indirect: the layouts of the inspector and dock panes) | Tab order is top-down, left-right per pane | APP, ui, u | app._panes, _pane_centre. FoldGroup headers are TLabel and are left out (L159-162) | no |
| 255 | test_bracket_keys_step_the_state | MT (only to pick a move) | [ and ] change the state | APP, u | _rows, press_key | no |
Not counted: 167 (F6, app._cycle_pane), 215, 229, 247 (app dispatcher), 88 theme.

### 7.7 test_catalog_forms.py
845 EditorStanceTests.test_the_app_callers and 874 test_without_a_stance_the_callers_are_as_before call app methods on a MagicMock with app_mod.attach_tooltip and app_mod.ttk.Button patched out (L870, L882). No Tk and no behaviour of the six is exercised.

## 8. Table

Bindings count one per bind call per sequence and widget (per instance, or per opening of a window). Timers: after / after_idle sites. Tests: cases of section 7 that exercise the module (indirect and "not run" ones in brackets); a case can count for two modules.

| module | lines | classes + module functions | bindings | timers | tests that exercise it |
|---|---|---|---|---|---|
| tooltip.py | 594 | 2 + 9 | 3 per ToolTip | after x2 (cancel x2) | 25: tooltips 10, move_tree_view 11, char_workspace 3, keyboard2 1 |
| fold_group.py | 64 | 1 + 0 | 6 | none | 4: polish14 4 |
| col_flow.py | 134 | 2 + 2 | 2 (one per class) | after_idle x1 | 7: polish14 7 [+ layout_shell 1 indirect] |
| movelist_table.py | 267 | 2 + 0 | 6 on the tree, 5 per cell edit | after_idle x1, update_idletasks x1 | 6: polish14 6 |
| move_tree_view.py | 304 | 1 + 4 | 5 (+ 1 trace, 1 yscrollcommand to Python) | after x1 (cancel x2) | 29: move_tree_view 14, keyboard2 8, polish14 4, layout_shell 3 |
| key_actions.py | 408 | 1 + 0 | go-to box 10, help 4; 2 WM_DELETE_WINDOW; 1 trace per opening | none | 35: keyboard2 33 (2 of them [not run]: 110, 118), polish14 2 |

keyboard2 for MT: 159, 168, 171, 190, 207, 225, 244, 685. keyboard2 for KA: 68, 95, 110, 118, 124, 132, 138, 159, 168, 171, 190, 218, 225, 244, 349-533 (16 cases), 555, 574, 580. polish14 for KA: 294, 364. The one keyboard2 case for TT is 580.

## 9. Not determined
1. Whether any widget under the editor's root is one tkinter's winfo_children leaves out but Tcl lists (1.4); whether any widget gets two ToolTips (1.6).
2. bbox on a withdrawn or unmapped window in Tk 8.6; event_generate there; the Treeview tag foreground against the style map under 8.6 clam; <MouseWheel> delivery (4.7, 5.7).
3. Whether Tk runs the toplevel tag's Escape after a child's Escape destroyed the window (6.4).
4. The chain by which app._on_ml_edit (app.py:4859-4870) reaches set_rows again, not traced line by line (4.2).
5. Whether test_polish14.py:169 sees the filtered tree (7.5).
6. Whether non-ASCII names occur, where str.lower() would differ from an ASCII lowering (5.2).
7. The grep for tests can miss aliased uses (7).
