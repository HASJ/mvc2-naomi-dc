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

5 is the arcade board's coin and 9 its service button; they are for the arcade build. F2 opens the arcade's test
menu there: its game data and settings (difficulty, timer, free play and the rest). Arrows choose, Enter sets,
Escape goes back; SAVE & EXIT keeps them for the next game.

- F1: the controls screen (or Back with the right shoulder held). Enter sets a control from the next key
  or button, Delete puts it back, Escape closes. It also sets the renderer, the picture, the sprites, the HUD,
  `TRAINING DISPLAYS >`, and `TRAINING DUMMY >`. Its `SYSTEM >` page sets full screen, the sound's output and
  mode, opens Netplay, and exits the game. In training, the game's own pause menu has these two pages too,
  in `TRAINING MENU` (see "Training Dummy" below).
- F3: frame times.
- F9: switch between the arcade and the Dreamcast, in a build with `-DMVC2_ARCADE=ON` that found both versions' data.
- F10: scaling (aspect, integer, stretch). F11 or Alt+Enter: full screen.
- F12: toggle hitbox/hurtbox display (in training mode, session playback, and replays).
- Ctrl+1 / Ctrl+2 / Ctrl+3 / Ctrl+4: toggle hitboxes, frame meter, input display, and combat readouts (also under F1 -> `TRAINING DISPLAYS >`).
- Ctrl+5 or Ctrl+M: open or close the movelist, the frame data and notes of your point character (also under F1 -> `TRAINING DISPLAYS >` -> `MOVELIST`). While it is open,
  Up/Down scroll, PageUp/PageDown turn a page, Left/Right change the tab (`ALL`, `NORMALS`, `SPECIALS`, `HYPERS`, `INFO`) and Escape closes it. It follows the character you tag in.
  `[M]` rows were measured in the game, `[C]` rows are computed from the character data. `INFO` lists the assists, the unique traits and the notes.
- Training stage: it is the training room. Hold LK (on either pad) at any moment after choosing your characters, before
  the versus/loading screen begins, and the fight is on a random one of the normal stages instead.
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

F1 sets the picture while you play. `mvc2.cfg` beside the executable keeps every setting, each explained there.

### Renderer (`renderer`)

- **GPU** (`gpu`, the default): the graphics card draws the game larger than the arcade's 640 by 480, so 3D
  stages, polygons and effects come out sharp at your screen's resolution. It needs Vulkan or Direct3D 12.
- **GL** (`gl`): for an older card with neither, OpenGL draws the game (OpenGL 2.1 is enough), larger too, but
  without the GPU's aa, sprites and HUD settings. The game uses it by itself when the GPU can't start.
- **Soft** (`soft`): the CPU draws the arcade's own 640 by 480, as the board did. For a PC whose graphics card
  can't run the game; the game uses it by itself when neither of the others can start.

F1's RENDERER row shows the one drawing, and goes through GPU, GL and SOFT.

### Picture, on the GPU or GL (`resolution`, `aa`)

The game is drawn at a whole multiple of 640 by 480, then filtered down to the window. F1's PICTURE row shows the
size it draws at in your window. Each step up draws more pixels, so a slower card should stay at **auto**.

| F1             | mvc2.cfg                     | drawn at, full screen at 1080p | at 4K (2160p)  |
|----------------|------------------------------|--------------------------------|----------------|
| auto           | `resolution = auto`          | 1920 by 1440                   | 3200 by 2400   |
| auto, aa 2x    | `aa = 2`                     | 3200 by 2400                   | 5760 by 4320   |
| auto, aa 3x    | `aa = 3`                     | 4480 by 3360                   | 7680 by 5760   |
| auto, aa 4x    | `aa = 4`                     | 5760 by 4320                   | 7680 by 5760   |
| 4.2x           | `resolution = 4.2`           | 2688 by 2016                   | 2688 by 2016   |
| 1x, the arcade's | `resolution = 1`           | 640 by 480                     | 640 by 480     |

aa smooths the edges by drawing larger still; 7680 by 5760 (12 times) is the most. `resolution` takes any
multiple from 1 to 12. GL draws at the same sizes without the aa; on a slow card, `resolution = 1` asks the least
of it.

### Picture, in software (`render`)

