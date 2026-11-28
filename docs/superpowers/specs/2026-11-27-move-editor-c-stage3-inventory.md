# Stage 3 inventory: loading, navigation, tree mount, key dispatcher, and undo in `tools/move_editor/app.py`

Read-only inventory of Stage 3 (`docs/superpowers/specs/2026-11-27-move-editor-c-port-plan.md`, Tasks 3.1–3.8). Everything below is grounded in direct reads of `tools/move_editor/app.py`, `tools/move_editor/key_actions.py`, `tools/move_editor/state_groups.py`, Python tests (`test_layout_shell.py`, `test_keyboard2.py`, `test_editor.py`, `test_polish14.py`, `test_catalog_forms.py`), and `tools/c/{editor,lib}/*.h`.

All repo-relative paths sit under `mvc2-naomi-dc/`. Inside a module's section, `L123` refers to `tools/move_editor/app.py` line 123 unless another file is named.

---

## 0. Bridge, shell, and library readiness for Stage 3

### 0.1 Existing editor modules (`tools/c/editor/`)
- **Bridge (`tkc.h`):** `tkc_new`, `tkc_free`, `tkc_try`, `tkc_cmd`/`TKC`, `tkc_widget`/`TKW`, `tkc_destroy`, `tkc_list`, `tkc_result*`, `tkc_var*`, `tkc_var_trace`, `tkc_var_drop`, `tkc_command`, `tkc_command_args`, `tkc_bind`, `tkc_on_destroy`, `tkc_after`, `tkc_after_idle`, `tkc_after_cancel`, `tkc_set_error_handler`, `tkc_update`, `tkc_mainloop`. Only `tkc.c` includes `tcl.h`/`tk.h`.
- **Theme (`theme.h`):** `theme_new`, `theme_c`, `theme_listen`, `theme_set_mode`, `theme_refresh`, `theme_recolor`.
- **Stage 2 widgets (`tooltip.h`, `fold_group.h`, `col_flow.h`, `movelist_table.h`, `move_tree_view.h`, `key_actions.h`):**
  - `move_tree_view_new`, `move_tree_view_set_tree`, `move_tree_view_render`, `move_tree_view_focus_search`, `move_tree_view_set_search`, `move_tree_view_goto`, `move_tree_view_pick_focused`, `move_tree_view_fold`, `move_tree_view_pick`, `move_tree_view_find`, `move_tree_view_highlight`, `move_tree_view_iids`, `move_tree_view_row`.
  - `key_actions.h`: already ports `key_actions_init`, `key_find`, `key_workspace`, `key_tree_pick`, `key_tree_fold`, `key_tree_unfold`, `key_goto*`, `key_help*`, `key_add_hints`. Deferred in `key_actions.h:5-6` for Stage 3/4: `key_inspector`, `key_inspector_next`, `key_inspector_prev`, `key_workspace_n` (and `app.py`'s dispatcher in `app_keys.c`). Note `insp` notebook is built in Stage 4 (`app_inspector.c`), so `key_inspector_*` stubs stay safe/no-op until Stage 4 mounts `insp`.
- **Shell (`app.h`, `app_shell.c`):** `app_new` creates `.` (`1580x940`, min `1200x740`), `menubar`, toolbar (`cb_char`, `cb_pal`, `frm_form`/`cb_form`, `btn_undo`, `btn_redo`, `btn_save`, `btn_test_game`), statusbar (`var_sb_char`, `var_sb_dirty`, `var_sb_version`, `status_lbl`, `progress_bar`), `workspaces` notebook (`ws_move`..`ws_gauge`), `tips`, `key_actions_init`, `state_kept` (holds `"tree_search"`, `"inspector"`, `"folded"`, `"sashes"`).

### 0.2 Existing library modules (`tools/c/lib/`) consumed by Stage 3
- `constants.h`: `CONSTANTS_N_CHARACTERS`, `constants_characters`, `constants_char_by_id`, `constants_anim_groups`, `CONSTANTS_N_ANIM_GROUPS`, `CONST_BOX_MASK`, `CONST_ATE`, `CONST_DM_NO_MASK`, `CONST_FLY_SCREEN`, `CONST_NO_VEC`, `CONST_NO_ZU`, `CONST_A_*`, `CONST_K_*`, `CONSTANTS_N_GUARD_TYPES`, `constants_guard_types`, `constants_strength_levels`, `constants_elements`, `constants_dm_types`, `constants_bounce_props`, etc.
- `c_data.h`: `c_data_load_character`, `c_data_free`, `c_data_char_name`, `c_data_seq_frames`, `c_data_hit_data_is_empty`, `c_data_parse_atck_gauge_tbl`, `c_data_parse_bounce_rules`, `c_data_parse_cancel_rules`, `c_data_parse_chain_tables`, `c_data_free_chain_tables`.
- `frame_data_cmd.h`: `frame_data_extract_plain_normals`, `frame_data_plain_normals_free`, `frame_data_extract_command_normals`, `frame_data_command_normals_free`, `frame_data_extract_extra_throws`, `frame_data_extra_throws_free`.
- `move_catalog.h` & `move_catalog_src.h`: `move_catalog_load_overrides`, `move_catalog_build_catalog`, `move_catalog_catalog_free`, `move_catalog_catalog_move_by_key`, `move_catalog_catalog_state_info`, `move_catalog_catalog_moves_for_hit`, `move_catalog_catalog_state_label`, `move_catalog_catalog_hit_label`, `move_catalog_move_version`, `move_catalog_move_states_for`, `move_catalog_move_primary_hit`, `move_catalog_move_dropdown_label`, `move_catalog_override_dir`, `move_catalog_src_load`, `move_catalog_src_parse_defs`, `move_catalog_src_free`, `move_catalog_src_defs_free`.
- `throw_states.h`: `throw_states_extract_throw_specs`, `throw_states_specs_free`, `throw_states_extract_chain_states`.
- `state_groups.h`: `state_groups_ternary_links`, `state_groups_links_free`, `state_groups_group_actions`, `state_groups_rows_free`, `state_groups_editor_key`, `state_groups_editor_move_free`, `state_groups_build_move_tree`, `state_groups_tree_free`, `state_groups_throw_kinds_free`, `state_groups_chains_free`. Note: unlike Python `build_move_tree`, `state_groups_build_move_tree` (`state_groups.h:308`) takes pre-extracted `(specs, nspecs, throw_kinds, chains)` and `SgEditorMove[]`; `app_tree.c` replicates `state_groups.py:823-838` to produce those inputs.
- `editor_data.h`: `editor_data_categories`, `editor_data_build_editor_moves`, `editor_data_moves_free`, `editor_data_move_air`, `editor_data_primary_state`, `editor_data_sg_move`.
- `pl_dat.h`: `pl_dat_open`, `pl_dat_close`, `pl_dat_form_labels`.
- `src_stage.h`: `src_stage_open`, `src_stage_reset`, `src_stage_close`.
- `keymap.h`: `KEYMAP_KEYS`, `KEYMAP_N_KEYS`, `keymap_applies`, `keymap_by_id`, `keymap_accel`.
- `pyjson.h`, `pyfloat.h`, `session.h`, `util.h`.

### 0.3 What Stage 3 must add first (Tasks 3.1–3.2)
1. **Bridge message boxes (`tkc.h` / `tkc.c`):** Stage 3 introduces `messagebox.askyesno` (`app.py:2289`) and `messagebox.askyesnocancel` (`app.py:5578`), and Stages 4–6 use `showinfo`, `showerror`, `askyesno`. Add four functions (`tkc_msg_info`, `tkc_msg_error`, `tkc_msg_yesno`, `tkc_msg_yesnocancel`, taking `Tkc *tk, const char *parent, const char *title, const char *msg`; `parent == NULL` means `"."`) routed through `tkc_set_msg_hook` so headless tests answer cleanly without opening native Windows dialogs, while `hook == NULL` invokes `tk_messageBox` via Tcl words.
2. **Deep-copy & free helpers for `EditorSnapshot` (`c_data.h` / `c_data.c`, `src_stage.h` / `src_stage.c`):**
   - `c_data.h` currently lacks public deep-copy helpers for snapshot containers. Add: `c_data_seq_items_copy` / `c_data_seq_items_free`, `c_data_frame_boxes_copy`, `c_data_hit_boxes_copy`, `c_data_hit_data_copy` / `c_data_hit_data_free`, `c_data_bounce_rules_copy` / `c_data_bounce_rules_free`, `c_data_cancel_rules_copy` / `c_data_cancel_rules_free`, `c_data_intvec_copy`. (Overrides use `pyjson_copy` / `pyjson_equal` / `pyjson_free`.)
   - `src_stage.c:290-327` already defines static `op_copy`/`op_free` and `src_stage_reset` (`src_stage.h:96`) takes `const SrcOp *ops, size_t n`. Expose `src_stage_ops_copy` and `src_stage_ops_free` (working with `VEC(SrcStageOp)` or building a `SrcOp` array view from `st->ops`) so `EditorSnapshot` stores an independent copy of `st->ops`.

### 0.4 Tk 8.6 withdrawn-root rules carried from Stage 2
- Tests run on withdrawn roots (`tkc_new(true, ...)`).
- Synthetic `event generate` key events on withdrawn Windows roots are dropped because the root lacks OS focus, and `Double`/`Triple`/`Quadruple` modifiers fail in `event generate`. `app_fields` follows `app.py:901-905` (`_mv_commit`, `_mv_focus_in`, `_mv_escape`, `_mv_step`) and `app_keys` mirrors `app_press_key` (`app.py:752`) plus direct `bind` command invocation where needed.

---

## 1. `app_fields`: `app.py` L193–306 and L822–906

| Python item | Lines | Tk / Bridge calls | State / Events / Output | Callers |
|---|---|---|---|---|
| `_parse_int(text)` | 193–201 | none | Strips whitespace, tries `int(s, 10)` then `int(s, 0)`; returns `None`/false if invalid | `_wire_field` |
| `_parse_float(text)` | 204–210 | none | Strips whitespace, replaces `,` with `.`, checks `math.isfinite` (in C: `pyfloat_from_str` + `isfinite`) | `_wire_field` |
| `_ChoiceModel` | 213–246 | `tkc_var_get`, `tkc_var_set` | Holds `var`, `values` (`StrList`), `idx` (init `-1`); `configure(values=...)` resets `idx = -1`; `current(None)` validates cached `idx` against `var` or searches `values`; `current(i)` sets `idx` and `var` if in range | `cb_cat`, `cb_action`, `cb_move`, `cb_version`, `cb_atck` |
| `ScrollableFrame` | 249–303 | `ttk::frame`, `canvas` (`-highlightthickness 0 -borderwidth 0`), `ttk::scrollbar`, inner `ttk::frame`, `create window 0 0 -anchor nw`, `itemconfigure -width`, `configure -scrollregion`, `yview scroll`, `bind_all <MouseWheel>`, `after 60` / `after_cancel`, `tkc_on_destroy` | Tracks `track_after`, `tracked_w`, `want_w`, `win_id`, `wheel_bound`; `<Configure>` on `inner` updates `scrollregion`; `<Configure>` on `canvas` applies width immediately on first configure (`tracked_w == 0`), else debounces 60 ms; `recolor(bg)` sets canvas `-background`; `<Enter>`/`<Leave>` bind/unbind `all <MouseWheel>` scrolling `delta = (ev->delta > 0 ? -1 : 1) * 3` units; `<Destroy>` cancels timer & unbinds wheel | `app_vars` (`scrollers`), Stages 4–5 inspector tabs / character / gauge panels |
| `_wire_field(w, var, apply, lo, hi, name, real)` | 822–905 | `tkc_bind` (`<FocusIn>`, `<Return>`, `<KP_Enter>`, `<FocusOut>`, `<Escape>`, optional `<Shift-Up>`, `<Shift-Down>`), `tkc_var_trace` (`"write"` if numeric), `configure -command` (if spinbox), `state invalid` / `state !invalid`, `tkc_on_destroy` | Captures `orig` on `FocusIn`; `FocusOut` is no-op if `orig != NULL && text == orig`; validates numeric bounds `[lo, hi]` with exact Python error messages (`"<label>: '<trimmed>' is not a number/a whole number (use <lo> to <hi>)."` or `"<label>: <v> is outside <lo> to <hi>."`); sets status and `invalid` state on bad input without calling `apply`; `Escape` restores `var` to `orig`, clears `invalid`, returns `"break"`; `Shift-Up`/`Shift-Down` steps by `+10`/`-10` (or `+1.0`/`-1.0` formatted `%.15g`/pyfloat when `real`) clamped to `[lo, hi]`, commits `"enter"`, returns `"break"`; trace clears `invalid` once current text validates; exposes programmatic test helpers matching `_mv_commit`, `_mv_focus_in`, `_mv_escape`, `_mv_step` | `app_tree` (`sp_hit_row`), Stages 4–5 fields |

---

## 2. `app_vars` & App Frame: `app.py` L149–191, L332–623

### 2.1 Constants (`app.py:149-191`)
- `BOX_COLORS[8]` (`app.py:150-159`), `BOX_SLOT_ORDER[8]` (`app.py:161-170`, already in `app_shell.c:22`), `THROW_PROX_LABEL`, `THROW_PROX_CANVAS_LABEL`, `TL_INVULN_COLOR`, `TL_SPAWN_COLOR`, `TL_THROW_COLOR`, `FRAME_TYPE_SPAWN`, `ASSIST_LEVELS`, `ASSIST_GREEK`, `SRC_DEBOUNCE_MS = 500`, `LIVE_COLS[5] = {"st", "act", "rec", "hit", "blk"}`, `LIVE_DEBOUNCE_MS = 150`, `LIVE_DIFF_BG = "#ffb3b3"`.
  - Note doc-vs-code catch: `app.py:189` sets `LIVE_DEBOUNCE_MS = 150`.

### 2.2 Modular `App` struct (`tools/c/editor/app.h` + `app_*_fields.inc`)
Per `2026-11-27-move-editor-c-port-plan.md:64-66`, `App` remains one flat struct with section fields included via `.inc` headers so later stages do not rewrite `app.h`:
- Stage 3 populated `.inc` files: `app_vars_fields.inc`, `app_nav_fields.inc`, `app_undo_fields.inc`, `app_tree_fields.inc`, `app_keys_fields.inc`.
- Stage 4–6 placeholder `.inc` files (created cleanly so `app.h` compiles): `app_canvas_fields.inc`, `app_boxes_fields.inc`, `app_dock_fields.inc`, `app_inspector_fields.inc`, `app_hit_data_fields.inc`, `app_cancel_fields.inc`, `app_assists_fields.inc`, `app_movelist_fields.inc`, `app_gauge_fields.inc`, `app_save_fields.inc`, `app_jobs_fields.inc`, `app_test_game_fields.inc`, `app_dialogs_fields.inc`, `char_panel_fields.inc`.
- Later-stage stub `.c` files linked into `mvc2editor` (each defining the Stage 4–6 cross-section functions called by Stage 3 as safe no-ops / `"Not built yet: ..."`): `app_canvas.c`, `app_boxes.c`, `app_dock.c`, `app_inspector.c`, `app_hit_data.c`, `app_cancel.c`, `app_assists.c`, `app_movelist.c`, `app_gauge.c`, `app_save.c`, `app_jobs.c`, `app_test_game.c`, `app_dialogs.c`, `char_panel.c`.

### 2.3 All Tk variables & models initialized in `_init_vars` (`app.py:451-623`)
`app_vars.c` initializes every `var_*` via `tkc_var(tk, name)` (matching `tooltips_apply`'s `::mv::<name>` convention; note `var_whiff_normal[4]` uses `"whiff_normal_0"`..`"whiff_normal_3"`, or array variables initialized before widgets) with the exact Python defaults:
- **Shell & Nav (18 vars):** `var_char=""`, `var_palette="Color 1 (LP)"`, `var_form=""`, `var_category="All Categories"`, `var_action=""`, `var_move="(All / None)"`, `var_version="All versions"`, `var_sync_action_hit="1"`, `var_update_ml="0"`, `var_atck=""`, `var_hit_row="0"`, `var_move_timing="Select a Move to see chained states and code timers."`, `var_move_notes=""`, `var_live_props=""`, `var_live_measured=""`, `var_live_recipe=""`, `var_status="Ready."`, `var_theme` (`theme_mode(app->theme)`), `suppress_callbacks=false`. (Note: shell already initializes `var_char`, `var_palette`, `var_form`, `var_update_ml`, `var_status`, `var_theme` in `app_shell.c:557-562`; unify cleanly so variables are created once without `.2` suffixes.)
- **Viewer options (6 scalars + 8 layer bools):** `var_zoom=3`, `var_aspect_43=1`, `var_face_right=1`, `var_show_traj=1`, `var_show_range=0`, `var_clone_shared=1`, `var_show_layer[0..7]=1` (`var_show_layer_<slot>`).
- **Playback options (4):** `var_loop=1`, `var_speed="1.0"`, `var_frame_status="Frame 0/0 | Tick 0/0"`, `var_timing_summary="Startup: - | Active: - | Recovery: - | Total: -"`.
- **Frame Inspector (16):** `var_fr_ctr=1`, `var_fr_spr=0`, `var_fr_box=0`, `var_fr_atk=0`, `var_fr_ate=0`, `var_fr_ng=0`, `var_fr_flag1=0`, `var_fr_se=0`, `var_fr_zoom=0`, `var_fr_prio=0`, `var_fr_shadow=0`, `var_fr_prm=0`, `var_fr_type=0`, `var_fr_spawn=0`, `var_flag1_text="flag1 \xe2\x86\x92 atck"` (U+2192), `var_fr_flag2=0`, `var_fr_rival=0`.
- **HitBox Inspector (14):** `var_hb_slot="atck_box"`, `var_hb_slot_disp="atck_box"`, `var_hb_slot_note=""`, `var_hb_id=0`, `var_hb_x=0`, `var_hb_w=0`, `var_hb_y=0`, `var_hb_h=0`, `var_hb_throw_bit=0`, `var_hb_body3_type="0x0000 (Type 4)"`, `var_hb_lift_on=0`, `var_hb_lift=0`, `var_hb_lift_note=""`, `var_hb_push_stance="0: Stand (252)"`, `var_hb_share_info=""`.
- **HitData / Bounce / Whiff (42 + 4 `whiff_normal`):**
  - `var_hd_comment=""`, `var_hd_summary=""`, `var_hd_damage=0`, `var_hd_chip_info="Chip: 0"`, `var_hd_special=0`, `var_hd_hyper=0`, `var_hd_cls40=0`, `var_hd_cls80=0`.
  - `var_hd_no_chip=0`, `var_hd_no_weight=0`, `var_hd_no_scale=0`, `var_hd_no_combo=0`, `var_hd_no_ko=0`, `var_hd_black_combo=0`, `var_hd_aerial_fin=0`.
  - `var_hd_shc=0`, `var_hd_shc_nogauge=0`, `var_hd_meter_info=""`, `var_whiff_normal[0..3]` (from `atck_gauge_tbl[0..3]`), `var_whiff_sp_amt=0`, `var_whiff_sp_label="No special whiff call matched"`.
  - `var_hd_guard=GUARD_TYPE_NAMES[0]` (`constants_guard_types[0].name`), `var_hd_strength=STRENGTH_LEVEL_NAMES[0x10]` (`constants_strength_level_name(0x10)`), `var_hd_k_low=0`, `var_hd_k_back_max=0`, `var_hd_element=ELEMENT_NAMES[0]` (`constants_elements[0].name`).
  - `var_hd_hit_stop=0`, `var_hd_guard_time=0`, `var_hd_guard_time_eff=""`, `var_hd_sandbag_time=0`, `var_hd_sleep_time=0`, `var_hd_catch_ng=0`, `var_hd_piyo=0`, `var_hd_hit_cnt=0`, `var_hd_jug=0`, `var_hd_abyss_jug=0`.
  - `var_hd_kd_preset="Select preset to apply..."`, `var_hd_dm_no=DM_TYPE_NAMES[0][0]` (`constants_dm_types[0].name`), `var_hd_dm_desc=""`, `var_hd_fly_screen=0`, `var_hd_no_vec=0`, `var_hd_no_zu=0`, `var_hd_power=0`, `var_hd_vector=0`, `var_hd_physics_detail=""`.
- **Bounce (4):** `var_bounce_prop="0: <name> (<desc>)"` from `constants_bounce_props[0]`, `var_bounce_need_air=1`, `var_bounce_no_fly=1`, `var_bounce_height="0.0"`.
- **Cancel Options (4):** `var_cancel_status="Cancel Options: -"`, `var_cancel_jump=0`, `var_cancel_special=0`, `var_cancel_hyper=0`.
- **Presentation & AI (11):** `var_hd_mark=0`, `var_hd_se=0`, `var_hd_score=4`, `var_hd_range=0x60` (`96`), `var_hd_cpu_ans=0`, `var_hd_rbox1=0`, `var_hd_rbox2=0`, `var_hd_unk13=0`, `var_hd_unk15=0`, `var_hd_unk1a0=0`, `var_hd_unk1a1=0`.
- **Choice models (`_ChoiceModel`, `app.py:453-459`):** `cb_cat` (`"All Categories"` + `27` formatted `ANIM_GROUPS` entries `"%02d: %s (%s)"`, `current(0)`), `cb_action`, `cb_move`, `cb_version`, `cb_atck`.
- **Initial global state (`app.py:345-450`):** `c_data_parse_bounce_rules`, `c_data_parse_cancel_rules`, `c_data_parse_atck_gauge_tbl` (`atck_gauge_tbl`), `selected_box_slot = "atck_box"`, `origin_px_x = 280.0`, `origin_px_y = 380.0`, empty `scrollers`, maps/vectors, `palette_idx = 0`, `form_idx = 0`, `current_version_key = "*"`.

---

## 3. `app_nav`: `app.py` L1095–1126, L2287–2922, L4768–4770

| Method | Lines | Tk / Library calls | State read/written | Later-stage stub calls |
|---|---|---|---|---|
| `_unsaved_areas` | 1095–1114 | `pyjson_equal` (for `_overrides_dirty`) | Reads `dirty_data`, `src_stage->ops`, `dirty_src_c`, `bounce_dirty`, `cancel_dirty`, `normal_whiff_dirty`, `edited_whiffs`, `overrides` vs `overrides_saved` | none |
| `_refresh_statusbar` | 1116–1125 | `tkc_var_set` (`var_sb_char`, `var_sb_dirty`) | Calls `_unsaved_areas`, formats `"Unsaved: N (a, b)"` or `"No unsaved changes"` | none (also replaces `app_shell.c`'s fixed `"No unsaved changes"`) |
| `_overrides_dirty` | 4768–4769 | `pyjson_equal` | Compares `overrides` and `overrides_saved` | none |
| `load_char(char_id, prompt_dirty)` | 2287–2345 | `tkc_msg_yesno` (on unsaved prompt), `tkc_var_set` (`var_char`, `var_category`, `var_status`), `c_data_load_character`, `c_data_parse_chain_tables`, `frame_data_extract_plain_normals`, `move_catalog_load_overrides`, `move_catalog_build_catalog`, `state_groups_ternary_links`, `pl_dat_open`, `editor_data_build_editor_moves`, `src_stage_open`, `move_tree` populate, `app_capture_snapshot` | Resets `dirty_*`, `edited_whiffs`, `undo_stack`, `redo_stack`, `current_move`, `current_editor_move`, `current_version_key="*"`, `no_active_hit_data=false`; closes old `src_stage` & `pl_archive`; saves `saved_baseline`; preserves whole previous state or exits cleanly if load fails inside a callback (`util_die` -> `tkc` recovery, or load into temporaries before swapping `app` pointers!) | `_refresh_src_panels(rebuild=true)`, `_refresh_override_panel()`, `_center_canvas()`, Stage 4/5 UI syncs via `_select_action` |
| `_on_char_selected` | 2347–2353 | `tkc_var_get` (`var_char`) | Parses hex prefix before `:` and calls `load_char(cid, true)` if changed | none |
| `_on_palette_selected` | 2355–2359 | Combobox `current` on `cb_pal` | Sets `palette_idx = clamp(idx, 0, 5)`, clears `sprite_cache` | `_redraw_canvas()` (Stage 4 stub) |
| `_refresh_form_selector` | 2361–2372 | `pl_dat_form_labels`, `cb_form configure -values`, `cb_form current 0`, `tkc_var_set(var_form, "")`, `pack` / `pack forget` on `frm_form` | Resets `form_idx = 0`; packs `frm_form` `-side left -after cb_pal` iff character has forms | none |
| `set_form(form_idx)` | 2374–2384 | `pl_dat_form_labels`, `cb_form current` | Clamps index; updates `form_idx`, clears `sprite_cache` | `_redraw_canvas()` |
| `_on_form_selected` | 2386–2387 | `cb_form current` | Calls `set_form(idx)` | none |
| `_action_dropdown_label` | 2389–2394 | `move_catalog_catalog_state_label` | Returns `[GG:AA] <label>` or `act->display_label` | none |
| `_action_row_index` | 2396–2401 | none | Linear scan of `action_rows` for `row.action == act` (`-1` if absent) | none |
| `_refresh_action_list(keep_current)` | 2403–2423 | `tkc_var_get` (`var_category`), `state_groups_group_actions`, `ChoiceModel` (`cb_action`) | Builds `action_rows` & `filtered_actions`; picks current if `keep_current`, else `(0, 0)` or `filtered_actions[0]` | via `_select_action` |
| `_on_action_selected` | 2425–2435 | `ChoiceModel` (`cb_action`) | Reverts if header row (`action == NULL`), else calls `_select_action` | via `_select_action` |
| `_jump_to_state(g, a, sync_hit)` | 2437–2449 | `tkc_var_set(var_category, "All Categories")` | Finds matching `ActionEntry`; resets category filter if hidden; updates `cb_action` & calls `_select_action` | via `_select_action` |
| `_refresh_move_dropdown` | 2451–2484 | `editor_data_categories`, `move_catalog_move_dropdown_label`, `ChoiceModel` (`cb_move`), `tkc_var_set` (`var_move`) | Builds `move_dd` (`none`, `head`, `move`, `other`) in category order then `"Other"`, restores active `cb_move` index | none |
| `_editor_move_label` | 2487–2489 | none | Formats `"  <label>  [<input>][  [UNUSED IN ENGINE]]"` | none |
| `_editor_move_for_state(g, a)` | 2491–2508 | none | Pools `editor_moves` containing `(g, a)`, prefers current if matching catalog key, narrows by `catalog_key` then `vkey`, else first | none |
| `_refresh_version_dropdown` | 2510–2520 | `ChoiceModel` (`cb_version`), `tkc_var_set` (`var_version`) | Sets `["All versions"]` + `vkey = "*"` if no versions, else version labels & selects active `current_version_key` | none |
| `_on_move_selected` | 2522–2540 | `ChoiceModel` (`cb_move`) | Dispatches `head` (revert), `none` (clear move/editor_move), `move` (`_pick_editor_move`), `other` (`_select_catalog_move`) | `_refresh_move_timeline`, `_refresh_override_panel` |
| `_select_catalog_move(mv)` | 2542–2558 | `editor_data_move_air`, `move_catalog_move_states_for` | Clears `current_editor_move`, sets `current_move = mv`, switches form if `mv->form`, picks first version & primary state -> `_jump_to_state` | `_refresh_override_panel`, `_refresh_move_timeline` |
| `_pick_editor_move(em)` | 2560–2585 | `move_catalog_catalog_move_by_key`, `move_catalog_move_version`, `set_status` | Sets `current_editor_move`, form if `em->form_index`, `current_move` & `vkey`, jumps to primary state and preserves `em` when states are shared; if no states, sets status `"<label>: no animation state of its own."` | `_refresh_override_panel`, `_refresh_move_timeline` |
| `_has_attack_hitbox(fb)` | 2588–2591 | none | Signed check `atck_box2 >= 0x8000 ? atck_box2 - 0x10000 : atck_box2`; checks `(atck_box & BOX_MASK) || (atck2 > 0 && (atck2 & BOX_MASK))` | none |
| `_pick_primary_state(states)` | 2593–2604 | `c_data_seq_frames` | Picks first non-effect state containing a frame with `_has_attack_hitbox(fb) && !(fr.atck & CONST_ATE)`, else first non-effect state, else `states[0]` (`_get_frame_box` safe helper reading `char_data->frame_boxes` with zero fallback!) | none |
| `_on_version_selected` | 2606–2612 | `ChoiceModel` (`cb_version`) | Calls `_set_version` for selected `vkey` | none |
| `_set_version(vkey)` | 2614–2641 | `move_catalog_move_version`, `editor_data_move_air`, `move_catalog_move_states_for`, `move_catalog_move_primary_hit` | Sets `current_version_key`, syncs `current_editor_move` across versions for `Specials`/`Hypers`/`Assists`, jumps if current state invalid for version, else syncs `primary_hit` if `var_sync_action_hit` | `_refresh_move_timeline` |
| `_on_sync_toggled` | 2643–2645 | `tkc_var_get_bool` (`var_sync_action_hit`) | Calls `_sync_hit_from_action(current_action)` when toggled ON | via `_sync_hit_from_action` |
| `_sync_hit_from_action(act)` | 2647–2676 | none | Priority: (1) catalog state `hits[vkey]` or `hits["*"]` or first value; (2) `em->atck_no` if `(g, a)` in `em->states`; (3) `act->atck_candidates[0]`. If valid calls `_select_atck_no(chosen, true)`, else sets `no_active_hit_data = true` and updates hit UI | Stage 4: `_sync_whiff_special_ui`, `_update_physics_readouts`; Note `test_08` checks `no_active_hit_data` **and** `var_hd_summary` contains `"No Attack Hitbox"`! In Stage 3 stub `_sync_hit_data_to_ui` / `_sync_whiff_special_ui` must set `var_hd_summary` accordingly (or compute summary string cleanly in Stage 3 / shared helper) |
| `_select_action(act, sync_hit)` | 2678–2714 | `move_catalog_catalog_state_info` | Clears playback, sets `current_action`/`current_seq`/`frame_idx=0`/`tick=0`, resolves `current_move`/`current_version_key`/`current_editor_move`, refreshes move/version dropdowns, syncs tree highlight (`app_sync_tree_highlight`), syncs hit if enabled | `stop_play`, `_sync_frame_to_ui`, `_refresh_timeline`, `_refresh_move_timeline`, `_sync_whiff_special_ui`, `_sync_cancel_to_ui`, `_redraw_canvas` |
| `_schedule_live_readout`, `_flush_live_readout`, `_refresh_live_readout`, `_refresh_move_timeline`, `_scale_current_state_duration` | 2716–2852 | `after 150`, Dock widgets (Stage 4) | Move to `app_dock.c` stub in Stage 3 (no-op / safe NULL guards when `live_cells` / `move_states_bar` are not built yet; `_refresh_move_timeline` can still set `var_move_timing`/`var_move_notes` if safe) | Stage 4 (`app_dock.c`) |
| `_refresh_atck_dropdown` | 2854–2872 | `move_catalog_catalog_hit_label`, `c_data_hit_data_is_empty`, `c_data_intstr_get`, `ChoiceModel` (`cb_atck`), `tkc_var_set`, `sp_hit_row configure -to` | Builds `0xXX (DDD) [empty]|dmg=D — <label>` list, updates `cb_atck`, updates `var_hit_row` and `sp_hit_row -to` guarded by `refreshing_hit_row` | none |
| `_select_atck_no(atck_no, from_sync)` | 2874–2905 | `move_catalog_catalog_moves_for_hit`, `editor_data_move_air`, `move_catalog_move_states_for` | Sets `no_active_hit_data = false`, `current_atck_no = atck_no`, refreshes hit dropdown; if `!from_sync && var_sync_action_hit`, jumps to primary state of owning catalog move or first `ActionEntry` listing `atck_no` in `atck_candidates` | `_sync_hit_data_to_ui`, `_redraw_canvas` |
| `_add_hit_data_entry` | 2907–2921 | `c_data_hit_data_is_empty`, `app_push_undo`, `set_status` | Pushes undo, finds first empty `hit_data` slot `>= 0x12` or appends `HitData(damage=10, hit_stop=10, guard_time=0, damage_kind=0x20, hit_mark=1, score=8, hit_se=6, comment="Custom Attack")`, sets `dirty_data = true`, selects new slot (`from_sync=true`) | none |

---

## 4. `app_undo`: `app.py` L306–330 and L2105–2282

- **`_EditorSnapshot` (`app.py:306-330` -> `EditorSnapshot`):**
  - `sequences`: `StrMap` of `seq_name -> SnapshotSeq *` (`VEC(SeqItem)` deep-copied via `c_data_seq_items_copy`).
  - `frame_boxes` (`FrameBoxVec`), `hit_boxes` (`HitBoxVec`), `hit_data` (`HitDataVec`), `bounce_rules` (`BounceVec`), `cancel_rules` (`CancelVec`), `atck_gauge_tbl` (`IntVec`).
  - `edited_whiffs`: vector of `(func_name/file_path, line_no, saved_index, amount)` or matching `edited_whiffs` entries + new `IntVec` / pair list so restoring writes `edited_whiffs` cleanly (each entry points into `char_data->whiff_gauges` or tracks `file_path` + `line_no` + `amount` — safer across reloads to reference `(file_path, line_no, amount)` / index in `char_data->whiff_gauges` since `load_char` clears `undo_stack`/`redo_stack`!).
  - Dirty flags: `dirty_data`, `dirty_src_c`, `bounce_dirty`, `cancel_dirty`, `normal_whiff_dirty`.
  - Selection context: `has_action_ref`, `action_group`, `action_anim`, `frame_idx`, `atck_no`, `no_active_hit_data`, `box_slot` (`char *`).
  - `src_ops` (`VEC(SrcStageOp)` via `src_stage_ops_copy`), `overrides` (`PyJson *` via `pyjson_copy`).
- **Methods (`app.py:2105-2282`):**
  - `app_capture_snapshot`: captures current state (`NULL` if `!char_data`).
  - `app_restore_snapshot`: stops play, restores sequences (for matching keys in `char_data->sequences`), `frame_boxes`, `hit_boxes`, `hit_data`, `bounce_rules`, `cancel_rules`, `atck_gauge_tbl`, `edited_whiffs`, dirty flags, `selected_box_slot`; compares `src_ops` against `src_stage->ops` and resets mirror + calls `_refresh_src_panels()` if different; compares `overrides` with `pyjson_equal` and replaces + calls `_apply_overrides_to_page()` if different; jumps to `action_ref` (`sync_hit=false`), restores `selected_box_slot`, clamps `frame_idx`, restores `no_active_hit_data` & `atck_no`, refreshes dropdowns/UI/buttons.
  - `app_push_undo`: schedules live readout, captures snapshot, appends to `undo_stack` (evicting index 0 past 60 entries), clears `redo_stack`, calls `app_update_undo_buttons`.
  - `app_update_undo_buttons`: updates `btn_undo`/`btn_redo` state (`normal`/`disabled`), calls `app_menu_state(app, "undo", ...)` and `app_menu_state(app, "redo", ...)` (and note `"redo_alt"` in menus/tests), refreshes statusbar.
  - `app_undo` / `app_redo`: transfers snapshot between `undo_stack` and `redo_stack`, calls `app_restore_snapshot`, sets `"Undid last change."` / `"Redid change."`.
  - `app_discard_selected_action`: if `char_data && current_action && saved_baseline`, pushes undo first (so Discard itself is undoable!), reverts `act->seq_name` items, reverts every `FrameBox` and referenced `HitBox` (`< 0x8000` rule for `catch_box2` matching `app.py:2246-2251`), reverts `HitData` and `BounceRule` entries for `act->atck_candidates` + current `atck_no` (when `!no_active_hit_data`), drops `edited_whiffs` for `act->whiff_entries`, resets `frame_idx=0`/`tick=0`, refreshes dropdowns/UI, sets status `"Discarded unsaved changes for [%02d:%02d] %s (Ctrl+Z to undo)."` (note formatting `%02lld:%02lld`).

---

## 5. `app_tree`: `app.py` L1236–1323, L2024–2104, L5577–5701

- **`_build_move_workspace(page)` (`L1236-1259`):**
  - `_move_vp` (`ttk::panedwindow -orient vertical`, packed `-fill both -expand 1`), `_move_top` (`ttk::panedwindow -orient horizontal`), `_pane_dock` (`ttk::frame -padding {0 2 0 0}`). Added to `_move_vp` with weights `5` and `2`.
  - `_pane_tree`, `_pane_centre`, `_pane_inspector` (`ttk::frame`s) added to `_move_top` with weights `2`, `5`, `4`.
  - Mounts `app->move_tree = move_tree_view_new(tk, tips, _pane_tree, on_tree_pick, app)`, packs `move_tree_view_path(move_tree)` `-fill both -expand 1 -padx {0 3}`.
  - Calls `_build_tree_foot(app, _pane_tree)`. Note Tab order comment (`L1252`): foot is created *after* `move_tree` so Tab goes tree then foot, packed `-side bottom -before <move_tree>`!
  - Attaches `tooltip_field("move_tree")` to `move_tree_view_view(move_tree)` and `tooltip_field("tree_status")` to `move_tree_view_status(move_tree)`.
  - Calls stub `_build_centre`, `_build_inspector`, `_build_dock`.
  - Arms 80 ms timer (`tkc_after`) for `_place_sashes` (`sash_tries = 0`).
- **`_place_sashes` (`L1261-1276`) & `_apply_saved_sashes` (`L5687-5700`):**
  - Reads `winfo width _move_top` and `winfo height _move_vp`; if `w < 500 || h < 300`, increments `sash_tries` and reschedules 120 ms up to 25 tries; else applies `saved_sashes` if non-empty or defaults (`_move_top sashpos 0 300`, `_move_top sashpos 1 max(700, w - 560)`, `_move_vp sashpos 0 max(300, h - 300)`). Resets timer cleanly via `<Destroy>` on `_move_vp` / `app_free`.
- **`_build_tree_foot(parent)` (`L1278-1323`):**
  - Frame `foot` packed `-side bottom -fill x -padx {0 3} -pady {4 0} -before <move_tree>`, grid column 1 weight 1.
  - Row 0: `Label "Version:"`, `lbl_ver` (`-textvariable var_version -style Info.TLabel -wraplength 220 -justify left`, `<Configure>` wraplength `max(80, width - 4)`, tip `"version"`).
  - Row 1: `Label "Hit row:"`, `sp_hit_row` (`ttk::spinbox -from 0 -to 255 -textvariable var_hit_row -width 5 -command ...`, wired via `_wire_field(..., 0, 255, "Hit row", false)`, tip `"atck"`).
  - Row 2: `lbl_hit` (`-textvariable var_atck -style Info.TLabel -wraplength 220 -justify left`, `<Configure>` wraplength, tip `"atck"`).
  - Row 3: `chk_sync` (`ttk::checkbutton -text "Sync Action <-> Hit Data" -variable var_sync_action_hit -command ...`, tip `"sync_toggle"`).
  - Row 4: button frame `btns` with `"Discard Action"` (`btn_discard_action`, tip `"discard_action"`) and `"+ New Attack"`.
  - `_on_hit_row_spin` (`L1308-1322`): skips if `refreshing_hit_row || !char_data`; parses `var_hit_row` base 0; selects `row` if `0 <= row < hit_data.n`, else sets status `"Hit row <row>: this character has rows 0 to <n-1>."` and resets `var_hit_row`.
- **Tree population & selection (`L2024-2103`):**
  - `_populate_move_tree`: builds `em_by_key` (`editor_key(em)` -> `EdMove *`) and `cat_by_key` (`"<key>@<form>"` -> `McMove *`); constructs `(specs, nspecs, throw_kinds, chains)` from `move_catalog_src_load`, `move_catalog_src_parse_defs`, `frame_data_extract_extra_throws`, `throw_states_extract_throw_specs`, `frame_data_extract_command_normals`, `throw_states_extract_chain_states`, `editor_data_sg_move`; calls `state_groups_build_move_tree`; hands `SgTree *` to `move_tree_view_set_tree` (keeping `app->sg_tree` alive until next populate/free, calling `move_tree_view_set_tree(app->move_tree, NULL)` before freeing old `sg_tree`!).
  - `_adopt_entry`, `_on_tree_pick`, `_sync_tree_highlight`: handle `entry` (`em` or `mv`) and `item` (`NULL`, `"anim"`, `"ver"`, `"hit"`).
- **Remembered state integration in `app_shell.c`:**
  - `tree_search`: `app_state_snapshot` reads live `tkc_var_get(tk, move_tree_view_var_search(app->move_tree))`; `app_restore_state` calls `move_tree_view_set_search` when present.
  - `sashes`: `app_state_snapshot` reads `_move_top sashpos 0` (`"tree"`), `_move_top sashpos 1` (`"inspector"`), `_move_vp sashpos 0` (`"dock"`) when `> 0`; `app_restore_state` populates `saved_sashes` and calls `_apply_saved_sashes`.
  - `inspector` and `folded` stay in `state_kept` until Stage 4.

---

## 6. `app_keys`: `app.py` L632–820 and Shell Menu/Toolbar Wiring

- **`_key_actions` (`L632-671`):** Populates `app->key_handlers` (`StrMap`) for every `KEYMAP_KEYS[i].id` (`KEYMAP_N_KEYS` total) plus handler registration so `test_every_key_has_a_handler_a_binding_and_a_menu_entry` passes cleanly. Stage 1–3 handlers run live (`undo`, `redo`, `redo_alt`, `reload`, `find`, `goto`, `pane_next`, `pane_prev`, `state_prev`, `state_next`, `help`, `tree_pick`, `tree_fold`, `tree_unfold`, `ws_1`..`ws_5`). Stage 4–6 handlers dispatch through the corresponding stub function (`"Not built yet"` / no-op until that stage lands).
- **`_CLASS_OVERRIDES` (`L676-682`):** `"find"`, `"goto"`, `"rebuild"` override `Entry`, `TEntry`, `Spinbox`, `TSpinbox`, `TCombobox`, `Text`; `"insp_next"`, `"insp_prev"` override `Text`, `TNotebook`.
- **`_bind_shortcuts` (`L684-725`):**
  - Scoped `"tree"` -> binds with `add=true` on `move_tree_view_view(app->move_tree)`.
  - Scoped `"canvas"` -> binds with `add=true` on `app->canvas` once Stage 4 builds it (in Stage 3, bind on `app->canvas` when non-NULL or `_pane_centre` for `press_key` testing / replace cleanly in Stage 4).
  - Unscoped -> `tkc_bind(tk, "all", seq, false, ...)` + `tkc_bind(tk, cls, seq, false, ...)` for each `_CLASS_OVERRIDES` class! Wait: compare `app.py:697`: `self.root.bind_all(seq, handler)` (`bind all <seq> ...`).
  - `TCombobox` `<Up>` / `<Down>`: `_step_combobox` checks `ttk::combobox::PopdownWindow <w>` and `winfo ismapped <popdown>` (returns `false` / allows default navigation if mapped), else reads `cget -values`, steps `current` clamped to `[0, n-1]`, generates `<<ComboboxSelected>>`, returns `true` (`"break"`).
- **`_on_key_event` (`L734-750`) & `press_key` (`L752-767`):**
  - `_on_key_event`: checks `keymap_applies(key, widget_class(ev->widget))`; blocks `Control` (`ev->state & 0x4`) from triggering plain `"canvas"`/`"tree"` keys without `"Control"` in `key->seqs`; sets `key_ctx_keysym` & `key_ctx_state`, invokes handler, clears `key_ctx`, returns `true` (`TCL_BREAK`).
  - `app_press_key(App *app, const char *spec, const char *widget, unsigned state)`: matches `KEYMAP_KEYS` (handling `spec`, `<spec>`, `<Key-spec>`), computes Shift/Control bits from sequence modifiers `| state`, builds synthetic `TkcEvent` (with `widget ? widget : app->canvas` / fallback), runs `_on_key_event`.
- **Pane cycling & state stepping (`L769-820`):**
  - `_panes`: `[("tree", _pane_tree, move_tree->view), ("canvas", _pane_centre, canvas), ("inspector", _pane_inspector, insp), ("timeline", _pane_dock, timeline)]` (Stage 3 uses `_pane_centre`, `_pane_inspector`, `_pane_dock` safely when child canvas/insp/timeline is NULL).
  - `_cycle_pane`: switches to `ws_move` and focuses `move_tree->view` if another workspace was active; else advances `(_current_pane() + delta) % 4` and sets status `"Focus: <name> pane."`. Note `focus` in C checks ancestors up to `.`.
  - `_step_state`: collects refs from `current_move->states_for(vkey, air, vc=true)` (falling back to `current_move->states`), else `current_editor_move->states`, else `filtered_actions`; steps `delta` clamped to ends; jumps if changed.
- **Shell wiring transitions in Task 3.7 (`app_shell.c`):**
  - Wired live in menus: `reload`, `undo`, `redo`, `redo_alt`, `find`, `goto`, `discard`, `pane_next`, `pane_prev`, `tree_pick`, `tree_fold`, `tree_unfold`, `state_prev`, `state_next`.
  - Wired live in toolbar: `cb_char` (`_on_char_selected`), `cb_pal` (`_on_palette_selected`), `cb_form` (`_on_form_selected`), `btn_undo` (`app_undo`), `btn_redo` (`app_redo`).
  - Keep `"Not built yet: <label>."` until Stages 4–6: `save`, `backups`, `git`, `test_game`, `rebuild`, `measure`, `dup_frame`, `del_frame`, `insp_next`, `insp_prev`, `play`, `frame_*`, `zoom_*`, `center`, `box_*`, `layer_*`, `btn_save`, `btn_test_game`.
  - Existing `test_shell.c` note: Stage 2 test `test_find_and_go_to_still_say_not_built_yet` (`test_shell.c:1244-1260`) and the `Not built yet` list in `test_every_later_command_says_so` must be updated in Task 3.7 because Find, Go to, Move tree, Reload, Undo/Redo, Palette, and Form now execute real handlers instead of `not_built`; `test_what_the_shell_cannot_apply_is_kept` moves `tree_search` & `sashes` verification to active restore/snapshot checks while leaving `inspector` & `folded` in `state_kept`.

---

## 7. Python Test Cases Mapped to Stage 3

| Python file & test case | Stage | C suite / notes |
|---|---|---|
| `test_layout_shell.py`: `test_five_workspaces`, `test_menus_hold_the_toolbar_commands`, `test_theme_switches_both_ways` (canvas/timeline parts wait for Stage 4) | 1 / 3 / 4 | Shell cases already in `test_shell.c` |
| `test_layout_shell.py`: `test_picking_a_tree_item_selects_that_state`, `test_tree_search_narrows` | **3** | `test_app_tree.c` (real char tree integration) |
| `test_layout_shell.py`: `test_f6_cycles_the_four_panes`, `test_ctrl_z_in_the_traits_box_does_not_run_the_editors_undo`, `test_bracket_keys_step_the_state` | **3** | `test_app_keys.c` (use `_pane_dock`/text widget proxy if `txt_traits` is Stage 5, or `help_text`/local `text` widget for `Text` class check) |
| `test_layout_shell.py`: `test_frame_field_applies_on_focus_loss`, `test_unusable_frame_value_turns_the_field_red`, `test_tab_order_of_each_pane_follows_reading_order`, `test_playback_keys_*` | **3** / 4 | `_wire_field` valid/invalid red state tested in `test_app_fields.c` + `sp_hit_row` in `test_app_tree.c`; full pane tab-order, duration spin & playback keys wait for Stage 4 |
| `test_keyboard2.py`: `KeyTableTests` (lines 68, 79, 95, 103, 110, 118) | **3** | `test_app_keys.c` (full handler + menu + binding coverage via `press_key` & `bind` queries) |
| `test_keyboard2.py`: `NavigationKeyTests` (lines 124, 132, 153, 159, 168, 171, 190, 207, 218, 225, 244; L138 `ctrl_tab` inspector waits for Stage 4) | **3** | `test_app_keys.c` (`test_key_actions.c` already covers isolated widget; `test_app_keys.c` verifies live dispatcher on loaded char) |
| `test_keyboard2.py`: `FrameCommandKeyTests.test_ctrl_r_reloads_the_character`, `test_ctrl_r_asks_before_it_throws_edits_away` | **3** | `test_app_keys.c` / `test_app_nav.c` (using `tkc_set_msg_hook`) |
| `test_keyboard2.py`: `RememberedStateTests` (`tree_search`, `sashes`, `char`, `theme`, `workspace`, `window`) | **3** | `test_shell.c` / `test_app_tree.c` |
| `test_keyboard2.py`: `FrameCommandKeyTests` (`ctrl_d`/`delete`, `ctrl_m`/`b`), `BoxKeyTests`, `CloseTests` (Stage 6) | 4 / 6 | Wait for canvas/dock/save |
| `test_polish14.py`: `test_a_move_with_versions_has_version_rows_that_select_them`, `test_a_hit_row_of_the_tree_selects_that_row`, `test_the_hit_row_box_reaches_a_row_the_tree_does_not_list`, `test_search_matches_version_and_hit_rows` | **3** | `test_app_tree.c` |
| `test_editor.py`: `test_08_strider_moves_sync_undo_discard` (items 1–5; item 6 temp patch waits for Stage 6), `test_09b_redirected_normal_shows_its_chain` (`plain_redirect` map check in Stage 3; `var_cancel_status` wait Stage 4), `test_14`–`test_17`, `test_35`, `test_38`, `test_40`–`test_45` | **3** | `test_app_nav.c` and `test_app_undo.c` (`test_39` canvas `render_sprite` spy and cancel status belong to Stage 4) |
| `test_catalog_forms.py`: `EditorStanceTests` (`_select_catalog_move`, `_set_version`, `_step_state`, `_select_atck_no` on Spider-Man `0x0C`) | **3** | `test_app_nav.c` & `test_app_keys.c` (real char `0x0C` behavioral checks; `_refresh_move_timeline` part waits for Stage 4) |
