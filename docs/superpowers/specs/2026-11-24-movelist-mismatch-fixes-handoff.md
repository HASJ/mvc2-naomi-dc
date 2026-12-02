# Handoff: the movelist mismatch fixes (last step of v0.6)

Written 2026-11-24 about 14:10 by the supervisor session that hit the context guard. This file is untracked and is never staged.

You are the supervisor. You plan, review, integrate and commit. Workers implement. Markers: `[x]` done, `[/]` in progress, `[]` to do, `[-]` deferred. Update the markers in this file as items advance.

## After the close (2026-11-25, afternoon)

- [x] The user ticked Replays (`7d171a4`, `v0.6.23.21.10`) and had `main` fast-forwarded from `31678f4` to `7d171a4`. Nothing is pushed.
- [-] The follow-ups below (the 87 open rows) moved to `docs/superpowers/specs/2026-11-25-mismatch-open-rows-handoff.md`. The user stopped that round before any worker started.

## State at the close (2026-11-25, 10:25)

This section is newer than every section below and wins where they differ. **The plan is finished: v0.6's mismatch work is closed.** The ledger (`SDD/progress.md`) has the detail of every landing.

- [x] HEAD `d1ad200` (`v0.6.23.21.9`, a roadmap line after `c2e9394`, which is the commit the tests and the installed exe are of) on `feat/v0.6-training-mode`, every commit tagged locally. Nothing pushed. `main` is not moved (it moves only if the user asks). Two files are unstaged and are the user's: the balance doc, and one ticked line in the roadmap (made at 07:50 on the 25th, after the roadmap commit `dd6c4a0`).
- [x] **The report:** 624 rows in `docs/movelists/mismatches.md`, 374 real, 287 with a cause entry (64 `situational`, 223 `residual`), **87 open**. `docs/movelists/mismatch_triage.md` has the table per bucket and every row; an open row has an empty Cause cell.
- [x] **Landed since 20:05 on the 24th** (25 commits, `6e1229d` to `c2e9394`): harness 5d and 5e (measurements), catalog 4.5c, the routine run 4.3d, 4.3b, 4.3c, the advantage 4.6 (items 1 to 3), the cause entries of 6a to 6i, the guide (task 7), the roadmap, two fixes found by the editor tests (`5855757`, `2eed257`), and the test repairs of the close (`5a2838d`, `313bb6e`, `8696f76`, `c2e9394`).
- [x] **Verified at the close:**
  - The 15 port checks on the installed `mvc2dc.exe` (build of `88f9bb1`; no file under `src`, `ports`, `include` or `data` changed after it): each exits 0 and writes its `PASS` line. The first run's exit codes were void: `cmd /c start /wait` returns 0 whatever the game returns. The rerun passes the code through (`cmd /v:on /c "start ... & exit !errorlevel!"`). `.agent/rules/headless-test.md` (workspace root) now says so.
  - Python, 30 modules in a clean worktree at `c2e9394` (the 22 of the earlier close plus `test_mismatch_triage`, `test_rearm`, `test_shot_hit`, `test_flash_call`, the three `test_routine_run*` and `test_copied_tables`): 1240 tests OK, 4 skipped, 65 minutes (log `SDD/final-py-run-2.txt`).
  - The first run, at `88f9bb1`, failed 26 tests (`SDD/final-py-run-1.txt`): the lanes' briefs told the workers to skip `test_movelists`, so pins went stale. Two workers settled each test (`SDD/task-8a-report.md`, `task-8b-report.md`): 24 were stale and follow the lanes now, 2 were regressions and are fixed. Omega Red's coil took hit rows of the wrong level in the catalog since `3409ff4` (`5a2838d`), and three override files had lost the editor's layout or a parsable source (`313bb6e`). No page row changed.
  - `ports/build-dist/mvc2dc.exe` is built and installed at `v0.6.23.21.8` (the same file as `ports/build/mvc2dc.exe`).
  - `python tools/gen_movelists.py --check` passes at HEAD. Every cause entry's `source` names existing files and lines in range (checked by script).
- [x] Worktrees `mm-model`, `mm-adv`, `mm-harness`, `mm-catalog`, `mm-run`, `mm-docs`, `mm-final` are removed (every added line of their diffs is in HEAD; their reports are in `SDD`). `abacus`, `filament`, `harbor`, `relay`, `visor` are untouched.
- [-] `SDD` is kept: its reports say what was tried on each open row.

