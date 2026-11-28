# The move editor in C, stage 3 (a character loads): implementation plan

> **For the workers:** each task writes only its named files and never commits, stages, bumps `VERSION`, or tags without supervisor coordination. Each builds in its own directory outside the repo (`cmake -G Ninja -S tools/c -B <build> -DCMAKE_C_COMPILER=C:/msys64/mingw32/bin/gcc.exe`, `C:\msys64\mingw32\bin` first on `PATH`). Checkboxes: `[]` to do, `[/]` in progress, `[-]` deferred, `[x]` done.

**Status (2026-11-27): Stage 3 planned (`mv-8mk.1.13`); ready for implementation (`mv-8mk.1.14`, assignee `agy-neon`).**

**Goal:** The C move editor loads any real character (0x00–0x3A); Character, Palette, and Form selectors update state; the Move workspace hosts the vertical/horizontal `ttk::panedwindow` panes, the live `MoveTreeView`, and the tree footer (`Version`, `Hit row`, `Sync`, `Discard Action`, `+ New Attack`); navigation synchronizes `current_action`, `current_move`, `current_editor_move`, `current_version_key`, and `current_atck_no`; full model Undo/Redo (60-step cap) and `Discard Action` work cleanly; the full keymap dispatcher (`_bind_shortcuts`, `app_press_key`, `F6` pane cycling, `[`/`]` state stepping, class overrides, `TCombobox` `<Up>`/`<Down>` stepping) dispatches cleanly; and the status bar displays unsaved areas. Canvas, Dock, Inspector, Character/Assist/Movelist/Gauge workspaces, and Save/Jobs remain empty panes / safe stubs until Stages 4–6.

**Architecture:** `App` stays one flat struct in `tools/c/editor/app.h`, built from per-section `app_<section>_fields.inc` headers. Task 3.4 installs the `app.h` layout, `app_vars.c`, and safe stub `.c` files for Stages 4–6 so every commit compiles and links cleanly; later stages replace only their own `.c` and `.inc` files.

**Tech stack:** C11 (`-Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes -Wmissing-prototypes`), 32-bit MinGW GCC (`C:/msys64/mingw32/bin/gcc.exe`, `-mfpmath=sse -msse2`), Tcl/Tk 8.6.18, CMake + Ninja, `-Wl,--large-address-aware`.

**Spec & inventory:**
- Design: `docs/superpowers/specs/2026-11-26-move-editor-c-design.md` (with Stage 1 & Stage 2 Tk 8.6 findings recorded under `## Risks`)
- Whole-port plan: `docs/superpowers/specs/2026-11-27-move-editor-c-port-plan.md`
- Stage 3 inventory: `docs/superpowers/specs/2026-11-27-move-editor-c-stage3-inventory.md`

---

## Global constraints

- C11, 0 compiler warnings across all targets, no C++, no new Python, lines <= 120 columns.
- Only `tools/c/editor/tkc.c` includes `tcl.h` or `tk.h`; no Tcl script text in C outside `tkc.c` (only Tcl words via `TKC`/`TKW`/`tkc_try`/`tkc_list`).
- Non-ASCII literals (e.g. `─` U+2500 in dropdown headers, `•` U+2022, `…` U+2026, `→` U+2192, `▶` U+25B6, `—` U+2014) MUST be written as explicit UTF-8 `\x` escapes with code-point comments.
- No test shows a visible window (`tkc_new(true, ...)` withdrawn root) and no test opens a native modal dialog (`tkc_set_msg_hook` intercepts all message boxes).
- Tests write only under `test_tmp()` (or never to disk); tests NEVER touch `tools/move_editor/editor_state.json`, `src/`, `data/`, or `ports/build-dist/`.
- Real-character tests load characters read-only and assert structural / library-computed invariants rather than hardcoded frame-data tables (except structural regression checks directly ported from named Python tests such as Strider `sp_murakumo` `0x30`/`0x32`, `sp_warp`, Sakura forms, Ryu `6+HP`/`6+HK`).
- Do NOT edit `tools/c/README.md` or `.agent/knowledge.json`; do NOT run Python tests or start the game.
- Ported tests keep their Python method name and cite the source class/file in a comment.

