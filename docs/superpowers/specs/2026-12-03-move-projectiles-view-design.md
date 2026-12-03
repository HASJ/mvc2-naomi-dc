# Move editor: a move's projectiles shown with the move

Design for bead `mvc2-naomi-dc-2pp`. Agreed with the user on 2026-12-03. Status: approved by the user on 2026-12-03. Stages 1 and 1b are built (`v0.6.50.53.0` to `v0.6.50.56.0`); their results are at the end.

Words used here: a **shot** is a work that a move spawns through an `shlXX_YY_set` or `plsXX_YY_set` routine (a fireball, a beam, a helper effect). The **runner** is `tools/c/lib/routine_run*`. The **preview** is the "Preview whole move" window (`tools/c/editor/app_move_preview.c`).

## Why

In the editor a move and its shot are two separate things. The shot's states are rows marked `fx` under the move in the move tree, and they are edited there. Nothing shows the move and its shot together: when the shot appears, where, how it travels and where it connects. The user asked on 2026-11-28 for the shot to be tied to the move in two places: the inspector and a combined display.

## Goals

1. A **Projectiles** tab in the inspector, present only when the selected move spawns at least one shot. It lists each shot with its animation, hitboxes and properties.
2. A **combined view** in the preview: the move and its shots play together on one tick clock.
3. The shots **keep playing after the move ends**, until each shot ends or leaves the screen.
4. A **dummy** stands in front of the attacker, and the view marks where and when a shot's hitbox meets it. The user sets the distance by dragging the dummy with the mouse.

## Not in this work

- Editing a shot in the Projectiles tab. Shots are already edited from their `fx` rows; the tab links to them.
- The dummy reacting to a hit (reel, pushback, block). The contact is marked only.
- A dummy other than a standing Ryu on the ground.
- Moves the runner does not model. They stay as they are today, with the reason shown.
- Abyss (character ids `18`, `19`, `1a`).

## What must never happen

- A shot drawn at a guessed position. Where the runner does not know the position on a tick, the view says so for that tick.
- A change to what the preview shows today for a move without shots: its spans, its total and its countdown marks stay equal.
- A change to the fighter's own spans and move length for a move with shots.

## How it works today

- `routine_run.h`: the run result holds `spawns` (`RrSpawn`: the tick and the set routine) and `shot_hits`.
- `routine_run_effects.c` and `routine_run_effects_walk.c`: the effects stage creates a work for each spawned shot and runs the shot's own routines every pass (`rrx_after_fighter`). A work carries `pos`, `spd` and `acc` fields. A work the stage cannot follow is dropped with a reason (`rrx_lose`). The screen check (`scr_in_x_ck`) reads `pos.x`, in part through cases written for single characters.
- `routine_run_victim.c`: a standing Ryu (its DAT, idle loop, boxes) shared by the four capture previews.
- `move_preview.h`: `MovePreview` is a list of spans of the fighter's animation rows over ticks. It has no positions and no shots.
- `app_move_preview.c`: the window draws the fighter's sprite at one fixed spot (`update_view`), a strip with a cursor, and the countdown bands. It draws no boxes and nobody else.
- `move_tree_view.c`: a shot's state is a row with the prefix `fx`.
- `app_inspector.c`: the inspector is a `ttk::notebook` with three tabs made by `tab()`.

**Measured by stage 1** (see "Stage 1 results"): the runner follows the shots of about a third of the moves to their end, and it almost never holds a shot's horizontal position.

## Approaches considered

1. **In the preview window (chosen by the user).** The shot is drawn from the run of its own routines, so its motion is the game's, and the timeline is in ticks. Limit: only moves the runner models.
2. **On the Move workspace canvas.** The shot is overlaid from the spawn frame and moved by its starting velocity. Works for every move, but the motion is a straight-line approximation in animation frames, and it cannot honestly show where the shot connects.
3. **Both.** A fixed spawn-position overlay on the canvas and the full flight in the preview. Most work; the canvas part adds little once the preview has the flight.