### The 87 open rows, and who read them

| Bucket | Open | Report with what was tried |
|---|---:|---|
| chain | 5 | `SDD/task-6a-report.md`, `task-5e-report.md` |
| adv-normal | 14 | `SDD/task-6a-report.md` |
| adv-special | 16 | `SDD/task-6f-report.md` |
| adv-proj | 8 | `SDD/task-6e-report.md` |
| proj-hyper | 12 | `SDD/task-6g-report.md` |
| proj-special | 6 | `SDD/task-6h-report.md` |
| open-special | 9 | `SDD/task-6c-report.md` |
| open-hyper | 6 | `SDD/task-6i-report.md`, `task-6d-report.md` |
| mixed | 4 | `SDD/task-6i-report.md`, `task-6d-report.md` |
| startup | 4 | `SDD/task-6b-report.md` |
| recovery | 3 | `SDD/task-6b-report.md` |

### Follow-ups, none started (the supervisor ruled: no further code lane in v0.6)

- [] **Rules the cause workers call fixable** (each report has a "fixable" section with the rows a rule would close):
  - The run: read `hit_flag` as 0 on the whiff pass (about ten rows, `task-6b-report.md`); run routines for normals and command normals; `sw_renda_ck`, `lever_gacha_ck` and `lever_sw_renda_ck` read 0 when the job presses nothing; an animation with no end row runs on into the next one; step `pl_frame_jump` during the freeze instead of refusing a row with `cg_prm` below 0 (`task-6g-report.md`, `task-6i-report.md`); start the run at the `routine_2` the command check sets; an unknown local pointer type (`COL_WORK` in `pl08_main`) stops every Psylocke run.
  - Shots: the shot's own attack row instead of the owner's (B.B. Hood's missile, Blackheart's puffs); shots that re-arm on a fixed cadence (Dan's Shinkuu Gadouken, Mega Man's charged buster, Thanos's Power Gem); the spawn row is the row the spawning routine tests (`cg_prm`, `cg_flag1`, a second `cg_type` value), `tools/gen_movelists.py:382-383` drops a frame-flag test that waits for one value; `REACTION_TAGS` 15 should read KD (`task-6e-report.md`, `task-6f-report.md`, `task-6h-report.md`).
  - 4.6's items 4 to 6: the re-arm reader on `src/s_pl2d.c:734-751` and `src/s_pl31.c:768-798`; a routine that clears `cg_prm` (`src/s_pl38.c:366-376`).
- [] **Measure again:** `06:sp_rapid:*` (the job holds the charge 50 ticks, the command needs 60), `2d:cmd_j_2hk` (pressed too early in the jump), `08:sp_leap` and `12:sp_black` (the first press of the sequence starts a standing LP), `05:sp_jexcalibur:HP/HK`, `28:sp_strike:*`, `16:sp_ricochet:LK`, `37:norm_5hk` (traces), Juggernaut's four special rows (`29:sp_quake`, `29:sp_punch`), and the three rows that total 258 counted frames because the pass ends first (`3a:sp_lunch`, `3a:sp_king`, `14:sp_enou`).
- [] **The harness cannot read Headcrush's hard knockdown** (`src/pl_dmg.c:1423` rewrites the reaction; it would need the damage type in `src/dc/training_api.c`). Juggernaut's j.HP ground bounce triggers only against an airborne opponent (`src/pl_bounce.c:45,115`), so the measured row and the page are both right.

### For the user

- **Landed without a review** (the user's "skip the review"): the 4.4 fix, the 4.3a fix, harness 5c, 4.5b, and everything after: 5d, 5e, 4.5c, 4.3b, 4.3c, 4.3d, 4.6, the cause entries, the guide. Each landed on the gate, `--check` and its tests.
- **Parked review findings:** those of reviews 4.1d, 4.2c and 4.5a-b (`handoff/mm/report-review-*.md`).
- **Two commit subjects carry a wrong count** and were not amended: `16374ef` says 683 rows (670), `fcf139b` says 64 explained (66).
- **Rulings the supervisor made alone** (ledger lines with RULING): three lanes at once on `routine_run.py` (4.3b, 4.3c, 4.3d) with a three-way merge at landing; a hyper's stored active time is the whiffed rush; the catalog's read of Delta Kick and Cannon Spike stays though the gate showed four lines; one more advantage lane (4.6) before the last cause workers; no further code lane after it; chain rows explained by 5e are `situational`.
- **Found on the way:**
  - The editor's Save writes a frame's `prm` as a signed byte (`tools/move_editor/c_data.py:1656`), so `data/char_29.c` holds -128 where it held 0x80. The game and the pages are unaffected. The editor's live rows lost the hit stop gain on Juggernaut's five kicks; `5855757` fixes the compare.
  - Bone Wolverine's `sp_fatal` and `sp_charge` are no longer moves of the catalog, so two editor tests were rewritten on Sakura's skipped air Shououken (`2eed257`).
  - `3a:sp_engo` (214+K) has no row. Thanos's `sp_reality` `busy_timer` override is contradicted by the run and kept. Dan's Gadouken no longer runs in the routine run (numbers unchanged).
  - Two entries state a part they do not explain: `1f:sp_hunting:*` (hit column) and `36:sp_power:*` (one tick of 51).

## State at 20:05 (2026-11-24), superseded

This section is newer than every section below and wins where they differ. The ledger's last lines have the detail.

- **The user's goal (19:50):** "finish v0.6. I will be gone until tomorrow morning, so you're on your own." Ask the user nothing; make the rulings, write each in the ledger, and list them at the close. Long test runs at the close are allowed (the user is away).
- **Workers: Claude only** (`worker`, `model: opus`, `effort: medium`), one worktree each, never Codex or Gemini ("codex and gemini are spent"). **No reviews** ("skip the review"): a lane lands on the gate, `--check` and its tests.
- HEAD `fcf139b` (`v0.6.23.16.1`), nothing pushed. Report: 653 rows, 401 real, 66 explained. Gate base `SDD/kit/base-10.json`. `ports/build-dist` is installed. Only the balance doc is unstaged (the user's; never stage it).
- Landed in this session: the user's Juggernaut edit (`e6fe976`, `fcb624a`, `89fbafc`, `e533305`), 4.4 (`6ad5fd9`, `21bf182`), 4.3a (`ed6e956`, `16374ef`), harness 5c (`c0cb3b7`, `f7f759d`), 4.5b items 1 to 4 and 6 (`3409ff4`, `fcf139b`). Two subjects carry a wrong count: `16374ef` says 683 rows (670), `fcf139b` says 64 explained (66).
- **Running since 19:58, five workers, each in a worktree at `fcf139b`** (brief in `SDD`, report `handoff/task-ID-report.md` in the worktree, ends with a STATUS line):
  - [/] **4.3b** `WT/mm-model`: `task-4.3b-brief.md`, fills `routine_run_float.py`.
  - [/] **4.3c** `WT/mm-adv`: `task-4.3c-brief.md`, fills `routine_run_effects.py`.
  - [/] **4.3d** `WT/mm-run`: `task-4.3d-brief.md`, more C shapes in `routine_run.py` (the rest of 4.3a's step 5).
  - [/] **5d** `WT/mm-harness`: `task-5d-brief.md`, measures `29`, `08`, `30` and rows with no stored line.
  - [/] **4.5c** `WT/mm-catalog`: `task-4.5c-brief.md`, Psy-Blast, the low findings, dead name overrides, catalog-caused rows.
- **Landing a lane** (the way of this session): in main `git -C WT/x diff -- <tracked files> > p.patch`, `git apply --3way p.patch`, copy the new files, `git restore --staged .`, regenerate (`MVC2_SKIP_HOP_TRACE=1 python tools/gen_movelists.py`, two minutes, run it in the background), `--check`, gate on the newest base with `--allow` for the expected keys, add the worker's proposed entries to `docs/movelists/mismatch_causes.json` (append to an entry that exists; remove entries whose row left or agrees), `ledger`, then `SDD/kit/land.sh - <head> minor "<subject>" files` and `land.sh - <head> fix "<docs subject>" <generated files>`, copy `mismatches.json` to the next `base-N.json`. Order: 4.3d, 4.3b, 4.3c (all three may touch `routine_run.py`), then 4.5c, then 5d (after a harness change: build and install in main). Run the merged test modules once after the three 4.3 lanes.
- [] **A last worker:** a cause entry, from the findings `handoff/mm/finding-R1.md` to `R11` and the code, for every real row that still has none; rows nobody can explain are listed as open.
- [] **Task 6, the close** (below): the four quick modules once; the roadmap's two lines that say 719 and `docs/HOW_THE_GAME_WORKS.md`; the 22-module run in a clean worktree and the 15 port checks, without asking; install; remove the `WT/mm-*` worktrees after comparing them with the commits; delete `SDD` only after its reports are no longer needed; update the memory `v06-work-queue.md`. `main` moves only if the user asks.
- **Tell the user at the close:** the lanes that landed without review (4.4 fix, 4.3a fix, 5c, 4.5b and everything after), the parked findings of reviews 4.1d, 4.2c and 4.5a-b, the two wrong counts in subjects, every ruling made alone (ledger lines that start with RULING), and what stays open.

## State at 18:10 (2026-11-24), superseded


This section is newer than the sections below and wins where they differ. The ledger's last lines have the detail.

- HEAD `ec2e8b3` (`v0.6.23.10.1`), nothing pushed. Report: 683 rows, 437 real, 22 explained. Gate base: `SDD/kit/base-5.json`. `ports/build-dist` is installed.
- **User work in the main checkout, not the supervisor's: never stage it.** Since about 15:38 the main checkout holds uncommitted Juggernaut edits (`data/char_29.c`, `frame_box29.c`, `hit_29.c`, `hit_dt29.c`, `src/pl_bounce.c`, `src/pl_dmg.c`, `ports/build-dist/disc/PL29_DAT.BIN`), and edits to the roadmap and the balance doc. A regeneration in main reads that `PL29_DAT.BIN` and changes Juggernaut's page. **So regenerate and gate in the worker's worktree, copy the generated files to main, and run only `python tools/mismatch_triage.py ledger` in main.** `gen_movelists.py --check` fails in main on character 29 until the user commits that edit; say so, do not fix it.
- **User rulings, newest first.**
  - About 17:30: **"set opus as reviewer".** Reviews go to the Claude `reviewer` agent (`model: opus`, `effort: high`, background). The prompt names `handoff/mm/review-harness.md` and the task brief, tells the reviewer to write `handoff/mm/report-review-ID.md` itself and to answer with the verdict only.
  - About 17:20: **workers are Codex, `gpt-6.2-sol` at effort `low`**, `-s workspace-write`, one worktree each. No Claude worker. Codex ran out at 17:24 ("try again at 6:54 PM"); a background timer wakes the supervisor's session at 18:56.
- **How a Codex worker is run** (background Bash, timeout 2 hours, wait for the notice, never poll):

  ```sh
  cd <worktree> && codex exec -m gpt-6.2-sol -c model_reasoning_effort="low" -c sandbox_workspace_write.network_access=true \
    -s workspace-write --skip-git-repo-check -C "<worktree>" \
    -o "<main>/.superpowers/sdd/2026-11-24-movelist-mismatch-fixes/task-ID-final.md" \
    "You are a worker on the MvC2 decompilation mod. Your working directory is your worktree. Read the brief <absolute path> and do what it says. You write only inside your worktree. You never commit. Keep the report file the brief names current as you go, and end with a short final message." \
    > "<main>/handoff/mm/worker-ID.log" 2>&1 < /dev/null
  ```

  A Codex worker writes only inside its worktree, so its report is `handoff/<name>.md` there (git ignores `handoff/`), and `-o` saves its final message in `SDD`. `cmake` is on its PATH only after `C:\msys64\mingw32\bin` is put first.
- [x] 4.1 landed: `9f8ce04`, `12c1b53`. Review 4.1d's findings (5 MEDIUM, 1 LOW, edited or synthetic routines only) are parked in the ledger.
- [x] 4.2 landed: `13d38a8`, `b3d6d1e`. Review 4.2c's findings (2 MEDIUM, 1 LOW, edited input only) are parked the same way.
- [x] 4.5a landed: `bb178b9`, `ec2e8b3`. The second review's HIGH and MEDIUM were fixed by the supervisor (the stored Psy-Blast and Omega Strike lines are re-keyed to `:LP` and `:LK`; a shot's `ew->master_w->team_type` test is read). Its LOW findings 3 to 6 are parked in the ledger. `08:sp_blast:LP` (hit delta 36 to 42, its own row 59) and `30:sp_strike:LK` are real rows with no cause entry. Review finding 2 of the first review (`cond_spawn` behind `_stance_walk`) stays open until 4.5b.
- **To send at 18:56, four Codex workers at once** (each brief is written):
  - [] **4.4 fix round**, `WT/mm-adv` (at `b3d6d1e`, 4.4 uncommitted): brief `SDD/task-4.4-fix-brief.md`, report `handoff/task-4.4-fix-report.md` in the worktree. The review (`handoff/mm/report-review-4.4.md`): LAND AFTER FIXES, 3 HIGH (the lag reader ignores `atck_flag`; it read a display work; the "two errors cancelled" account of the 20 gate lines is false). Ruled: the shot rule stays applied to shot hypers, with a residual entry per hyper row that moves away.
  - [] **4.3a fix round**, `WT/mm-model` (at `b3d6d1e`, 4.3a uncommitted): brief `SDD/task-4.3a-fix-brief.md`, report `handoff/task-4.3a-fix-report.md` in the worktree. The review (`handoff/mm/report-review-4.3a.md`): LAND AFTER FIXES, 0 HIGH, 2 MEDIUM (facing starts at 0 where the game sets 1; fields the character's main routine writes read as the move's own).
  - [] **Harness follow-ups**, `WT/mm-harness` (at `5c5d6f9`): brief `SDD/task-5c-brief.md`, report `handoff/task-5b-report.md` in the worktree. The Sonnet worker was cut off with the harness changed, built and measured, and the report a draft. First steps: an inventory of the diff, and a probe that the game runs from the Codex sandbox (if not: `STATUS: BLOCKED`, and the harness work needs another kind of worker).
  - [] **4.5b**, `WT/mm-catalog` (moved to `ec2e8b3`, clean): brief `SDD/task-4.5b-brief.md` (eight items in order: the general `cond_spawn`, the shot animations, the unread command inputs, Gambit, Strider, `2f:cmd_214_pp`, Psy-Blast, the parked low findings), report `handoff/task-4.5b-report.md` in the worktree. Gate base `base-5.json`.
- **After each fix round:** a short Opus re-review scoped to the fix (brief `handoff/mm/task-review-ID-b.md`), then land. **Landing order:** 4.4, then 4.3a. Each is a patch applied to main with `git apply --3way`; `tools/gen_movelists.py` conflicts in two small places (ledger line "MERGE CHECK"; the second place now also meets 4.5a's landed call `move_hit_row(m, vkey, data, sts, air)`: keep it and add 4.3a's arguments). Regenerate and gate in the worktree after moving it onto HEAD, not in main (see the warning above).
- [] 4.3b and 4.3c: two workers at once after 4.3a lands, each in a module of its own (`routine_run_float.py`, `routine_run_effects.py`; spec part 7.4, and the "Seams" section of `SDD/task-4.3a-report.md`). Each needs a worktree from the head that holds 4.3a. Tell 4.3b the review's M1 (the side the fighter faces decides positions and walls).
- [] The rest of 4.3a's step 5 (about 750 rows with routines still give `None`; the reasons are ranked in the 4.3a report, 1.3): decide after 4.3b and 4.3c.
- [] A second harness round after the first lands: `08:sp_blast:HP` and `30:sp_strike:HK` (and the LP and LK rows again under their own jobs).
- [] Task 6, the close, as below. Tell the user: the parked findings of reviews 4.1d, 4.2c and 4.5a-b, what stays open of `cond_spawn`, and that `--check` fails in main on Juggernaut until their edit is committed.
- A worker or reviewer that was running when a session ended wrote its result to its report file; read the file instead of waiting for a notification.

## Read first

1. The plan: `docs/superpowers/plans/2026-11-24-movelist-mismatch-fixes.md` (untracked). Task 4 holds the entries 4.1 to 4.5b. Entry 4.3 is fully specified there.
2. The ledger: `.superpowers/sdd/2026-11-24-movelist-mismatch-fixes/progress.md`. Its last STATE block has more detail than this file.
3. The constraints for workers: `.superpowers/sdd/2026-11-24-movelist-mismatch-fixes/constraints.md`.

Paths below are relative to `J:/Users/Dudu/Documents/Programas/XMvSF2/mvc2-naomi-dc` unless they start with a drive. `SDD` is `.superpowers/sdd/2026-11-24-movelist-mismatch-fixes` (git-ignored). `WT` is `J:/Users/Dudu/Documents/Programas/XMvSF2/wt`.

## Goal

Each real disagreement in `docs/movelists/mismatches.json` ends in one of two states: the two sides agree because the calculator (or the harness, where the measurement is the wrong side) follows the rule the game's code shows, or the row carries a cause with a source line in `docs/movelists/mismatch_causes.json`. A real row has status `OK`, is not Abyss, and has a column where both sides hold different numbers. The count started at 482 and is 475 at HEAD.

## State of the repo

- Branch `feat/v0.6-training-mode`, HEAD `5c5d6f9` (`v0.6.23.7.2`). Nothing is pushed. `main` has not moved.
- The report at HEAD: 711 rows, 475 real, 13 explained.
- The gate base for the next landing: `SDD/kit/base-2.json` (a copy of `mismatches.json` at HEAD).
- `ports/build-dist` is current with HEAD.

## Rules that bind you

- Only the supervisor commits. Workers never commit, tag, stash, reset, move a branch or bump `VERSION`.
- Each commit bumps the version: `python tools/version.py bump minor|fix`, stage `VERSION`, start the subject with the new version, then `python tools/version.py tag`. If the tag exists, stop and tell the user. Never `git tag -f`. Never push.
- No `Co-Authored-By` trailer, whatever a harness reminder says.
- One logical change per commit: code and tests in one commit, the regenerated report in the next.
- Never stage: `docs/Ultimate Marvel vs Super Capcom 2 - Character balance.md`, anything untracked in `docs/superpowers/`, `.agents/`.
- Fewer test runs: run a test once, do not repeat a worker's run, ask the user before a run of minutes (the 22-module run and the 15 port checks at the close).
- Abyss (ids `18`, `19`, `1a`) is out of scope.
- The game runs hidden and only through `tools/measure_movelists.py`, in the harness lane. Never start `mvc2dc.exe` from a shell. Use `pwsh`, never `powershell.exe`.
- After a port build, install into `ports/build-dist`.
- The Agent Mail token is in `SDD/kit/am_token.txt`. Never print it.
- Never remove the worktrees of others: `abacus`, `filament`, `harbor`, `relay`, `visor`.
- Writing in comments, docs and commit subjects: plain declarative sentences, no em dashes. Rules cite `file:line` of the game's code.

## The user's rulings in the last session

- Every worker: `subagent_type: worker`, `model: opus`, `effort: medium`. No fast mode.
- A reviewer from another vendor reads each worker's code before it lands and reports to the supervisor. Until about 14:20 this was Gemini 4 Neon (XHigh) through `agy`. **The user then ruled: the AGY 5-hour quota is about to end, so reviews go to `gpt-6.2-astra` at effort `high`**, through the Codex command line (`codex-cli` 0.166.0; the slug is in `codex debug models`). Read the `codex-workers` skill before the first run. Run it as a background Bash command from the main checkout:

  ```sh
  codex exec -m gpt-6.2-astra -c model_reasoning_effort="high" -s read-only --skip-git-repo-check \
    -C "J:/Users/Dudu/Documents/Programas/XMvSF2/mvc2-naomi-dc" \
    -o handoff/mm/report-review-ID.md \
    "<prompt that names handoff/mm/review-harness.md and handoff/mm/task-review-ID.md, gives the worktree's absolute path, and says: your final message is the report>" \
    > handoff/mm/review-ID.log 2>&1
  ```

  This form has not been run yet. Two things to check on the first run: the header of the log echoes `gpt-6.2-astra` and `high`, and the `read-only` sandbox lets the reviewer read the worktree, which is outside the working directory. `handoff/mm/review-harness.md` tells the reviewer to write its report file itself; under `read-only` it cannot, so the prompt must say that the final message is the report (`-o` saves it). Wait for the completion notification; do not poll, and do not start a second run on a slow one.

  Exit code 0 proves nothing. Check that `handoff/mm/report-review-ID.md` exists and holds findings, and that the worktree's `git status` did not change.

  The old `agy` form, for when its quota is back and the user asks for it: `agy --print "<prompt>" --model "Gemini 4 Neon (XHigh)" --mode accept-edits --print-timeout 60m --add-dir <worktree> --add-dir <main checkout> --log-file handoff/mm/review-ID.log > handoff/mm/review-ID.out 2>&1`.
- The order for each piece of work: the worker reports, the supervisor writes `handoff/mm/task-review-ID.md`, the reviewer runs, the supervisor reads the diff and the review, then a fix worker (or a small fix by the supervisor), then the landing.

## The kit: `SDD/kit/`

- `land.sh WORKTREE EXPECT_HEAD KIND "subject without version" FILE...` checks the branch, HEAD and an empty index, copies the files from the worktree (`-` as WORKTREE means the files are already in main), bumps, commits and tags.
- `snap.py STATUS SUMMARY [name:role:state ...]` posts an Agent Mail snapshot (thread `task-movelist-mismatch-fixes`, agent `WhiteThrush`). `am.py` is the client under it.
- `base-0.json`, `base-1.json`, `base-2.json`: the gate bases. After each landing copy `docs/movelists/mismatches.json` to the next number.
- `snap-4.1b/`: `flash_call.py` and `test_flash_call.py` as they were before the second fix round of 4.1.

## Landing recipe

1. In the worktree, read `git diff -- tools` and the new files. The worktrees are detached at `3f59faf`; main is three commits ahead (harness and report only), so `tools/gen_movelists.py` and `tools/move_editor/frame_data.py` in main equal the worktrees' base. 4.1 and 4.2 both edit those two files in separate hunks: copy the first lane's files, then apply the second lane's diff as a patch (`git -C WT/mm-adv diff -- tools/gen_movelists.py tools/move_editor/frame_data.py | git apply`).
2. Regenerate in main: `MVC2_SKIP_HOP_TRACE=1 python tools/gen_movelists.py > out.txt 2>&1` (minutes, already agreed for landings), then `python tools/gen_movelists.py --check`.
3. Gate: `python tools/mismatch_triage.py gate --base SDD/kit/base-N.json [--allow KEY,KEY]`. Each allowed key needs a cause entry.
4. Ledger: `python tools/mismatch_triage.py ledger`.
5. Commit code and tests (`minor`), then the report (`fix`), with `land.sh`. Copy the new base.
6. Run `cmake --install ports/build --prefix ports/build-dist` so the `.ml` files in `build-dist` are current.

## Work items

### Task 5, the harness lane

- [x] Landed as `992afc0`, `5a20524`, `5c5d6f9`. `WT/mm-harness` equals the commits and can go at the close.
- [] Harness follow-ups, after the model lanes: `1b:norm_jmk` (Chun-Li's j.MK does not reach from gap 120), `22:sp_shungoku`, `02:sp_crossfire`, `3a:sp_bull:HK`, the contact-cut act rows of finding R6, the Psy-Blast LP and HP rows that 4.5a splits.

### 4.1, the super-freeze reader (`WT/mm-model`)

- [x] Worker done, first review done, first fix round done.
- [x] Second fix round, finished at about 14:15. The worker fixed the three MEDIUM findings and the LOW one of `handoff/mm/report-review-4.1b.md`; its account is `## Second review fixes` in `SDD/task-4.1-report.md` (line 482 on). Its claims, not checked by the supervisor: 36 tests pass in `move_editor.test_flash_call`, `--check` passes, `mismatches.json` in the worktree is byte for byte the same (715 rows on the worktree's base). Dan's `23:sp_otoko` now reads its flash call, and Sentinel's `34:sp_hforce` stays `None` for the call at `src/s_pl34.c:1563`. The worker did not check the `s_pl00.c` lines that the report cites at its line 169.
- [] Read the diff of `flash_call.py` and `test_flash_call.py` against `SDD/kit/snap-4.1b/`. The user asked for a Gemini review of each worker's code, so give this round a short third pass (`task-review-4.1c.md`, the diff against the snapshot only) before the landing, with `gpt-6.2-astra` at `high`.
- [] Land. Files: `tools/move_editor/flash_call.py`, `tools/move_editor/test_flash_call.py`, `tools/move_editor/frame_data.py`, `tools/gen_movelists.py`. Expected: 12 rows agree in full, 27 agree on startup. Gate with `--allow "00:sp_shinkuu_tatsu:*"`; its cause entry is proposed in the report (finding R9 Cause D, closes with 4.3b).

### 4.2, the re-arm rule (`WT/mm-adv`)

- [x] Worker done, review done (`handoff/mm/report-review-4.2.md`).
- [x] Fix round, finished at about 14:35. Its account is `## Review fixes` in `SDD/task-4.2-report.md` (line 394 on). Its claims, not checked by the supervisor:
  - The HIGH finding is fixed: a jump normal starts with `jump_atk_cnt = JATK_ONE` (`include/pl_work.h:612-614`, set at `src/pl_act.c:363`), and the reader gives `None` when paths of the set routine lead to different re-arms. Of 3024 normal specs, only the review's 9 jump normals changed.
  - 56 tests pass in `move_editor.test_rearm` and `move_editor.test_frame_data`. `--check` passes. `mismatches.json` in the worktree is byte for byte the same (692 rows, 457 real, on the worktree's base).
  - The gate lines are the same 5: `14:norm_5mp` hit and blk (gone once it lands on the new measurement), and blk of `1f:norm_5hp`, `1f:norm_2hp`, `20:norm_5hp`.
  - Cause B is confirmed for `1f:norm_5hp`, `1f:norm_2hp`, `20:norm_5hp` and `30:norm_2hp` by a frame model of the worker's own, not by a game run. The model is saved in `SDD/kit/cause-b/`. The proposed `situational` entries are a JSON block in the report.
  - The review names `07` Iceman. It is Wolverine (`09` is Iceman).
- [] Read the diff of `rearm.py` and `test_rearm.py`. The fix changed the reader's rule for disagreeing paths, so give it a short second review (`gpt-6.2-astra`, `high`) before the landing.
- [] Land after 4.1. Files: `tools/move_editor/rearm.py`, `tools/move_editor/test_rearm.py`, plus its hunks in the two shared files. Expected: about 25 rows agree. `14:norm_5mp` should agree; then remove its `residual` entry from `mismatch_causes.json`. Add the four `situational` Cause B entries if the worker confirmed them.

### 4.5a, the catalog (`WT/mm-catalog`)

- [x] Worker done. Review done: `handoff/mm/report-review-4.5a.md`, verdict LAND AFTER FIXES. Only the verdict was read.
- [] Read the review in full. Known findings: Cyclops's Optic Blast ground and assist rows take the Variable Counter's hit row (`0x41`, damage 16, where `0x31`, damage 10, is right); `cond_spawn` hangs on a test that is not the game's (`self._stance_walk`) and fires for Morrigan's Soul Fist alone; several new C readers guess on valid C shapes.
- [] Dispatch a fix worker, then a short second review (`gpt-6.2-astra`, `high`) if the fixes are not small.
- [] Land after 4.1 and 4.2 (26 files; it also edits `tools/gen_movelists.py`). Gate lines to allow: `33:sp_unibeam:LP`, `33:sp_unibeam:HP`. Cause entries proposed in `SDD/task-4.5a-report.md`: those two, `22:sp_jhadou:LP`, `22:sp_jhadou:HP`, `0c:sp_webball:HP`.

### Not started

- [] 4.3a, `routine_run` on integers, in `WT/mm-model` after 4.1 lands. Move the worktree to the new head first (`git -C WT/mm-model checkout --detach <head>` on a clean tree). Give it the `code_timing._Interp.refine` defect (`tools/move_editor/code_timing.py:1063-1068`: it matches `==` across an unsplit `&&` and overwrites a known field) and the small defects the plan lists with 4.3a.
- [] 4.3b, float32 positions and speeds. After 4.3a.
- [] 4.3c, the effect run. After 4.3a.
- [] 4.4, shots (finding R2), in `WT/mm-adv` after 4.2 lands.
- [] 4.5b, in `WT/mm-catalog` after 4.5a lands.

### Task 6, the close

- [] The four quick modules, once, from `tools/`: `MVC2_SKIP_HOP_TRACE=1 python -m unittest test_movelists move_editor.test_code_timing move_editor.test_frame_data move_editor.test_editor`, plus the new modules.
- [] Each remaining real row has a cause entry or is listed as open.
- [] Update the roadmap (`docs/Ultimate Marvel vs Super Capcom 2.md`, the two lines that say 719) and `docs/HOW_THE_GAME_WORKS.md`.
- [] Ask the user before the 22-module run and the 15 port checks.
- [] Remove the `WT/mm-*` worktrees after comparing them with the commits. Delete `SDD`. Update the memory `v06-work-queue.md`.

## Open rows that no entry closes yet

`1f:sp_hunting` (195 against 194), `34:sp_plasma` (141 against 143), `09:sp_arctic` startup (depends on `Rnd`), `15:norm_2hk` (Cause E), `38:norm_5hp` (Cause F), and 27 rows with no explanation after finding R4.

## Where the evidence is

- Findings of the investigators: `handoff/mm/finding-R1.md` to `finding-R11.md`.
- Worker reports: `SDD/task-4.1-report.md`, `task-4.2-report.md`, `task-4.5a-report.md`, `task-5-report.md`.
- Reviewer rules: `handoff/mm/review-harness.md`. Review briefs: `handoff/mm/task-review-*.md`. Review reports: `handoff/mm/report-review-*.md`.
- Two investigators published private artifacts by mistake (R7 and R4; the links are in the ledger). Delete them only if the user asks.
