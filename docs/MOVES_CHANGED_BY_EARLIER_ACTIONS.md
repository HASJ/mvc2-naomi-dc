# Moves that change with earlier actions

Some moves, or the shots they spawn, read a value that the fighter's earlier actions in the round have changed: a counter of shots already out, a power taken from the opponent, an install that is still running. The move then does something different from what it does as the first action of a round.

The move editor's ordinary preview shows a move as the fighter's first action of a round, against a still opponent, so it shows only the round-start version of these moves (user ruling, 2026-12-03: round start is enough for now). The values and the game source that sets each are in `tools/c/lib/routine_run_round.c`. The preview also has no input after the move, so these values stay as they are while the move's shots go on after its end.

This file lists every such move found so far, so that the other versions can be added to the preview later. When a new one comes up, add a row.

## Shown in its round-start version

| Character | Move or shot | Value it reads | What changes the value | The preview shows |
|---|---|---|---|---|
| Morrigan (03) | Soul Fist, Diagonal Soul Fist and Soul Drain: the shot's end (`shl03_00_flag_free`, `src/shl03_00.c:83-86`) | `shot_gen` (`include/pl03_def.h:126`), which says whose `shot_flag` it is; one ground Soul Fist may be out at a time (`src/s_pl03.c:227,247,307`) | a dash cancel of a shot move counts it (`src/s_pl03.c:1848-1872`) | `shot_gen` 0: no shot was dash-cancelled before |
| Wolverine (07) | the shot of Berserker Barrage X (`shl07_00_init`, `src/shl07_00.c:64`) | `pl_w->type` | the special barrage (`src/s_pl07.c:1906-1924`); escape and win (`src/pl_act.c:531,545,1687`) | `type` 0 |
| Iceman (09) | `shl09_00_move` (`src/shl09_00.c:188`) | `pl_w->speed_up_flag`, made every frame from `speed_up_timer` and `speed_plus_timer` (`src/pl_main.c:285-288`) | a speed-up set in a character's own file (`src/s_pl07.c:2714-2715`, `src/s_pl0a.c:364`, `src/s_pl31.c:1539`, `src/s_pl39.c:2682`) | no speed-up |
| Rogue (0a) | `pls0a_02_move` (`src/pls0a_02.c:121`), and her main (`src/s_pl0a.c:344-400`) | `power_type`, `glow_timer` and the power timers `tlocal[11..19]` (`include/pl0a_def.h:35-58`) | the drains and the Dive Punch (`src/s_pl0a.c:1397-1452,2283-2310`), the catches that take a power (`:1432-1433,2041-2042`, `power_set` `:3410-3514`) | no power taken |
| Ruby Heart (13) | the Fantome effects (`src/shl13_00.c:790,863,2837`) | `mille_shot_flag` (`include/pl13_def.h:52`) | Mille Fantomes sets it (`src/shl13_00.c:632-646`) and clears it at its end (`:2628-2658`) | Fantome without Mille Fantomes running |
| Dhalsim (25) | `shl25_04_init` (`src/shl25_04.c:75,106`) | `flame_no` (`include/pl25_def.h:12`) | Yoga Inferno (`src/s_pl25.c:1849-1850`) | `flame_no` 0 |
| Spiral (31) | Dancing Sword and its assists (`shl31_00_out`, `src/shl31_00.c:144`; `shl31_00_follow`, `:176`); the move is refused with all six swords out (`src/s_pl31.c:144-145`) | `sword_flag[6]` (`include/pl31_def.h:44`) | the move sets a flag for each sword it makes (`src/s_pl31.c:1280,1999`); a sword clears its own when it is fired or she is hit (`src/shl31_00.c:150,184,207,214`) | no sword out before: six swords come out |
| Silver Samurai (2f) | every move the element changes: see "Silver Samurai's element" below | `elem` (`include/pl2f_def.h`) | a Toki hyper combo sets it (`src/s_pl2f.c:1680`); it returns to 0 when the element runs out (`src/s_pl2f.c:361,373-376`) | no element |
| Blackheart (35) | `shl35_04` (`src/shl35_04.c:1628,1887`) | `shot_no` (`include/pl35_def.h:54`), compared with the shot's own copy | `shot_init` of the heavy normals counts it (`src/s_pl35.c:1963-1967`) | the first shot of the round |
| every character | a shot that reads the fighter's `alpha` | `pl_w->alpha` | round start sets 1 (`src/pl_sub.c:213,311,401`) | the fighter fully opaque |

## Silver Samurai's element

`elem` is 0 with no element, 1 with lightning (Toki-Rai), 2 with ice (Toki-Hyo) and 3 with fire (Toki-En) (`raimei_tbl`, `src/s_pl2f.c:185`). It changes more than the attacks' properties: several moves play another animation or become another move. The preview shows all of them with no element.

