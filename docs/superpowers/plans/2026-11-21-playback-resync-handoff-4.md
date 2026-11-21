# Handoff 4: stale journals, the verify question, docs

Written 2026-11-21 for a fresh session. Branch `feat/playback-no-prepass`, worktree
`mvc2-naomi-dc/.claude/worktrees/feat-playback-no-prepass`. Read `2026-11-21-playback-resync-plan.md` (the user's four
decisions and the design), then handoff 3 for the journal's background. This handoff replaces handoff 3's "Next" and
"Then" sections: both are done except the items below.

## Done since handoff 3

- `v0.6.17.1.0` (`fcd7aa8`), feat: live and derived sessions write a journal (`training_rec.c`).
  - A live session journals into `<live_dir>/session.journal` (`trsess_live_begin`).
  - A derived session (a kept takeover or a slot load) starts `replays/training/derived.tmp.journal` in
    `trsess_rec_begin_derived`, so a takeover's journal covers the frames recorded before it is kept. A worker first
    started it in `trsess_live_adopt`, which left the checks recorded in between with no records; it was moved.
  - `trsess_live_end` renames the temporary journal into the folder when the session is saved, and deletes the
    journal when the session never reached the fight, has no frames or fails to save. `trsess_rec_finish` clears
    the temporary-path flag.
  - The self-test cases `derivedlive`, `playcopy`, `keeptake` and `leadin` check where the journal ends up and that no
    temporary one stays (`journal_ok` in `training_rec_check.c`).
- `v0.6.17.2.0` (`eab72b9`), feat: the background seal.
  - `trsess_live_end`, after the save and the rename, calls `trsess_seal_spawn` (`training_resync.c`, Windows only,
    a logging stub elsewhere). It starts the same exe with `--dc` or `--arcade` (`game_is_dc()` in `start.c`), `--config`
    if given, `--session-seal <abs session> --journal <abs journal>`. Environment: the parent's, minus `MVC2_FRAMES`
    and `MVC2_SEAL_AFTER`, plus `MVC2_HEADLESS=1`, `SDL_WINDOW_ACTIVATE_WHEN_SHOWN=0` and `MVC2_LOG=<folder>/seal.log`.
    Flags: `CREATE_NO_WINDOW`, below-normal priority, `SW_HIDE`. It is not started when `host_is_headless()` unless
    `MVC2_SEAL_AFTER=1`.
  - `--session-seal` (`trsess_seal_cli`) logs `SESSION_SEAL PASS points=N` and deletes the journal, or logs `FAIL`, keeps
    the journal and exits 1. The caller picks the program; the mode and the character data are not read from the
    session file.
  - `MVC2_LOG`: a value other than `0` and `1` is the log's path (`naomi_board.c`).
  - `host_no_save` (`nl_am.c`, `dc_vmu.c`) stops the seal process writing `backup.bin`, `eeprom.bin` and the VMU file;
    it also skips `uri_ipc_listen_start`, so the parent's `mvc2_ipc.port` stays. `mvc2.cfg` was already skipped in
    test runs.
  - `--session-playcheck <session>` (`trsess_playcheck_cli`) plays a session as it is, with its points, and logs
    `SESSION_PLAYCHECK PASS mismatches=0 resyncs=N`.
  - Test hook: `MVC2_RESYNC_KEEP=<prefix>` makes the `resync` case keep its pre-seal pair as `<prefix>.mvc2t` and
    `<prefix>.journal`.
- Verified headless from `ports/build-dist` (worker runs, hidden and minimized):
  - A clean live session seals as a separate process with `points=0`, the journal is deleted and the file is
    byte-identical.
  - The auto-spawn (`MVC2_SEAL_AFTER=1`) wrote `seal.log` with `PASS points=0` and left no journal.
  - The desynced pair from `resync` seals with `points=1`; `--session-playcheck` on it gives `PASS mismatches=0 resyncs=1`.
  - Full `--session-check` ends `PASS all` with no `fast compare missed`; `--takeover-test` and `--savestate-check` pass.
