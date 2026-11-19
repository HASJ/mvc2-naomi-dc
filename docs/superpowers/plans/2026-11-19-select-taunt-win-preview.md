# Select-screen taunt and win-pose preview Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** When a side confirms a character on the select screen, its live preview plays the taunt, then a randomly chosen win pose, and resets on undo.

**Architecture:** A new `src/sel_pose.c` holds a per-character table (taunt number, list of win numbers) and a tiny lookup API. `src/select.c` adds a per-side sequence state to `sel_preview_update`, driving `pl_char_set` / `pl_char_move` on the existing `sel_preview_w[side]`. A Python unittest checks every table entry against the character data files.

**Tech Stack:** C (decomp, PC port build), Python `unittest` for the table check, headless port runs for visual verification.

**Spec:** `docs/superpowers/specs/2026-11-19-select-taunt-win-preview-design.md`

## Global Constraints

- Branch `feat/select-taunt-win`, worktree `.claude/worktrees/feat-select-taunt-win`, based on `main`.
- Change only `src/select.c`, the new `src/sel_pose.c` and `include/sel_pose.h`, the test, and docs. No change to fight code, `s_plXX.c` or `data/*.c`.
- The pick of a win pose must not call `Rnd()` (gameplay RNG, would change fight and replay determinism).
- The preview stays silent (`cg_se = 0`).
- Character ids are `0x00`..`0x3a` (59 slots, see `include/fighter.h`); the preview work's `load_type` is the id.
- The PC port is the build that matters. After every port build, run `cmake --install ports/build --prefix ports/build-dist` (CLAUDE.md), from the worktree, with `$env:PATH = 'C:\msys64\mingw32\bin;' + $env:PATH`.
- Headless runs start minimized and without focus (`.agent/rules/headless-test.md`).
- Commits are one logical change each; no Claude co-author trailer (user's global CLAUDE.md overrides the harness reminder).

## Review Focus

- Undo (START in assist step, back to the previous member): sequence stops, preview shows standing, re-confirm restarts from the taunt.
- Cursor moves to another character while highlighted: no stale taunt/win on the new character.
- Assist chosen before the sequence ends: preview goes away without leaving a frozen or wrong pose.
- Character with a missing or invalid taunt or win entry: stays standing, never reads past the animation table.
- Character swapped by the time-out auto-pick (`sel_w.sel_timer == 0`): sequence still starts or is harmlessly skipped.
- Two sides confirming at once: each side's sequence and random pick are independent.

---

### Task 1: Pose table, lookup API, and table check

**Files:**
- Create: `src/sel_pose.c`, `include/sel_pose.h`
- Test: `tools/test_sel_pose.py`

**Interfaces:**
- Produces (in `include/sel_pose.h`):
  - `#define SEL_POSE_NONE ( -1 )`
  - `Sint8 sel_pose_taunt( Uint8 type );` returns the `Char_Extra` number of the taunt for character id `type`, or `SEL_POSE_NONE` (also for `type >= 0x3b`).
  - `Uint8 sel_pose_win_count( Uint8 type );` the number of distinct `Char_Win` numbers, 0 if none.
  - `Sint8 sel_pose_win( Uint8 type, Uint8 idx );` the `idx`-th win number, `SEL_POSE_NONE` if `idx >= sel_pose_win_count( type )`.

- [ ] **Step 1: Write the failing test** in `tools/test_sel_pose.py` (`unittest`, run from `tools/` like the editor tests). It parses `../src/sel_pose.c`'s table rows (one `/* 0xNN */ { taunt, { w0, w1, ... } },` per character) and `../data/char_NN.c`, and asserts:
  - `test_table_has_all_59_rows`: ids `0x00`..`0x3a` each appear exactly once, in order.
  - `test_taunt_in_extra_table`: for each row with a taunt `t`, `0 <= t < len(plNN_extra_tbl)` and `plNN_extra_tbl[t]` is not `0`.
  - `test_wins_in_win_table`: for each win `w`, `0 <= w < len(plNN_win_tbl)`, `plNN_win_tbl[w]` is not `0`, and a character's wins are distinct.
  - `test_every_character_has_a_taunt`: every row's taunt is not `-1` unless the row carries a comment `/* no taunt: <reason> */`.
  `len(plNN_extra_tbl)` is the count of comma-separated entries in `const Sint32 *const plNN_extra_tbl[] = { ... };` of `data/char_NN.c` (see `data/char_00.c:219` for the win table's form; the win table ends with a `0` terminator that is not an entry).

- [ ] **Step 2: Run it to see it fail**
  Run: `python -m unittest test_sel_pose` (cwd `tools/`). Expected: FAIL, `src/sel_pose.c` does not exist.

- [ ] **Step 3: Build the table in `src/sel_pose.c`.** Fill all 59 rows. For each character `NN`, in `src/s_plNN.c`: the taunt is the `Char_Extra` number in `sp_chouhatsu` (cross-check `plNN_sp_chouhatsu` in `include/plNN_def.h`); the wins are every distinct `Char_Win` number the character's `plNN_win` routine can set for a KO win (`src/s_pl00.c:950-970` is the shape: a `win_ko_tbl` of numbers; `src/s_pl01.c:1216-1265` is another). Skip a win number whose animation needs effect objects to make sense (e.g. `src/pls09_03.c`) and note it in a trailing comment. Where a character has no taunt (check `sp_chouhatsu` and whether the character has a `pl_chouhatsu_ck` call), use `SEL_POSE_NONE` with the `/* no taunt: ... */` comment. Implement the three functions in `include/sel_pose.h` / `src/sel_pose.c`. Table shape: `static const struct { Sint8 taunt; Uint8 n; Sint8 win[6]; } sel_pose_tbl[59]`.

- [ ] **Step 4: Run the test to see it pass**
  Run: `python -m unittest test_sel_pose -v` (cwd `tools/`). Expected: 4 tests PASS. Investigate any character that fails rather than loosening the test.

- [ ] **Step 5: Commit** `src/sel_pose.c include/sel_pose.h tools/test_sel_pose.py` as `select: add per-character taunt and win pose table`.

### Task 2: The preview sequence in `select.c`

**Files:**
- Modify: `src/select.c` (preview state near line 194, `sel_preview_set` line 227, `sel_preview_update` line 278)

**Interfaces:**
- Consumes: `sel_pose_taunt`, `sel_pose_win_count`, `sel_pose_win` from Task 1; `pl_char_set`, `pl_char_move` (`Sint8`, `< 0` at an animation's end); `Char_Extra`, `Char_Win`, `Char_Stand` (`include/pl_def.h`).
- Produces (static, in `select.c`): `static Uint8 sel_pose_phase[2]` (0 standing, 1 taunt, 2 win), `static Uint32 sel_pose_seed` and `static Uint8 sel_pose_rand( Uint8 n )` returning `0..n-1` from a select-local xorshift32 seeded from `Sys->game_timer0` (never `Rnd()`).

- [ ] **Step 1: Add the state and `sel_pose_rand`.** Reset `sel_pose_phase[]` to 0 wherever `sel_preview_active[0] = sel_preview_active[1] = 0` is reset (lines 486 and 2042) and in `sel_preview_set` when a new character is loaded (`sel_preview_type[side] != type`).

- [ ] **Step 2: Drive the sequence in `sel_preview_update`.** Where `pl_char_move( &sel_preview_w[side] )` runs today, decide per side:
  - `confirmed` is true when `pw->routine_0 == 6` and `pw->routine_1 >= 2` (the colour is already `cw->load_color` there, line 292).
  - If not `confirmed` and `sel_pose_phase[side] != 0`: set phase 0 and `pl_char_set( w, Char_Stand, 0 )`.
  - If `confirmed` and phase is 0, and `sel_pose_taunt( type ) != SEL_POSE_NONE`: phase 1 and `pl_char_set( w, Char_Extra, taunt )`.
  - If phase is 1 and `pl_char_move( w ) < 0`: pick `i = sel_pose_rand( sel_pose_win_count( type ) )`; phase 2 and `pl_char_set( w, Char_Win, sel_pose_win( type, i ) )`. If the character has no win numbers, return to phase 0 with `Char_Stand, 0`.
  - Phase 2 just keeps calling `pl_char_move` (the win pose loops on its own `*_loop` frames).
  - A character with no taunt but with wins goes straight to phase 2.
  Keep `sel_preview_w[side].cg_se = 0` and `sprite_tex_set` as they are.

- [ ] **Step 3 (build): port build and install.** From the worktree: `cmake --build ports/build` then `cmake --install ports/build --prefix ports/build-dist`. Expected: builds clean; `src/sel_pose.c` is picked up by the glob (re-run the CMake configure if the glob is cached: `cmake -S ports -B ports/build`).

- [ ] **Step 4: Commit** `src/select.c` as `select: play taunt then a random win pose in the confirmed preview`.

### Task 3: Headless verification and notes

**Files:**
- Modify: `docs/superpowers/specs/2026-11-19-select-taunt-win-preview-design.md` (record characters that were left out)

- [ ] **Step 1: Confirm and watch.** From `ports/build-dist/`, run the arcade build headless (minimized, no focus) with `MVC2_UNLOCK=1`, `MVC2_PRESS` that enters the select screen, moves to a character, confirms (`b1`), then waits, and `MVC2_SHOT` frames spaced through the taunt and into the win pose. Expected: shot frames show the confirmed character standing, then in a taunt pose, then in a win pose.

- [ ] **Step 2: Undo.** Repeat with START (`start`) pressed after the confirm. Expected: the next shot shows the character standing; confirming again shows the taunt again.

- [ ] **Step 3: Randomness.** Repeat confirm for a character with several win numbers (Ryu `0x00`) three times with different start frames. Expected: at least two different win poses across the runs. Check `ports/build-dist/mvc2.log` shows no stub hits caused by the change.

- [ ] **Step 4: Spot check.** Check a handful of others, including a character that was skipped for needing effect objects, and the Dreamcast run (`--dc`). Record any character left standing or taunt-only in the spec's "Left to the builder" section.

- [ ] **Step 5: Commit** the spec update as `docs: record select pose verification`.
