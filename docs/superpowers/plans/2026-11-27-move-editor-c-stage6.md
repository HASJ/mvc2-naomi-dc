# The move editor in C, stage 6 (saving and the long jobs): implementation plan

> **For the workers:** use superpowers:subagent-driven-development or superpowers:executing-plans. Each task writes
> only its named files. The supervisor stages, commits, bumps `VERSION`, and tags. Each worker builds in its own
> directory outside the repo with
> `cmake -G Ninja -S tools/c -B <build> -DCMAKE_C_COMPILER=C:/msys64/mingw32/bin/gcc.exe`
> and `C:\msys64\mingw32\bin` first on `PATH`. Checkboxes use `[]`, `[/]`, `[-]`, and `[x]`.

**Status (2026-11-27)** Task 6.1 is complete in `65d4e77`. Tasks 6.2 through 6.4 can start once 6.0 is in their base.

**Goal:** Save characters and staged source edits with Python-equivalent files, run Measure and Rebuild off the
Tk thread, support the temporary Test in Game cycle, and restore backups and commit selected files from the editor.

**Architecture:** Each `app_*.c` owns its state in an included field file inside the flat `App`. Tk stays on its owning
thread. Job threads own their arguments and publish to a polled queue. Save, temporary patching, and the dialogs call
the existing data, backup, git, and process libraries.

**Tech stack:** C11, 32-bit MinGW GCC `C:/msys64/mingw32/bin/gcc.exe`, Tcl/Tk 8.6.18, CMake + Ninja,
`-mfpmath=sse -msse2`, `-Wl,--large-address-aware`, `-Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes
-Wmissing-prototypes`.

**Spec & inventory:**

- `docs/superpowers/specs/2026-11-26-move-editor-c-design.md`, including the Tk 8.6 findings under Risks.
- `docs/superpowers/specs/2026-11-27-move-editor-c-port-plan.md`, Rules for every stage and Stage 6.
- `docs/superpowers/specs/2026-11-27-move-editor-c-stage6-inventory-save.md`
- `docs/superpowers/specs/2026-11-27-move-editor-c-stage6-inventory-jobs.md`
- `docs/superpowers/specs/2026-11-27-move-editor-c-stage6-inventory-test_game.md`
- `docs/superpowers/specs/2026-11-27-move-editor-c-stage6-inventory-dialogs.md`

---

## Global constraints

- C11, 0 compiler warnings across all targets, no C++, no new Python, lines <= 120 columns.
- Only `tools/c/editor/tkc.c` includes `tcl.h` or `tk.h`; no Tcl script text in C outside `tkc.c` (only Tcl words via
  `TKC`/`TKW`/`tkc_try`/`tkc_list`).
- Non-ASCII literals (e.g. `─` U+2500 in dropdown headers, `•` U+2022, `…` U+2026, `→` U+2192, `▶` U+25B6, `—` U+2014)
  MUST be written as explicit UTF-8 `\x` escapes with code-point comments.
- No test shows a visible window (`tkc_new(true, ...)` withdrawn root) and no test opens a native modal dialog
  (`tkc_set_msg_hook` intercepts all message boxes).
- Tests write only under `test_tmp()` (or never to disk); tests NEVER touch `tools/move_editor/editor_state.json`,
  `src/`, `data/`, or `ports/build-dist/`.
- Real-character tests load characters read-only and assert structural / library-computed invariants rather than
  hardcoded frame-data tables (except structural regression checks directly ported from named Python tests such as
  Strider `sp_murakumo` `0x30`/`0x32`, `sp_warp`, Sakura forms, Ryu `6+HP`/`6+HK`).
- Do NOT edit `tools/c/README.md` or `.agent/knowledge.json`; do NOT run Python tests or start the game.
- Ported tests keep their Python method name and cite the source class/file in a comment.

- Keep Python's order, partial writes, dirty flags, guards, and text. Adjacent quoted fragments in this plan
  concatenate with only the spaces and escapes shown. Format `hx`/`HX` as two lowercase/uppercase hex digits.
- Use the existing `tkc_after` bridge and Tk-owned timers. `"::mv::<attribute without var_>"` names an App Tk variable.
- Helper processes run hidden without a console or focus. The intentional Test in Game window is visible.
- No editor test starts the game or runs a real port build. Git writes in tests target only a self-contained Git
  repository under `test_tmp()`. Test globs register `test_<section>.c` automatically. Use `SUITE(<section>)`.
- Only the supervisor edits `app.h`. Workers edit only their assigned files and use stubs for unlanded peer behavior.
- Test dialogs on withdrawn roots. Keep their top-levels withdrawn before geometry or a grab can map them.
  Invoke bound bridge commands in tests for keys/focus that Tk 8.6 drops on a withdrawn root.

## Review focus

1. **Save stops midway.** Earlier writes and their exact flag changes survive. A caught stage or override error still
   allows later steps. Close Yes proceeds after a normal refusal. Exercise every boundary in 6.2.
2. **Worker finishes between polls or during close.** Busy lasts through consumption, and an abandoned result
   cannot call Tk or touch `App`. The measurement's pending page copy is skipped on close. Gate tests in 6.3.
3. **Test in Game and Rebuild race.** Either command can start while the other is active. An install can replace or
   fail to replace `mvc2dc.exe` while Test in Game launches or restores it. Keep Python's guards and test both
   directions with fakes in 6.3. Post-save measurement also bypasses the manual command's checks.
4. **Test patch failure and quick exit.** Render before patching the DAT. Exercise ordinary build/launch failures,
   immediate exit, missing prior page, and the exception path with staged source already written in 6.3.
5. **Restore and Git target selection.** A confirmed restore discards dirty in-memory edits and keeps the on-disk
   safety snapshot. Commit uses selected paths and preserves unrelated staged files. Check both in 6.4.

## Not in this stage

- Workspace design and edit controls belong to Stages 4 and 5.
- Author side-by-side acceptance, launcher switch, and Python removal belong to Stages 7 and 8.
- Changes to the save transaction model, the long-job pipeline semantics, and the race guards are follow-ups.

## File structure

| Owner | Files and responsibility |
|---|---|
| Supervisor, 6.0 | `tools/c/editor/app.h` and temporary link stubs, plus shared shell, nav, and key wiring |
| 6.1, landed | `tools/c/lib/util.h`, `util.c` and the existing per-thread test in `tools_c_tests` |
| 6.2 | `tools/c/editor/app_save.c`, `app_save_fields.inc` and `tests/test_app_save.c` |
| 6.3 | `tools/c/editor/app_jobs.c`, `app_jobs_fields.inc`, `app_test_game.c`, `app_test_game_fields.inc` |
| 6.3 tests | `tools/c/editor/tests/test_app_jobs.c` and `test_app_test_game.c` |
| 6.3 library | `tools/c/lib/editor_data.h` and `editor_data_run.c`, final page-copy gate |
| 6.4 | `tools/c/editor/app_dialogs.c`, `app_dialogs_fields.inc` and `tests/test_app_dialogs.c` |
| 6.5 | `tools/c/cmd/move_editor_save_dump.c` and its editor-only target in `tools/c/CMakeLists.txt` |
| Supervisor, 6.6 | Shared integration tests, integrated build, run and captures |

## Task dependency order

- Land 6.0 before dispatch, with a matching declaration and temporary stub for each new symbol. 6.1 is already landed.
- Run 6.2, 6.3, and 6.4 in parallel in separate worktrees. A task can substitute a fake peer at its test seam.
  It may verify the peer's state contract with a scratch fixture and leave end-to-end routing to 6.6.
- Merge the three lanes and their Stage 4 and 5 interfaces before the 6.5 comparison. Run 6.6 on the integrated result.

## Assumed from stages 4 and 5