Chosen: 1, because "keep playing until the shot ends" and "show where it connects on a dummy" both need the real motion and the tick clock.

## Design

### 1. The run records each shot's track (library)

After every pass the effects stage records, for each live shot work: the tick, the shot's index, `pos.x` and `pos.y` (each with a "known" flag), the animation row on screen, its frame box number and its facing. The run result gets one track per shot: the set routine, the source file stem, the spawn tick, the last tick and how the track ended:

- **freed**: the shot's own code freed the work;
- **left the screen**: its screen check failed;
- **lost**: the stage dropped the work; the reason text is kept;
- **cut**: the tail limit was reached.

The fighter's own position per tick is recorded the same way, so shots can be placed against it.

**The tail.** Today the run stops when the fighter's move returns; only two moves have a tail of their own, written for them (`rr_grav_tail` and the `pls11_00` case in `routine_run_run.c`). With shots alive, the run keeps stepping the effect works alone until every track has ended or a limit is reached. The fighter's spans and length are taken before the tail, so they do not change.

### 2. The dummy and the contact marks (library)

A standing Ryu from `routine_run_victim` stands at distance D in front of the attacker's starting position. D is an input of the preview build. On each tick the shot's attack boxes are tested against the dummy's body boxes with the overlap test of `src/hit.c`. Each contact is recorded: the tick, the shot, the attack box and the body box.

Mark only, as the user chose: the dummy never moves or reacts. After a contact the shot is told about the hit the way `src/hit.c` tells an attacking work, so a shot that vanishes on hit vanishes and a multi-hit shot goes on. Later contacts of a multi-hit shot are marked against the unmoved dummy; the window says so, because real pushback would change them. If the stage cannot follow what the shot does after the hit, its track ends as **lost** at that tick.

A position that is not known on a tick gives no contact test on that tick.

### 3. The preview window

Only for a move that spawns shots; for any other move the window stays as it is.

- **Stage.** The picture becomes one game screen wide, with a ground line. The attacker is drawn at its position for the tick (or at its start position when the run does not know it), each shot's sprite at its position, and the dummy at D. A shot with no sprite is drawn as an outline of its boxes with its name.
- **Boxes.** A "Boxes" switch draws the shots' attack boxes and the dummy's body boxes in the editor's box colours. On a contact tick the two boxes that met are filled.
- **Timeline.** The strip runs to the last tick of the longest track. A line marks where the move itself ends. Under the strip, one thin lane per shot runs from its spawn to its end; a lane is hatched over ticks where the position is unknown, and each contact is a mark on the lane. The end of a lane is labelled with how the track ended.
- **Status line.** It adds the shots alive on the tick and, on a contact tick, which shot met the dummy with which box.
- **The dummy's distance.** Dragging the dummy left or right changes D; the distance is shown while dragging and the preview is rebuilt on release. The dummy stays on the ground. D is kept for the session, and a "Reset distance" button restores the default.
- **Shots switch.** Off hides shots, lanes and the dummy.

### 4. The Projectiles tab

A fourth inspector tab, added when the selected move has shots and removed when it has none. One block per shot, read-only:

- its name (the set routine and the source file);
- when it appears: the spawn tick from the preview model when the move is modeled, and the frame that carries the spawn flag;
- its animation: the shot's states with their frame counts, and a small strip of its sprites;
- its hitboxes: the attack box of each frame that has one;
- its properties: the attack row it uses, and the fields its set routine writes (`routine_run_shot_master_writes`), each with its `file:line`;
- **Go to shot**: selects the shot's `fx` row in the move tree, where it is edited;
- **Show with the move**: opens the preview with this shot highlighted.

Selecting a block while the preview is open highlights that shot's lane and sprite.

## Calls made by the designer (the user can change them)

- The dummy and the lanes appear only for moves that spawn shots.
- The default D is the distance between the two fighters at the start of a round, read from the game's source.
- The tail limit is 600 ticks.
- Horizontal drag only; the rebuild happens on release, not while dragging.
- The Projectiles tab shows the spawn tick only when the move is modeled; otherwise it shows the spawn frame alone.

