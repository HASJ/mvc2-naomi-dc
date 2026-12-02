# Stage 4 inventory: dock in `tools/move_editor/app.py`

Read-only inventory for the C port of the move editor (Stage 4, dock section: the bottom dock with the Animation Player
and Frame Data column, the Move Timeline and Chained States column, and the frame, timing, playback and timeline
methods). Nothing in the repository was changed, no tests were run, and no program was started.

Sources, all read line by line:

- `tools/move_editor/app.py` 1751-1881 (`_build_dock`), 2781-2852 (move timeline, state duration), 2927-3382
  (frame, timing, playback and timeline methods), 5672-5685 (folded groups).
- `tools/move_editor/app.py` 380-525 and 622 (state and variable creation sites), 161-181 (constants), 641-669 (key
  dispatch), 822-910 (`_wire_field`), 2182 (`_push_undo`), 2588 (`_has_attack_hitbox`), 3401-3430 (box helpers, read
  only for the names they are called by).
- `tools/move_editor/tooltip.py` 163-164, 182-213, 325-340, 437-438, 470-486 (FIELD_TOOLTIPS and the text-keyed map).
- `include/pl_data.h:119` and `src/s_pl00.c`, `s_pl03.c`, `s_pl07.c`, `s_pl0a.c`, `s_pl15.c`, `s_pl1e.c`, `s_pl20.c`
  (the engine lines cited in the `_flag1_target_atck` docstring; checked by grep, see method 13).
- Callers and tests grepped across `tools/move_editor/` (`app.py`, `key_actions.py`, `keymap.py`, `test_*.py`).

Bare `app.py:NNN` means `tools/move_editor/app.py`. Line numbers are as read in this stage.

---

## 0. Method index

Method count for this section: **31** (`_build_dock`, 2 move-timeline methods, 26 frame and playback methods, 2 folded-group
methods). The live readout (`app.py` 2716-2780) is not in this count; see open question 1.

| # | Method | Span | Lines |
|---|---|---|---|
| 1 | `_build_dock` | 1751-1881 | 131 |
| 2 | `_refresh_move_timeline` | 2781-2829 | 49 |
| 3 | `_scale_current_state_duration` | 2831-2852 | 22 |
| 4 | `_current_frames` | 2927-2928 | 2 |
| 5 | `_current_frame` | 2930-2938 | 9 |
| 6 | `_frame_dur` | 2940-2941 | 2 |
| 7 | `_compute_timing_summary` | 2943-2958 | 16 |
| 8 | `_current_state_is_effect` | 2960-2969 | 10 |
| 9 | `_current_invuln_spans` | 2971-2980 | 10 |
| 10 | `_sync_frame_to_ui` | 2982-3029 | 48 |
| 11 | `_on_frame_fields_changed` | 3031-3064 | 34 |
| 12 | `_on_spawn_toggled` | 3066-3073 | 8 |
| 13 | `_flag1_target_atck` | 3075-3088 | 14 |
| 14 | `_update_flag1_button` | 3090-3106 | 17 |
| 15 | `_jump_to_flag1_atck` | 3108-3117 | 10 |
| 16 | `_duplicate_current_frame` | 3119-3142 | 24 |
| 17 | `_delete_current_frame` | 3144-3168 | 25 |
| 18 | `_refresh_timeline` | 3170-3214 | 45 |
| 19 | `_on_timeline_click` | 3216-3233 | 18 |
| 20 | `first_frame` | 3235-3241 | 7 |
| 21 | `last_frame` | 3243-3252 | 10 |
| 22 | `prev_frame` | 3254-3263 | 10 |
| 23 | `next_frame` | 3265-3274 | 10 |
| 24 | `prev_tick` | 3276-3291 | 16 |
| 25 | `next_tick` | 3293-3295 | 3 |
| 26 | `_advance_ticks` | 3297-3343 | 47 |
| 27 | `toggle_play` | 3345-3356 | 12 |
| 28 | `stop_play` | 3358-3366 | 9 |
| 29 | `_play_step` | 3368-3382 | 15 |
| 30 | `_on_frame_group_folded` | 5672-5678 | 7 |
| 31 | `set_folded_groups` | 5680-5685 | 6 |

Not counted here: `_get_frame_box`, `_get_slot_raw`, `_set_slot_raw`, `_resolve_box_for_slot` (canvas and boxes
sections), `_redraw_canvas` (3431, canvas section), `_has_attack_hitbox` (2588, `_pick_*` area, not dock), `_on_theme`
(911, canvas section, one of the callers of `_refresh_timeline`), the inner closures `group` and `spin` in `_build_dock`
(not methods), and the live readout methods (open question 1).

---

## 1. Methods

### 1. `_build_dock` (`app.py` 1751-1881)

- **Span:** 1751-1881 (131 lines).
- **Signature:** `def _build_dock(self, parent: ttk.Frame) -> None:`
- **Effect:** Builds the dock: the left column "Animation Player & Frame Data" (transport buttons, speed, status,
  timeline strip, frame-field groups, Duplicate and Delete buttons) and the right column "Move Timeline & Chained
  States" (move timing line, State Speed buttons, live C/M table, recipe line, state buttons row, notes).
- **Callers:** `app.py:1257` (`_build_move_workspace`, 1236-1260).
- **Tk calls (verbatim literals):**
  - LabelFrame `"Animation Player & Frame Data"` (left, `padding=4`, `pack(side="left", fill="both", expand=True)`).
  - LabelFrame `"Move Timeline & Chained States"` (right, `pack(side="left", fill="y", padx=(6, 0))`).
  - Transport row `ctrl`: `ttk.Button` `"|<"` (width 3, `first_frame`), `"< Frame"` (width 7, `prev_frame`),
    `"< Tick"` (width 6, `prev_tick`), `"Play"` (width 7, `toggle_play`, stored as `self.btn_play`), `"Tick >"`
    (width 6, `next_tick`), `"Frame >"` (width 7, `next_frame`), `">|"` (width 3, `last_frame`).
  - `ttk.Checkbutton` `"Loop"` (`variable=self.var_loop`).
  - `ttk.Label` `"Speed:"`. Five buttons with text `f"{sp_val}x"` for 0.1, 0.25, 0.5, 1.0, 2.0 (rendered `"0.1x"`,
    `"0.25x"`, `"0.5x"`, `"1.0x"`, `"2.0x"`), width 4, each setting `var_speed`.
  - `ttk.Spinbox(from_=0.02, to=10.0, increment=0.05, textvariable=self.var_speed, width=5)`.
  - `ttk.Scale(from_=0.05, to=4.0, variable=self.var_speed, orient="horizontal", length=90)`.
  - Status row `stat_row`: `ttk.Label(textvariable=self.var_frame_status, font=("Consolas", 9, "bold"))` (left) and
    `ttk.Label(textvariable=self.var_timing_summary, font=("Consolas", 9))` (right).
  - `tk.Canvas(anim_frame, height=26, bg=c["tl_bg"], highlightthickness=1, highlightbackground=c["tl_edge"],
    highlightcolor=c["focus"], takefocus=True)`, packed `fill="x", pady=(0, 3)`, stored as `self.timeline`.
  - Frame-field area: `WrapFlow(anim_frame)` (stored as `self.frame_flow`), packed `fill="x"`.
  - Group titles, in creation order: `"Timing"`, `"Look"`, `"Boxes"`, `"Sound"`, `"Attack phase"`, `"Signals"`.
  - Spinboxes with label, `from_`, `to`, width (all `command=self._on_frame_fields_changed`):
    `"Duration (ctr):"` -1..255 w4; `"Sprite:"` -1..65535 w6; `"zoom:"` 0..31 w3; `"prio:"` -128..127 w5;
    `"shadow:"` 0..255 w4; `"FrameBox:"` 0..8191 w5; `"se:"` 0..255 w4; `"flag1:"` 0..255 w4; `"prm:"` -128..127 w4;
    `"type:"` -128..127 w4; `"flag2:"` 0..255 w4; `"rival:"` -32768..65535 w6.
  - `ttk.Checkbutton` `"ATK"`, `"ATE"`, `"NG"` (`command=self._on_frame_fields_changed`, `padx=2`).
  - `ttk.Checkbutton` `"spawn 0x80"` (`variable=self.var_fr_spawn`, `command=self._on_spawn_toggled`), stored as
    `self.chk_fr_spawn`.
  - `ttk.Button(textvariable=self.var_flag1_text, command=self._jump_to_flag1_atck, state="disabled")`, stored as
    `self.btn_flag1_jump`, packed `padx=(2, 6)`.
  - `fr_btns` row: `ttk.Button` `"Duplicate Frame"` (`_duplicate_current_frame`) and `"Delete Frame"`
    (`_delete_current_frame`), both `padx=2`.
  - Move panel: `ttk.Label(textvariable=self.var_move_timing, font=("Consolas", 8, "bold"), style="InfoDark.TLabel",
    wraplength=440, justify="left")`.
  - `dur_bar`: `ttk.Label` `"State Speed:"`, then four buttons `"-25%"` (0.75, 0), `"-1F"` (1.0, -1), `"+1F"` (1.0, 1),
    `"+25%"` (1.25, 0), width 5, each calling `_scale_current_state_duration(mult, delta)` through a lambda.
  - `live` row: header labels from `LIVE_COLS` (`"st"`, `"act"`, `"rec"`, `"hit"`, `"blk"`, Consolas 8 bold, anchor
    center); row labels `"[C]"` and `"[M]"` (Consolas 9 bold); 10 `tk.Label(text="-", width=6, font=("Consolas", 9),
    relief="groove", bd=1, bg=c["field_bg"], fg=c["field_fg"])` cells in `self.live_cells`.
  - `ttk.Label(textvariable=self.var_live_props, font=mono, wraplength=260, justify="left")` at grid row 1, col 6;
    `ttk.Label(textvariable=self.var_live_measured, ...)` at row 2, col 6. `mono = ("Consolas", 9)`.
  - `ttk.Label(textvariable=self.var_live_recipe, style="Muted.TLabel", font=("Consolas", 8), wraplength=440,
    justify="left")`, `pack(anchor="w")`.
  - `self.move_states_bar = ttk.Frame(mv_frame)`, packed `fill="x", pady=(2, 0)`.
  - `ttk.Label(textvariable=self.var_move_notes, style="Muted.TLabel", font=("Segoe UI", 8), wraplength=440,
    justify="left")`, `pack(anchor="w", pady=(1, 0))`.
