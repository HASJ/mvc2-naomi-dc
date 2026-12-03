# Shot tracks and coverage (stage 1 of the projectiles view) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The preview model of a move holds one track per shot it spawns (where the shot is on each tick and how it ended), and a program reports, per character, on how many ticks the runner knows a shot's position.

**Architecture:** The effects stage of the runner records every live shot work after each pass and closes its track when the work is freed, dropped or cut. After the fighter's move ends, a tail keeps stepping the shot works alone. `move_preview_from_run` copies the tracks into `MovePreview` on the preview's tick clock. A command program walks every move of a character and writes the coverage.

**Tech Stack:** C (gcc in `C:\msys64\mingw32\bin`), CMake + Ninja, the test runner `tools/c/tests/runner.c`.

**Spec:** `docs/superpowers/specs/2026-12-03-move-projectiles-view-design.md` (stage 1 only; stages 2 to 4 get their own plans after the user has seen the coverage numbers).

## Global Constraints

- New code and tests are C. No Python, no C++.
- A position that the run does not know is recorded as unknown. Nothing is guessed or interpolated.
- All recording happens only when `m->preview` is set. A run without it does the same work and gives the same result as before.
- For every move, the preview's `spans`, `total`, `countdowns` and every other existing field of `MovePreview` stay equal to what they are before this plan. The tail never makes a modeled move fail.
- Abyss is out of scope: character ids `0x18`, `0x19` and `0x1a` are skipped by the program and not tested.
- The tail limit is 600 ticks.
- Reports are one small file per character, never one file for all.
- Workers do not commit, tag or move branches. The supervisor commits each task, with `tools/c/build/mod_version bump minor` and the version at the start of the subject.
- Build from `tools/c`: `$env:PATH = 'C:\msys64\mingw32\bin;' + $env:PATH`, then `cmake --build build`. Run one suite with `build/tools_c_tests.exe <suite name>`. Run each suite once. Never run the whole `tools_c_tests.exe` and never the port's `--X-check` runs.
- Write code in small steps that compile: build after each step.

## Review Focus

- A move that spawns no shot: `shots.n == 0`, `tail == 0`, and no dummy data appears. Tested in Task 1.
- A shot whose routine the stage cannot follow: its track ends `LOST` with a reason text, and the move is still modeled. Tested in Task 1 (invariant over every track) and counted in Task 3's report.
- A shot that outlives the move: its track goes on past `total` and ends, or is `CUT` at 600 ticks. Tested in Task 2.
- A move with its own hand-written tail (Hyper Grav, Heal): the general tail does not run a second time. Tested in Task 2.
- A hyper flash in the middle of a move: shot ticks map to the first preview tick of their call, and no tick is given twice. Tested in Task 1 on Shinkuu Hadouken.

---

### Task 1: Shot tracks from the run to the preview

**Files:**
- Modify: `tools/c/lib/routine_run.h` (new records, two fields in `RrRoutineRun`)
- Modify: `tools/c/lib/routine_run_effects.h` (`RrxWorkFx`, `RrxFx`)
- Modify: `tools/c/lib/routine_run_effects.c` (`rrx_work_new`, `rrx_lose`)
- Modify: `tools/c/lib/routine_run_effects_walk.c` (`rrx_on_spawn`, `rrx_c_work_free`, the screen checks, `rrx_after_fighter`, `rrx_result`)
- Modify: the file that holds `routine_run_result_free` (find it with grep)
- Modify: `tools/c/lib/move_preview.h`, `tools/c/lib/move_preview.c`
- Test: `tools/c/tests/test_shot_tracks.c` (new suite `shot_tracks`)

