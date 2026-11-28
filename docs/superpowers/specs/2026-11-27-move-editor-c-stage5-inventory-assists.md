# Stage 5 inventory: assists and timers workspace in `tools/move_editor/app.py`

Read-only inventory for the C port of the move editor (Stage 5, the Assists and timers workspace: assist slots,
THC hypers, counters, and the timer and install rows). Nothing in the repository was changed, no tests were run,
and no program was started.

Sources, read line by line:

- `tools/move_editor/app.py` 1900-1919 (workspace builder), 4471-4762 (the 13 assist methods).
- Cross-checks: `app.py` 1156 (call from `_build_ui`), 2182 (`_push_undo`), 4703-4731 (`_stage_op`, read in full).
- `tools/move_editor/test_editor.py`, `test_catalog_forms.py`, `test_tooltips.py` (test names and line numbers).

Bare `app.py:NNN` means `tools/move_editor/app.py`. Method spans below are in that file unless stated.

---

## 0. Method index

Method count for this section: **14** (1 in the workspace builder group plus 13 in the assist group). The C-side
calls are named in section 1 of each method.

| # | Method | Span | Lines | Kind |
|---|---|---|---|---|
| A | `_build_assist_workspace` | 1900-1919 | 20 | workspace builder |
| 1 | `_sp_label` | 4471-4473 | 3 | helper (display text) |
| 2 | `_sp_macro` | 4475-4478 | 4 | static helper (parse) |
| 3 | `_sp_choices` | 4480-4485 | 6 | helper (catalog filter) |
| 4 | `_level_text` | 4487-4489 | 3 | static helper |
| 5 | `_refresh_assist_panel` | 4491-4514 | 24 | rebuild |
| 6 | `_build_assist_slot` | 4516-4600 | 85 | rebuild (one slot) |
| 7 | `_build_timer_rows` | 4602-4624 | 23 | rebuild (timers) |
| 8 | `_defer_src_edit` | 4626-4634 | 9 | scheduler |
| 9 | `_assist_changed` | 4636-4687 | 52 | edit handler |
| 10 | `_timer_changed` | 4689-4701 | 13 | edit handler |
| 11 | `_stage_op` | 4703-4731 | 29 | staging (shared) |
| 12 | `_jump_to_assist_move` | 4733-4739 | 7 | navigation |
| 13 | `_jump_to_macro` | 4741-4762 | 22 | navigation |

---

## 1. Methods

### A. `_build_assist_workspace`

- **Span:** 1900-1919.
- **Signature:** `def _build_assist_workspace(self, page: ttk.Frame) -> None:`
- **Effect:** Builds the "Assists & Timers" tab. A LabelFrame titled `"Assists & Timers (src/s_plXX.c, src/chrdef.c, src/sel_light.c)"`
  holds a hint label and two empty containers, `self.assist_box` and `self.timer_box`, which `_refresh_assist_panel`
  fills.
- **Callers:** `_build_ui` (app.py 1156).
- **Tk calls:** `ttk.LabelFrame`, `ttk.Label` for the hint, `ttk.Frame` for each box.
- **Hint text (verbatim):** "Edits are staged: Save writes them to src/ (with a backup), then rebuild the EXE. Undo/Redo
  cover them."
- **Event fields:** none.
- **State read:** none.
- **State written:** `self.assist_box`, `self.timer_box`.
- **Tooltips:** the workspace tips are applied later by `_apply_tooltips` (app.py 1159), not here.
- **Tests:** `test_layout_shell.py` `test_five_workspaces` (line 50) checks the tab set only.
- **C-lib cross-reference:** none in this pass.

### 1. `_sp_label`

- **Span:** 4471-4473.
- **Signature:** `def _sp_label(self, macro: str) -> str:`
- **Effect:** Returns the display text for a special-move macro: the move's name followed by the macro in parentheses.
- **Logic:** `name = _fd.move_names(...).get(macro) or _mc.humanize(macro)`; returns `f"{name} ({macro})"`.
  The name comes from the frame-data name table first, then from `humanize` on the macro as a fallback.
