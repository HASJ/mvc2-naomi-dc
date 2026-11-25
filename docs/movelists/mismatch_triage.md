# Mismatch triage

377 real disagreement(s) in `mismatches.json`: status OK, Abyss left out, and a column where both sides hold a different number. Written by `python tools/mismatch_triage.py ledger`; the causes come from `mismatch_causes.json`.

| Bucket | Rows | Explained | Open |
|--------|-----:|----------:|-----:|
| chain | 8 | 0 | 8 |
| busy | 16 | 0 | 16 |
| adv-proj | 44 | 15 | 29 |
| adv-normal | 25 | 11 | 14 |
| adv-special | 30 | 5 | 25 |
| proj-spawn | 14 | 7 | 7 |
| proj-hyper | 34 | 11 | 23 |
| proj-special | 35 | 12 | 23 |
| open-hyper | 20 | 3 | 17 |
| open-special | 72 | 7 | 65 |
| startup | 11 | 1 | 10 |
| recovery | 43 | 6 | 37 |
| mixed | 25 | 2 | 23 |
| total | 377 | 80 | 297 |

| Tag | Rows |
|-----|-----:|
| st-1 | 10 |
| air | 37 |
| timers | 255 |

## chain (8)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `03:norm_5mp` | Morrigan: Stand MP | hit -4, blk -4 |  |  |
| `04:norm_5mp` | Anakaris: Stand MP | hit +2, blk +2 |  |  |
| `08:norm_5mp` | Psylocke: Stand MP | hit -1, blk -1 |  |  |
| `0a:norm_5mk` | Rogue: Stand MK | hit -1, blk -1 |  |  |
| `0a:norm_2mp` | Rogue: Crouch MP | hit +2, blk +1 |  |  |
| `0a:norm_2mk` | Rogue: Crouch MK | hit -4, blk -4 |  |  |
| `29:norm_5mk` | Juggernaut: Stand MK | hit +8, blk +8 |  |  |
| `37:norm_5mk` | Jin: Stand MK | blk -11 |  |  |

## busy (16)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `05:sp_warp:LP` | Strider Hiryu: Warp (Teleport) (LP) | rec -28 | timers |  |
| `05:sp_warp:HP` | Strider Hiryu: Warp (Teleport) (HP) | rec -28 | timers |  |
| `05:sp_warp:LK` | Strider Hiryu: Warp (Teleport) (LK) | rec +6 | timers |  |
| `05:sp_warp:HK` | Strider Hiryu: Warp (Teleport) (HK) | rec +6 | timers |  |
| `05:sp_kabe>wall_release` | Strider Hiryu: Wall Release | rec -37 |  |  |
| `06:sp_neckbreaker:*` | Cyclops: Running Neckbreaker | rec +27 | timers |  |
| `08:sp_ninjitsu:L` | Psylocke: Ninjutsu (L) | rec +6 | timers |  |
| `08:sp_ninjitsu:H` | Psylocke: Ninjutsu (H) | rec +6 | timers |  |
| `0a:sp_drain:LK` | Rogue: Power Drain (LK) | rec +10 | timers |  |
| `0a:sp_drain:HK` | Rogue: Power Drain (HK) | rec +10 | timers |  |
| `22:sp_ashura_f:LP` | Sakura: Ashura Senkuu F (PP) | rec +18 | timers |  |
| `22:sp_ashura_f:LK` | Sakura: Ashura Senkuu F (KK) | rec +11 | timers |  |
| `2f:sp_elem_k:*` | Silver Samurai: Toki-Rai / Toki-Hyo / Toki-En (P / LK / HK) | rec -1 | timers |  |
| `31:sp_tele:*` | Spiral: Teleport Dance | rec +3 | timers |  |
| `32:sp_armor:*` | Colossus: Super Armor | rec +50 | timers |  |
| `34:sp_fly:*` | Sentinel: Flight | rec +3 | timers |  |

