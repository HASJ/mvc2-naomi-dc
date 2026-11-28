# Move editor C port, stage 6 inventory: saving

Read-only inventory. No code was changed, no tests were run, no program was started.

Sources: `tools/move_editor/app.py` (save_all and its helpers), `editor_data.py`, `backup_git.py`, `c_data.py`,
`pl_dat.py`, `move_catalog.py`, `src_stage.py`, `src_patch.py`, the Python tests, and the `tools/c/lib/*.h` headers.
Line numbers were checked against the files in this pass. Where a detail was not read in this pass, the text says so.

## Scope

- `save_all` (app.py 4958-5076)
- `_measure_after_save` (app.py 5078-5085)
- `_write_src_stage` (app.py 4936-4945)
- `_rebuild_editor_moves` (app.py 4947-4956)
- Unsaved prompt in `load_char` (app.py 2287-2293)
- Unsaved prompt in `_on_close` (app.py 5562-5594)

## Files written by save_all, in write order

"Atomic" means the new bytes go to a temp file that is then renamed over the target.

1. Snapshot (app.py 5007 starts the `create_snapshot` call; the `summary=` literal is at 5010)
   - Writes: a timestamped backup folder with `files/` copies and `manifest.json`.
   - Writer: `backup_git.py` `BackupManager.create_snapshot` (def 141). It calls `ensure_original_backup` (def 122)
     and `_copy_with_manifest` (def 68). `shutil.copy2` is at 98. `manifest.json` uses `write_text` at 119
     (json indent 2, utf-8). Not atomic.
   - Failure: the exception leaves `save_all` uncaught. No game file has been written yet at this point.
   - C match: `backup_git_create_snapshot` (`backup_git.h` 98) and `backup_git_ensure_original_backup` (95).
     The C writer's manifest and copy code were not read in this pass.

2. Character C files, in this order (app.py 5015-5018)
   - `save_hit_c` (`c_data.py` write 1464, def 1445), `save_frame_box_c` (write 1500, def 1468),
     `save_hit_dt_c` (write 1541, def 1504), `save_char_c` (write 1670, def 1585).
   - Writer: each uses `write_text(..., encoding="utf-8")`. Not atomic.
   - Failure: not caught in `save_all`. Earlier writes and the snapshot stay in place.
   - C match: declared in `c_data.h` 267-299. `cd_write_text` (`c_data_priv.h` 31-32) stops the program on failure,
     where the Python version raises.

3. Gauge tables (app.py 5022 and 5026)
   - `save_atck_gauge_tbl` (write 1159, def 1150), only when `normal_whiff_dirty`.
   - `save_whiff_gauge_entry` (write 1178, def 1163), once per edited whiff. Then `edited_whiffs.clear()`.
   - Writer: `write_text`, not atomic. Not caught.
   - C match: declared in `c_data.h` 267-299.

4. Source edits, `src/*.c` (app.py 5032 calls `_write_src_stage`, def 4936)
   - `_write_src_stage` calls `stage.commit()` (`src_stage.py` def 190), then `stage.reset(())`, then
     `_refresh_src_panels()`, and returns `bool(written)`.
   - Writer below `commit`: `src_patch.py` `_write` (def 52, `write_bytes` at 55, latin-1). Not atomic.
     The call chain inside `commit` was not read in this pass.
   - Failure: `SrcPatchError` is caught and shown as "Assist and timer edits not fully written". Other exceptions
     are not caught.
   - C match: `src_stage_commit` (`src_stage.h` 122), `src_stage_reset` (101), `src_patch_write` (`src_patch.h` 102,
     backed by `util_write_bytes` in `src_patch.c` 72).

5. Movelist page overrides (app.py 5039, inside the `_overrides_dirty()` branch)
   - `_mc.save_overrides` (`move_catalog.py` def 1779). The temp path is `path.name + ".tmp"` (1799), then
     `write_bytes` (1801), then `os.replace` (1802). Atomic. The file is left alone when it has not changed.
   - Failure: `OSError`, `TypeError` and `ValueError` are caught and shown as "Movelist page not saved".
   - C match: `move_catalog_save_overrides` (`move_catalog.h` 527-530). `move_catalog_ovr.c` 385-394 and 427-429
     write a tmp file, then `MoveFileExA`.

6. Bounce rules (app.py 5044, only if `bounce_dirty`)
   - `save_bounce_rules` (`c_data.py` write 1257, def 1234). Not atomic. Not caught.
   - C match: declared in `c_data.h` 267-299.