- **Callers:** `_build_assist_slot` (6), `_sp_choices` display path (3) when building combobox labels.
- **State read:** the frame-data name table (`_fd`) and the catalog humanizer (`_mc`).
- **Tests:** `test_catalog_forms.py` (845) reaches it through `_jump_to_macro`.
- **C-lib cross-reference:** the same name lookup belongs to the move catalog (`tools/c/lib/move_catalog.h` 216, per the
  char section).

### 2. `_sp_macro`

- **Span:** 4475-4478. **Decorator:** `@staticmethod`.
- **Signature:** `def _sp_macro(text: str) -> Optional[str]:` (returns the macro or None; exact annotation not re-read).
- **Effect:** Extracts the macro name from a combobox label of the form produced by `_sp_label`.
- **Logic:** regex `\((pl[0-9a-f]{2}_sp_\w+)\)\s*$` applied to the text. The macro is the group.
- **Callers:** `_assist_changed` (9) for the move and THC move fields (its `macro` argument comes from here).
- **Literals:** `pl[0-9a-f]{2}` is the two-hex-digit character id prefix; `_sp_` is the special-move infix.
- **C-lib cross-reference:** the macro naming convention `plXX_sp_*` is the same one used by the routine names in
  `_stage_op` (11) and by `src/s_plXX.c`.

### 3. `_sp_choices`

- **Span:** 4480-4485.
- **Signature:** `def _sp_choices(self) -> List[str]:`
- **Effect:** Lists the labels for every special move of the current character, for the move combobox.
- **Logic:** prefix `f"pl{self.char_id:02x}_sp_"`. Keeps the catalog macros that start with the prefix, labels them via
  `_sp_label` (1), and sorts by `str.lower`.
- **Callers:** `_build_assist_slot` (6) for the move and THC move comboboxes.
- **Literals:** prefix format `pl{:02x}_sp_` (lowercase hex, two digits).
- **State read:** `self.char_id`, the catalog.
- **Tests:** `test_tooltips.py` 132 (`test_assist_rows_and_timer_rows_get_tips_when_rebuilt`) rebuilds the rows.
- **C-lib cross-reference:** `tools/c/lib/move_catalog.h` 216 (catalog lookup, by prefix).

### 4. `_level_text`

- **Span:** 4487-4489. **Decorator:** `@staticmethod`.
- **Signature:** `def _level_text(level: int) -> str:`
- **Effect:** Maps the level code to its letter. The map is `{0: "L", 1: "H"}`.
- **Callers:** `_build_assist_slot` (6) for the level combobox and the counter row.
- **Literals:** `0 -> "L"`, `1 -> "H"`.
- **C-lib cross-reference:** `tools/c/lib/src_stage.h` (65-122, `SrcOp` kinds) for the level field.

### 5. `_refresh_assist_panel`

- **Span:** 4491-4514.
- **Signature:** `def _refresh_assist_panel(self) -> None:`
- **Effect:** Clears `self.assist_box` and `self.timer_box`, then rebuilds every slot and every timer row.
- **Logic (in order):**
  1. Destroy the children of both boxes (the clear).
  2. If the character has no assist slots, show the label "This character has no assist slots." and skip slot building.
  3. Otherwise, for each `slot` in `_fd.ASSIST_NAMES`, call `_build_assist_slot(slot)` (6).
  4. Call `_build_timer_rows()` (7).
  5. Call `self._apply_tooltips()` (app.py 4514).
- **Callers:** through `_refresh_src_panels` (char section), called from `_restore_snapshot` (2159), `load_char`
  (2336), `_stage_op` (4730, method 11) and `_write_src_stage` (4944, movelist section). Direct callers:
  `_assist_changed` (9, on a bad offset) and `_timer_changed` (10, on a bad value).
