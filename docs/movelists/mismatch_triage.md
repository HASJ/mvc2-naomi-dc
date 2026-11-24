# Mismatch triage

482 real disagreement(s) in `mismatches.json`: status OK, Abyss left out, and a column where both sides hold a different number. Written by `python tools/mismatch_triage.py ledger`; the causes come from `mismatch_causes.json`.

| Bucket | Rows | Explained | Open |
|--------|-----:|----------:|-----:|
| chain | 28 | 0 | 28 |
| busy | 24 | 0 | 24 |
| adv-proj | 31 | 1 | 30 |
| adv-normal | 38 | 0 | 38 |
| adv-special | 8 | 0 | 8 |
| proj-spawn | 15 | 2 | 13 |
| proj-hyper | 50 | 5 | 45 |
| proj-special | 43 | 0 | 43 |
| open-hyper | 35 | 0 | 35 |
| open-special | 83 | 0 | 83 |
| startup | 22 | 0 | 22 |
| recovery | 58 | 2 | 56 |
| mixed | 47 | 2 | 45 |
| total | 482 | 12 | 470 |

| Tag | Rows |
|-----|-----:|
| st-1 | 54 |
| air | 41 |
| timers | 298 |

## chain (28)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `00:norm_5mk` | Ryu: Stand MK | hit +10, blk +10 |  |  |
| `03:norm_5mp` | Morrigan: Stand MP | hit -4, blk -4 |  |  |
| `04:norm_5mp` | Anakaris: Stand MP | hit +2, blk +2 |  |  |
| `04:norm_2mp` | Anakaris: Crouch MP | hit +2, blk +2 |  |  |
| `08:norm_5mp` | Psylocke: Stand MP | hit -1, blk -1 |  |  |
| `0a:norm_5mk` | Rogue: Stand MK | hit -1, blk -1 |  |  |
| `0a:norm_2mp` | Rogue: Crouch MP | hit +2, blk +1 |  |  |
| `0a:norm_2mk` | Rogue: Crouch MK | hit -4, blk -4 |  |  |
| `0e:norm_5mk` | Venom: Stand MK | hit +5, blk +5 |  |  |
| `10:norm_5mp` | Tron Bonne: Stand MP | hit +12, blk +12 |  |  |
| `10:norm_5mk` | Tron Bonne: Stand MK | hit +16, blk +16 |  |  |
| `14:norm_5mp` | SonSon: Stand MP | st -2, rec -22, hit -3, blk -3 |  |  |
| `14:norm_5mk` | SonSon: Stand MK | hit +7, blk +3 |  |  |
| `14:norm_2mp` | SonSon: Crouch MP | st -2, rec -23, hit +4, blk +4 |  |  |
| `14:norm_jmp` | SonSon: Jump MP | st -4, rec -15 | air |  |
| `1b:norm_5mk` | Chun-Li: Stand MK | st +3, rec +7, blk -2 |  |  |
| `1b:norm_2mk` | Chun-Li: Crouch MK | st +2, rec +3, blk -2 |  |  |
| `1b:norm_jmk` | Chun-Li: Jump MK | st +5, rec -2 | air |  |
| `1e:norm_5mk` | Akuma: Stand MK | hit +10, blk +10 |  |  |
| `23:norm_5mk` | Dan: Stand MK | hit +2, blk +2 |  |  |
| `27:norm_5mk` | Ken: Stand MK | hit +2, blk +2 |  |  |
| `29:norm_5mk` | Juggernaut: Stand MK | hit +8, blk +8 |  |  |
| `29:norm_2mp` | Juggernaut: Crouch MP | hit +2, blk +2 |  |  |
| `2d:norm_2mp` | Shuma-Gorath: Crouch MP | hit +10, blk +6 |  |  |
| `2f:norm_5mp` | Silver Samurai: Stand MP | st +2, rec -17, hit +15 |  |  |
| `2f:norm_2mp` | Silver Samurai: Crouch MP | st -1, rec -7, hit +6 | st-1 |  |
| `34:norm_2mk` | Sentinel: Crouch MK | hit +1, blk +1 |  |  |
| `37:norm_5mk` | Jin: Stand MK | blk -11 |  |  |

## busy (24)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `05:sp_warp:LP` | Strider Hiryu: Warp (Teleport) (LP) | rec -28 | timers |  |
| `05:sp_warp:HP` | Strider Hiryu: Warp (Teleport) (HP) | rec -28 | timers |  |
| `05:sp_warp:LK` | Strider Hiryu: Warp (Teleport) (LK) | rec +6 | timers |  |
| `05:sp_warp:HK` | Strider Hiryu: Warp (Teleport) (HK) | rec +6 | timers |  |
| `05:sp_kabe>wall_dash` | Strider Hiryu: Wall Dash | rec +25 |  |  |
| `05:sp_kabe>wall_release` | Strider Hiryu: Wall Release | rec -37 |  |  |
| `06:sp_neckbreaker:*` | Cyclops: Running Neckbreaker | rec +27 | timers |  |
| `08:sp_ninjitsu:L` | Psylocke: Ninjutsu (L) | rec +6 | timers |  |
| `08:sp_ninjitsu:H` | Psylocke: Ninjutsu (H) | rec +6 | timers |  |
| `0a:sp_drain:LK` | Rogue: Power Drain (LK) | rec +10 | timers |  |
| `0a:sp_drain:HK` | Rogue: Power Drain (HK) | rec +10 | timers |  |
| `22:sp_ashura_f:LP` | Sakura: Ashura Senkuu F (PP) | rec +18 | timers |  |
| `22:sp_ashura_f:LK` | Sakura: Ashura Senkuu F (KK) | rec +11 | timers |  |
| `22:sp_shungoku:*` | Sakura: Shun Goku Satsu | rec -53 | timers |  |
| `23:sp_densetsu:*` | Dan: Chouhatsu Densetsu | rec +98 | timers |  |
| `27:sp_zenpou:LP` | Ken: Zenpou Tenshin (LP) | rec -10 |  |  |
| `27:sp_zenpou:HP` | Ken: Zenpou Tenshin (HP) | rec -7 |  |  |
| `2c:sp_field:LK` | Magneto: Magnetic Forcefield (LK) | rec -15 | timers |  |
| `2c:sp_field:HK` | Magneto: Magnetic Forcefield (HK) | rec -19 | timers |  |
| `2f:cmd_214_pp` | Silver Samurai: Toki-Rai (hyper) | rec +61 |  |  |
| `2f:sp_elem_k:*` | Silver Samurai: Toki-Hyo / Toki-En (LK / HK) | rec -1 | timers |  |
| `31:sp_tele:*` | Spiral: Teleport Dance | rec +3 | timers |  |
| `32:sp_armor:*` | Colossus: Super Armor | rec +50 | timers |  |
| `34:sp_fly:*` | Sentinel: Flight | rec +3 | timers |  |

