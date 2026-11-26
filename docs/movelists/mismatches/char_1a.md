# Computed versus measured mismatches: Abyss (Form 3) (1a)

13 move(s) where the in-game measurement differs from the computed frame data.

## Abyss (Form 3) (1a): a leap that comes down on the opponent `sp_stomp:*`

Input `236+HP`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 27 | - |  |
| act | 70 | - |  |
| rec | - | - |  |
| hit | Launch | - |  |
| blk | - | - |  |

Harness note: not_on_grid
- code timer: `stomp_init:558 timer0 {'LP': 0, 'HP': 0}`
- code timer: `stomp_init:559 timer1 {'LP': 3, 'HP': 3}`
- code timer: `stomp_move:597 timer1 {'LP': 3, 'HP': 3}`

## Abyss (Form 3) (1a): jumps at the opponent, firing `sp_jump:*`

Input `236+LK`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 55 | - |  |
| act | - | - |  |
| rec | 676 | - |  |
| hit | KD | - |  |
| blk | -651 | - |  |

Harness note: not_on_grid
- code timer: `shl1a_00_shot_init:554 timer0 {'LK': 5, 'HK': 5}`
- code timer: `shl1a_00_shot_init:555 timer1 {'LK': 120, 'HK': 120}`
- code timer: `shl1a_00_blast_init:660 timer0 {'LK': 8, 'HK': 8}`
- code timer: `shl1a_00_blast_move:686 timer0 {'LK': 16, 'HK': 16}`
- code timer: `jump_move:688 timer1 {'LK': 6, 'HK': 6}`
- code timer: `jump_move:690 timer0 {'LK': 10, 'HK': 10}`
- code timer: `jump_shot:776 timer0 {'LK': 20, 'HK': 20}`

## Abyss (Form 3) (1a): a shot along the floor `sp_wave:*`

Input `236+HK`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 21 | - |  |
| act | 5 | - |  |
| rec | 29 | - |  |
| hit | Launch | - |  |
| blk | -16 | - |  |

Harness note: not_on_grid
- code timer: `shl1a_00_shot_init:554 timer0 {'LK': 5, 'HK': 5}`
- code timer: `shl1a_00_shot_init:555 timer1 {'LK': 120, 'HK': 120}`
- code timer: `shl1a_00_blast_init:660 timer0 {'LK': 8, 'HK': 8}`
- code timer: `shl1a_00_blast_move:686 timer0 {'LK': 16, 'HK': 16}`

## Abyss (Form 3) (1a): shots sprayed out at random `sp_spray:*`

Input `214+LP`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 29 | - |  |
| act | - | - |  |
| rec | 637 | - |  |
| hit | KD | - |  |
| blk | -618 | - |  |

Harness note: not_on_grid
- code timer: `shl1a_00_shot_init:554 timer0 {'LP': 5, 'HP': 5}`
- code timer: `shl1a_00_shot_init:555 timer1 {'LP': 120, 'HP': 120}`
- code timer: `shl1a_00_blast_init:660 timer0 {'LP': 8, 'HP': 8}`
- code timer: `shl1a_00_blast_move:686 timer0 {'LP': 16, 'HP': 16}`
- code timer: `spray_move:875 timer0 {'LP': 3, 'HP': 3}`
- code timer: `spray_move:876 timer1 {'LP': 0, 'HP': 0}`

## Abyss (Form 3) (1a): a lasting blast in front of him `sp_blast:*`

Input `214+HP`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 19 | - |  |
| act | - | - |  |
| rec | 642 | - |  |
| hit | Launch | - |  |
| blk | -615 | - |  |

Harness note: not_on_grid
- code timer: `shl1a_00_blast_init:660 timer0 {'LP': 8, 'HP': 8}`
- code timer: `shl1a_00_blast_move:686 timer0 {'LP': 16, 'HP': 16}`
- code timer: `blast_move:946 timer0 {'LP': 120, 'HP': 120}`

## Abyss (Form 3) (1a): sinks and comes up before the opponent `sp_win:*`

Input `214+HK`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | 84 | - |  |
| hit | - | - |  |
| blk | - | - |  |

Harness note: not_on_grid

## Abyss (Form 3) (1a): sinks and comes up before the opponent `sp_win_voice:*`

Input `632+LP`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | 84 | - |  |
| hit | - | - |  |
| blk | - | - |  |

