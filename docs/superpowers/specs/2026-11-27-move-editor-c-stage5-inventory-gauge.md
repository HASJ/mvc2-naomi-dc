# Stage 5 inventory: gauge tables workspace in `tools/move_editor/app.py`

Read-only inventory for the C port of the move editor (Stage 5, the Gauge tables workspace: the on-whiff meter table
of normals, `atck_gauge_tbl`, and the code that saves it). Nothing in the repository was changed, no tests were run,
and no program was started.

Sources, all read line by line:

- `tools/move_editor/app.py` 1931-1948 (the workspace), 4377-4384 (Apply), 4958-5077 (`save_all`, gauge lines only:
  4992-4993, 5021-5028), 5225-5289 (backup dialog, gauge lines only: 5284-5286), 5392-5476 (`_prepare_temp_test_patch`,
  gauge lines only: 5450-5458; the restore in 5463-5467).
- Cross-checks: `app.py` 316, 322 (annotations), 356 (load), 395 (init), 564 (`var_whiff_normal`), 1098-1111
  (`_unsaved_areas`), 1139-1159 (`_build_ui`), 1694-1702 (special-whiff section), 2119-2125 and 2149-2155 (snapshot and
  restore), 2182 (`_push_undo`), 2322 (`load_char` clears the flag), 3975-3977 (`_sync_whiff_special_ui`), 4413 (read).
- `tools/move_editor/c_data.py` 1134-1163 (parse, save, and the per-entry writer, which is only opened at 1163).
- `tools/move_editor/tooltip.py` 228, 350, 366-370, 439, 486-487 (tooltip texts and the label map), 534-553
  (`_tip_for_text`, `apply_tooltips`).
- C counterparts: `tools/c/lib/c_data.c` 815-876 (read in full; the per-entry writer at 870 is only opened),
  `tools/c/lib/c_data.h` 263-269, `tools/c/editor/tooltip_texts.c` 403-405 and 1063-1084 (`whiff_normal`).
- Tests grepped across `tools/move_editor/test_*.py` (no hit; see section 3).

Bare `app.py:NNN` means `tools/move_editor/app.py`. Bare `c_data.py:NNN` means `tools/move_editor/c_data.py`.

---

## 0. Method index

Method count for this section: **2** (both in `app.py`). The save, test-build and backup-dialog segments below are
parts of methods that belong to other sections (`save_all`, `_prepare_temp_test_patch`, `_open_backup_dialog`); they
are described in section 1 as segments and are not counted here.

| # | Method | File | Span | Lines |
|---|---|---|---|---|
| 1 | `_build_gauge_workspace` | app.py | 1931-1948 | 18 |
| 2 | `_apply_normal_whiff_table` | app.py | 4377-4384 | 8 |

---

## 1. Methods

### 1.1 `_build_gauge_workspace`

- **Span:** 1931-1948.
- **Signature:** `def _build_gauge_workspace(self, page: ttk.Frame) -> None:`
- **Effect:** Builds the "Gauge tables" tab (`self.ws_gauge`): a LabelFrame with a one-line note, then one row with
  four spinboxes (L, M, H, Ex) bound to `self.var_whiff_normal`, and an "Apply Normals" button.
- **Callers:** `_build_ui` (app.py 1158).
- **Tk calls (verbatim literals):**
  - `f = ttk.LabelFrame(page, text="On-whiff gauge of normals (atck_gauge_tbl in src/pl_act.c) [144 = 1 Bar]", padding=8)`,
    packed `anchor="nw", fill="x"`.
  - `lbl_note = ttk.Label(f, text="One table for every character: the meter a normal grants when it misses, by button
    strength.", style="Muted.TLabel", wraplength=700, justify="left")`, packed `anchor="w", pady=(0, 4)`. Tip
    `FIELD_TOOLTIPS["gauge_note"]`.
  - `rm2 = ttk.Frame(f)`, packed `fill="x"`.
  - `lbl_wn = ttk.Label(rm2, text="On Whiff (Normals - src/pl_act.c):")`, packed left. Tip `FIELD_TOOLTIPS["whiff_normal"]`.
  - Loop over `zip(["L:", "M:", "H:", "Ex:"], self.var_whiff_normal)`: `ttk.Label(rm2, text=lbl)` packed left,
    `padx=(4, 1)`; then `ttk.Spinbox(rm2, from_=0, to=144, textvariable=var, width=4)` packed left. Tip
    `FIELD_TOOLTIPS["whiff_normal"]` on each spinbox.
  - `ttk.Button(rm2, text="Apply Normals", command=self._apply_normal_whiff_table)`, packed left, `padx=6`.
