# Move editor C port, stage 6 inventory: long jobs (Measure & Update Movelist, Rebuild EXE)

Read-only inventory. No code was changed, no tests were run, no program was started.

Sources: `tools/move_editor/app.py` (1064-1126 and 5091-5224), `editor_data.py` (319-431), `backup_git.py` (19, 375-395),
`tools/c/editor/app_shell.c` (259-260, 262, 474-476), and the Python tests. Line numbers were checked in this pass unless marked "not read in this pass".

## Threads, one per job

- Measure: `measure_movelist` worker thread (app.py 5119-5140), started at 5138.
  - `threading.Thread(target=work, name="measure_movelist", daemon=True)`.
  - `work()` calls `_ed.measure_and_sync(repo_root, char_id, on_line=lambda ln: q.put(("line", ln)))`
    (`editor_data.py` def 385). An exception becomes `(False, f"{type(exc).__name__}: {exc}")`.
  - Then `q.put(("done", ok, msg))`.
- Rebuild: `rebuild_exe` worker thread (app.py 5180-5205), started at 5203.
  - `threading.Thread(target=work, name="rebuild_exe", daemon=True)`.
  - `work()` calls `rebuild_pc_port(repo_root)` (`backup_git.py` def 375). An exception becomes `(False, ...)` the same way.
  - Then `q.put((ok, msg))`.
- The Tk thread never runs the job, and the worker makes no Tk call.
- `save_all` (app.py 4958) starts these jobs indirectly, from its post-save steps:
  - `_on_rebuild_exe()` when the save shows the "C Code Edited" prompt (app.py 5068).
  - `_measure_after_save` (app.py 5076), which calls `_start_measure` (app.py 5119).
- Not a thread: `test_in_game` calls `_prepare_temp_test_patch`, which calls `rebuild_pc_port` on the Tk thread.
  The window is blocked for the whole build. See the test_game doc.

## How each worker reports back

- Measure: a `queue.Queue` named `_measure_queue` (app.py 5125).
  - `_poll_measure` (app.py 5142-5161) runs every 200 ms (`root.after(200, ...)`), drains with `get_nowait()`, and
    keeps the last `"line"` text, trimmed to 140 characters.
  - On `"done"`, it calls `_finish_measure(ok, msg)` (app.py 5163-5173).
- Rebuild: a `queue.Queue` named `_rebuild_queue` (app.py 5189).
  - `_poll_rebuild` (app.py 5207-5223) runs every 250 ms and calls `get_nowait()`. Only a single `(ok, msg)` tuple
    is put, so there is no progress line.

## Subprocesses

### Measure (editor_data.py)

Every child is started through `_run_streaming` (editor_data.py def 338-375).

- Environment: `SDL_WINDOW_ACTIVATE_WHEN_SHOWN="0"`, `PYTHONUNBUFFERED="1"`, `PYTHONIOENCODING="utf-8"`.
- Call: `Popen(cmd, cwd=..., env=..., stdin=DEVNULL, stdout=PIPE, stderr=STDOUT, **hidden)`.
- `hidden` comes from `_hidden_child_kwargs` (editor_data.py 328-335). On Windows it builds a `STARTUPINFO` with
  `STARTF_USESHOWWINDOW` and `wShowWindow = 7` (SW_SHOWMINNOACTIVE), plus `creationflags = CREATE_NO_WINDOW`.
- A `threading.Timer(timeout, kill)` kills the child. The default timeout is 900 s (`measure_and_sync` argument).
  `kill` sets an event and calls `proc.kill()`.
- Return value: `(-1 if timed out else returncode, lines)`.
- Tools come from `_tool_argv` (editor_data.py 378-382), which returns `tools/c/build/<name>.exe` or `None`.

1. `gen_movelists.exe` (`tools/c/build/gen_movelists.exe`)
   - Args: `gen + ["--repo-root", str(root), "--out-root", str(root)]` (editor_data.py 405).
   - The base `gen` list is referenced at editor_data.py 400 and 405 (verified); its contents were not re-read in this pass.
   - cwd: repo root (`root`) (verified).
   - Non-zero exit: `f"gen_movelists.exe failed (exit code {rc}): {last line}"`, returned as `(False, msg)` (message tail at editor_data.py 407, verified).
