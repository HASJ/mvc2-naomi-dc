# Computed versus measured mismatches: Strider Hiryu (05)

33 move(s) where the in-game measurement differs from the computed frame data.

## Strider Hiryu (05): Stand HK `norm_5hk`

Input `5HK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 11 | 11 |  |
| act | 5 | 5 |  |
| rec | 23 | 23 |  |
| hit | +4 | Launch |  |
| blk | -3 | -3 |  |

## Strider Hiryu (05): Jump MP `norm_jmp`

Input `j.MP`, status RANGE_UNPROVEN.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 6 | - |  |
| act | 5 | - |  |
| rec | 20 | - |  |
| hit | - | - |  |
| blk | - | - |  |

Harness note: chain_not_air,first=0b00

## Strider Hiryu (05): Slide `cmd_3_hk`

Input `3+HK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 17 | 18 | +1 |
| act | 6 | 16 | +10 |
| rec | - | 16 |  |
| hit | KD | KD |  |
| blk | - | -14 |  |

Harness note: far_whiff

## Strider Hiryu (05): Ame no Murakumo (HP) `sp_murakumo:HP`

Input `236+HP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 35 | 35 |  |
| act | 4 | 4 |  |
| rec | 31 | 31 |  |
| hit | HKD | KD |  |
| blk | -17 | -17 |  |

Harness note: far_clock,keep_rec
- code timer: `murakumo_init:1575 timer0 {'LP': 1, 'HP': 12}`

## Strider Hiryu (05): Warp (Teleport) (LP) `sp_warp:LP`

Input `421+LP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | 47 | 23 | -24 |
| hit | - | - |  |
| blk | - | - |  |

Harness note: non_attack
- code timer: `warp_init:1643 timer0 {'LP': 20, 'LK': 20, 'HP': 20, 'HK': 20}`

## Strider Hiryu (05): Warp (Teleport) (HP) `sp_warp:HP`

Input `421+HP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | 47 | 23 | -24 |
| hit | - | - |  |
| blk | - | - |  |

Harness note: non_attack
- code timer: `warp_init:1643 timer0 {'LP': 20, 'LK': 20, 'HP': 20, 'HK': 20}`

## Strider Hiryu (05): Warp (Teleport) (LK) `sp_warp:LK`

Input `421+LK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | 47 | 23 | -24 |
| hit | - | - |  |
| blk | - | - |  |

Harness note: non_attack
- code timer: `warp_init:1643 timer0 {'LP': 20, 'LK': 20, 'HP': 20, 'HK': 20}`

## Strider Hiryu (05): Warp (Teleport) (HK) `sp_warp:HK`

Input `421+HK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | 47 | 23 | -24 |
| hit | - | - |  |
| blk | - | - |  |

Harness note: non_attack
- code timer: `warp_init:1643 timer0 {'LP': 20, 'LK': 20, 'HP': 20, 'HK': 20}`

## Strider Hiryu (05): Gram (LP) `sp_gram:LP`

Input `623+LP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 22 | 22 |  |
| act | 4 | 4 |  |
| rec | 35 | 35 |  |
| hit | KD | Launch |  |
| blk | -13 | -13 |  |

Harness note: st_only,keep_act,keep_rec
- code timer: `gram_init:1925 timer0 {'LP': 15, 'HP': 15}`

## Strider Hiryu (05): Gram (HP) `sp_gram:HP`

Input `623+HP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 22 | 22 |  |
| act | 4 | 4 |  |
| rec | 35 | 35 |  |
| hit | KD | Launch |  |
| blk | -13 | -13 |  |

Harness note: st_only,keep_act,keep_rec
- code timer: `gram_init:1925 timer0 {'LP': 15, 'HP': 15}`

## Strider Hiryu (05): Low Gram (LK) `sp_lgram:LK`

Input `623+LK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 20 | 20 |  |
| act | 4 | 4 |  |
| rec | 35 | 35 |  |
| hit | KD | Launch |  |
| blk | -13 | -13 |  |

Harness note: st_only,keep_act,keep_rec
- code timer: `lgram_init:1972 timer0 {'LK': 13, 'HK': 13}`

## Strider Hiryu (05): Air Gram (LP) `sp_jgram:LP`

Input `air 623+LP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 19 | 19 |  |
| act | 4 | 4 |  |
| rec | 36 | 36 |  |
| hit | KD | Launch |  |
| blk | - | -13 |  |
- code timer: `jgram_init:2021 timer0 {'LP': 14, 'HP': 14}`

## Strider Hiryu (05): Kabe Hari Tsuki (LP) `sp_kabe:LP`

Input `214+LP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | - | 52 |  |
| hit | - | - |  |
| blk | - | - |  |

