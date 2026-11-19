# Assist plates as a horizontal row: handoff

Status: idea agreed with the user, spiked only. Nothing here is built. The user's words are marked "user"; everything else is the previous session's proposal or finding.

## Built (branch `feat/assist-plate-row`)
Status: built and checked headless (one player, two players from the title, VS MODE; speed door unchanged).
- `src/sel_light.c`: the three pillars stand in a row (`sel_light_pos_tbl`, `SEL_ROW_SX` / `SEL_ROW_SY` / `SEL_ROW_Y`), first to last from left to right for both sides, P2's row mirrored in place. `sel_light_shape` squares off the chamfers at the joins of pillar models 99-101, so they read as one hexagon with the coloured bases kept. The old TYPE caption (`sel_mark_make`) is not made under `HOST_PORT`; the ring round the chosen section marks the choice.
- `src/sel_label.c`: each section's label quad runs rim-to-join (ends) or join-to-join (middle), with a darker line between sections. The title "ASSIST TYPE SELECT" is one line in the strip below the six cells of the label texture, laid on the base's front by a work that follows the middle pillar (`sel_title_set`, `sel_title_uv`). The helper `sel_quad_map` moves a template's UVs, texture word and corners.
- `src/sel_door.c`: the door's grid base is not drawn (`ew->obj = 0`); the door only carries the pillars. The old three-line title follower is hidden for this door only.
- `src/sel_halo.c`: the halo ring is fitted per draw to its section (`sel_halo_fit`); the speed door's halo gets the whole hexagon back (`sel_halo_fit_speed`).
- `src/select.c`: LEFT/RIGHT walk the plates as UP/DOWN do.
- `src/sprite.c` (`HOST_PORT`): `spr_frame_cnt` goes on while a select preview is up. A late join (arcade, player 2 pressing start in the select) sets `Sys->join_flag` for the rest of the scene, which froze the load/draw parity of the sprite textures and drew the previews as noise.
- Not covered: the country-0 template models (102 / 103; the DC build here runs the 108 / 109 pair), the arcade executable, and real hardware.
- The rainbow neon bar crossing the lower left (works with models 70-72 at x about -281) was hidden behind the grid base before and now shows; it is stage decoration, left as is.

## Why
On the select screen the live character preview (`sel_preview_*` in `src/select.c`) now plays a taunt and then a random win pose once a character is confirmed (this branch). The assist-type plates slide in over the same spot at the confirm and hide the preview within about 5 to 10 frames, so the sequence is almost invisible. The user wants the plates redesigned so the preview stands visibly above them.

## What the user asked for
- user: three plates in a horizontal line instead of the diagonal stack, with the preview standing above them.
- user: each plate keeps what it shows now, the assist's move name and the type symbol (not the words Alpha / Beta / Gamma).
- user: the plates sit close to the bottom corners (P1 left, P2 right). Overlapping part of the character globe is fine.
- user: the shape of the "ASSIST TYPE SELECT" background has to change to fit the plates' new position.

Not decided yet (proposals): the choice moves from UP/DOWN to LEFT/RIGHT in `sel_pl_pick_type` (`src/select.c`, the `KEY_UP` / `KEY_DOWN` lines); LP/LK/HP direct picks stay; the preview keeps its position and stands above the row.

## How the plates work now
- The assist step uses the first "door" work: `sel_door_set` in `src/sel_door.c` makes it with model `obj_dm01->obj[98]` (P1) or `[105]` (P2) at `sel_door_pos_tbl` (about -115 / 115, 392, 310) and turns it in with `rot[2]`.
- `sel_light_make` (`src/sel_light.c:94`) makes three pillars as children of the door: model `obj[99 + i]`, positions `sel_light_pos_tbl[side][i]` in door space, `base_mtx = &door->obj_mtx`. Each pillar gets a flare work (label plate, template model `103`, or `109` when `Sys->cpu_level_type`), also placed by `sel_light_pos_tbl`.
- Labels: `sel_label_uv` (`src/sel_label.c`) draws each pillar's move name and type symbol into a 256x80 cell of one RGB565 texture and remaps the template model's UVs into that cell. The text code already wraps to two lines (`sel_name_draw`).
- `sel_door_follow_set` adds a follower with model `obj[110 + type]`. The speed door (`sel_door_speed_set`) is a separate work and is not part of this.
- Unit scale: about 1 unit per screen pixel at the door's distance. In the original table, one pillar step of (35, -30, 30) moves the next pillar about 40 px down and 35 px across.
- Drawing (`src/disp.c:73-185`): every work in a list gets its matrix in `obj_calc` (`base_mtx`, then pos, rotations, scale) whether or not it is drawn. A work is drawn only if `disp_flag && obj`. So a work with `obj = 0` is an invisible anchor that still supplies a matrix to its children. Scaling a work that is a `base_mtx` parent also scales and shears its children.

