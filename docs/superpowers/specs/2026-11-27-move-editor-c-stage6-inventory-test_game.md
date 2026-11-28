# Move editor C port, stage 6 inventory: Test in Game

Read-only inventory. No code was changed, no tests were run, no program was started.

Sources: `tools/move_editor/app.py` 5392-5557 (re-read in this pass), 1064-1070 (button label), 638, 649-650, 990-993,
1202-1204 (callers); `editor_data.py` 426-495 (re-read in this pass); the Python tests named below (`def` lines
checked by grep in this pass; test bodies not re-read unless marked); `tools/c/lib` headers (names checked by grep).

## Methods

| Method | app.py lines | Kind |
|---|---|---|
| `_prepare_temp_test_patch(self, include_src_c=True)` | 5392-5475 | Synchronous helper, Tk thread |
| `_restore_temp_test_patch(self)` | 5477-5500 | Synchronous helper, Tk thread |
| `test_in_game(self)` | 5502-5544 | Button and menu command (toggles start and stop) |
| `_poll_test_proc(self)` | 5546-5556 | `root.after` poll every 250 ms |
| `_set_test_button` | 1064-1070 | Label switch only |

No Tk event fields are used. These are command callbacks and `after` callbacks, so no `event` argument is read.

## Callers

- `test_in_game`: dispatch dict key `"test_game"` (app.py 638); Build menu `_mcmd(m_build, "test_game", "Test in Game", ...)` (990);
  toolbar `ttk.Button(top, text="Test in Game", command=self.test_in_game)` (1202), tooltip at 1204.
  C shell: `app_shell.c` 259 `mcmd_later(app, m_build, "test_game", "Test in Game", "test_game", NULL)`; button 427-428;
  tooltip 429. The C command is a stub (see C library matches).
- `_prepare_temp_test_patch`: only `test_in_game` (5528).
- `_restore_temp_test_patch`: 5471 (inside `_prepare_temp_test_patch`, failed build), 5512 (stop), 5536 (launch failed),
  5553 (`_poll_test_proc`), 5589 (`_on_close`, unconditional).
- `_poll_test_proc`: 5544 (scheduled by `test_in_game`), 5550 (reschedules itself while the game runs).

## Tk calls

`test_in_game`:

- `self._set_test_button(False)` at 5513 and `(True)` at 5540.
- `self.set_status(...)` at 5514 and 5541-5543.
- `self._error_dialog("Test in Game", ...)` at 5518.
- `messagebox.showerror("Test in Game", ...)` at 5525, 5530 and 5537 (modal, no `parent=`).
- `self.root.after(250, self._poll_test_proc)` at 5544.

`_prepare_temp_test_patch`:

- `self.set_status(...)` at 5420 (movelist page failed) and 5460 (temporary build).
- `self.root.update_idletasks()` at 5461, before the blocking build.

`_restore_temp_test_patch`: `self.set_status(...)` at 5486 (page could not be restored).

`_poll_test_proc`: `self._set_test_button(False)` at 5554; `set_status` at 5556; `root.after` at 5550.

Note: `rebuild_pc_port(self.repo_root)` at 5462 runs on the Tk thread. The window does not update until it returns.

## State touched

- `self._test_proc` (set at 5534; cleared at 5511 and 5552). `None` means no test game.
- `self._test_ml_backup` (set at 5415 or to None at 5419; read and cleared in `_restore_temp_test_patch`, 5480-5481).
- `self._test_backup` = `(bak_files, td)` (set at 5470 and 5474; cleared at 5490). `td` is a `TemporaryDirectory`.
- `self.char_data`, `self.char_id`, `self.repo_root`, `self.bounce_rules`, `self.cancel_rules`, `self.atck_gauge_tbl`,
  `self.overrides`, `self.char_catalog`: read only.
- `self.bounce_dirty`, `self.cancel_dirty`, `self.normal_whiff_dirty`, `self.dirty_src_c`, `self.edited_whiffs`: read only.
  `edited_whiffs` entries are changed in place: `w.amount` is set to `amt` and restored to `orig_amt` (5456-5458).
  The in-memory amount is restored, not saved.

