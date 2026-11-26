# Mismatch triage: Captain Commando (38)

## recovery (1)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `38:norm_5hk` | Captain Commando: Stand HK | rec -52, blk +50 |  | Captain Commando's 5HK hops when the cg_type of row 1 turns 0 at tick 6, lands through pl_land_ck3 at tick 29 and plays rows 7-11 of 8:2 through pl_char_set2, 25 ticks, to a total of 53. The model lists the normal without its routines, so no routine run happens and the row keeps the animation's recovery of 91, which counts row 5 (ctr 64) whole; the landing leaves that row 18 ticks in. The game's 53 ticks against the last box at 14 give the measured recovery of 39. (residual, `src/s_pl38.c:383-413; src/s_pl38.c:416-431; tools/gen_movelists.py:698-700`) |
