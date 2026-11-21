# Plan: session playback resyncs from recorded state

Follows `2026-11-21-playback-resync-handoff.md`. Decided by the user on 2026-11-21:

1. States are stored only when needed: after a recording is saved, a background re-run checks it, and only a
   recording that does not match gets states, from its first mismatch on. The mismatch frames are logged.
2. A full state at the fight start only when needed: a mismatch in the lead-in gets a resync point like any other.
3. The bar shows nothing after a resync; `mvc2.log` records it.
4. Sessions first; match replays later, on the same mechanism.

## Design

- **Image.** The portable game state is what `trsess_hash` covers: emulated RAM, then the game program's `.data` and
  `.bss`, in 4 KB pages. Words of `.data`/`.bss` equal to a host handle are stored as 0; applying an image keeps a
  live handle word where the image holds 0. `trrs_image_hash` equals `trsess_hash` of the state the image holds.
- **Journal, while recording.** A live recording (not a re-simulation or a test recording unless asked) writes
  `session.journal`: the image when recording begins, then one record per recorded check (same index as
  `rec.checks`) with the pages changed since the record before, deflated (miniz). It is a temporary file.
- **Resync point.** The game state at one recorded check: its check index, frame and the image's pages (the first
  point holds every non-zero page, each later one the pages that differ from the point before). Points are written
  into the `.mvc2t` as version 4 (a section after the bookmarks); a file without points stays version 3.
- **Playback.** `verify()` in `playback.c`: on a mismatch, a resync hook (`pb_set_resync`) may load the recorded state
  for that check; if the hash then matches, it counts as a resync (`pb_resyncs`), not a mismatch, and `on_desync` is
  not called. Keyframes, dense snapshots, takeovers and slot saves taken after it hold the resynced state; a seek
  from an earlier keyframe passes the point again and resyncs again.
- **Seal (the re-run).** `trsess_seal(path, journal)` opens the session in the playback engine with a hook that,
  on a mismatch at check c, builds the recorder's image at c from the journal, checks its hash against the
  recorded one, loads it and keeps it as a point. Seal and playback therefore take the same path, so a sealed
  session plays back on this build with no mismatch left. Points found are written into the file (atomic replace)
  and logged (`SESSION_SEAL resync at frame F`); the journal is deleted.
- **Background.** When a live session is saved, `trsess_live_end` starts `mvc2dc.exe --session-seal <path>
  --journal <journal>` hidden (no window, no focus, its own log in the session folder). A crash or a quit before it
  ends leaves the session as it is today.

## Steps (each one commit, with a version bump)

1. **Red test** (`test:`). `--session-check` case `resync`: record the overwrite script with a journal, change one
   input mid-fight, seal, play back. It requires at least one point, no mismatch, at least one resync, and every
   hash after the first resync equal to the unchanged session's (straight run and seeks). An unchanged session
   seals with no point and stays version 3. The API is declared and stubbed, so the case fails.
2. **Core** (`feat:`, major). Image, journal, points in the file, the playback hook, the seal. The case passes;
   `--session-check` is `PASS all` and `--takeover-test` passes. If later checks still mismatch after a resync, find
   which other port state steers the game (`savestate_hash_detail` parts) before widening the image.
3. **Live** (`feat:`, minor). The journal on live and derived recordings (a kept takeover too), the background seal
   process, `MVC2_LOG=<path>`, a `--session-seal` CLI. Verified with a recorded session in a headless run.
4. **Docs** (`docs:`). README, roadmap line, knowledge record `training-session-playback`.
