# The move editor in C, stage 5 (Character, Assists & Timers, Movelist, Gauge tables): implementation plan

> **For the workers:** each task writes only its named files and never commits, stages, bumps `VERSION`, or tags
> without supervisor coordination. Each builds in its own directory outside the repo
> (`cmake -G Ninja -S tools/c -B <build> -DCMAKE_C_COMPILER=C:/msys64/mingw32/bin/gcc.exe`,
> `C:\msys64\mingw32\bin` first on `PATH`). Checkboxes: `[]` to do, `[/]` in progress, `[-]` deferred, `[x]` done.

**Status (2026-11-27): Stage 5 planned; waits for Stage 4 completion and Task 5.0 supervisor prep.**

**Goal:** The four non-Move workspaces of `move_editor.exe` are live and match the Python editor's layout, widgets,
tooltips, status messages, model updates, and undo/redo behaviour:
1. **Character** (`char_panel.c`): per-character movement/body properties, jump live readouts, air-dash family columns,
   routine constants and read-only rows, responsive 1/2/3-column grid layout, staged edits through `SrcStage`.
2. **Assists & Timers** (`app_assists.c`): per-slot assist move/level/type/entry-offset, THC hyper(s), variable counter
   row, timer/install rows (`Timer_Gauge_Set`), 500 ms spinbox debounce, `app_stage_op` with twin-routine confirmation,
   and Jump to Assist Move / Jump to THC Hyper navigation.
3. **Movelist** (`app_movelist.c`): Measure bar (calling the Stage 6 stub), Traits Tk `text` with native text undo,
   live `MovelistTable` listing every movelist row with inline cell editing, and Selected Move override fields/flags
   that rebuild `char_catalog`, `state_links`, and `editor_moves` in memory with undo/redo.
4. **Gauge tables** (`app_gauge.c`): global normal-whiff meter table (`atck_gauge_tbl`) with L/M/H/Ex spinboxes and
   Apply Normals updating in-memory state and undo stack.

Saving to disk (`save_all`, `_write_src_stage`, `_rebuild_editor_moves`), Measure & Update Movelist, Rebuild EXE,
Test in Game, and Backup/Git dialogs remain Stage 6 stubs (`Not built yet: <label>.`).

**Architecture:** `App` stays one flat struct in `tools/c/editor/app.h`, built from per-section `.inc` files. Task 5.0
(supervisor only) adds the missing cross-section prototypes to `app.h`, wires the four workspace builders in
`app_shell.c`, and settles the new `app_pick_primary_state` interface with the Stage 3 navigation owner. Tasks
5.1, 5.2, and 5.3 then run in parallel in separate worktrees on strictly disjoint file sets, each replacing its
stub `.c`, filling its `.inc`, and adding its test suite under `tools/c/editor/tests/`.

**Tech stack:** C11 (`-Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes -Wmissing-prototypes`), 32-bit MinGW GCC
(`C:/msys64/mingw32/bin/gcc.exe`, `-mfpmath=sse -msse2`), Tcl/Tk 8.6.18, CMake + Ninja, `-Wl,--large-address-aware`.

**Spec & inventories:**
- Design: `docs/superpowers/specs/2026-11-26-move-editor-c-design.md` (with Stage 1 & Stage 2 Tk 8.6 findings under
  `## Risks`)
- Whole-port plan: `docs/superpowers/specs/2026-11-27-move-editor-c-port-plan.md`
- Stage 5 inventories:
  - `docs/superpowers/specs/2026-11-27-move-editor-c-stage5-inventory-char_panel.md`
  - `docs/superpowers/specs/2026-11-27-move-editor-c-stage5-inventory-assists.md`
  - `docs/superpowers/specs/2026-11-27-move-editor-c-stage5-inventory-movelist.md`
  - `docs/superpowers/specs/2026-11-27-move-editor-c-stage5-inventory-gauge.md`

---

## Global constraints

- C11, 0 compiler warnings across all targets, no C++, no new Python, lines <= 120 columns.
- Only `tools/c/editor/tkc.c` includes `tcl.h` or `tk.h`; no Tcl script text in C outside `tkc.c` (only Tcl words via
  `TKC`/`TKW`/`TKC_TRY`/`tkc_list`).
- Non-ASCII literals MUST be written as explicit UTF-8 `\x` escapes with code-point comments:
  - Greek assist prefixes: `"\xCE\xB1"` (U+03B1 alpha), `"\xCE\xB2"` (U+03B2 beta), `"\xCE\xB3"` (U+03B3 gamma).
  - Stored-in arrow: `"\xE2\x86\x92"` (U+2192 rightwards arrow in `app_movelist.c`).
- No test shows a visible window (`tkc_new(true, ...)` withdrawn root) and no test opens a native modal dialog
  (`tkc_set_msg_hook` intercepts every `tkc_msg_*` call).
- Tests write only under `test_tmp()` (or never to disk); tests call `src_stage_set_temp_dir(test_tmp())` before
  loading characters so `SrcStage` mirrors stay inside `test_tmp()`. Tests NEVER touch
  `tools/move_editor/editor_state.json`, `tools/move_editor/move_overrides/`, `src/`, `data/`, or `ports/build-dist/`.
- Real-character tests load characters read-only with `app_load_char(app, cid, false)` and assert structural /
  library-computed invariants rather than hardcoded frame tables. Abyss (`0x18`, `0x19`, `0x1a`) is never a test
  character.
- Workers NEVER edit `app.h`, `app_shell.c`, `tools/c/README.md`, or `.agent/knowledge.json`; workers do NOT run Python
  tests or start the game.
- Ported tests keep their Python method name and cite the source class/file in a comment.
- The port copies the Python's behaviour, oddities included (recorded under `## Follow-ups (not in this plan)`).

---

## Review focus

