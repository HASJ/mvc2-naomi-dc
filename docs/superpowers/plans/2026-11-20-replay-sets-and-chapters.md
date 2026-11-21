# Replays: sets, match chapters and KO subchapters

Asked for on 2026-11-20. Decisions the author made:

- **Sets are not files.** A replay is one match; a set is guessed from metadata. Consecutive matches of the same two
  players belong to one set while the gap between them is under 30 minutes. (Since 2026-11-21 each set also has a
  folder; see "Set folders".) Example: 10 matches within 30 minutes,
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

- [x] Header `played_at` (u32, UTC seconds, offset 210): the wall clock when recording starts. 0 in old files.
- [x] The local replay list sorts by `played_at` and groups sets: same two player ids in either order, the next match
  starting less than 30 minutes after the previous one ended (`played_at + duration / 60`). Old files (no date) are
  not grouped.
- [x] Check: a `--replay-sets-check` (or a case of an existing check) builds headers with the example's times and
  expects two sets of 10 and 5.

## Stage B: match chapters and KO subchapters

- [x] Bridge: `MVC2_MATCH_INFO` gains `p1_ko[3]` and `p2_ko[3]`, filled from `ko_flag`; the host clears the struct
  before every call, so an older patch reports no KOs.
- [x] Recorder: a chapter where `in_fight` rises (the match), a subchapter where a KO flag rises (side, slot,
  character). Written after the checksums as a tagged section; read back by `mvc2r_load`.
- [x] Playback: the replay session gets the chapter list the training sessions have, with KOs under their match. The
  list, its keys and its drawing move out of `training_play.c` into code both use.
- [/] Checks: a recorded headless match with a KO has the chapter and the subchapter at the frames the bridge
  reported; the section round-trips; an old file loads with none; `--replay-verify` and `--takeover-test` pass.

## Results (2026-11-20)

- `--replay-sets-check`: the author's example (10 matches in 30 minutes, 5 more four hours later, sides swapping,
  another pair in between, an undated file) gives the expected sets, and the gap counts from the end of a match.
- The match bridge's `in_select`, `in_fight` and `match_over` used scene 0; on the Dreamcast the select is scene 1
  and the fight scene 2 (found by logging `scene_no` and `task_no`). They never fired, so replay headers never got
  their teams or winner. Fixed; a recorded match now has its teams.
- `--replay-chapter-check`: the recorder fed by hand (a KO a rollback undoes, a KO that moves, the next match's reset)
  gives the expected chapters through a file; a file without the section loads with none; a real recorded match has
  its fight chapter (frame 926). No real KO was seen: the scripted match never KOs a character, so the KO flag from
  the bridge is checked only by reading the code.
- The chapter list is one module (`net/playback_marks.c`) for replays (MATCHES AND KOS) and sessions (CHAPTERS AND
  NOTES).

## Found on the way: recorded hashes are not portable across builds of the exe

- Every training session recorded before today's later changes desyncs at its first check on the current exe,
  with the same patch DLL. A bisect in a worktree put it on `886eea1`, which only grew the exe.
- At frame 60 the game's RAM and `.data` hash the same on both exes; the DLL's `.bss` differs in 6 words and the
  saved coroutine state in 4, every one a pointer into the host exe's image, all moved by 0x1000 (the exe grew a
  page). The game is the same; the hash is not.
