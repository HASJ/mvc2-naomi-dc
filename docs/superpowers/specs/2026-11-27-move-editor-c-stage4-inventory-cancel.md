# Stage 4 inventory: cancel and whiff-table methods in `tools/move_editor/app.py`

Read-only inventory for the C port of the move editor (Stage 4, cancel section). The methods below edit cancel rules for the
current move, build the Cancel Options summary, stage the normal and special whiff-meter values, and recompute the physics
readouts. Nothing in the repository was changed, no tests were run, and no program was started.

Sources, all read in this stage:

- `tools/move_editor/app.py` 4251-4455 (the six methods below), read in full and checked line by line.
- `tools/move_editor/app.py` 350-356 and 384-396 (state creation), 545-605 (`_init_vars`, hit-data and cancel variables),
  2148-2155 (undo restore), 2296-2324 (load path resets), 5024 and 5050 (save clears).
- Callers and test references by grep over `tools/move_editor/` (`*.py`).

Bare `app.py:NNN` means `tools/move_editor/app.py`. Hit-data methods that call into this section are in the hit_data
inventory (`2026-11-27-move-editor-c-stage4-inventory-hit_data.md`).

---

## 0. Method index

Method count for this section: **6**.

| # | Method | Span | Lines |
|---|---|---|---|
| 1 | `_current_cancel_key` | app.py 4251-4263 | 13 |
| 2 | `_sync_cancel_to_ui` | app.py 4265-4343 | 79 |
| 3 | `_on_cancel_changed` | app.py 4345-4375 | 31 |
| 4 | `_apply_normal_whiff_table` | app.py 4377-4384 | 8 |
| 5 | `_apply_special_whiff` | app.py 4386-4397 | 12 |
| 6 | `_update_physics_readouts` | app.py 4399-4455 | 57 |

---

## 1. Methods

### 1. `_current_cancel_key` (`app.py` 4251-4263)

- **Span:** 4251-4263 (13 lines).
- **Signature:** `def _current_cancel_key(self) -> Optional[Tuple[int, int, str]]:`. Docstring: "Return `(act_kind, move_id, label)`
  for the active move/attack, or None."
- **Effect:** Picks the cancel-rule key that the Cancel Options panel edits for the current selection: a group-21 special
  move, the current hit-data attack, a special-move fallback, or nothing.
- **Callers:** `app.py` 4266 (`_sync_cancel_to_ui`), 4348 (`_on_cancel_changed`).
- **Tk calls (verbatim literals):** none.
- **Event fields read:** none.
- **State read:** `self.current_action` (4253), `self.current_move` (4254), `self.no_active_hit_data` (4257),
  `self.char_data.hit_data` (4257-4258), `self.current_atck_no` (4257-4259).
- **State written:** none.
- **Calls out:** none.
- **Logic, in order:**
  1. `act.group == 21` and `mv.sp_types` set: return `(1, mv.sp_types[0], mv.name)` (4255-4256).
  2. Else, when `no_active_hit_data` is false, `char_data` is set and `current_atck_no` is in range: return
     `(0, current_atck_no, hd.comment or f"0x{current_atck_no:02x}")` (4257-4260).
  3. Else, when `mv.sp_types` is set: return `(1, mv.sp_types[0], mv.name)` (4261-4262).
  4. Else return None (4263).
- **Number formatting:** the fallback label is `0x` plus two lowercase hex digits (`:02x`, 4259).
- **Tests:** none by name.

### 2. `_sync_cancel_to_ui` (`app.py` 4265-4343)

- **Span:** 4265-4343 (79 lines).
- **Signature:** `def _sync_cancel_to_ui(self) -> None:`
- **Effect:** Sets the Jump, Special and Hyper cancel checkboxes from the stored rule for the current selection, then rebuilds
  the read-only text in `var_cancel_status` that lists the allowed cancels.