## adv-proj (31)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `00:sp_hadou:LP` | Ryu: Hadouken (LP) | hit +7, blk +7 |  |  |
| `00:sp_hadou:HP` | Ryu: Hadouken (HP) | hit +20, blk +7 |  |  |
| `01:sp_banish:LP` | Zangief: Banishing Flat (LP) | hit +12, blk +12 |  |  |
| `01:sp_banish:HP` | Zangief: Banishing Flat (HP) | hit +12, blk +12 |  |  |
| `08:sp_blast:*` | Psylocke: Psy-Blast | hit +36, blk +42 | timers |  |
| `0c:sp_webball:LP` | Spider-Man: Web Ball (LP) | hit +12 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the hit column is the hold of the web's catch, which is not modelled (unit R2). (residual, `src/s_pl0c.c:1499-1520`) |
| `0c:sp_webball:HP` | Spider-Man: Web Ball (HP) | hit +56 | timers |  |
| `0d:sp_slam:LP` | Hulk: Gamma Slam (LP) | hit +18, blk +18 | timers |  |
| `0d:sp_slam:HP` | Hulk: Gamma Slam (HP) | hit +18, blk +18 | timers |  |
| `10:sp_beacon:LP` | Tron Bonne: Beacon Bomb (LP) | hit +158 | timers |  |
| `10:sp_beacon:HP` | Tron Bonne: Beacon Bomb (HP) | hit +158 | timers |  |
| `1b:sp_kikou:*` | Chun-Li: Kikou Ken | hit +7, blk +7 |  |  |
| `1e:sp_hadou:LP` | Akuma: Gou Hadouken (LP) | hit +5, blk +5 |  |  |
| `1e:sp_hadou:HP` | Akuma: Gou Hadouken (HP) | hit +5, blk +5 |  |  |
| `1f:sp_missile:HP` | B.B. Hood: Smile & Missile (HP) | blk +31 | timers |  |
| `1f:sp_happy:HK` | B.B. Hood: Smile & Missile (HK) | blk +25 | timers |  |
| `22:sp_hadou@dark:LP` | Sakura: Dark Hadouken (LP) | hit +10, blk +10 | timers |  |
| `22:sp_hadou@dark:HP` | Sakura: Dark Hadouken (HP) | hit +10, blk +10 | timers |  |
| `23:sp_gadou:LP` | Dan: Gadouken (LP) | blk +1 | timers |  |
| `23:sp_gadou:HP` | Dan: Gadouken (HP) | blk +1 | timers |  |
| `25:sp_fire:*` | Dhalsim: Yoga Fire | hit +4, blk +4 |  |  |
| `26:sp_shot:HP` | M. Bison: Psycho Shot (HP) | hit +17, blk +17 |  |  |
| `26:sp_field:*` | M. Bison: Psycho Field | hit +21, blk +21 | timers |  |
| `27:sp_hadou:LP` | Ken: Hadouken (LP) | hit +5, blk +5 | timers |  |
| `27:sp_hadou:HP` | Ken: Hadouken (HP) | hit +5, blk +5 | timers |  |
| `2a:sp_typhoon:LK` | Storm: Typhoon (LK) | hit +19, blk +19 | timers |  |
| `2a:sp_typhoon:HK` | Storm: Typhoon (HK) | hit +19, blk +19 | timers |  |
| `2f:sp_shuriken:*` | Silver Samurai: Shuriken | hit +27, blk +28 | timers |  |
| `35:sp_thunder:LP` | Blackheart: Dark Thunder (LP) | blk +21 | timers |  |
| `36:sp_sphere:LK` | Thanos: Death Sphere (LK) | hit +77, blk +11 | timers |  |
| `36:sp_sphere:HK` | Thanos: Death Sphere (HK) | hit +77, blk +11 | timers |  |

## adv-normal (38)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `00:cmd_6_hp` | Ryu: Collarbone Breaker | hit +10, blk +8 |  |  |
| `01:norm_5hk` | Zangief: Stand HK | blk +4 |  |  |
| `03:norm_2lp` | Morrigan: Crouch LP | hit +2, blk +2 |  |  |
| `08:norm_5hk` | Psylocke: Stand HK | hit -1, blk -1 |  |  |
| `0a:norm_5hp` | Rogue: Stand HP | blk -1 |  |  |
| `0a:norm_5hk` | Rogue: Stand HK | blk -2 |  |  |
| `0a:norm_2hk` | Rogue: Crouch HK | blk -1 |  |  |
| `0d:norm_2hp` | Hulk: Crouch HP | blk +2 |  |  |
| `0e:norm_5hk` | Venom: Stand HK | hit +22, blk +16 |  |  |
| `10:norm_5hp` | Tron Bonne: Stand HP | blk -21 |  |  |
| `10:norm_5lk` | Tron Bonne: Stand LK | blk +12 |  |  |
| `10:norm_5hk` | Tron Bonne: Stand HK | blk +31 |  |  |
| `10:norm_2lk` | Tron Bonne: Crouch LK | hit +12, blk +12 |  |  |
| `15:norm_2hp` | Amingo: Crouch HP | hit -16 |  |  |
| `15:norm_2hk` | Amingo: Crouch HK | blk -10 |  |  |
| `16:norm_5hk` | Marrow: Stand HK | hit +2, blk +2 |  |  |
| `16:norm_2hk` | Marrow: Crouch HK | blk +2 |  |  |
| `1e:cmd_6_hp` | Akuma: Zugai Hasatsu | hit +4, blk +4 |  |  |
| `1f:norm_5hp` | B.B. Hood: Stand HP | hit +1, blk -11 |  |  |
| `1f:norm_2hp` | B.B. Hood: Crouch HP | hit +1, blk -11 |  |  |
| `20:norm_5hp` | Felicia: Stand HP | hit +7 |  |  |
| `22:cmd_6_hk` | Sakura: Forward + HK standing | hit +3, blk +3 |  |  |
| `26:norm_5hk` | M. Bison: Stand HK | hit +2, blk +2 |  |  |
| `27:cmd_6_hk` | Ken: Inazuma Kick | hit +4, blk +4 |  |  |
| `2b:norm_5lp` | Sabretooth: Stand LP | blk -9 |  |  |
| `2b:norm_5hp` | Sabretooth: Stand HP | blk +4 |  |  |
| `2c:norm_5hk` | Magneto: Stand HK | blk -2 |  |  |
| `2d:norm_5hk` | Shuma-Gorath: Stand HK | blk +16 |  |  |
| `2e:norm_2hk` | War Machine: Crouch HK | blk +2 |  |  |
| `30:norm_5hp` | Omega Red: Stand HP | hit +10, blk +10 |  |  |
| `30:norm_2hp` | Omega Red: Crouch HP | hit +18, blk +18 |  |  |
| `31:norm_5hp` | Spiral: Stand HP | hit +13, blk +3 |  |  |
| `33:norm_2hk` | Iron Man: Crouch HK | blk +2 |  |  |
| `34:norm_2hk` | Sentinel: Crouch HK | blk +1 |  |  |
| `35:norm_5hp` | Blackheart: Stand HP | blk +34 |  |  |
| `35:norm_5hk` | Blackheart: Stand HK | blk +46 |  |  |
| `35:norm_2hp` | Blackheart: Crouch HP | blk +28 |  |  |
| `38:norm_5hp` | Captain Commando: Stand HP | blk -4 |  |  |

## adv-special (8)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `0f:sp_photon:*` | Doctor Doom: Photon Shot | blk +7 |  |  |
| `1b:sp_senen:HK` | Chun-Li: Sen'en Shuu (HK) | blk -5 | timers |  |
| `20:sp_sand:LK` | Felicia: Sand Splash (LK) | blk +16 |  |  |
| `20:sp_sand:HK` | Felicia: Sand Splash (HK) | blk +16 |  |  |
| `29:sp_quake:LP` | Juggernaut: Earthquake Punch (LP) | hit +35, blk +9 | timers |  |
| `29:sp_quake:HP` | Juggernaut: Earthquake Punch (HP) | hit +17, blk +7 | timers |  |
| `29:sp_punch:LP` | Juggernaut: Juggernaut Punch (LP) | blk +8 |  |  |
| `29:sp_punch:HP` | Juggernaut: Juggernaut Punch (HP) | blk +5 |  |  |

