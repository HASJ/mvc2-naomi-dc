# Handoff: playback that never shows a desync (resync from recorded state)

Written 2026-11-21 at the end of a long conversation, for a fresh session to implement. Branch
`feat/playback-no-prepass`, worktree `mvc2-naomi-dc/.claude/worktrees/feat-playback-no-prepass`, from `d1bb640`.

## Where things stand

- `v0.6.16.10.0` (`1218b05`): session playback opens at the fight without running the whole session first. Keyframes
  are taken and hashes checked as frames first run (as replays already did); a session that does not re-simulate
  opens and its bar shows `DESYNC` from the first mismatch. A seek of `PB_PROGRESS_MIN` (1200) frames or more calls
  `pb_set_progress`'s callback (`main_sdl.c` `play_progress`, "LOADING n%"). `--session-check` passes (`PASS all`),
  `--takeover-test` passes. The LOADING screen is not verified in a drawn window (headless skips it).
- `v0.6.16.10.1` (`523e83e`): README, roadmap line and knowledge record updated to match.
- The worktree has its own `ports/build` and `ports/build-dist` (disc is a junction to the main checkout's
  `ports/build-dist/disc`; old patches copied into `ports/build-dist/patches`).

## The requirement

The user: **"desync is unacceptable. it has to resync or never desync at all."** Asked how, the user chose **resync
from saved states**: the recording carries game state, and playback that disagrees with a recorded checksum loads the
recorded state and carries on correctly. A `DESYNC` on the bar is not an acceptable end state.

## Findings (verified 2026-11-21)

- `--session-verify` on all 13 sessions in the main checkout's `ports/build-dist/replays/training/`: the 7 recorded
  since the checksum fix `c926b63` (2026-11-20 20:57) pass, including the 14-minute `2026-11-21_122215` (50,238
  frames, passes twice; an older note saying it fails is stale). `2026-11-20_165204` and `2026-11-20_192711` "desync"
  at frame 60 because their checksums use the pre-`c926b63` formula. `2026-11-21_055331` to `061316` cannot boot:
  their character data is not in `archive/`.
- So no current recording desyncs; the guarantee is what is missing. The file holds only inputs, events and
  checksums, so nothing can correct a run that goes wrong.
- **What can go to disk.** A `SAVESTATE` (`ports/port/sys/savestate.c`) cannot: the game coroutine's stack and
  subsystem buffers hold process pointers. What is portable is exactly what `trsess_hash` / `savestate_game_hash`
  covers: emulated RAM (`NAOMI_RAM_BASE`, `NAOMI_RAM_SIZE`) and the game program's `.data` and `.bss`
  (`board_program()->span`), with words equal to a library handle skipped (`host_handle_is`, see
  `hash_block_hostless`). It verifies across processes, so it restores across them. 37.9 MB raw.
- **Sizes, measured on `2026-11-21_122215`** (dumps of RAM + .data + .bss every 600 frames, zlib level 6): one full
  state 5.8 to 8 MB; the 4 KB pages changed in 10 s average 80 pages, 143 KB compressed (3.5 MB at most); all of them
  over the 14 minutes 11.5 MB. The session file is 39 KB today; match replays are about 5 KB per minute.
- `miniz` (deflate, compressor included) is in the tree under `ports/port/ext/libchdr/deps/miniz-3.1.2/`.

## Open decisions: ask the user before building

1. **When states are stored.**
   - (a) Always: changed pages every N seconds (about 12 MB per 14 minutes at 10 s).
   - (b) Recommended to the user, not yet chosen: after a recording is saved, re-run it in the background
     (`trsess_resim`); a recording that matches stays as it is; one that does not gets states from its first mismatch
     on (the recorder must keep what is needed until then), and the frame is logged so the cause can be fixed.
2. **A full state at the fight start** (+6 MB) so a desync in the lead-in can be corrected, or rely on the lead-in
   re-simulating (it always has so far).
3. **What the bar shows** after a resync ("RESYNCED" or nothing).
4. **Replays too?** `.mvc2r` match replays have the same gap (inputs and checksums only), and also no character-data
   archive, so a move-editor change probably desyncs an older replay (not run to confirm). The user declined merging
   the two formats.

## Unverified risks to settle with a test first

- Restoring only RAM + .data + .bss may not keep playback in sync: port-side state outside the checksum (the
  `nlmath` RNG `nl_rng`, the `nl_*` buffers, sound/AICA) may also steer the game. Build the red test first: change
  one input in a recorded session (as `check_playback` in `training_rec_check.c` does), play it, and require every
  checksum after the first resync point to match the recorded one. If it fails, find which extra pointer-free state
  must be in a resync point.
- A handle word that differs between the recorded and live state at the same position (restore must keep the live
  handle).
- Takeover, rewind (dense snapshots), keyframes and SAVE/LOAD event snapshots must take the resynced state, not the
  diverged one.

## Workflow rules (see CLAUDE.md and memory)

Version bump on every commit (`python tools/version.py bump ...`, subject prefix, `tag` after); small separate
commits, no Claude co-author trailer; build and install into the worktree's `ports/build-dist`; headless runs hidden
and minimized (`.agent/rules/headless-test.md` at the workspace root); the result is the `PASS`/`FAIL` line in
`mvc2.log`. Update the README, roadmap and `.agent/knowledge.json` record `training-session-playback` (keep it under
1500 characters, use the knowledge CLI `remember`) when behaviour changes.
