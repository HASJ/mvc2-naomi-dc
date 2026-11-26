# Computed versus measured mismatches: Servbot (3a)

10 move(s) where the in-game measurement differs from the computed frame data.

## Servbot (3a): Stand MP `norm_5mp`

Input `5MP`, status RANGE_UNPROVEN.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 7 | - |  |
| act | 4 | - |  |
| rec | 4 | - |  |
| hit | +11 | - |  |
| blk | +6 | - |  |

Harness note: chain_not_touched,first=0700

## Servbot (3a): Stand MK `norm_5mk`

Input `5MK`, status RANGE_UNPROVEN.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 7 | - |  |
| act | 4 | - |  |
| rec | 4 | - |  |
| hit | +11 | - |  |
| blk | +6 | - |  |

Harness note: chain_not_touched,first=0800

## Servbot (3a): Crouch MP `norm_2mp`

Input `2MP`, status RANGE_UNPROVEN.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 7 | - |  |
| act | 6 | - |  |
| rec | 21 | - |  |
| hit | -8 | - |  |
| blk | -13 | - |  |

Harness note: chain_not_touched,first=0900

## Servbot (3a): Kobun Fire (LP) `sp_fire:LP`

Input `236+LP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | 18 |  |
| act | - | 1 |  |
| rec | - | 67 |  |
| hit | - | -30 |  |
| blk | - | -45 |  |
- code timer: `shl3a_00_init:72 timer1 {'LP': 1, 'HP': 1}`
- code timer: `fire_init:724 timer0 {'LP': 1, 'HP': 1}`

## Servbot (3a): Kobun Fire (HP) `sp_fire:HP`

Input `236+HP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | 18 |  |
| act | - | 1 |  |
| rec | - | 67 |  |
| hit | - | -30 |  |
| blk | - | -43 |  |
- code timer: `shl3a_00_init:72 timer1 {'LP': 1, 'HP': 1}`
- code timer: `fire_init:724 timer0 {'LP': 1, 'HP': 1}`

## Servbot (3a): Engo Kougeki, punch `sp_engo:*`

Input `214+P`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 1 | 1 |  |
| act | - | 1 |  |
| rec | 10 | 69 | +59 |
| hit | Wall | KD |  |
| blk | +17 | -5 | -22 |

Harness note: st_from_hit
- code timer: `shl3a_01_mode_set:290 timer0 {'LP': 20, 'HP': 20}`
- code timer: `shl3a_01_mode_set:310 timer0 {'LP': 600, 'HP': 600}`
- code timer: `shl3a_01_mode_set:311 timer1 {'LP': 1, 'HP': 1}`
- code timer: `shl3a_01_mode_set:347 timer0 {'LP': 20, 'HP': 20}`
- code timer: `shl3a_01_mode_set:348 timer1 {'LP': 3, 'HP': 3}`
- code timer: `shl3a_01_mode_set:368 timer0 {'LP': 20, 'HP': 20}`
- code timer: `shl3a_01_mode_set:369 timer1 {'LP': 3, 'HP': 3}`
- code timer: `shl3a_01_mode_set:394 timer0 {'LP': 20, 'HP': 20}`
- code timer: `shl3a_01_mode_set:499 timer0 {'LP': 2, 'HP': 2}`
- code timer: `shl3a_01_mode_set:503 timer0 {'LP': 30, 'HP': 30}`
- code timer: `shl3a_01_mode_set:519 timer1 {'LP': 16, 'HP': 16}`
- code timer: `shl3a_01_mode_set:542 timer0 {'LP': 30, 'HP': 30}`
- code timer: `shl3a_01_mode_set:546 timer0 {'LP': 120, 'HP': 120}`
- code timer: `shl3a_01_mode_lunch:608 timer1 {'LP': 0, 'HP': 0}`
- code timer: `shl3a_01_mode_lunch:627 timer0 {'LP': 2, 'HP': 2}`
- code timer: `shl3a_01_mode_catch_start:848 timer0 {'LP': 120, 'HP': 120}`
- code timer: `shl3a_01_mode_catch_start:849 timer1 {'LP': 60, 'HP': 60}`
- code timer: `sp_engo:1507 timer0 {'LP': 60, 'HP': 60}`
- code timer: `sp_engo:1517 cancel_timer {'LP': 16, 'HP': 16}`

## Servbot (3a): Bull Mover (LK) `sp_bull:LK`

