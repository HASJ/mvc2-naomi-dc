# Mismatch triage: Sentinel (34)

## busy (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `34:sp_fly:*` | Sentinel: Flight | rec +3 | timers | flight_init sets timer0 = 16 and 26:0 and calls flight_move, which calls pl_stand_ret when !timer0-- holds: the 17th call, in frame 17, finds the timer at 0. No button is held after the command, so the test's second arm stays false. Sentinel is busy for 16 frames; the model takes the length of 26:0 less the init tick, 14 - 1 = 13. (residual, `src/s_pl34.c:1431-1437; src/s_pl34.c:1441-1448`) |

## adv-proj (3)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `34:sp_force:*` | Sentinel: Sentinel Force | hit +63, blk +63 | timers | Sentinel Force makes three drones beyond the screen edge behind Sentinel (scr_left minus 16 to 112 dots when he faces right) with their attack row and box set in the init, 144 dots above the ground, and they fly toward the defender (7 dots a tick with a light button, 3 with a heavy one). The meter and the model count the drones' boxes from the spawn tick, but the hit lands only once a drone has crossed the screen to the defender's body, 63 ticks later on both columns in the harness (-37/-44 against +26/+19). The flight depends on where the camera and the defender stand. (situational, `src/s_pl34.c:1325-1334; src/shl34_01.c:74-130,136-162; include/pl_work.h:102,177`) |
| `34:sp_plasma:*` | Sentinel: Plasma Storm | blk -11 | timers |  |
| `34:sp_hforce:*` | Sentinel: Hyper Sentinel Force | blk +7 | timers | The shots leave from hforce_fire on a code timer after hforce_wait's animation ends, three of them 30 ticks apart; the spawn hint finds no flag (entries 4.3a and 4.3c). (residual, `src/s_pl34.c:1546-1584`) |

## open-hyper (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `34:sp_hdrive:*` | Sentinel: Hard Drive | act +24 | air, timers | Sentinel's rush 22:6 ends in the loop row pl34_super_06_loop (box 74), which is its own CG_NEXT, and hdrive_rush leaves it only when timer0 = 30 runs out, on its 31st call: the box shows ticks 10 to 39 and the first two frames of 22:7 (box 74) add ticks 40 and 41, so the active time is 32, not the 8 of one pass of 22:6. hdrive_init zeroes the speeds, so Sentinel stays at the height the job enters the move at (air:12, 12 ticks into a jump), and hdrive_fall drops him from there with spd.y -5 and acc.y -DOT_X(0.375) until pos.y is below the ground, then sets the landing 22:8. The recovery therefore depends on the height of the jump at the input, which no frame count holds; the model has no exit for the move and shows -. (situational, `src/s_pl34.c:1637-1642; src/s_pl34.c:1646-1662; src/s_pl34.c:1665-1685; src/s_pl34.c:1688-1719; src/s_pl34.c:1722-1737; data/char_34.c:1890-1905; tools/movelist_measure_jobs.txt:1743`) |
