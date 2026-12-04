# Netplay

How the netplay works, for anyone reading or changing it. How to play is in `port/dist/PLAYING.md`.

## An example

One player hosts, the other joins with the host's code:

```
mvc2 --host
mvc2 --join 600010-302N4H-MASW94
```

1. The host asks a STUN server which address and port the internet sees for its game socket. That, and a random
   key new each time, make its code.
2. The joining side reads the address from the code and sends a hello: its settings, a public key, and a tag made
   with the code's key.
3. The host checks the tag and answers with a welcome and a cookie. It keeps nothing until a ready brings the
   cookie back, then sends go.
4. Both sides now share keys that only they have. Each game starts again from the same defaults, and every packet
   from then on is encrypted.

On a LAN, `--join lan` finds the host by broadcast, with no code. A host can also go through a relay
(`net_relay`), so that neither player sees the other's address.

## Where it lives

- `port/net/net_play.c`: the session, on [GekkoNet](https://github.com/HeatXD/GekkoNet) (in `port/ext/gekkonet`;
  `VERSION.txt` lists the local changes). The handshake, the two modes, the LAN search, the codes and the checks.
- `port/net/net_udp.c`: the UDP socket and LAN broadcasts.
- `port/net/net_code.c`: room codes and STUN messages, with no I/O (`test_net_code.c` tests and fuzzes them).
- `port/net/net_relay.c`: a host's packets through a relay. `port/relay/mvc2_relay.c` is the relay itself, and
  `net_relay.h` describes its protocol.
- `port/ext/monocypher`: [Monocypher](https://monocypher.org), for the keys and encryption.
- `port/naomi/naomi_state.c`, `state_undo.c`, `port/sys/state_watch.c`: saving and loading the game's state for
  rollback, and the checksum both sides compare.
- The front ends: `port/sdl/netplay.c` (Windows, Linux) and `port/mister/mister_net.c`. Each fills in a
  `NET_FRONT`: its clock, the connecting screen, and whether it can roll back.

## Rollback and delay-based

| | Rollback | Delay-based |
|---|---|---|
| How | predicts the other side's input and puts frames right when it arrives | each frame waits for the other side's input |
| Delay | from the ping (`net_delay = auto`) | the same |
| State | saved each frame, only what changed | never saved |
| Checksum | every 16th frame | part of the state each frame, compared every 16th |

The two sides agree on the lower of their settings: if either can't roll back, both play delay-based. They also
need the same release, the same game data and the same protocol (`PROTO` in `net_play.c`, now 13).

A player's input is 4 bytes in both modes: the JVS buttons as `net_pack_input` (`port/include/naomi_input.h`) packs
them into 16 bits, low byte first, with the dash and super jump buttons in the low bits the JVS leaves unused (bit 0
dash, bit 1 super jump); then the coin (0 or 1) and a zero.

Both sides must run every frame the same way. So denormals are flushed to zero (as on the arcade's CPU), there are
no fused multiply-adds, and the checksum treats pointers the same way on every machine.

## Safety

- Nothing from the network is loaded as state or handed to the game's code. A peer sends only checked handshake
  fields, inputs (masked to a player's buttons) and checksums. Saves are never sent.
- Over the internet, a hello must carry the code's key, and the host checks it first, so a scan learns nothing.
  A LAN or VPN join needs no key.
- The host keeps nothing for a hello, so faked hellos can't hold the game.
- Each run makes new X25519 keys. Every packet after the start is sealed with XChaCha20-Poly1305, and forged,
  damaged or repeated packets are dropped.
- No answer to a stranger is bigger than the question, and answers are rate-limited.
- If the two games ever differ, the match ends and says so. Long holds of the other side's input are counted and
  shown at the end.
- A session that doesn't start within a minute, or goes quiet for 10 seconds, ends.

## Finding each other

- **LAN:** the joining side broadcasts on the host's port (7000), and a host waiting for a player answers.
- **Code:** 18 characters holding the host's internet address, port and key. Most routers only let the joining
  side in once the host has sent to it, so the joining side shows a code of its own, which the host can enter.
- **Address:** `IP:PORT`, on a LAN or VPN, or over the internet to a forwarded port with `net_open = on`.
- **Relay:** `mvc2-relay` on any server gives each host a port of its own, which goes in the host's code, and
  passes packets both ways. It keeps nothing for a request until the host has shown its address is real, needs a
  secret for anything the host asks, and locks the port to the second player once they are in. Senders the host
  hasn't answered share one small rate and are the first to lose their place, so a flood can't swamp the host or
  push out the player it is talking to. It logs no addresses.

## Testing

Two copies on one machine:

```
mvc2 --host 7124
mvc2 --join 127.0.0.1:7124
```

- `MVC2_NET_LAG=ms,jitter,loss`: a bad line.
- `MVC2_NET_CUT=every,for`: a lag switch, sending nothing for `for` ms every `every` ms.
- `MVC2_NET_MODE=delay`: delay-based play.
- `MVC2_NET_STRESS=N`: each frame rolled back N frames and run again, with the checksums compared.
- `MVC2_NET_TEST_DESYNC=frame`: this side alone holds left for 30 frames from there, to check that the match ends.
- `MVC2_NET_RELAY=ip:port`: host through a relay.
- `MVC2_NET_LOG=file`: each side's checksums, to compare.