- **Event fields:** none. The spinboxes have no `command`, no `<Return>` or `<FocusOut>` binding, and no
  `_wire_field`, so typed values are read only when "Apply Normals" is pressed.
- **State read:** `self.var_whiff_normal` (the four `tk.IntVar`, built at app.py 564 from `atck_gauge_tbl[:4]`).
- **State written:** none.
- **Logic:** layout only.
- **Number formatting or literals:** range `0` to `144` on each spinbox, `width=4`. The `144` in the label is the Bar
  size. The labels are the literals above; `"L:"`, `"M:"`, `"H:"`, `"Ex:"` are also keys in `tooltip.py` 486 (the
  label map of rule 2 in section 2).
- **Tooltips added after the build:** `app.py:1159` calls `_apply_tooltips()` once all five workspaces exist. The
  "Apply Normals" button has no tip of its own at build time, so it gets `btn_apply_normals` through the label map
  (`tooltip.py` 487). The four labels get `whiff_L`, `whiff_M`, `whiff_H`, `whiff_Ex` (`tooltip.py` 486, 367-370).
  Widgets that already have a tip keep it (`apply_tooltips` never replaces one).
- **Tests:** none. No `tools/move_editor/test_*.py` file names the Gauge tables workspace, its labels, or "Apply Normals".
- **C-lib cross-reference:** no C counterpart of the workspace was found in this pass. The tooltip text the C editor
  would use is `tools/c/editor/tooltip_texts.c` 403-405 and 1063-1084 (`whiff_normal`).

### 1.2 `_apply_normal_whiff_table`

- **Span:** 4377-4384.
- **Signature:** `def _apply_normal_whiff_table(self) -> None:`
- **Effect:** Copies the four spinbox values into the in-memory `atck_gauge_tbl`, marks the table dirty, and refreshes
  the special-whiff readouts. Nothing is written to `src/pl_act.c` here; that happens on Save (section 1.3).
- **Callers:** the button command at app.py 1948 only (grep of `_apply_normal_whiff_table`).
- **Tk calls:** none directly. Calls `self.set_status(...)`.
- **Event fields:** none (button command).
- **State read:** `self.var_whiff_normal` (four `IntVar`).
- **State written:** `self.atck_gauge_tbl` (a list of four ints), `self.normal_whiff_dirty = True`,
  `self.dirty_src_c = True`. The undo stack gets one step from `_push_undo()` (app.py 2182), which snapshots
  `atck_gauge_tbl` and `normal_whiff_dirty` (app.py 2119-2125; restored at 2149-2155).
- **Logic (in order):**
  1. `self._push_undo()` (app.py 4378).
  2. `self.atck_gauge_tbl = [int(v.get()) for v in self.var_whiff_normal]` (app.py 4379). `tk.IntVar.get()` raises
     `tk.TclError` when the entry holds blank or non-integer text. There is no try/except, and the undo step from step 1
     is already pushed.
  3. `self.normal_whiff_dirty = True` (4380); `self.dirty_src_c = True` (4381).
  4. `self._sync_whiff_special_ui()` (4382). That method (app.py 3975-3977) resets the four vars from
     `atck_gauge_tbl`, bounds-checked by index.
  5. `self._update_physics_readouts()` (4383; not read in this pass).
  6. Status text (4384).
  No range check: a typed value outside `0`-`144` is accepted here, and the spinbox range does not clamp typed text.
- **Number formatting or literals:** status "Updated atck_gauge_tbl in memory (Save & Rebuild EXE to apply in game)."
- **Tests:** none. No test calls this method, presses "Apply Normals", or checks `atck_gauge_tbl` after Apply.
- **C-lib cross-reference:** `c_data_save_atck_gauge_tbl` (section 1.4) is what the Save step calls with the same
  four values. The C port has no in-memory step to mirror beyond the list.

### 1.3 Segment of `save_all` (gauge lines; method at `app.py` 4958-5077, counted in the save section)

- **Lines:** 4992-4993 (backup list), 5021-5028 (write), inside `save_all`.
- **4992-4993:** if `self.normal_whiff_dirty`, `self.repo_root / "src" / "pl_act.c"` is appended to `files_to_backup`
  before the snapshot at 5007.
- **5021-5024:** `if self.normal_whiff_dirty:` calls `save_atck_gauge_tbl(self.repo_root, self.atck_gauge_tbl)`
  (c_data.py 1150), sets `code_changed = True`, and clears `self.normal_whiff_dirty = False`. The return value is
  ignored (open question 2).
- **5025-5028** (per-entry, not the table): for each `(w, amt)` in `self.edited_whiffs`, `save_whiff_gauge_entry(w, amt)`
  (c_data.py 1163) writes one `pl_gauge_add(pl_w, N)` call in `src/s_plXX.c`; `code_changed = True`; then
  `self.edited_whiffs.clear()`. The return value is ignored.