| Area | Stage 6 contract in `App` or `app.h` |
|---|---|
| Dock on close | `void app_stop_play(App *app);` |
| Dock on measurement result | `void app_flush_live_readout(App *app);` |
| Inspector/Hit Data | `no_active_hit_data` guards `void app_on_hit_data_changed(App *app);` at Save |
| Frame, box, hit data | `char_data` owns `sequences`, `frame_boxes`, `hit_boxes`, and `hit_data` |
| Bounce/cancel | `bounce_rules`, `bounce_dirty`, `cancel_rules`, `cancel_dirty`, `current_atck_no` and `dirty_src_c` |
| Character/Assists | `src_stage->ops` (`prop`, `assist`, `timer` and others) and `src_stage->touched` |
| Character/Assists | `void app_refresh_src_panels(App *app, bool rebuild);` with `false` after resetting the stage |
| Movelist | `overrides`, `overrides_saved`, `editor_moves`, `current_editor_move`, `char_catalog` and `var_update_ml` |
| Movelist | `void app_refresh_movelist_table(App *app);` and `const char *btn_measure;` |
| Gauge | `normal_whiff_dirty`, `atck_gauge_tbl`, `edited_whiffs` (ordered entries with borrowed `entry`) |

Stage 3 owns `app_load_char`, `app_refresh_move_dropdown`, `app_unsaved_areas`, `app_overrides_dirty`,
`app_capture_snapshot`, and `app_snapshot_free`. Keep `move_dd` and `em_by_key` valid when replacing `editor_moves`.

---

### Task 6.0: `app.h` additions (supervisor)

**Files:**

- Extend `tools/c/editor/app.h`, `tools/c/editor/app_movelist_fields.inc`, and the existing owning sections' stubs
  during the interface handoff.
- Wire `tools/c/editor/app_shell.c`, `app_keys.c` and `app_nav.c` as supervisor work, outside the parallel lane edits.

- [] **Step 1:** Replace `void app_save_all(App *app);` with `bool app_save_all(App *app);`, and add
  `const char *btn_measure;` to `tools/c/editor/app_movelist_fields.inc` so 6.3 compiles before Stage 5 lands.
  Add these declarations under their owning sections. `app_on_close` keeps its signature and moves from shell to Save.

~~~c
/* Stage 5, Movelist (app_movelist_fields.inc declares const char *btn_measure; in this task). */
void app_refresh_movelist_table(App *app);

/* Save and navigation from the Reload command. */
void app_reload_character(App *app);

/* Jobs. */
bool app_measure_running(const App *app);
bool app_rebuild_running(const App *app);
void app_start_measure(App *app, int char_id);

/* Test in Game. err, when set, is owned by the caller. */
bool app_test_game_running(App *app);
bool app_prepare_temp_test_patch(App *app, bool include_src_c, char **err);
bool app_restore_temp_test_patch(App *app);
void app_stop_test_for_close(App *app);
~~~

`app_flush_live_readout` and `app_on_hit_data_changed` are already declared in `app.h` by stage 4, so the block does not
repeat them.

- [] **Step 2:** Follow `app.py:632-671, 962-995, 1200-1204, 1920-1929`. Bind File `save`, `reload`, `backups`,
  `git`, `quit` and Build `test_game`, `rebuild`, `measure` to the named callbacks. Bind toolbar Save and Test in Game.
  The Movelist workspace binds and stores `btn_measure`. Use adapter callbacks of type `TkcFn`, never cast an
  `App *` function or the boolean Save function to that type. Keep menu IDs, accelerators and checkbutton binding.
  `app_keys.c` dispatches save, reload, test_game, rebuild and measure to the same targets as the menus.
- [] **Step 3:** Keep the Stage 3 character switch using `tkc_msg_yesnocancel` `"Unsaved Changes"` and Save on Yes.
  Yes switches only when `app_save_all` returns true. On false or Cancel keep the old model and restore the selector.
  No discards and switches. Preserve the integrated Stage 3 message. Reload instead uses the Python same-character
  confirmation in 6.2, so it can have its own two-button behavior.
- [] **Step 4:** Before dispatch move the shell's existing `app_on_close` stub verbatim into `app_save.c` and
  remove its definition from the shell. Task 6.2 replaces that stub in its worktree. Both window close and File > Quit
  call it. Keep `app_free` calling `app_dialogs_free`, `app_test_game_free`, `app_jobs_free` and `app_save_free`
  before freeing earlier sections. Helpers are idempotent because close may already have used them.

**Done when:** All declarations, stub definitions and callers agree before worker dispatch, and the wiring can
be merged without asking a parallel worker to edit shared files.

---

### Task 6.1: Per-thread `util_die_hook`

**Files:** `tools/c/lib/util.h`, `tools/c/lib/util.c` and the landed `tools_c_tests` regression.

- [x] Use the `_Thread_local` hook landed in `65d4e77`. The worker still installs and restores its own jump target
  in 6.3. A Tk recovery point is usable only on the Tk thread.

**Done when:** Use the landed interface and include its regression in the supervisor's integrated suite run.

---

### Task 6.2: Save and unsaved prompts (Axle)

**Files:**

- Replace `tools/c/editor/app_save.c`, extend the ownership comment in `tools/c/editor/app_save_fields.inc`, and
  create `tools/c/editor/tests/test_app_save.c`. No persistent save fields are needed. Own scratch state per call.

**Python references:** `tools/move_editor/app.py:1095-1114, 2287-2293, 4465-4469, 4936-5085, 5562-5594`.
`tools/move_editor/src_stage.py:176-197` (touched files, preflight and commit),
`tools/move_editor/move_catalog.py:1759-1805` (override path and writer),
`tools/move_editor/c_data.py:1060-1130, 1150-1180, 1234-1258, 1294-1317, 1445-1542, 1585-1671` (compile and writes),
`tools/move_editor/pl_dat.py:411-478` (atomic DAT replacement), and
`tools/move_editor/backup_git.py:68-170` (original baseline and snapshot).

**Interfaces:**

~~~c
bool app_save_all(App *app);
void app_reload_character(App *app);
void app_on_close(App *app);
void app_save_free(App *app);

/* Stage 3 and shell. */
bool app_load_char(App *app, int char_id, bool prompt_dirty);
StrList app_unsaved_areas(const App *app);
bool app_overrides_dirty(const App *app);
void app_refresh_move_dropdown(App *app);
EditorSnapshot *app_capture_snapshot(App *app);
void app_snapshot_free(EditorSnapshot *snap);
void app_set_status(App *app, const char *text);
bool app_save_state(App *app);

/* Stages 4 and 5. */
void app_on_hit_data_changed(App *app);
void app_stop_play(App *app);
void app_refresh_src_panels(App *app, bool rebuild);
void app_refresh_movelist_table(App *app);

/* Task 6.3. */
bool app_measure_running(const App *app);
bool app_rebuild_running(const App *app);
void app_start_measure(App *app, int char_id);
void app_on_rebuild_exe(App *app);
void app_stop_test_for_close(App *app);
void app_jobs_free(App *app);
~~~

`app_save_all` returns true when it reaches the tail and both recoverable writes succeeded. False covers no
character, busy measure, preflight refusal, and a caught stage or override write failure. This return is for
the C character-switch caller. The toolbar, menu and confirmed close ignore a normal return. A hard error uses
the existing Tk callback error path and interrupts the caller as an uncaught Python exception would.

