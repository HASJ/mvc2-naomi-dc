# F1 menu and in-game training menu: inventory

Date: 2026-11-28. Read-only pass. This file is the only change. No build, test, game run or Python.

Citation markers:
- Plain `file:line`: checked by a read or grep in this pass.
- "(earlier read)": from the prior inventory pass, not re-checked here.
- "(not re-checked)": cited from grep output only, or not checked at all.

## 1. What the F1 menu is

- It is the SDL port's controls overlay, drawn over the running game. It is not a game-side menu.
- Opened by F1, ignoring key repeat: `ports/port/sdl/menu_sdl.c:1432` (`SDL_EVENT_KEY_DOWN`,
  `SDL_SCANCODE_F1`, `!e->key.repeat`).
- Opened also by the gamepad combo: `ports/port/sdl/menu_sdl.c:1437` (`input_menu_combo(pl)`).
  The combo is defined at `ports/port/sdl/input_sdl.c:389` and also called at `input_sdl.c:453`.
- Closed by F1 again: `menu_sdl.c:1463`. The page 0 hint reads "ESC/B DONE" (`menu_sdl.c:993`).
- Close calls `close_menu()` (`menu_sdl.c:997-1004`, earlier read), which calls `input_save()` for both
  players, so button bindings are saved on close (earlier read).
- Key routing: `menu_event` is at `menu_sdl.c:1429` (earlier read). `main_sdl.c:1518` and `1521` route
  keys to it, and `menu_active` gates the main loop at `main_sdl.c:1546-1549` (earlier read).
- Drawn by `menu_draw` (`menu_sdl.c:888-995`, earlier read), called from `main_sdl.c:1001` (earlier read).
- Pages (earlier read):
  - 0: controls and settings, `menu_sdl.c:950-995`.
  - 1: extra buttons, `menu_sdl.c:925-948`.
  - 2: training displays, `menu_sdl.c:900-924`.
  - 3: training dummy, `menu_sdl.c:896-899`. Its draw function is `draw_dummy_page` at `menu_sdl.c:727`.
- Row enum: `menu_sdl.c:389-405` (`ROW_EXTRAS = ACTIONS` at `:390`, `ROW_DUMMY` at `:392`,
  `ROW_DEFAULTS` at `:402`, `ROW_DONE` at `:403`). Action labels: `menu_sdl.c:383-387` (earlier read).
  `ACTIONS = 14` is in `ports/port/sdl/input_sdl.h:13` (earlier read).
- Config: `config_get` at `ports/port/sdl/start.c:308` and `config_set` at `start.c:319` (earlier read).
  Writing the file at once on each change is not confirmed in this pass (not re-checked).
- Picture values reach the renderer through `view_settings()` (`ports/port/sdl/main_sdl.c:381-420`,
  earlier read). Its `cfg_or_env` reads (`main_sdl.c:392-394`, earlier read) let `MVC2_*` env vars
  override `mvc2.cfg`.
- Platforms and builds:
  - SDL port only. GPU-only code is gated by `#ifdef MVC2_SDL3` at `menu_sdl.c:516`, `536`, `543`,
    `566`, `608` (grep, this pass).
  - A non-SDL3 build sets `renderer_note = "THE SDL3 BUILD'S"` at `menu_sdl.c:572` (grep, this pass).
  - GPU-only rows show "(GPU ONLY)" in soft mode (`menu_sdl.c:619-636`, earlier read).
  - Dreamcast: no F1-style overlay found by search. The DC training menu is the in-game one (section 3).
  - CTR and PSP: no F1-style overlay found by search. A grep for `F1|pillars|texel_grid` matched
    `ports/port/ctr/ctr_render.c` and `ctr_code.c` (not read).
- Counts:
  - 23 valued options: 9 on page 0, 5 on page 2 (four flags plus MOVELIST), 9 on dummy sub-page A.
  - Rows without a value: 14 button bindings (`ACTIONS`), 7 extra-button slots, and 21 non-BACK rows on
    dummy sub-pages B and C (10 on B, 11 on C). Each sub-page also has a BACK row.

## 2. Each F1 option

Values are listed in the order the code uses. Saved means it is written to `mvc2.cfg` (or the
training dummy settings file) when it changes.