1. **Panel rebuild and leak hygiene (whole-port Focus #3):** Assists & Timers rebuilds its inner widgets on refresh.
   Character rebuilds only on a forced refresh or a changed field signature, otherwise it preserves the widgets.
   On rebuild or destruction, drop section-owned variables (`tkc_var_drop`), remove custom traces
   (`tkc_var_untrace`), cancel pending `src_after` timers (`tkc_after_cancel`), and free callback contexts once.
2. **`app_vars_free` ownership interaction:** `app_vars_fields.inc` declares `assist_widgets`, `timer_vars`,
   `src_after`, `ov_vars`, `ov_flags`, `ov_widgets`. In `app_vars.c:325-329`, `app_vars_free` iterates
   `app->assist_widgets` and calls `smap_free(v.p); free(v.p);` on each entry. `app_assists_free` runs BEFORE
   `app_vars_free`: store only `StrMap *` in `app->assist_widgets` as Task 5.2 specifies. Free the inner maps once
   and leave the outer map empty for `app_vars_free`. The inner values are Tk variable names in this plan
   (the existing field comment says widget paths; the supervisor should reconcile it in Task 5.0).
3. **Number parsing and float formatting (whole-port Focus #4):** Character fields use `app_parse_int`,
   `app_parse_float`, and `pyfloat_format` (`"g"`, `".1f"`). Assist offset and timer use Python's base-10 parsing
   (`int(s.strip())`), refreshing silently on malformed input. `util_py_int(stripped, 10, &v)` covers supported
   inputs within `int64_t`; see Open decision 3 for the ranges and digit forms it cannot cover.
4. **Dangling pointers after override rebuild:** `app_apply_overrides_to_page` replaces `app->char_catalog`,
   `app->state_links`, and `app->editor_moves`. It MUST copy selection keys before freeing old data, swap only after
   new data builds cleanly, and re-index `app->em_by_key` and `app->cat_by_key` so move-tree clicks never dereference
   freed `EdMove` / `McMove` pointers.
5. **Undo/redo and `SrcStage` rollback:** `app_stage_op` pushes undo before staging, including on a twin retry only
   once. A normal result is staged only if `applied && written.n > 0`. For caught `SrcPatchError` refusals and
   no-ops, pop the snapshot and call `app_update_undo_buttons` as in Python. Refresh source panels on normal return
   after a stage exists. A different error escapes the Python callback (see Task 5.2).

---

## Not in this stage

- `app_save.c` (`app_save_all`, `_write_src_stage`, `_rebuild_editor_moves`, atomic C/BIN/override/gauge writes,
  unsaved prompt on close) — **Stage 6**.
- `app_jobs.c` (`app_measure_movelist`, `app_on_rebuild_exe`, background threads and progress bar) — **Stage 6**.
- `app_test_game.c` (`app_test_in_game`, `_prepare_temp_test_patch` including its `atck_gauge_tbl` temp patch) —
  **Stage 6**.
- `app_dialogs.c` (`app_open_backup_dialog`, `app_open_git_dialog`, backup restore re-parsing `atck_gauge_tbl`) —
  **Stage 6**.
- Every Stage 6 action reachable from a Stage 5 workspace (e.g. `Measure & Update Movelist` button in Movelist, `Save`
  toolbar button) calls its existing Stage 6 stub (`Not built yet: <label>.`).

---

## Assumed from stages 3 and 4

Stage 5 uses the declarations in `tools/c/editor/app.h`, its section field includes, and `app_fields.h`.
Task 5.0 owns the proposed new navigation interface.

**From `app_shell.c` (Stages 1–2):**
- Functions: `app_set_status`, `app_set_theme`, `app_char_label`.
- Fields: `tk`, `theme`, `repo_root`, `char_id`, `workspaces`, `ws_char`, `ws_assist`, `ws_movelist`, `ws_gauge`,
  `tips`, `var_sb_char`, `var_sb_dirty`.

**From `app_fields.c` (Stage 3, Task 3.3):**
- Functions: `app_parse_int`, `app_parse_float`, `scrollable_frame_new`, `scrollable_frame_path`,
  `scrollable_frame_inner`, `scrollable_frame_recolor`, `app_wire_field`, `app_field_focus_in`, `app_field_commit`,
  `app_field_escape`, `app_field_step`.

**From `app_vars.c` (Stage 3, Task 3.4):**
- Fields read/written: `char_data`, `char_catalog`, `bounce_rules`, `atck_gauge_tbl`, `state_links`, `current_move`,
  `editor_moves`, `src_stage`, `overrides`, `overrides_saved`, `ov_vars`, `ov_flags`, `ov_widgets`, `ov_loading`,
  `assist_widgets`, `timer_vars`, `src_after`, `current_editor_move`, `dirty_src_c`, `normal_whiff_dirty`,
  `undo_stack`, `redo_stack`, `scrollers`, `em_by_key`, `cat_by_key`, `tree_prefer`, `var_update_ml`,
  `var_sync_action_hit`, `var_whiff_normal[4]`, `n_whiff_normal`, `var_status`.

**From `app_nav.c` (Stage 3, Task 3.5):**
- Functions: `app_load_char`, `app_refresh_move_dropdown`, `app_refresh_version_dropdown`, `app_pick_editor_move`,
  `app_jump_to_state`, `app_refresh_statusbar`, `app_unsaved_areas`, `app_overrides_dirty`,
  `app_pick_primary_state` (proposed new in Task 5.0, subject to supervisor coordination with Task 3.5).
- Fields: `acts_meta` (`app_nav_fields.inc`).

**From `app_undo.c` (Stage 3, Task 3.6):**
- Functions: `app_push_undo`, `app_snapshot_free`, `app_update_undo_buttons`, `app_undo`, `app_redo`.

**From `app_keys.c` (Stage 3, Task 3.7):**
- Functions: `app_press_key` (used by `test_app_movelist.c` to verify `Ctrl+Z`/`Ctrl+Y` inside `txt_traits`).

**From Stage 4 (`app_dock.c`, `app_hit_data.c`, `app_cancel.c`):**
- `app_schedule_live_readout` (`app_dock.c`, called by `app_apply_overrides_to_page`).
- `app_sync_whiff_special_ui` (`app_hit_data.c`, called by `app_apply_normal_whiff_table`; resets each
  `var_whiff_normal[i]`, for `i < n_whiff_normal`, to the table entry or 0 if it is absent).
- `app_update_physics_readouts` (`app_cancel.c`, called by `app_apply_normal_whiff_table`).

**From Stage 6 (`app_jobs.c` stub):**
- `app_measure_movelist` (command of `btn_measure` in `app_movelist.c`; Stage 6 stub sets
  `"Not built yet: Measure & Update Movelist."`).

---

## Character change and undo semantics across the four workspaces

1. **What `app_load_char(app, char_id, prompt_dirty)` does (`app.py:2287-2345`):**
   - When `prompt_dirty` is true and `dirty_data || dirty_src_c || app_overrides_dirty(app)` (and `char_data != NULL`),
     asks `"Unsaved Changes"` / `"You have unsaved changes. Discard and switch character?"` via `tkc_msg_yesno`.
     If No, reverts `var_char` and leaves every workspace untouched.
   - If switching: clears `dirty_data`, `dirty_src_c`, `bounce_dirty`, `cancel_dirty`, `normal_whiff_dirty`,
     `edited_whiffs`, `undo_stack`, `redo_stack`, closes old `src_stage`, opens new `SrcStage(repo_root, char_id)`,
     loads `overrides_saved` and copies into `overrides`, rebuilds `char_catalog` and `editor_moves`.
   - Calls `app_refresh_src_panels(app, true)` (`app.py:2336`), which runs:
     1. `app_refresh_assist_panel(app)` — destroys and rebuilds all assist slots and timer rows for the new character.
     2. `app_refresh_character_panel(app, true)` — forces full rebuild of `char_box` for the new character.
     3. `app_refresh_statusbar(app)`.
   - Calls `app_refresh_override_panel(app)` (`app.py:2339`), which runs `app_refresh_movelist_table(app)`, refills
     `txt_traits` from `overrides`, and resets Selected Move fields/flags/notes.
   - **Gauge tables (`app_gauge.c`):** `atck_gauge_tbl` stays in memory across character changes. The switch clears
     `normal_whiff_dirty` and `dirty_src_c` (`app.py:2319-2322`). The normal-whiff UI sync copies the table into the
     existing spinbox variables, so applied values persist and any unapplied text may be overwritten when the
     newly selected action syncs the UI (`app.py:2420-2423,2708-2712,3975-3977`).

2. **What is inside `EditorSnapshot` (`app.py:2105-2133, 2135-2180`, Stage 3 Task 3.6):**
   - **Character (`char_panel.c`) & Assists/Timers (`app_assists.c`):** INSIDE `EditorSnapshot` via `src_ops`
     (`app->src_stage->ops`) and `dirty_src_c`. On restore, when the ops differ, reset through
     `bool src_stage_reset(SrcStage *st, const SrcOp *ops, size_t n, SrcPatchErr *err);` and call
     `app_refresh_src_panels(app, false)` (`app.py:2157-2159`). `SrcStageOpVec` stores wrappers with an `.op` member.
     Edits reach undo via `app_stage_op` calling `app_push_undo(app)`.
   - **Movelist (`app_movelist.c`):** INSIDE `EditorSnapshot` via deep-copied `overrides` (`pyjson_copy`). On restore,
     when `!pyjson_equal(snap->overrides, app->overrides)`, `app_restore_snapshot` copies `snap->overrides` and calls
     `app_apply_overrides_to_page(app)` (`app.py:2160-2162`). Edits reach undo via `commit_overrides` calling
     `app_push_undo(app)`. Note: `txt_traits` also has native Tk undo (`-undo 1 -maxundo 200`) for in-box typing before
     `<FocusOut>`.
   - **Gauge tables (`app_gauge.c`):** INSIDE `EditorSnapshot` via `atck_gauge_tbl`, `normal_whiff_dirty`, and
     `dirty_src_c` (`app.py:2119, 2122, 2125, 2149, 2152, 2155`). `app_restore_snapshot` restores `atck_gauge_tbl` and
     the dirty flags and calls `app_sync_hit_data_to_ui(app)` (which calls `app_sync_whiff_special_ui(app)`, resetting
     `var_whiff_normal[0..3]`). Edits reach undo via `app_apply_normal_whiff_table` calling `app_push_undo(app)`.

---

## Widget destruction and memory hygiene

Per `app.h:196-198`, `app_free(app)` can run before or after `tkc_free` (with no intervening events if App is
freed first). It makes no Tk calls except cancelling still-live timers. Each workspace has two cleanup paths:

1. **Workspace `<Destroy>` hook:** during normal Tk destruction, remove section traces, cancel pending timers,
   drop only section-owned Tk variables, release section-owned C allocations, and clear the corresponding handles.
   Let children with their own destroy hooks clean up before dropping the variables they use.
   - Note for `char_panel.c`: `app_wire_field` registers its own `tkc_on_destroy` on each spinbox to untrace
     `on_field_write` and free `AppField`. On rebuild (`clear_character_panel`), untrace `on_char_typed` FIRST, then
     `tkc_destroy` all children of `char_box` (letting `app_wire_field` clean up while variables still exist), then
     `tkc_var_drop` all field and jump variables, then free `AppCharField` structs.
   - `ScrollableFrame` is owned by its outer frame. Remove its entry from the non-owning `app->scrollers` vector
     when its frame is destroyed, so a later theme change cannot use a freed pointer. The hook must not dereference
     the already-freed frame object; keep the pointer only as an identity in the registration.
   - `MovelistTable` is owned by its frame. Clean up Movelist on destruction of its workspace page, including
     clearing the borrowed table, Traits, measure-button and field handles.
2. **Section free hook:** releases any remaining section-owned C state and only cancels live timer slots.
   `tkc_free` clears timer slots and suppresses callbacks, so this fallback also works if no `<Destroy>` hook ran.
   With App freed first, follow the `app_free` contract above. Destroy the widgets before freeing App in tests that
   exercise normal destroy hooks.

---

## Task dependency order and file structure

- **Sequential Prep (supervisor only):** **Task 5.0** (header, shell, and stub updates listed below).
- **Parallel Wave (after 5.0, three workers on disjoint files):**
  - **Task 5.1 (Abacus):** `tools/c/editor/char_panel_fields.inc`, `tools/c/editor/char_panel.c`,
    `tools/c/editor/tests/test_char_panel.c`
  - **Task 5.2 (Plug):** `tools/c/editor/app_assists_fields.inc`, `tools/c/editor/app_assists.c`,
    `tools/c/editor/tests/test_app_assists.c`
  - **Task 5.3 (Axle):** `tools/c/editor/app_movelist_fields.inc`, `tools/c/editor/app_movelist.c`,
    `tools/c/editor/app_gauge_fields.inc`, `tools/c/editor/app_gauge.c`,
    `tools/c/editor/tests/test_app_movelist.c`, `tools/c/editor/tests/test_app_gauge.c`
- **Final Verification (supervisor only):** **Task 5.4** (integrated build in `tools/c/build`, `test_shell.c` empty-page
  update if needed, single run of `tools_c_tests` & `move_editor_tests`, light/dark `PrintWindow` captures of all four
  workspaces on real characters, Stage 5 Tk 8.6 findings in design doc).

---

### Task 5.0: `app.h` and `app_shell.c` additions (supervisor)

**Files:**
- Modify: `tools/c/editor/app.h`
- Modify: `tools/c/editor/app_shell.c`
- Coordinate: `tools/c/editor/app_nav.c` with the Stage 3 navigation owner (Open decision 2).
- Modify before worker dispatch: `tools/c/editor/char_panel.c`, `tools/c/editor/app_assists.c`,
  `tools/c/editor/app_movelist.c`, `tools/c/editor/app_gauge.c` (new stubs only).
- Modify: `tools/c/editor/app_vars_fields.inc` (correct the `assist_widgets` inner-value comment).

**Exact additions to `tools/c/editor/app.h`:**

1. Add `#include "movelist_table.h"` in the `#include` block (alphabetical, between `"move_tree_view.h"` and
   `"pl_dat.h"`).

2. In `/* ---- the types the fields use ---- */` (before `typedef struct App`), add these new types:

```c
struct App;

/* One editable field of char_panel.c (char_fields: ident -> AppCharField *). The paths are borrowed from Tkc. */
typedef struct AppCharField {
    struct App *app;
    char *ident;          /* owned */
    const char *var;      /* Tk variable name (dropped on clear/destroy) */
    const char *widget;   /* ttk::spinbox path */
    AppField *field;      /* owned by widget */
    const char *equiv;    /* Muted.TLabel path, or NULL */
    const CharProp *prop; /* into app->char_cp; NULL for constants */
    const CharConstant *cnst; /* into app->char_cp; NULL for props */
} AppCharField;

/* One THC hyper row of an assist slot in app_assists.c (app.py:4561-4576). */
typedef struct AppAssistThcRow {
    int64_t key;        /* k: FdPersonalSite.slot, not the vector index */
    bool has_arg;       /* true when len(thc_keys) > 1 (Silver Samurai) */
    int64_t arg;        /* k when has_arg, else 0 */
    const char *mvar;   /* Tk variable name for move combobox */
    const char *lvar;   /* Tk variable name for level combobox */
} AppAssistThcRow;
```

3. Proposed new interface in the `app_nav.c` block, to be finalized before dispatch (Open decision 2):

```c
const McState *app_pick_primary_state(App *app, const McStatePtrs *states);
```

4. Replace the four Stage 5 prototype blocks (`app.h:357-378`) with the following. Unmarked declarations already
   exist with the same signatures. Each `/* new */` item is introduced by Task 5.0.

```c
/* ---- char_panel.c, stage 5: the Character workspace (char_panel.py, app.py:1884-1899) ---- */

int app_char_columns(int width); /* new */
void app_build_character_workspace(App *app, const char *page);
void app_refresh_src_panels(App *app, bool rebuild);
void app_refresh_character_panel(App *app, bool rebuild); /* new */
void app_char_layout(App *app, bool force, int width_override); /* new; <= 0 reads char_box width */
void app_char_panel_free(App *app);

/* ---- app_assists.c, stage 5: the Assists & Timers workspace (app.py:1900-1918, 4471-4762) ---- */

enum { APP_SRC_DEBOUNCE_MS = 500 }; /* new; SRC_DEBOUNCE_MS (app.py:186) */
void app_build_assist_workspace(App *app, const char *page);
void app_refresh_assist_panel(App *app); /* new */
void app_assist_changed(App *app, const char *slot, const char *field, bool has_entry, int64_t entry); /* new */
void app_timer_changed(App *app, const char *macro); /* new */
bool app_stage_op(App *app, const SrcOp *op); /* new */
void app_jump_to_assist_move(App *app, const char *slot); /* new */
void app_jump_to_macro(App *app, const char *macro, bool has_level, int64_t level); /* new */
void app_assists_free(App *app);

/* ---- app_movelist.c, stage 5: the Movelist workspace and overrides (app.py:1920-1929, 1950-2018, 4771-4934) ---- */

void app_build_movelist_workspace(App *app, const char *page);
void app_refresh_override_panel(App *app);
void app_refresh_movelist_table(App *app); /* new */
void app_apply_overrides_to_page(App *app);
void app_override_field_edited(App *app, const char *field); /* new */
void app_override_flag_edited(App *app, const char *flag); /* new */
void app_override_traits_edited(App *app); /* new */
void app_movelist_free(App *app);

/* ---- app_gauge.c, stage 5: the Gauge tables workspace (app.py:1931-1948, 4377-4384) ---- */

void app_build_gauge_workspace(App *app, const char *page);
/* app_apply_normal_whiff_table already exists in app_cancel.c (stage 4); app_gauge.c calls it. */
void app_gauge_free(App *app);
```

5. Add no-op definitions (return `false` from `app_stage_op`) for the new workspace prototypes in their four
   stub `.c` files. All three workers start from that same prep revision and keep the other workspaces' stubs.
   Change the comment on `app_vars_fields.inc`'s `assist_widgets` inner map to say Tk variable names.

6. In `tools/c/editor/app_shell.c`:
   - In `build_ui` (between the `workspaces add` loop and `tooltips_apply(app->tips, ".")`, matching
     `app.py:1155-1159`), ensure all four Stage 5 workspace builders are called:
     ```c
     app_build_character_workspace(app, app->ws_char);
     app_build_assist_workspace(app, app->ws_assist);
     app_build_movelist_workspace(app, app->ws_movelist);
     app_build_gauge_workspace(app, app->ws_gauge);
     ```
   - In `on_theme` (`app_shell.c:119-125`, matching `app.py:920-921`), stage 4 (Task 4.5) owns the scroller recolour
     loop; Task 5.0 only checks that this loop is there and adds nothing:
     ```c
     for (size_t i = 0; i < app->scrollers.n; i++)
         scrollable_frame_recolor(app->scrollers.v[i], theme_c(th, "bg"));
     ```

7. Settle and provide the navigation helper with the Task 3.5 owner before dispatch. It takes a nonempty state
   vector and returns a borrowed entry using the selection rule in `app.py:2593-2604`.

- [] **Step 1:** Apply the header, stub, shell, field-comment, and agreed navigation updates above.
- [] **Step 2:** Build and run `move_editor_tests.exe` once to verify 0 warnings and 0 failures before dispatching
  Tasks 5.1, 5.2, and 5.3 in parallel.

---

### Task 5.1: Character workspace (`char_panel.c`) — Abacus

**Files:**
- Replace: `tools/c/editor/char_panel_fields.inc`, `tools/c/editor/char_panel.c`
- Create: `tools/c/editor/tests/test_char_panel.c`

**Python sources (verified line ranges):**
- `tools/move_editor/char_panel.py:1-461` (whole file):
  - Constants & pure helpers: `18-76` (`_DIRS`, `_JUMP_COLS`, `_JUMP_KINDS`, `_LIMITS`, `_WALK`, `_BODY`, `_JUMP_LIVE`,
    `COLS_2_FROM = 1100`, `COLS_3_FROM = 2000`, `char_columns`, `_int`, `_real`, `prop_tip`, `const_tip`)
  - Entry points: `83-87` (`_refresh_src_panels`), `89-97` (`_clear_character_panel`), `99-130`
    (`_refresh_character_panel`)
  - Builders & layout: `133-140` (`_char_label`), `142-154` (`_char_spin`), `156-167` (`_char_const_field`), `169-294`
    (`_build_character_panel`), `296-304` (`_char_group`), `306-331` (`_char_layout`), `333-334`
    (`_char_on_configure`), `336-354` (`_jump_matrix`), `356-369` (`_const_rows`)
  - Live readouts & commits: `372-383` (`_char_equiv`), `385-389` (`_char_mark`), `391-397` (`_char_value`), `399-406`
    (`_char_typed`), `408-428` (`_char_update_jumps`), `431-445` (`_char_commit`), `447-461` (`_char_commit_const`)
- `tools/move_editor/app.py:1884-1899` (`_build_character_workspace`)
- `tools/move_editor/char_props.py:277-284` (`_FAMILY_TEXT`), `672-698` (`simulate_jump`).

**Interfaces:**
- From `app.h`: `app_refresh_assist_panel`, `app_stage_op` (Task 5.0), `app_refresh_statusbar`, `app_set_status`.
- From `app_fields.h`: `app_parse_int`, `app_parse_float`, `scrollable_frame_new`/`_path`/`_inner`, `app_wire_field`.
- From `tooltip.h`: `tooltip_attach`, `tooltip_field`. From `src_stage.h`: `src_stage_properties`, `SRC_OP`.
- From `char_props.h`: `char_props_get`, `char_props_simulate_jump`, `char_props_free`, `CHAR_PROPS_DOT_Y`,
  `CHAR_PROPS_INT`, `CHAR_PROPS_FLOAT`. From `pyfloat.h`: `pyfloat_format` (caller frees returned string).
- New private helpers and callbacks implement the Character methods below. Add a private
  `static const char *family_text(const char *family);` using the Python mapping, with `""` for an unknown family.
  The matching helper in `tools/c/lib/char_props.c:395-408` is static to that file.
- Produces (declared in `app.h` by Task 5.0):
  - `int app_char_columns(int width);`
  - `void app_build_character_workspace(App *app, const char *page);`
  - `void app_refresh_src_panels(App *app, bool rebuild);`
  - `void app_refresh_character_panel(App *app, bool rebuild);`
  - `void app_char_layout(App *app, bool force, int width_override);`
  - `void app_char_panel_free(App *app);`

**Fields in `tools/c/editor/char_panel_fields.inc`:**

```c
/* The fields of char_panel.c (stage 5), inside struct App (app.h). */
    const char *char_box;           /* ttk::frame inside ScrollableFrame; NULL until built or after destroy */
    const char *char_hint;          /* _char_hint: muted top hint label; NULL when cleared */
    const char *char_grid;          /* _char_grid: ttk::frame holding group labelframes; NULL when cleared */
    const char *char_note;          /* _char_note: shared multipliers note label; NULL when cleared */
    const char *char_wide;          /* _char_wide: wide ttk::labelframe; NULL when cleared */
    StrList char_groups;            /* _char_groups: widget paths of non-wide groups in reading order; owned */
    int char_cols;                  /* _char_cols: current column count (0, 1, 2 or 3) */
    StrMap char_fields;             /* ident -> AppCharField * (owned by char_panel.c) */
    StrMap char_jump_text;          /* "<prefix>:<dir>" -> Tk var name (const char *, dropped on clear) */
    StrList char_sig;               /* char_sig: prop ids + const ids + "file:line:name" readonly keys; owned */
    CharProps *char_cp;             /* _char_cp: last src_stage_properties snapshot; owned */
    bool char_refreshing;           /* _char_refreshing: suppresses on_char_typed while refreshing */
    bool char_panel_init;           /* true once char_fields/char_jump_text maps are initialised */
```

**Widgets in Python build order (with options and geometry):**

1. **`app_build_character_workspace(app, page)` (`app.py:1884-1899`):**
   - `sf = scrollable_frame_new(tk, page)`; `pack scrollable_frame_path(sf) -fill both -expand 1`;
     `VEC_PUSH(&app->scrollers, sf)`.
   - Create `app->char_box = tkc_widget(tk, "ttk::frame", scrollable_frame_inner(sf), "frame", (const char *)NULL)`;
     `pack app->char_box -fill x -anchor nw`.
   - `tkc_bind(tk, app->char_box, "<Configure>", false, on_char_configure, app)`. The new
     `static bool on_char_configure(void *ctx, const TkcEvent *ev);` runs `app_char_layout(ctx, false, 0)`.
   - `tkc_on_destroy(tk, app->char_box, on_char_box_destroy, app)`, using a new `void (void *)` callback.
   - Initialize `smap_init(&app->char_fields)`, `smap_init(&app->char_jump_text)`, `app->char_panel_init = true`,
     zeroed `char_groups`, `char_sig`, `char_wide = NULL`, `char_cols = 0`, `char_cp = NULL`,
     `char_refreshing = false`.

2. **`build_character_panel(app, cp)` (`char_panel.py:169-294`):**
   - `app->char_hint = TKW(tk, "ttk::label", box, "label", "-text", "Edits are staged like the timers: Save writes "
     "them to src/ (with a backup), then Rebuild EXE. Undo / Redo cover them.", "-style", "Muted.TLabel",
     "-wraplength", "900", "-justify", "left")`; `pack -anchor w -padx 6 -pady {2 4}`;
     `tooltip_attach(tips, char_hint, tooltip_field("char_hint"))`.
   - `app->char_grid = tkc_widget(tk, "ttk::frame", box, "frame", NULL)`; `pack -fill x`.
   - Reset `char_groups`, `char_wide = NULL`, `char_cols = 0`.
   - Create the nine non-wide groups in **exact reading order** (Tk Tab traversal follows creation order; each created
     by `char_group` as `ttk::labelframe(char_grid, -text title, -padding 5)` and pushed to `char_groups`):
     1. **`"Walk"`** (`187-196`):
        - Row 0: cols 1–2 `"Forward"` (`by["walk_fwd"].description`), `"Back"` (`by["walk_back"].description`),
          `Muted.TLabel`.
        - Rows 1–3 (`_WALK`): `("Walk", "walk_fwd", "walk_back")`, `("Walk, sped up", "walk_up_fwd", "walk_up_back")`,
          `("Walk, heavy armour", "walk_armor_fwd", "walk_armor_back")` -> label col 0 (`prop_tip(by[a])`), spin col 1,
          spin col 2.
        - Row 4: `"Ground brake"` (`prop_tip(by["brake"])`) col 0, spin `by["brake"]` col 1 with `equiv=true, span=1`.
        - Row 5: `"Walk speeds in 1/256 dot per frame (negative is backward). Hover a field for the dots."` col 0,
          `columnspan=4`, `Muted.TLabel`, tip `tooltip_field("char_hint")`.
     2. **`"Jump"`**, 3. **`"Super jump"`**, 4. **`"Air jump"`** (`199-217`, `_JUMP_KINDS`):
        - For `"airjump"`: row 0 `"Air jumps allowed"` (`prop_tip(by["airjump_n"])`), spin `airjump_n` col 1
          (`equiv=true, span=4`); `row0 = 1` (else `row0 = 0`).
        - Call `jump_matrix(app, f, cp, prefix, row0)` (`336-354`):
          - `grid columnconfigure f 4 -weight 1`.
          - Row `row0`: cols 1..4 `"Rise speed"`, `"Gravity"`, `"Sideways speed"`, `"Sideways accel."` (`Muted.TLabel`,
            tip `by["<prefix>_neutral_<cid>"].description`).
          - Rows `row0+1..row0+3` (`_DIRS`: `neutral/"Neutral"`, `fwd/"Forward"`, `back/"Back"`): col 0 direction label
            (`prop_tip(by["<prefix>_<d>_rise"])`), cols 1..4 spinboxes for `rise`, `grav`, `dx`, `ddx`.
          - Row `row0+4`: `"Peak and time in the air"`, col 0, `columnspan=5`, `Muted.TLabel`, tip
            `tooltip_field("char_jump_summary")`.
          - Rows `row0+5..row0+7` (`_DIRS`): col 0 direction label (`Muted.TLabel`, tip `char_jump_summary`); col 1
            `columnspan=4`, `-sticky ew`, `-padx 3`, `ttk::label` with `-textvariable var`, `-wraplength 300`,
            `-justify left`, `<Configure>` updating `-wraplength max(120, ev->width - 4)`, tip `char_jump_summary`;
            store `var` in `char_jump_text["<prefix>:<d>"]`.
          - Row `row0+8`: `"Speeds in 1/256 dot per frame; gravity is added to the rise speed every frame."`, col 0,
            `columnspan=5`, `Muted.TLabel`, tip `tooltip_field("char_hint")`.
        - For `"sjump"` (`207-217`, `r = row0 + 9`):
          - Row `r`: `"Gravity after the top"` (`prop_tip(by["sjfall"])`), spin `sjfall` col 1 (`equiv=true, span=4`).
          - Row `r+1`: cols 1..3 `"Neutral jump"`, `"Forward jump"`, `"Back jump"` (`Muted.TLabel`, tip `char_hint`).
          - Label rows `r+2` and `r+3` `"Hold forward"` and `"Hold back"` (tip from each neutral steering prop).
            For each direction, create its `sjctrl_{d}_fwd` spin on `r+2`, then its `sjctrl_{d}_back` spin on `r+3`.
     5. **`"Super Hop"`** (`220-239`):
        - Row 0: `"Lowest stop height"`, spin `hop_min` (`equiv=true, span=3`).
        - Row 1: `"Frames to stop the rise"`, spin `hop_stop` (`equiv=true, span=3`).
        - Row 2: cols 1..3 `"Neutral jump"`, `"Forward jump"`, `"Back jump"` (`Muted.TLabel`, tip `char_hint`).
        - Rows 3–4: `"Hold forward"` (`hopctrl_{d}_fwd`), `"Hold back"` (`hopctrl_{d}_back`), cols 1..3.
        - Row 5: `"Sideways speed limits"` (col 0, tip `char_hint`), `"Toward"` (col 1, tip `hoplim_min`), `"Away"`
          (col 2, tip `hoplim_max`), all `Muted.TLabel`.
        - Rows 6–7: `"Normal"` (`hoplim_min`, `hoplim_max`), `"Sped up"` (`hoplim_up_min`, `hoplim_up_max`).
        - Row 8: `"Steering is added each frame; limits are speeds. Hover a field for units and details."`, col 0,
          `columnspan=4`, `wraplength=400`, `Muted.TLabel`, tip `char_hint`.
     6. **`"Air limits"`** (`242-249`):
        - Row 0: cols 1–2 `"Toward"` (`by["jlim_min"].description`), `"Away"` (`by["jlim_max"].description`),
          `Muted.TLabel`.
        - Rows 1–4 (`_LIMITS`): `("Jump", "jlim_min", "jlim_max")`, `("Jump, sped up", "jlim_up_min", "jlim_up_max")`,
          `("Super jump", "sjlim_min", "sjlim_max")`, `("Super jump, sped up", "sjlim_up_min", "sjlim_up_max")`.
        - Row 5: `"Sideways speed held between the two numbers, 1/256 dot per frame."`, col 0, `columnspan=4`,
          `Muted.TLabel`, tip `char_hint`.
     7. **`"Air dash"`** (`252-272`):
        - Row 0: `"Lowest start height"`, spin `dash_y` (`equiv=true, span=1`).
        - Row 1: `"Family: %s. %s"` (`cp->air_dash_family`, `family_text(cp->air_dash_family)`), col 0, `columnspan=4`,
          `Muted.TLabel`, tip `tooltip_field("char_family")`.
        - Start at row 2. If the family is not `"own"`, for `k = 0..4` add `p = by["airdash_<k>"]`: label
          `p->name` col 0 (`prop_tip(p)`); if used, spin `p` col 1 (`equiv=true`); otherwise add a muted
          `"%" PRId64 "  (not read: %s)"` label col 1 spanning 3 columns (`prop_tip(p)`). Advance after each row.
        - For `"own"`, add the muted label `"This character runs its own air dash routine, so the shared table "`
          `"is not read."` col 0 spanning 4 columns, with tip `family_text("own")`, then advance one row.
        - Call `const_rows(app, f, cp, "Air dash", r)` from the next row.
     8. **`"Dash & flight"`** (`275-279`):
        - `r = const_rows(app, f, cp, "Dash", 0); r = const_rows(app, f, cp, "Flight", r);`
        - If no constant and no readonly has group `"Dash"` or `"Flight"`: muted label
          `"Nothing found in this character's dash code."` row `r` col 0, tip `char_hint`.
     9. **`"Body"`** (`282-286`):
        - Rows 0..8 (`_BODY`: `weight`, `size_top`, `size_bottom`, `size_front`, `size_back`, `gauge`, `def_rate`,
          `armor_time`, `armor_max`): label `p->name` (`prop_tip(p)`), spin `p` col 1 (`equiv=true`).
   - Wide group (`wide=true`, `app->char_wide`, `289-293`):
     - Title: `"Shared by every character (read-only)"`.
     - `app->char_note`: `"Speed-up multipliers: a sped-up character's jump rises x1.25, falls x1.5 and moves sideways "
       "x1.1 (jump_spd_from, src/pl_sub.c:787-790), and walks x1.25 (pl_walk_spd_set, src/pl_sub.c:825). They are the "
       "same for every character, so they are not editable here."`, `Muted.TLabel`, `wraplength=900`, `justify=left`,
       tip `tooltip_field("char_shared_note")`.
   - Call `app_char_layout(app, true, 0)`.

3. **Widget helpers:**
   - `char_label`: `ttk::label` gridded `-row r -column c -sticky w -padx 3` (plus optional `-style`, `-columnspan`,
     `-wraplength`, `-justify`), `tooltip_attach`.
   - `char_spin` (`142-154`): `var = tkc_var(tk, "cp_prop")` set to `p->value`, `ttk::spinbox(-from p->lo, -to p->hi,
     -width 7, -textvariable var)` gridded `-row r -column c -padx 2 -pady 1 -sticky w`, wired with
     `app_wire_field(tk, sp, var, app->var_status, on_char_commit, cf, true, p->lo, p->hi, p->name, false, true)`.
     Attach `prop_tip(p)` to the spinbox and the optional `Muted.TLabel` at `(r, c+1)` with `columnspan=span`.
     Store `cf` by property ID before adding `tkc_var_trace(tk, var, on_char_typed, cf)`. Call `char_equiv`.
   - `char_const_field` (`156-167`): `whole = !strcmp(c->kind, "frames")`; set `tkc_var(tk, "cp_const")` to
     `pyfloat_format(c->value, "g")`. Use `ttk::spinbox(-from whole?"1":"0", -to whole?"32767":"999", -increment
     whole?"1":"0.1", -width 9, -textvariable var)`, gridded `-row r -column c -padx 2 -pady 1 -sticky w`. Call
     `app_wire_field(tk, sp, var, app->var_status, on_char_commit_const, cf, true, whole ? 1 : 0,`
     `whole ? 32767 : 999, c->name, !whole, true)`. Attach `const_tip(c)` and store `cf` by constant ID.
     The new `on_char_commit`, `on_char_commit_const` and `on_char_typed` callbacks are `void (void *)`.
   - `const_rows` (`356-369`):
     - Editable constants matching `group`: col 0 `c->name`, col 1 `char_const_field`, col 2 `c->unit` (`Muted.TLabel`),
       col 3 `"%s:%" PRId64 "%s"` (`c->file`, `c->line`, `c->shared ? "  (shared)" : ""`, `Muted.TLabel`), all tipped
       with `const_tip(c)`.
     - Read-only tip: `"%s\n\nRead by: %s:%" PRId64 " (%s). Not editable here: %s"` (`ro->why`,
       `ro->file`, `ro->line`, `ro->function`, `ro->expr`); col 0 `ro->name`, col 1 `columnspan=2` `ro->expr`
       (`Muted.TLabel`), col 3 `"%s:%" PRId64 "  (read-only)"` (`Muted.TLabel`), all with `tip`.

**Behaviours & exact messages (in Python order):**
- `app_char_columns(width)`: `width >= 2000 ? 3 : width >= 1100 ? 2 : 1`.
- `prop_tip(p)` (`57-67`): join the following with `"\n"`: description, blank line,
  `"Unit: <unit>. Range <lo> to <hi> (<ctype>)."`, `"Table: <table><subscripts> in <file>."`,
  optional `"Not read: <note>"` (only when unused with a nonempty note),
  `"Read by: <sites>"`, and `"Enter applies, Esc puts the old value back, Shift+Up / Shift+Down change it by 10. "`
  `"Save writes src/ (backup first), then Rebuild EXE."` Append `" (= value x <scale> <dots_unit>)"` to the unit when
  scale is present and dots unit nonempty. Use `pyfloat_format(p->scale, "g")`; join sites with `", "` or use the file.
- `const_tip(c)` (`70-76`): join description, blank line,
  `"Unit: <unit>. The sign (the direction the character faces) stays as it is."`,
  `"Written in <function>: <expr>"`, `"Read by: <file>:<line> (<function>)"`, optional
  `"Shared: this number changes more than this character."`, and
  `"Enter applies, Esc puts the old value back, Shift+Up / Shift+Down change it by 1. "`
  `"Save writes src/ (backup first), then Rebuild EXE."` The line separator is `"\n"`.
- `app_refresh_src_panels(app, rebuild)` (`83-87`): calls `app_refresh_assist_panel(app)`,
  `app_refresh_character_panel(app, rebuild)`, `app_refresh_statusbar(app)` in that order.
- `app_refresh_character_panel(app, rebuild)` (`99-130`): if `!app->char_box`, return. If no stage or character,
  clear the panel and release `char_cp`. Otherwise use
  `bool src_stage_properties(const SrcStage *st, CharProps *out, SrcPatchErr *err);` with a zeroed, owned snapshot.
  On failure, preserve the current panel, release the temporary snapshot and error state, and report the source
  error through the Tk callback error path. Compare the ordered signature of prop IDs, const IDs and
  `"<file>:<line>:<name>"` read-only keys, rebuilding only if forced or different.
  While `char_refreshing` is true, rebind field pointers into the new snapshot, write the property and constant
  values, refresh equivalents and clear the props' invalid state. Retire the prior snapshot once fields no longer
  borrow it (`char_props_free` frees its contents; also free the owned allocation). Clear the guard and update jumps.
- `app_char_layout(app, force, width_override)` (`306-331`): if `!char_grid || char_groups.n == 0` or `!winfo exists`,
  return. `width = width_override > 0 ? width_override : winfo width char_box` (if `<= 1`, fallback to `winfo
  reqwidth char_box`). `cols = app_char_columns(width)`. If `cols != app->char_cols || force`: `grid forget` all
  groups and `char_wide`; for `c = 0..2`, `grid columnconfigure char_grid c -weight (c<cols?1:0) -uniform
  (c<cols?"chargroup":"")`; grid each `groups[i]` at `(i / cols, i % cols)` `-sticky nsew -padx 6 -pady 3`; grid
  `char_wide` at `((groups.n + cols - 1) / cols, 0)` `-columnspan cols -sticky ew -padx 6 -pady 3`; set
  `app->char_cols = cols`. Always update `wrap = max(300, width - 60)`: `char_hint -wraplength wrap`, and if
  `char_note`, `-wraplength (wrap - 30)`.
- `char_equiv` (`372-383`): return if the field has no equivalent widget or property. Parse `f->var` via
  `app_parse_int`; use `""` on failure, `"= %s %s"` when `p->has_scale` (Python `g` format; `p->dots_unit`), else
  `p->unit`. `char_value` (`391-397`) also checks the property's range. `char_typed` (`399-406`) honors the refresh
  guard, updates the equivalent, and recomputes jump summaries for `_JUMP_LIVE` only.
- `char_update_jumps` (`408-428`): for each `(prefix, dir)` in `char_jump_text`:
  - Invalid/missing `rise`, `grav`, or (`"sjump"` && `fall`): `"-"`
  - `rise <= 0`: `"no rise"`
  - `grav >= 0`: `"never comes down (gravity is not negative)"`
  - Simulate via `char_props_simulate_jump(rise, grav, has_fall, fall, true, 2000, &peak, &frame, &air)`.
  - `air >= 2000`: `"peak %s (%s dots); does not land"` (`pyfloat_format(peak, ".1f")`,
    `pyfloat_format(peak / CHAR_PROPS_DOT_Y, ".1f")`).
  - Else: `"peak %s (%s dots) at frame %" PRId64 "; %" PRId64 " frames in the air%s"` (tail
    `"; from the height it starts at"` for `"airjump"`, else `""`).
- `char_commit` (`431-445`): return if no field or snapshot. If `char_value(ident)` fails, refresh Character and
  return. Otherwise get the current property via `char_props_get` and stage only when it exists and differs:
  `SrcOp op = SRC_OP("prop", ident); op.has_value = true; op.value = CHAR_PROPS_INT(v);` then
  `app_stage_op(app, &op)`.
- `char_commit_const` (`447-461`): return if no field or snapshot. Parse with `app_parse_int` for frames, otherwise
  `app_parse_float`. On failure mark invalid and report `"%s: '%s' is not a usable number."` (name, stripped text).
  Return when `fabs(v - c->value) < 1e-9`. Otherwise use `SRC_OP("prop", ident)`, set `has_value = true` and use
  `CHAR_PROPS_INT` for frames or `CHAR_PROPS_FLOAT` otherwise before calling `app_stage_op(app, &op)`.

**Tests (`tools/c/editor/tests/test_char_panel.c`):**
- Port all 17 test methods from `tools/move_editor/test_char_workspace.py` (`CharacterWorkspaceTests`):
  - `test_fields_show_ryus_values`, `test_groups_are_on_the_page`, `test_air_dash_columns_follow_the_family`,
    `test_own_routine_character_shows_constants_and_file_lines`,
    `test_every_widget_has_a_tooltip_and_the_game_ones_say_read_by`,
    `test_shared_multipliers_are_read_only_with_a_note`, `test_an_edit_stages_a_prop_op_and_counts_as_unsaved`,
    `test_super_hop_fields_stage_edits_and_refuse_out_of_range_values`,
    `test_super_hop_steering_and_limits_show_values_and_support_undo`, `test_the_same_value_stages_nothing`,
    `test_a_bad_value_turns_the_field_red_and_stages_nothing`,
    `test_escape_puts_the_old_value_back_and_shift_arrows_step_ten`,
    `test_peak_and_air_time_follow_the_fields_as_typed`,
    `test_an_edit_moves_the_peak_and_undo_puts_everything_back`, `test_a_constant_edit_is_staged_on_its_line`,
    `test_save_writes_the_right_line_of_a_scratch_copy` (using `src_stage_commit` + `src_stage_reset` +
    `app_refresh_src_panels` on a scratch repo copy under `test_tmp()`, since `_write_src_stage` is Stage 6),
    `test_switching_character_asks_first_when_a_property_is_staged` (using `tkc_set_msg_hook`).
- Port all 3 Character layout tests from `tools/move_editor/test_polish14.py` (`Polish14Tests`):
  - `test_char_columns_follow_the_width`, `test_char_groups_reflow_to_one_two_or_three_columns` (calling
    `app_char_layout(app, false, width)` for 900, 1300, 2400), `test_char_groups_are_created_in_reading_order`.
- Additional checks for behaviours the Python tests miss:
  - `test_jump_summary_edge_cases`: `rise <= 0` (`"no rise"`), `grav >= 0`
    (`"never comes down (gravity is not negative)"`), `air >= 2000` (`"; does not land"`), `"airjump"` tail
    (`"; from the height it starts at"`).
  - `test_char_refreshing_guard_and_rebuild_hygiene`: repeated character switches (`0x00 -> 0x35 -> 0x0C -> 0x00`) plus
    destroying `char_box` and calling `app_free` produce 0 Tk callback errors and leave no stale traces.

- [] **Step 1:** Write `tools/c/editor/char_panel_fields.inc` and `tools/c/editor/char_panel.c`.
- [] **Step 2:** Write `tools/c/editor/tests/test_char_panel.c`.
- [] **Step 3:** Build in an isolated build directory and run `move_editor_tests.exe char_panel`. Expected: 0 warnings,
  0 failures.

**Done when:** `char_panel.c` and `char_panel_fields.inc` implement all functions and methods of `char_panel.py` +
`app.py:1884-1899`, build with 0 warnings, and every test in `test_char_panel.c` passes with 0 failures and 0 callback
errors without touching real `src/` or `editor_state.json`.

---

### Task 5.2: Assists & Timers workspace (`app_assists.c`) — Plug

**Files:**
- Replace: `tools/c/editor/app_assists_fields.inc`, `tools/c/editor/app_assists.c`
- Create: `tools/c/editor/tests/test_app_assists.c`

**Python sources (verified line ranges):**
- `tools/move_editor/app.py:184-186` (`ASSIST_LEVELS`, `ASSIST_GREEK`, `SRC_DEBOUNCE_MS = 500`)
- `tools/move_editor/app.py:1900-1918` (`_build_assist_workspace`), `4465-4469` (`_error_dialog`, `_confirm`).
- `tools/move_editor/app.py:4471-4762`:
  - `4471-4473` (`_sp_label`), `4475-4478` (`_sp_macro`, including decorator), `4480-4485` (`_sp_choices`),
    `4487-4489` (`_level_text`, including decorator)
  - `4491-4514` (`_refresh_assist_panel`), `4516-4600` (`_build_assist_slot`), `4602-4624` (`_build_timer_rows`)
  - `4626-4634` (`_defer_src_edit`), `4636-4687` (`_assist_changed`), `4689-4701` (`_timer_changed`)
  - `4703-4731` (`_stage_op`), `4733-4739` (`_jump_to_assist_move`), `4741-4762` (`_jump_to_macro`)

**Interfaces:**
- From `app.h`: `app_refresh_src_panels`, `app_push_undo`, `app_snapshot_free`, `app_update_undo_buttons`,
  `app_set_status`, `app_pick_editor_move`, `app_refresh_move_dropdown`, `app_jump_to_state`, and the proposed
  `app_pick_primary_state` from Task 5.0.
- Use `scrollable_frame_new`/`_path`/`_inner` from `app_fields.h`, `tooltip_attach`/`tooltip_field`/`tooltips_apply`
  from `tooltip.h`, and `tkc_msg_yesno`/`tkc_msg_error` from `tkc.h`.
- From `src_stage.h`: `src_stage_assists`, `src_stage_unison_entries`, `src_stage_type_names`, `src_stage_timers`,
  `src_stage_apply`, `src_stage_op_describe`, and `SRC_OP`. Use the matching frees in `frame_data.h` and
  `src_patch_err_free` from `src_patch.h`. Use the existing constants, structs and functions named below.
- New private helpers and callbacks implement the Assists methods below, including `AppSrcTimer` in this task.
- Produces (declared in `app.h` by Task 5.0):
  - `void app_build_assist_workspace(App *app, const char *page);`
  - `void app_refresh_assist_panel(App *app);`
  - `void app_assist_changed(App *app, const char *slot, const char *field, bool has_entry, int64_t entry);`
  - `void app_timer_changed(App *app, const char *macro);`
  - `bool app_stage_op(App *app, const SrcOp *op);`
  - `void app_jump_to_assist_move(App *app, const char *slot);`
  - `void app_jump_to_macro(App *app, const char *macro, bool has_level, int64_t level);`
  - `void app_assists_free(App *app);`

**Fields in `tools/c/editor/app_assists_fields.inc`:**

```c
/* The fields of app_assists.c (stage 5), inside struct App (app.h). Note: assist_widgets, timer_vars and src_after
 * are declared in app_vars_fields.inc; app_assists_free frees their owned entries and clears them before
 * app_vars_free runs. */
    const char *assist_box;      /* ttk::frame for assist slot LabelFrames; NULL until built or after destroy */
    const char *timer_box;       /* ttk::frame for timer rows; NULL until built or after destroy */
    StrMap assist_thc;           /* slot -> AppAssistThcRows * (owned by app_assists.c) */
    VEC(void *) assist_ctxs;     /* owned callback context blocks for current slot/timer widgets */
    bool assists_init;           /* true once assist_thc map is initialised */
```

**Ownership contract with `app_vars_fields.inc`:**
- `app->assist_widgets`: slot (`"alpha"`, `"beta"`, `"gamma"`) to a heap `StrMap *` holding Tk variable names for
  `"move"`, `"level"`, `"type"`, `"offset"` and, when the counter differs, `"cmove"` and `"clevel"`.
- `app->timer_vars`: macro to Tk variable name. Define `typedef VEC(AppAssistThcRow) AppAssistThcRows;` privately in
  `app_assists.c` for the vectors stored in `assist_thc`.
- `app->src_after`: `"<slot>:offset"` or `"timer:<macro>"` to a new private heap `AppSrcTimer *` with fields
  `TkcTimer *timer; App *app; char *key; char *arg; bool is_timer;`.
- Before rebuilding, cancel timers, destroy both boxes' children, then drop their variables and free contexts,
  inner maps, THC vectors and timer records. On destruction of the common labelframe, the children clean up first
  and the root hook releases the same section-owned state. Free and reset the outer maps before reuse, leaving them
  safe for `app_vars_free`. Copy strings needed by an active callback before a refresh can free its context.

**Widgets in Python build order (with options and geometry):**

1. **`app_build_assist_workspace(app, page)` (`app.py:1900-1918`):**
   - `sf = scrollable_frame_new(tk, page)`; `pack scrollable_frame_path(sf) -fill both -expand 1`;
     `VEC_PUSH(&app->scrollers, sf)`.
   - `f_as = TKW(tk, "ttk::labelframe", scrollable_frame_inner(sf), "labelframe", "-text", "Assists & Timers "
     "(src/s_plXX.c, src/chrdef.c, src/sel_light.c)", "-padding", "5")`; `pack -fill x -padx 6 -pady 4`.
   - `hint = TKW(tk, "ttk::label", f_as, "label", "-text", "Edits are staged: Save writes them to src/ (with a "
     "backup), then rebuild the EXE. Undo/Redo cover them.", "-style", "Muted.TLabel", "-wraplength", "900",
     "-justify", "left")`; `pack -anchor w`; `tooltip_attach(tips, hint, tooltip_field("assist_panel"))`.
   - `app->assist_box = tkc_widget(tk, "ttk::frame", f_as, "frame", NULL)`; `pack -fill x -pady {4 0}`.
   - `app->timer_box = tkc_widget(tk, "ttk::frame", f_as, "frame", NULL)`; `pack -fill x -pady {8 0}`.
   - `tkc_on_destroy(tk, f_as, on_assist_destroy, app)` on the common parent of both boxes.
   - `smap_init(&app->assist_thc); app->assists_init = true;`.

2. **`build_assist_slot(app, idx, slot, info, entries, type_names)` (`app.py:4516-4600`):**
   - `lf = ttk::labelframe(assist_box, -text "<greek> <Title>", -padding 4)`, using `"\xCE\xB1 Alpha"` (U+03B1),
     `"\xCE\xB2 Beta"` (U+03B2), or `"\xCE\xB3 Gamma"` (U+03B3). Pack `-side left -fill y -anchor n -padx 2 -pady 2`.
   - `sp_choices` (`4480-4485`): union the move-name keys with the current character's `pl%02x_sp_` prefix and the
     nonempty current assist, counter, and every unison macro. Format labels, sort case-insensitively, and use
     `tkc_list`. `sp_label` (`4471-4473`) is `"%s (%s)"` using the nonempty name from `frame_data_move_names` or
     `move_catalog_humanize`. `level_text` (`4487-4489`) maps absent to `""`, 0 to `"L"`, 1 to `"H"`, else decimal.
   - **Row 1 (`r1`, `pack -fill x`):**
     - `ttk::label(r1, -text "Assist move:", -width 12)` `pack -side left`.
     - Move `ttk::combobox(r1, -textvariable mvar, -values choices, -width 26, -state readonly)` `pack -side left -padx
       {0 4}`, `<<ComboboxSelected>>` -> `app_assist_changed(app, slot, "move", false, 0)`.
     - Level `ttk::combobox(r1, -textvariable lvar, -values {L H}, -width 3, -state readonly)` (if `!info->has_level`,
       `-state disabled`), `pack -side left -padx {0 8}`, `<<ComboboxSelected>>` -> `app_assist_changed(app, slot,
       "level", false, 0)`.
     - `ttk::button(r1, -text "Jump to Assist Move", -command ...)` calling `app_jump_to_assist_move(app, slot)`,
       `pack -side left`.
   - **Row 2 (`r2`, `pack -fill x -pady {2 0}`):**
     - `ttk::label(r2, -text "Type:", -width 12)` `pack -side left`.
     - Type `ttk::combobox(r2, -textvariable tvar, -values type_names_list, -width 14, -state readonly)`
       `pack -side left -padx {0 8}`, `<<ComboboxSelected>>` -> `app_assist_changed(app, slot, "type", false, 0)`.
     - `ttk::label(r2, -text "Entry offset:")` `pack -side left`.
     - Offset: initialize to the decimal offset or `""` when absent. Use `ttk::spinbox(r2, -from -32768, -to 32767,
       -textvariable ovar, -width 7, -command ...)` with `defer_src_edit("<slot>:offset", ...)`; bind `<Return>` and
       `<FocusOut>` to `app_assist_changed(app, slot, "offset", false, 0)`. Pack `-side left -padx {2 0}`, with
       `tooltip_field("assist_offset")`.
   - **Row 3+ (THC rows, `4561-4576`):**
     - `thc_keys`: if `idx == 2 && entries.n > 3`, use all `entries.v[i].slot >= 2` sorted ascending; else use
       `{idx}` if that key is present, or empty. `has_arg = (thc_keys.n > 1)`.
     - For each `k`, add a frame packed `-fill x -pady {2 0}` and a width-12 label `"THC hyper:"` or, when
       `has_arg`, `"THC hyper %" PRId64 ":"`. Initialize move and level using `sp_label` and `level_text`. Use
       the row-1 combobox options, passing `true, k` to the change callback for both fields, independently of
       `has_arg`. Disable level when absent. The `"Jump to THC Hyper"` button calls `app_jump_to_macro(app, macro_copy,`
       has_level, level)` `pack -side left`. Append `AppAssistThcRow` to `assist_thc[slot]`.
   - **Row 4 (Counter row, only when `info->counter_macro && *info->counter_macro`, `4578-4592`):**
     - `r4 = ttk::frame(lf)` `pack -fill x -pady {2 0}`;
       `ttk::label(r4, -text "Counter:", -width 12)` `pack -side left`.
     - If `frame_data_assist_counter_differs(info)`: move combobox (`"cmove"`, `"counter_move"`) `pack -side left -padx
       {0 4}`; level combobox (`"clevel"`, `"counter_level"`, disabled if `!info->has_counter_level`) `pack -side left
       -padx {0 8}`; muted label `"(not the assist's move: edited on its own)"` `pack -side left`.
     - Else: muted label `"same move as the assist (changes with it)"` `pack -side left`.
   - **Properties footer (`4594-4599`):**
     - Find `em` in `app->editor_moves` with `em->assist && !strcmp(em->assist->slot, slot)`; join
       `em->assist->row.props` with `", "` (use `"-"` for an empty result). The pending note is
       `"  [saved source: Save to refresh]"` if any `app->src_stage->ops.v[i].op.key` equals the slot, else `""`.
     - `ttk::label(lf, -text "Props: %s%s", -font {Consolas 8}, -style Muted.TLabel, -wraplength 420, -justify left)`
       `pack -anchor w -pady {2 0}`.

3. **`build_timer_rows(app, stage)` (`app.py:4602-4624`):**
   - `src_stage_timers(stage, &timers)`. If `timers.n == 0`, return.
   - `ttk::label(timer_box, -text "Timers & installs (Timer_Gauge_Set)", -font {TkDefaultFont 9 bold})`
     `pack -anchor w`.
   - For each `td`: `row = ttk::frame(timer_box)` packed `-fill x -pady 1`. Use a width-64 label
     `"%s  %s  (%s:%" PRId64 ")"` (`sp_label(td->macro)`, `frame_data_timer_label(td)`, `td->file`, `td->line`),
     `pack -side left`, `tooltip_attach(tips, row_lbl, tooltip_field("timer_row"))`.
   - If `frame_data_timer_patchable(td)`: `var = tkc_var(tk, "timer")` set to `td->frames`; `sp = ttk::spinbox(row,
     -from 1, -to 32767, -textvariable var, -width 7, -command ...)` calling `defer_src_edit("timer:<macro>", ...)`,
     bound `<Return>` and `<FocusOut>` -> `app_timer_changed(app, macro)`, `pack -side left`; `ttk::label(row, -text
     "frames")` `pack -side left -padx 2`; `tooltip_attach(tips, sp, tooltip_field("timer_frames"))`; store `var` in
     `app->timer_vars[td->macro]`.
   - Else: `ttk::label(row, -text "no single number to edit in the source", -style Muted.TLabel)` `pack -side left`.

**Behaviours & exact messages (in Python order):**
- `app_refresh_assist_panel(app)` (`4491-4514`): return if the workspace is unbuilt. Clear the old rows and owned
  state, then return when stage or character is absent. Read `FdAssists`, `FdPersonalSites`, and type names through
  the `src_stage_*` output parameters. With no assist slots, show the muted `"This character has no assist slots."`
  label anchored west. Iterate `frame_data_assist_names` in order and skip absent slots. Build timers and call
  `tooltips_apply(app->tips, ".")`. Free the readers' results after copying anything used by callbacks.
- `defer_src_edit` (`4626-4634`): cancel the timer under the same key and arm
  `tkc_after(tk, &t->timer, APP_SRC_DEBOUNCE_MS, on_src_after, t)`. On firing, unlink the record before invoking the
  edit, since the edit can rebuild the panel. Edit callbacks must not access rebuilt state through old pointers.
- `app_assist_changed` (`4636-4687`): return when the slot's widgets or fresh staged metadata are absent. Read macros
  via the new private `sp_macro` helper (`4475-4478`): trim, extract the trailing parenthesized macro matching
  `\((pl[0-9a-f]{2}_sp_\w+)\)\s*$`, or keep the trimmed text. The optional level is set only for `"L"` (0) or `"H"` (1).
  - `"move"` / `"level"`: stage only when the selected value changes and a level, if edited, is present. Use
    `SRC_OP("assist", slot)` with `macro` or `level = SRC_PATCH_INT(level)`. Set `twin` when the counter follows.
  - `"type"`: if the new name exists and differs, use `SRC_OP("type", slot)` with the name's index.
  - `"offset"`: use `util_py_int(stripped, 10, &val)`. On failure refresh Assists silently; if the offset is absent
    or differs, use `SRC_OP("offset", slot)` with the new offset.
  - `"thc_move"` / `"thc_level"`: require `has_entry`, the matching row, and fresh staged entry for its key.
    Stage only a changed macro or a present, changed level using `SRC_OP("unison", slot)` and set `op.entry` to
    `SRC_PATCH_INT(row->arg)` if `row->has_arg`, else `SRC_PATCH_NONE`. Keep the default `twin=true`.
  - `"counter_move"` / `"counter_level"`: require `"cmove"` in the slot map. Stage only a changed macro or a present,
    changed level using `SRC_OP("counter", slot)`.
  - For every integer-value op, set `op.has_value = true; op.value = CHAR_PROPS_INT(value);` before staging.
    Copy any borrowed text needed across later Tk reads (`tkc_var_get` shares a result buffer).
- `app_timer_changed` (`4689-4701`): require stage, timer var and current staged timer. Parse trimmed text as base 10;
  refresh Assists silently on failure. When frames differ, stage `SRC_OP("timer", macro)` with `has_value = true`
  and `CHAR_PROPS_INT(frames)`.
- `app_stage_op(app, op)` (`4703-4731`):
  - Return `false` if no stage. Otherwise call `app_push_undo(app)` before the first apply.
  - Use `bool src_stage_apply(SrcStage *st, const SrcOp *op, StrList *written, SrcPatchErr *err);` with initialized
    outputs. For either attempt, `ok = applied && written.n > 0`. Free written lists and errors after use.
  - If apply fails with a `SrcPatchError` for `"assist"` or `"unison"`, `op->twin` is true and the error contains
    `"twin=False"`, build `"%s\n\nChange %s alone and leave the twin routine as it is?"` from the error text and
    `"plXX_sp_assist"` or `"plXX_sp_unison"`. Call `tkc_msg_yesno(tk, NULL, "Change one routine only?", message)`.
    On Yes, retry once with a copy of the op and `twin = false`. On No keep `ok = false`.
  - Display any other `SrcPatchError`, including one from the retry, unchanged through
    `tkc_msg_error(tk, NULL, "Cannot change the source", err.msg)`. Other error types propagate through the Tk
    callback error path after temporary storage is released, as Python only catches `SrcPatchError`.
  - On normal return with `!ok`, pop and free the top undo snapshot if the stack is nonempty and refresh undo buttons.
    If `ok`, set `dirty_src_c = true` and report `"Staged %s (Save writes it to src/ and backs it up; then "`
    `"Rebuild EXE)."` using the original op description. Refresh via `app_refresh_src_panels(app, false)`.
- `app_jump_to_assist_move` (`4733-4739`): use the current staged slot's macro and level when present; otherwise pick
  the matching assist entry, if there is one.
- `app_jump_to_macro` (`4741-4762`): return if there is no catalog. Load `McDefs *` via
  `move_catalog_src_parse_defs` (`move_catalog_src.h`), look up the macro with `smap_get`, then call
  `move_catalog_catalog_move_for_sp(app->char_catalog, has_sp, sp)` using the lookup's presence and value.
  Release defs with `move_catalog_src_defs_free`. Report `"%s: no move of that name in the catalog."` on failure.
  Use `editor_data_assist_version(mv, has_level, level)`. Prefer the matching-version page entry with the same
  catalog key outside `"Assists"`, falling back to the first such page entry. If found, pick it and refresh the
  Move dropdown. Otherwise call `move_catalog_move_states_for(mv, vkey, editor_data_move_air(mv, NULL, NULL), false)`.
  Pass that nonempty vector, or `&mv->states` as fallback, to the agreed primary-state helper. Jump via
  `app_jump_to_state(app, prim->group, prim->anim, tkc_var_get_bool(tk, app->var_sync_action_hit))`, freeing the
  filtered vector. With no states, report `"%s: no animation state of its own."`.

**Tests (`tools/c/editor/tests/test_app_assists.c`):**
- Port from `tools/move_editor/test_editor.py`:
  - `test_21_assist_and_timer_metadata_load`
  - `test_22_staged_assist_edits_change_the_view_and_undo_redo` (Ryu `0x00`: level, offset, type, undo x3, redo)
  - `test_23_refusal_text_is_shown_unchanged_and_stages_nothing` (Ryu `0x00`, offset `70000`, `tkc_set_msg_hook` checks
    title `"Cannot change the source"` and exact `SrcPatchErr.msg`, no undo step left, `dirty_src_c` false)
  - `test_24_counter_that_differs_is_its_own_value` (scans playable characters excluding Abyss `0x18..0x1a` for one
    with `counter_differs`, edits `counter_level`, checks assist unchanged and same-move slot omits `cmove`)
  - `test_26_app_writes_staged_ops_and_timer_spinbox_stages` (Wolverine `0x07` `pl07_sp_charge`, stages edit, commits
    to scratch copy under `test_tmp()` via `src_stage_commit` + `src_stage_reset` + `app_refresh_src_panels`)
- Port from `tools/move_editor/test_tooltips.py`:
  - `test_assist_rows_and_timer_rows_get_tips_when_rebuilt` (Mega Man `0x1C`, checks every label/combobox/spinbox/
    button under `assist_box` and `timer_box` has `tooltip_has`)
- Port from `tools/move_editor/test_catalog_forms.py`:
  - `EditorStanceTests.test_the_app_callers` (its `_jump_to_macro` case: use Spider-Man `0x0C`,
    `app_jump_to_macro(app, "pl0c_sp_swing", true, 1)`, and no matching page row to exercise stance filtering).
- Additional checks for behaviours the Python tests miss:
  - `test_counter_row_labels_and_multi_thc_slot`: checks `"same move as the assist (changes with it)"` vs
    `"(not the assist's move: edited on its own)"`, and Silver Samurai `0x2F` multi-entry gamma THC labels
    (`"THC hyper 2:"`, etc.).
  - `test_invalid_offset_and_timer_refresh_silently`: non-integer offset and timer text refresh panel silently with no
    dialog and no staged op.
  - `test_unpatchable_timer_and_no_assist_slots`: check `"no single number to edit in the source"` on Rogue `0x0A`.
    Use a scratch fixture with no assist metadata to check `"This character has no assist slots."` deterministically.
  - `test_twin_prompt_confirm_and_cancel`: triggers `"Change one routine only?"` via `tkc_set_msg_hook` on a twin-
    diverged scratch copy under `test_tmp()` (No stages nothing and pops undo; Yes retries with `twin=false` and
    stages).
  - `test_defer_src_edit_cancels_previous_and_cleans_up`: trigger two rapid offset spinbox invocations and verify one
    timer remains. Destroy the Assists workspace before 500 ms expires, then verify no callback errors and clean
    `app_free`.
  - `test_jump_to_macro_miss_messages`: after loading a catalog, pass `"pl00_sp_no_such_move"` and expect
    `"pl00_sp_no_such_move: no move of that name in the catalog."`.

- [] **Step 1:** Write `tools/c/editor/app_assists_fields.inc` and `tools/c/editor/app_assists.c`.
- [] **Step 2:** Write `tools/c/editor/tests/test_app_assists.c`.
- [] **Step 3:** Build in an isolated build directory and run `move_editor_tests.exe app_assists`. Expected: 0 warnings,
  0 failures.

**Done when:** `app_assists.c` and `app_assists_fields.inc` implement all 14 methods of `app.py:1900-1918, 4471-4762`,
build with 0 warnings, and every test in `test_app_assists.c` passes with 0 failures and 0 callback errors.

---

### Task 5.3: Movelist & Gauge tables workspaces (`app_movelist.c`, `app_gauge.c`) — Axle

**Files:**
- Replace: `tools/c/editor/app_movelist_fields.inc`, `tools/c/editor/app_movelist.c`,
  `tools/c/editor/app_gauge_fields.inc`, `tools/c/editor/app_gauge.c`
- Create: `tools/c/editor/tests/test_app_movelist.c`, `tools/c/editor/tests/test_app_gauge.c`

**Python sources (verified line ranges):**
- Movelist (`app_movelist.c`):
  - `tools/move_editor/app.py:1920-1929` (`_build_movelist_workspace`), `1950-2018` (`_build_override_panel`)
  - `tools/move_editor/app.py:4771-4934`:
    - `4771-4811` (`_refresh_override_panel`), `4815-4839` (`_refresh_movelist_table`), `4841-4850` (`_on_ml_pick`),
      `4852-4857` (`_on_ml_blocked`), `4859-4870` (`_on_ml_edit`), `4872-4890` (`_apply_overrides_to_page`),
      `4892-4898` (`_commit_overrides`), `4900-4923` (`_override_field_edited`), `4925-4926` (`_override_flag_edited`),
      `4928-4934` (`_override_traits_edited`).
  - Reuse the port of `tools/move_editor/movelist_table.py`. For library behavior see
    `tools/move_editor/override_edit.py:200-222` (`describe`), `239-277` (`set_field`), `293-302` (`set_traits`),
    and `305-306` (`traits_text`).
  - Stage 3 Task 3.5 owns `_overrides_dirty` (`4768-4769`) as `app_overrides_dirty`. Stage 6 owns
    `_write_src_stage` (`4936-4945`) and `_rebuild_editor_moves` (`4947-4956`).
- Gauge tables (`app_gauge.c`):
  - `tools/move_editor/app.py:1931-1948` (`_build_gauge_workspace`)
  - `tools/move_editor/app.py:4377-4384` (`_apply_normal_whiff_table`)

**Interfaces:**
- From `app.h`: `app_measure_movelist`, `app_push_undo`, `app_set_status`, `app_pick_editor_move`,
  `app_refresh_move_dropdown`, `app_refresh_version_dropdown`, `app_schedule_live_readout`, `app_overrides_dirty`,
  `app_sync_whiff_special_ui`, `app_update_physics_readouts`.
- Reuse `app_wire_field` (`app_fields.h`), the `movelist_table_*` API (`movelist_table.h`), and
  `tooltip_attach`/`tooltip_field` (`tooltip.h`). For override reads and edits use `override_edit.h`; for the table
  and model rebuild use the library APIs identified below. New private helpers and callbacks implement the
  Movelist and Gauge methods below. Use `MlPickFn`, `MlEditFn`, and `MlBlockedFn` for the table callbacks.
- Produces the exact prototypes in Task 5.0 (existing declarations retained there):
  - `app_movelist.c`: `app_build_movelist_workspace`, `app_refresh_override_panel`, `app_refresh_movelist_table`,
    `app_apply_overrides_to_page`, `app_override_field_edited`, `app_override_flag_edited`,
    `app_override_traits_edited`, `app_movelist_free`.
  - `app_gauge.c`: `app_build_gauge_workspace`, `app_gauge_free`.
  - `app_apply_normal_whiff_table` already exists in `app_cancel.c` (stage 4); `app_gauge.c` calls it.

**Fields in `tools/c/editor/app_movelist_fields.inc`:**

```c
/* The fields of app_movelist.c (stage 5), inside struct App (app.h). ov_vars, ov_flags, ov_widgets and ov_loading
 * live in app_vars_fields.inc. */
    const char *btn_measure;     /* "Measure & Update Movelist" button */
    const char *chk_update_ml;   /* "Update movelist (.ml) on Save" checkbutton */
    const char *txt_traits;      /* Tk text widget for traits; NULL until built or after destroy */
    MovelistTable *ml_table;     /* owned by its widget via tkc_on_destroy; NULL until built or after destroy */
    const char *var_ov_title;    /* "::mv::ov_title" (tooltip key "ov_title") */
    const char *var_ov_note;     /* "::mv::ov_note" (tooltip key "ov_note") */
    AppField *ov_entry_fields[4]; /* AppField handles for name, properties, input, setup (owned by widgets) */
    VEC(void *) movelist_ctxs;   /* owned callback contexts freed on destroy / app_movelist_free */
```

**Fields in `tools/c/editor/app_gauge_fields.inc`:**

```c
/* The fields of app_gauge.c (stage 5), inside struct App (app.h). atck_gauge_tbl, var_whiff_normal[4],
 * n_whiff_normal and normal_whiff_dirty live in app_vars_fields.inc. */
    const char *gauge_frame;        /* outer ttk::labelframe; NULL until built or after destroy */
    const char *gauge_spins[4];     /* the four L/M/H/Ex ttk::spinbox paths */
    const char *btn_apply_normals;  /* "Apply Normals" ttk::button path */
```

**Widgets in Python build order (with options and geometry):**

1. **`app_build_movelist_workspace(app, page)` (`app.py:1920-1929`):**
   - `f_ms = TKW(tk, "ttk::labelframe", page, "labelframe", "-text", "Measure", "-padding", "5")`,
     `pack -fill x -pady {0 4}`.
   - `app->btn_measure = ttk::button(f_ms, -text "Measure & Update Movelist", -command ...)` calling
     `app_measure_movelist(app)`, `pack -side left -padx {0 6}`, `tooltip_attach(tips, btn_measure,
     tooltip_field("measure_movelist"))`.
   - `app->chk_update_ml = ttk::checkbutton(f_ms, -text "Update movelist (.ml) on Save", -variable
     app->var_update_ml)`, `pack -side left`, `tooltip_attach(tips, chk_update_ml,
     tooltip_field("update_ml_on_save"))`.
   - Call `build_override_panel(app, page)`.

2. **`build_override_panel(app, page)` (`app.py:1950-2018`):**
   - `body = tkc_widget(tk, "ttk::frame", page, "frame", NULL)`, `pack -fill both -expand 1 -pady 3`;
     `grid columnconfigure body 1 -weight 1`; `grid rowconfigure body 0 -weight 1`.
   - **Left column (`f_tr`, Traits):**
     - `f_tr = TKW(tk, "ttk::labelframe", body, "labelframe", "-text", "Traits", "-padding", "5")`,
       `grid -row 0 -column 0 -sticky ns -padx {0 6}`.
     - `hint = TKW(tk, "ttk::label", f_tr, "label", "-text", "The character's traits, shown on the movelist page. "
       "Save writes the override file (with a backup). Undo/Redo cover them.", "-style", "Muted.TLabel",
       "-wraplength", "260", "-justify", "left")`, `pack -anchor w`, `tooltip_attach(tips, hint,
       tooltip_field("override_panel"))`.
     - `app->txt_traits = TKW(tk, "text", f_tr, "text", "-height", "10", "-width", "34", "-wrap", "word", "-undo",
       "1", "-maxundo", "200")`, `pack -fill both -expand 1 -pady {4 0}`, `tkc_bind(tk, txt_traits, "<FocusOut>",
       false, on_traits_focus_out, app)`, `tooltip_attach(tips, txt_traits, tooltip_field("ov_traits"))`.
   - **Right column (`right`):**
     - `right = tkc_widget(tk, "ttk::frame", body, "frame", NULL)`, `grid -row 0 -column 1 -sticky nsew`.
     - `f_tbl = TKW(tk, "ttk::labelframe", right, "labelframe", "-text", "Moves on the page "
       "(tools/move_editor/move_overrides/char_XX.json): double-click a cell, or Enter on a row, to edit", "-padding",
       "4")`, `pack -fill both -expand 1`.
     - `app->ml_table = movelist_table_new(tk, f_tbl, on_ml_pick, on_ml_edit, on_ml_blocked, app)`,
       `pack movelist_table_path(app->ml_table) -fill both -expand 1`, `tooltip_attach(tips,
       movelist_table_view(app->ml_table), tooltip_field("ml_table"))`.
     - `f_ov = TKW(tk, "ttk::labelframe", right, "labelframe", "-text", "Selected move", "-padding", "5")`,
       `pack -fill x -pady {4 0}`.
     - `app->var_ov_title = tkc_var(tk, "ov_title")` (`""`); `ttk::label(f_ov, -textvariable var_ov_title, -font
       {TkDefaultFont 9 bold})` `pack -anchor w -pady {6 2}`.
     - `app->var_ov_note = tkc_var(tk, "ov_note")` (`""`).
     - Five field rows in order: `("name", "Name:")`, `("properties", "Properties:")`, `("input", "Measure input:")`,
       `("distance", "Distance:")`, `("setup", "Setup:")`:
       - `row = ttk::frame(f_ov)` `pack -fill x -pady 1`; `ttk::label(row, -text label, -width 14)` `pack -side left`.
       - `var = tkc_var(tk, "ov_val_<field>")`; store in `app->ov_vars[field]`.
       - For `"distance"`: `ttk::combobox(row, -textvariable var, -values {"" close mid}, -width 8, -state readonly)`
         (`tkc_list` over `{"", override_edit_distances[0], override_edit_distances[1]}`), bound `<<ComboboxSelected>>`
         -> `app_override_field_edited(app, "distance")`, `pack -side left`.
       - For the other four: `ttk::entry(row, -textvariable var)` `pack -side left -fill x -expand 1`; wired with
         `app_wire_field(tk, w, var, app->var_status, on_ov_field_commit, ctx, false, 0, 0, label_no_colon, false,
         false)` and stored in `app->ov_entry_fields[entry_idx++]`.
       - Store `w` in `app->ov_widgets[field]`; `tooltip_attach(tips, w, tooltip_field("ov_<field>"))`.
     - Flag row `rf = ttk::frame(f_ov)` `pack -fill x -pady {2 0}`:
       - `("non_attack", "No hitbox (non-attack)")`, `("attack", "Force attack")`, `("skip", "Unused (skip)")`:
         `var_b = tkc_var(tk, "ov_flag_<flag>")` set `"0"`, store in `app->ov_flags[flag]`; `ttk::checkbutton(rf,
         -text label, -variable var_b, -command ...)` -> `app_override_flag_edited(app, flag)`, `pack -side left
         -padx {0 10}`; store `cb` in `app->ov_widgets[flag]`; `tooltip_attach(tips, cb, tooltip_field("ov_<flag>"))`.
     - `ttk::label(f_ov, -textvariable var_ov_note, -style Muted.TLabel, -wraplength 900, -justify left)` `pack -anchor
       w -pady {3 0}`.
   - `tkc_on_destroy(tk, page, on_movelist_destroy, app)` covers this panel and the Measure bar.

3. **`app_build_gauge_workspace(app, page)` (`app.py:1931-1948`):**
   - `app->gauge_frame = TKW(tk, "ttk::labelframe", page, "labelframe", "-text", "On-whiff gauge of normals "
     "(atck_gauge_tbl in src/pl_act.c) [144 = 1 Bar]", "-padding", "8")`, `pack -anchor nw -fill x`.
   - `lbl_note = TKW(tk, "ttk::label", gauge_frame, "label", "-text", "One table for every character: the meter a "
     "normal grants when it misses, by button strength.", "-style", "Muted.TLabel", "-wraplength", "700", "-justify",
     "left")`, `pack -anchor w -pady {0 4}`, `tooltip_attach(tips, lbl_note, tooltip_field("gauge_note"))`.
   - `rm2 = tkc_widget(tk, "ttk::frame", gauge_frame, "frame", NULL)`, `pack -fill x`.
   - `lbl_wn = TKW(tk, "ttk::label", rm2, "label", "-text", "On Whiff (Normals - src/pl_act.c):")`, `pack -side left`,
     `tooltip_attach(tips, lbl_wn, tooltip_field("whiff_normal"))`.
   - For `i = 0 .. app->n_whiff_normal - 1` (`labels = {"L:", "M:", "H:", "Ex:"}`):
     - `ttk::label(rm2, -text labels[i])` `pack -side left -padx {4 1}`.
     - `sp_wn = TKW(tk, "ttk::spinbox", rm2, "spinbox", "-from", "0", "-to", "144", "-textvariable",
       app->var_whiff_normal[i], "-width", "4")`, `pack -side left`, `tooltip_attach(tips, sp_wn,
       tooltip_field("whiff_normal"))`; store in `app->gauge_spins[i]`. (No `_wire_field`, no `-command`, no
       `<Return>`/`<FocusOut>`, matching `app.py:1945-1947`.)
   - `app->btn_apply_normals = ttk::button(rm2, -text "Apply Normals", -command ...)` calling
     `app_apply_normal_whiff_table(app)`, `pack -side left -padx 6`. (Receives `btn_apply_normals` tip via
     `tooltips_apply`.)
   - `tkc_on_destroy(tk, app->gauge_frame, on_gauge_destroy, app)`.

**Behaviours & exact messages (in Python order):**

- **Movelist (`app_movelist.c`):**
  - `app_refresh_override_panel(app)` (`4771-4811`): return if `!app->txt_traits`. Set `ov_loading`, refresh the
    Movelist table, then replace Traits text with `override_edit_traits_text` (caller frees it). Title:
    - Selected editor entry: `"%s  [%s]"` (`em->label`, `em->input`).
    - Catalog move only: `"%s: not on the movelist page (pick it from a category)"` (`current_move->name`).
    - Neither: `"Pick a move of the movelist page in the Move list to edit its name and hints."`.
    Adapt `EdMove` to `OeMove` for `override_edit_describe(&om, app->overrides, states)`, with `EdMove.assist != NULL`
    and `em->row ? em->row->recipe : NULL`. Use `OeFieldState states[OVERRIDE_EDIT_N_FIELDS]` in
    `override_edit_fields` order. Fill enabled text fields or clear them; set enabled distance to `"readonly"`,
    other enabled text fields to `"normal"`, and disabled text fields to `"disabled"`. Set each flag to its
    enabled value or `false`, using `"normal"` or `"disabled"` for the widget. Build `var_ov_note`:
    - When name or properties is enabled, first line `"Stored in: "` plus the `"; "`-joined entries
      `"<field> \xE2\x86\x92 <note>"` (U+2192).
    - Group disabled fields with nonempty notes by the note in first-seen order: `"<f1>, <f2>: <note>"`.
    Join lines with `"\n"`, free states with `override_edit_field_states_free`, and clear `ov_loading`.
  - `app_refresh_movelist_table(app)` (`4815-4839`): return if there is no table. If there is character data, get
    the borrowed table with `editor_data_load_measured(app->repo_root)` and make one `MlRow` per `EdMove`. Fill
    `section` and `page_input` from category and input. For values 0..3, use the enabled field's text or the
    corresponding fallback (label, props joined with `", "`, `""`, or setup). Copy its enabled state to `editable`.
    `values[4]` is the row's `st/act/rec` joined with `"/"` or `"-"` when there is no row. `values[5]` is `"-"` when
    there is no row, otherwise `"not measured"` or the measured status from
    `editor_data_measured_get(measured, app->char_id, em->move_id)` (look up only a nonempty move ID).
    Both result columns are read-only. Use `editor_data_sg_move(em, &sg)`, `state_groups_editor_key(&sg)` and
    `state_groups_editor_move_free(&sg)` for the key; `ref = &app->editor_moves.v[i]`. Call
    `movelist_table_set_rows(ml_table, rows, n)`, release temporary row-owned strings, then call
    `movelist_table_select_key(ml_table, cur_key, true)` with the current editor move key or `NULL`, even at zero rows.
  - `on_ml_pick(ctx, row)` (`4841-4850`): return without a row ref or character data, or when the editor move key
    already equals `row->key`. Replace `tree_prefer` with an owned copy of `row->key` and pick the row's move.
  - `on_ml_blocked(ctx, row, field)` (`4852-4857`):
    - `"c"` or `"m"`: set `"[C] and [M] are results, not fields: Measure & Update Movelist refreshes [M]."`.
    - Else describe the ref if present and set `"%s: %s has no place for this kind of move%s"` using the name value
      (falling back to the key if absent), field, and suffix `" (<note>)."` for a nonempty note or `"."`.
  - `on_ml_edit(ctx, row, field, text)` (`4859-4870`): return without a row ref, character data, or an override var
    for the field. Call `on_ml_pick(ctx, row)` before comparing the new selected move's key to `row->key`. The
    table passes a copy of the row to the callback, but `row->ref` is borrowed. If the keys match, write the
    override var, call `app_override_field_edited(app, field)`, and refresh the override panel.
  - `app_apply_overrides_to_page(app)` (`4872-4890`): return without character data. Copy old selection keys
    (`category`, `move_id`, `input` for editor entry, catalog move key for catalog selection). Get the owned
    override-directory path from `move_catalog_override_dir(repo_root)`. Build in locals using
    `move_catalog_build_catalog(repo_root, char_id, &app->acts_meta, true, app->overrides, ov_dir, &err)`,
    `state_groups_ternary_links(repo_root, char_id, new_cat)`, and
    `editor_data_build_editor_moves(repo_root, char_id, app->char_data, new_cat, &app->bounce_rules,`
    `app->overrides, &new_moves, &err)`. Release temporary paths and failed return state before reporting failures
    through the Tk callback error path. Swap all three live collections after the builds succeed and free old data.
    Re-index `em_by_key` and `cat_by_key` by the same rules as Move-tree population (`app.py:2024-2032`).
    Restore the editor entry by the copied triple and the catalog move via
    `move_catalog_catalog_move_by_key(new_cat, mv_key)`. Refresh Move and Version dropdowns and the override panel,
    then schedule the live readout. Do not dereference old collection pointers during or after the swap.
  - `commit_overrides(app, trial, status, rebuild)` (`4892-4898`): push undo, replace the old overrides, rebuild the
    page when requested and set status. Format status into owned storage before rebuild invalidates move data.
  - `app_override_field_edited(app, field)` (`4900-4923`): return if loading, no selected editor entry or no
    character data. Describe the field, then return if disabled or its current value (flag or stripped text)
    matches the widget. Copy overrides with `pyjson_copy` and call
    `override_edit_set_field(&om, trial, field, val_json, &changed, &err)` with an owned boolean or string JSON
    value. Free the value and field states once used. On error, set status to the returned text, free trial and
    error, refresh and return. On unchanged success, free trial, refresh and return. On changed success, commit
    with `"%s: %s changed (%s). Save writes it."` (`em->label`, field, note) and `rebuild=true`.
  - `app_override_flag_edited(app, flag)` (`4925-4926`): call `app_override_field_edited(app, flag)`.
  - `app_override_traits_edited(app)` (`4928-4934`): return if loading or no character data. Read `txt_traits get
    1.0 end`, copy overrides, and call `override_edit_set_traits(trial, text)`. If unchanged, free trial and return.
    Otherwise commit with `"Traits changed. Save writes them."` and `rebuild=false`.

- **Gauge tables (`app_gauge.c`):**
  - `app_apply_normal_whiff_table(app)` (`4377-4384`) already exists in `app_cancel.c` (stage 4); `app_gauge.c` calls it
    from `btn_apply_normals` and does not write it again. What it does, which the tests below check through the button:
    1. `app_push_undo(app)`.
    2. Read each of the `n_whiff_normal` Tk variables into a temporary `int64_t vals[4]` before replacing the table.
       `tkc_var_get_int(tk, var, &out)` covers direct Tcl integers. Settle the Python `IntVar.get()` conversion
       and failure reporting in Open decision 1 before finalizing the parser. On rejected text, preserve the table
       and dirty flags. Python has already pushed its undo snapshot at that point.
    3. Replace the contents of the owned `IntVec atck_gauge_tbl` with all parsed values without a spinbox-range clamp.
    4. Set `app->normal_whiff_dirty = true; app->dirty_src_c = true;`.
    5. Call `app_sync_whiff_special_ui(app)`.
    6. Call `app_update_physics_readouts(app)`.
    7. Call `app_set_status(app, "Updated atck_gauge_tbl in memory (Save & Rebuild EXE to apply in game).")`.

**Tests:**

1. **`tools/c/editor/tests/test_app_movelist.c`:**
   - Port from `tools/move_editor/test_editor.py`:
     - `test_32_movelist_page_panel_edits_undo_and_save` (in-memory edit + undo/redo portion: Ryu `0x00`, `norm_5lp`
       has disabled `name` and normal `properties`; `sp_hadou` LP edits `name` -> `"Fireball"`, checks
       `app_overrides_dirty`, `cb_move` updated, unchanged edit adds no undo step, flag `skip` -> true, `txt_traits`
       `"Fast\nLow health"` -> `overrides["traits"]`, undo x3 restores clean state and `"Hadouken"`, redo restores
       `"Fireball"`).
     - `test_33_unsaved_override_edits_count_as_unsaved` (mutate working Traits overrides in memory and a declined
       `"Unsaved Changes"` prompt leaves the character and overrides in place).
   - Port all 6 Movelist table tests from `tools/move_editor/test_polish14.py` (`Polish14Tests`):
     - `test_the_table_lists_every_row_of_the_page`
     - `test_picking_a_table_row_selects_the_move_and_the_selection_follows`
     - `test_editing_a_cell_goes_through_the_override_and_undo_path`
     - `test_esc_cancels_and_an_unchanged_cell_makes_no_undo_step`
     - `test_enter_on_a_row_opens_the_editor_and_a_cell_without_a_place_is_refused`
     - `test_traits_stay_on_the_left_of_the_table`
   - Port from `tools/move_editor/test_layout_shell.py`:
     - `test_ctrl_z_in_the_traits_box_does_not_run_the_editors_undo`: check bypass of editor undo for a Traits
       `Text` widget. Check `Control-y` as additional coverage of the same text scope.
   - Additional checks for behaviours the Python tests miss:
     - `test_refresh_movelist_table_empty_char_data`: with `char_data == NULL` and no selected editor entry,
       refresh and check zero rows and `movelist_table_selected_key(app->ml_table) == NULL`.
     - `test_on_ml_blocked_status_messages`: editing `[C]` or `[M]` sets `"[C] and [M] are results, not fields: "`
       `"Measure & Update Movelist refreshes [M]."`. A blocked field gives `"<name>: <field> has no place for this "`
       `"kind of move (<note>)."`, with `"."` as the suffix when there is no note.
     - `test_apply_overrides_keeps_selection_and_reindexes_tree_maps`: editing a move name keeps `(category, move_id,
       input)` selected and refreshes `em_by_key`/`cat_by_key` to point inside the new vectors (no dangling pointers).
     - `test_invalid_override_value_shows_status_and_reverts`: setting `"distance"` to `"far"` sets status
       `"distance must be one of close, mid (or empty)"`, leaves `overrides` clean, and reverts the combobox.
     - `test_measure_button_calls_stage6_stub`: invoking `btn_measure` sets
       `"Not built yet: Measure & Update Movelist."`.

2. **`tools/c/editor/tests/test_app_gauge.c`** (Python has zero tests for Gauge; full behavioural coverage here):
   - `test_gauge_workspace_initial_values_and_tooltips`: `gauge_spins[0..3]` match `atck_gauge_tbl[0..3]` parsed from
     `src/pl_act.c`; all labels, spinboxes, and `"Apply Normals"` button have tooltips (`gauge_note`, `whiff_normal`,
     `whiff_L`/`M`/`H`/`Ex`, `btn_apply_normals`).
   - `test_apply_normal_whiff_table_updates_memory_dirty_and_undo`: change spinbox vars to `(3, 7, 9, 12)`, invoke
     `btn_apply_normals`, verify `atck_gauge_tbl == {3, 7, 9, 12}`, `normal_whiff_dirty == true`, `dirty_src_c == true`,
     `var_sb_dirty` includes `"gauge"`, `var_status` equals
     `"Updated atck_gauge_tbl in memory (Save & Rebuild EXE to apply in game)."`, `app_undo` restores prior values and
     clears `normal_whiff_dirty`, `app_redo` re-applies them.
   - `test_apply_accepts_out_of_spinbox_range_integer`: setting a var to `200` (above spinbox `-to 144`) is accepted
     just like Python.
   - `test_apply_bad_integer_triggers_error_and_leaves_table_intact`: after Open decision 1, set a var to `"abc"`
     and invoke the button. Check the agreed error route, unchanged table/dirty flags and Python's undo timing.
   - `test_load_char_clears_normal_whiff_dirty`: apply a table edit and type a different value without applying it.
     Switch to `0x01` with `app_load_char(app, 0x01, false)`. Check that the applied table stays in memory, the dirty
     flag clears, and the stage's normal-whiff UI sync restores the committed in-memory value to the spinbox.

- [] **Step 1:** Write `tools/c/editor/app_movelist_fields.inc`, `tools/c/editor/app_movelist.c`,
  `tools/c/editor/app_gauge_fields.inc`, and `tools/c/editor/app_gauge.c`.
- [] **Step 2:** Write `tools/c/editor/tests/test_app_movelist.c` and `tools/c/editor/tests/test_app_gauge.c`.
- [] **Step 3:** Build in an isolated build directory and run `move_editor_tests.exe app_movelist app_gauge`. Expected:
  0 warnings, 0 failures.

**Done when:** `app_movelist.c` and `app_gauge.c` implement all methods in their verified line ranges, build with 0
warnings, and all tests in `test_app_movelist.c` and `test_app_gauge.c` pass with 0 failures and 0 unexpected errors.

---

### Task 5.4: Verification and captures on real characters (supervisor)

- [] **Step 1:** Merge Tasks 5.1, 5.2, and 5.3 into HEAD. In the shell workspace test, retain the tab, order and
  padding checks. If the old all-page emptiness check remains (`test_shell.c:396-397` in the stub tree), remove it.
- [] **Step 2:** Configure and build the full tree in `tools/c/build` (`C:\msys64\mingw32\bin` first on `PATH`,
  0 compiler warnings across all targets).
- [] **Step 3:** Run `tools/c/build/tools_c_tests.exe` once and `tools/c/build/move_editor_tests.exe` once. Expected:
  0 failures across all suites, 0 visible windows, 0 native dialogs, `git status` shows zero edits to `src/`, `data/`,
  `tools/move_editor/move_overrides/`, or `tools/move_editor/editor_state.json`.
- [] **Step 4:** Verify the Stage 5 portion of `TooltipCoverageTests.test_every_widget_has_a_tooltip`
  (`test_tooltips.py:36,73-96`) for Ryu `0x00`, Mega Man `0x1C`, Sakura `0x22`, and Morrigan `0x0B`.
  Use the Python test's widget-class and container exclusions when checking all four Stage 5 pages.
- [] **Step 5:** Start `tools/c/build/move_editor.exe --repo <throwaway>` minimized/non-activating against a throwaway
  repo-link folder outside the repository (isolated `editor_state.json`), capture with `PrintWindow` (with CBT
  foreground guard) in **both light and dark themes** for each of the four Stage 5 workspaces:
  - **Character:** Ryu `0x00` (default air-dash family, expected two columns at 1580 px when `char_box` is
    1100-1999 px wide, jump readouts) and Spider-Man `0x0C` (own air-dash routine and Dash constants).
  - **Assists & Timers:** Ryu `0x00` (three slots side by side with Greek titles, Props footer) and Mega Man `0x1C` or
    Wolverine `0x07` (timer rows) and Silver Samurai `0x2F` (multi-THC gamma slot).
  - **Movelist:** Ryu `0x00` (Measure bar, Traits text box on left, `MovelistTable` with `[C]`/`[M]` columns on right,
    Selected Move fields/flags/Stored-in note below; check dark theme colors on `txt_traits`).
  - **Gauge tables:** Ryu `0x00` (L/M/H/Ex spinboxes populated from `src/pl_act.c`, Apply Normals button).
- [] **Step 6:** Record any Stage 5 Tk 8.6 findings in `docs/superpowers/specs/2026-11-26-move-editor-c-design.md`
  under `## Risks`.

---

## Follow-ups (not in this plan)

These Python behaviours and oddities are copied faithfully in Stage 5 per the port rules; any cleanup belongs after
Stage 8:

1. **Walk-speed note tooltip key (`char_panel.py:196`):** applies `FIELD_TOOLTIPS["char_hint"]` to the walk-speed note
   label (same key as the top workspace hint). Copied as-is.
2. **Exact vs tolerance comparison in `char_panel.py:444` vs `459`:** `_char_commit` tests `v != cur` exactly while
   `_char_commit_const` tests `abs(v - c.value) < 1e-9`. Copied as-is.
3. **String match `"twin=False"` in `_stage_op` (`app.py:4716`):** routes to the twin confirmation prompt by matching
   `"twin=False"` in `SrcPatchErr.msg` (`src_patch.c:271` emits the identical text) instead of a typed error code.
   Copied as-is.
4. **Silent refresh on invalid assist offset / timer input (`app.py:4662-4664, 4697-4699`):** refreshes the panel
   silently without setting a status error or marking the spinbox invalid (unlike `_wire_field` fields). Copied as-is.
5. **Running `tooltips_apply(app->tips, ".")` on every assist rebuild (`app.py:4514`):** walks the entire root tree
   (existing tips are never replaced). Copied as-is; could be narrowed to `assist_box`/`timer_box` later.
6. **`_on_ml_edit` pick-before-key-check order (`app.py:4864-4866`) and empty-table `select_key` (`app.py:4839`):**
   `_on_ml_edit` calls `_on_ml_pick(row)` before testing `editor_key(em) != row.key`, and `_refresh_movelist_table`
   calls `select_key` even when `char_data` is `NULL`. Copied as-is.
7. **Gauge spinboxes have no `_wire_field` and no apply-time range clamp (`app.py:1945-1947,4379`):** values apply
   only on `"Apply Normals"` and typed integers outside `0..144` are accepted. `load_char` clears `normal_whiff_dirty`
   (`app.py:2322`) while retaining the in-memory table. The UI sync writes that table back into the spinboxes.
8. **Duplicate `src_stage_op_describe(op)` after twin retry (`app.py:4719, 4729`):** after retrying with `twin=False`,
   the status message still describes the original `op` (without `" twin=False"`). Copied as-is.

---

## Open decisions for the supervisor

1. **Gauge conversion and error route.** Match Python's `int(IntVar.get())` on pasted/typed input
   (`app.py:564,4378-4379`). The existing C getter only checks Tcl integers. Confirm the conversion fallback,
   representable range and exact error text against the Python Tk version, then choose how to report rejection
   from the C callback. `tkc_set_error_handler` can observe a `util_die` inside a Tk callback (`tkc.h:68-77,131`).
   Python pushes undo first and leaves the table and dirty flags intact on failure. The public C entry point can
   also be called outside a Tk callback, so settle its failure behavior before specifying any fatal call there.
2. **Primary-state helper.** The Stage 3 Task 3.5 contract does not name or type this Python helper. Confirm how the
   Stage 3 navigation owner ports `app.py:2593-2604`. Before dispatch, agree the Task 5.0 public signature and make
   the implementation and Assists caller use it. The proposed signature takes `const McStatePtrs *`.
3. **Assist numeric input outside the existing parser's domain.** Python can parse Unicode decimal digits and
   integers wider than 64 bits before the source writer applies its bounds. The C parser is ASCII and dies on
   overflow (`util.h:140-156`, `util.c:502-541`). Decide how to preserve the writer's exact refusal for out-of-range
   valid decimals and how to handle Unicode digits in editable spinbox text.