- [] **Step 1:** Write failing scratch-root cases before replacing the stub. Keep these names and source comments.
  - `test_26_app_writes_staged_ops_and_timer_spinbox_stages` (`test_editor.py`, `MoveEditorVerificationTests`).
    Stage a timer edit on a copy, assert source untouched until Save, then assert replay, empty ops, fresh panel data,
    and resorted/reselected editor moves by key. Use the real stage writer.
  - `test_save_writes_the_right_line_of_a_scratch_copy` (`test_char_workspace.py`, `CharacterWorkspaceTests`).
    Stage `walk_fwd` and `size_top`, compare the two edited lines with the original bytes, and verify refresh.
  - `test_32_movelist_page_panel_edits_undo_and_save` and `test_33_unsaved_override_edits_count_as_unsaved`
    (`test_editor.py`, `MoveEditorVerificationTests`). Verify Save includes an existing dirty override in the
    snapshot, persists its bytes, deep-copies the saved value, and skips it on a second clean save. Verify an
    override-only edit triggers the unsaved condition.
  - `test_29_update_on_save_measures_only_when_checked_and_rebuilt` (`test_editor.py`, `MoveEditorVerificationTests`).
    Exercise option off, BIN absent, source rebuild needed, and clean success. Check appended status verbatim.
  - `test_switching_character_asks_first_when_a_property_is_staged` (`test_char_workspace.py`,
    `CharacterWorkspaceTests`). Adapt to the handed-off C navigation contract. Assert Cancel and failed Yes retain
    the character and the selector, No loads without writing, and successful Yes saves the old character first.
  - `test_ctrl_r_reloads_the_character` and `test_ctrl_r_asks_before_it_throws_edits_away`
    (`test_keyboard2.py`, `FrameCommandKeyTests`). Assert the reload menu and Ctrl+R use the same confirmation,
    No retains edits and Yes reloads without a save.
  - From `test_keyboard2.py` `CloseTests`, port `test_close_with_nothing_unsaved_does_not_ask`,
    `test_cancel_keeps_the_editor_open_and_changes_nothing`, `test_yes_saves_then_closes`,
    `test_no_closes_without_saving`, `test_unsaved_source_edits_and_overrides_are_also_asked_about`,
    `test_a_running_measurement_or_rebuild_asks_first_and_no_keeps_the_editor` and
    `test_the_close_button_and_quit_run_the_same_handler`. Assert prompt order and exact bodies, test restoration
    before Save, session write before destroy, and clean/no cases. Shared-entry routing assertions belong to 6.6.
  - Add `test_save_failure_boundaries` and `test_close_ignores_normal_save_refusal`. Cover no character, busy measure,
    failed preflight, failed backup, a character-source writer failure, a table writer's false/no-change result,
    a stage failure after one operation, an override write failure, a DAT patch/open failure, and a missing DAT.
    Inject deterministic fixture failures and inspect existing and newly written files plus flags and snapshots.
    Use the backup-manager clock callback to invalidate a later staged op after preflight and before replay.
    On close Yes after consent during a still-running measure, assert the second Save error followed by destruction.
- [] **Step 2:** Build in the lane's build directory and run `move_editor_tests.exe app_save` to see the planned
  behavior fail with the Save stub.
- [] **Step 3:** Implement Save's guards, preflight and backup in order.
  1. No `char_data` returns false silently. Pending measurement returns false with error title `Save` and body
     `"A measurement is running in the game folder. Wait for it to finish, then save."`.
  2. Unless `no_active_hit_data`, execute `app_on_hit_data_changed` before preflight. Its model, dirty and undo side
     effects remain even if preflight refuses. If there are staged ops, run `src_stage_preflight`. A staged patch
     error shows `Cannot save the assist and timer edits` with `"{exc}\n\nNothing was saved."` and returns false.
     Any other raised failure uses the callback error path. Preflight and the hit flush write no working files.
  3. Build the explicit ordered list of existing `ports/build-dist/disc/PL{HX}_DAT.BIN`,
     `data/char_{hx}.c`, `data/frame_box{hx}.c`, `data/hit_{hx}.c`, `data/hit_dt{hx}.c`; append distinct existing
     special-whiff paths in insertion order; append `src/pl_act.c`, `src/pl_bounce.c`, `src/pl_com.c` for their
     corresponding dirty flags in that order; append distinct existing `src_stage_backup_files` in returned
     order; append the existing override only if dirty. Preserve the Python append rules, including overlap.
  4. Call `backup_git_create_snapshot` with character, `"pre_save"`, summary
     `"Pre-save backup for {char_name} (atck 0x{current_atck_no:02x})"` (fallback name `pl{hx}`), and that list.
     It first extends the original baseline, then takes a snapshot. A backup failure stops before writing any
     edited file and can leave backup artifacts. Keep the snapshot's directory basename for the status.
- [] **Step 4:** Perform these writes in order. A hard failure stops here without rollback or a Save success
  message. Changes and clears from earlier completed rows remain. Preserve the incoming `dirty_src_c` until the tail.

  1. Call `c_data_save_hit_c`, `c_data_save_frame_box_c`, `c_data_save_hit_dt_c`, `c_data_save_char_c` in that order
     even when data is clean. Free each returned path. A raised failure preserves `dirty_data`, preceding writes
     and any partial current text write.
  2. For dirty normal whiff, call `c_data_save_atck_gauge_tbl`. On any normal return set `code_changed` and
     clear `normal_whiff_dirty`. A raised error leaves the flag set.
  3. Call `c_data_save_whiff_gauge_entry` for `edited_whiffs` in order, setting `code_changed` on each normal
     return, including false. Clear the collection once all return. A raised error leaves the collection,
     preceding disk edits and amounts updated by successful writers.
  4. Remember `had_src_ops` at entry to this row. If true, `src_stage_commit` replays in order. On success
     `src_stage_reset(stage, NULL, 0, ...)` then `app_refresh_src_panels(app, false)`. Set `code_changed` if a
     file was written. On caught `SrcPatchError`, retain the stage as it stands, mark `code_changed` and continue.
  5. If overrides are dirty, call `move_catalog_save_overrides` under `move_catalog_override_dir(app->repo_root)`.
     On success replace `overrides_saved` with a deep copy. On Python-equivalent OSError, TypeError or ValueError,
     preserve the old copy, mark the Save result false and continue.
  6. For dirty bounce and cancel in that order, use `c_data_save_bounce_rules` and `c_data_save_cancel_rules`.
     Each normal return sets `code_changed` and clears its flag, including writer false. A raised error leaves
     its flag set and stops subsequent writes.
  7. If the DAT exists, compile parts 5, 6, 7 and 8 from character data, frame boxes, hit boxes, and hit data
     (minimum 128 rows). Use `pl_dat_patch_pl_dat` with default output, then `pl_dat_open` and replace the owned
     archive on success. Compile or patch errors preserve `dirty_data` and prior writes. An open error leaves
     the new DAT on disk and the old in-memory archive. Skip the row if the DAT is missing.

  - A caught stage error marks the Save result false and shows title `Assist and timer edits not fully written`,
    body `"{exc}\n\nSome of them may already be in src/; the backup has the originals."`.
    A failed replay retains unreset ops. If failure happens during stage reset or panel refresh, keep the exact
    state reached then. Other exceptions interrupt the callback. Free partial `written` outputs either way.
  - A caught override failure shows title `Movelist page not saved` and body
    `"{ov_path.name} could not be written: {exc}\n\nThe backup has the original."` even for a formerly absent file.
    Use the message part of a typed error as `str(exc)`, without a duplicated class prefix.
  - Keep the existing per-file atomic DAT/override replacements and existing direct text writes. The four writers,
    the table writers and stage replay retain their native disk effects. Translate typed/returned hard failures to
    the same callback error path as `util_die`. Account for owned scratch allocations around recovery boundaries.
- [] **Step 5:** On the tail, clear `dirty_data`. If `had_src_ops`, rebuild using `editor_data_build_editor_moves`
  with the current root, character data, catalog, bounce and overrides. Copy the old `(category, move_id, input)`
  before disposing of the vector. Reselect the matching new row or NULL, rebuild `em_by_key` from the new
  `editor_moves` (`editor_data_sg_move` + `state_groups_editor_key`), refresh the dropdown and then the Movelist
  table. Capture and replace `saved_baseline` after refresh. A failure here leaves files and the
  `dirty_data` clear in place, leaves the previous baseline until the new one exists, and skips later status/jobs.
  If `code_changed`, set `dirty_src_c = true` and set status to
  `"Saved C + PL{HX}_DAT.BIN + Backup ({snapshot}). Click 'Rebuild EXE' to compile src/*.c edits."`.
  Ask Yes/No with title `C Code Edited` and body
  `"Changes were written to src/*.c (bounce rules or whiff meter). "`
  `"Rebuild mvc2dc.exe now so the PC port uses them?"`. Yes calls `app_on_rebuild_exe` and No continues.
  Otherwise keep the incoming `dirty_src_c` and set
  `"Saved C sources, patched PL{HX}_DAT.BIN, and kept backup '{snapshot}'."`, even for a missing DAT.
  Recheck the DAT's existence. If `var_update_ml` and DAT present, append
  `" Movelist not updated: rebuild the EXE first, then use Measure & Update Movelist."` to the current status
  when `dirty_src_c`. Otherwise call `app_start_measure(app, app->char_id)` directly. Keep manual guards in 6.3.
