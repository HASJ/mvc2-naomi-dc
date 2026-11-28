# Stage 4 inventory: inspector in `tools/move_editor/app.py` and `tools/move_editor/key_actions.py`

Read-only inventory for the C port of the move editor (Stage 4, inspector section: the Hit Data inspector notebook with
its three tabs, and the Ctrl+Tab / Ctrl+Shift+Tab tab-cycling methods). Nothing in the repository was changed, no tests
were run, and no program was started.

Sources, all read line by line:

- `tools/move_editor/app.py` 1454-1749 (`_build_inspector`, with its inner closures `tab`, `bind_var_spin`, `add_chk`),
  1256 (the caller), 1003-1004 and 655-656 (key and menu dispatch, grep only).
- `tools/move_editor/key_actions.py` 59-74 (`key_inspector`, `key_inspector_next`, `key_inspector_prev`).
- `tools/move_editor/app.py` 352-353, 431, 484-488, 544-618 and 622 (variable and state creation sites, grep only for
  the exact lines; the variable names come from the build code).
- `tools/move_editor/session.py` 26-36 (`INSPECTOR_TABS`, `OLD_INSPECTOR_TABS`, the name-mapping function).
- `tools/move_editor/tooltip.py` 144 (`attach_tooltip`) and the `FIELD_TOOLTIPS` keys used by the build (grep: each
  quoted key is present in `tooltip.py`).
- `tools/move_editor/constants.py` 250-299 (`DM_TYPE_NAMES`, `ELEMENT_NAMES`, `GUARD_TYPE_NAMES`,
  `STRENGTH_LEVEL_NAMES`) and 324-330 (`BOUNCE_PROP_NAMES`).
- Callers and tests grepped across `tools/move_editor/` (`app.py`, `key_actions.py`, `test_*.py`).

Bare `app.py:NNN` means `tools/move_editor/app.py`. Line numbers are as read in this stage.

---

## 0. Method index

Method count for this section: **4** (`_build_inspector`, `key_inspector`, `key_inspector_next`, `key_inspector_prev`).
The three inner closures `tab`, `bind_var_spin` and `add_chk` are not methods and are described under method 1.

| # | Method | Span | Lines |
|---|---|---|---|
| 1 | `_build_inspector` | app.py 1454-1749 | 296 |
| 2 | `key_inspector` | key_actions.py 59-68 | 10 |
| 3 | `key_inspector_next` | key_actions.py 70-71 | 2 |
| 4 | `key_inspector_prev` | key_actions.py 73-74 | 2 |

---

## 1. Methods

### 1. `_build_inspector` (`app.py` 1454-1749)

- **Span:** 1454-1749 (296 lines).
- **Signature:** `def _build_inspector(self, parent: ttk.Frame) -> None:`
- **Effect:** Builds the "Move Property Summary" box above a three-tab notebook of Hit Data controls (hit, guard and stun,
  knockback and bounce, gauge, cancels and other fields), each control writing back through the hit-data handlers.