- **Order:** the backup (4992-4993) is taken before the C files are written (5015-5018). The gauge table is written
  after those (5021).

### 1.4 Segment of `_prepare_temp_test_patch` (gauge lines; method at `app.py` 5392, counted in the test-game section)

- **Lines:** 5450-5458, inside the `try` at 5441 and the `finally` at 5463-5467.
- **Condition:** only when `include_src_c and self.dirty_src_c` (5428) and `self.normal_whiff_dirty` (5450).
- **5451-5452:** `p_act = self.repo_root / "src" / "pl_act.c"`; `_bak_src(p_act)` copies the real file into the temp
  directory (`src_pl_act.c`).
- **5453:** `save_atck_gauge_tbl(self.repo_root, self.atck_gauge_tbl)` writes the table into the real `src/pl_act.c`
  (not a copy). The return value is ignored.
- **5454-5458:** for each edited whisk entry, `_bak_src(w.file_path)`, `orig_amt = w.amount`,
  `save_whiff_gauge_entry(w, amt)`, then `w.amount = orig_amt` (the in-memory object is put back).
- **5463-5467 (`finally`):** every `(orig_p, bak_p)` in `src_backups` is copied back over the real file, so
  `src/pl_act.c` is restored after the test build. The build itself runs at 5462 (`rebuild_pc_port`).
- **Note:** the restore for `src_backups` runs even when the build fails. Section 3 covers the failure path.

### 1.5 Segment of the backup dialog (`_open_backup_dialog`, `app.py` 5225, counted in the backup section)

- **Lines:** 5284-5286 inside the restore handler (`app.py` 5276-5289, enclosing method `_open_backup_dialog`).
- **5284:** `self.bounce_rules = parse_bounce_rules(self.repo_root)` (not a gauge line; shown for context).
- **5285:** `self.atck_gauge_tbl, _ = parse_atck_gauge_tbl(self.repo_root)`: after the restore, the in-memory table is
  re-read from the restored `src/pl_act.c`. The line number of the match is discarded.
- **5286:** `self.load_char(self.char_id, prompt_dirty=False)`.

### 1.6 Related outside this span (not counted)

- `app.py` 1694-1702 (the special-whiff section, enclosing method not checked in this pass): the label "On Whiff for
  normals is one table for every character: Gauge tables workspace." is tipped with `FIELD_TOOLTIPS["gauge_note"]`.
  Its spinbox (1694) uses `from_=-144, to=144`, which differs from the table's `0` to `144` (open question 7).
- `app.py` 4413: `whiff_est = self.atck_gauge_tbl[self.current_atck_no % 3]`, a read of the table in the move
  readouts.
- `app.py` 1110-1111 (`_unsaved_areas`): `if self.normal_whiff_dirty or self.edited_whiffs: areas.append("gauge")`.

---

## 2. Constants, state and helpers

State (all in `app.py` unless stated):

| Name | Type | Set or read at | Notes |
|---|---|---|---|
| `atck_gauge_tbl` | `List[int]` | loaded 356; written 4379, 5285; read 3976, 4413 | Snapshot 2119, restore 2149. Default `[2, 6, 8, 8]` (c_data.py 1147). |
| `var_whiff_normal` | list of four `tk.IntVar` | created at 564 from `atck_gauge_tbl[:4]`; read 1943, 3976, 4379 | Bound to the spinboxes of section 1.1. |
| `normal_whiff_dirty` | `bool` (annotation 322) | init 395 `False`; set 4380; read 1110, 4992, 5021, 5450; cleared 2322, 5024 | Snapshot 2125, restore 2155. |
| `dirty_src_c` | `bool` | set 4381 (Apply); read 5428 | Shared with other source edits; not a gauge-only flag. |
| `edited_whiffs` | dict of `(w, amt)` entries | read 1110, 5025, 5454 | Per-move `pl_gauge_add` entries, a separate path from the table. |

Tooltip keys (`tooltip.py`): `gauge_note` (366), `whiff_normal` (228, and 439 in `READ_BY`), `whiff_L`, `whiff_M`,
`whiff_H`, `whiff_Ex` (367-370), `btn_apply_normals` (350). The label map `TEXT_TIPS` at 466-498 maps `"L:"`, `"M:"`,
`"H:"`, `"Ex:"` (486) and `"Apply Normals"` (487) to these keys. Rule 2 of `apply_tooltips` (tooltip.py 543-553) uses
that map; `_tip_for_text` (534) reads it.

Helpers called and not counted here: `_push_undo` (app.py 2182), `_sync_whiff_special_ui` (3975-3977),
`_update_physics_readouts` (not read), `set_status`.

