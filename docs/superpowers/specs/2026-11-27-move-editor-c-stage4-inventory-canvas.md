# Stage 4 inventory: canvas in `tools/move_editor/app.py`

Read-only inventory for the C port of the move editor (Stage 4, canvas section). Nothing in the repository was changed,
no tests were run, and no program was started.

Sources, all read line by line:

- `tools/move_editor/app.py` 1324-1385 (the canvas half of `_build_centre`; 1386-1453 belongs to the boxes section)
  and 3388-3768.
- Cross-checks: `app.py` 254-273 (`ScrollableFrame`, not the editor canvas), 418-427 and 491-510 (state and variable
  creation), 1030, 1255, 1344, 1379-1383 (callers and bindings).
- `tools/move_editor/constants.py` 199-208, 333; `c_data.py` 459-536; `pl_dat.py` 88-103; `tooltip.py` 144-155, 176-181,
  291-307; `theme.py` (both palettes).
- Callers and tests grepped across `tools/move_editor/` (`app.py`, `key_actions.py`, `test_*.py`).

Bare `app.py:NNN` means `tools/move_editor/app.py`.

---

## 0. Method index

Method count for this section: **18** (`_build_centre` once, plus 17 `def` lines at `app.py` 3388-3768).

| # | Method | Span | Lines |
|---|---|---|---|
| 1 | `_build_centre` (canvas part only) | 1324-1385 | 62 |
| 2 | `_aspect_scales` | 3388-3392 | 5 |
| 3 | `_center_canvas` | 3394-3399 | 6 |
| 4 | `_get_frame_box` | 3401-3404 | 4 |
| 5 | `_get_slot_raw` | 3406-3409 | 4 |
| 6 | `_set_slot_raw` | 3411-3413 | 3 |
| 7 | `_resolve_box_for_slot` | 3415-3422 | 8 |
| 8 | `_dots_rect_for_box` | 3424-3429 | 6 |
| 9 | `_redraw_canvas` | 3431-3593 | 163 |
| 10 | `_hit_test_handles` | 3599-3627 | 29 |
| 11 | `_find_box_at_point` | 3629-3639 | 11 |
| 12 | `_on_canvas_hover` | 3641-3654 | 14 |
| 13 | `_on_canvas_lpress` | 3656-3680 | 25 |
| 14 | `_ensure_unshared_for_drag` | 3682-3703 | 22 |
| 15 | `_on_canvas_ldrag` | 3705-3748 | 44 |
| 16 | `_on_canvas_lrelease` | 3750-3760 | 11 |
| 17 | `_on_canvas_pan_start` | 3762-3763 | 2 |
| 18 | `_on_canvas_pan_move` | 3765-3768 | 4 |

`_on_canvas_configure` (`app.py:273`) belongs to `ScrollableFrame` and is not counted.

---

## 1. Methods

### 1. `_build_centre` (canvas part, `app.py` 1324-1385)

- **Span:** 1324-1385 for the canvas. The method continues to 1453 for the hitbox bar and box-layer code (boxes section).
- **Signature:** `def _build_centre(self, parent: ttk.Frame) -> None:`
- **Effect:** Builds the options row (zoom, aspect, face, trajectory, AI range, clone-shared, Center View), the
  box-layer toggles, and the editor canvas with its mouse bindings.
- **Callers:** `app.py:1255` (`self._build_centre(self._pane_centre)`). Only caller.
- **Tk calls (verbatim literals):**
  - `ttk.Frame(parent)`, then `.pack(fill="x", pady=(0, 2))` for `opts`.
  - `ttk.Label(opts, text="Zoom:").pack(side="left")`.
  - `ttk.Spinbox(opts, from_=1, to=8, textvariable=self.var_zoom, width=3, command=self._redraw_canvas)`,
    packed `side="left", padx=(2, 6)`.
  - Loop over four checkbuttons, each `ttk.Checkbutton(opts, text=txt, variable=var, command=self._redraw_canvas)`,
    packed `side="left", padx=2`:
    - `"4:3 Aspect"` / `self.var_aspect_43` / tip key `aspect_43`.
    - `"Face Right (P1)"` / `self.var_face_right` / `face_right`.
    - `"Trajectory Arc"` / `self.var_show_traj` / `traj`.
    - `"AI Range"` / `self.var_show_range` / `ai_range`.
  - `ttk.Checkbutton(opts, text="Clone Shared on Edit", variable=self.var_clone_shared)` (no command), packed
    `padx=6`. Tip `clone_shared`.
  - `ttk.Button(opts, text="Center View", command=self._center_canvas).pack(side="right")`. No tooltip.
  - `ttk.Frame(parent)` for `layers`, packed `fill="x", pady=(0, 2)`.
  - Loop `for slot in BOX_SLOT_ORDER:`: `ttk.Frame(layers)` packed `side="left", padx=3`;
    `tk.Label(f, text="  ", bg=color, relief="solid", borderwidth=1)` swatch.
  - Layer label: `layer_name = slot.replace("body_box", "body").replace("atck_box", "atk")`. So `atck_box` gives
    `atk`, `atck_box2` gives `atk2`, `body_box0` gives `body0`.
  - `ttk.Checkbutton(f, text=layer_name, variable=self.var_show_layer[slot], command=self._redraw_canvas)`.
  - Tips: `attach_tooltip(swatch, FIELD_TOOLTIPS["layer_" + layer_name])` and the same for `cb_layer`.
  - `ttk.Frame(parent, relief="sunken", borderwidth=1)` as `cwrap`, packed `fill="both", expand=True`.
  - `self.canvas = tk.Canvas(cwrap, bg=c["canvas_bg"], highlightthickness=2,
    highlightbackground=c["canvas_bg"], highlightcolor=c["focus"], takefocus=True)`, packed `fill="both", expand=True`.
    `c = self.theme.c`.
  - `attach_tooltip(self.canvas, FIELD_TOOLTIPS["canvas"])`.