## Review focus

1. **Mid-load failure & clean state swap:** If `c_data_load_character`, catalog construction, `editor_moves`, or `src_stage_open` fails (or `util_die` jumps inside a callback), the window stays open and the previous `App` model stays intact (load into stack/temp locals before freeing and replacing `app->char_data`, `char_catalog`, `editor_moves`, `src_stage`, `sg_tree`, `overrides`).
2. **Undo/redo & baseline ownership:** Every string and vector inside `EditorSnapshot` is deep-copied (`c_data_seq_items_copy`, `c_data_hit_data_copy`, `src_stage_ops_copy`, `pyjson_copy`) and freed cleanly on eviction past 60, `redo_stack` clear, character switch, and `app_free`.
3. **Number parsing fidelity:** `_parse_int` tries base 10 before base 0 (`"007"` -> `7`, `"0x10"` -> `16`); `_parse_float` accepts comma as decimal separator and rejects `nan`/`inf` via `pyfloat_from_str`. Status messages on invalid bounds/text match `app.py:838-840` byte for byte.
4. **Widget destruction & timer hygiene:** `ScrollableFrame` cancels its 60 ms resize timer and clears `<MouseWheel>` global binding on `<Destroy>`; `_wire_field` drops/cleans per-widget trace and heap state on `<Destroy>`; `_place_sashes` timer cancels cleanly in `app_free`/container `<Destroy>`.
5. **No native dialog in headless runs:** Every `tkc_msg_*` call passes through `tkc_set_msg_hook`; `load_char(..., prompt_dirty=true)` with unsaved changes tests Yes / No / Cancel via the hook without spawning a Win32 message box.

## Not in this stage

- Canvas sprite/box rendering & interactive mouse drag (`app_canvas.c`), hitbox inspector (`app_boxes.c`), Dock playback/timeline/frame fields/live readout (`app_dock.c`), Inspector 3-tab notebook & HitData/Bounce/Cancel UI (`app_inspector.c`, `app_hit_data.c`, `app_cancel.c`) — **Stage 4**.
- `char_panel.c`, `app_assists.c`, `app_movelist.c`, `app_gauge.c` — **Stage 5**.
- `app_save.c` (`save_all`, atomic C/BIN/override writes), `app_jobs.c` (threaded measure/rebuild), `app_test_game.c`, `app_dialogs.c` (backup/git dialogs), per-thread `util_die_hook` — **Stage 6**.

## Task dependency order

- **Parallel Wave 1:** Task 3.1 (Bridge message boxes) + Task 3.2 (Library snapshot copies) + Task 3.3 (`app_fields`)
- **Sequential Barrier:** Task 3.4 (`app.h`, `.inc` files, `app_vars.c`, Stage 4–6 stubs) — after 3.1, 3.2, 3.3
- **Parallel Wave 2:** Task 3.5 (`app_nav.c`) + Task 3.6 (`app_undo.c`) + Task 3.7 (`app_tree.c` & `app_keys.c` & `app_shell.c` wiring) — after 3.4 (all three compile against `app.h` and their own test files; coordinate `test_app_nav.c`, `test_app_undo.c`, `test_app_tree.c`, `test_app_keys.c`, `test_shell.c` with no shared edits except `app_shell.c` in 3.7)
- **Final Verification:** Task 3.8 (integrated build `tools/c/build`, full `tools_c_tests` & `move_editor_tests` run, light/dark `PrintWindow` captures on real characters).

---

### Task 3.1: Bridge message boxes (`tkc`)

**Files:**
- Modify: `tools/c/editor/tkc.h`, `tools/c/editor/tkc.c`, `tools/c/editor/tests/test_tkc_events.c`

**Interfaces:**
- Consumes: Stage 2 `tkc.h` (`TKC` / `tkc_try` / `tkc_result`).
- Produces (`tools/c/editor/tkc.h`):

