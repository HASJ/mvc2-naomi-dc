# Mismatch triage: Doctor Doom (0f)

## adv-proj (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `0f:sp_cage:*` | Doctor Doom: Electric Cage | blk -2 | timers |  |

## adv-special (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `0f:sp_photon:*` | Doctor Doom: Photon Shot | blk +7 |  |  |

## startup (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `0f:sp_array:*` | Doctor Doom: Photon Array | st -1, blk -19 | st-1, timers | The run gives the beam its numbers (rec 21 equals m, st and act within one tick); the block advantage is the advantage half, which reads the model's one hit tick while the harness reports the block advantage of the whole beam pass. (residual, `src/s_pl0f.c:1588-1670`) |

## mixed (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `0f:sp_flame:*` | Doctor Doom: Sphere Flame | st -1, rec +56, blk -57 | st-1, timers | Doctor Doom's Molecular Shield calls flame_start from flame_init, so the animation steps once on the first call (src/s_pl0f.c:1914,1925); the measured startup is 15 against the model's 16. flame_move then holds the move until lw->flame_end_flag is set (src/s_pl0f.c:1949-1950), which shl0f_01 does once it has risen from ground_y + DOT_Y(176.0f) past ground_y + DOT_Y(512.0f) at DOT_Y(8.0f) a tick, 42 ticks (src/shl0f_01.c:77,82,101,147), and the move then plays Char_Super 6 to its end (src/s_pl0f.c:1950,1960-1963). The far 1 pass ends with 15/3/70 (trace line 225). The effect run reads ew->hit_flag as unknown after the shot's first active tick (tools/move_editor/routine_run_effects.py:34-37) and stops at shl0f_01_rise's test of it (src/shl0f_01.c:115), so lw->flame_end_flag is unknown at flame_move and the row keeps the first animation's 16/3/14. (residual, `src/s_pl0f.c:1909-1963; src/shl0f_01.c:77-150; tools/move_editor/routine_run_effects.py:34-37; .superpowers/sdd/2026-11-24-movelist-mismatch-fixes/traces-9a/trace-0f.txt:225`) |