- **Tk calls:** `winfo_children`, `destroy`, `ttk.Label`, `ttk.LabelFrame` (via 6).
- **Literals:** "This character has no assist slots."
- **Tests:** `test_tooltips.py` 132 (rebuild and tips) and `test_editor.py` test_21 (754) and test_22 (775) reach this path.
- **C-lib cross-reference:** none directly; the slot list is `_fd.ASSIST_NAMES` (frame data).

### 6. `_build_assist_slot`

- **Span:** 4516-4600 (85 lines; the largest method in this section).
- **Signature:** `def _build_assist_slot(self, slot: str) -> None:`
- **Effect:** Builds one LabelFrame for an assist slot, with its move, level, type, entry offset, THC rows and counter row.
- **LabelFrame title:** `f"{ASSIST_GREEK.get(slot, '')} {slot.title()}"`.
- **Rows and widgets:**
  - Move row: a label `"Assist move:"` (width 12) and a readonly Combobox (width 26) of `_sp_choices()` (3).
  - Level row: a Combobox (width 3) of `ASSIST_LEVELS`, bound to `_level_text` (4).
  - "Jump to Assist Move" button (4542), calls `_jump_to_assist_move(slot)` (12).
  - Type row: a label `"Type:"` (width 12) and a Combobox (width 14).
  - Entry offset row: label `"Entry offset:"`, then a Spinbox `from_=-32768, to=32767, width=7`. Its `command` is deferred
    through `_defer_src_edit` (8). `<Return>` and `<FocusOut>` are bound. `attach_tooltip(sp, FIELD_TOOLTIPS["assist_offset"])`.
  - THC rows (4560-4576): one row per THC hyper key, labels `"THC hyper:"` (one key) or `"THC hyper {k}:"` (several), with
    the same move and level comboboxes. The `thc_keys` rule decides how many rows exist. "Jump to THC Hyper" (4575) calls
    `_jump_to_macro` (13).
  - Counter row (4578-4592): the text is "(not the assist's move: edited on its own)" when the counter is a different move,
    or "same move as the assist (changes with it)" when it is the same.
  - Properties label (last): `font=("Consolas", 8)`, `wraplength=420`, text suffix "  [saved source: Save to refresh]".
- **Callers:** `_refresh_assist_panel` (5).
- **Event fields:** each combobox binds `<<ComboboxSelected>>` to `_assist_changed(slot, field)` (9); the offset Spinbox
  binds `<Return>` and `<FocusOut>` as described.
- **State read:** `self.char_id`, the assist info record for the slot (`info.counter_macro`, `info.counter_differs`
  are read in 9), the catalog.
- **State written:** none directly; the widgets are built from the current source state.
- **Literals:** widths 12, 26, 3, 14, 7; spinbox range `-32768` to `32767` (`Sint16`); font `("Consolas", 8)`;
  wraplength `420`; "Jump to Assist Move"; "Jump to THC Hyper"; "Entry offset:"; "Type:"; "Assist move:".
- **Tooltips:** `FIELD_TOOLTIPS["assist_offset"]` is attached directly. Other rows get tips from `apply_tooltips` at 4514.
- **Tests:** `test_tooltips.py` 132 covers the rebuilt rows and tips. `test_editor.py` test_22 (775) covers the edits.
- **C-lib cross-reference:** the offset and type fields map to `SrcOp` kinds `offset` and `type` (`tools/c/lib/src_stage.h`
  65-122).

### 7. `_build_timer_rows`

- **Span:** 4602-4624.
- **Signature:** `def _build_timer_rows(self) -> None:`
- **Effect:** Fills `self.timer_box` with one row per timer or install of the current character, under the LabelFrame title
  "Timers & installs (Timer_Gauge_Set)".
- **Logic:** for each timer entry, the row label is `td.label` at width 64, and the row shows its location as
  `td.file:td.line`. Tip `timer_row`. A Spinbox `from_=1, to=32767, width=7` holds the frame count, followed by a
  "frames" label. When the value is not patchable in the source, the row shows "no single number to edit in the source"
  and the spinbox is not used.