## proj-spawn (15)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `02:sp_sonic:LP` | Guile: Sonic Boom (LP) | st +6, rec -6 |  |  |
| `02:sp_sonic:HP` | Guile: Sonic Boom (HP) | st +6, rec -6, hit +31, blk +32 |  |  |
| `05:sp_formation_c:*` | Strider Hiryu: Formation C | st +33, rec -33 | timers |  |
| `14:sp_shienbu:*` | SonSon: Shienbu | st +8, rec -8, hit +15, blk +15 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the startup of the ground start is not derived yet (unit R3, cause A). (residual, `src/s_pl14.c:1340`) |
| `16:sp_bone:LP` | Marrow: Bone-merang (LP) | st +15, rec -15 | timers |  |
| `16:sp_bone:HP` | Marrow: Bone-merang (HP) | st +15, rec -15 | timers |  |
| `22:sp_hadou:LP` | Sakura: Hadouken (LP) | st +7, rec -7 | timers |  |
| `22:sp_hadou:HP` | Sakura: Hadouken (HP) | st +7, rec -7 | timers |  |
| `22:sp_jhadou:LP` | Sakura: Air Hadouken (LP) | st +7, rec -7 | air, timers |  |
| `22:sp_jhadou:HP` | Sakura: Air Hadouken (HP) | st +7, rec -7 | air, timers |  |
| `28:sp_card:LP` | Gambit: Kinetic Card (LP) | st +1, rec -1, blk +4 | timers |  |
| `28:sp_card:HP` | Gambit: Kinetic Card (HP) | st +1, rec -1, blk +4 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the ground start's shot leaves one tick apart from the measurement (unit R3, causes A and G). (residual, `src/s_pl28.c:1205-1219`) |
| `28:sp_trick:LP` | Gambit: Trick Card (LP) | st +1, rec -1 | timers |  |
| `28:sp_trick:HP` | Gambit: Trick Card (HP) | st +1, rec -1 | timers |  |
| `31:sp_sword:*` | Spiral: Dancing Sword: the swords come out | st +15, rec -15 | timers |  |

## proj-hyper (50)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `00:sp_shinkuu:*` | Ryu: Shinkuu Hadouken | st -1, rec +54, blk +24 | st-1, timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the hold and tail states of the beam are not timed (entry 4.3, unit R4). (residual, `src/s_pl00.c:1502-1512,1583`) |
| `02:sp_hurricane:*` | Guile: Sonic Hurricane | st +7, rec +108, blk +7 | timers |  |
| `03:sp_shower:*` | Morrigan: Finishing Shower | rec -15, blk +86 | timers |  |
| `05:sp_ouroboros:*` | Strider Hiryu: Ouroboros | st +11, rec -12 | timers |  |
| `05:sp_legion:*` | Strider Hiryu: Legion | st +15, rec +109, blk -17 | timers |  |
| `07:sp_fatal:*` | Wolverine: Fatal Claw | st +16, rec +71, blk -19 | timers |  |
| `08:sp_thrust:*` | Psylocke: Psy-Thrust | st -2, rec +9, blk -11 |  |  |
| `09:sp_arctic:*` | Iceman: Arctic Attack | st +10, rec +94, blk +7 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the hold states `pl_char_set2` sets (22:6, 22:7) are not read (entry 4.3, unit R4). (residual, `src/s_pl09.c:1119,1175,1203`) |
| `0c:sp_hwebthrow:*` | Spider-Man: Ultimate Web Throw | st +39, rec -130, blk +130 | timers |  |
| `0d:sp_wave:*` | Hulk: Gamma Wave | st -1, blk +16 | st-1, timers |  |
| `11:sp_tyrant:*` | Jill: Tyrant Escape | st +3, rec -192, blk +202 | timers |  |
| `12:sp_field:*` | Hayato: Plasma Field | st +4, rec -18, blk +24 | timers |  |
| `13:sp_mille:*` | Ruby Heart: Mille Fantomes | st +57, rec -58, blk +141 | timers |  |
| `13:sp_paretonnre:*` | Ruby Heart: Pare-tonn're | st +7, rec +185, blk +1 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: 22:16 is reached through `routine_2 = 4`, which the walk does not follow (entry 4.3, unit R4). (residual, `src/s_pl13.c:2193,2234`) |
| `13:sp_magie:*` | Ruby Heart: Tour De Magie | st -3, rec +78, blk +108 | timers |  |
| `14:sp_tenchi:*` | SonSon: Tenchi Tsuukan | st +12, rec +80, blk -41 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the ground start's stages are not timed (entry 4.3, unit R4). (residual, `src/s_pl14.c:1641,1667`) |
| `14:sp_pow:*` | SonSon: Pow (ride the effect) | rec +24, blk +151 | timers |  |
| `15:sp_okite:*` | Amingo: Shokubutsu no Okite | st +16, rec -26, blk +246 | timers |  |
| `16:sp_stinger:*` | Marrow: Stinger Bones | st -78, rec +75, blk -51 | timers |  |
| `17:sp_hviper:*` | Cable: Hyper Viper Beam | st +24, rec +124 | timers |  |
| `17:sp_timeflip:*` | Cable: Time Flip | rec -45, blk +62 | timers |  |
| `1b:sp_kikoushou:*` | Chun-Li: Kikoushou | st +4, rec +61, blk +16 |  |  |
| `1e:sp_tenma:*` | Akuma: Tenma Gou Zankuu | st +10, rec +22 | air, timers |  |
| `1e:sp_gou_hadou:*` | Akuma: Messatsu Gou Hadou | st -16, rec +30, blk +20 | timers |  |
| `1f:sp_hunting:*` | B.B. Hood: Cool Hunting | st +15, rec -16, blk +124 | timers |  |
| `20:sp_help:*` | Felicia: Please Help Me | rec +90, blk +48 | timers |  |
| `21:sp_break:*` | Charlie: Sonic Break | st -1, rec +44, hit -5, blk +3 | st-1, timers |  |
| `22:sp_dshinkuu:*` | Sakura: Dark Shinkuu Hadouken | st +11, rec +34, blk +26 | timers |  |
| `23:sp_shinkuu:*` | Dan: Shinkuu Gadouken | st +21, rec -14, blk +54 | timers |  |
| `26:sp_explosion:*` | M. Bison: Psycho Explosion | st +1, rec +40, blk +13 | timers |  |
| `28:sp_royal:*` | Gambit: Royal Flush | st -24, rec -47, blk +144 | timers |  |
| `28:sp_explosion:*` | Gambit: Cajun Explosion | st +32, rec -61, blk +89 | timers |  |
| `2b:sp_hbirdie:*` | Sabretooth: Hyper Birdie | st +28, rec +155, hit -12, blk -16 | timers |  |
| `2c:sp_shock:*` | Magneto: Magnetic Shockwave | rec +16, blk +3 | timers |  |
| `2c:sp_tempest:*` | Magneto: Magnetic Tempest | st +21, rec -22, blk +135 | timers |  |
| `2d:sp_hsmash:*` | Shuma-Gorath: Hyper Mystic Smash | st +3, rec +68, blk +14 | timers |  |
| `2e:sp_proton:*` | War Machine: Proton Cannon | st +27, rec +109, blk +40 | timers |  |
| `2e:sp_destroyer:*` | War Machine: War Destroyer | st -1, rec +99 | st-1, timers |  |
| `2f:sp_raimei:*` | Silver Samurai: Raimeiken | st +10, rec -11, blk +116 | timers |  |
| `2f:sp_hshuriken:*` | Silver Samurai: Cho-Shuriken | st -1, blk +18 | st-1, timers |  |
| `31:sp_stampede:*` | Spiral: Stampede Sword | st +24, rec -26, hit +110, blk +111 | timers |  |
| `33:sp_proton:*` | Iron Man: Proton Cannon | st +12, rec +117, blk +34 | timers |  |
| `34:sp_plasma:*` | Sentinel: Plasma Storm | st +8, rec +82, blk +5 | timers |  |
| `35:sp_heart:*` | Blackheart: Heart of Darkness | st +6, rec +37, blk +104 | timers |  |
| `35:sp_judgement:*` | Blackheart: Judgement Day | st +2, rec +74 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the ground start plays 22:13 then 22:14 with the ground effects, and their length is not timed (entry 4.3, unit R4). (residual, `src/s_pl35.c:1397,1444`) |
| `36:sp_reality:*` | Thanos: Gauntlet Reality | rec -1, blk +48 | timers |  |
| `36:sp_space:*` | Thanos: Gauntlet Space | st +12, rec -13, blk +128 | timers |  |
| `36:sp_power:*` | Thanos: Power Gem | st -13, rec +5, blk +61 | timers |  |
| `36:sp_soul:*` | Thanos: Soul Gem | rec +202, blk -66 | timers |  |
| `37:sp_vulcan:*` | Jin: Blodia Vulcan | st +3, rec +39, blk +91 | timers |  |

