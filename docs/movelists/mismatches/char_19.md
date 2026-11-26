# Computed versus measured mismatches: Abyss (Form 2) (19)

6 move(s) where the in-game measurement differs from the computed frame data.

## Abyss (Form 2) (19): bubbles that hold whoever they touch `sp_bubble:*`

Input `214+K`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 94 | - |  |
| act | - | - |  |
| rec | 90 | - |  |
| hit | -29 | - |  |
| blk | - | - |  |

Harness note: not_on_grid
- code timer: `shl19_00_start:132 timer0 {'LK': 180, 'HK': 180}`
- code timer: `shl19_00_catch:193 timer0 {'LK': 180, 'HK': 180}`
- code timer: `bubble_fade:671 timer0 {'LK': 20, 'HK': 20}`
- code timer: `bubble_shot0:681 timer0 {'LK': 20, 'HK': 20}`
- code timer: `bubble_shot1:692 timer0 {'LK': 20, 'HK': 20}`
- code timer: `bubble_shot2:703 timer0 {'LK': 20, 'HK': 20}`

## Abyss (Form 2) (19): a beam, longer for pressed buttons (LP) `sp_beam:LP`

Input `236+LP`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 52 | - |  |
| act | - | - |  |
| rec | 103 | - |  |
| hit | -13 | - |  |
| blk | -20 | - |  |

Harness note: not_on_grid
- code timer: `shl19_03_count:127 timer1 {'LP': 1, 'HP': 1}`
- code timer: `shl19_03_init:165 timer1 {'LP': 1, 'HP': 1}`
- code timer: `shl19_03_wait:198 timer0 {'LP': 1, 'HP': 1}`
- code timer: `shl19_03_wait:210 timer0 {'LP': 10, 'HP': 10}`
- code timer: `pls19_00_beam_flash_init:222 timer0 {'LP': 10, 'HP': 10}`
- code timer: `beam_init:923 timer0 {'LP': 60, 'HP': 90}`

## Abyss (Form 2) (19): a beam, longer for pressed buttons (HP) `sp_beam:HP`

Input `236+HP`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 52 | - |  |
| act | - | - |  |
| rec | 155 | - |  |
| hit | -39 | - |  |
| blk | -46 | - |  |

Harness note: not_on_grid
- code timer: `shl19_03_count:127 timer1 {'LP': 1, 'HP': 1}`
- code timer: `shl19_03_init:165 timer1 {'LP': 1, 'HP': 1}`
- code timer: `shl19_03_wait:198 timer0 {'LP': 1, 'HP': 1}`
- code timer: `shl19_03_wait:210 timer0 {'LP': 10, 'HP': 10}`
- code timer: `pls19_00_beam_flash_init:222 timer0 {'LP': 10, 'HP': 10}`
- code timer: `beam_init:923 timer0 {'LP': 60, 'HP': 90}`

## Abyss (Form 2) (19): a blast at his side (LK) `sp_blast:LK`

Input `236+LK`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 1 | - |  |
| act | - | - |  |
| rec | - | - |  |
| hit | KD | - |  |
| blk | - | - |  |

Harness note: not_on_grid
- code timer: `blast_shot:1030 timer0 {'LK': 18, 'HK': 30}`

## Abyss (Form 2) (19): a blast at his side (HK) `sp_blast:HK`

Input `236+HK`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 1 | - |  |
| act | - | - |  |
| rec | - | - |  |
| hit | KD | - |  |
| blk | - | - |  |

Harness note: not_on_grid
- code timer: `blast_shot:1030 timer0 {'LK': 18, 'HK': 30}`

## Abyss (Form 2) (19): shots in every direction `sp_storm:*`

Input `214+PP`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 37 | - |  |
| act | - | - |  |
| rec | 15 | - |  |
| hit | Launch | - |  |
| blk | +8 | - |  |

Harness note: not_on_grid
- code timer: `shl19_02_init:83 timer0 {'LP': 20, 'HP': 20}`
- code timer: `storm_start:798 timer0 {'LP': 0, 'HP': 0}`
- code timer: `storm_start:799 timer1 {'LP': 1, 'HP': 1}`
