# Mismatch triage: Marrow (16)

## adv-proj (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `16:sp_stinger:*` | Marrow: Stinger Bones | blk +26 | timers |  |

## adv-special (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `16:sp_ride:*` | Marrow: Ride and Slash | blk +8 |  |  |

## proj-spawn (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `16:sp_bone:LP` | Marrow: Bone-merang (LP) | st +15, rec -15 | timers | Marrow's ground Bone-merang throws the shot on the cg_type frame of 21:0 at call 22 (bone_init steps, bone_move tests cg_type before pl_char_move). The shot starts with atck_flag 0 and timer0 = 16; shl16_00_fly sets atck_flag only on the pass where the count reaches 0, its 16th, at call 37, which is the measured startup (the snapshot shows the box from that pass; hit_work_set follows in shl16_00_strike on the next pass). The model puts the startup on the spawn tick plus the box of the shot's first frame, 22, and does not read the count: 15 ticks short. The total of 50 agrees, so the recovery is 28 against 13. (residual, `src/s_pl16.c:1044-1049; src/s_pl16.c:1053-1058; src/shl16_00.c:15,62,114-115,122; src/shl16_00.c:163-171; src/shl16_00.c:207`) |
| `16:sp_bone:HP` | Marrow: Bone-merang (HP) | st +15, rec -15 | timers | The same as the LP row: the shot thrown at call 22 (21:1, cg_type frame at tick 22) sets atck_flag only on its 16th pass, when shl16_00_fly counts timer0 = 16 down to 0, at call 37, the measured startup. The model gives 22, 15 ticks short, and with the total of 50 on both sides the recovery is 28 against 13. (residual, `src/s_pl16.c:1044-1049; src/s_pl16.c:1053-1058; src/shl16_00.c:62,114,122; src/shl16_00.c:163-171`) |

## open-special (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `16:sp_ricochet:LK` | Marrow: Ricochet Slash (LK) | st -1, act +17 | st-1, timers | Ricochet Slash waits for a wall at the required height before turning. In the whiff pass Marrow enters the turn at y=240, hits the attacking row 12 ticks later, and keeps the box until the dive lands after 21 active ticks. The model reads a four-tick box and has no timed wall turn or landing, while the trace yields startup 40 at this placement and 48 in the close pass. (situational, `src/s_pl16.c:1200-1277; .superpowers/sdd/2026-11-24-movelist-mismatch-fixes/traces-9d/trace-16.txt:44,56,161,179,230,242,360`) |
| `16:sp_ricochet:HK` | Marrow: Ricochet Slash (HK) | st +7 | timers | Marrow's Ricochet Slash HK computes its flight from the screen camera (scr_work.eye[0].x, src/s_pl16.c:1174) and rises in ricochet_rise until pos.y >= ground_y + DOT_Y(104.0f) and wall_flag is set (src/s_pl16.c:1215), then dives in ricochet_atck, so its startup depends on where the move starts on the screen. The first box comes on tick 40 in the far 1 pass, 35 in the far 2 pass and 48 in the far 0 pass, and the dive hits the dummy in each (trace lines 1010, 1325 and 1622: box1 and p2stun=1). The routine run stops at ricochet_init's local table Float spd[2][2] (src/s_pl16.c:1161), a declaration it does not read, so the row keeps the animation's 41/4/-. (situational, `src/s_pl16.c:1159-1267; .superpowers/sdd/2026-11-24-movelist-mismatch-fixes/traces-9a/trace-16.txt:1010,1325,1622`) |

## recovery (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `16:norm_5hp` | Marrow: Stand HP | rec +16, blk -16 |  | Marrow's 5HP runs stand_hp_start, which sets 7:4 when 7:2 ends, and stand_hp_end plays 7:4 out before pl_stand_ret. The model lists only 7:2 and no routines, so no routine run happens and the row keeps 7:2's recovery of 16. 7:2's 29 ticks and 7:4's 16 give a total of 45 against the last box at 13, the measured recovery of 32. (residual, `src/s_pl16.c:567-603; tools/gen_movelists.py:698-700`) |
