# Mismatch triage: Psylocke (08)

## busy (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `08:sp_ninjitsu:L` | Psylocke: Ninjutsu (L) | rec +6 | timers | Psylocke plays 21:43 (29 ticks); at its end ninjitsu_vanish sets timer0 = 1, and ninjitsu_copy makes the copies one frame later. ninjitsu_wait holds her until a copy reaches the cg_type frame of 21:45, 20 ticks in, and sets warp_flag; she then plays 21:44 (34 ticks) and, with no attack button held, ninjitsu_fall returns her to a jump. Busy is 29 + 1 + 20 + 34 = 84. The model sums 21:43, 21:44 and 21:14 (29 + 34 + 15 = 78): 21:14 is the dash, which needs a button, and the 21 frames of the wait are not counted. (residual, `src/s_pl08.c:2004; src/s_pl08.c:2008-2019; src/s_pl08.c:2025-2043; src/s_pl08.c:2046-2062; src/s_pl08.c:2065-2093; src/s_pl08.c:2118-2125; src/pls08_00.c:73-74; src/pls08_00.c:93-101`) |
| `08:sp_ninjitsu:H` | Psylocke: Ninjutsu (H) | rec +6 | timers | Psylocke plays 21:43 (29 ticks); at its end ninjitsu_vanish sets timer0 = 1, and ninjitsu_copy makes the copies one frame later. ninjitsu_wait holds her until a copy reaches the cg_type frame of 21:45, 20 ticks in, and sets warp_flag; she then plays 21:44 (34 ticks) and, with no attack button held, ninjitsu_fall returns her to a jump. Busy is 29 + 1 + 20 + 34 = 84. The model sums 21:43, 21:44 and 21:14 (29 + 34 + 15 = 78): 21:14 is the dash, which needs a button, and the 21 frames of the wait are not counted. (residual, `src/s_pl08.c:2004; src/s_pl08.c:2008-2019; src/s_pl08.c:2025-2043; src/s_pl08.c:2046-2062; src/s_pl08.c:2065-2093; src/s_pl08.c:2118-2125; src/pls08_00.c:73-74; src/pls08_00.c:93-101`) |

## adv-proj (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `08:sp_blast:LP` | Psylocke: Psy-Blast (LP) | hit +32, blk +32 | timers | The shot hits about 32 ticks after it leaves: it starts 80 dots above and 26 behind the fighter and moves 9.06 a tick forward and 3.6 down, and the timing puts its hit on the spawn tick. Hit and block are short by the travel time. (residual, `src/shl08_00.c:42-45,92-101; src/s_pl08.c:1319-1323`) |
| `08:sp_blast:HP` | Psylocke: Psy-Blast (HP) | hit +32, blk +31 | timers | The shot hits about 32 ticks after it leaves: it starts 80 dots above and 26 behind the fighter and moves 9.06 a tick forward and 3.6 down, and the timing puts its hit on the spawn tick. Hit and block are short by the travel time. (residual, `src/shl08_00.c:42-45,92-101; src/s_pl08.c:1319-1323`) |

## adv-special (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `08:sp_leap:*` | Psylocke: Leaping Slash (hidden) | blk -9 |  |  |
| `08:sp_maelstrom:*` | Psylocke: Psy-Maelstrom | blk -45 |  |  |

## proj-hyper (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `08:sp_thrust:*` | Psylocke: Psy-Thrust | st -2, blk -11 |  | Psylocke's Psy-Thrust on the ground plays 21:32 (26 ticks, the init steps it once) and flashes on its last row (tick 24, not counted); on the step past its END, tick 26, thrust_dir_set sets a dash animation from pl08_thrust_char_tbl (21:23 to 21:30, every row a box) with lw->dash_timer = 15 + 30, and thrust_dash keeps it until the 45th call. The box runs 45 ticks from tick 26, counted 25: st 25 and act 45 as measured (the 540 pass). The row lists 21:31, 21:32, 21:33 and 21:14 but none of the dash animations, so the model sees no fighter box and takes the afterimage effect 27:0 as a shot spawned on the type 1 row of 21:31, the air start (st 27, no active column); the block column is that shot's basis, not the dash's last box. The routine run stops at the dispatcher's table index. (residual, `src/s_pl08.c:16-17; src/s_pl08.c:1729-1734; src/s_pl08.c:1761-1777; src/s_pl08.c:1781-1792; src/s_pl08.c:1880-1882; src/s_pl08.c:1917-1923; src/s_pl08.c:1947-1948`) |

## open-special (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `08:sp_spin:LK` | Psylocke: Psy-Blade (LK) | act -17 |  |  |
| `08:sp_spin:HK` | Psylocke: Psy-Blade (HK) | st +1, act -15 |  |  |

## recovery (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `08:cmd_6_hk` | Psylocke: Forward HK (hop) | rec -2, hit +1, blk +1 |  | Psylocke's 6HK sets its speeds on the first tick (DOT_X(3.5), DOT_Y(5), acc.y -DOT_Y(0.375)) and the landing test fires at tick 29 on row 10, where cg_ctr = 1 cuts that row's last 2 ticks, for a total of 43 instead of the data's 45. The model lists the normal without its routines, so no routine run happens and the row keeps the animation's recovery of 17. The game's 43 ticks against the last box at 28 give the measured recovery of 15, 2 frames less. (residual, `src/s_pl08.c:537-552; src/s_pl08.c:726-740; src/s_pl08.c:809-819; tools/gen_movelists.py:698-700`) |
