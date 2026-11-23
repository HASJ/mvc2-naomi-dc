# Move editor layout proposals

Date: 2026-11-22. Status: the user chose proposal C on 2026-11-23, with every animation group in the browser (see
"The browser covers every animation"). Not implemented yet.

The user asked for a more functional and organized editor: Assists & Timers in a tab of their own, the states of one move
grouped together, hover explanations on every control (task V10, implemented separately) and a theme that follows
Windows light or dark.

## The layout today (`tools/move_editor/app.py`, `_build_ui`)

```
+-----------------------------------------------------------------------------------------------+
| Character [v] Palette [v] Form [v] Category [v] Action / State [..........v] Move [v] Version |  row 1
| Move Hit Data (atck_no) [.................v] +New  [x]Sync   Backups Git Rebuild Undo Redo .. |  row 2
| Measure & Update Movelist  [x] Update .ml on Save                                             |  row 3
+------------------------------------------------+----------------------------------------------+
| Zoom [] [x]4:3 [x]Face R [x]Arc [x]AI [x]Clone | Move Property Summary                        |
| [ ]atk [ ]atk2 [ ]body0 .. layer toggles       +----------------------------------------------+
| +--------------------------------------------+ | 1. Attack Identity                           |
| |                                            | | 2. Damage, Chip & Attack Class               |
| |               canvas                       | | 3. Gauge Generation                          |
| |                                            | | 4. Guard, Strength, Stun & Timing            |
| +--------------------------------------------+ | 5. Knockback, Launch & Knockdown             |
| Hitbox Editor: Slot, Add/Remove/Clone, ID, ... | 6. Ground & Wall Bounce                      |
| Animation Player: transport, speed, strip,     | 7. Cancel Options                            |
|   ctr spr FrameBox flag1 se zoom ATK ATE NG    | 8. Hit Spark, Sound, AI & Other              |
|   prm type spawn flag2 rival [flag1 ->]        | 9. Assists & Timers                          |
| Move Timeline & Chained States, [C]/[M] grid   | 10. Movelist Page        (one long scroll)   |
+------------------------------------------------+----------------------------------------------+
| status                                                                                        |
+-----------------------------------------------------------------------------------------------+
```

What gets in the way:

1. Three toolbar rows mix finding a move (character, category, action, move, version, attack row) with file and build
   commands (save, reload, undo, backups, git, rebuild, measure). The window's minimum width is set by these rows.
2. Finding a move takes up to four dropdowns, and the Action / State dropdown is a flat list of raw groups
   (`char_grp25` instead of Shinkuu Hadouken). One move's states, shots and hit rows are spread over the lists.
3. The left column stacks the canvas, the hitbox editor, the animation player, two rows of frame fields and the move
   timeline. The canvas gets whatever height is left, which is little on a 1080p screen.
4. The right column is one scroll of ten sections. Editing a cancel and then a knockback means scrolling past the
   gauge and guard sections. Sections 9 (Assists & Timers) and 10 (Movelist page, traits) are per character, not per
   move, but they sit in the per-move scroll.
5. The frame fields are a row of unexplained abbreviations in data order (`flag1`, `se`, `zoom`, `prm`, `type`,
   `flag2`, `rival`) with no grouping by what they do.
6. Colors are hard-coded for a light window (`#555555`, `#104e8b`, `#0a58ca`, `#a020c0`) next to a dark canvas.

## Shared by all three proposals

- **A menu bar for commands.** File: Save, Reload, Backups / Restore, Git Commit. Edit: Undo, Redo, Discard Action.
  Build: Rebuild EXE, Test in Game, Measure & Update Movelist, Update .ml on Save. View: zoom, 4:3, facing, arc, AI
  range, box layers, theme. The buttons used all the time stay on one toolbar row: Undo, Redo, Save, Test in Game.
  Shortcuts: Ctrl+S, Ctrl+Z, Ctrl+Y, F5 (test in game).
- **The status bar** shows the character, unsaved changes (`* 3 unsaved`), the mod version and the last message.
- **Frame fields grouped by what they do**, labelled in words with the data name kept small beside it:
  Timing (`ctr`), Look (`spr`, `zoom`), Boxes (`box` row), Attack phase (ATK / ATE / NG), Sound (`se`), Signals to the
  move's code (`type`, spawn, `prm`, `flag1`, `flag2`, `rival`). Each group can be collapsed.