- **Bindings (`self.canvas.bind`):**
  - `"<ButtonPress-1>"` gets `lambda _e: self.canvas.focus_set()` (no `add`, installed first).
  - `"<ButtonPress-1>"` gets `self._on_canvas_lpress`, `add="+"` (`app.py:1375`).
  - `"<B1-Motion>"` gets `self._on_canvas_ldrag` (`1376`).
  - `"<ButtonRelease-1>"` gets `self._on_canvas_lrelease` (`1377`).
  - `"<Motion>"` gets `self._on_canvas_hover` (`1378`).
  - `"<ButtonPress-3>"` gets `self._on_canvas_pan_start` (`1379`); `"<B3-Motion>"` gets `self._on_canvas_pan_move` (`1380`).
  - `"<ButtonPress-2>"` gets `self._on_canvas_pan_start` (`1381`); `"<B2-Motion>"` gets `self._on_canvas_pan_move` (`1382`).
  - `"<Configure>"` gets `lambda _e: self._redraw_canvas()` (`1383`).
  - No `<MouseWheel>` binding exists on this canvas. Zoom changes only through the spinbox.
- **Event fields read:** none in this method (the lambdas ignore `_e`).
- **State written:** `self.canvas` (creation at `app.py:1370`).
  Reads `self.var_zoom`, `var_aspect_43`, `var_face_right`, `var_show_traj`, `var_show_range`, `var_clone_shared`,
  and `var_show_layer[slot]` (created `app.py:497-499`; default `True` for all 8 slots).
- **Calls out:** `attach_tooltip`, `FIELD_TOOLTIPS` (`tooltip.py:144`, `155`), `BOX_SLOT_ORDER` and `BOX_COLORS`
  (`app.py:161`, `150`), `self.theme.c` (`app.py:430`).
- **Number formatting:** none. The only literals are pixel sizes (`highlightthickness=2`, `width=3`, `padx`/`pady`).
- **Tests:** `test_layout_shell.py:94-106` (`test_theme_switches_both_ways`) reads `app.canvas.cget("bg")`.
  No test fires these bindings through real events.

### 2. `_aspect_scales` (`app.py` 3388-3392)

- **Signature:** `def _aspect_scales(self) -> Tuple[float, float]:`
- **Effect:** Turns the zoom spinbox and the "4:3 Aspect" checkbox into screen pixels per dot, separately for x and y.
- **Callers:** `_redraw_canvas` (`app.py:3436`), `_on_canvas_ldrag` (`app.py:3717`).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.var_zoom` (IntVar, created `app.py:491`, default `3`), `self.var_aspect_43`
  (BooleanVar, `app.py:492`, default `True`).
- **Calls out:** `DOT_Y_SCALE`, `DOT_X_SCALE` (`constants.py:199-200`).
- **Logic:** `z = max(1, int(self.var_zoom.get() or 3))`. If aspect is on, returns
  `(z * 1.0, z * (DOT_Y_SCALE / DOT_X_SCALE))`. Otherwise returns `(float(z), float(z))`.
- **Numbers:** `DOT_Y_SCALE / DOT_X_SCALE` = (15/7) / (5/3) = 9/7, about 1.2857. The inline comment says
  "1.2857x taller".
- **Tests:** none directly. Indirect through the `_redraw_canvas` callers in `test_editor.py`.

### 3. `_center_canvas` (`app.py` 3394-3399)

- **Signature:** `def _center_canvas(self) -> None:`
- **Effect:** Moves the origin to 45% of the canvas width and 78% of its height, then redraws. This is the
  "Center View" action.
- **Callers:** `app.py:1030` (View menu entry, `self._mcmd(m_view, "center", "Center View", self._center_canvas)`),
  `app.py:1344` (button), `app.py:2342` (inside `load_char`).
- **Tk calls:** `self.canvas.winfo_width()`, `self.canvas.winfo_height()`. No literal Tk option strings.
- **Event fields:** none.
- **State written:** `self.origin_px_x` (created `app.py:418`, default `280.0`) and `self.origin_px_y`
  (created `app.py:419`, default `380.0`).
- **Calls out:** `self._redraw_canvas()`.
- **Numbers:** fallbacks `or 680` and `or 520` when the canvas is not mapped yet (width or height 0).
  Factors `0.45` and `0.78`.
- **Tests:** none found.

### 4. `_get_frame_box` (`app.py` 3401-3404)

- **Signature:** `def _get_frame_box(self, fb_idx: int) -> FrameBox:`
- **Effect:** Returns the frame box at the given index, or a fresh empty `FrameBox()` when there is no character or
  the index is out of range. The user does not see this directly; it decides whether boxes show at all.
- **Callers, canvas:** `_redraw_canvas` (`app.py:3491`), `_on_canvas_lpress` (`3671`), `_on_canvas_ldrag` (`3712`).
- **Callers, other sections:** `app.py:2601`, `3022`, `3186`; boxes section `app.py:3802`.
- **Callers, keyboard:** `key_actions.py:250`, `266`, `294`, `304`, `346`.
- **Callers, tests:** `test_editor.py:453` (test_12); `test_keyboard2.py:346`, `452`, `457`, `466`, `469`, `472`,
  `485`, `492`, `495`, `499`.
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.char_data.frame_boxes` (list on the `CharSourceData` object from `c_data.py`).
- **Calls out:** `FrameBox` (model class).
- **Numbers:** none.

### 5. `_get_slot_raw` (`app.py` 3406-3409)

- **Signature:** `def _get_slot_raw(self, fb: FrameBox, slot: str) -> int:`
- **Effect:** Returns the stored hitbox reference for a slot. For `push_box` it returns the pushbox row chosen by the
  Stance selector, not a frame-box field.
- **Callers, canvas:** `_resolve_box_for_slot` (`app.py:3418`), `_ensure_unshared_for_drag` (`app.py:3698`).
- **Callers, dock:** `app.py:3023`, `3025`.
- **Callers, boxes section:** `app.py:3863`, `3902`, `3944`.
- **Callers, keyboard:** `key_actions.py:252`, `347`.
- **Callers, tests:** `test_keyboard2.py:467`, `470`, `473`, `486`, `492`, `496`, `500`.
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.selected_push_stance` (created `app.py:421`, default `0`).
- **Logic:** `if slot == "push_box": return PUSH_BOX_BASE + self.selected_push_stance`. Otherwise
  `getattr(fb, slot, 0)`.
- **Numbers:** `PUSH_BOX_BASE = 0x7E0 // 8` = 252 (`constants.py:201`). Stances 0 to 3 give rows 252 to 255.

