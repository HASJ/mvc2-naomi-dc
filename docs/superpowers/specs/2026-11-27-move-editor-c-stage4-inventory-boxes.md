# Stage 4 inventory: boxes in `tools/move_editor/app.py` and `key_actions.py`

Read-only inventory for the C port of the move editor (Stage 4, boxes section: the hitbox editor bar and the box
commands). Nothing in the repository was changed, no tests were run, and no program was started.

Sources, all read line by line:

- `tools/move_editor/app.py` 1386-1452 (the hitbox half of `_build_centre`; 1324-1385 belongs to the canvas section,
  and the method is counted once, in the canvas file) and 3774-3963.
- `tools/move_editor/key_actions.py` 245-387 (box keys, layers, and zoom keys; see open question 8).
- Cross-checks: `app.py` 161-173 (`BOX_SLOT_ORDER`, `THROW_PROX_LABEL`), 420-427 and 491-499 and 527-541 (state and
  variable creation), 622 (`_suppress_callbacks`), 661-669 (key dispatch), 822 (`_wire_field`), 1028-1056 (menu wiring),
  1395-1450 (callers and bindings), 2182 (`_push_undo`), 2930 (`_current_frame`), 2982 (`_sync_frame_to_ui`), 3029
  (its caller), 3170 (`_refresh_timeline`), 3401-3422 (helpers), 3682 (`_ensure_unshared_for_drag`), 5558 (`set_status`).
- `tools/move_editor/key_actions.py` 19-23 and 32-38 (constants and state).
- `tools/move_editor/keymap.py` 74-83 (key table).
- `tools/move_editor/constants.py` 201-202; `field_bits.py` 8, 25, 33, 44; `c_data.py` 282-292, 493, 536.
- `tools/move_editor/tooltip.py` 176-194, 300-313, 396-397, 471-475, 508.
- Callers and tests grepped across `tools/move_editor/` (`app.py`, `key_actions.py`, `keymap.py`, `test_*.py`).

Bare `app.py:NNN` means `tools/move_editor/app.py`. Bare `key_actions.py:NNN` means `tools/move_editor/key_actions.py`.

---

## 0. Method index

Method count for this section: **26** (11 in `app.py` 3774-3963, 15 in `key_actions.py` 245-387). The hitbox part of
`_build_centre` (`app.py` 1386-1452) is a segment of a method counted in the canvas file, so it is not counted here.

| # | Method | File | Span | Lines |
|---|---|---|---|---|
| 1 | `_on_hb_slot_selected` | app.py | 3774-3780 | 7 |
| 2 | `_refresh_hb_slot_selector` | app.py | 3782-3789 | 8 |
| 3 | `_on_push_stance_changed` | app.py | 3791-3796 | 6 |
| 4 | `_sync_hitbox_fields_to_ui` | app.py | 3798-3836 | 39 |
| 5 | `_clone_current_frame_box` | app.py | 3838-3848 | 11 |
| 6 | `_add_box_to_slot` | app.py | 3850-3869 | 20 |
| 7 | `_remove_box_from_slot` | app.py | 3871-3887 | 17 |
| 8 | `_on_hb_id_changed` | app.py | 3889-3907 | 19 |
| 9 | `_on_hb_flags_changed` | app.py | 3909-3926 | 18 |
| 10 | `_on_hb_lift_changed` | app.py | 3928-3931 | 4 |
| 11 | `_on_hb_coords_changed` | app.py | 3933-3962 | 30 |
| 12 | `_frame_slots` | key_actions.py | 245-252 | 8 |
| 13 | `key_box_cycle` | key_actions.py | 254-267 | 14 |
| 14 | `key_box_next` | key_actions.py | 269-270 | 2 |
| 15 | `key_box_prev` | key_actions.py | 272-273 | 2 |
| 16 | `_box_undo` | key_actions.py | 275-285 | 11 |
| 17 | `_nudge_box` | key_actions.py | 287-319 | 33 |
| 18 | `key_box_move` | key_actions.py | 321-327 | 7 |
| 19 | `key_box_resize` | key_actions.py | 329-336 | 8 |
| 20 | `key_box_delete` | key_actions.py | 338-350 | 13 |
| 21 | `key_box_add` | key_actions.py | 352-357 | 6 |
| 22 | `toggle_layer` | key_actions.py | 359-368 | 10 |
| 23 | `key_layer` | key_actions.py | 370-374 | 5 |
| 24 | `_zoom` | key_actions.py | 376-380 | 5 |
| 25 | `key_zoom_in` | key_actions.py | 382-383 | 2 |
| 26 | `key_zoom_out` | key_actions.py | 385-386 | 2 |

Not counted here: `_on_canvas_*` and `_ensure_unshared_for_drag` (canvas section), `_get_slot_raw`, `_set_slot_raw`,
`_resolve_box_for_slot`, `_get_frame_box` (canvas section, `app.py` 3401-3422), `_push_undo` (`app.py` 2182).

---

## 1. Methods

### Segment A. `_build_centre`, hitbox part (`app.py` 1386-1452, not counted here)

- **Span:** 1386-1452. The canvas part, 1324-1385, is in the canvas file.
- **Signature:** part of `def _build_centre(self, parent: ttk.Frame) -> None:` (`app.py` 1324).
- **Effect:** Builds the Hitbox Editor bar: slot selector, box add / remove / clone buttons, HitBox ID, throw and
  body-3 flags, X / Half-W / Y / Half-H numbers, push stance, the share note, and the lift controls.