- **Hit data split by topic** into the inspector tabs listed in each proposal. Every field keeps its tooltip.
- **Theme** as described at the end.

## Proposal A: tabbed inspector (the smallest change)

The current two columns stay. The right column becomes tabs, and the toolbar becomes a menu plus one row.

```
+-----------------------------------------------------------------------------------------------+
| File Edit Build View                                                                          |
| Character [v]  Category [v]  Action / State [...............v]  Move [v]  Hit row [....v] Undo Redo Save Test|
+------------------------------------------------+----------------------------------------------+
| canvas toolbar: zoom, layers                   | Summary: 5HP  dmg 23  Mid  KD  st 6 act 4 ... |
| +--------------------------------------------+ | [Hit][Guard & Stun][Knockback][Bounce]       |
| |                                            | | [Gauge][Cancels][Other][Assists & Timers]    |
| |               canvas                       | | [Movelist page]                              |
| |                                            | | +------------------------------------------+ |
| +--------------------------------------------+ | | the fields of one tab, no scrolling      | |
| Hitbox: slot, id, x y half-w half-h            | | at 1080p                                 | |
| Player + strip + grouped frame fields          | |                                          | |
| Move timeline, [C]/[M]                         | +------------------------------------------+ |
+------------------------------------------------+----------------------------------------------+
| Ryu  * 2 unsaved   v0.6.20.23.18   Saved char_00.c                                             |
+-----------------------------------------------------------------------------------------------+
```

- Fixes 1, 4 (no more long scroll) and 5. Leaves 2 (still dropdowns) and 3 (the canvas is still squeezed).
- Assists & Timers and Movelist page are tabs next to the per-move ones, so per-character and per-move edits share
  one strip.
- Cost: low. The section frames move into `ttk.Notebook` pages almost as they are.

## Proposal B: move browser, canvas, inspector

Three panes. A move tree on the left replaces Category, Action / State, Move and Hit row. The timeline is docked
across the bottom at full width.

```
+-----------------------------------------------------------------------------------------------+
| File Edit Build View      Character [Ryu        v]  Palette [1 v]   Undo Redo Save Test in Game |
+-------------------+---------------------------------------------+-----------------------------+
| [search moves   ] | zoom [2] 4:3 face arc AI  layers: atk body  | [Hit][Guard][Knockback]     |
| ▾ Normals         | +-----------------------------------------+ | [Bounce][Gauge][Cancels]    |
|   5LP  5MP  5HP   | |                                         | | [Other]                     |
| ▾ Command normals | |                                         | | +-------------------------+ |
| ▾ Specials        | |               canvas                    | | | Damage   [23]           | |
|   Hadouken        | |                                         | | | Guard    [Mid       v]  | |
| ▾ Hypers          | |                                         | | | Strength [Heavy     v]  | |
|   ▾ Shinkuu Hadou | +-----------------------------------------+ | | ...                     | |
|       start  grp25| Hitbox: slot [atk 1 v] id [32]              | |                         | |
|       fire   grp25|   x [ 40] y [-80] half-w [24] half-h [12]   | |                         | |
|       shot   shl..| Throw box [ ]  Body3 type [..v]  Push [..v] | +-------------------------+ |
|       hit row 0x41|                                             | Assists & Timers and the    |
| ▾ Assists         |                                             | movelist page: see C, or    |
| ▸ System / other  |                                             | two more tabs here          |
+-------------------+---------------------------------------------+-----------------------------+
| |< < ▶ > >|  loop  speed [1x]   frame 7/14  tick 3/5    St 6  Act 4  Rec 18  [C] / [M] grid   |
| [####|####|##|########|######]  strip, click a frame                                          |
| Timing ctr[3]  Look spr[201] zoom[0]  Boxes row[15]  Attack ATK/ATE/NG  Sound se[0]  Signals ▸ |
| Chained states:  start > fire > recover                                    Speed -25% -1F +1F |
+-----------------------------------------------------------------------------------------------+
| Ryu  * 2 unsaved   v0.6.20.23.18   Saved char_00.c                                             |
+-----------------------------------------------------------------------------------------------+
```