2. `measure_movelists.exe` (`tools/c/build/measure_movelists.exe`)
   - Args: `measure + ["--chars", f"{char_id:02x}", "--repo-root", str(root)]` (editor_data.py 408).
   - The base `measure` list is referenced at editor_data.py 408 (verified); its contents were not re-read in this pass.
   - cwd: repo root (verified).
   - The summary line is the last line starting with `measured `. Lines starting with `PROBLEM ` are collected.
   - Exit code not in (0, 1): `f"measure_movelists.exe failed (exit code {rc}): ..."`. The tail is at editor_data.py 412 (verified;
     it applies `rstrip(": ")`).
   - Exit 0 or 1 continues to the copy step. Exit 1 is taken as "some problems were reported".
   - The game itself is started by `measure_movelists.exe`, not by Python here. Its arguments are not in this code.
3. Copy step (not a process)
   - Source: `ports/port/dist/movelists/char_XX.ml`. If it is missing: `f"{src} was not generated"`.
   - `copyfile` to `dist_movelist_dir` (editor_data.py 319-321; the `ports/build-dist/movelists` value is built from `_DIST`, not read in this pass) (line 418).
   - `_measured_cache` entry is removed (line 419).
   - Message: `f"{summary}; {src.name} copied to {dst_dir}"`. Problems: `msg + "; " + joined`, and the result is `False`.

### Rebuild (backup_git.py rebuild_pc_port, def 375-395)

- `PATH` is prefixed with `r"C:\msys64\mingw32\bin;"` (line 380).
- 1. `subprocess.run(["cmake", "--build", str(build_dir)], capture_output=True, text=True, encoding="utf-8",
     errors="replace", creationflags=_WIN_FLAGS)` (lines 382-390). `build_dir` is `ports/build`.
   - Failure: `"cmake --build failed:\n" + output`.
   - No `cwd` argument was seen in lines 382-390.
   - No `timeout` argument was seen in lines 382-390.
- 2. `subprocess.run(["cmake", "--install", str(build_dir), "--prefix", str(dist_dir)], ...)` (lines 394-395).
  `dist_dir` is `ports/build-dist`.
- `_WIN_FLAGS` is `CREATE_NO_WINDOW` on win32, else 0 (backup_git.py line 19).
- No `STARTUPINFO` and no `SW_SHOWMINNOACTIVE` in this function. `CREATE_NO_WINDOW` is one of the two options that
  CLAUDE.md lists (`CreateNoWindow = true`), so the rule is met.

## Buttons, menus and progress bar

Measure:

- Toolbar button `btn_measure` (`_set_measure_state`, app.py 1072-1075). While busy it is disabled and reads
  "Measuring..."; otherwise it reads "Measure & Update Movelist".
- Build menu entry `measure` (app_shell.c 262, `mcmd_later "measure" "Measure & Update Movelist"`) is enabled with
  `_menu_state("measure", not busy)`.
- Progress bar (`_progress`, app.py 1077-1089): busy sets `_bg_t0 = time.monotonic()`, packs `progress_bar` if not
  already packed (pack order relative to `_status_lbl` not read in this pass), and calls `bar.start(18)`. Idle calls `bar.stop()` and `pack_forget()`.
- Status line while running: every 200 ms, `f"Measuring pl{id:02x} ({elapsed}): {last or 'starting...'}"`.
  `elapsed` is `_elapsed()` (app.py 1091-1093), formatted `m:ss`.

Rebuild:

- The Build menu entry `rebuild` is disabled with `_menu_state("rebuild", False)` (app.py 5200) and enabled again in
  `_poll_rebuild` (app.py 5215). The toolbar button for it was not read in this pass.
- Progress bar: `_progress(True)` on start, `_progress(False)` on result (app.py 5201 and 5216).
- Status line: "Rebuilding mvc2dc.exe (0:00)..." at start, then `f"Rebuilding mvc2dc.exe ({elapsed})..."` every 250 ms.

