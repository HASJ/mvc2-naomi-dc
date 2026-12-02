# Move Editor Form Fixes Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps are tracked with this repo's markers: `[]` to do, `[/]` in progress, `[-]` deferred, `[x]` done. Update the marker in this file as each step advances.

**Goal:** The move editor's forms stop losing values on an edit, and gain the four properties the analysis of 2026-11-24 found missing and cheap to add: frame draw priority, frame shadow, the turned lift of a held animation, and each character's defence rate.

**Architecture:** A small pure module, `field_bits.py`, holds the rules (keep the bits a control does not own; label a value that has no name; read and write the lift word; say when the game does not read a lift). The Tk handlers in `app.py` call it, so the rules are unit-tested without a window, and one round-trip test per form proves that loading a row and writing it back changes no byte. The new fields follow the patterns already in the file: `spin()` with `_wire_field` for frame fields, a `_Spec` for the Character tab, `FIELD_TOOLTIPS`, `READ_BY` and `TEXT_TIPS` for hover help.

**Tech Stack:** Python 3, Tkinter/ttk, `unittest`. No game source changes and no port rebuild.

**Spec:** none on disk. The findings this plan implements are in the next section. They were checked against the source and against all 59 characters' data on 2026-11-24, and the test fixtures below were run against the editor as it is today.

**Agent Mail:** the task thread is `task-move-editor-form-fixes` in this repo's project (MCP endpoint `http://127.0.0.1:8765/mcp/`, dashboard `http://127.0.0.1:8766/`). Its first snapshot, `planned`, was posted on 2026-11-24. A session that executes the plan registers with `macro_start_session`, posts each change of state to its own inbox in that thread with the topic `task-state`, and reserves a task's files before a worker edits them, as `J:/Users/Dudu/.config/mcp-agent-mail/COORDINATION.md` says.

## Execution

Decided by the user on 2026-11-24: the plan is approved as written, and it runs subagent-driven in a fresh session.

- The executing session is the supervisor. It dispatches one `worker` (sonnet/high) per task, one writer at a time, and updates the markers in this file.
- The supervisor reviews each task's diff and runs the task's tests itself before the commit step. It uses a `reviewer` agent only if the user asks: that standing rule of the user takes the place of the skill's reviewer per task.
- State at the handoff: branch `feat/v0.6-training-mode` at `7522247`, nothing of the plan implemented, this file untracked. Ask the user before committing this file.

Decided by the user on 2026-11-24, after Task 5, when the session had passed the 250k context guard and stopped to ask:

- The plan finishes in the same session.
- The review finding of Task 4 is fixed in this plan, as Task 6b: a number applied in `Lift:` while `Turned lift` is unticked changed no word, but cloned a shared FrameBox row, added an undo step and marked the character changed.
- This file is committed when the run ends (Task 7, Step 4).
- The remaining work runs in parallel, each worker in its own worktree. Tasks 6 and 6b each get a `worker` (sonnet/high) in a worktree of its own (`wt/formfix-task6` and `wt/formfix-lift`, both detached at `43c042f`). The workers still do not commit: the supervisor applies each worker's diff to the branch's working tree, runs the tests there and commits. Task 7 runs after both, because its test run has to see them.

Decided by the user on 2026-11-24, during Task 7's test run: no more test runs ("stop with the constant testing"). The supervisor stopped the full run of Task 7, Step 1, about four minutes in, and finished the plan without it.

## Findings this plan implements

1. **Strength above Heavy is wiped (bug).** The Strength dropdown names only `0x00` to `0x30` (`tools/move_editor/constants.py:293-298`). A row with another level loads as "None" (`app.py:4011`), and any edit of that row writes 0 back (`app.py:4101`). 32 real rows in 8 characters use level `0x40`: Hulk's 5HP, 5HK, 2HK, launcher and Gamma Wave, Chun-Li's 5HP, 2HP and the last kick of Senretsu Kyaku, Wolverine's and Bone Wolverine's 2HP, and hyper rows of Dan, Silver Samurai, Captain Commando and Servbot. In the game the level picks the knock-back step row, `back_step_tbl[(level >> 4) - 1]` (`src/pl_dmg.c:839-841`), so `0x40` is the fourth row, `back_step_3`. It keeps Heavy's 18-frame default guard time (`src/pl_dmg.c:665-671`), but plays the light hit and guard animations and the small hit mark, because those test for `0x20` and `0x30` only (`src/pl_dmg.c:1344-1346`, `1616-1618`, `2551-2554`). Levels `0x60` and `0x70` would read past the 5 rows of `back_step_tbl`; only junk rows of the Abyss forms hold them.
2. **Other values the forms drop on an edit.** The same handlers rebuild a byte from the bits they show. A field-by-field sweep of every byte value found exactly these, and no other:
   - Hit row (`_on_hit_data_changed`, `app.py:4059-4149`): `hit_flag` bit `0x01` (6 real rows), `shc` bit `0x80` (11 real rows), the upper two bits of `catch_ng_time`, the upper nibble of `power`, and a guard nibble other than 0, 2, 4, 8 (`app.py:4008`). The last three occur only in the Abyss forms' rows.
   - Frame (`_on_frame_fields_changed`, `app.py:3022-3029`): the low five bits of the attack byte, set on 808 frames in 22 characters. The game masks the byte with `0xE0` everywhere except two whole-byte uses (`src/s_pl04.c:139`, `src/pls2f_04.c:171`).
   - Box flags (`_on_hb_flags_changed`, `app.py:3890-3894`): bits `0x6000` of `atck_box2` and bit `0x8000` of `body_box3`.