- **Callers:** `app.py` 2713 (not read in full in this stage), 4018 (`_sync_hit_data_to_ui`), 4375 (`_on_cancel_changed`).
- **Tk calls (verbatim literals):**
  - Normal-attack chain line (4307): `f"Normal Chain: {', '.join(chains) if chains else 'None'}"`. Button names (4305):
    `["LP", "HP", "LK", "HK"]`.
  - Normal-attack line (4313-4317): `f"Special: {'Yes' if sp_ok else 'No (CG_ATCK_NG)'} | "`,
    `f"Hyper: {'Yes' if hyp_ok else 'No (CG_ATCK_NG)'} | "`, `f"Super Jump: {sj_reason}"`. `sj_reason` (4312) is
    `"Launcher (BLACK_COMBO)"`, `"Custom Override"` or `"No"`.
  - Group-21 line (4330-4332): `"Special Move — Jump: "` with `"Yes (Override)"` or `"No"`; `" | Special: "` with
    `"Yes (Override)"` or `"No"`; `" | Hyper: "` with `hyp_str` (4322-4328): `"Yes (Custom Override)"`,
    `"Yes (on ATK frames)"`, `"No (CG_ATCK_NG)"` or `"No (needs ATK frame or Override)"`.
  - Group-22 line (4335, fixed text): `"Hyper Combo — DHC (Delayed Hyper Combo) into partner if meter >= 1; Jump/Special/Hyper: No"`.
  - Other-groups line (4341): `f"Jump: {'Yes' if j_ok else 'No'} | Special: {'Yes' if sp_ok else 'No'} | Hyper: {'Yes' if hyp_ok else 'No'}"`.
  - Lines are joined with `"\n"` and set into `var_cancel_status` (4343).
  - Chain-table key map `tbl_map` (4292-4301) has 24 entries keyed by `(group, index)`, mapping to names such as `"lp_tbl"`,
    `"j_lp_tbl"`, `"sj_lp_tbl"`. Groups 7-10 use the ground tables; group 11 uses `j_*` and `sj_*`; group 12 uses
    `j_lk`/`j_mk`/`j_hk` and `sj_lk`/`sj_mk`/`sj_hk`.
- **Event fields read:** none.
- **State read:** `self.cancel_rules`, `self.char_id`, `self.current_action`, `self.plain_redirect` (4289),
  `self.chain_tables` (4303), `self.no_active_hit_data` (4286), `self.char_data` (through `_current_hit_data`, 4286).
- **State written:** `self.var_cancel_jump`, `self.var_cancel_special`, `self.var_cancel_hyper` (4275-4277, under
  `self._suppress_callbacks = True` at 4272), `self._suppress_callbacks` (set back to False at 4279), `self.var_cancel_status`
  (4343).
- **Calls out:** `_current_cancel_key()` (4266), `_current_frames()` (4283, `app.py` 2927), `_current_hit_data()` (4286).
- **Logic:**
  - Rule lookup (4267-4271): the first `cancel_rules` entry with `pl_type == char_id`, `act_kind == key[0]` and
    `move_id == key[1]`. Flag bits (4274-4277): `0x01` jump, `0x02` special, `0x04` hyper.
  - Frame scan (4283-4286): `has_atk` (4284) is true when some frame has `ATK` set and neither `ATE` nor `CG_ATCK_NG`;
    `all_ng` (4285) is true when frames exist and all have `CG_ATCK_NG`; `hd` (4286) is None when no active hit data.
  - Redirect (4289): the key is `plain_redirect` for `(act.group, act.anim_idx)`, or `(-1, -1)` when there is no action.
  - Normal-attack branch (4290-4317, redirected group 7-12): the chain line is added when the table exists and is non-empty
    (4304-4307; a value `>= 0` marks a chain). Then `sp_ok` and `hyp_ok` are true when not `all_ng` or when the override bit
    is set (4308-4309). `sj_ok` is true for a launcher (`hd.hit_flag & BLACK_COMBO`) or the jump override (4310-4311).
  - Group-21 branch (4318-4333, `act.group == 21`) and group-22 branch (4334-4335): see the strings above.
  - Other branch (4336-4342): `j_ok` is true for the jump override or `hd.hit_flag & BLACK_COMBO`.
- **Number formatting:** none; the status is plain text.
- **Tests:** `test_editor.py` 341 and 343 (assert `"Normal Chain:"` present or absent in `var_cancel_status`), 371-372
  (`"Normal Chain:"`), 377 (`"Special Move"`), 383-384 (`"Jump: Yes (Override)"`, `"Special: Yes (Override)"`).
  `test_polish14.py` 323 lists `var_cancel_jump` in an attribute-existence check.

### 3. `_on_cancel_changed` (`app.py` 4345-4375)