- **Callers:** `app.py:1256` (in the `_build_*` block of the move workspace, one of the inspector build calls).
- **Tk calls (verbatim literals):**
  - `ttk.LabelFrame(parent, text="Move Property Summary", padding=5)`, `pack(fill="x", pady=(0, 4))`.
  - `ttk.Label(sum_box, textvariable=self.var_hd_summary, font=("Consolas", 9), justify="left", wraplength=480)`.
  - `self.insp = ttk.Notebook(parent)`, `pack(fill="both", expand=True)`.
  - Tab titles through `_session.INSPECTOR_TABS[0..2]`: `"Hit, Guard & Stun"`, `"Knockback & Bounce"`,
    `"Gauge, Cancels & Other"` (see `session.py` 26).
  - Inner `tab(title)`: `ScrollableFrame(self.insp)`, `self.insp.add(sf, text=title)`, then `ColumnFlow(sf.inner)`.
  - Inner `bind_var_spin(parent_w, label, var, lo, hi, width=6, tip_key="")`: `ttk.Label(text=label)` packed left;
    `ttk.Spinbox(from_=lo, to=hi, textvariable=var, width=width, command=self._on_hit_data_changed)` packed left,
    `padx=(2, 8)`. Calls `_wire_field(sp, var, self._on_hit_data_changed, lo, hi, label.rstrip(":"))`.
  - Inner `add_chk(parent_w, text, var, cmd, tip_key="", padx=2)`: `ttk.Checkbutton(text=text, variable=var, command=cmd)`
    packed left.
  - Cell LabelFrames, in creation order, with their titles verbatim:
    - Tab 1: `"Attack Identity"` (padding 5); `"Damage, Chip & Attack Class"`; `"Guard, Strength, Stun & Timing"`.
    - Tab 2: `"Knockback, Launch Trajectory & Knockdown (On Hit / On Block)"`; `"Ground Bounce & Wall Bounce (src/pl_bounce.c)"`.
    - Tab 3: `"Gauge Generation (On Hit / On Whiff / On Block) [144 = 1 Bar]"`; `"Cancel Options (Current & Custom Overrides in src/pl_com.c)"`;
      `"Hit Spark, Sound, AI & Other Fields"`.
  - Tab 1, Attack Identity: `ttk.Label(text="Name / Note:")`; `ttk.Entry(textvariable=self.var_hd_comment)` with
    `_wire_field(ent_c, self.var_hd_comment, self._on_hit_data_changed, name="Name / Note")`.
  - Tab 1, Damage: `bind_var_spin` `"Damage on Hit:"` 0..255 width 6 (`hd_damage`); `ttk.Label(textvariable=self.var_hd_chip_info, style="Info.TLabel")`.
    `add_chk` texts: `"Special Move (Chip + Meter)"`, `"Hyper Combo (Chip + Scaling)"`, `"Cmd/Throw (0x40)"`,
    `"Chip Bit (0x80)"`, `"No Chip Damage"`, `"No Combo Scaling"`, `"Don't Count Combo"`, `"Non-Lethal (No KO)"`.
  - Tab 1, Guard: `ttk.Label(text="Guard:")`; `ttk.Combobox(textvariable=self.var_hd_guard, values=list(GUARD_TYPE_NAMES.values()),
    state="readonly", width=24)`. `ttk.Label(text="Strength:")`; `ttk.Combobox(... var_hd_strength, values=list(STRENGTH_LEVEL_NAMES.values()),
    state="readonly", width=24)`. Two `add_chk` texts: `"Lower-Body Hit Anim (K_LOW)"`, `"Max Block Push (K_BACK_MAX)"` (padx 6).
    `ttk.Label(text="Element:")`; `ttk.Combobox(... var_hd_element, values=list(ELEMENT_NAMES.values()), state="readonly", width=20)`.
  - Tab 1, timing: `bind_var_spin` labels with their ranges: `"Hitstop:"` 0..255 w5; `"Blockstun (0=default):"` 0..255 w5;
    `ttk.Label(textvariable=self.var_hd_guard_time_eff, style="Info.TLabel")`; `"Air Tech Lockout:"` 0..255 w5;
    `"Down Time:"` 0..255 w5; `"Throw Invuln:"` 0..63 w4; `"Dizzy/Stun:"` 0..255 w4; `"Hit Count:"` 0..255 w4;
    `"Armor Damage:"` 0..255 w4; `"Abyss Armor Dmg:"` 0..255 w4.
  - Tab 2, Knockdown: `ttk.Label(text="Knockdown Preset:")`; `self.cb_kd_preset = ttk.Combobox(textvariable=self.var_hd_kd_preset,
    values=presets, state="readonly", width=34)`. The ten `presets` strings, verbatim: `"Ground Hitstun (ZU = 0)"`,
    `"Air Launch - Techable (BU_O = 1)"`, `"Soft Knockdown - No Air Tech (dm_no = 2)"`,
    `"Hard Knockdown - No Air/Ground Tech (dm_no = 21)"`, `"Sweep Knockdown (AS = 4)"`,
    `"Launcher - Super Jump Cancel (BLACK_COMBO)"`, `"Air Combo Finisher (AERIAL_FINISH)"`,
    `"Slam - Soft Knockdown (dm_no = 17)"`, `"Dizzy Crumple (dm_no = 16)"`, `"Snapback (dm_no = 12)"`.
    `ttk.Button(text="Apply Preset", command=self._apply_kd_preset)`.
  - Tab 2, reaction: `ttk.Label(text="Reaction Type:")`; `ttk.Combobox(textvariable=self.var_hd_dm_no, values=dm_vals,
    state="readonly", width=38)`; `ttk.Label(textvariable=self.var_hd_dm_desc, style="Muted.TLabel", wraplength=480)`.
    `add_chk` texts: `"Launcher (Super Jump Cancel)"`, `"Aerial Finisher"`, `"Camera Follow Offscreen"`,
    `"Fixed Angle (NO_VEC)"`, `"No Corner Pushback (NO_ZU)"`, `"Ignore Weight (NO_WEIGHT)"`.
  - Tab 2, power and angle: `bind_var_spin` `"Knockback Power (0..15):"` 0..15 w5 (`hd_power`);
    `bind_var_spin` `"Launch Angle (0..31):"` -128..127 w5 (`hd_vector`); `ttk.Scale(from_=0, to=31,
    variable=self.var_hd_vector, orient="horizontal", length=110)`. `ttk.Label(textvariable=self.var_hd_physics_detail,
    font=("Consolas", 9), justify="left", style="InfoDark.TLabel")`.
  - Tab 2, bounce: `ttk.Label(text="Bounce Property:")`; `ttk.Combobox(textvariable=self.var_bounce_prop, values=b_vals,
    state="readonly", width=36)`. `add_chk` texts: `"Require Airborne Target"`, `"Suppress Offscreen Camera"` (padx 6).
    `ttk.Label(text="Bounce Height:")`; `ttk.Entry(textvariable=self.var_bounce_height, width=6)` with
    `_wire_field(e_bh, self.var_bounce_height, self._on_bounce_changed, name="Bounce Height")`.
  - Tab 3, gauge: `bind_var_spin` `"On Hit Base (0..63):"` 0..63 w5 (`hd_shc`); `add_chk` `"No Attacker Meter on Hit"`
    (padx 0); `ttk.Label(textvariable=self.var_hd_meter_info, style="Plain.TLabel", wraplength=480)`.
    `ttk.Label(text="On Whiff (Special Move):")`; `ttk.Spinbox(from_=-144, to=144, textvariable=self.var_whiff_sp_amt, width=5)`;
    `ttk.Button(text="Update pl_gauge_add", command=self._apply_special_whiff)`;
    `ttk.Label(textvariable=self.var_whiff_sp_label, style="Muted.TLabel", wraplength=480)`.
    `ttk.Label(text="On Whiff for normals is one table for every character: Gauge tables workspace.", style="Muted.TLabel")`.
    `ttk.Label(text="On Block Gain: +0 extra hit meter (block only grants startup whiff gauge if applicable; chip via Guard Flags).",
    style="Muted.TLabel")`.
  - Tab 3, cancels: `ttk.Label(textvariable=self.var_cancel_status, font=("Consolas", 8), style="InfoDark.TLabel")`;
    `add_chk` texts: `"Grant Jump Cancel"` (padx 2), `"Grant Special Cancel"` (padx 8), `"Grant Hyper Cancel"` (padx 2).
  - Tab 3, other: `bind_var_spin` labels with ranges: `"Hit Spark:"` 0..255 w5 (`hd_mark`); `"Hit Sound:"` 0..255 w5 (`hd_se`);
    `"Score:"` (`hd_score`); `"Range Byte:"` (`hd_range`); `"AI Answer:"` (`hd_cpu_ans`); `"AI Range Box 1:"` (`hd_rbox1`);
    `"AI Range Box 2:"` (`hd_rbox2`); `"Special Flag (unk_13):"` 0..255 w4 (`hd_unk13`); `"Hyper/Move ID (unk_15):"`
    (`hd_unk15`); `"Pad [0] (unk_1a[0]):"` (`hd_unk1a0`); `"Pad [1] (unk_1a[1]):"` (`hd_unk1a1`). All 0..255 except where noted.
