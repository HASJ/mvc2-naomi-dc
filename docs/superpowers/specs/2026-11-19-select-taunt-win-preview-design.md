# Select-screen preview: taunt, then win pose

Status: approved (user set it as the goal on 2026-11-19, with random win poses). Size: small change (`src/select.c` plus a new `src/sel_pose.c` holding the table).

## Intent
When a player confirms a character on the select screen, that character's live preview plays its taunt and then its win pose, instead of standing idle. It is flavour for the select screen only.

## Goals
- Confirming a character (`sel_pl_pick_char` -> `routine_1 = 2`) starts: taunt, then win pose, then keep playing the win pose's own loop.
- Undoing resets it. START in the assist step, going back to the previous member, or moving the cursor to another character drops the sequence and shows the highlighted character standing again. Confirming again restarts from the taunt.
- The sequence never blocks input. If the player chooses the assist (or the preview otherwise goes inactive) before it finishes, the preview simply goes away, as it does today.
- Silent, like the existing preview (`cg_se = 0`).

## Non-goals / anti-goals
- No change to fight code, character routines (`s_plXX.c`) or character data.
- No effect objects (e.g. Iceman's win flash, `pls09_03.c`); only the character's own animation.
- Not at match start, and no new waiting. It must not delay the select flow.
- Must not break the preview's existing behaviour while a character is merely highlighted.

## Constraints
- The preview work (`sel_preview_w[side]`) is a bare `memset` PLAYER_WORK with no `pl_tbl`, target or effect works, so character routines cannot run on it.
- Taunt and win animation numbers live inside each character's own code, so they need a table.
- The preview is only active while a side's `routine_0` is 4..9 (`sel_preview_update`).
- PC port is the build that matters; verify with a headless run, not the SHA-1 line.

## Approaches considered
1. **Per-character table** (chosen), in a new `src/sel_pose.c` with the sequence in `select.c`. Table of the taunt number and the win numbers for the 59 characters, played with `pl_char_set(w, Char_Extra, taunt)` then `pl_char_set(w, Char_Win, win)`, advanced by `pl_char_move`. Contained; costs missing effects.
2. Run each character's real routines on the preview work. Faithful, but needs the fight engine's state on the select screen. Rejected.
3. Read the numbers from character data at load. The data has no taunt/win marker, so it still needs a table. Rejected.

## Design
- Per-side preview sequence state: `none` (standing), `taunt`, `win`. A small per-side record of which character/colour/member the sequence belongs to.
- Start condition: side's `routine_0 == 6` (pick), `routine_1 >= 2`, and the preview character is the confirmed one. Anything else (including `routine_1 < 2`, a different character, or the preview going inactive) resets the state to `none` and the preview to `Char_Stand, 0`.
- Advance each frame in `sel_preview_update`, where `pl_char_move` is already called. `pl_char_move` returns `< 0` when an animation reaches its end, and it has already jumped to the animation's `loop_ofs` (`src/pl_char.c:97`). On `< 0` from the taunt, `pl_char_set` the win pose. In the win phase just keep calling `pl_char_move`: win poses loop on their `*_loop` frames, exactly as `win_move` does in the fight.
- Table: per character id `00`..`3a`, the taunt number and a short list of win numbers (count plus up to N entries). On entering the win phase, one entry is picked at random. A character with no usable entry stays standing.
- Table built by reading each character's `sp_chouhatsu` (the `pl_char_set(pl_w, Char_Extra, N)` call) and its win routines (every `Char_Win, N` call, e.g. `s_pl01.c` uses 0, 1 and 2), then checked per character in a headless run with screenshots.

## Calls I made (change any)
- **Win pose with several variants (decided by the user, replaces my earlier call):** pick one at random each time the sequence starts. The table lists every win variant per character. The pick must not consume the game's gameplay RNG (it would change fight/replay determinism); use a select-local counter or `Sys->game_timer0`-based value instead.
- **End state:** the win pose keeps looping on its own loop frames; the preview does not return to standing.
- **Random pick:** the game's own win routines already pick at random (`s_pl00.c:951` uses `win_ko_tbl[Rnd() & 7]`, with duplicates weighting it; `s_pl01.c:1216` uses `game_timer0 & 1`). The preview picks uniformly among the distinct win numbers, not the game's weights.
- Reset on cursor move even before confirming (the preview already switches character then).

## Built and verified (2026-11-19)
- `src/sel_pose.c` holds the table (taunt group and number, up to 6 win numbers); `tools/test_sel_pose.py` checks every entry against `data/char_XX.c`. The taunt's group is not always `Char_Extra`: `Char_Special` (chars 01, 0c, 12, 13, 26, 29, 2f, 30, 34) and `Char_Win` (06, 14, 2c, 36) are used too, so the table stores the group.
- `select.c` runs the sequence in `sel_preview_update` through `sel_pose_move`. A taunt that never reports its end gives way to the win pose after 240 frames. The win pick uses a select-local xorshift generator, not `Rnd()`.
- Headless run (`mvc2dc.exe`, PC port, from a worktree build): confirming starts the taunt on the confirm frame and the win pose follows (Akuma `0x1e` taunt `Char_Extra 6`, then `Char_Win` 1, 0 or 2 on three runs with different confirm frames); START in the assist step returns the preview to standing and confirming again restarts the taunt (Ruby Heart `0x13`).
- **The assist-type plates cover the preview.** They slide in from the confirm frame and hide most of the preview within about 5 to 10 frames (see the headless shots: the taunt is visible at the confirm frame and gone behind the plates a few frames later). The sequence runs, but a player mostly cannot see it. Making it visible needs the plates or the preview to move, which this change does not do.

## Left out of the win list
Characters whose KO win is a scene of several animations and effects have no win numbers, so after their taunt they stand: 0b, 10, 12, 13, 17, 19, 1a, 1c, 1d. Character 34 has no win group of its own (its Char_Win group is its appear table). Characters without a taunt animation labelled in the data (0b, 18, 19, 1a) or whose taunts are rolling specials (23) skip the taunt. Win lists for 38 and 3a were read from the data labels only and were not checked in a headless run.

## Left to the builder
- The exact table values and how to extract them.
- How to detect "this is the confirmed character" robustly (`routine_1`, `pw->timer1`, `load_type`).
- Characters whose win pose does not end or looks wrong without its effect objects: leave them standing or taunt-only, and list them.
- Whether the 3DS and Dreamcast paths (`TARGET_DC`, `__3DS__`) need the same table gate.
- Verification: build with the PC port, install into `ports/build-dist/`, and run headless with `MVC2_PRESS` to confirm and undo a pick, taking `MVC2_SHOT` frames.
