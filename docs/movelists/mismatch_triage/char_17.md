# Mismatch triage: Cable (17)

## proj-hyper (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `17:sp_hviper:*` | Cable: Hyper Viper Beam | st -22, rec +172 | timers |  |
| `17:sp_timeflip:*` | Cable: Time Flip | rec -45, blk +61 | timers | Cable's Time Flip stands him up on the first timeflip_move call after timeflip_fly_flag is cleared (s_pl17.c:1465-1475), and the shot clears it on its first hit on a fighter, when it leaves the screen or when its timer0 runs out (shl17_05.c:102-107; shl17_05.c:139-151). So his recovery ends where the shot meets the opponent: in the hit pass the opponent is hit on line 2844 and Cable is free on line 2846 (rec 2), and in the far pass the hit comes on line 2457 and he is free on line 2459 (rec 25). In the block pass he is free on line 3233 and the defender leaves block stun on line 3265, which is the measured +32. The model plays the move's animation to its end (rec 47, blk -29), and when the shot meets the opponent depends on the distance. (situational, `src/s_pl17.c:1446-1496; src/shl17_05.c:102-153; handoff/trace-17.txt line 2457; handoff/trace-17.txt line 2459; handoff/trace-17.txt line 2844; handoff/trace-17.txt line 2846; handoff/trace-17.txt line 3233; handoff/trace-17.txt line 3265`) |

## proj-special (4)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `17:sp_viper:LP` | Cable: Viper Beam (LP) | st +3, rec +20, hit -12, blk -12 | timers |  |
| `17:sp_viper:HP` | Cable: Viper Beam (HP) | st +3, rec +46, hit -14, blk -14 | timers |  |
| `17:sp_crackdown:LK` | Cable: Crackdown (LK) | st +12, rec +21, blk -20 | timers |  |
| `17:sp_crackdown:HK` | Cable: Crackdown (HK) | st +12, rec +24, blk -25 | timers | Crackdown is Cable's own charge: crackdown_init steps 21:18, crackdown_move starts the dash on its type-4 frame at call 16, and crackdown_dash plays 21:20 when timer0 = 12 runs out, Cable comes within 90 of the opponent or he hits; 21:20's first frame (2 ticks) carries his own attack box with the heavy hit row, so the run that starts close measured 18 and 2 active ticks, and the start depends on the distance the dash covers. 21:20 lasts 37 ticks and crackdown_end frees Cable when it runs out, so the recovery after the 2 active ticks is 35 and a block on its first tick leaves 18 - 37 = -19. The model knows neither the dash nor 21:20: it reads the move as the blast shl17_04 leaving on the first frame of 21:18 with a type code (0x02 at tick 6) and ends it with 21:18 (17 ticks), so it shows 6, recovery 11 and +6. (residual, `src/s_pl17.c:1865-1882; src/s_pl17.c:1885-1911; src/s_pl17.c:1919-1930; src/s_pl17.c:1933-1953; src/shl17_04.c:11-26; include/pl17_def.h:41; tools/move_editor/frame_data.py:1153`) |

## recovery (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `17:norm_5hp` | Cable: Stand HP | rec +37, hit -13, blk -37 |  | Cable's 5HP has no END_OF_DATA in pl17_stand_p_02, so the game plays on into pl17_stand_p_03 (14 ticks), whose cg_type 4 row sets timer0 = hp_time_tbl[0] = 8 when no second shot is pressed, then pl17_stand_p_04 (15 ticks) and the cg_type 5 loop row, where timer0 going below 0 calls pl_stand_ret. The model lists only 7:2 and no routines, so the row keeps 7:2's own recovery of 8. The game's 18 + 14 + 15 + 8 = 55 ticks against the last box at 10 give the measured recovery of 45, and the block advantage falls by the same 37. (residual, `src/s_pl17.c:621; src/s_pl17.c:624-667; data/char_17.c:764-794; tools/gen_movelists.py:698-700`) |