- **Span:** 4345-4375 (31 lines).
- **Signature:** `def _on_cancel_changed(self) -> None:`
- **Effect:** Saves the three cancel checkboxes as the cancel rule for the current key, removes the rule when all three are
  off, and refreshes the summary.
- **Callers:** `app.py` 1714 (`"Grant Jump Cancel"`), 1715 (`"Grant Special Cancel"`), 1718 (`"Grant Hyper Cancel"`), each
  passed as the `add_chk` command. These are the inspector checkboxes; see the inspector inventory.
- **Tk calls (verbatim literals):** none. Rule comment (4366): `f"{CHAR_BY_ID[self.char_id][0]} {lbl}"`, truncated to 48
  characters (4367).
- **Event fields read:** none. The checkbox values are read through `var_cancel_*.get()` (4354-4356).
- **State read:** `self._suppress_callbacks` (4346), `self.char_data` (4346), `self.var_cancel_jump`, `self.var_cancel_special`,
  `self.var_cancel_hyper`, `self.cancel_rules` (4358-4361), `self.char_id`.
- **State written:** `self.cancel_rules` (pop at 4364, replace at 4369, append at 4371), `self.cancel_dirty = True` (4373),
  `self.dirty_src_c = True` (4374).
- **Calls out:** `_current_cancel_key()` (4348), `_push_undo()` (4351, `app.py` 2182), `CancelRule(...)` (4367),
  `_sync_cancel_to_ui()` (4375).
- **Logic:**
  1. Return when `_suppress_callbacks` is set or `char_data` is None (4346-4347).
  2. Return when `_current_cancel_key()` is None (4348-4350).
  3. `_push_undo()` (4351).
  4. Build `flags` from the three checkboxes (4353-4357).
  5. Find the existing rule on `(char_id, act_kind, move_id)` (4358-4361), -1 if none.
  6. `flags == 0` removes the existing rule (4362-4364). Otherwise replace it or append a new `CancelRule` with `cmt[:48]`
     (4365-4371).
  7. Set the dirty flags and refresh the summary (4373-4375).
- **Note:** this handler does not check `no_active_hit_data`, unlike `_on_hit_data_changed` (hit_data section). It checks
  only `_suppress_callbacks` and `char_data` (4346).
- **Number formatting:** flags are the hex bit masks `0x01`, `0x02`, `0x04` (4354-4356).
- **Tests:** `test_editor.py` 379-387: sets `var_cancel_jump` and `var_cancel_special` (379-380), calls
  `app._on_cancel_changed()` at 381, asserts `cancel_dirty` at 382, the status text at 383-384, and that `var_cancel_jump`
  reads False at 387. `test_keyboard2.py` 813 sets `app.cancel_dirty = True` directly (no call to this method).

### 4. `_apply_normal_whiff_table` (`app.py` 4377-4384)

- **Span:** 4377-4384 (8 lines).
- **Signature:** `def _apply_normal_whiff_table(self) -> None:`
- **Effect:** Copies the four normal-whiff spin boxes into `atck_gauge_tbl` in memory and marks the table for the next
  Save & Rebuild EXE.
- **Callers:** `app.py` 1948 (`ttk.Button(... text="Apply Normals", command=self._apply_normal_whiff_table)`).
- **Tk calls (verbatim literals):** status (4384) `"Updated atck_gauge_tbl in memory (Save & Rebuild EXE to apply in game)."`.
- **Event fields read:** none.
- **State read:** `self.var_whiff_normal` (list of four IntVar, `app.py` 564).
- **State written:** `self.atck_gauge_tbl` (4379), `self.normal_whiff_dirty = True` (4380), `self.dirty_src_c = True` (4381).
- **Calls out:** `_push_undo()` (4378), `_sync_whiff_special_ui()` (4382, `app.py` 3975, hit_data section),
  `_update_physics_readouts()` (4383), `set_status()` (4384, `app.py` 5558).
- **Logic:** `_push_undo()` first (4378), then the table is rebuilt from the four IntVars (4379), then the dirty flags, the two
  refreshes and the status line.
- **Number formatting:** `int()` of each IntVar value, decimal.
- **Tests:** none by name.

### 5. `_apply_special_whiff` (`app.py` 4386-4397)

- **Span:** 4386-4397 (12 lines).
- **Signature:** `def _apply_special_whiff(self) -> None:`
- **Effect:** Stages the special-whiff meter amount for every whiff entry on the current animation, or shows an information box
  when the animation has no matched `pl_gauge_add` call.
