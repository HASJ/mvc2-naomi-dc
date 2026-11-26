# Mismatch triage: Blackheart (35)

## adv-proj (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `35:sp_thunder:LP` | Blackheart: Dark Thunder (LP) | blk +6 | timers |  |
| `35:sp_heart:*` | Blackheart: Heart of Darkness | blk +86 | timers |  |

## adv-normal (3)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `35:norm_5hp` | Blackheart: Stand HP | blk +34 |  | The body box whiffs high at the close setup and the first block comes from a fiend after the box has ended. Blackheart sends five copies of this attack and their shot row launches on hit. The guard pass measures the projectile block ending at tick 79, 12 ticks after Blackheart is free, while the computed -22 starts the guard clock at the body box. (situational, `src/s_pl35.c:566-584; src/shl35_04.c:159-176; data/hit_dt35.c:61; .superpowers/sdd/2026-11-24-movelist-mismatch-fixes/traces-9d/trace-35-new.txt:211,248,257,269`) |
| `35:norm_5hk` | Blackheart: Stand HK | blk +46 |  | Blackheart's standing HK spawns six fiends with a freeze reaction on hit. After the first block clears at tick 49, two fiend contacts refresh the guard at ticks 52 and 69 even though the body boxes have ended. The dummy is free at tick 95 and Blackheart at 89, so the final block gives +6 while the model's body hit gives -40. (situational, `src/s_pl35.c:612-622; src/shl35_04.c:640-651; data/hit_dt35.c:62; .superpowers/sdd/2026-11-24-movelist-mismatch-fixes/traces-9d/trace-35-new.txt:821,921,924,941,961,967`) |
| `35:norm_2hp` | Blackheart: Crouch HP | blk +28 |  | Blackheart spawns three crouching HP fiends, and later contacts use their launch row. The body block clears at trace tick 51, then a fiend starts a new block at tick 70 with no body box. Blackheart is free at tick 82 and the dummy at 97, giving +15 where the model uses the body recovery and gives -13. (situational, `src/s_pl35.c:589-606; src/shl35_04.c:367-383; data/hit_dt35.c:63; .superpowers/sdd/2026-11-24-movelist-mismatch-fixes/traces-9d/trace-35-new.txt:1125,1256,1359,1435,1478,1490,1505`) |