| F1           | mvc2.cfg            | what it does                                                     | time a frame |
|--------------|---------------------|------------------------------------------------------------------|--------------|
| exact        | `render = exact`    | every pixel as the arcade's PowerVR2 draws it                    | all of it    |
| fast         | `render = fast`     | the nearest texel, no texture smoothing                          | about 3/4    |
| lite+fast    | `render = lite+fast`| fast, drawn with integers: very close to exact, a little quicker | about 2/3    |
| fast+half    | `render = fast+half`| drawn at 320 by 240, each pixel shown as four; small text blurs  | about 1/4    |

`mvc2.cfg` also takes `lite` on its own (texture smoothing kept), `half`, `nofog` (no fog) and `nosort`
(see-through effects not sorted per pixel). The CPU draws on all its cores.

### Sprites (`sprites`, GPU only)

How the characters and other flat pictures look when drawn larger:

- **sharp** (default): the characters keep their pixels, crisp at any size.
- **smooth**: their pixels smoothed.
- **pixel**: no smoothing at all.
- **arcade**: the arcade's own filtering.
- **texel**: the characters' own pixels, each the same size. With `scale = integer` (the default full screen on a
  4K screen), the game is shown pixel for pixel, 2688 by 2016. `texel_grid = shared` (the default) puts every sprite on one grid of the
  characters' pixels, so a character's parts meet with no slivers; `object` puts each on its own.

### HUD (`hud`, GPU only)

The timer, gauges, words and menus:

- **arcade** (default): in the arcade's own pixels.
- **smooth**: smoothed.
- **sharp**: drawn as the sprites are.

### Widescreen and texture filters (GPU only)

On the GPU renderer, `aspect = 16:9` enables Hor+ widescreen (showing extra horizontal stage area without stretching
characters or menus), `aniso = on` enables 8x anisotropic trilinear filtering and full sub-pixel geometry on 3D stages,
and `tex_filter` applies post-decode texture filtering (`off`, `bilinear`, `cubic`, `xbr`, `nnedi3`, or `artcnn`)
controlled by `filter_target` (`all`, `sprites`, `3d`) and `filter_scale` (`2` or `4`), with seamless cluster assembly
for tiled character sprites. Each setting can also be overridden via environment variables (`MVC2_ASPECT`,
`MVC2_TEX_FILTER`, `MVC2_FILTER_TARGET`, `MVC2_FILTER_SCALE`, `MVC2_ANISO`, `MVC2_RESOLUTION`, `MVC2_AA`, `MVC2_RENDERER`).

### The window

- F10, or `scale`, sets how the picture fits the window:
  - **aspect**: as large as it fits, at 4:3.
  - **integer**: whole multiples only, pixel exact.
  - **stretch**: the whole window.
- Full screen: F1 -> `SYSTEM >` -> `FULL SCREEN`, or `fullscreen` in `mvc2.cfg`:
  - **off** (default): a window.
  - **desktop**: the whole screen, at the desktop's resolution and refresh rate.
  - **exclusive**: the whole screen in a display mode of the game's own: the desktop's resolution, at the highest
    refresh rate that is a whole number of times the game's 60 frames a second (240 or 120 Hz, else 60), for the
    least delay; `refresh = 60` asks for 60 Hz. Alt+Tab gives the desktop back its own. Not on Wayland, where it is
    desktop. With variable refresh (G-Sync, FreeSync) on, the display follows the game's own frames a second (`rate`);
    without, each frame is shown for the same number of refreshes, the game a hair faster (60.02 at 240 Hz) so none
    is shown longer. `vrr = auto` asks NVIDIA's driver; with another card, set `vrr = off` for a display without
    variable refresh (or with it turned off), `on` for one with.
- F11 or Alt+Enter: full screen on and off, as the kind chosen last (kept as `fullscreen_kind`, so the next start
  too).
- Speed: `rate` in `mvc2.cfg`: `arcade`, `arcade15`, `dc` (the default) or a number from 57 to 61. See "As the
  arcade" below.
- Sound output: F1 -> `SYSTEM >` -> `SOUND OUTPUT`, or `audio_device` in `mvc2.cfg`, by its name. On Windows the
  game holds it to itself (`SOUND MODE`, `audio_exclusive`) for the least delay; see "As the arcade". Both change at
  once.

