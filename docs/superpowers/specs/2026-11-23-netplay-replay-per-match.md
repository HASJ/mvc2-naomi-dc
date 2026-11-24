# Netplay: one replay file per match

Status: design decided 2026-11-23 by the owner; built in the worktree `wt/visor`. This is the last open replay item of
the v0.6 roadmap. It follows `netplay-per-match-design.md` (Design A'), which holds the research and the code map.

## Decisions

- **One rollback session per match** (Design A'). When a match ends, both peers end the rollback session, save the
  match's file, reload the kept start snapshot, apply a new seed and the carried state, and open a new session over the
  same connection. A pause of about 1 second between matches is accepted.
- A match that ends early (a disconnect, a quit mid-fight, the program closing) or that desynced is **kept, flagged**:
  saved with no winner (early) and a mark in the header. The replay list shows the mark.
- After QUIT at the post-fight prompt, and after a disconnect, both players land on the **netplay screen** (F4), not
  the mode menu, when netplay was started from the menu. A disconnect no longer exits the program in that case. Netplay
  started from the command line (`--p2p`, `--synctest`) still ends the program, as the tests need.
- **Names**: the peers exchange names. A side's name is what its player typed in the name box (`vs_names.c`) or, when
  signed in, the profile's player ID and display name. A side with neither is **Host** (side 1) or **Guest** (side 2).
  A server-run match uses the IDs, names and ratings in the server's `match_start` when it has them.
- Netplay uses the **fixed canonical options**. Recording is **on by default** for the menu, lobbies and serverless
  netplay. No upload and no server work (`netplay-server/` is not touched).
- **One shared engine.** The match recorder of local versus (`versus_rec.c`: the ready snapshot, start, finish, end
  detection, carry, filing through `replay_store_file`) moves into `match_rec.c`. Local versus and netplay both use it;
  local versus behaves as before (`--versus-rec-check` is unchanged).

## Mechanism

A file is standalone because its start is reproducible: the canonical boot (or the kept snapshot of it), the match's
seed and the carried state. Playback already does exactly that.

**Match number and seed.** Matches of a session count from 0. The seed of match 0 is the session seed; match n is
`mix(session_seed ^ n * 0x9E3779B9)` (never 0). Both peers compute it, so nothing travels.

**End of a match.** The end is a pure function of the game's state: a fight was seen and the game is back at the
select (REMATCH, CHARACTER SELECT), or the game left versus (QUIT). Each peer checks it after every simulated frame,
the forward ones and the rollback re-simulations alike (in the save-state callback, where GGPO gives the frame number).
It keeps the **earliest frame E** where the end holds in the current timeline, and at that frame it also captures the
carried state, the game hash and the match's end kind. A rollback that changes the timeline simply re-evaluates: if
frame E no longer ends the match, the candidate is dropped; if an earlier frame does, it moves. A peer treats E as
final once the inputs of frames below E are confirmed by both sides (GGPO's confirmed-frame callback runs after its
rollback in the same poll, so the state is final). Both peers therefore agree on E without a message.

**Barrier.** After E is final a peer stops advancing the game (it keeps polling GGPO, so its inputs still reach the
other side) and sends `READY` on the transport's new control channel: match number, E, game hash, end kind, carried
state and its name. It repeats it every 100 ms until the other `READY` arrives; each `READY` carries an acknowledgement
bit ("I have yours"). A peer that goes on to the next match leaves the barrier as soon as it has the other's `READY`, and
still answers an old `READY` with its last one, so a lost final message cannot strand the other side. Only the peer that
ends the series waits for the acknowledgement itself (see "QUIT, REMATCH, CHARACTER SELECT"). The barrier gives up
after 10 s. A peer that is ahead by the whole prediction window when
the match ends is waiting in `ggpo_add_local_input` for an input the other peer (already at the barrier) will never
send: that wait checks the end after each poll and goes to the barrier as soon as E is final, so no peer waits for a
frame past E.

**Restart.** With both `READY`s in hand each peer: cuts the recording to E frames, sets the flags and names, saves the
file and files it (`replay_store_file`); ends GGPO's session; flushes stale packets; reloads the ready snapshot;
starts the canonical versus with the new seed; applies the carried state; opens the next GGPO session and records
again. QUIT does not restart: the peer ends the session (below).

**Carry.** File 0 has no carry (the canonical defaults). File n > 0 carries what the game had at E: the options, each
side's record, the rematch locks. The two peers' carried bytes are compared in `READY`; on a mismatch both use side 1's.
The carry that side 2 takes from the other peer is untrusted: the game (`dc_match_check_carry`, `src/dc/system.c`)
checks every field before anything is written, against the ranges the game itself has (the option screens' and
`sys_set_load`'s values, characters up to `PL_SERVBOT`, colours 0 to 5, assist types 0 to 2, handicaps 0 to 4, stages 0
to 16, wins and records up to 99, flags 0 or 1, the exact length and the version byte). A carry that fails is refused
whole (`set_carry` returns 0 and touches neither `option_w`, `pl_work` nor `vs_rematch`), the match is saved as it
was, the series ends on this side with "THE OTHER PLAYER SENT DATA THE GAME CANNOT HAVE", and the same check guards a
replay file's carry when it is opened.

**Control channel.** `net_transport` gets a generic control packet (`MVCTL1`, a kind byte and up to 200 bytes) beside
the checksum packet. Kinds: `HELLO` (a side's ID and name, repeated until the other's arrives) and `READY`. Checksum
packets carry the match number so one from the old session cannot meet the new session's frames. Control and checksum
packets are accepted only from the peer's address and port, as the game's packets are (a relayed packet carries the
peer's after the relay's header is taken off); anyone else's is dropped. While the peer's address is not known yet (the
serverless host listening for the first `PUNCH!`) every one is dropped, which loses nothing: a session sends `HELLO`
only once the transport has a peer, and the transport is opened with the peer's address.

**Flags.** `rules[0]` of the header holds the end flags: 1 = ended early (no winner), 2 = desynced (a 60-frame
checksum differed, or the `READY`s disagreed on E, hash or carry). The other `rules` bytes stay 0. Readers that do not
know the flags ignore them, and so does the server's header parser.

**Chapters.** The match's start and each KO are a function of the simulated frame, so both peers' files agree whatever
their rollbacks were. In the save-state callback (the forward frames and the re-simulated ones alike) the glue notes the
game's state under the frame count (`replay_rec_note_info`), and keeps the chapter detector's state for that frame; when
GGPO loads the state of frame f for a rollback the chapters after f are dropped and the detector goes back to its state
at f (`replay_rec_rewind`), and the re-simulation notes the frames again. A KO in the re-simulated frames near E is thus
stamped where the other peer stamps it, and a chapter that a rollback undoes is gone. (A session from the command line
with `--record` only keeps the old forward-frame notes.)

**Early end.** On a disconnect, the 20 s sync time-out, the 15 s prediction time-out, or the program closing mid-match,
the match recorded so far is saved with the early flag and winner -1 (only if a fight was seen; a select with no fight
is discarded, as local versus does). If E was already final when the other side vanished, the match is complete and is
saved unflagged. That includes a barrier time-out: the barrier is only entered once E is final, so every input of the
match was confirmed by both sides, and the file is complete (it is unflagged; the series still ends with the message).
An unexpected GGPO error is handled as a lost connection: from the netplay screen it returns there with a message; it
does not exit the program. A later match whose session cannot be opened ends the series the same way; from the command
line the run logs `NETPLAY_P2P FAIL`, releases the transport and exits non-zero.

**Names.** `HELLO` goes out from the start of every session and again in `READY`. Both files of a match get the same
IDs and names. IDs: the typed name as `L-NAME` or a player ID `P-XXXXXXXX` as local versus does; `NET-HOST` and
`NET-GUEST` for the labels. Filing and sets then work unchanged: the pair folder is `<P1> vs <P2>`.

**File names.** With no explicit record path the match is written as `replays/net_<date_time>_p<side>_m<n>.mvc2r` and
filed into its set's folder. With an explicit path (`--record`, the tests) match 0 is that path and match n is
`<stem>_m<n>.mvc2r`; they are not filed.

**QUIT, REMATCH, CHARACTER SELECT.** REMATCH: the next match starts from the carry with the same teams and stage and
no select. CHARACTER SELECT: the next match starts at the select with the carried locks, so a REMATCH side keeps its
characters. QUIT by either player: both see E, both save, both end the session. The series ends on both sides when either side's
`READY` says a player left (not by the local end kind alone), so no peer goes on to a next match alone. A side that is
ending the series keeps repeating its last `READY` every 100 ms until the other's arrives with the acknowledgement, or
3 s have passed (the repeating goes on over the frames, so the window keeps answering events). From the menu the game
then starts normally again (memory card, clock, unlocks back), the netplay screen opens, and a toast says why.

**Disconnect and desync.** A disconnect ends the session at once as above. A desync is flagged on both peers and the
session goes on with side 1's carry; the 60-frame checks keep running.

**Test hooks (as built).** `--net-name TEXT` types this side's name, `--net-bot` makes a scripted player play whole
matches (REMATCH, CHARACTER SELECT, QUIT), `--no-net-record` turns the recording off, and `MVC2_NET_TEST_ROUND30=1`
sets a 30-second round at match 0 so the carry has something to carry. `MVC2_NET_TEST_AHEAD=1` holds a peer in the
prediction wait once the match's end is known, as a peer a whole prediction window ahead would be.
`MVC2_NET_TEST_FAIL_OPEN=n` makes the session of match n
(n >= 1) fail to open, as a failed `ggpo_start_session` does. A session started from the command line without
`--net-name` or `--net-bot` is the old one: one file, only with `--record`, `P-NETP0001` IDs.

## File format additions

None to the layout. `rules[0]` becomes the end flags (`MVC2R_END_EARLY` 1, `MVC2R_END_DESYNC` 2). A file with a carry
section for match n > 0 is the existing `MVC2RCS1` section. The replay list reads `rules[0]` through
`mvc2r_load_info` and shows `EARLY` or `DESYNC` on the match's row.

## Test plan (headless, minimized, no focus)

- Regression: `--versus-rec-check`, `--replay-store-check`, `--replay-chapter-check`, `--replay-sets-check`,
  `--vs-names-check`, `--synctest 7` with `--record` then `--replay-verify`.
- `--netplay-match-check` (one process, GGPO synctest with rollbacks across the boundary, a state-reactive bot): three
  matches (REMATCH, then CHARACTER SELECT, then QUIT). Asserts three files, each re-simulates alone from a fresh
  boot, the carry and the record are right, one set folder, KO chapters present, Host and Guest names, and the seeds
  are the derived ones.
- Two instances over loopback with `MVC2_NETSIM` delay, jitter and loss and the same bot (`--net-bot`): the two peers'
  files for each match are equal ignoring `played_at_utc`, and each verifies; names typed with `--net-name` arrive.
- Kill one instance mid-match: the survivor's file is flagged early and verifies; the earlier matches are on disk.
- `tools/test_netplay_match.py` (two instances over loopback, no server): `match` (the bot's three matches under
  `MVC2_NETSIM` delay, jitter and loss: the peers' files equal but for `played_at_utc`, names typed with `--net-name`
  arrive, each verifies), `ahead` (both sides run with `MVC2_NET_TEST_AHEAD=1`, so each is in the prediction wait when a match ends: no
  time-out, the files equal; real timing does not reach that state, GGPO's time sync keeps the peers together), `spoof` (a third socket floods both peers with forged checksum and control packets: none counts, so no desync and the right
  names), `openfail` (match 1's session fails to open on side 1: `NETPLAY_P2P FAIL`, a non-zero exit, match 0 kept), `kill` and
  `desync`.
- `--netplay-match-check` also feeds the game bad carries (every field out of its range, a short or long one, a wrong
  version) and checks each is refused whole with the game's carried state unchanged; `--replay-chapter-check` has the
  rollback cases of the chapters.
- Not testable here: the Go server (no toolchain), real network, the netplay screen by eye.