### 6. `_set_slot_raw` (`app.py` 3411-3413)

- **Signature:** `def _set_slot_raw(self, fb: FrameBox, slot: str, value: int) -> None:`
- **Effect:** Writes a hitbox reference into a frame-box field, masked to 16 bits. Writes to `push_box` are silently
  dropped.
- **Callers, canvas:** `_ensure_unshared_for_drag` (`app.py:3703`).
- **Callers, boxes section:** `app.py:3864`, `3882`, `3903`, `3950`.
- **Tk calls:** none.
- **Event fields:** none.
- **State written:** `setattr(fb, slot, value & 0xFFFF)` for slots other than `push_box`.
- **Numbers:** mask `0xFFFF` (16-bit field).
- **Tests:** no direct test. Indirect only through the `test_keyboard2.py` clone and delete tests.

### 7. `_resolve_box_for_slot` (`app.py` 3415-3422)

- **Signature:** `def _resolve_box_for_slot(self, fb: FrameBox, slot: str) -> Tuple[int, Optional[HitBox]]:`
- **Effect:** Returns the hitbox index and the hitbox record for a slot. Index 0 and out-of-range indices return no box,
  so nothing is drawn or dragged.
- **Callers, canvas:** `_redraw_canvas` (`app.py:3511`), `_on_canvas_lpress` (`3672`), `_on_canvas_ldrag` (`3713`).
- **Callers, boxes section:** `app.py:3803`.
- **Callers, keyboard:** `key_actions.py:266`, `295`, `305`.
- **Callers, tests:** `test_keyboard2.py:347` (helper `_box`).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.char_data.hit_boxes` (list).
- **Logic:** `raw = _get_slot_raw(fb, slot)`. `hb_idx = raw` for `push_box`, otherwise `raw & BOX_MASK`. Returns
  `(hb_idx, None)` if `hb_idx <= 0` or `hb_idx >= len(hit_boxes)`, otherwise `(hb_idx, hit_boxes[hb_idx])`.
  Returns `(0, None)` when there is no `char_data`.
- **Numbers:** `BOX_MASK = 0x1FFF` (`constants.py:202`). This drops the high flag bits; `0x8000` is the throw bit.

### 8. `_dots_rect_for_box` (`app.py` 3424-3429)

- **Signature:** `def _dots_rect_for_box(self, hb: HitBox, is_push: bool) -> Tuple[float, float, float, float]:`
- **Effect:** Converts a hitbox's centre and half-sizes to a rectangle in dot space around the origin, mirrored when
  Face Right is on.
- **Callers:** `_redraw_canvas` (`app.py:3514`, and `3552` for AI range), `_on_canvas_lpress` (`app.py:3680`).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.var_face_right` (BooleanVar, `app.py:493`, default `True`).
- **Logic:** `ny = -hb.y if is_push else hb.y`; `nx = -hb.x if var_face_right else hb.x`. Returns
  `(nx - hb.w, ny - hb.h, nx + hb.w, ny + hb.h)` as floats. `hb.w` and `hb.h` act as half-extents.
  The push box's y is negated because pushbox y is stored positive-up.
- **Numbers:** `float(...)` on each component. No rounding.
- **Tests:** none direct.

### 9. `_redraw_canvas` (`app.py` 3431-3593, 163 lines)

- **Signature:** `def _redraw_canvas(self) -> None:`
- **Effect:** Repaints the canvas: grid, ground line, axis, the sprite, origin marker, the visible hitboxes with labels
  and resize handles for the selected box, the optional AI range boxes, and the knockback trajectory. It also refills
  `box_screen_rects` for hit testing.
- **Callers, in `app.py`:**
  - Canvas and view: `1383` (Configure lambda), `3399` (`_center_canvas`), `3664` (`_on_canvas_lpress`),
    `3748` (`_on_canvas_ldrag`), `3768` (`_on_canvas_pan_move`).
  - Theme and palette: `930` (`_on_theme`), `2359` (`_on_palette_selected`), `2384` (`set_form`).
  - Undo and cancel: `2179` (`_restore_snapshot`), `2280` (`discard_selected_action`).
  - Dock: `2714` (`_select_action`), `2883` (`_select_atck_no`), `3064` (`_on_frame_fields_changed`), `3141`, `3167`,
    `3231`, `3241`, `3252`, `3263`, `3274`, `3291`, `3343`.
  - Boxes section: `3780` (`_on_hb_slot_selected`), `3796` (`_on_push_stance_changed`), `3847`
    (`_clone_current_frame_box`), `3868`, `3886`, `3907`, `3926`, `3962`.
  - Hit data: `4183` (`_on_hit_data_changed`).
- **Callers, `key_actions.py`:** `264`, `317`, `367`, `379`.
- **Callers, tests:** `test_editor.py:240`, `1369`, `1409`. `test_frame_data.py:41` replaces the method with a lambda,
  so the real method does not run there.
- **Tk calls (verbatim literals, in order):**
  - `self.canvas.delete("all")`.
  - Grid, vertical: `create_line(gx, 0, gx, ch, fill=tc["grid"])`, only when `step_x >= 16`.
  - Grid, horizontal: `create_line(0, gy, cw, gy, fill=tc["grid"])`, only when `step_y >= 16`.
  - Ground: `create_line(0, oy, cw, oy, fill=tc["ground"], width=2)`.
  - Axis: `create_line(ox, 0, ox, ch, fill=tc["axis"], dash=(4, 4))`.
  - Sprite: `create_image(ox - rox_s, oy - roy_s, image=img, anchor="nw")`.
  - Origin marker: `create_oval(ox - 4, oy - 4, ox + 4, oy + 4, fill=tc["origin_fill"], outline=tc["origin_line"])`.
  - Box outline: `create_rectangle(x0, y0, x1, y1, outline=base_col, width=width, dash=dash)`.
  - Box label: `create_text(x0 + 3, y0 + 2, text=..., anchor="nw", fill=base_col,
    font=("Consolas", 8, "bold" if is_sel else "normal"))`.
  - Resize handles (selected box only, 8 of them):
    `create_rectangle(hx - 4, hy - 4, hx + 4, hy + 4, fill=tc["handle_fill"], outline=base_col)`.
  - AI range boxes: `create_rectangle(ox + dl * sx, oy + dt * sy, ox + dr * sx, oy + db * sy,
    outline=tc["range_box"], dash=(3, 4), width=1)`.
  - Trajectory arrow: `create_line(start_px, start_py, arrow_end_x, arrow_end_y, fill=tc["traj"], width=2,
    arrow=tk.LAST)`.
  - Trajectory arc: `create_line(*pts, fill=tc["traj_arc"], dash=(3, 3), width=1, smooth=True)`.