### 2a. Page 0: settings (`menu_sdl.c:950-995`)

- RENDERER (values: GPU, SOFT; `menu_sdl.c:569`, earlier read)
  - Set: `config_set("renderer", ...)` at `menu_sdl.c:569` through `change_renderer` (`menu_sdl.c:565-574`).
  - Read: `cfg_or_env("MVC2_RENDERER", "renderer")` at `ports/port/sdl/main_sdl.c:898` (earlier read).
  - Saved: yes.
- PICTURE (earlier read)
  - Values: GPU has 9 presets, default "auto" (`menu_sdl.c:477-481`). SOFT has exact, fast, fast+half
    (`menu_sdl.c:467`).
  - Set: GPU writes `resolution` and `aa` (`menu_sdl.c:547-548`). SOFT writes `render` (`menu_sdl.c:559`)
    and calls `rd_quality` (`menu_sdl.c:560`).
  - Read: `rd_quality` at `main_sdl.c:779` and `1223` (earlier read). GPU values go through `view_settings`.
  - Saved: yes.
- SPRITES (values: sharp, texel, texel own grids, smooth, pixel, arcade; `menu_sdl.c:497`, grep this pass)
  - Set: `sprites` and `texel_grid` at `menu_sdl.c:514-515` (earlier read).
  - Read: `view_settings` (`main_sdl.c:402`, `404`). GPU only: `menu_sdl.c:619`.
  - Saved: yes.
- HUD (values: arcade, smooth, sharp; `menu_sdl.c:521`, grep this pass)
  - Set: `config_set("hud", ...)` at `menu_sdl.c:535`.
  - Read: `view_settings` (`main_sdl.c:403`). GPU only: `menu_sdl.c:621`.
  - Saved: yes.
- ASPECT (values: 4:3, 16:9; `menu_sdl.c:576`)
  - Set: `cycle_mode` (`menu_sdl.c:605-611`), called at `menu_sdl.c:1273` (earlier read).
  - Read: `view_settings` (`main_sdl.c:405`). GPU only: `menu_sdl.c:624`.
  - Saved: yes.
- TEX FILTER (values: off, bilinear, cubic, xbr, nnedi3, artcnn; `menu_sdl.c:579`)
  - Set: `menu_sdl.c:1275`. Read: `view_settings` (`main_sdl.c:406`). GPU only: `menu_sdl.c:627`.
  - Saved: yes.
- FILTER TARGET (values: all, sprites, 3d; `menu_sdl.c:582`)
  - Set: `menu_sdl.c:1277`. Read: `view_settings` (`main_sdl.c:407`). GPU only: `menu_sdl.c:630`.
  - Saved: yes.
- FILTER SCALE (values: 2, 4, shown as "2x" and "4x"; `menu_sdl.c:585`)
  - Set: `menu_sdl.c:1279`. Read: `view_settings` (`main_sdl.c:408`). GPU only: `menu_sdl.c:632-633`.
  - Saved: yes.
- 3D ANISO (values: on, off; `menu_sdl.c:588`)
  - Set: `menu_sdl.c:1281`. Read: `view_settings` (`main_sdl.c:409`). GPU only: `menu_sdl.c:635-636`.
  - Saved: yes.
- Keys for these rows are also listed in `docs/graphics-test-results.md:117-122` (earlier read, in part).
- Sprite name order differs by table. `sprite_names` in `main_sdl.c:386` is arcade, sharp, pixel, smooth,
  texel. `sprite_modes` in `menu_sdl.c:497` is sharp, texel, texel own grids, smooth, pixel, arcade. Both
  are looked up by string, so the order does not matter (grep this pass).

Input on page 0 (`act()`, `menu_sdl.c:1266-1317`, earlier read unless marked):
- Left, right and enter on the value rows: `menu_sdl.c:1268-1283` (earlier read).
- PICTURE: left and right at `menu_sdl.c:1266-1267`, enter at `1283-1284` (earlier read).
- EXTRA BUTTONS: `ROW_EXTRAS` at `menu_sdl.c:1290` (grep this pass).
- TRAINING DISPLAYS: `1293-1296` (earlier read). TRAINING DUMMY: `ROW_DUMMY` at `menu_sdl.c:1298` (grep).
- DONE: `ROW_DONE` at `menu_sdl.c:1303` (grep). SET TO DEFAULT: `ROW_DEFAULTS` at `menu_sdl.c:1305` (grep).
  The reset calls themselves were not re-read.
