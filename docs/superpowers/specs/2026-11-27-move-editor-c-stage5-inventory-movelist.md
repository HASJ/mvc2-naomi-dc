# Stage 5 inventory: movelist and override workspace in `tools/move_editor/app.py`

Read-only inventory for the C port of the move editor (Stage 5, the Movelist workspace: the Measure button, the movelist
table, the Traits box, and the "Selected move" override fields). Nothing in the repository was changed, no tests were
run, and no program was started.

Sources, read line by line:

- `tools/move_editor/app.py` 1920-1929 (movelist workspace), 1950-2018 (override panel), 4768-4956 (movelist and
  override methods).
- Cross-checks: `app.py` 1139-1159 (`_build_ui`, `_apply_tooltips`; the line that calls `_build_movelist_workspace` was not located).
- `tools/c/editor/movelist_table.h` 20-37 (C table functions, named in section 1).
- `tools/move_editor/tooltip.py` 466-498 and 543-553 (label map, rules).
- `tools/move_editor/test_editor.py`, `test_polish14.py`, `test_keyboard2.py`, `test_layout_shell.py` (test names and lines).

Bare `app.py:NNN` means `tools/move_editor/app.py`. Method spans below are in that file unless stated.

---

## 0. Method index

Method count for this section: **15** (2 workspace builders plus 13 methods). `_write_src_stage` (13) is on the save
path; it is counted here because its span lies in the movelist block (4936-4945). Section 4 asks whether it belongs here.

| # | Method | Span | Lines | Kind |
|---|---|---|---|---|
| A | `_build_movelist_workspace` | 1920-1929 | 10 | workspace builder |
| B | `_build_override_panel` | 1950-2018 | 69 | workspace builder |
| 1 | `_overrides_dirty` | 4768-4769 | 2 | query |
| 2 | `_refresh_override_panel` | 4771-4811 | 41 | rebuild (edit panel) |
| 3 | `_refresh_movelist_table` | 4815-4839 | 25 | rebuild (table) |
| 4 | `_on_ml_pick` | 4841-4850 | 10 | table callback |
| 5 | `_on_ml_blocked` | 4852-4857 | 6 | table callback |
| 6 | `_on_ml_edit` | 4859-4870 | 12 | table callback |
| 7 | `_apply_overrides_to_page` | 4872-4890 | 19 | rebuild (catalog) |
| 8 | `_commit_overrides` | 4892-4898 | 7 | commit (shared) |
| 9 | `_override_field_edited` | 4900-4923 | 24 | edit handler |
| 10 | `_override_flag_edited` | 4925-4926 | 2 | edit handler |
| 11 | `_override_traits_edited` | 4928-4934 | 7 | edit handler |
| 12 | `_write_src_stage` | 4936-4945 | 10 | save path |
| 13 | `_rebuild_editor_moves` | 4947-4956 | 10 | rebuild (editor moves) |

---

## 1. Methods

### A. `_build_movelist_workspace`

- **Span:** 1920-1929.
- **Signature:** `def _build_movelist_workspace(self, page: ttk.Frame) -> None:`
- **Effect:** Builds the "Movelist" tab: a "Measure" LabelFrame with two controls, then the override panel (B).
- **Callers:** `_build_ui` (the call line was not located in this pass).
- **Tk calls:**
  - `ttk.LabelFrame(text="Measure")`.
  - `btn_measure = ttk.Button(text="Measure & Update Movelist", command=self.measure_movelist)`. The method
    `measure_movelist` is outside this span (about 5096).
  - `chk_update_ml = ttk.Checkbutton(text="Update movelist (.ml) on Save", variable=self.var_update_ml)`.
  - Tip `measure_movelist` on the button and `update_ml_on_save` on the checkbox (set in `tooltip.py`).
- **Calls:** `self._build_override_panel(page)` (B, app.py 1929).
- **State read:** `self.var_update_ml` (BooleanVar).
- **State written:** none.
- **Tests:** `test_keyboard2.py` 305 (`test_ctrl_m_measures_and_ctrl_b_rebuilds`) exercises the Measure path by key.
- **C-lib cross-reference:** none in this pass.

### B. `_build_override_panel`