- **Sprite pipeline:**
  - Gate: `if self.pl_archive and fr.spr >= 0:`.
  - Params: `prm = self.char_data.spr_prm[fr.zoom] if 0 <= fr.zoom < len(...) else None`. Here `fr.zoom` is the
    frame's sprite-parameter index, not the view zoom.
  - Cache key: `(fr.spr, self.palette_idx, self.form_idx, face_right, fr.zoom, round(sx, 3), round(sy, 3))`.
  - Render: `self.pl_archive.render_sprite(fr.spr, self.palette_idx, flip_h=face_right, spr_prm=prm,
    form=self.form_idx)`. Returns `(rw, rh, rgba, rox, roy)` or `None`.
  - Scale: `scale_rgba_nearest(rw, rh, rgba, rox, roy, sx, sy)` (`pl_dat.py:103`). Only the first three of the five
    returned values are used (`rw_s, rh_s, rgba_s`).
  - PNG: `rgba_to_png_bytes(rw_s, rh_s, rgba_s)` (`pl_dat.py:88`), then `tk.PhotoImage(data=png, format="png")`.
  - Cache limit: `if len(self.sprite_cache) > 250: self.sprite_cache.clear()`, checked before inserting.
  - Anchors stored on the image: `img._rox_s = rox * sx`, `img._roy_s = roy * sy`
    (`# type: ignore[attr-defined]`). Read back with `getattr(img, "_rox_s", 0.0)`.
- **Draw order:** `["push_box", "catch_box", "body_box0", "body_box1", "body_box2", "body_box3", "atck_box2",
  "atck_box"]`. The selected slot is moved to the end so its handles sit on top.
- **Per-slot rules:**
  - Skipped if `not self.var_show_layer[slot].get()`.
  - Skipped if `hb is None`, or if `hb.w == 0 and hb.h == 0` and the slot is not the selected one.
  - Rect: `x0, y0, x1, y1 = ox + dl * sx, oy + dt * sy, ox + dr * sx, oy + db * sy`. Stored in
    `self.box_screen_rects[slot]`.
  - `atk_center` is set only from `atck_box`. It is the default centre for the trajectory.
  - Colour: `base_col, _ = BOX_COLORS[slot]`. For a throw box it is replaced by the literal `"#e040fb"`.
  - `is_throw2 = slot == "atck_box2" and bool(fb.atck_box2 & 0x8000)`. The throw bit is `0x8000`.
  - `width = 3 if is_sel else 2`. `dash = () if is_sel else ((4, 3) if slot == "push_box" else ())`. Throw boxes
    use `dash = (7, 3)`.
  - Label text: `f"{slot}#{hb_idx} {THROW_PROX_CANVAS_LABEL}"` for throw boxes, otherwise `f"{slot}#{hb_idx}"`.
  - Label font size is `8`, bold only when selected.
- **AI range loop:** runs only if `var_show_range` is on and `0 <= current_atck_no < len(hit_data)`. Tuples are
  `("AI_Range1", hd.range_box)` and `("AI_Range2", hd.range_box2)`. Draws only if `0 < ridx < len(hit_boxes)`, using
  `_dots_rect_for_box(rhb, is_push=False)`. The loop variable `rslot` is never read. Range boxes are not added to
  `box_screen_rects` and get no label.
- **Trajectory logic** (gated on `var_show_traj` and the same `current_atck_no` bounds):
  - `dm_no = hd.damage_type & DM_NO_MASK` (`DM_NO_MASK = 0x1F`, `constants.py:208`).
  - Start point: `atk_center`, or if none, `(ox + (30 if face_right else -30) * sx, oy - 50 * sy)`.
  - Angle: `ang_idx = (40 - (hd.vector & 31)) & 31`; `ang_rad = ang_idx * (2.0 * math.pi / 32.0)`.
  - Speed: `pow_val = DM_POW_TBL[hd.power & 15]` (`constants.py:333`).
  - Velocity: `vx_d = pow_val * cos(ang_rad) / 150.0`; `vy_d = pow_val * sin(ang_rad) / 125.0`.
  - Direction: `dir_sign = -1.0 if face_right else 1.0`; `disp_vx = vx_d * dir_sign`; `disp_vy = -vy_d`
    (screen y is down).
  - Arrow drawn only if `dm_no in (1, 2, 3, 7, 8, 10, 11, 12, 14, 17, 18, 21)` or `hd.damage_type == 0`.
    Length is `disp * 5.0 * s`.
  - Arc: `for t in range(0, 46, 3)`; `px = start_px + disp_vx * t * sx`;
    `py = start_py + (disp_vy * t + 0.5 * 0.375 * t * t) * sy`. Stops when `py > oy + 20`. Drawn only if
    `len(pts) >= 4`.
- **Early return** (`app.py:3457-3459`): if there is no current frame or no `char_data`, the method returns after
  drawing only the grid, ground line and axis. The origin oval, sprite and boxes are skipped, and `box_screen_rects`
  stays empty.
- **Event fields:** none (called without an event).
- **State read:** `self.selected_box_slot`, `self.var_face_right`, `self.var_show_range`, `self.var_show_traj`,
  `self.current_atck_no`, `self.origin_px_x`, `self.origin_px_y`, `self.palette_idx`, `self.form_idx`,
  `self.sprite_cache`, `self.pl_archive`, `self.theme.c` (keys `grid`, `ground`, `axis`, `origin_fill`, `origin_line`,
  `handle_fill`, `range_box`, `traj`, `traj_arc`).
