# Handoff 2: resync from recorded state, steps 3 and 4

Written 2026-11-21 for a fresh session. Branch `feat/playback-no-prepass`, worktree
`mvc2-naomi-dc/.claude/worktrees/feat-playback-no-prepass`. Read `2026-11-21-playback-resync-plan.md` first (the
user's four decisions and the design); the first handoff has the background.

## Done

- `v0.6.16.10.4` (`4ac767e`): `--session-check` case `resync` (`check_resync`, `training_rec_check.c`).
- `v0.6.17.0.0` (`9c840eb`): the core, in `ports/port/training/training_resync.c/.h`:
  - The image: RAM, `.data` and `.bss` in 4 KB pages, plus one extra page holding the nlmath random word (not hashed).
  - The journal: `trsess_rec_journal(path)`. `trrs_journal_note` is called from `rec_check` in `training_rec.c`.
    `trsess_rec_take`/`finish(path)` keep the file; `finish(NULL)` and a new `trsess_rec_begin` delete it.
  - The `.mvc2t` v4 resync section (`load_resync`, `trsess_save`).
  - `PB_SOURCE.resync` and `verify()` in `playback.c`; the hook is `trrs_resync`, set in `session_src` in
    `training_play.c`.
  - `trsess_seal(path, journal)`, which does not delete the journal.
- Verified headless: `resync` passes, the full `--session-check` gives `PASS all`, and `--takeover-test` passes on
  `ports/build-dist/replays/local_2026-11-21_033528.mvc2r` (copied from the main checkout). The worktree's
  `ports/build-dist` needs `vmu_save_A1.bin` (copied from the main checkout), or `keptslot` stops at the card's
  question.
- Measured in the test:
  - Journal: 43 records, 14.7 MB at deflate level 1; writing a record takes **23 ms on average and 164 ms at worst**.
  - Seal: one point, a full state of 9.0 MB at level 6. Sealing took 2.4 s, and 1.4 s for an unchanged session.

## Step 3 (`feat:`, minor): live recordings and the background seal

1. **Journal cost first.** 23 ms a record is more than a 16.7 ms frame, so a live session would stutter every second.
   - Keep only the page compare and copy on the game thread, building the raw record.
   - Deflate and write it on a writer thread (SDL3 threads, a bounded queue), and wait for the queue to empty on
     close.
   - Measure the game-thread ms per record (aim for a few ms) and the journal's MB per minute of fight.
   - If disk use is too high for long sessions, report the numbers before changing the design.
2. **Journal on live recordings.**
   - `trsess_live_begin`: after `make_live_dir`, write `<live_dir>/session.journal`.
   - `trsess_rec_begin_derived` (a kept takeover in `training_play.c` and `slot_load_derived` in `training.c`): the
     folder comes later, so use a temporary journal under `replays/training/` and move it into the folder in
     `trsess_live_adopt`.
   - A recording that is not kept deletes it. In `trsess_live_end`, a session that never reached the fight must
     delete the journal before `RMDIR`.
   - Re-simulation and check recordings take no journal.
3. **Background seal.**
   - When `trsess_live_end` saves a session that has a journal, start the same exe with `--session-seal <session
     path> --journal <journal path>`, plus `--dc` if this run is the Dreamcast version (find how `main_sdl.c` knows).
   - Start it hidden and without focus: `CreateProcess` with `CREATE_NO_WINDOW`, `SW_HIDE` and `MVC2_HEADLESS=1`
     (the game then creates its window hidden), and `SDL_WINDOW_ACTIVATE_WHEN_SHOWN=0`.
   - Give it its own log: extend `MVC2_LOG` in `ports/port/naomi/naomi_board.c` (today only "0" means anything), so
     that a value other than "0" or "1" is a log path; use `<live_dir>/seal.log`.
   - Do not start it in test runs (`host_is_headless()`).
   - Add `--session-seal` to `start.c`'s option list (`{ "--session-seal", 1 }`, and `--journal`) and to the
     `test_run` list in `main_sdl.c`.
   - The CLI calls `trsess_seal`, logs `SESSION_SEAL PASS points=N` or `FAIL`, and deletes the journal when done.
   - Check that a headless run writes nothing the parent owns (`mvc2.cfg`, VMU saves), and that
     `uri_ipc_try_forward_cli` does not forward these args (it forwards only a join URI).
4. **Verify.**
   - Extend the self-test where it can: a `derivedlive`-style case gets a journal and seals.
   - Do one end-to-end headless run: record a live session in a test run (`--training` with `MVC2_PRESS`, or
     `check_derived_live`'s helpers) and run `--session-seal` on it as a separate hidden process.
   - The `SESSION_SEAL` line must show 0 points for a clean session.

## Step 4 (`docs:`)

- Update `ports/README.md`: what session files hold, `--session-seal`, and `MVC2_LOG` as a path.
- Update the roadmap's playback line in `docs/Ultimate Marvel vs Super Capcom 2.md`.
- Update the `training-session-playback` record in `.agent/knowledge.json` with the knowledge CLI `remember`, under
  1500 characters (see `J:/Users/Dudu/.agents/skills/repo-knowledge/references/entry.md`).
- Say that a desync is now corrected from the recorded state where the seal found one, and that a session played
  before its seal ends, or with no journal, behaves as before.

## Later

Match replays (`.mvc2r`) get the same mechanism; that is the user's decision 4.

## Rules

- Every commit bumps the version: `python tools/version.py bump fix|minor|major`. `VERSION` already holds the `v`,
  so the subject is `$(cat VERSION) kind: ...`. Run `tag` after committing.
- Make small separate commits, with no Claude co-author trailer.
- Build and install into the worktree's `ports/build-dist`.
- Headless runs stay hidden and minimized (`.agent/rules/headless-test.md` at the workspace root); the result is the
  `PASS`/`FAIL` line in `mvc2.log`.
- The user asked for the implementation to go to Sonnet `worker` subagents. Keep files LF.