- Bindings (14 action rows): enter starts waiting at `menu_sdl.c:1312-1313` (earlier read).
  Reset at `menu_sdl.c:1314-1315` (earlier read).
- Binding storage: `ports/port/sdl/input_sdl.h:29` (earlier read).

### 2b. Page 1: extra buttons (`menu_sdl.c:925-948`)

- 7 slots, in the order L1, R1, L2, R2, L3, R3, SELECT. Labels are in `ports/port/sdl/input_extra.h:27-28`
  (earlier read). The action table is `extra_actions[XA_COUNT]` (`input_extra.h:26`, `input_extra.c:11`).
- Set: enter starts waiting at `menu_sdl.c:1312-1313`, storing into `extra_action[player][a]` and
  `extra_bindings`. Applied through `extra_apply` (`input_extra.h:32`).
- Read: `menu_sdl.c:929-942` (earlier read).
- Saved: on close, through `input_save` (`menu_sdl.c:997-1004`, `ports/port/sdl/input_sdl.c:284-323`).
- Rows after the slots: SET TO DEFAULT (`EXTRA_ROW_DEFAULTS` at `menu_sdl.c:1251`, grep) and BACK
  (`EXTRA_ROW_BACK` at `menu_sdl.c:1248`, grep).

### 2c. Page 2: training displays (`menu_sdl.c:900-924`)

- Enum `DISP_ROW_*` at `menu_sdl.c:446-455` (grep): BOXES, METER, INPUTS, READOUTS, MOVELIST, DEFAULTS,
  BACK. That is 5 valued rows and 2 action rows.
- Keys and labels: `ports/port/training/training_displays.c:40-44` (keys) and `:47-51` (labels), earlier read.
- Set: `training_displays_set` at `training_displays.c:114-121` (earlier read). Persist flag at
  `training_displays.c:92-93` (earlier read). The file write is at `training_displays.c:120-121` when persist
  is on (earlier read).
- Rows:
  - HITBOXES: `< ON >` / `< OFF >`. Key `tr_disp_boxes`. Hint "F12 / CTRL+1" at `menu_sdl.c:901-902`.
    Saved if persist is on.
  - FRAME METER: `< ON >` / `< OFF >`. Key `tr_disp_meter`. Hint "CTRL+2". Saved if persist is on.
  - INPUT DISPLAY: `< ON >` / `< OFF >`. Key `tr_disp_inputs`. Hint "CTRL+3". Saved if persist is on.
  - COMBAT READOUTS: `< ON >` / `< OFF >`. Key `tr_disp_readouts`. Hint "CTRL+4". Saved if persist is on.
  - MOVELIST: `< ON >` / `< OFF >`, read from `training_movelist_is_open()` (`menu_sdl.c:916`, earlier read).
    The hint is "CTRL+5 / CTRL+M" (`menu_sdl.c:917`). Its set path and save behaviour were not read.
- Read on page: `training_displays_get` at `menu_sdl.c:908` and `909` (earlier read).
- Who calls `training_displays_set_persist` was not searched.
- SET TO DEFAULT: `DISP_ROW_DEFAULTS` at `menu_sdl.c:1230` (grep). BACK: `DISP_ROW_BACK` at `menu_sdl.c:1235` (grep).

### 2d. Page 3: training dummy (`menu_sdl.c:896-899`, sub-pages A, B, C)

Sub-page A (`DUMMY_A_*` enum at `menu_sdl.c:415-419`, grep): 9 options, then DEFAULTS and BACK.
- Option rows are `DUMMY_A_OPT0 + i` (`menu_sdl.c:1055-1056`, grep). DEFAULTS at `menu_sdl.c:1064`, BACK at
  `menu_sdl.c:1070` (grep). Each option is written at once: `config_set(td_cfg_keys[opt], ...)` at
  `training_dummy.c:288` (earlier read).

1. GUARD: OFF, STAND, CROUCH, AUTO, AFTER HIT STAND, AFTER HIT CROUCH. Key `td_guard`.
   Labels: `training_dummy.c:121-126` (earlier read).
