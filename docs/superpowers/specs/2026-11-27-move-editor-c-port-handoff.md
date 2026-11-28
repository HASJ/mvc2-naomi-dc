# Move editor C port: handoff (stopped 2026-11-28 07:32, UTC-3)

The user stopped all work on 2026-11-28 at 07:32 local. Every worker and background command is stopped; no process of
this work is left running. Nothing was deleted or reset. This document says where everything stands.

- Plan: `docs/superpowers/specs/2026-11-27-move-editor-c-port-plan.md` (8 stages). Stage plans:
  `docs/superpowers/plans/2026-11-27-move-editor-c-stage4.md`, `-stage5.md`, `-stage6.md`.
- Branch `feat/v0.6-training-mode`, head `c81a12e`, version `v0.6.24.78.0` before this document's own commit. Nothing
  is pushed.
- Issue tracker: beads epic `mvc2-naomi-dc-5hr` (stage N is `mvc2-naomi-dc-5hr.N`). Every `bd` write runs with
  `J:\Users\Dudu\.beads-planning` as the current directory. Never `bd sync`, `bd dolt push` or `bd backup sync`.
- Supervisor's ledger (rulings, dispatch notes, usage), scripts and briefs:
  `.superpowers/sdd/2026-11-27-move-editor-c-port-plan/` (`progress.md`, `follow-ups.md`, `worker-rules.md`,
  `integrate.ps1`, `commit.ps1`, `land.ps1`, `msg/`). It is git-ignored scratch: `git clean -fdx` destroys it.

## Done and committed

Stages 1 to 3 (before this session and early in it) and these of stage 4, each reviewed once by a model other than
the writer's, with one fix round, and verified on a clean copy of the head (0 warnings, every editor suite once):

| Task | Beads | Commit | Version | Suites / checks |
|---|---|---|---|---|
| 4.1 photo images in the Tk bridge | `.4.2` closed | `8a840db` | v0.6.24.71.0 | |
| 4.0 frame of the Move workspace (four commits) | `.4.1` closed | `5448e50`, `4040b0a`, `6fe2294`, `954c968` | up to v0.6.24.75.0 | 16 / 4041 |
| 4.2 canvas and hitbox editor | `.4.3` closed | `46c019a` | v0.6.24.76.0 | 18 / 4700 |
| 4.4 inspector, hit data, cancels | `.4.5` closed | `626ec98` | v0.6.24.77.0 | 21 / 5999 |
| 4.3 dock | `.4.4` closed | `c81a12e` | v0.6.24.78.0 | 22 / 9118 |

All 22 suites of `move_editor_tests` passed with 0 failures on `c81a12e`. `tools_c_tests` was not run on this head.

## In progress when stopped

### Task 4.5: shell wiring and `tests/test_move_workspace.c` (beads `mvc2-naomi-dc-5hr.4.6`)

- Who had it: Codex (`gpt-6.2-sol`, high), dispatched 07:21, stopped by the supervisor at 07:32 after 11 minutes.
- Where: worktree `J:\Users\Dudu\Documents\Programas\XMvSF2\wt\edc-wire` (detached at `c81a12e`), build folder
  `tools/c/build-wire`. Brief: `handoff/task-4.5-brief.md` in that worktree (the plan's Task 4.5 is lines 360-373 of
  the stage 4 plan).
- Done (uncommitted, unreviewed, not accepted): `tools/c/editor/app_shell.c` (+318/-92 lines, last written 07:31),
  `app_keys.c` (+22), `app.h` (18 lines: the head comment and the `app_try_redraw_canvas` declaration),
  `app_canvas.c` and `app_boxes.c` (the two local declarations removed), `tests/test_move_workspace.c` (new, 505
  lines, 12 tests).
- Test state: the last run (07:28, before the last `app_shell.c` edit) was `move_workspace: 829 checks, 120
  failures`: the tests were written first and the 32 menu entries still answered "Not built yet" then. The tree has
  not been rebuilt since the last edit. No other suite was run in that tree.
- Left: finish the wiring (`on_theme` recolouring, the remembered inspector tab and folded groups, `app_on_close`
  stopping playback, the 32 entries); `tests/test_shell.c` (`test_what_the_shell_cannot_apply_is_kept` for the empty
  `KEPT_KEYS`) and the four stronger cases of `tests/test_app_keys.c` are not started; `app_bind_shortcuts` must
  bind once on a second call; the sash test below; build, run, report (`handoff/report-4.5.md`).
