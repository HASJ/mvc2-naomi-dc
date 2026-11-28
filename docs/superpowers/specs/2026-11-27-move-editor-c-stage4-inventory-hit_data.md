# Stage 4 inventory: hit data in `tools/move_editor/app.py`

Read-only inventory for the C port of the move editor (Stage 4, hit_data section: the methods that read a HIT_DATA entry
into the inspector controls, write inspector edits back into it, and sync the whiff, bounce and preset state around it).
Nothing in the repository was changed, no tests were run, and no program was started.

Sources, all read in this stage:

- `tools/move_editor/app.py` 3968-4249 (the eight methods below), read in full.
- `tools/move_editor/app.py` 1478-1697 and 1948, 2176, 2277, 2675-2713, 2882, 4965 (callers, grep and read).
- `tools/move_editor/app.py` 544-618 and 352-395 (variable and state creation sites, grep only for exact lines).
- `tools/move_editor/constants.py` 250-299 and 324-330 (`DM_TYPE_NAMES`, `ELEMENT_NAMES`, `GUARD_TYPE_NAMES`,
  `STRENGTH_LEVEL_NAMES`, `BOUNCE_PROP_NAMES`), `tools/move_editor/field_bits.py` 8 and 13 (`merge_bits`, `choice_label`).
- Test files grepped by name (`test_editor.py`, `test_form_round_trip.py`), not run.

Bare `app.py:NNN` means `tools/move_editor/app.py`. The cancel-section methods that these methods call
(`_sync_cancel_to_ui`, `_current_cancel_key`, `_update_physics_readouts`) are described in the cancel inventory.

---

## 0. Method index

Method count for this section: **8**.

| # | Method | Span | Lines |
|---|---|---|---|
| 1 | `_current_hit_data` | app.py 3968-3973 | 6 |
| 2 | `_sync_whiff_special_ui` | app.py 3975-3994 | 20 |
| 3 | `_sync_bounce_to_ui` | app.py 3996-4012 | 17 |
| 4 | `_sync_hit_data_to_ui` | app.py 4014-4085 | 72 |
| 5 | `_on_vector_slider` | app.py 4087-4091 | 5 |
| 6 | `_on_hit_data_changed` | app.py 4093-4183 | 91 |
| 7 | `_apply_kd_preset` | app.py 4185-4220 | 36 |
| 8 | `_on_bounce_changed` | app.py 4222-4249 | 28 |

---

## 1. Methods

### 1. `_current_hit_data` (`app.py` 3968-3973)

- **Span:** 3968-3973 (6 lines).
- **Signature:** `def _current_hit_data(self) -> Optional[HitData]:`
- **Effect:** Returns the HIT_DATA entry for the attack index currently selected, or None when the index is out of range.
- **Callers:** `app.py` 4015 (`_sync_hit_data_to_ui`), 4096 (`_on_hit_data_changed`), 4187 (`_apply_kd_preset`),
  4239 (`_on_bounce_changed`), 4286 (`_sync_cancel_to_ui`), 4407 (`_update_physics_readouts`). Tests: `test_editor.py` and
  `test_form_round_trip.py` (see section 1 method 4 and method 6 for the test ranges).
- **Tk calls (verbatim literals):** none.
- **Event fields read:** none.
- **State read:** `self.char_data.hit_data`, `self.current_atck_no`.
- **State written:** none.
- **Calls out:** none.
- **Logic:** Returns `self.char_data.hit_data[self.current_atck_no]` when `0 <= current_atck_no < len(hit_data)`, else None.
- **Number formatting:** none.
- **Tests:** `test_editor.py` 255-316 and `test_form_round_trip.py` 70-93 use it through the hit-data path (grep).

### 2. `_sync_whiff_special_ui` (`app.py` 3975-3994)

- **Span:** 3975-3994 (20 lines).
- **Signature:** `def _sync_whiff_special_ui(self) -> None:`
- **Effect:** Fills the four normal-whiff spin boxes from `atck_gauge_tbl`, and the special-whiff amount and label from the
  `pl_gauge_add` call matched to the current animation (or a fallback note).