2. PUSHBLOCK: OFF, INSTANT, LATE, RANDOM. Key `td_pushblock`. Labels: `training_dummy.c:128-133`.
3. AIR TECH: OFF, FORWARD, BACK, RANDOM. Key `td_air_tech`. Labels: `training_dummy.c:135-140`.
4. GROUND TECH: OFF, ROLL, RANDOM. Key `td_ground_tech`. Labels: `training_dummy.c:142-147`.
5. INCOMING: OFF, BLOCK, ROLL, ATTACK. Key `td_incoming`. Labels: `training_dummy.c:149-154`.
6. VAR COUNTER: OFF, A1, A2, RANDOM. Key `td_vcounter`. Labels: `training_dummy.c:156-161`.
7. ASSIST CALL: OFF, A1, A2, RANDOM. Key `td_assist_slot`. Label table is in `training_dummy.c:163-175`
   (earlier read, not re-checked line by line).
8. ASSIST TYPE: DEFAULT, ALPHA, BETA, GAMMA. Key `td_assist_type`. Same label range.
9. ASSIST TRIG: key `td_assist_trig`. Its values were not read.

- Config keys: `training_dummy.c:97-106`. Option names: `training_dummy.c:109-119`. Both earlier read.
- Accessors into `tdummy_cfg`: `training_dummy.c:214-222` (earlier read).
- Enum: `ports/port/training/training_dummy.h:86-95` (earlier read). `TDUMMY_OPT_COUNT` is 9.
- Whether the scripted dummy reads these values is not read.

Sub-page B (`DUMMY_B_*` enum at `menu_sdl.c:422-436`, grep): SLOT, REC, PLAY, CLEAR, MODE, TIMING, TRIGGER,
WEIGHT, EXPORT, IMPORT (10 action rows), then BACK (`DUMMY_B_BACK`, `menu_sdl.c:434`).
Sub-page C (`DUMMY_C_*` enum at `menu_sdl.c:438-444`, grep): SIDE, then 11 character slots CS0 to CS10
(the 11th, Morrigan's Mirror Image, added after this inventory), then BACK (`DUMMY_C_BACK = DUMMY_C_CS0 + 11`,
`menu_sdl.c:442`). That is 12 non-BACK rows.
- BACK on B: `menu_sdl.c:1155`. BACK on C: `menu_sdl.c:1204`. Character slot range check: `menu_sdl.c:1167` (grep).
- Values, labels and save paths for B and C were not read (`draw_dummy_page` at `menu_sdl.c:727`).

## 3. The in-game training menu (training mode, pad)

Cites in this section are from the earlier read. They were not re-read in this pass, except where marked.

Entry and dispatch:
- `training_menu( PAUSE_WORK *w, TRAINING_WORK *tw )` at `src/pl_sw.c:1401-1418`. It dispatches on
  `tw->page` through `training_menu_jmp[]` (`pl_sw.c:1403-1409`, call at `pl_sw.c:1416`).
- It is called from the pause code at `pl_sw.c:1449`.
- It sets `Sys->join_flag = 1` and `w->config_flag = 1`, and picks `side` (`pl_sw.c:1412-1415`).
  It ends with `SysTransSet( training_exit )` (`pl_sw.c:1417`).
- Pause entries into training: `pl_sw.c:1439` (`menu_disp = 1`) and `pl_sw.c:1444` (`menu_disp = 2`),
  inside the pause code at `pl_sw.c:1430-1446`.
- Rule copies: `training_rule_set` at `pl_sw.c:883-896`, `training_rule_set_host` at `pl_sw.c:962-964`,
  `training_init` at `pl_sw.c:901`.
- State struct: `training_work` at `src/work.c:22` (`TRAINING_WORK`). Fields used by the menu: `page`,
  `cursor`, `cursor2`, `cursor3`, `menu_disp`, `step[2]`, `dummy_mode`, `side`, `stance`, `dummy_guard`,
  `dummy_air_recover`, `dummy_change`, `auto_gauge`, `delay_hyper_free`, `damage_disp`, `renda_level`,
  `damage_level`, `game_speed`.