## proj-special (43)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `03:sp_soul:LP` | Morrigan: Soul Fist (LP) | rec -55, hit +66, blk +66 |  |  |
| `03:sp_soul:HP` | Morrigan: Soul Fist (HP) | rec -55, hit +66, blk +66 |  |  |
| `07:sp_barrage:LP` | Wolverine: Berserker Barrage (LP) | st +3, rec +3, blk +11 | timers |  |
| `07:sp_barrage:HP` | Wolverine: Berserker Barrage (HP) | st +5, rec +4, blk +13 | timers |  |
| `0c:sp_webthrow:LP` | Spider-Man: Web Throw (LP) | st -17, rec -88, blk +166 | timers |  |
| `0c:sp_webthrow:HP` | Spider-Man: Web Throw (HP) | st +4, rec -172 | timers |  |
| `0e:sp_webthrow:LP` | Venom: Web Throw (LP) | st -8, rec -62 | timers |  |
| `0e:sp_webthrow:HP` | Venom: Web Throw (HP) | rec -124 | timers |  |
| `0f:sp_plasma:LP` | Doctor Doom: Plasma Beam (LP) | rec -50, blk +60 | timers |  |
| `0f:sp_plasma:HP` | Doctor Doom: Plasma Beam (HP) | rec -50, blk +60 | timers |  |
| `13:sp_sublimation:*` | Ruby Heart: Sublimation | rec +2, blk +35 | timers |  |
| `13:sp_rafale:*` | Ruby Heart: Rafale Cannon | st +1, rec -107, blk +182 | timers |  |
| `17:sp_viper:LP` | Cable: Viper Beam (LP) | st +2, rec +20, hit -8, blk -8 | timers |  |
| `17:sp_viper:HP` | Cable: Viper Beam (HP) | st +2, rec +46, hit -10, blk -10 | timers |  |
| `17:sp_crackdown:LK` | Cable: Crackdown (LK) | st +12, rec +21, blk -20 | timers |  |
| `17:sp_crackdown:HK` | Cable: Crackdown (HK) | st +12, rec +24, blk -25 | timers |  |
| `1c:sp_buster:*` | Mega Man: Mega Buster (charged) | rec -104, hit +117, blk +117 | timers |  |
| `1c:sp_item:*` | Mega Man: Weapon Activation | st +16, rec -209, blk +232 | timers |  |
| `1f:sp_cheer:LP` | B.B. Hood: Cheer & Fire (LP) | st +6, rec -18 | timers |  |
| `1f:sp_cheer:HP` | B.B. Hood: Cheer & Fire (HP) | st +8, rec -25 | timers |  |
| `1f:sp_missile_j:LP` | B.B. Hood: Smile & Missile (LP) | st +5, hit +11, blk +11 | timers |  |
| `1f:sp_missile_j:HP` | B.B. Hood: Smile & Missile (HP) | st +5, blk +11 | timers |  |
| `25:sp_frei:LP` | Dhalsim: Yoga Flame (LP) | st +20, rec +31, blk -27 | timers |  |
| `25:sp_frei:HP` | Dhalsim: Yoga Flame (HP) | st +26, rec +67, blk -12 | timers |  |
| `25:sp_brast:LK` | Dhalsim: Yoga Blast (LK) | rec +45 | timers |  |
| `25:sp_brast:HK` | Dhalsim: Yoga Blast (HK) | rec +90 | timers |  |
| `2a:sp_dtyphoon:*` | Storm: Double Typhoon | st +29, rec -30, blk +42 | timers |  |
| `2c:sp_grav:*` | Magneto: Hyper Grav | st +15, rec -10, blk +12 | timers |  |
| `2d:sp_stare:LP` | Shuma-Gorath: Mystic Stare (LP) | rec +11, hit +15, blk +12 | timers |  |
| `2d:sp_stare:HP` | Shuma-Gorath: Mystic Stare (HP) | rec +11, hit +17, blk +15 | timers |  |
| `2e:sp_cannon:LP` | War Machine: Shoulder Cannon (LP) | rec -29, hit +49 | timers |  |
| `2e:sp_cannon:HP` | War Machine: Shoulder Cannon (HP) | rec -28, hit +56 | timers |  |
| `2e:sp_ccannon:LK` | War Machine: Shoulder Cannon, crouching (LK) | rec +13, hit +9, blk +8 | timers |  |
| `2e:sp_ccannon:HK` | War Machine: Shoulder Cannon, crouching (HK) | rec +26, hit +3, blk +3 | timers |  |
| `2f:sp_rapid:*` | Silver Samurai: Hyakuretsutou | st +4 | timers |  |
| `33:sp_unibeam:LP` | Iron Man: Unibeam (LP) | rec +9, hit +16, blk +16 | timers |  |
| `33:sp_unibeam:HP` | Iron Man: Unibeam (HP) | rec +16, hit +25, blk +25 | timers |  |
| `34:sp_force:*` | Sentinel: Sentinel Force | rec -2, hit +74, blk +74 | timers |  |
| `37:sp_dynamite:LP` | Jin: Saotome Dynamite (LP) | rec +9, blk -3 | timers |  |
| `37:sp_dynamite:HP` | Jin: Saotome Dynamite (HP) | rec +9, blk -3 | timers |  |
| `39:sp_berserker:LP` | Wolverine (Bone): Berserker Barrage (LP) | st +3, rec +3, blk +11 | timers |  |
| `39:sp_berserker:HP` | Wolverine (Bone): Berserker Barrage (HP) | st +3, rec +6, blk +11 | timers |  |
| `3a:sp_engo:*` | Servbot: Engo Kougeki, punch | rec +59, blk -12 | timers |  |