- **Callers:** `app.py` 2675 and 2712 (inside the move-selection and redraw path, not read in full here), 4016
  (`_sync_hit_data_to_ui`), 4382 (`_apply_normal_whiff_table`). No test calls it by name.
- **Tk calls (verbatim literals):** the label text `f"{w.func_name} (s_pl{self.char_id:02x}.c:{w.line_no})"`, and the
  fallbacks `f"Normal uses atck_gauge_tbl[{lvl}] = {self.atck_gauge_tbl[lvl]}"` and
  `"No pl_gauge_add call found on this animation"`. The default label is `"No special whiff call matched"` (set at creation).
- **Event fields read:** none.
- **State read:** `self.atck_gauge_tbl`, `self.current_atck_no`, `self.current_action` (`whiff_entries`),
  `self.char_data.whiff_gauges`, `self.edited_whiffs`, `self.char_id`, `STANDARD_ATCK_NAMES`.
- **State written:** `self.var_whiff_normal[i]` (IntVar list, 4 entries, from `atck_gauge_tbl[i]` or 0),
  `self.var_whiff_sp_amt`, `self.var_whiff_sp_label`.
- **Calls out:** none beyond Tk variable `set`.
- **Logic:** For each of the four normal whiff vars, set the value from `atck_gauge_tbl[i]` or 0. Pick the whiffs for the
  current action (`current_action.whiff_entries`) or, failing that, `char_data.whiff_gauges` filtered by group. Key is
  `(str(w.file_path), w.line_no)`. The amount is `edited_whiffs[key][1]` when edited, else `w.amount`. When no whiff
  matches and `current_atck_no < 0x12` and it is in `STANDARD_ATCK_NAMES`, `lvl = current_atck_no % 3`.
- **Number formatting:** `:02x` for `char_id`; `{lvl}` and the table value are decimal.
- **Tests:** none by name. `test_polish14.py` 314-372 covers the inspector tabs, not this method.

### 3. `_sync_bounce_to_ui` (`app.py` 3996-4012)

- **Span:** 3996-4012 (17 lines).
- **Signature:** `def _sync_bounce_to_ui(self) -> None:`
- **Effect:** Sets the bounce property combo, the two bounce checkboxes and the bounce height entry from the bounce rule that
  matches the current attack, or from the "no bounce" defaults when none matches.
- **Callers:** `app.py` 4017 (`_sync_hit_data_to_ui`) only.
- **Tk calls (verbatim literals):** no-rule values: `f"0: {BOUNCE_PROP_NAMES[0][1]} ({BOUNCE_PROP_NAMES[0][2]})"`, need-air
  True, no-fly True, height `"0.0"`. Rule values: `f"{rule.prop}: {sym} ({desc})"`, `bool(rule.need_air)`,
  `bool(rule.no_fly_screen)`, `f"{rule.height:g}"`.
- **Event fields read:** none.
- **State read:** `self.bounce_rules` (created `app.py` 352 from `parse_bounce_rules(repo_root)`), `self.char_id`,
  `self.current_atck_no`, `BOUNCE_PROP_NAMES` (constants.py 324-330).
- **State written:** `self.var_bounce_prop`, `self.var_bounce_need_air`, `self.var_bounce_no_fly`, `self.var_bounce_height`.
  Writes happen inside `self._suppress_callbacks = True` in a try/finally, so the bounce handlers do not fire.
- **Calls out:** none.
- **Logic:** Rule matched by `rule.pl_type == self.char_id and rule.atck_no == self.current_atck_no`.
- **Number formatting:** `{rule.height:g}` (general format, so `1.0` shows as `1`, `2.5` as `2.5`); the no-rule height is the
  literal `"0.0"`.
- **Tests:** none by name.

### 4. `_sync_hit_data_to_ui` (`app.py` 4014-4085)

- **Span:** 4014-4085 (72 lines).
- **Signature:** `def _sync_hit_data_to_ui(self) -> None:`
- **Effect:** Copies the current HIT_DATA entry into every hit-data inspector control, and refreshes the whiff, bounce and
  cancel panels with it. Does nothing to the controls when there is no entry.
