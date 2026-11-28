# The move editor in C, stage 4 (the Move workspace): implementation plan

> **For the workers:** each task writes only its named files and never commits, stages, bumps `VERSION`, or tags without supervisor coordination. Each builds in its own directory outside the repo (`cmake -G Ninja -S tools/c -B <build> -DCMAKE_C_COMPILER=C:/msys64/mingw32/bin/gcc.exe`, `C:\msys64\mingw32\bin` first on `PATH`). Checkboxes: `[]` to do, `[/]` in progress, `[-]` deferred, `[x]` done.

**Status (2026-11-28): Stage 4 planned. It starts when stage 3's remaining work (`app_tree.c`, `app_keys.c` and stage 3 `app_shell.c`, built on `wt/edc-keys`) is merged: `app_nav.c` and `app_undo.c` are already committed in main, and `app_has_attack_hitbox` / `app_action_dropdown_label` are already declared in `app.h`. Task 4.0 re-confirms the merged stage 3 tree before the tracks start.**

**Goal:** After it: sprite and boxes are drawn, boxes move and resize with the mouse and the keys, the animation plays, both timelines work, and frame fields, hit data, bounce, whiff and cancels are edited in memory with undo. Save still says "Not built yet". The 32 stage 4 entries of the menus (listed in Task 4.0) run their commands.

**Architecture:** `App` stays one flat struct in `tools/c/editor/app.h`, built from the `app_<section>_fields.inc` headers. Task 4.1 adds Tk photo images to the bridge. Task 4.0 (the supervisor) puts every cross-section declaration of stage 4 into `app.h`, the fields that more than one section reads into `app_vars_fields.inc`, real bodies for the four small helpers that several tracks call, the test helpers, and stub bodies for the new prototypes, so that each of the three tracks (4.2 canvas, 4.3 dock, 4.4 inspector) writes only its own `.c`, `.inc` and test files and passes its suites against the other tracks' stubs or real files. Task 4.5 wires the shell, builds everything once and captures.

**Tech stack:** C11 (`-Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes -Wmissing-prototypes`), 32-bit MinGW GCC (`C:/msys64/mingw32/bin/gcc.exe`, `-mfpmath=sse -msse2`), Tcl/Tk 8.6.18, CMake + Ninja, `-Wl,--large-address-aware`.

**Spec & inventory:**
- Design: `docs/superpowers/specs/2026-11-26-move-editor-c-design.md`
- Whole-port plan: `docs/superpowers/specs/2026-11-27-move-editor-c-port-plan.md` (file-to-line table at lines 36-93, Stage 4 at lines 111-119)
- Stage 4 inventories (`docs/superpowers/specs/`): `2026-11-27-move-editor-c-stage4-inventory-canvas.md`, `-boxes.md`, `-dock.md`, `-inspector.md`, `-hit_data.md`, `-cancel.md`. Their claims were checked against `app.py`, `key_actions.py` and `keymap.py`; where they differ the Python wins, and the corrections are under each task.
- Stage 3 plan: `docs/superpowers/plans/2026-11-27-move-editor-c-stage3.md` (the format, and the stage 3 functions this stage calls)
- Python: `tools/move_editor/app.py`, `key_actions.py`, `keymap.py`, `tooltip.py` (`FIELD_TOOLTIPS`), `session.py` (`INSPECTOR_TABS`, `OLD_INSPECTOR_TABS`, `inspector_tab_name`, 26-36)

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
- Every process the work starts (build, test, capture) runs hidden or minimized without activation (`CreateNoWindow = true` with `UseShellExecute = false`, `Start-Process -WindowStyle Hidden`, `SW_SHOWMINNOACTIVE`); PowerShell is `pwsh -NoProfile -NonInteractive`.
- No Python at all: no Python test, no Python script, no game run. Behaviour comes from reading the Python.
- Abyss (`0x18`, `0x19`, `0x1a`) is out of scope: no test or capture loads it; its code paths are ported as written and not checked.
- Only the supervisor edits `app.h` and only the supervisor commits (one logical change per commit, no co-author trailer).
- Names: Python `_foo` is `app_foo`, declared in `app.h` when another `.c` file (tests included) calls it, else `static foo` in its file; a public method `foo` is `app_foo` the same way. `.inc` fields keep the Python attribute name without the leading underscore. Each file's header keeps the "Where it differs from app.py, and why:" list. A module constant of `app.py` that `app.h` does not export is a `static const` in the file that uses it, citing its line (a constant two tracks use is a copy in each).
- Free hooks (`app_<section>_free`) make no Tk call but `tkc_after_cancel` and `tkc_image_delete` (Task 4.0 widens the `app_free` comment); both do nothing once `tkc_free` has run, so `app_free` before `tkc_free` (no event in between) or after it stays valid.

**The ruling on Python quirks.** The port copies the Python's behaviour and corrects nothing; the inventories' open questions are answered under each task by this ruling. Where the Python would raise, the C gives the Python's visible outcome: in a Tk callback tkinter writes the traceback to stderr and returns to Tk, so the window stays open, the statements after the raise do not run and what ran before them stays done. The C function that reaches the raise writes one line `error: <the Python exception text>` to stderr and returns; each static caller on the same chain returns where the Python's exception would leave it (a `bool` return, false = raised, on the static functions of the chain). No `util_die` and no message box for these, since the bridge's error handler would show one. Where the chain crosses a declared `void` function of another file, the C stops at that boundary and the file header says so. A raise the C cannot reach safely (an index past a table: a crash in C) gets the bound check, then the raise path. tkinter's `IntVar.get` is `app_intvar_get` (Task 4.0), false where it raises; `BooleanVar.get` is `tkc_var_get_bool` after a `tkc_var_get` check that the text is a Tcl boolean (else the raise path); `DoubleVar.get` is `tkc_var_get_double`, false where it raises.

## Review focus

Each line names the test that shows it. A reviewer checks the line against the code and the test.