- **Span:** 1950-2018.
- **Signature:** `def _build_override_panel(self, page: ttk.Frame) -> None:`
- **Effect:** Builds the two-column override area: a Traits box on the left, the movelist table on the right, and the
  "Selected move" edit panel below.
- **Left column (Traits):**
  - LabelFrame "Traits" with a hint, wraplength 260, tip `override_panel`.
  - `self.txt_traits = tk.Text(f_tr, height=10, width=34, wrap="word", undo=True, maxundo=200)`.
  - `<FocusOut>` bound to `_override_traits_edited` (11, app.py 1971). Tip `ov_traits` on the Text.
- **Right column (table):**
  - LabelFrame "Moves on the page (tools/move_editor/move_overrides/char_XX.json): double-click a cell, or Enter on a row,
    to edit".
  - `self.ml_table = MovelistTable(f_tbl, self._on_ml_pick, self._on_ml_edit, self._on_ml_blocked)` (app.py 1978).
    The three callbacks are methods 4, 6 and 5.
  - Tip `ml_table` on `self.ml_table.view`.
- **Selected move panel:**
  - LabelFrame "Selected move". `var_ov_title` in bold (the title line).
  - Field rows, each a label of width 14: "Name:", "Properties:", "Measure input:", "Distance:", "Setup:".
  - Distance: a readonly Combobox `["", *_oe.DISTANCES]`, width 8 (2000-2001), bound to
    `_override_field_edited("distance")` (9).
  - Name, properties, input and setup: Entries wired with
    `_wire_field(w, var, lambda f=field: self._override_field_edited(f), name=label.rstrip(":"))` (app.py 2006). That
    gives Enter and focus-out apply.
  - Flags (Checkbuttons), each with `command=lambda f=flag: self._override_flag_edited(f)` (10):
    `non_attack` "No hitbox (non-attack)", `attack` "Force attack", `skip` "Unused (skip)" (2011-2017).
  - `var_ov_note` label, wraplength 900 (2018), for the disabled-reason and storage notes.
- **Event fields:** the table callbacks (4, 5, 6); `<FocusOut>` on the Traits Text (11); the Combobox
  `<<ComboboxSelected>>` (9); `_wire_field` Enter and focus-out (9); the flag Checkbuttons (10).
- **State read:** `self.overrides` through the refresh methods; `_oe.DISTANCES`.
- **State written:** widget references: `txt_traits`, `ml_table`, `var_ov_title`, `ov_vars`, `ov_widgets`, `var_ov_note`.
- **Literals:** "Traits"; "Moves on the page (tools/move_editor/move_overrides/char_XX.json): double-click a cell, or Enter
  on a row, to edit"; "Selected move"; "Name:", "Properties:", "Measure input:", "Distance:", "Setup:"; "No hitbox
  (non-attack)"; "Force attack"; "Unused (skip)"; Text sizes `height=10, width=34`; `maxundo=200`; wraplength 260 and 900.
- **Tooltips:** `override_panel` (Traits hint), `ov_traits`, `ml_table` (on `view`). Labels get tips from `apply_tooltips`
  (`tooltip.py` 496-497, the override labels).
- **Tests:** `test_polish14.py` 44, 52 (`_char_layout`), 188 (`test_the_table_lists_every_row_of_the_page`); `test_layout_shell.py`
  215 (`test_ctrl_z_in_the_traits_box_does_not_run_the_editors_undo`); `test_editor.py` test_32 (1177-1243).
- **C-lib cross-reference:** the table is `tools/c/editor/movelist_table.h` (see section 2); the Traits Text has no C
  counterpart in this pass.

### 1. `_overrides_dirty`

- **Span:** 4768-4769.
- **Signature:** `def _overrides_dirty(self) -> bool:`
- **Effect:** True when the in-memory overrides differ from the saved copy.
- **Logic:** `return self.overrides != self._overrides_saved`.
- **Callers:** the save path and `_unsaved_areas` (char section); the full caller list was not read in this pass.
- **State read:** `self.overrides`, `self._overrides_saved`.
- **Tests:** none direct.
- **C-lib cross-reference:** none.

### 2. `_refresh_override_panel`