```c
typedef enum { TKC_MSG_INFO, TKC_MSG_ERROR, TKC_MSG_YESNO, TKC_MSG_YESNOCANCEL } TkcMsgKind;
typedef enum { TKC_MSG_OK = 0, TKC_MSG_YES = 1, TKC_MSG_NO = 2, TKC_MSG_CANCEL = 3 } TkcMsgResult;

typedef TkcMsgResult (*TkcMsgHook)(void *ctx, TkcMsgKind kind, const char *parent, const char *title,
                                   const char *msg);
void tkc_set_msg_hook(Tkc *tk, TkcMsgHook fn, void *ctx); /* NULL restores native tk_messageBox */

/* parent NULL defaults to ".". Return values map Tcl tk_messageBox results ("ok", "yes", "no", "cancel"). */
void tkc_msg_info(Tkc *tk, const char *parent, const char *title, const char *msg);
void tkc_msg_error(Tkc *tk, const char *parent, const char *title, const char *msg);
bool tkc_msg_yesno(Tkc *tk, const char *parent, const char *title, const char *msg);
/* TKC_MSG_YES, TKC_MSG_NO, or TKC_MSG_CANCEL (Python's True, False, None). */
TkcMsgResult tkc_msg_yesnocancel(Tkc *tk, const char *parent, const char *title, const char *msg);
```

- [] **Step 1:** Add message-box hook test cases to `tools/c/editor/tests/test_tkc_events.c`:
  - `test_msg_hook_intercepts_all_kinds`: install hook logging `(kind, parent, title, msg)`; call `tkc_msg_info`, `tkc_msg_error`, `tkc_msg_yesno`, `tkc_msg_yesnocancel` with `parent=NULL` (verifies `"."`) and `parent=".dlg"` and Tcl metacharacters (`"{a} $b [c]"`); verify exact arguments and `YES`/`NO`/`CANCEL` returns (`true`/`false`/`TKC_MSG_CANCEL`); restore `NULL` hook cleanly before exit.
- [] **Step 2:** Implement `tkc_set_msg_hook` and `tkc_msg_*` in `tkc.c`. When hook is `NULL`, build exact `tk_messageBox` argument words (`-icon info|error|question`, `-type ok|yesno|yesnocancel`, `-parent <parent|".">`, `-title <title>`, `-message <msg>`) and map `"yes"`/`"no"`/`"cancel"`/`"ok"`.
- [] **Step 3:** Build in isolated build dir; run `move_editor_tests.exe tkc tkc_events`. Expected: 0 warnings, 0 failures.

---

### Task 3.2: Library deep-copy and free helpers for `EditorSnapshot`

**Files:**
- Modify: `tools/c/lib/c_data.h`, `tools/c/lib/c_data.c`, `tools/c/lib/src_stage.h`, `tools/c/lib/src_stage.c`
- Modify: `tools/c/tests/test_c_data.c`, `tools/c/tests/test_src_stage.c`

**Interfaces:**
- Produces (`tools/c/lib/c_data.h`):

```c
typedef VEC(SeqItem) SeqItemVec;
SeqItemVec c_data_seq_items_copy(const SeqItem *items, size_t n);
void c_data_seq_items_free(SeqItemVec *v);
FrameBoxVec c_data_frame_boxes_copy(const FrameBox *v, size_t n);
HitBoxVec c_data_hit_boxes_copy(const HitBox *v, size_t n);
HitDataVec c_data_hit_data_copy(const HitData *v, size_t n);
void c_data_hit_data_free(HitDataVec *v);
BounceVec c_data_bounce_rules_copy(const BounceRule *v, size_t n);
void c_data_bounce_rules_free(BounceVec *v);
CancelVec c_data_cancel_rules_copy(const CancelRule *v, size_t n);
void c_data_cancel_rules_free(CancelVec *v);
IntVec c_data_intvec_copy(const int64_t *v, size_t n);
```

- Produces (`tools/c/lib/src_stage.h`):

```c
typedef VEC(SrcStageOp) SrcStageOpVec;
SrcStageOpVec src_stage_ops_copy(const SrcStageOp *ops, size_t n);
void src_stage_ops_free(SrcStageOpVec *ops);
```

