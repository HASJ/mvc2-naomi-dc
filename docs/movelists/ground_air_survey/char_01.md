# Ground and air survey: 01 Zangief

Written by `move_editor_tests ground_air_survey` (see [README.md](README.md)).

## Entries with ground and air states

### Double Lariat [Zangief] (Specials, `sp_lariat`)

- Versions told apart by: the catalog's stances and the jump table `{ lariat_ground, lariat_air }`
- Ground only: `21:00` Double Lariat: start-up
- Air only: `21:01` Double Lariat: j start-up
- Ground strip now: `21:00` Double Lariat: start-up
- Air strip now: `21:01` Double Lariat: j start-up

### Quick Double Lariat [Zangief] (Specials, `sp_qlariat`)

- Versions told apart by: the catalog's stances and the jump table `{ qlariat_ground, qlariat_air }`
- Ground only: `21:02` Quick Double Lariat: start-up
- Air only: `21:03` Quick Double Lariat: j start-up
- Ground strip now: `21:02` Quick Double Lariat: start-up
- Air strip now: `21:03` Quick Double Lariat: j start-up

### Spinning Pile Driver (Specials, `sp_screw`)

- Versions told apart by: the catalog's stances and the jump table `{ screw_ground, screw_air }`
- Ground only: `15:08` Char_Catch #8 · pl01_catch_08; `15:09` Char_Catch #9 · pl01_catch_09; `15:10` Char_Catch #10 · pl01_catch_10; `15:11` Char_Catch #11 · pl01_catch_11; `15:13` Char_Catch #13 · pl01_catch_13
- Air only: `15:15` Char_Catch #15 · pl01_catch_15; `15:16` Char_Catch #16 · pl01_catch_16; `15:17` Char_Catch #17 · pl01_catch_17; `15:18` Char_Catch #18 · pl01_catch_18; `15:20` Char_Catch #20 · pl01_catch_20
- Both (in both strips): `15:12` Char_Catch #12 · pl01_catch_12; `15:14` Char_Catch #14 · pl01_catch_14; `15:33` Char_Catch #33 · pl01_catch_33; `15:34` Char_Catch #34 · pl01_catch_34
- Not placed by the code (in both strips): `15:00` Char_Catch #0 · pl01_catch_00
- The tree does not split this entry: its only air states are common states (groups below 21), which a ground move can end in.

## Air states the entry does not list

- Double Lariat [Mecha Zangief]: `21:01` is set by its air routines but not listed by the entry; the tree lists it in: Specials / Double Lariat [Zangief], Assists & tag / Assist alpha: Double Lariat (H)
- Quick Double Lariat [Mecha Zangief]: `21:03` is set by its air routines but not listed by the entry; the tree lists it in: Specials / Quick Double Lariat [Zangief]

## Air versions with an entry of their own

None.