## Guards that run before a job starts

`measure_movelist` (app.py 5096-5117), in order. Each is a Tk call:

1. `not char_data`: return with no message.
2. `_measure_running()`: `set_status("A measurement is already running.")`.
3. `_rebuild_running()`: `_error_dialog("Measure & Update Movelist", "A rebuild is replacing mvc2dc.exe. Wait for it to finish, then measure.")`.
4. Test game alive (`_test_proc.poll() is None`):
   `_error_dialog("Measure & Update Movelist", "Close the test game first: the measurement starts the game from the same folder.")`.
5. `ports/build-dist/mvc2dc.exe` missing:
   `_error_dialog("Measure & Update Movelist", "Could not find ports/build-dist/mvc2dc.exe.\nBuild and install the PC port first.")`.
6. `dirty_data` and not
   `_confirm("Unsaved changes", "The measurement uses the installed PLXX_DAT.BIN, which does not have your unsaved edits.\n\n"
   "Save first (turn on 'Update movelist (.ml) on Save' to measure after saving). Measure the installed data anyway?")`.
   If the user answers No, return.

`_on_rebuild_exe` (app.py 5180-5188), in order:

1. `_measure_running()`: `_error_dialog("Rebuild EXE", "A measurement is using mvc2dc.exe. Wait for it to finish, then rebuild.")`.
2. `_rebuild_running()`: `set_status("A rebuild is already running.")`.
- No test-game check (see open questions).

`_start_measure` (app.py 5119-5140) returns early if `_measure_running()`.

## Results shown to the user

Measure, `_finish_measure` (app.py 5163-5173):

- Sets `_measure_pending = False` and `_set_measure_state(False)`.
- Status: `f"pl{cid:02x} movelist {'updated' if ok else 'NOT updated'}: {msg}"`.
- If `cid == char_id and char_data`: `_flush_live_readout()` (the readout helper was not read in this pass).
- Success: `messagebox.showinfo("Measure & Update Movelist", f"pl{cid:02x}: {msg}")`.
- Failure: `_error_dialog("Measure & Update Movelist", f"pl{cid:02x}: {msg}")`.

Rebuild, `_poll_rebuild` (app.py 5207-5223):

- Clears `_rebuild_pending`, re-enables the menu, and calls `_progress(False)`.
- Success: `dirty_src_c = False`, `set_status(msg)`, `messagebox.showinfo("Build Complete", msg)`.
- Failure: `set_status("Build failed (see error dialog).")`, `messagebox.showerror("Build Failed", msg)`.

## Cancellation

- Measure: no cancel control. The only stop is the 900 s timeout (`Timer` in `_run_streaming`), which kills the child.
- Rebuild: no cancel control, and no timeout was seen in `rebuild_pc_port` (lines 382-395).
- The test game has its own stop button ("Stop Test & Restore"), but that is not part of these jobs.

## Closing the editor while a job runs

`_on_close` (app.py 5562-5594) asks for confirmation in two cases, then continues regardless of the answer
(the text is in the save doc):

- Measurement running: "Measurement running" / "... Close anyway?"
- Rebuild running: "Rebuild running" / "... Close anyway?"

Both threads are `daemon=True`, so they end with the process. Neither job has a stop path, and neither child process
is killed explicitly. What happens to a child started with `Popen` or `subprocess.run` when the editor exits was not
checked in this pass.

## Literals to copy byte for byte