- [] **Step 6:** Implement prompt routing and close order.
  - Reload (menu or Ctrl+R) uses the Python guard `char_data && (dirty_data || dirty_src_c || app_overrides_dirty)`.
    Ask Yes/No `Unsaved Changes`, `"You have unsaved changes. Discard and switch character?"`. Yes reloads the
    same ID with `prompt_dirty=false`, No preserves everything. Without the guard, reload immediately.
    Stage 3 character change follows 6.0. Backup restore deliberately passes `prompt_dirty=false`.
  - On close, if measuring ask Yes/No `Measurement running` with
    `"A measurement is still running. Closing the editor does not stop the game or the scripts it started, "`
    `"and the last step (copying the page into the game folder) would be skipped.\n\nClose anyway?"`.
    If rebuilding ask Yes/No `Rebuild running` with
    `"A rebuild is still running. Closing the editor does not stop the compiler, so ports/build-dist "`
    `"may be left half installed.\n\nClose anyway?"`. No returns at either confirmation.
  - Then get `app_unsaved_areas` in order: `character data`, `character properties` if a prop op is staged,
    `source` for a non-prop staged op or `dirty_src_c` without a prop op, `bounces`, `cancels`, `gauge`,
    `movelist page`. Only when nonempty, ask Yes/No/Cancel `Unsaved Changes`,
    `"Save changes before closing?\n\nUnsaved: {areas joined with ', '}."`.
    Cancel leaves the model, test game and jobs alone. With Yes or No, stop and wait for any test game for
    up to 3 s and restore temporary files via `app_stop_test_for_close`, even if the game already exited.
    Yes calls Save and ignores a normal false return. No skips Save. An escaping error interrupts close.
    Then `app_save_state`, `app_stop_play`, `app_jobs_free` and `tkc_destroy(app->tk, ".")`.
  - Test in Game and manual Rebuild have no save/discard prompt. Manual Measure has a two-button confirmation
    for `dirty_data` only. Save may offer the separate rebuild confirmation above.
- [] **Step 7:** Rebuild and run `move_editor_tests.exe app_save`. Expect 0 warnings and 0 failures. Leave shared
  navigation and shell assertions for supervisor integration if their real handlers are still stubs.

**Done when:** Save's exact disk order, partial outcomes, flags and messages are tested under scratch, and close,
reload and the three-way character switch preserve their distinct contracts.

---

### Task 6.3: Measure, Rebuild and Test in Game (Plug)

**Files:**

- Replace `tools/c/editor/app_jobs.c` and `tools/c/editor/app_test_game.c`.
- Extend `tools/c/editor/app_jobs_fields.inc` and `tools/c/editor/app_test_game_fields.inc`.
- Create `tools/c/editor/tests/test_app_jobs.c` and `tools/c/editor/tests/test_app_test_game.c`.
- Extend `tools/c/lib/editor_data.h` and `tools/c/lib/editor_data_run.c` with the final-copy gate. Keep the original
  measurement entry point for existing callers. Test the gate from `test_app_jobs.c`.

**Python references:** `tools/move_editor/app.py:1064-1093, 5091-5223, 5392-5557, 5582-5589`. The process,
page and restore pipeline is `tools/move_editor/editor_data.py:316-423, 426-494`.
The rebuild command is `tools/move_editor/backup_git.py:375-406`.

**Interfaces:**

~~~c
void app_measure_movelist(App *app);
bool app_measure_running(const App *app);
void app_start_measure(App *app, int char_id);
void app_on_rebuild_exe(App *app);
bool app_rebuild_running(const App *app);
void app_jobs_free(App *app);

void app_test_in_game(App *app);
bool app_test_game_running(App *app);
bool app_prepare_temp_test_patch(App *app, bool include_src_c, char **err);
bool app_restore_temp_test_patch(App *app);
void app_stop_test_for_close(App *app);
void app_test_game_free(App *app);

/* Stage 4 and shell. */
void app_flush_live_readout(App *app);
void app_set_status(App *app, const char *text);
bool app_menu_entry(const App *app, const char *name, const char **menu, int *index);
void app_menu_state(App *app, const char *name, bool enabled);

/* editor_data.h: final-copy gate; NULL means always publish. false skips the copy and cache drop. */
typedef bool (*EdBeforeSyncFn)(void *ctx);
bool editor_data_measure_and_sync_gated(const char *repo_root, int64_t char_id,
                                       EdLineFn on_line, void *line_ctx, unsigned long timeout_ms,
                                       EdBeforeSyncFn before_sync, void *sync_ctx, char **msg);
~~~

Save calls `app_measure_running`, `app_rebuild_running`, `app_start_measure`, `app_on_rebuild_exe`,
`app_stop_test_for_close` and `app_jobs_free` with the signatures above. Measurement queries
`app_test_game_running`; Test in Game queries `app_measure_running`. All `app_*` interfaces are Tk-thread only.
`app_prepare_temp_test_patch` returns false with caller-owned `*err` for ordinary refusal, with NULL on success.
An uncaught exception uses the normal callback error path. Task 6.5 uses prepare and restore without launching a game.

**Fields:**

- Jobs add `TkcTimer *measure_after_id;`, `TkcTimer *rebuild_after_id;`, `char *measure_last;` and
  `const char *rebuild_cmake;` (borrowed test override or NULL; copy it into worker arguments on start).
  Use the existing `measure_thread`, `measure_queue`, `measure_pending`, `measure_char`, `rebuild_thread`,
  `rebuild_queue`, `rebuild_pending` and `bg_t0`. The two thread fields own UI-side join handles.
- Test in Game adds `TkcTimer *test_after_id;` and `const char *test_temp_parent;` (borrowed test path, NULL
  uses system temp). Use the existing `test_proc`, `test_backup` and `test_ml_backup`. Add this optional launch seam
  to `app_test_game_fields.inc`, with NULL selecting `proc_spawn`.

~~~c
bool (*test_spawn)(const char *const *argv, size_t argc, const ProcSpawnOptions *opt,
                   ProcChild *child, char **err, unsigned long *winerr);
~~~