- **State written:** `self.box_screen_rects` (cleared, then filled per visible slot); `self.sprite_cache` (insert or
  clear).
- **Calls out:** `_current_frame` (`app.py:2930`), `_get_frame_box`, `_resolve_box_for_slot`, `_dots_rect_for_box`,
  `_aspect_scales`; `pl_archive.render_sprite`; `scale_rgba_nearest`, `rgba_to_png_bytes`; `math.cos`, `math.sin`,
  `math.pi`.
- **Number formatting:** `round(sx, 3)` and `round(sy, 3)` in the cache key. Label text uses `{hb_idx}` as a plain
  integer. No `%` or `.2f` formatting.
- **Constants and literals used:** `BOX_COLORS` (`app.py:150`), `THROW_PROX_CANVAS_LABEL` (`app.py:174`,
  `"THROW/PROX 0x8000 (not a hitbox)"`), `DM_NO_MASK`, `DM_POW_TBL`, `PUSH_BOX_BASE` (via `_get_slot_raw`).
  Literal sizes: 16, 32, 250, 4, 3, 2, 8, 20, 45, 46, 0.375, 150.0, 125.0, 5.0, 30, 50.
- **Tests:** `test_editor.py:240-241` (`test_07_gui_smoke_and_hitbox_drag` reads `box_screen_rects["atck_box"]` after
  `_redraw_canvas`); `test_editor.py:1369` (`test_39_form_selector_changes_the_rendered_sprite`);
  `test_editor.py:1409` (`test_40_picking_a_dark_move_switches_the_form_selector_and_the_palette`). No test checks the
  trajectory, the AI range, or the throw-box colour and dash.

### 10. `_hit_test_handles` (`app.py` 3599-3627)

- **Signature:** `def _hit_test_handles(self, px: float, py: float) -> Optional[str]:`
- **Effect:** Says which part of the selected box the pointer is on: a corner, an edge, the inside (move), or nothing.
  This drives both the cursor and the drag mode.
- **Callers:** `_on_canvas_hover` (`app.py:3642`), `_on_canvas_lpress` (`3657`, `3665`).
- **Tk calls:** none.
- **Event fields:** none directly. Callers pass `event.x`, `event.y`.
- **State read:** `self.box_screen_rects.get(self.selected_box_slot)` (filled by `_redraw_canvas`).
- **Logic:** `tol = 7.0` (pixels). Edge tests are inclusive. Priority: corners (`nw`, `ne`, `sw`, `se`), then edges
  (`n`, `s`, `w`, `e`), then `move` if inside the rect, else `None`.
- **Numbers:** `tol = 7.0` pixels.
- **Tests:** no direct test. The `test_editor.py:250` press (edge `e`) runs through it.

### 11. `_find_box_at_point` (`app.py` 3629-3639)

- **Signature:** `def _find_box_at_point(self, px: float, py: float) -> Optional[str]:`
- **Effect:** When the pointer is not on the selected box's handles, picks the first visible box under it, so that a
  click selects that box.
- **Callers:** `_on_canvas_lpress` (`app.py:3659`) only.
- **Tk calls:** none.
- **Event fields:** none directly.
- **State read:** `self.box_screen_rects`.
- **Logic:** Checks in order `["atck_box", "atck_box2", "body_box0", "body_box1", "body_box2", "body_box3",
  "catch_box", "push_box"]`. Returns the first slot whose rect, grown by 4 px on each side, contains the point.
  This hit order is not the draw order in `_redraw_canvas`.
- **Numbers:** grow margin `4` pixels.
- **Tests:** no direct test.

### 12. `_on_canvas_hover` (`app.py` 3641-3654)

- **Signature:** `def _on_canvas_hover(self, event) -> None:`
- **Effect:** Changes the mouse cursor to a resize or move cursor when the pointer is over a handle or inside the
  selected box.
- **Callers:** canvas binding `<Motion>` (`app.py:1378`).
- **Tk calls:** `self.canvas.configure(cursor=cursor_map.get(mode or "", ""))`. Cursor literals in `cursor_map`:
  - `"nw"`, `"se"` give `"size_nw_se"`.
  - `"ne"`, `"sw"` give `"size_ne_sw"`.
  - `"n"`, `"s"` give `"sb_v_double_arrow"`.
  - `"e"`, `"w"` give `"sb_h_double_arrow"`.
  - `"move"` gives `"fleur"`.
  - Anything else gives `""` (default cursor).
- **Event fields read:** `event.x`, `event.y`.
- **State read:** via `_hit_test_handles`.
- **Calls out:** `_hit_test_handles` (`app.py:3599`).
- **Tests:** none.

### 13. `_on_canvas_lpress` (`app.py` 3656-3680)

- **Signature:** `def _on_canvas_lpress(self, event) -> None:`
- **Effect:** On left press, starts a drag of the selected box's handle or body. If the press is on another box, it
  selects that box first. It also takes an undo snapshot so the drag can be undone as one step.
- **Callers:** canvas binding `<ButtonPress-1>` with `add="+"` (`app.py:1375`).
- **Tk calls:** none directly. Calls `self.var_hb_slot.set(clicked)` (`app.py:3662`).
- **Event fields read:** `event.x`, `event.y`.
- **Logic:**
  1. `mode = _hit_test_handles(x, y)`. If `None`, `clicked = _find_box_at_point(x, y)`.
  2. If `clicked`: sets `selected_box_slot`, `var_hb_slot`, calls `_sync_hitbox_fields_to_ui()`, then
     `_redraw_canvas()`, then recomputes `mode`.
  3. If `mode` is still `None`, returns (no drag).
  4. Gets `fr = _current_frame()`. Returns if there is no frame or no `char_data`.
  5. Resolves the hitbox. Returns if `hb is None or hb_idx <= 0`.
  6. Sets the drag state: `_drag_mode = mode`, `_drag_cloned_done = False`, `_drag_moved = False`,
     `_drag_pre_snapshot = _capture_snapshot()`, `_drag_start_px = (float(event.x), float(event.y))`,
     `_drag_orig_dots = _dots_rect_for_box(hb, is_push=(slot == "push_box"))`.
