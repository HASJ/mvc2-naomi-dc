# Marvel vs. Capcom 2: playing

`mvc2dc.exe` plays the Dreamcast version of the game, from the files of your own USA disc. No game data comes
with it. The arcade version is switched off in this fork: `mvc2.exe`, which also plays the arcade game from MAME's
`mvsc2.zip`, is built only with `-DMVC2_ARCADE=ON`, and the releases do not carry it.

## The game's data

Your own USA disc in `disc` beside the executable, as an image or as its files:

- a `.chd`;
- a `.gdi` with its track files;
- a `.cue` with its `.bin` tracks (Redump's set);
- an `.iso` of track 3, or track 3's `.bin` on its own;
- or the files already extracted (`1ST_READ.BIN` and the rest).

The first start unpacks an image's files into `disc` (210 MB). The image can be deleted after.

Another folder can be set in `mvc2.cfg` (`dc = ...`) or given on the command line
(`mvc2dc D:\games\mvc2-disc`). If something is missing, it says what and where; put it there and press Enter.

## Keys

|                 | Player 1        | Player 2        |
|-----------------|-----------------|-----------------|
| move            | arrows          | I J K L         |
| punch (L, H)    | A S             | R T             |
| assist 1        | D               | Y               |
| kick (L, H)     | Z X             | F G             |
| assist 2        | C               | H               |
| start           | 1               | 2               |

5 is the arcade board's coin, 9 its service button and F2 its test menu; they are for the arcade build.

- F1: the controls screen (or Back with the right shoulder held). Enter sets a control from the next key
  or button, Delete puts it back, Escape closes. It also sets the renderer, the picture, the sprites, the HUD,
  `TRAINING DISPLAYS >`, and `TRAINING DUMMY >`. In training, the game's own pause menu has these two pages too:
  on its `TRAINING MENU` page press Right (see "Training Dummy" below).
- F3: frame times.
- F9: switch between the arcade and the Dreamcast, in a build with `-DMVC2_ARCADE=ON` that found both versions' data.
- F10: scaling (aspect, integer, stretch). F11 or Alt+Enter: full screen.
- F12: toggle hitbox/hurtbox display (in training mode, session playback, and replays).
- Ctrl+1 / Ctrl+2 / Ctrl+3 / Ctrl+4: toggle hitboxes, frame meter, input display, and combat readouts (also under F1 -> `TRAINING DISPLAYS >`).
- Ctrl+5 or Ctrl+M: open or close the movelist, the frame data and notes of your point character (also under F1 -> `TRAINING DISPLAYS >` -> `MOVELIST`). While it is open,
  Up/Down scroll, PageUp/PageDown turn a page, Left/Right change the tab (`ALL`, `NORMALS`, `SPECIALS`, `HYPERS`, `INFO`) and Escape closes it. It follows the character you tag in.
  `[M]` rows were measured in the game, `[C]` rows are computed from the character data. `INFO` lists the assists, the unique traits and the notes.
- Ctrl+G: toggle scripted dummy guard on/off in a training fight.
- Ctrl+R / Ctrl+P: record (your P1 controls drive the dummy while P1 stands idle) / play back the active dummy recording slot.
- Ctrl+[ / Ctrl+]: select previous / next dummy recording slot (`Slot 1`..`Slot 8`).
- Escape: quit.

Controllers: the first plugged in is player 1's, the second player 2's.

| Button                 |                    |
|------------------------|--------------------|
| d-pad, left stick      | move               |
| West (X), North (Y)    | light, heavy punch |
| South (A), East (B)    | light, heavy kick  |
| left or right shoulder | assist 1           |
| left or right trigger  | assist 2           |
| Start                  | start              |
| Back                   | coin               |

## Settings

`mvc2.cfg` beside the executable has the settings, each explained there.

The graphics card draws the game at the window's resolution: 3D stages, polygons and effects come out sharp, while the
characters keep their pixels (`sprites = sharp`; `smooth` to smooth them, `pixel` for no smoothing at all,
`arcade` for the arcade's own filtering, `texel` for the characters' own pixels, each the same size; with
`scale = integer` it is shown pixel for pixel, 2688 by 2016 on a 4K screen; every sprite sits on one grid of the
characters' pixels, so a character's parts meet with no slivers, or on its own with `texel_grid = object`). The timer, gauges and words keep the
arcade's own pixels (`hud = arcade`; `smooth` to smooth them, `sharp` to read them as sprites). `aa = 2` (up to 4)
smooths edges by drawing larger still; `resolution = 1` is the arcade's 640 by 480, `2.25` is 1080p, `3` is 1440p, and `4.5` is 4K. F1 sets these too.

On the GPU renderer, `aspect = 16:9` enables Hor+ widescreen (showing extra horizontal stage area without stretching
characters or menus), `aniso = on` enables 8x anisotropic trilinear filtering and full sub-pixel geometry on 3D stages,
and `tex_filter` applies post-decode texture filtering (`off`, `bilinear`, `cubic`, `xbr`, `nnedi3`, or `artcnn`)
controlled by `filter_target` (`all`, `sprites`, `3d`) and `filter_scale` (`2` or `4`), with seamless cluster assembly
for tiled character sprites. Each setting can also be overridden via environment variables (`MVC2_ASPECT`,
`MVC2_TEX_FILTER`, `MVC2_FILTER_TARGET`, `MVC2_FILTER_SCALE`, `MVC2_ANISO`, `MVC2_RESOLUTION`, `MVC2_AA`, `MVC2_RENDERER`).

Without a graphics card that can, or with `renderer = soft`, the CPU draws the arcade's 640 by 480
instead; on a slow PC, `render = half` makes that much faster.

`unlock = all` lets you choose every character, colour and stage. Your saves keep only what you really
unlocked, but games played this way still count in the records.

## Sound

The AICA's own driver runs on an emulated ARM7 with its DSP; the Dreamcast's ADX music is decoded by the
port. `MVC2_SOUND=0` turns it off; `MVC2_WAV=file` records it.

## Saves

The Dreamcast's memory card is `vmu_save_A1.bin` beside the executable, the same file Flycast uses. The
arcade build keeps its settings and book-keeping in `eeprom.bin` and `backup.bin` there.

## Training Dummy (`F1 -> TRAINING DUMMY >`)

In Dreamcast training mode (`--training` or Training from the game menu), `F1 -> TRAINING DUMMY >` has three
sub-pages (switch with `L1`/`R1` or the `SUBPAGE` row). The game's own pause menu has the same options: pause with
Start, open `TRAINING MENU`, and press Right. Its tab strip (the top row) picks `DISPLAYS`, `FIGHT`,
`SCRIPTED`, `RECORDINGS` or `CHARACTERS` with Left/Right; Up/Down choose a row, Left/Right change it, LK selects
and HK goes back. A change made there shows in F1 and the other way round. Recording and playback cannot start
while the game is paused: start them with `Ctrl+R` / `Ctrl+P`, or from F1.

- **Scripted (`SCRIPTED (1/3)`):** drives Player 2 through real controller inputs so crossups and unblockables work
  authentically: `GUARD` (`OFF`, `STAND`, `CROUCH`, `AUTO`, `AFTER HIT STAND`, `AFTER HIT CROUCH`), `PUSHBLOCK`
  (`OFF`, `INSTANT`, `LATE`, `RANDOM`), `AIR TECH` (`OFF`, `FORWARD`, `BACK`, `RANDOM`), `GROUND TECH` (`OFF`, `ROLL`,
  `RANDOM`), `INCOMING` (`OFF`, `BLOCK`, `ROLL`, `ATTACK`), `VAR COUNTER` (`OFF`, `A1`, `A2`, `RANDOM`), `COUNTER-TAG` (`OFF`, `GROUND`, `INCOMING`, `SUPERJUMP`,
  `RANDOM`: the dummy counter-tags out of your combo with a down-back, back or up-back entry when it can pay the
  250% gauge) with `PARTNER` (`RANDOM`, `A1`, `A2`), `ON HIT` (`1ST` to `10TH`, `RANDOM`) and `DELAY` (0 to 200
  frames after that hit) under it, and `ASSIST
  CALL` / `ASSIST TYPE` / `ASSIST TRIG` (`A1`/`A2`/`RANDOM`, `DEFAULT`/`ALPHA`/`BETA`/`GAMMA`,
  `ALWAYS`/`ON BLOCK`/`ON HIT`/`RANDOM`).
- **Recordings (`RECORDINGS (2/3)`):** 8 facing-normalized recording slots (`Ctrl+[` / `Ctrl+]`), single-controller
  record/play (`Ctrl+R` / `Ctrl+P`), play modes (`ONCE`, `LOOP`, `RANDOM`, `WEIGHTED` with per-slot weights `0..10`),
  timing (`AS RECORDED` or `INSTANT` stripping neutral lead-in), triggers (`MANUAL`, `ON BLOCK`, `ON HIT`,
  `ON WAKEUP`, `ON TECH` with frame-1 reversals), and `.mvc2d` export/import (`recordings/slot_1.mvc2d`..`slot_8.mvc2d`).
- **Characters (`CHARACTERS (3/3)`):** toggles character-specific states for the P1 or P2 point character when active:
  Ruby Heart buff, Sentinel unfly, Rogue stolen buff, Strider Ouroboros, Wolverine Berserker Charge, Juggernaut Power
  Up, Silver Samurai install, Zangief Mech mode, Colossus Armor, and Spiral install.