## adv-proj (44)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `02:sp_hurricane:*` | Guile: Sonic Hurricane | blk +6 | timers |  |
| `03:sp_soul:LP` | Morrigan: Soul Fist (LP) | hit +1, blk +1 |  |  |
| `03:sp_soul:HP` | Morrigan: Soul Fist (HP) | hit +1, blk +1 |  |  |
| `05:sp_legion:*` | Strider Hiryu: Legion | blk -27 | timers | The owner is not frozen by the shot's hit stop (no HIT_OWNER), now applied to the first hit. The hyper makes more hits (eight works per loop), and the measured block belongs to a hit 82 ticks after the measured hit tick. The effect run (entry 4.3c) gives the shot's last hit tick. (residual, `src/shl05_02.c:36-45,113,209; src/pl_dmg.c:183-185`) |
| `08:sp_blast:LP` | Psylocke: Psy-Blast (LP) | hit +32, blk +32 | timers | The shot hits about 32 ticks after it leaves: it starts 80 dots above and 26 behind the fighter and moves 9.06 a tick forward and 3.6 down, and the timing puts its hit on the spawn tick. Hit and block are short by the travel time. (residual, `src/shl08_00.c:42-45,92-101; src/s_pl08.c:1319-1323`) |
| `08:sp_blast:HP` | Psylocke: Psy-Blast (HP) | hit +32, blk +31 | timers | The shot hits about 32 ticks after it leaves: it starts 80 dots above and 26 behind the fighter and moves 9.06 a tick forward and 3.6 down, and the timing puts its hit on the spawn tick. Hit and block are short by the travel time. (residual, `src/shl08_00.c:42-45,92-101; src/s_pl08.c:1319-1323`) |
| `0c:sp_webball:LP` | Spider-Man: Web Ball (LP) | hit +12 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the hit column is the hold of the web's catch, which is not modelled (unit R2). (residual, `src/s_pl0c.c:1499-1520`) |
| `0c:sp_webball:HP` | Spider-Man: Web Ball (HP) | hit +56 | timers | The hit column is the hold of the web's catch, which is not modelled, as in the LP row. (residual, `src/shl0c_00.c:92,191,224`) |
| `0d:sp_slam:LP` | Hulk: Gamma Slam (LP) | hit +12, blk +12 | timers |  |
| `0d:sp_slam:HP` | Hulk: Gamma Slam (HP) | hit +12, blk +12 | timers |  |
| `0d:sp_wave:*` | Hulk: Gamma Wave | blk +10 | timers |  |
| `10:sp_beacon:LP` | Tron Bonne: Beacon Bomb (LP) | hit +158 | timers |  |
| `10:sp_beacon:HP` | Tron Bonne: Beacon Bomb (HP) | hit +158 | timers |  |
| `13:sp_sublimation:*` | Ruby Heart: Sublimation | blk +23 | timers |  |
| `16:sp_stinger:*` | Marrow: Stinger Bones | blk -51 | timers | The shot hits with HIT_OWNER, so Marrow takes the hit stop; in hit stop pl_frame_jump steps her animation on rows whose cg_prm is negative (rows 15-17 of 22:2 carry 0x80), and the harness does not count hit-stop frames, so the measured total is shorter than the run's by the steps made in hit stop. Closes with the effect run (4.3c), which gives the hit tick. (residual, `src/pl_main.c:259-266, src/pl_sub.c:1591-1603, include/pl_work.h:551, src/pl_dmg.c:185, ports/port/training/training_measure.c:205-209`) |
| `1c:sp_buster:*` | Mega Man: Mega Buster (charged) | hit +7, blk +7 | timers |  |
| `1f:sp_missile:HP` | B.B. Hood: Smile & Missile (HP) | blk +25 | timers |  |
| `1f:sp_happy:HK` | B.B. Hood: Smile & Missile (HK) | blk +19 | timers |  |
| `1f:sp_hunting:*` | B.B. Hood: Cool Hunting | blk +116 | timers |  |
| `23:sp_shinkuu:*` | Dan: Shinkuu Gadouken | blk +49 | timers |  |
| `25:sp_frei:LP` | Dhalsim: Yoga Flame (LP) | blk -31 | timers | The effect run gives the startup and the recovery as measured (25, 61). The block advantage keeps the model's basis for a shot, which holds the older recovery (30); with the run's recovery, the rule of an owner outside the flame's hit stop gives the measured block (-40). (residual, `src/shl25_01.c:64,80; src/pl_dmg.c:183-185; tools/gen_movelists.py:799-809,881-883`) |
| `25:sp_frei:HP` | Dhalsim: Yoga Flame (HP) | blk -16 | timers | The effect run gives the startup and the recovery as measured (31, 107). The block advantage keeps the model's basis for a shot, which holds the older recovery (40). The flame lasts timer0 60 and re-arms its hit on each frame whose type is set, and the measured block belongs to one of its later hits. (residual, `src/shl25_01.c:64,75,111-119; tools/gen_movelists.py:799-809,881-883`) |
| `26:sp_shot:HP` | M. Bison: Psycho Shot (HP) | hit +12, blk +12 |  |  |
| `26:sp_field:*` | M. Bison: Psycho Field | hit +17, blk +17 | timers |  |
| `2a:sp_typhoon:LK` | Storm: Typhoon (LK) | hit +9, blk +9 | timers |  |
| `2a:sp_typhoon:HK` | Storm: Typhoon (HK) | hit +9, blk +9 | timers |  |
| `2e:sp_cannon:LP` | War Machine: Shoulder Cannon (LP) | hit -3 | timers |  |
| `2e:sp_cannon:HP` | War Machine: Shoulder Cannon (HP) | hit -8 | timers | The owner is not frozen by the missile's hit stop, now applied to the first missile. HP fires 5 missiles and LP 3, one every four ticks; the model's recovery is 26 short of the measured one because the count is not read, and the measured hit advantage belongs to a missile after the first. Which missile is not traced. (residual, `src/s_pl2e.c:1412-1413,1440-1443; src/shl2e_05.c:310; src/pl_dmg.c:183-185`) |
| `2e:sp_ccannon:LK` | War Machine: Shoulder Cannon, crouching (LK) | hit -1, blk -2 | timers |  |
| `2e:sp_ccannon:HK` | War Machine: Shoulder Cannon, crouching (HK) | hit -7, blk -7 | timers | The owner is not frozen by the missile's hit stop, now applied. HK fires 5 missiles and LK 3, one each time timer0 runs out; the measured advantage belongs to a hit 19 ticks (HK) and 11 ticks (LK) after the measured hit tick. Which missile is not traced. (residual, `src/shl2e_05.c:310; src/s_pl2e.c:1580-1581,1603-1609`) |
| `2e:sp_proton:*` | War Machine: Proton Cannon | blk +12 | timers | The effect run gives the startup and the recovery as measured (29, 199): proton_move waits for the shot's ready flag and proton_shot then counts timer0 = 120. The hit column is the reaction of the beam's first hit in the hit data (Launch) where the measured pass ends in KD, and the block advantage keeps the model's basis, which does not take the run's total. (residual, `src/s_pl2e.c:1930-1963; tools/gen_movelists.py:799-809,881-883`) |
| `2f:sp_shuriken:*` | Silver Samurai: Shuriken | hit +20, blk +21 | timers |  |
| `2f:sp_hshuriken:*` | Silver Samurai: Cho-Shuriken | blk +15 | timers |  |
| `33:sp_unibeam:LP` | Iron Man: Unibeam (LP) | hit -8, blk -8 | timers | The routine run gives the hold of `cg_type` ticks before the second animation, and the recovery agrees (41). The advantage is computed on the timing from before the run, with the beam's hit stop not freezing Iron Man (the beam's work carries no HIT_OWNER). It is 8 above the measured one, for a reason not known. (residual, `src/s_pl33.c:1320,1352-1355; src/shl33_00.c:98,200-201; src/pl_dmg.c:183-185`) |
| `33:sp_unibeam:HP` | Iron Man: Unibeam (HP) | hit -5, blk -5 | timers | The same as the LP row: the recovery agrees through the routine run (58), and the advantage is 5 above the measured one, for a reason not known. (residual, `src/s_pl33.c:1320,1352-1355; src/shl33_00.c:98,200-201; src/pl_dmg.c:183-185`) |
| `33:sp_proton:*` | Iron Man: Proton Cannon | blk +21 | timers | As War Machine's Proton Cannon: the effect run gives the startup and the recovery as measured (14, 199). The hit column is the reaction of the beam's first hit (Launch) where the measured pass ends in KD, and the block advantage keeps the model's basis, which does not take the run's total. (residual, `src/s_pl33.c:1775,1800; tools/gen_movelists.py:799-809,881-883`) |
| `34:sp_force:*` | Sentinel: Sentinel Force | hit +63, blk +63 | timers |  |
| `34:sp_hforce:*` | Sentinel: Hyper Sentinel Force | blk +7 | timers | The shots leave from hforce_fire on a code timer after hforce_wait's animation ends, three of them 30 ticks apart; the spawn hint finds no flag (entries 4.3a and 4.3c). (residual, `src/s_pl34.c:1546-1584`) |
| `35:sp_thunder:LP` | Blackheart: Dark Thunder (LP) | blk +13 | timers |  |
| `35:sp_heart:*` | Blackheart: Heart of Darkness | blk +95 | timers |  |
| `36:sp_sphere:LK` | Thanos: Death Sphere (LK) | hit +66 | timers |  |
| `36:sp_sphere:HK` | Thanos: Death Sphere (HK) | hit +66 | timers |  |
| `36:sp_reality:*` | Thanos: Gauntlet Reality | blk +38 | timers |  |
| `36:sp_power:*` | Thanos: Power Gem | blk +51 | timers |  |