- [] **Step 1:** Add unit tests to `test_c_data.c` and `test_src_stage.c`:
  - `test_snapshot_copy_helpers`: copy non-trivial `SeqItem` vector (`SEQ_ITEM_FRAME`, `SEQ_ITEM_NEXT` with target string, `SEQ_ITEM_RAW`), `FrameBoxVec`, `HitBoxVec`, `HitDataVec` (with `NULL` and non-empty `comment` strings), `BounceVec`, `CancelVec`, `IntVec`; mutate copies and originals independently; verify original/copy isolation and empty vector (`n=0`) edge cases.
  - `test_src_stage_ops_copy`: copy mixed `SrcOp`s including `nml` with allocated `NmlRule` comments and `macro` strings; mutate copy, reset `SrcStage` from copied ops, free cleanly.
- [] **Step 2:** Implement `c_data_*_copy` / `c_data_*_free` (note `c_data.c` already has internal free loops in `c_data_free` — reuse shared item free helpers) and promote `op_copy`/`op_free` in `src_stage.c` behind `src_stage_ops_copy`/`src_stage_ops_free`.
- [] **Step 3:** Build and run `tools_c_tests.exe c_data src_stage`. Expected: 0 warnings, 0 failures.

---

### Task 3.3: `app_fields` (`_parse_int`, `_parse_float`, `ChoiceModel`, `ScrollableFrame`, `_wire_field`)

**Files:**
- Create: `tools/c/editor/app_fields.h`, `tools/c/editor/app_fields.c`
- Create: `tools/c/editor/tests/test_app_fields.c`

**Interfaces (`tools/c/editor/app_fields.h`):**

```c
#ifndef MVC2EDITOR_APP_FIELDS_H
#define MVC2EDITOR_APP_FIELDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "tkc.h"
#include "util.h"

bool app_parse_int(const char *text, int64_t *out);
bool app_parse_float(const char *text, double *out);

typedef struct {
    Tkc *tk;
    const char *var; /* non-owning Tkc var name; NULL allowed */
    StrList values;
    int idx;
} ChoiceModel;

void choice_model_init(ChoiceModel *m, Tkc *tk, const char *var);
void choice_model_free(ChoiceModel *m);
void choice_model_set_values(ChoiceModel *m, const char *const *vals, size_t n);
size_t choice_model_count(const ChoiceModel *m);
const char *choice_model_at(const ChoiceModel *m, size_t i);
int choice_model_current(const ChoiceModel *m);          /* -1 when none matches */
int choice_model_set_current(ChoiceModel *m, int index); /* sets var if valid */

typedef struct ScrollableFrame ScrollableFrame;
ScrollableFrame *scrollable_frame_new(Tkc *tk, const char *parent); /* caller packs outer path */
const char *scrollable_frame_path(const ScrollableFrame *sf);
const char *scrollable_frame_canvas(const ScrollableFrame *sf);
const char *scrollable_frame_inner(const ScrollableFrame *sf);
void scrollable_frame_recolor(ScrollableFrame *sf, const char *bg);

typedef struct App App;
typedef void (*AppFieldApplyFn)(void *ctx);
typedef struct AppField AppField; /* owned by its widget via tkc_on_destroy */

AppField *app_wire_field(Tkc *tk, const char *widget, const char *var, const char *status_var,
                         AppFieldApplyFn apply, void *ctx, bool numeric, int64_t lo, int64_t hi,
                         const char *name, bool real, bool is_spinbox);
/* Test & script hooks mirroring Python _mv_commit / _mv_focus_in / _mv_escape / _mv_step */
void app_field_focus_in(AppField *f);
void app_field_commit(AppField *f, const char *trigger);
void app_field_escape(AppField *f);
void app_field_step(AppField *f, int delta);

#endif
```

