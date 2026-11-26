# Mismatch triage: Gambit (28)

## adv-special (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `28:sp_slash:HP` | Gambit: Cajun Slash (HP) | blk -5 |  |  |

## proj-spawn (4)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `28:sp_card:LP` | Gambit: Kinetic Card (LP) | st +1, rec -1, blk +2 | timers |  |
| `28:sp_card:HP` | Gambit: Kinetic Card (HP) | st +1, rec -1, blk +2 | timers |  |
| `28:sp_trick:LP` | Gambit: Trick Card (LP) | st +1, rec -1 | timers |  |
| `28:sp_trick:HP` | Gambit: Trick Card (HP) | st +1, rec -1 | timers |  |

## proj-hyper (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `28:sp_royal:*` | Gambit: Royal Flush | st -24, rec -47, blk +142 | timers |  |
| `28:sp_explosion:*` | Gambit: Cajun Explosion | st +32, rec -5, blk +32 | timers |  |

## open-special (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `28:sp_strike:*` | Gambit: Cajun Strike | st -14, act -1 | timers | The light Cajun Strike reaches 21:17 on move call 26 and switches to the dive at y=248 on call 34. The dive is boxed starting on call 40 and lands after the fifth active tick, with the same timing on both far passes. The model's 54 startup and six active ticks do not follow the wall turn and descent through the landing test. (situational, `src/s_pl28.c:1514-1641; .superpowers/sdd/2026-11-24-movelist-mismatch-fixes/traces-9d/trace-28.txt:63,88,96,102,196,236,505`) |

## mixed (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `28:sp_escape:*` | Gambit: Cajun Escape | st -13, rec +34 | timers | Cajun Escape jumps toward the screen edge (spd.x set to reach it in 20 ticks from scr_work.eye), waits on the wall flag, then dives at the opponent with a speed set from the distance to target_w, and the dive's attack animation 21:16 starts only on a call that sees a punch held. The startup and the recovery depend on where the fighters stand on the stage and on when the punch is held, so no single number holds; the measurement (note whiffed,unblocked) gives 38 and 46. The model adds up the animations 21:15, 1:4, 21:17, 21:18 and 21:16 and gives 51 and 12. (situational, `src/s_pl28.c:1503-1510; src/s_pl28.c:1833-1846; src/s_pl28.c:1860-1888; src/s_pl28.c:1912-1926`) |