- **Tooltips:** `attach_tooltip` on the timeline (`FIELD_TOOLTIPS["timeline"]`), on each group header
  (`FIELD_TOOLTIPS["frame_group"]`, in `group()`), on `chk_fr_spawn` (`"fr_spawn"`), on `btn_flag1_jump`
  (`"fr_flag1_jump"`, returned as `_tip_flag1_jump`), on each of the four State Speed buttons (the literal text
  "Adjust all non-hold frame durations in the currently selected Action/State."), on the `live` frame
  (`"live_cm"`), and on each of the 10 live cells (`FIELD_TOOLTIPS["live_" + col]` joined with a newline and
  `FIELD_TOOLTIPS["live_row_" + tag.lower()]`). Every other dock widget gets its tip from the text-keyed map
  (`tooltip.py:476-484`, see section 2).
- **Bindings:** `self.timeline.bind("<Button-1>", lambda _e: self.timeline.focus_set())` (1787) and
  `self.timeline.bind("<Button-1>", self._on_timeline_click, add="+")` (1788).
- **Event fields:** none (the timeline lambda ignores `_e`).
- **State read:** `self.theme.c` (keys `tl_bg`, `tl_edge`, `focus`, `field_bg`, `field_fg`), `self._folded_groups`
  (to fold groups at build time), `LIVE_COLS` (`app.py:188`), `self.var_*` (created earlier, see section 2).
- **State written:** `self.btn_play`, `self.timeline`, `self.frame_flow`, `self.frame_groups[title]` (six groups),
  `self.btn_flag1_jump`, `self._tip_flag1_jump`, `self.chk_fr_spawn`, `self.live_cells` (`{"C": {...}, "M": {...}}`,
  keyed by column name), `self._live_default_bg`, `self.move_states_bar`.
- **Calls out:** `WrapFlow` (`col_flow.py:78`, `add`, `request_layout` at 105), `FoldGroup` (`fold_group.py:16`,
  `header`, `body`, `set_folded`, `folded`, `title`), `_wire_field` (`app.py:822`), `attach_tooltip`, `FIELD_TOOLTIPS`,
  and the callbacks `first_frame` (3235), `prev_frame` (3254), `prev_tick` (3276), `toggle_play` (3345),
  `next_tick` (3293), `next_frame` (3265), `last_frame` (3243), `_on_frame_fields_changed` (3031),
  `_on_spawn_toggled` (3066), `_jump_to_flag1_atck` (3108), `_duplicate_current_frame` (3119),
  `_delete_current_frame` (3144), `_on_timeline_click` (3216), `_scale_current_state_duration` (2831),
  `_on_frame_group_folded` (5672, as the `FoldGroup` `on_change`).
- **Logic:** Builds the two columns in order. The inner `group(title, row, col, span)` makes a `FoldGroup`, adds it to
  `fields`, registers it in `self.frame_groups`, attaches the "frame_group" tip, and folds it with `notify=False` when its
  title is in `self._folded_groups`. The `row`, `col` and `span` arguments are never read (open question 2). The inner
  `spin(parent_w, lbl, var, lo, hi, width)` packs a label and a Spinbox, then calls `_wire_field` with
  `lbl.rstrip(":")` as the field name. The last step is `fields.request_layout()`.
- **Number formatting:** speed button labels come from Python float `str()`: `"1.0x"`, not `"1x"`. Spinbox ranges are the
  literals in the Tk calls above. The live cells use `text="-"` until `_refresh_live_readout` fills them.
- **Tests:** `test_layout_shell.py:143` (comment: the player and frame fields on the left, the move timeline on the
  right: two columns). No test reads the label texts or the widget options.

---

### 2. `_refresh_move_timeline` (`app.py` 2781-2829)

- **Span:** 2781-2829 (49 lines).
- **Signature:** `def _refresh_move_timeline(self) -> None:`
- **Effect:** Redraws the move panel: the move timing line, the first three move notes, and one clickable button per
  chained state (up to 14) for the selected move's version. The current state is marked with `▶`.
- **Callers:** `app.py:2178` (`_restore_snapshot`, 2135-2181), `app.py:2279` (`discard_selected_action`, 2222-2286),
  `app.py:2534` (`_on_move_selected`, 2522-2541), `app.py:2558` (`_select_catalog_move`, 2542-2559),
  `app.py:2584` (`_pick_editor_move`, 2560-2587), `app.py:2641` (`_set_version`, 2614-2642), `app.py:2705`
  (`_select_action`, 2678-2715), `app.py:2851` (`_scale_current_state_duration`).
- **Tk calls (verbatim literals):**
  - Empty case: `var_move_timing` set to `"No Move selected (standalone state)."`; `var_move_notes` set to `""`.
  - `ttk.Button(text=f"{prefix}{st.group}:{st.anim:02d} {short}", command=lambda ...)` packed `side="left", padx=1,
    pady=1`. `prefix` is `"▶ "` for the current ref, else `""`.
  - Timing line format: `f"{mv.name} [{self.current_version_key}]: {main_count} main states, {total_f}F anim total{timer_str}"`.
  - Timer bits: `f"{t.func}:{t.line} {t.field_name}={val}F"`, joined by `", "`, prefixed with `" | Code timers: "`.
  - Notes: `" • "` (U+2022) joins the first three notes.
  - `short` is the part of `st.label` after the first `:`, else `f"{st.group}:{st.anim:02d}"`; longer than 22 characters
    it is cut to 21 characters plus `"…"` (U+2026).
- **Bindings:** none. Each button's command is `self._jump_to_state(g, a, sync_hit=self.var_sync_action_hit.get())`.
- **Event fields:** none.
- **State read:** `self.move_states_bar`, `self.current_move`, `self.char_data`, `self.current_version_key`,
  `self.current_editor_move` (via `_ed.move_air`), `self.current_action` (current ref), `self.var_sync_action_hit`,
  `self.char_data.actions`, `self.char_data.sequences`.
- **State written:** `self.var_move_timing` (`app.py:484`, default `"Select a Move to see chained states and code timers."`),
  `self.var_move_notes` (`app.py:485`).
- **Calls out:** `_schedule_live_readout` (`app.py:2716`, first line; the live readout is not in the dock count, open
  question 1), `_frame_dur` (2940), `_jump_to_state` (2437), `attach_tooltip`, `mv.states_for`, `mv.timers`, `mv.notes`.
- **Logic:** Calls `_schedule_live_readout`, destroys the children of `move_states_bar`, then returns early when there is
  no move or no `char_data`. Otherwise it sums `_frame_dur` over each non-effect state's sequence (`main_count` counts the
  same states). `states[:14]` is the cap. The tooltip is `f"{st.label}\nFuncs: {', '.join(st.funcs)}"`.