- **Callers:** `app.py` 2176 and 2277 (move and state selection paths, not read in full here), 2882 (not read in full here).
  Tests: `test_form_round_trip.py` 70-93 (grep: `_sync_hit_data_to_ui` and `var_hd_strength` `"0x60: Unknown"`,
  `var_hd_guard` `"3: Unknown"`).
- **Tk calls (verbatim literals):** none beyond variable sets. Strength and guard unknown-value fallbacks are produced by
  `choice_label`, see below.
- **Event fields read:** none.
- **State read:** `self._current_hit_data()`, the HIT_DATA fields (`damage`, `hit_flag`, `shc`, `atck_kind`, `damage_kind`,
  `damage_type`, `power`, `vector`, `hit_stop`, `guard_time`, `sandbag_time`, `sleep_time`, `piyo`, `hit_cnt`, `jug`,
  `abyss_jug`, `catch_ng_time`, `hit_mark`, `hit_se`, `score`, `atck_range`, `cpu_answer_no`, `range_box`, `range_box2`,
  `unk_13`, `unk_15`, `unk_1a_0`, `unk_1a_1`, `comment`), and the constants `A_SPECIAL`, `A_HYPER`, `NO_CHIP`, `NO_WEIGHT`,
  `NO_SCALE`, `NO_COMBO`, `NO_KO`, `BLACK_COMBO`, `AERIAL_FINISH`, `FLY_SCREEN`, `NO_VEC`, `NO_ZU`, `A_GUARD_MASK`.
- **State written:** all `var_hd_*` controls created in `_init_vars` (see section 2), under `_suppress_callbacks = True`
  (try/finally). Then `_update_physics_readouts()` (4085), reached only when an entry exists (the `hd is None` return is at 4019-4020).
- **Calls out:** `_sync_whiff_special_ui()` (4016), `_sync_bounce_to_ui()` (4017), `_sync_cancel_to_ui()` (4018),
  `_current_hit_data()` (4015), `_update_physics_readouts()` (4085), `choice_label` (`field_bits.py` 13),
  `ELEMENT_NAMES.get`, `DM_TYPE_NAMES.get`.
- **Logic:** The three panels sync first, before the `hd is None` return. Then flags are split bit by bit: special
  (`A_SPECIAL`), hyper (`A_HYPER`), class bit `0x40` and `0x80`, the no-chip, no-weight, no-scale, no-combo, no-KO, black
  combo and aerial-finish bits. `shc & 63` is the on-hit gauge, `shc & 0x40` the no-gauge flag. Guard is
  `choice_label(GUARD_TYPE_NAMES, hd.atck_kind & A_GUARD_MASK)`. Strength is `choice_label(STRENGTH_LEVEL_NAMES, lv, 2)`.
  Element is `ELEMENT_NAMES.get(elem, ELEMENT_NAMES[0])`. `catch_ng_time & 0x3F` for throw invuln. Reaction is
  `DM_TYPE_NAMES.get(dm_no, (f"{dm_no}: Unknown", ""))`. `power & 15` for knockback power.
- **Number formatting:** the flags and fields are shown as the decimal values stored in the entry. Strength uses the
  `choice_label` hex width of 2 (`"0xNN: ..."`), so the label is `0x` plus two hex digits. Element and reaction labels come from
  the constants tables (`"N: name"` form). `unk_15`, `hit_stop` and the other spin values are plain decimal.
- **Tests:** `test_form_round_trip.py` 70-93 (see Calls above). `test_editor.py` 255-316 covers `var_hd_damage` and
  `var_hd_summary` (288) through the same path.

### 5. `_on_vector_slider` (`app.py` 4087-4091)

- **Span:** 4087-4091 (5 lines).
- **Signature:** `def _on_vector_slider(self) -> None:`
- **Effect:** Rounds the launch-angle slider to a whole number and applies the change to the hit data, unless the change came
  from a sync.