## open-hyper (35)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `00:sp_shinkuu_tatsu:*` | Ryu: Shinkuu Tatsumaki Senpuukyaku | st +3, act +96 | timers |  |
| `00:sp_shin_shouryu:*` | Ryu: Shin Shoryuken | st -1, act +33 | st-1, timers |  |
| `01:sp_blizzard:*` | Zangief: Siberian Blizzard (Mecha Zangief) | st -1, act +17 | st-1 |  |
| `02:sp_crossfire:*` | Guile: Crossfire Assault (air) | st -1, act -20 | st-1, air, timers |  |
| `03:sp_illusion:*` | Morrigan: Darkness Illusion | st -1, act -7 | st-1, timers |  |
| `04:sp_illusion:*` | Anakaris: Pharaoh Illusion | st -11 | timers |  |
| `05:sp_ragnarok:*` | Strider Hiryu: Ragnarok | st -1, act -17 | st-1, timers |  |
| `07:sp_weapon_x:*` | Wolverine: Weapon X | st -1 | st-1, timers |  |
| `0b:sp_justice:*` | Captain America: Final Justice | act -14 | timers |  |
| `0b:sp_hcharge:*` | Captain America: Hyper Charging Star | act +12 | timers |  |
| `0c:sp_crawler:*` | Spider-Man: Crawler Assault | st -1 | st-1 |  |
| `0d:sp_crush:*` | Hulk: Gamma Crush | st -1, act +30 | st-1, timers |  |
| `0f:sp_array:*` | Doctor Doom: Photon Array | st -2 | timers |  |
| `11:sp_hstars:*` | Jill: Hyper Charging Stars | st -1, act +9 | st-1, timers |  |
| `13:sp_flammeile:*` | Ruby Heart: Flammeile | st -7, act +22 | timers |  |
| `14:sp_enou:*` | SonSon: En'Ou (giant monkey) | st +1, act +22 | timers |  |
| `1b:sp_senretsu:*` | Chun-Li: Senretsukyaku | st -1 | st-1, timers |  |
| `1f:sp_memory:*` | B.B. Hood: Beautiful Memory | st -4, act +10 | timers |  |
| `20:sp_dancing:*` | Felicia: Dancing Flash | st -1 | st-1, timers |  |
| `21:sp_blitz:*` | Charlie: Crossfire Blitz | st -1 | st-1, timers |  |
| `22:sp_haru:*` | Sakura: Haru Ichiban | st -1 | st-1, timers |  |
| `22:sp_midare:*` | Sakura: Midare Zakura | st -1, act +1 | st-1, timers |  |
| `22:sp_midare@dark:*` | Sakura: Dark Midare Zakura | st -1, act +1 | st-1, timers |  |
| `24:sp_smasher:*` | Cammy: Spin Drive Smasher | st -1 | st-1 |  |
| `24:sp_shaft:*` | Cammy: Reverse Shaft Breaker | st -1, act +40 | st-1, timers |  |
| `26:sp_nightmare:*` | M. Bison: Knee Press Nightmare | st +7 | timers |  |
| `26:sp_crusher:*` | M. Bison: Psycho Crusher | st -1 | st-1, timers |  |
| `27:sp_shinryuu:*` | Ken: Shinryuuken | st -1, act -9 | st-1, timers |  |
| `29:sp_headcrush:*` | Juggernaut: Juggernaut Headcrush | st -1, act +33 | st-1, timers |  |
| `2b:sp_clawx:*` | Sabretooth: Berserker Claw X | st -5 | timers |  |
| `2b:sp_weapon:*` | Sabretooth: Weapon X Rush | st -4 | timers |  |
| `32:sp_dive:*` | Colossus: Super Dive | st -1, act +82 | st-1, timers |  |
| `34:sp_hdrive:*` | Sentinel: Hard Drive | st -1, act +24 | st-1, air, timers |  |
| `37:sp_cyclone:*` | Jin: Saotome Cyclone | st -4, act +15 | timers |  |
| `39:sp_weapon_x:*` | Wolverine (Bone): Weapon X | st -1 | st-1, timers |  |

