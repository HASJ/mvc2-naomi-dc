# Netplay

How two players find each other and play over a network, and what another port (CvS2's) needs to do the same. The
player's side is in `port/dist/PLAYING.md`.

## Where it lives

- `port/net/net_play.c`: the session for any front end, on [GekkoNet](https://github.com/HeatXD/GekkoNet)
  (vendored in `port/ext/gekkonet`, built without asio; `VERSION.txt` lists the local patches). The handshake,
  the two modes, the LAN search, room codes, the checks.
- `port/net/net_udp.c`: one non-blocking UDP socket, GekkoNet's adapter; the LAN broadcasts.
- `port/net/net_code.c`: STUN messages and room codes, no I/O (`test_net_code.c` tests and fuzzes it).
- `port/net/net_relay.c`: a host's packets through a relay; `port/relay/mvc2_relay.c` is the relay, a program of
  its own for anyone's server (`net_relay.h` has its protocol).
- `port/ext/monocypher`: [Monocypher](https://monocypher.org) 4.0.2, for the session's keys and encryption.
- `port/naomi/naomi_state.c`, `state_undo.c`, `port/sys/state_watch.c`: the game's state, saved and loaded for
  rollback, and the checksum both sides compare.
- The front ends: `port/sdl/netplay.c` (PC, Linux), `port/mister/mister_net.c`. Each gives a `NET_FRONT`: its
  clock, sleep, the connecting screen's lines, whether it can catch up, whether it can roll back at all (`lockstep`),
  and its fixed frame rate if it has one.

## Rules that keep it safe

The game's C runs natively, so a peer that could steer the game's own pointers could write the host's memory.
- Nothing from the network is ever loaded as state or handed to the game's code: a peer sends handshake fields
  (each range-checked), inputs (masked to a player's buttons and a coin) and checksums.
- Saves are not sent. Both sides start from the game's defaults with saves off; the host sends its unlock, free play,
  arcade region and clock, range-checked.
- A room code carries a key, 35 random bits new each time the host hosts. A hello from the internet must bring it
  (`net_open = on` lets any in, for a forwarded port joined by address); one from a private address or one on the
  host's own networks (a LAN, a VPN) needs none. A carrier's NAT (100.64/10) counts only where the host has such an
  address itself (Tailscale). The key is asked first, so a scan of the internet learns nothing of the host.
- The host keeps nothing for a hello: it answers with a cookie (SipHash of the sender's address and fields, under a
  key from the system's random numbers), and only a ready that brings the cookie back takes the second player's
  place. So a spoofed hello can't hold the game, and a spoofed join never starts one.
- The cookie is then the session's token. Every packet after the start carries it, and packets without it, or from
  anyone but the peer, are dropped before GekkoNet reads them.
- Each side makes an X25519 key pair each run. The hello carries the joining side's public key and a tag, a hash of
  its fields under the code's key (zero for a LAN or address join); the welcome carries the host's. The session's
  keys hash the shared secret, both public keys and the code's key. The welcome, the ready and the go carry a MAC
  under them, and every packet after the start is sealed with XChaCha20-Poly1305: the token and a number in the
  clear (and authenticated), the rest encrypted. A forged, damaged or repeated packet (a window of the last 64
  numbers) is dropped. Someone between the players without the code can't join in, read or change the game; a LAN
  or address join, with no code, keeps out only someone listening. The key is 35 bits, so someone who saw a hello
  could find it offline; that would take far longer than the minute a handshake waits.
- A public key that gives no shared secret (a low-order point) gets no welcome.
- A desync (GekkoNet's checksums differ) ends the match with a message: played on, each side would see another
  match.
- A hold of 0.1 s or more for the other side's input (not in the first 3 s) is counted, and the end screen says how
  many and the longest: a lag switch's mark. Its gain is bounded by the prediction window (8 frames), after which
  both sides hold.
- No answer to anyone not yet the peer is larger than its question (a hello is padded to the welcome's length).
  Each is limited to four a second per address, and refusals to twenty a second in all; welcomes and LAN answers
  have no cap in all, so a flood can't keep a real player out. A LAN search is answered only from a private address or one
  on the host's own networks (VPNs too). A refusal is a code and the hello's nonce; its words are the receiver's.
- A session that hasn't started in 60 s (the other side may be unpacking its data first), or shows no frame for
  10 s, ends with "connection lost".
- GekkoNet has local fixes for a hostile peer (`VERSION.txt`); re-vendor when upstream has them.
- The Windows exe is built with ASLR. The executable's range (which the checksum needs) goes only to the peer, in the
  ready and the go.

## The two modes, and cross-play

| | Rollback | Delay-based |
|---|---|---|
| Who | PC, Linux, MiSTer | 3DS, PSP (`NET_FRONT.lockstep`), or `net_mode = delay` |
| Prediction window | `net_prediction` (8) | 0: GekkoNet's lockstep, each frame waits for the other side's input |
| Delay | `net_delay` (1) | at least half the ping plus 4 ms, in frames (none on a LAN) |
| State | saved each frame through the undo log | never saved |
| Checksum | every 16th frame, from the pieces the undo log saw change | a 256th of the state hashed each frame, compared every 16th |

The handshake (PROTO 10): the joining side's hello carries its prediction window, delay, frame rate (mHz), whether it
can roll back, its clock for a ping, a nonce and the code's key. The host's welcome echoes the nonce, adds the cookie, and answers
with the lower of the two: a window of 0 if either side
can't roll back (both then play delay-based), the longer delay, the slower frame rate. The joining side measures the
ping from that answer and sends its ping-based delay in its ready (with the cookie); the host's go says the delay
both then use. The joining side refuses a welcome past its own settings (a larger window, a shorter delay, a faster
rate). The front's `set_rate`
then paces at the agreed rate (the PC does; a fixed display holds frames when ahead).

So cross-play is the lowest common denominator: PC against MiSTer is rollback; anything against a 3DS or PSP is
delay-based. Both sides also need the same release (`game_id`, from the game's sources, not the executable) and the
same game data (checked after the start).

What keeps two different hosts' frames the same: denormals flushed to zero everywhere (`board_flush`, as the SH-4),
no fused multiply-adds (`-ffp-contract=off`), left-out call arguments given the board's values
(`port/data/board_reads.tsv`), and a checksum that hashes the game's names by id and main RAM by SH-4 address, with
pointers made host-neutral.

## Finding each other

- **LAN** (`net_join = lan`, or `lan:PORT`): the joining side broadcasts `M_FIND` (magic, protocol, game code) to
  255.255.255.255 and to each network's own broadcast address, twice a second, on the host's port (7000). A host with
  no second player answers `M_HERE` from its game socket, and the joining side goes on as if given that address. No
  server, nothing typed.
- **Room code** (`net_join = CODE`): the host sends a STUN Binding Request (RFC 5389) from the game's own socket to
  `net_stun` (`stun.l.google.com:19302`), so the router's mapping for that socket is what comes back; the address
  and port, and the host's key, become 18 characters (Crockford base 32 and an ISO 7064 check,
  `600010-302N4H-MASW94`). The joining side reads
  the code back to an address and sends its hellos there. Routers that filter by sender (most) only let that in once
  the host has sent to the joining side, so the joining side asks STUN for its own code too and shows it; the host
  gives it as `net_peer` and sends small `M_PUNCH` packets there while it waits. No server of our own; a STUN server
  sees only that a request came. Not covered: two symmetric NATs (a relay is needed) and UPnP (port forwarding by
  the router; 3s-mister-arm does it with miniupnpc).
- **Address**: `net_join = IP:PORT`: on a LAN or a VPN; over the internet the host forwards its port and sets
  `net_open = on`.

A later step could add a small rendezvous server that swaps two codes, so neither player types the other's.

## State and its cost

The arcade's state is 33.6 MB (32 MB of main RAM, the program's data, the host's few regions); a fight frame writes
20-30 KB of it (about 25 pages of 4 KB), a scene load up to 10 MB. Rollback keeps it with an undo log: the pages are
read-only between saves, a page's first write in a frame is copied into the log (a fault, then writable), and pages
written every frame are copied at each save instead. On the MiSTer at 1 GHz a save costs 0.7-1.3 ms and a load about
the same; a frame run again costs about 3 ms (no drawing), so the MiSTer manages short rollbacks only. Against a PC
the MiSTer runs a little behind and the PC does the rollbacks.

Writing a hand-picked struct of the game's work (as 3s-mister-arm does) would save little: the log already copies
only what changed, and any variable left out is a desync that is hard to find.

Delay-based play saves nothing. Its checksum hashes a 256th of the state after each frame (128 KB of the arcade's),
so the whole state is covered every 4 seconds; both sides hash the same parts at the same frames, so their sums agree
while their states do. It needs no page faults, which the 3DS and PSP can't do cheaply.

## On a LAN: what the MiSTer measured

The MiSTer hosting, a PC joining `lan` on a wired LAN (ping 1-3 ms), the coin, select and fight script (6,010
frames), Pinedra 20261128c at 1000 MHz. Local play with the same build: 18-19 frames over 18.5 ms (`main`: 14-20).

| Mode | MiSTer frames over 18.5 ms | MiSTer's cost | Desyncs |
|---|---|---|---|
| Rollback, delay 1 | 109 | a save each frame, 0.72 ms; a checksum each 16th, 1.4 ms | 0 (the PC rolled back once, the MiSTer never) |
| Delay-based, delay 1 | 27 | the rolling checksum, 0.47 ms a frame | 0 |
| Delay-based, delay 0 | 93 | waits within each frame for the other side's input | 0 |

So a LAN tournament plays delay-based with a frame of delay: as smooth as local play, nothing put right on screen.
Rollback is for the internet, where its saves are worth their cost.

## Local play

None of this runs unless netplay is asked for: no state is kept, no socket opened, no undo log, no faults. What
local play shares with netplay: denormals flushed to zero (replays and gates unchanged) and the PC's ASLR.

## The handhelds

Both play delay-based over Wi-Fi through an access point, with ordinary UDP sockets: the 3DS through libctru's
`soc` service (the `n3ds-net3` branch has the front, a New 3DS only), the PSP through `sceNetInet` after the
system's network dialog (not started; pspdev has the sockets). Each also has a local mode of its own that needs no
router: the 3DS's local wireless (`uds`, 3DS to 3DS) and the PSP's ad hoc (`sceNetAdhoc`, PSP to PSP). Those reach
only their own kind, so they can't cross-play; worth adding later for two handhelds side by side, with the same
session on top. The PSP plays the Dreamcast version only, so a match with a PSP is a Dreamcast match.

## For another game

To bring this to another port (CvS2):
1. Copy `port/net` and GekkoNet as they are; `net_play.c` knows nothing of the game but `game_id`, `game_is_dc`,
   `game_take`, `game_data_id` and the JVS bits.
2. The state: list the host's regions the game's frames use (`board_state`, `nla_state`, ...), generate the
   names table (`port/tools/state_syms.py`), and make the board wait where a load can put it back
   (`board_state_on`, the stack kept). Check with `MVC2_STATE_TEST` and `MVC2_NET_STRESS`.
3. Determinism across hosts: the float mode, `-ffp-contract=off`, and a sweep for left-out call arguments
   (`-Wlto-type-mismatch`); compare hosts with `MVC2_STATE_LOG` and `state_x.py`.
4. A front end gives a `NET_FRONT`; a fixed-rate one (MiSTer, 3DS, PSP) holds frames when ahead.

## The relay

`mvc2-relay [--port 7100] [--ports 40000-40999] [--most 256] [--per-address 4] [--rate 65536]` on a server with
those UDP ports open. A host with `net_relay = ADDRESS:7100` asks it for a place: a port of its own, which goes in
its code. Packets the place's port gets go to the host with the sender's id (`relay#ID` to net_play.c); the host's
go back through it. Neither player sees the other's address, and the host asks no STUN server.

- The place's secret (8 random bytes, in the answer to the host's OPEN) is needed for every SEND, KEEP, LOCK and
  CLOSE; nothing goes to a host until it has shown it got the secret, so a spoofed OPEN can't aim the relay at
  someone (it closes in 10 s). An OPEN is answered with fewer bytes than it has.
- Once the second player is in, the host LOCKs the place to it: anyone else's packets to the port are dropped.
- One address holds 4 places at most; each host and each sender may pass 64 KB a second (a match needs about 10).
  A place its host hasn't heard from in a minute closes. The relay logs counts, never addresses.

## Tests

- `MVC2_NET_STRESS=N`: GekkoNet's stress session, each frame N frames back and run again, checksums compared.
- Two PC exes on one machine: `--host 7124` and `--join 127.0.0.1:7124` (or `lan:7124`, or a code), each with
  `MVC2_FRAMES`, the press list (each side plays its half), `MVC2_NET_LOG` to compare checksums, `MVC2_NET_LAG=ms,
  jitter,loss` for a bad line, `MVC2_NET_MODE=delay` for delay-based.
- The MiSTer against the PC: the MiSTer gate's `plain` part with `GATE_ARGS="--host 7000"` and the PC joining `lan`
  with `MVC2_FPS=59.94`.
- `port/net/test_net_code.c`: the room codes and the STUN parser, under ASan and UBSan (WSL's gcc).
- `MVC2_NET_CUT=every,for` (ms): a lag switch, sending nothing for `for` ms every `every` ms.
  `MVC2_NET_TEST_DESYNC=frame`: this side alone holds left for 30 frames from there, to check the ending.
  `MVC2_NET_RELAY=ip:port`: host through a relay (a test run's code is in the log).
- `tools/maint/fc_netpair.sh`: a Fightcade replay over a pair, the MiSTer hosting and the PC joining `lan`. Each
  side plays its own player's half of the replay's inputs, from a script with its own executable's addresses, both
  built as Flycast rounds (`-DMVC2_FMAC=OFF`), and each side's trace is compared with Flycast's RAM. Delay-based at
  delay 0, both sides matched Flycast on every game frame of a 3,944-frame fight. At delay 1 they still agree with
  each other, but the replay can't be checked: its first input after the script's sync would have to be sent a frame
  before the game gets there.
- The handhelds in emulators: Azahar's `soc` service uses the host's sockets, so a 3DS build in it can join a PC
  with the same codes and LAN search; PPSSPP's infrastructure sockets (`sceNetInet`) are newer and need trying.