- The tree is where task V10's grouping shows: each move opens into its states, the effect and shot groups it spawns
  and its hit rows. Unlinked groups go under "System / other" by raw name. A search box filters by name, input or
  group (`236`, `grp25`, `Shinkuu`).
- The canvas gets the whole middle column above a compact hitbox row, and the timeline gets the full window width.
- Fixes 1 to 5. Assists & Timers and the movelist page are either two more inspector tabs (as in A) or go to C.
- Cost: medium. The Category / Action / Move / Hit row comboboxes give way to a `ttk.Treeview`; their handlers
  (`_on_action_selected`, `_on_move_selected`, `_on_atck_selected`) are kept and driven by the tree's selection.

## Proposal C: workspaces (B, with per-character pages of their own)

The window has top-level tabs by scope. The Move workspace is proposal B. Everything that belongs to the character,
not to one move, gets its own full-width page.

```
+-----------------------------------------------------------------------------------------------+
| File Edit Build View      Character [Ryu        v]  Palette [1 v]   Undo Redo Save Test in Game |
| [ Move ] [ Character ] [ Assists & Timers ] [ Movelist page ] [ Gauge tables ]                |
+-----------------------------------------------------------------------------------------------+

Assists & Timers:
+-----------------------------------------------------------------------------------------------+
| α Alpha: Hadouken         | β Beta: Shoryuken          | γ Gamma: Tatsumaki                  |
|  move   [Hadouken    v]   |  move   [Shoryuken   v]    |  move   [Tatsumaki   v]             |
|  offset [  0] [  0]       |  offset ...                |  ...                                |
|  timings ...              |                            |                                     |
+---------------------------+----------------------------+-------------------------------------+
| Timers (src/s_pl00.c, chrdef.c, sel_light.c)                                                  |
|  name                 frames   default   read by                                              |
|  ...                                                                                          |
+-----------------------------------------------------------------------------------------------+
| Staged: Save writes src/ with a backup, then Rebuild EXE.                                     |
+-----------------------------------------------------------------------------------------------+

Movelist page:
+-------------------------------+---------------------------------------------------------------+
| Traits                        | Moves on the page          name / properties / input / setup  |
| [ text ................. ]    |  5LP   Stand LP                                    [M]        |
|                               |  ...   (a table of every row, edit in place, [C]/[M] shown)   |
+-------------------------------+---------------------------------------------------------------+
```

- The three assists sit side by side, so comparing them doesn't take scrolling, and the timers are a table.
- The movelist page shows every row of the character's page at once instead of one move at a time, which is how it is
  checked against the game. Editing a row there selects that move in the Move workspace too.
- "Gauge tables" holds what is shared by many moves in today's section 3: the whiff gauge table for normals
  (`atck_gauge_tbl`, L / M / H / Ex). Gauge on hit and a special move's whiff gauge (`pl_gauge_add`) stay in the Move
  workspace's Gauge tab.
- The Move workspace's inspector then only has per-move tabs. V14 merged the seven (Hit, Guard & Stun, Knockback,
  Bounce, Gauge, Cancels, Other) into three: "Hit, Guard & Stun", "Knockback & Bounce" and "Gauge, Cancels & Other"
  (see "V14 polish, as built").
- Fixes 1 to 6 and keeps per-move and per-character edits apart.
- Cost: the highest. B's work, plus the movelist table (a `ttk.Treeview` with in-place editing) and moving the assist
  and timer builders (`_build_assist_slot`, `_build_timer_rows`) onto their own page.

### The Character workspace (the user's addition, 2026-11-23)

A fifth workspace, [ Character ], edits the character's physical properties. They are per-character rows of shared
tables in `src/`, so Save stages them like the timers (a backup, then Rebuild EXE):