- **Tooltips:** `attach_tooltip` on the keys below. Direct subscripts `FIELD_TOOLTIPS["..."]` (no `in` guard): `hd_comment`
  (1504), `hd_guard` (1541), `hd_strength` (1549), `hd_element` (1561), `hd_kd_preset` (1609), `hd_dm_no` (1619),
  `hd_vector` (1646, on the slider), `hd_bounce_prop` (1662), `hd_bounce_height` (1674), `whiff_sp` (1693 and 1696),
  `gauge_note` (1702). Guarded (`if tip_key and tip_key in FIELD_TOOLTIPS`) through `bind_var_spin` and `add_chk`: every
  `tip_key` passed to them, i.e. `hd_*` keys plus `cancel_jump`, `cancel_special`, `cancel_hyper`. A missing guarded key
  shows no tooltip without an error. Every quoted key above is present in `tooltip.py` (grep).
- **Bindings:** `<<ComboboxSelected>>` on `cb_g` (1540), `cb_s` (1548), `cb_el` (1560), `cb_dm` (1618), `cb_b` (1661),
  each bound to a `lambda _e:` that calls a handler. `cb_kd_preset` has no binding; its button is the trigger.
  The slider `command` is `lambda _v: self._on_vector_slider()` (1644).
- **Event fields read:** none. The `_e` and `_v` lambda arguments are discarded.
- **State read (build time):** `_session.INSPECTOR_TABS` (session.py 26), `FIELD_TOOLTIPS` (tooltip.py), `GUARD_TYPE_NAMES`,
  `STRENGTH_LEVEL_NAMES`, `ELEMENT_NAMES`, `DM_TYPE_NAMES`, `BOUNCE_PROP_NAMES` (constants.py, values listed in section 2),
  and the variables in section 2.
