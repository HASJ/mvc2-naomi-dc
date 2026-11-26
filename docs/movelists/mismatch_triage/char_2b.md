# Mismatch triage: Sabretooth (2b)

## adv-normal (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `2b:norm_5lp` | Sabretooth: Stand LP | blk -9 |  | Sabretooth's 5LP re-arms on its cg_type row, and its second hit at tick 14 uses box 9, which reaches 92 dots. On block the first hit's pushback carries him back to 98 dots from the crouching Ryu at the wall, so the second hit misses and the last block is the first hit at tick 5. That hit's row is a 0x80 row with 5 ticks of hit stop and a gain of 2, so 17 ticks remain and 11 - 17 = -6 against the model's +3, which counts the second hit. On hit the second hit connects and the column matches. (situational, `src/s_pl2b.c:606-630; src/dc/training_api.c:15,111,119; ports/port/training/training_measure.c:1668-1670; ports/port/training/training_dummy.c:494-501; src/pl_dmg.c:619-632; src/pl_dmg.c:746-767; src/pl_dmg.c:918-959; src/chrdef.c:14-19; src/pl_main.c:907-914; src/pl_dm.c:259-268; src/pl_sub.c:1093-1104; src/hit.c:60; src/hit.c:226-257; include/pl_def.h:22-26; src/pl_sub.c:1591-1613; tools/move_editor/frame_data.py:1129-1184`) |

## proj-hyper (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `2b:sp_hbirdie:*` | Sabretooth: Hyper Birdie | st +28, rec +155, hit -18, blk -22 | timers | The owner is not frozen by the shot's hit stop, now applied to the first hit (the init registers, lag 0). The hyper spawns a shot from its move routine again and again; the measured advantage belongs to a hit about 135 ticks after the measured hit tick. The effect run (entry 4.3c) gives the shot's last hit tick. (residual, `src/shl2b_00.c:125; src/shl2b_01.c:78,104`) |