### Unlock

`unlock = all` lets you choose every character, colour and stage. Your saves keep only what you really
unlocked, but games played this way still count in the records.

### Region

`region` sets the arcade board's country: `usa` (the default), `japan`, `export`, `korea` or `australia`. The
Japanese board has its own unlock order, its own curve for the computer's difficulty, and some different names
and pictures; each country has its own warning screen. Changing it puts the test menu's settings back to that
country's defaults. The Dreamcast version is the USA disc's either way.

### OSC output (`osc`)

`osc = HOST:PORT` (or `osc = HOST`, port 9000) sends the fight's state over the network as OSC, for a scoreboard,
stage lights or visuals on another program or machine: each team's characters, their vital and red vital, who is on
point, the hyper combo gauge and hyper combos, the combo count, the clock and the winner. It is off by default, and
costs nothing while off. OSC.md, in the source, lists the messages.

### Console (Windows)

`console = yes` opens a console beside the game with what it reports: the data it found, the controllers,
and why it stopped if it does. It is off by default. Started from a terminal, the game writes there anyway; to
keep it in a file, `mvc2.exe > log.txt 2>&1` in cmd, or `.\mvc2.exe 2>&1 | Out-File log.txt` in PowerShell.

## As the arcade

The closest the PC comes to a cabinet, in `mvc2.cfg`:

```
rate = arcade
fullscreen = exclusive
vrr = on
renderer = gpu
sprites = texel
scale = integer
resolution = 4.2
# your sound card's own output, as the log names it
audio_device = Speakers
audio_exclusive = on
```

- **Speed.** The Naomi board runs a little slower than the Dreamcast. Nothing on it times the game: its video chip
  scans a fixed number of dots and lines from its pixel clock, and the game moves on a frame at each vertical blank.
  `arcade` (59.79 frames a second) is the board on a cabinet's VGA monitor at 31 kHz, 852 by 530 at 27 MHz;
  `arcade15` (59.01) is the board at 15 kHz, 852 by 537 lines interlaced, a frame each field. `dc` (59.94) is the
  Dreamcast's, and the default. The sound is made at the same rate, never stretched.
- **Every frame shown once.** Exclusive full screen with `vrr = on` on a G-Sync or FreeSync display shows each frame
  as it comes, at that rate. A fixed 60 Hz display keeps the speed but shows one frame twice now and then
  (`vsync = off` tears instead).
- **The board's pixels.** `sprites = texel` with `scale = integer` draws the characters' own pixels evenly, pixel for
  pixel: at `resolution = 4.2` the picture is 2688 by 2016, 7 by 9 screen pixels to each of a character's, on a 4K
  display.
- **The sound on time.** In exclusive mode (`audio_exclusive = on`, the default) a frame's sound reaches the output
  sooner than through Windows' mixer: about 30 ms against 90, measured on one sound card. A virtual device (an ASIO
  host's virtual input, say) adds a buffer of its own, enough to hear the sound behind the picture; pick the card's
  own output in `audio_device`, and check that the console (`console = yes`) says `audio: exclusive`. Exclusive mode silences other programs on
  that output while the game holds it. If it is refused, or the log says the output is "in use", another program
  holds it, or an ASIO host runs it at another sample rate: set the output's format (Windows' Sound settings, the
  output's Properties, Advanced) to that rate, such as 44100 Hz.

## Netplay