- **State written:** `selected_box_slot`, `var_hb_slot` (created `app.py:527`, default `"atck_box"`), `_drag_mode`
  (`app.py:423`), `_drag_cloned_done` (`427`), `_drag_moved` (`400`), `_drag_pre_snapshot` (`399`),
  `_drag_start_px` (`424`), `_drag_orig_dots` (`425`).
- **Calls out:** `_hit_test_handles`, `_find_box_at_point`, `_sync_hitbox_fields_to_ui` (`app.py:3798`, boxes section),
  `_redraw_canvas`, `_current_frame` (`app.py:2930`), `_get_frame_box`, `_resolve_box_for_slot`,
  `_capture_snapshot` (`app.py:2105`, undo section), `_dots_rect_for_box`.
- **Note:** A snapshot is taken on every press that starts a drag, even one that never moves. `_on_canvas_lrelease`
  discards it in that case.
- **Tests:** `test_editor.py:250` (`app._on_canvas_lpress(FakeEvt(x1, (y0 + y1) / 2.0))`), then asserts
  `app._drag_mode == "e"` at line 251.

### 14. `_ensure_unshared_for_drag` (`app.py` 3682-3703)

- **Signature:** `def _ensure_unshared_for_drag(self) -> None:`
- **Effect:** When "Clone Shared on Edit" is on, the first edit of a drag or keyboard nudge gives the frame and the
  hitbox their own copy if other frames use them, so the change does not spread to other frames.
