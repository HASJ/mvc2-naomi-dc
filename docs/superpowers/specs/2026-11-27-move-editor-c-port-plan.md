# The move editor in C: plan of the whole port, and the handoff

**Status (2026-11-27): approved by the user (`mv-8mk.1.2`); Stage 1 (`mv-8mk.1.1`) and Stage 2 (`mv-8mk.1.12`) accepted; Stage 2 findings recorded and Stage 3 planned (`mv-8mk.1.13`).** Markers: `[]` to do, `[/]` in progress, `[-]` deferred, `[x]` done.

## Context

Roadmap v0.6.50: the move editor is rewritten in C, with the rest of the Python tools, so that no Python is needed to tune moves and the frame-data calculator no longer exists twice. The design is approved (`docs/superpowers/specs/2026-11-26-move-editor-c-design.md`): Tk 8.6 through its C interface, one C module per Python module, same window, same bytes written.

Stage 1 is committed (head `e4a6101`, `v0.6.24.58.0`, nothing pushed): the Tk bridge, `theme`, `session`, `keymap`, the shell and the program `tools/c/build/move_editor.exe`. The library under the window (`tools/c/lib`: the data readers and writers, the catalog, the tree builder, the page pipeline, backups, git, processes) is in C already; every name `app.py` imports has its C function.

What is left is window code: the six small widgets (1,771 lines of Python), `char_panel.py` (461) and about 5,100 lines of `app.py` (of 5,718). Stage 2 has a detailed plan as a draft. This plan fixes the rest: the stages up to the deletion of the Python, the rules they share, and what is yours to decide. This session's context is nearly spent, so the work itself goes to a new session through a handoff.

## What your approval decides

1. **Stage 2 starts without waiting for your look at the shell.** What a look of yours finds, at any time, becomes a correction task that is done before the next stage begins. (The stage-2 draft says "nothing starts before the look"; that line goes.)
2. **This approval covers the stage plans.** The supervisor writes each stage's detailed plan (exact C interfaces, from an inventory of the Python) and starts it without asking again. You are asked only for: your check of the finished editor (stage 7), the go for the switch and the deletions (stage 8), any run of a Python test, of the game or of the port's self-checks, and anything that would touch your own files.
3. **One-off Python scripts that only print** (as for `theme` and `session`) are allowed for the comparisons named below: tooltip texts, tree matching, and the files a save writes (stage 6). No Python test is run.
4. **The supervisor's captures on real characters** use a throwaway folder that links the repo's `src`, `data` and `include` and has its own state file. No agent ever writes `tools/move_editor/editor_state.json`.
5. **Versions:** one commit per task (`minor`; corrections `fix`). The commit that makes the C editor the editor (stage 8) bumps `major`.

## The stages

| Stage | What it adds | Python it ports | State |
|---|---|---|---|
| 1 | bridge, theme, session, keymap, shell, program | 1,200 lines | [x] committed; your look is open and blocks nothing |
| 2 | the six small widgets | 1,771 | [x] complete and accepted (`mv-8mk.1.12`); findings in `docs/superpowers/specs/2026-11-26-move-editor-c-design.md` |
| 3 | a character loads: the model, navigation, the tree, the keys, undo | `app.py`, about 1,780 | [] inventory `docs/superpowers/specs/2026-11-27-move-editor-c-stage3-inventory.md`, plan `docs/superpowers/plans/2026-11-27-move-editor-c-stage3.md` (`mv-8mk.1.14`) |
| 4 | the Move workspace: canvas, boxes, dock, inspector | `app.py` about 2,080, `key_actions.py` 144 | [] |
| 5 | the Character, Assists, Movelist and Gauge workspaces | `char_panel.py` 461, `app.py` about 640 | [] |
| 6 | saving and the long jobs: save, measure, rebuild, backups, git, test in game | `app.py` about 700 | [] |
| 7 | the second launcher, the list of ported cases, your check | none | [] |
| 8 | the switch, the deletions, the last Python tools of this fork, the docs | none | [] waits for your go |
| 9 | correctness hardening, recovery, and release review | none | [] authorized 2026-11-29; `mvc2-naomi-dc-5hr.10` |