## adv-normal (25)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `08:norm_5hk` | Psylocke: Stand HK | hit -1, blk -1 |  |  |
| `0a:norm_5hp` | Rogue: Stand HP | blk -1 |  |  |
| `0a:norm_5hk` | Rogue: Stand HK | blk -2 |  |  |
| `0a:norm_2hk` | Rogue: Crouch HK | blk -1 |  |  |
| `10:norm_5hp` | Tron Bonne: Stand HP | blk -21 |  | Tron Bonne's 5HP re-arms ATCK_STAND_HP on each cg_type row, at ticks 20, 29 and 41. The harness starts her 72 dots from Ryu at the wall, and his crouch guard's pushback moves her back, so on block the hits at ticks 11 and 20 connect and the box at tick 29 (reach 165 dots) meets him at 194 dots and misses. The model takes the last re-arm at tick 41; the game's last block is tick 20, so 18 - (91 - 20 + 1) = -54 against -33. (situational, `src/s_pl10.c:547-559; src/dc/training_api.c:15,111,119; ports/port/training/training_measure.c:1668-1670; ports/port/training/training_dummy.c:494-501; src/pl_dmg.c:619-632; src/pl_dmg.c:746-767; src/pl_dmg.c:918-959; src/chrdef.c:14-19; src/pl_main.c:907-914; src/pl_dm.c:259-268; src/pl_sub.c:1093-1104; src/hit.c:60; src/hit.c:226-257; include/pl_def.h:22-26; tools/move_editor/frame_data.py:1129-1184`) |
| `10:norm_5hk` | Tron Bonne: Stand HK | blk +31 |  |  |
| `15:norm_2hp` | Amingo: Crouch HP | hit -16 |  | Amingo's 2HP re-arms ATCK_CROUCH_HP when cg_flag1 is set, and the re-armed box 77 sits 202 dots in front of him, so it only meets a body between 138 and 266 dots away. On hit Ryu stands 132 dots away at ticks 25 to 28, the re-armed hit misses, and the last hit is tick 9 with 12 ticks of hit stop and a gain of 4: 32 ticks remain and 25 - 32 = -7 against +9. On block the pushback leaves Ryu 142 dots away, the re-armed hit connects, and the column matches. (situational, `src/s_pl15.c:586-596; src/dc/training_api.c:15,111,119; ports/port/training/training_measure.c:1668-1670; ports/port/training/training_dummy.c:494-501; src/pl_dmg.c:619-632; src/pl_dmg.c:746-767; src/pl_dmg.c:918-959; src/chrdef.c:14-19; src/pl_main.c:907-914; src/pl_dm.c:259-268; src/pl_sub.c:1093-1104; src/hit.c:60; src/hit.c:226-257; include/pl_def.h:22-26; tools/move_editor/frame_data.py:1129-1184`) |
| `15:norm_2hk` | Amingo: Crouch HK | blk -10 |  |  |
| `16:norm_5hk` | Marrow: Stand HK | hit +2, blk +2 |  |  |
| `16:norm_2hk` | Marrow: Crouch HK | blk +2 |  |  |
| `1f:norm_5hp` | B.B. Hood: Stand HP | blk -12 |  | The harness starts P1 72 dots from P2 at the wall. On block each 0x02 hit pushes P1 back (back_step_0) and the hit at tick 35 lands at 126 dots against a reach of 129; the re-armed hits at ticks 41 and 47 start at 150 and 156 dots and miss, so the measured block is the tick 35 hit's (-28). On hit, dm_ko_shake moves P2 off the wall and P2 spends the first step itself, so all eight hits connect (-15). (situational, `src/dc/training_api.c:15,111,117-120; ports/port/training/training_measure.c:900-901,1133; src/pl_dmg.c:183-184,742-749,923-941,1226-1232,2417-2428; src/pl_main.c:260-266,907-914; src/pl_dm.c:259-268; src/pl_sub.c:1093-1104; src/chrdef.c:14; src/s_pl1f.c:683-695`) |
| `1f:norm_2hp` | B.B. Hood: Crouch HP | blk -12 |  | The harness starts P1 72 dots from P2 at the wall. On block each 0x08 hit pushes P1 back (back_step_0) and the hit at tick 35 lands at 126 dots against a reach of 132; the re-armed hits at ticks 41 and 47 start at 150 and 156 dots and miss, so the measured block is the tick 35 hit's (-30). On hit, dm_ko_shake moves P2 off the wall and P2 spends the first step itself, so all eight hits connect (-17). (situational, `src/dc/training_api.c:15,111,117-120; ports/port/training/training_measure.c:900-901,1133; src/pl_dmg.c:183-184,742-749,923-941,1226-1232,2417-2428; src/pl_main.c:260-266,907-914; src/pl_dm.c:259-268; src/pl_sub.c:1093-1104; src/chrdef.c:14; src/s_pl1f.c:733-742`) |
| `20:norm_5hp` | Felicia: Stand HP | blk -7 |  | The harness starts P1 72 dots from P2 at the wall. On block the first two hits push P1 back 31 and 24 dots (back_step_2), so the third hit (tick 19, box 41) starts at 127 dots against a reach of 118 and misses; the measured block is the second hit's (-7). On hit P2 spends the first steps after dm_ko_shake, the third hit lands at 96 dots, and the hit column is the third hit's (+7). (situational, `src/dc/training_api.c:15,111,117-120; ports/port/training/training_measure.c:900-901,1133; src/pl_dmg.c:183-184,742-749,923-941,1226-1232,2417-2428; src/pl_main.c:260-266,907-914; src/pl_dm.c:259-268; src/pl_sub.c:1093-1104; src/chrdef.c:16; src/s_pl20.c:619-631`) |
| `2b:norm_5lp` | Sabretooth: Stand LP | blk -9 |  | Sabretooth's 5LP re-arms on its cg_type row, and its second hit at tick 14 uses box 9, which reaches 92 dots. On block the first hit's pushback carries him back to 98 dots from the crouching Ryu at the wall, so the second hit misses and the last block is the first hit at tick 5. That hit's row is a 0x80 row with 5 ticks of hit stop and a gain of 2, so 17 ticks remain and 11 - 17 = -6 against the model's +3, which counts the second hit. On hit the second hit connects and the column matches. (situational, `src/s_pl2b.c:606-630; src/dc/training_api.c:15,111,119; ports/port/training/training_measure.c:1668-1670; ports/port/training/training_dummy.c:494-501; src/pl_dmg.c:619-632; src/pl_dmg.c:746-767; src/pl_dmg.c:918-959; src/chrdef.c:14-19; src/pl_main.c:907-914; src/pl_dm.c:259-268; src/pl_sub.c:1093-1104; src/hit.c:60; src/hit.c:226-257; include/pl_def.h:22-26; src/pl_sub.c:1591-1613; tools/move_editor/frame_data.py:1129-1184`) |
| `2c:norm_5hk` | Magneto: Stand HK | blk -2 |  | Magneto's 5HK re-arms pl2c_at_stand_hk_2 on its cg_type rows, and the model takes the re-armed hit at rows 6 to 8. Those rows use box 32, whose attack box sits at y -106, above the body boxes of Ryu's crouch guard, which the harness's auto guard holds. So on block the last hit is the first one at tick 7, with a gain of 6: 30 ticks remain and 18 - 30 = -12 against -10. (situational, `src/s_pl2c.c:444-450; src/dc/training_api.c:15,111,119; ports/port/training/training_measure.c:1668-1670; ports/port/training/training_dummy.c:494-501; src/pl_dmg.c:619-632; src/hit.c:60; src/hit.c:226-257; include/pl_def.h:22-26; tools/move_editor/frame_data.py:1129-1184`) |
| `2d:norm_5hk` | Shuma-Gorath: Stand HK | blk +16 |  | Shuma-Gorath's 5HK re-arms ATCK_STAND_HK on each cg_type row, a re-arm the model's reader does not find, so it counts one hit and -43. Against Ryu's crouch guard the box at tick 9 passes over his body, the hits at ticks 13, 17, 21 and 25 connect, and the box at tick 29 (box 29, attack box at y -95) passes over him again. The last block is tick 25, so 41 ticks remain and 14 - 41 = -27. On hit both sides read Launch. (situational, `src/s_pl2d.c:734-751; src/dc/training_api.c:15,111,119; ports/port/training/training_measure.c:1668-1670; ports/port/training/training_dummy.c:494-501; src/pl_dmg.c:619-632; src/hit.c:60; src/hit.c:226-257; include/pl_def.h:22-26; tools/move_editor/frame_data.py:1129-1184`) |
| `2e:norm_2hk` | War Machine: Crouch HK | blk +2 |  |  |
| `30:norm_5hp` | Omega Red: Stand HP | hit +10, blk +10 |  |  |
| `30:norm_2hp` | Omega Red: Crouch HP | hit -12, blk -12 |  | The harness starts P1 72 dots from P2 at the wall. Each hit pushes P1 back (back_step_2): the fourth re-armed hit (tick 44, box 67) starts at 228 dots on hit and 264 on block, against a reach of 218 and 223, and misses. The measured advantage is the third hit's (+4/-3), 12 frames before the last hit the routine re-arms. (situational, `src/dc/training_api.c:15,111,117-120; ports/port/training/training_measure.c:900-901,1133; src/pl_dmg.c:183-184,742-749,923-941,1226-1232,2417-2428; src/pl_main.c:260-266,907-914; src/pl_dm.c:259-268; src/pl_sub.c:1093-1104; src/chrdef.c:16; src/s_pl30.c:607-618`) |
| `31:norm_5hp` | Spiral: Stand HP | hit +13, blk +3 |  | Spiral's 5HP re-arms pl31_at_stand_hp_2 on cg_type rows and ATCK_STAND_HP on cg_prm rows, inside a branch on maxspeed_flag that the model's reader does not follow, so it counts one hit. On hit the last hit is the 0x1a hit at tick 32, which gives -5. On block the box of row 10 (box 35, attack box at y -80) passes over Ryu's crouch guard, so the last block is the ATCK_STAND_HP hit at tick 28 with 14 ticks of blockstun: 34 ticks remain and the result is -20. (situational, `src/s_pl31.c:768-798; include/pl31_def.h:26; include/pl_work.h:568; src/dc/training_api.c:15,111,119; ports/port/training/training_measure.c:1668-1670; ports/port/training/training_dummy.c:494-501; src/pl_dmg.c:619-632; src/hit.c:60; src/hit.c:226-257; include/pl_def.h:22-26; tools/move_editor/frame_data.py:1129-1184`) |
| `33:norm_2hk` | Iron Man: Crouch HK | blk +2 |  |  |
| `35:norm_5hp` | Blackheart: Stand HP | blk +34 |  |  |
| `35:norm_5hk` | Blackheart: Stand HK | blk +46 |  |  |
| `35:norm_2hp` | Blackheart: Crouch HP | blk +28 |  |  |
| `38:norm_5hp` | Captain Commando: Stand HP | blk -4 |  | Captain Commando's punch routine clears cg_prm after pl_char_move whenever it is nonzero, and the 0x80 of the hit row counts. With cg_prm cleared, pl_frame_jump returns at once, so his animation does not step during the hit stop and the gain is 0. The model gives that 0x80 row a gain of 4: the game leaves 47 - 12 + 1 = 36 ticks, so 18 - 36 = -18 against -14. (residual, `src/s_pl38.c:366-376; src/pl_main.c:259-266; src/pl_sub.c:1591-1613; tools/move_editor/frame_data.py:1053-1094; tools/move_editor/frame_data.py:1129-1184`) |

