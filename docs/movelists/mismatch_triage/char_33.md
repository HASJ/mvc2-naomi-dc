# Mismatch triage: Iron Man (33)

## adv-proj (3)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `33:sp_unibeam:LP` | Iron Man: Unibeam (LP) | hit -8, blk -8 | timers | The routine run gives the hold of `cg_type` ticks before the second animation, and the recovery agrees (41). The advantage is computed on the timing from before the run, with the beam's hit stop not freezing Iron Man (the beam's work carries no HIT_OWNER). It is 8 above the measured one, for a reason not known. (residual, `src/s_pl33.c:1320,1352-1355; src/shl33_00.c:98,200-201; src/pl_dmg.c:177-179`) |
| `33:sp_unibeam:HP` | Iron Man: Unibeam (HP) | hit -5, blk -5 | timers | The same as the LP row: the recovery agrees through the routine run (58), and the advantage is 5 above the measured one, for a reason not known. (residual, `src/s_pl33.c:1320,1352-1355; src/shl33_00.c:98,200-201; src/pl_dmg.c:177-179`) |
| `33:sp_proton:*` | Iron Man: Proton Cannon | blk +21 | timers | As War Machine's Proton Cannon: the effect run gives the startup and the recovery as measured (14, 199). The hit column is the reaction of the beam's first hit (Launch) where the measured pass ends in KD, and the block advantage keeps the model's basis, which does not take the run's total. (residual, `src/s_pl33.c:1775,1800; tools/gen_movelists.py:799-809,881-883`) |

## adv-normal (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `33:norm_2hk` | Iron Man: Crouch HK | blk +2 |  |  |

## adv-special (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `33:sp_repulsor:LP` | Iron Man: Repulsor Blast (LP) | blk -35 | timers | A burst of four shots, one every 8 ticks (12 for the strong button): the measured block advantage is the last shot's, the model has one hit tick, and the run's shorter total (rec 8, equal to m) moves the model's figure two ticks further. (situational, `src/s_pl33.c:1496-1527`) |
| `33:sp_repulsor:HP` | Iron Man: Repulsor Blast (HP) | blk -40 | timers |  |