- **Callers:** `app.py` 1644 (`ttk.Scale` `command=lambda _v: self._on_vector_slider()`).
- **Tk calls (verbatim literals):** none.
- **Event fields read:** none (the Scale value argument is discarded by the lambda).
- **State read:** `self._suppress_callbacks`, `self.var_hd_vector`.
- **State written:** `self.var_hd_vector` (set to the rounded int).
- **Calls out:** `self._on_hit_data_changed()` (4091).
- **Logic:** If not suppressed, `var_hd_vector.set(int(round(float(var_hd_vector.get()))))`, then `_on_hit_data_changed()`.
- **Number formatting:** `round` to int, no string format.
- **Tests:** none by name.

### 6. `_on_hit_data_changed` (`app.py` 4093-4183)

- **Span:** 4093-4183 (91 lines).
- **Signature:** `def _on_hit_data_changed(self) -> None:`
- **Effect:** Writes every hit-data inspector control back into the current HIT_DATA entry, clamped to its field range, then
  marks the data dirty, refreshes the physics readouts and redraws the canvas.
- **Callers:** `app.py` 1478 and 1480 (`bind_var_spin`), 1503 (`_wire_field` for the name), 1515-1529 (checkboxes), 1540, 1548,
  1553-1554, 1560, 1618, 1624-1636, 1686 (checkboxes and combo bindings), 4091 (`_on_vector_slider`), 4220
  (`_apply_kd_preset`), 4965 (`save_all`, inside `if not self.no_active_hit_data`). Tests: `test_editor.py` 255-316,
  `test_form_round_trip.py` 70-93.
- **Tk calls (verbatim literals):** none.
- **Event fields read:** none.
- **State read:** the `var_hd_*` controls, `self._suppress_callbacks`, `self.char_data`, `self.no_active_hit_data`,
  `self._current_hit_data()`.
- **State written:** the HIT_DATA entry fields listed below. Also `self.dirty_data = True` (4181), `self.var_hd_dm_desc`
  (4163). Undo stack via `_push_undo()` (4099).
- **Calls out:** `_push_undo()` (4099), `merge_bits` (`field_bits.py` 8), `_update_physics_readouts()` (4182),
  `_redraw_canvas()` (4183).
- **Logic:** Returns early when `_suppress_callbacks` is set, when there is no `char_data`, or when `no_active_hit_data`.
  Then `_push_undo()`. Clamped integer writes: damage 0..255; `hit_stop`, `guard_time`, `sandbag_time`, `sleep_time`, `piyo`,
  `hit_cnt`, `jug`, `abyss_jug`, `hit_mark`, `hit_se`, `score`, `atck_range`, `cpu_answer_no`, `range_box`, `range_box2`,
  `unk_13`, `unk_15`, `unk_1a_0`, `unk_1a_1` 0..255; `catch_ng_time` 0..63; `power` 0..15; `vector` -128..127.
  Whole-byte assignments: `hd.atck_kind = ak` (4114), `hd.damage_kind = dk` (4142), `hd.damage_type = dt` (4162).
  Merged bits: `hd.hit_flag = merge_bits(hd.hit_flag, hf, 0xFE)` (4131), `hd.shc = merge_bits(hd.shc, (int(shc) & 63) |
  (0x40 if nogauge else 0), 0x7F)` (4133), `hd.catch_ng_time = merge_bits(..., 0x3F)` (4148), `hd.power = merge_bits(...,
  0x0F)` (4165). Parses: guard `int(var_hd_guard.split(":", 1)[0])` in decimal (4104); strength and element `int(..., 0)`,
  base 0 (4135-4136); reaction `int(var_hd_dm_no.split(":", 1)[0]) & DM_NO_MASK` in decimal (4154).
- **Number formatting:** the reaction description is `DM_TYPE_NAMES.get(dm_no, ("", ""))[1]` (4163). Other values are
  stored as ints.
- **Tests:** `test_editor.py` 255-316 and `test_form_round_trip.py` 70-93 (grep).