- The same holds for `.mvc2r` replays and netplay's checks between two different exes.
- The words were three game variables holding the port's Dreamcast library handles: `port_peri` (pdGetPeripheral),
  `adxt` (ADXT_Create) and `gd_sys_hn` (gdFsGetSysHn). The shims now note every handle they return
  (`ports/port/sys/host_handles.c`, also gdFsOpen's), and the game's `.data` and `.bss` hash with a word equal to a
  noted handle as zero. Masking by range (any value inside the exe's image) was tried first and is wrong: the game's
  16.16 fixed-point values fall in that range, and which ones get masked moved with the exe's size.
- The game coroutine's stack holds the port's own frames (the game yields through host code), whose contents change
  with the build, so the training session hash (`trsess_hash`) is now the RAM, `.data` and `.bss` only.
- Checked: sessions with saves, loads and resets recorded on a clean build verify on one padded with 64 KB and 4 KB of
  code and 1 MB of data, and the other way round; a 3 MB heap shift at startup changes nothing.
- Found 2026-11-21: skipping by value still left the hash depending on the build. A game word that happens to equal
  a handle's value is skipped too, and the values moved with the exe. A session recorded at 12:22 failed to verify on
  a build whose pad info sat at 0x00786400, a value the select screen's character data (`sel_preview_buf`) holds
  from frame 1440 to 1860. On Windows and Linux the handle objects now sit in slots at fixed addresses
  (`HOST_HANDLE_BASE` in `naomi_host.h`), so a word is skipped on every build alike. Each object is skewed into its
  slot (0x6D48), because a round address is a likely data value: with pad info at 0x1F000000, that value was in the
  game's `.bss` by frame 180. The 3DS and the PSP keep the objects in the exe.
- Not done: `.mvc2r` checks still use the full `savestate_hash` (coroutine stack, renderer, sound), so a replay checks
  only on the exe that recorded it. Netplay compares those hashes between peers, which run the same build.

## Replays checked with the game's own state (2026-11-20)

- `savestate_game_hash` (RAM, `.data`, `.bss` with the library handles skipped) is what replays and training sessions
  record and check; netplay records it beside the full hash it compares between peers (`record_60f_hash`). A replay
  recorded through `--synctest --record` re-simulates with no mismatch.
- Found: `--synctest 2` with `MVC2_FRAMES=1500` aborts in GGPO's `SyncTestBackend::RaiseSyncError` (a rollback
  desync, after frame 600, likely once the fight starts). The build before today's work does the same, so it is older
  than these changes.
- Fixed 2026-11-21. `MVC2_SYNC_DIAG=1` showed frame 929 (the fight's start) re-simulated with only `nl_obj` unlike
  the first pass: its `last_face` (the face colour a later group may reuse) is set only while drawing, and frames
  re-simulated after a rollback are not drawn. It is drawn-only state, so it left the saved state. `--synctest 2` for
  3000 frames and `--synctest 7` for 1500 frames now end with exit 0 and no differing part. The same part was in the
  full hash netplay peers compare, so it could also have reported a false desync after a rollback.

## Local versus from the menu (2026-11-20)

- The author asked for local versus matches started from the menu to be recorded. `net/versus_rec.c`: when the game
  is at a versus select (the bridge now reports `home_mode`) and nothing records, the port boots canonically into the
  same select and records from there, one `.mvc2r` per match (`replays/local_<date_time>.mvc2r`): the file ends back
  at the select or out of versus, and a select left without a fight keeps nothing.
- Checked headless from the real menu (Start, Right to VS MODE, Start, the select): the recording starts at the VS
  select, a 10,871-frame match that times out is saved and re-simulates with no mismatch, and the next select starts
  the next file. `--versus-rec-check` does the same from a versus select reached without the canonical boot.
- Superseded on 2026-11-21 (below): each match no longer boots, and the counts carry.
- Off in test runs unless `MVC2_RECORD_LOCAL=1` (the boot would change a scripted run's flow). Dreamcast only: the
  arcade program has no match bridge.

## One boot per versus session, the carried state, and the prompt (2026-11-21)

- The author found the boot at every match a waste of time. Now the first versus select of a session boots
  canonically once, and the state just before the match's start (`replay_boot_canonical_ready`) is kept as a
  snapshot; each later match loads it and starts from there (`replay_canonical_start`), which takes no time.
  `savestate_load` had to restore `.data`, `.bss` and the sound RAM when no save had happened since the pools were
  reset (it skipped them).
- The carried state (`MVC2_MATCH_API.get_carry/set_carry`, a "MVC2RCS1" section in the replay): `option_w`, each
  side's `vs_record`, `win_cnt` and `win_max`, and a pending rematch. Read from the game before the start, given back
  right after it, in recording and in playback alike.
- After a versus fight each player answers a prompt above their gauge (`src/vs_menu.c`, game code, so a recording
  plays it back): both REMATCH gives the last select's teams, assists, colours, handicaps and stage back at the
  select's first step; one REMATCH locks that side's characters and colours in the select, where it picks assists
  only; QUIT from either goes to the mode menu (`game_end`). The recorder ends the session when the game leaves its
  task, and turns the canonical clock and unlocks off; the memory card stays locked (the boot read no card).
- Changed the same day at the author's request: leaving the session for the menus starts the game normally to the
  mode menu (`replay_boot_normal_menu`), unseen, about 120 frames: the card, clock, unlocks and saving come back.
  START is pressed only at the title and on the start-up card screens "no card" and "card full" (both go on without
  saving); a card with room and no file asks to make one, so the boot stops there for the player. Re-entering versus
  boots canonically again, and training from the menu records a session. `--versus-rec-check` checks both: QUIT ends
  at the mode menu with the card unlocked and canonical off, and training entered after it records and saves a
  session, which the reset keys end with another normal start.
- `--versus-rec-check`: three matches with one boot (both rematch, then P1 character select with P2 rematch, then P1
  quit), the round time and record carried into every file, 3 KO chapters each, each file re-simulates with no
  mismatch, the rematch has the same teams and stage, and P2's locked team holds against inputs that change it when
  unlocked. Checked in screenshots from the real menu: the prompts, the rematch's VS screen and fight ("WINS 1"
  carried), and the select with P2's kept team waiting on its assist.

## Set folders (2026-11-21)

Asked for on 2026-11-21: "The replay files should also be grouped into sets (Player1 vs Player2\YYYY-MM-DD_HHMMSS_ReplayID)".
The author chose:

- a folder per set inside a folder per pair: `replays/<P1> vs <P2>/<stamp>_<id>/<stamp>_<id>.mvc2r`, the set's folder
  named after its first match;
- the id: the server's `R-xxxxxxxx` for a download, else 8 hex digits of the file's SHA-256 (no prefix);
- the list: sets first, then a set's matches;
- the files older versions left in `replays/`: moved into their folders.

Done:

- [x] One set rule for the list and the folders, `replay_set_continues` (`replay.c`); it needs the second match to
  begin no earlier than the first, or a later match would be put on a set that came after it in time.
- [x] `net/replay_store.c`: `replay_store_file` reads the header only (`mvc2r_load_info`), finds the pair's folder in
  either order and a set in it with a match just before or after, and moves the file (a copy already filed is
  removed); `replay_store_migrate` files the loose ones oldest first; `replay_store_visit` lists filed replays (only
  folders whose names hold " vs ", so `replays/training/` is never read); names Windows refuses are made safe
  (`<>:"/\|?*` and control characters to `_`, trailing dots and spaces cut, `CON` and the like get a `_`, 24
  characters at most).
- [x] Local versus files each match after saving it; a download is filed under its server id, and one downloaded
  before is opened from its folder.
- [x] The list (`net_ui.c`): up to 256 replays, the newest kept; a filed replay's set is its folder, online and loose
  ones are grouped by time with the same rule (online by `created_at` less the match's length: the upload time, so
  only close). Each set shows its date, players, matches and score (each player's wins, on whichever side).
- [x] Checks: `--replay-store-check` (two matches minutes apart, sides swapped, a set after the gap, a copy, a
  server id, unsafe names, migration, the training folder left alone, the check's folder removed);
  `--versus-rec-check` files its three matches under a folder of its own and checks they are one set;
  `--ui-smoke-test` groups filed, online and undated items and draws both views. The 18 older local files in
  `build-dist/replays` were migrated as a copy: one set of 15 and one of 3, and a second pass moved nothing.

## Stage C: one file per match (to design with the author)

- Netplay replays, once recorded per match, are filed with `replay_store_file` like local ones.

- When a match ends on a confirmed frame, both peers stop at the same frame, write the file, reboot and start the
  next match's session with a seed derived from the first. The open questions: agreeing on the stop frame under
  rollback, keeping the connection while the session restarts, and the replay server's one-upload-per-match.