Harness note: non_attack
- code timer: `kabe_init:2091 timer0 {'LP': 32, 'HP': 32}`
- code timer: `kabe_stick:2144 timer0 {'LP': 300, 'HP': 300}`
- code timer: `kabe_stick:2145 timer1 {'LP': 0, 'HP': 0}`
- code timer: `stick_dash_stick:2572 timer0 {'LP': 240, 'HP': 240}`

## Strider Hiryu (05): Kabe Hari Tsuki (HP) `sp_kabe:HP`

Input `214+HP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | - | 52 |  |
| hit | - | - |  |
| blk | - | - |  |

Harness note: non_attack
- code timer: `kabe_init:2091 timer0 {'LP': 32, 'HP': 32}`
- code timer: `kabe_stick:2144 timer0 {'LP': 300, 'HP': 300}`
- code timer: `kabe_stick:2145 timer1 {'LP': 0, 'HP': 0}`
- code timer: `stick_dash_stick:2572 timer0 {'LP': 240, 'HP': 240}`

## Strider Hiryu (05): Wall Slide Kick `sp_kabe>wall_slide_kick`

Input `[Wall] 2+K`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 9 | 9 |  |
| act | 8 | 20 | +12 |
| rec | - | 14 |  |
| hit | Launch | Launch |  |
| blk | - | - |  |

Harness note: whiffed,unblocked

## Strider Hiryu (05): Wall Release `sp_kabe>wall_release`

Input `[Wall] 6`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | 63 | 31 | -32 |
| hit | - | - |  |
| blk | - | - |  |

Harness note: non_attack

## Strider Hiryu (05): Wall Climb Up/Down `sp_kabe>wall_climb`

Input `[Wall] 8 / 2`, status SKIP.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | 40 | - |  |
| hit | - | - |  |
| blk | - | - |  |

## Strider Hiryu (05): Formation A (Tiger / Bird) (LK) `sp_formation_a:LK`

Input `236+LK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 14 | 14 |  |
| act | - | 1 |  |
| rec | 18 | 18 |  |
| hit | Launch | Launch |  |
| blk | +10 | +10 |  |

Harness note: whiffed,unblocked
- code timer: `shl05_02_0_run:318 timer0 {'LK': 24}`

## Strider Hiryu (05): Formation A (Tiger / Bird) (HK) `sp_formation_a:HK`

Input `236+HK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 14 | 14 |  |
| act | - | 1 |  |
| rec | 18 | 18 |  |
| hit | Launch | Launch |  |
| blk | +10 | +10 |  |

Harness note: whiffed,unblocked
- code timer: `shl05_02_0_run:318 timer0 {'LK': 24}`

## Strider Hiryu (05): Excalibur (LP) `sp_jexcalibur:LP`

Input `air 236+LP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 17 | 17 |  |
| act | 8 | 32 | +24 |
| rec | - | 72 |  |
| hit | KD | KD |  |
| blk | - | -62 |  |

Harness note: air_low
- code timer: `jexcalibur_start:2963 timer0 {'LP': 32, 'LK': 32, 'HP': 32, 'HK': 32}`

## Strider Hiryu (05): Excalibur (HP) `sp_jexcalibur:HP`

Input `air 236+HP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 17 | 17 |  |
| act | 8 | 24 | +16 |
| rec | - | 49 |  |
| hit | Launch | Launch |  |
| blk | - | -19 |  |

Harness note: air_low
- code timer: `jexcalibur_start:2963 timer0 {'LP': 32, 'LK': 32, 'HP': 32, 'HK': 32}`

## Strider Hiryu (05): Excalibur (LK) `sp_jexcalibur:LK`

Input `air 236+LK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 17 | 17 |  |
| act | 8 | 9 | +1 |
| rec | - | 20 |  |
| hit | KD | Launch |  |
| blk | - | -16 |  |
- code timer: `jexcalibur_start:2963 timer0 {'LP': 32, 'LK': 32, 'HP': 32, 'HK': 32}`

## Strider Hiryu (05): Excalibur (HK) `sp_jexcalibur:HK`