### 7. `_apply_kd_preset` (`app.py` 4185-4220)

- **Span:** 4185-4220 (36 lines).
- **Signature:** `def _apply_kd_preset(self) -> None:`
- **Effect:** Applies the chosen knockdown preset to the current hit data (sets reaction type and a few flags), then refreshes
  the controls.
- **Callers:** `app.py` 1610 (`Apply Preset` button).
- **Tk calls (verbatim literals):** the ten preset names are matched by substring: `"ZU = 0"`, `"BU_O = 1"`, `"dm_no = 2"`,
  `"dm_no = 21"`, `"AS = 4"`, `"BLACK_COMBO"`, `"AERIAL_FINISH"`, `"dm_no = 17"`, `"dm_no = 16"`, `"dm_no = 12"`. The default
  guard text is `"Select preset"`.
- **Event fields read:** none.
- **State read:** `self.var_hd_kd_preset`, `self._current_hit_data()`.
- **State written:** the inspector controls `var_hd_dm_no`, `var_hd_black_combo`, `var_hd_aerial_fin`, `var_hd_no_vec`,
  `var_hd_no_weight`, `var_hd_vector` and `var_hd_power`, as each branch sets them. The HIT_DATA entry is written only by
  `self._on_hit_data_changed()` (4220), which runs after the branches.
- **Calls out:** `_current_hit_data()` (4187), `_on_hit_data_changed()` (4220).
- **Logic:** Return when `hd is None` or the preset text contains `"Select preset"`. Each branch changes inspector controls,
  not HIT_DATA fields directly. Branches are tested in this order:
  `"ZU = 0"` sets dm 0 and clears black combo and aerial finish; `"BU_O = 1"` sets dm 1 and clears black combo;
  `"dm_no = 2"` (4197) sets dm 2; `"dm_no = 21"` (4199) sets dm 21; `"AS = 4"` sets dm 4; `"BLACK_COMBO"` sets dm 1, no_vec,
  no_weight, black_combo, vector 0, power 11; `"AERIAL_FINISH"` sets dm 1, no_vec and aerial_fin; `"dm_no = 17"`,
  `"dm_no = 16"`, `"dm_no = 12"` set those reaction types.
- **Number formatting:** none.
- **Tests:** none by name.

### 8. `_on_bounce_changed` (`app.py` 4222-4249)

- **Span:** 4222-4249 (28 lines).
- **Signature:** `def _on_bounce_changed(self) -> None:`
- **Effect:** Adds, updates or removes the bounce rule for the current attack from the bounce controls, then marks the bounce
  table dirty and refreshes the physics readouts.
- **Callers:** `app.py` 1661 (combo `<<ComboboxSelected>>` lambda), 1666-1667 (checkboxes), 1673 (`_wire_field` for the height).
- **Tk calls (verbatim literals):** none. Rule comment text: `f"{CHAR_BY_ID[self.char_id][0]} {hd.comment if hd and
  hd.comment else f'0x{self.current_atck_no:02x}'}"`, truncated to 48 characters.
- **Event fields read:** none.
- **State read:** `self._suppress_callbacks`, `self.char_data`, `self.var_bounce_prop`, `self.var_bounce_need_air`,
  `self.var_bounce_no_fly`, `self.var_bounce_height`, `self.bounce_rules`, `self.current_atck_no`, `self.char_id`,
  `self._current_hit_data()`.
- **State written:** `self.bounce_rules` (pop or replace an entry, via `BounceRule(...)`), `self.bounce_dirty = True`
  (4247), `self.dirty_src_c = True`. Undo through `_push_undo()` (4225).
- **Calls out:** `_push_undo()`, `_current_hit_data()` (4239), `BounceRule` (constructor), `_update_physics_readouts()` (4249).
- **Logic:** Return when suppressed or no `char_data`. `prop = int(var_bounce_prop.split(":", 1)[0])`. Need-air and no-fly as
  1/0. `height = max(0.0, float(var_bounce_height.strip()))`, with `ValueError` giving 0.0. Find the existing rule for
  `(char_id, current_atck_no)`. `prop == 0` removes it. Otherwise build `BounceRule(self.char_id, self.current_atck_no,
  need_air, prop, no_fly, height, cmt[:48])` and replace or append.