- **Span:** 4771-4811.
- **Signature:** `def _refresh_override_panel(self) -> None:`
- **Effect:** Fills the Traits box and the "Selected move" panel from the current selection.
- **Logic (in order):**
  1. Set `_ov_loading` so the edit handlers ignore the writes this method makes.
  2. Call `_refresh_movelist_table()` (3, app.py 4777).
  3. Fill `txt_traits` from `_oe.traits_text`.
  4. Title, one of three:
     - `f"{em.label}  [{em.input}]"` when the selected move is on the movelist page;
     - "...: not on the movelist page (pick it from a category)" when it is not;
     - "Pick a move of the movelist page in the Move list to edit its name and hints." when nothing is selected.
  5. Set `ov_vars` and `ov_widgets`: distance is readonly; the others are normal or disabled by the field rules.
  6. Set the flag Checkbuttons from the move's state.
  7. Notes: "Stored in: " for name and properties, plus disabled-reason notes grouped by note text.
- **Callers:** `_apply_overrides_to_page` (7), `_override_field_edited`
  (9) and others (many sites; not all listed).
- **Tk calls:** `Text.delete`, `Text.insert`, `StringVar.set`, widget `state` or `configure`.
- **Literals:** the three title strings above; "Stored in: ".
- **Tests:** `test_editor.py` test_31 (1177), test_32 (1203). `test_polish14.py` 197, 210 (movelist tests).
- **C-lib cross-reference:** `tools/c/lib/override_edit.h` 59, 62, 65, 68, 73, 77-79 (the `_oe` functions this calls).

### 3. `_refresh_movelist_table`

- **Span:** 4815-4839.
- **Signature:** `def _refresh_movelist_table(self) -> None:`
- **Effect:** Rebuilds the table rows from the editor moves, with the cached measurement, and selects the current row.
- **Logic (in order):**
  1. Return when `self.ml_table` is None.
  2. Build rows only when `self.char_data` is set; otherwise `rows` stays empty.
  3. `load_measured(self.repo_root)` for the measurement data.
  4. For each editor move `em`: `_oe.describe(em)`, then the fields `name`, `properties`, `input`, `setup`, with fallbacks
     `em.label`, `", ".join(em.props)`, `""`, and `em.setup`.
  5. `vals["c"]` is `"/".join(row.values()[k] for k in ("st", "act", "rec"))` or `"-"`: the C-side frame data (startup,
     active, recovery).
  6. `vals["m"]` is `"-"`, `"not measured"`, or `meas.status`.
  7. Each row: `MlRow(editor_key(em), em.category, em.input, vals, can, em)`.
  8. `tbl.set_rows(rows)` (app.py 4837).
  9. `tbl.select_key(...)` (4839). This runs even when `char_data` is falsy, so an empty table still gets a selection call.
- **Callers:** `_refresh_override_panel` (2) and `_rebuild_editor_moves` (13). `measure_movelist` is not read in this pass.
- **Tk calls:** through `MovelistTable` only.
- **Literals:** column values `"-"`, `"not measured"`; the `("st", "act", "rec")` key order.
- **Tests:** `test_polish14.py` 188 (`test_the_table_lists_every_row_of_the_page`), 197, 210, 233, 253, 268.
- **C-lib cross-reference:** `movelist_table_set_rows` and `movelist_table_select_key` (section 2) take the same rows and key.

### 4. `_on_ml_pick`

- **Span:** 4841-4850.
- **Signature:** `def _on_ml_pick(self, row: MlRow) -> None:`
- **Effect:** Handles a row being picked in the table: selects the move in the editor and remembers the key so the table keeps
  the row selected after a rebuild.
- **Logic:** `self._tree_prefer = row.key`; then `_pick_editor_move(em)` with `em = row.em`.
- **Callers:** the table's `on_pick` callback (`MovelistTable`, app.py 1978); `_on_ml_edit` (6, app.py 4864).
- **State written:** `self._tree_prefer`.
- **Tests:** `test_polish14.py` 268 is a movelist table test; whether it covers this callback was not read.
- **C-lib cross-reference:** `movelist_table_pick` (section 2) raises the callback.

### 5. `_on_ml_blocked`