| Property | Where | Read by |
|---|---|---|
| Walk speed forward / back, sped up, armoured | `walk_spd_tbl`, `walk_spd_up_tbl`, `walk_spd_armor_tbl` (`src/chrmove.c`) | `pl_walk_spd_set`, `pl_act.c` |
| Jump: rise speed, gravity, sideways speed and acceleration, by direction (rows in `jump_dir` order: neutral, forward, back) | `jump_spd_tbl` (12 values a character) | `pl_jump_spd_set` |
| Super jump: the same | `sjump_spd_tbl` | `pl_jump_spd_set` |
| Air sideways speed limits, normal and sped up, jump and super jump | `jump_limit_tbl`, `jump_limit_up_tbl`, `sjump_limit_tbl`, `sjump_limit_up_tbl` | `pl_jump_move` |
| Super jump fall from the top, and steering | `sjump_fall_tbl`, `sjump_ctrl_tbl` | `pl_sub.c` |
| Super Hop lowest stop height and frames to stop the rise | `hop_min_rise_tbl`, `hop_stop_tbl` | `pl_hop_ck` |
| Super Hop steering by jump and stick direction, and sideways speed limits at normal and increased speed | `hop_ctrl_tbl`, `hop_limit_tbl`, `hop_limit_up_tbl` | `pl_sjump_ctrl`, `pl_jump_move` |
| Ground brake | `brake_acc_tbl` | `pl_act.c` |
| Air dash height: the lowest height above the ground an air dash can start at | `air_dash_y_tbl` | `pl_air_dash_ck`, `pl_air_dash_sw_ck` (`pl_com.c`) |
| Air dash speed, acceleration and frames, in the shape of the character's family (see below) | `air_dash_spd_tbl` (`src/chrmove.c`) | `pl_fly.c` take-offs; own `TBL_AIR_DASH` routines are separate |
| Weight | `weight_tbl` (`src/chrdef.c`) | `pl_sub.c` (`pl_w->weight`) |
| Body size (top, bottom, front, back) | `pl_size_tbl` | `pl_sub.c` |
| Gauge rate, armour (time, max) | `gauge_rate_tbl`, `armor_tbl` | `pl_dmg.c` |
| Air jumps: how many, and their speeds (a row like `jump_spd_tbl`'s) | `air_jump_max_tbl`, `air_jump_spd_tbl` (`src/chrmove.c`) | `pl_air_jump_ck`, `AIR_JUMP_CK`, `pl_air_jump_spd_set` |

- Heights and distances are shown in game units and also as what they give: the jump's peak height and time in the
  air, worked out from the speed and gravity the same way `pl_jump_move` steps them.
- **Super Hop** steering starts when the hop begins slowing the rise. Each character's steering and speed limits
  default to their super jump values and can be edited independently in the Super Hop group.
- **Air jumps** used to reuse the normal jump's row, with the count in two character-list macros. Since v0.6.20.25.4
  the code has a per-character `air_jump_max_tbl` and `air_jump_spd_tbl`, filled with the old values, so nothing
  changes until edited (checked by headless jump traces before and after).
- **Air dash speed** (the user's addition, 2026-11-23) comes from shared take-off code in `src/pl_fly.c`
  (`pl_fly_start`), one routine per family: the default `fly_start` for most characters, `fly_start2` with
  `fly_spd_tbl2` for Rogue, `fly_start3` / `fly_spd_tbl3` for Doom, War Machine and Iron Man, `fly_start4` /
  `fly_spd_tbl4` for Storm, Magneto and Dhalsim, `fly_start5` / `fly_spd_tbl5` for Blackheart. Morrigan, Spider-Man,
  Venom, Tron, SonSon, Omega Red and Ken run their own `TBL_AIR_DASH` routine. Editing a family's code would change the
  whole family, so since v0.6.20.25.4 the take-offs read a per-character `air_dash_spd_tbl` of 5 numbers, filled with
  the old values (checked by air dash screenshots before and after). The columns mean what the family reads:
  - default family and Rogue: speed, slow-down (256ths of a dot), frames (16);
  - Doom, War Machine, Iron Man, and Storm, Magneto, Dhalsim: speed and acceleration in `fly_spd_set` units, frames (24);
  - Blackheart: sideways speed and acceleration, frames unread, then rise speed and fall (256ths of a dot);
  - the seven own routines: zeros, unread. Their constants are offered where plain, the rest read-only with the file
    and line.
- **Dash speed and flight** are in each character's own code (`TBL_DASH`, `src/pl_fly.c`), not in shared tables. The
  page lists what it finds as constants it can patch, and shows the rest read-only with the file and line.
- Speed-up multipliers (`x1.25` and so on in `pl_jump_spd_set`) are shared by every character and stay read-only.

### The browser covers every animation (the user's addition, 2026-11-23)

The tree is not only attacks. It lists every animation of the character, walking, blocking, jumping and every other
group included, so it replaces the Category filter completely and nothing can only be reached through a dropdown.
Top-level folders, in this order:

```
▾ Movement         stand and walk (0), crouch (3), turn (4), jump, super jump and landing (1), dash (2), flight (26)
▾ Blocking         stand and crouch block (5), air block (6)
▾ Normals          standing, crouching and jumping punches and kicks (7-12), each by its input (5LP, 2MK, j.HP)
▾ Command normals  by input (6HP, j.2HK), from the move catalog
▾ Throws           attacker (15); being thrown (16) goes under Getting hit
▾ Specials         by move name, each opening into its states, shots and hit rows
▾ Hypers           by move name, the same (Shinkuu Hadouken: its states, char_grp25, the shot, the hit rows)
▾ Assists & tag    tag in / out and assist entry (24), and the assist moves by slot
▾ Getting hit      hit reactions and knockdown (13), dizzy (14), being thrown (16), wakeup and tech (17)
▾ Presentation     intro (18), win poses (19), taunt and the other group 20 entries
▾ Effects          projectile and effect animations (23, 27, 28) not claimed by a move above
▾ Unlinked         every animation and hit row no rule above claims, by raw name (char_grp25 anim 3, hit row 0x52)
```

- Each animation is named in words where the data or the code says what it is (Walk forward, Walk back, Crouch block,
  Super jump start, Landing), with the raw name small beside it (`grp 0 anim 2`). Where nothing says what it is, the
  raw name stays alone; no guessed names.
- An animation used by more than one move appears under each of them, marked as shared, so an edit warns that the
  other moves change too.
- Folder order and names are fixed; empty folders are hidden for characters that have none (no flight, no group 28).
- The search box matches names, inputs, raw group and anim numbers and hit row numbers.
- Every animation in the character data appears somewhere in the tree. A test checks that, for every character, the
  tree's animations and hit rows equal those in `PLXX_DAT.BIN`.

## Recommendation

C. Most of its cost is B's, and B is what fixes the two biggest problems (finding a move and the squeezed canvas). The
per-character pages are the user's Assists & Timers request done fully, not as one more tab among per-move ones. If
the cost matters more, A gets the tabs and the theme in at once, and B or C can follow later without throwing A away
(the inspector tabs are the same in all three).

## Keyboard (the user's addition, 2026-11-23)

The editor must be usable without the mouse, except for dragging boxes freehand. Today it has two global shortcuts
(Undo and Redo, `app.py:499-504`) and Enter in each field.

### Part 1, with the layout work (V11)

- **Focus order follows reading order.** Tk tabs through widgets in creation order, so each pane is built top to
  bottom, left to right. F6 / Shift+F6 cycle the panes: tree, canvas, inspector, timeline. The focused control has a
  visible outline in both themes.
- **Every field applies on Enter and on leaving it**, Escape puts the old value back, Shift+Up / Shift+Down step by
  10. A value that can't be used turns the field red and says why in the status bar instead of being dropped. The
  frame fields (`app.py:836`, `app.py:853`) apply on Enter only today, so tabbing out loses the edit; that is a bug
  and is fixed here.
- **Undo and Redo don't steal text editing.** In a text box (traits, notes) Ctrl+Z / Ctrl+Y edit the text; the
  editor's Undo / Redo run everywhere else and from the menu.
- **Playback:** Space plays or pauses, `,` / `.` step one frame back or forward, Home / End go to the first and last
  frame, `[` / `]` go to the previous or next state of the move. These keys act whenever focus is not in a text or
  number field.

### Part 2 (V13, implemented in `key_actions.py`, `session.py` and `app.py`)

- **Navigation:** Ctrl+F focuses the move search. Ctrl+P opens a "go to" box that matches move names, inputs, group
  and anim numbers and hit rows, and Enter selects the match. Ctrl+1 to Ctrl+5 switch workspaces, Ctrl+Tab /
  Ctrl+Shift+Tab switch inspector tabs. In the tree, Enter selects, Left / Right fold and unfold.
- **Boxes on the canvas** (when the canvas has focus): Tab / Shift+Tab cycle the frame's boxes, arrow keys move the
  selected box 1 unit and Shift+arrow 8, Alt+arrow resizes it, Delete removes it, Insert adds one in the current
  slot, 1 to 8 show or hide the box layers in the order of the layer bar (it has eight), `+` / `-` zoom.
- **Commands:** Ctrl+S save, Ctrl+R reload, F5 test in game, Ctrl+B rebuild EXE, Ctrl+M measure and update the
  movelist, Ctrl+D duplicate the frame, Ctrl+Delete delete the frame (these two leave a text field's own
  Ctrl+D / Ctrl+Delete alone). Ctrl+F, Ctrl+P and Ctrl+B replace the field's emacs-style cursor keys.
- **Finding the keys:** each menu item shows its shortcut, each tooltip ends with its key, and F1 opens a sheet of
  every shortcut. The keys come from one table in the code, which the menu, the tooltips, the sheet and a test read,
  and the test fails on a clash.
- **Window:** DPI awareness on Windows (`SetProcessDpiAwareness`) so the text isn't blurry on scaled displays; the
  window size, pane widths, workspace, inspector tab, character, theme and tree search are remembered between runs, in
  `tools/move_editor/editor_state.json` (gitignored); closing, reloading or
  switching character with unsaved changes asks first.
- **Long commands** (Rebuild EXE, Measure & Update Movelist) run without freezing the window, show progress in the
  status bar (an activity bar and the elapsed time). Measure runs in a thread already; Rebuild EXE now does too.
  Neither can be cancelled, because the code that runs them (`backup_git.py`, `editor_measure`) has no stop hook;
  closing the window while one runs asks first. Test in Game still rebuilds in the foreground.

## V14 polish, as built (2026-11-23)

Six changes to the layout above, in `app.py`, `char_panel.py`, `col_flow.py`, `fold_group.py`, `movelist_table.py`,
`move_tree_view.py`, `state_groups.py`, `session.py` and `tooltip.py`; tests in `test_polish14.py`.

1. **Character tab in columns.** The groups sit in 1 column below 1100 px of pane width, 2 below 2000 px and 3 above
   (`char_panel.char_columns`), and reflow on `<Configure>`. Groups are created in reading order, row by row, left to
   right, so Tab visits them in that order (the layout-shell test compares creation order with screen position). The
   jump matrix keeps its summaries under the matrix.
2. **Collapsible frame-field groups.** Timing, Look, Boxes, Attack phase, Sound and Signals are `FoldGroup`s: a
   focusable header (Enter, Space or a click toggles; the arrow shows the state) over a body. The folded names are
   remembered in `editor_state.json` (`folded`, kept by `session.clean_state`). The groups sit in a `col_flow.WrapFlow`:
   like words in a paragraph, side by side while their natural widths fit and one under the other when they do not,
   sharing a row's spare width; folding one lets more fit on a row. A folded body is replaced by a 1x1 stub, because Tk
   keeps a frame's last requested size when its last child is unmanaged.
3. **Version and Hit row combos moved into the tree.** The strip above the canvas is gone. A move with several
   versions gets one "version LP / HP ..." child per version, and a hit row is a tree row; picking either selects the
   same state the combo did. What does not map to a tree row, and how it is kept:
   - Hit rows past the last non-empty row (an empty or new row) are not tree rows. A minimal "Hit row" spinbox stays in
     a small footer under the tree (it reaches any row, and refuses an out-of-range one). A row made with "+ New
     Attack" is reachable through it until the tree is rebuilt.
   - A move with one version (or "All versions") has no version children, and the editor entries (normals, assists,
     follow-ups) are already one entry per version.
   - The sync checkbox, Discard Action and "+ New Attack" moved to the same footer.
4. **Movelist table.** The Movelist workspace shows every row of the character's page in a `ttk.Treeview`
   (`movelist_table.py`) beside the Traits text, which stays on the left. Columns: the page input (read-only, in the
   tree column), Name, Properties, Measure input, Setup, `[C]` (start-up / active / recovery as loaded, not
   recomputed live) and `[M]` (the measurement status). Rows are grouped under the page's sections. Double-click, Enter
   or F2 edits a cell (Enter or leaving applies, Esc cancels, Tab applies and goes to the next editable cell); an edit
   goes through the same override and undo path as the per-move fields (one undo step, none if the text did not
   change). A cell the kind of move has no place for (a normal has only Properties) is refused with a status
   message. Selecting or editing a row selects that move in the Move workspace without leaving the Movelist tab. The
   older per-move fields stay below the table as "Selected move", because they still hold Distance and the flags.
5. **Undo keeps the selection.** Undo and redo keep the selected box slot and the frame when they still exist (the
   frame is clamped to the last one otherwise).
6. **Inspector in three tabs.** "Hit, Guard & Stun", "Knockback & Bounce" and "Gauge, Cancels & Other". Each old tab is
   a cell: the cells of a tab sit side by side as columns using the width (`col_flow.ColumnFlow`, a column is as wide as
   the widest cell wants to be, 440 px at least, and never more columns than cells) and fall back to one column when
   narrow. At the default window the inspector pane is about 540 px, so it shows one column; dragging the pane wider
   gives two or three. Cells are created in reading order, so
   Tab goes row by row, left to right. Every field, tooltip and key rule is unchanged; Ctrl+Tab cycles the three. A
   remembered old tab name ("Hit", "Guard & Stun", "Knockback", "Bounce", "Gauge", "Cancels", "Other") maps to the
   tab it went into (`session.inspector_tab_name`).
7. **Boxes scale with the window.** Everything above reflows with the width instead of using fixed columns: the
   Character groups (`char_columns`), the frame-field groups (`WrapFlow`) and the inspector cells (`ColumnFlow`) go
   side by side when there is room and fall back to one column when there is not.
8. **Resizing.** A resize repaints every widget of the page, and Tk draws them one at a time (about 6 ms each inside a
   scrolling canvas on Windows, over a second for the Character page's 190 widgets; the Python layout code is a small
   part of it). `ScrollableFrame` therefore applies a new canvas width only once the drag has paused for 60 ms (the
   first width is applied at once), instead of re-laying out the page on every step of the drag.

## Theme: follow Windows

- **Reading the setting.** `HKCU\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize`, value
  `AppsUseLightTheme` (1 light, 0 dark, missing = light). Read at start, and again when the window gets focus, so a
  change in Windows applies without a restart. View > Theme offers Follow Windows (the default), Light and Dark.
- **Applying it.** `ttk.Style().theme_use("clam")` (the Windows `vista` theme ignores most colors), then one palette of
  named roles set on every style: `bg`, `fg`, `field_bg`, `field_fg`, `border`, `select`, `muted` (today's
  `#555555`), `info` (`#104e8b`, `#0a58ca`), `accent`, `warn` (`#a020c0`). Every hard-coded color in `app.py` becomes a
  role. Plain Tk widgets (`tk.Text`, `tk.Label` swatches and the live [C]/[M] cells, `tk.Canvas`, `tk.Toplevel`
  tooltips) get the roles through the option database (`root.option_add`) and a re-color pass on theme change.
- **The canvas.** The background, grid and axis follow the theme. The box colors (attack red, body blue, ...) stay the
  same in both themes, because they identify the box type, and are checked for contrast against both backgrounds.
- **The title bar.** Dark mode sets `DWMWA_USE_IMMERSIVE_DARK_MODE` (attribute 20) through `ctypes` on the window's
  frame handle (`wm frame`), so the title bar matches. Windows 10 before 20H1 ignores it.
- **What can't follow.** The Windows menu bar is drawn by the system and stays light (if that looks wrong in dark
  mode, the menu can be a row of `ttk.Menubutton`s instead). The native file and message dialogs follow Windows on
  their own. A combobox's drop-down list needs `option_add("*TCombobox*Listbox.background", ...)` set before it is
  first opened.
- **Tests.** The existing tests build the editor withdrawn. A test switches the theme both ways and checks that no
  widget keeps a hard-coded color (no `#555555` and so on left in `app.py`).