A stage begins only when the one before it is committed and its corrections are done. No later task is brought forward to keep a free worker busy.

## Rules for every stage

These hold beside the global constraints of the stage-2 plan (C11, 0 warnings, no Tcl script text in C, literals copied from the Python, a widget owns its struct, no test shows a window or opens a message box, tests write only under `test_tmp()`).

**Files.** `app.py` becomes one C file per section, in `tools/c/editor/`, each with its suite `tests/test_<name>.c`:

| C file | `app.py` lines | Stage |
|---|---|---|
| `app_shell.c` (exists) | 138-160, 911-1235 (the shell's parts), 5558-5718 | 1 |
| `app_fields.c` | 193-306 (`_parse_int`, `_parse_float`, `_ChoiceModel`, `ScrollableFrame`), 822-906 (`_wire_field`) | 3 |
| `app_vars.c` | 335-467 (the state of `__init__`), 472-623 (`_init_vars`, the 160 variables) | 3 |
| `app_nav.c` | 2287-2715, 2854-2922 (loading and navigation) | 3 |
| `app_undo.c` | 307-331 (`_EditorSnapshot`), 2105-2282 | 3 |
| `app_tree.c` | 1236-1323 (panes, sashes, tree foot), 2024-2104 (the move tree) | 3 |
| `app_keys.c` | 632-820 (the key dispatcher, the panes, `_step_state`) | 3 |
| `app_canvas.c` | 1324-1385, 3388-3769 (drawing, the mouse on the boxes) | 4 |
| `app_boxes.c` | 1386-1453, 3774-3963 (the hitbox editor and its slot controls) | 4 |
| `app_dock.c` | 1751-1883, 2716-2853, 2927-3383 (player, timelines, frame fields, live readout) | 4 |
| `app_inspector.c`, `app_hit_data.c`, `app_cancel.c` | 1454-1750, 3968-4250, 4251-4456 | 4 |
| `char_panel.c` | `char_panel.py` whole, 1884-1899 | 5 |
| `app_assists.c` | 1900-1919, 4471-4763 | 5 |
| `app_movelist.c`, `app_gauge.c` | 1920-2019, 4768-4935 | 5 |
| `app_save.c` | 4465-4470, 4936-5086, the unsaved prompts of 2287 and 5562 | 6 |
| `app_jobs.c`, `app_test_game.c` | 1064-1126, 5091-5224, 5392-5557 | 6 |
| `app_dialogs.c` | 5225-5391 (the backup and git windows) | 6 |

A function that only draws on a widget of a later stage goes with that stage; the stage's inventory settles each such case.

**One struct, written by many.** `App` stays one flat struct. A field carries the Python attribute's name without its leading underscore (`self._drag_mode` is `app->drag_mode`, `self.var_hd_damage` is `app->var_hd_damage`), so a search finds both sides. Each section declares its fields in its own `app_<name>_fields.inc`, which `app.h` includes inside the struct. A method `_foo` or `foo` of `MoveEditorApp` is `app_foo(App *app, ...)`; one called from another section is declared in `app.h`, the others are `static`. Lists and maps use `VEC`, `StrList` and `StrMap` of `lib/util.h`.

**The program links at every commit.** The first `app` task of stage 3 writes `app.h` with every cross-section prototype and one stub file per later section (each function does nothing, or sets "Not built yet"). A later task replaces its own files only. After that task only the supervisor edits `app.h`.

**What the bridge and the library still lack**, each added in the stage that first needs it, as that stage's first task:

- stage 2: a command callback that receives words, `after idle`, dropping a variable, a destroy callback (in the draft);
- stage 3: message boxes behind a function the tests replace (a test answers, no box opens); copies of the character data for the undo snapshot (the Python uses `copy.deepcopy`; `lib/c_data` has only `c_data_clone_frame_box`);
- stage 4: a photo image from PNG bytes (`pl_dat_render_sprite` and `pl_dat_rgba_to_png_bytes` exist);
- stage 6: `util_die_hook` is one pointer for the whole process (`lib/util.c:14`), and the bridge points it at the window's recovery point. A die on the measuring or rebuilding thread would jump into the window's stack. Before any job runs on a second thread the hook becomes per thread, with a test.

**Tests.** By behaviour, as ruled: each thing the user can do, and what they then see or get written, has one check. From stage 3 on a suite may load a real character, read only, as the page suites do. It compares the window with what the library returns for that character, never with written-down values, and it writes only to copies under `test_tmp()`. The long jobs run fakes: `editor_data_set_tool_argv` exists for the measuring, the rebuild takes a stand-in program, and no test starts the game.

**Review focus for the whole port** (each stage plan gives each line its test):

1. A handler dies half way (a reader fails after part of the model changed): the window stays open and the model is whole, or undo restores it.
2. Anything on the second thread that reaches Tk or the window's recovery point.
3. Panels that are destroyed and built again on every character (assists, character properties): no handler of the old panel runs, and names do not pile up (measured in stage 2, Task 1).
4. Numbers as the Python reads and writes them: `int(text, 0)`, `float`, `:g`, rounding in the readouts (`lib/pyfloat`), and text that is not ASCII.
5. A save that fails between two files, and the unsaved prompt on closing and on changing character.

## How a stage runs

- [] Nozzle writes the stage's inventory (read only): every method of the stage's line ranges with its callers, its Tk calls, its event fields, the state it touches, and the Python test cases that exercise it. It is kept in `docs/superpowers/specs/`, not in the scratchpad.
- [] The supervisor writes the stage plan in `docs/superpowers/plans/` from it: exact C interfaces per task, the cases, the writers. Bridge and library additions are its first tasks.
- [] Tasks go to Axle, Plug and Abacus, one writer per file set, each building in its own folder outside the repo. Tasks that share no file run at the same time.
- [] Ohm reads each code delivery once; the supervisor decides what is corrected; the writer corrects it.
- [] The supervisor checks a clean copy of HEAD with the delivery (0 warnings, the task's suites once, 0 failures), commits it (version bump, tag), and keeps the plan's markers current.
- [] At the stage's end the supervisor builds `tools/c/build`, runs `move_editor_tests` once, captures the window in light and dark, reads the captures, and writes what was found into the design's "Risks".

## The stages in detail

### Stage 2: the small widgets

As drafted (seven tasks): bridge additions (Axle); `tooltip` (Plug), `fold_group` and `col_flow` (Abacus), `movelist_table` (Axle) at the same time; `move_tree_view` (Plug); `key_actions` first part and the shell's tooltips and key sheet (Axle); build, run, captures. The widgets plan records the approval and links to the repository copy of inventory N-4.

- [x] Committed 2026-11-27, one commit per task: `9b1c795` bridge, `d19d3f1` tooltip, `efef950` fold_group and col_flow, `b2ae9f7` movelist_table, `42c26f7` move_tree_view, `c775855` key_actions and the shell's tooltips and key sheet (`v0.6.24.59.0` to `v0.6.24.64.0`).

### Stage 3: a character loads

After it: the editor opens on a character; the character, palette and form boxes work; the tree lists the moves and a pick selects the state; Find, Go to, the tree keys and every key of the key table dispatch; undo and redo work on the model; the status bar shows what is unsaved. Centre, inspector and dock are still empty panes.

- [x] 3.1 Bridge: message boxes (Axle). 3.2 Library: copies for the snapshot (Abacus). 3.3 `app_fields` (Plug). These three at the same time. Committed 2026-11-27: 3.1 with stage 2's bridge task in `9b1c795` (`v0.6.24.59.0`), 3.2 in `e601d78` (`v0.6.24.65.0`), 3.3 in `d2e2bd7` (`v0.6.24.66.0`).
- [x] 3.4 The frame of the app: `app.h`, the `.inc` files, `app_vars.c`, the stub files (Axle, after 3.1). Commit `6b2bbc3`.
- [x] 3.5 `app_nav.c`. Commit `4eca4ab`.
- [x] 3.6 `app_undo.c`. Commit `8768960`.
- [x] 3.7 `app_tree.c` and `app_keys.c` with the remembered tree search and sashes, after 3.4. Commit `10ff410`.
- [x] 3.8 Build, run, captures on a real character. (2026-11-28 at `10ff410`: 0 warnings; `tools_c_tests` 81,100 checks and `move_editor_tests` 4,048 checks, 0 failures; captures of Ryu and Sakura, light and dark.)

Python cases come from `test_layout_shell.py`, `test_keyboard2.py` (key table), `test_editor.py` and `test_catalog_forms.py` (navigation).

### Stage 4: the Move workspace

After it: sprite and boxes are drawn, boxes move and resize with the mouse and the keys, the animation plays, both timelines work, and frame fields, hit data, bounce, whiff and cancels are edited in memory with undo. Save still says "Not built yet".

- [] 4.1 Bridge: photo images (Axle).
- [] 4.2 Canvas track (Axle): `app_canvas.c`, then `app_boxes.c` and the box, layer and zoom keys of `key_actions.py` (245-388).
- [] 4.3 Dock track (Plug): `app_dock.c` with the folded groups (5672-5686).
- [] 4.4 Inspector track (Abacus): `app_inspector.c`, `app_hit_data.c`, `app_cancel.c`, the inspector keys (59-75).
- [] 4.5 Build, run, captures. The three tracks run at the same time after 4.1.

### Stage 5: the other four workspaces

- [] 5.1 `char_panel.c` (Abacus; cases of `test_char_workspace.py`). 5.2 `app_assists.c` (Plug). 5.3 `app_movelist.c` and `app_gauge.c` (Axle). At the same time.
- [] 5.4 Build, run, captures of each workspace.

### Stage 6: saving and the long jobs

- [x] 6.1 `util_die_hook` per thread, with its test in `tools_c_tests` (Abacus). First, alone. Found written in the working tree; committed 2026-11-27 in `65d4e77` (`v0.6.24.65.1`).
- [x] 6.2 `app_save.c` and the unsaved prompts (Axle). 6.3 `app_jobs.c` and `app_test_game.c` (Plug). 6.4 `app_dialogs.c` (Abacus). At the same time.
- [x] 6.5 The write comparison, once: one scripted list of edits (frame fields, a box, hit data, a cancel rule, a bounce rule, a whiff value, an assist, a timer, a character property, an override) on copies of real characters, saved through the Python editor (a print script on a withdrawn window, Nozzle) and through the C editor. `PL??_DAT.BIN`, the files under `src/`, `move_overrides/char_XX.json`, the `.ml` page and the backup's files are equal byte for byte, or the difference is a bug.
- [x] 6.6 Build, run, captures. Closed 2026-11-28 on `c3e770c` (`v0.6.24.87.12`): `move_editor_tests` 31 suites, 20834 checks, 0 failures; `tools_c_tests` 58 suites, 81094 checks, 0 failures.

### Stage 7: both editors side by side

- [x] 7.1 `move_editor_c.bat` starts `tools\c\build\move_editor.exe --repo` and says how to build it when it is missing.
- [x] 7.2 A check walks every menu entry and toolbar button: none answers "Not built yet".
- [x] 7.3 Nozzle lists every case of the Python test files that build a window, each with its C check or the reason it has none: `tools/c/editor/tests/ported_cases.md`. A behaviour with neither gets its check.
- [x] 7.4 One full run of `tools_c_tests` and `move_editor_tests` on the committed head. Passed on `3058606`: 92 suites, 102264 checks, zero failures.
- [x] 7.5 **Your check** on real work, with both launchers. What you find is corrected before stage 8. Accepted by the user on 2026-11-28 after the Legion fixes through `fae3bf8`.

### Stage 8: the switch (on your go)

Authorized by the user on 2026-11-28 after accepting Stage 7.

- [x] 8.1 `move_editor.bat` starts the C editor; `move_editor_c.bat` goes. Isolated launcher and light/dark smoke checks passed.
- [x] 8.2 Deleted: `tools/move_editor/*.py` with their tests, `tools/gen_movelists.py`, `tools/sel_move_names.py`, `tools/test_movelists.py`, and the comparison programs (`tools/c/cmd/*_dump.c`, `lib/dump*`, their targets). Kept in `tools/move_editor/`: `move_overrides/` and the state file. Dependency audit preserved 19 comparison helper files under `tools/c/tests/fixtures/`; nine affected C suites passed 10355 checks without failures.
- [x] 8.3 `ports/CMakeLists.txt` runs the C `gen_unifont` and `gen_patch_api` once their outputs equal the Python's byte for byte; all five outputs matched. Native Windows build and installation into `ports/build-dist/` passed, and the two scripts were deleted. All 27 clean port build warnings were reproduced on unchanged baseline code. Full cross-platform builds remain unverified; Windows cross packaging has a pre-existing limitation. No game run.
- [x] 8.4 `ports/tools/make_filter_sheet.py` (216 lines) becomes `tools/c/cmd/make_filter_sheet.c`, and `ports/tools/graphics_test.ps1` calls it. Twelve focused checks passed.
- [x] 8.5 The docs say what the code does: `tools/c/README.md`, `ports/README.md`, `docs/HOW_THE_GAME_WORKS.md`, `.agent/knowledge.json`, and current graphics/font references. The roadmap documents are yours.

Implementation committed and tagged at `272a326` (`v0.6.25.0.0`), installed, and all five child issues closed. The initial isolated tools run (59 suites, 81173 checks) found 17 failures concentrated in Strider source/DAT and generated outputs; the corrected isolated fixture subsequently passed 81174 checks, and the editor passed 21679 checks. The separate Strider edits and their regenerated outputs landed in `f2fc82f` and `bd3db74` before the migration commit. Stage 8 was reconciled and closed during Stage 9: a fresh native PC port build and install from the exact `272a326` Git archive passed (1138 steps, 59 installed movelists, the same 27 pre-existing port warnings, identical Unifont output). Evidence: `.git/stage9-audit/stage8-head-port-*.log` and `.git/worktree-cleanup-20261128/`. No game was started.

Python that stays, as the design says: what came with the decompilation and the ports (`tools/chrpack.py`, `tools/mvc2rom.py`, `ports/port/tools/fmac.py`, `gen_host.py`, `hostdiff.py`, the `psp_*` scripts, `ports/tools/fcreplay`, `hunt`, `sndtrace.py`).

### Stage 9: correctness hardening and independent release review

Ordered by the user on 2026-11-29 following the review of `272a326` (`v0.6.25.0.0`). Tracking parent: `mvc2-naomi-dc-5hr.10` (the `.9` ID is already occupied by the earlier failed-restore bug). The feature branch stays separate; `main` was restored to `7d171a4`. Preserve all worktrees, user edits, overrides and state. No fast-forward, push or worktree cleanup without a separate explicit user go. This stage intentionally fixes incorrect Python-parity behavior rather than preserving it.

The previous Stage 8 regression evidence is preserved under `.git/worktree-cleanup-20261128/`: tools 59 suites / 81,174 checks, editor 33 suites / 21,679 checks, zero failures, with corrected Strider fixture for the tools rerun; isolated launcher light/dark smoke passed. This is prior evidence, not a new Stage 9 run. The Stage 8 tracking gate was reconciled with the exact committed archive as described above. Stage 9 evidence is separate, under `.git/stage9-audit/`.

- [x] **9.1 Transactional Save and close safety** (`mvc2-naomi-dc-5hr.10.1`, P0). `app_save.c:310-578`, source writers and stage replay: prevalidate; make backups durable before writes; use atomic replacement and recoverable multi-file transactions, including missing originals. Do not advance the baseline, display success, or close after refusal or partial failure. Fault-inject at every save boundary and replace the test that expects close after failed Save.
- [x] **9.2 Serialize mutating jobs and restore** (`mvc2-naomi-dc-5hr.10.2`, P0). `app_save.c:508`, `app_jobs.c:404,512,586`, `app_test_game.c:629`, `app_dialogs.c:241`: exclude conflicting Save, Test, Rebuild, Measure and Restore operations, including pending restores, automatic measurement, shutdown/reentrancy and multiple editor instances on one repository. Fake-process tests must prove that a test cannot undo a later save and a build cannot race source changes.
- [x] **9.3 Durable temporary test rollback** (`mvc2-naomi-dc-5hr.10.3`, P0). `app_test_game.c:224-250,395-495,502-561`, `editor_data.c:778-845`: keep original DAT, EXE, source and movelist bytes or durable recovery journal before mutation; never delete the last original on an exception. Recover after build/source restore/page write failure and interruption/restart. Fault injection and recovery tests; reconcile existing bead `mvc2-naomi-dc-5hr.9` rather than duplicate its failed-restore scope.
- [x] **9.4 Undo and dirty/rebuild state accounting** (`mvc2-naomi-dc-5hr.10.4`, P0). `app_undo.c:228-232,320-459`, `app_save.c:465-472`, `app_nav.c:304-395`, `app_jobs.c:574-577`: derive dirty state from last successful baseline, distinguish unsaved data from saved sources needing rebuild, track build input generation, preserve pending state across navigation. Backup Restore must not silently discard unsaved edits. Test edit/save/undo/redo/switch/rebuild/restore and stale completion sequences.
- [x] **9.5 Atomic field validation** (`mvc2-naomi-dc-5hr.10.5`, P0). `app_hit_data.c:307-405`, `app_dock.c:1233-1282`, `app_boxes.c:534-662`, `app_fields.c`: validate all fields and bounds before mutating/cloning, reject invalid input without partial writes or misleading clean state. Valid changes are one undoable operation; replace the test that explicitly expects a half-applied frame edit.
- [x] **9.6 Correct launcher targeting and knockdown presets** (`mvc2-naomi-dc-5hr.10.6`, P1). Invalid explicit `--repo` must fail closed; distinguish omitted `--char` from explicit `0x00`; Hard Knockdown must select reaction 21 rather than 2. `main.c:90`, `app_shell.c:1113-1131,1216-1217`, `app_hit_data.c:424-428`. Test actual CLI and all presets on hidden scratch fixtures.
- [x] **9.7 Git versioning contract** (`mvc2-naomi-dc-5hr.10.7`, P1). `app_dialogs.c:400`, `backup_git_git.c:381-462`: follow `AGENTS.md` and `mod_version` for version bump, VERSION, subject and tag, preserving unrelated staged changes; handle tag collision and errors without force, rewriting or pushing. Test in disposable repositories only.
- [x] **9.8 Independent review and memory-safety audit** (`mvc2-naomi-dc-5hr.10.8`, P1). Finish manual review of remaining UI/Tk lifecycle, binary parsing, source patching, calculations, caches and process paths; triage Cppcheck with the actual 32-bit MinGW configuration and noreturn handling. Use sanitizers or appropriate Windows memory diagnostics where available, document limitations and track any new blockers. Prior independent worker dispatch failed with `WORKTREE_STORAGE_UNAVAILABLE`; resolve approved parent root or isolation settings before claiming independent review.
- [] **9.9 Final regression and integration gate** (`mvc2-naomi-dc-5hr.10.9`, P0). Blocks on all eight corrections/review tasks, the earlier failed-restore bead and Stage 8 gate. Build the final committed feature head with native toolchain, run both full C suites using matching isolated source/generated/DAT fixtures, verify hidden launcher and light/dark captures, and record hashes, commands, exit codes, suite totals, fault tests and outstanding limits. No weakening tests or changing generated files to hide failures. No game or port self-check without explicit permission. Deliver the evidence and wait for separate integration approval; do not merge as part of this task.

Work may be parallelized where file ownership and shared test scratch directories do not conflict. Coordinate the persistence, recovery and job-state interfaces before overlapping edits. Use the existing C-only, no-visible-window, versioning and user-file protections. New features are outside Stage 9.

## Not in this plan

No redesign of the window and no new feature; no speed work (v0.6.70); no Tk 9 build; Abyss (`18`, `19`, `1a`) is skipped wherever it alone fails; the open mismatch rows of the movelists.

## Verification

- Every task: a clean copy of HEAD with the delivery builds with 0 warnings, and its suites run once with 0 failures, no window and no message box.
- Every stage: `cmake --build tools/c/build` (`C:\msys64\mingw32\bin` first on the PATH), `tools/c/build/move_editor_tests.exe` once, a hidden start that stays up, captures in light and dark read by the supervisor.
- Stage 6: the write comparison gives equal files.
- Stage 7: no "Not built yet" is left; the full run has 0 failures; your check.
- Stage 8: `git ls-files '*.py'` lists only the scripts that stay; the generated `unifont` and patch-API files are equal before the CMake change; the port builds and is installed.

## After approval, in this session (no code)

- [x] This plan is saved, on the user's word of 2026-11-27, as `docs/superpowers/specs/2026-11-27-move-editor-c-port-plan.md` (untracked, like the other documents there; never staged).
- [x] Update the Stage 2 plan's approval status and gate, and copy inventory N-4 to `docs/superpowers/specs/2026-11-27-move-editor-c-widgets-inventory.md`.
- [] Write the handoff, `docs/superpowers/specs/2026-11-27-move-editor-c-port-handoff.md`: the role and the roster (Axle, Plug, Abacus, Nozzle, Ohm) with what each last did; the state (head, version, nothing pushed, the working tree's files that are yours); the standing rules in full (commits and versions, your files never staged, no Python test, game or port check without asking, C only, one review pass, hidden windows, Abyss); the commit recipe and the build commands; where the plans, the design and the inventory are; the first three actions (read the three documents, check the agents, brief Axle with stage 2 Task 1); what is yours and still open (your look at the shell; sources of `0a`, `16`, `30` against their tracked pages; the `.gitignore` rule for `editor_state.json.*.tmp`; 222 old folders in the temp folder; the usage limit); what stage 1 left unverified.
- [] Update the memory `v06-work-queue.md` with a pointer to the plan and the handoff.

## Files this plan rests on

- `docs/superpowers/specs/2026-11-26-move-editor-c-design.md` (the approved design)
- `docs/superpowers/plans/2026-11-26-move-editor-c-shell.md`, `2026-11-27-move-editor-c-widgets.md` (stages 1 and 2)
- `tools/move_editor/app.py`, `char_panel.py`, `key_actions.py`, the six widget modules, `test_*.py` (the source)
- `tools/c/editor/tkc.h`, `theme.h`, `app.h`, `app_shell.c`; `tools/c/lib/*.h` (`c_data`, `editor_data`, `move_catalog`, `state_groups`, `pl_dat`, `src_stage`, `override_edit`, `backup_git`, `proc`, `util`, `pyfloat`)
- `tools/c/CMakeLists.txt`, `tools/c/README.md`, `ports/CMakeLists.txt`, `move_editor.bat`
