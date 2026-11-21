# Handoff 3: resync from recorded state, live journals, the seal, docs

Written 2026-11-21 for a fresh session. Branch `feat/playback-no-prepass`, worktree
`mvc2-naomi-dc/.claude/worktrees/feat-playback-no-prepass`. Read `2026-11-21-playback-resync-plan.md` first (the
user's four decisions and the design). This handoff replaces handoff 2's step 3 item 1, which is done. Its items 2-4
and step 4 still hold, with the changes below.

## Done since handoff 2

- `v0.6.17.0.2` (`06134f1`), perf: the journal deflates and writes on a writer thread (`training_resync.c`).
  - The game thread compares and copies the changed pages, builds the record and queues it.
  - The queue is FIFO, bounded at 128 MB of raw bytes, and waits when full. It never drops a record.
  - `trrs_journal_close(1)` drains the queue and joins the thread. `close(0)` discards the queue.
- `v0.6.17.0.3` (`13ece05`), refactor: the RAM write watch keeps one dirty bitmap per consumer (`naomi_board.c`,
  `naomi_host.h`).
  - The API is `naomi_ram_dirty_enable`/`disable`/`take`/`clear`, with `NAOMI_DIRTY_SAVESTATE` and `NAOMI_DIRTY_JOURNAL`.
  - Each `GetWriteWatch` reset ORs its pages into every enabled consumer's bitmap, so savestates and the journal
    no longer hide pages from each other. `savestate.c` uses it.
  - A restart marks every page dirty.
- `v0.6.17.0.4` (`94acd4f`), perf: the journal compares only the RAM pages its bitmap marks dirty.
  - For `.data`/`.bss`, it compares against a raw shadow first and runs `zero_handles` only on the pages that
    differ. Any change in `host_handle_count()` forces the full path.
  - Verification: test runs (`host_is_headless()`) also do a full compare on every record. A missed page logs
    `JOURNAL fast compare missed page %u at check %u` and marks the journal bad. `MVC2_JOURNAL_VERIFY=0/1` overrides
    the default.
- Measured on the resync case, 43 records, 14,735,876 bytes (unchanged by these commits):
  - Game thread per record: 23 ms average and 164 ms worst at first; 1.3-1.7 ms average now. The worst, 10.6-11.5 ms, is the
    base record only.
  - Disk: 23.4 MB per minute of fight. 121 of 8192 RAM pages are compared per record.
- Verified headless: `resync` passes with verification on and off. The full `--session-check` gives `PASS all`.
  `--takeover-test` and `--savestate-check` pass.
- Not yet tested:
  - A savestate save or load while a journal is open. The takeover journal below is the first test that does this.
  - A restart during a recording.
  - The 3DS and Linux builds (they have no write watch and fall back to the full compare).

## Next: live journals (`feat:`, minor)

The code is read; this is the design. All of it is in `ports/port/training/training_rec.c` unless named.

- **Live sessions.**
  - `trsess_live_begin` (~line 889): after `make_live_dir()`, if `live_dir[0] != 0`, call
    `trsess_rec_journal("<live_dir>/session.journal")`.
  - A journal that fails to start is logged, and the session goes on recording without one.
  - Training started from the game's menu also goes through `trsess_live_begin` (`versus_rec.c:92`). Netplay never
    does (`training_allowed` refuses when `ggpo_glue_is_active()`), so no other path needs a journal.
- **Derived sessions** (`trsess_rec_begin_derived`, ~line 930). There are two callers:
  - a takeover (`take_rec_start`, `training_play.c:230`);
  - a slot load (`slot_load_derived` -> `trsess_live_begin_derived`, `training.c:540`).

  The folder comes later (`trsess_live_adopt` -> `make_live_dir`), so journal to one fixed temporary path, for example
  `replays/training/derived.tmp.journal`. Make `replays/training` first. `fopen("wb")` truncates, so nothing piles up.
- **Moving the temporary journal.** It cannot be renamed in `trsess_live_adopt`, as handoff 2 says: the writer thread
  holds it open, and Windows will not rename an open file.
  - Record in `training_rec.c` that the journal is at the temporary path.
  - In `trsess_live_end`, after `trsess_rec_take()` (which closes it with keep), rename it to
    `<live_dir>/session.journal`.
- **Deleting.**
  - A takeover that is not kept already deletes its journal: `take_rec_stop` -> `trsess_rec_finish(NULL)` ->
    `close(0)`.
  - In `trsess_live_end`, delete the journal:
    - when the session never reached the fight (`!fight`), before `RMDIR(live_dir)`, or the folder won't be empty;
    - when `frames == 0`;
    - when the save failed.
  - Remember the journal path before `trsess_rec_take` clears the recorder, because the journal module resets `J`
    on close.
- **No journal on:** re-simulation (`trsess_rec_begin` at ~line 1241) and the check cases that call `trsess_rec_begin`
  directly. Both already skip it, because only the live and derived paths start one.
- **Tests.**
  - Every self-test case that calls `trsess_live_begin` (`derivedlive`, `keptslot` and others in
    `training_rec_check.c`) now records a journal with verification on. A takeover journal is written while playback
    takes and loads savestates, which covers the untested case above.
  - Add checks that the journal ends up as `<folder>/session.journal` for a kept session, kept takeover and slot
    load. Add checks that it is gone when the session is dropped or never reaches the fight, and that no
    `derived.tmp.journal` is left behind.
  - Run the full `--session-check` (must be `PASS all`, with no `fast compare missed` line) and `--takeover-test`.
- **A gap to settle in the seal step.** A crash mid-session leaves `<folder>/session.journal` with no `session.mvc2t`,
  at 23 MB per minute of fight. Startup could delete those.

## Then

Handoff 2's step 3 item 3 (the background seal process) and item 4 (verify), then step 4 (docs), as written there. In
the docs, also mention the writer thread, the per-consumer write watch and `MVC2_JOURNAL_VERIFY`.

## Rules

- Every commit bumps the version: `python tools/version.py bump fix|minor|major`. `VERSION` holds the `v`, so the
  subject is `$(cat VERSION) kind: ...`. Run `python tools/version.py tag` after committing.
- Make small separate commits, with no Claude co-author trailer.
- Implementation goes to Sonnet `worker` subagents (model sonnet, effort high), and the main session reviews and
  commits. The briefs used so far:
  - name the files and functions;
  - give the exact build, install and headless-run commands;
  - require quoted `JOURNAL` and `PASS`/`FAIL` lines;
  - require a verified/unverified split.
- Build and install into the worktree's `ports/build-dist`, and check that `build-dist/mvc2dc.exe` matches
  `build/mvc2dc.exe`.
- Headless runs stay hidden and minimized (`.agent/rules/headless-test.md` at the workspace root). Use
  `MVC2_SESSION_CHECK_ONLY=<case>` to run one self-test case. `ports/build-dist/vmu_save_A1.bin` must exist for
  `keptslot`.
- Keep files LF.