- [] **Step 1:** Add withdrawn-root tests with event-controlled fakes. Record worker and Tk thread IDs.
  The measure tool hook stays installed until the fake worker has returned. Use fake CMake and no real game.
  - Port `test_27_measure_button_runs_on_a_worker_thread_and_refreshes`,
    `test_27b_a_finished_measurement_still_counts_as_running_until_its_result_is_shown`, and
    `test_28_measure_failure_is_shown_and_unsaved_edits_are_confirmed` (`test_editor.py`,
    `MoveEditorVerificationTests`). Check menu/button disable, newest trimmed line, refusal of competing actions,
    success/failure dialogs, and immediate refresh only for the measured active character. Test each guard in order.
  - Port `test_rebuild_runs_in_the_background_and_the_window_stays_live`,
    `test_a_finished_rebuild_still_counts_as_running_until_its_result_is_shown`,
    `test_a_failed_or_crashed_rebuild_reports_the_error`, `test_measure_and_rebuild_do_not_run_together` and
    `test_measure_shows_progress_and_elapsed_time_in_the_status_bar` (`test_keyboard2.py`,
    `BackgroundCommandTests`). Assert success-only dirty clear, duplicate refusal, elapsed text, no Tk call on a
    worker, and cleanup of both job pollers. Inject a `util_die` and assert it reaches only the result dialog.
  - Add `test_job_close_abandons_pending_copy_and_dialog`. Block the fake measurer before publication, close/free
    while it is blocked, release it, and verify the child/fake can finish but the installed page and UI receive
    nothing. Cover completion before the poll, root destruction, and a second `app_jobs_free`. Block a fake rebuild
    across close and verify the child was not terminated and there is no result callback.
  - Port the temporary-patch portion of `test_08_strider_moves_sync_undo_discard` and port
    `test_30_test_in_game_shows_the_edited_page_and_restores_the_old_one`,
    `test_34_test_in_game_page_shows_an_unsaved_rename_and_leaves_the_file_alone` and
    `test_31_test_in_game_launches_the_dreamcast_exe` (`test_editor.py`, `MoveEditorVerificationTests`).
    Compare old and restored bytes, check the absent-page case, check changed [C] and unaffected [M] rows, capture
    argv, working directory and show flags with the spawn seam, and assert that launching leaves overrides unsaved.
  - Add `test_test_game_restore_on_build_launch_stop_and_exit`, `test_test_game_prepare_exception_state`, and
    `test_rebuild_and_test_game_allow_each_other`. The fake launch can return the process of a hidden inert
    helper. Test immediate exit, second press, close, build false, launch false, late restoration and a dying
    source writer. For the race tests hold one command alive while the other is dispatched. Assert both starts.
- [] **Step 2:** Build and run `move_editor_tests.exe app_jobs app_test_game` to confirm the stub failures.
- [] **Step 3:** Implement the worker lifetime and Tk handoff.
  - Start with `_beginthreadex`. Pass a heap job with copied root, ID and optional CMake string. The worker
    never receives `App`, `Tkc`, or borrowed UI storage. Each worker installs a private `_Thread_local` jump
    target using Task 6.1, captures owned `util_die` text before jumping, restores the former hook, and publishes a
    single failure result. Treat thread-start failure as a failure result on the Tk thread using the usual finish
    path. Restore the UI's busy state even on startup failure.
  - Use one lock per queue. Copy the most recent raw progress line, including blank lines, and exchange it under
    the lock. Store one terminal `(ok, owned message)` under the same lock. The consumer takes the owned data
    then unlocks before any Tk call. Pending stays true until the Tk poll consumes the terminal record.
    Do not hold the lock while running a child, calling Tk or entering a jumpable library operation.
  - The thread and the Tk side each hold one queue reference. Release the worker reference after its last
    access. On normal result consumption join the worker before releasing the UI handle and reference.
    A terminal result supersedes line updates in that poll. Canceling a timer clears its slot.
  - Use the existing `void tkc_after(Tkc *tk, TkcTimer **slot, int ms, TkcFn fn, void *ctx);` and
    `void tkc_after_cancel(Tkc *tk, TkcTimer **slot);`. Only Tk arms, polls and cancels. There is no new bridge
    entry. Schedule measure every 200 ms and rebuild every 250 ms, arming again only while pending.
  - On accepted close or `app_free`, cancel both timers, mark each queue abandoned under lock, clear pending/slots,
    close the UI join handles and drop the UI references. No waiting for children and no terminating them.
    Abandoned workers discard lines/results and release their job and queue. They may finish in an embedding host.
    The standalone process exits once Tk and App are released, so its daemon-like workers can end while a
    launched child continues. Reuse measurement's existing job object without kill-on-close.
  - Implement `editor_data_measure_and_sync_gated` around the existing pipeline. Immediately before making or
    replacing the installed page, invoke the gate. For the editor it checks abandonment under the queue lock.
    A gate passed before close may finish that copy. A gate reached after abandonment skips the copy and
    measured-cache drop. Return false with NULL message for that canceled publication, consumed only by the
    abandoned worker. Preserve original semantics by forwarding the old entry point with a NULL gate.
    The measured cache already locks drops and keeps old tables alive. Avoid clearing caches while a job can run.
- [] **Step 4:** Implement the measurement command and result processing in Python order.
  1. With no character return. If measuring, status `"A measurement is already running."` and return.
     Then decline on rebuild, an alive test process, or missing EXE. Error title `Measure & Update Movelist`
     for all three, with these bodies respectively.
     - `"A rebuild is replacing mvc2dc.exe. Wait for it to finish, then measure."`
     - `"Close the test game first: the measurement starts the game from the same folder."`
     - `"Could not find ports/build-dist/mvc2dc.exe.\nBuild and install the PC port first."`
  2. If `dirty_data`, ask Yes/No `Unsaved changes` with
     `"The measurement uses the installed PLXX_DAT.BIN, which does not have your unsaved edits.\n\n"`
     `"Save first (turn on 'Update movelist (.ml) on Save' to measure after saving). "`
     `"Measure the installed data anyway?"`. No returns; Yes starts against the installed data.
  3. `app_start_measure` guards only against a pending measure. Record the measured ID and empty last line.
     Disable Movelist's button (guarding `app->btn_measure != NULL` before Stage 5) and the Build menu entry,
     label the button `Measuring...`, and start progress.
     Initial status `"Measuring pl{hx} in the game (takes minutes; the game window stays minimized)..."`.
     Call the gated C helper with 900000 ms per tool. The generator uses `--repo-root ROOT --out-root ROOT`;
     the measurer uses `--chars hx --repo-root ROOT`. The helper handles hidden children, exit 1 with partial
     results, `PROBLEM ` lines, the last `measured ` line, copy from `ports/port/dist/movelists/char_{hx}.ml`
     to `ports/build-dist/movelists/`, and measured-cache invalidation. Exit 1 still copies when a page exists.
     Any `PROBLEM ` lines make the returned result false even if copying succeeded.
  4. If a poll has no result, only the latest raw line can replace the previous text. Update when its Python
     strip is nonempty, limiting to 140 Unicode characters. Display `"Measuring pl{hx} ({elapsed}): {last}"`.
     An initially empty last line stays empty. End by clearing pending, restoring `Measure & Update Movelist` /
     normal state (when `app->btn_measure != NULL`), Build menu and progress,
     then status `"pl{hx} movelist updated: {msg}"` or `"pl{hx} movelist NOT updated: {msg}"`. Flush Dock [M]
     immediately if the captured ID is still selected and loaded, even on failure. Info for ok or error for
     failure, title `Measure & Update Movelist` and text `"pl{hx}: {msg}"`. Keep library result text, including
     any class prefix for exceptions and the C library's equivalent OS error text.
- [] **Step 5:** Implement Rebuild and its shared activity bar.
  1. Measure pending shows error `Rebuild EXE` with
     `"A measurement is using mvc2dc.exe. Wait for it to finish, then rebuild."`.
     Rebuild pending sets `"A rebuild is already running."`. Otherwise set pending, disable `rebuild`, show
     activity and set `"Rebuilding mvc2dc.exe (0:00)..."`. No Test in Game or dirtiness guard.
  2. Worker calls `backup_git_rebuild_pc_port(root, cmake, &ok, &msg, &err)`. Reuse hidden `cmake --build` then
     `cmake --install` into the root's port tree with MinGW32 first on the child's PATH. In tests use the stand-in
     program or deliberately missing executable. Preserve helper success and build/install failure text.
     Format typed exceptions as `"{class}: {message}"`. A C-only `util_die` reports its captured diagnostic.
  3. Poll status `"Rebuilding mvc2dc.exe ({elapsed})..."`. On completion clear pending, enable the menu, stop
     progress. Success clears `dirty_src_c` unconditionally, uses `msg` for status and info `Build Complete`.
     Failure leaves dirtiness, sets `"Build failed (see error dialog)."` and opens `Build Failed` with `msg`.
  4. Progress takes monotonic `bg_t0` on start, packs at right before `status_lbl` with `-padx "6 0"` if unpacked
     and starts at 18 ms. Stop and pack forget on finish. Elapsed is floor seconds formatted `m:ss`.
     Keep the shared bar and clock, including possible overlap via post-save measurement's direct entry.
