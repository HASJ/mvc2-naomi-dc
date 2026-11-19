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

## Left to the builder
- The exact table values and how to extract them.
- How to detect "this is the confirmed character" robustly (`routine_1`, `pw->timer1`, `load_type`).
- Characters whose win pose does not end or looks wrong without its effect objects: leave them standing or taunt-only, and list them.
- Whether the 3DS and Dreamcast paths (`TARGET_DC`, `__3DS__`) need the same table gate.
- Verification: build with the PC port, install into `ports/build-dist/`, and run headless with `MVC2_PRESS` to confirm and undo a pick, taking `MVC2_SHOT` frames.
