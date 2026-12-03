# Sprite tools: new poses from existing sprites

Three programs in `tools/c` make new sprites for a character out of the ones it has, and put them in the game's
character file. They were written for Morrigan's Diagonal Soul Fist (her upper body turned 30 and 60 degrees) and work
for any character. Their options are listed in `tools/c/README.md`; this page is how to use them together.

| Program | What it does |
| --- | --- |
| `sprite_export` | Writes a character's sprites as PNGs, lists the sprites of an animation, and tries a turn on one sprite |
| `sprite_import` | Adds the sprites a recipe describes to a `PLxx_DAT.BIN`, and checks the result |
| `char_dat_build` | Rebuilds a `PLxx_DAT.BIN` from `data/` and the character's recipe, writing only when it differs |

Build them with `C:\msys64\mingw32\bin` first on the PATH:
`cmake --build tools/c/build --target sprite_export sprite_import char_dat_build`.

## When new sprites are needed

The game can turn a whole sprite when it draws it (`rot[2]` of the work, `src/disp.c` and `src/sprite.c`;
`src/shl04_05.c` uses it), so a shot or a whole body that only has to point another way needs no new art. New sprites
are for a change of pose: one part of the body turned while the rest stays.

## The steps

1. **Find the sprites.** An animation is a group and a number (`Char_Special` is group 21; the routine's
   `pl_char_set( group, anim )` names it). This prints its rows (sprite, ticks, flags) and writes the pictures:

   ```
   sprite_export --dat ports/build-dist/disc/PL03_DAT.BIN --anim 21:0 --out OUT --scale 6 --grid 8
   ```

   The scaled copy has a grid numbered in source pixels and an orange cross at the sprite's origin. Sprites face left.

2. **Choose the part and the pivot** by reading coordinates off the grid. The part is a polygon in source pixels;
   `--poly-preview` draws it and the pivot on the picture without turning anything.

3. **Try the turn** on one sprite and look at it:

   ```
   sprite_export --dat ... --spr 578 --out OUT --scale 6 --grid 16 --angle -30 --rot-mode rotsprite \
     --pivot 68,47 --rotate-poly "0,0;112,0;112,28;90,28;86,32;80,32;78,34;78,47;62,47;57,45;0,45"
   ```

   - A positive angle is counter-clockwise on screen. The sprites face left, so a negative angle raises an arm.
   - `rotsprite` gives cleaner outlines than `nearest`. Neither blends colours, so the palette survives.
   - The canvas grows when the turned part leaves it; the tool prints the new size and how far the origin moved.

4. **Write the recipe**, one tracked file per character, `data/sprites/char_XX.txt`. Its header explains the format:
   `base_sprites` and `base_cells` (the counts of the original file), then one `sprite SOURCE ANGLE MODE PIVOT POLYGON`
   line per new sprite. The new sprites are numbered from `base_sprites` on, in the order of the lines, so add new
   lines at the end: a line put in the middle renumbers the ones after it.

5. **Build the file.** `char_dat_build --char XX` rebuilds `ports/build-dist/disc/PLxx_DAT.BIN`: parts 0 and 1 (cells
   and sprites) from the recipe, parts 5 to 8 (animations, boxes, hit data) from `data/`, the rest as it is. A second
   run says "up to date" and does not touch the file. `--check` only reports. To check a recipe on its own:

   ```
   sprite_import --dat PLxx_DAT.BIN --out NEW.BIN --recipe data/sprites/char_XX.txt --verify
   ```

   `--verify` compares every new sprite with the turned picture at three costume colours, and every old sprite and
   every other part with the original file.

6. **Use the sprites.** An animation row in `data/char_XX.c` names a sprite by number. Copy the animation, put the new
   numbers in, add it to the group's table, and run `char_dat_build` again. The game reads animations from the disc
   file, not from the compiled `data/char_XX.c`, so the file must be rebuilt after every edit of either.
   `cmake --install` does it for every character that has a recipe, when the prefix has a `disc` folder.

7. **See it in the game.** A measurement run draws no frames; `MVC2_MEASURE_SHOT=1,130` with `MVC2_SHOT=1,2,...,130`
   saves every tick of the move as `shot_n.bmp` (`ports/README.md`). Morrigan's Diagonal Soul Fist (`dsoul_init` in
   `src/s_pl03.c`, shot type 2 in `src/shl03_00.c`) is the worked example of a move that uses new sprites and turns its
   shot with `rot[2]`.

## What was learned on Morrigan

- **Turn the upper body at the hip, not the arm at the shoulder.** Her shoulder is under her chin in the firing pose,
  so the raised arm covered her face. Everything above the waist turned around the hip keeps the arm, head and torso
  together and leaves a small seam at the waist. Wings and legs were left out of the polygon.
- **Turn only the frames where the pose is held.** Of the Soul Fist's nine sprites, the five from the swing to the end
  of the recovery were turned; the two wind-up sprites and the two that return to the stance were not.
- **One polygon and pivot serve several sprites** when the pose is the same and only shifted: shift the numbers by
  the difference between the origins.
- **Check the set as an animation.** Compose each frame on one canvas with its origin at the same point and play them
  with the rows' ticks (a tick is 1/60 s). With ImageMagick, per frame and then for the set:

  ```
  magick -size 140x145 xc:#bebebe spr_XXXX.png -geometry +$((40-OX))+$((135-OY)) -composite f00.png
  magick -delay 7 f00.png -delay 10 f01.png ... -loop 0 -filter point -resize 400% out.gif
  ```

## Limits

- A cell has one 16-colour palette line. The importer keeps each pixel's line and index, so a new sprite follows every
  costume colour, and it cuts one layer per line.
- New cells are 8, 16 or 32 dot squares, one tile each. Everything on screen shares 384 tiles a frame
  (`src/sprite.c`); Morrigan's new sprites use 9 to 13 tiles each, fewer than their sources.
- The character file must stay under 0x140000 bytes (the game's buffer ends at 0x145000, `include/load.h`). Each new
  sprite of Morrigan's size costs about 2 KB.
- Hit boxes do not turn with a sprite: they come from the animation row.
- The disc files are not in git. A stock file is hard-linked to a pristine copy; the tools replace the file through a
  temporary file, which leaves the pristine copy as it was.