- [] **Step 6:** Implement Test in Game's toggle and prepare, on the Tk thread.
  1. With no character return. If the test child is alive, terminate and wait up to 3000 ms, ignoring wait or
     termination errors. Clear the process, restore, reset both labels and set
     `"Stopped test game and restored original files (unsaved changes remain in editor)."`. Return.
     If measuring, show error `Test in Game` with
     `"A measurement is running in the game folder. Wait for it to finish, then test."`. Check EXE next.
     If missing, show `"Could not find {exe_path}.\nBuild the PC port first."`. Keep the rebuild race.
  2. Prepare guards return `"No character loaded."` or `"Could not find {dat_path}."`. Back up the installed
     uppercase DAT to a unique `mvc2_test_` temp folder as `dat_<name>`. Record paths and use copy semantics
     that preserve timestamps. In tests use a unique subfolder of `test_temp_parent` under `test_tmp()`.
     Then `editor_data_write_temp_ml` renders using working data, catalog, bounce rules and overrides.
     Keep the page backup's old bytes or absence, even when there was no prior page. A page failure clears its
     backup and continues with `"Test in Game: the movelist page was not updated (%s)."` using `*err` directly
     (`editor_data_write_temp_ml` already prefixes `OSError: ` / `ValueError: ` when typed).
     Compile and patch parts 5 to 8 only after rendering so the installed data is still the measured reference.
  3. If `include_src_c && dirty_src_c`, back up existing `mvc2.exe` then `mvc2dc.exe` as `exe_<name>`. Back up
     each affected source once as `src_<name>` before its first write. Write dirty bounce, cancels, then normal
     whiff table, then ordered special whiffs. Restore each special entry's old amount after a normal call.
     Preserve in-memory flags, stage and overrides. Staged assist/timer/property ops are excluded.
     Set `"Building temporary test mvc2dc.exe (bounce/whiff edits, C files will be restored)..."`, call
     `TKC(tk, "update", "idletasks")` and run `backup_git_rebuild_pc_port` with `app->rebuild_cmake` synchronously.
     Restore backed-up source files in a finally-equivalent scope on success, returned failure or a raised writer
     error. Use a local recovery point and restore the enclosing hook before rethrowing. If build returned
     `ok=false`, publish the DAT/EXE temp record, restore it and the page, and return
     `"Temporary build failed:\n{msg}"`.
     An escaping exception before publication keeps the already-written DAT/EXE effects, the page backup if set
     and no published DAT/EXE restore record, as in Python. Release private temp bookkeeping on this path.
     A source restore exception stops the restore loop, as Python's finally would.
  4. Publish the test backup on success. On ordinary failed prepare show `Test in Game` with the error or
     `"Failed to prepare temporary test build."`. Launch `mvc2dc.exe` alone via `proc_spawn` with working directory
     `ports/build-dist`, no hidden/no-window flags and no stdio redirection. A failed launch restores and shows
     `"Failed to launch {exe_path.name}:\n{exc}"`. Success sets `btn_test_game` and Build menu label to
     `Stop Test & Restore`, sets `"Testing unsaved changes in mvc2dc.exe (C files untouched; "`
     `"will auto-restore when game closes)."`, and arms a 250 ms timer.
- [] **Step 7:** Implement testing restore, poll and teardown.
  - Restore the page first via `editor_data_restore_ml` and clear its record before the call. Recoverable I/O
    failure status `"Could not restore {path}: {exc}"` (strip a leading `"OSError: "` from `*err`); continue
    with DAT/EXE. If there is no DAT/EXE record,
    return whether the page was restored. Otherwise clear record first, restore still-existing backup copies
    in order, and always attempt temp cleanup. On success return true even if every backup disappeared.
    A raised copy failure leaves earlier restores and reaches the callback error handler.
  - Poll returns if the child slot is empty, rearms at 250 ms if alive, and on exit closes the handle and clears
    the slot, then restores and resets both labels to `Test in Game`. When restore returns true set
    `"Test game closed; restored original PLXX_DAT.BIN (unsaved edits kept in editor)."`.
    Starting a second test before an expired child is polled follows Python's start branch. Close the obsolete
    native handle while retaining Python's file effects.
  - `app_stop_test_for_close` cancels the test timer, stops/waits for a live child, closes any handle, and restores
    even when the process has ended. `app_test_game_free` uses the same disk/process cleanup for an already
    destroyed root. Suppress UI status in that path and contain errors locally, logging them to stderr because
    no Tk callback recovery frame is available in `app_free`. Make both safe on repeated calls.
- [] **Step 8:** Rebuild and run `move_editor_tests.exe app_jobs app_test_game`. Expect 0 warnings and 0 failures.
  Verify the installed-page gate, polling and race tests with controlled fakes.

**Done when:** The UI and process lifetimes are independent during a long job. Progress, guards, messages,
test patch/restore bytes and documented race all have scratch-root checks.

---

### Task 6.4: Backups / Restore and Git Commit dialogs (Abacus)

**Files:**

- Replace `tools/c/editor/app_dialogs.c`, extend `tools/c/editor/app_dialogs_fields.inc`, and create
  `tools/c/editor/tests/test_app_dialogs.c`. The supervisor wires File `backups` and `git` in 6.0.

**Python references:** `tools/move_editor/app.py:969-970, 5225-5295, 5297-5390` and
`tools/move_editor/backup_git.py:53-66, 141-235, 244-372`. The files' backup metadata and ordering are owned
by the library, including Git's isolated environment and top-level-root commit check.

**Interfaces:**

~~~c
void app_open_backup_dialog(App *app);
void app_open_git_dialog(App *app);
void app_dialogs_free(App *app);

/* Existing navigation and shells. */
bool app_load_char(App *app, int char_id, bool prompt_dirty);
void app_set_status(App *app, const char *text);

/* Existing Stage 3 ScrollableFrame. */
ScrollableFrame *scrollable_frame_new(Tkc *tk, const char *parent);
const char *scrollable_frame_path(const ScrollableFrame *sf);
const char *scrollable_frame_inner(const ScrollableFrame *sf);
~~~

Use `backup_git_create_snapshot`, `backup_git_list_backups` and `backup_git_restore_backup` with `backup_mgr`.
Git uses `backup_git_is_repo`, `backup_git_get_status`, `backup_git_suggest_commit_groups`,
`backup_git_get_diff`, `backup_git_commit_files` and `backup_git_get_recent_commits` with `repo_root`.
No call requires another parallel lane.

**Fields:** Add `struct AppDialog *dialogs;` (private linked list of live dialog contexts). Each context owns
its per-dialog variables, selection model and backup or Git records. Use a Tk-owned destroy callback for each
context, including root destruction. The free hook releases any contexts while the bridge is still alive.

- [] **Step 1:** Write failing tests on withdrawn roots. Create backups only under `test_tmp()`. For Git, initialize
  a repository there, confirm `rev-parse --show-toplevel` resolves to that exact fixture before writes, and set
  fixture-local identity. Use no live repo, network or inherited Git index/worktree variables.
  - `test_05_backup_restore_and_git_helpers` (`test_editor.py`, `MoveEditorVerificationTests`). Cover original versus
    snapshot, exact restored bytes, visible safety snapshot, Git status and suggested group. Drive Manual Backup,
    filter and restore through widget commands. Assert default filter, empty selection, declined confirmation,
    accepted restore without a dirty prompt, refreshed rows, and bounce/gauge reload.
  - Add `test_get_diff_for_checked_files`. Cover unchecked, unstaged, staged-only fallback, untracked-only,
    and a preview over 40000 characters. Verify unselected paths are excluded, check the exact marker
    `"\n... [diff truncated for preview] ...\n"` and assert the widget follows selection/preset changes.
  - Add `test_get_recent_commits_limits_and_empty_history`. Verify reverse commit order, limit 3, no history,
    and the 95-character UI cut.
  - Add `test_commit_files_uses_only_selected_paths`. Cover empty selection and whitespace-only message
    (assert the existing exact text), success with unrelated staged and unstaged modifications, Git error
    preserving the dialog, and the non-repository guard. Inspect HEAD and index in the test repo.
    Test Cancel/WM close/root destroy and reopen both dialogs with no stale callbacks, grab or vars.