## open-special (83)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `01:cmd_j_2lp` | Zangief: Jump Down LP (dive) | act +2 | air |  |
| `03:cmd_j_2hk` | Morrigan: Jump Down HK (stop) | act -6 | air |  |
| `05:cmd_3_hk` | Strider Hiryu: Slide | st +1, act +10 |  |  |
| `05:sp_kabe>wall_slide_kick` | Strider Hiryu: Wall Slide Kick | act +12 |  |  |
| `05:sp_jexcalibur:LP` | Strider Hiryu: Excalibur (LP) | act +24 | air, timers |  |
| `05:sp_jexcalibur:HP` | Strider Hiryu: Excalibur (HP) | act +16 | air, timers |  |
| `05:sp_jexcalibur:LK` | Strider Hiryu: Excalibur (LK) | act +1 | air, timers |  |
| `05:sp_jexcalibur:HK` | Strider Hiryu: Excalibur (HK) | act +16 | air, timers |  |
| `05:sp_vajra:*` | Strider Hiryu: Vajra | st +6, act +7 | timers |  |
| `07:cmd_j_2hk` | Wolverine: Jump Down HK (high) | act +9 | air |  |
| `07:sp_tornado:LP` | Wolverine: Tornado Claw (LP) | act +12 | timers |  |
| `07:sp_tornado:HP` | Wolverine: Tornado Claw (HP) | act +14 | timers |  |
| `08:sp_spin:*` | Psylocke: Psy-Blade | act -17 |  |  |
| `0a:cmd_j_2hk` | Rogue: Jump Down HK | act +7 | air |  |
| `0a:sp_dive:*` | Rogue: Dive Punch | st +44, act +13 | timers |  |
| `0c:sp_sting:LP` | Spider-Man: Spider Sting (LP) | act -8 |  |  |
| `0c:sp_sting:HP` | Spider-Man: Spider Sting (HP) | act -1 |  |  |
| `0c:sp_swing:LK` | Spider-Man: Web Swing (LK) | act +8 |  |  |
| `0c:sp_swing:HK` | Spider-Man: Web Swing (HK) | act +5 |  |  |
| `0d:sp_charge:LK` | Hulk: Gamma Charge (LK) | act +7 | timers |  |
| `0d:sp_charge:HK` | Hulk: Gamma Charge (HK) | act +27 | timers |  |
| `0d:sp_ucharge:LK` | Hulk: Gamma Charge (upward) (LK) | act +8 | timers |  |
| `0d:sp_ucharge:HK` | Hulk: Gamma Charge (upward) (HK) | act +24 | timers |  |
| `0e:sp_fang:LP` | Venom: Venom Fang (LP) | act -26 | timers |  |
| `0e:sp_fang:HP` | Venom: Venom Fang (HP) | st +4, act -2 | timers |  |
| `0f:norm_jhk` | Doctor Doom: Jump HK | act -11 | air |  |
| `10:sp_strike:*` | Tron Bonne: Bonne Strike | act -18 | timers |  |
| `11:sp_stars:LP` | Jill: Charging Stars (LP) | act +13 | timers |  |
| `11:sp_stars:HP` | Jill: Charging Stars (HP) | st +3 | timers |  |
| `12:cmd_j_2hk` | Hayato: Jumping down + HK | act +4 | air |  |
| `13:sp_schwarz:LP` | Ruby Heart: Schwarzaile (LP) | act +26 | timers |  |
| `13:sp_schwarz:HP` | Ruby Heart: Schwarzaile (HP) | act +18 | timers |  |
| `14:sp_hisago:*` | SonSon: Kingin no Hisago | act +20 | timers |  |
| `16:sp_ricochet:LK` | Marrow: Ricochet Slash (LK) | st -1, act +17 | st-1, timers |  |
| `16:sp_ricochet:HK` | Marrow: Ricochet Slash (HK) | st +7, act +14 | timers |  |
| `16:sp_ride:*` | Marrow: Ride and Slash | st +12, act +11 |  |  |
| `17:sp_psimitar:LP` | Cable: Psimitar (LP) | act +6 | timers |  |
| `17:sp_psimitar:HP` | Cable: Psimitar (HP) | act +6 | timers |  |
| `1b:cmd_1_hk` | Chun-Li: Down-back + HK | st +1, act +6 |  |  |
| `1b:sp_hyakuretsu:LK` | Chun-Li: Hyakuretsukyaku (LK) | st -5 | timers |  |
| `1b:sp_hyakuretsu:HK` | Chun-Li: Hyakuretsukyaku (HK) | st -1 | st-1, timers |  |
| `1e:sp_kuujin:LK` | Akuma: Tenma Kuujinkyaku (LK) | act +5 | air, timers |  |
| `1e:sp_kuujin:HK` | Akuma: Tenma Kuujinkyaku (HK) | act +8 | air, timers |  |
| `20:sp_delta:LK` | Felicia: Delta Kick (LK) | st +2 |  |  |
| `20:sp_delta:HK` | Felicia: Delta Kick (HK) | st +2 |  |  |
| `20:sp_rolling:LP` | Felicia: Rolling Buckler (LP) | act -11 | timers |  |
| `20:sp_rolling:HP` | Felicia: Rolling Buckler (HP) | act -3 | timers |  |
| `22:sp_shouou:LP` | Sakura: Shououken (LP) | act -8 | timers |  |
| `22:sp_shouou:HP` | Sakura: Shououken (HP) | act +21 | timers |  |
| `22:sp_shouou@dark:LP` | Sakura: Dark Shououken (LP) | act +12 | timers |  |
| `22:sp_shouou@dark:HP` | Sakura: Dark Shououken (HP) | act +22 | timers |  |
| `24:sp_arrow:LK` | Cammy: Spiral Arrow (LK) | act +4 |  |  |
| `24:sp_arrow:HK` | Cammy: Spiral Arrow (HK) | act +16 |  |  |
| `24:sp_hooligan:LK` | Cammy: Hooligan Combination (LK) | st +22, act +3 |  |  |
| `24:sp_hooligan:HK` | Cammy: Hooligan Combination (HK) | st +13, act +2 |  |  |
| `24:sp_strike:LK` | Cammy: Cannon Strike (LK) | act +3 | air |  |
| `24:sp_drill:LK` | Cammy: Cannon Drill (LK) | act +4 | air |  |
| `24:sp_drill:HK` | Cammy: Cannon Drill (HK) | act +16 | air |  |
| `25:cmd_j_2hp` | Dhalsim: Jump HP, stick down | act +21 | air |  |
| `25:cmd_j_2lk` | Dhalsim: Jump LK, stick down | act +14 | air |  |
| `25:cmd_j_2hk` | Dhalsim: Jump HK, stick down | act +4 | air |  |
| `26:sp_head:*` | M. Bison: Head Press | act +7 | timers |  |
| `26:sp_skull:*` | M. Bison: Somersault Skull Diver | st -4, act +10 |  |  |
| `28:sp_strike:*` | Gambit: Cajun Strike | st -14, act -1 | timers |  |
| `29:sp_press:LK` | Juggernaut: Juggernaut Body Press (LK) | act -72 |  |  |
| `29:sp_press:HK` | Juggernaut: Juggernaut Body Press (HK) | act -65 |  |  |
| `2b:sp_berserk:LP` | Sabretooth: Berserker Claw (LP) | act -16 | timers |  |
| `2b:sp_berserk:HP` | Sabretooth: Berserker Claw (HP) | act -28 | timers |  |
| `2b:sp_fang:*` | Sabretooth: Wild Fang | act +24 |  |  |
| `2c:norm_2hk` | Magneto: Crouch HK | act +23 |  |  |
| `2d:sp_smash:LK` | Shuma-Gorath: Mystic Smash (LK) | st -24, act +3 |  |  |
| `2d:sp_smash:HK` | Shuma-Gorath: Mystic Smash (HK) | st -25, act +6 |  |  |
| `30:sp_strike:*` | Omega Red: Omega Strike | act -37 | timers |  |
| `32:sp_tackle:LK` | Colossus: Power Tackle (LK) | act -18 | timers |  |
| `32:sp_swing:LP` | Colossus: Giant Swing (LP) | act -20 | timers |  |
| `32:sp_swing:HP` | Colossus: Giant Swing (HP) | act -10 | timers |  |
| `37:norm_5hk` | Jin: Stand HK | act +12 |  |  |
| `37:norm_2hk` | Jin: Crouch HK | act +11 |  |  |
| `37:sp_typhoon:LP` | Jin: Saotome Typhoon (LP) | st -18, act +14 | timers |  |
| `37:sp_typhoon:HP` | Jin: Saotome Typhoon (HP) | st -14, act +6 | timers |  |
| `39:cmd_j_2hk` | Wolverine (Bone): Jump Down HK (high) | act +7 | air |  |
| `39:sp_tornado:LP` | Wolverine (Bone): Tornado Claw (LP) | act +12 | timers |  |
| `39:sp_tornado:HP` | Wolverine (Bone): Tornado Claw (HP) | act +14 | timers |  |

## startup (22)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `02:sp_jsmr:LK` | Guile: Somersault Kick (air) (LK) | st -1 | st-1, air, timers |  |
| `05:sp_murakumo:LP` | Strider Hiryu: Ame no Murakumo (LP) | st -18 | timers |  |
| `05:sp_murakumo:HP` | Strider Hiryu: Ame no Murakumo (HP) | st -7 | timers |  |
| `05:sp_gram:LP` | Strider Hiryu: Gram (LP) | st -5 | timers |  |
| `05:sp_gram:HP` | Strider Hiryu: Gram (HP) | st -5 | timers |  |
| `05:sp_lgram:LK` | Strider Hiryu: Low Gram (LK) | st -7 | timers |  |
| `05:sp_lgram:HK` | Strider Hiryu: Low Gram (HK) | st -7 | timers |  |
| `05:sp_jgram:LP` | Strider Hiryu: Air Gram (LP) | st +8 | air, timers |  |
| `05:sp_jgram:HP` | Strider Hiryu: Air Gram (HP) | st +8 | air, timers |  |
| `07:sp_barrage_x:*` | Wolverine: Berserker Barrage X | st +52 | timers |  |
| `07:sp_charge:*` | Wolverine: Berserker Charge | st -1 | st-1 |  |
| `0d:sp_quake:*` | Hulk: Gamma Quake | st -11, blk +66 | timers |  |
| `10:sp_lunch:*` | Tron Bonne: Lunch Rush | st -1 | st-1, timers |  |
| `12:cmd_6_hp` | Hayato: Forward + standing HP | st +1 |  |  |
| `20:sp_ssand:*` | Felicia: Super Sand Splash | st -1, blk +74 | st-1, timers |  |
| `23:sp_sign:LK` | Dan: Premium Sign (LK) | st -2, hit +73, blk +73 | timers |  |
| `23:sp_sign:HK` | Dan: Premium Sign (HK) | st +48, hit +73, blk +73 | timers |  |
| `24:sp_knuckle:LP` | Cammy: Axle Spin Knuckle (LP) | st +6, blk +12 |  |  |
| `24:sp_knuckle:HP` | Cammy: Axle Spin Knuckle (HP) | st +10, blk +12 |  |  |
| `28:sp_slash:LP` | Gambit: Cajun Slash (LP) | st -3 |  |  |
| `31:sp_metamor:*` | Spiral: Metamorphose | st -1 | st-1 |  |
| `39:sp_berserker_x:*` | Wolverine (Bone): Berserker Barrage X | st +52 | timers |  |