Shared input, per page:
- Up and down: `( sw_work[side].on | sw_work[side].rep ) & KEY_UP` / `KEY_DOWN`, for example
  `pl_sw.c:1019-1020`. The cursor wraps with `% n`.
- Confirm: `sw_work[side].on & decide_sw_get( side )` at `pl_sw.c:1023`. `decide_sw_get` is at
  `src/dc/system.c:1179`.
- Back: `sw_work[side].on & KEY_HK` at `pl_sw.c:1028`. `KEY_HK` is `include/key.h:20` (grep this pass).
  `KEY_UP` and `KEY_DOWN` are `include/key.h:8-9` (grep this pass).
- Left and right: `KEY_LEFT` and `KEY_RIGHT` with `rep` at `pl_sw.c:1247-1248` and `1391-1392`.
- Each value change calls `na_req` for a sound (`pl_sw.c:1022`, `1250`, `1394`).

Page 0: `training_menu_0` (`pl_sw.c:1005-1077`), 5 entries (`cursor % 5`, `pl_sw.c:1021`)
- 0: resume. `menu_disp = 0`, `training_rule_set`, `vs_sys_work.game_stop = pause_work.stop_keep`
  (`pl_sw.c:1038-1042`).
- 1: "who plays dummy" sub-page. `menu_disp = 3`, `page = cursor`, `pause_sub_win_set`,
  `pause_sub_cursor_set` (`pl_sw.c:1044-1050`).
- 2: game settings. `pause_cfg_set()`, `menu_disp = 3`, `page = cursor` (`pl_sw.c:1052-1057`).
- 3: restart the training session. `play_side = 0`, `new_side = join_side = entry_side`,
  `training_restart()` (`pl_sw.c:1058-1064`).
- 4: quit training yes or no. `page = 3`, `cursor2 = 1`, `menu_disp = 5`, `pause_yn_win_set`
  (`pl_sw.c:1065-1071`).
- Back key: `menu_disp = 0`, rule set, no page change (`pl_sw.c:1028-1032`).

Page 1: `training_menu_1` (`pl_sw.c:1082-1168`), 4 entries (`cursor2`, `pl_sw.c:1098`)
- 0: if `dummy_mode` is set, turn it off and restart with the side assigned (`pl_sw.c:1116-1127`).
  Otherwise open sub-page 4 "dummy behaviour": `menu_disp = 4`, `page = 4`, `pause_opt_set`
  (`pl_sw.c:1128-1131`).
- 1: `dummy_mode = 1`, `side = -1`, reset stance, guard, air recover and change, restart
  (`pl_sw.c:1135-1145`).
- 2: `dummy_mode = 2`, `side = 0`, `entry_side = 3`, restart (`pl_sw.c:1148-1158`).
- 3: back to page 0, `menu_disp = 1` (`pl_sw.c:1160-1163`).
- Back key goes to step 3 (`pl_sw.c:1105-1109`).

Page 2: `training_menu_2` (`pl_sw.c:1173-1261`), 8 rows (`cursor2`, `pl_sw.c:1191`)
- Row 0, auto gauge: 2 states, field `auto_gauge`, `pl_sw.c:1200-1203`.
- Row 1, delayed hyper free: 2 states, field `delay_hyper_free`, `pl_sw.c:1204-1207`.
- Row 2, damage display: 2 states, field `damage_disp`, `pl_sw.c:1208-1211`.
- Row 3, mash (renda) level: 8 states, field `renda_level`, `pl_sw.c:1212-1215`.
- Row 4, damage level: 4 states, field `damage_level`, `pl_sw.c:1216-1219`.
- Row 5, game speed: 3 states, field `game_speed`, `pl_sw.c:1220-1223`.
- Row 6, reset: sets renda 1, damage 1, speed 1, auto gauge 0, damage display 0, delay 0
  (`pl_sw.c:1224-1235`).
- Row 7, back: `page = 0`, `menu_disp = 1` (`pl_sw.c:1236-1243`, `1253-1258`).
- Left and right change with `% max` (`pl_sw.c:1245-1251`). Back key goes to fade (`pl_sw.c:1193-1197`).
- What each state number means (for example, 0 = off) is not decoded here. The sprite data is needed.