## Spike findings
- Moving the pillars only needs the position table. `{-90,-325,0.1}, {0,-325,0.1}, {90,-325,0.1}` gave a row at roughly screen y 320-380 and x -20 to 340 (P1). `y = -395` pushed the row off the bottom and right; a row at the bottom corner needs a y between those, plus an x offset so the first pillar is not cut off on the left.
- Setting `ew->obj = 0` on the door right after `sel_door_follow_set( ew, 0 )` in `sel_door_set` hides only the blue grid base. The pillars and flares still draw, because they follow `disp_flag`, which stays 1. Still visible afterwards: the "ASSIST TYPE SELECT" text, the "TYPE α" caption, a small blue frame and the pillars' halo/mark parts. Those are other parts (the `obj[110 + type]` follower and the light parts) that will need new positions too.
- So the base has to be replaced rather than scaled: a flat bar sized for the row, drawn behind it. Candidate approach (same pattern as `sel_label.c`): a new follower work using a flat template model (for example `obj_dm01->obj[103]`) scaled wide, with its UVs remapped into one extra cell of the label texture that holds the bar art (a dark blue hexagonal strip with a grid and the "ASSIST TYPE SELECT" title). Another candidate: reuse the door model `obj[98]` with other rotation and scale; unverified whether it is a flat slab.
- The preview's own depth is that of the character's still picture (`sel_preview_disp`, `src/select.c`), so objects in front of that depth hide it. With the plates at the bottom corner and the preview above them this should not matter, but check the preview's feet against the row's top edge.
- Spike patches (to re-apply by hand, none committed):
  - `src/sel_light.c`, the table: P1 `{-70,-395,0.1} {20,-395,0.1} {110,-395,0.1}`, P2 mirrored in x. These values were too low.
  - `src/sel_door.c`, in `sel_door_set`, after `sel_door_follow_set( ew, 0 ) ;`: `ew->obj = 0 ;`.

## To build
- Slots and variants to cover: both sides (the P2 table is mirrored), both pillar template models (`103` / `109`), 59 characters' move names (longest names need the two-line wrap, narrower cells or a smaller size), the first member's plates appearing in one frame (the black-rectangle bug, fixed in this branch by `b04dc6f` = `c66850e` from `fix/assist-type-plates`).
- The highlight (`sel_light_glow`: the chosen type's pillar glows, the others dim) and the choice input.
- The speed door must be unchanged.

## Verification
- Headless, PC port, Dreamcast executable, from `ports/build-dist/`, started minimized and without focus (`.agent/rules/headless-test.md` in the workspace root). To reach the select screen and confirm a character: `MVC2_UNLOCK=1`, `MVC2_PRESS='100:start,300:start,500:start,700:start,740:left,760:left,800:b1'`, `MVC2_FRAMES=900`, `MVC2_SHOT='812,830,880'`, `SDL_WINDOW_ACTIVATE_WHEN_SHOWN=0`. `740:left,760:left` moves the cursor to Akuma (`0x1e`); without them the first character is Ruby Heart (`0x13`). The plates settle about 30 frames after the confirm. Shots are 640x480 BMPs; convert to PNG (`System.Drawing`) to view them.
- Check by eye, on frames after the plates settle: the three labels are readable, nothing hides the preview, the base shape fits, P2 mirrors P1 (a second side needs `Sys->new_side`; join with the second player's `coin` / `start`, not tried yet).
- Also run `python -m unittest test_sel_pose` from `tools/` (table check for the taunt and win poses, unaffected by this work).

## Setting up a worktree for this
The worktree needs its own build: `ports/build` and `ports/build-dist` are gitignored. Configure with `cmake -G Ninja -S ports -B ports/build -DCMAKE_C_COMPILER=gcc "-DCMAKE_PREFIX_PATH=J:/Users/Dudu/Documents/Programas/XMvSF2/mvc2-naomi-dc/ports/build-deps/SDL3-3.4.2/i686-w64-mingw32"` with `C:\msys64\mingw32\bin` first in `PATH` (the first full build takes about 5 minutes), then `cmake --build ports/build` and `cmake --install ports/build --prefix ports/build-dist`. The disc data is 630 MB: link it instead of copying, with a junction `ports/build-dist/disc` to the main checkout's `ports/build-dist/disc`. Remove that junction itself (`cmd /c rmdir`) before deleting the worktree; never delete it recursively. Copy `mvc2.cfg` from the main checkout's `ports/build-dist/`.

## Branch state when this was written
`feat/select-taunt-win` (worktree `.claude/worktrees/feat-select-taunt-win`, based on `main` at `7f8ebaf`): design and plan docs, `src/sel_pose.c` with `tools/test_sel_pose.py`, the preview sequence in `src/select.c`, the plates texture fix, and this note. The taunt then win pose sequence is verified headless; the plates currently hide it.
