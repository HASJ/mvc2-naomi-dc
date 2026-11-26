# Mismatch triage: Silver Samurai (2f)

## busy (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `2f:sp_elem_k:*` | Silver Samurai: Toki-Rai / Toki-Hyo / Toki-En (P / LK / HK) | rec -1 | timers | elem_k_init sets timer0 = 32 and 21:40, and elem_k_set counts the timer once a frame from the init frame on; on the cg_type frame of 21:40, 22 ticks in, it starts the hyper with 10 counts left. elem_k_wait sets 21:5 when --timer0 < 0, on its 11th call, so Silver Samurai is in 21:40 for 22 + 11 = 33 frames and 21:5 (18 ticks) ends with atck_end: 33 + 18 - 1 + 45 = 95. The model plays 21:40 whole (34 ticks, the first in the init frame) and 21:5, 34 + 18 - 1 + 45 = 96: the timer leaves 21:40 one tick before its end. (residual, `src/s_pl2f.c:1634-1643; src/s_pl2f.c:1658-1667; src/s_pl2f.c:1713; src/s_pl2f.c:1724-1732; src/s_pl2f.c:1735-1741`) |

## adv-proj (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `2f:sp_shuriken:*` | Silver Samurai: Shuriken | hit +20, blk +21 | timers | Silver Samurai's Shuriken hits again in place: after each hit the shot counts its hit_stop down by 2 a call, re-arms with HIT_RESET and stops after sub_type hits, and sub_type comes from hits_tbl indexed by the element he holds (shl2f_00.c:62; shl2f_00.c:94-97; shl2f_00.c:162-192). shot_rearm finds no constant for sub_type, so it returns None and the model counts one hit's stun (shot_hit.py:813-815). In the hit pass the opponent stays in hit stop from line 32302 to line 32322 and in hit stun to line 32334, and Silver Samurai is free on line 32346, which is the measured -11; in the block pass the defender leaves block stun on line 32423 and he is free on line 32427, which is the measured -4. (residual, `src/s_pl2f.c:902-915; src/shl2f_00.c:54-116; src/shl2f_00.c:121-193; tools/move_editor/shot_hit.py:727-761; tools/move_editor/shot_hit.py:813-815; handoff/trace-2f.txt line 32302; handoff/trace-2f.txt line 32322; handoff/trace-2f.txt line 32334; handoff/trace-2f.txt line 32346; handoff/trace-2f.txt line 32423; handoff/trace-2f.txt line 32427`) |
| `2f:sp_hshuriken:*` | Silver Samurai: Cho-Shuriken | blk +15 | timers | Silver Samurai's Cho-Shuriken sets three shots of the Shuriken's work, types 1 to 3 (s_pl2f.c:1573-1575), and each hits again in place after its hit_stop counts down by 2 a call, up to sub_type hits from hits_tbl indexed by the element (shl2f_00.c:62; shl2f_00.c:94-97; shl2f_00.c:162-192). shot_rearm finds no constant for sub_type, so it returns None and the model counts one hit's block stun (shot_hit.py:813-815). In the block pass the defender is in block stun from line 36017 to line 36047 and Silver Samurai is free on line 36090, which is the measured -42. (residual, `src/s_pl2f.c:1573-1575; src/shl2f_00.c:54-116; src/shl2f_00.c:121-193; tools/move_editor/shot_hit.py:813-815; handoff/trace-2f.txt line 36017; handoff/trace-2f.txt line 36047; handoff/trace-2f.txt line 36090`) |

## adv-special (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `2f:sp_dash:*` | Silver Samurai: Running Hyakuretsutou | blk +1 |  | sp_dash_init runs sp_dash_move in the same tick, and its pl_char_move advances the first 4-tick row of animation 21:11, so the game shows that row for 3 ticks: 43 active ticks with 23 box ticks and one tick less block advantage. The model counts the full first row. (residual, `src/s_pl2f.c:1318,1324-1339,1354`) |

## proj-hyper (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `2f:sp_raimei:*` | Silver Samurai: Raimeiken | st +10, rec -11, blk +116 | timers | Silver Samurai's Raimeiken has two kinds of signal rows in 21:4: the type 1 rows make raimei_wait flash (row 2) and raimei_move set the effect pls2f_00, and the rows with cg_prm 1 (rows 4 and 6) make raimei_move start the shot, shl2f_02_start. raimei_init steps the animation once, so row 2 loads on tick 10 (the flash, not counted) and row 4 on tick 22, counted 21 as measured. The model takes the first type row, the flash, as the spawn and 21:6 (the effect) as the shot, st 11, 10 ticks early, and its recovery is longer by the same 10. The model's total with the busy_timer override, 147, is one tick more than the measured 146; that tick is not traced. The routine run stops at raimei_move's lever_sw_renda_ck, a button read. (residual, `src/s_pl2f.c:987-992; src/s_pl2f.c:1003-1015; src/s_pl2f.c:1023-1041; src/s_pl2f.c:1048-1051; tools/move_editor/move_overrides/char_2f.json:32-43`) |

## proj-special (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `2f:sp_rapid:*` | Silver Samurai: Hyakuretsutou | st +4 | timers |  |