## recovery (58)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `00:cmd_6_hk` | Ryu: Jumping Kick | rec +10, hit -10, blk -10 |  |  |
| `00:sp_shouryu:LP` | Ryu: Shoryuken (LP) | rec +15, blk -15 |  |  |
| `00:sp_shouryu:HP` | Ryu: Shoryuken (HP) | rec +36, blk -36 |  |  |
| `00:sp_jtatsu:LK` | Ryu: Air Tatsumaki Senpuukyaku (LK) | rec +22 | air, timers |  |
| `00:sp_jtatsu:HK` | Ryu: Air Tatsumaki Senpuukyaku (HK) | rec -2 | air, timers |  |
| `02:cmd_4_lk` | Guile: Back Light Kick | rec +17, hit -17, blk -17 |  |  |
| `03:sp_blade:LP` | Morrigan: Shadow Blade (LP) | rec +24, blk -24 |  |  |
| `03:sp_blade:HP` | Morrigan: Shadow Blade (HP) | rec +40, blk -38 |  |  |
| `06:sp_gene:*` | Cyclops: Gene Splice | rec +21, blk -21 | timers |  |
| `08:cmd_6_hk` | Psylocke: Forward HK (hop) | rec -2, hit +1, blk +1 |  |  |
| `08:sp_maelstrom:*` | Psylocke: Psy-Maelstrom | rec +57, blk -108 |  |  |
| `0b:sp_stars:LP` | Captain America: Stars & Stripes (LP) | rec +15, blk -15 |  |  |
| `0b:sp_stars:HP` | Captain America: Stars & Stripes (HP) | rec +31, blk -31 |  |  |
| `0b:sp_hstars:*` | Captain America: Hyper Stars & Stripes | rec +42, blk -36 |  |  |
| `0d:sp_tornado:LP` | Hulk: Gamma Tornado (LP) | rec +20 |  |  |
| `0d:sp_tornado:HP` | Hulk: Gamma Tornado (HP) | rec +30 |  |  |
| `11:sp_rocket:*` | Jill: Rocket Launcher | rec +202 | timers |  |
| `14:sp_fuusetsu:*` | SonSon: Fuusetsu Zan | rec +24, hit -31, blk -31 | timers |  |
| `14:sp_seiten:LP` | SonSon: Seiten Rengeki (LP) | rec +3, blk -4 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the landing recovery after the rise is not modelled (entry 4.3, unit R8). (residual, `src/s_pl14.c:1482`) |
| `14:sp_seiten:HP` | SonSon: Seiten Rengeki (HP) | rec +9, blk -9 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the landing recovery after the rise is not modelled (entry 4.3, unit R8). (residual, `src/s_pl14.c:1482`) |
| `15:sp_midori:LP` | Amingo: Midori no Kanki (LP) | rec +15, blk -22 | timers |  |
| `15:sp_midori:HP` | Amingo: Midori no Kanki (HP) | rec +15, blk -18 | timers |  |
| `16:norm_5hp` | Marrow: Stand HP | rec +16, blk -21 |  |  |
| `17:norm_5hp` | Cable: Stand HP | rec +37, hit -13, blk -37 |  |  |
| `1b:sp_tenshou:LK` | Chun-Li: Tenshoukyaku (LK) | rec +28, blk -38 |  |  |
| `1b:sp_tenshou:HK` | Chun-Li: Tenshoukyaku (HK) | rec +28, blk -52 |  |  |
| `1e:sp_shouryuu:LP` | Akuma: Gou Shouryuuken (LP) | rec +14, blk -14 |  |  |
| `1e:sp_shouryuu:HP` | Akuma: Gou Shouryuuken (HP) | rec +35, blk -32 |  |  |
| `1e:sp_tatsumaki:LK` | Akuma: Tatsumaki Zankuukyaku (LK) | rec +1, blk -1 | timers |  |
| `1e:sp_tatsumaki:HK` | Akuma: Tatsumaki Zankuukyaku (HK) | rec +1, blk -1 | timers |  |
| `1e:sp_jtatsumaki:LK` | Akuma: Tatsumaki Zankuukyaku in the air (LK) | rec +10 | air, timers |  |
| `1e:sp_jtatsumaki:HK` | Akuma: Tatsumaki Zankuukyaku in the air (HK) | rec -2 | air, timers |  |
| `20:sp_spike:LP` | Felicia: Cat Spike (LP) | rec +17, blk -17 | timers |  |
| `20:sp_spike:HP` | Felicia: Cat Spike (HP) | rec +12, blk -12 | timers |  |
| `21:sp_smr:LK` | Charlie: Somersault Shell (LK) | rec +33, blk -18 |  |  |
| `21:sp_smr:HK` | Charlie: Somersault Shell (HK) | rec +49 |  |  |
| `22:sp_shunpu:HK` | Sakura: Shunpukyaku (HK) | rec +10, blk -10 |  |  |
| `22:sp_jshunpu:LK` | Sakura: Air Shunpukyaku (LK) | rec +6 | air, timers |  |
| `22:sp_jshunpu:HK` | Sakura: Air Shunpukyaku (HK) | rec +3 | air, timers |  |
| `23:sp_danku:LK` | Dan: Dankuukyaku (LK) | rec -30, hit +30, blk +30 |  |  |
| `23:sp_danku:HK` | Dan: Dankuukyaku (HK) | rec -28, blk +28 |  |  |
| `27:sp_shouryuu:LP` | Ken: Shouryuuken (LP) | rec +11, blk -11 |  |  |
| `27:sp_shouryuu:HP` | Ken: Shouryuuken (HP) | rec +28, blk -26 |  |  |
| `27:sp_tatsumaki:LK` | Ken: Tatsumaki Senpuukyaku (LK) | rec +24, blk -44 | timers |  |
| `27:sp_tatsumaki:HK` | Ken: Tatsumaki Senpuukyaku (HK) | rec +36, blk -70 | timers |  |
| `27:sp_jtatsumaki:LK` | Ken: Tatsumaki Senpuukyaku in the air (LK) | rec +12 | air, timers |  |
| `27:sp_jtatsumaki:HK` | Ken: Tatsumaki Senpuukyaku in the air (HK) | rec -4 | air, timers |  |
| `2e:sp_repulsor:LP` | War Machine: Repulsor Blast (LP) | rec +8, blk -45 | timers |  |
| `2e:sp_repulsor:HP` | War Machine: Repulsor Blast (HP) | rec +11, blk -51 | timers |  |
| `33:sp_repulsor:LP` | Iron Man: Repulsor Blast (LP) | rec -2, blk -33 | timers |  |
| `33:sp_repulsor:HP` | Iron Man: Repulsor Blast (HP) | rec +1, blk -41 | timers |  |
| `36:sp_titan:LP` | Thanos: Titan Crush (LP) | rec +12, blk -12 |  |  |
| `36:sp_titan:HP` | Thanos: Titan Crush (HP) | rec +15, blk -15 |  |  |
| `38:norm_5hk` | Captain Commando: Stand HK | rec -52, blk +50 |  |  |
| `38:sp_kick:LK` | Captain Commando: Captain Kick (LK) | rec +25, blk -25 |  |  |
| `38:sp_kick:HK` | Captain Commando: Captain Kick (HK) | rec +31, blk -31 |  |  |
| `3a:sp_bull:LK` | Servbot: Bull Mover (LK) | rec +75, blk -115 | timers |  |
| `3a:sp_bull:HK` | Servbot: Bull Mover (HK) | rec +15, blk -99 | timers |  |