**Interfaces:**
- Consumes: `rrf_fget(m, w, "pos.x")` (the float stage's reader), `rrx_alive`, `RrWork.cur`, `m->tick`, `m->preview`.
- Produces, in `routine_run.h`:

```c
typedef enum RrShotEnd {
    RR_SHOT_OPEN = 0,     /* the run stopped with the shot alive */
    RR_SHOT_FREED,        /* the shot's own code freed the work */
    RR_SHOT_LEFT_SCREEN,  /* freed in a pass in which its screen check answered 0 */
    RR_SHOT_LOST,         /* the stage dropped the work; why holds the reason */
    RR_SHOT_CUT           /* the tail limit was reached (Task 2) */
} RrShotEnd;
typedef struct RrShotTick {
    int32_t tick;         /* the run's call number, 1-based; past RrRoutineRun.total in the tail */
    int32_t row, box_no;  /* the animation row on screen and its frame box; -1 when no animation is set */
    bool x_known, y_known;
    float x, y;           /* pos.x and pos.y; meaningless when not known */
    int8_t dir;           /* disp_dir, or -1 when not known */
} RrShotTick;
typedef struct RrShotTrack {
    CalcSym stem;         /* "shl00_00" */
    CalcSym set_func;     /* the set routine that was running when the work was made; NULL outside one */
    int32_t spawn_tick, end_tick;
    RrShotEnd end;
    CalcSym why;          /* the reason of RR_SHOT_LOST, interned; NULL otherwise */
    VEC(RrShotTick) ticks;
} RrShotTrack;
typedef struct RrPosTick { int32_t tick; bool x_known, y_known; float x, y; } RrPosTick;
/* in RrRoutineRun: */
    VEC(RrShotTrack) shot_tracks;
    VEC(RrPosTick) fighter_pos;
```

- Produces, in `move_preview.h`:

```c
typedef struct { int32_t tick, row, box_no; bool x_known, y_known; float x, y; int dir; } MovePreviewShotTick;
typedef struct {
    const char *stem, *set_func, *why;  /* interned; set_func and why may be NULL */
    int32_t first_tick, last_tick;      /* 0-based preview ticks, inclusive */
    RrShotEnd end;
    VEC(MovePreviewShotTick) ticks;
} MovePreviewShot;
typedef struct { int32_t tick; bool x_known, y_known; float x, y; } MovePreviewPos;
/* in MovePreview: */
    VEC(MovePreviewShot) shots;
    VEC(MovePreviewPos) fighter_pos;
    int32_t tail;  /* preview ticks after total on which a shot is still alive; 0 without one */
```

- [ ] **Step 1: Write the failing test** `tools/c/tests/test_shot_tracks.c`, suite `suite_shot_tracks`. Load Ryu (`0x00`) and build the editor moves the way `tools/c/tests/test_preview_effect_lifecycle.c:27-41` does. Two cases:

```c
/* (a) Ryu's hyper whose label starts with "Shinkuu Hadouken", category "Hypers": it is modeled and has a shot. */
CHECK_INT_EQ(status, MOVE_PREVIEW_MODELED);
CHECK(p.shots.n >= 1);
for (size_t i = 0; i < p.shots.n; i++) {
    const MovePreviewShot *s = &p.shots.v[i];
    CHECK(s->stem && !strncmp(s->stem, "shl00_", 6));
    CHECK(s->ticks.n >= 1);
    CHECK(s->first_tick >= 0 && s->first_tick < p.total + p.tail);
    CHECK(s->first_tick == s->ticks.v[0].tick);
    CHECK(s->last_tick == s->ticks.v[s->ticks.n - 1].tick);
    for (size_t k = 1; k < s->ticks.n; k++) CHECK(s->ticks.v[k].tick > s->ticks.v[k - 1].tick);
    CHECK((s->end == RR_SHOT_LOST) == (s->why != NULL && s->why[0] != 0));
}
CHECK(p.fighter_pos.n >= 1 && p.fighter_pos.n <= (size_t)p.total);
for (size_t k = 1; k < p.fighter_pos.n; k++) CHECK(p.fighter_pos.v[k].tick > p.fighter_pos.v[k - 1].tick);
/* (b) the first modeled move of category "Normals": no shot at all. */
CHECK_INT_EQ(q.shots.n, 0);
CHECK_INT_EQ(q.tail, 0);
```

- [ ] **Step 2: Build and run** `build/tools_c_tests.exe shot_tracks`. Expected: it does not compile (`shots` is not a member of `MovePreview`).

- [ ] **Step 3: Add the records** of the Interfaces block to `routine_run.h` and `move_preview.h`. Free the new vectors in `routine_run_result_free` (each track's `ticks`, then the two vectors) and in `move_preview_free`. Build.

- [ ] **Step 4: Open and close tracks in the effects stage.** In `routine_run_effects.h` add `int32_t track; int32_t off_screen_tick;` to `RrxWorkFx` (`-1` and `0` at creation) and `VEC(RrShotTrack) tracks; CalcSym cur_set;` to `RrxFx`.
  - `rrx_work_new`: when `m->preview` and the kind is `RRX_W_SHL`, `RRX_W_SHL_ST`, `RRX_W_PLS` or `RRX_W_PLS_ST`, push a track (`stem`, `set_func = fx->cur_set`, `spawn_tick = m->tick`, `end = RR_SHOT_OPEN`) and store its index in the work. A damage work (`RRX_W_DM`) gets no track.
  - `rrx_on_spawn`: set `fx->cur_set = name` around its `rrx_in_file_call` and put the old value back after it.
  - The screen checks (`rrx_c_scr_in_x_ck`, `rrx_c_scr_in_y_ck`, `rrx_preview_scr_in_ck`): when the answer for an effect work is the integer 0, set that work's `off_screen_tick = m->tick`.
  - `rrx_c_work_free`: before `rrx_unlink`, close the work's open track with `RR_SHOT_LEFT_SCREEN` when `off_screen_tick == m->tick`, else `RR_SHOT_FREED`; `end_tick = m->tick`.
  - `rrx_lose`: close the work's open track with `RR_SHOT_LOST`, `why = calc_sym(why)`, `end_tick = m->tick`.
  A track is closed once; a later close of the same track changes nothing. Build.

- [ ] **Step 5: Record each pass.** At the end of `rrx_after_fighter`, when `m->preview`: push one `RrPosTick` for `m->fighter`, and one `RrShotTick` for each work of `rrx_alive` that has a track. `x_known` is true when `rrf_fget` gives a `CV_F32` and the field is not in the work's `poisoned` set; the same for `pos.y`. `row` is `w->cur`; `box_no` is the row's frame box number, taken the way `RrRunTick.box_no` is filled. `dir` is `disp_dir` when it is a known integer, else `-1`. `rrx_result` moves `fx->tracks` and the fighter records into the result. Build.

- [ ] **Step 6: Copy into the preview.** In `move_preview_from_run`, allocate `starts` also when the run has tracks. A run tick `r <= run->total` becomes preview tick `starts[r - 1]`; a run tick past the total becomes `out->total + (r - run->total - 1)`. Fill `out->shots`, `out->fighter_pos` and `out->tail` (the largest preview tick of any shot record, minus `out->total - 1`, not below 0). `first_tick` and `last_tick` come from the first and last record. Build.

- [ ] **Step 7: Run** `build/tools_c_tests.exe shot_tracks`. Expected: `shot_tracks: N checks, 0 failures`.

- [ ] **Step 8: Run once** `build/tools_c_tests.exe preview_roster`. Expected: 0 failures. It compares the spans of every modeled move with the frozen baseline, which proves the existing preview did not change. It takes minutes: run it in the background and do not repeat it.

- [ ] **Step 9: Report** to the supervisor: the files changed, the two suites' result lines, and anything not verified. The supervisor commits.

### Task 2: The tail after the move ends

**Files:**
- Modify: `tools/c/lib/routine_run_effects_walk.c` (new `rrx_shot_tail`), `tools/c/lib/routine_run_effects.h` (its declaration)
- Modify: `tools/c/lib/routine_run_run.c` (the `RS_MOVE_END` branch, near line 562)
- Test: `tools/c/tests/test_shot_tracks.c`

**Interfaces:**
- Consumes: Task 1's tracks; the static `rrx_frame` of `routine_run_effects_walk.c`.
- Produces:

```c
#define RRX_TAIL_LIMIT 600
/* Steps the shot works alone after the fighter's move ended at call t. Never fails the run. */
void rrx_shot_tail(RrMachine *m, int32_t t);
```

- [ ] **Step 1: Write the failing test** in `suite_shot_tracks`. Two cases:

```c
/* (c) Shinkuu Hadouken again: no track is left open, and a track that outlives the move is in the tail. */
for (size_t i = 0; i < p.shots.n; i++) {
    CHECK(p.shots.v[i].end != RR_SHOT_OPEN);
    CHECK(p.shots.v[i].last_tick < p.total + RRX_TAIL_LIMIT);
    if (p.shots.v[i].end == RR_SHOT_CUT) CHECK_INT_EQ(p.shots.v[i].last_tick, p.total + RRX_TAIL_LIMIT - 1);
}
CHECK(p.tail >= 0 && p.tail <= RRX_TAIL_LIMIT);
/* (d) Magneto (0x2c), the special whose label starts with "Hyper Grav": it has its own tail, so
 *     the general one must not run: no track carries the general tail's mark. */
CHECK_INT_EQ(g.grav.present, 1);
for (size_t i = 0; i < g.shots.n; i++) CHECK(g.shots.v[i].end != RR_SHOT_CUT);
```

Before writing case (d), read `tools/c/tests/test_preview_grav.c` for how the Hyper Grav move is found and built, and use the same lookup.

- [ ] **Step 2: Run** `build/tools_c_tests.exe shot_tracks`. Expected: case (c) fails on `end != RR_SHOT_OPEN` for a shot alive at the move's end, or does not compile (`RRX_TAIL_LIMIT`).

- [ ] **Step 3: Implement `rrx_shot_tail`.** It does nothing unless `m->preview` is set, `m->fx` has a linked work with a track, and none of these is set: `m->grav`, `m->bee`, `m->maximum`, `m->preview_coil`, `m->preview_heal_partner`, `m->preview_throw_target`, `m->preview_combo_target`. It saves `fx->has_box_tick`, `box_tick`, `box_in_freeze`, `has_lost_attack_tick`, `lost_attack_tick` and the lengths of `hits`, `resets` and `reset_attrs`, and puts them back at the end, so every other field of the result is the same with and without the tail. Then for `k = 1 .. RRX_TAIL_LIMIT`: set `m->tick = t + k`, call `rrx_frame(m, fx, false, false)`, record the pass as Task 1 step 5 does (shots only, no fighter record), and stop when no linked work with a track is left. A status other than `RS_OK` from `rrx_frame` drops every work still alive with `rrx_lose` (the reason is the error's text), clears `routine_run_err` and stops the loop. After the loop, every track still open is closed with `RR_SHOT_CUT`, and `m->tick` goes back to `t`.

- [ ] **Step 4: Call it** in `routine_run_run.c`, in the `RS_MOVE_END` branch after the last of the special cases there and before the run's result is taken. Build.

- [ ] **Step 5: Run** `build/tools_c_tests.exe shot_tracks`. Expected: 0 failures.

- [ ] **Step 6: Run once, in the background,** `build/tools_c_tests.exe preview_roster`, and once `build/tools_c_tests.exe preview_effect_lifecycle preview_grav`. Expected: 0 failures in each.

- [ ] **Step 7: Report** to the supervisor as in Task 1. The supervisor commits.

### Task 3: The coverage program and the first numbers

**Files:**
- Create: `tools/c/cmd/shot_coverage.c` (CMake builds one program per file in `cmd/`)
- Modify: `tools/c/README.md` (the list of programs)

**Interfaces:**
- Consumes: `MovePreview.shots`, `MovePreview.tail`, `move_preview_build_editor_status`, and the character loop of `tools/c/tests/test_preview_roster.c:83-103`.
- Produces: `shot_coverage [--out DIR] [ID ...]`. `ID` is a character id in hex; without one it walks every character except `18`, `19` and `1a`. `DIR` defaults to `tools/c/build/shot_coverage`. The repository root is found the way `tools/c/cmd/gen_movelists.c` finds it.

- [ ] **Step 1: Write the program.** For each character it writes `DIR/shot_coverage_<id, two hex digits>.txt`, tab-separated, one record per line:
  - `M  category  label  input  total  tail  shots`: a modeled move with at least one shot;
  - `S  stem  set_func  first_tick  last_tick  alive  x_known  y_known  both_known  end  why`: one line per shot under its move; `alive` is the number of records, the three counts are records with that position known, `end` is one of `open`, `freed`, `left_screen`, `lost`, `cut`;
  - `U  category  label  input  status  reason`: a move that is not modeled and has at least one state with `effect` set;
  - `T  modeled_moves  moves_with_shots  unmodeled_moves_with_fx  shots  alive  both_known  freed  left_screen  lost  cut  open`: the character's totals, last line.
  It prints each character's `T` line, with the id in front, to standard output, and writes the same lines to `DIR/summary.txt`.

- [ ] **Step 2: Build, then run it for Ryu:** `build/shot_coverage.exe 00`. Expected: exit 0, `tools/c/build/shot_coverage/shot_coverage_00.txt` exists, it has an `M` line for Shinkuu Hadouken followed by at least one `S` line, and the `T` line's counts equal the sums of the lines above it. Check the sums by reading the file.

- [ ] **Step 3: Add the program to `tools/c/README.md`**: what it measures, its arguments and where it writes.

- [ ] **Step 4: Run it once for every character, in the background:** `build/shot_coverage.exe`. Expected: exit 0 and one file per character besides Abyss. It walks every move of the roster, so it takes minutes.

- [ ] **Step 5: Report** to the supervisor: the `summary.txt` lines, the ten most frequent `why` texts of lost shots with their counts, and the number of `U` lines. The supervisor commits and takes the numbers to the user.
