# Mismatch triage: War Machine (2e)

## adv-proj (5)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `2e:sp_cannon:LP` | War Machine: Shoulder Cannon (LP) | hit -3 | timers |  |
| `2e:sp_cannon:HP` | War Machine: Shoulder Cannon (HP) | hit -8 | timers | The owner is not frozen by the missile's hit stop, now applied to the first missile. HP fires 5 missiles and LP 3, one every four ticks; the model's recovery is 26 short of the measured one because the count is not read, and the measured hit advantage belongs to a missile after the first. Which missile is not traced. (residual, `src/s_pl2e.c:1412-1413,1440-1443; src/shl2e_05.c:310; src/pl_dmg.c:177-179`) |
| `2e:sp_ccannon:LK` | War Machine: Shoulder Cannon, crouching (LK) | hit -1, blk -2 | timers |  |
| `2e:sp_ccannon:HK` | War Machine: Shoulder Cannon, crouching (HK) | hit -7, blk -7 | timers | The owner is not frozen by the missile's hit stop, now applied. HK fires 5 missiles and LK 3, one each time timer0 runs out; the measured advantage belongs to a hit 19 ticks (HK) and 11 ticks (LK) after the measured hit tick. Which missile is not traced. (residual, `src/shl2e_05.c:310; src/s_pl2e.c:1580-1581,1603-1609`) |
| `2e:sp_proton:*` | War Machine: Proton Cannon | blk +12 | timers | The effect run gives the startup and the recovery as measured (29, 199): proton_move waits for the shot's ready flag and proton_shot then counts timer0 = 120. The hit column is the reaction of the beam's first hit in the hit data (Launch) where the measured pass ends in KD, and the block advantage keeps the model's basis, which does not take the run's total. (residual, `src/s_pl2e.c:1930-1963; tools/gen_movelists.py:799-809,881-883`) |

## adv-normal (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `2e:norm_2hk` | War Machine: Crouch HK | blk +2 |  |  |

## adv-special (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `2e:sp_repulsor:LP` | War Machine: Repulsor Blast (LP) | blk -37 | timers |  |
| `2e:sp_repulsor:HP` | War Machine: Repulsor Blast (HP) | blk -40 | timers |  |