## adv-special (30)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `00:sp_shinkuu_tatsu:*` | Ryu: Shinkuu Tatsumaki Senpuukyaku | blk +97 | timers | The run ends the rise when spd.y stops being positive in float32, so st, act and rec agree. The advantage code puts the blocked hit on the first tick of the 108-tick active span, so the block advantage counts the whole span against the block stun; the measured block is the last hit's. (residual, `src/s_pl00.c:1706-1719; tools/gen_movelists.py:881-883; tools/move_editor/frame_data.py:1138-1148`) |
| `01:sp_blizzard:*` | Zangief: Siberian Blizzard (Mecha Zangief) | blk +3 |  | The run gives act 51 and rec 46 as measured. The advantage code's block advantage is 3 ticks off the last hit's block stun. (residual, `tools/gen_movelists.py:881-883; tools/move_editor/frame_data.py:1138-1148`) |
| `02:sp_smr:LK` | Guile: Somersault Kick (LK) | blk +8 |  |  |
| `02:sp_smr:HK` | Guile: Somersault Kick (HK) | blk -3 |  |  |
| `03:sp_blade:HP` | Morrigan: Shadow Blade (HP) | blk +2 |  |  |
| `0b:sp_charge:LK` | Captain America: Charging Star (LK) | blk +4 |  |  |
| `0b:sp_charge:HK` | Captain America: Charging Star (HK) | blk +4 |  |  |
| `0b:sp_hstars:*` | Captain America: Hyper Stars & Stripes | blk +6 |  |  |
| `0f:sp_photon:*` | Doctor Doom: Photon Shot | blk +7 |  |  |
| `20:sp_sand:LK` | Felicia: Sand Splash (LK) | blk +16 |  |  |
| `20:sp_sand:HK` | Felicia: Sand Splash (HK) | blk +16 |  |  |
| `20:sp_ssand:*` | Felicia: Super Sand Splash | blk +74 | timers |  |
| `21:sp_smr:LK` | Charlie: Somersault Shell (LK) | blk +15 |  |  |
| `23:sp_sign:LK` | Dan: Premium Sign (LK) | hit +73, blk +73 | timers |  |
| `23:sp_sign:HK` | Dan: Premium Sign (HK) | hit +73, blk +73 | timers |  |
| `24:sp_knuckle:LP` | Cammy: Axle Spin Knuckle (LP) | blk +12 |  |  |
| `24:sp_knuckle:HP` | Cammy: Axle Spin Knuckle (HP) | blk +12 |  |  |
| `24:sp_smasher:*` | Cammy: Spin Drive Smasher | blk +8 |  | The run gives rec 51 as measured, where the page listed none before. The advantage code's block advantage is 8 ticks off the last hit's block stun, and the hit column is a number where the measurement gives the reaction KD. (residual, `tools/gen_movelists.py:881-883; tools/move_editor/frame_data.py:1138-1148`) |
| `27:sp_reppa:*` | Ken: Shouryuu Reppa | blk +6 |  |  |
| `27:sp_shippu:*` | Ken: Shippuu Jinraikyaku | blk -28 | timers |  |
| `28:sp_slash:HP` | Gambit: Cajun Slash (HP) | blk -5 |  |  |
| `29:sp_quake:LP` | Juggernaut: Earthquake Punch (LP) | hit +35, blk +9 | timers |  |
| `29:sp_quake:HP` | Juggernaut: Earthquake Punch (HP) | hit +17, blk +7 | timers |  |
| `29:sp_punch:LP` | Juggernaut: Juggernaut Punch (LP) | blk +8 |  |  |
| `29:sp_punch:HP` | Juggernaut: Juggernaut Punch (HP) | blk +5 |  |  |
| `2e:sp_repulsor:LP` | War Machine: Repulsor Blast (LP) | blk -37 | timers |  |
| `2e:sp_repulsor:HP` | War Machine: Repulsor Blast (HP) | blk -40 | timers |  |
| `32:sp_dive:*` | Colossus: Super Dive | blk +81 | timers | The run gives st 7, act 86 and rec 52 as measured, where the page listed no recovery before. The advantage code puts the blocked hit on the first tick of the 86-tick dive, so the block advantage counts the whole dive and the recovery against the block stun (-120); the measured block (-39) comes from a contact later in the dive. (residual, `src/s_pl32.c:1430-1512; tools/gen_movelists.py:881-883; tools/move_editor/frame_data.py:1138-1148`) |
| `33:sp_repulsor:LP` | Iron Man: Repulsor Blast (LP) | blk -35 | timers | A burst of four shots, one every 8 ticks (12 for the strong button): the measured block advantage is the last shot's, the model has one hit tick, and the run's shorter total (rec 8, equal to m) moves the model's figure two ticks further. (situational, `src/s_pl33.c:1496-1527`) |
| `33:sp_repulsor:HP` | Iron Man: Repulsor Blast (HP) | blk -40 | timers |  |

## proj-spawn (14)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `02:sp_sonic:LP` | Guile: Sonic Boom (LP) | st +6, rec -6 |  |  |
| `02:sp_sonic:HP` | Guile: Sonic Boom (HP) | st +6, rec -6, hit +27, blk +28 |  |  |
| `05:sp_formation_c:*` | Strider Hiryu: Formation C | st +33, rec -33 | timers | The bird counts timer0 (32 with LK, 64 with HK) and then sets the bomb, whose first frame has the attack box on the next tick. The timing uses the bird's own animation and does not follow its code timer, so the computed startup is the bird's 17 against the measured 50 (LK). The HK version would start at 82 and is not a row of its own while the timing cannot tell the two apart. (residual, `src/shl05_03.c:49,113,141,268; src/s_pl05.c:3262-3287`) |
| `13:sp_mille:*` | Ruby Heart: Mille Fantomes | st +34, rec -34, blk +141 | timers | The fighter has no active row: the startup is the first tick the shot has a box (spawn at counted tick 27, eff_start 1), and the measured 61 is the first hit that connects. The totals agree (234). The effect run stops where the shot reads its timer through a pointer into a table (tm += atck_level, then *tm), so the row keeps the model's number. (residual, `src/s_pl13.c:2093-2150 (the shot at :2139); src/shl13_00.c:192-193,221-222`) |
| `14:sp_shienbu:*` | SonSon: Shienbu | st +8, rec -8, hit +15, blk +15 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the startup of the ground start is not derived yet (unit R3, cause A). (residual, `src/s_pl14.c:1340`) |
| `16:sp_bone:LP` | Marrow: Bone-merang (LP) | st +15, rec -15 | timers |  |
| `16:sp_bone:HP` | Marrow: Bone-merang (HP) | st +15, rec -15 | timers |  |
| `28:sp_card:LP` | Gambit: Kinetic Card (LP) | st +1, rec -1, blk +2 | timers |  |
| `28:sp_card:HP` | Gambit: Kinetic Card (HP) | st +1, rec -1, blk +2 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the ground start's shot leaves one tick apart from the measurement (unit R3, causes A and G). (residual, `src/s_pl28.c:1205-1219`) |
| `28:sp_trick:LP` | Gambit: Trick Card (LP) | st +1, rec -1 | timers |  |
| `28:sp_trick:HP` | Gambit: Trick Card (HP) | st +1, rec -1 | timers |  |
| `2d:sp_hsmash:*` | Shuma-Gorath: Hyper Mystic Smash | st +4, rec -4, blk +4 | timers | The run follows the hyper to its end: the fighter's total is 156, the measurement's total (17 + 139 against 21 + 135). The startup is the first shot's spawn at counted tick 18 plus its first box; the shots are thrown in an arc and fall in float steps until they land or hit, and the measurement takes the startup from the first hit, after that flight. The flight is the float effect walk (entries 4.3b and 4.3c). (residual, `src/shl2d_01.c:90-127`) |
| `31:sp_sword:*` | Spiral: Dancing Sword: the swords come out | st +15, rec -15 | timers | The swords' shot plays 23:1 and then 23:3 from a direction frame (pl_char_set2 with frame ew->dir / 2). The catalog gives no state for an animation that starts mid-way, and the chain's timing is not read, so startup and recovery follow the fighter (6 and 39 against 21 and 24). (residual, `src/shl31_00.c:162-165; src/pl_char.c:141-160`) |
| `31:sp_stampede:*` | Spiral: Stampede Sword | st +15, rec -15, hit +100, blk +101 | timers | The fighter has no active row: the startup is the first tick the shots have a box (spawn at counted tick 24, eff_start 1), and the measured 39 is the first hit that connects. The totals agree (165). Each rhino waits Rnd() & 7 plus 4 ticks before it charges, so the effect run gives no tick for the first hit. (residual, `src/s_pl31.c:2302,2308 (six shots at :2302); src/shl31_01.c:144-146`) |

