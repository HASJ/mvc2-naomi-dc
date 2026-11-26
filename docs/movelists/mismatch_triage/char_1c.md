# Mismatch triage: Mega Man (1c)

## proj-special (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `1c:sp_item:*` | Mega Man: Weapon Activation | st +16, rec -209, blk +222 | timers |  |

## recovery (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `1c:sp_hyper_rock:*` | Mega Man: Hyper Mega Man | rec +132, blk -8 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the ground pose 22:1 is summed whole, and the routine leaves it sooner (entry 4.3, unit R4). (residual, `src/s_pl1c.c:3802,3824`) |