Input `air 236+HK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 17 | 17 |  |
| act | 8 | 24 | +16 |
| rec | - | 38 |  |
| hit | Launch | Launch |  |
| blk | - | -20 |  |
- code timer: `jexcalibur_start:2963 timer0 {'LP': 32, 'LK': 32, 'HP': 32, 'HK': 32}`

## Strider Hiryu (05): Vajra `sp_vajra:*`

Input `214+K`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 18 | 32 | +14 |
| act | 10 | 17 | +7 |
| rec | - | - |  |
| hit | KD | KD |  |
| blk | - | -7 |  |

Harness note: far_clock,keep_rec
- code timer: `shl05_05_up_init:110 timer0 {'LK': 8, 'HK': 8}`
- code timer: `vajra_init:3318 timer0 {'LK': 15, 'HK': 15}`
- code timer: `vajra_start:3331 timer1 {'LK': 8, 'HK': 8}`

## Strider Hiryu (05): Ouroboros `sp_ouroboros:*`

Input `236+PP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 29 | 29 |  |
| act | - | 1 |  |
| rec | 23 | 23 |  |
| hit | -2 | -2 |  |
| blk | +4 | +4 |  |
- code timer: `shl05_00_init:97 timer0 {'LP': 240, 'HP': 240}`
- code timer: `shl05_00_init:107 timer1 {'LP': 2, 'HP': 2}`
- code timer: `shl05_00_move:129 timer0 {'LP': 0, 'HP': 0}`
- code timer: `shl05_00_circle:145 timer0 {'LP': 0, 'HP': 0}`
- code timer: `shl05_00_circle:154 timer1 {'LP': 2, 'HP': 2}`

## Strider Hiryu (05): Legion `sp_legion:*`

Input `236+KK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 24 | 24 |  |
| act | - | 1 |  |
| rec | 44 | 44 |  |
| hit | KD | KD |  |
| blk | +13 | +65 | +52 |

Harness note: st_from_hit
- code timer: `shl05_02_hit:563 timer0 {'LK': 24, 'HK': 24}`
- code timer: `legion_wait:2850 timer0 {'LK': 48, 'HK': 48}`
- code timer: `legion_move:2872 timer0 {'LK': 8, 'HK': 8}`

## Strider Hiryu (05): Ragnarok `sp_ragnarok:*`

Input `623+PP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 33 | 33 |  |
| act | 24 | 24 |  |
| rec | 24 | 24 |  |
| hit | -36 | KD |  |
| blk | -7 | -7 |  |

Harness note: far_whiff
- code timer: `shl05_04_init:86 timer0 {'LP': 16, 'HP': 16}`
- code timer: `shl05_04_init:87 timer1 {'LP': 3, 'HP': 3}`
- code timer: `shl05_04_slash:163 timer0 {'LP': 16, 'HP': 16}`
- code timer: `shl05_04_wait:206 timer0 {'LP': 16, 'HP': 16}`
- code timer: `shl05_04_attack:274 timer0 {'LP': 16, 'HP': 16}`
- code timer: `ragnarok_start:3124 timer0 {'LP': 24, 'HP': 24}`
- code timer: `ragnarok_dash:3142 timer0 {'LP': 1, 'HP': 1}`
- code timer: `ragnarok_catch:3197 timer0 {'LP': 12, 'HP': 12}`
- code timer: `ragnarok_up:3228 timer0 {'LP': 192, 'HP': 192}`

## Strider Hiryu (05): Formation C (Bomb) (LK) `sp_formation_c:LK`

Input `[4]6+LK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 17 | 50 | +33 |
| act | - | 1 |  |
| rec | 51 | 18 | -33 |
| hit | HKD | HKD |  |
| blk | -44 | -44 |  |

Harness note: whiffed,unblocked
- code timer: `shl05_03_bird_init:113 timer0 {'LK': 32, 'HK': 64}`

## Strider Hiryu (05): Formation C (Bomb) (HK) `sp_formation_c:HK`

Input `[4]6+HK`, status NO_ATTACK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | 17 | - |  |
| act | - | - |  |
| rec | 59 | - |  |
| hit | HKD | - |  |
| blk | -44 | - |  |

Harness note: no_hitbox
- code timer: `shl05_03_bird_init:113 timer0 {'LK': 32, 'HK': 64}`

## Strider Hiryu (05): Homing Warp (LP) `sp_hwarp:LP`

Input `2,2+LP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | 32 | 15 | -17 |
| hit | - | - |  |
| blk | - | - |  |

Harness note: non_attack

## Strider Hiryu (05): Homing Warp (HP) `sp_hwarp:HP`

Input `2,2+HP`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | 32 | 15 | -17 |
| hit | - | - |  |
| blk | - | - |  |

Harness note: non_attack

## Strider Hiryu (05): Homing Warp (LK) `sp_hwarp:LK`

Input `2,2+LK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | 32 | 15 | -17 |
| hit | - | - |  |
| blk | - | - |  |

Harness note: non_attack

## Strider Hiryu (05): Homing Warp (HK) `sp_hwarp:HK`

Input `2,2+HK`, status OK.

| Field | Computed | Measured | Delta |
|-------|---------:|---------:|------:|
| st | - | - |  |
| act | - | - |  |
| rec | 32 | 15 | -17 |
| hit | - | - |  |
| blk | - | - |  |

Harness note: non_attack
