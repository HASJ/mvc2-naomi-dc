# Stage 5 inventory: Character panel in `tools/move_editor/char_panel.py`

Read-only inventory for the C port of the move editor (Stage 5, Character workspace). Nothing in the repository was
changed, no tests were run, no program was started, and no commit was made.

Sources, all read line by line:

- `tools/move_editor/char_panel.py` 1-461 (the whole file, 461 lines).
- `tools/move_editor/app.py` 1884-1899 (`_build_character_workspace`).
- Cross-checks: `app.py` 249 (`class ScrollableFrame`), 822 (`_wire_field`), 1155 (caller of the workspace builder),
  1888 and 1890 (the builder's calls), 2159, 2336, 4730 and 4944 (callers of `_refresh_src_panels`).
- `tools/move_editor/tooltip.py` 144 (`attach_tooltip`).
- Tests: the real test files are `tools/move_editor/test_char_workspace.py`, `tools/move_editor/test_polish14.py`,
  `tools/move_editor/test_editor.py` and `tools/move_editor/test_layout_shell.py`. The path
  `tools/move_editor/tests` does not exist.

Bare `char_panel.py:NNN` means `tools/move_editor/char_panel.py`. Bare `app.py:NNN` means `tools/move_editor/app.py`.

---

## 0. Method index

Method count for this section: **14** (13 in `char_panel.py`, 1 in `app.py`).

| # | Method | File | Span | Lines |
|---|---|---|---|---|
| 1 | `_refresh_src_panels` | char_panel.py | 83-87 | 5 |
| 2 | `_refresh_character_panel` | char_panel.py | 99-130 | 32 |
| 3 | `_char_spin` | char_panel.py | 142-154 | 13 |
| 4 | `_char_const_field` | char_panel.py | 156-167 | 12 |
| 5 | `_build_character_panel` | char_panel.py | 169-294 | 126 |
| 6 | `_char_group` | char_panel.py | 296-304 | 9 |
| 7 | `_char_layout` | char_panel.py | 306-331 | 26 |
| 8 | `_char_on_configure` | char_panel.py | 333-334 | 2 |
| 9 | `_jump_matrix` | char_panel.py | 336-354 | 19 |
| 10 | `_const_rows` | char_panel.py | 356-369 | 14 |
| 11 | `_char_update_jumps` | char_panel.py | 408-428 | 21 |
| 12 | `_char_commit` | char_panel.py | 431-445 | 15 |
| 13 | `_char_commit_const` | char_panel.py | 447-461 | 15 |
| A | `_build_character_workspace` | app.py | 1884-1899 | 16 |

Not counted here: `char_columns` (char_panel.py 40), `_char_label` (133), `_char_equiv` (372), `_char_wide` helpers, and
`_wire_field` (app.py 822). They are read only as dependencies, and the canvas and field sections own them.

Module constants used by these methods: `_JUMP_LIVE` (char_panel.py 33), `COLS_2_FROM = 1100` (36),
`COLS_3_FROM = 2000` (37).

---

## 1. Methods

### 1. `_refresh_src_panels` (char_panel.py 83-87)

- **Span:** 83-87.
- **Signature:** `def _refresh_src_panels(self, rebuild: bool = False) -> None:`
- **Effect:** Refreshes every source-backed panel after a staged edit, a Save, or a load. It calls
  `_refresh_assist_panel()`, then `_refresh_character_panel(rebuild)`, then `_refresh_statusbar()`.
- **Callers:** `app.py` 2159 (in `_restore_snapshot`, 2135), 2336 (in `load_char`, 2287), 4730 (in `_stage_op`, 4703),
  4944 (in `_write_src_stage`, 4936-4945). `char_panel.py` has no caller of its own.
- **Tk calls:** none directly. It delegates.
- **Event fields:** none.
- **State read:** none directly.
- **State written:** none directly.
- **Logic:** Three calls in fixed order: assist panel, character panel (with `rebuild`), status bar.
- **Tests:** No direct test. Indirect coverage through `test_char_workspace.py` 128 (`test_an_edit_stages_a_prop_op_and_counts_as_unsaved`)
  and `test_editor.py` 788 (`app._assist_changed`).
- **C-lib cross-reference:** none found. This is orchestration in the Python app only.
- **Literals:** none.

### 2. `_refresh_character_panel` (char_panel.py 99-130)

- **Span:** 99-130.
- **Signature:** `def _refresh_character_panel(self, rebuild: bool = False) -> None:`
- **Effect:** Keeps the Character page in step with the loaded character. It builds a signature `sig` from the
  properties, the constants and the read-only rows. When `rebuild` is set, or the signature changed, it rebuilds the
  panel through `_build_character_panel`. Otherwise it updates the existing fields in place.
- **Callers:** `char_panel.py` 86 (in `_refresh_src_panels`), 438 (in `_char_commit`).
- **Tk calls:** via the helpers it invokes: `ttk.Spinbox` (through `_char_spin`), `ttk.Label` (through `_char_label`),
  `ttk.LabelFrame` (through `_char_group`). Its own body makes no direct Tk call in the span.
- **Event fields:** none.
- **State read:** `self._char_cp`, `self.char_sig`, `self._char_refreshing`, `self.char_fields`, `self.char_jump_text`,
  `self.char_box`, the `CharProps` from `cpr.read_character`, and the staged source state through `SrcStage`.
- **State written:** `self._char_cp`, `self.char_sig`, `self._char_refreshing`, `self.char_fields` (on rebuild),
  `self.char_jump_text`, the field `tk.StringVar` values, and the field `ttk` widget states.
- **Logic:** The signature decides rebuild versus in-place update. The `_char_refreshing` flag guards against
  re-entrant trace callbacks while variables are set. `_char_update_jumps` runs at the end of an update (line 130).
- **Tests:**
  - `test_char_workspace.py` 69 `test_fields_show_ryus_values`
  - `test_char_workspace.py` 82 `test_groups_are_on_the_page`
  - `test_char_workspace.py` 283 `test_switching_character_asks_first_when_a_property_is_staged`
- **C-lib cross-reference:** `tools/c/lib/char_props.h` `char_props_read_character` (line 137) and `char_props_get`.
  The signature comparison and the in-place update have no C counterpart (Tk state). Found: partial.
- **Literals:** none in this method.

### 3. `_char_spin` (char_panel.py 142-154)

- **Span:** 142-154.
- **Signature:**
  `def _char_spin(self, parent: tk.Misc, p: cpr.Prop, row: int, col: int, equiv: bool = False, span: int = 1) -> ttk.Spinbox:`
- **Effect:** Builds one property field: a `ttk.Spinbox` bound to a `StringVar`, wired through `_wire_field`. The commit
  calls `_char_commit(p.id)`.
- **Callers:** `char_panel.py` 192, 193, 195, 204, 210, 216, 217 (all inside `_build_character_panel`).
- **Tk calls:** `ttk.Spinbox(parent, from_=p.lo, to=p.hi, width=7, textvariable=var)`, then
  `_wire_field(sp, var, lambda i=p.id: self._char_commit(i), p.lo, p.hi, p.name)` (`real` defaults to False).
- **Event fields:** none read in this method. Key events are handled by `_wire_field` (app.py 822).
- **State read:** `p.lo`, `p.hi`, `p.id`, `p.name` from the `cpr.Prop` value.
- **State written:** the `StringVar` it is given, through the Spinbox; `self.char_fields` by the caller.
- **Logic:** `_wire_field` applies on Enter and focus-out, reverts on Escape, and steps by 10 with Shift+Up or
  Shift+Down for properties.
- **Tests:**
  - `test_char_workspace.py` 128 `test_an_edit_stages_a_prop_op_and_counts_as_unsaved`
  - `test_char_workspace.py` 138 `test_super_hop_fields_stage_edits_and_refuse_out_of_range_values`
  - `test_char_workspace.py` 179 `test_the_same_value_stages_nothing`
  - `test_char_workspace.py` 183 `test_a_bad_value_turns_the_field_red_and_stages_nothing`
  - `test_char_workspace.py` 191 `test_escape_puts_the_old_value_back_and_shift_arrows_step_ten`
- **C-lib cross-reference:** `tools/c/lib/char_props.h` `char_props_set_property` (line 143) and `char_props_apply_change`.
  Found.
- **Literals:** none.

### 4. `_char_const_field` (char_panel.py 156-167)

- **Span:** 156-167.
- **Signature:** `def _char_const_field(self, parent: tk.Misc, c: cpr.Constant, row: int, col: int) -> ttk.Spinbox:`
- **Effect:** Builds one constant field. Frame-count constants are whole numbers. Other kinds are real numbers.
- **Callers:** `char_panel.py` 359 (in `_const_rows`).
- **Tk calls:** `ttk.Spinbox(parent, from_=..., to=..., increment=..., width=9, textvariable=var)` with
  `whole = c.kind == "frames"`, `from_=1 if whole else 0`, `to=32767 if whole else 999`,
  `increment=1 if whole else 0.1`. The wiring is `_wire_field(..., real=True)` to `_char_commit_const`.
- **Event fields:** none read here.
- **State read:** `c.kind`, `c.value`, `c.id`, `c.name`.
- **State written:** the `StringVar` it is given.
- **Logic:** `whole` selects the integer range and the increment. Shift+Up and Shift+Down step by 1 for constants.
- **Tests:**
  - `test_char_workspace.py` 102 `test_own_routine_character_shows_constants_and_file_lines`
  - `test_char_workspace.py` 243 `test_a_constant_edit_is_staged_on_its_line`
- **C-lib cross-reference:** `tools/c/lib/char_props.h` `char_props_constant` (line 116) and `char_props_set_constant`.
  Found.
- **Literals:** none in this method.

### 5. `_build_character_panel` (char_panel.py 169-294)

- **Span:** 169-294.
- **Signature:** `def _build_character_panel(self, cp: cpr.CharProps) -> None:`
- **Effect:** Builds the whole Character page for the loaded character: the hint, the groups (Walk, Jump, Super jump, Air
  jump, Super Hop, Air limits, Air dash, Dash & flight, Body), the wide shared group, and the jump matrix. It ends by
  calling `_char_layout(force=True)` (line 294).
- **Callers:** `char_panel.py` 112 (in `_refresh_character_panel`). `app.py` 1888 names it in the builder comment only.
- **Tk calls:** `ttk.Label` (hint and notes via `_char_label`), `ttk.LabelFrame` (via `_char_group`), `ttk.Spinbox`
  (via `_char_spin`), `ttk.Label` for read-only rows, `attach_tooltip(...)` for every widget.
- **Event fields:** none.
- **State read:** `cp` (`cpr.CharProps`), `FIELD_TOOLTIPS` (tooltip.py).
- **State written:** `self.char_fields`, `self._char_groups`, `self._char_wide`, `self._char_note`, `self.char_jump_text`.
- **Logic:** Creates groups in reading order, because Tab follows creation order (see `_char_group`). The wide group
  (the shared note) is placed below the others. Air-dash columns follow the character's family
  (`char_props_air_dash_family`), and a character with its own routine shows its constants.
- **Tests:**
  - `test_char_workspace.py` 82 `test_groups_are_on_the_page`
  - `test_char_workspace.py` 88 `test_air_dash_columns_follow_the_family`
  - `test_char_workspace.py` 114 `test_every_widget_has_a_tooltip_and_the_game_ones_say_read_by`
  - `test_char_workspace.py` 121 `test_shared_multipliers_are_read_only_with_a_note`
  - `test_char_workspace.py` 151 `test_super_hop_steering_and_limits_show_values_and_support_undo`
  - `test_polish14.py` 44 `test_char_columns_follow_the_width`
- **C-lib cross-reference:** `tools/c/lib/char_props.h` `char_props_prop_describe`, `char_props_constant_describe`,
  `char_props_readonly_describe`, `char_props_air_dash_family`. Found.
- **Literals (verbatim):**
  - line 173 (hint): `"Edits are staged like the timers: Save writes them to src/ (with a backup), then Rebuild EXE. Undo / Redo cover them."`
    with tooltip `FIELD_TOOLTIPS["char_hint"]`.
  - line 196: `"Walk speeds in 1/256 dot per frame (negative is backward). Hover a field for the dots."`
    The tooltip `FIELD_TOOLTIPS["char_hint"]` is applied to this text label (see open question 4).
  - group titles: `Walk`, `Jump`, `Super jump`, `Air jump`, `Super Hop`, `Air limits`, `Air dash`, `Dash & flight`, `Body`,
    and the wide group `Shared by every character (read-only)`.
  - lines 290-292 (shared note): `"They are the same for every character, so they are not editable here."` The note quotes
    `src/pl_sub.c:787-790` and `src/pl_sub.c:825`, and it is tooltipped with `FIELD_TOOLTIPS["char_shared_note"]`.
  - line 270: `"This character runs its own air dash routine, so the shared table is not read."`
  - line 279: `"Nothing found in this character's dash code."`

### 6. `_char_group` (char_panel.py 296-304)

- **Span:** 296-304.
- **Signature:** `def _char_group(self, parent: tk.Misc, title: str, wide: bool = False) -> ttk.LabelFrame:`
- **Effect:** Creates one titled group in reading order. The placement is done later by `_char_layout`.
- **Callers:** `char_panel.py` 187, 200, 220, 242, 252, 275, 282, 289 (all inside `_build_character_panel`).
- **Tk calls:** `ttk.LabelFrame(parent, text=title)`.
- **Event fields:** none.
- **State read:** `title`, `wide`.
- **State written:** `self._char_groups` (the reading-order list), and `self._char_wide` when `wide` is True.
- **Logic:** Tab order follows creation order, so the group is created in reading order, not placed in grid order.
- **Tests:**
  - `test_polish14.py` 71 `test_char_groups_are_created_in_reading_order`
- **C-lib cross-reference:** none found. Tk layout only.
- **Literals:** the group titles listed under method 5.

### 7. `_char_layout` (char_panel.py 306-331)

- **Span:** 306-331.
- **Signature:** `def _char_layout(self, force: bool = False) -> None:`
- **Effect:** Places the groups into 1, 2 or 3 columns by the current width. It uses `char_columns(width)`, with the
  thresholds `COLS_2_FROM = 1100` and `COLS_3_FROM = 2000`. Column weights use `uniform="chargroup"`. The wrap length is
  `max(300, width - 60)`.
- **Callers:** `char_panel.py` 294 (in `_build_character_panel`), 334 (in `_char_on_configure`).
  `test_polish14.py` 52 calls `app._char_layout`.
- **Tk calls:** `grid.columnconfigure(c, weight=..., uniform="chargroup")`, `grid(...)` on each group, `winfo_width()`,
  and `wraplength` on the note labels.
- **Event fields:** none (the event is taken by `_char_on_configure`, not here).
- **State read:** `self._char_groups`, `self._char_wide`, `self._char_cols`, `self.char_box.winfo_width()`.
- **State written:** `self._char_cols`; grid placement of each group.
- **Logic:** Recomputes the column count from the width. It returns early when `force` is False and the count is
  unchanged (the `_char_cols` guard). The wide group is always placed across the full width below the others.
- **Tests:**
  - `test_polish14.py` 44 `test_char_columns_follow_the_width`
  - `test_polish14.py` 59 `test_char_groups_reflow_to_one_two_or_three_columns`
  - `test_polish14.py` 52 (direct call to `_char_layout`)
- **C-lib cross-reference:** none found. Tk grid layout only. `char_columns` (char_panel.py 40) has no C counterpart
  found.
- **Literals:** none.

### 8. `_char_on_configure` (char_panel.py 333-334)

- **Span:** 333-334.
- **Signature:** `def _char_on_configure(self, _event: Optional[tk.Event] = None) -> None:`
- **Effect:** Reflows the Character page when its box is resized.
- **Callers:** `app.py` 1890 (`self.char_box.bind("<Configure>", self._char_on_configure)`).
- **Tk calls:** none directly. It calls `self._char_layout()` at line 334.
- **Event fields:** `<Configure>` is bound. The `_event` argument is not read; the body only calls `_char_layout`.
- **State read:** via `_char_layout`.
- **State written:** via `_char_layout`.
- **Logic:** One line. Every `<Configure>` event reruns the layout, and the `_char_cols` guard in `_char_layout` stops
  needless work.
- **Tests:**
  - `test_polish14.py` 59 `test_char_groups_reflow_to_one_two_or_three_columns`
- **C-lib cross-reference:** none found.
- **Literals:** none.

### 9. `_jump_matrix` (char_panel.py 336-354)

- **Span:** 336-354.
- **Signature:** `def _jump_matrix(self, f: ttk.LabelFrame, by: Dict[str, cpr.Prop], prefix: str, row0: int) -> None:`
- **Effect:** Builds the jump summary block inside a group: the peak and time in the air labels, and the speeds in
  1/256 dot per frame.
- **Callers:** `char_panel.py` 206 (in `_build_character_panel`).
- **Tk calls:** `ttk.Label` for the summary and for `self.char_jump_text[...]` values, with `textvariable` set to a
  `StringVar`, and `attach_tooltip(...)`.
- **Event fields:** none.
- **State read:** `by` (`dict` of `cpr.Prop`), `prefix`.
- **State written:** `self.char_jump_text`, the per-row `StringVar`s, the Spinbox wiring through `_char_spin`.
- **Logic:** Builds the matrix rows for each jump kind and direction, keyed by `f"{prefix}_{...}"`. The live text is
  refreshed by `_char_update_jumps`.
- **Tests:**
  - `test_char_workspace.py` 204 `test_peak_and_air_time_follow_the_fields_as_typed`
  - `test_char_workspace.py` 225 `test_an_edit_moves_the_peak_and_undo_puts_everything_back`
- **C-lib cross-reference:** `tools/c/lib/char_props.h` `char_props_prop_dots` (line 121). Found.
- **Literals (verbatim):**
  - line 345: `"Peak and time in the air"`
  - line 354: `"Speeds in 1/256 dot per frame; gravity is added to the rise speed every frame."`

### 10. `_const_rows` (char_panel.py 356-369)

- **Span:** 356-369.
- **Signature:** `def _const_rows(self, f: ttk.LabelFrame, cp: cpr.CharProps, group: str, row: int) -> int:`
- **Effect:** Builds the constant rows of one group, returns the next free grid row. Each constant gets a field
  (`_char_const_field`), a read-only row, or a shared row.
- **Callers:** `char_panel.py` 272, 276, 277 (in `_build_character_panel`).
- **Tk calls:** `ttk.Label` with the labels `"  (shared)"` and `"  (read-only)"`, `attach_tooltip(...)`.
- **Event fields:** none.
- **State read:** `cp`, `group`, `row`, the `cpr.Constant` and read-only (`ro`) entries.
- **State written:** `self.char_fields` (for editable constants), grid placement.
- **Logic:** A read-only row shows the tooltip built from `ro.why`, `ro.file`, `ro.line`, `ro.function`, `ro.expr`.
- **Tests:**
  - `test_char_workspace.py` 102 `test_own_routine_character_shows_constants_and_file_lines`
  - `test_char_workspace.py` 114 `test_every_widget_has_a_tooltip_and_the_game_ones_say_read_by`
- **C-lib cross-reference:** `tools/c/lib/char_props.h` `char_props_constant` (line 116), `char_props_constant_describe`,
  `char_props_readonly_describe`. Found.
- **Literals (verbatim):**
  - line 364 (read-only tooltip): `f"{ro.why}\n\nRead by: {ro.file}:{ro.line} ({ro.function}). Not editable here: {ro.expr}"`
  - labels: `"  (shared)"` and `"  (read-only)"`.

### 11. `_char_update_jumps` (char_panel.py 408-428)

- **Span:** 408-428.
- **Signature:** `def _char_update_jumps(self) -> None:`
- **Effect:** Recomputes the jump summary text from the current field values, using `cpr.simulate_jump`.
- **Callers:** `char_panel.py` 130 (in `_refresh_character_panel`), 406 (in `_char_equiv`, span 372-407, outside this file's
  inventory span).
- **Tk calls:** `self.char_jump_text[key].set(text)` (`StringVar.set`). No widget creation.
- **Event fields:** none.
- **State read:** `self.char_fields`, the `cpr.DOT_Y` constant, and the `_JUMP_LIVE` set (char_panel.py 33).
- **State written:** `self.char_jump_text`.
- **Logic:** Simulates the jump from the rise, gravity, fall and ground values. It formats the peak and frame text.
  Returns `-` when there is no value, `no rise` when rise is zero, and `never comes down` when gravity is not negative.
- **Tests:**
  - `test_char_workspace.py` 204 `test_peak_and_air_time_follow_the_fields_as_typed`
  - `test_char_workspace.py` 225 `test_an_edit_moves_the_peak_and_undo_puts_everything_back`
- **C-lib cross-reference:** `tools/c/lib/char_props.h` `char_props_simulate_jump` (line 132) and `char_props_prop_dots`.
  The `DOT_Y` constant has no C name found in this pass.
- **Literals (verbatim):**
  - `"-"`
  - `"no rise"`
  - `"never comes down (gravity is not negative)"`
  - `f"peak {peak:.1f} ({peak / cpr.DOT_Y:.1f} dots); does not land"`
  - `f"peak {peak:.1f} ({peak / cpr.DOT_Y:.1f} dots) at frame {frame}; {air} frames in the air{tail}"`
  - tail: `"; from the height it starts at"`

### 12. `_char_commit` (char_panel.py 431-445)

- **Span:** 431-445.
- **Signature:** `def _char_commit(self, ident: str) -> None:`
- **Effect:** Commits one property field. It stages a `SrcOp` only when the value changed.
- **Callers:** `char_panel.py` 146 (the `_char_spin` lambda, `lambda i=p.id: self._char_commit(i)`).
- **Tk calls:** none directly. It reads the field variable and calls `_stage_op` and `_refresh_character_panel`.
- **Event fields:** none read. Triggered by `_wire_field`: Enter, focus-out, Shift+Up, Shift+Down; Escape reverts.
- **State read:** `self.char_fields[ident]`, `self._char_cp`, the value from `self._char_value(ident)` (a helper outside
  this span), and `cp.get(ident).value`.
- **State written:** through `self._stage_op(SrcOp("prop", ident, value=v))` at line 445.
- **Logic:** Returns early when the field or the `CharProps` is missing. If `_char_value` gives None (a bad value), it
  calls `_refresh_character_panel()` at line 438 and returns. If the key is missing from `cp`, it returns. If `v != cur`,
  it stages `SrcOp("prop", ident, value=v)`. Nothing is staged for an unchanged value.
- **Tests:**
  - `test_char_workspace.py` 128 `test_an_edit_stages_a_prop_op_and_counts_as_unsaved`
  - `test_char_workspace.py` 179 `test_the_same_value_stages_nothing`
  - `test_char_workspace.py` 183 `test_a_bad_value_turns_the_field_red_and_stages_nothing`
  - `test_char_workspace.py` 259 `test_save_writes_the_right_line_of_a_scratch_copy`
- **C-lib cross-reference:** `tools/c/lib/char_props.h` `char_props_set_property` (line 143) and `char_props_apply_change`
  (apply by id). Found.
- **Literals:** none in this method.

### 13. `_char_commit_const` (char_panel.py 447-461)

- **Span:** 447-461.
- **Signature:** `def _char_commit_const(self, ident: str) -> None:`
- **Effect:** Commits one constant field. It stages a `SrcOp` only when the value differs by more than a tolerance.
- **Callers:** `char_panel.py` 162, 164 (in `_char_const_field`, the `_wire_field` lambda).
- **Tk calls:** none directly.
- **Event fields:** none read.
- **State read:** `self.char_fields[ident]`, `c.kind`, `c.value`.
- **State written:** through `self._stage_op(SrcOp("prop", ident, value=...))` at line 461.
- **Logic:** Line 454 parses the text. For `frames`, it is `float(_int(text))` when `_int(text)` is not None, and None
  otherwise. For every other kind, it is `_real(text)`. A None result marks the field red (`_char_mark(f, True)`, line
  456) and sets the status message (line 457); nothing is staged. A value within 1e-9 of `c.value` returns without
  staging. Otherwise line 461 stages `SrcOp("prop", ident, value=int(v) if c.kind == "frames" else v)`.
- **Tests:**
  - `test_char_workspace.py` 243 `test_a_constant_edit_is_staged_on_its_line`
  - `test_char_workspace.py` 259 `test_save_writes_the_right_line_of_a_scratch_copy`
- **C-lib cross-reference:** `tools/c/lib/char_props.h` `char_props_set_constant` and `char_props_apply_change`.
  Parsing uses `tools/c/editor/app_fields.h` `app_parse_int` (line 39) and `app_parse_float` (line 40). Found.
- **Literals (verbatim):**
  - line 457: `f"{c.name}: '{text.strip()}' is not a usable number."`

### A. `_build_character_workspace` (app.py 1884-1899)

- **Span:** 1884-1899.
- **Signature:** `def _build_character_workspace(self, page: ttk.Frame) -> None:`
- **Effect:** Creates the scrollable page for the Character tab and the empty `char_box` that
  `_build_character_panel` fills once a character is loaded.
- **Callers:** `app.py` 1155 (the notebook builder).
- **Tk calls:** `ScrollableFrame(page)` (class at app.py 249), `sf.pack(fill="both", expand=True)`, `ttk.Frame(sf.inner)`,
  `self.char_box.pack(fill="x", anchor="nw")`, `self.char_box.bind("<Configure>", self._char_on_configure)`.
- **Event fields:** `<Configure>` on `self.char_box` (the event is not read).
- **State read:** none.
- **State written:** `self._scrollers` (append), `self.char_box`, `self._char_groups = []`, `self._char_wide = None`,
  `self._char_cols = 0`, `self.char_fields = {}`, `self.char_jump_text = {}`, `self.char_sig = ()`, `self._char_cp = None`,
  `self._char_refreshing = False`.
- **Logic:** Initial state only. Nothing is rebuilt here.
- **Tests:**
  - `test_layout_shell.py` 52 (the tab name "Character").
  - `test_keyboard2.py` 126 (tab names).
- **C-lib cross-reference:** none found. Tk layout only.
- **Literals:** none in the span (the tab name `"Character"` is set by the notebook at app.py 1155).

---

## Open questions (from static reading)

1. `char_panel.py` 454 parses frame constants with `_int` (calling it twice, once for the None test) and every other kind
   with `_real`. The conditional expression is not obvious on a first read, and a port must reproduce it exactly.
   The C `app_parse_int` reads ASCII digits only, while Python's `int()` also reads other Unicode decimal digits
   (see `tools/c/editor/app_fields.h` comment). This matters only for non-ASCII input.
2. `_char_spin` (line 142) passes no `real` argument, so `_wire_field` uses its default. The default `real=False` is
   confirmed at `app.py` 822 (`def _wire_field(..., real: bool = False)`).
3. `_char_commit` (line 431) compares `v != cur` exactly, while `_char_commit_const` (line 447) uses
   `abs(v - c.value) < 1e-9`. The two comparison rules differ, and a port must keep both as they are.
4. `char_panel.py` 196 applies `FIELD_TOOLTIPS["char_hint"]` to the walk-speed note label, while line 173 applies the same
   key to the hint. Confirm this is intended, since the tooltip text describes the hint, not the walk note.
5. `_refresh_character_panel` (line 99) rebuilds only when the signature `sig` changes or `rebuild` is True. The exact
   contents of `sig` (props, constants and readonly) decide when a rebuild happens, so the C port must build the same
   tuple. Which callers pass `rebuild=True` was not traced in this pass.
6. `_char_update_jumps` (line 408) uses `cpr.DOT_Y`. The C name of this constant was not located in this pass.
7. `_char_equiv` (char_panel.py 372-407) calls `_char_update_jumps` (line 406) and is outside this file's inventory span.
   Its own inventory belongs to the field section.
8. `_build_character_workspace` sets `self._char_refreshing = False` (app.py 1898). The guard is read in
   `_refresh_character_panel`, but no test in the span checks re-entrant trace callbacks directly.
