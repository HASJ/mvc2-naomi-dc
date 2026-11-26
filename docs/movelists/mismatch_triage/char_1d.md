# Mismatch triage: Roll (1d)

## recovery (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `1d:sp_hyper_roll:*` | Roll: Hyper Roll | rec +129, blk -5 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the ground pose 22:1 is summed whole, and the routine leaves it sooner (entry 4.3, unit R4). (residual, `src/s_pl1d.c:3704,3726`) |