- [] **Step 1:** Write `tests/test_app_fields.c` covering:
  - `test_parse_int_and_float`: `"007"`->7, `" 0x10 "`->16, `"-5"`, `"banana"` fail, `"1,25"`->1.25, `"nan"`/`"inf"` fail.
  - `test_choice_model_tracks_var_and_index`: `set_values`, `set_current` sets `var`, external `tkc_var_set` to a listed string resolves `current`, out-of-range keeps index, empty reset.
  - `test_scrollable_frame_configure_recolor_wheel_and_destroy`: `canvas`/`inner` exist, `<Configure>` on `canvas` adjusts embedded window width immediately once then debounces 60 ms, `recolor`, `<Destroy>` with 60 ms timer pending runs zero callbacks and calls no error handler.
  - `test_wire_field_commit_invalid_escape_and_step`: matches `test_layout_shell.py` (`test_frame_field_applies_on_focus_loss` via FocusOut check, `test_unusable_frame_value_turns_the_field_red` invalid state + status message containing `"banana"` and bounds, Escape restoring `orig`, `Shift+Up`/`Shift+Down` step +/-10 and real +/-1.0, trace clearing `invalid` once valid text is typed, spinbox `-command` wiring, widget destroyed cleans up with zero trace leaks).
- [] **Step 2:** Implement `app_fields.c` matching `app.py:193-303` and `822-905` (`-textvariable`/`get` via `tkc_var_get(tk, var)` or `TKC(tk, widget, "get")`!). Note `tkc_command` owner ensures trace & `AppField` clean up cleanly on `tkc_on_destroy`. Check if `apply` inside `commit` needs an unowned or safe callback context when a panel is rebuilt.
- [] **Step 3:** Build and run `move_editor_tests.exe app_fields`. Expected: 0 warnings, 0 failures.

---

### Task 3.4: App frame (`app.h`, `.inc` headers, `app_vars.c`, Stage 4–6 stub files)

**Files:**
- Modify: `tools/c/editor/app.h`, `tools/c/editor/app_shell.c`
- Create (section `.inc` headers):
  - `app_vars_fields.inc`, `app_nav_fields.inc`, `app_undo_fields.inc`, `app_tree_fields.inc`, `app_keys_fields.inc`
  - Placeholders (empty/minimal typedef struct safety comments for later stages): `app_canvas_fields.inc`, `app_boxes_fields.inc`, `app_dock_fields.inc`, `app_inspector_fields.inc`, `app_hit_data_fields.inc`, `app_cancel_fields.inc`, `app_assists_fields.inc`, `app_movelist_fields.inc`, `app_gauge_fields.inc`, `app_save_fields.inc`, `app_jobs_fields.inc`, `app_test_game_fields.inc`, `app_dialogs_fields.inc`, `char_panel_fields.inc`
- Create: `tools/c/editor/app_vars.c`
- Create (Stage 4–6 stubs implementing only cross-section prototypes declared in `app.h` cleanly): `app_canvas.c`, `app_boxes.c`, `app_dock.c`, `app_inspector.c`, `app_hit_data.c`, `app_cancel.c`, `app_assists.c`, `app_movelist.c`, `app_gauge.c`, `app_save.c`, `app_jobs.c`, `app_test_game.c`, `app_dialogs.c`, `char_panel.c`
- Create: `tools/c/editor/tests/test_app_vars.c`

**Interfaces (`app.h` cross-section prototypes & constants):**
- Move/expose `APP_BOX_COLORS[8]`, `APP_BOX_SLOT_ORDER[8]`, `APP_LIVE_COLS[5]`, `APP_LIVE_DEBOUNCE_MS` (`150`), `APP_LIVE_DIFF_BG`.
- Declare `app_vars_init(App *app)`, `app_vars_free(App *app)`.
- Declare cross-section prototypes for Stage 3 (`app_nav`, `app_undo`, `app_tree`, `app_keys`) and stubbed prototypes for Stage 4–6 callbacks (`app_build_centre`, `app_build_inspector`, `app_build_dock`, `app_build_character_workspace`, `app_build_assist_workspace`, `app_build_movelist_workspace`, `app_build_gauge_workspace`, `app_redraw_canvas`, `app_center_canvas`, `app_get_frame_box`, `app_stop_play`, `app_refresh_src_panels`, `app_refresh_override_panel`, `app_apply_overrides_to_page`, `app_refresh_move_timeline`, `app_schedule_live_readout`, `app_refresh_timeline`, `app_sync_frame_to_ui`, `app_sync_hit_data_to_ui`, `app_sync_whiff_special_ui`, `app_update_physics_readouts`, `app_sync_cancel_to_ui`, `app_save_all`, `app_test_in_game`, `app_measure_movelist`, `app_on_rebuild_exe`, `app_open_backup_dialog`, `app_open_git_dialog`, `app_duplicate_current_frame`, `app_delete_current_frame`, `app_first_frame`, `app_last_frame`, `app_prev_frame`, `app_next_frame`, `app_toggle_play`, `app_key_inspector`, `app_key_box_*`, `app_toggle_layer`, `app_key_zoom_*`).