- **Number formatting:** `{st.anim:02d}` (two-digit decimal, no hex). `{total_f}F` and `{main_count}` plain decimals. Timer
  values print as `{val}F`.
- **Tests:** `test_catalog_forms.py:871` and `:883` (the move panel text through `var_move_timing` and the state buttons).

---

### 3. `_scale_current_state_duration` (`app.py` 2831-2852)

- **Span:** 2831-2852 (22 lines).
- **Signature:** `def _scale_current_state_duration(self, mult: float, delta: int) -> None:`
- **Effect:** The State Speed buttons (-25%, -1F, +1F, +25%) multiply, then add to, the frame durations of the selected
  state; hold frames are left alone. Ctrl+Z undoes it.
- **Callers:** `app.py:1855` (the four State Speed buttons, lambdas in `_build_dock`). No other caller.
- **Tk calls:** none directly. Ends with `self.set_status(...)`.
- **Bindings:** none.
- **Event fields:** none.
- **State read:** `self.current_seq`, `self.char_data`, `frame.ctr`.
- **State written:** the undo stack (through `_push_undo`, `app.py:2182`), `fr.ctr` for each changed frame, `self.dirty_data`
  (only when something changed). Status text via `set_status` (`app.py:5558`).
- **Calls out:** `_current_frames` (4), `_push_undo` (2182), `_sync_frame_to_ui` (10), `_refresh_timeline` (18),
  `_refresh_move_timeline` (2), `set_status` (5558).
- **Logic:** Returns early when there is no sequence or no frames. Calls `_push_undo` once, before the loop. For each frame:
  `c = fr.ctr & 0xFF`; skip when `fr.ctr < 0` or `c == 255` (hold sentinel); else
  `new_c = max(1, min(254, int(round(c * mult)) + delta))`. Frames whose value changes are written back. Nothing is
  written if no frame changed, but `_push_undo` has already run, so a no-op still leaves an undo entry (open question 6).
  The status line is `"Adjusted frame durations for current state (Ctrl+Z to undo)."`.
