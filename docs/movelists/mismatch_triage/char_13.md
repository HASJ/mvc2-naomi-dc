# Mismatch triage: Ruby Heart (13)

## adv-proj (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `13:sp_sublimation:*` | Ruby Heart: Sublimation | blk +23 | timers | Sublimation's pillar re-arms its strike (row 63: hit stop 12, blockstun 18) on every tick where the global game timer is a multiple of 14, for as long as it rises and stays up, and it ignores its own hit stop, so it can hit again 14 ticks after any re-arm whatever the hit stop. The model counts one hit on tick 34 of 47 ticks, +16 on block; the measured +39 puts the last hit 23 ticks later than the model's, which takes at least one later re-arm. Which game-timer ticks fall in the pillar's life, and so how many hits land and when, depends on the timer's phase when Ruby Heart starts the move. (situational, `src/shl13_00.c:241-272,1053-1097; src/s_pl13.c:1547-1556; src/pl_dmg.c:184-185`) |

## proj-spawn (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `13:sp_mille:*` | Ruby Heart: Mille Fantomes | st +34, rec -34, blk +117 | timers |  |

## proj-hyper (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `13:sp_paretonnre:*` | Ruby Heart: Pare-tonn're | rec +194, blk -14 | timers |  |
| `13:sp_magie:*` | Ruby Heart: Tour De Magie | st -4, rec +170, blk +97 | timers | Ruby Heart's Tour De Magie shot sets her routine_2 to 3, the catch path (magie_catch and the pick, strike and result states), after it takes the opponent, and to 11, magie_miss, when it falls to the floor without a catch (shl13_00.c:1838-1858; shl13_00.c:1898-1899; s_pl13.c:2307-2388). So the busy time depends on the pass: 359 ticks in the hit pass and 135 in the block pass (trace-13.txt lines 1382 and 1656). The measured -59 is the block pass's, where the defender leaves its second block stun on line 1595 and Ruby Heart is free on line 1654; the model has one busy time for every pass (rec 183), so it cannot give both rec and blk. The trace's hit pass gives st 14 and rec 335 (line 1382) where the stored row has 10 and 353, so the row is to be measured again. (residual, `src/shl13_00.c:1838-1865; src/shl13_00.c:1898-1899; src/s_pl13.c:2307-2388; handoff/trace-13.txt line 1382; handoff/trace-13.txt line 1595; handoff/trace-13.txt line 1654; handoff/trace-13.txt line 1656`) |

## proj-special (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `13:sp_rafale:*` | Ruby Heart: Rafale Cannon | rec -106, blk +169 | timers | Ruby Heart's Rafale reach effect sets her sub_no when it takes the opponent (shl13_00.c:1430-1439), and rafale_shot then plays the catch animation 21:(sub_no + 15) and the catch states; without a catch she plays 21:15 and the end states (s_pl13.c:1623-1655). So the busy time depends on the pass: 107 ticks in the hit pass, 44 in the block pass and 134 in the far pass, where the effect also catches (trace-13.txt lines 286, 352 and 157). The measured rec 92 is the hit pass's, and the measured +0 is the block pass's, where the defender and Ruby Heart are free on the same tick (line 350); the model has one busy time for every pass (rec 198), so it cannot give both. (residual, `src/shl13_00.c:1418-1455; src/s_pl13.c:1623-1662; handoff/trace-13.txt line 157; handoff/trace-13.txt line 286; handoff/trace-13.txt line 350; handoff/trace-13.txt line 352`) |

## mixed (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `13:sp_schwarz:LP` | Ruby Heart: Schwarzaile (LP) | act +8 | timers |  |
| `13:sp_flammeile:*` | Ruby Heart: Flammeile | act +8 | timers |  |