- **Callers:** `_refresh_assist_panel` (5).
- **Tk calls:** `ttk.LabelFrame`, `ttk.Label` (width 64), `ttk.Spinbox` (width 7), `ttk.Label` "frames".
- **Literals:** title "Timers & installs (Timer_Gauge_Set)"; spinbox `1` to `32767`; "frames";
  "no single number to edit in the source".
- **State read:** `td` (timer data entries of the character).
- **Tests:** `test_tooltips.py` 132 covers the timer row tips.
- **C-lib cross-reference:** `Timer_Gauge_Set` is the C call the rows describe; the frame-count field maps to the
  `timer` kind of `SrcOp` (`tools/c/lib/src_stage.h` 65-122).

### 8. `_defer_src_edit`

- **Span:** 4626-4634.
- **Signature:** `def _defer_src_edit(self, key: str, fn: Callable[[], None]) -> None:`
- **Effect:** Runs `fn` after `SRC_DEBOUNCE_MS` milliseconds, and cancels any earlier pending call for the same `key`.
- **Logic:** `self.root.after(SRC_DEBOUNCE_MS, fn)`; the earlier `after` id for `key` is cancelled first.
- **Callers:** the offset Spinbox command in `_build_assist_slot` (6); the timer spinboxes in `_build_timer_rows` (7) may
  use it too (not read in this pass).
- **State read:** `SRC_DEBOUNCE_MS` (module constant, value not re-read in this pass: 500 ms per the char section note).
- **State written:** the pending-call table keyed by `key`.
- **Tk calls:** `self.root.after`, `self.root.after_cancel`.
- **Tests:** none direct.
- **C-lib cross-reference:** none; a UI-only debounce.

### 9. `_assist_changed`

- **Span:** 4636-4687.
- **Signature:** `def _assist_changed(self, slot: str, field: str, entry: Optional[Any] = None) -> None:`
- **Effect:** Reads the widget for `field` of `slot`, turns it into a `SrcOp`, and stages it through `_stage_op` (11).
- **Fields:** `move`, `level`, `type`, `offset`, `thc_move`, `thc_level`, `counter_move`, `counter_level`.
- **Logic (in order):**
  1. For `field == "offset"`, parse the entry text as an integer. On `ValueError`, call `_refresh_assist_panel()` (5) and
     return silently (4659-4664). No message is shown.
  2. For move fields, `_sp_macro` (2) extracts the macro from the combobox text.
  3. `twin = bool(info.counter_macro) and not info.counter_differs` (4647). A twin means the counter is the same move as
     the assist, so one edit changes both routines.
  4. Build the `SrcOp` with `kind`, `id` (the slot), the parsed value and `twin`.
  5. `return self._stage_op(op)` (4687), which is the last line of the method.
- **Callers:** the comboboxes and the offset Spinbox in `_build_assist_slot` (6).
- **State read:** `info` (the assist record for the slot), the widgets.
- **State written:** through `_stage_op` only.
- **Literals:** the field names listed above; `ValueError` is the only error path handled here.
- **Tests:** `test_editor.py` test_22 (775) with `_assist_changed` at 788, 797, 802.
- **C-lib cross-reference:** each field corresponds to a `SrcOp` kind (`tools/c/lib/src_stage.h` 65-122); `twin` is a
  `SrcOp` field (`src_patch.h`).

### 10. `_timer_changed`

- **Span:** 4689-4701.
- **Signature:** `def _timer_changed(self, macro: str) -> None:`
- **Effect:** Reads the frame count for a timer row and stages a `timer` op when the value differs from the source.
- **Logic:** `frames = int(var.get().strip())`. On `ValueError`, `_refresh_assist_panel()` (5) and return. If `frames`
  differs from the current value, `_stage_op(SrcOp("timer", macro, value=frames))` (11).