- [] **Step 1:** Write `tests/test_app_vars.c` verifying every Stage 3 variable name & default value in `app_new` (matching `app.py:472-623`), `cb_cat` count (`28`, `"All Categories"` first), initial `bounce_rules`/`cancel_rules`/`atck_gauge_tbl` non-empty on the repo, and clean `app_free`.
- [] **Step 2:** Create the `.inc` files, `app_vars.c`, and all 14 Stage 4–6 stubs (guarded on `NULL` widgets so calls during Stage 3 `load_char` never crash or pollute `var_status`). Wire `app_vars_init`/`app_vars_free` into `app_shell.c` without breaking `test_shell.c` yet (Tasks 3.5–3.7 mount panels and replace `not_built`). Note: `app_shell.c` should delegate variable setup to `app_vars_init` once, avoiding duplicate `.2` names!
- [] **Step 3:** Build cleanly (all targets) and run `move_editor_tests.exe app_vars shell`. Expected: 0 warnings, 0 failures.

---

### Task 3.5: `app_nav.c` (character load, forms, palette, move/action/version/hit sync, statusbar)

**Files:**
- Create: `tools/c/editor/app_nav.c`
- Create: `tools/c/editor/tests/test_app_nav.c`

**Interfaces (in `app.h` + `app_nav_fields.inc`):**
- `bool app_load_char(App *app, int char_id, bool prompt_dirty);`
- `void app_set_form(App *app, int form_idx);`
- `void app_refresh_action_list(App *app, bool keep_current);`
- `bool app_jump_to_state(App *app, int64_t group, int64_t anim_idx, bool sync_hit);`
- `void app_refresh_move_dropdown(App *app);`
- `void app_refresh_version_dropdown(App *app);`
- `void app_pick_editor_move(App *app, const EdMove *em);`
- `void app_select_catalog_move(App *app, const McMove *mv);`
- `void app_set_version(App *app, const char *vkey);`
- `void app_sync_hit_from_action(App *app, const ActionEntry *act);`
- `void app_select_action(App *app, const ActionEntry *act, bool sync_hit);`
- `void app_refresh_atck_dropdown(App *app);`
- `void app_select_atck_no(App *app, int64_t atck_no, bool from_sync);`
- `void app_add_hit_data_entry(App *app);`
- `void app_refresh_statusbar(App *app);` (replaces static placeholder in `app_shell.c`; `app_unsaved_areas` returns `StrList`)
- `bool app_overrides_dirty(const App *app);`
- `void app_on_char_selected`, `app_on_palette_selected`, `app_on_form_selected`, `app_on_hit_row_spin`