C counterparts (declarations and bodies):

| Python (`c_data.py`) | C (`tools/c/lib/c_data.c`) | C header (`c_data.h`) |
|---|---|---|
| `parse_atck_gauge_tbl` 1138-1147 | `c_data_parse_atck_gauge_tbl` 817-841 | 266 |
| `save_atck_gauge_tbl` 1150-1160 | `c_data_save_atck_gauge_tbl` 843-868 | 267 |
| `save_whiff_gauge_entry` 1163 (body not read) | `c_data_save_whiff_gauge_entry` 870 (body not read) | 269 |

Shared regex (both sides), verbatim from the Python: `static\s+Sint16\s+atck_gauge_tbl\s*\[\s*4\s*\]\s*=\s*\{([^}]+)\}`.
The save pattern is the same with a capture on both sides of the body, and replaces the body with
`" {values} "` (first four values, `", "`-joined).

---

## 3. Cross-section calls and untested methods

Cross-section calls:

- `_build_ui` (app.py 1139-1159) builds the five pages, including `_build_gauge_workspace` (1158), then calls
  `_apply_tooltips()` (1159).
- `_unsaved_areas` (1098-1111) reports "gauge" when `normal_whiff_dirty` or `edited_whiffs` is set.
- `save_all` (4958-5077) and `_prepare_temp_test_patch` (5392-5476) are the two places that write the table to
  `src/pl_act.c`. The test-build path writes the real file and restores it in a `finally` (5463-5467).
- `_open_backup_dialog` (5225-5289) re-reads the table from the restored file (5285) and reloads the character.
- `load_char` (app.py 2287 onward, per the char section) clears `normal_whiff_dirty` (2322).

Untested methods and paths:

- `_build_gauge_workspace` and `_apply_normal_whiff_table`: no test (section 1.1 and 1.2).
- The save writes of the table (5021-5024) and of the per-move entries (5025-5028): no test grep hit for `atck_gauge`
  or `save_atck_gauge_tbl` in `tools/move_editor/test_*.py`.
- The test-build path (5450-5458) and its restore (5463-5467): no test hit.
- The restore-from-backup re-read (5285): no test hit.

Grep for the search terms `whiff_normal|atck_gauge|gauge_note|Apply Normals|_apply_normal_whiff_table|normal_whiff_dirty`
across `tools/move_editor/` returned only the non-test lines listed in this document.

---

## 4. Open questions

1. `_apply_normal_whiff_table` (app.py 4378-4379): `int(v.get())` raises `tk.TclError` on blank or non-integer text,
   after `_push_undo()` has already pushed an undo step. There is no guard and no error dialog. The C port needs a
   rule: refuse with a message, or reject before the undo step.
2. The return values of `save_atck_gauge_tbl` (app.py 5022, 5453; c_data.py 1150-1160 returns False when the regex
   does not match) and `save_whiff_gauge_entry` (5026, 5457) are ignored. `normal_whiff_dirty` is still cleared at
   5024 when the write did nothing, and no message is shown. Decide whether a False is an error.
3. The test-build path writes the real `src/pl_act.c` (5453), then restores it in `finally` (5465-5467). The port should
   decide whether to use a temp copy instead, so a crash between the two steps cannot leave the real file patched.
4. Literal parsing differs: Python reads each value with `int(v.strip(), 0)` (c_data.py 1145), which accepts `0x`
   prefixes. The C side uses `cd_parse_int_list` on the group (c_data.c 828), whose accepted forms were not read. Check
   that hex and whitespace parse the same, since `pl_act.c` may contain hex literals.
5. `save_atck_gauge_tbl` writes `values[:4]` (c_data.py 1155; C uses `i < n && i < 4`). The UI always passes four values
   (`var_whiff_normal` has four), so a shorter list is not reachable from the UI. Confirm before the port relies on it.
6. The spinboxes have no `_wire_field` and no `<Return>`/`<FocusOut>` binding (app.py 1945-1947). Only the Apply button
   copies them. Confirm this is intended for the port, or add the same Enter and focus-out apply that other fields have.
7. Range mismatch: the table spinboxes allow `0` to `144` (app.py 1945), while the special-whiff spinbox at 1694 allows
   `-144` to `144`. Confirm which range the game accepts for each.
8. No `apply` range check on typed values (section 1.2 logic step 6), and the spinboxes do not clamp typed text. The C
   port should decide the bound (the label says "144 = 1 Bar"; the C field is `Sint16`).
9. Two `gauge_note` tips at app.py 1702 and 1937 point at the same text, and the workspace label at 1699 says "Gauge
   tables workspace". Confirm the wording is final before the C port copies it.