## Stages

1. **Coverage, before any window work.** The track recording of part 1, and a C program that writes one small report per character: for each modeled move that spawns shots, the shots, the ticks with a known position out of the ticks alive, and how each track ended. The numbers go to the user. They decide how much work on following shot flights is needed before the view is worth building, and which characters come first.
2. **Dummy and contacts** (part 2).
3. **The preview window** (part 3).
4. **The Projectiles tab** (part 4). It does not depend on stages 2 and 3 except for its two links to the preview, so it can be built in parallel with them.

## Checks

- New tests are in C, in `tools/c/tests` and `tools/c/editor/tests`, and test behaviour.
- Accepted on real data: at least one ordinary fireball, one beam, one move with several shots and one shot without a sprite, chosen from the stage 1 reports. Cable's Viper Beam is the candidate for "no sprite"; that it has none is not verified.
- The preview of a move without shots is compared before and after: equal spans, total and countdown marks.
- Each test is run once; the whole test program and the port's self-checks are not run for this work.

## Left to the builder

- The names and layout of the new records in `routine_run.h` and `move_preview.h`.
- Which fields `src/hit.c` writes on an attacking work at a hit, and how the stage sets them.
- How the fighter's position is taken when the float stage does not hold it.
- The drawing details of lanes, hatching and labels, within the editor's theme.
- Where the per-character coverage reports are written.

## Stage 1 results (2026-12-03)

Measured with `tools/c/build/shot_coverage` over the 56 characters without Abyss, at `v0.6.50.55.0`. The program writes one report per character; run it again to get them.

- 1955 moves are modeled, and 648 of them make at least one effect work. 473 make at least one shot from an `shl` file (a projectile); the rest make only works from `pls` files (the fighter's own effects, such as sparks).
- Of the 473 moves with a projectile: in 161 every projectile is followed to its end, in 204 at least one is, and in 27 every projectile has a horizontal position on every tick.
- Of 3136 projectile tracks, 918 end freed, 4 leave the screen, 17 are cut at 600 ticks and 2197 are lost. 74 moves have a shot that outlives the move.
- The vertical position is known on 74% of all shot ticks, the horizontal one on 26%. The cause is one gap: an ordinary preview run gives the fighter no horizontal position, so a shot placed from the fighter has none. Only the corner-whiff runs and the round-start case of three characters (`routine_run_run.c`, `preview_start_x`) set it. (Stage 1b closed this gap. It is not the cause of the 623 projectile tracks lost at `scr_in_x_ck`, as first written here: see below.)
- The other large reasons a projectile is lost: a name the run does not know (746 tracks; 432 of them are `SHL2F_02_SHAPE`, Silver Samurai), a call the run does not model (286), a branch on a value the run does not hold (223), a branch on a float (160).
- Ryu's plain Hadouken has no track: its set routine is lost on an argument the run does not hold (`animation`).

`U` lines (moves that are not modeled and have an effect state) came out as 0: no unmodeled move has a state flagged `effect`.

## Stage 1b results (2026-12-03)

Stage 1b (`v0.6.50.56.0`) takes the shots' positions from a second run with the fighter at its round-start x (`preview_anchor_start`), used only when that run plays the same move. Measured again with `shot_coverage`:

- The second run was made for 515 moves and played the same move in all of them. 123 moves already knew the fighter's x. 10 moves (8 throws, 2 Plasma Combos) go through preview paths that do not reach it.
- The horizontal position is known on 74% of all shot ticks (61758 of 82968; it was 26%), and on 77% of the projectiles' ticks.
- Of the 473 moves with a projectile, every projectile has a horizontal position on every tick in 132 (it was 27). In 105 moves every projectile is both followed to its end and placed on every tick.
- No track ends differently: still 2197 of 3136 projectile tracks lost. The 623 lost at `scr_in_x_ck` need the camera, not the shot: `rrx_screen_visibility` (`routine_run_effects_walk.c`) answers only in the corner-whiff camera, for shots it names, and for files marked anchored. An ordinary round-start camera and a general visibility test are not written.

