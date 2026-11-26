# Mismatch triage: Cyclops (06)

## busy (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `06:sp_neckbreaker:*` | Cyclops: Running Neckbreaker | rec +27 | timers | grab_init sets timer0 = 28 and 15:10 and makes the first count; grab_run counts once a frame and does not call pl_char_move, so 15:10 stays on its first frame until the 28th count, in frame 28. grab_move then plays 15:10 (47 ticks) and calls pl_stand_ret at its end, so Cyclops is busy for 28 + 47 - 1 = 74 frames. The model has 15:10 alone, 47, and does not count the 27 frames the timer holds the animation. (residual, `src/s_pl06.c:1713-1728; src/s_pl06.c:1731-1734; src/s_pl06.c:1737-1747`) |

## adv-special (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `06:sp_gene:HP` | Cyclops: Gene Splice (HP) | blk +2 | timers |  |