- **Number formatting:** `f"0x{self.current_atck_no:02x}"` in the comment; the height is a float, rounded only by `max`.
- **Tests:** none by name.

---

## 2. State creation sites (hit data)

All names are created in `_init_vars` (`app.py` 544-618) or `__init__`. The inspector controls that bind them are in the
inspector inventory.

| Name | Creation site | Type and default |
|---|---|---|
| `var_hd_comment` | `app.py:544` | StringVar, `""` |
| `var_hd_summary` | `app.py:545` | StringVar, `""` |
| `var_hd_damage` | `app.py:546` | IntVar, 0 |
| `var_hd_chip_info` | `app.py:547` | StringVar, `"Chip: 0"` |
| `var_hd_special`, `var_hd_hyper`, `var_hd_cls40`, `var_hd_cls80` | `app.py:548-551` | BooleanVar, False |
| `var_hd_no_chip` through `var_hd_aerial_fin` | `app.py:553-559` | BooleanVar, False |
| `var_hd_shc` | `app.py:561` | IntVar, 0 |
| `var_hd_shc_nogauge` | `app.py:562` | BooleanVar, False |
| `var_hd_meter_info` | `app.py:563` | StringVar, `""` |
| `var_whiff_normal` | `app.py:564` | list of 4 IntVar from `self.atck_gauge_tbl[:4]` |
| `var_whiff_sp_amt` | `app.py:565` | IntVar, 0 |
| `var_whiff_sp_label` | `app.py:566` | StringVar, `"No special whiff call matched"` |
| `var_hd_guard` | `app.py:568` | StringVar, `GUARD_TYPE_NAMES[0]` |
| `var_hd_strength` | `app.py:569` | StringVar, `STRENGTH_LEVEL_NAMES[0x10]` |
| `var_hd_k_low`, `var_hd_k_back_max` | `app.py:570-571` | BooleanVar, False |
| `var_hd_element` | `app.py:572` | StringVar, `ELEMENT_NAMES[0]` |
| `var_hd_hit_stop`, `var_hd_guard_time`, `var_hd_sandbag_time`, `var_hd_sleep_time` | `app.py:574-578` | IntVar, 0 |
| `var_hd_guard_time_eff` | `app.py:576` | StringVar, `""` |
| `var_hd_catch_ng`, `var_hd_piyo`, `var_hd_hit_cnt`, `var_hd_jug`, `var_hd_abyss_jug` | `app.py:579-583` | IntVar, 0 |
| `var_hd_kd_preset` | `app.py:585` | StringVar, `"Select preset to apply..."` |
| `var_hd_dm_no` | `app.py:586` | StringVar, `DM_TYPE_NAMES[0][0]` |
| `var_hd_dm_desc` | `app.py:587` | StringVar, `""` |
| `var_hd_fly_screen`, `var_hd_no_vec`, `var_hd_no_zu` | `app.py:588-590` | BooleanVar, False |
| `var_hd_power`, `var_hd_vector` | `app.py:591-592` | IntVar, 0 |
| `var_hd_physics_detail` | `app.py:593` | StringVar, `""` |
| `var_bounce_prop` | `app.py:596` | StringVar, `"0: <sym> (<desc>)"` from `BOUNCE_PROP_NAMES[0]` |
| `var_bounce_need_air`, `var_bounce_no_fly` | `app.py:597-598` | BooleanVar, True |
| `var_bounce_height` | `app.py:599` | StringVar, `"0.0"` |
| `var_hd_mark`, `var_hd_se` | `app.py:608-609` | IntVar, 0 |
| `var_hd_score` | `app.py:610` | IntVar, 4 |
| `var_hd_range` | `app.py:611` | IntVar, `0x60` |
| `var_hd_cpu_ans`, `var_hd_rbox1`, `var_hd_rbox2`, `var_hd_unk13`, `var_hd_unk15`, `var_hd_unk1a0`, `var_hd_unk1a1` | `app.py:612-618` | IntVar, 0 |
| `self.bounce_rules` | `app.py:352` | `parse_bounce_rules(repo_root)` |
| `self.current_atck_no` | `app.py:386` | int |
| `self.no_active_hit_data` | `app.py:387` | bool |
| `self.dirty_data` | `app.py:390` | bool |
| `self.dirty_src_c` | `app.py:391` | bool |
| `self.edited_whiffs` | `app.py:392` | dict |
| `self.bounce_dirty` | `app.py:393` | bool |
| `self._suppress_callbacks` | `app.py:622` | bool |
| `self.atck_gauge_tbl` | `app.py:356` | `parse_atck_gauge_tbl(repo_root)` (no character argument); reassigned at `app.py:2149` and `4379` |