- **Callers:** `app.py` 1697 (`ttk.Button(... text="Update pl_gauge_add", command=self._apply_special_whiff)`).
- **Tk calls (verbatim literals):**
  - `messagebox.showinfo("Special Whiff Meter", "No pl_gauge_add(pl_w, N) call was matched directly to this animation.")` (4389).
  - Status (4397): `f"Staged special whiff meter = {amt} for {whiffs[0].func_name} (Save & Rebuild EXE to apply)."`.
- **Event fields read:** none.
- **State read:** `self.current_action.whiff_entries` (4387), `self.var_whiff_sp_amt` (4392).
- **State written:** `self.edited_whiffs[(str(w.file_path), w.line_no)] = (w, amt)` for each whiff (4393-4394),
  `self.dirty_src_c = True` (4395).
- **Calls out:** `messagebox.showinfo` (4389), `_push_undo()` (4391), `_update_physics_readouts()` (4396), `set_status()` (4397).
- **Logic:** when `whiffs` is empty (4388), show the info box and return before `_push_undo()`. Otherwise `amt` is read (4392)
  and written to every whiff entry of the action (4393-4394).
- **Number formatting:** `int()` of the IntVar, decimal in the status line.
- **Tests:** none by name.

### 6. `_update_physics_readouts` (`app.py` 4399-4455)

- **Span:** 4399-4455 (57 lines).
- **Signature:** `def _update_physics_readouts(self) -> None:`
- **Effect:** Recomputes the summary banner and the physics detail text for the current HIT_DATA entry (chip, guard time,
  meter, launch, slide and pushback), or shows a "no hitbox" or "no entry" message.
- **Callers:** `app.py` 2676 (not read in full in this stage), 4085 (`_sync_hit_data_to_ui`), 4182 (`_on_hit_data_changed`),
  4249 (`_on_bounce_changed`), 4383 (`_apply_normal_whiff_table`), 4396 (`_apply_special_whiff`).
- **Tk calls (verbatim literals):**
  - No active hitbox (4402-4405): `f"No Attack Hitbox on {act_lbl} (movement / teleport / visual clone).\n"` then
    `"Move Hit Data is N/A. Select an attacking state or uncheck 'Sync Action <-> Hit Data' to inspect a HIT_DATA entry."`.
    `act_lbl` (4401) is `_action_dropdown_label(current_action)` or `"this state"`.
  - No entry (4409): `"No HIT_DATA selected."`
  - Chip (4431): `f"Chip: {phys.chip_reason}"`.
  - Guard time (4433): `f"Effective: {phys.blockstun_frames}F"` plus `" (default)"` or `" (custom)"`.
  - Detail line 1 (4440): `f"Angle: {angle:6.2f} deg | Speed: ({vx:+.2f}, {vy:+.2f}) dots/f | dm_pow={pow_raw}"`.
  - Detail line 2 (4441): `f"Launch Peak Height: {h:5.1f} dots | Hang Time: {t:4.1f}F | Horiz Dist: {d:5.1f} dots"`.
  - Detail line 3 (4442): `f"On-Hit Ground Slide: {slide:+.2f} dots/f (~{g:.1f} dots) | On-Block Pushback: {bp} dots (Tier {tier})"`.
  - Summary line 1 (4451): `f"Hit 0x{current_atck_no:02X}: Dmg {raw} (Chip {chip}) | Guard: {guard_short}"`.
  - Summary line 2 (4452): `f"On Hit: {knockdown_label} | Bounce: {b_str}"`; `b_str` (4447) is `BOUNCE_PROP_NAMES[b_prop][2]` or `"No Bounce"`.
  - Summary line 3 (4453-4454): `f"On Block: {blockstun}F stun, {bp} dots push | "` then
    `f"Meter (Hit/Whiff/Blk): +{attacker} (def +{defender}) / {whiff_disp} / +0"`.
  - `guard_short` (4448) is `GUARD_TYPE_NAMES.get(atck_kind & A_GUARD_MASK, "Mid")`. `whiff_disp` (4449) is `f"+{whiff_est}"`
    or `"N/A"`.