7. Cancel rules (app.py 5048, only if `cancel_dirty`)
   - `save_cancel_rules` (`c_data.py` write 1316, def 1294). Not atomic. Not caught.
   - C match: declared in `c_data.h` 267-299.

8. Character DAT (app.py 5058, only if `dat_path.exists()`)
   - Producers: `compile_char_bin`, `compile_frame_box_bin`, `compile_hit_box_bin`, `compile_hit_data_bin`.
     Their defining module was not read in this pass.
   - Writer: `patch_pl_dat` (`pl_dat.py` def 411). The temp path is `target.with_suffix(".BIN.tmp")` (475),
     then `write_bytes` (476), then `Path.replace` (477). Atomic. Not caught.
   - Then `self.pl_archive = PlDatArchive(dat_path)` (app.py 5059).
   - C match: `pl_dat_patch_pl_dat` (`pl_dat.h` 123). `pl_dat.c` 696-707 builds the `.BIN.tmp` name and 772 calls
     `MoveFileExA`.

9. After the writes (no file writes)
   - `dirty_data = False`. `_rebuild_editor_moves()` if `had_src_ops`. Then `saved_baseline`.
   - If `code_changed`: `dirty_src_c = True`, a status line, then `askyesno` (app.py 5068). On Yes, `_on_rebuild_exe()`.
   - Otherwise: a status line.
   - Then `_measure_after_save(dat_path.exists())` (app.py 5076).

## Failure behaviour

- `save_all` has no rollback. Once the snapshot at step 1 is written, each later step writes directly to its target.
  Errors from steps 2, 3, 6, 7 and 8 are not caught, so a failure leaves the earlier writes in place.
  The snapshot from step 1 is the only copy of the originals.
- Caught and shown to the user:
  - `SrcPatchError` from `preflight` (app.py 4968-4971): "Cannot save the assist and timer edits". Returns before any write.
  - `SrcPatchError` from `_write_src_stage` (step 4): "Assist and timer edits not fully written".
  - `OSError`, `TypeError`, `ValueError` from `save_overrides` (step 5): "Movelist page not saved".
- `save_all` is declared `-> None`. `_on_close` calls it at 5591 and ignores the result, so a refused save
  (measurement running at 4961-4963, or the preflight failure at 4968-4971) still lets `_on_close` run
  `save_state()`, `stop_play()` and `root.destroy()`.

## _write_src_stage (app.py 4936-4945)

- Callers: `save_all` (5032). `test_char_workspace.py` 268 asserts it returns True. `test_editor.py` test_26 calls it at 918.
- Tk calls: none in the method. It calls `_refresh_src_panels()`, whose body was not read in this pass.
- Events: none.
- State touched: `src_stage` (`commit`, `reset`), then `_refresh_src_panels`.
- Tests: `test_editor.py` test_25 (872), test_26 (896), `test_char_workspace.py` 268.
- C match: `src_stage_commit`, `src_stage_reset` (see step 4). No C orchestration found.

## _rebuild_editor_moves (app.py 4947-4956)

- Callers: `save_all`, after the writes (the exact line was not re-read in this pass).
- Tk calls: `_refresh_move_dropdown()` and `_refresh_movelist_table()` (bodies not read in this pass).
- Events: none.
- State touched: the rebuilt editor moves from `build_editor_moves(..., overrides=self.overrides)`
  (defining module not read in this pass). It restores `current_editor_move` by (category, move_id, input).
- File writes: none.
- Tests: no test read in this pass calls it directly.
- C match: none found.

## _measure_after_save (app.py 5078-5085)

- Callers: `save_all` (final step, 5076), with `dat_path.exists()`.
- Logic:
  - Returns if `not var_update_ml` or `not bin_installed`.
  - If `dirty_src_c`: status "Movelist not updated: rebuild the EXE first, then use Measure & Update Movelist."
  - Otherwise: `_start_measure(char_id)` (app.py 5119).
- Note: this path calls `_start_measure` directly. It does not run the checks in `measure_movelist` (5096-5117):
  the test-game check, the `mvc2dc.exe` existence check and the rebuild check. See the jobs doc.
- Tests: `test_editor.py` test_29 (1068). Its `_measure_after_save` check is at 1079-1090, and `_start_measure` is
  replaced by a lambda.
- C match: none found.

## Unsaved prompts

### load_char (app.py 2287-2293)

- `messagebox.askyesno("Unsaved Changes", "You have unsaved changes. Discard and switch character?")` is shown when
  `prompt_dirty` and (`dirty_data` or `dirty_src_c` or `_overrides_dirty()`) and `char_data is not None`.
