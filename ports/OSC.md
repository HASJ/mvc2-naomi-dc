# OSC output: the fight's state

The PC, Linux and MiSTer builds can send the fight's state over UDP as [OSC](https://opensoundcontrol.stanford.edu/)
messages, for scoreboards, stage lights, LED displays and visuals (TouchDesigner, Chataigne, Max). It only reads the
game: nothing in the game changes, and it is off until you say where to send it. The OSC output was contributed by
danielhuebert to the Capcom vs. SNK 2 port; this is its Marvel vs. Capcom 2 version, with this game's messages.

## Turning it on

In `mvc2.cfg` (on the MiSTer, `games/mvc2/mvc2.cfg`):

```
osc = scoreboard-pc:9000      # HOST or HOST:PORT (9000 if none); off by default
```

`MVC2_OSC=HOST:PORT` does the same from the environment (`MVC2_OSC_HOST` and `MVC2_OSC_PORT` too). The log says
`osc: sending to ...` when it starts.

The PC, Linux and MiSTer builds have it (`-DMVC2_OSC=OFF` leaves it out); the 3DS and the PSP don't.

## The messages

One OSC bundle a frame, when something in it changed, and once a second otherwise, so a receiver started late
catches up. A bundle is under 1.4 KB, one Ethernet frame.

A team's messages carry three values, one for each of its characters in the order they were picked; a character
keeps its place among the three through the fight, and `place` and `point` say who is fighting.

| Address                | Type | Meaning                                                               |
|------------------------|------|-----------------------------------------------------------------------|
| `/mvc2/frame`          | i    | the frame it was sent on                                              |
| `/mvc2/mode`           | s    | `arcade` or `dc`                                                      |
| `/mvc2/scene`          | s    | where the game is (below)                                             |
| `/mvc2/active`         | i    | 1 while a fight is on: the game's, or the attract mode's demo         |
| `/mvc2/p1/char`        | iii  | the characters, 0 to 58                                               |
| `/mvc2/p1/name`        | sss  | their names (`Ryu`)                                                   |
| `/mvc2/p1/health`      | fff  | vital / 144, 0 to 1; 0 once beaten                                    |
| `/mvc2/p1/red`         | fff  | where the red vital ends, 0 to 1: `red` - `health` can come back      |
| `/mvc2/p1/assist`      | iii  | the assist types: 0 alpha, 1 beta, 2 gamma                            |
| `/mvc2/p1/place`       | iii  | each one's place in the team: 0 on point, 1 and 2 its partners, as the game draws their vitals |
| `/mvc2/p1/in`          | iii  | 1 while on the screen: on point, called in to assist, or in a team hyper combo |
| `/mvc2/p1/point`       | i    | which of the three is on point, 0 to 2                                |
| `/mvc2/p1/gauge`       | f    | the hyper combo gauge, 0 to 5: its level and the part of the next     |
| `/mvc2/p1/gauge/level` | i    | its level, 0 to 5                                                     |
| `/mvc2/p1/combo`       | i    | the hits of the team's combo, as the game counts them; 0 again once the opponent recovers (the game's "N HITS" stays up a while longer) |
| `/mvc2/p1/hyper`       | i    | while a hyper combo runs: 1, or 2 or 3 for the second or third of a chain of delayed hyper combos; else 0 |
| `/mvc2/p1/hyper/team`  | i    | 1 during a team hyper combo                                           |
| `/mvc2/p1/cpu`         | i    | 1 while the computer plays this side                                  |
| `/mvc2/p1/wins`        | i    | the side's wins in a row against the other player                     |
| `/mvc2/p2/...`         |      | the same for player 2                                                 |
| `/mvc2/time`           | i    | the clock, 99 to 0; -1 in a fight with no time limit                  |
| `/mvc2/stage`          | i    | the stage, from 0                                                     |
| `/mvc2/fight/no`       | i    | 0, or 1 and 2 against Abyss's second and third forms                  |
| `/mvc2/fight/state`    | i    | 0 and 1 before the entrances, 2 the entrances, 3 ready, 4 the fight, 5 over, 6 the winner's pose, 7 Abyss's next form, 8 the bonus, 9 leaving |
| `/mvc2/fight/winner`   | i    | once the fight is over (state 5 on) the side that won, 0 or 1; else -1, and for a draw |
| `/mvc2/fight/result`   | i    | -1 while it goes on, then 0 a KO, 1 both teams beaten, 2 a draw on time, 3 a win on time |

The teams, the clock and the fight are sent only while `/mvc2/active` is 1.

`/mvc2/scene` is `boot`, `attract`, `demo` (the attract mode's fight), `select`, `versus` (the teams shown before a
fight), `fight`, `result` (after it), `continue`, `ending`, `gameover`, or `menu` (the arcade's test menu, the
Dreamcast's mode menu).

## How it reads the game

Each game program (the arcade's and the Dreamcast's) is built with `port/game/fight.c`, which copies the fields above
from its own `pl_work`, `vs_sys_work` and `SystemWork`, compiled with that program's headers. The program hands it to
the host in `HOST_PROGRAM`'s `fight`, and `port/sdl/osc.c` calls the running program's once a frame, after the game's
frame, so an F9 switch is followed. On Linux and the MiSTer a thread of its own sends it, so the game never waits on
the network. A bundle the network can't take is dropped. In a netplay game it reads the frame shown, which a late
input from the other side can still change.

## Without the game

`tools/osc-sim.py` sends the same bundles from a made-up match, so a receiver can be set up anywhere Python 3 runs:

```sh
python3 tools/osc-sim.py                                   # to 127.0.0.1:9000
python3 tools/osc-sim.py --p1 Ryu,Cable,Sentinel --p2 Storm,Magneto,Psylocke
python3 tools/osc-sim.py --host scoreboard-pc --port 9000
```

`--mode`, `--fps` and `--seed` (the same match again) set the rest.