- **Callers:** `_on_canvas_ldrag` (`app.py:3708`); `key_actions.py:301` (arrow-key nudge). The name says "for drag",
  but a keyboard path calls it too.
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self._drag_cloned_done` (`app.py:427`), `self.var_clone_shared` (BooleanVar, `app.py:496`,
  default `True`), `self.char_data`, `self.selected_box_slot`.
- **State written:**
  - `self._drag_cloned_done = True`, set first, so this runs once per drag.
  - `fr.box = new_fb` when a frame box is cloned.
  - `self._suppress_callbacks = True` / `False` around `self.var_fr_box.set(new_fb)` (`var_fr_box` created
    `app.py:510`).
- **Logic:**
  1. Returns if already done, clone is off, or there is no `char_data`. Sets the done flag.
  2. If `selected_box_slot == "push_box"`, returns. Push boxes are never cloned.
  3. If `len(count_frame_box_users(char_data, fr.box)) > 1`: `new_fb = clone_frame_box(char_data, fr.box)`, store it,
     update `var_fr_box`.
  4. `raw = _get_slot_raw(fb, slot)`; `hb_idx = raw & BOX_MASK`; `flags = raw & ~BOX_MASK`.
  5. If `hb_idx > 0` and `len(count_hit_box_users(char_data, hb_idx)) > 1`:
     `new_hb_idx = allocate_hit_box(char_data, char_data.hit_boxes[hb_idx].clone())`, then
     `_set_slot_raw(fb, slot, flags | new_hb_idx)`.
- **Calls out:** `count_frame_box_users` (`c_data.py:459`), `clone_frame_box` (`c_data.py:536`),
  `count_hit_box_users` (`c_data.py:471`), `allocate_hit_box` (`c_data.py:493`), `HitBox.clone()` (model method, not
  inspected in this section), `_get_slot_raw`, `_set_slot_raw`.
- **Numbers:** `BOX_MASK = 0x1FFF`. `flags` keeps the high bits (throw `0x8000`).
- **Tests:** `test_keyboard2.py:452` (`test_arrows_clone_a_shared_box_like_a_drag_does`) exercises this through
  `key_actions.py:301`.

### 15. `_on_canvas_ldrag` (`app.py` 3705-3748)

- **Signature:** `def _on_canvas_ldrag(self, event) -> None:`
- **Effect:** While the left button is held and a drag is active, moves or resizes the selected box live, updating the
  box fields and the canvas.
- **Callers:** canvas binding `<B1-Motion>` (`app.py:1376`).
- **Tk calls:** none.
- **Event fields read:** `event.x`, `event.y` (both `int` from Tk).
- **Logic:**
  1. Returns if there is no drag mode or no `char_data`. Calls `_ensure_unshared_for_drag()`.
  2. Re-resolves the hitbox (after any clone). Returns if none.
  3. `sx, sy = _aspect_scales()`. `dx = (event.x - start_px[0]) / sx`; `dy = (event.y - start_px[1]) / sy`.
  4. `l, t, r, b = _drag_orig_dots`. If mode is `"move"`, shifts all four by `(dx, dy)`. Otherwise adjusts only the
     sides named in the mode: `"w"` gives `l = min(r - 1.0, l + dx)`; `"e"` gives `r = max(l + 1.0, r + dx)`;
     `"n"` gives `t = min(b - 1.0, t + dy)`; `"s"` gives `b = max(t + 1.0, b + dy)`.
  5. Converts back: `new_nx = round((l + r) / 2.0)`; `new_w = max(1, round((r - l) / 2.0))`;
     `new_ny = round((t + b) / 2.0)`; `new_h = max(1, round((b - t) / 2.0))`.
  6. Writes: `hb.x = -new_nx if var_face_right else new_nx`; `hb.w = new_w`;
     `hb.y = -new_ny if slot == "push_box" else new_ny`; `hb.h = new_h`.
  7. `_drag_moved = True`; `dirty_data = True`; `_sync_hitbox_fields_to_ui()`; `_redraw_canvas()`.
- **State written:** `hb.x`, `hb.y`, `hb.w`, `hb.h` (the `HitBox` record in `char_data.hit_boxes`);
  `self._drag_moved` (`app.py:400`); `self.dirty_data` (`app.py:390`).
- **Calls out:** `_ensure_unshared_for_drag`, `_resolve_box_for_slot`, `_aspect_scales`, `_current_frame`,
  `_sync_hitbox_fields_to_ui` (`app.py:3798`), `_redraw_canvas`.
- **Number formatting:** Python 3 `round()` (round-half-to-even) on the centre and half-size. `max(1, ...)` gives a
  minimum half-size of 1 dot. Resize minimum is 1.0 dot per edge. Division by `sx` and `sy` converts screen pixels to
  dots.
- **Note:** `var_face_right` is read on each motion event, not at press time. Toggling Face Right mid-drag would flip
  the sign of `hb.x` between events.
- **Tests:** `test_editor.py:252` (`app._on_canvas_ldrag(FakeEvt(x1 + 15.0, (y0 + y1) / 2.0))`).

### 16. `_on_canvas_lrelease` (`app.py` 3750-3760)

- **Signature:** `def _on_canvas_lrelease(self, _event) -> None:`
- **Effect:** On left release, records the drag as one undo step if the box actually moved, then clears the drag state.
- **Callers:** canvas binding `<ButtonRelease-1>` (`app.py:1377`).
- **Tk calls:** none.
- **Event fields:** none (`_event` unused).
- **Logic:**
  - If `_drag_moved` and `_drag_pre_snapshot is not None`: `undo_stack.append(_drag_pre_snapshot)`;
    `if len(undo_stack) > 60: undo_stack.pop(0)`; `redo_stack.clear()`; `_update_undo_buttons()`.
  - Resets: `_drag_mode = None`, `_drag_cloned_done = False`, `_drag_moved = False`, `_drag_pre_snapshot = None`.
- **State written:** `undo_stack` (created `app.py:396`), `redo_stack` (`app.py:397`), `_drag_*` fields.
- **Calls out:** `_update_undo_buttons` (`app.py:2193`, undo section, outside the six ranges).
- **Numbers:** undo cap `60`. It is a literal, not a named constant.
- **Tests:** `test_editor.py:253` (`app._on_canvas_lrelease(FakeEvt(...))`).

### 17. `_on_canvas_pan_start` (`app.py` 3762-3763)

- **Signature:** `def _on_canvas_pan_start(self, event) -> None:`
- **Effect:** Records the offset between the pointer and the origin when a pan begins with the right or middle button.
- **Callers:** canvas bindings `<ButtonPress-3>` and `<ButtonPress-2>` (`app.py:1379`, `1381`).
- **Tk calls:** none.
- **Event fields read:** `event.x`, `event.y`.
- **State written:** `self._drag_pan_origin = (event.x - self.origin_px_x, event.y - self.origin_px_y)`
  (`app.py:3763`; attribute created `app.py:426`, default `(0.0, 0.0)`).
- **Note:** `_drag_mode` is not set. The `"pan"` value named in the comment at `app.py:423` is never assigned anywhere
  in `tools/move_editor/`.
- **Tests:** none.

### 18. `_on_canvas_pan_move` (`app.py` 3765-3768)

- **Signature:** `def _on_canvas_pan_move(self, event) -> None:`
- **Effect:** Pans the view as the right or middle button is dragged, and redraws.
- **Callers:** canvas bindings `<B3-Motion>` and `<B2-Motion>` (`app.py:1380`, `1382`).
- **Tk calls:** none.
- **Event fields read:** `event.x`, `event.y`.
- **State written:** `self.origin_px_x = event.x - _drag_pan_origin[0]`; `self.origin_px_y = event.y - _drag_pan_origin[1]`.
- **Calls out:** `_redraw_canvas()`. Runs on every motion event, with no throttling.
- **Tests:** none.

---

## 2. Constants, helpers, and literals

| Name | Where | Value or meaning |
|---|---|---|
| `BOX_COLORS` | `app.py:150-159` | 8 slots map to (hex colour, title). `atck_box` `#ff3b30`, `atck_box2` `#ff9500`, `push_box` `#ffd60a`. |
| `BOX_SLOT_ORDER` | `app.py:161-170` | Slot order for toggles and combobox. Starts `atck_box`, `atck_box2`. |
| `THROW_PROX_CANVAS_LABEL` | `app.py:174` | `"THROW/PROX 0x8000 (not a hitbox)"`, appended to the label of a throw box. |
| `DOT_X_SCALE` | `constants.py:199` | `5.0 / 3.0`. |
| `DOT_Y_SCALE` | `constants.py:200` | `15.0 / 7.0`. Ratio to `DOT_X_SCALE` is 9/7. |
| `PUSH_BOX_BASE` | `constants.py:201` | `0x7E0 // 8` = 252. Pushbox rows 252 to 255. |
| `BOX_MASK` | `constants.py:202` | `0x1FFF`. |
| `DM_NO_MASK` | `constants.py:208` | `0x1F`. |
| `DM_POW_TBL` | `constants.py:333` | 16-entry power table, indexed by `power & 15`. |
| `count_frame_box_users` | `c_data.py:459` | Counts frames sharing a frame box. |
| `count_hit_box_users` | `c_data.py:471` | Counts frame-box slots sharing a hitbox index. |
| `allocate_hit_box` | `c_data.py:493` | Appends a hitbox, returns its index. |
| `clone_frame_box` | `c_data.py:536` | Copies a frame box, returns its index. |
| `rgba_to_png_bytes` | `pl_dat.py:88` | RGBA to PNG bytes for `PhotoImage`. |
| `scale_rgba_nearest` | `pl_dat.py:103` | Nearest-neighbour scale returning five values. |
| `attach_tooltip` | `tooltip.py:144` | Tooltip binding. |
| `FIELD_TOOLTIPS` | `tooltip.py:155` (extended at 291+) | Keys used here are listed in the bullets below the table. |
| Theme keys | `theme.py` | `canvas_bg`, `focus`, `grid`, `ground`, `axis`, `origin_fill`, `origin_line`, `handle_fill`, `range_box`, `traj`, `traj_arc`. |
| `origin_px_x`, `origin_px_y` | `app.py:418-419` | Default origin `280.0`, `380.0`. |
| `DOT_Y_SCALE / DOT_X_SCALE` | `app.py:3391` | 9/7 = 1.2857 (aspect-correct vertical scale). |
| Hard-coded literals | `app.py` 3431-3768 | Listed in the bullets below the table. |

`FIELD_TOOLTIPS` keys used here (`tooltip.py`):