`self.atck_gauge_tbl` is created at `app.py` 356 (see the table below).

---

## 3. Cross-section calls

- Hit data to inspector: the controls listed in section 2 are bound by `_build_inspector` (inspector inventory). The handlers
  in this section are the callbacks those controls use.
- Hit data to cancel: `_sync_hit_data_to_ui` calls `_sync_cancel_to_ui` (4018). `_on_hit_data_changed` does not call cancel
  methods directly. `_current_hit_data` is also called by `_sync_cancel_to_ui` (4286) and `_update_physics_readouts` (4407).
- Hit data to dock and move workspace: `_sync_hit_data_to_ui` is called from `app.py` 2176, 2277 and 2882 (dock or move
  selection paths, not read in full here).
- Hit data to whiff (cancel section): `_sync_whiff_special_ui` is also called from `app.py` 2675, 2712 and `_apply_normal_whiff_table`
  (4382).
- Save path: `app.py` 4965 (`save_all`) calls `_on_hit_data_changed()` when there is an active entry, so saving also pushes the
  controls into the entry.
- Physics readouts: `_on_hit_data_changed`, `_on_bounce_changed` and `_sync_hit_data_to_ui` each end in
  `_update_physics_readouts()` (cancel inventory, `app.py` 4399-4455).

---

## 4. Open questions

1. `_apply_kd_preset` tests `"dm_no = 2"` (4197) before `"dm_no = 21"` (4199). `"dm_no = 21"` contains `"dm_no = 2"`, so the
   Hard Knockdown preset (label at `app.py` 1599) sets reaction type 2 instead of 21. Static finding, not run.
2. `bind_var_spin` passes `command=self._on_hit_data_changed` (1478) and `_wire_field` also calls it (1480). Each arrow-key step
   can call the handler twice, and each call pushes an undo entry (4099). The dock inventory records the same pattern.
3. `_on_vector_slider` clamps the slider to 0..31 (1644), but the spin box beside it is -128..127 (1643), and
   `_on_hit_data_changed` clamps `vector` to -128..127 (4167). Which range is intended?
4. `_on_hit_data_changed` writes `atck_kind`, `damage_kind` and `damage_type` whole (4114, 4142, 4162), not through
   `merge_bits`. Any bits not shown in the form are overwritten on each edit. Confirm this is intended.
5. `_on_hit_data_changed` calls `_redraw_canvas()` (4183) on every edit, including every keystroke in a spin box. Cost not
   measured.
6. `_on_bounce_changed` turns a non-numeric height into 0.0 without a message (`ValueError` branch, 4231-4232). Confirm that is
   the intended feedback, since `_wire_field` already marks invalid values red.
7. `parse_atck_gauge_tbl(repo_root)` (`app.py` 356) takes no character id, so the normal whiff table is one table shared by all
   characters. Confirm this matches the engine's table.
8. No test calls `_sync_whiff_special_ui`, `_sync_bounce_to_ui`, `_apply_kd_preset`, `_on_bounce_changed` or `_on_vector_slider`
   by name (grep of `test_*.py`). Only `_on_hit_data_changed` and `_current_hit_data` appear in `test_editor.py` and
   `test_form_round_trip.py`.