- **Span:** 4852-4857.
- **Signature:** `def _on_ml_blocked(self, row: MlRow, field: str) -> None:`
- **Effect:** Explains why an edit on a table cell was refused.
- **Logic:** two messages, depending on the field:
  - For the `[C]` and `[M]` columns: "[C] and [M] are results, not fields: Measure & Update Movelist refreshes [M]."
  - Otherwise: "{name}: {field} has no place for this kind of move" plus the note from the field's rule.
- **Callers:** the table's `on_blocked` callback (app.py 1978).
- **Literals:** the two message strings above.
- **Tests:** `test_polish14.py` 233 and 253 are movelist table tests; whether they reach blocked cells was not read.
- **C-lib cross-reference:** `movelist_table_begin_edit` (section 2) is the call that reaches this path.

### 6. `_on_ml_edit`

- **Span:** 4859-4870.
- **Signature:** `def _on_ml_edit(self, row: MlRow, field: str, text: str) -> None:`
- **Effect:** Applies a typed edit to a table cell.
- **Logic (in order):**
  1. Call `_on_ml_pick(row)` (4, app.py 4864). This runs before the check below.
  2. If `editor_key(em) != row.key` (app.py 4866), return. The check uses the editor move after the pick.
  3. Otherwise, apply the text to `field` through `_override_field_edited` (9) or the matching path.
- **Callers:** the table's `on_edit` callback (app.py 1978).
- **Tests:** `test_polish14.py` 197, 210 cover table edits.
- **C-lib cross-reference:** `movelist_table_commit_edit` (section 2).

### 7. `_apply_overrides_to_page`

- **Span:** 4872-4890.
- **Signature:** `def _apply_overrides_to_page(self) -> None:`
- **Effect:** Rebuilds the page's data from the overrides after a commit that changed names, hints or the movelist.
- **Logic (in order):**
  1. Rebuild `char_catalog`.
  2. Rebuild `_state_links` (from `ternary_links`).
  3. Rebuild `editor_moves` (from `build_editor_moves`).
  4. Keep the selection by the triple `(category, move_id, input)`.
  5. `_refresh_move_dropdown()`.
  6. `_refresh_version_dropdown()`.
  7. `_refresh_override_panel()` (2).
  8. `_schedule_live_readout()`.
- **Callers:** `_commit_overrides` (8) when `rebuild=True`.
- **State written:** `char_catalog`, `_state_links`, `editor_moves`, the two dropdowns, the selection.
- **Tests:** `test_catalog_forms.py` 845 (`test_the_app_callers`) reaches the catalog rebuild.
- **C-lib cross-reference:** `tools/c/lib/editor_data.h` 157 (`build_editor_moves` counterpart), `tools/c/lib/move_catalog.h` 216.

### 8. `_commit_overrides`

- **Span:** 4892-4898.
- **Signature:** `def _commit_overrides(self, trial: Any, status: str, rebuild: bool = True) -> None:`
- **Effect:** The shared commit for all override edits: one undo step, the new overrides, an optional rebuild, a status line.
- **Logic:** `self._push_undo()` (app.py 2182); set `self.overrides = trial`; if `rebuild`, call `_apply_overrides_to_page()` (7);
  set the status text.
- **Callers:** `_override_field_edited` (9), `_override_flag_edited` (10), `_override_traits_edited` (11, with `rebuild=False`).
- **State written:** `self.overrides`, the undo stack, the status line.
- **Tests:** `test_editor.py` test_32 (1203) reaches it through the three edit handlers.
- **C-lib cross-reference:** `tools/c/lib/override_edit.h` (commit and set functions, 59-79).

### 9. `_override_field_edited`

- **Span:** 4900-4923.
- **Signature:** `def _override_field_edited(self, field: str) -> None:`
- **Effect:** Applies one typed field of the "Selected move" panel to a copy of the overrides, then commits.
- **Logic (in order):**
  1. Return when `_ov_loading` is set (the panel is being filled).
  2. `trial = copy.deepcopy(self.overrides)`.
  3. `_oe.set_field(trial, ..., field, value)`.
  4. On `ValueError`, put the message in the status and return without committing.
  5. Otherwise `_commit_overrides(trial, msg)` (8), where `msg` is
     `f"{em.label}: {field} changed ({st.note}). Save writes it."`.