Page 3: `training_menu_3` (`pl_sw.c:1266-1310`), quit confirmation, 2 entries (`cursor2`, `pl_sw.c:1282`)
- Entry 0, YES: `Sys->quit_flag = 1`, `soft_reset( 0 )`, `ended_mode = home_mode` (`pl_sw.c:1297-1301`).
- Entry 1, NO, or the Back key: `page = 0`, `menu_disp = 1` (`pl_sw.c:1302-1305`). Back key sets step 1
  (`pl_sw.c:1289-1293`).
- Which sprite is YES and which is NO is not decoded.

Page 4: `training_menu_4` (`pl_sw.c:1315-1396`), dummy behaviour, 6 rows (`cursor3`, `pl_sw.c:1333`)
- Row 0, stance: 4 states, field `stance`, `pl_sw.c:1343-1345`.
- Row 1, guard: 3 states, field `dummy_guard`, `pl_sw.c:1347-1349`.
- Row 2, air recover: 2 states, field `dummy_air_recover`, `pl_sw.c:1351-1353`.
- Row 3, dummy change: 2 states, field `dummy_change`, `pl_sw.c:1355-1357`.
- Row 4, reset: zeroes the four fields above (`pl_sw.c:1359-1366`).
- Row 5, back: `menu_disp = 3`, `page = 1`, `pause_sub_win_set` (`pl_sw.c:1368-1386`).
- Back key at `pl_sw.c:1335-1340`. Left and right wrap at `pl_sw.c:1389-1395`.

Drawing:
- Sprite objects, not a font: `pause_win.c:22-27` (`pause_win_part`), `pause_win.c:74` (obj[8]),
  `pause_opt.c:86-336` (obj[35..49] for sub-pages and settings), `pause_yn.c` (menu_disp 5), `pause_bg.c`,
  `pause_cfg.c:24` (label model), `pause_cfg.c:287-332` (value sprites).
- How each `obj_stg->obj[n]` maps to a label or value was not decoded.

## 4. F1 option to in-game entry

Update of 2026-12-02 (task 5ew): on the PC port every page 2 and page 3 row below now has an in-game row. Right on
the training menu's first page opens `training_menu_5` (`src/pl_sw.c`, `#ifdef HOST_PORT`, `menu_disp` 6), with four
tabs (`TRAINING DISPLAYS`, `DUMMY: SCRIPTED`, `DUMMY: RECORDINGS`, `DUMMY: CHARACTERS`) that act through F1's own row
code (`displays_row_act`, `dummy_row_act` in `ports/port/sdl/menu_sdl.c`) over ABI 7's `menu_page` /
`menu_page_set` (`src/dc/training_api.c`). Two things are left to F1: its reset key (Delete, "SET TO DEFAULT") has no in-game key, and the REC and PLAY rows
cannot start a recording or a playback from the in-game page, because they need a live fight and the pause holds it. Pages
0 and 1 (graphics settings, bindings, extra buttons) stay F1 only. The lists below are the state before that change.

Valued F1 options (23):
- RENDERER, PICTURE, SPRITES, HUD, ASPECT, TEX FILTER, FILTER TARGET, FILTER SCALE, 3D ANISO
  (9, page 0): none. These are PC graphics settings with no in-game entry. Source: `menu_sdl.c:950-995`.
- HITBOXES, FRAME METER, INPUT DISPLAY, COMBAT READOUTS (4, page 2): none in `pl_sw.c:1005-1396`.
  Source: `training_displays.c:47-51`. The src/dc pause files were not searched for these.
- MOVELIST (1, page 2): none. Source: `menu_sdl.c:913-918`.
- GUARD (page 3, sub-page A): partial. Same name as `dummy_guard` (3 states, `pl_sw.c:1347-1349`), but the
  F1 option has 6 states (`training_dummy.c:121-126`).
- AIR TECH (page 3, sub-page A): partial. Name matches `dummy_air_recover` (2 states, `pl_sw.c:1351-1353`).
  Whether the meanings match was not verified.
- PUSHBLOCK, GROUND TECH, INCOMING, VAR COUNTER, ASSIST CALL, ASSIST TYPE, ASSIST TRIG (7, page 3): none.
  Source: `training_dummy.c:121-175`.