- Not tested: the Linux and 3DS builds, non-ASCII paths in the spawner, a failed save or rename in
  `trsess_live_end`, a crash during the seal, the menu-started training path.

## Status (later on 2026-11-21)

Items 1 to 3 below are done. Item 4 is still open.

- 1: the user chose the fastest answer. `--session-verify` is unchanged, and the docs name `--session-playcheck` as
  the check for a sealed session.
- 2: `v0.6.17.2.2` (`469fb4d`), `trsess_clean_stale_journals` (`training_rec.c`, Windows only), called in `main_sdl.c`
  after `start_game` and not in the seal. The self-test case `stale` passes, and so does the full `--session-check`
  (`PASS all`). A boot removed planted files. Not tested: two instances racing for real, and the Linux and 3DS
  builds.
- 3: `v0.6.17.2.3` (`0a25436`), `ports/README.md`, the roadmap, and the knowledge record.

## Open

1. **`--session-verify` on a sealed session that needed points fails.** It gives `SESSION_VERIFY FAIL mismatches=1`:
   `trsess_resim` re-simulates the input log from the start and ignores the resync points. It still passes for clean
   sessions. This is a decision for the user: make verify resync-aware, or document that `--session-playcheck` is the
   check for a sealed session. Ask before changing it.
2. **Stale journals (`fix:`).** A crash mid-session leaves `<folder>/session.journal` with no `session.mvc2t` (about 23 MB
   per minute of fight) and possibly `replays/training/derived.tmp.journal`.
   - At startup, delete `derived.tmp.journal` and any `session.journal` whose folder has no `session.mvc2t`. Keep a
     journal beside a `session.mvc2t` (a seal that crashed may be retried).
   - Another instance may be recording: a delete that fails on Windows because the file is open must be ignored.
   - Test it in `--session-check` with a planted folder.
3. **Docs (`docs:`)**, step 4 of handoff 2:
   - `ports/README.md`: what session files hold, `--session-seal`, `--session-playcheck`, `MVC2_LOG` as a path,
     `MVC2_JOURNAL_VERIFY`, `MVC2_SEAL_AFTER`, the journal's writer thread, the per-consumer write watch, the journal's
     disk cost (23 MB per minute of fight).
   - The roadmap's playback line in `docs/Ultimate Marvel vs Super Capcom 2.md`.
   - The `training-session-playback` record in `.agent/knowledge.json`, with the knowledge CLI `remember`, under 1500
     characters (see `J:/Users/Dudu/.agents/skills/repo-knowledge/references/entry.md`).
   - Say that a desync is corrected from the recorded state where the seal found one, and that a session played before
     its seal ends, or with no journal, behaves as before.
4. **Later:** match replays (`.mvc2r`) get the same mechanism (the user's decision 4).

## Rules

- Every commit bumps the version: `python tools/version.py bump fix|minor|major`. `VERSION` holds the `v`, so the
  subject is `$(cat VERSION) kind: ...`. Run `python tools/version.py tag` after committing. Do not push anything.
- Make small separate commits, with no Claude co-author trailer (the user's `CLAUDE.md` forbids it).
- Implementation goes to Sonnet `worker` subagents (model sonnet, effort high); the main session reviews and commits.
  `SendMessage` to a running worker was denied in the last session, so send a fresh worker with a complete brief.
  Briefs name the files and functions, give the exact build, install and headless-run commands, require quoted
  `JOURNAL`, `SESSION_SEAL` and `PASS`/`FAIL` lines, and a verified/unverified split.
- Build and install into the worktree's `ports/build-dist`, and check that `build-dist/mvc2dc.exe` matches
  `build/mvc2dc.exe`.
- Headless runs stay hidden and minimized (`.agent/rules/headless-test.md` at the workspace root), and need
  `MVC2_FRAMES=100000000` or they run as a plain boot. `ports/build-dist/vmu_save_A1.bin` must exist for `keptslot`.
  Use `MVC2_SESSION_CHECK_ONLY=<case>` to run one self-test case.
- Keep files LF.