- **Event fields read:** none.
- **State read:** `self.no_active_hit_data` (4400), `self.current_action` (4401, 4414), `self.current_atck_no` (4412-4413, 4451),
  `self.atck_gauge_tbl` (4413), `self.edited_whiffs` (4417), `self.var_bounce_prop` (4446), `self.char_data` (through
  `_current_hit_data`, 4407).
- **State written:** `self.var_hd_summary` (4402, 4409, 4450), `self.var_hd_chip_info` (4431), `self.var_hd_guard_time_eff`
  (4432), `self.var_hd_meter_info` (4435), `self.var_hd_physics_detail` (4439).
- **Calls out:** `_action_dropdown_label()` (4401, `app.py` 2389), `_current_hit_data()` (4407), `compute_move_physics(...)`
  (4419-4430, `physics` module), `DM_POW_TBL` (4437), `BACK_SPD_TBL` (4438), `STANDARD_ATCK_NAMES` (4412),
  `GUARD_TYPE_NAMES` (4448), `BOUNCE_PROP_NAMES` (4447).
- **Logic:**
  1. No active hitbox (4400): set the summary (4402-4405) and return (4406).
  2. No hit data (4408): set "No HIT_DATA selected." (4409) and return (4410).
  3. `whiff_est` (4411-4418): when `current_atck_no < 0x12` and the number is in `STANDARD_ATCK_NAMES` (4412), use
     `atck_gauge_tbl[current_atck_no % 3]` (4413). Otherwise use the first whiff entry (4414-4415): its edited amount from
     `edited_whiffs` if the key is present (4416-4417), else `w.amount` (4417).
  4. `compute_move_physics` (4419-4430) receives `damage`, `damage_type`, `atck_kind`, `damage_kind`, `vector`, `power`,
     `guard_time`, `shc`, `hit_flag` and `whiff_gauge=whiff_est`.
  5. The chip, guard-time and meter text are set (4431-4435). The detail text uses `DM_POW_TBL[power & 15]` (4437) and
     `BACK_SPD_TBL[power & 15] / 256.0` (4438) for the slide (4438-4443). The banner reads the bounce property from the
     combo box text (4446) and builds three summary lines (4450-4455).
- **Number formatting:** `:6.2f` (angle, 4440), `:+.2f` (speed and slide, 4440, 4442), `:5.1f` (peak height and horizontal
  distance, 4441), `:4.1f` (hang time, 4441), `:.1f` (ground total, 4442), `:02X` (hit number, uppercase, 4451). The
  pushback, tier, `dm_pow` and damage values are printed as plain ints.
- **Tests:** `test_editor.py` 288 asserts `"No Attack Hitbox"` in `var_hd_summary` through the hit-data path. No test calls
  this method by name.

---

## 2. State creation sites (cancel and whiff section)

| Name | Creation site | Type and default |
|---|---|---|
| `self.cancel_rules` | `app.py:353` (`parse_cancel_rules(repo_root)`); reassigned at `app.py:2148` (undo restore) | `List[CancelRule]` |
| `self.chain_tables` | `app.py:354` (`{}`); reassigned at `app.py:2301` (`parse_chain_tables(self.repo_root, char_id)`) | `Dict[str, List[int]]` |
| `self.plain_redirect` | `app.py:355` (`{}`); reassigned at `app.py:2302` (in the load path) | `Dict[(group, anim), (group, anim)]` |
| `self.atck_gauge_tbl` | `app.py:356` (`parse_atck_gauge_tbl(repo_root)`, tuple unpack); reassigned at `app.py:2149` (undo restore) and `4379` | list of ints |
| `self.edited_whiffs` | `app.py:392` (`{}`); cleared at `app.py:2323` (load path); restored at `app.py:2150` | `Dict[(path, line), (WhiffGaugeEntry, int)]` |
| `self.bounce_dirty` | `app.py:393` (`False`); reset in the load-path block at `app.py:2318-2322` | bool |
| `self.cancel_dirty` | `app.py:394` (`False`); reset at `app.py:2321`; restored at `app.py:2154`; cleared on save at `app.py:5050` | bool |
| `self.normal_whiff_dirty` | `app.py:395` (`False`); reset at `app.py:2322`; restored at `app.py:2155`; cleared on save at `app.py:5024` | bool |
| `self.var_cancel_status` | `app.py:602` | StringVar, `"Cancel Options: -"` |
| `self.var_cancel_jump` | `app.py:603` | BooleanVar, False |
| `self.var_cancel_special` | `app.py:604` | BooleanVar, False |
| `self.var_cancel_hyper` | `app.py:605` | BooleanVar, False |
| `self.var_whiff_normal` | `app.py:564` | list of four IntVar from `atck_gauge_tbl[:4]` |
| `self.var_whiff_sp_amt` | `app.py:565` | IntVar, 0 |
| `self.var_whiff_sp_label` | `app.py:566` | StringVar, `"No special whiff call matched"` |
| `self.var_hd_summary` | `app.py:545` | StringVar, `""` |
| `self.var_hd_chip_info` | `app.py:547` | StringVar, `"Chip: 0"` |
| `self.var_hd_meter_info` | `app.py:563` | StringVar, `""` |
| `self.var_hd_guard_time_eff` | `app.py:576` | StringVar, `""` |
| `self.var_hd_physics_detail` | `app.py:593` | StringVar, `""` |