Harness note: not_on_grid
- code timer: `sp_win_voice:1032 timer0 {'*': 145}`

## Abyss (Form 3) (1a): grabs, leaps and drops on the opponent `sp_throw:*`

Input `632+HP`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 26 | - |  |
| act | 24 | - |  |
| rec | 12 | - |  |
| hit | KD | - |  |
| blk | -18 | - |  |

Harness note: not_on_grid
- code timer: `shl1a_00_shot_init:554 timer0 {'LP': 5, 'HP': 5}`
- code timer: `shl1a_00_shot_init:555 timer1 {'LP': 120, 'HP': 120}`
- code timer: `shl1a_00_blast_init:660 timer0 {'LP': 8, 'HP': 8}`
- code timer: `shl1a_00_blast_move:686 timer0 {'LP': 16, 'HP': 16}`
- code timer: `throw_jump:1169 timer0 {'LP': 28, 'HP': 28}`
- code timer: `throw_jump:1170 timer1 {'LP': 4, 'HP': 4}`

## Abyss (Form 3) (1a): sinks away for a time (LK) `sp_sink:LK`

Input `632+LK`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | - | - |  |
| hit | - | - |  |
| blk | - | - |  |

Harness note: not_on_grid
- code timer: `pls1a_00_sink_init:286 timer1 {'LK': 20, 'HK': 20}`
- code timer: `pls1a_00_sink_init:287 timer0 {'LK': 30, 'HK': 30}`
- code timer: `pls1a_00_sink_init:289 timer0 {'LK': 240, 'HK': 240}`
- code timer: `pls1a_00_sink_grow:314 timer1 {'LK': 19, 'HK': 19}`
- code timer: `sink_init:1269 timer0 {'LK': 270, 'HK': 270}`
- code timer: `sink_init:1270 timer1 {'LK': 0, 'HK': 0}`
- code timer: `sink_end:1297 timer1 {'LK': 12, 'HK': 12}`

## Abyss (Form 3) (1a): sinks away for a time (HK) `sp_sink:HK`

Input `632+LK`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | - | - |  |
| hit | - | - |  |
| blk | - | - |  |

Harness note: not_on_grid
- code timer: `pls1a_00_sink_init:286 timer1 {'LK': 20, 'HK': 20}`
- code timer: `pls1a_00_sink_init:287 timer0 {'LK': 30, 'HK': 30}`
- code timer: `pls1a_00_sink_init:289 timer0 {'LK': 240, 'HK': 240}`
- code timer: `pls1a_00_sink_grow:314 timer1 {'LK': 19, 'HK': 19}`
- code timer: `sink_init:1269 timer0 {'LK': 270, 'HK': 270}`
- code timer: `sink_init:1270 timer1 {'LK': 0, 'HK': 0}`
- code timer: `sink_end:1297 timer1 {'LK': 12, 'HK': 12}`

## Abyss (Form 3) (1a): fades away `sp_fade:*`

Input `632+HK`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | - | - |  |
| hit | - | - |  |
| blk | - | - |  |

Harness note: not_on_grid
- code timer: `sp_fade:1314 timer0 {'*': 270}`

## Abyss (Form 3) (1a): hides in dark flames `sp_flame:*`

Input `623+LP`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | 576 | - |  |
| hit | - | - |  |
| blk | - | - |  |

Harness note: not_on_grid
- code timer: `flame_init:1361 timer0 {'*': 270}`
- code timer: `flame_init:1362 timer1 {'*': 0}`

## Abyss (Form 3) (1a): a storm of shots `sp_storm:*`

Input `236+LP`, status UNSELECTABLE.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 19 | - |  |
| act | - | - |  |
| rec | 659 | - |  |
| hit | KD | - |  |
| blk | -640 | - |  |

Harness note: not_on_grid
- code timer: `sp_storm:493 timer0 {'LP': 10, 'HP': 10}`
- code timer: `sp_storm:494 timer1 {'LP': 0, 'HP': 0}`
- code timer: `shl1a_00_shot_init:554 timer0 {'LP': 5, 'HP': 5}`
- code timer: `shl1a_00_shot_init:555 timer1 {'LP': 120, 'HP': 120}`
- code timer: `shl1a_00_blast_init:660 timer0 {'LP': 8, 'HP': 8}`
- code timer: `shl1a_00_blast_move:686 timer0 {'LP': 16, 'HP': 16}`