- **Callers:** the Entries (`_wire_field`, app.py 2006), the Distance Combobox (app.py 2001), `_override_flag_edited` (10 through
  `_commit_overrides`), and the table path `_on_ml_edit` (6).
- **Literals:** the message template above; "Save writes it."
- **Tests:** `test_editor.py` test_32 (1230, 1235) call it directly.
- **C-lib cross-reference:** `tools/c/lib/override_edit.h` 59-79 (`set_field`, the field names, the `copy` trial).

### 10. `_override_flag_edited`

- **Span:** 4925-4926.
- **Signature:** `def _override_flag_edited(self, flag: str) -> None:`
- **Effect:** Delegates a Checkbutton change to the field path.
- **Logic:** calls `_override_field_edited(flag)` (9) with the flag name.
- **Callers:** the flag Checkbuttons (app.py 2011-2017).
- **Tests:** `test_editor.py` test_32 (1239).
- **C-lib cross-reference:** `tools/c/lib/override_edit.h` 77-79 (`FLAG_FIELDS`).

### 11. `_override_traits_edited`

- **Span:** 4928-4934.
- **Signature:** `def _override_traits_edited(self, event: Any = None) -> None:`
- **Effect:** Stores the Traits text on focus-out.
- **Logic:** `_oe.set_traits(trial, self.txt_traits.get("1.0", "end"))` on a deep copy; the status reads "Traits changed. Save writes
  them."; `_commit_overrides(trial, ..., rebuild=False)` (8).
- **Callers:** the Traits Text `<FocusOut>` (app.py 1971).
- **Literals:** "Traits changed. Save writes them."
- **Tests:** `test_editor.py` test_32 (1243); `test_layout_shell.py` 215 (Ctrl+Z in the Traits box does not run the editor undo).
- **C-lib cross-reference:** `tools/c/lib/override_edit.h` (`set_traits`, `traits_text`, 59-73).

### 12. `_write_src_stage`

- **Span:** 4936-4945.
- **Signature:** `def _write_src_stage(self) -> bool:`
- **Effect:** Writes the staged source to `src/`, clears the stage, and refreshes the source panels. Part of the save path.
- **Logic:** `stage.commit()`; `stage.reset(())`; `_refresh_src_panels()` (char section; app.py 4944).
- **Callers:** the save path (`save_all`, app.py 4958-5077; not read in this pass).
- **Tests:** none direct.
- **C-lib cross-reference:** `tools/c/lib/src_stage.h` 65-122 (`commit`, `reset`); `src_patch.h`.

### 13. `_rebuild_editor_moves`

- **Span:** 4947-4956.
- **Signature:** `def _rebuild_editor_moves(self) -> None:`
- **Effect:** Rebuilds `editor_moves` after a source change and keeps the selection.
- **Logic:** rebuild `editor_moves`; reselect by key; `_refresh_move_dropdown()`; `_refresh_movelist_table()` (3).
- **Callers:** `_write_src_stage` path and other sites not read in this pass.
- **State written:** `editor_moves`, the selection, the dropdown.
- **Tests:** `test_keyboard2.py` 305 (`test_ctrl_m_measures_and_ctrl_b_rebuilds`) covers the rebuild key.
- **C-lib cross-reference:** `tools/c/lib/editor_data.h` 157.

---

## 2. Constants, state and helpers

State (`app.py` unless stated):

| Name | Kind | Set or read at | Notes |
|---|---|---|---|
| `overrides`, `_overrides_saved` | dict | written 8; read 1 | Dirty check in 1. |
| `_ov_loading` | `bool` | set in 2; read in 9 | Guards the edit handlers during a refresh. |
| `_tree_prefer` | key | written in 4 | Keeps the table selection after a rebuild. |
| `ml_table` | `MovelistTable` | built in B (1978) | Holds the table and callbacks. |
| `txt_traits` | `tk.Text` | built in B | Undo on, `maxundo=200`. |
| `ov_vars`, `ov_widgets`, `var_ov_title`, `var_ov_note` | widget and var refs | built in B; set in 2 | Edit panel. |
| `editor_moves`, `char_catalog`, `_state_links` | lists and dicts | rebuilt in 7 and 13 | Page data. |
| `var_update_ml` | `BooleanVar` | built in A | Save option. |