- `"A measurement is already running."`
- `"A rebuild is replacing mvc2dc.exe. Wait for it to finish, then measure."`
- `"Close the test game first: the measurement starts the game from the same folder."`
- `"Could not find ports/build-dist/mvc2dc.exe.\nBuild and install the PC port first."`
- `"Unsaved changes"` and the text in guard 6 above
- `f"Measuring pl{char_id:02x} in the game (takes minutes; the game window stays minimized)..."`
- `f"Measuring pl{self._measure_char:02x} ({self._elapsed()}): {getattr(self, '_measure_last', 'starting...')}"`
- `f"pl{cid:02x} movelist {'updated' if ok else 'NOT updated'}: {msg}"`
- `"Measure & Update Movelist"` (dialog title), `f"pl{cid:02x}: {msg}"`
- `"Rebuild EXE"` (dialog title), `"A measurement is using mvc2dc.exe. Wait for it to finish, then rebuild."`
- `"A rebuild is already running."`
- `"Rebuilding mvc2dc.exe (0:00)..."`, `f"Rebuilding mvc2dc.exe ({self._elapsed()})..."`
- `"Build failed (see error dialog)."`
- `"Build Complete"`, `"Build Failed"` (dialog titles)
- `"cmake --build failed:\n"` (backup_git.py)
- `f"{exe} is missing: build tools/c (cmake --build tools/c/build)"` (editor_data.py, not re-read in this pass)
- `f"gen_movelists.exe failed (exit code {rc}): ..."`, `f"measure_movelists.exe failed (exit code {rc}): ..."`
  (the tails are at editor_data.py 407 and 412, verified)
- `f"{src} was not generated"`, `f"{summary}; {src.name} copied to {dst_dir}"`
- Menu text in `tools/c/editor/app_shell.c`: line 262 (`"Measure & Update Movelist"`), and the progress-bar tooltip at
  lines 474-476 (the text beginning "A long command (Rebuild EXE, Measure & Update Movelist) is running in the background; ...";
  its tail was not read in this pass).

## Tests that exercise these paths

- `test_editor.py` test_27 (line 936): calls `measure_movelist` at 963 (not re-read in this pass). It calls `test_in_game`
  at 972 (verified). Whether it asserts that `save_all` (971), `test_in_game` (972) and `_on_rebuild_exe` (973) are refused
  while a measurement runs was not read in this pass.
- `test_editor.py` test_27b (line 989). Body not read in this pass beyond the name.
- `test_editor.py` test_28 (line 1024): start line verified; body not read in this pass.
- `test_editor.py` test_29 (line 1068): start line verified; body not read in this pass, so the `_measure_after_save` check
  (1079-1090) and the `_start_measure` replacement are not confirmed.
- `test_keyboard2.py` (grep this pass): patches `move_editor.app.rebuild_pc_port` at 881, 909, 927, 939 and 947; bodies not read
  in this pass.

## C library matches

- `editor_data.h` 178 `editor_data_dist_movelist_dir`, 192 `editor_data_run_streaming`,
  196 `editor_data_measure_and_sync`.
- `backup_git.h` 148 `backup_git_rebuild_pc_port`.
- No C equivalent was found for the threads, the queues, the polling, or the Tk dialogs. The C threading model was not
  read in this pass.

## Open questions

1. `_on_rebuild_exe` does not check for a running test game, but `measure_movelist` does (guard 4). Replacing
   `mvc2dc.exe` while the game is running may fail during install. Confirm whether the rebuild should be refused too.
2. `_measure_after_save` (save doc, step 9) calls `_start_measure` directly. It skips guards 4 and 5 of
   `measure_movelist`. Confirm whether that is intended.
3. Neither the rebuild nor the measurement has a timeout that the user can see. Only the measurement has the 900 s
   kill. Should the rebuild get one?
4. Neither job can be cancelled from the UI. The C port needs a decision on whether a child process started by the
   measurement (the game) must be killed when the editor closes.
5. The measurement's game process is started by `measure_movelists.exe`, not by Python. Whether it inherits
   `SW_SHOWMINNOACTIVE` or `CREATE_NO_WINDOW` from the parent's `STARTUPINFO` was not checked in this pass.
6. `measure_movelists.exe` exit code 1 is treated as success with problems. Confirm that this matches the tool's own
   meaning of exit 1.
7. Not read in this pass: the argument lists at editor_data.py 400 and 408 beyond the names used, the `_DIST` value, the literal
   texts at lines 168-169, `_flush_live_readout`, `_menu_state`, the rebuild's toolbar button, the bodies of test_27b,
   test_28 and test_29, and the C thread and polling model.
