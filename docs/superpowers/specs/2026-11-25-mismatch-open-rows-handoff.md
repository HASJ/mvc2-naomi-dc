# Handoff: the 87 open mismatch rows (item 3 of v0.6's close)

Written 2026-11-25 by the supervisor session that closed the movelist mismatch plan. The user stopped this work before any worker started and asked for this handoff. This file is untracked and is never staged.

You are the supervisor. You plan, review, integrate and commit. Workers implement. Markers: `[x]` done, `[/]` in progress, `[]` to do, `[-]` deferred. Update the markers in this file as items advance.

## Goal

Of the 374 real rows of `docs/movelists/mismatches.json`, 287 have a cause entry in `docs/movelists/mismatch_causes.json` and 87 are open (an empty Cause cell in `docs/movelists/mismatch_triage.md`). Bring each open row to one of three end states:

1. **It agrees**: a rule the game's code shows makes the computed numbers equal the measured ones.
2. **It has a cause entry** (`situational` or `residual`), proven by code lines, and by a trace where the code alone does not settle it.
3. **It stays open**, with the trace lines and code lines read and what they rule out.

Nine cause workers (6a to 6i) read these rows on 2026-11-24 and 25 without changing the model and without traces. This round has both.

## State when this was written

- `feat/v0.6-training-mode` holds the whole mismatch plan and was fast-forwarded into `main` at the user's request (see the ledger, `SDD/progress.md`, for the commit). Nothing is pushed.
- The previous handoff, `docs/superpowers/specs/2026-11-24-movelist-mismatch-fixes-handoff.md`, has the close of the plan, its verification and the "For the user" list. Its follow-up list is this handoff's work.
- No worktree of this round exists. Four were made at `d1ad200` and removed unused when the user stopped the round. `abacus`, `filament`, `harbor`, `relay` and `visor` under `XMvSF2/wt/` belong to other sessions: never remove them.
- The disk `J:` was 95% full (55 GB free). Each worktree with an installed game takes about 700 MB.

## Paths

- `SDD` = `.superpowers/sdd/2026-11-24-movelist-mismatch-fixes/` (git-ignored, kept): the ledger `progress.md`, `constraints.md` (rules for every worker), every brief and report, `kit/`.
- `WT` = `J:/Users/Dudu/Documents/Programas/XMvSF2/wt/`.
- `SDD/kit/mk_briefs9.py [HEAD]` writes the four briefs below (`SDD/task-9a-brief.md` to `task-9d-brief.md`). They are written already for `d1ad200`; rerun it with the commit you make the worktrees at.
- `SDD/kit/land.sh`, `SDD/kit/causes_add.py`, `SDD/kit/port_checks.ps1`, and the gate base `SDD/kit/base-17.json` (`mismatches.json` has not changed since it was taken).

## Round 9 as started on 2026-11-25 (12:55)

The user set the roles: Cable (`#a177`, this supervisor) orchestrates, Prism (`#a180`, Claude Opus 5.5 high) reviews, Scout (`#a178`, agy, Gemini 4 Neon high) and Gimbal (`#a179`, Codex, GPT-6.2-Sol high) implement. If the usage of Scout and Gimbal ends, two `worker` subagents on Opus medium replace them.

Two implementers, so the four lanes run as two waves, and Prism reviews each lane's diff and cause entries before it lands:

- [/] Wave 1: 9d to Gimbal in `WT/mm-harness2`, 9a to Scout in `WT/mm-run2`, both at `7d171a4`, gate base-17.
  - [x] 9d: landed at 15:40 as `8250ee6` (`v0.6.23.22.0`, the harness, nine overrides, the measurements) and `63acbf5` (`v0.6.23.22.1`, pages, report, 28 cause entries). Four review passes by Prism (`SDD/review-9d.md`); the last fixes were done by an Opus medium `worker` subagent and the supervisor, since Gimbal was near its limit. Ledger: 309 explained of 374, 65 open. New gate base `SDD/kit/base-18.json`. Cited traces are kept in `SDD/traces-9d/`. The port was rebuilt and installed in the main checkout.
  - [/] 9a: Scout reported at 15:48. Prism's review (`SDD/review-9a.md`): land after fixes, 2 blockers (the job split of four moves hides measured rows; 39 kept entries describe values the lane changed). An Opus medium worker does the fixes in `WT/mm-run3` (at `63acbf5`, Scout's seven Python files applied; brief `SDD/task-9a-fix-brief.md`). `WT/mm-run2` is Scout's original and is only a source now. Prism's 9c note N1 goes into the Part 2 review: `routine_run.py`'s `% 20` rule refuses every real forward jump. Not landed; it lands on `04644a3` or later, with the report files regenerated.
  - Follow-ups of 9d, not in this round: `pass_timeout` is stored but `tools/gen_movelists.py` (about line 1973) does not read it, so a cut pass would show as an ordinary number (no stored line has the note today); the calculator gives KD where the game gives HKD (reaction 21) for `27:sp_shouryuu:HP` and `29:sp_headcrush:*`; `04:sp_illusion:*` has an entry for its ninth active tick, but its Wall and Launch tags are not explained.