## mixed (47)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `00:sp_tatsu:LK` | Ryu: Tatsumaki Senpuukyaku (LK) | st -1, rec +16, blk -16 | st-1, timers |  |
| `00:sp_tatsu:HK` | Ryu: Tatsumaki Senpuukyaku (HK) | st -1, rec +16, blk -16 | st-1, timers |  |
| `02:sp_smr:LK` | Guile: Somersault Kick (LK) | st -1, rec +31, blk -23 | st-1 |  |
| `02:sp_smr:HK` | Guile: Somersault Kick (HK) | st -1, rec +39, blk -42 | st-1 |  |
| `02:sp_jsmr:HK` | Guile: Somersault Kick (air) (HK) | st -1, rec +2 | st-1, air, timers |  |
| `02:sp_strike:*` | Guile: Somersault Strike | st -1, rec +44, blk -70 | st-1, timers |  |
| `06:sp_rapid:*` | Cyclops: Rapid Punches | st -4, rec +1 | timers |  |
| `07:sp_slash:LP` | Wolverine: Berserker Slash (LP) | st -1, rec +16, blk -16 | st-1, timers |  |
| `07:sp_slash:HP` | Wolverine: Berserker Slash (HP) | st -1, rec +16, blk -16 | st-1, timers |  |
| `08:sp_chouhatsu:*` | Psylocke: Taunt | st -17, act -2, rec -18, hit +7, blk +13 |  |  |
| `08:sp_leap:*` | Psylocke: Leaping Slash (hidden) | st +1, rec +38, blk -47 |  |  |
| `0b:sp_charge:LK` | Captain America: Charging Star (LK) | act -1, blk +5 |  |  |
| `0b:sp_charge:HK` | Captain America: Charging Star (HK) | act -1, blk +5 |  |  |
| `0e:sp_bite:*` | Venom: Death Bite | st -25, rec +63, blk -39 | timers |  |
| `0f:sp_flame:*` | Doctor Doom: Sphere Flame | st -2, rec +56, blk -57 | timers |  |
| `12:sp_guren:LP` | Hayato: Guren (LP) | act +13, blk -11 | timers |  |
| `12:sp_guren:HP` | Hayato: Guren (HP) | act +29, rec +7, blk -34 | timers |  |
| `12:sp_engetsu:*` | Hayato: Engetsu | st -43, rec -6 |  |  |
| `12:sp_rasetsu:*` | Hayato: Rasetsu Zan | st -46, rec -1, blk +1 | timers |  |
| `12:sp_black:*` | Hayato: Black Hayato | st -14, rec +23, blk -22 | timers |  |
| `15:sp_kaze:LP` | Amingo: Kaze no Sakebi (LP) | st -1, rec +15, blk -15 | st-1, timers |  |
| `15:sp_kaze:HP` | Amingo: Kaze no Sakebi (HP) | st -2, rec +36, blk -36 | timers |  |
| `1b:sp_senen:LK` | Chun-Li: Sen'en Shuu (LK) | act +3, blk -3 | timers |  |
| `1b:sp_hazan:*` | Chun-Li: Hazan Tenshoukyaku | st -1, rec +30 | st-1, timers |  |
| `1c:sp_hyper_rock:*` | Mega Man: Hyper Mega Man | st -1, rec +132, blk -8 | st-1, timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the ground pose 22:1 is summed whole, and the routine leaves it sooner (entry 4.3, unit R4). (residual, `src/s_pl1c.c:3802,3824`) |
| `1d:sp_hyper_roll:*` | Roll: Hyper Roll | st -1, rec +129, blk -5 | st-1, timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the ground pose 22:1 is summed whole, and the routine leaves it sooner (entry 4.3, unit R4). (residual, `src/s_pl1d.c:3704,3726`) |
| `1e:cmd_6_hk` | Akuma: Hop Kick | st -2, rec +5, hit -5, blk -5 |  |  |
| `1e:sp_gou_shouryuu:*` | Akuma: Messatsu Gou Shouryuu | st -16, rec +31, blk -25 |  |  |
| `1e:sp_gou_rasen:*` | Akuma: Messatsu Gou Rasen | st -1, rec +48, blk -102 | st-1, timers |  |
| `21:sp_justice:*` | Charlie: Somersault Justice | st -1, rec +44, blk -70 | st-1, timers |  |
| `23:sp_rekka:*` | Dan: Kouryuu Rekka | st -1, rec +22, blk -22 | st-1 |  |
| `23:sp_buraiken:*` | Dan: Hisshou Buraiken | st +7, rec +47, blk -67 |  |  |
| `23:sp_jburaiken:*` | Dan: Hisshou Buraiken in the air | st -6, rec +18 | air, timers |  |
| `27:sp_reppa:*` | Ken: Shouryuu Reppa | st -1, rec +27, blk -21 | st-1 |  |
| `27:sp_shippu:*` | Ken: Shippuu Jinraikyaku | st -1, rec +21, blk -28 | st-1, timers |  |
| `28:sp_slash:HP` | Gambit: Cajun Slash (HP) | st +9, rec -17, blk +21 |  |  |
| `28:sp_escape:*` | Gambit: Cajun Escape | st -13, rec +34 | timers |  |
| `2d:cmd_j_2hk` | Shuma-Gorath: Dive Kick | st +8, act -1, rec -15 | air |  |
| `2d:sp_chaos:*` | Shuma-Gorath: Chaos Dimension | st -1, act -7 | st-1, timers |  |
| `2f:sp_dash:*` | Silver Samurai: Running Hyakuretsutou | st +4, rec +16 |  |  |
| `30:sp_jdestroyer:*` | Omega Red: Omega Destroyer in the air | st +7, act +12 | air, timers |  |
| `37:sp_blodia:*` | Jin: Blodia Punch | st -17, rec +56, blk -37 | timers |  |
| `38:sp_storm:*` | Captain Commando: Captain Storm | st -15, act -2, rec +172, blk -34 |  |  |
| `39:sp_slash:LP` | Wolverine (Bone): Berserker Slash (LP) | st -17, act +2, rec -11, blk +3 | timers |  |
| `39:sp_slash:HP` | Wolverine (Bone): Berserker Slash (HP) | st -13, act +2, rec +14, blk -12 | timers |  |
| `3a:sp_lunch:*` | Servbot: Lunch Rush | st -27, act -4, rec +241 | timers |  |
| `3a:sp_king:*` | Servbot: King Kobun | act -10, rec +201 | timers |  |