3. **Frame properties with no field.** `cg_prio` is a signed byte added to the draw priority (`pl_prio_set`, `src/pl_sub.c:724`); 19 values are in use. `cg_shadow` is the shadow: `0xFF` none, the low 5 bits an offset index, the top 3 bits a size index (`shadow_main`, `src/shadow.c:43-56`); it is non-zero on 21,500 of 68,280 frames.
4. **The turned lift.** `catch_box2` with bit `0x8000` is not a box: its low byte is a lift. While a character is turned, `pl_rot_ofs_set` (`src/pl_dm.c:19-33`) takes the first frame of the held animation it is in (group 16, `Char_Caught`), reads that frame's FrameBox row and sets `rot_ofs_y = -(Uint8)catch_box2 / 2`. 343 real rows in 56 characters hold a lift; 1,223 of the 1,283 held animations have one on their first frame, and no later frame has one. The routine indexes the row with `(Uint8)frame_box_no`, so it only reaches rows 0 to 255 (the largest table has 219 rows). Without bit `0x8000`, a non-zero `catch_box2` is a second catch box (`catch_ck`, `src/hit.c:345-346`); no real row uses that.
5. **Defence rate.** `def_rate_tbl[pl_type] / 32` multiplies the damage a character takes (`dm_calc`, `src/pl_dmg.c:524`): Ryu 32, Zangief 28, Morrigan 38 (`docs/HOW_THE_GAME_WORKS.md:671` gives the same). A hit never does less than 1. The table has 118 numbers; the characters are the first 59. The Character tab does not list it.
6. **Copied tables.** `constants.py` holds hand copies of `dm_pow_tbl`, `back_spd_tbl`, `back_step_0`..`4` and `weight_tbl` from `src/chrdef.c` for the knock-back readout. They match today; nothing checks that they keep matching.

## Not in this plan

Each of these is its own design and plan:

- [-] A hold-position (`CATCH_POS`) editor. The positions exist only in part 3 of `PLXX_DAT.BIN`, not in `data/`, so it first needs a decision on where edits are stored and how Save applies them.
- [-] A slot for the second catch box (`catch_box2` without bit `0x8000`): no real row uses it. This plan leaves such a word untouched.
- [-] Editing the zoom rows (`SPR_PRM`), a loop target, or adding an animation.
- [-] The computer's five AI lists, the global tables (combo scaling, guard, gauge by combo), and names for the hit sounds and hit marks.
- [-] Properties that live in character code: command inputs, projectile tables, `ATR_*` attack attributes, armour and throw protection set by routines.

## Global Constraints

- Work in `mvc2-naomi-dc/`. Run tests from `mvc2-naomi-dc/tools/` with `python -m unittest <module> -v`.
- Shell commands run in `pwsh`, never Windows PowerShell 5.1.
- No command may take the focus or show a window. Tests build the editor on a withdrawn root (`tk.Tk()` then `withdraw()`), as `test_editor.py` does. No game run is needed.
- Tests never call Save and never write under `data/`, `src/` or `ports/build-dist/`. A test that needs files writes to a `tempfile.TemporaryDirectory()`.
- Edit only the files a task lists. `docs/Ultimate Marvel vs Super Capcom 2 - Character balance.md` is modified in the working tree by the user: do not touch or stage it.
- Another session commits on this branch. It reached `7522247` (v0.6.23.3.13) on 2026-11-24 without touching the files this plan changes. Check `git status` and `git log` before editing, and take the version number from `tools/version.py` at commit time.
- Only the supervisor commits, tags or moves a branch. A worker stops before the commit step, leaves its changes uncommitted and reports its file list.
- Every commit: run `python tools/version.py bump <kind>` first, stage `VERSION` with the change, start the subject with the new version, then run `python tools/version.py tag`. If the tag already exists, stop and tell the user; never `git tag -f`; never push tags. No `Co-Authored-By` trailer.
- One logical change per commit.
- Every new control has a tooltip, or `test_tooltips.py` fails. The rules (`tooltip.py:531`, `apply_tooltips`): a widget bound to `self.var_x` gets `FIELD_TOOLTIPS["x"]`; a label gets the key that `TEXT_TIPS` gives its text. A key that starts with `fr_`, `hd_` or `hb_` needs a `READ_BY` entry naming a source file, unless `test_tooltips.py` lists it in `EDITOR_ONLY`. Number fields go through `_wire_field`.
- A report separates what was verified, and how, from what was not.

## Review Focus

- A lift edited where the game never reads it (a frame that is not the first frame of a held animation): the editor says so beside the field. Pinned by Task 4, `test_lift_note_names_the_frames_the_game_does_not_read` and `test_the_note_follows_the_frame`.
- A lift on a FrameBox row above 255, which Clone FrameBox can reach from Wolverine's 219 rows: the note names the row the game really reads. Pinned by Task 4, `test_lift_note_names_the_frames_the_game_does_not_read`.
- An edited value must survive Save and reload, not only the form: level `0x40` on a row that never had it, priority -128, shadow `0xFF`, lift 255. Pinned by the `..._survive_save_and_reload` tests of Tasks 1, 3 and 4.
- An "Unknown" label must not stay on the dropdown when the next row has a named value. Pinned by Task 1, `test_a_named_level_replaces_an_unknown_label`.
- Undo and "Clone Shared on Edit" for the lift: a shared FrameBox row is cloned before the change, and undo puts the frame back on its old row. Pinned by Task 4, `test_lift_edit_undoes_and_clones_a_shared_row`.

---

### Task 1: The hit row form loses no value

**Files:**
- Create: `tools/move_editor/field_bits.py`
- Create: `tools/move_editor/test_field_bits.py`
- Create: `tools/move_editor/test_form_round_trip.py`
- Modify: `tools/move_editor/constants.py:293-298` (`STRENGTH_LEVEL_NAMES`)
- Modify: `tools/move_editor/app.py:4008`, `4011`, `4082-4099`, `4114`, `4131`
- Modify: `tools/move_editor/tooltip.py:227` (`hd_strength`)

**Interfaces:**
- Produces, in `field_bits.py`:
  - `merge_bits(old: int, new: int, owned: int) -> int`: `new` inside the mask `owned`, `old` outside it.
  - `choice_label(names: Mapping[int, str], value: int, hex_digits: int = 0) -> str`: `names[value]`, or `"<value>: Unknown"` with the value in decimal, or in hex with that many digits when `hex_digits > 0` (`"0x60: Unknown"`).