- [/] Wave 2, both at `63acbf5`, gate base-18:
  - [x] 9c: landed 2026-11-25 as `df23e94` (`v0.6.23.23.0`, the hit-stop model and the prm-clear rule) and `04644a3` (`v0.6.23.23.1`, the report and entries). 12 rows agree, 14 of the lane's rows stay open with leads (`WT/mm-adv2/handoff/task-9c-report.md`), no new entry. Ledger: 362 real rows, 303 explained, 59 open. Gate base is now `SDD/kit/base-19.json`. Follow-ups: 66 ledger citations point at lines of `frame_data.py` and `rearm.py` that moved (re-point in one pass after 9a lands); one stepper should serve both models of `pl_frame_jump`; Doctor Doom's Photon Shot hit column is settled by reading (`SDD/review-9c.md`, N7), its block gap is not.
  - [/] 9b: Scout in `WT/mm-shot`, dispatched 15:55.
- Gimbal (Codex) is near its usage limit until 18:07 and has no task.

The main checkout was switched from `main` to `feat/v0.6-training-mode` at the same commit for the first landing; `main` stays at `7d171a4`. The user's two docs are staged, which `land.sh` refuses, so landings commit by explicit path (`git commit -m ... -- <files> VERSION`), and the patch is applied with plain `git apply` so the index is not touched.

## The four lanes