- **State written:** `self.insp` (1459); `self._insp_flows` (1462, list, appended in `tab()` at 1471); `self._scrollers`
  (appended in `tab()` at 1469); `self.cb_kd_preset` (1607). All variables stay as created in `_init_vars`; the build only
  binds them to widgets.
- **Calls out:** `ScrollableFrame` (`app.py:249`), `ColumnFlow` (`col_flow.py:25`), `ColumnFlow.cell()` (`col_flow.py:34`,
  called as `t_hit.cell()`, `t_kb.cell()`, `t_gauge.cell()`), `attach_tooltip` (`tooltip.py:144`), `self._wire_field`
  (`app.py:822`), `_session.INSPECTOR_TABS`. Handlers bound (not called at build time): `_on_hit_data_changed` (4093),
  `_on_bounce_changed` (4222), `_on_cancel_changed` (4345), `_on_vector_slider` (4087), `_apply_kd_preset` (4185),
  `_apply_special_whiff` (4386).
- **Number formatting:** none computed. The bounce property values are built as `f"{pid}: {sym} ({desc})"` (1658). The
  Combobox values for guard, strength and element are the dict values from constants (`"N: name"` form, per constants).
  The Reaction Type values are `pair[0]` of each `DM_TYPE_NAMES` entry (1615). Spinbox ranges are plain integers.
- **Tests:** no test calls `_build_inspector` by name. `test_polish14.py` 314-325 checks the tab titles (317), that the
  hit-data variables are bound to widgets (323), and `cb_kd_preset` (325). `test_layout_shell.py` 136-141 walks each tab's
  widgets for reading order. Both were grepped, not run.

### 2. `key_inspector` (`key_actions.py` 59-68)

- **Span:** 59-68 (10 lines).
- **Signature:** `def key_inspector(self, delta: int) -> None:`
- **Effect:** Ctrl+Tab and Ctrl+Shift+Tab move the inspector notebook to the next or previous tab, after showing the Move
  workspace, and set the status line to the new tab name.
- **Callers:** `key_inspector_next` (71) and `key_inspector_prev` (74) only. No direct caller outside `key_actions.py` (grep).
- **Tk calls (verbatim literals):** `self.set_status(f"Inspector: {self.insp.tab(nxt, 'text')}.")` (68). Tab names are read
  from the notebook, not written here.
- **Event fields read:** none (the key handler is dispatched without an event object used here).
- **State read:** `self.insp.tabs()`, `self.insp.select()`.
- **State written:** the notebook selection through `self.insp.select(nxt)` (67). Status line through `set_status` (68).
- **Calls out:** `self._show_move_workspace()` (61, defined outside this span, not read in this stage), `self.insp.tabs()`,
  `self.insp.select()`, `self.insp.tab()`, `set_status`.