## Files written, copied and restored

Temp directory: `tempfile.TemporaryDirectory(prefix="mvc2_test_")` (5400). It is created in the system temp location,
not in the scratchpad or the project.

Backups copied into `td` (`_bak`, 5403-5407, and `_bak_src`, 5431-5435):

- `dat_<name>` copy of `ports/build-dist/disc/PL{HX}_DAT.BIN` (5409). `HX = f"{self.char_id:02X}"` (5396), so the name is uppercase.
- `exe_<name>` copies of `ports/build-dist/mvc2.exe` and `ports/build-dist/mvc2dc.exe` (5438-5439), only when they exist,
  and only when `include_src_c and dirty_src_c`.
- `src_<name>` copies of each source file before it is written (only in the same branch):
  - `src/pl_bounce.c` (5443-5444), when `bounce_dirty`.
  - `src/pl_com.c` (5447-5448), when `cancel_dirty`.
  - `src/pl_act.c` (5451-5452), when `normal_whiff_dirty`.
  - `w.file_path` for each edited whiff (5455).

Game folder movelist page:

- `_ed.write_temp_ml(self.repo_root, self.char_id, self.char_data, self.char_catalog, self.bounce_rules,
  overrides=self.overrides)` (5415-5417). Path: `dist_movelist_dir(repo_root) / char_XX.ml`, that is
  `ports/build-dist/movelists/char_XX.ml`. Writes `render_temp_ml` output with `gm.write_text` (editor_data.py 470-485).
  The old bytes, or the absence of the file, are kept in `MlBackup` for `restore_ml`.
- Restore: `_ed.restore_ml(ml_backup)` (5483) writes the old bytes back or unlinks the file (editor_data.py 488-495).

Installed data written in place:

- `patch_pl_dat(dat_path, p5, p6, p7, p8)` (5426) rewrites `ports/build-dist/disc/PL{HX}_DAT.BIN`. Its atomic write is
  `pl_dat.py` 475-477 (`.BIN.tmp`, then `replace`), documented in the save doc.
- Restore: `shutil.copy2(bak_p, orig_p)` for every entry in `bak_files` (5492-5494). This includes the `dat_` copy and
  the `exe_` copies.

Source files written only when `include_src_c and dirty_src_c`:

- `save_bounce_rules` (5445) writes `src/pl_bounce.c`.
- `save_cancel_rules` (5449) writes `src/pl_com.c`.
- `save_atck_gauge_tbl` (5453) writes `src/pl_act.c`.
- `save_whiff_gauge_entry(w, amt)` (5457) writes `w.file_path`.
- Restore: each `src_` copy goes back to its original path in `finally` (5463-5467). That runs even when an exception
  is raised inside the `try`.

Build output written by `rebuild_pc_port` (5462), a `cmake --build` into `ports/build` and `cmake --install` into
`ports/build-dist` (`backup_git.py` 382-395): the temporary `mvc2dc.exe` replaces the installed one. The `exe_` backups
restore `mvc2dc.exe` and `mvc2.exe` (5492-5494). Other files that `cmake --install` writes into `ports/build-dist` are not
backed up (see open questions).

Process started:

- `subprocess.Popen([str(exe_path)], cwd=str(dist_dir))` (5534), where `exe_path = ports/build-dist/mvc2dc.exe` (5523)
  and `dist_dir = ports/build-dist` (5521). No arguments. No `creationflags`, no `startupinfo`, no `stdout` redirect.
  It is not hidden or minimized (CLAUDE.md rule, see open questions).
- The game is stopped with `terminate()` and `wait(timeout=3)` (5507-5508), inside `try: ... except Exception: pass`.
  There is no `kill()` after a failed wait.

## Checks before starting

In `test_in_game`, in order:

1. `not self.char_data`: return with no message (5503-5504).
2. `_test_proc` alive: stop it, restore, status, return (5505-5515). Stop path, no other checks.
3. `self._measure_running()`: `_error_dialog("Test in Game", "A measurement is running in the game folder. Wait for it to finish, then test.")` (5517-5519).
4. `ports/build-dist/mvc2dc.exe` missing: `messagebox.showerror` (5524-5526).

Then `_prepare_temp_test_patch(include_src_c=True)`:

5. `not self.char_data`: `"No character loaded."` (5394-5395). Unreachable from `test_in_game` (already checked in step 1).
6. `ports/build-dist/disc/PL{HX}_DAT.BIN` missing: `f"Could not find {dat_path}."` (5398-5399).

Not checked anywhere in this path: `_rebuild_running()`. A rebuild thread can run at the same time. See open questions.

## Literals to copy byte for byte

- Dialog title `Test in Game` (used with `showerror` and `_error_dialog`).
- `"A measurement is running in the game folder. Wait for it to finish, then test."`
- `f"Could not find {exe_path}.\nBuild the PC port first."` (the source holds the two-character escape `\n`)
- `"Failed to prepare temporary test build."` (fallback when `err` is empty)
- `f"Failed to launch {exe_path.name}:\n{exc}"`
- `f"Testing unsaved changes in {exe_path.name} (C files untouched; will auto-restore when game closes)."`
- `"Stopped test game and restored original files (unsaved changes remain in editor)."`
- `"Test game closed; restored original PLXX_DAT.BIN (unsaved edits kept in editor)."` (only when `restored` is true)
- `f"Could not find {dat_path}."`
- `"No character loaded."`
- `f"Test in Game: the movelist page was not updated ({type(exc).__name__}: {exc})."`
- `"Building temporary test mvc2dc.exe (bounce/whiff edits, C files will be restored)..."`
- `f"Temporary build failed:\n{msg}"`
- `f"Could not restore {ml_backup.path}: {exc}"`
- Temp directory prefix `"mvc2_test_"`; backup name tags `"dat"`, `"exe"`, `"src_"` plus the file name.
- Paths: `ports/build-dist/disc/PL{HX}_DAT.BIN`, `ports/build-dist/mvc2dc.exe`, `ports/build-dist/mvc2.exe`,
  `src/pl_bounce.c`, `src/pl_com.c`, `src/pl_act.c`, `ports/build-dist/movelists/char_XX.ml`.

Button label, `_set_test_button` (1064-1070): `"Stop Test & Restore"` while running, otherwise `"Test in Game"`.

## Tests that exercise these paths

From `tools/move_editor/test_editor.py` (names and `def` lines checked by grep in this pass; bodies not re-read unless noted):

- `test_27_measure_button_runs_on_a_worker_thread_and_refreshes` (936): `test_editor.py` line 972 calls `app.test_in_game()`.
  The test skips at 953-954 when `mvc2dc.exe` is missing. Body not re-read beyond those lines.
- `test_08_strider_moves_sync_undo_discard` (266-332): lines 322 and 326 call `_prepare_temp_test_patch(include_src_c=False)`
  and `_restore_temp_test_patch()`. Body not re-read.
- `test_30_test_in_game_shows_the_edited_page_and_restores_the_old_one` (1096): calls `_prepare_temp_test_patch` at 1124 and
  `_restore_temp_test_patch` at 1131 and 1139. Body not re-read beyond those lines.
- `test_34_test_in_game_page_shows_an_unsaved_rename_and_leaves_the_file_alone` (1146): references at 1164 and 1168.
  Body not re-read.
- `test_31_test_in_game_launches_the_dreamcast_exe` (1177): skips when `mvc2dc.exe` is missing (1184-1185); replaces
  `_prepare_temp_test_patch` with a stub (1186); patches `subprocess.Popen` (1196); calls `test_in_game` (1197); asserts
  `launched == [("mvc2dc.exe", "build-dist")]` (1198), that is the exe name and the cwd folder name.

## C library matches