Helpers called and not counted here: `_push_undo` (app.py 2182), `_pick_editor_move`, `_refresh_move_dropdown`,
`_refresh_version_dropdown`, `_schedule_live_readout`, `load_measured`, `editor_key`, `build_editor_moves`, `_oe.describe`,
`_oe.set_field`, `_oe.set_traits`, `_oe.traits_text`, `_oe.DISTANCES`, `_oe.TEXT_FIELDS`, `_oe.FLAG_FIELDS`.

C counterparts:

| Python | C | Header and lines |
|---|---|---|
| `MovelistTable(parent, on_pick, on_edit, on_blocked)` | `movelist_table_new` | `tools/c/editor/movelist_table.h` 20-37 |
| `MovelistTable.view` | `movelist_table_view` | same, 20-37 |
| `MovelistTable.set_rows` (called in 3) | `movelist_table_set_rows` | same |
| `MovelistTable.select_key(key, scroll)` (3) | `movelist_table_select_key(t, key, bool scroll)` | same |
| `MovelistTable.pick` (4) | `movelist_table_pick` | same |
| `MovelistTable.begin_edit` (5) | `movelist_table_begin_edit` | same |
| `MovelistTable.commit_edit` (6) | `movelist_table_commit_edit` | same |
| `MovelistTable.cancel_edit` | `movelist_table_cancel_edit` | same |
| row access and path | `movelist_table_row`, `movelist_table_row_iid`, `movelist_table_path`, `movelist_table_selected_key` | same |
| editing state | `movelist_table_editing`, `movelist_table_editor`, `movelist_table_entry_text`, `movelist_table_set_entry_text` | same |
| `override_edit` set and traits | `override_edit.h` 59-79 | `tools/c/lib/override_edit.h` |
| `editor_moves` build | `build_editor_moves` | `tools/c/lib/editor_data.h` 157 |
| catalog | `tools/c/lib/move_catalog.h` 216 | |

---

## 3. Cross-section calls and untested paths

Cross-section calls:

- `_build_ui` (app.py 1139-1159) builds this workspace and then calls `_apply_tooltips()` (1159).
- `_refresh_src_panels` (char section) is called from `_write_src_stage` (12) and others.
- `_stage_op` and `_assist_changed` (assists section) are separate from this section's edit path.
- `measure_movelist` (app.py about 5096, outside this section) is the Measure button's command.
- `_overrides_dirty` (1) has callers that were not all located in this pass.

Untested paths:

- `_refresh_movelist_table` (3), step 9: the `select_key` call on an empty table is not asserted.
- `_on_ml_edit` (6): the check order (pick before the key test) has no test.
- `_apply_overrides_to_page` (7): no test checks the selection keeps `(category, move_id, input)`.
- `_write_src_stage` (12) and `_rebuild_editor_moves` (13): no direct test.

---

## 4. Open questions

1. `_on_ml_edit` (6) calls `_on_ml_pick(row)` (app.py 4864) before the check `editor_key(em) != row.key` (app.py 4866). The
   pick changes the selection, so the check runs after it. Decide whether the port keeps this order.
2. `_refresh_movelist_table` (3, step 9) calls `tbl.select_key` even when `char_data` is falsy. The C port should decide whether
   an empty table selects anything.
3. `measure_movelist` (about app.py 5096) is outside this span. The movelist doc does not describe it; the measure section must.
4. `_refresh_override_panel` (2) is called from many sites. The port should list them all before choosing where the refresh lives.
5. `_write_src_stage` (12) is a save-path method. Decide whether it belongs in this document or in the save section, and move it
   if needed.
6. `_override_traits_edited` (11) uses `rebuild=False`. The port should check that the traits do not change the movelist
   (they do not, per the code read here), so no refresh is needed.
7. `_override_field_edited` (9): `copy.deepcopy` runs on every field edit. The C port needs a copy or undo-based equivalent
   that gives the same result.