- **Logic:** If no tabs, return. Current index is the selected tab's position, or 0 when the selection is not in the list.
  The next tab is `tabs[(cur + delta) % len(tabs)]`, so it wraps at both ends.
- **Number formatting:** none.
- **Tests:** `test_keyboard2.py` 116-151 (Ctrl+Tab cycle and wrap, including the tab list at 141 and the expected
  selections at 144, 147, 149, 151), `test_polish14.py` 366-372 (`key_inspector(1)` at 369 across the three tabs).

### 3. `key_inspector_next` (`key_actions.py` 70-71)

- **Span:** 70-71 (2 lines).
- **Signature:** `def key_inspector_next(self) -> None:`
- **Effect:** Moves the inspector to the next tab (Ctrl+Tab).
- **Callers:** `app.py:655` (dispatch dict entry `"insp_next"`), and `app.py:1003` (`_mcmd` menu entry "Next tab"). The key
  itself is bound in `keymap.py:57` (`<Control-Tab>`, "Next inspector tab").
- **Tk calls (verbatim literals):** none.
- **Event fields read:** none.
- **State read / written:** none directly; delegates to `key_inspector`.
- **Calls out:** `self.key_inspector(1)` (71).
- **Number formatting:** none.
- **Tests:** `test_keyboard2.py` 116-151 (Ctrl+Tab through the dispatch, by name of the key).

### 4. `key_inspector_prev` (`key_actions.py` 73-74)

- **Span:** 73-74 (2 lines).
- **Signature:** `def key_inspector_prev(self) -> None:`
- **Effect:** Moves the inspector to the previous tab (Ctrl+Shift+Tab).
- **Callers:** `app.py:656` (dispatch dict entry `"insp_prev"`), and `app.py:1004` (`_mcmd` menu entry "Previous tab"). The key
  itself is bound in `keymap.py:58` (`<Control-Shift-Tab>`, `<Control-ISO_Left_Tab>`, "Previous inspector tab").
- **Tk calls (verbatim literals):** none.
- **Event fields read:** none.
- **State read / written:** none directly; delegates to `key_inspector`.
- **Calls out:** `self.key_inspector(-1)` (74).
- **Number formatting:** none.
- **Tests:** `test_keyboard2.py` 116-151 (Ctrl+Shift+Tab wrap at 149-151), `test_polish14.py` 366-372.

---

## 2. State creation sites (inspector-related)

Created in `_init_vars` (`app.py` 544-618) or `__init__`. The build only binds them to widgets. Names are the ones the
build passes to `textvariable`, `variable` or `Entry`/`Spinbox`.

| Name | Creation site | Type and default |
|---|---|---|
| `self.insp` | `app.py:1459` (`_build_inspector`) | `ttk.Notebook` |
| `self._insp_flows` | `app.py:1462` (`_build_inspector`) | list of `ColumnFlow` |
| `self._scrollers` | `app.py:431` (`__init__`) | list of `ScrollableFrame`, appended by `tab()` at 1469 |
| `self.cb_kd_preset` | `app.py:1607` (`_build_inspector`) | `ttk.Combobox` |
| `var_hd_summary` | `app.py:545` | StringVar, `""` |
| `var_hd_comment` | `app.py:544` | StringVar, `""` |
| `var_hd_damage` | `app.py:546` | IntVar, 0 |
| `var_hd_chip_info` | `app.py:547` | StringVar, `"Chip: 0"` |
| `var_hd_special`, `var_hd_hyper`, `var_hd_cls40`, `var_hd_cls80` | `app.py:548-551` | BooleanVar, False |
| `var_hd_no_chip`, `var_hd_no_weight`, `var_hd_no_scale`, `var_hd_no_combo`, `var_hd_no_ko` | `app.py:553-557` | BooleanVar, False |
| `var_hd_black_combo`, `var_hd_aerial_fin` | `app.py:558-559` | BooleanVar, False |
| `var_hd_shc` | `app.py:561` | IntVar, 0 |
| `var_hd_shc_nogauge` | `app.py:562` | BooleanVar, False |
| `var_hd_meter_info` | `app.py:563` | StringVar, `""` |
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
| `var_cancel_status` | `app.py:602` | StringVar, `"Cancel Options: -"` |
| `var_cancel_jump`, `var_cancel_special`, `var_cancel_hyper` | `app.py:603-605` | BooleanVar, False |
| `var_hd_mark`, `var_hd_se` | `app.py:608-609` | IntVar, 0 |
| `var_hd_score` | `app.py:610` | IntVar, 4 |
| `var_hd_range` | `app.py:611` | IntVar, `0x60` |
| `var_hd_cpu_ans`, `var_hd_rbox1`, `var_hd_rbox2`, `var_hd_unk13`, `var_hd_unk15`, `var_hd_unk1a0`, `var_hd_unk1a1` | `app.py:612-618` | IntVar, 0 |
| `_suppress_callbacks` | `app.py:622` | bool (read by the handlers, not by the build) |