| Move | What the element changes | Source |
|---|---|---|
| Shuriken (ground, air) | his own animation: `Char_Special` row 56 or 60 plus `elem` | `src/s_pl2f.c:904,931` |
| Shuriken's shot (`shl2f_00`) | not its animation (always 21:2), but its speed (lightning 1.5 times, fire divided by 0.75), its time out (ice 4 times), its number of hits and its attack number | `src/shl2f_00.c:88-112` |
| Hyakuretsutou | its animation, by element and strength (`rapid_char_tbl`), and its attack number | `src/s_pl2f.c:1070-1094,1108` |
| Running Hyakuretsutou (`sp_dash_move`) | its attack number | `src/s_pl2f.c:1368-1371` |
| Raimeiken (236+KK) | the move itself: Hyougaken with ice, Homuraken with fire | `src/s_pl2f.c:185-193,351` |
| Cho-Shuriken | in the air only with lightning | `src/s_pl2f.c:164-175` |
| Jumping normals | with lightning they use the super jump's table | `src/s_pl2f.c:442-457,480` |
| The launcher (`pl2f_upper`) | attack number 93 instead of 61 with fire | `src/s_pl2f.c:698-699` |

## The fighter's place in the team

These do not come from an earlier move but from a tag or an assist call. The ordinary preview shows the fighter on point and in the fight; an assist's preview does not use these values.

| Character | Move or shot | Value it reads | The preview shows |
|---|---|---|---|
| Rogue (0a) | `pls0a_02_move` (`src/pls0a_02.c:98`) | the owner's `be_flag` (`include/pl_work.h:39`) | 1, in the fight |
| Jill (11) | `shl11_01_a_move` (`src/shl11_01.c:164`) | `pl_w->team_no` (`include/pl_work.h:371`) | 0, on point |
| B.B. Hood (1f) | Apple for You's scrap (`shl1f_03_scrap_move`, `src/shl1f_03.c:298`) | `pl_w->team_no` | 0, on point |
| Strider (05) | Ouroboros (`shl05_00_move`, `src/shl05_00.c:128`) and Formation B (`shl05_02_4_wait`, `src/shl05_02.c:656`) | the owner's `disp_flag` (`include/pl_work.h:100`) | 1, in the fight |
| Jin (37) | Blodia Vulcan (`shl37_01_0_ride`, `src/shl37_01.c:246`) | `pl_w->disp_flag` | 1, in the fight |
| Cable (17) | Viper Beam as an assist (`shl17_00_curve`, `src/shl17_00.c:281`) | `beam_lv[0]`, the beam's level: on point `beam_lv_ck` raises and lowers it with the buttons (`src/s_pl17.c:1811-1826`); an assist's partner keeps its round-start 0 until it has acted on point (`src/pl_sub.c:168-181,408`) | level 0 |

## Not shown yet

The preview still loses these shots, because the value has no round-start rule yet.

| Character | Move or shot | Value it reads | What changes the value |
|---|---|---|---|
| Captain America (0b) | Shield Slash (LP), (HP) and as an assist (`shl0b_01_move`, `src/shl0b_01.c:118`); the move is refused while the shield is out (`src/s_pl0b.c:202`) and several normals change with it (`src/s_pl0b.c:329,336,360,367,379`) | `shield_st` (`include/pl0b_def.h:52`) | the shield sets it when it is thrown (`src/shl0b_00.c:1034`) and clears it when it comes back (`:292`) |
| Morrigan (03) | Soul Fist (H) as an assist (`shl03_00_flag_free`, `src/shl03_00.c:85`) | `shot_gen` | as on point; the round-start value is not given to an assist's partner yet |
| Strider (05) | Ouroboros (`shl05_00_circle`, `src/shl05_00.c:143`) and Formation B (`shl05_02_4_wait`, `src/shl05_02.c:660`) | the owner's `vital_new`, his life | the opponent's hits (`src/pl_dmg.c:443,1199,2227-2228,2252-2253`) |
| Charlie (21) | Moonsault Slash (LK), (HK): what he does after the move, which its shot reads (`shl21_00`, `src/shl21_00.c:192`) | `sjump_flag` and `fly_flag` at the move's end (`pl_jump_ret2`, `src/pl_act.c:102-103`) | the jump before this air special: a super jump sets `sjump_flag` (`pl_sjump_ret`, `src/pl_act.c:118`), and the move then ends in the super jump's fall instead of the jump's |
| Amingo (15) | Bite (H) as an assist (`shl15_00_ck`, `src/shl15_00.c:131`; `shl15_00_dm_main` `:209`; `shl15_00_head_move` `:283`) | `pl_w->team_no` | a tag or a change (`src/pl_team.c`); an assist's place is not the point's 0 and the preview does not hold it |

## Adding a move

1. Add a row to the table that fits: the character with its id, the move or shot with the routine and line that reads the value, the value, what changes it, and what the preview shows.
2. If the preview should show the round-start version, add the value to `rr_round_table` in `tools/c/lib/routine_run_round.c` with the game source that sets it at round start.