- [] **Step 1:** Write `tests/test_app_nav.c` porting:
  - `test_08_strider_moves_sync_undo_discard` (items 1–4: Strider `0x05`, `sp_murakumo` LP->`0x30` / HP->`0x32`, `sp_warp` `no_active_hit_data=true` & `var_hd_summary` contains `"No Attack Hitbox"`, `sp_formation_a` includes `(21,17)`, `(23,16)`, `(23,35)`, `_select_atck_no(0x4C)` jumps to `sp_jexcalibur` group 21).
  - `test_14_move_dropdown_groups_by_category_in_order`, `test_15_unused_move_is_tagged` (Sakura `sp_jshouou` unused count), `test_16_strider_followups_between_specials_and_hypers`, `test_17_picking_a_move_opens_its_state_and_a_state_maps_back` (Ryu Stand LP, Hadouken LP/HP version sync, jump `(7,2)` -> Stand HP & `(21,3)` -> Shoryuken HP, alpha Assist stays selected).
  - `test_35_command_normal_selects_its_hit_data` (Ryu `6+HP`, `6+HK`).
  - `test_38_form_selector_exists_only_for_characters_with_forms`, `test_40`–`test_45` (Sakura form switching on editor moves & "Other" catalog moves, shared move preserves form, Ryu ignores form).
  - `test_09b_redirected_normal_shows_its_chain` (`plain_redirect` check on Ryu `(20,3)` vs `(20,1)`).
  - `EditorStanceTests` behavioral checks on Spider-Man `0x0C` (`sp_webball`, `sp_swing` with air/ground stance).
  - `load_char(..., prompt_dirty=true)` dirty prompt Cancel/No/Yes via `tkc_set_msg_hook`; `app_unsaved_areas` & `var_sb_dirty` strings; `app_add_hit_data_entry` allocates >= `0x12`, sets `dirty_data`, sets status; mid-load error (invalid `char_id` `-1`) keeps prior loaded character intact (Review Focus #1).
- [] **Step 2:** Implement `app_nav.c` and integrate `app_refresh_statusbar` into `app_shell.c`. Ensure `app_sync_hit_from_action` / `app_select_atck_no` sets `var_hd_summary` `"No Attack Hitbox"` whenever `no_active_hit_data` is true (so Stage 3 passes `test_08` part 2 cleanly even before Stage 4 builds the HitData UI). Ensure `load_char` prepares new character state before swapping/freeing previous state.
- [] **Step 3:** Build and run `move_editor_tests.exe app_nav`. Expected: 0 warnings, 0 failures.

---

### Task 3.6: `app_undo.c` (snapshots, undo/redo, discard action)

**Files:**
- Create: `tools/c/editor/app_undo.c`
- Create: `tools/c/editor/tests/test_app_undo.c`

**Interfaces (in `app.h` + `app_undo_fields.inc`):**
- `typedef struct EditorSnapshot EditorSnapshot;`
- `EditorSnapshot *app_capture_snapshot(App *app);`
- `void app_snapshot_free(EditorSnapshot *snap);`
- `void app_restore_snapshot(App *app, const EditorSnapshot *snap);`
- `void app_push_undo(App *app);`
- `void app_update_undo_buttons(App *app);`
- `void app_undo(App *app);`
- `void app_redo(App *app);`
- `void app_discard_selected_action(App *app);`

- [] **Step 1:** Write `tests/test_app_undo.c` covering:
  - `test_08_strider_moves_sync_undo_discard` (item 5: mutate `hit_data`, push undo, `undo`, `redo`, `discard_selected_action` restores baseline, `undo` restores discard!).
  - `test_undo_cap_60_and_redo_clear`: push 65 edits, assert `undo_stack` stays capped at 60, assert new edit clears `redo_stack`, verify `btn_undo`/`btn_redo` and menu entries (`undo`/`redo`) enabled/disabled states.
  - `test_snapshot_restores_all_collections`: round-trip mutations across `sequences`, `frame_boxes`, `hit_boxes`, `hit_data`, `bounce_rules`, `cancel_rules`, `atck_gauge_tbl`, `overrides`, and `src_stage` ops + dirty flags.
- [] **Step 2:** Implement `app_undo.c` using `c_data_*_copy`/`free`, `src_stage_ops_copy`/`free`, and `pyjson_copy`/`equal`.
- [] **Step 3:** Build and run `move_editor_tests.exe app_undo`. Expected: 0 warnings, 0 failures.

---

### Task 3.7: `app_tree.c`, `app_keys.c`, and shell wiring (`app_shell.c`)

**Files:**
- Create: `tools/c/editor/app_tree.c`, `tools/c/editor/app_keys.c`
- Modify: `tools/c/editor/app_shell.c`, `tools/c/editor/key_actions.c` (if `key_inspector*` / `key_workspace_n` helper needed), `tools/c/editor/tests/test_shell.c`
- Create: `tools/c/editor/tests/test_app_tree.c`, `tools/c/editor/tests/test_app_keys.c`

**Interfaces (in `app.h` + `app_tree_fields.inc` + `app_keys_fields.inc`):**
- `void app_build_move_workspace(App *app, const char *page);`
- `void app_populate_move_tree(App *app);`
- `void app_sync_tree_highlight(App *app);`
- `bool app_apply_saved_sashes(App *app);`
- `void app_read_sashes(App *app, PyJson *sashes_obj);`
- `void app_bind_shortcuts(App *app);`
- `bool app_press_key(App *app, const char *spec, const char *widget, unsigned state);`
- `void app_cycle_pane(App *app, int delta);`
- `void app_step_state(App *app, int delta);`

- [] **Step 1:** Write `tests/test_app_tree.c` and `tests/test_app_keys.c`:
  - `test_app_tree.c`: ports `LayoutShellTests.test_picking_a_tree_item_selects_that_state`, `test_tree_search_narrows`; `Polish14Tests.test_a_move_with_versions_has_version_rows_that_select_them`, `test_a_hit_row_of_the_tree_selects_that_row`, `test_the_hit_row_box_reaches_a_row_the_tree_does_not_list` (valid + out-of-range spinbox snap-back & status message), `test_search_matches_version_and_hit_rows`; `RememberedStateTests` round-trip of `tree_search` & `sashes`. Also checks `_build_tree_foot` widgets, tooltips, and sash cleanup on destroy.
  - `test_app_keys.c`: ports `KeyTableTests` (`test_every_key_has_a_handler_a_binding_and_a_menu_entry`, `test_a_key_with_a_control_held_never_reaches_a_plain_canvas_key`, `test_plain_canvas_keys_are_not_global`), `NavigationKeyTests` (`test_ctrl_1_to_5_select_the_workspaces`, `test_ctrl_1_to_5_work_inside_a_text_field`, `test_ctrl_tab_is_bound_on_the_classes_that_use_it_themselves`, `test_ctrl_f_*`, `test_ctrl_p_*`, `test_the_goto_box_*`, `test_escape_closes_the_goto_box`, `test_tree_keys_select_fold_and_unfold`, `test_enter_in_the_tree_picks_the_move`), `LayoutShellTests` (`test_f6_cycles_the_four_panes`, `test_bracket_keys_step_the_state`), `FrameCommandKeyTests.test_ctrl_r_reloads_the_character` / `asks_before_it_throws_edits_away`, `EditorStanceTests._step_state` on Spider-Man `sp_swing` (`(21,12)`), plus `TCombobox` `<Up>`/`<Down>` stepping.
- [] **Step 2:** Implement `app_tree.c`, `app_keys.c`, and update `app_shell.c` (`app_new` builds Move workspace, binds shortcuts, loads `0x00`; toolbar & menu commands for Stage 3 are wired; `state_snapshot`/`restore_state` handles live `tree_search` and `sashes`). Update `test_shell.c` (`test_find_and_go_to_still_say_not_built_yet`, `test_every_later_command_says_so`, `test_what_the_shell_cannot_apply_is_kept`) to match live Stage 3 behavior.
- [] **Step 3:** Build cleanly and run `move_editor_tests.exe app_tree app_keys shell`. Expected: 0 warnings, 0 failures.

---

### Task 3.8: Verification and captures on real characters

- [x] **Step 1:** Configure and build the full tree in `tools/c/build` (`C:\msys64\mingw32\bin` first on `PATH`, 0 compiler warnings across all targets).
- [x] **Step 2:** Run `tools/c/build/tools_c_tests.exe` once and `tools/c/build/move_editor_tests.exe` once. Expected: 0 failures across all suites.
- [x] **Step 3:** Capture `tools/c/build/move_editor.exe` in light and dark mode on real characters (Ryu `0x00` default and Sakura `0x22` showing the Form selector) using a throwaway repo-link folder outside the repository (`--repo <throwaway>`, isolated `editor_state.json`) launched minimized/non-activating and captured via `PrintWindow` with a foreground CBT guard (`SetWindowPos` / `SetForegroundWindow` guard). Inspect captures to verify: paned Move workspace, populated move tree with bold folders and shared markers, tree footer controls, toolbar Character/Palette/Form/Undo/Redo, status bar char/dirty/version readout, and dark-theme colors.
- [x] **Step 4:** Record any Stage 3 Tk 8.6 findings in `docs/superpowers/specs/2026-11-26-move-editor-c-design.md` and plan Stage 4 (`docs/superpowers/plans/2026-11-27-move-editor-c-stage4.md`).