Two players over a LAN or the internet ([GekkoNet](https://github.com/HeatXD/GekkoNet)), each with their own
player 1 controls. Both need the same release and the data of the version the host plays. Both start from the
game's own defaults, with no saves read or written, and the host's unlock and free play. F1, F2 and F9 are off while
playing; Escape leaves.

**From the game:** the Netplay page: F1 -> `SYSTEM >` -> `NETPLAY`, a `mvc2://join/CODE` link, or `--host` and
`--join` on the command line opens it; Escape on it goes back to F1's `SYSTEM >` page. On the page:

- **Host:** the game starts again and waits for the other player, showing your code. Ctrl+C (or Y on a pad)
  copies it; send it to them. On the same network they don't need it.
- **Join on this network:** joins the first game hosted on your network.
- **Join with code or IP:** type or paste (Ctrl+V) the host's code, or an `IP:PORT`, then Enter. On a pad, A puts
  the code together a character at a time with up and down. A code copied before opening the page is filled in.

If a router keeps the joining side out, its screen shows a code of its own: the host pastes it into **Their code**
on their screen, and each router then lets the other in.

**From the command line** (a shortcut, a launcher or a chat bot's link):

- `mvc2dc --host` (or `--host PORT`) hosts.
- `mvc2dc --join CODE`, `mvc2dc --join IP:PORT` or `mvc2dc --join lan` joins. A `--join` that names the mod's own
  `umvc2://` link goes to the mod's netplay instead.
- `mvc2dc mvc2://join/CODE` opens the Netplay page with the code filled in; the player presses Enter to join. A
  `mvc2://` link handler can hand the game this.

**In `mvc2.cfg`**, for a machine that should always host or join, and for the mode and the delay:

- **On a LAN:** one side sets `net_host = 7000` in `mvc2.cfg` (or starts `mvc2dc --host 7000`), the other
  `net_join = lan`. The joining side finds the host on the network by itself.
- **Over the internet, with a code:** the host shows a code such as `600010-302N4H-MASW94` once it has asked a
  STUN server (`stun.l.google.com` unless `net_stun` names another) for its public address. The other player
  sets `net_join = 600010-302N4H-MASW94`. If the host's router doesn't let them in, the joining side shows its own
  code: the host enters it on its screen (or sets `net_peer =` that code and starts again, when its own code is
  new), and each side's router then lets the other in. A code holds your public address and a key that is new
  each time you host: only someone with it can join from the internet. Give it only to the player you mean to
  play, and keep it off a stream. `net_stun = off` asks no server.
- **Over the internet, by address:** the host forwards its UDP port on the router and sets `net_open = on`, which
  lets anyone who finds the port join; the other player sets `net_join = 203.0.113.10:7000`. On a LAN or a VPN
  (Radmin, Hamachi) an address needs neither.
- **Through a relay, so that neither player sees the other's address:** the host sets `net_relay =` a relay's
  address (`relay.example.org:7100`, someone's server running `mvc2-relay`). Its code is then the relay's, and the
  other player joins it as any code. The relay also gets through routers that keep a direct game out.
  To run one on a 64-bit Linux server, take `mvc2-relay-linux-x86_64` from the release page (one file that needs
  nothing else), run `./mvc2-relay`, and open UDP port 7100 and ports 40000-40999 to it (`./mvc2-relay --help`
  for other ports and limits).

Everything after the handshake is encrypted, with keys agreed for the session; a code's key goes into them, so only
someone who has the code can join or listen in. If the two games ever go out of step (a different build, or a
cheat changing one side's memory), the match stops and says so. When it ends, the screen says how often the other
side's input stopped for a tenth of a second or more, the mark of a bad line or a lag switch.

The feel:

- **Rollback** (the PC's, Linux's and the MiSTer's default): `net_delay` frames of input delay, and up to
  `net_prediction` frames (8) played ahead of the other side's input, then put right when it comes. `net_delay =
  auto` (the default) sets the delay from the ping: 1 up to a one-way trip of about 45 ms, then a frame more
  for each 17 ms, up to 5.
- **Delay-based** (`net_mode = delay`, and always against a 3DS or a PSP): each frame waits for the other side's
  input, never put right afterwards. Its delay is at least what the ping needs.

The two sides play the lower of their settings: if one plays delay-based, both do; the longer delay and the smaller
prediction win; both run at the slower side's frame rate.

**A LAN tournament:** wired, both sides delay-based with a frame of delay (`net_mode = delay`, `net_delay = 1`):
on a wired LAN the inputs come within a few milliseconds, so nothing is ever put right, and a late packet holds both
screens a frame rather than redrawing a moment that both players saw. `net_delay = 0` adds no latency to the
board's own, but makes each frame wait for the other side's input.

## Sound

The AICA's own driver runs on an emulated ARM7 with its DSP; the Dreamcast's ADX music is decoded by the
port. `MVC2_SOUND=0` turns it off; `MVC2_WAV=file` records it. In training the music is not held by the pause menu,
and `FIGHT` -> `MUSIC` picks the song (see "Training Dummy").

## Saves

The Dreamcast's memory card is `vmu_save_A1.bin` beside the executable, the same file Flycast uses. The
arcade build keeps its settings and book-keeping in `eeprom.bin` and `backup.bin` there.

## Training Dummy (`F1 -> TRAINING DUMMY >`)

In Dreamcast training mode (`--training` or Training from the game menu), `F1 -> TRAINING DUMMY >` has three
sub-pages (switch with `L1`/`R1` or the `SUBPAGE` row). The game's own pause menu has the same options: pause with
Start, and open `TRAINING MENU`. Its tab strip (the top row) picks `MENU`, `DISPLAYS`, `FIGHT`,
`SCRIPTED`, `RECORDINGS`, `CHARACTERS` or `KEYBINDS` with Left/Right; Up/Down choose a row, Left/Right change it, LK
selects and HK closes the menu and goes on with the fight. `MENU` has `RESUME`, `RESTART` (the fight again from its start),
`CHARACTER CHANGE` (back to the character select, still in training), `DUMMY CONTROL` (who plays the other side;
choosing another asks LK and goes back to the select) and `EXIT TRAINING` (asks first). `FIGHT` also has the game's own
rules (delayed hypers, the damage display, the computer's mashing, the damage level, the game speed) and how the dummy
behaves. `CHARACTERS` lists only the states of characters on either team. `KEYBINDS` shows the training keys
(save and load state, record and replay, the displays and the rest) as they are now. A change made there shows in F1
and the other way round. Recording and playback cannot start
while the game is paused: start them with `Ctrl+R` / `Ctrl+P`, or from F1.

- **Fight (`FIGHT`, also F1 -> `FIGHT >`):** `GAUGE`, `LIMITLESS C-TAGS` and `MUSIC`. In training the stage's music
  keeps playing while the pause menu is open (the fight itself stays frozen). `MUSIC` is a jukebox: `STAGE` is the
  stage's own song, and the other values (`STAGE 1` to `STAGE 8`, `FINAL STAGE`, `TRAINING STAGE`) play that stage's
  song, looped, at once and in every fight after it, through resets and character changes and in the next training
  session. The pick is kept in `mvc2.cfg` as `tr_jukebox` (`stage`, or the stage's number from 0). The stages have
  no names in the game's data, so they are numbered as the arcade's route is. `SET TO DEFAULT` puts it back on `STAGE`.
**Your training settings are kept.** Everything you set for training comes back the next time you train, except the
character states (`CHARACTERS`): the displays and the movelist (open or shut), the fight rules (`GAUGE`,
`LIMITLESS C-TAGS`), the scripted dummy, the recordings' play options, and the game's own training pages (the
dummy's stance, guard, air recovery and partner change, and the settings page's damage display, difficulty, damage,
speed and delayed hyper combos). Not the dummy mode (dummy, computer, second player). They are saved in `mvc2.cfg`
as you change them, from F1 or from the game's menu alike, and every `SET TO DEFAULT` row puts its settings back.
Replays and recorded sessions keep their own settings, so a change here never alters one that is already played.

- **Scripted (`SCRIPTED (1/3)`):** drives Player 2 through real controller inputs so crossups and unblockables work
  authentically: `GUARD` (`OFF`, `STAND`, `CROUCH`, `AUTO`, `AFTER HIT STAND`, `AFTER HIT CROUCH`), `PUSHBLOCK`
  (`OFF`, `INSTANT`, `LATE`, `RANDOM`), `AIR TECH` (`OFF`, `FORWARD`, `BACK`, `RANDOM`), `GROUND TECH` (`OFF`, `ROLL`,
  `RANDOM`), `INCOMING` (`OFF`, `BLOCK`, `ROLL`, `ATTACK`), `VAR COUNTER` (`OFF`, `A1`, `A2`, `RANDOM`), `COUNTER-TAG` (`OFF`, `GROUND`, `INCOMING`, `SUPERJUMP`,
  `RANDOM`: the dummy counter-tags out of your combo with a down-back, back or up-back entry when it can pay the
  100% gauge in the first 600 fight frames, then 250%) with `PARTNER` (`RANDOM`, `A1`, `A2`), `ON HIT` (`1ST` to `10TH`, `RANDOM`) and `DELAY` (0 to 200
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