- **Number formatting:** `int(round(c * mult))`, Python round (banker's rounding on exact halves). The clamp is 1..254.
  The hold value is 255 (`c == 255`, `ctr` stored as -1 in signed view).
- **Tests:** none by name. No test calls the State Speed buttons.

---

### 4. `_current_frames` (`app.py` 2927-2928)

- **Span:** 2927-2928 (2 lines).
- **Signature:** `def _current_frames(self) -> List[CGFrame]:`
- **Effect:** Returns the frames of the selected animation sequence, or an empty list.
- **Callers:** `app.py:2169` (`_restore_snapshot`), `2834` (`_scale_current_state_duration`), `2944`
  (`_compute_timing_summary`), `2976` (`_current_invuln_spans`), `2983` (`_sync_frame_to_ui`), `3147`
  (`_delete_current_frame`), `3172` (`_refresh_timeline`), `3217` (`_on_timeline_click`), `3245` (`last_frame`), `3256`
  (`prev_frame`), `3267` (`next_frame`), `3278` (`prev_tick`), `3298` (`_advance_ticks`), `4283` (`_sync_cancel_to_ui`,
  cancel section), and `_current_frame` (5 below) through the same name.
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.current_seq`.
- **State written:** none.
- **Calls out:** `CGFrame` list method `frames()` (on the sequence object).
- **Logic:** `self.current_seq.frames() if self.current_seq else []`.
- **Number formatting:** none.
- **Tests:** `test_keyboard2.py:272-286`, `test_layout_shell.py:233`, `test_polish14.py:286`, and `test_frame_data.py:37`
  (a mock that replaces it).

---

### 5. `_current_frame` (`app.py` 2930-2938)

- **Span:** 2930-2938 (9 lines).
- **Signature:** `def _current_frame(self) -> Optional[CGFrame]:`
- **Effect:** Returns the selected frame of the selected sequence, clamping `current_frame_idx` into range first.
- **Callers:** `key_actions.py:247`, `265`, `290`, `303`, `343` (box and key actions, boxes section); `app.py:2984`
  (`_sync_frame_to_ui`), `3034` (`_on_frame_fields_changed`), `3109` (`_jump_to_flag1_atck`), `3122`
  (`_duplicate_current_frame`); and the canvas and boxes callers at `app.py:3457`, `3668`, `3688`, `3709`, `3799`, `3839`,
  `3851`, `3872`, `3892`, `3912`, `3936` (canvas and boxes sections).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.current_frame_idx`, the list from `_current_frames`.
- **State written:** `self.current_frame_idx` (clamped to `len(frs) - 1`, then to 0; a write on read).
- **Calls out:** `_current_frames` (4).
- **Logic:** Returns `None` for an empty list. Clamps the index high, then low, and returns the frame. Because it writes the
  index, a stale index is silently corrected on any read.
- **Number formatting:** none.
- **Tests:** `test_editor.py:452-474`, `629`, `1364`; `test_form_round_trip.py` (many); `test_keyboard2.py:346-499`;
  `test_layout_shell.py:188-209`.

---

### 6. `_frame_dur` (`app.py` 2940-2941)

- **Span:** 2940-2941 (2 lines).
- **Signature:** `def _frame_dur(self, fr: CGFrame) -> int:`
- **Effect:** The number of game ticks a frame holds, as `frame_data` computes it.
- **Callers:** `app.py:2801` (`_refresh_move_timeline`), `2990`, `2991`, `2992` (`_sync_frame_to_ui`), `3177`
  (`_refresh_timeline`), `3221` (`_on_timeline_click`), `3286`, `3287`, `3288` (`prev_tick`), `3303`, `3306`, `3315`,
  `3317`, `3332` (`_advance_ticks`).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** the frame (`fr`) only.
- **State written:** none.
- **Calls out:** `frame_duration` (from `frame_data.py`, returns a tuple; `[0]` is the duration).
- **Logic:** `frame_duration(fr)[0]`. The first item of the tuple is the duration; the other items are not read here.
- **Number formatting:** none (returns an int).
- **Tests:** `test_frame_data.py:32` (direct call).

---

### 7. `_compute_timing_summary` (`app.py` 2943-2958)

- **Span:** 2943-2958 (16 lines).
- **Signature:** `def _compute_timing_summary(self) -> None:`
- **Effect:** Fills the Startup / Active / Recovery / Total line for the selected state, or a Non-attack line when the state
  has no startup, with invulnerability appended.
- **Callers:** `app.py:2985` (`_sync_frame_to_ui`). No other caller.
- **Tk calls:** none directly. Sets `var_timing_summary`.
- **Event fields:** none.
- **State read:** `self._current_frames()`, `self.char_data.frame_boxes`, `self._current_invuln_spans()`.
- **State written:** `self.var_timing_summary` (`app.py:505`, default `"Startup: - | Active: - | Recovery: - | Total: -"`).
- **Calls out:** `compute_sequence_timing(frs, boxes, count_atk_flag=False)`, `invuln_label` (from `frame_data.py`),
  `_current_invuln_spans` (9).
- **Logic:** No frames gives `"No frames"`. Otherwise computes timing with the ATK flag ignored. When `t.startup` is not
  None: `act_str` is `f"{t.active}F ({t.active_hits}F hit)"` if `t.active_gaps > 0`, else `f"{t.active}F"`; the line is
  `Startup | Active | Recovery | Total` plus `inv_txt`. Otherwise it is `"Non-attack / Neutral | Frames: {n} | Total: {t.total}F"`.
- **Number formatting:** `F` suffix on every tick count. `inv_txt` is `f" | {inv}"` when `invuln_label` returns text.
- **Tests:** no test calls it by name. Covered through `_sync_frame_to_ui` (`test_editor.py:443`).

---

### 8. `_current_state_is_effect` (`app.py` 2960-2969)

- **Span:** 2960-2969 (10 lines).
- **Signature:** `def _current_state_is_effect(self) -> bool:`
- **Effect:** Tells whether the selected state is played by a projectile or effect object rather than by the fighter. The
  timeline hides the invulnerability bar for effect states.
- **Callers:** `app.py:2978` (`_current_invuln_spans`), `3179` (`_refresh_timeline`).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.current_action` (`group`, `anim_idx`), `self.current_move.states` (each state's `ref` and `effect`).
- **State written:** none.
- **Calls out:** none.
- **Logic:** `False` when there is no action. When a move is selected, returns the `effect` flag of the state whose `ref`
  equals `(act.group, act.anim_idx)`, if one matches. Otherwise returns `act.group == 23` (the code comment names it
  `Char_Effect`). Note that the loop returns on the first match, and falls through to the group test when none matches.
- **Number formatting:** group id `23` (decimal literal).
- **Tests:** no direct test.

---

### 9. `_current_invuln_spans` (`app.py` 2971-2980)

- **Span:** 2971-2980 (10 lines).
- **Signature:** `def _current_invuln_spans(self) -> List[Tuple[int, int]]:`
- **Effect:** Lists the 1-based inclusive tick spans of the selected state that have no hurtbox (invulnerable). Effect
  states return nothing.
- **Callers:** `app.py:2950` (`_compute_timing_summary`), `2978` (inside `_current_invuln_spans`'s own guard, see Logic).
  Test `test_editor.py:426` asserts the result `(1, 13)`.
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self._current_frames()`, `self.current_action`, `self.char_data`, `self._current_state_is_effect()`.
- **State written:** none.
- **Calls out:** `invuln_spans(pl_data_from_char(self.char_data), [(act.group, act.anim_idx, False)])` (from `frame_data.py`).
- **Logic:** Returns `[]` when there are no frames, no action, no `char_data`, or the state is an effect. Otherwise calls
  `invuln_spans` on the pl-data built from the character with the one state.
- **Number formatting:** spans are 1-based inclusive tick numbers (`(1, 13)` in the test).
- **Tests:** `test_editor.py:426` (asserts `(1, 13)`).

---

### 10. `_sync_frame_to_ui` (`app.py` 2982-3029)

- **Span:** 2982-3029 (48 lines).
- **Signature:** `def _sync_frame_to_ui(self) -> None:`
- **Effect:** Loads the selected frame into every frame field and the status line, updates the flag1 button, and picks a
  hitbox slot to show, without firing the field change handlers.
- **Callers:** `app.py:2175` (`_restore_snapshot`), `2276` (`discard_selected_action`), `2703` (`_select_action`), `2849`
  (`_scale_current_state_duration`), `3062` (`_on_frame_fields_changed`), `3139` (`_duplicate_current_frame`), `3165`
  (`_delete_current_frame`), `3229` (`_on_timeline_click`), `3239` (`first_frame`), `3250` (`last_frame`), `3261`
  (`prev_frame`), `3272` (`next_frame`), `3289` (`prev_tick`), `3340` (`_advance_ticks`); boxes section callers at `3846`,
  `3866`, `3884`, `3905`, `3925`. Tests: see below.
- **Tk calls:** none directly. Calls `.set()` on the `var_fr_*` set, `var_frame_status`, `var_hb_slot`.
- **Event fields:** none.
- **State read:** `self._current_frames()`, `self._current_frame()`, `self._frame_dur()`, `self.current_frame_idx`,
  `self.current_tick_in_frame`, `self.selected_box_slot`, `self.char_data` (through `_get_frame_box`).
- **State written:** `self.var_frame_status`, every `var_fr_*` below, `self.var_hb_slot` (`app.py:528` area),
  `self.selected_box_slot` (`app.py:420`, may change, see Logic), `self._suppress_callbacks` (`app.py:622`, set True
  then False in `try`/`finally`).
- **Calls out:** `_compute_timing_summary` (7), `_current_frames` (4), `_current_frame` (5), `_frame_dur` (6),
  `_update_flag1_button` (14), `_get_frame_box` (`app.py:3401`), `_get_slot_raw` (`app.py:3406`), `BOX_MASK`,
  `BOX_SLOT_ORDER` (`app.py:161`), `_sync_hitbox_fields_to_ui` (boxes section).
- **Logic:**
  1. Builds the status text. `total_ticks` is the sum of `_frame_dur` over all frames; `tick_pos` is the sum of the durations
     before the current frame plus `current_tick_in_frame + 1` when the frame has a duration. The `(HOLD)` note is added when
     `(fr.ctr & 0xFF) == 255`.
  2. Under `_suppress_callbacks`, sets each field from the frame. Signed views: `ctr`, `prio`, `prm` and `ftype` use
     `x if x < 128 else x - 256`. `var_fr_atk` is `bool(fr.atck & ATK)`, same for `ATE` and `CG_ATCK_NG`.
     `var_fr_spawn` is `bool(fr.ftype & FRAME_TYPE_SPAWN)`. `var_fr_spr`, `var_fr_box`, `var_fr_flag1`, `var_fr_se`,
     `var_fr_zoom`, `var_fr_shadow`, `var_fr_flag2`, `var_fr_rival` are set raw (unsigned).
  3. Calls `_update_flag1_button(fr)`.
  4. If `selected_box_slot` is not `push_box` and that slot's raw value has no `BOX_MASK` bits, switches to the first slot in
     `BOX_SLOT_ORDER[:-1]` that does. Then sets `var_hb_slot` and calls `_sync_hitbox_fields_to_ui`.
  The comment above step 2 (`app.py:2998`) describes multi-hit atck_no switching that the code does not do (open question 3).
- **Number formatting:** status is `f"Step {i+1}/{n} (step tick {t}/{dur}{hold_note}) | Total {tick_pos}/{total_ticks}F"`.
  The step tick shows 0 when the frame has no duration. Signed views as above.
- **Tests:** `test_editor.py:443`; `test_form_round_trip.py:108`, `135`, `149`; `test_polish14.py:284`, `288`, `303`;
  `test_frame_data.py:41` (mock).

---

### 11. `_on_frame_fields_changed` (`app.py` 3031-3064)

- **Span:** 3031-3064 (34 lines).
- **Signature:** `def _on_frame_fields_changed(self) -> None:`
- **Effect:** Writes the frame-field values back into the selected frame (undoable), extends the FrameBox table if needed,
  then redraws the status, timeline and canvas.
- **Callers:** `app.py:1807` (spinbox `command`, in `_build_dock`'s `spin`), `1809` (`_wire_field` apply, same), `1822`,
  `1823`, `1824` (ATK, ATE, NG `command`), `3073` (`_on_spawn_toggled`).
- **Tk calls:** none directly (Tk commands only, see callers).
- **Bindings:** `_wire_field` (`app.py:822`) sets Enter and focus-out to apply, Escape to revert, Shift+Up/Down to step by 10,
  and marks an invalid value red. These are set in `_build_dock` (see method 1).
- **Event fields:** none (no event argument).
- **State read:** `self._suppress_callbacks`, `self._current_frame()`, every `var_fr_*`, `self.char_data.frame_boxes`.
- **State written:** `fr.ctr`, `fr.spr`, `fr.box`, `fr.atck`, `fr.flag1`, `fr.se`, `fr.zoom`, `fr.prio`, `fr.shadow`,
  `fr.prm`, `fr.ftype`, `fr.flag2`, `fr.rival` (all on the frame), `self.char_data.frame_boxes` (appended with `FrameBox()`
  until `fr.box` exists), `self.dirty_data`. Also the undo stack (`_push_undo`).
- **Calls out:** `_push_undo` (2182), `_current_frame` (5), `merge_bits` (`field_bits.py:8`), `_sync_frame_to_ui` (10),
  `_refresh_timeline` (18), `_redraw_canvas` (3431, canvas section).
- **Logic:**
  1. Returns when `_suppress_callbacks` is set, or when there is no frame.
  2. `_push_undo()`, then writes the fields. `fr.ctr = int(...) & 0xFF`. `fr.spr = int(...)` (no mask). `fr.box = max(0, int(...))`.
  3. `atck` is built from the three checkbuttons (`ATK`, `ATE`, `CG_ATCK_NG`). `fr.atck = merge_bits(fr.atck, atck, 0xE0)`, so
     only the bits in `0xE0` are replaced and the other bits are kept.
  4. The other fields are written with `& 0xFF`, except `fr.rival`, which uses `& 0xFFFF`.
  5. Sets `dirty_data`, then calls `_sync_frame_to_ui`, `_refresh_timeline` and `_redraw_canvas`.
- **Number formatting:** masks `0xFF` (bytes), `0xFFFF` (rival), `0xE0` (attack bits). `fr.spr` has no mask although the
  tooltip for `fr_spr` says the sprite number is the low 15 bits (open question 5).
- **Tests:** `test_editor.py:484`, `631`, `1117`; `test_form_round_trip.py:109`, `139`, `150`.

---

### 12. `_on_spawn_toggled` (`app.py` 3066-3073)

- **Span:** 3066-3073 (8 lines).
- **Signature:** `def _on_spawn_toggled(self) -> None:`
- **Effect:** The "spawn 0x80" checkbox sets or clears bit 0x80 of the frame's type byte.
- **Callers:** `app.py:1833` (the checkbutton `command`). Test `test_editor.py:473`.
- **Tk calls:** none directly.
- **Event fields:** none.
- **State read:** `self._suppress_callbacks`, `self.var_fr_type`, `self.var_fr_spawn`.
- **State written:** `self.var_fr_type` (signed view). Then `_on_frame_fields_changed` writes the frame.
- **Calls out:** `_on_frame_fields_changed` (11). `FRAME_TYPE_SPAWN` (`app.py:181`, `0x80`).
- **Logic:** Returns when `_suppress_callbacks` is set. `cur = int(var) & 0xFF`; new value is `cur | 0x80` when checked,
  else `cur & ~0x80 & 0xFF`. Stores the signed view and calls `_on_frame_fields_changed`.
- **Number formatting:** signed view `new if new < 128 else new - 256`. Mask `0xFF`.
- **Tests:** `test_editor.py:473`.

---

### 13. `_flag1_target_atck` (`app.py` 3075-3088)

- **Span:** 3075-3088 (14 lines).
- **Signature:** `def _flag1_target_atck(self, fr: CGFrame) -> Optional[int]:`
- **Effect:** Returns the Hit Data number a frame's flag1 selects, or `None` when flag1 is 0, out of range, or names an empty
  entry.
- **Callers:** `app.py:3093` (`_update_flag1_button`), `3112` (`_jump_to_flag1_atck`).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.char_data.hit_data` (list), `fr.flag1`.
- **State written:** none.
- **Calls out:** `HitData.is_empty()` (on each hit-data entry).
- **Logic:** `None` when there is no `char_data` or `fr.flag1` is 0. Otherwise `n = fr.flag1`, returned when
  `0 < n < len(hit_data)` and `not hit_data[n].is_empty()`. Index 0 is never selected.
- **Number formatting:** none (the value is a decimal index).
- **Docstring check (verified this stage):** the sources it cites are in the repo.
  - Direct `pl_w->atck_no = pl_w->cg_flag1`: `src/s_pl0a.c:699`, `src/s_pl1e.c:1168`, `src/s_pl00.c:2023`.
  - Offset forms: `src/s_pl03.c:2261` (`+ 49`), `src/s_pl15.c:1132` (`+ 0x33`), `src/s_pl20.c:1919` (`+ 73`),
    `src/s_pl07.c:1511` (`(atck_level << 1) + cg_flag1 + 75`). All match the docstring.
  - Not matching: the docstring cites `s_pl00.c:1630` for the direct form. Lines 1627-1629 use a local `no`, and the direct
    assignment is at 2023 (open question 4).
  - `include/pl_data.h:119` declares `cg_flag1` as `"set by the animation"`. The claim that the engine copies flag1 into
    cg_flag1 when the frame starts is not stated there, so it is still unverified.
- **Tests:** no direct test.

---

### 14. `_update_flag1_button` (`app.py` 3090-3106)

- **Span:** 3090-3106 (17 lines).
- **Signature:** `def _update_flag1_button(self, fr: CGFrame) -> None:`
- **Effect:** Labels and enables the "flag1 → atck" button for the frame. It shows the Hit Data number, and `(?)` when that
  number is not among the selected move's hits.
- **Callers:** `app.py:3019` (`_sync_frame_to_ui`).
- **Tk calls:** `self.btn_flag1_jump.configure(state="disabled")` / `state="normal"`. Sets `var_flag1_text`. Tip via
  `self._tip_flag1_jump.set_text(...)`.
- **Event fields:** none.
- **State read:** `self.current_move.hits` (each `h.atck_no`), `self.char_data`.
- **State written:** `self.var_flag1_text` (`app.py:522`, default `"flag1 → atck"`).
- **Calls out:** `_flag1_target_atck` (13). `FIELD_TOOLTIPS["fr_flag1_jump"]` (`tooltip.py:211`).
- **Logic:** Returns when the button does not exist yet (`hasattr`). No target gives text `"flag1 → atck"`, disabled, with the
  base tip. A target gives `f"flag1 → atck 0x{n:02X}"`, plus `" (?)"` when `known` (the move's `atck_no` set) is non-empty and
  `n` is not in it. The tip gets this sentence appended when not listed: "This atck_no is not listed for the selected move:
  its code may add a base offset, so check before editing."
- **Number formatting:** `0x{n:02X}` (two-digit uppercase hex). The arrow is U+2192.
- **Tests:** no direct test.

---

### 15. `_jump_to_flag1_atck` (`app.py` 3108-3117)

- **Span:** 3108-3117 (10 lines).
- **Signature:** `def _jump_to_flag1_atck(self) -> None:`
- **Effect:** Selects the Hit Data entry the frame's flag1 names, without leaving the state being edited.
- **Callers:** `app.py:1826` (button `command`). No direct test.
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self._current_frame()`.
- **State written:** the Hit Data selection (through `_select_atck_no`), status line via `set_status`.
- **Calls out:** `_flag1_target_atck` (13), `_select_atck_no(n, from_sync=True)` (`app.py:2874`, cancel-adjacent hit-data
  section), `set_status` (5558).
- **Logic:** Returns when there is no frame or no target. `from_sync=True` only selects the Hit Data entry; the comment
  says it does not jump away from the state being edited. Status: `f"Selected Hit Data 0x{n:02X} ({n}) named by this frame's flag1."`.
- **Number formatting:** `0x{n:02X}` and the decimal `({n})`.
- **Tests:** no direct test.

---

### 16. `_duplicate_current_frame` (`app.py` 3119-3142)

- **Span:** 3119-3142 (24 lines).
- **Signature:** `def _duplicate_current_frame(self) -> None:`
- **Effect:** Inserts a copy of the selected frame directly before it, and moves the selection to the copy.
- **Callers:** `app.py:651` (key dispatch `"dup_frame"`), `980` (menu), `1842` (button `command`). The keyboard path is in
  `test_keyboard2.py:268-281`.
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.current_seq.items`, `self.current_frame_idx`.
- **State written:** `self.current_seq.items` (one `CGFrame` clone inserted), `self.current_frame_idx` (incremented),
  `self.dirty_data`, the undo stack (`_push_undo`).
- **Calls out:** `_push_undo` (2182), `_current_frame` (5), `CGFrame.clone()`, `_sync_frame_to_ui` (10), `_refresh_timeline`
  (18), `_redraw_canvas` (3431).
- **Logic:** Returns when there is no sequence or frame. Calls `_push_undo`. Walks `items`, counting `CGFrame` items, to find
  the `current_frame_idx`-th frame. The clone gets its END flag cleared (`dup.end & 0x80`), is inserted at that item's position,
  and the index is increased by one. The comment above the clone says "Clear END_OF_DATA on earlier frame if inserting
  before last" but the code clears the bit on the clone, not on the earlier frame (open question 4).
- **Number formatting:** END flag `0x80`.
- **Tests:** keyboard path `test_keyboard2.py:268-281`. No test calls it by name.

---

### 17. `_delete_current_frame` (`app.py` 3144-3168)

- **Span:** 3144-3168 (25 lines).
- **Signature:** `def _delete_current_frame(self) -> None:`
- **Effect:** Removes the selected frame. A sequence must keep one frame; deleting the last END-flagged frame moves the END
  flag to the new last frame.
- **Callers:** `app.py:652` (key dispatch `"del_frame"`), `981` (menu), `1843` (button `command`). Test
  `test_keyboard2.py:268-290` (Ctrl+Delete).
- **Tk calls:** `messagebox.showinfo("Delete Frame", "Cannot delete the only frame in a sequence.")` when only one frame remains.
- **Event fields:** none.
- **State read:** `self.current_seq.items`, `self.current_frame_idx`, `it.end` (END flag of the removed frame).
- **State written:** `self.current_seq.items` (one item removed), END flag `0x80` on the new last frame (when the removed
  frame had it), `self.current_frame_idx` (clamped with `min`), `self.current_tick_in_frame` (set to 0), `self.dirty_data`,
  the undo stack.
- **Calls out:** `_current_frames` (4), `_push_undo` (2182), `CGFrame` list method `frames()`, `_sync_frame_to_ui` (10),
  `_refresh_timeline` (18), `_redraw_canvas` (3431).
- **Logic:** Returns when there is no sequence. Shows the message when `len(frs) <= 1`, without touching the undo stack.
  Otherwise calls `_push_undo`, walks `items` to the selected frame, removes it, recomputes `rem`, and returns after the
  first match.
- **Number formatting:** END flag `0x80`.
- **Tests:** `test_keyboard2.py:268-290` (keyboard path only).

---

### 18. `_refresh_timeline` (`app.py` 3170-3214)

- **Span:** 3170-3214 (45 lines).
- **Signature:** `def _refresh_timeline(self) -> None:`
- **Effect:** Redraws the timeline strip: one cell per frame sized by its duration, coloured by attack state, with the
  duration number, an invulnerability bar, a throw bar, and a spawn diamond.
- **Callers:** `app.py:929` (`_on_theme`, canvas section), `2177` (`_restore_snapshot`), `2278` (`discard_selected_action`),
  `2704` (`_select_action`), `2850` (`_scale_current_state_duration`), `3063` (`_on_frame_fields_changed`), `3140`
  (`_duplicate_current_frame`), `3166` (`_delete_current_frame`), `3230` (`_on_timeline_click`), `3240` (`first_frame`),
  `3251` (`last_frame`), `3262` (`prev_frame`), `3273` (`next_frame`), `3290` (`prev_tick`), `3341` (`_advance_ticks`);
  boxes section callers at `3867`, `3885`, `3906`.
- **Tk calls:** `self.timeline.delete("all")`, `create_rectangle(...)` (cells, invuln bar, throw bar), `create_text(...)`
  (duration, Consolas 8), `create_polygon(...)` (spawn diamond). Tags `"invuln_bar"`, `"throw_bar"`, `"spawn_marker"`.
- **Event fields:** none.
- **State read:** `self._current_frames()`, `self._frame_dur`, `self.timeline.winfo_width()` / `winfo_height()` (default
  600 and 26), `self.theme.c` (keys `tl_hit`, `tl_ate`, `tl_ng`, `tl_atk`, `tl_idle`, `tl_cur`, `tl_marker_edge`,
  `tl_text`, `tl_invuln`, `tl_throw`, `tl_spawn`), `self.current_frame_idx`, `self._current_state_is_effect()`,
  `_get_frame_box` (`app.py:3401`), `_has_attack_hitbox` (`app.py:2588`), `_body_free` (`frame_data.py:907`).
- **State written:** none (drawing only, on the canvas).
- **Calls out:** `_frame_dur` (6), `_current_frames` (4), `_current_state_is_effect` (8), `_body_free`, `_has_attack_hitbox`,
  `_get_frame_box`, `BOX_MASK`, `FRAME_TYPE_SPAWN`, `ATK`, `ATE`, `CG_ATCK_NG` (`constants.py:244-246`).
- **Logic:** Width is `max(200, winfo_width() or 600)`, height `max(18, winfo_height() or 26)`. Durations are summed to
  `total` (min 1). Each frame with `dur` gets a cell of width `(dur / total) * w`.
  - Colour, first match: `tl_hit` when the FrameBox has an attack hitbox and not ATE; `tl_ate` when ATE; `tl_ng` when NG; `tl_atk`
    when ATK; else `tl_idle`.
  - Outline `tl_cur` (width 2) for the current frame, else `tl_marker_edge` (width 1).
  - Duration text when the cell is 16 px or wider.
  - Cyan invulnerability bar (`tl_invuln`, rows 2-6) when not an effect state and `_body_free(fb)` is true.
  - Purple throw bar (`tl_throw`, rows h-6 to h-2) when `fb.atck_box2 & 0x8000` and `fb.atck_box2 & BOX_MASK` are both set.
  - Yellow diamond (`tl_spawn`, centred at y 10, radius 4) when `fr.ftype & 0x80`.
- **Number formatting:** duration text `f"{dur}"`. Masks `0x8000` and `BOX_MASK` (`0x1FFF`, `constants.py:202`).
- **Tests:** `test_editor.py:427`, `444`, `479`; `test_frame_data.py:41` (mock).

---

### 19. `_on_timeline_click` (`app.py` 3216-3233)

- **Span:** 3216-3233 (18 lines).
- **Signature:** `def _on_timeline_click(self, event) -> None:`
- **Effect:** A click on the timeline selects the frame and tick under the pointer.
- **Callers:** bound at `app.py:1788` (`<Button-1>`, `add="+"`). No direct test.
- **Tk calls:** none.
- **Bindings:** `self.timeline.bind("<Button-1>", self._on_timeline_click, add="+")` (1788).
- **Event fields:** `event.x` (x position in the canvas).
- **State read:** `self._current_frames()`, `self._frame_dur`, `self.timeline.winfo_width()` (minimum 1).
- **State written:** `self.current_frame_idx`, `self.current_tick_in_frame`.
- **Calls out:** `_frame_dur` (6), `_sync_frame_to_ui` (10), `_refresh_timeline` (18), `_redraw_canvas` (3431).
- **Logic:** `target_tick = (event.x / w) * total`. It walks the durations, and selects the first frame with a duration where
  `target_tick < acc + dur`, or the last frame with a duration when none is after the click. The tick inside is
  `max(0, min(dur - 1, int(target_tick - acc)))`. Frames with zero duration are skipped.
- **Number formatting:** `int(...)` truncation, then clamp.
- **Tests:** no direct test.

---

### 20. `first_frame` (`app.py` 3235-3241)

- **Span:** 3235-3241 (7 lines).
- **Signature:** `def first_frame(self) -> None:`
- **Effect:** Goes to the first frame, tick 0, and stops playback.
- **Callers:** `app.py:644` (key dispatch `"first_frame"`), `1020` (palette), `1760` (button `"|<"`). Keyboard test
  `test_layout_shell.py:228-246` (Home).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** none.
- **State written:** `self.current_frame_idx = 0`, `self.current_tick_in_frame = 0`.
- **Calls out:** `stop_play` (28), `_sync_frame_to_ui` (10), `_refresh_timeline` (18), `_redraw_canvas` (3431).
- **Logic:** `stop_play`, then reset, then redraw.
- **Number formatting:** none.
- **Tests:** `test_layout_shell.py:228-246`.

---

### 21. `last_frame` (`app.py` 3243-3252)

- **Span:** 3243-3252 (10 lines).
- **Signature:** `def last_frame(self) -> None:`
- **Effect:** Goes to the last frame, tick 0, and stops playback.
- **Callers:** `app.py:645` (key dispatch), `1021` (palette), `1767` (button `">|"`). Keyboard test `test_layout_shell.py:228-246` (End).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self._current_frames()`.
- **State written:** `self.current_frame_idx = len(frs) - 1`, `self.current_tick_in_frame = 0`.
- **Calls out:** `stop_play` (28), `_current_frames` (4), `_sync_frame_to_ui` (10), `_refresh_timeline` (18), `_redraw_canvas` (3431).
- **Logic:** Stops playback first, then returns without change when there are no frames.
- **Number formatting:** none.
- **Tests:** `test_layout_shell.py:228-246`.

---

### 22. `prev_frame` (`app.py` 3254-3263)

- **Span:** 3254-3263 (10 lines).
- **Signature:** `def prev_frame(self) -> None:`
- **Effect:** Goes to the previous frame (wrapping to the last), tick 0, and stops playback.
- **Callers:** `app.py:642` (key dispatch), `1018` (palette), `1761` (button `"< Frame"`). Tests: `test_editor.py:235`;
  `test_layout_shell.py:228-246` (comma).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self._current_frames()`, `self.current_frame_idx`.
- **State written:** `self.current_frame_idx`, `self.current_tick_in_frame = 0`.
- **Calls out:** `stop_play` (28), `_sync_frame_to_ui` (10), `_refresh_timeline` (18), `_redraw_canvas` (3431).
- **Logic:** `(idx - 1) % len(frs)`. Stops playback first.
- **Number formatting:** modulo wrap.
- **Tests:** `test_editor.py:235`; `test_layout_shell.py:228-246`.

---

### 23. `next_frame` (`app.py` 3265-3274)

- **Span:** 3265-3274 (10 lines).
- **Signature:** `def next_frame(self) -> None:`
- **Effect:** Goes to the next frame (wrapping to the first), tick 0, and stops playback.
- **Callers:** `app.py:643` (key dispatch), `1019` (palette), `1766` (button `"Frame >"`). Tests: `test_editor.py:234`;
  `test_layout_shell.py:228-246` (period).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self._current_frames()`, `self.current_frame_idx`.
- **State written:** `self.current_frame_idx`, `self.current_tick_in_frame = 0`.
- **Calls out:** `stop_play` (28), `_sync_frame_to_ui` (10), `_refresh_timeline` (18), `_redraw_canvas` (3431).
- **Logic:** `(idx + 1) % len(frs)`. Stops playback first.
- **Number formatting:** modulo wrap.
- **Tests:** `test_editor.py:234`; `test_layout_shell.py:228-246`.

---

### 24. `prev_tick` (`app.py` 3276-3291)

- **Span:** 3276-3291 (16 lines).
- **Signature:** `def prev_tick(self) -> None:`
- **Effect:** Steps back one game tick, crossing into the previous frame that has a duration when at tick 0.
- **Callers:** `app.py:1762` (button `"< Tick"`). No direct test.
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self._current_frames()`, `self.current_frame_idx`, `self.current_tick_in_frame`, `self._frame_dur`.
- **State written:** `self.current_frame_idx`, `self.current_tick_in_frame`.
- **Calls out:** `stop_play` (28), `_frame_dur` (6), `_sync_frame_to_ui` (10), `_refresh_timeline` (18), `_redraw_canvas` (3431).
- **Logic:** Stops playback. If `current_tick_in_frame > 0`, decrements it. Otherwise steps back up to `len(frs)` frames until one
  has a duration, then sets the tick to its last tick (`max(0, dur - 1)`). A zero-duration run is passed over. Note that
  the loop stops at the first duration-bearing frame, so all-zero sequences end on the last checked index.
- **Number formatting:** modulo wrap on the frame index.
- **Tests:** no direct test.

---

### 25. `next_tick` (`app.py` 3293-3295)

- **Span:** 3293-3295 (3 lines).
- **Signature:** `def next_tick(self) -> None:`
- **Effect:** Steps forward one game tick and stops playback.
- **Callers:** `app.py:1765` (button `"Tick >"`). Test `test_editor.py:233`.
- **Tk calls:** none.
- **Event fields:** none.
- **State read / written:** through `_advance_ticks` (26).
- **Calls out:** `stop_play` (28), `_advance_ticks(1)` (26).
- **Logic:** `stop_play()` then `_advance_ticks(1)`.
- **Number formatting:** none.
- **Tests:** `test_editor.py:233`.

---

### 26. `_advance_ticks` (`app.py` 3297-3343)

- **Span:** 3297-3343 (47 lines).
- **Signature:** `def _advance_ticks(self, ticks: int) -> None:`
- **Effect:** Advances the playhead by a number of ticks: crosses frames, crosses zero-duration rows, wraps when Loop is on,
  and stops at the end when it is off.
- **Callers:** `app.py:3295` (`next_tick`), `3380` (`_play_step`). Test `test_frame_data.py:42`.
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self._current_frames()`, `self._frame_dur`, `self.current_frame_idx`, `self.current_tick_in_frame`,
  `self.var_loop` (BooleanVar).
- **State written:** `self.current_frame_idx`, `self.current_tick_in_frame`, `self.is_playing` (through `stop_play`).
- **Calls out:** `stop_play` (28), `_frame_dur` (6), `_sync_frame_to_ui` (10), `_refresh_timeline` (18), `_redraw_canvas` (3431).
- **Logic:**
  1. Returns when there are no frames or `ticks <= 0`. Stops and breaks if every frame has zero duration.
  2. For each tick: skips zero-duration frames (`idx + 1`, or wrap to 0 when Loop is on, else stop and break).
  3. Increments `current_tick_in_frame`. When it reaches `dur`, moves to the next frame (or wraps when Loop is on), or stops
     at the last tick when Loop is off. Then crosses any zero-duration rows in the same tick.
  4. After the loop, syncs the UI and the timeline. Redraws the canvas when the frame changed or playback is off.
- **Number formatting:** none (integer tick counts).
- **Tests:** `test_frame_data.py:42`.

---

### 27. `toggle_play` (`app.py` 3345-3356)

- **Span:** 3345-3356 (12 lines).
- **Signature:** `def toggle_play(self) -> None:`
- **Effect:** Starts or pauses playback; the button reads "Pause" while playing.
- **Callers:** `app.py:641` (key dispatch), `1017` (palette), `1763` (button `"Play"`, stored as `btn_play`). Keyboard test
  `test_layout_shell.py:228-246` (space, checks `is_playing`).
- **Tk calls:** `self.btn_play.configure(text="Pause")`.
- **Event fields:** none.
- **State read:** `self.is_playing`, `self._current_frames()`.
- **State written:** `self.is_playing = True`, `self._tick_accum = 0.0`, `self._last_play_time = time.perf_counter()`.
- **Calls out:** `stop_play` (28), `_play_step` (29), `time.perf_counter` (local `import time`).
- **Logic:** When playing, calls `stop_play`. When not playing and there are no frames, returns. Otherwise starts and calls
  `_play_step` once directly.
- **Number formatting:** none.
- **Tests:** `test_layout_shell.py:228-246`.

---

### 28. `stop_play` (`app.py` 3358-3366)

- **Span:** 3358-3366 (9 lines).
- **Signature:** `def stop_play(self) -> None:`
- **Effect:** Stops playback and cancels the scheduled step. The button reads "Play".
- **Callers:** many. Inside the dock: `app.py:3236` (`first_frame`), `3244` (`last_frame`), `3255` (`prev_frame`), `3266`
  (`next_frame`), `3277` (`prev_tick`), `3294` (`next_tick`), `3304`, `3312`, `3329`, `3338` (`_advance_ticks`), `3347`
  (`toggle_play`). Outside: `app.py:2138`, `2295`, `2679`, `5593`. Tests: `test_editor.py` (many), `test_form_round_trip.py:37`.
- **Tk calls:** `self.btn_play.configure(text="Play")`; `self.root.after_cancel(self._play_after_id)` (in `try`/`except`).
- **Event fields:** none.
- **State read:** `self._play_after_id`.
- **State written:** `self.is_playing = False`, `self._play_after_id = None`.
- **Calls out:** `root.after_cancel`.
- **Logic:** Clears `is_playing`, cancels the pending `after` id when there is one (any exception is swallowed), clears the
  id, and sets the button text.
- **Number formatting:** none.
- **Tests:** many, through `test_editor.py` and `test_form_round_trip.py:37`.

---

### 29. `_play_step` (`app.py` 3368-3382)

- **Span:** 3368-3382 (15 lines).
- **Signature:** `def _play_step(self) -> None:`
- **Effect:** One playback frame: converts elapsed real time to ticks at 60 ticks per second times the speed, advances the
  playhead by the whole ticks, and schedules the next step.
- **Callers:** `app.py:3356` (`toggle_play`), `3382` (self, reschedule). No direct test.
- **Tk calls:** `self.root.after(16, self._play_step)`.
- **Event fields:** none.
- **State read:** `self.is_playing`, `self._last_play_time`, `self._tick_accum`, `self.var_speed`.
- **State written:** `self._last_play_time`, `self._tick_accum`, `self._play_after_id`. Advances the playhead through
  `_advance_ticks`.
- **Calls out:** `_advance_ticks` (26), `time.perf_counter()`.
- **Logic:** Returns when not playing. `dt = min(0.1, max(0.001, now - last))`. `speed = max(0.01, float(var_speed or 1.0))`.
  `_tick_accum += dt * 60.0 * speed`. `step = int(accum)`; when at least 1, subtracts it and calls `_advance_ticks(step)`.
  Reschedules at 16 ms while still playing.
- **Number formatting:** 60.0 ticks per second. Clamps: `dt` in [0.001, 0.1] seconds, speed at least 0.01. `int` truncation.
- **Tests:** no direct test.

---

### 30. `_on_frame_group_folded` (`app.py` 5672-5678)

- **Span:** 5672-5678 (7 lines).
- **Signature:** `def _on_frame_group_folded(self, group: FoldGroup) -> None:`
- **Effect:** When the user folds or unfolds a frame-field group, remembers its title in the folded set so the state survives a
  restart, then re-lays out the frame fields.
- **Callers:** `app.py:1797` (`FoldGroup(..., on_change=self._on_frame_group_folded)`), as the FoldGroup `on_change`.
- **Tk calls:** none directly. Calls `self.frame_flow.request_layout()`.
- **Event fields:** none (the group argument is the `FoldGroup`).
- **State read:** `group.folded`, `group.title`.
- **State written:** `self._folded_groups` (add or discard).
- **Calls out:** `WrapFlow.request_layout` (`col_flow.py:105`).
- **Logic:** Adds `group.title` when folded, discards it when not. Then `request_layout()`.
- **Number formatting:** none.
- **Tests:** no direct test. `test_polish14.py:111`, `118` set the folded set through `set_folded_groups`, which bypasses this
  method (open question 7).

---

### 31. `set_folded_groups` (`app.py` 5680-5685)

- **Span:** 5680-5685 (6 lines).
- **Signature:** `def set_folded_groups(self, names) -> None:`
- **Effect:** Folds exactly the frame-field groups named in `names`. Unknown names are kept in the set for later, not shown.
- **Callers:** `app.py:5661` (`restore_state`, `self.set_folded_groups(list(st["folded"]))`). Tests `test_polish14.py:111`, `118`.
- **Tk calls:** none directly.
- **Event fields:** none.
- **State read:** `self.frame_groups` (dict title to `FoldGroup`).
- **State written:** `self._folded_groups = set(names)`, and each group's fold state through `g.set_folded(..., notify=False)`.
- **Calls out:** `FoldGroup.set_folded`, `WrapFlow.request_layout` (`col_flow.py:105`).
- **Logic:** Replaces the folded set, applies it to every registered group without notifying, then `request_layout()`.
- **Number formatting:** none.
- **Tests:** `test_polish14.py:111`, `118`.

---

## 2. State creation sites (dock-related)

Created in `_init_vars` (`app.py` 472-631), `__init__` (335-471) or `_build_*`. Not created by the dock methods except where noted.

| Name | Creation site | Type and default |
|---|---|---|
| `current_frame_idx` | `app.py:384` | int |
| `current_tick_in_frame` | `app.py:385` | int |
| `is_playing` | `app.py:411` | bool |
| `_play_after_id` | `app.py:412` | None |
| `_tick_accum` | `app.py:413` | float |
| `_last_play_time` | `app.py:414` | float |
| `_folded_groups` | `app.py:439` | set |
| `frame_groups` | `app.py:440` | dict (title to FoldGroup), filled by `_build_dock` |
| `_live_default_bg` | `app.py:448` (declared), `app.py:1873` (set by `_build_dock`) | str |
| `var_sync_action_hit` | `app.py:480` | BooleanVar |
| `var_move_timing` | `app.py:484` | StringVar, `"Select a Move to see chained states and code timers."` |
| `var_move_notes` | `app.py:485` | StringVar |
| `var_live_props`, `var_live_measured`, `var_live_recipe` | `app.py:486-488` | StringVar |
| `var_loop` | `app.py:502` | BooleanVar, True |
| `var_speed` | `app.py:503` | DoubleVar, 1.0 |
| `var_frame_status` | `app.py:504` | StringVar, `"Frame 0/0 \| Tick 0/0"` |
| `var_timing_summary` | `app.py:505` | StringVar, `"Startup: - \| Active: - \| Recovery: - \| Total: -"` |
| `var_fr_ctr` | `app.py:508` | IntVar |
| `var_fr_spr` | `app.py:509` | IntVar |
| `var_fr_box` | `app.py:510` | IntVar |
| `var_fr_atk`, `var_fr_ate`, `var_fr_ng` | `app.py:511-513` | BooleanVar |
| `var_fr_flag1` | `app.py:514` | IntVar |
| `var_fr_se` | `app.py:515` | IntVar |
| `var_fr_zoom` | `app.py:516` | IntVar |
| `var_fr_prio` | `app.py:517` | IntVar |
| `var_fr_shadow` | `app.py:518` | IntVar |
| `var_fr_prm` | `app.py:519` | IntVar |
| `var_fr_type` | `app.py:520` | IntVar (signed view) |
| `var_fr_spawn` | `app.py:521` | BooleanVar (mirrors bit 0x80) |
| `var_flag1_text` | `app.py:522` | StringVar, `"flag1 → atck"` |
| `var_fr_flag2` | `app.py:523` | IntVar |
| `var_fr_rival` | `app.py:524` | IntVar |
| `var_hb_slot` | `app.py:527` | written by `_sync_frame_to_ui` (dock) |
| `_suppress_callbacks` | `app.py:622` (in `_init_vars`) | bool |
| `btn_play`, `timeline`, `frame_flow`, `btn_flag1_jump` | `_build_dock` (`app.py` 1751-1881) | widgets |
| `_tip_flag1_jump`, `chk_fr_spawn`, `live_cells`, `move_states_bar` | `_build_dock` (`app.py` 1751-1881) | widgets |

Read but not created by the dock: `current_seq`, `current_action`, `current_move`, `current_version_key`,
`current_editor_move`, `selected_box_slot` (`app.py:420`), `char_data`, `theme`, `dirty_data`, `undo_stack`, `LIVE_COLS`
(`app.py:188`).

---

## 3. Cross-section calls

- Dock to canvas: `_redraw_canvas` (3431) is called from 14 dock methods. `_get_frame_box` (3401), `_get_slot_raw` (3406) are
  called from `_sync_frame_to_ui` and `_refresh_timeline`.
- Dock to boxes: `_sync_hitbox_fields_to_ui` (`app.py:3798`) is called from `_sync_frame_to_ui` (10). `_sync_frame_to_ui`
  is called from five boxes-section callers (3846, 3866, 3884, 3905, 3925). `_refresh_timeline` from three (3867, 3885, 3906).
- Dock to inspector: none found in the dock ranges.
- Dock to hit data: `_select_atck_no` (2874) is called from `_jump_to_flag1_atck` (15). `_refresh_atck_dropdown` is not called
  by the dock.
- Dock to cancel: `_current_frames` is also called from `_sync_cancel_to_ui` (`app.py:4283`).
- Dock to undo: `_push_undo` (2182) from `_scale_current_state_duration`, `_on_frame_fields_changed`,
  `_duplicate_current_frame`, `_delete_current_frame`.
- Dock to key dispatch: `app.py` 641-652 (`toggle_play`, `prev_frame`, `next_frame`, `first_frame`, `last_frame`,
  `dup_frame`, `del_frame`); `key_actions.py` 247-343 call `_current_frame`.

---

## 4. Open questions

1. The live readout is outside the dock ranges. `_refresh_move_timeline` calls `_schedule_live_readout` (`app.py` 2716),
   which is in `2716-2780` with `_flush_live_readout` (2725) and `_refresh_live_readout` (2738). Stage 3
   (`...-stage3-inventory.md`, line 122) assigns them to the dock. They are not read in this stage, so the count stays at 31.
   Decision needed on whether they join the dock count.
2. `_build_dock`'s inner `group(title, row, col, span)` (`app.py:1796`) never reads `row`, `col` or `span`. Placement comes from
   `WrapFlow.add`. Confirm the intent, or drop the unused parameters.
3. Stale comment at `app.py:2998` in `_sync_frame_to_ui`: "display hint/switch if appropriate" describes switching to a
   multi-hit atck_no. The code only calls `_update_flag1_button`, which sets a label and an enabled state. This doc follows
   the code.
4. `app.py:3132-3135` (`_duplicate_current_frame`): the comment says it clears END on the earlier frame, but the code clears
   `dup.end & 0x80` on the clone. `_flag1_target_atck` (`app.py:3076-3081`) cites `s_pl00.c:1630` for the direct
   `atck_no = cg_flag1` form, but that assignment is at `src/s_pl00.c:2023`; lines 1627-1629 use a local `no`. The other
   citations match the code (method 13).
5. `_on_frame_fields_changed` writes `fr.spr = int(...)` with no mask (`app.py:3039`). The tooltip for `fr_spr` says the
   sprite number is the low 15 bits (`SPR_NO_MASK`). Either mask it, or confirm that a value above 0x7FFF cannot reach the field.
6. `_scale_current_state_duration` calls `_push_undo` before it knows whether anything changed (`app.py:2837`). When no frame
   changes, an undo entry is still pushed.
7. `_on_frame_group_folded` (`app.py:5672`) has no direct test. `test_polish14.py:111` and `118` call `set_folded_groups`,
   which bypasses it.
8. No direct test covers `_on_timeline_click` (3216), `_flag1_target_atck` (3075), `_update_flag1_button` (3090),
   `_jump_to_flag1_atck` (3108), `prev_tick` (3276), `_play_step` (3368), `_scale_current_state_duration` (2831),
   `_current_state_is_effect` (2960), or `_compute_timing_summary` (2943).
9. `_on_frame_fields_changed` and the spinboxes both run for each edit: the spinbox `command` and the `_wire_field` apply
   (Enter, focus-out) each call it. Each call pushes an undo entry. Whether that is intended is not checked here.
10. `_refresh_timeline` (`app.py:3179`) decides whether to show invulnerability through `_current_state_is_effect`, which
    scans `current_move.states` by `ref`. It is called once per redraw, not cached.