- Then the supervisor's steps, none started: one review by a model other than the writer's and one fix round; land
  it (next commit message file is `msg/c23.txt`); full build in `tools/c/build`; one run of `tools_c_tests` and of
  `move_editor_tests`; captures in light and dark on Ryu (`0x00`) and Sakura (`0x22`, dark form) by the
  separate-desktop method (scripts in the session scratchpad folder `s38`; they may be gone, the method is in the
  ledger); add the date and commit to "What the fourth stage found about Tk 8.6" in
  `docs/superpowers/specs/2026-11-26-move-editor-c-design.md`; close `.4.6` and stage 4 (`.4`).

### Open question: the pane-divider (sash) drift at start-up

When the dock became real, two stage 3 tests in `tests/test_app_tree.c` failed: the saved divider between the canvas
and the dock (`move_vp`, saved 400) ended at 535, and the default one at 577 where `max(h - 300, 300)` = 543 was
expected. Cause found by the worker: the dividers are placed by a timer 80 ms after start; the first live readout
text arrives later, narrows the frame groups, and Tk's `ttk::panedwindow` then moves the divider. The worker judged
from the source that the Python does the same (`app.py` 1259-1275, 1859-1877, 2716-2782, 5687-5700) and changed only
the tests: they now flush the first live readout and let the geometry settle before the timer runs. That is
committed with the dock (`c81a12e`).

Not settled: whether the Python really drifts the same way in its own start-up order. Nobody ran the Python. If it
does not, the C editor moves a saved divider at every start, which is a defect. Task 4.5's brief (ruling 7) asks for
`test_saved_sashes_survive_the_start_up_in_its_own_order` in `tests/test_move_workspace.c` (saved 450 / 800 / 400,
600 ms pumped, no manual flush) and a reading of the Python's start-up order. The stopped worker had not reached it.
The captures of the real window are the second check.

## Prepared, not started

- **Frames of stages 5 and 6** (beads `mvc2-naomi-dc-5hr.5.1`; 6.0 has no issue, note it on `.6`): brief
  `.superpowers/sdd/2026-11-27-move-editor-c-port-plan/task-5.0-6.0-brief.md`, one Codex pass, two commits (part 1
  copied to `handoff/part1/` for its own commit). Needs a worktree `wt/edc-frame` made from the head after 4.5
  lands, with copies of the stage 5 and stage 6 plans in `handoff/`. Both plans' open decisions are ruled in the
  brief. Still to say in the 5.3 brief: `app_apply_normal_whiff_table` exists in `app_cancel.c` (stage 5 plan lines
  320, 876, 1067 and open decision 1 still treat its parser as open).