Input `236+LK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 19 | 19 |  |
| act | 28(16) | 61(33) |  |
| rec | 4 | 79 | +75 |
| hit | +4 | Launch |  |
| blk | +10 | -105 | -115 |
- code timer: `bull_roll:1617 timer0 {'LK': 60, 'HK': 60}`

## Servbot (3a): Bull Mover (HK) `sp_bull:HK`

Input `236+HK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 19 | 19 |  |
| act | 28(16) | 61(33) |  |
| rec | 4 | 79 | +75 |
| hit | +4 | Launch |  |
| blk | +10 | -89 | -99 |

Harness note: far_whiff
- code timer: `bull_roll:1617 timer0 {'LK': 60, 'HK': 60}`

## Servbot (3a): Lunch Rush `sp_lunch:*`

Input `236+PP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 31 | 4 | -27 |
| act | 6 | 2 | -4 |
| rec | 12 | 343 | +331 |
| hit | KD | Launch |  |
| blk | +3 | -110 | -113 |

Harness note: st_from_hit
- code timer: `shl3a_01_mode_set:290 timer0 {'LP': 20, 'HP': 20}`
- code timer: `shl3a_01_mode_set:310 timer0 {'LP': 600, 'HP': 600}`
- code timer: `shl3a_01_mode_set:311 timer1 {'LP': 1, 'HP': 1}`
- code timer: `shl3a_01_mode_set:347 timer0 {'LP': 20, 'HP': 20}`
- code timer: `shl3a_01_mode_set:348 timer1 {'LP': 3, 'HP': 3}`
- code timer: `shl3a_01_mode_set:368 timer0 {'LP': 20, 'HP': 20}`
- code timer: `shl3a_01_mode_set:369 timer1 {'LP': 3, 'HP': 3}`
- code timer: `shl3a_01_mode_set:394 timer0 {'LP': 20, 'HP': 20}`
- code timer: `shl3a_01_mode_set:499 timer0 {'LP': 2, 'HP': 2}`
- code timer: `shl3a_01_mode_set:503 timer0 {'LP': 30, 'HP': 30}`
- code timer: `shl3a_01_mode_set:519 timer1 {'LP': 16, 'HP': 16}`
- code timer: `shl3a_01_mode_set:542 timer0 {'LP': 30, 'HP': 30}`
- code timer: `shl3a_01_mode_set:546 timer0 {'LP': 120, 'HP': 120}`
- code timer: `shl3a_01_mode_lunch:608 timer1 {'LP': 0, 'HP': 0}`
- code timer: `shl3a_01_mode_lunch:627 timer0 {'LP': 2, 'HP': 2}`
- code timer: `shl3a_01_mode_catch_start:848 timer0 {'LP': 120, 'HP': 120}`
- code timer: `shl3a_01_mode_catch_start:849 timer1 {'LP': 60, 'HP': 60}`
- code timer: `lunch_start:908 timer0 {'LP': 240, 'HP': 240}`
- code timer: `lunch_move:931 timer0 {'LP': 60, 'HP': 60}`
- code timer: `lunch_burst_init:1686 timer0 {'LP': 10, 'HP': 10}`
- code timer: `lunch_burst_start:1707 timer0 {'LP': 120, 'HP': 120}`
- code timer: `lunch_burst_start:1708 timer1 {'LP': 10, 'HP': 10}`
- code timer: `lunch_drop_init:1779 timer0 {'LP': 10, 'HP': 10}`
- code timer: `lunch_drop_shot:1814 timer0 {'LP': 30, 'HP': 30}`
- code timer: `lunch_drop_shot:1815 timer1 {'LP': 12, 'HP': 12}`
- code timer: `lunch_drop_wait:1834 timer0 {'LP': 30, 'HP': 30}`
- code timer: `lunch_drop_stop:1851 timer0 {'LP': 180, 'HP': 180}`

## Servbot (3a): King Kobun `sp_king:*`

Input `236+KK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 52 | 52 |  |
| act | 15 | 5 | -10 |
| rec | 1 | 0 | -1 |
| hit | Wall | KD |  |
| blk | +2 | +22 | +20 |
- code timer: `pls3a_03_gather_init:109 timer0 {'LK': 20, 'HK': 20}`
- code timer: `pls3a_03_gather_in:160 timer0 {'LK': 0, 'HK': 0}`