## proj-hyper (34)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `00:sp_shinkuu:*` | Ryu: Shinkuu Hadouken | rec +54, blk +24 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the hold and tail states of the beam are not timed (entry 4.3, unit R4). (residual, `src/s_pl00.c:1502-1512,1583`) |
| `03:sp_shower:*` | Morrigan: Finishing Shower | rec -15, blk +78 | timers |  |
| `03:sp_silhouette:*` | Morrigan: Silhouette Blade | rec -3, blk +11 | timers | The shots leave on cg_prm, which the spawn search does not read (finding R3, Cause F), and silhouette_keep holds the fighter until lw->shot_cnt is 0 (entry 4.3c). (residual, `src/s_pl03.c:2139-2156`) |
| `07:sp_fatal:*` | Wolverine: Fatal Claw | st +16, rec +71, blk -25 | timers | The owner is not frozen by the shot's hit stop, now applied to the first hit. The hyper makes two works that re-arm their hit, and the measured block belongs to a hit 46 ticks after the measured hit tick. The effect run (entry 4.3c) gives the shot's last hit tick. (residual, `src/shl07_02.c:17-18,72,93,168; src/pl_dmg.c:183-185`) |
| `08:sp_thrust:*` | Psylocke: Psy-Thrust | st -2, blk -11 |  |  |
| `09:sp_arctic:*` | Iceman: Arctic Attack | st +10, rec +94, blk -7 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the hold states `pl_char_set2` sets (22:6, 22:7) are not read (entry 4.3, unit R4). (residual, `src/s_pl09.c:1119,1175,1203`) |
| `0c:sp_hwebthrow:*` | Spider-Man: Ultimate Web Throw | st +39, rec -130, blk +118 | timers |  |
| `0f:sp_cage:*` | Doctor Doom: Electric Cage | st +13, blk +12 | timers | The flash comes on the first cg_type (cage_start) and the cage on the next one (cage_move); the spawn hint takes the first, and cage_move holds the fighter until lw->cage_end_flag (entries 4.3a and 4.3c). (residual, `src/s_pl0f.c:1820-1858`) |
| `11:sp_tyrant:*` | Jill: Tyrant Escape | st +3, rec -192, blk +192 | timers |  |
| `12:sp_field:*` | Hayato: Plasma Field | st +4, rec -18, blk +18 | timers |  |
| `13:sp_paretonnre:*` | Ruby Heart: Pare-tonn're | st +7, rec +185, blk -7 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: 22:16 is reached through `routine_2 = 4`, which the walk does not follow (entry 4.3, unit R4). The owner is not frozen by the shot's hit stop, now applied to the first hit. The hyper re-arms its hits, and the measured block belongs to a hit 178 ticks after the measured hit tick. The effect run (entry 4.3c) gives the shot's last hit tick. (residual, `src/s_pl13.c:2193,2234; src/shl13_00.c:214,261,302,533,558,561; src/pl_dmg.c:183-185`) |
| `13:sp_magie:*` | Ruby Heart: Tour De Magie | st -3, rec +78, blk +100 | timers |  |
| `14:sp_tenchi:*` | SonSon: Tenchi Tsuukan | st +12, rec +80, blk -41 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the ground start's stages are not timed (entry 4.3, unit R4). (residual, `src/s_pl14.c:1641,1667`) |
| `14:sp_pow:*` | SonSon: Pow (ride the effect) | rec +24, blk +144 | timers |  |
| `15:sp_okite:*` | Amingo: Shokubutsu no Okite | st +3, rec -13, blk +233 | timers |  |
| `17:sp_hviper:*` | Cable: Hyper Viper Beam | st +24, rec +124 | timers |  |
| `17:sp_timeflip:*` | Cable: Time Flip | rec -45, blk +61 | timers |  |
| `1b:sp_kikoushou:*` | Chun-Li: Kikoushou | st +4, rec +61, blk +16 | timers |  |
| `1e:sp_tenma:*` | Akuma: Tenma Gou Zankuu | st +10, rec +22 | air, timers |  |
| `1e:sp_gou_hadou:*` | Akuma: Messatsu Gou Hadou | st -16, rec +30, blk +16 | timers |  |
| `20:sp_help:*` | Felicia: Please Help Me | rec +90, blk +38 | timers |  |
| `21:sp_break:*` | Charlie: Sonic Break | st -1, rec +44, hit -5, blk +3 | st-1, timers | The shot's box shows one tick before the hit check sees it (lag 1, hit stop 0), now applied to the first hit. The shot re-arms its hit. With the measured recovery the block is 46 ticks and the hit 38 ticks after the measured hit tick; the two disagree, and the cause is not known. The effect run (entry 4.3c) gives the shot's last hit tick. The shot's states after entry 4.5b put the block one more tick away. (residual, `src/shl21_00.c:89,105,129,260,263`) |
| `22:sp_dshinkuu:*` | Sakura: Dark Shinkuu Hadouken | st +11, rec +34, blk +22 | timers |  |
| `26:sp_explosion:*` | M. Bison: Psycho Explosion | st +1, blk +12 | timers |  |
| `28:sp_royal:*` | Gambit: Royal Flush | st -24, rec -47, blk +144 | timers |  |
| `28:sp_explosion:*` | Gambit: Cajun Explosion | st +32, rec -5, blk +32 | timers |  |
| `2b:sp_hbirdie:*` | Sabretooth: Hyper Birdie | st +28, rec +155, hit -18, blk -22 | timers | The owner is not frozen by the shot's hit stop, now applied to the first hit (the init registers, lag 0). The hyper spawns a shot from its move routine again and again; the measured advantage belongs to a hit about 135 ticks after the measured hit tick. The effect run (entry 4.3c) gives the shot's last hit tick. (residual, `src/shl2b_00.c:125; src/shl2b_01.c:78,104`) |
| `2c:sp_shock:*` | Magneto: Magnetic Shockwave | rec +16, blk -5 | timers | The owner is not frozen by the shot's hit stop, now applied to the first hit. The hyper makes several works; the measured block belongs to a hit 11 ticks after the measured hit tick. The effect run (entry 4.3c) gives the shot's last hit tick. (residual, `src/shl2c_02.c:25-26,245`) |
| `2c:sp_tempest:*` | Magneto: Magnetic Tempest | st +21, rec -22, blk +125 | timers |  |
| `2f:sp_raimei:*` | Silver Samurai: Raimeiken | st +10, rec -11, blk +116 | timers |  |
| `34:sp_plasma:*` | Sentinel: Plasma Storm | st +8, rec +82, blk -5 | timers |  |
| `36:sp_space:*` | Thanos: Gauntlet Space | st +12, rec -13, blk +128 | timers |  |
| `36:sp_soul:*` | Thanos: Soul Gem | rec +202, blk -77 | timers | The owner is not frozen by the shot's hit stop and the box shows one tick before the hit check sees it; both are applied to the first hit. The hyper makes more works; the measured block belongs to a hit 125 ticks after the measured hit tick. The effect run (entry 4.3c) gives the shot's last hit tick. (residual, `src/shl36_04.c:82,103,273,322,365`) |
| `37:sp_vulcan:*` | Jin: Blodia Vulcan | st +3, blk +91 | timers |  |