- **Callers:** `app.py:1255` (the canvas section's caller).
- **Tk calls (verbatim literals):**
  - `hb_frame = ttk.LabelFrame(parent, text="Hitbox Editor (drag edges/corners on the canvas or edit the numbers)", padding=4)`,
    packed `fill="x", pady=3`.
  - Rows `hb_r0` (`pady=(0, 3)`), `hb_r1`, `hb_r2` (`pady=(3, 0)`), `hb_r3` (`pady=(3, 0)`), all `ttk.Frame(hb_frame)`
    packed `fill="x"`.
  - `hb_r0`: `ttk.Label(hb_r0, text="Slot:")`. Then `self.cb_hb_slot = ttk.Combobox(hb_r0, textvariable=self.var_hb_slot_disp,
    values=BOX_SLOT_ORDER, state="readonly", width=34)`. Bound `"<<ComboboxSelected>>"` to `self._on_hb_slot_selected`.
    Tip `FIELD_TOOLTIPS["hb_slot"]`.
  - `hb_r0`: `lbl_note = ttk.Label(hb_r0, textvariable=self.var_hb_slot_note, style="Accent.TLabel",
    font=("Segoe UI", 8, "bold"))`. Tip `FIELD_TOOLTIPS["hb_throw_prox"]`.
  - `hb_r1`: `ttk.Button` "Add Box" (`command=self._add_box_to_slot`), "Remove Box" (`self._remove_box_from_slot`),
    "Clone FrameBox" (`self._clone_current_frame_box`, `padx=(2, 8)`).
  - `hb_r1`: `ttk.Label(hb_r1, text="HitBox ID:")`. `sp_hbid = ttk.Spinbox(hb_r1, from_=0, to=8191,
    textvariable=self.var_hb_id, width=5, command=self._on_hb_id_changed)`. Then
    `self._wire_field(sp_hbid, self.var_hb_id, self._on_hb_id_changed, 0, 8191, "HitBox ID")`.
  - `hb_r1`: `ttk.Checkbutton(text="Throw Box (0x8000)", variable=self.var_hb_throw_bit, command=self._on_hb_flags_changed)`.
  - `hb_r1`: `ttk.Label(text="Body3 Type:")`. `cb_b3 = ttk.Combobox(textvariable=self.var_hb_body3_type,
    values=["0x0000 (Type 4)", "0x2000 (Type 5)", "0x4000 (Type 6)", "0x6000 (Type 7)"], state="readonly", width=15)`.
    Bound `"<<ComboboxSelected>>"` to `lambda _e: self._on_hb_flags_changed()`.
  - `hb_r2`: loop over `[("X:", self.var_hb_x), ("Half-W:", self.var_hb_w), ("Y:", self.var_hb_y), ("Half-H:", self.var_hb_h)]`.
    Each: `ttk.Label(text=lbl)`, then `sp = ttk.Spinbox(hb_r2, from_=-2048, to=2048, textvariable=var, width=6,
    command=self._on_hb_coords_changed)`, then `self._wire_field(sp, var, self._on_hb_coords_changed, -2048, 2048,
    lbl.rstrip(":"))`.
  - `hb_r2`: `ttk.Label(text="Push Stance:")`. `cb_ps = ttk.Combobox(textvariable=self.var_hb_push_stance,
    values=["0: Stand (252)", "1: Crouch (253)", "2: Air (254)", "3: Down (255)"], state="readonly", width=16)`.
    Bound `"<<ComboboxSelected>>"` to `self._on_push_stance_changed`.
  - `hb_r2`: `ttk.Label(textvariable=self.var_hb_share_info, style="Muted.TLabel")`, `padx=4`.
  - `hb_r3`: `ttk.Checkbutton(text="Turned lift", variable=self.var_hb_lift_on, command=self._on_hb_flags_changed)`.
  - `hb_r3`: `ttk.Label(text="Lift:")`. `sp_lift = ttk.Spinbox(hb_r3, from_=0, to=255, textvariable=self.var_hb_lift,
    width=4, command=self._on_hb_lift_changed)`. Then `self._wire_field(sp_lift, self.var_hb_lift,
    self._on_hb_lift_changed, 0, 255, "Lift")`.
  - `hb_r3`: `ttk.Label(textvariable=self.var_hb_lift_note, style="Muted.TLabel")`, `padx=4`.
- **Tooltips:** only two `attach_tooltip` calls in this segment (`cb_hb_slot` and `lbl_note`). The other widgets get their
  tips from the text-keyed map at `tooltip.py:471-475` (`"HitBox ID:"`, `"Throw Box (0x8000)"`, `"Body3 Type:"`,
  `"Turned lift"`, `"Lift:"`, `"X:"`, `"Half-W:"`, `"Y:"`, `"Half-H:"`, `"Push Stance:"`, `"Add Box"`, `"Remove Box"`,
  `"Clone FrameBox"`). That map's application code was not read in this stage.
- **Event fields read:** none (the lambda ignores `_e`).
- **State written:** creation of the `var_hb_*` set at `app.py:527-541` (see the table in section 2).
- **Calls out:** `_wire_field` (`app.py:822`), `attach_tooltip`, `FIELD_TOOLTIPS` (`tooltip.py:155`), `BOX_SLOT_ORDER`
  (`app.py:161`).
- **Number formatting:** none. Literal ranges: HitBox ID 0 to 8191 (`0x1FFF` mask max is 8191), X / Y / Half-W / Half-H
  -2048 to 2048, Lift 0 to 255.
- **Tests:** `test_form_round_trip.py` and `test_editor.py` drive the same variables, not the widgets. No test checks these
  widget options.

---

### 1. `_on_hb_slot_selected` (`app.py` 3774-3780)

- **Span:** 3774-3780 (7 lines).
- **Signature:** `def _on_hb_slot_selected(self, _evt=None) -> None:`
- **Effect:** Choosing a slot in the Slot combobox makes that slot the selected box, loads its numbers into the editor,
  and redraws the canvas.
- **Callers:** bound at `app.py:1395` (`<<ComboboxSelected>>`). No other caller.
- **Tk calls:** none.
- **Bindings:** `self.cb_hb_slot.bind("<<ComboboxSelected>>", self._on_hb_slot_selected)` (`app.py:1395`).
- **Event fields:** `_evt` is not read.
- **State read:** `self.cb_hb_slot.current()` (the combobox index).
- **State written:** `self.var_hb_slot` (`app.py:527`, StringVar, default `"atck_box"`), `self.selected_box_slot`
  (`app.py:420`, default `"atck_box"`).
- **Calls out:** `_sync_hitbox_fields_to_ui` (`app.py:3798`), `_redraw_canvas` (`app.py:3431`).
- **Logic:** If the index is inside `BOX_SLOT_ORDER`, it sets `var_hb_slot` to the slot key at that index. That maps the
  display label back to the key. Then it copies `var_hb_slot` into `selected_box_slot`.
- **Number formatting:** none.
- **Tests:** none call it by name (grep of `test_*.py`). `test_editor.py:445-450` changes the slot through
  `var_hb_slot.set("atck_box2")` and checks the label, so the combobox event path is not exercised.

### 2. `_refresh_hb_slot_selector` (`app.py` 3782-3789)

- **Span:** 3782-3789 (8 lines).
- **Signature:** `def _refresh_hb_slot_selector(self, fb: FrameBox) -> None:`
- **Effect:** Relabels the Slot combobox so `atck_box2` reads as a throw or proximity box when its 0x8000 bit is set, and
  sets the note beside it.
- **Callers:** `_sync_hitbox_fields_to_ui` (`app.py:3804`).
- **Tk calls:** `self.cb_hb_slot.configure(values=labels)`.
- **Event fields:** none.
- **State read:** `fb.atck_box2`, `self.var_hb_slot`.
- **State written:** `self.var_hb_slot_disp` (`app.py:528`), `self.var_hb_slot_note` (`app.py:529`).
- **Calls out:** `THROW_PROX_LABEL` (`app.py:173`, text `"atck_box2 (THROW/PROX 0x8000, not a hitbox)"`).
- **Logic:** Labels are `BOX_SLOT_ORDER` with `atck_box2` replaced by `THROW_PROX_LABEL` when the bit is set. The
  display value is the label at the slot's index, or the raw slot if it is not in `BOX_SLOT_ORDER`. The note is
  `"Throw/proximity box: bit 0x8000 makes the engine ignore it as an attack hitbox."` when the bit is set, else `""`.
- **Number formatting:** none. The bit mask is `0x8000`.
- **Tests:** `test_editor.py:445-450` checks `"THROW/PROX"` in `var_hb_slot_disp`, `"not a hitbox"` in it, `"THROW/PROX"`
  in the combobox `values`, and a non-empty note.

### 3. `_on_push_stance_changed` (`app.py` 3791-3796)

- **Span:** 3791-3796 (6 lines).
- **Signature:** `def _on_push_stance_changed(self, _evt=None) -> None:`
- **Effect:** Choosing a push stance selects the push box and shows the box row of that stance (252 to 255).
- **Callers:** bound at `app.py:1441` (`<<ComboboxSelected>>`).
- **Tk calls:** none.
- **Event fields:** `_evt` is not read.
- **State read:** `self.var_hb_push_stance` (`app.py:540`, StringVar, default `"0: Stand (252)"`).
- **State written:** `self.selected_push_stance` (`app.py:421`, int, default `0`), `self.selected_box_slot`, `self.var_hb_slot`.
- **Calls out:** `_sync_hitbox_fields_to_ui` (`app.py:3798`), `_redraw_canvas` (`app.py:3431`).
- **Logic:** The stance is `int(text.split(":")[0])`, clamped to 0..3 by `max(0, min(3, ...))`.
- **Number formatting:** the stance number is read from the text before the colon. The row number is
  `PUSH_BOX_BASE + stance` (see method 11).
- **Tests:** none by name. No test sets `var_hb_push_stance`.

### 4. `_sync_hitbox_fields_to_ui` (`app.py` 3798-3836)

- **Span:** 3798-3836 (39 lines).
- **Signature:** `def _sync_hitbox_fields_to_ui(self) -> None:`
- **Effect:** Loads the selected box's numbers, flags, lift, and share counts from the data into the hitbox bar, without
  firing the bar's own change handlers.
- **Callers:** `app.py:3029` (in `_sync_frame_to_ui`, 2982), `app.py:3663` (`_on_canvas_lpress`), `app.py:3747`
  (`_on_canvas_ldrag`), `app.py:3779` (`_on_hb_slot_selected`), `app.py:3795` (`_on_push_stance_changed`), `app.py:3961`
  (`_on_hb_coords_changed`), `key_actions.py:263` (`key_box_cycle`), `key_actions.py:316` (`_nudge_box`), and tests
  (see Tests).
- **Tk calls:** none directly. It calls `.set()` on the variables listed under State written.
- **Event fields:** none.
- **State read:** `self._current_frame()` (`app.py:2930`), `self.char_data`, `self.current_action.group`
  (`self.current_action`, may be `None`), `self.current_frame_idx`, `self.selected_box_slot`.
- **State written:** `self._suppress_callbacks` (`app.py:622`, set True and back to False in `try`/`finally`), and these
  variables: `var_hb_id` (`app.py:530`), `var_hb_x` (`531`), `var_hb_w` (`532`), `var_hb_y` (`533`), `var_hb_h` (`534`),
  `var_hb_throw_bit` (`535`), `var_hb_body3_type` (`536`), `var_hb_lift_on` (`537`), `var_hb_lift` (`538`),
  `var_hb_lift_note` (`539`), `var_hb_share_info` (`541`).
- **Calls out:** `_get_frame_box` (`app.py:3401`), `_resolve_box_for_slot` (`app.py:3415`), `_refresh_hb_slot_selector`
  (method 2), `count_frame_box_users`, `count_hit_box_users` (`c_data.py:459`, `471`), `catch2_lift` (`field_bits.py:25`),
  `lift_note` (`field_bits.py:44`).
- **Logic:** If there is no frame or no `char_data`, it returns. Otherwise it reads the box for the selected slot. The
  coordinate fields are set from the box, or 0 when the slot has no box. The throw flag is `atck_box2 & 0x8000`. Body 3
  is `body_box3 & 0x6000`, mapped through `b3_map`. The lift comes from `catch2_lift(catch_box2)`. The share text counts
  the frame-box users and the hit-box users.
- **Number formatting:** `b3_map` keys are `0x0000`, `0x2000`, `0x4000`, `0x6000` and their labels are `"0x0000 (Type 4)"`
  through `"0x6000 (Type 7)"`. Unknown keys fall back to `"0x0000 (Type 4)"`. The share text is the f-string
  `"FrameBox#{fr.box} shared by {fb_users} seqs | HitBox#{hb_idx} by {hb_users} fboxes"`.
- **Tests:** `test_form_round_trip.py:117, 124, 181, 185, 195, 198, 209, 226, 261` and `test_editor.py:446`.

### 5. `_clone_current_frame_box` (`app.py` 3838-3848)

- **Span:** 3838-3848 (11 lines).
- **Signature:** `def _clone_current_frame_box(self) -> None:`
- **Effect:** Copies the current frame's FrameBox row into a new row and points the frame at the copy, so the other frames
  that share the old row keep it.
- **Callers:** button "Clone FrameBox" at `app.py:1405`.
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self._current_frame()`, `self.char_data`.
- **State written:** `fr.box` (the frame's FrameBox index), `self.dirty_data`.
- **Calls out:** `_push_undo` (`app.py:2182`), `clone_frame_box` (`c_data.py:536`), `_sync_frame_to_ui` (`app.py:2982`),
  `_redraw_canvas` (`app.py:3431`), `set_status` (`app.py:5558`).
- **Logic:** Returns if there is no frame or no data. Otherwise it takes an undo snapshot, clones the row, and sets
  `fr.box` to the new index.
- **Number formatting:** the status text is `"Cloned FrameBox into new row #{new_fb} for current frame."`.
- **Tests:** none. No test references `_clone_current_frame_box` or the "Clone FrameBox" button (grep). Already listed as
  an open question in the canvas file's neighbouring notes.

### 6. `_add_box_to_slot` (`app.py` 3850-3869)

- **Span:** 3850-3869 (20 lines).
- **Signature:** `def _add_box_to_slot(self) -> None:`
- **Effect:** Gives the selected slot a new default HitBox row and points the slot at it, keeping the slot's flag bits.
  Refuses for the push box, which always exists.
- **Callers:** button "Add Box" at `app.py:1403`; `key_box_add` (`key_actions.py:357`); tests `test_editor.py:239`.
- **Tk calls:** `messagebox.showinfo("Pushbox", "Pushbox slots (252..255) always exist; edit its coordinates directly.")`
  for the push box.
- **Event fields:** none.
- **State read:** `self._current_frame()`, `self.selected_box_slot`, `self.var_clone_shared` (`app.py:496`, BooleanVar,
  default `True`).
- **State written:** `fr.box` (only if cloned), the frame box's slot bits (through `_set_slot_raw`), `allocate_hit_box`
  appends to `char_data.hit_boxes`, `self.dirty_data`.
- **Calls out:** `_push_undo` (`app.py:2182`), `count_frame_box_users` (`c_data.py:459`), `clone_frame_box`
  (`c_data.py:536`), `HitBox` (`c_data.py:282-292`), `allocate_hit_box` (`c_data.py:493`), `_get_slot_raw` and
  `_set_slot_raw` (`app.py:3406`, `3411`), `BOX_MASK` (`constants.py:202`), `_sync_frame_to_ui`, `_refresh_timeline`
  (`app.py:3170`), `_redraw_canvas`, `set_status`.
- **Logic:** If the slot is not the push box, it takes an undo snapshot. When "Clone Shared on Edit" is on and the row
  has more than one user, it clones the row first. The default box is `HitBox(-40, 28, -55, 22)` for a slot whose name
  contains `"atck"` and `HitBox(0, 26, -50, 30)` for any other slot. The new id replaces the low bits of the slot's word
  (`flags = raw & ~BOX_MASK`, then `flags | new_id`).
- **Number formatting:** the defaults above are the sole numeric literals. `BOX_MASK = 0x1FFF`.
- **Status text:** `f"Added HitBox #{new_id} to {self.selected_box_slot} (FrameBox #{fr.box})."`.
- **Tests:** `test_editor.py:239` calls it directly. No test checks the defaults or the clone branch.

### 7. `_remove_box_from_slot` (`app.py` 3871-3887)

- **Span:** 3871-3887 (17 lines).
- **Signature:** `def _remove_box_from_slot(self) -> None:`
- **Effect:** Empties the selected slot of the current frame's FrameBox (the slot becomes 0). The HitBox row stays in the
  table. Refuses for the push box.
- **Callers:** button "Remove Box" at `app.py:1404`; `key_box_delete` (`key_actions.py:350`).
- **Tk calls:** `messagebox.showinfo("Pushbox", "Pushbox cannot be removed; set w=0, h=0 if needed.")` for the push box.
- **Event fields:** none.
- **State read:** `self._current_frame()`, `self.selected_box_slot`, `self.var_clone_shared`.
- **State written:** `fr.box` (only if cloned), the slot word (set to 0 by `_set_slot_raw`), `self.dirty_data`.
- **Calls out:** `_push_undo`, `count_frame_box_users`, `clone_frame_box`, `_set_slot_raw`, `_sync_frame_to_ui`,
  `_refresh_timeline`, `_redraw_canvas`, `set_status`.
- **Logic:** Same clone-first rule as method 6. The slot is then set to 0.
- **Status text:** `f"Cleared {self.selected_box_slot} on FrameBox #{fr.box}."`.
- **Number formatting:** none.
- **Tests:** none direct. Reached only through `key_box_delete` (method 20).

### 8. `_on_hb_id_changed` (`app.py` 3889-3907)

- **Span:** 3889-3907 (19 lines).
- **Signature:** `def _on_hb_id_changed(self) -> None:`
- **Effect:** Points the selected slot at the HitBox row typed in the HitBox ID box, adding empty rows if the number is past
  the end of the table.
- **Callers:** Spinbox `command=` at `app.py:1408`; `_wire_field` at `app.py:1410` (Enter, focus-out, and arrow steps).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.var_hb_id` (`app.py:530`, IntVar, default `0`), `self.var_clone_shared`, `self._suppress_callbacks`.
- **State written:** `char_data.hit_boxes` (gets `HitBox()` appended while `new_id >= len(...)`), `fr.box` (only if cloned),
  the slot word, `self.dirty_data`.
- **Calls out:** `_push_undo`, `count_frame_box_users`, `clone_frame_box`, `HitBox` (`c_data.py:282-292`),
  `_get_slot_raw`, `_set_slot_raw`, `BOX_MASK`, `_sync_frame_to_ui`, `_refresh_timeline`, `_redraw_canvas`.
- **Logic:** Returns if callbacks are suppressed, if there is no data or frame, or if the slot is the push box. It takes an
  undo snapshot, then `new_id = max(0, int(var_hb_id.get())) & BOX_MASK`. It appends default `HitBox()` rows until
  `new_id` is in range. It clones the frame row if needed, then writes `flags | new_id` into the slot.
- **Number formatting:** `BOX_MASK = 0x1FFF` (8191), the same max as the spinbox. Negative numbers become 0.
- **Tests:** none direct. No test calls `_on_hb_id_changed` by name.

### 9. `_on_hb_flags_changed` (`app.py` 3909-3926)

- **Span:** 3909-3926 (18 lines).
- **Signature:** `def _on_hb_flags_changed(self) -> None:`
- **Effect:** Writes the Throw Box flag, the Body3 type, and the lift onto the current frame's FrameBox row.
- **Callers:** Throw checkbox `command=` (`app.py:1412`); Body3 combobox (`app.py:1422` lambda); "Turned lift" checkbox
  (`app.py:1446`); `_on_hb_lift_changed` (method 10); tests `test_form_round_trip.py` (many lines, see Tests).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.var_hb_throw_bit` (`app.py:535`, BooleanVar, default `False`), `self.var_hb_body3_type` (`app.py:536`,
  StringVar, default `"0x0000 (Type 4)"`), `self.var_hb_lift_on` (`app.py:537`, BooleanVar, default `False`), `self.var_hb_lift`
  (`app.py:538`, IntVar, default `0`), `self.var_clone_shared`, `self._suppress_callbacks`.
- **State written:** `fr.box` (only if cloned), `fb.atck_box2` (bit 0x8000), `fb.body_box3` (bits 0x6000), `fb.catch_box2`
  (the lift word), `self.dirty_data`.
- **Calls out:** `_push_undo`, `count_frame_box_users`, `clone_frame_box`, `merge_bits` (`field_bits.py:8`),
  `with_catch2_lift` (`field_bits.py:33`), `_sync_frame_to_ui`, `_redraw_canvas`.
- **Logic:** Returns if callbacks are suppressed, if there is no data or frame. It takes an undo snapshot, clones if needed,
  then:
  - `atck_box2 = merge_bits(atck_box2, 0x8000 if throw else 0, 0x8000)`.
  - `b3_hi = int(body3_type.split()[0], 16)`, then `body_box3 = merge_bits(body_box3, b3_hi, 0x6000)`.
  - `lift = max(0, min(255, int(var_hb_lift.get()))) if var_hb_lift_on.get() else None`, then
    `catch_box2 = with_catch2_lift(catch_box2, lift)`.
- **Number formatting:** masks `0x8000` (throw), `0x6000` (body 3 type), lift clamped to 0..255. The body-3 value is parsed
  from the leading hex token (`"0x2000"` becomes 8192).
- **Tests:** `test_form_round_trip.py:118, 127, 182, 188, 191, 212, 241` (and the lift route at 233). The
  throw bit is set at `test_form_round_trip.py:125`.

### 10. `_on_hb_lift_changed` (`app.py` 3928-3931)

- **Span:** 3928-3931 (4 lines).
- **Signature:** `def _on_hb_lift_changed(self) -> None:`
- **Effect:** Applies the Lift number only while "Turned lift" is ticked. Otherwise the number waits until the box is ticked.
- **Callers:** Lift spinbox `command=` (`app.py:1448`); `_wire_field` at `app.py:1450`.
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.var_hb_lift_on` (`app.py:537`).
- **State written:** none directly. It calls `_on_hb_flags_changed` (method 9) when the lift is on.
- **Calls out:** `_on_hb_flags_changed`.
- **Number formatting:** none. The docstring says the number "waits" when unticked.
- **Tests:** `test_form_round_trip.py:233`.

### 11. `_on_hb_coords_changed` (`app.py` 3933-3962)

- **Span:** 3933-3962 (30 lines).
- **Signature:** `def _on_hb_coords_changed(self) -> None:`
- **Effect:** Writes the X, Half-W, Y, and Half-H numbers into the selected HitBox row, or into the push-box row for the
  chosen stance.
- **Callers:** coordinate spinboxes `command=` and `_wire_field` at `app.py:1428` and `1430`.
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self._current_frame()`, `self.selected_box_slot`, `self.selected_push_stance`, `self.var_hb_x` (`app.py:531`),
  `var_hb_w` (`532`), `var_hb_y` (`533`), `var_hb_h` (`534`), `self.var_clone_shared`, `self._suppress_callbacks`.
- **State written:** `fr.box` (only if cloned), the slot word (new id after a hit-box clone), `char_data.hit_boxes[hb_idx]`
  (`x`, `w`, `y`, `h`), `self.dirty_data`.
- **Calls out:** `_push_undo`, `count_frame_box_users`, `clone_frame_box`, `count_hit_box_users` (`c_data.py:471`),
  `allocate_hit_box` (`c_data.py:493`), `HitBox.clone()`, `_get_slot_raw`, `_set_slot_raw`, `PUSH_BOX_BASE`
  (`constants.py:201`), `_sync_hitbox_fields_to_ui`, `_redraw_canvas`.
- **Logic:** Returns if callbacks are suppressed, if there is no data or frame. It takes an undo snapshot. For a normal slot:
  it clones the frame row if needed, reads `hb_idx = raw & BOX_MASK`, and returns if `hb_idx <= 0` (the undo snapshot
  stays). If the hit box has more than one user and cloning is on, it allocates a clone, writes its id into the slot, and
  uses it. For the push box, `hb_idx = PUSH_BOX_BASE + selected_push_stance`. Then it writes `x = int(...)`,
  `w = max(0, int(...))`, `y = int(...)`, `h = max(0, int(...))`.
- **Number formatting:** `PUSH_BOX_BASE = 0x7E0 // 8 = 252`, so the push rows are 252 to 255. Half-W and Half-H are clamped
  at 0. X and Y keep their sign.
- **Tests:** none direct. No test calls `_on_hb_coords_changed` (grep). Coordinates are checked only through the
  `_redraw_canvas` and shared-row paths in other tests.

---

### 12. `_frame_slots` (`key_actions.py` 245-252)

- **Span:** 245-252 (8 lines).
- **Signature:** `def _frame_slots(self) -> List[str]:`
- **Effect:** Lists the slots that hold a box on the current frame, in the layer bar's order. The push box is always listed.
- **Callers:** `key_box_cycle` (`key_actions.py:256`); tests `test_keyboard2.py:351`, `test_polish14.py:285`, `:289`.
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self._current_frame()`, `self._get_frame_box(fr.box)`, `self.char_data`, `self._get_slot_raw`.
- **State written:** none.
- **Calls out:** `BOX_SLOT_ORDER` (lazy import from `.app` at `key_actions.py:251`, to avoid a cycle), `BOX_MASK`.
- **Logic:** Returns `[]` when there is no frame or no data. Otherwise keeps each slot in `BOX_SLOT_ORDER` where it is
  `"push_box"` or its masked raw id is greater than 0.
- **Number formatting:** `BOX_MASK = 0x1FFF`.
- **Tests:** `test_keyboard2.py:351`, `test_polish14.py:285-289`.

### 13. `key_box_cycle` (`key_actions.py` 254-267)

- **Span:** 254-267 (14 lines).
- **Signature:** `def key_box_cycle(self, delta: int) -> None:`
- **Effect:** Tab and Shift+Tab make the next or previous box of the frame the selected one.
- **Callers:** `key_box_next` (`key_actions.py:270`, delta 1), `key_box_prev` (`key_actions.py:273`, delta -1).
- **Tk calls:** none.
- **Event fields:** none read here. The keys arrive through `keymap` (see section 0).
- **State read:** `self.selected_box_slot`, `self._current_frame()`, `self._get_frame_box`.
- **State written:** `self.selected_box_slot`, `self.var_hb_slot` (`app.py:527`).
- **Calls out:** `_frame_slots` (method 12), `_sync_hitbox_fields_to_ui` (`app.py:3798`), `_redraw_canvas`, `_resolve_box_for_slot`
  (`app.py:3415`), `set_status`.
- **Logic:** Returns if no slot exists. Current index is the selected slot's index in `slots`, or `-1` when going forward
  and `0` when going back if the selected slot is not in the list. The new slot is `slots[(cur + delta) % len(slots)]`.
- **Status text:** `f"Selected {slot} (HitBox #{idx}); box {slots.index(slot) + 1} of {len(slots)}."`.
- **Number formatting:** the status shows a 1-based index.
- **Tests:** `test_keyboard2.py:338-357` sets `var_hb_slot` and checks the slot order from `_frame_slots`.

### 14. `key_box_next` (`key_actions.py` 269-270)

- **Span:** 269-270 (2 lines).
- **Signature:** `def key_box_next(self) -> None:`
- **Effect:** Tab: selects the next box of the frame.
- **Callers:** dispatch `"box_next": self.key_box_next` (`app.py:661`); menu "Next Box" (`app.py:1038`).
- **Tk calls / event fields / state:** none beyond method 13.
- **Calls out:** `key_box_cycle(1)`.
- **Tests:** `test_keyboard2.py:338-357` (through the slot order).

### 15. `key_box_prev` (`key_actions.py` 272-273)

- **Span:** 272-273 (2 lines).
- **Signature:** `def key_box_prev(self) -> None:`
- **Effect:** Shift+Tab: selects the previous box of the frame.
- **Callers:** dispatch `"box_prev": self.key_box_prev` (`app.py:662`); menu "Previous Box" (`app.py:1039`).
- **Calls out:** `key_box_cycle(-1)`.
- **Tests:** `test_keyboard2.py:338-357` (through the slot order).

### 16. `_box_undo` (`key_actions.py` 275-285)

- **Span:** 275-285 (11 lines).
- **Signature:** `def _box_undo(self, what: str) -> None:`
- **Effect:** Makes one undo step for a burst of presses of the same kind on the same box, so a quick run of arrow presses
  undoes as one.
- **Callers:** `_nudge_box` (`key_actions.py:299`) only.
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.current_frame_idx`, `self.selected_box_slot`, `self._box_burst`, `self.undo_stack`.
- **State written:** `self._box_burst` (`key_actions.py:33`, typed as `Optional[Tuple[object, float, Tuple[int, str, str]]]`,
  default `None`).
- **Calls out:** `time.monotonic()`, `_push_undo` (`app.py:2182`), `BURST_SECONDS` (`key_actions.py:19`, `1.0`).
- **Logic:** The burst key is `(frame, slot, what)`. A press extends the burst when the top of the undo stack is the snapshot
  from the last press, the key matches, and less than `BURST_SECONDS` has passed. Otherwise it pushes a new snapshot and
  starts a new burst.
- **Number formatting:** `BURST_SECONDS = 1.0`.
- **Tests:** none by name. Reached through `key_box_move` and `key_box_resize` (`test_keyboard2.py` 338-535 range).

### 17. `_nudge_box` (`key_actions.py` 287-319)

- **Span:** 287-319 (33 lines).
- **Signature:** `def _nudge_box(self, dx: int, dy: int, dw: int, dh: int, what: str) -> bool:`
- **Effect:** Moves the selected box by dx, dy, or resizes it by dw and dh (half-width and half-height), then redraws and
  reports its new numbers. Returns False when the slot has no box.
- **Callers:** `key_box_move` (`key_actions.py:327`), `key_box_resize` (`key_actions.py:336`), menu lambdas
  (`app.py:1046`, `1049`).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self._current_frame()`, `self.selected_box_slot`, `self.var_face_right` (`app.py:493`, BooleanVar,
  default `True`), `self._drag_cloned_done`.
- **State written:** `self._drag_cloned_done` (set False at 300, and again at 302), `fr.box` (through the clone in
  `_ensure_unshared_for_drag`), the box's `x`, `y`, `w`, `h`, `self.dirty_data`.
- **Calls out:** `_resolve_box_for_slot` (`app.py:3415`), `_box_undo` (method 16), `_ensure_unshared_for_drag`
  (`app.py:3682`, canvas section), `_get_frame_box`, `_sync_hitbox_fields_to_ui` (`app.py:3798`), `_redraw_canvas`,
  `set_status`.
- **Logic:** Returns False with a status message if the slot has no box (`hb is None or idx <= 0`). Otherwise it takes the
  burst undo, clones the box if shared (through `_ensure_unshared_for_drag`), then re-resolves the box. Then:
  - If `dx`: `hb.x += -dx if face_right else dx`.
  - If `dy`: `hb.y += -dy if slot == "push_box" else dy`.
  - If `dw`: `hb.w = max(1, hb.w + dw)`.
  - If `dh`: `hb.h = max(1, hb.h + dh)`.
- **Number formatting:** Face Right mirrors `x` only. The push box's `y` is negated (the push box's y axis is flipped).
  Width and height are never below 1.
- **Status text:** `f"{slot} (HitBox #{idx}): x {hb.x}, y {hb.y}, half-width {hb.w}, half-height {hb.h}."`.
- **Tests:** `test_keyboard2.py:451` sets `var_clone_shared` True and exercises a shared box. Otherwise through the
  `test_keyboard2.py` 338-535 range.

### 18. `key_box_move` (`key_actions.py` 321-327)

- **Span:** 321-327 (7 lines).
- **Signature:** `def key_box_move(self) -> None:`
- **Effect:** Arrow keys move the selected box 1 unit, or 8 with Shift, in the arrow's direction on the screen.
- **Callers:** dispatch `"box_move": self.key_box_move` (`app.py:663`). Key table `box_move` (`keymap.py:76`, Arrows).
- **Tk calls:** none.
- **Event fields:** `self._key_ctx[0]` (the keysym, `app.py:745`), and `self._key_shift()` (`key_actions.py:37-38`, reads the
  state bit `0x1`).
- **State read:** `self._key_ctx`.
- **State written:** none directly. Calls `_nudge_box`.
- **Calls out:** `ARROW_DELTA` (`key_actions.py:23`), `STEP` (`key_actions.py:20`), `STEP_BIG` (`key_actions.py:21`), `_nudge_box`.
- **Logic:** The keysym maps through `ARROW_DELTA` to `(dx, dy)` in screen units. If the keysym is not an arrow, it returns.
  The step is `STEP_BIG` with Shift, else `STEP`.
- **Number formatting:** `STEP = 1`, `STEP_BIG = 8`. `ARROW_DELTA` is `Left (-1, 0)`, `Right (1, 0)`, `Up (0, -1)`,
  `Down (0, 1)`.
- **Tests:** `test_keyboard2.py` 338-535 range (box keys).

### 19. `key_box_resize` (`key_actions.py` 329-336)

- **Span:** 329-336 (8 lines).
- **Signature:** `def key_box_resize(self) -> None:`
- **Effect:** Alt+arrows widen or narrow the box (Left and Right change the half-width) and make it taller or shorter (Down
  and Up change the half-height), 1 unit each, or 8 with Shift, keeping the box centred.
- **Callers:** dispatch `"box_resize": self.key_box_resize` (`app.py:664`). Key table `box_resize` (`keymap.py:77-79`, Alt+Arrows).
- **Tk calls:** none.
- **Event fields:** `self._key_ctx[0]`, `self._key_shift()`.
- **State read:** `self._key_ctx`.
- **State written:** none directly. Calls `_nudge_box`.
- **Calls out:** `ARROW_DELTA`, `STEP`, `STEP_BIG`, `_nudge_box`.
- **Logic:** Same arrow map as method 18. Passes `(0, 0, d[0] * n, d[1] * n)` to `_nudge_box`, so the `d[0]` value changes
  the half-width and `d[1]` the half-height.
- **Number formatting:** same as method 18.
- **Tests:** `test_keyboard2.py` 338-535 range (box keys).

### 20. `key_box_delete` (`key_actions.py` 338-350)

- **Span:** 338-350 (13 lines).
- **Signature:** `def key_box_delete(self) -> None:`
- **Effect:** Delete takes the selected box off the frame's slot. The HitBox row stays in the file, as the Remove Box button
  does. Refuses for the push box and for an empty slot.
- **Callers:** dispatch `"box_delete": self.key_box_delete` (`app.py:665`); menu "Remove Box" (`app.py:1041`). Key table
  `box_delete` (`keymap.py:80`, Delete).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.selected_box_slot`, `self._current_frame()`, `self._get_frame_box`, `self._get_slot_raw`.
- **State written:** none directly. Calls `_remove_box_from_slot` (method 7).
- **Calls out:** `set_status`, `BOX_MASK`, `_remove_box_from_slot`.
- **Logic:** If the slot is the push box, it reports that it cannot be removed. If the slot's masked id is 0, it reports
  that the slot is empty. Otherwise it calls `_remove_box_from_slot`.
- **Status text:** `"The pushbox cannot be removed; set its width and height to 0 if needed."` and
  `f"{self.selected_box_slot} has no box on this frame."`.
- **Tests:** none by name.

### 21. `key_box_add` (`key_actions.py` 352-357)

- **Span:** 352-357 (6 lines).
- **Signature:** `def key_box_add(self) -> None:`
- **Effect:** Insert puts a new default box in the selected slot, replacing its existing box, as the Add Box button does.
- **Callers:** dispatch `"box_add": self.key_box_add` (`app.py:666`); menu "Add Box" (`app.py:1040`). Key table `box_add`
  (`keymap.py:81`, Insert).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.selected_box_slot`.
- **State written:** none directly. Calls `_add_box_to_slot` (method 6).
- **Calls out:** `set_status`, `_add_box_to_slot`.
- **Status text:** `"The pushbox always exists; edit its numbers or move it with the arrows."` for the push box.
- **Tests:** none by name.

### 22. `toggle_layer` (`key_actions.py` 359-368)

- **Span:** 359-368 (10 lines).
- **Signature:** `def toggle_layer(self, n: int) -> None:`
- **Effect:** Shows or hides layer `n` (1 to 8), numbered in the order of the layer bar.
- **Callers:** `key_layer` (`key_actions.py:374`); menu lambda `lambda n=n: self.toggle_layer(n)` (`app.py:1055`).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.var_show_layer[slot]` (`app.py:497-499`, dict of BooleanVar, all `True` by default).
- **State written:** `self.var_show_layer[slot]` (its value is inverted).
- **Calls out:** `BOX_SLOT_ORDER` (lazy import from `.app`, `key_actions.py:361`), `_redraw_canvas`, `set_status`.
- **Logic:** Returns if `n` is outside `1..len(BOX_SLOT_ORDER)` (1..8). Otherwise it inverts the slot's variable, redraws,
  and reports.
- **Status text:** `f"Layer {n} ({slot}): {'shown' if var.get() else 'hidden'}."`.
- **Number formatting:** `n` is 1-based. The layer bar has 8 slots (`app.py:161-170`).
- **Tests:** none by name.

### 23. `key_layer` (`key_actions.py` 370-374)

- **Span:** 370-374 (5 lines).
- **Signature:** `def key_layer(self) -> None:`
- **Effect:** Keys 1 to 8 show or hide that layer.
- **Callers:** dispatch `"layer_toggle": self.key_layer` (`app.py:667`). Key table `layer_toggle` (`keymap.py:82`, `<Key-1>` to
  `<Key-8>`).
- **Tk calls:** none.
- **Event fields:** `self._key_ctx[0]` (the keysym).
- **State read:** `self._key_ctx`.
- **State written:** none directly. Calls `toggle_layer`.
- **Logic:** If the keysym is a digit, it calls `toggle_layer(int(k))`. Other keys do nothing.
- **Number formatting:** the digit is read as the layer number.
- **Tests:** none by name.

### 24. `_zoom` (`key_actions.py` 376-380)

- **Span:** 376-380 (5 lines).
- **Signature:** `def _zoom(self, delta: int) -> None:`
- **Effect:** Changes the canvas zoom by `delta`, clamped to 1..8, and redraws.
- **Callers:** `key_zoom_in` (`key_actions.py:383`, `+1`), `key_zoom_out` (`key_actions.py:386`, `-1`).
- **Tk calls:** none.
- **Event fields:** none.
- **State read:** `self.var_zoom` (`app.py:491`, IntVar, default `3`).
- **State written:** `self.var_zoom` (IntVar).
- **Calls out:** `ZOOM_MIN`, `ZOOM_MAX` (`key_actions.py:22`, `1` and `8`), `_redraw_canvas`, `set_status`.
- **Logic:** `z = max(ZOOM_MIN, min(ZOOM_MAX, int(self.var_zoom.get() or 3) + delta))`. The `or 3` covers an empty value.
- **Status text:** `f"Zoom {z}."`.
- **Number formatting:** clamp range `1..8`. Default zoom `3`.
- **Tests:** `test_keyboard2.py:515-531` (sets `var_zoom` and checks clamps at `ZOOM_MAX` and `ZOOM_MIN`).

### 25. `key_zoom_in` (`key_actions.py` 382-383)

- **Span:** 382-383 (2 lines).
- **Signature:** `def key_zoom_in(self) -> None:`
- **Effect:** `+`, numpad `+`, or `=` zooms the canvas in by one step.
- **Callers:** dispatch `"zoom_in": self.key_zoom_in` (`app.py:668`); menu "Zoom In" (`app.py:1028`). Key table `zoom_in`
  (`keymap.py:82-83`: `<plus>`, `<KP_Add>`, `<equal>`).
- **Calls out:** `_zoom(1)`.
- **Tests:** `test_keyboard2.py:515-531`.

### 26. `key_zoom_out` (`key_actions.py` 385-386)

- **Span:** 385-386 (2 lines).
- **Signature:** `def key_zoom_out(self) -> None:`
- **Effect:** `-` or numpad `-` zooms the canvas out by one step.
- **Callers:** dispatch `"zoom_out": self.key_zoom_out` (`app.py:669`); menu "Zoom Out" (`app.py:1029`). Key table `zoom_out`
  (`keymap.py:83`: `<minus>`, `<KP_Subtract>`).
- **Calls out:** `_zoom(-1)`.
- **Tests:** `test_keyboard2.py:515-531`.

---

## 2. Constants, state and helpers

Constants:

| Name | Value | Where |
|---|---|---|
| `BOX_SLOT_ORDER` | 8 slots: `atck_box`, `atck_box2`, `body_box0`..`body_box3`, `catch_box`, `push_box` | `app.py:161-170` |
| `THROW_PROX_LABEL` | `"atck_box2 (THROW/PROX 0x8000, not a hitbox)"` | `app.py:173` |
| `PUSH_BOX_BASE` | `0x7E0 // 8` (252) | `constants.py:201` |
| `BOX_MASK` | `0x1FFF` | `constants.py:202` |
| `BURST_SECONDS` | `1.0` | `key_actions.py:19` |
| `STEP` / `STEP_BIG` | `1` / `8` | `key_actions.py:20-21` |
| `ZOOM_MIN` / `ZOOM_MAX` | `1` / `8` | `key_actions.py:22` |
| `ARROW_DELTA` | Left `(-1, 0)`, Right `(1, 0)`, Up `(0, -1)`, Down `(0, 1)` | `key_actions.py:23` |

Instance state created for this section (creation site and default):

| Name | Created at | Default |
|---|---|---|
| `selected_box_slot` | `app.py:420` | `"atck_box"` |
| `selected_push_stance` | `app.py:421` | `0` |
| `_drag_cloned_done` | `app.py:427` | `False` |
| `_suppress_callbacks` | `app.py:622` | `False` |
| `var_hb_slot` | `app.py:527` | `"atck_box"` (StringVar) |
| `var_hb_slot_disp` | `app.py:528` | `"atck_box"` (StringVar) |
| `var_hb_slot_note` | `app.py:529` | `""` (StringVar) |
| `var_hb_id` | `app.py:530` | `0` (IntVar) |
| `var_hb_x`, `var_hb_w`, `var_hb_y`, `var_hb_h` | `app.py:531-534` | `0` (IntVar) |
| `var_hb_throw_bit` | `app.py:535` | `False` (BooleanVar) |
| `var_hb_body3_type` | `app.py:536` | `"0x0000 (Type 4)"` (StringVar) |
| `var_hb_lift_on` | `app.py:537` | `False` (BooleanVar) |
| `var_hb_lift` | `app.py:538` | `0` (IntVar) |
| `var_hb_lift_note` | `app.py:539` | `""` (StringVar) |
| `var_hb_push_stance` | `app.py:540` | `"0: Stand (252)"` (StringVar) |
| `var_hb_share_info` | `app.py:541` | `""` (StringVar) |
| `var_face_right` | `app.py:493` | `True` (BooleanVar) |
| `var_clone_shared` | `app.py:496` | `True` (BooleanVar) |
| `var_show_layer` | `app.py:497-499` | dict of 8 BooleanVar, all `True` |
| `var_zoom` | `app.py:491` | `3` (IntVar) |
| `_key_ctx` | `key_actions.py:32` (annotated, `(keysym, state)`, default `("", 0)`) | `("", 0)` |
| `_box_burst` | `key_actions.py:33` (annotated) | `None` |

Helpers called by this section (defined outside the section):

| Helper | Where |
|---|---|
| `_get_frame_box`, `_get_slot_raw`, `_set_slot_raw`, `_resolve_box_for_slot` | `app.py:3401`, `3406`, `3411`, `3415` (canvas section) |
| `_push_undo` | `app.py:2182` |
| `_current_frame` | `app.py:2930` |
| `_sync_frame_to_ui` | `app.py:2982` |
| `_refresh_timeline` | `app.py:3170` |
| `_redraw_canvas` | `app.py:3431` (canvas section) |
| `_ensure_unshared_for_drag` | `app.py:3682` (canvas section) |
| `_wire_field` | `app.py:822` |
| `set_status` | `app.py:5558` |
| `_key_shift` | `key_actions.py:37-38` |
| `merge_bits` | `field_bits.py:8` |
| `catch2_lift` | `field_bits.py:25` |
| `with_catch2_lift` | `field_bits.py:33` |
| `lift_note` | `field_bits.py:44` |
| `HitBox` | `c_data.py:282-292` |
| `count_frame_box_users` | `c_data.py:459` |
| `count_hit_box_users` | `c_data.py:471` |
| `allocate_hit_box` | `c_data.py:493` |
| `clone_frame_box` | `c_data.py:536` |

Key table (`keymap.py:74-83`): `box_next` `<Tab>`; `box_prev` `<Shift-Tab>`, `<ISO_Left_Tab>`; `box_move` `<Left>`,
`<Right>`, `<Up>`, `<Down>`; `box_resize` `<Alt-Left>`, `<Alt-Right>`, `<Alt-Up>`, `<Alt-Down>`; `box_delete` `<Delete>`;
`box_add` `<Insert>`; `layer_toggle` `<Key-1>`..`<Key-8>`; `zoom_in` `<plus>`, `<KP_Add>`, `<equal>`; `zoom_out` `<minus>`,
`<KP_Subtract>`.

Menu wiring (`app.py:1028-1056`): Zoom In (1028), Zoom Out (1029), Next Box (1038), Previous Box (1039), Add Box (1040),
Remove Box (1041), Move left/right/up/down (1046, `_nudge_box` lambda), Narrow/Widen/Shorten/Heighten (1049), layer items
`f"layer_{n}"` (1055, `toggle_layer` lambda), "Toggle Layer" cascade (1056).

Tooltip keys used by this section (`tooltip.py`):

- Set with `attach_tooltip` in `_build_centre` segment A: `hb_slot`, `hb_throw_prox`.
- Text-keyed map (`tooltip.py:471-475`): `hb_slot`, `hb_add`, `hb_remove`, `hb_clone`, `hb_id`, `hb_throw`, `hb_body3`,
  `hb_lift_on`, `hb_lift`, `hb_x`, `hb_w`, `hb_y`, `hb_h`, `hb_push`.
- Layer tips (`tooltip.py:300-307`): `layer_atk`, `layer_atk2`, `layer_body0`..`layer_body3`, `layer_catch_box`,
  `layer_push_box`. These are used by `_build_centre` (canvas section).
- Other keys with text in this section: `hb_add` (`tooltip.py:308`), `hb_remove` (309), `hb_clone` (310), `hb_share_info`
  (311), `hb_slot_note` (312), `hb_lift_note` (313).
- `FIELD_TOOLTIPS` entries for the box fields: `tooltip.py:182-194`. `READ_BY` entries: `tooltip.py:396-397`.
  `VAR_ALIASES`: `tooltip.py:508` (`hb_slot_disp` maps to `hb_slot`).

Hard-coded literals (not in constants):

- Default boxes: `HitBox(-40, 28, -55, 22)` for `atck` slots, `HitBox(0, 26, -50, 30)` for other slots (`app.py:3861`).
- Limits in `_wire_field` and spinboxes: HitBox ID 0..8191 (`app.py:1408`, `1410`); X, Half-W, Y, Half-H -2048..2048
  (`app.py:1428`, `1430`); Lift 0..255 (`app.py:1448`, `1450`).
- Labels: the 8 layer names are mapped in `_build_centre` (canvas section). Throw checkbox "Throw Box (0x8000)" (`app.py:1412`).
- Messages: `"Pushbox slots (252..255) always exist; edit its coordinates directly."` (`app.py:3855`),
  `"Pushbox cannot be removed; set w=0, h=0 if needed."` (`app.py:3876`), `"The pushbox cannot be removed; set its width
  and height to 0 if needed."` (`key_actions.py:341`), `"The pushbox always exists; edit its numbers or move it with the
  arrows."` (`key_actions.py:355`).

---

## 3. Cross-section calls and untested methods

Calls from this section into other sections:

- To the canvas section: `_redraw_canvas` (`app.py:3431`), `_ensure_unshared_for_drag` (`app.py:3682`), `_get_frame_box`,
  `_get_slot_raw`, `_set_slot_raw`, `_resolve_box_for_slot` (`app.py:3401-3415`).
- To the inspector and frame sections: `_current_frame` (`app.py:2930`), `_sync_frame_to_ui` (`app.py:2982`),
  `_refresh_timeline` (`app.py:3170`), `_push_undo` (`app.py:2182`).
- To the view and layer code: `_build_centre` (segment A) and the layer tips.

Calls into this section from other sections:

- `_sync_hitbox_fields_to_ui` is called from `_sync_frame_to_ui` (`app.py:3029`) and from the canvas handlers
  (`app.py:3663`, `3747`), so frame sync and canvas drag reach it.
- `_nudge_box` is called from the Move and Resize menu lambdas (`app.py:1046`, `1049`).
- `toggle_layer` is called from the Layer menu lambda (`app.py:1055`).

Methods with no direct test (grep of `test_*.py` for the method name finds nothing):

- `_on_hb_slot_selected` (only `var_hb_slot` is set in tests).
- `_on_push_stance_changed`.
- `_clone_current_frame_box`.
- `_remove_box_from_slot` (reached only through `key_box_delete`).
- `_on_hb_id_changed`.
- `_on_hb_coords_changed`.
- `key_box_move`, `key_box_resize`, `key_box_delete`, `key_box_add` (only through the `test_keyboard2.py` 338-535 range).
- `toggle_layer`, `key_layer`.

---

## 4. Open questions

1. `_on_hb_coords_changed` (`app.py:3939`) calls `_push_undo()` before the early return at 3946 (`if hb_idx <= 0: return`).
   A coordinate edit on an empty slot therefore leaves an undo step that changes nothing.
2. The push-box branch (`app.py:3953-3955`) writes `hit_boxes[PUSH_BOX_BASE + selected_push_stance]` with no length check.
   Whether `hit_boxes` always holds at least 256 rows is not verified here.
3. `int(self.var_hb_id.get())` (`app.py:3896`) and the four `int(var.get())` calls in `_on_hb_coords_changed` (`app.py:3956-3959`)
   have no guard for a Tk error on an empty or non-numeric value. Whether `_wire_field` (`app.py:822`) prevents this was not read
   in this stage.
4. `_on_hb_id_changed` (`app.py:3896-3898`) appends default `HitBox()` rows up to the typed id. Typing 8191 therefore
   appends up to 8191 rows. Whether that growth is intended is not stated in the code.
5. `_on_hb_slot_selected` (`app.py:3774`) depends on the combobox index. No test fires `<<ComboboxSelected>>` for it.
6. `_nudge_box` (`key_actions.py:300`, `302`) sets `_drag_cloned_done = False` twice with one clone call between them. The
   second write is redundant or intended; the code does not say which.
7. `_frame_slots` (`key_actions.py:251`) and `toggle_layer` (`key_actions.py:361`) import `BOX_SLOT_ORDER` lazily from
   `.app` to avoid an import cycle. This is a design note, not a defect.
8. `_zoom`, `key_zoom_in`, and `key_zoom_out` (`key_actions.py` 376-386) are view controls. They sit in this section's
   `key_actions.py` range by the inventory's split. Placement is for the orchestrator to decide.
9. `_clone_current_frame_box` has no test.
10. `_refresh_hb_slot_selector` is called only from `_sync_hitbox_fields_to_ui`. The text-keyed tooltip map
    (`tooltip.py:471-475`) and its application code were not read in this stage.
11. `_build_centre` segment A (`app.py` 1386-1452) and `_build_centre` segment in the canvas file (1324-1385) form one method.
    The canvas file counts it once. Confirm that this section's 26-method count does not include it.