The save-path clears at `app.py:5024` and `5050` were located by grep. The surrounding save code was not read in this stage.

---

## 3. Cross-section calls

- Cancel to hit data: `_sync_cancel_to_ui` calls `_current_hit_data` (4286). `_update_physics_readouts` calls
  `_current_hit_data` (4407). Hit-data methods call into this section: `_sync_hit_data_to_ui` calls `_sync_cancel_to_ui`
  (4018) and `_update_physics_readouts` (4085); `_on_hit_data_changed` calls `_update_physics_readouts` (4182);
  `_on_bounce_changed` calls it (4249).
- Cancel to whiff (hit-data section): `_apply_normal_whiff_table` calls `_sync_whiff_special_ui` (4382). The `edited_whiffs`
  entries written by `_apply_special_whiff` (4393-4394) are read by `_update_physics_readouts` (4416-4417).
- Cancel to frames (outside this section): `_sync_cancel_to_ui` calls `_current_frames` (4283), defined at `app.py` 2927.
- Cancel to action helpers: `_update_physics_readouts` calls `_action_dropdown_label` (4401, `app.py` 2389).
- Shared helpers: `_push_undo` (`app.py` 2182), `set_status` (`app.py` 5558).
- Entry points from the inspector build (inspector section): `_on_cancel_changed` (1714, 1715, 1718), `_apply_special_whiff`
  (1697), `_apply_normal_whiff_table` (1948).
- Other callers not read in full in this stage: `_sync_cancel_to_ui` at 2713, `_update_physics_readouts` at 2676.

---

## 4. Open questions

1. `_apply_normal_whiff_table` calls `_push_undo()` (4378) before `int(v.get())` (4379). A value that does not parse raises
   after an undo entry is pushed. Static reading; not run.
2. `_apply_special_whiff` writes the same amount to every whiff entry of the animation (4393-4394). Confirm this is intended
   when one animation has several `pl_gauge_add` calls.
3. `_update_physics_readouts` labels the hit number with `0x{:02X}` (4451, uppercase), while `_current_cancel_key` (4259) and
   `_on_hit_data_changed` (4240, hit_data section) use `0x{:02x}`. Cosmetic; confirm which case is intended.
4. `_update_physics_readouts` indexes `BOUNCE_PROP_NAMES[b_prop]` (4447) without the range check that `_sync_bounce_to_ui`
   uses (hit_data section, 4006). An out-of-range property from the combo would raise. Confirm the combo cannot produce one.
5. `_on_cancel_changed` has no `no_active_hit_data` check (4346-4347), unlike `_on_hit_data_changed`. With no hitbox,
   `_current_cancel_key` falls back to the special-move key (4261-4262). Confirm that is the intended behaviour.
6. `parse_atck_gauge_tbl(repo_root)` (`app.py` 356) takes no character argument, so the normal whiff table is shared by all
   characters. This is the same question as hit_data open question 7; it is recorded in both sections.
7. Only `_on_cancel_changed` is called directly by a test (`test_editor.py` 381). `_sync_cancel_to_ui`,
   `_current_cancel_key`, `_apply_normal_whiff_table`, `_apply_special_whiff` and `_update_physics_readouts` are not called by
   name in any `test_*.py` (grep). Their behaviour is exercised only through the status and summary text.
8. `_update_physics_readouts` is placed in the cancel span, but most of its callers are hit-data methods (section 3). Confirm
   the section split for the port.