Constants used by the build, with their location: `GUARD_TYPE_NAMES` (constants.py 286-291), `STRENGTH_LEVEL_NAMES`
(293-299, values `"0xNN: ..."`), `ELEMENT_NAMES` (275-284), `DM_TYPE_NAMES` (250-273, values `"N: name - desc"`),
`BOUNCE_PROP_NAMES` (324-330, `(pid, sym, desc)` tuples). The `session.py` names: `INSPECTOR_TABS` (26), `OLD_INSPECTOR_TABS`
(27-29), with the name mapping at session.py 36.

---

## 3. Cross-section calls

- Inspector to hit data: every bound handler (`_on_hit_data_changed`, `_on_bounce_changed`, `_on_cancel_changed`,
  `_on_vector_slider`, `_apply_kd_preset`, `_apply_special_whiff`) is defined in another section. See the hit_data and
  cancel inventories.
- Inspector to dock: none. `_build_inspector` does not call dock methods.
- Inspector to key dispatch: `app.py` 655-656 (`insp_next`, `insp_prev`) and `app.py` 1003-1004 (menu "Next tab",
  "Previous tab") call `key_inspector_next` and `key_inspector_prev`.
- Inspector to session: `_session.INSPECTOR_TABS` (session.py 26) gives the tab titles. `OLD_INSPECTOR_TABS` (27-29) maps
  older tab names. `test_keyboard2.py` 690-722 saves and restores the selected tab title by name.
- `key_inspector` calls `_show_move_workspace()` (defined outside the inspector span; not read in this stage).

---

## 4. Open questions

1. The `Launch Angle (0..31):` label and the slider are 0..31, but the spinbox is -128..127 (`app.py:1643`). The
   hit-data handler also clamps to -128..127 (`_on_hit_data_changed`, 4167). Which range is intended?
2. `bind_var_spin` attaches `command=self._on_hit_data_changed` (1478) and `_wire_field` also calls it (1480). Each arrow-key
   step can therefore call the handler twice, and each call pushes an undo entry (4099). The same pattern is in the dock
   inventory, open question 9.
3. Twelve `FIELD_TOOLTIPS["..."]` subscripts are not guarded by `in FIELD_TOOLTIPS` (section 1, Tooltips). A key missing from
   `tooltip.py` raises `KeyError` at build time and stops the inspector from opening. All twelve keys are present in
   `tooltip.py` (grep only; no runtime check was run).
4. `OLD_INSPECTOR_TABS` maps legacy names such as `"Hit"` and `"Gauge"` to the current titles (session.py 27-30). The
   mapping function is at session.py 36. Confirm the legacy names are still needed.
5. The Knockdown Preset values include a `dm_no = 2` branch that also matches `dm_no = 21`. That is a static finding in the
   hit-data section (`_apply_kd_preset`, 4197 and 4199), not checked here. It affects the Hard Knockdown preset, which
   is in this tab.
6. `var_hd_kd_preset` defaults to `"Select preset to apply..."` (585), which is not one of the ten `presets` values
   (1595-1606). The guard at `_apply_kd_preset` 4188 only catches the default. Confirm that a user cannot reach the
   default through the Combobox, since it is `readonly`.
7. The inspector build has no test that asserts a tooltip is attached to each control. Only the tab titles and bound
   variables are checked (`test_polish14.py` 317-325).