- **Callers:** the timer Spinbox in `_build_timer_rows` (7).
- **Literals:** the op kind `"timer"`.
- **Tests:** `test_editor.py` test_26 (896), with `_timer_changed` at 909.
- **C-lib cross-reference:** the `timer` kind in `tools/c/lib/src_stage.h`.

### 11. `_stage_op`

- **Span:** 4703-4731.
- **Signature:** `def _stage_op(self, op: SrcOp) -> bool:`
- **Effect:** Applies one `SrcOp` to the staged source, handling the undo step and the twin confirmation.
- **Logic (in order):**
  1. `self._push_undo()` (app.py 2182).
  2. `stage.apply(op)` (the `SrcStage` method, in `tools/c/lib/src_stage.h`).
  3. On `SrcPatchError`: if `op.twin` and `"twin=False" in str(exc)`, call `_confirm("Change one routine only?", ...)`.
     If the user agrees, retry with `replace(op, twin=False)`. The string match on the exception text is the contract
     that routes here.
  4. Any other error calls `_error_dialog("Cannot change the source", ...)`.
  5. On failure, the undo step from step 1 is popped.
  6. On success, `self.dirty_src_c = True`, and the status reads "Staged ... (Save writes it to src/ and backs it up; then
     Rebuild EXE)."
  7. Always `_refresh_src_panels()` (4730), which is the last call before the return.
- **Callers:** `_assist_changed` (9) and `_timer_changed` (10). Other callers are in the char section.
- **State read:** `self.stage` (the `SrcStage`), `op`.
- **State written:** `self.dirty_src_c`, the undo stack, the status line.
- **Literals:** routine names `"plXX_sp_assist"` and `"plXX_sp_unison"` (the routines the twin prompt covers); message
  "Change one routine only?"; "Cannot change the source"; the status text above.
- **Tests:** `test_editor.py` test_23 (820) with `_stage_op` at 833; test_24 (842), 860.
- **C-lib cross-reference:** `SrcStage.apply`, `SrcPatchError`, `SrcOp` (`tools/c/lib/src_stage.h` 65-122;
  `tools/c/lib/src_patch.h`).

### 12. `_jump_to_assist_move`

- **Span:** 4733-4739.
- **Signature:** `def _jump_to_assist_move(self, slot: str) -> None:`
- **Effect:** Selects the move of an assist slot in the main move dropdown.
- **Logic:** reads the slot's macro, then goes through `_jump_to_macro` (13) with the current level.
- **Callers:** the "Jump to Assist Move" button in `_build_assist_slot` (6).
- **Tests:** `test_catalog_forms.py` 845 (`test_the_app_callers`) reaches it.
- **C-lib cross-reference:** none in this pass.

### 13. `_jump_to_macro`

- **Span:** 4741-4762.
- **Signature:** `def _jump_to_macro(self, macro: str, level: int) -> None:`
- **Effect:** Finds the editor move for `macro` at `level` and selects it. Two status messages cover the miss cases.
- **Logic:** looks up the macro in the catalog. On a miss, sets the status "no move of that name in the catalog." (4748).
  If the move has no animation state of its own, sets "no animation state of its own." (4762). Otherwise selects the
  move.
- **Callers:** `_jump_to_assist_move` (12); the "Jump to THC Hyper" button in `_build_assist_slot` (6).
- **Literals:** "no move of that name in the catalog."; "no animation state of its own."
- **Tests:** `test_catalog_forms.py` 845 (`test_the_app_callers`) and 867 (`_jump_to_macro`).
- **C-lib cross-reference:** the catalog lookup and the animation-state check belong to `tools/c/lib/move_catalog.h`
  (216) and `tools/c/lib/frame_data.h` (337-374).

---

## 2. Constants, state and helpers

State (`app.py` unless stated):