- `tools/c/lib/c_data.h` 257 `c_data_compile_char_bin`, 258 `c_data_compile_frame_box_bin`,
  259 `c_data_compile_hit_box_bin`, 261 `c_data_compile_hit_data_bin`.
- `tools/c/lib/c_data.h` 267 `c_data_save_atck_gauge_tbl`, 269 `c_data_save_whiff_gauge_entry`,
  271 `c_data_save_bounce_rules`, 273 `c_data_save_cancel_rules`.
- `tools/c/lib/pl_dat.h` 123 `pl_dat_patch_pl_dat`.
- `tools/c/lib/editor_data.h` 215 `editor_data_write_temp_ml`, 206 `editor_data_backup_free`, 220 `editor_data_restore_ml`.
- `tools/c/lib/backup_git.h` 148 `backup_git_rebuild_pc_port`.
- The C editor side is a stub. `tools/c/editor/app_test_game.c` 7-9 `app_test_in_game` only sets
  `"Not built yet: Test in Game."`; `app_test_game_free` (12) is empty. `tools/c/editor/app.h` 391-394 declares both.
  `tools/c/editor/app_test_game_fields.inc` holds the fields (not read in this pass).
  `tools/c/editor/tests/test_app_vars.c` 543-544 checks the stub text.
- No C equivalent of the temp directory, the `Popen` call, `after` polling, or the modal dialogs was checked in this pass.

## Open questions

1. `test_in_game` does not check `_rebuild_running()`. A rebuild worker (`_on_rebuild_exe`) can be replacing
   `mvc2dc.exe` while the test game starts from it. Confirm whether this should be refused like the measurement check.
2. `_prepare_temp_test_patch` runs `rebuild_pc_port` on the Tk thread (5462). The window is frozen for the whole build,
   unlike `_on_rebuild_exe`, which uses a worker thread.
3. Exception handling: the writes at 5426 (`patch_pl_dat`) and 5445-5458 (the `save_*` calls) and
   `rebuild_pc_port` (5462) are not inside `try/except`. The `try` at 5441 has only `finally`. If one of them raises,
   `self._test_backup` is never set (5470 and 5474 are not reached), so `_restore_temp_test_patch` does not restore
   `PLXX_DAT.BIN` or the executables, and `td` is not cleaned up. `self._test_ml_backup` is set, so the movelist page
   is restored by the next call only. Confirm the intended behaviour and whether the exception reaches the user.
4. A second `test_in_game` after a failed prepare overwrites `self._test_ml_backup` (5415). If the first page backup was
   not restored, the original game-folder page is lost. Not checked in this pass whether that can happen.
5. The launch at 5534 has no hidden or minimized flags (`SW_SHOWMINNOACTIVE`, `CREATE_NO_WINDOW`), unlike
   `_hidden_child_kwargs` in `editor_data.py` 328-335. CLAUDE.md requires hidden or minimized launches, so the rule is
   not met here. Not changed in this pass.
6. `rebuild_pc_port` runs `cmake --install` into `ports/build-dist`, which may write files that the `_bak` copies do not
   cover. Only `mvc2.exe` and `mvc2dc.exe` are backed up (5438-5439). Not checked which other files are written.
7. `_restore_temp_test_patch` returns True whenever it restored the movelist page or a backup (5487-5488, 5500), and
   `_poll_test_proc` then shows "restored original PLXX_DAT.BIN" (5555-5556). The status text names only one file.
8. `write_temp_ml` (editor_data.py 470-485) calls `gm.write_text` without creating the output folder. Whether that
   folder always exists after `ports/build-dist` is installed was not checked in this pass.
9. `test_in_game` has no timeout around the build, and the `Popen` result is not checked beyond the exception path.
   Confirm that a game that exits at once still restores files (`_poll_test_proc` runs 250 ms later, so it does).
10. Not read in this pass: `_set_test_button` body beyond the label switch, `save_bounce_rules` and the other `c_data`
    writers (their atomicity is in the save doc), and the test bodies named above.