- [] **Step 2:** Build and run `move_editor_tests.exe app_dialogs` to confirm the stub failures.
- [] **Step 3:** Implement Backups & Restore, in Python order.
  1. Create a transient grabbed toplevel, title `Backups & Restore (Originals + Snapshots)`, geometry `760x460`.
     On a withdrawn root keep it withdrawn. Top row has checked `Show only backups for pl{hx}` and
     `Create Manual Backup Now`. Manual takes a snapshot with `manual`, `"Manual backup for pl{hx}"` and
     NULL explicit files (library default), then repopulates.
  2. Tree headings `Type`, `Timestamp`, `Char`, `Label`, `Summary` correspond to
     `kind time char label summary` with widths 75, 135, 55, 150, 320. Use headings-only, numeric row iids,
     uppercase kind, timestamp, `pl{hx}` or `all`, label and summary. Rebuild the owned list on filter toggle
     and after manual or restore. For Tk 8.6 pass a single `tkc_list` word to treeview delete.
  3. `Restore Selected Backup` uses the first selected iid, no-op with none. Ask Yes/No with dialog parent,
     title `Confirm Restore` and
     `"Restore {count} file(s) from '{label}' ({timestamp})?\n"`
     `"A safety backup of the current files will be saved first."`. No does nothing.
     On Yes call the library restore, free the returned safety description and leave the snapshot on disk.
     Reload `bounce_rules` via `c_data_parse_bounce_rules` and `atck_gauge_tbl` via
     `c_data_parse_atck_gauge_tbl` into fresh local vectors (both C parsers append without clearing), free and
     replace the old `app->bounce_rules` (`c_data_bounce_rules_free`) and `app->atck_gauge_tbl` (`VEC_FREE`),
     then call `app_load_char(app, app->char_id, false)`. Stop on an escaping restore/read/load failure at that
     point without claiming success. Do not add a cancel-table reload.
  4. Status `"Restored {count} files from backup '{backup_dir_basename}'."`; info `Restore Complete`,
     `"Restored {count} files:\n"` followed by newline-joined restored paths, parent dialog.
     Repopulate so the new safety snapshot can show in the current filter. `Close` destroys the toplevel.
- [] **Step 4:** Implement Git Commit, in Python order.
  1. If `backup_git_is_repo` is false, root-default error `Git`, `"Not a git repository: {repo_root}"`.
     Otherwise create a transient grabbed dialog, title `Git Commit Changes (Single-Responsibility Commits)`,
     geometry `860x580`. Read status then suggested groups for the active character synchronously on Tk.
  2. `Logical Commit Group Preset:` followed by a readonly width-44 combo with `All Modified Files` first,
     then `"{title} ({count} files)"`. Default to the first group when present, otherwise All.
     In a horizontal pane, `Files to Include` (weight 1) uses `ScrollableFrame` and `Diff Preview`
     (weight 2) uses an editable `text` with Consolas 9 and `-wrap none`. Each status row is an initially
     clear checkbox labeled `"[{trimmed status or 'M'}] {path}"`. Below is `Commit Message:` and an entry.
  3. Apply the selected preset on initial dirty display and `<<ComboboxSelected>>`. All selects every file and
     sets `"pl{hx} ({char_name}): update move properties and hitboxes"`. A group sets only its paths and its
     library-provided message. A clean tree sets `"(Working tree clean - no changes to commit)"` in the message,
     leaves the diff empty, and still builds the controls. On preset or checkbox action, replace the old
     diff with `backup_git_get_diff` (40000 Unicode characters) for the checked paths in status order.
     None shows `"(Select files on the left to inspect diff)"`. Empty result shows
     `"(New untracked files or binary changes)"`. Preserve library truncation text.
  4. Bottom `Muted.TLabel` shows the first 95 Unicode characters of
     `"Recent: " + " | ".join(last three oneline commits)`. `Cancel` destroys the dialog.
     `Commit Selected Files` passes the checked paths and message to `backup_git_commit_files`.
     The library validates empty selection and trimmed message. On ordinary failure show `Git Commit Failed`
     with its message and the dialog parent, keeping the dialog open. The two validation texts are
     `"No files selected for commit."` and `"Commit message cannot be empty."`.
     On success show `Git Commit` with the result text (dialog parent), set
     `"Git commit created: {original message}"`, then destroy the dialog. Raised errors go to callback recovery.
  5. Drop Tk variables and free all list, string and child callback state through destroy ownership.
     Use `tkc_on_destroy` and widget-owned bridge commands. Passing a parent to the message-box bridge defaulting
     to root reproduces Python calls without `parent=`. Neither git commands nor restore start a worker thread.
- [] **Step 5:** Rebuild and run `move_editor_tests.exe app_dialogs`. Expect 0 warnings and 0 failures, and verify
  the Git helper tests touched only their scratch repo.

**Done when:** Both dialogs are reachable and modal, handle all documented selections and failures, and release
their state when closed or when the app is torn down.

---

### Task 6.5: One write comparison on copies of real characters

**Files:**

- Create `tools/c/cmd/move_editor_save_dump.c`. Extend `tools/c/CMakeLists.txt` to exclude it from the generic
  library-only command glob and add it under the editor option, linked to `mvc2editor` with the Tk runtime staging.
- The supervisor runs a one-off Python print script on a withdrawn window. Its script and the two result trees
  are scratch artifacts. Do not add a Python program to the repo.

**Interfaces:**

~~~c
bool app_load_char(App *app, int char_id, bool prompt_dirty);
bool app_save_all(App *app);
bool app_prepare_temp_test_patch(App *app, bool include_src_c, char **err);
bool app_restore_temp_test_patch(App *app);
~~~

- [] **Step 1:** Define the fixture and C entry point.
  - CLI: `move_editor_save_dump.exe --root <character-copy> --out <empty-output-dir> --char <00|22|05>`.
    Require distinct absolute paths, refuse the live checkout and any fixture aliases back into it, and require
    complete copied data and installed input. Exit nonzero on absent fixture files, refused edits, Save failure,
    unexpected dialogs, page/restore failure or missing expected output. Print the character ID, selected
    action/frame/hit identifiers, and the emitted relative paths for pairing the two sides.
  - The supervisor prepares separate, identical, writable copies for both editors and each character. Copy
    `data/`, `include/`, `src/`, the editor/calculator inputs under `tools/` (including overrides and measured data),
    the needed port page/input assets, and the real installed DAT files, including Ryu for reference damage.
    Neither side opens the active session state. Do not copy existing backups. No Abyss (`0x18`, `0x19`, `0x1a`)
    enters the edit or comparison matrix.
  - Withdraw the C root before creating `App`, keep `state_path=NULL` and install the message hook. Use a fixed
    backup-manager clock, `2026-11-27 12:00:00` local time, on both sides. Route normal notifications to the result
    log, answer No to `C Code Edited`, and fail on any unexpected prompt.
