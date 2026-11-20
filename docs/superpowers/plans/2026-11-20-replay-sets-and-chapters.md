# Replays: sets, match chapters and KO subchapters

Asked for on 2026-11-20. Decisions the author made:

- **Sets are not files.** A replay is one match; a set is guessed from metadata. Consecutive matches of the same two
  players belong to one set while the gap between them is under 30 minutes. Example: 10 matches within 30 minutes,
  then 4 hours later 5 matches within 15 minutes: matches 1 to 10 are set 1, 11 to 15 set 2.
- **Chapters are recorded in the file**, not found on open: a chapter where the fight starts, a subchapter at each
  character KO. Existing replays get none.
- **The whole match can be scrubbed**, as in Street Fighter 6, Skullgirls and Avatar Legends. With one match per file
  the playback engine's keyframes (every 20 frames, at most 400) already cover that.

## What was found

- A netplay session is one canonical boot followed by every match the players play; `ggpo_glue.c` records it into
  one `.mvc2r` until the session stops. Nothing splits it at a match end, and the header has one winner and one pair
  of teams. Per-match files need the session to restart (both peers reboot at an agreed frame) after each match: that
  is stage C, designed separately because it changes the rollback protocol.
- The `.mvc2r` header (216 bytes) leaves bytes 210 to 215 unused, and both the client (`mvc2r_load`) and the replay
  server (`db.ParseMVC2RHeader`) accept bytes after the checksums. A `played_at` field and a chapter section fit
  without a new version.
- The game marks a KO'd character with `ko_flag` (`PLAYER_WORK` 0x1dc, 0xff). The match bridge (`dc_match_get_info`,
  `src/dc/system.c`) does not expose it.

## Stage A: when a match was played, and sets

- [ ] Header `played_at` (u32, UTC seconds, offset 210): the wall clock when recording starts. 0 in old files.
- [ ] The local replay list sorts by `played_at` and groups sets: same two player ids in either order, the next match
  starting less than 30 minutes after the previous one ended (`played_at + duration / 60`). Old files (no date) are
  not grouped.
- [ ] Check: a `--replay-sets-check` (or a case of an existing check) builds headers with the example's times and
  expects two sets of 10 and 5.

## Stage B: match chapters and KO subchapters

- [ ] Bridge: `MVC2_MATCH_INFO` gains `p1_ko[3]` and `p2_ko[3]`, filled from `ko_flag`; the host clears the struct
  before every call, so an older patch reports no KOs.
- [ ] Recorder: a chapter where `in_fight` rises (the match), a subchapter where a KO flag rises (side, slot,
  character). Written after the checksums as a tagged section; read back by `mvc2r_load`.
- [ ] Playback: the replay session gets the chapter list the training sessions have, with KOs under their match. The
  list, its keys and its drawing move out of `training_play.c` into code both use.
- [ ] Checks: a recorded headless match with a KO has the chapter and the subchapter at the frames the bridge
  reported; the section round-trips; an old file loads with none; `--replay-verify` and `--takeover-test` pass.

## Stage C: one file per match (to design with the author)

- When a match ends on a confirmed frame, both peers stop at the same frame, write the file, reboot and start the
  next match's session with a seed derived from the first. The open questions: agreeing on the stop frame under
  rollback, keeping the connection while the session restarts, and the replay server's one-upload-per-match.
