# Mismatch triage: Thanos (36)

## adv-proj (4)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `36:sp_sphere:LK` | Thanos: Death Sphere (LK) | hit +66 | timers | The sphere carries ATR_SHOT_HOLD: on a hit it catches the defender, waits for the defender's hit stop to end, puts it in the dizzy animation and holds it for timer0 = 90 ticks (Thanos on point), then frees it with pl_stand_ret. The defender is free 91 ticks after its hit stop where the model counts a hitstun of 25, so the hit advantage is 66 above the model's (+6 against +72). The block column agrees. (residual, `src/shl36_03.c:72,110-118,140-160,176-189`) |
| `36:sp_sphere:HK` | Thanos: Death Sphere (HK) | hit +66 | timers | The sphere carries ATR_SHOT_HOLD: on a hit it catches the defender, waits for the defender's hit stop to end, puts it in the dizzy animation and holds it for timer0 = 90 ticks (Thanos on point), then frees it with pl_stand_ret. The defender is free 91 ticks after its hit stop where the model counts a hitstun of 25, so the hit advantage is 66 above the model's (+0 against +66). The block column agrees. (residual, `src/shl36_03.c:72,110-118,140-160,176-189`) |
| `36:sp_reality:*` | Thanos: Gauntlet Reality | blk +38 | timers |  |
| `36:sp_power:*` | Thanos: Power Gem | blk +1 | timers |  |

## proj-hyper (2)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `36:sp_space:*` | Thanos: Gauntlet Space | st +12, rec -13, blk +128 | timers |  |
| `36:sp_soul:*` | Thanos: Soul Gem | rec +202, blk -77 | timers | The owner is not frozen by the shot's hit stop and the box shows one tick before the hit check sees it; both are applied to the first hit. The hyper makes more works; the measured block belongs to a hit 125 ticks after the measured hit tick. The effect run (entry 4.3c) gives the shot's last hit tick. (residual, `src/shl36_04.c:82,103,273,322,365`) |