## proj-special (35)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `07:sp_barrage:LP` | Wolverine: Berserker Barrage (LP) | st +3, rec +3, blk +11 | timers |  |
| `07:sp_barrage:HP` | Wolverine: Berserker Barrage (HP) | st +5, rec +4, blk +13 | timers |  |
| `0c:sp_webthrow:LP` | Spider-Man: Web Throw (LP) | st -17, rec -88, blk +166 | timers |  |
| `0c:sp_webthrow:HP` | Spider-Man: Web Throw (HP) | st +4, rec -172 | timers |  |
| `0e:sp_rush:LK` | Venom: Venom Rush (LK) | st +8, rec +40, blk -28 | timers | The effect pls0e_01 counts timer0 = 8 before it spawns the hit shl0e_00, and rush_wait holds the fighter until lw->rush_st is -1; neither is modelled (entry 4.3c). (residual, `src/s_pl0e.c:1050-1068; src/pls0e_01.c:74,105-113`) |
| `0e:sp_webthrow:LP` | Venom: Web Throw (LP) | st -8, rec -62 | timers |  |
| `0e:sp_webthrow:HP` | Venom: Web Throw (HP) | rec -124 | timers |  |
| `11:sp_cerberus:*` | Jill: Cerberus Escape | rec +3, blk +26 | timers | cerberus_shot holds the fighter while the shot keeps lw->cerberus_shot_flag set; the model ends the fighter with its animation (entry 4.3c). (residual, `src/s_pl11.c:1183-1212`) |
| `11:sp_crow:*` | Jill: Crow Escape | rec +28 | timers | As Cerberus Escape: the shot type 1 keeps the fighter in its wait routine (entry 4.3c). (residual, `src/s_pl11.c:1305`) |
| `11:sp_grenade:LP` | Jill: Grenade Launcher (LP) | rec +7 | timers | grenade_wait holds the fighter until the grenade sets lw->grenade_end_flag (entry 4.3c). (residual, `src/s_pl11.c:1766,1782-1789`) |
| `11:sp_grenade:HP` | Jill: Grenade Launcher (HP) | rec +7 | timers | grenade_wait holds the fighter until the grenade sets lw->grenade_end_flag (entry 4.3c). (residual, `src/s_pl11.c:1766,1782-1789`) |
| `13:sp_rafale:*` | Ruby Heart: Rafale Cannon | st +1, rec -107, blk +170 | timers |  |
| `17:sp_viper:LP` | Cable: Viper Beam (LP) | st +2, rec +20, hit -12, blk -12 | timers | The owner is not frozen by the beam's hit stop, now applied; the init clears atck_flag, so no lag. The beam re-hits after an 8-tick countdown and lasts 14 ticks; the measured block is 8 ticks after the measured hit tick, one re-hit later. The hit column is a further 18 ticks apart, for a reason not known. (residual, `src/shl17_00.c:101,124-145,198; src/s_pl17.c:1764`) |
| `17:sp_viper:HP` | Cable: Viper Beam (HP) | st +2, rec +46, hit -14, blk -14 | timers | The owner is not frozen by the beam's hit stop, now applied; the init clears atck_flag, so no lag. The beam re-hits after an 8-tick countdown and lasts 40 ticks; the measured block is 32 ticks after the measured hit tick, four re-hits later. The hit column is a further 18 ticks apart, for a reason not known. (residual, `src/shl17_00.c:101,124-145,198; src/s_pl17.c:1764`) |
| `17:sp_crackdown:LK` | Cable: Crackdown (LK) | st +12, rec +21, blk -20 | timers |  |
| `17:sp_crackdown:HK` | Cable: Crackdown (HK) | st +12, rec +24, blk -25 | timers |  |
| `1c:sp_item:*` | Mega Man: Weapon Activation | st +16, rec -209, blk +222 | timers |  |
| `1f:sp_cheer:LP` | B.B. Hood: Cheer & Fire (LP) | st +6, rec +17 | timers |  |
| `1f:sp_cheer:HP` | B.B. Hood: Cheer & Fire (HP) | st +8, rec +20 | timers |  |
| `1f:sp_missile_j:LP` | B.B. Hood: Smile & Missile (LP) | st +5, hit +5, blk +5 | timers |  |
| `1f:sp_missile_j:HP` | B.B. Hood: Smile & Missile (HP) | st +5, blk +5 | timers |  |
| `2a:sp_dtyphoon:*` | Storm: Double Typhoon | st +29, rec -30, blk +32 | timers |  |
| `2c:sp_grav:*` | Magneto: Hyper Grav | st +15, rec -10, blk +12 | timers |  |
| `2d:sp_stare:LP` | Shuma-Gorath: Mystic Stare (LP) | rec +11, hit +13, blk +10 | timers |  |
| `2d:sp_stare:HP` | Shuma-Gorath: Mystic Stare (HP) | rec +11, hit +15, blk +13 | timers |  |
| `2f:sp_rapid:*` | Silver Samurai: Hyakuretsutou | st +4 | timers |  |
| `30:sp_coil:LP` | Omega Red: Carbonadium Coil (LP) | st +22 | timers | The row has no fighter state: coil_init plays coil_no_tbl[atck_level], a file-level table the catalog does not read, and the drain effect pls30_00 that the coil spawns sets no atck_flag, so the model's startup is that effect's first box. (residual, `src/s_pl30.c:1190,1199,1219-1226; src/pls30_00.c`) |
| `30:sp_coil:HP` | Omega Red: Carbonadium Coil (HP) | st +22 | timers | As 30:sp_coil:LP. (residual, `src/s_pl30.c:1190,1199,1219-1226; src/pls30_00.c`) |
| `30:sp_jcoil:LK` | Omega Red: Kuuchuu Carbonadium Coil (LK) | st +15 | air, timers | As 30:sp_coil:LP, for the air coil. (residual, `src/s_pl30.c:1431; src/pls30_00.c`) |
| `30:sp_jcoil:HK` | Omega Red: Kuuchuu Carbonadium Coil (HK) | st +15 | air, timers | As 30:sp_coil:LP, for the air coil. (residual, `src/s_pl30.c:1431; src/pls30_00.c`) |
| `37:sp_dynamite:LP` | Jin: Saotome Dynamite (LP) | rec +9, blk -3 | timers |  |
| `37:sp_dynamite:HP` | Jin: Saotome Dynamite (HP) | rec +9, blk -3 | timers |  |
| `39:sp_berserker:LP` | Wolverine (Bone): Berserker Barrage (LP) | st +3, rec +3, blk +11 | timers |  |
| `39:sp_berserker:HP` | Wolverine (Bone): Berserker Barrage (HP) | st +3, rec +6, blk +11 | timers |  |
| `3a:sp_engo:*` | Servbot: Engo Kougeki, punch | rec +59, blk -22 | timers | The owner is not frozen by the shot's hit stop, now applied. The file makes many works and re-arms hits; the measured block belongs to a hit 37 ticks after the measured hit tick, which one is not known. (residual, `src/shl3a_01.c:39-40,74-75,696,736,1175`) |

## open-hyper (20)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `00:sp_shin_shouryu:*` | Ryu: Shin Shoryuken | act +33 | timers |  |
| `02:sp_crossfire:*` | Guile: Crossfire Assault (air) | act -20 | air, timers |  |
| `04:sp_illusion:*` | Anakaris: Pharaoh Illusion | st -10 | timers |  |
| `05:sp_ragnarok:*` | Strider Hiryu: Ragnarok | act +6 | timers |  |
| `0b:sp_justice:*` | Captain America: Final Justice | act +4 | timers |  |
| `0d:sp_crush:*` | Hulk: Gamma Crush | act +30 | timers |  |
| `11:sp_hstars:*` | Jill: Hyper Charging Stars | act +29 | timers | The measurement is the whiff pass from the wide gap (note far_whiff), where no contact cuts the move; before, it was read from the contact pass. The move keeps its attack box for 33 ticks. The model counts the box rows of its animation (4) and reads no exit for the move. Closes with entry 4.3b (the exit of finding R6, Cause 3). (residual, `ports/port/training/training_measure.c:1463-1491`) |
| `13:sp_flammeile:*` | Ruby Heart: Flammeile | st -6, act +22 | timers |  |
| `14:sp_enou:*` | SonSon: En'Ou (giant monkey) | st +1, act +22 | timers |  |
| `1f:sp_memory:*` | B.B. Hood: Beautiful Memory | st -4, act +10 | timers |  |
| `21:sp_blitz:*` | Charlie: Crossfire Blitz | act -17 | timers | The measurement is the whiffed rush from the wide gap (note far_whiff); before, its active time was the cinematic of the hit (69). The rush has its box for 15 ticks and the model counts 32 box rows. The reason is not known. (residual, `ports/port/training/training_measure.c:1463-1491`) |
| `22:sp_midare:*` | Sakura: Midare Zakura | act +1 | timers |  |
| `22:sp_midare@dark:*` | Sakura: Dark Midare Zakura | act +1 | timers |  |
| `24:sp_shaft:*` | Cammy: Reverse Shaft Breaker | act +40 | timers |  |
| `26:sp_nightmare:*` | M. Bison: Knee Press Nightmare | st +7 | timers |  |
| `27:sp_shinryuu:*` | Ken: Shinryuuken | act -9 | timers |  |
| `2b:sp_clawx:*` | Sabretooth: Berserker Claw X | st -5 | timers |  |
| `2b:sp_weapon:*` | Sabretooth: Weapon X Rush | st -4, act +30 | timers | The measurement is the whiffed rush from the wide gap (note far_whiff); before, its active time was the cinematic of the hit (98). The rush has its box for 31 ticks from tick 35 and the model counts 1 box row from tick 39. The reason is not known. (residual, `ports/port/training/training_measure.c:1463-1491`) |
| `34:sp_hdrive:*` | Sentinel: Hard Drive | act +24 | air, timers |  |
| `37:sp_cyclone:*` | Jin: Saotome Cyclone | st -3, act +15 | timers |  |