Each lane touches its own files, so the four can run at once, one worktree each. Workers are Claude `worker` agents with `model: opus` and `effort: medium` (the user's choice on 2026-11-24; Codex and Gemini were spent).

| Lane | Worktree | Rows | Files |
|---|---|---|---|
| 9a, the routine run | `WT/mm-run2` | 26: `open-special` 9, `open-hyper` 6, `mixed` 4, `startup` 4, `recovery` 3 | `routine_run*.py`, `code_timing.py`, the timing part of `gen_movelists.py` |
| 9b, shots | `WT/mm-shot` | 26: `adv-proj` 8, `proj-hyper` 12, `proj-special` 6 | `shot_hit.py`, the spawn and shot parts of `frame_data.py` and `gen_movelists.py` |
| 9c, the advantage | `WT/mm-adv2` | 24: `adv-special` 16 and 8 of `adv-normal` | `rearm.py`, `compute_advantage`, the advantage part of `gen_movelists.py` |
| 9d, the harness | `WT/mm-harness2` | 11: `chain` 5 and 6 of `adv-normal` (`10:norm_5hk`, `15:norm_2hk`, `30:norm_5hp`, `35:norm_5hp`, `35:norm_5hk`, `35:norm_2hp`), plus the measure-again list and Headcrush | `tools/movelist_measured.txt`, `training_measure.c`, `measure_movelists.py`, `src/dc/training_api.c`, `measure`/`setup` fields of the overrides |

The briefs hold the items of each lane, taken from the "Fixable" and "Measure again" sections of `SDD/task-6a-report.md` to `task-6i-report.md` and from items 4 to 6 of `SDD/task-4.6-report.md`. Every lane may trace its rows: the harness lane owns `tools/movelist_measured.txt`, and the three code lanes copy it before a trace run and put it back after.

## Checklist

- [x] Check the context and the usage limits before dispatching (CLAUDE.md). Fresh context; the two implementers draw on Gemini and Codex quotas, not Claude's.
- [/] (wave 1 done: `mm-harness2`, `mm-run2` at `7d171a4`; `mm-shot`, `mm-adv2` are made at the head after wave 1 lands) Make the worktrees at the branch head: `git worktree add --detach WT/<name> <HEAD>` for the four names above.
- [/] (wave 1 done) Give each worktree the installed game, so traces run: copy `ports/build-dist/disc/` (728 files), `mvc2dc.exe`, `SDL3.dll`, `mvc2.cfg`, `movelists/` and `patches/` into `WT/<name>/ports/build-dist/`. Copy, never link: removing a worktree would delete through a link.
- [x] (2026-11-25 12:57, exit 0, log `WT/mm-harness2/handoff/build.txt`) Configure, build and install the port in `WT/mm-harness2` only (it changes C files): `cmake -G Ninja -S ports -B ports/build -DCMAKE_C_COMPILER=gcc -DCMAKE_PREFIX_PATH="J:/Users/Dudu/Documents/Programas/XMvSF2/mvc2-naomi-dc/ports/build-deps/SDL3-3.4.2/i686-w64-mingw32"`, then `cmake --build ports/build` and `cmake --install ports/build --prefix ports/build-dist`, in `pwsh` with `C:\msys64\mingw32\bin` first in `$env:PATH` (about eight minutes; this worked on 2026-11-25).
- [/] (wave 1 dispatched 12:55: 9d to Gimbal, 9a to Scout) `mkdir WT/<name>/handoff` in each, run `python SDD/kit/mk_briefs9.py <HEAD>`, and dispatch the four workers in the background, each told to read its brief.
- [] Land each lane when it reports, harness first if it changed `tools/movelist_measured.txt` (the other lanes' gate lines depend on it). The recipe is below.
- [] After the last landing: one full Python run (30 modules, about 65 minutes) in a clean worktree, and the 15 port checks if a file under `src`, `ports`, `include` or `data` changed. Ask the user before each (the user's rule of 2026-11-24 on long runs).
- [] Remove the four worktrees, after comparing their files with the commits.
- [] Update the roadmap's "Leftover rows" item (`docs/Ultimate Marvel vs Super Capcom 2.md`, v0.6, the count lines and the `[M]` line), the ledger, this file, and the memory note `v06-work-queue.md`.

## Landing recipe

1. `git -C WT/<name> diff -- tools ports src > "$TEMP/p.patch"`, then `git apply --3way "$TEMP/p.patch"` in the main checkout and `git restore --staged .`.
2. `MVC2_SKIP_HOP_TRACE=1 python tools/gen_movelists.py > "$TEMP/gen.txt" 2>&1`, `python tools/gen_movelists.py --check`, `python tools/mismatch_triage.py gate --base SDD/kit/base-17.json` (or the newest base). Every gate line must be one the report explains.
3. `python SDD/kit/causes_add.py WT/<name>/handoff/causes-9X.json` (`--replace` for a corrected entry, `--only=K,K` for part of it). Drop the entries of rows that now agree. Then `python tools/mismatch_triage.py ledger`.
4. Two commits: code and tests (`minor` for a new rule, `fix` for a correction), then the regenerated report and the cause entries (`fix`). `bash SDD/kit/land.sh - <short HEAD> minor|fix "<subject without version>" <files>` bumps, commits and tags; it checks that the branch is `feat/v0.6-training-mode`, so edit its branch line if the work continues on another branch. It adds whole files: when a file also holds the user's uncommitted edit, stage your blob with `git hash-object -w` and `git update-index --cacheinfo` and commit by hand.
5. Copy `docs/movelists/mismatches.json` to the next `SDD/kit/base-N.json` and append a line to `SDD/progress.md`.

## Rules that bind this work

- **Only the supervisor commits.** Workers never commit, tag, stash, reset, move a branch or edit `VERSION`.
- **Every commit bumps the version** (`python tools/version.py bump ...`, `VERSION` staged, subject starts with the version, then `python tools/version.py tag`). If the tag exists, stop and tell the user. No `git tag -f`, no push, no rewritten commits, no `Co-Authored-By` trailer.
- **Never stage** `docs/Ultimate Marvel vs Super Capcom 2 - Character balance.md`, the user's own unstaged lines in the roadmap, untracked files under `docs/superpowers/`, or `.agents/`.
- **Abyss** (`18`, `19`, `1a`) is out of scope.
- **A fix is a rule the game's code shows**, with `file:line`. No number is fitted. A guess is not a cause, and a wrong cause is worse than an open row.
- **The game runs hidden**, only through `tools/measure_movelists.py` (traces too) and the port checks. Never start `mvc2dc.exe` from a shell. No window takes the focus. `pwsh`, never `powershell.exe`.
- **Foreground commands only in worker briefs.** On 2026-11-25 two workers stalled when their background test runs died. The briefs split `test_movelists` into three foreground runs of about ten minutes.
- **Name the pinning tests in every brief.** On 2026-11-25 a full run found 26 stale tests, because yesterday's briefs told workers to skip `test_movelists`. The round-9 briefs require the three split runs plus `test_flash_call`, `test_state_groups` and `test_editor`.
- **`cmd /c start /wait` returns 0 whatever the game returns.** `SDD/kit/port_checks.ps1` passes the code through and reads the `PASS` line of `mvc2.log`.
- **Fewer test runs:** run a test once, do not repeat a worker's run.
- **Main moved once at the user's request.** A later move is a new decision: ask first.
- Writing: plain declarative sentences, no em dashes; rules cite `file:line`; character names are checked against `include/fighter.h`.
