# Computed versus measured mismatches: Captain Commando (38)

10 move(s) where the in-game measurement differs from the computed frame data.

## Captain Commando (38): Stand HK `norm_5hk`

Input `5HK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 11 | 11 |  |
| act | 4 | 4 |  |
| rec | 91 | 39 | -52 |
| hit | Launch | Launch |  |
| blk | -75 | -25 | +50 |

## Captain Commando (38): Crouch MP `norm_2mp`

Input `2MP`, status RANGE_UNPROVEN.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 7 | - |  |
| act | 4 | - |  |
| rec | 23 | - |  |
| hit | Launch | - |  |
| blk | -11 | - |  |

Harness note: chain_not_touched,first=0900

## Captain Commando (38): Jump MP `norm_jmp`

Input `j.MP`, status RANGE_UNPROVEN.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 7 | - |  |
| act | 11 | - |  |
| rec | 8 | - |  |
| hit | - | - |  |
| blk | - | - |  |

Harness note: chain_not_air,first=0b00

## Captain Commando (38): Jump MK `norm_jmk`

Input `j.MK`, status RANGE_UNPROVEN.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 6 | - |  |
| act | 9 | - |  |
| rec | 10 | - |  |
| hit | - | - |  |
| blk | - | - |  |

Harness note: chain_not_air,first=0c00

## Captain Commando (38): Captain Fire (LP) `sp_fire:LP`

Input `236+LP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | 16 |  |
| act | - | 1 |  |
| rec | - | 48 |  |
| hit | - | Launch |  |
| blk | - | -23 |  |

Harness note: st_from_hit
- code timer: `fire_move:941 cancel_timer {'LP': 16, 'HP': 16}`

## Captain Commando (38): Captain Fire (HP) `sp_fire:HP`

Input `236+HP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | 16 |  |
| act | - | 1 |  |
| rec | - | 48 |  |
| hit | - | KD |  |
| blk | - | -23 |  |

Harness note: st_from_hit
- code timer: `fire_move:941 cancel_timer {'LP': 16, 'HP': 16}`

## Captain Commando (38): Captain Corridor (LP) `sp_corridor:LP`

Input `214+LP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | 12 |  |
| act | - | 1 |  |
| rec | - | 51 |  |
| hit | - | Launch |  |
| blk | - | -34 |  |

## Captain Commando (38): Captain Corridor (HP) `sp_corridor:HP`

Input `214+HP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | 14 |  |
| act | - | 1 |  |
| rec | - | 59 |  |
| hit | - | Launch |  |
| blk | - | -42 |  |

## Captain Commando (38): Commando Strike `sp_strike:*`

Input `236+K`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | 21 |  |
| act | - | 1 |  |
| rec | - | 34 |  |
| hit | - | Launch |  |
| blk | - | +2 |  |

## Captain Commando (38): Captain Sword `sp_sword:*`

Input `236+PP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | 22 |  |
| act | - | - |  |
| rec | - | - |  |
| hit | - | KD |  |
| blk | - | -33 |  |

Harness note: st_from_hit,contact_cut,keep_act,keep_rec
