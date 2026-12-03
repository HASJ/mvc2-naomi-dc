# Mismatch triage: Storm (2a)

## adv-proj (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `2a:sp_typhoon:LK` | Storm: Typhoon (LK) | hit +9, blk +9 | timers | The shot is eight pieces made in one call at 88 + 64 * n dots in front of Storm, each with timer0 = 8 * n + 1. Piece 0 wakes in its init call and registers on its next call; piece 1 wakes 8 ticks later and registers on the call after, 9 ticks after the init tick the model and the meter count from (every piece shows frame 0's attack box from its init tick). The measured advantages are piece 1's, 9 above the model's (-29/-36 against -20/-27); how many pieces reach the defender depends on the distance. (situational, `src/shl2a_00.c:20-29,66-77,82-101; data/char_2a.c:2066-2068; data/frame_box2a.c:120; src/dc/training_api.c:527-536`) |
| `2a:sp_typhoon:HK` | Storm: Typhoon (HK) | hit +9, blk +9 | timers | The shot is eight pieces made in one call at 88 + 64 * n dots in front of Storm, each with timer0 = 8 * n + 1. Piece 0 wakes in its init call and registers on its next call; piece 1 wakes 8 ticks later and registers on the call after, 9 ticks after the init tick the model and the meter count from (every piece shows frame 0's attack box from its init tick). The measured advantages are piece 1's, 9 above the model's (-33/-40 against -24/-31); how many pieces reach the defender depends on the distance. (situational, `src/shl2a_00.c:20-29,66-77,82-101; data/char_2a.c:2066-2068; data/frame_box2a.c:120; src/dc/training_api.c:527-536`) |

## proj-special (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `2a:sp_dtyphoon:*` | Storm: Double Typhoon | st +29, rec -30, blk +32 | timers | sp_dtyphoon makes the two columns shl2a_01 on the type frame of 21:21 at call 44 (no step); their init plays 23:19, which has no attack box and is not in the row's states, and does not step, so its type frame (tick 29) loads on call 72. There each column makes two more works with shl2a_01_set0 through LIST_TOP during the walk, which first run on call 73; their init sets atck_flag and 23:20, whose box is on frame 0, so the measured startup is 73, and the model, which takes 23:20 from the spawn tick, gives 44. Each column's init also writes the fighter's cg_ctr = (Rnd() & 3) + 1 on the frame that loaded at call 44 (4 ticks), so the fighter's 87 ticks become 84 to 87 by chance; the measured 73 + 13 = 86 is one of them, and the block column moves with the later hit and that random total. (residual, `src/s_pl2a.c:1298-1332; src/shl2a_01.c:17-34; src/shl2a_01.c:37-51; src/shl2a_01.c:70-115; src/shl2a_01.c:118-144; src/hit_work.c:60-70,100-110; src/all_move.c:18-24`) |