- [] **Step 2:** Apply this single ordered edit list. Use normal editor callbacks or their owned model edit
  operations and flags. Stage source ops through `src_stage_apply` / `SrcStage.apply`, and use the Movelist
  override editor for the rename/traits. Do not invoke final writers directly. Check that each edit changed
  the intended model entry before saving.

  1. Ryu `0x00`. Pick `norm_5lp`, frame 0. Add 3 to `ctr` and toggle the low bit of `se`. Move the first occupied
     editable non-push box slot one unit right at the first frame in this sequence with such a slot, using
     the editor's clone-on-edit rules.
  2. Ryu `0x00`. Select that move's active hit row. Set damage to `(old + 1) & 255` and bounce to `BOUNCE_PROP_GROUND`
     with `need_air=0`, `no_fly=0` and height `64`. Use the editor's hit index and bounce comment.
  3. Ryu `0x00`. Set the first normal-whiff gauge entry to old plus one. Stage Alpha assist `pl00_sp_hadou` level 0
     with its normal twin behavior and `walk_fwd=1100`. Rename special `sp_hadou` to `Stage 6 Fireball`.
  4. Sakura `0x22`. In default form, set the traits text to a single line, `Stage 6 Sakura`.
  5. Strider `0x05`. Pick `sp_gram` LP and set jump + special cancel flags (`0x03`), using the editor's special
     move key and comment. Set `pl05_sp_ouroboros` timer to `270` frames (old `240` in `src/shl05_00.c`).

  Use `app.py:3031-3064, 3682-3703, 4093-4183, 4222-4249, 4251-4263, 4345-4384, 4636-4702, 4928-4934`,
  `tools/move_editor/key_actions.py:245-327` for the slot and box move,
  `tools/move_editor/char_panel.py:28, 431-445` for `walk_fwd`, `app.py:4892-4923` for the rename, and
  `tools/move_editor/frame_data.py:1663-1665, 1710-1761` for the timer. The affected hit row, box slot and frame
  are selected from the common pristine fixture and must agree in the two logs.
- [] **Step 3:** Call Save once per character with Update on Save off. Copy the resulting saved BIN, source files,
  override and backup trees. For a deterministic post-save `.ml`, run the editor's real temporary-page prepare
  with `include_src_c=false` on that saved copy, take its emitted `char_XX.ml` into the output, then restore and
  assert the saved BIN and prior installed page are back byte for byte. This exercises the actual editor page
  path after Save and needs neither a rebuild nor live measurement. No launch callback is invoked.
- [] **Step 4:** The supervisor's Python script applies the identical table through `MoveEditorApp` against its
  fixture, with `root.withdraw()`, patched message boxes and fixed `backup_git.datetime.now()`. Import from
  the fixture or point `move_catalog.OVERRIDE_DIR` and the calculator source-root globals at it. Use the
  same Python Save, temporary page and restore entry points, suppress session writes, and print the same
  pairing information. Run it once for all three characters. Run the C comparator for each fixture.
- [] **Step 5:** Compare relative path sets and every emitted file byte for byte. Include:
  - `ports/build-dist/disc/PL{HX}_DAT.BIN` and all four `data/` character C files;
  - every file changed under `src/` (expect `s_pl00.c`, `chrmove.c`, `pl_act.c`, `pl_bounce.c`,
    `pl_com.c` and `shl05_00.c` across the three copies). Compare the whole `src/` tree against its input for
    changed paths, then compare changed files across editors. Also fail on a file created or removed on one side;
  - `tools/move_editor/move_overrides/char_{hx}.json`, `ports/build-dist/movelists/char_{hx}.ml` as captured,
    and all `backups/move_editor/{original,snapshots}/...` payloads and `manifest.json` files.
  Preserve line endings, ordering, path casing and bytes. The fixed clock makes manifest and directory names
  comparable. Missing, extra or different files are port bugs. Record character, relative path and first
  unequal byte offset and lengths, then return the divergence to its owning task.

**Done when:** One comparison transcript records the exact inputs and matching path sets and bytes for Ryu,
Sakura and Strider. An absent input or unexplained difference leaves this task open.

---

### Task 6.6: Integrated build, hidden start and captures (supervisor)

**Files:** Integrate shared tests in `tools/c/editor/tests/test_shell.c`, `test_app_vars.c` and the Stage 3 key/nav
suites if needed. Record findings under Risks in `docs/superpowers/specs/2026-11-26-move-editor-c-design.md`.
Build and capture outputs are supervisor artifacts.

- [] **Step 1:** Integrate on a clean base after the real Stages 3 through 5 callbacks and fields are available.
  Remove stale tests that assert Stage 6 stub statuses and replace them with routing/behavior assertions.
  Check File and Build entries, toolbar Save/Test, the Movelist Measure button and Update-on-Save controls,
  and save/reload/test/rebuild/measure shortcuts, including `test_ctrl_m_measures_and_ctrl_b_rebuilds`
  from `test_keyboard2.py` (`FrameCommandKeyTests`). Verify WM close and Quit share the real close handler.
  Verify the Stage 3 character-switch Yes/No/Cancel paths, including a refused Save, and the separate reload
  prompt. Scan all reachable menu entries and buttons for `Not built yet: <label>.` and trace any remainder.
- [] **Step 2:** In the supervisor's `tools/c/build` configure with the MinGW32 compiler and Ninja, then
  `cmake --build tools/c/build`. Run `tools_c_tests.exe` once and `move_editor_tests.exe` once in that build.
  Record test counts, 0 failures and 0 warnings. Include the 6.5 comparison result. Exercise app/process
  boundaries with the scratch fixtures rather than the playable installation.
- [] **Step 3:** Smoke-start `move_editor.exe --repo <scratch-copy> --char 0x22` hidden and verify load and close.
  Check session handling, PATH-independent Tk runtime packaging, no helper console flash and no activation.
  Use hidden stand-ins for long commands in any live UI capture. Observe that helper flags also cover the
  non-activating measurement launch path. Test in Game's visible-launch spec is checked through its spawn seam.
- [] **Step 4:** Make light and dark `PrintWindow` captures on real character copies using a non-activating launch
  and the Stage 3 foreground guard. Include idle Save/Test controls, busy Measure/Rebuild status and progress,
  backup/restore filter and list, Git preset/checklist/diff, and the Test in Game label transition via a stand-in.
  Check titles, modality, list layout, progress placement, menu label and disabled states, and legibility.
  Keep the Tk 8.6 menu tear-off, scale, geometry, and dark native menu findings in view. Record differences once.
- [] **Step 5:** Supervisor reviews and integrates each logical boundary per the whole-port plan and records
  the check results before closing Stage 6. The author visual and real-game acceptance gates remain in Stage 7.

**Done when:** The integrated checks and byte comparison are green and the supervisor has inspected the captures
and recorded what was observed.

---

## Follow-ups (not in this plan)

- Save is only partly atomic. It retains completed writes, and a caught staged-source or override error can be
  followed by a success-style status and another dialog. A normally refused Save from Close Yes still closes.
  After consent to close during a measurement, the subsequent Save can report the measurement refusal.
- Save's post-save measure skips the explicit rebuild, Test in Game, and EXE guards, and both jobs share progress
  state. Rebuild clears the current source-dirty flag on success even if edits occurred after it started.
  Closing leaves external children running. The UI has no cancellation and shows no rebuild deadline.
- Test in Game and manual Rebuild can race over the executable, and Save can be invoked while a test is active.
  Temporary source builds run on Tk and restore their listed source and two EXEs. CMake install also writes other
  files, including movelist pages. A raised prepare error may strand a DAT/EXE edit and a later prepare can replace
  the retained page backup. The restore status can mention only the DAT even when a page or EXE was restored.
  Native C helpers keep their established error and I/O differences, including the measurement timeout ending a
  process tree.
- Backup restore discards unsaved edits after a restore-only confirmation. The safety record is discarded by the
  handler, but the snapshot exists and can appear on repopulate. Restore or table-load exceptions use callback
  recovery. Git work stays synchronous on Tk, up to the library's 30-second limit per command. The non-repository
  error uses the root default, and a commit failure after staging leaves those additions in the index.

## Open decisions for the supervisor

- Carry forward the exact Stage 3 character-switch prompt body from the integration base. The checkout inspected
  for this plan had a nav stub and the Python source only supplies the two-button discard text. The handoff fixes
  the C Yes/No/Cancel behavior. Capture the actual C literal in the integration test when wiring that branch.
- Confirm whether a native, uncaught Save or restore failure in the standalone editor should also open a user-facing
  dialog. Python reports these through Tk callback exception reporting and supplies no byte-exact dialog.
  The current plan uses the existing C callback error path and retains the exact Python dialogs for caught cases.
