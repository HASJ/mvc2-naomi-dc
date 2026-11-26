# Mismatch triage: Colossus (32)

## busy (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `32:sp_armor:*` | Colossus: Super Armor | rec +50 | timers | sp_armor_init sets 22:3 and timer0 = 60 and makes the first step; on the cg_type frame, 4 ticks in, sp_armor_move starts the hyper flash, and armor_end calls pl_stand_ret when !--timer0 holds, on its 60th call. Colossus is busy for 4 + 60 - 1 + 45 = 108 frames. The model plays 22:3 once, 14 - 1 + 45 = 58: the timer's 60 calls stand where the model plays the last 10 ticks of 22:3. (residual, `src/s_pl32.c:1353-1355; src/s_pl32.c:1359-1374; src/s_pl32.c:1378-1382`) |

## adv-special (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `32:sp_dive:*` | Colossus: Super Dive | blk +81 | timers | The run gives st 7, act 86 and rec 52 as measured, where the page listed no recovery before. The advantage code puts the blocked hit on the first tick of the 86-tick dive, so the block advantage counts the whole dive and the recovery against the block stun (-120); the measured block (-39) comes from a contact later in the dive. (residual, `src/s_pl32.c:1430-1512; tools/gen_movelists.py:881-883; tools/move_editor/frame_data.py:1138-1148`) |

## open-special (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `32:sp_swing:LP` | Colossus: Giant Swing (LP) | act -20 | timers | Colossus's Giant Swing LP steps 21:4 in the call that sets it (swing_init calls swing_move), so its last row, box 64 held at ctr 255, starts on call 22, and swing_move sets timer0 = 10 there. On a whiff swing_rush counts --timer0 once a call from call 23 and sets 21:6, which has no box, when it reaches 0 on call 32. The box lasts 32 - 22 = 10 ticks and 21:6 gives the 17 of recovery, as measured. The routine run gives no result for this move, so the row times the hold row as 30 ticks (HOLD_DUR). (residual, `src/s_pl32.c:1235-1334; tools/move_editor/frame_data.py:74; tools/gen_movelists.py:796-813`) |
| `32:sp_swing:HP` | Colossus: Giant Swing (HP) | act -10 | timers | Colossus's Giant Swing HP steps 21:5 in the call that sets it (swing_init calls swing_move), so its last row, box 64 held at ctr 255, starts on call 22, and swing_move sets timer0 = 20 there. On a whiff swing_rush counts --timer0 once a call from call 23 and sets 21:7, which has no box, when it reaches 0 on call 42. The box lasts 42 - 22 = 20 ticks and 21:7 gives the 17 of recovery, as measured. The routine run gives no result for this move, so the row times the hold row as 30 ticks (HOLD_DUR). (residual, `src/s_pl32.c:1235-1334; tools/move_editor/frame_data.py:74; tools/gen_movelists.py:796-813`) |