- **Then**: 5.1 `.5.2`, 5.2 `.5.3`, 5.3 `.5.4`, 6.2 `.6.2`, 6.3 `.6.3`, 6.4 `.6.4` on disjoint files; 5.4 `.5.5`,
  6.5 `.6.5`, 6.6 `.6.6`; stage 7 `.7.1`-`.7.5` (7.5 is the user's own check); stage 8 `.8.1`-`.8.5`.
- **Stage 8.3 / 8.4**: the C `gen_unifont`, `gen_patch_api` and `tools/c/cmd/make_filter_sheet.c`, with the changes
  to `ports/CMakeLists.txt` and `ports/tools/graphics_test.ps1`, are already in the main working tree, uncommitted
  and not accepted. Their examination is `handoff/report-s8x.md` (the Python fallbacks for non-native builds are
  still live, so the two scripts cannot be deleted yet; the sheet tool's command line is stricter than argparse).
- **Training menu follow-up** (beads `mvc2-naomi-dc-5ew`, open, nothing started): after stage 8, modernize the
  game's training menu so every option of the F1 menu works natively. Inventory:
  `docs/superpowers/specs/2026-11-28-training-menu-f1-inventory.md`.

## Uncommitted work and where it is

| Where | What | State |
|---|---|---|
| `wt/edc-wire` | Task 4.5, partial | unreviewed, 120 failing checks at the last run |
| main working tree | stage 8.3 / 8.4 files; `docs/superpowers/**` plans and specs edited this session (port plan rows 47/53, stage 5 and 6 plans, design spec) | untracked or modified, never staged by this work |
| `wt/edc-canvas`, `wt/edc-insp`, `wt/edc-dock`, `wt/edc-prep`, `wt/edc-img` | the landed tracks' worktrees: their source files equal what was committed (`wt/edc-insp` holds the inspector before its last test fix); logs, reports and briefs in each `handoff/` | can be removed once nobody needs the reports |
| `wt/edc-int` | integration tree at the head, clean | used by `commit.ps1`; keep |

The user's own modified and staged files in the main checkout were never staged or committed by this work.

## Rules a successor needs

- Only the supervisor commits, through `land.ps1` / `commit.ps1` (they commit in `wt/edc-int`, bump `VERSION`, tag,
  move the branch and sync the named paths in the main checkout). Never a plain `git commit` in the main checkout:
  the user has staged files there. No AI co-author trailer. One logical change per commit.
- Every process hidden (`pwsh -NoProfile -NonInteractive`, `Start-Process -WindowStyle Hidden`). A test that needs
  real input events may show its window for its own duration (user, 2026-11-28); no forced focus.
- No Python test run, no game run, nobody writes the real `tools/move_editor/editor_state.json`.
- The port copies the Python, oddities included. A review finding counts only with an input real use can produce;
  the rest goes to `follow-ups.md` in the ledger folder.
- Codex dispatch: `codex exec -m gpt-6.2-sol -c model_reasoning_effort="high" -s workspace-write --add-dir
  "J:\\Users\\Dudu\\.beads-planning" --skip-git-repo-check -o handoff/last-<id>.txt "<prompt>" < /dev/null >
  handoff/agent-<id>.log 2>&1`. Closing stdin is required. The prompt must say the user authorized `bd` writes in
  the beads folder, or Codex's own approval check refuses them. Its sandbox cannot run the suites `tkc`,
  `tkc_events`, `tooltip`, and its tool calls time out at 120 s: tell it to run tests in the background.
- Workers update their own beads issue (rules in `worker-rules.md`); the supervisor closes issues with the commit.
- At most two Opus agents at once (user). Codex implements; Claude coordinates and reviews.

## Usage when stopped (2026-11-28 07:32, UTC-3)

| Seat | 5-hour | Weekly | Resets |
|---|---|---|---|
| Claude | 35% | 80% all models, 37% Fable | 5-hour 10:40 on 11-28; weekly 2026-12-02 03:00 |
| Codex | 27% | 44% | 5-hour 11:51 on 11-28; weekly 2026-12-04 about 15:30 |
| agy (Gemini) | out of quota since 03:40 on 11-28 | | about 2026-12-03 10:40 |

A Codex task costs about 10 to 20 points of its 5-hour window and a full window about 11 points of its week. The
remaining stages do not fit in what was left of either week; plan the order around the resets.

## Resumed 2026-11-28 08:30 (UTC-3): stage 4 closed

The sections above describe the stop of 07:32. What changed since:

- **Task 4.5 landed**: `a4a02a4`, `v0.6.24.79.0`. Written by Throttle (Claude Sonnet) on top of the stopped Codex
  work, reviewed once by Hinge (Codex) with no finding. On a clean copy of the head: 0 warnings, `move_editor_tests`
  23 suites, 10118 checks, 0 failures. In the main tree: full build 0 warnings, `tools_c_tests` 58 suites, 81100
  checks, 0 failures. Beads `.4.6` and stage 4 (`.4`) are closed.
- **The sash question is answered.** The Python was run (the user asked for it). On a withdrawn root it drifts as the
  C tests did (saved 450/800/400 ends at 436/796/553; default 300/1004/543 ends at 408/1052/553). On a mapped window
  it holds all three layouts tried, and so does the C: the timer that places the sashes ran before the start-up's
  pending idle relayout only when the window is withdrawn. `place_sashes` now lets the layout settle first
  (`update idletasks`), the two tests of `test_app_tree.c` run in natural order again, and
  `test_move_workspace.c` checks the saved and the default sashes after a plain start-up. In the real C window
  (captures) saved 450/800/400 and the default 300/1004/543 were still there at close.
- **Captures** in light and dark on Ryu and Sakura were taken by the separate-desktop method. Found and left as the
  Python's behaviour (the Python does the same; noted in `follow-ups.md` of the ledger): when the start does not
  reload a character (Ryu), the canvas view and the timeline keep the layout of the unmapped window until the first
  selection, so the sprite is off the canvas.
- **Team** since the resume, on the Facade board: Abacus (supervisor), coders Throttle (Sonnet), Axle (Opus high),
  Beacon (Opus medium), reviewer Hinge (Codex). Tasks go by complexity; Hinge reviews each delivery once.
- **In progress**: the frames of stages 5 and 6 (beads `.5.1`), Beacon, in `wt/edc-frame` from `a4a02a4`.
- **New follow-up** (beads `mvc2-naomi-dc-2pp`, after stage 8): a move's projectiles shown with the move.