- On No: `var_char` is reset to `f"{char_id:02X}: {name}"` and the method returns.
- Callers: the character selector (handler not read in this pass). `_open_backup_dialog` `do_restore` calls it with
  `prompt_dirty=False` (app.py 5286), which discards unsaved edits without asking.
- Tests: `test_char_workspace.py` 287 and 292 (`app.load_char(0x01)`, prompt paths), and 298.
- C match: none found.

### _on_close (app.py 5562-5594)

Order of checks:

1. If `_measure_running()` and the user answers No to
   `_confirm("Measurement running", "A measurement is still running. Closing the editor does not stop the game or the
   scripts it started, and the last step (copying the page into the game folder) would be skipped.\n\nClose anyway?")`,
   return.
2. If `_rebuild_running()` and the user answers No to
   `_confirm("Rebuild running", "A rebuild is still running. Closing the editor does not stop the compiler, so
   ports/build-dist may be left half installed.\n\nClose anyway?")`, return.
3. `areas = _unsaved_areas()` (app.py 1095-1114). If there are any, call
   `askyesnocancel("Unsaved Changes", "Save changes before closing?\n\nUnsaved: " + ", ".join(areas) + ".")`
   (app.py 5578). Cancel (None) returns. Yes sets `save_first`. No leaves it False.
4. If the test game is still running: terminate, then wait 3 s.
5. `_restore_temp_test_patch()` (app.py 5589). This runs unconditionally.
6. If `save_first`: `save_all()` (app.py 5591).
7. `save_state()`, `stop_play()`, `root.destroy()` (app.py 5594).

- Tk calls: `messagebox` askyesno and askyesnocancel, through `_confirm` (body not read in this pass).
- Events: none.
- Tests: no test read in this pass calls `_on_close`.
- C match: none found.

## Literals to copy byte for byte

Save dialogs (`save_all` and the helpers above):

- `_error_dialog("Save", "A measurement is running in the game folder. Wait for it to finish, then save.")`
- `_error_dialog("Cannot save the assist and timer edits", f"{exc}\n\nNothing was saved.")`
- `_error_dialog("Assist and timer edits not fully written", f"{exc}\n\nSome of them may already be in src/; the backup has the originals.")`
- `_error_dialog("Movelist page not saved", f"{ov_path.name} could not be written: {exc}\n\nThe backup has the original.")`
- `askyesno("C Code Edited", "Changes were written to src/*.c (bounce rules or whiff meter). Rebuild mvc2dc.exe now so the PC port uses them?")`
- Snapshot summary: `f"Pre-save backup for {char_name} (atck 0x{current_atck_no:02x})"` (app.py 5010)
- Status, code changed: `f"Saved C + PL{HX}_DAT.BIN + Backup ({snap.backup_dir.name}). Click 'Rebuild EXE' to compile src/*.c edits."`
- Status, no code change: `f"Saved C sources, patched PL{HX}_DAT.BIN, and kept backup '{snap.backup_dir.name}'."`
- Status, post-save measure skipped: "Movelist not updated: rebuild the EXE first, then use Measure & Update Movelist."

Unsaved prompts:

- load_char: "Unsaved Changes" / "You have unsaved changes. Discard and switch character?"
- _on_close: "Measurement running" / the text in step 1 above
- _on_close: "Rebuild running" / the text in step 2 above
- _on_close: "Unsaved Changes" / "Save changes before closing?\n\nUnsaved: " + ", ".join(areas) + "."

## Open questions

1. No rollback. Should the C port keep this partial-write behaviour, or make `save_all` transactional
   (for example, write everything to temp files and then rename)?
2. Failure style differs. The Python C writers raise, and `cd_write_text` stops the program. Which should the C port follow?
3. Non-atomic writes: `write_text` in the `c_data.py` writers, `write_bytes` in `src_patch.py`, and `manifest.json`.
   Only `patch_pl_dat` and `save_overrides` are atomic. Is that intended?
4. `_on_close` ignores the result of `save_all`. A refused save still closes the editor. Should it stop closing?
5. When the user chooses "Close anyway" during a measurement, `save_all` shows a second "Save" error dialog at 4961-4963.
   Is that intended?
6. A rebuild or measurement can still be running when `root.destroy()` runs (5594). Both threads are daemon threads
   with no cancel path. The confirm dialog does not stop them.
7. The post-save measurement path does not run the test-game check or the `mvc2dc.exe` existence check that
   `measure_movelist` runs. Confirm whether that is a gap.
8. Not read in this pass: the `compile_*` producers, the body of `commit` in `src_stage.py`, `_confirm`, `_error_dialog`,
   and how Tk reports an uncaught exception from `save_all`. The C writers' bodies and the C orchestration were also not read.