Non-valued F1 rows:
- Dummy sub-page B (10 action rows plus BACK): none. Source: `menu_sdl.c:422-436`.
- Dummy sub-page C (SIDE plus 10 character slots, plus BACK): none. Source: `menu_sdl.c:438-444`.
- Extra buttons (7 slots): none. Source: `menu_sdl.c:925-948`.
- Button bindings (14 action rows): none in the training menu. Source: `menu_sdl.c:950-991`. The docs say the
  pause menu's text button config is the easier place to change bindings (`docs/Ultimate Marvel vs Super
  Capcom 2.md:356`, grep this pass). Not checked in code.
- SET TO DEFAULT (the reset rows on each page): partial. Only the in-game settings have a reset
  (`pl_sw.c:1224-1235`, `1359-1366`).

Totals:
- Of the 23 valued options, 21 have no in-game counterpart and 2 are partial (GUARD, AIR TECH).
- Rows with no in-game counterpart: 21 valued options, 21 sub-page B and C action rows (non-BACK), 14 bindings and
  7 extra-button slots, which is 63 rows. The 2 partial rows and the BACK and DEFAULTS rows are not counted.

Docs describing the in-game list: `docs/Ultimate Marvel vs Super Capcom 2.md:162` (not re-checked this
pass; the earlier pass counted 11 native options there).

## 5. Docs that describe either menu or plans for it

Each entry gives the path, a one-line summary, and any quoted line. Quotes are verbatim.

- `docs/superpowers/specs/2026-11-19-v0.6-training-mode-design.md`
  - Summary: v0.6 training mode design. It puts the native training menu out of v0.6 scope.
  - Line 112: "The native training menu and game-graphics UI. v1.0 replaces the whole UI; v0.6 uses the port overlay."
  - Line 140: "F1: settings menu. F3: timings. F4: netplay. F8: replay HUD. F9: switch arcade/DC. F10: scaling."
  - Line 250: "The options, the button config and the training menu's settings are carried through each session's"
- `docs/superpowers/specs/2026-11-21-v0.6-displays-handoff.md`
  - Summary: displays handoff, with planned hotkeys.
  - Line 84: "Document Part 3 displays, hotkeys (`F12`, `Ctrl+1..4`, `F1 -> TRAINING DISPLAYS >`), ..."
- `docs/superpowers/specs/2026-11-21-v0.6-part4-dummy-handoff.md`
  - Summary: dummy handoff, with keys already taken.
  - Line 72: "...without breaking native training menu options when the scripted dummy is off."
  - Line 78: "dummy settings overlay / `F1` menu page."
- `docs/superpowers/plans/2026-11-21-v0.6-dummy.md`
  - Summary: adds TRAINING DUMMY to F1 with 3 sub-pages.
  - Line 26: "Adds `TRAINING DUMMY >` (`page == 3`) to the `F1` menu with 3 sub-pages (`SCRIPTED (1/3)`, ...)".
- `docs/superpowers/plans/2026-11-21-v0.6-displays.md`
  - Summary: displays plan, with a `TRAINING DISPLAYS >` page reached through F1 (line 30, grep this pass).
- `docs/superpowers/plans/2026-11-22-v0.6-movelists.md`
  - Summary: movelist overlay, plus a MOVELIST toggle on the F1 page 2.
  - Line 63: "Task 3 ... In-Training Movelist Overlay, Hotkeys, `F1` Menu & `--movelist-check`".
  - Line 78: "add `MOVELIST` toggle to `page == 2` `TRAINING DISPLAYS`".
- `docs/superpowers/plans/2026-11-19-v0.6-training-foundation-retry.md`
  - Summary: native pause menu kept.
  - Line 55: "the native pause menu, versus, netplay and replays. Tested in Task 4 (`keys_inert`)."
- `docs/superpowers/plans/2026-11-20-v0.6-session-recording.md`
  - Summary: settings carry rule.
  - Line 377: "Settings carry. A canonical boot resets the options, the button config and the training menu."
- `docs/graphics-test-results.md`
  - Summary: F1 rows and their `mvc2.cfg` keys, lines 113-122 (earlier read, in part).
- `docs/HOW_THE_GAME_WORKS.md`
  - Summary: training is a fight with the pause menu over it; since task 5ew it also names the port's page of F1's
    training options (`training_menu_5`) and the closing table's training row lists its files.
  - Line 1120: "Training runs an ordinary fight with a pause menu over it (`pause_*.c`) and the settings in".
- `docs/Ultimate Marvel vs Super Capcom 2.md`
  - Summary: feature checklist. Line 220: "`F1 -> TRAINING DUMMY >`". Line 255: "`F1 -> TRAINING DISPLAYS >` -> `MOVELIST`".
  - Line 356: "The option screen's button page is a 3D pad model; the pause menu's text button config is the easier place".
  - Line 162 (native training options list): not re-checked this pass.
- `ports/README.md`
  - Summary: port docs for F1 and settings carry.
  - Line 201: "the button config, and the training menu's settings, are carried through each session's canonical boot".
  - Line 321: "| F1, or Back + right shoulder | the controls screen, over the paused game |".
  - Line 346: Escape closes the menu and switches the renderer and picture quality (earlier, not re-checked).
  - Line 364: "## Movelists (Ctrl+5 / Ctrl+M, or `F1 -> TRAINING DISPLAYS >` -> `MOVELIST`)".
  - Since task 5ew a paragraph after the controls screen's describes the game's in-game page of the same options.
- `ports/port/dist/PLAYING.md`
  - Summary: player doc for F1; since task 5ew it also says how to reach the same options from the game's pause
    menu (Right on `TRAINING MENU`).
  - Line 35: "- F1: the controls screen (or Back with the right shoulder held)."
  - Line 42: hitbox hotkeys "also under F1 -> `TRAINING DISPLAYS >`".
  - Line 73: "F1 sets these too."
  - Line 98: "## Training Dummy (`F1 -> TRAINING DUMMY >`)".
- `ports/SPRITES.md`
  - Summary: F1 menu rows for sprite settings.
  - Line 66: texel_grid "(F1: \"texel, own grids\")".
  - Line 61: "In `mvc2.cfg`, or F1's menu (SPRITES, HUD and PICTURE):" (not re-checked this pass).
- `docs/Netplay implementation.md`
  - Summary: the netplay overlay sits beside the F1 controls tab.
  - Line 290: "...main overlay tab beside `F1` Controls".

Notes:
- The docs and code agree on the F1 rows, the page 3 and page 2 entries, and the Back plus right shoulder
  combo. Grep confirms these lines in `PLAYING.md:35`, `ports/README.md:321`, and the menu titles at
  `menu_sdl.c:731`, `903`, `959` and `963`.
- The 2026-11-19 spec, line 112, is the only doc line that defers the native training menu. No plan was found
  that replaces it.

## 6. Not found or not determined

- In-game sprite labels and state meanings: not decoded. The sprite data for `pause_opt.c` and `pause_cfg.c`
  was not read, so the meaning of states such as auto gauge 0/1 or mash level 0-7 is unknown.
- Dummy sub-pages B and C: values and labels not read. `draw_dummy_page` (`menu_sdl.c:727`) was read only
  for its enum, not its body.
- MOVELIST persistence and the toggle path (`training_movelist_is_open()`): not read.
- The caller of `training_displays_set_persist` (`training_displays.c:92-93`): not searched.
- Dreamcast F1 equivalent: none found. Search run over `docs`, `ports/README.md`, `ports/port/dist/PLAYING.md`
  and `ports/SPRITES.md` for `F1` and the training and pause menu names.
- CTR and PSP: no F1 overlay found. Search run for `F1|pillars|texel_grid` over `ports/port/ctr` and
  `ports/port/psp`. The CTR matches (`ctr_render.c`, `ctr_code.c`) were not read.
- Pause entry lines `pl_sw.c:1430-1446` and the in-game page bodies (section 3) are from the earlier read and
  were not re-read in this pass.
- Docs under `docs/superpowers/` were grep-matched. Only the quoted lines in section 5 are known, and some of
  those are from grep alone.
- Build gate for `menu_sdl.c` (which makefile compiles it, and in which builds): not checked.
- Not a doc inconsistency, a naming note only: `hud_names` in `main_sdl.c:387` is sharp, smooth, arcade, and
  `hud_modes` in `menu_sdl.c:521` is arcade, smooth, sharp. Both are matched by string, so no bug was seen.