- Produces, in `test_form_round_trip.py`:
  - `class EditorCase(unittest.TestCase)`: `setUpClass` builds one withdrawn `MoveEditorApp` as `cls.app` (`cls.root` and `cls.repo = find_repo_root()` beside it), and `tearDownClass` calls `cls.app.stop_play()` and destroys the root. `setUp` runs `self.app.load_char(0x1E, prompt_dirty=False)` (a fresh copy of Akuma's data, about 1.6 s), selects his first special state with `self.app._select_action(next(a for a in self.app.filtered_actions if a.group == 21))` and sets `self.app.var_clone_shared` to `False`. That state has a hit row, and its frame is on FrameBox row 5.
  - `save_reload(repo: Path, data: c_data.CharSourceData) -> c_data.CharSourceData`: writes `data` as C into a temporary tree and returns `c_data.load_character(tmp, data.char_id)` of it. The recipe is the one of `test_editor.py:69-85`: the folders `data/`, `include/` and `src/`, `include/pl00_def.h` and `src/s_pl00.c` copied in, then `save_char_c`, `save_frame_box_c`, `save_hit_c` and `save_hit_dt_c`.
  - Both new test modules start like `test_editor.py:1-25`: the `sys.path.insert` line, then the `move_editor` imports (`c_data`, `MoveEditorApp`, `find_repo_root`, `mock` from `unittest`).

- [x] **Step 1: Write the failing unit tests** in `test_field_bits.py`

```python
class FieldBitsTests(unittest.TestCase):
    def test_merge_bits_keeps_what_the_mask_leaves_out(self) -> None:
        self.assertEqual(merge_bits(0xFF, 0x00, 0xFE), 0x01)
        self.assertEqual(merge_bits(0x81, 0x7E, 0xFE), 0x7F)
        self.assertEqual(merge_bits(0x8060, 0x0000, 0x8000), 0x0060)

    def test_choice_label_names_a_value_or_keeps_its_number(self) -> None:
        self.assertEqual(choice_label(STRENGTH_LEVEL_NAMES, 0x10, 2), STRENGTH_LEVEL_NAMES[0x10])
        self.assertEqual(choice_label(STRENGTH_LEVEL_NAMES, 0x60, 2), "0x60: Unknown")
        self.assertEqual(choice_label(GUARD_TYPE_NAMES, 3), "3: Unknown")
        self.assertEqual(int(choice_label(STRENGTH_LEVEL_NAMES, 0x60, 2).split(":", 1)[0], 0), 0x60)

    def test_level_0x40_has_a_name(self) -> None:
        self.assertTrue(STRENGTH_LEVEL_NAMES[0x40].startswith("0x40: "))
```

- [x] **Step 2: Write the failing form tests** in `test_form_round_trip.py`

```python
HIT_BYTES = ("damage", "damage_type", "atck_kind", "damage_kind", "piyo", "hit_stop", "sandbag_time", "sleep_time",
             "power", "atck_range", "hit_mark", "score", "hit_se", "shc", "jug", "range_box", "range_box2", "hit_flag",
             "unk_13", "guard_time", "unk_15", "catch_ng_time", "abyss_jug", "hit_cnt", "cpu_answer_no",
             "unk_1a_0", "unk_1a_1")


class HitRowFormTests(EditorCase):
    def test_hit_row_survives_the_form_for_every_byte_value(self) -> None:
        hd = self.app._current_hit_data()
        self.assertIsNotNone(hd)
        self.assertFalse(self.app.no_active_hit_data)  # or the handler returns early and the test proves nothing
        with mock.patch.object(MoveEditorApp, "_push_undo", lambda _self: None):
            for b in range(256):
                for name in HIT_BYTES:
                    setattr(hd, name, b)
                hd.vector = b - 256 if b > 127 else b
                before = c_data.compile_hit_data_bin([hd])
                self.app._sync_hit_data_to_ui()
                self.app._on_hit_data_changed()
                self.assertEqual(c_data.compile_hit_data_bin([hd]), before, f"every byte = {b:#04x}")

    def test_a_named_level_replaces_an_unknown_label(self) -> None:
        hd = self.app._current_hit_data()
        hd.damage_kind = 0x60
        self.app._sync_hit_data_to_ui()
        self.assertEqual(self.app.var_hd_strength.get(), "0x60: Unknown")
        hd.damage_kind = 0x40
        self.app._sync_hit_data_to_ui()
        self.assertEqual(self.app.var_hd_strength.get(), STRENGTH_LEVEL_NAMES[0x40])
        hd.atck_kind = 0x03
        self.app._sync_hit_data_to_ui()
        self.assertEqual(self.app.var_hd_guard.get(), "3: Unknown")

    def test_level_0x40_survives_save_and_reload(self) -> None:
        d = c_data.load_character(self.repo, 0x00)
        d.hit_data[0].damage_kind = 0x41  # level 0x40 and an element, on Ryu's 5LP row, which never had the level
        r = save_reload(self.repo, d)
        self.assertEqual(r.hit_data[0].damage_kind, 0x41)
        self.assertEqual(c_data.compile_hit_data_bin(r.hit_data), c_data.compile_hit_data_bin(d.hit_data))
```

- [x] **Step 3: Run both modules and see them fail**

Run: `python -m unittest move_editor.test_field_bits move_editor.test_form_round_trip -v`
Expected: `test_field_bits` fails to import `field_bits`; the sweep fails at `every byte = 0x01`; the label test fails because level `0x60` shows as `0x00: None / Power-based`. `test_level_0x40_survives_save_and_reload` passes already: the C writer and reader keep the level today, and the test is there so that they go on keeping it.

- [x] **Step 4: Add `field_bits.py`** with `merge_bits` and `choice_label` as given under Interfaces.

- [x] **Step 5: Name level `0x40`** in `STRENGTH_LEVEL_NAMES`, after `0x30`:

```python
    0x40: "0x40: Above Heavy (4th pushback row - 18f default blockstun)",
```

Levels `0x50` to `0x70` get no name: no real row uses them, and `0x60` and `0x70` read past `back_step_tbl`.

- [x] **Step 6: Make the hit row form lossless** in `app.py`

  - `app.py:4008` and `4011`: the guard and strength labels come from `choice_label(GUARD_TYPE_NAMES, g)` and `choice_label(STRENGTH_LEVEL_NAMES, lv, 2)`. The write lines at `4070` and `4101` already parse the number before the colon, and a read-only combobox shows a text that is not in its list (the Reaction Type dropdown at `4028` relies on that today).
  - `app.py:4082-4097`: `hd.hit_flag = merge_bits(hd.hit_flag, hf, 0xFE)`.
  - `app.py:4099`: the new `shc` goes through `merge_bits(hd.shc, <new>, 0x7F)`.
  - `app.py:4114`: `merge_bits(hd.catch_ng_time, <clamped 0..63>, 0x3F)`.
  - `app.py:4131`: `merge_bits(hd.power, <clamped 0..15>, 0x0F)`.
  - No other field needs a change: `vector` comes back for every value from -128 to 127, and the class bits of `atck_kind` and the element, `K_BACK_MAX` and `K_LOW` bits of `damage_kind` already survive.

- [x] **Step 7: Say what level `0x40` does** in `FIELD_TOOLTIPS["hd_strength"]` (`tooltip.py:227`). Append this sentence to the text:

```
Level 0x40 (Hulk's and Chun-Li's heavy punches, some hypers) uses the fourth pushback row, back_step_3, with Heavy's 18F blockstun, but the light hit and guard animations and the small hit mark, because those test for 0x20 and 0x30 only.
```

- [x] **Step 8: Run the tests and see them pass**

Run: `python -m unittest move_editor.test_field_bits move_editor.test_form_round_trip move_editor.test_tooltips move_editor.test_editor -v`
Expected: all pass.

- [x] **Step 9: Commit (supervisor)**

```powershell
python tools/version.py bump fix
git add VERSION tools/move_editor/field_bits.py tools/move_editor/test_field_bits.py tools/move_editor/test_form_round_trip.py tools/move_editor/constants.py tools/move_editor/app.py tools/move_editor/tooltip.py
git commit -m "<new version> fix: the move editor's hit row form keeps strength levels above Heavy and every bit it does not show"
python tools/version.py tag
```

### Task 2: The frame and box forms keep the bits they do not show

**Files:**
- Modify: `tools/move_editor/app.py:3022-3029` (`_on_frame_fields_changed`), `3890-3894` (`_on_hb_flags_changed`)
- Test: `tools/move_editor/test_form_round_trip.py`

**Interfaces:**
- Consumes: `merge_bits` and `EditorCase` from Task 1.

- [x] **Step 1: Write the failing tests**

```python
class FrameAndBoxFormTests(EditorCase):
    def test_frame_attack_byte_survives_the_form(self) -> None:
        with mock.patch.object(MoveEditorApp, "_push_undo", lambda _self: None):
            for b in range(256):
                self.app._current_frame().atck = b
                self.app._sync_frame_to_ui()
                self.app._on_frame_fields_changed()
                self.assertEqual(self.app._current_frame().atck, b, f"atck = {b:#04x}")

    def test_box_flag_words_survive_the_form(self) -> None:
        fb = self.app.char_data.frame_boxes[self.app._current_frame().box]
        with mock.patch.object(MoveEditorApp, "_push_undo", lambda _self: None):
            for hi in range(0, 0x10000, 0x2000):
                fb.atck_box2, fb.body_box3 = hi | 0x0123, hi | 0x0045
                self.app._sync_hitbox_fields_to_ui()
                self.app._on_hb_flags_changed()
                self.assertEqual((fb.atck_box2 & 0xFFFF, fb.body_box3 & 0xFFFF), (hi | 0x0123, hi | 0x0045), f"{hi:#06x}")

    def test_the_throw_box_and_body3_controls_still_apply(self) -> None:
        fb = self.app.char_data.frame_boxes[self.app._current_frame().box]
        fb.atck_box2, fb.body_box3 = 0x2123, 0x8045
        self.app._sync_hitbox_fields_to_ui()
        self.app.var_hb_throw_bit.set(True)
        self.app.var_hb_body3_type.set("0x4000 (Type 6)")
        self.app._on_hb_flags_changed()
        self.assertEqual((fb.atck_box2 & 0xFFFF, fb.body_box3 & 0xFFFF), (0xA123, 0xC045))
```

- [x] **Step 2: Run and see them fail**

Run: `python -m unittest move_editor.test_form_round_trip.FrameAndBoxFormTests -v`
Expected: the attack byte fails at `atck = 0x01`; the box words fail at `0x2000`; the third test gets `(0x8123, 0x4045)`.

- [x] **Step 3: Keep the unshown bits**

  - `app.py:3029`: `fr.atck = merge_bits(fr.atck, atck, 0xE0)`. The attack byte is the only frame field the form changes; the others come back for every value.
  - `app.py:3890-3891`: the throw checkbox owns bit `0x8000` of `atck_box2` and nothing else.
  - `app.py:3892-3894`: the Body3 Type dropdown owns bits `0x6000` of `body_box3` and nothing else.

- [x] **Step 4: Run and see them pass**

Run: `python -m unittest move_editor.test_form_round_trip move_editor.test_editor -v`
Expected: all pass.

- [x] **Step 5: Commit (supervisor)**

```powershell
python tools/version.py bump fix
git add VERSION tools/move_editor/app.py tools/move_editor/test_form_round_trip.py
git commit -m "<new version> fix: the move editor's frame and box forms keep the bits of the attack byte and the box words they do not show"
python tools/version.py tag
```

### Task 3: Draw priority and shadow in the frame form

**Files:**
- Modify: `tools/move_editor/app.py:507-521` (variables), `1797-1799` (the Look group), `2981-2994` (`_sync_frame_to_ui`), `3016-3036` (`_on_frame_fields_changed`)
- Modify: `tools/move_editor/tooltip.py:155` (`FIELD_TOOLTIPS`), `384` (`READ_BY`), `456-486` (`TEXT_TIPS`)
- Modify: `tools/move_editor/test_tooltips.py:110-115` (the named-fields lists)
- Test: `tools/move_editor/test_form_round_trip.py`
- Only if one of them pins the list or the count of the frame form's controls: `tools/move_editor/test_layout_shell.py`, `test_keyboard2.py`, `test_polish14.py`. Add the two fields to that list and say so in the report.

**Interfaces:**
- Consumes: `EditorCase` and `save_reload` from Task 1.
- Produces: `MoveEditorApp.var_fr_prio` and `var_fr_shadow` (`tk.IntVar`), shown in the Look group as spinboxes labelled `prio:` (-128..127, the signed view the form already uses for `prm:` and `type:`) and `shadow:` (0..255).

- [x] **Step 1: Write the failing tests**

```python
class FramePrioShadowTests(EditorCase):
    def test_prio_and_shadow_show_and_apply(self) -> None:
        fr = self.app._current_frame()
        fr.prio, fr.shadow = 0x90, 0xE3
        self.app._sync_frame_to_ui()
        self.assertEqual((self.app.var_fr_prio.get(), self.app.var_fr_shadow.get()), (-112, 0xE3))
        self.app.var_fr_prio.set(-128)
        self.app.var_fr_shadow.set(0xFF)
        self.app._on_frame_fields_changed()
        fr = self.app._current_frame()
        self.assertEqual((fr.prio, fr.shadow), (0x80, 0xFF))
        self.assertTrue(self.app.dirty_data)

    def test_prio_and_shadow_survive_the_form_for_every_byte_value(self) -> None:
        with mock.patch.object(MoveEditorApp, "_push_undo", lambda _self: None):
            for b in range(256):
                fr = self.app._current_frame()
                fr.prio = fr.shadow = b
                self.app._sync_frame_to_ui()
                self.app._on_frame_fields_changed()
                fr = self.app._current_frame()
                self.assertEqual((fr.prio, fr.shadow), (b, b))

    def test_prio_and_shadow_survive_save_and_reload(self) -> None:
        def frames(data: c_data.CharSourceData) -> list:
            return [it for seq in data.sequences.values() for it in seq.items
                    if isinstance(it, c_data.CGFrame) and it.kind == "CG_FRAME"]

        d = c_data.load_character(self.repo, 0x00)
        a, b = frames(d)[:2]
        a.prio, a.shadow = 0x80, 0xFF  # -128, and no shadow
        b.prio, b.shadow = 0x7F, 0x1F
        r = save_reload(self.repo, d)
        self.assertEqual([(f.prio, f.shadow) for f in frames(r)[:2]], [(0x80, 0xFF), (0x7F, 0x1F)])
        self.assertEqual(c_data.compile_char_bin(r), c_data.compile_char_bin(d))
```

In `test_tooltips.py`, add `"prio:"` and `"shadow:"` to the label list and `"var_fr_prio"` and `"var_fr_shadow"` to the attribute list of `test_the_named_fields_are_covered_on_label_and_input`.

- [x] **Step 2: Run and see them fail**

Run: `python -m unittest move_editor.test_form_round_trip.FramePrioShadowTests move_editor.test_tooltips -v`
Expected: `test_prio_and_shadow_show_and_apply` fails with `AttributeError: ... has no attribute 'var_fr_prio'`, and the tooltip test reports `prio: has no tooltip`. The other two pass already (today the form does not touch the two bytes, and the C writer keeps them): they are there to fail if the new fields lose a value.

- [x] **Step 3: Add the two fields** to the Look group after `zoom:` with the `spin()` helper, load them in `_sync_frame_to_ui` and write them in `_on_frame_fields_changed` (`& 0xFF`).

- [x] **Step 4: Add the hover help**

  - `TEXT_TIPS` gains `"prio:": "fr_prio"` and `"shadow:": "fr_shadow"`, which puts the tip on the two labels; the spinboxes get it through their variable names.
  - `FIELD_TOOLTIPS["fr_prio"]` states: it is `cg_prio`, a signed byte added to the fighter's draw priority every frame, `prio = depth + cg_prio - pl_no + team_no * 5 - prio_ofs`; the field shows it signed, and the data files write it as a byte, so -128 is `0x80`, the commonest value. It does not say which way is in front: that was not checked.
  - `READ_BY["fr_prio"] = "src/pl_sub.c:pl_prio_set (prio = depth + cg_prio - pl_no + team_no * 5 - prio_ofs)"`
  - `FIELD_TOOLTIPS["fr_shadow"]` states: it is `cg_shadow`; `0xFF` draws no shadow; otherwise the low 5 bits pick the sideways offset in the character's row of `shadow_ofs_tbl` and the top 3 bits pick the size pair in `shadow_size_tbl`.
  - `READ_BY["fr_shadow"] = "src/shadow.c:shadow_main (0xff none; cg_shadow & 31 the offset in shadow_ofs_tbl, (cg_shadow >> 4) & 14 the size pair in shadow_size_tbl)"`

- [x] **Step 5: Run and see them pass**

Run: `python -m unittest move_editor.test_form_round_trip move_editor.test_tooltips move_editor.test_editor move_editor.test_layout_shell move_editor.test_keyboard2 move_editor.test_polish14 -v`
Expected: all pass.

- [x] **Step 6: Commit (supervisor)**

```powershell
python tools/version.py bump minor
git add VERSION tools/move_editor/app.py tools/move_editor/tooltip.py tools/move_editor/test_tooltips.py tools/move_editor/test_form_round_trip.py
git commit -m "<new version> feat: the move editor's frame form edits a frame's draw priority and shadow"
python tools/version.py tag
```

### Task 4: The turned lift of a held animation

**Files:**
- Modify: `tools/move_editor/field_bits.py`, `tools/move_editor/test_field_bits.py`
- Modify: `tools/move_editor/app.py:524-533` (the box variables), `1417-1435` (the Hitbox Editor bar: a third row after `hb_r2`), `3794-3805` (`_sync_hitbox_fields_to_ui`), `3880-3897` (`_on_hb_flags_changed`)
- Modify: `tools/move_editor/tooltip.py:155` (`FIELD_TOOLTIPS`), `384` (`READ_BY`), `456-486` (`TEXT_TIPS`)
- Modify: `tools/move_editor/test_tooltips.py:39-45` (`EDITOR_ONLY`), `110-115` (the named-fields lists)
- Test: `tools/move_editor/test_form_round_trip.py`
- Only if one of them pins the rows or the controls of the Hitbox Editor bar: `tools/move_editor/test_layout_shell.py`, `test_keyboard2.py`, `test_polish14.py`. Add the new row to that list and say so in the report.

**Interfaces:**
- Consumes: `EditorCase` and `save_reload` from Task 1.
- Produces, in `field_bits.py`:
  - `catch2_lift(word: int) -> Optional[int]`: the lift byte (0..255) of a `catch_box2` word, or `None` when bit `0x8000` is clear. The word may be a signed or an unsigned 16-bit number.
  - `with_catch2_lift(word: int, lift: Optional[int]) -> int`: the word, unsigned, with the lift set. A number sets bit `0x8000` and the low byte, and keeps bits `0x7F00` only when the word already was a lift word. `None` turns a lift word into 0 and leaves any other word as it is.
  - `LIFT_ONLY_FIRST: str` and `lift_note(group: int, frame_idx: int, box_row: int) -> str`: what the editor says beside the lift. `LIFT_ONLY_FIRST` unless `group == 16 and frame_idx == 0`; for that frame, the row message of the test when `box_row > 255`; otherwise `""`.
- Produces, in `MoveEditorApp`: `var_hb_lift_on` (`tk.BooleanVar`, a checkbox labelled `Turned lift`), `var_hb_lift` (`tk.IntVar`, a spinbox labelled `Lift:`, 0..255) and `var_hb_lift_note` (`tk.StringVar`, a `Muted.TLabel`), in a third row of the Hitbox Editor bar. Both controls call `_on_hb_flags_changed`.

- [x] **Step 1: Write the failing unit tests** in `test_field_bits.py`

```python
    def test_catch2_lift_reads_and_writes_the_lift_word(self) -> None:
        self.assertIsNone(catch2_lift(0x0000))
        self.assertIsNone(catch2_lift(0x0123))          # a second catch box, not a lift
        self.assertEqual(catch2_lift(0x8060), 0x60)
        self.assertEqual(catch2_lift(0x8000), 0)
        self.assertEqual(catch2_lift(-0x7FA0), 0x60)    # 0x8060 as a signed 16-bit number
        self.assertEqual(with_catch2_lift(0x0000, 0x60), 0x8060)
        self.assertEqual(with_catch2_lift(0x8060, 0x40), 0x8040)
        self.assertEqual(with_catch2_lift(-0x7FA0, 0x40), 0x8040)
        self.assertEqual(with_catch2_lift(0x9260, 0x40), 0x9240)
        self.assertEqual(with_catch2_lift(0x0123, 0x40), 0x8040)
        self.assertEqual(with_catch2_lift(0x8060, None), 0x0000)
        self.assertEqual(with_catch2_lift(0x0123, None), 0x0123)
        self.assertEqual(with_catch2_lift(0x8060, 0x60), 0x8060)

    def test_lift_note_names_the_frames_the_game_does_not_read(self) -> None:
        self.assertEqual(LIFT_ONLY_FIRST,
                         "The game reads the lift only from the first frame of a held animation (group 16, Char_Caught).")
        self.assertEqual(lift_note(16, 0, 92), "")
        self.assertEqual(lift_note(16, 0, 255), "")
        self.assertEqual(lift_note(16, 0, 300),
                         "The game reads the lift from FrameBox row 44: it uses only the low 8 bits of the row number.")
        for group, frame_idx, row in ((16, 1, 92), (21, 0, 92), (16, 3, 300), (0, 0, 5)):
            self.assertEqual(lift_note(group, frame_idx, row), LIFT_ONLY_FIRST)
```

- [x] **Step 2: Write the failing form tests** in `test_form_round_trip.py`

```python
class LiftTests(EditorCase):
    def setUp(self) -> None:
        super().setUp()
        # Akuma's first held animation, on its first frame: FrameBox row 92, a lift word (0x8060) that 3 frames share
        self.assertTrue(self.app._jump_to_state(16, 0, sync_hit=False))

    def box(self) -> c_data.FrameBox:
        return self.app.char_data.frame_boxes[self.app._current_frame().box]

    def test_lift_word_survives_the_form_and_edits_apply(self) -> None:
        fb = self.box()
        for w in (0x0000, 0x0001, 0x8000, 0x8060, 0x92FF):  # none, a second catch box, lifts
            fb.catch_box2 = w
            self.app._sync_hitbox_fields_to_ui()
            self.app._on_hb_flags_changed()
            self.assertEqual(fb.catch_box2 & 0xFFFF, w, f"{w:#06x}")
        fb.catch_box2 = 0x8060
        self.app._sync_hitbox_fields_to_ui()
        self.assertEqual((self.app.var_hb_lift_on.get(), self.app.var_hb_lift.get()), (True, 0x60))
        self.app.var_hb_lift.set(0x40)
        self.app._on_hb_flags_changed()
        self.assertEqual(self.box().catch_box2 & 0xFFFF, 0x8040)
        self.app.var_hb_lift_on.set(False)
        self.app._on_hb_flags_changed()
        self.assertEqual(self.box().catch_box2 & 0xFFFF, 0x0000)

    def test_the_note_follows_the_frame(self) -> None:
        self.app._sync_hitbox_fields_to_ui()
        self.assertEqual(self.app.var_hb_lift_note.get(), "")
        self.app._select_action(next(a for a in self.app.filtered_actions if a.group == 21))
        self.app._sync_hitbox_fields_to_ui()
        self.assertEqual(self.app.var_hb_lift_note.get(), LIFT_ONLY_FIRST)

    def test_lift_edit_undoes_and_clones_a_shared_row(self) -> None:
        self.app.var_clone_shared.set(True)
        fr = self.app._current_frame()
        old_box = fr.box
        other = next(f for seq in self.app.char_data.sequences.values() for f in seq.items
                     if isinstance(f, c_data.CGFrame) and f.kind == "CG_FRAME" and f is not fr)
        other.box = old_box  # the row is shared whatever the data says
        old_word = self.box().catch_box2
        self.app._sync_hitbox_fields_to_ui()
        self.app.var_hb_lift_on.set(True)
        self.app.var_hb_lift.set(0x7E)
        self.app._on_hb_flags_changed()
        self.assertNotEqual(self.app._current_frame().box, old_box)
        self.assertEqual(self.app.char_data.frame_boxes[old_box].catch_box2, old_word)
        self.assertEqual(self.box().catch_box2 & 0xFFFF, 0x807E)
        self.app.undo()
        self.assertEqual(self.app._current_frame().box, old_box)

    def test_lift_word_survives_save_and_reload(self) -> None:
        d = c_data.load_character(self.repo, 0x00)
        d.frame_boxes[1].catch_box2 = with_catch2_lift(d.frame_boxes[1].catch_box2, 255)  # Ryu's row 1 has no lift
        r = save_reload(self.repo, d)
        self.assertEqual(catch2_lift(r.frame_boxes[1].catch_box2), 255)
        self.assertEqual(c_data.compile_frame_box_bin(r.frame_boxes), c_data.compile_frame_box_bin(d.frame_boxes))
```

In `test_tooltips.py`, add `"hb_lift_note"` to `EDITOR_ONLY`, `"Lift:"` and `"Turned lift"` to the label list and `"var_hb_lift"` to the attribute list. Do not add `var_hb_lift_on` there: that loop accepts only entries, spinboxes and comboboxes.

- [x] **Step 3: Run and see them fail**

Run: `python -m unittest move_editor.test_field_bits move_editor.test_form_round_trip.LiftTests -v`
Expected: both modules fail with `ImportError: cannot import name 'catch2_lift'`.

- [x] **Step 4: Add `catch2_lift`, `with_catch2_lift`, `LIFT_ONLY_FIRST` and `lift_note`** to `field_bits.py` as given under Interfaces.

Run: `python -m unittest move_editor.test_field_bits move_editor.test_form_round_trip.LiftTests -v`
Expected: `test_field_bits` and `test_lift_word_survives_save_and_reload` pass; the other three fail with `AttributeError` on `var_hb_lift_on` or `var_hb_lift_note`.

- [x] **Step 5: Add the controls** in a third row of the Hitbox Editor bar (`hb_r3`, packed like `hb_r2`): the `Turned lift` checkbox, the `Lift:` label and spinbox through `_wire_field` (0..255), and the note label.

  - `_sync_hitbox_fields_to_ui` sets the checkbox and the number from `catch2_lift(fb.catch_box2)` (0 when it is `None`) and the note from `lift_note(<the current action's group>, self.current_frame_idx, fr.box)`.
  - `_on_hb_flags_changed` writes `fb.catch_box2 = with_catch2_lift(fb.catch_box2, <the number when the checkbox is on, else None>)`. It already pushes undo and honours "Clone Shared on Edit".

- [x] **Step 6: Add the hover help**

  - `TEXT_TIPS` gains `"Lift:": "hb_lift"` and `"Turned lift": "hb_lift_on"`.
  - `FIELD_TOOLTIPS["hb_lift_on"]` and `["hb_lift"]` state: `catch_box2` with bit `0x8000` is not a box, its low byte is a lift; while the character is turned, the game takes the first frame of the held animation it is in (group 16), reads that frame's FrameBox row and sets `rot_ofs_y = -lift / 2`; without bit `0x8000` a non-zero `catch_box2` is a second catch box, which this form leaves as it is unless the checkbox is ticked.
  - `READ_BY["hb_lift_on"]` and `READ_BY["hb_lift"]`: `"src/pl_dm.c:pl_rot_ofs_set (-(Uint8)catch_box2 / 2 to rot_ofs_y); src/hit.c:catch_ck (catch_box2 > 0 is a second catch box)"`
  - `FIELD_TOOLTIPS["hb_lift_note"]`: says that the note appears when the game would not read the lift from this frame.

- [x] **Step 7: Run and see them pass**

Run: `python -m unittest move_editor.test_field_bits move_editor.test_form_round_trip move_editor.test_tooltips move_editor.test_editor move_editor.test_layout_shell move_editor.test_keyboard2 move_editor.test_polish14 -v`
Expected: all pass.

- [x] **Step 8: Commit (supervisor)**

```powershell
python tools/version.py bump minor
git add VERSION tools/move_editor/field_bits.py tools/move_editor/test_field_bits.py tools/move_editor/app.py tools/move_editor/tooltip.py tools/move_editor/test_tooltips.py tools/move_editor/test_form_round_trip.py
git commit -m "<new version> feat: the move editor's box bar edits the turned lift of a held animation and says when the game does not read it"
python tools/version.py tag
```

### Task 5: Defence rate in the Character tab

**Files:**
- Modify: `tools/move_editor/char_props.py:538` (a `_Spec` after `gauge`)
- Modify: `tools/move_editor/char_panel.py:32` (`_BODY`)
- Test: `tools/move_editor/test_char_props.py:60-74`, `tools/move_editor/test_char_workspace.py:69-79`

**Interfaces:**
- Produces: the property id `def_rate` (group `Body`, table `def_rate_tbl` in `src/chrdef.c`, one `Uint8` per character), read by `read_character` and patched like every other `_Spec`.

- [x] **Step 1: Write the failing tests**

In `test_char_props.py`, `test_02_known_values`:

```python
        self.assertEqual(ryu.get("def_rate").value, 32)
        self.assertEqual(cp.read_character(REPO, 0x01).get("def_rate").value, 28)  # Zangief
        self.assertEqual(cp.read_character(REPO, 0x03).get("def_rate").value, 38)  # Morrigan
        self.assertEqual(cp.read_character(REPO, 0x01).get("def_rate").dots, 0.875)
```

In `test_char_workspace.py`, `test_fields_show_ryus_values`:

```python
        self.assertEqual(self.app.char_fields["def_rate"]["var"].get(), "32")
```

- [x] **Step 2: Run and see them fail**

Run: `python -m unittest move_editor.test_char_props move_editor.test_char_workspace -v`
Expected: `test_02_known_values` and `test_fields_show_ryus_values` fail because there is no `def_rate`.

- [x] **Step 3: Add the property**

```python
        _Spec(
            "def_rate", "Body", "def_rate_tbl", "src/chrdef.c", 1, "Uint8",
            (("v", "Damage taken"),), "32nds (32 is normal)", 1 / 32.0, "times normal",
            (("src/pl_dmg.c", r"def_rate_tbl\[dm_w->pl_type\]"),),
            "The damage the character takes is multiplied by this over 32 (dm_calc in pl_dmg.c): 32 is normal, 28 takes "
            "7/8 of it, 38 takes 19/16. It is the game's real difference in health between characters. A hit never does "
            "less than 1. For a character the computer plays, cpu_def_rate_tbl multiplies it again by the level of play.",
        )
```

Add `"def_rate"` to `_BODY` after `"gauge"`. The table has 118 numbers and the characters are the first 59, which `_spec_props` already allows.

- [x] **Step 4: Run and see them pass**

Run: `python -m unittest move_editor.test_char_props move_editor.test_char_workspace move_editor.test_tooltips -v`
Expected: all pass, with `test_11_every_property_patches_and_restores` now covering `def_rate`.

- [x] **Step 5: Commit (supervisor)**

```powershell
python tools/version.py bump minor
git add VERSION tools/move_editor/char_props.py tools/move_editor/char_panel.py tools/move_editor/test_char_props.py tools/move_editor/test_char_workspace.py
git commit -m "<new version> feat: the move editor's Character workspace edits each character's defence rate (def_rate_tbl)"
python tools/version.py tag
```

### Task 6: A test that the copied knock-back tables match the game

**Files:**
- Create: `tools/move_editor/test_copied_tables.py`

**Interfaces:**
- Consumes: `char_props._table(root, rel, name).values` and the lists `DM_POW_TBL`, `BACK_SPD_TBL`, `BACK_STEP_TBL` and `WEIGHT_TBL` of `constants.py`.

- [x] **Step 1: Write the test**

```python
class CopiedTablesTests(unittest.TestCase):
    """constants.py keeps hand copies of src/chrdef.c tables for the knock-back readout; this fails when one goes stale."""

    def test_knock_back_tables_match_chrdef(self) -> None:
        repo = find_repo_root()

        def src(name: str) -> list:
            return list(char_props._table(repo, "src/chrdef.c", name).values)

        self.assertEqual(src("dm_pow_tbl"), list(constants.DM_POW_TBL))
        self.assertEqual(src("back_spd_tbl"), list(constants.BACK_SPD_TBL))
        self.assertEqual(src("weight_tbl"), list(constants.WEIGHT_TBL))
        self.assertEqual([src(f"back_step_{i}") for i in range(5)], [list(r) for r in constants.BACK_STEP_TBL])
```

- [x] **Step 2: Run it**

Run: `python -m unittest move_editor.test_copied_tables -v`
Expected: PASS. The copies match the source today (compared by hand on 2026-11-24), so this test is a guard, not a failing test. If it fails, find out which side is right before changing either: the source is the game.

- [x] **Step 3: Prove the guard bites.** Change one number of `DM_POW_TBL` in `constants.py`, run the test, see it FAIL, and put the number back.

- [x] **Step 4: Commit (supervisor)**

```powershell
python tools/version.py bump fix
git add VERSION tools/move_editor/test_copied_tables.py
git commit -m "<new version> test: the move editor's copies of the knock-back tables are checked against src/chrdef.c"
python tools/version.py tag
```

### Task 6b: The Lift number changes nothing while "Turned lift" is unticked

Added on 2026-11-24 from the review of Task 4; the user approved the fix. As Task 4 wired it, a number applied in `Lift:` while `Turned lift` is unticked called `_on_hb_flags_changed`. With "Clone Shared on Edit" on, that cloned the shared FrameBox row, added an undo step and marked the character changed though no word changed, and the number went back to 0.

**Files:**
- Modify: `tools/move_editor/app.py` (the `Lift:` spinbox of `hb_r3`, and a new handler beside `_on_hb_flags_changed`)
- Modify: `tools/move_editor/test_form_round_trip.py` (`LiftTests`)

- [x] **Step 1: Write the failing test** in `LiftTests`. On a shared row without a lift, a number applied while the box is unticked leaves the frame's row, the number of FrameBox rows, the undo history and the changed flag as they were, and the number stays in the field. Ticking the box then writes `0x8000 | number`.

- [x] **Step 2: Run it and see it fail**

Run: `python -m unittest move_editor.test_form_round_trip.LiftTests -v`
Expected: FAIL in the new test with `AttributeError`: the handler does not exist yet.

- [x] **Step 3: Add `_on_hb_lift_changed`**, which calls `_on_hb_flags_changed` only while `var_hb_lift_on` is set, and make the spinbox's `command` and its `_wire_field` call use it. The checkbox keeps calling `_on_hb_flags_changed`.

- [x] **Step 4: Run the module**

Run: `python -m unittest move_editor.test_form_round_trip -v`
Expected: `OK`.

- [x] **Step 5: Commit (supervisor)**

```powershell
python tools/version.py bump fix
git add VERSION tools/move_editor/app.py tools/move_editor/test_form_round_trip.py
git commit -m "<new version> fix: the move editor's Lift number changes nothing while Turned lift is unticked"
python tools/version.py tag
```

### Task 7: The roadmap and the full test run

**Files:**
- Modify: `docs/Ultimate Marvel vs Super Capcom 2.md:266` (the end of the Move editor block of v0.6)

- [-] **Step 1: Run every editor test module**

Run, from `tools/`: `python -m unittest discover -s move_editor -t . -p "test_*.py"`
Expected: `OK`. At `7522247` the discovery finds 579 tests with no load error; this plan adds about 20.

Not done. The user stopped the test runs on 2026-11-24, about four minutes after this one had started on `0b6ed5e`, and its partial output holds no test result. Each task's own tests passed in its worker's run and in the supervisor's run on the branch's tree, but the whole suite has not been run on the final commit.

- [x] **Step 2: Add a dated group to the Move editor block**, after line 266 and in the style of the `Done 2026-11-23:` group above it, with the date the last task was accepted:

```markdown
  - [x] Done <date>:
    - [x] The forms keep every value they do not show: strength level 0x40 (Hulk's and Chun-Li's heavy punches, some hypers) has a name, and unnamed values and unshown bits survive an edit
    - [x] New fields: a frame's draw priority and shadow, the turned lift of a held animation, and each character's defence rate
```

- [x] **Step 3: Commit (supervisor)**

```powershell
python tools/version.py bump fix
git add VERSION "docs/Ultimate Marvel vs Super Capcom 2.md"
git commit -m "<new version> docs: the roadmap lists the move editor's form fixes and its four new fields"
python tools/version.py tag
```

- [x] **Step 4: Commit this plan file (supervisor).** The user said on 2026-11-24 to commit it when the run ends. Mark this step done first, so that the committed file shows the state at the end of the run.

```powershell
python tools/version.py bump fix
git add VERSION docs/superpowers/plans/2026-11-24-move-editor-form-fixes.md
git commit -m "<new version> docs: the plan of the move editor's form fixes, as it was carried out"
python tools/version.py tag
```