## open-special (72)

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
| `0c:sp_swing:LK` | Spider-Man: Web Swing (LK) | act +14 |  | The measurement is the whiff pass from the wide gap (note far_whiff), where no contact cuts the move; before, it was read from the contact pass. The move keeps its attack box for 24 ticks. The model counts the box rows of its animation (10) and reads no exit for the move. Closes with entry 4.3b where a speed or a landing ends the move. (residual, `ports/port/training/training_measure.c:1463-1491`) |
| `0c:sp_swing:HK` | Spider-Man: Web Swing (HK) | act +16 |  | The measurement is the whiff pass from the wide gap (note far_whiff), where no contact cuts the move; before, it was read from the contact pass. The move keeps its attack box for 26 ticks. The model counts the box rows of its animation (10) and reads no exit for the move. Closes with entry 4.3b where a speed or a landing ends the move. (residual, `ports/port/training/training_measure.c:1463-1491`) |
| `0e:sp_fang:LP` | Venom: Venom Fang (LP) | act -26 | timers |  |
| `0e:sp_fang:HP` | Venom: Venom Fang (HP) | st +4, act -2 | timers |  |
| `10:sp_strike:*` | Tron Bonne: Bonne Strike | act -18 | timers |  |
| `11:sp_stars:LP` | Jill: Charging Stars (LP) | act +13 | timers |  |
| `11:sp_stars:HP` | Jill: Charging Stars (HP) | st +3, act +28 | timers | The measurement is the whiff pass from the wide gap (note far_whiff), where no contact cuts the move; before, it was read from the contact pass. The move keeps its attack box for 32 ticks. The model counts the box rows of its animation (4) and reads no exit for the move. Closes with entry 4.3b (the exit of finding R6, Cause 3). (residual, `ports/port/training/training_measure.c:1463-1491`) |
| `12:cmd_j_2hk` | Hayato: Jumping down + HK | act +4 | air |  |
| `13:sp_schwarz:LP` | Ruby Heart: Schwarzaile (LP) | act +26 | timers |  |
| `13:sp_schwarz:HP` | Ruby Heart: Schwarzaile (HP) | act +18 | timers |  |
| `14:sp_hisago:*` | SonSon: Kingin no Hisago | act +20 | timers |  |
| `16:sp_ricochet:LK` | Marrow: Ricochet Slash (LK) | st -1, act +17 | st-1, timers |  |
| `16:sp_ricochet:HK` | Marrow: Ricochet Slash (HK) | st +7 | timers |  |
| `16:sp_ride:*` | Marrow: Ride and Slash | st +12, act +11 |  |  |
| `17:sp_psimitar:LP` | Cable: Psimitar (LP) | act +6 | timers |  |
| `17:sp_psimitar:HP` | Cable: Psimitar (HP) | act +6 | timers |  |
| `1b:cmd_1_hk` | Chun-Li: Down-back + HK | st +1, act +6 |  |  |
| `1b:sp_hyakuretsu:LK` | Chun-Li: Hyakuretsukyaku (LK) | st -5 | timers |  |
| `1b:sp_hyakuretsu:HK` | Chun-Li: Hyakuretsukyaku (HK) | st -1 | st-1, timers |  |
| `1e:sp_kuujin:LK` | Akuma: Tenma Kuujinkyaku (LK) | act +5 | air, timers |  |
| `1e:sp_kuujin:HK` | Akuma: Tenma Kuujinkyaku (HK) | act +8 | air, timers |  |
| `20:sp_delta:LK` | Felicia: Delta Kick (LK) | st -4 |  |  |
| `20:sp_delta:HK` | Felicia: Delta Kick (HK) | st -4 |  |  |
| `20:sp_rolling:LP` | Felicia: Rolling Buckler (LP) | act +13 | timers | The measurement is the whiff pass from the wide gap (note far_whiff), where no contact cuts the move; before, it was read from the contact pass. The move keeps its attack box for 29 ticks. The model counts the box rows of its animation (16) and reads no exit for the move. Closes with entry 4.3b where a speed or a landing ends the move. (residual, `ports/port/training/training_measure.c:1463-1491`) |
| `22:sp_shouou:LP` | Sakura: Shououken (LP) | act -8 | timers |  |
| `22:sp_shouou@dark:LP` | Sakura: Dark Shououken (LP) | act +26 | timers | The measurement is the whiff pass from the wide gap (note far_whiff), where no contact cuts the move; before, it was read from the contact pass. The move keeps its attack box for 50 ticks. The model counts the box rows of its animation (24) and reads no exit for the move. Closes with entry 4.3b where a speed or a landing ends the move. (residual, `ports/port/training/training_measure.c:1463-1491`) |
| `24:sp_spike:LK` | Cammy: Cannon Spike (LK) | act +5 |  |  |
| `24:sp_spike:HK` | Cammy: Cannon Spike (HK) | act +19 |  |  |
| `24:sp_hooligan:LK` | Cammy: Hooligan Combination (LK) | st +22, act +3 |  |  |
| `24:sp_hooligan:HK` | Cammy: Hooligan Combination (HK) | st +13, act +2 |  |  |
| `24:sp_strike:LK` | Cammy: Cannon Strike (LK) | act +3 | air |  |
| `24:sp_drill:LK` | Cammy: Cannon Drill (LK) | act +4 | air |  |
| `24:sp_drill:HK` | Cammy: Cannon Drill (HK) | act +16 | air |  |
| `25:cmd_j_2hp` | Dhalsim: Jump HP, stick down | act +21 | air |  |
| `25:cmd_j_2lk` | Dhalsim: Jump LK, stick down | act +21 | air | The measurement is the whiff pass from the wide gap (note far_whiff), where no contact cuts the move; before, it was read from the contact pass. The move keeps its attack box for 37 ticks. The model counts the box rows of its animation (16) and reads no exit for the move. The jump attack stays active until Dhalsim lands (finding R6, Cause 2), which depends on the height of the start. (residual, `ports/port/training/training_measure.c:1463-1491`) |
| `25:cmd_j_2hk` | Dhalsim: Jump HK, stick down | act +4 | air |  |
| `26:sp_head:*` | M. Bison: Head Press | act +7 | timers |  |
| `26:sp_skull:*` | M. Bison: Somersault Skull Diver | st -4, act +10 |  |  |
| `28:sp_strike:*` | Gambit: Cajun Strike | st -14, act -1 | timers |  |
| `29:sp_press:LK` | Juggernaut: Juggernaut Body Press (LK) | act -72 |  |  |
| `29:sp_press:HK` | Juggernaut: Juggernaut Body Press (HK) | act -65 |  |  |
| `2b:sp_berserk:LP` | Sabretooth: Berserker Claw (LP) | act -10 | timers |  |
| `2b:sp_fang:*` | Sabretooth: Wild Fang | act +24 |  |  |
| `2c:norm_2hk` | Magneto: Crouch HK | act +23 |  |  |
| `2d:sp_smash:LK` | Shuma-Gorath: Mystic Smash (LK) | st -24, act +3 |  |  |
| `2d:sp_smash:HK` | Shuma-Gorath: Mystic Smash (HK) | st -8, act +5 |  |  |
| `32:sp_swing:LP` | Colossus: Giant Swing (LP) | act -20 | timers |  |
| `32:sp_swing:HP` | Colossus: Giant Swing (HP) | act -10 | timers |  |
| `37:norm_5hk` | Jin: Stand HK | act +12 |  |  |
| `37:norm_2hk` | Jin: Crouch HK | act +11 |  |  |
| `37:sp_typhoon:LP` | Jin: Saotome Typhoon (LP) | st -18, act +14 | timers |  |
| `37:sp_typhoon:HP` | Jin: Saotome Typhoon (HP) | st -14, act +38 | timers | The clock of the pass from the wide gap gives the active time contact used to cut (56, note far_clock). The model counts 18 box rows and does not follow the routine's timer; its startup (29 against 15) was in the report before. (residual, `ports/port/training/training_measure.c:1463-1491`) |
| `39:cmd_j_2hk` | Wolverine (Bone): Jump Down HK (high) | act +7 | air |  |
| `39:sp_tornado:LP` | Wolverine (Bone): Tornado Claw (LP) | act +12 | timers |  |
| `39:sp_tornado:HP` | Wolverine (Bone): Tornado Claw (HP) | act +14 | timers |  |

## startup (11)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `02:sp_jsmr:LK` | Guile: Somersault Kick (air) (LK) | st -1 | st-1, air, timers |  |
| `05:sp_jgram:LP` | Strider Hiryu: Air Gram (LP) | st +8 | air, timers |  |
| `05:sp_jgram:HP` | Strider Hiryu: Air Gram (HP) | st +8 | air, timers |  |
| `07:sp_slash:HP` | Wolverine: Berserker Slash (HP) | st -1, blk -16 | st-1, timers |  |
| `07:sp_barrage_x:*` | Wolverine: Berserker Barrage X | st +52 | timers |  |
| `0d:sp_quake:*` | Hulk: Gamma Quake | st -10, blk +66 | timers |  |
| `0f:sp_array:*` | Doctor Doom: Photon Array | st -1, blk -19 | st-1, timers | The run gives the beam its numbers (rec 21 equals m, st and act within one tick); the block advantage is the advantage half, which reads the model's one hit tick while the harness reports the block advantage of the whole beam pass. (residual, `src/s_pl0f.c:1588-1670`) |
| `12:cmd_6_hp` | Hayato: Forward + standing HP | st +1 |  |  |
| `12:sp_rasetsu:*` | Hayato: Rasetsu Zan | st -46, blk +1 | timers |  |
| `1e:sp_gou_shouryuu:*` | Akuma: Messatsu Gou Shouryuu | st -16, blk -25 |  |  |
| `39:sp_berserker_x:*` | Wolverine (Bone): Berserker Barrage X | st +52 | timers |  |

