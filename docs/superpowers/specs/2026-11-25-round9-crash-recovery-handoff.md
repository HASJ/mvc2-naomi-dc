# Round 9 and the C port: state recovered after the terminals died (2026-11-25)

Written by Drone (#a182) from the agents' transcripts, the Facade logs and the worktrees. Times are local (UTC-3).

## What happened

At 17:46:32 the Facade terminal daemon (`ptyd`, pid 20356, up since 2026-11-20) went down and a new one (pid 35760) started two seconds later. The four agent terminals it hosted ended with it: Cable (#a177), Scout (#a178, exit code 143), Prism (#a180) and Meter (#a181). Cable did not fail on its own. The log (`~/.facade/extension/ptyd/ptyd.log`, lines 80-83) gives no reason for the daemon going down.

Nothing committed was lost. Every lane's work is on disk, uncommitted, in its worktree under `J:/Users/Dudu/Documents/Programas/XMvSF2/wt/`.

## Where each agent stopped

Markers: `[x]` done, `[/]` in progress, `[]` to do.

### Cable (#a177, Claude, supervisor of round 9 and of Meter)

- [x] Lane 9d (harness) landed: `8250ee6` v0.6.23.22.0, `63acbf5` v0.6.23.22.1.
- [x] Lane 9c (advantage, hit-stop model) landed: `df23e94` v0.6.23.23.0, `04644a3` v0.6.23.23.1. Ledger: 362 real rows, 303 explained, 59 open.
- [x] Upstream PR for `HOW_THE_GAME_WORKS.md`: https://github.com/gibletto/mvc2-naomi-dc/pull/25 (branch `docs/game-rules-with-sources`, worktree `wt/up-docs`).
- [x] Roadmap: the v0.6.50 row and section ("The tools ported to C") are written in the main checkout, not committed.
- [/] Lane 9a review fixes: Cable's Opus subagent in `wt/mm-run3` (at `63acbf5`, Scout's Python applied) died with Cable.
  - Its code, `handoff/task-9a-fix-report.md` (STATUS: DONE_WITH_CONCERNS), `handoff/causes-9a.json` and `handoff/causes-9a-remove.json` are written.
  - Its test runs passed as far as they got: 288 `move_editor` tests, `test_movelists` groups 1 and 2, and four classes of group 3 (`tools/tm3a.txt` to `tm3d.txt`: 18, 9, 6 and 10 tests). The last twelve classes (`tm3e.txt`) ran out of time one second before the crash and have no result. (An earlier version of this note gave them 288 passed tests; that count belongs to `handoff/t1.txt`.)
  - [x] The report's "## Tests" section and B2 table are filled in by Drone from the worker's output files. The worker's version is `handoff/task-9a-fix-report.before-supervisor.md`.
  - [/] The last twelve classes run once more, in two halves (`tools/tm3e1.txt`, `tm3e2.txt`).
- [/] Send the 9a fix delta to the reviewer as Part 2: sent to Watt (#m561, brief `review-9a-part2-brief.md`). It must cover Prism's finding from review 9c: 9a's model of the frame jump in `routine_run.py` refuses every real forward jump.
- [] Land 9a on `04644a3` (its worktree is two landings behind; apply the source files and regenerate).
- [] Review and land 9b when Scout's lane is finished.
- [] Commit Meter's steps 1 and 2 as separate commits when its step 2 report arrives.
- [x] The user's decision on the calculator port: design (a), a C interpreter that keeps the Python's structure.
- [] Name the frozen base to the C port's lead after round 9 lands.

Cable's rules, briefs, reviews and landing kit are in `.superpowers/sdd/2026-11-24-movelist-mismatch-fixes/` (ledger `progress.md`, `constraints.md`, `kit/`). Its last full state summary is in its transcript, `~/.claude/projects/j--Users-Dudu-Documents-Programas-XMvSF2-mvc2-naomi-dc/25df6700-de9a-4e11-96fa-4aee37bf3753.jsonl` (the summary dated 19:08Z).

### Prism (#a180, Claude, reviewer, read-only)

- [x] Review 9d, four parts (`review-9d.md`).
- [x] Review 9a: LAND AFTER FIXES, 2 blockers, 7 fixes, 5 notes (`review-9a.md`).
- [x] Review 9c: LAND AFTER FIXES, 0 blockers, 4 fixes, 8 notes (`review-9c.md`). Sent at 17:19.
- [/] Part 2 of 9a on the fix delta, then 9b. Prism was idle and waiting for these. Watt (#a184) has the role now and is on Part 2.

### Scout (#a178, agy, implementer)

- [x] Lane 9a in `wt/mm-run2` (at `7d171a4`). Superseded by the fix worktree `wt/mm-run3`; keep it only for comparison.
- [/] Lane 9b (shots) in `wt/mm-shot` (at `63acbf5`, gate base `kit/base-18.json`), brief `task-9b-brief.md`.
  - Items 1 to 7 of 9 are written up in `handoff/task-9b-report.md`: spawn flags, reaction 15 as KD, `shot_atck_no`, `shot_rearm` and others. 658 lines added over seven files under `tools/`.
  - Items 8 and 9 were in progress ("Tracing open rows"). The report's status line reads `STATUS: BLOCKED (in progress)`.
  - `handoff/causes-9b.json` is still `{}`.
  - Last test run, 17:45: 76 tests passed (`tools/tm2.txt`). `tools/tm1.txt` and `tools/tm3.txt` are empty, so those two runs have no result.
  - Left to do: items 8 and 9, the cause file, the gate, the "stale entries" and "Measure again" lists Cable asked for in #m543, and the final status line. Glide (#a185) continues the lane (#m560, brief `task-9b-continue-brief.md`).

### Meter (#a181, Claude, lead of the C port, v0.6.50)

Meter is still running. At 16:34 its session moved to a Claude Code background session (session `0b8e7052-fd15-4919-b71c-a77b51c485d1`, pid 21072), which the terminal daemon did not host. It was working at 18:05 with its two Sonnet workers. Its Facade identity is closed, and Cable, the agent it reports to, is gone, so its step 2 report has nowhere to go.

- [x] Plan, step 1 (scaffold `tools/c/`), Task 2 (`pyre` over PCRE2), Task 3 (`constants`, `pl_dat`), Task 4 (`c_data`), Task 5 (`csrc` part 1), Task 7 (`pyjson`).
- [/] Task 6 (the walker): done with 0 differences; Task 6b (where the replay lives, the tests' scratch folder) running.
- [/] Task 8 (`pyfloat`, exact float conversion, because mingw's `strtod` misrounds): running.
- [/] Step 3, `design-calculator.md`: written, recommends (a); waits for the user's decision.
- [] Step 2 report to the supervisor with the file list per commit.

Everything is uncommitted in `wt/tools-c` (untracked `tools/c/`, one `.gitignore` line). Plan and ledger: `.superpowers/sdd/2026-11-25-tools-c-port/plan.md` and `progress.md`. Cable's last answer to Meter: `from-cable-step1.md` in the same folder.

## Standing state of the main checkout

- Branch `feat/v0.6-training-mode` at `04644a3`. `main` at `7d171a4`. Nothing pushed except the upstream PR branch.
- Staged by the user, never to be committed by an agent: the two design docs. The roadmap also carries Cable's unstaged v0.6.50 edit.
- Worktrees of this round: `mm-harness2` (9d, landed), `mm-run2` (9a, superseded), `mm-run3` (9a fixes), `mm-adv2` (9c, landed), `mm-shot` (9b), `tools-c` (Meter), `up-docs` (PR). `abacus`, `filament`, `harbor`, `relay` and `visor` belong to other sessions.

## After the recovery: the user's assignment (2026-11-25, about 18:10)

Drone (#a182) is the supervisor of round 9 and of the C port, in Cable's place.

| Agent | CLI | Role | First brief |
|---|---|---|---|
| Drone #a182 | Claude | supervisor: plans, reviews, integrates, commits | this file and the two ledgers |
| Watt #a184 | Claude | reviewer, read-only (Prism's task) | `review-9a-part2-brief.md` (#m561) |
| Glide #a185 | agy | lane 9b, the shots (Scout's job) | `task-9b-continue-brief.md` (#m560) |
| Bit #a183 | Claude | lead of the C port, with two Sonnet 5.5 high implementer subagents he reviews | `bit-brief.md` in the C port's SDD folder (#m562) |
| Magneto #a188 | Codex | continues Meter's work: Drone reads this as a third implementer under Bit | `magneto-brief.md` in the C port's SDD folder (#m563) |
| Shuttle #a186 | Claude | no task | |

- [x] Calculator port: design (a).
- [/] Meter's background session (pid 21072) still writes in `wt/tools-c`. Bit is read-only there and writes `plan-calculator.md` until Meter hands over or ends. A note for Meter is in `from-drone.md`, the ledger and `from-cable-step1.md` of the C port's SDD folder; it may never read it. Stopping that session is the user's call.
- [] Land 9a after Watt's verdict, then review and land 9b, then the citation pass (Prism's N5) and the frozen base for the calculator port.

## Second crash (18:33 to 18:36) and the restart

- Cause: Windows ran out of commit memory. At 18:32:47 the System log has Resource-Exhaustion-Detector event 2004: `SWGR-Win64-Shipping.exe` (pid 23548) held 14.5 GB of a 35.7 GB commit limit. `pwsh` died with `OutOfMemoryException` at 18:32:49 and 18:33:34, Bit exited at 18:33:37, and at 18:36:49 the Facade daemon ended Watt, Glide, Shuttle and Magneto.
- The first crash (17:46) has no memory event in the Windows logs. Its cause is not shown.
- None of the stopped agents had written a file. Meter's background session (pid 21072) survived both crashes.
- [x] Agents started again at 19:05 by Drone (now `#a209`): Watt `#a210` (opus, xhigh), Bit `#a211` (opus, xhigh), Magneto `#a212` (gpt-6.2-sol, high), Glide `#a213` (Gemini 4 Neon High). All four were seen working on their briefs at 19:07.
- [x] The briefs address agents by name (`@Drone`, `@Bit`, `@Watt`, `@Glide`, `@Magneto`), because the numbers change at a restart.
- [/] 9a's last twelve test classes: the second six passed (16 tests, `tools/tm3e2.txt`); the first six run again in three parts (`tm3e1a.txt`, `tm3e1b.txt`, `tm3e1c.txt`).