- `zoom` 176, `aspect_43` 177, `face_right` 178, `traj` 179, `ai_range` 180, `clone_shared` 181.
- `canvas` 299, `layer_atk` 300, `layer_atk2` 301, `layer_body0` to `layer_body3` 302-305, `layer_catch_box` 306, `layer_push_box` 307.

Hard-coded literals in `app.py` 3431-3768:

- Cursor names (method 12). Throw colour `"#e040fb"`. Font `("Consolas", 8)`.
- Handle half-size 4. Tolerance `7.0`. Hit grow `4`. Grid step `32`, minimum step `16`. Origin oval half-size 4. Cache limit `250`. Undo cap `60`.
- Trajectory: `0.375` gravity term, `150.0` and `125.0` velocity divisors, `5.0` arrow scale.
- Trajectory: `range(0, 46, 3)` samples, `py > oy + 20` cut-off, dashes `(3, 4)`, `(3, 3)`, `(4, 3)`, `(7, 3)`.
- Arrow damage types `(1, 2, 3, 7, 8, 10, 11, 12, 14, 17, 18, 21)`. Centre factors `0.45` and `0.78`. Fallback size `680`, `520`.

---

## 3. Cross-section calls

- **Into other sections:**
  - `_current_frame` (`app.py:2930`, dock range 2927-3383), called by `_redraw_canvas`, `_on_canvas_lpress`,
    `_on_canvas_ldrag`.
  - `_sync_hitbox_fields_to_ui` (`app.py:3798`, boxes range 3774-3963), called by `_on_canvas_lpress` (`app.py:3663`)
    and `_on_canvas_ldrag` (`app.py:3747`).
  - `_capture_snapshot` (`app.py:2105`) and `_update_undo_buttons` (`app.py:2193`). Both are outside the six ranges
    (undo section).
  - `HitBox.clone()` (model method) and `FrameBox` (model class), used by `_ensure_unshared_for_drag` and
    `_get_frame_box`.
  - `self.pl_archive.render_sprite` (`pl_dat` module), `self.theme.c` (theme module).
  - `c_data.py` helpers (section 2), `pl_dat.py` helpers, `tooltip.py` helpers.
- **Into this section from other sections:**
  - `_get_frame_box`, `_get_slot_raw`, `_set_slot_raw`, `_resolve_box_for_slot`, `_dots_rect_for_box`: called from
    the dock (`app.py` 3022-3025, 3186), boxes (3802-3963), and `key_actions.py` (250-305, 346-347). Full caller lists
    are in methods 4 to 8.
  - `_redraw_canvas`: called from about 40 places across the dock, boxes, undo, theme, hit data and `key_actions.py`.
    Full list in method 9.
  - `_center_canvas`: `app.py:1030` (View menu), `1344` (button), `2342` (`load_char`).
  - `_on_theme` (`app.py:930`) calls `_redraw_canvas`.
- **Outside the editor canvas:** `ScrollableFrame.canvas` (`app.py:254`) is a different widget with the same attribute
  name. `_on_canvas_configure` (`app.py:273`) belongs to it.
- **Methods with no direct test coverage:** `_aspect_scales`, `_center_canvas`, `_set_slot_raw`, `_dots_rect_for_box`,
  `_hit_test_handles`, `_find_box_at_point`, `_on_canvas_hover`, `_on_canvas_pan_start`, `_on_canvas_pan_move`. Also
  the trajectory and AI range drawing.

---

## 4. Open questions

1. **`"pan"` is documented but never set.** `app.py:423` lists `"pan"` among `_drag_mode` values, but nothing in
   `tools/move_editor/` assigns it. Pan uses only `_drag_pan_origin`. Should the comment match the code?
2. **`var_zoom.get()` may raise.** `app.py:3389` does `int(self.var_zoom.get() or 3)`. A Tk `IntVar.get()` raises
   `TclError` when the Spinbox holds non-integer text. The `or 3` covers only a falsy result. Decide whether the
   port needs a guard.
3. **`fr.zoom` versus the view zoom.** `_redraw_canvas` uses `fr.zoom` as the sprite-parameter index (`spr_prm[fr.zoom]`
   and in the cache key). It is a different quantity from `var_zoom`. Keep the two names apart in the port.
4. **`_get_frame_box` returns a detached object.** For an out-of-range index it returns a new `FrameBox()` that is not
   stored, so writes to it are lost. Check that no caller writes through the result on an out-of-range index.
5. **Pushbox writes depend on table length.** `_set_slot_raw` ignores `push_box`, so pushbox edits go through
   `hit_boxes[252 + stance]`. If `len(hit_boxes) <= 252 + stance`, `_resolve_box_for_slot` returns no box and the
   pushbox is never drawn. Confirm the table is always long enough.
6. **Trajectory constants are unnamed.** The gravity term `0.375`, velocity divisors `150.0` and `125.0`, arrow scale
   `5.0`, and the damage-type set are inline literals. Decide whether the port names them, and check them against the
   game's physics source.
7. **Trajectory and AI range are untested.** No test mentions `var_show_traj`, "trajector", or `var_show_range`.
8. **Throw-box colour and dash are literals.** `"#e040fb"`, dash `(7, 3)`, and the label text are not in `BOX_COLORS`
   or `theme.py`. Confirm this is intentional.
9. **`_ensure_unshared_for_drag` has a keyboard caller.** Its name says "for drag", but `key_actions.py:301` calls it for
   arrow-key nudges. Rename it or document it in the port.
10. **Mid-drag Face Right.** `_on_canvas_ldrag` reads `var_face_right` on every event. Toggling it during a drag would
    flip the sign between events. Decide whether to snapshot it at press time.
11. **Unused loop variable.** `_redraw_canvas` names the range loop variable `rslot` but never reads it. Dead code, safe
    to drop in the port.
12. **Hit order differs from draw order.** `_find_box_at_point` checks `atck_box` first, while `_redraw_canvas` draws
    `atck_box` last. This looks intentional (top layer first). Confirm.
13. **No `<MouseWheel>` binding.** Zoom changes only through the spinbox. Confirm this is wanted for the port.
14. **No real-event tests.** The canvas tests call handlers with `FakeEvt` (`test_editor.py:240-253`). No test fires
    `<Configure>`, `<Motion>`, or the pan bindings through Tk.