1. **(a) A handler that stops half way leaves the model whole or undoable.** `_on_frame_fields_changed` (3031-3064) and `_on_hit_data_changed` (4093-4183) push undo first, then write field by field; a field whose text tkinter cannot read raises after some writes. The C must stop at the same field, leave the earlier writes, set no dirty flag, and one `app_undo` must restore the whole frame / row. Tests: `test_a_frame_edit_that_stops_half_way_is_undone_whole` (`test_app_dock.c`, `var_fr_se` = `"abc"`), `test_a_hit_data_edit_that_stops_half_way_is_undone_whole` (`test_app_hit_data.c`, `var_hd_guard` = `"abc"`), `test_a_pushbox_edit_past_the_table_changes_nothing_but_undo` (`test_app_boxes.c`, `hit_boxes` cut below `PUSH_BOX_BASE + stance`). `suppress_callbacks` is reset on every path where the Python has a `finally` (2999/3017, 3805/3835, 3998/4011, 4021/4083, 4272/4278); `_ensure_unshared_for_drag` (3694-3696) has none and cannot raise between set and reset (a trace's exception does not reach `var.set`). Checked by `test_suppress_is_reset_after_a_sync_that_stops` (`test_app_dock.c`).
2. **(b) Every edit pushes undo exactly once.** The inventories (hit_data Q2, inspector Q2, dock Q9) say `bind_var_spin` passes `command=self._on_hit_data_changed` (1478) and `_wire_field` also applies (1480), so one arrow click would push twice. It does not: `_wire_field` replaces a spinbox's `-command` with `commit("spin")` (899-900), and its variable trace `on_write` only clears the red state (883-888). One arrow click is one `commit`, one apply, one `_push_undo`. Enter then FocusOut with unchanged text is one apply (`commit("focusout")` returns when the text equals `state["orig"]`, 851-852). In C the wired spinboxes get no `-command` at creation; `app_wire` installs it. Tests: `test_a_spin_arrow_applies_once_and_pushes_one_undo` (`test_app_dock.c`, the frame `ctr` spinbox: run `cget -command`), `test_a_hit_data_spin_arrow_pushes_one_undo` (`test_app_hit_data.c`, the damage spinbox), `test_enter_then_focus_out_pushes_one_undo` (`test_app_dock.c`), `test_a_right_edge_drag_is_one_undo_step` and `test_a_press_that_does_not_move_pushes_no_undo` (`test_app_canvas.c`), `BoxKeyTests.test_a_burst_of_arrow_presses_is_one_undo_step` (`test_app_boxes.c`).
3. **(c) Sprite images are deleted on clear, on character change and in the free hook.** Tests (`test_app_canvas.c`, counting `image names`): `test_clearing_the_cache_deletes_its_images`, `test_the_cache_is_cleared_before_the_insert_past_250_entries`, `test_a_character_palette_or_form_change_clears_the_cache` (the stage 3 callers at 2316, 2358, 2383), `test_app_free_deletes_the_images_before_or_after_tkc_free`.
4. **(d) The playback timer is cancelled on stop, on character change and in the free hook.** Tests (`test_app_dock.c`, fake `app_clock`): `test_stop_play_cancels_the_timer` (`play_after_id` NULL, the frame index unchanged after 200 ms of `tkc_update`), `test_a_character_change_stops_the_playback` (`load_char` calls `stop_play`, 2295), `test_app_free_while_playing_leaves_no_timer` (before and after `tkc_free`; the error handler count stays 0).
5. **(e) Numbers are written as Python prints them** (`lib/pyfloat`: `pyfloat_repr` for canvas coordinates, `pyfloat_format` / `pyfloat_percent` for the f-strings, `pyfloat_round` for `round`). Tests: `test_box_coords_read_back_as_python_computes_them` (`test_app_canvas.c`, origin 280.5, zoom 3, 4:3 aspect on), `test_physics_readouts_read_as_python_formats_them` (`test_app_cancel.c`), `test_the_timing_summary_reads_as_python_formats_it` (`test_app_dock.c`).
6. **(f) Panels rebuilt per selection do not pile up Tk names or traces.** `_refresh_move_timeline` destroys and remakes up to 14 chips with commands and tooltips (2783-2829); every redraw remakes the canvas items and may add an image. Tests: `test_200_move_timeline_refreshes_leave_no_pile_up` (`test_app_dock.c`: `move_states_bar` children <= 14, `info commands ::mv::cmd*` and `info vars ::mv::*` counts and `trace info variable` of the dock's variables constant after the first round, no tooltip left for a destroyed chip), `test_200_redraws_leave_no_pile_up` (`test_app_canvas.c`: `canvas find all` constant, `image names` <= 251).

## Not in this stage

- Save, Reload, Backups, Git, Test in Game, Measure, Rebuild (`app_save.c`, `app_jobs.c`, `app_test_game.c`, `app_dialogs.c`) — **Stage 6**. The save/reload test methods named below as "save part" stay for stage 6 (`HitRowFormTests.test_level_0x40_survives_save_and_reload`, `FramePrioShadowTests.test_prio_and_shadow_survive_save_and_reload`, `LiftTests.test_lift_word_survives_save_and_reload`).
- Character, Assists, Movelist and Gauge workspaces — **Stage 5**, including the Gauge workspace's Apply button (`app.py` 1948), the only caller of `app_apply_normal_whiff_table` outside the tests.
- Abyss (`0x18`-`0x1a`).
- A mouse-wheel zoom: the Python binds none (canvas Q12); nothing to port.

## Task dependency order

- **Sequential 1:** Task 4.1 (Bridge photo images, Axle) alone.
- **Sequential 2:** Task 4.0 (Supervisor prep) — after 4.1 is committed; it also checks the committed stage 3 code against the names this plan uses.
- **Parallel Wave:** Task 4.2 (Canvas track, Axle) + Task 4.3 (Dock track, Plug) + Task 4.4 (Inspector track, Abacus) — all three start from the 4.0 commit and write disjoint files; each builds and passes its suites with the other two tracks' stubs. The supervisor commits each track as it lands; a track still running rebases on it and runs its suites again.
- **Final Verification:** Task 4.5 (shell wiring, integrated build `tools/c/build`, one run of both test programs, captures).

**Shared files, one owner each:**

| File | Owner | When |
|---|---|---|
| `app.h`, `app_vars.c`, `app_vars_fields.inc`, `app_fields.c/.h`, `tests/test_app_fields.c`, `key_actions.c/.h`, `tests/app_test.h`, `tests/test_app_vars.c`, `tests/test_app_keys.c`, `tests/test_shell.c`, the stage 4 stub bodies, the design spec and the later plans | supervisor | 4.0, 4.5 |
| `tkc.h`, `tkc.c`, `tests/test_tkc_events.c` | Axle | 4.1 |
| `app_canvas.c`, `app_canvas_fields.inc`, `app_boxes.c`, `app_boxes_fields.inc`, `tests/test_app_canvas.c`, `tests/test_app_boxes.c` | Axle | 4.2 |
| `app_dock.c`, `app_dock_fields.inc`, `tests/test_app_dock.c` | Plug | 4.3 |
| `app_inspector.c`, `app_inspector_fields.inc`, `app_hit_data.c`, `app_hit_data_fields.inc`, `app_cancel.c`, `app_cancel_fields.inc`, `tests/test_app_inspector.c`, `tests/test_app_hit_data.c`, `tests/test_app_cancel.c` | Abacus | 4.4 |
| `app_shell.c`, `tests/test_move_workspace.c` | Axle | 4.5 Step 1 |

**Calls between tracks** (all declared in `app.h` by Task 4.0; until the callee's track lands the caller links to its stub, and every test asserts only its own section's state, so it passes with the stub and with the real file):

| Caller | Callee | Functions |
|---|---|---|
| dock | canvas | `app_get_slot_raw` (real from 4.0), `app_get_frame_box` (real), `app_redraw_canvas` |
| dock | boxes | `app_sync_hitbox_fields_to_ui` |
| dock | nav (stage 3) | `app_has_attack_hitbox`, `app_jump_to_state` |
| boxes, canvas | dock | `app_current_frame` (real), `app_current_frames` (real), `app_sync_frame_to_ui`, `app_refresh_timeline` |
| canvas, boxes | undo (stage 3) | `app_push_undo`, `app_capture_snapshot`, `app_update_undo_buttons` |
| hit data | canvas | `app_redraw_canvas` (4183) |
| hit data, cancel | dock | `app_schedule_live_readout`, `app_refresh_timeline` |
| cancel | nav (stage 3) | `app_action_dropdown_label` |
| inspector | hit data, cancel | the handlers its widgets run (`app_on_hit_data_changed`, `app_on_vector_slider`, `app_apply_kd_preset`, `app_on_bounce_changed`, `app_on_cancel_changed`, `app_apply_special_whiff`) |
| inspector | shell (stage 3) | `key_show_move_workspace` |
| nav (stage 3) | all tracks | `app_sync_*_to_ui`, `app_center_canvas`, `app_clear_sprite_cache`, `app_stop_play`, `app_refresh_move_timeline` |

---

### Task 4.1: Bridge photo images (`tkc`)

**Files:**
- Modify: `tools/c/editor/tkc.h`, `tools/c/editor/tkc.c`, `tools/c/editor/tests/test_tkc_events.c`

**Read:** canvas inventory §1.9 (`_redraw_canvas`, the sprite part) and §2; `app.py` 3461-3485; `tkc.h` in full (the slot rules of `tkc_after`, the name rules of `tkc_command`).

**Why a new call:** `tk.PhotoImage(data=png, format="png")` (3475) passes the PNG as a Tcl byte array. `TKC` words are `const char *` and cannot carry NUL bytes, so the bridge builds the command itself (`Tcl_NewByteArrayObj` + `Tcl_EvalObjv`).

**Already covered, left out:** canvas items through `TKC` with `pyfloat_repr` words (`create_line`, `create_rectangle`, `create_oval`, `create_text`, `create_image`, `delete`, `find`, `coords`, `itemcget`, `type`); events and `%x %y` (`tkc_bind`, `TkcEvent`); timers (`tkc_after`, `tkc_after_cancel`); `winfo`, `focus`, `-cursor`, `configure`; a spinbox `-command` and a `ttk::scale` `-command` (`tkc_command`, `tkc_command_args`); variable traces; message boxes. No other bridge addition is needed by stage 4.

**Interfaces:**
- Consumes: Stage 3 `tkc.h`.
- Produces (`tools/c/editor/tkc.h`):

```c
typedef struct TkcImage TkcImage; /* one Tk photo image */
/* "image create photo <name> -format png -data <the bytes as one byte array>" (tk.PhotoImage(data=png,
 * format="png"), app.py:3475). An image in *slot is deleted first. The name "::mv::img<n>" lives until tkc_free.
 * Data Tk cannot read: util_die("tk: <message>") with *slot NULL. tkc_free deletes the images still in a slot and
 * sets the slot to NULL; the slot must outlive the image or be deleted, as tkc_after's. */
const char *tkc_photo_png(Tkc *tk, TkcImage **slot, const uint8_t *png, size_t len);
const char *tkc_image_name(const TkcImage *img); /* the name for "-image" */
void tkc_image_delete(Tkc *tk, TkcImage **slot); /* "image delete"; *slot NULL; nothing (tk not read) when *slot is NULL */
```

If Tk 8.6 refuses a namespace-qualified image name, the names are `mvimg<n>` and `tkc.h` says so.

- [] **Step 1:** Add to `tests/test_tkc_events.c` (images made with `pl_dat_rgba_to_png_bytes`):
  - `test_photo_png_reads_back_its_pixels`: a 2×2 RGBA image with one transparent pixel; `image width`, `image height`, `image type` (`photo`), `<img> get 1 0` and `<img> transparency get 0 0` match the RGBA.
  - `test_photo_png_on_a_used_slot_deletes_the_old_image`: the old name leaves `image names`, the slot holds the new one.
  - `test_image_delete_removes_the_name_and_clears_the_slot`: and a second delete on the NULL slot does nothing.
  - `test_unreadable_png_dies_in_a_callback_and_the_window_stays`: from a `tkc_command` callback, 8 bytes of junk; the error handler gets `tk: ...`, the slot is NULL, `.` still exists.
  - `test_tkc_free_deletes_the_images_and_clears_their_slots`: on its own `Tkc`; two slots, both NULL after `tkc_free`.
  - `test_photo_names_do_not_pile_up`: 1,000 rounds of make + delete; the `image names` count is back to its start, `info commands ::mv::img*` is constant.
- [] **Step 2:** Implement in `tkc.c`: the image record list (slot, name), `tkc_photo_png` / `tkc_image_name` / `tkc_image_delete`, and the cleanup in `tkc_free` before the interpreter goes.
- [] **Step 3:** Build in an isolated build dir; run `move_editor_tests.exe tkc tkc_events`. Expected: 0 warnings, 0 failures.

---

### Task 4.0: Supervisor prep (`app.h`, shared fields, helpers, stubs)

**Files:**
- Modify: `tools/c/editor/app.h`, `app_vars.c`, `app_vars_fields.inc`, `app_fields.c`, `app_fields.h`, `key_actions.c`, `key_actions.h`, the six stage 4 stub files (`app_canvas.c`, `app_boxes.c`, `app_dock.c`, `app_inspector.c`, `app_hit_data.c`, `app_cancel.c`), `tests/test_app_fields.c`, `tests/test_app_vars.c`, `tests/test_app_keys.c`, `tests/test_shell.c`
- Create: `tools/c/editor/tests/app_test.h`

**Read:** this plan's tracks; `app.h` in full; the committed `app_nav.c`, `app_tree.c`, `app_keys.c`, `app_shell.c` and their tests; `app.py` 822-905, 1252-1257, 3401-3422, 3968-3973; `key_actions.py` 59-74, 389-408.

**Step 0 check (before editing):** checked against committed main (`app_nav.c`, `app_undo.c`) and `wt/edc-keys` (`app_tree.c`, `app_keys.c`, `app_shell.c`): `app_jump_to_state`, `app_push_undo`, `app_capture_snapshot`, `app_update_undo_buttons`, `app_press_key`, `app_set_status` and `app_load_char` keep their `app.h` signatures; `app_has_attack_hitbox` (`app.h:264`) and `app_action_dropdown_label` (`app.h:267`, `const App *app`) are already exported; `app_tree.c:220-222` calls `app_build_centre`, `app_build_inspector`, `app_build_dock` in Python order; `app_shell.c:634-635` calls `app_bind_shortcuts` after `build_ui` and `app_keys.c:151-154` binds canvas-scope keys on `app->canvas` when set; `test_shell.c:774` walks 38 entries. Re-confirm on the merged stage 3 tree before editing; any difference changes this task, not the tracks' briefs.

**The `app.h` additions (39 declarations, `#include "col_flow.h"`, the `app_free` comment):**

```c
#include "col_flow.h" /* WrapFlow (app_dock_fields.inc), ColumnFlow (app_inspector_fields.inc) */

/* app_free's comment becomes: No Tk call but tkc_after_cancel of the App's timers and tkc_image_delete of its images
 * (nothing once tkc_free has run): before tkc_free with no event in between, or after it; NULL allowed. */

/* ---- app_vars.c, stage 4 (Task 4.0): hooks and the field registry ---- */
/* time.perf_counter (app.py:3355, 3372) and time.monotonic (key_actions.py:277), both QueryPerformanceCounter on
 * Windows CPython 3.13+: seconds. Tests put a fake clock here and put it back. */
extern double (*app_clock)(void);
/* self.pl_archive.render_sprite as _redraw_canvas calls it (app.py:3468): pl_dat_render_sprite. Tests put a spy here
 * (the mock.patch.object of test_editor.py:1368, 1408). */
extern bool (*app_render_sprite)(PlDatArchive *a, int64_t spr_no, int64_t color_idx, bool flip_h, const int64_t *spr_prm,
                                 int64_t form, PlImage *out);
/* self._wire_field (app.py:822-905): app_wire_field on app->tk with var_status, recorded in app->fields under the
 * widget until the widget's <Destroy>. */
AppField *app_wire(App *app, const char *widget, const char *var, AppFieldApplyFn apply, void *ctx, bool numeric,
                   int64_t lo, int64_t hi, const char *name, bool real, bool is_spinbox);
AppField *app_field_of(const App *app, const char *widget); /* w._mv_commit's field (app.py:901), for tests; NULL: none */

/* ---- app_canvas.c, stage 4 (Task 4.2) ---- */
int64_t app_get_slot_raw(const App *app, const FrameBox *fb, const char *slot);   /* _get_slot_raw (3406) */
void app_set_slot_raw(App *app, FrameBox *fb, const char *slot, int64_t value);   /* _set_slot_raw (3411) */
int64_t app_resolve_box_for_slot(App *app, const FrameBox *fb, const char *slot, HitBox **hb); /* (3415); *hb NULL: None */
void app_ensure_unshared_for_drag(App *app); /* _ensure_unshared_for_drag (3682); also key_actions.py:301 */
void app_on_canvas_hover(App *app, double x, double y);     /* _on_canvas_hover (3641) */
void app_on_canvas_lpress(App *app, double x, double y);    /* _on_canvas_lpress (3656) */
void app_on_canvas_ldrag(App *app, double x, double y);     /* _on_canvas_ldrag (3705) */
void app_on_canvas_lrelease(App *app);                      /* _on_canvas_lrelease (3750); the event is unused */
void app_on_canvas_pan_start(App *app, double x, double y); /* _on_canvas_pan_start (3762) */
void app_on_canvas_pan_move(App *app, double x, double y);  /* _on_canvas_pan_move (3765) */

/* ---- app_boxes.c, stage 4 (Task 4.2) ---- */
void app_build_hitbox_editor(App *app, const char *parent); /* the hitbox part of _build_centre (1386-1452) */
void app_sync_hitbox_fields_to_ui(App *app);                /* _sync_hitbox_fields_to_ui (3798) */
size_t app_frame_slots(App *app, const char *out[8]);       /* _frame_slots (key_actions.py:245); APP_BOX_SLOT_ORDER strings */
void app_add_box_to_slot(App *app);                         /* _add_box_to_slot (3850) */
void app_on_hb_flags_changed(App *app);                     /* _on_hb_flags_changed (3909) */
void app_on_hb_lift_changed(App *app);                      /* _on_hb_lift_changed (3928) */
bool app_nudge_box(App *app, int dx, int dy, int dw, int dh, const char *what); /* _nudge_box (key_actions.py:287) */

/* ---- app_dock.c, stage 4 (Task 4.3) ---- */
void app_flush_live_readout(App *app);   /* _flush_live_readout (2725); also jobs (5169) */
void app_refresh_live_readout(App *app); /* _refresh_live_readout (2738); also on_theme (928) */
void app_set_folded_groups(App *app, const StrList *names); /* set_folded_groups (5680); also restore_state (5661) */
void app_on_timeline_click(App *app, double x);             /* _on_timeline_click (3216) */
int64_t app_frame_dur(const App *app, const CGFrame *fr);   /* _frame_dur (2940) */
int64_t *app_current_invuln_spans(App *app, size_t *n);     /* _current_invuln_spans (2971): n (start, end) pairs, malloc'ed */
void app_advance_ticks(App *app, int64_t ticks);            /* _advance_ticks (3297) */
void app_next_tick(App *app);                               /* next_tick (3293) */
void app_on_frame_fields_changed(App *app);                 /* _on_frame_fields_changed (3031) */
void app_on_spawn_toggled(App *app);                        /* _on_spawn_toggled (3066) */

/* ---- app_hit_data.c, stage 4 (Task 4.4) ---- */
HitData *app_current_hit_data(App *app); /* _current_hit_data (3968); NULL: None */
void app_on_hit_data_changed(App *app);  /* _on_hit_data_changed (4093); also save (4965) */
void app_on_vector_slider(App *app);     /* _on_vector_slider (4087) */
void app_apply_kd_preset(App *app);      /* _apply_kd_preset (4185) */
void app_on_bounce_changed(App *app);    /* _on_bounce_changed (4222) */

/* ---- app_cancel.c, stage 4 (Task 4.4) ---- */
void app_on_cancel_changed(App *app);         /* _on_cancel_changed (4345) */
void app_apply_normal_whiff_table(App *app);  /* _apply_normal_whiff_table (4377); also the Gauge workspace (1948) */
void app_apply_special_whiff(App *app);       /* _apply_special_whiff (4386) */
```

Count: vars 4, canvas 10, boxes 7, dock 10, hit data 5, cancel 3 = 39. Each goes under its section's block of `app.h`, after that section's existing declarations.

**Outside `app.h`:**
- `app_fields.h/.c`: `bool app_intvar_get(Tkc *tk, const char *var, int64_t *out);` — tkinter's `IntVar.get` (`getint`, else `int(getdouble)`, else `TclError`). The Python editor runs on Tk/Tcl 9, where a leading zero is decimal (`"010"` is 10) while Tcl 8.6 reads it as octal 8. Every wired field passes `_parse_int` before its apply reads the variable, and `_parse_int` (base 10, then base 0) gives Tcl 9's `getint` result on every text it accepts; so `app_intvar_get` is `app_parse_int`, else `tkc_var_get_double` truncated toward zero (`int()`), else false (also for a NaN, an infinity, or a value past `int64_t`). Supervisor decision recorded here (see Decisions).
- `key_actions.h/.c`: `void key_show_move_workspace(App *app);` (the static `show_move_workspace`, `key_actions.c` 35-40, exported for `key_inspector`, `key_actions.py` 61); `key_add_hints` adds the canvas hint (`key_actions.py` 399-400) when `app->canvas` is set; the header comment moves `key_inspector`, `key_inspector_next`, `key_inspector_prev` from the "Stage 3" line to the stage 4 line (the port plan's Task 4.4 owns `key_actions.py` 59-74).
- `app_vars_fields.inc`: `StrMap fields;` (widget -> `AppField *`, for `app_field_of`); the `drag_mode` comment drops `"pan"` (no code sets it: panning uses `drag_pan_origin` only, canvas Q1).
- The stage 4 `.inc` fields are the tracks' (Task 4.2-4.4 list them); the fields other sections read already exist: `canvas`, `timeline`, `insp`, `sprite_cache`, `scrollers`, `frame_groups`, `folded_groups`, `live_default_bg`, `box_screen_rects`, `drag_*`, `selected_box_slot`, `selected_push_stance`, `origin_px_x/y`, `is_playing`, `play_after_id`, `live_after_id`, `fields` (new).

**The 32 stage 4 menu entries** (`app_shell.c` `build_menus`, today `mcmd_later`): Edit `dup_frame`, `del_frame`; Inspector `insp_next`, `insp_prev`; Playback `play`, `frame_back`, `frame_fwd`, `frame_first`, `frame_last`; View `zoom_in`, `zoom_out`, `center`; Box `box_next`, `box_prev`, `box_add`, `box_delete`, `box_move_Left/Right/Up/Down`, `box_resize_Left/Right/Up/Down`, `layer_1` .. `layer_8`. (`state_prev` / `state_next` are stage 3.)

- [] **Step 1:** `app.h`: the include, the 39 declarations, the `app_free` comment. Leave the head comment (lines 1-40) for 4.5.
- [] **Step 2:** `app_vars.c` / `app_vars_fields.inc`: `app_clock` (default: `QueryPerformanceCounter` / `QueryPerformanceFrequency`), `app_render_sprite` (default `pl_dat_render_sprite`), `app_wire` and `app_field_of` with `fields` (a `tkc_on_destroy` on the widget removes the entry; `app_vars_free` frees the keys only), the `drag_mode` comment. `app_fields.c/.h`: `app_intvar_get`, with `test_intvar_get_reads_as_tkinter` in `tests/test_app_fields.c`: `"12"` 12, `"-3"` -3, `" 7 "` 7, `"0x10"` 16, `"010"` 10, `"1.5"` 1, `"-1.5"` -1, `"12.0"` 12, `"abc"`, `""`, `"inf"`, `"nan"` false.
- [] **Step 3:** Stub bodies for every new prototype in the six stub files (do nothing, return 0 / NULL / an empty list), and real bodies for `app_get_slot_raw`, `app_set_slot_raw`, `app_resolve_box_for_slot` (3406-3422, in `app_canvas.c`) and `app_current_hit_data` (3968-3973, in `app_hit_data.c`), which Axle and Abacus keep. `app_get_slot_raw` maps a slot string to its `FrameBox` field over `APP_BOX_SLOT_ORDER` and gives 0 for an unknown slot (`getattr(fb, slot, 0)`); `app_set_slot_raw` ignores `push_box` and an unknown slot (`setattr` on an unknown name adds an attribute nothing reads).
- [] **Step 4:** `key_actions.c/.h`: `key_show_move_workspace`, the canvas hint, the comment.
- [] **Step 5:** `tests/app_test.h` (`static inline` helpers, included by the stage 4 suites): open a withdrawn `Tkc` with the message hook and a counting error handler, `app_new` on `test_root()` with `app_theme_uses_dark` fixed, load a character, pick a move or state, close (`app_free` then `tkc_free`, the error count checked); a fake clock (`app_test_clock_set(t)`, `app_test_clock_step(dt)`: each read returns the next value) that puts `app_clock` back on close; `app_test_pump(tk, ms)` (`tkc_update` with a 1 ms `Sleep` until `ms` real milliseconds pass); `app_test_find_by_var(tk, root, class, var)` (walks `winfo children` and matches `cget -textvariable` / `-variable`, as `test_form_round_trip.py` 245-249 does). If stage 3's test files already hold such helpers, move them here.
- [] **Step 6:** Trim the stage 3 tests that assert a stage 4 stub's own behaviour: `tests/test_app_vars.c` (the stage 4 stub calls at 467-483 and checks at 530-599), `tests/test_app_keys.c` (the stage 4 `"Not built yet"` checks at 193-197 and 718-765); `tests/test_shell.c` drops the 32 entries above from the walk of entries that say "Not built yet" (the walked count goes from 38 to 6). Each removal is listed in the commit message.
- [] **Step 7:** Build in `tools/c/build-prep`; run `move_editor_tests.exe` (all suites) and `tools_c_tests.exe`. Expected: 0 warnings, 0 failures.
- [] **Step 8:** Commit, one logical change each (no co-author trailer): the `app.h` declarations, the `app_free` comment and the stub bodies; `app_intvar_get`; the field registry and the two hooks; the `key_actions` changes; the test trims and `app_test.h`.

---

### Task 4.2: Canvas track (`app_canvas.c`, then `app_boxes.c` and the box, layer and zoom keys)

**Files:**
- Modify: `tools/c/editor/app_canvas.c`, `app_boxes.c`, `app_boxes_fields.inc`
- Create: `tools/c/editor/tests/test_app_canvas.c` (suite `app_canvas`), `tests/test_app_boxes.c` (suite `app_boxes`)

**Read:** canvas inventory §§0-4 and boxes inventory §§0-4 in full; `app.py` 150-181, 1324-1453, 3388-3963; `key_actions.py` 19-23, 245-388; `keymap.py` (the `box_*`, `layer_toggle`, `zoom_*` rows); `tests/app_test.h`; `pl_dat.h` (`pl_dat_scale_rgba_nearest`, `pl_dat_rgba_to_png_bytes`); `constants.h`; `field_bits.h` (`field_bits_merge_bits`, `field_bits_catch2_lift`, `field_bits_with_catch2_lift`, `field_bits_lift_note`, `field_bits_lift_only_first`); `theme.h` (the `tc[...]` keys).

**Fields:** `app_canvas_fields.inc` unchanged (`canvas`). `app_boxes_fields.inc`: `const char *cb_hb_slot;` (1394).

**Interfaces:**
- Consumes: `tkc_photo_png` / `tkc_image_delete` (4.1); `app_clock`, `app_render_sprite`, `app_wire`, `app_intvar_get` (4.0); the dock's `app_current_frame`, `app_current_frames` (real), `app_sync_frame_to_ui`, `app_refresh_timeline` (stubs until 4.3); stage 3 undo and nav.
- Produces, declared (`app.h`): the canvas block (`app_build_centre`, `app_redraw_canvas`, `app_center_canvas`, `app_get_frame_box`, `app_clear_sprite_cache`, `app_toggle_layer`, `app_key_layer`, `app_key_zoom_in/out`, `app_canvas_free`, and 4.0's ten); the boxes block (`app_key_box_next/prev/move/resize/delete/add`, `app_boxes_free`, and 4.0's seven).
- Static, `app_canvas.c`: `aspect_scales` (3388), `dots_rect_for_box` (3424), `hit_test_handles` (3599), `find_box_at_point` (3629), `zoom` (`key_actions.py` 376), the sprite cache value type and its key builder, the ten event forwarders.
- Static, `app_boxes.c`: `on_hb_slot_selected` (3774), `refresh_hb_slot_selector` (3782), `on_push_stance_changed` (3791), `clone_current_frame_box` (3838), `remove_box_from_slot` (3871), `on_hb_id_changed` (3889), `on_hb_coords_changed` (3933), `key_box_cycle` (`key_actions.py` 254), `box_undo` (275).

**What to port, in order:**
1. `_build_centre`'s canvas part (1324-1385): the layer bar (`var_show_layer[i]` checkbuttons in `BOX_SLOT_ORDER`), the zoom spinbox (1329: its own `-command` redraws; it is not wired), the view checkbuttons, the canvas (1370) with its tooltip and the ten bindings in the Python order (`<ButtonPress-1>` focus, then `+` the press; `<B1-Motion>`, `<ButtonRelease-1>`, `<Motion>`, `<ButtonPress-3>`, `<B3-Motion>`, `<ButtonPress-2>`, `<B2-Motion>`, `<Configure>`), then `app_build_hitbox_editor` where 1386 starts. The C event forwarders pass `ev->x`, `ev->y` as doubles.
2. `_redraw_canvas` (3431-3593) in its order: `delete all` and `box_screen_rects` cleared before `aspect_scales` can raise (canvas Q2: a zoom text `IntVar.get` cannot read leaves the canvas empty); grid, ground, axis; the sprite; the origin oval; boxes in `draw_order` (3493ff), which is not the hit-test order (canvas Q11); handles of the selected box; AI range boxes; the trajectory.
3. The sprite cache: key = the Python `repr` of `(fr.spr, palette_idx, form_idx, face_right, fr.zoom, round(sx, 3), round(sy, 3))` (`face_right` is `True`/`False`, the rounds through `pyfloat_round` and `pyfloat_repr`); value = malloc'ed `{TkcImage *img; double rox_s, roy_s;}`. A render that returns false is not cached and draws nothing. Past 250 entries the cache is cleared (images deleted) before the insert (3476-3477). `fr.zoom` is the sprite-parameter index (`spr_prm[fr.zoom]` when in range, else NULL), not the view zoom (canvas Q3). The image goes through `pl_dat_scale_rgba_nearest`, `pl_dat_rgba_to_png_bytes`, `tkc_photo_png`.
4. The mouse (3599-3769): `face_right` is read on each event (canvas Q9); a press on a box selects its slot and syncs the hitbox fields; the press takes `drag_pre_snapshot` (freeing an older one); a drag calls `app_ensure_unshared_for_drag` once; the release pushes the snapshot onto `undo_stack` itself (cap 60, redo cleared, buttons updated, `_schedule_live_readout` not called: 3750-3756) only when the drag moved, and frees it otherwise; panning moves `origin_px_*` from `drag_pan_origin`.
5. `app_center_canvas` (3394-3399): `winfo width/height or 680/520`; Tk reports 1 for an unmapped canvas, so the fallback is not taken on a withdrawn root.
6. Layers and zoom (`key_actions.py` 359-387): `toggle_layer` flips the variable, redraws, status `Layer {n} ({slot}): shown|hidden.`; `zoom` clamps to 1..8 through `app_intvar_get(var_zoom)` with `or 3` (canvas Q2).
7. `app_boxes.c`: the hitbox editor (1386-1452: `cb_hb_slot` with `THROW_PROX_LABEL` for `atck_box2`, the push-stance box, id, x/y/w/h, flags, lift; the coordinate, id and lift spinboxes wired with `app_wire`), then 3774-3962, then the box keys (`key_actions.py` 245-357).

**Literals to copy (point, do not paste):** `BOX_COLORS` / `BOX_SLOT_ORDER` (150-170, in `app.h` as `APP_BOX_COLORS` / `APP_BOX_SLOT_ORDER`); `THROW_PROX_LABEL`, `THROW_PROX_CANVAS_LABEL` (173-174); `#e040fb` (3523) with dash `(7, 3)` for the throw box (canvas Q7); grid step `32 * s` and `step >= 16`; origin oval ±4; handles ±4 skipping the centre; dashes `(4, 4)` axis, `(3, 4)` range, `(3, 3)` arc; the trajectory (3563-3593: `ang_idx = (40 - (vector & 31)) & 31`, `2π/32`, `DM_POW_TBL[power & 15]`, `/ 150.0`, `/ 125.0`, `5.0`, `range(0, 46, 3)`, `0.5 * 0.375 * t * t`, break past `oy + 20`, the `dm_no` set and `damage_type == 0`); `ox ± 30`, `oy - 50`; `origin 0.45 / 0.78`; `BURST_SECONDS`, `STEP`, `STEP_BIG`, `ZOOM_MIN/MAX`, `ARROW_DELTA` (`key_actions.py` 19-23); every status text of 3774-3962 and `key_actions.py` 287-357.

**Testing the mouse on a withdrawn root:** call the exported `app_on_canvas_*` with coordinates read from `box_screen_rects` after `app_redraw_canvas`, as `test_editor.py` 244-253 does with `FakeEvt`; compute expectations from the `winfo` values Tk reports (1×1 unmapped), not from 680×520. `test_the_canvas_has_its_ten_bindings` reads `bind <canvas> <seq>` for each sequence (`<ButtonPress-1>` holds the two-command chain). Step 1 tries `event generate <canvas> <ButtonPress-1> -x .. -y ..` once: if Tk delivers it to the unmapped canvas, keep `test_generated_button_events_reach_the_handlers`; if not, drop it and say so in the test file's header. Keys go through `app_press_key(app, <spec>, app->canvas, state)` as stage 3's `test_app_keys.c` calls it; the burst and pause tests use the fake clock.

**Tests, `test_app_canvas.c`:**
- Ported (`test_editor.py`, `MoveEditorVerificationTests`): `test_39_form_selector_changes_the_rendered_sprite` (spy on `app_render_sprite`; the third item of every cache key is the form), `test_40_picking_a_dark_move_switches_the_form_selector_and_the_palette` (its render part: the spy sees form 1; the selector part is stage 3's).
- New (no Python test): `test_a_right_edge_drag_is_one_undo_step`, `test_a_press_that_does_not_move_pushes_no_undo`, `test_the_throw_box_is_drawn_purple_and_dashed_with_its_label` (Strider 21:0), `test_aspect_scales_follow_the_zoom_and_the_4_3_box`, `test_center_uses_the_size_tk_reports`, `test_slot_helpers` (push-box base + stance, `& 0xFFFF`, unknown slot), `test_dots_rect_mirrors_with_face_right`, `test_handles_and_boxes_are_hit_in_the_python_order`, `test_hover_sets_the_cursor_of_the_handle`, `test_pan_moves_the_origin`, `test_trajectory_and_ai_range_items` (expected points computed in the test with the same C expression: libm `cos`/`sin` may differ from CPython's in the last bit, see Decisions), `test_layers_hide_their_boxes`, `test_the_canvas_has_its_ten_bindings`, the (c) tests, `test_box_coords_read_back_as_python_computes_them`, `test_200_redraws_leave_no_pile_up`.

**Tests, `test_app_boxes.c`:**
- Ported: `test_editor.py` `MoveEditorVerificationTests.test_07_gui_smoke_and_hitbox_drag` (the box part, 227-253 and 260-262; `_add_box_to_slot` is `app_add_box_to_slot`; the `next_tick` / `next_frame` / `prev_frame` lines are the dock's and the box part does not depend on the frame), `test_12_throw_prox_box_is_labelled_and_not_active` (the box part, 445-450); `test_keyboard2.py` `BoxKeyTests`, all 16 (`test_tab_and_shift_tab_cycle_the_boxes_of_the_frame` .. `test_box_keys_do_nothing_without_a_character`); `test_form_round_trip.py` `LiftTests.test_lift_word_survives_the_form_and_edits_apply`, `test_the_note_follows_the_frame`, `test_lift_edit_undoes_and_clones_a_shared_row`, `test_lift_number_waits_for_the_box`, `test_lift_spinbox_calls_the_waiting_handler` (the arrow case runs `cget -command`; the Enter case is `app_field_commit(app_field_of(app, sp), "enter")`), `FrameAndBoxFormTests.test_box_flag_words_survive_the_form`, `test_the_throw_box_and_body3_controls_still_apply`.
- New: `test_picking_a_slot_selects_it_and_redraws`, `test_a_push_stance_change_selects_the_pushbox`, `test_clone_makes_a_private_frame_box` (no Python test, boxes Q9), `test_remove_keeps_the_box_row`, `test_an_id_past_the_table_grows_the_rows_up_to_8191`, `test_coords_on_an_empty_slot_push_undo_and_change_nothing` (boxes Q1), `test_a_pushbox_edit_past_the_table_changes_nothing_but_undo` (a).

**Open decisions (ruled):**
- Canvas Q1 `"pan"` is never a `drag_mode`: comment fixed in 4.0. Q4 `_get_frame_box` out of range gives a detached zero box (the stub's static box, kept). Q5 the pushbox row `PUSH_BOX_BASE + stance` is indexed unguarded: bound check, then the raise path (no box drawn, nothing after it). Q8 `_ensure_unshared_for_drag` has a keyboard caller (`key_actions.py` 301): declared. Q10 the unused `rslot` (3549) is not ported. Q11 draw order ≠ hit order: both copied. Q13 no real-event test: see the mouse paragraph.
- Boxes Q1 `_on_hb_coords_changed` pushes undo before the empty-slot return (3939/3946): copied. Q2 the pushbox write (3953-3955) is unguarded: bound check, raise path after the undo push. Q3 `int(var.get())` unguarded (3896, 3956-3959): `app_intvar_get`, raise path. Q4 the id grows `hit_boxes` up to 8191 rows: copied. Q6 `key_box_*` resets `drag_cloned_done` before and after `_ensure_unshared_for_drag` (`key_actions.py` 300/302): both copied. Q7 lazy imports: nothing to port. Q8 the zoom keys live in `app_canvas.c` (as `app.h` places them), not `app_boxes.c`.

- [] **Step 1:** Write `tests/test_app_canvas.c` (and try `event generate` once, see above).
- [] **Step 2:** Implement `app_canvas.c` (items 1-6 above, keeping 4.0's slot helpers), with the free hook deleting the images and freeing the cache values.
- [] **Step 3:** Build and run `move_editor_tests.exe app_canvas tkc_events`. Expected: 0 warnings, 0 failures.
- [] **Step 4:** Write `tests/test_app_boxes.c`.
- [] **Step 5:** Implement `app_boxes.c` and `app_boxes_fields.inc` (item 7).
- [] **Step 6:** Build and run `move_editor_tests.exe app_canvas app_boxes app_vars app_keys shell`. Expected: 0 warnings, 0 failures.

---

### Task 4.3: Dock track (`app_dock.c` with the folded groups)

**Files:**
- Modify: `tools/c/editor/app_dock.c`, `app_dock_fields.inc`
- Create: `tools/c/editor/tests/test_app_dock.c` (suite `app_dock`)

**Read:** dock inventory §§0-4 in full; `app.py` 177-190, 1751-1883, 2716-2853, 2927-3383, 5672-5686; `col_flow.h` (`WrapFlow`), `fold_group.h`; `frame_data.h` (`frame_data_invuln_spans`, `frame_data_invuln_label`, `frame_data_frame_duration`, `frame_data_compute_sequence_timing`, `frame_data_body_free`), `editor_data.h` (`editor_data_pl_data_from_char`, `editor_data_live_row`, `editor_data_ref_damage`, `editor_data_load_measured`, `editor_data_measured_get`, `editor_data_measured_page_values`, `editor_data_move_air`), `field_bits.h` (`field_bits_merge_bits`), `gen_page.h` (a missing library function is a supervisor question, not a track's lib edit).

**Fields (`app_dock_fields.inc`):** `timeline` (exists), `const char *btn_play;` (1763), `const char *chk_fr_spawn;`, `const char *btn_flag1_jump;`, `ToolTip *tip_flag1_jump;`, `WrapFlow *frame_flow;`, `const char *move_states_bar;` (1879), `const char *live_cells[2][5];` (`live_cells["C"|"M"][LIVE_COLS[i]]`, 1865-1871). `live_default_bg` (vars) is set at 1873.

**Interfaces:**
- Consumes: 4.0's `app_get_slot_raw`, `app_wire`, `app_clock`, `app_has_attack_hitbox`; the canvas's `app_redraw_canvas`, `app_get_frame_box`; the boxes' `app_sync_hitbox_fields_to_ui`; stage 3 `app_jump_to_state`, undo.
- Produces, declared: the dock block (`app_build_dock`, `app_schedule_live_readout`, `app_refresh_move_timeline`, `app_current_frames`, `app_current_frame` (both real, kept), `app_sync_frame_to_ui`, `app_duplicate_current_frame`, `app_delete_current_frame`, `app_refresh_timeline`, `app_first/last/prev/next_frame`, `app_toggle_play`, `app_stop_play`, `app_dock_free`, and 4.0's ten).
- Static: `scale_current_state_duration` (2831), `compute_timing_summary` (2943), `current_state_is_effect` (2960), `flag1_target_atck` (3075), `update_flag1_button` (3090), `jump_to_flag1_atck` (3108), `prev_tick` (3276), `play_step` (3368), `on_frame_group_folded` (5672), and the `group()` / spin closures of `_build_dock`.

**What to port:** the player row (`< Tick` / `Tick >` buttons run `prev_tick` / `next_tick`; the speed spinbox 1773 and its `ttk::scale` 1774 have no `-command` and bind `var_speed` only, unwired); the timeline canvas (1784) and its click; the frame-field groups as `FoldGroup`s in `frame_flow`, named `frame_groups[title]`, folded from `folded_groups`; each numeric frame field wired with `app_wire` (`apply` = `app_on_frame_fields_changed`, no `-command` at creation); the spawn checkbutton; the flag1 jump button and its tooltip; the State Speed buttons (1854-1857); the live readout grid and labels (1859-1877); `move_states_bar`. The live readout (2716-2780) is the dock's: `app.h`, `app_dock_fields.inc` and the dock stub already say so, although the port plan's table puts 2716-2780 in the `app_nav` range (Task 4.5 Step 6 corrects the table). Playback (3345-3382): `app_clock` for `perf_counter`; `dt = min(0.1, max(0.001, now - last))`; `speed = max(0.01, float(var_speed or 1.0))` (`tkc_var_get_double`; a text it cannot read is the raise path, which leaves `is_playing` true, the button on "Pause" and no timer armed); `tkc_after(16)` into `play_after_id`; `stop_play` cancels it and sets "Play".

**Literals to copy:** `FRAME_TYPE_SPAWN` (181), `LIVE_COLS` / `LIVE_DEBOUNCE_MS` / `LIVE_DIFF_BG` (in `app.h`); the timeline colours from `theme.h` (`tc["tl_invuln"]`, `tc["tl_throw"]`, `tc["tl_spawn"]`, etc., 3180-3214; the constants at 177-179 are unused) and tags (`invuln_bar`, `throw_bar`, `spawn_marker`, 3170-3214); the State Speed table `(-25%, 0.75, 0)`, `(-1F, 1.0, -1)`, `(+1F, 1.0, 1)`, `(+25%, 1.25, 0)`; the move timeline text (2809-2829: `{t.func}:{t.line} {t.field_name}={val}F`, `" | Code timers: "`, `" • ".join(notes[:3])` with U+2022, the 14-chip cap, a label longer than 22 code points cut to 21 plus `…` U+2026, the `▶ ` U+25B6 prefix, `{st.group}:{st.anim:02d}`); every status and readout text of 2716-3383.

**Tests, `test_app_dock.c`:**
- Ported: `test_editor.py` `MoveEditorVerificationTests.test_10_timing_ignores_atk_flag_and_throw_box2`, `test_11_invuln_on_timeline_and_summary`, `test_12_throw_prox_box_is_labelled_and_not_active` (the timeline part, 451-455), `test_13_spawn_checkbox_toggles_bit_0x80_and_undoes`, `test_18_live_readout_matches_measured_then_edit_highlights_and_undo_clears`, `test_18b_live_readout_highlights_a_real_advantage_mismatch`, `test_19_live_readout_assist_and_unmeasured`; `test_keyboard2.py` `FrameCommandKeyTests.test_ctrl_d_duplicates_and_ctrl_delete_removes_the_frame`, `test_ctrl_d_and_ctrl_delete_leave_a_text_field_alone`; `test_layout_shell.py` `LayoutShellTests.test_frame_field_applies_on_focus_loss`, `test_unusable_frame_value_turns_the_field_red`, `test_playback_keys_move_the_frame`, `test_playback_keys_leave_a_number_field_alone`; `test_frame_data.py` `EditorFrameDurationTests.test_preview_uses_runtime_zero_and_hold_durations`, `test_playback_skips_zero_duration_rows`; `test_catalog_forms.py` `EditorStanceTests.test_the_app_callers`, `test_without_a_stance_the_callers_are_as_before` (their `_refresh_move_timeline` parts, on a real app); `test_polish14.py` `Polish14Tests.test_frame_groups_fold_by_click_enter_and_space`, `test_folded_groups_are_remembered` (the `set_folded_groups` part), `test_frame_field_groups_wrap_with_the_width_and_keep_reading_order`, `test_folding_groups_lets_more_fit_on_a_row`, `test_undo_and_redo_keep_the_selected_box_and_frame`; `test_form_round_trip.py` `FrameAndBoxFormTests.test_frame_attack_byte_survives_the_form`, `FramePrioShadowTests.test_prio_and_shadow_show_and_apply`, `test_prio_and_shadow_survive_the_form_for_every_byte_value`.
- New: `test_a_timeline_click_picks_the_frame_and_the_tick`, `test_the_flag1_button_jumps_to_its_attack`, `test_prev_tick_steps_back_across_frames`, `test_play_step_advances_by_the_clock` (fake clock read k gives `t0 + 0.0625·k`, 3.75 ticks per step, exact in binary; pump at most 1 s real), `test_scaling_a_state_with_nothing_to_scale_still_pushes_undo` (dock Q5, 2837), `test_an_effect_state_has_no_invuln_spans`, `test_the_move_timeline_shows_at_most_14_chips`, the (a), (b), (d), (e), (f) tests named in Review focus, `test_suppress_is_reset_after_a_sync_that_stops`.

**Open decisions (ruled):** Q1 the live readout is the dock's (above). Q2 `group()`'s unused parameters (1796) are not ported. Q3 stale comments (2998, 3076-3081, 3132-3135) are not copied; the behaviour is. Q4 `fr.spr` is not masked (3039): copied. Q5 a scale with nothing to change pushes undo (2837): copied. Q8 the double trigger is nominal only (Review focus b). Q10 `_current_state_is_effect` runs on every timeline redraw (3179): copied.

- [] **Step 1:** Write `tests/test_app_dock.c`.
- [] **Step 2:** Implement `_build_dock`, the frame fields, the folded groups and `_sync_frame_to_ui` / `_on_frame_fields_changed` / `_on_spawn_toggled` / flag1, duplicate and delete frame.
- [] **Step 3:** Implement the timeline, the player and playback, the move timeline, `_scale_current_state_duration` and the live readout; the free hook cancels `play_after_id` and `live_after_id`.
- [] **Step 4:** Build and run `move_editor_tests.exe app_dock app_vars app_keys shell`. Expected: 0 warnings, 0 failures.

---

### Task 4.4: Inspector track (`app_inspector.c`, `app_hit_data.c`, `app_cancel.c`, the inspector keys)

**Files:**
- Modify: `tools/c/editor/app_inspector.c`, `app_inspector_fields.inc`, `app_hit_data.c`, `app_cancel.c` (their `.inc` files stay empty)
- Create: `tools/c/editor/tests/test_app_inspector.c`, `tests/test_app_hit_data.c`, `tests/test_app_cancel.c` (suites `app_inspector`, `app_hit_data`, `app_cancel`)

**Read:** inspector, hit_data and cancel inventories in full; `app.py` 1454-1750, 3968-4456; `key_actions.py` 59-74; `tooltip.py` (`FIELD_TOOLTIPS`); `session.py` (`INSPECTOR_TABS`, 26; not exported by `session.h`); `constants.h` (`constants_compute_move_physics`, `CONST_DM_NO_MASK`, `constants_dm_pow_tbl`, the name tables); `field_bits.h` (`field_bits_merge_bits`, `field_bits_choice_label`); `col_flow.h` (`ColumnFlow`).

**Fields (`app_inspector_fields.inc`):** `insp` (exists), `const char *cb_kd_preset;` (1607), `VEC(ColumnFlow *) insp_flows;` (one per tab's cell flow, for the reflow tests).

**Interfaces:**
- Consumes: `app_wire`, `app_intvar_get`, `app_current_hit_data` (4.0), `key_show_move_workspace` (4.0); `app_redraw_canvas`, `app_schedule_live_readout`, `app_refresh_timeline` (stubs until 4.2 / 4.3); `app_action_dropdown_label`; stage 3 undo.
- Produces, declared: the inspector block (`app_build_inspector`, `app_key_inspector(int delta)`, `app_key_inspector_next/prev`, `app_inspector_free`), the hit data block (`app_sync_whiff_special_ui`, `app_sync_hit_data_to_ui`, `app_hit_data_free`, and 4.0's five), the cancel block (`app_sync_cancel_to_ui`, `app_update_physics_readouts`, `app_cancel_free`, and 4.0's three).
- Static: the tab builder, `bind_var_spin` and `add_chk` closures of `_build_inspector` (`app_inspector.c`); `sync_bounce_to_ui` (3996, `app_hit_data.c`); `current_cancel_key` (4251, `app_cancel.c`).

**What to port:** the notebook with the three merged tabs and their `ColumnFlow` cells in reading order (1454-1750); every spinbox that `bind_var_spin` makes is wired with `app_wire` and gets no `-command` at creation (Review focus b); the vector field is a spinbox −128..127 (1643) and a `ttk::scale` 0..31 (1644) that writes floats into an `IntVar`, read back through `app_intvar_get`; the Knockdown Preset combobox (readonly, 1595-1607); the bounce and whiff controls; tooltips from `FIELD_TOOLTIPS` (12 unguarded subscripts: all keys exist in `tooltip_field`, inspector Q3). `key_inspector` (`key_actions.py` 59-68) calls `key_show_move_workspace` first. Hit data 3968-4250, cancel 4251-4456.

**Literals to copy:** the ten preset texts (1595-1606) and the order of the tests in `_apply_kd_preset` (4185-4220); `DM_TYPE_NAMES`, `BOUNCE_PROP_NAMES` and the other name tables (`constants.h`); the format strings of `_update_physics_readouts` (4399-4455, `0x{:02X}` at 4451) and `_current_cancel_key` (4259, `0x{:02x}`), `_on_bounce_changed`'s comment (`cmt[:48]`, 4240-4241) and `_on_cancel_changed`'s (`cmt[:48]`, 4366-4367), the labels and widths of 1454-1750.

**Tests, `test_app_inspector.c`:**
- Ported: `test_polish14.py` `Polish14Tests.test_inspector_has_three_merged_tabs_with_every_old_section`, `test_inspector_cells_reflow_by_width` (through `insp_flows`), `test_inspector_cells_are_made_in_reading_order`, `test_ctrl_tab_cycles_the_three_tabs`, `test_inspector_column_width_follows_the_content`; `test_keyboard2.py` `NavigationKeyTests.test_ctrl_tab_cycles_the_inspector_tabs_both_ways`.
- New: `test_every_inspector_control_has_its_tooltip` (no Python test, inspector Q7), `test_the_vector_spinbox_and_slider_ranges` (−128..127 and 0..31, inspector Q1).

**Tests, `test_app_hit_data.c`:**
- Ported: `test_editor.py` `MoveEditorVerificationTests.test_07_gui_smoke_and_hitbox_drag` (the hit data part, 255-258), `test_08_strider_moves_sync_undo_discard` (part 5, 303-316); `test_form_round_trip.py` `HitRowFormTests.test_hit_row_survives_the_form_for_every_byte_value`, `test_a_named_level_replaces_an_unknown_label`.
- New: `test_each_kd_preset_sets_its_reaction` (Hard Knockdown sets reaction 2, not 21: hit_data Q1, copied), `test_a_bounce_height_that_is_not_a_number_is_0` (`"abc"` 0.0; `float()` is `pyfloat_from_str`, so `"nan"` gives `max(0.0, nan)` = 0.0 and `"inf"` stays inf), `test_the_vector_slider_rounds_to_int_and_applies` (`_on_vector_slider`, 4087-4091, rounds `var_hd_vector` to int and delegates to `_on_hit_data_changed`, which clamps to -128..127), `test_guard_damage_kind_and_type_are_written_whole` (hit_data Q4, 4114/4142/4162), the (a) and (b) tests.

**Tests, `test_app_cancel.c`:**
- Ported: `test_editor.py` `MoveEditorVerificationTests.test_09b_redirected_normal_shows_its_chain`, `test_09_cancel_options_and_overrides` (the GUI part; part 1 is in `test_c_data.c`).
- New: `test_the_normal_whiff_table_applies_and_undoes`, `test_a_whiff_value_that_is_not_a_number_pushes_undo_only` (cancel Q1, 4378-4379), `test_the_special_whiff_writes_every_entry_of_the_animation` (cancel Q2), `test_the_cancel_key_falls_back_to_the_special_move_key` (cancel Q5), `test_an_out_of_range_bounce_property_stops_the_readout` (cancel Q4), `test_physics_readouts_read_as_python_formats_them` (e).

**Open decisions (ruled):**
- Hit data: Q1 Hard Knockdown sets 2 (copied). Q3 the vector ranges differ (copied). Q4 whole-byte writes (copied). Q5 `_redraw_canvas` on every edit (4183, copied). Q6 a non-numeric bounce height is 0.0 with no message (copied). `atck_gauge_tbl[lvl]` in `_sync_whiff_special_ui` (3992) and `_update_physics_readouts` (4413, `app_cancel.c`) is unguarded: bound check, raise path.
- Cancel: Q1 undo before the parse (copied). Q2 one amount for every whiff entry (copied). Q3 `0x{:02X}` vs `0x{:02x}` (copied as each line writes it). Q4 `BOUNCE_PROP_NAMES[b_prop]` (4447) unguarded: bound check, raise path. Q5 no `no_active_hit_data` check in `_on_cancel_changed` (copied). Q8 `_update_physics_readouts` stays in `app_cancel.c` (the port plan's table).
- Inspector: Q4 `OLD_INSPECTOR_TABS` is the shell's restore path (4.5). Q6 the preset default (585) is unreachable through the readonly box; the guard (4188) is copied.

- [] **Step 1:** Write the three test files.
- [] **Step 2:** Implement `app_inspector.c` and `app_inspector_fields.inc` (the notebook, the cells, the tooltips, the keys).
- [] **Step 3:** Implement `app_hit_data.c` (keeping 4.0's `app_current_hit_data`).
- [] **Step 4:** Implement `app_cancel.c`.
- [] **Step 5:** Build and run `move_editor_tests.exe app_inspector app_hit_data app_cancel app_vars app_keys shell`. Expected: 0 warnings, 0 failures.

---

### Task 4.5: Shell wiring, verification and captures on real characters

**Files:**
- Modify (Axle, Step 1): `tools/c/editor/app_shell.c`; Create: `tools/c/editor/tests/test_move_workspace.c` (suite `move_workspace`)
- Modify (supervisor, Steps 2 and 6): `tests/test_shell.c`, `app.h` (head comment), `docs/superpowers/specs/2026-11-26-move-editor-c-design.md`, `docs/superpowers/specs/2026-11-27-move-editor-c-port-plan.md`, `docs/superpowers/plans/2026-11-27-move-editor-c-stage5.md`, `docs/superpowers/plans/2026-11-27-move-editor-c-stage6.md`

**Read:** `app.py` 909-932, 975-1057 (the menu commands), 5590-5594, 5610-5619, 5658-5667; `app_shell.c` (`build_menus`, `KEPT_KEYS`, `restore_state`, `app_save_state`'s local die hook); `session.h` (`session_inspector_tab_name`).

- [] **Step 1 (Axle):** In `app_shell.c`: `on_theme` (911-932): `tips_set_colors` (914) and `live_default_bg` (915) first, then return when `app->canvas` is NULL (916-917), the canvas and timeline colours, `scrollers` recoloured, `theme_recolor`, `move_tree_view_apply_theme`, `var_theme`, return when `app->char_data` is NULL (925-926), and the three refreshes under a local die hook (the Python's `except tk.TclError: pass`, as `app_save_state` does); the remembered `inspector` (5614) and `folded` (5617-5618) written and restored (5660-5666, old tab names through `session_inspector_tab_name`); `KEPT_KEYS` loses `inspector` and `folded` (now empty: `state_kept` keeps nothing); `app_on_close` calls `app_stop_play` before the root goes (5593); the 32 entries run their commands (`center` is `app_center_canvas`; `box_move_*` and `box_resize_*` call `app_nudge_box`, 1046/1049). Write `tests/test_move_workspace.c`: `test_editor.py` `MoveEditorVerificationTests.test_20_live_readout_follows_hit_data_and_bounce_edits`; `test_layout_shell.py` `LayoutShellTests.test_theme_switches_both_ways`, `test_tab_order_of_each_pane_follows_reading_order` (if a withdrawn root reports no usable geometry, deferred `[-]` with the reason); `test_polish14.py` `Polish14Tests.test_old_inspector_tab_names_map_to_the_merged_tabs` (the window part), `test_folded_groups_are_remembered` (the round trip); `test_keyboard2.py` `RememberedStateTests.test_state_round_trips_through_the_editor` (the inspector and folded keys), `TooltipHintTests.test_tooltips_end_with_their_key` (the canvas part), `KeyTableTests.test_a_key_with_a_control_held_never_reaches_a_plain_canvas_key`, `test_plain_canvas_keys_are_not_global` (their canvas-scope parts); `test_the_32_stage_4_entries_run_their_commands` (none sets "Not built yet"). Build and run `move_editor_tests.exe move_workspace` (`shell`'s `test_what_the_shell_cannot_apply_is_kept` is updated in Step 2).
- [] **Step 2 (supervisor):** `tests/test_shell.c`: `test_what_the_shell_cannot_apply_is_kept` reflects the empty `KEPT_KEYS` (`state_kept` holds nothing; all remembered keys are applied); the `app.h` head comment says what the shell now does for stage 4 (the theme, the remembered keys, the close). Run `move_editor_tests.exe shell`.
- [] **Step 3:** Configure and build the full tree in `tools/c/build` (`C:\msys64\mingw32\bin` first on `PATH`, 0 compiler warnings across all targets).
- [] **Step 4:** Run `tools/c/build/tools_c_tests.exe` once and `tools/c/build/move_editor_tests.exe` once. Expected: 0 failures across all suites.
- [] **Step 5:** Capture `tools/c/build/move_editor.exe` in light and dark mode on real characters (Ryu `0x00` default and Sakura `0x22` with the dark form picked) using a throwaway repo-link folder outside the repository (`--repo <throwaway>`, isolated `editor_state.json`) launched minimized/non-activating and captured via `PrintWindow` with a foreground CBT guard (`SetWindowPos` / `SetForegroundWindow` guard). Inspect captures to verify: the sprite at the origin over the grid, ground line and dashed axis; coloured boxes with their labels and the selected box's handles; the layer bar and the zoom spinbox; the hitbox editor rows under the canvas; the player row; the timeline colours with the invuln bar and spawn diamonds; folded and wrapped frame-field groups; the live readout `[C]` / `[M]` cells with `LIVE_DIFF_BG` on a differing column; the move timeline chips with the `▶` mark; the inspector's three tabs with their column cells; the dark `canvas_bg`, `tl_bg` and scroller backgrounds; Sakura's dark form palette on the sprite; only Save-type entries still "Not built yet".
- [] **Step 6:** Record any Stage 4 Tk 8.6 findings in `docs/superpowers/specs/2026-11-26-move-editor-c-design.md`; make the port plan say what the code does (row 47 / row 53: the live readout 2716-2780 is `app_dock.c`'s); in the stage 5 plan drop the `on_theme` scroller note ("if Stage 4 has not already added it", line 340) and the `app_apply_normal_whiff_table` declaration and body it places in `app_gauge.c` (lines 323, 890, 1061: stage 4 ports it in `app_cancel.c`); in the stage 6 plan drop the duplicate declarations of `app_flush_live_readout` and `app_on_hit_data_changed` (lines 134-136).

---

## Decisions for the supervisor

1. Whether `event generate` delivers button events to a withdrawn canvas (Task 4.2 Step 1 finds out; the plan works either way).
2. Stage 3 shape checked against main + `wt/edc-keys`: `app_has_attack_hitbox` (`app.h:264`) and `app_action_dropdown_label` (`app.h:267`, `const App *app`) are already exported; `app_tree.c:220-222` calls the three builders in Python order; `app_bind_shortcuts` runs after `build_ui` and binds canvas keys on `app->canvas`; `test_shell.c:774` walked count is 38 -> 6; Stage 3 stub checks to trim are `test_app_vars.c` (467-483, 530-599) and `test_app_keys.c` (193-197, 718-765). Re-confirm on merge.
3. `app_intvar_get` reads `"010"` as 10 (Tcl 9, which the Python runs on) by using `app_parse_int` first; confirm. The same question holds for `DoubleVar` reads (`var_speed`), where Tcl 8.6 may read `"010"` as 8.0; the plan uses `tkc_var_get_double` as is.
4. `app_apply_normal_whiff_table` is in `app_cancel.c` by the port plan's table, and in `app_gauge.c` by the stage 5 plan (lines 323, 890, 1061); this plan follows the table and Step 6 edits the stage 5 plan.
5. The live readout (2716-2780) is in the port plan's `app_nav` range but in `app_dock.c` by the code; this plan follows the code.
6. The trajectory uses libm `cos` / `sin`, which `constants.h:188-189` notes differs from CPython at 5 of 64 values for the 32 angles (`constants_compute_move_physics` uses a table); the canvas test computes its expectation in C. Accept, or share/add a table of the 32 angles.
7. A Python raise that would cross a declared `void` function of another file stops at that boundary in C (listed in each file's header).
8. Test access: the render hook (`app_render_sprite`) rather than a fake archive, and `app_wire` / `app_field_of` as the C form of `w._mv_commit`.
9. `on_theme`'s `except TclError` as a local die hook in `app_shell.c`.
10. `test_tab_order_of_each_pane_follows_reading_order` may need geometry a withdrawn root does not give; deferred if so.