| Name | Kind | Set or read at | Notes |
|---|---|---|---|
| `assist_box`, `timer_box` | `ttk.Frame` | built in A; cleared and filled in 5 | Containers for the rows. |
| `char_id` | `int` | read in 3, 6 | Prefix for `_sp_choices`. |
| `dirty_src_c` | `bool` | set in 11 | Shared source-edit flag. |
| `SRC_DEBOUNCE_MS` | module constant | read in 8 | Debounce delay for source edits. |
| `ASSIST_NAMES`, `ASSIST_GREEK`, `ASSIST_LEVELS` | module constants (`_fd`, app) | read in 5, 6 | Slot names, Greek labels, level codes. |
| `FIELD_TOOLTIPS["assist_offset"]`, `"timer_row"` | tooltip keys (`tooltip.py` 155) | read in 6, 7 | Tooltip text. |

Helpers called and not counted here: `_push_undo` (2182), `_confirm`, `_error_dialog`, `_apply_tooltips` (app.py 1229),
`_refresh_src_panels` (char section), `_fd.move_names`, `_mc.humanize`, `stage.apply`.

Tooltip wiring: `_apply_tooltips` (app.py 1229) runs at `_build_ui` (1159) and again at 4514 from `_refresh_assist_panel`.
Rule order in `apply_tooltips` (`tooltip.py` 543-553): by variable, then label text via `TEXT_TIPS` (466-498; the assist
labels are at 490-495), then the label before an input.

C counterparts (declarations only, bodies not read in this pass):

| Python | C | Notes |
|---|---|---|
| `SrcStage`, `SrcOp`, `SrcPatchError` | `tools/c/lib/src_stage.h` 65-122; `src_patch.h` | `SrcOp` kinds: prop, assist, type, offset, unison, counter, timer. |
| move catalog lookup | `tools/c/lib/move_catalog.h` 216 | Used by `_sp_label`, `_sp_choices`, `_jump_to_macro`. |
| frame data | `tools/c/lib/frame_data.h` 337, 370, 372-374, 441, 443 | Name table and animation state. |

---

## 3. Cross-section calls and untested paths

Cross-section calls:

- `_refresh_src_panels` (char section) calls `_refresh_assist_panel` (5). Its callers are `_restore_snapshot` (2159),
  `load_char` (2336), `_stage_op` (4730) and `_write_src_stage` (4944).
- `_stage_op` (11) is counted here; the char section's staging methods also call it (see that section).

Untested paths (no test in `tools/move_editor/test_*.py`):

- `_build_assist_slot`'s counter row text (4578-4592): the twin and non-twin strings are not asserted.
- The `_defer_src_edit` debounce (8): no test of the cancel-and-replace behaviour.
- The `_assist_changed` offset parse failure (4659-4664): no test checks that it refreshes silently.
- `_build_timer_rows` "no single number to edit in the source" branch: no test.

Grep for `_build_assist_workspace|_refresh_assist_panel|_assist_changed|_timer_changed|_stage_op|_jump_to_macro`
across `tools/move_editor/test_*.py` gives the test lines in section 1.

---

## 4. Open questions

1. `_stage_op` (11) matches the exception text `"twin=False" in str(exc)` to decide whether to prompt. The C port needs a
   typed error code instead of a string match.
2. `_assist_changed` (9, step 1) refreshes the panel silently on a bad offset and shows no message. Decide whether the
   port should show the same error as other bad fields.
3. `_defer_src_edit` (8) uses a 500 ms debounce (the value of `SRC_DEBOUNCE_MS` was not re-read in this pass). Confirm the
   constant before the port copies it.
4. `_build_timer_rows` (7) has inline text literals ("Timers & installs (Timer_Gauge_Set)", "frames", "no single number
   to edit in the source"). Decide whether these go to a shared text table as the other tooltips do.
5. `_refresh_assist_panel` (5) calls `_apply_tooltips()` (4514), and `_build_ui` also calls it (1159). Confirm that
   running it twice is intended, or that the second call only fills new widgets.
6. `_sp_macro` (2) has no return annotation in the source read here; confirm its return type before the port.
7. `_jump_to_macro` (13): when the move exists but has no animation state, the status says so and nothing is selected.
   Confirm this is the intended behaviour for the port.