## recovery (43)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `00:cmd_6_hk` | Ryu: Jumping Kick | rec +10, hit -10, blk -10 |  |  |
| `00:sp_shouryu:LP` | Ryu: Shoryuken (LP) | rec +15, blk -15 |  |  |
| `00:sp_shouryu:HP` | Ryu: Shoryuken (HP) | rec +36, blk -36 |  |  |
| `00:sp_jtatsu:LK` | Ryu: Air Tatsumaki Senpuukyaku (LK) | rec +22 | air, timers |  |
| `00:sp_jtatsu:HK` | Ryu: Air Tatsumaki Senpuukyaku (HK) | rec -2 | air, timers |  |
| `02:cmd_4_lk` | Guile: Back Light Kick | rec +17, hit -17, blk -17 |  |  |
| `02:sp_strike:*` | Guile: Somersault Strike | rec +44, blk -70 | timers |  |
| `06:sp_gene:*` | Cyclops: Gene Splice | rec +21, blk -21 | timers | Gene Splice adds its speeds to the spd.x and acc.x the fighter brings into the move, which come from the walk during the command's input, so the end of the move depends on the situation. (situational, `src/s_pl06.c:1568-1598`) |
| `08:cmd_6_hk` | Psylocke: Forward HK (hop) | rec -2, hit +1, blk +1 |  |  |
| `08:sp_maelstrom:*` | Psylocke: Psy-Maelstrom | rec +57, blk -108 |  |  |
| `0b:sp_stars:LP` | Captain America: Stars & Stripes (LP) | rec +15, blk -15 |  |  |
| `0b:sp_stars:HP` | Captain America: Stars & Stripes (HP) | rec +31, blk -31 |  |  |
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
| `1c:sp_hyper_rock:*` | Mega Man: Hyper Mega Man | rec +132, blk -8 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the ground pose 22:1 is summed whole, and the routine leaves it sooner (entry 4.3, unit R4). (residual, `src/s_pl1c.c:3802,3824`) |
| `1d:sp_hyper_roll:*` | Roll: Hyper Roll | rec +129, blk -5 | timers | The ground row no longer sums the air start's animation, which covered a gap by accident: the ground pose 22:1 is summed whole, and the routine leaves it sooner (entry 4.3, unit R4). (residual, `src/s_pl1d.c:3704,3726`) |
| `1e:sp_shouryuu:LP` | Akuma: Gou Shouryuuken (LP) | rec +14, blk -14 |  |  |
| `1e:sp_shouryuu:HP` | Akuma: Gou Shouryuuken (HP) | rec +35, blk -32 |  |  |
| `1e:sp_jtatsumaki:LK` | Akuma: Tatsumaki Zankuukyaku in the air (LK) | rec +10 | air, timers |  |
| `1e:sp_jtatsumaki:HK` | Akuma: Tatsumaki Zankuukyaku in the air (HK) | rec -2 | air, timers |  |
| `1e:sp_gou_rasen:*` | Akuma: Messatsu Gou Rasen | rec +48, blk -102 | timers |  |
| `21:sp_justice:*` | Charlie: Somersault Justice | rec +44, blk -70 | timers |  |
| `22:sp_jshunpu:LK` | Sakura: Air Shunpukyaku (LK) | rec +6 | air, timers |  |
| `22:sp_jshunpu:HK` | Sakura: Air Shunpukyaku (HK) | rec +3 | air, timers |  |
| `27:sp_shouryuu:LP` | Ken: Shouryuuken (LP) | rec +11, blk -11 |  |  |
| `27:sp_shouryuu:HP` | Ken: Shouryuuken (HP) | rec +28, blk -26 |  |  |
| `27:sp_tatsumaki:LK` | Ken: Tatsumaki Senpuukyaku (LK) | rec +24, blk -44 | timers |  |
| `27:sp_tatsumaki:HK` | Ken: Tatsumaki Senpuukyaku (HK) | rec +36, blk -70 | timers |  |
| `27:sp_jtatsumaki:LK` | Ken: Tatsumaki Senpuukyaku in the air (LK) | rec +12 | air, timers |  |
| `27:sp_jtatsumaki:HK` | Ken: Tatsumaki Senpuukyaku in the air (HK) | rec -4 | air, timers |  |
| `38:norm_5hk` | Captain Commando: Stand HK | rec -52, blk +50 |  |  |
| `3a:sp_bull:LK` | Servbot: Bull Mover (LK) | rec +75, blk -115 | timers |  |
| `3a:sp_bull:HK` | Servbot: Bull Mover (HK) | rec +75, blk -99 | timers | The whiff pass from the wide gap gives the whiff's recovery (79, as the LK row). Before, the near pass hit with the body and the routine took its hit branch, which the stored row then described. The model computes 4. Closes with entry 4.3b (the roll ends on a speed sign). (residual, `src/s_pl3a.c:1619-1622; ports/port/training/training_measure.c:1463-1491`) |

## mixed (25)

| Row | Move | Deltas | Tags | Cause |
|-----|------|--------|------|-------|
| `02:sp_jsmr:HK` | Guile: Somersault Kick (air) (HK) | st -1, rec +2 | st-1, air, timers |  |
| `06:sp_rapid:*` | Cyclops: Rapid Punches | st -4, rec +1 | timers |  |
| `07:sp_slash:LP` | Wolverine: Berserker Slash (LP) | st -1, rec +16, blk -16 | st-1, timers |  |
| `08:sp_leap:*` | Psylocke: Leaping Slash (hidden) | st +1, rec +38, blk -47 |  |  |
| `0e:sp_bite:*` | Venom: Death Bite | st -24, rec +63, blk -39 | timers |  |
| `0f:sp_flame:*` | Doctor Doom: Sphere Flame | st -1, rec +56, blk -57 | st-1, timers |  |
| `12:sp_guren:LP` | Hayato: Guren (LP) | act +13, blk -11 | timers |  |
| `12:sp_guren:HP` | Hayato: Guren (HP) | act +29, rec +7, blk -34 | timers |  |
| `12:sp_engetsu:*` | Hayato: Engetsu | st -43, rec -6 |  |  |
| `12:sp_black:*` | Hayato: Black Hayato | st -14, rec +23, blk -22 | timers |  |
| `15:sp_kaze:LP` | Amingo: Kaze no Sakebi (LP) | st -1, rec +15, blk -15 | st-1, timers |  |
| `15:sp_kaze:HP` | Amingo: Kaze no Sakebi (HP) | st -2, rec +36, blk -36 | timers |  |
| `1b:sp_senen:LK` | Chun-Li: Sen'en Shuu (LK) | act +3, blk -3 | timers |  |
| `1b:sp_senen:HK` | Chun-Li: Sen'en Shuu (HK) | act +7, blk -5 | timers | The whiff pass from the wide gap gives 10 active ticks with 10 hits; the contact pass gave 10 with 4 hits, a form the report did not compare. The model counts 3 box rows. The reason is not known. (residual, `ports/port/training/training_measure.c:1463-1491`) |
| `1e:cmd_6_hk` | Akuma: Hop Kick | st -2, rec +5, hit -5, blk -5 |  |  |
| `23:sp_buraiken:*` | Dan: Hisshou Buraiken | st +7, rec +47, blk -67 |  |  |
| `28:sp_escape:*` | Gambit: Cajun Escape | st -13, rec +34 | timers |  |
| `2d:cmd_j_2hk` | Shuma-Gorath: Dive Kick | st +8, act -1, rec -15 | air |  |
| `2d:sp_chaos:*` | Shuma-Gorath: Chaos Dimension | act -7 | timers |  |
| `2f:sp_dash:*` | Silver Samurai: Running Hyakuretsutou | st +4, rec -46 |  | The run follows sp_dash_init to sp_dash_end: animation 11, then animation 64, then atck_end, 114 ticks. The measurement carries the note unblocked, and its active time of 3 does not fit the move's 24 active ticks: the job's input (6,6+LP) does not start the dash out of the Hyakuretsutou as the row does. The job is to be measured again. (residual, `src/s_pl2f.c:265-272,1319-1387; tools/movelist_measured.txt:1550; tools/movelist_measure_jobs.txt:1598`) |
| `30:sp_jdestroyer:*` | Omega Red: Omega Destroyer in the air | st +7, act +12 | air, timers |  |
| `37:sp_blodia:*` | Jin: Blodia Punch | st -16, rec +56, blk -37 | timers |  |
| `38:sp_storm:*` | Captain Commando: Captain Storm | st -5, act -2, blk -34 |  |  |
| `3a:sp_lunch:*` | Servbot: Lunch Rush | st -27, act -4, rec +241 | timers |  |
| `3a:sp_king:*` | Servbot: King Kobun | act -10, rec +201 | timers |  |
