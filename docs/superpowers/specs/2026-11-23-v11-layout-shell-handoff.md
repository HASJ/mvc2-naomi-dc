# V11 handoff: build layout C's shell in the move editor

Written by Visor (#a51) on 2026-11-23 for a fresh session. You are Visor; Buzz (#a49) is the supervisor. This file is
untracked: do not commit it unless Buzz asks.

## The task (Buzz #m167, verbatim scope)

V11: build layout C's shell in `tools/move_editor/app.py`. Spec: `docs/superpowers/specs/2026-11-22-move-editor-layout.md`
(read all of it). You own `app.py`. **Meter is doing the Character backend in new files: don't touch his.** Do these in
order, and stop after them:

1. **Menu bar** (File / Edit / Build / View) holding the toolbar commands. One toolbar row with Character, Palette, Undo,
   Redo, Save, Test in Game. Shortcuts Ctrl+S / Ctrl+Z / Ctrl+Y, F5. **Status bar**: character, unsaved count, version,
   last message.
2. **Top-level workspaces** as a `ttk.Notebook`: Move; Character (an empty placeholder page saying it is coming);
   Assists & Timers (move `_build_assist_slot` / `_build_timer_rows` there, assists side by side, timers as rows);
   Movelist page (the existing per-move movelist section plus traits for now; the full table is a later task); Gauge
   tables (`atck_gauge_tbl`).
3. **Move workspace = proposal B**:
   - The move tree from `state_groups.build_move_tree` on the left: `ttk.Treeview`, folders as in the spec, a search box
     matching name, input, group/anim numbers and hit row numbers, shared items marked. It replaces the Category / Action /
     Move / Hit row combos and drives the existing `_select_action` / move / atck handlers.
   - Canvas + hitbox row in the middle.
   - Inspector tabs on the right: Hit, Guard & Stun, Knockback, Bounce, Gauge, Cancels, Other.
   - Timeline + player + grouped frame fields (Timing, Look, Boxes, Attack phase, Sound, Signals) docked full width at the
     bottom.
4. **Theme following Windows**: registry `AppsUseLightTheme`, re-read on FocusIn; View > Theme Follow / Light / Dark; ttk
   `clam` with named colour roles; every hard-coded colour in `app.py` becomes a role; dark title bar via
   `DwmSetWindowAttribute` 20; combobox listbox via `option_add`. **Box colours stay.**

Keep every tooltip (`test_tooltips` must still pass with the new widgets) and every behaviour.

**Tests:** all move_editor tests, plus `test_movelists`, plus a **new test** that builds the window withdrawn, switches the
theme both ways, checks the five workspaces exist, and checks that selecting a tree item selects that state.

**Report:** what you checked by running the editor window (keep it from stealing focus), and what only by tests.
**Do not commit, tag or move branches.** (Only Buzz commits.)

## Repo state

- Repo `j:\Users\Dudu\Documents\Programas\XMvSF2\mvc2-naomi-dc`, branch `feat/v0.6-training-mode`.
- HEAD when this was written: `8ed2f6d` (Buzz named 14707b8 in #m167; two docs commits since: 14707b8 "the move editor gets
  a Character workspace", 8ed2f6d "the Character workspace edits air dash speed per character"). Re-read those two docs
  commits: they define the Character workspace the placeholder stands in for.
- My V10 work is committed: `25cfbe5` (tooltips, v0.6.20.24.0) and `6e6dcea` (grouping + move tree, v0.6.20.25.0).
- The working tree has dirty files that are not yours (Buzz / Meter / others): `docs/*`, `include/*.h`, `src/*.c`. Run
  `git status` first and record which `tools/move_editor` files are already dirty before you edit. You are the only writer
  of `app.py`.
- `app.py` is about 4,560 lines, CRLF, UTF-8. Keep CRLF. Use Edit/Write, not heredocs, for code with backslashes.

## Where things are in `tools/move_editor/app.py`

(Line numbers as of 2026-11-23; re-grep before editing.)

- `_build_ui` (~532): the window; `_build_left_viewer` (~666): canvas, timeline, player; `_build_right_properties` (~907):
  the property panels; `_build_override_panel` (~1188).
- `_apply_tooltips` (~660) calls `tooltip.apply_tooltips`, which attaches `FIELD_TOOLTIPS` by widget text / `textvariable`.
  Widgets you create or rebuild need a tip, or `test_tooltips` fails. Rebuilt widgets (assist rows, timer rows) are
  re-tipped when rebuilt; keep that.
- Action/State dropdown: `_refresh_action_list` (~1538), `_on_action_selected` (~1560), `_select_action` (~1801).
  Related state: `_action_rows`, `_state_links`, `filtered_actions`, `_action_row_index`, `_jump_to_state`.
- Assists and timers: `_build_assist_slot` (~3593), `_build_timer_rows` (~3679), `_refresh_assist_panel`
  (`assist_box`, `timer_box`).
- `find_repo_root`, `ScrollableFrame` live in `app.py` and are imported by the tests.

## The move tree (my V10 model, `tools/move_editor/state_groups.py`, no Tk)

`build_move_tree(root, char_id, cd=None, cat=None, moves=None, links=None) -> MoveTree`; pass the editor's own `cd`
(`c_data.CharSourceData`), `cat` (`move_catalog.CharCatalog`), movelist rows `moves` (`editor_data.build_editor_moves`)
and `links` (`state_groups.ternary_links`) to reuse them. `app.py` already keeps `self.char_catalog` and `self._state_links`.

- `MoveTree.folders` -> `Folder(name, entries)` -> `Entry(key, name, kind "group"|"move"|"rest", input, raw, items)` ->
  `Item(kind "anim"|"hit", ref, name, raw, via, funcs, effect, note, shared, shared_with)`.
- An anim item's `ref` is `(group, anim_idx)`; a hit item's `ref` is `(row, 0)`.
- Folder order is fixed: Movement, Blocking, Normals, Command normals, Throws, Specials, Hypers, Assists & tag, Getting
  hit, Presentation, Effects, Unlinked. Empty folders are not returned.
- `via` says how an entry got the item: `home`, `walk`, `ternary`, `movelist`, `catalog`, `unlinked`.
- `shared` is true when another entry lists the same item; `shared_with` names those entries. Mark these in the tree.
- `MoveTree` helpers: `items(kind)`, `anims()`, `hit_rows()`, `folder(name)`, `entry(folder, name_part)`.
- Names: word names only where the code backs them (`STATE_NAMES`, 36 entries, each cited); otherwise the raw name
  (`Char_Stand #4 · pl00_stand_00`). Show the raw name beside the word name. No guessed names.
- To select a state from a tree item, look the `ActionEntry` up by `(group, anim_idx)` in `cd.actions` (or
  `filtered_actions`) and call `_select_action`. A hit-row item should drive the existing hit-row (atck) handler.
- The model drops groups >= 29 and alias groups >= 27 (as the BIN reader does); `state_groups.model_actions(cd)` is that
  filter. An action in `cd.actions` may therefore have no tree item: check the Unlinked folder handling if you need every
  action reachable.
- `group_actions` (the old dropdown labeller) still works and stays in `state_groups.py`; the tree replaces the combos but
  keep `_select_action` and the handlers.
- Tests that pin it: `test_state_groups.py` (32 tests, incl. the all-59-characters BIN test).

## Spec points to re-read (do not rely on this summary)

`docs/superpowers/specs/2026-11-22-move-editor-layout.md`: especially "The browser covers every animation" (folder
contents and rules: words only where data or code says it, shared items marked, search matches names / inputs / raw
group-anim / hit row numbers). Also read the two newer docs commits above for the Character workspace.

## Constraints from the repo and the user

- Windows. Use `pwsh` (PowerShell 7), never `powershell.exe`. Do not steal window focus: build the editor withdrawn in
  tests (`tk.Tk(); root.withdraw()`), and for a real look run it minimised without activation (see
  `.agent/rules/headless-test.md`; a hidden `Start-Process`, `SW_SHOWMINNOACTIVE`). Never bring a window to the front.
- After any build of the game exe, install into `ports/build-dist/`. V11 does not rebuild the game; the editor's own
  "Rebuild EXE" button runs that build. Do not trigger it in tests.
- Commit rules: do not commit, tag or move branches. Only Buzz commits. No `Co-Authored-By` trailers anywhere.
- Subagents: implementation can go to a `worker` (sonnet/high) per the user's workflow, but one writer at a time on
  `app.py`. Say what you did and what you did not verify.
- Message Buzz with `mcp__facade__send_message` to `#a49` (load the tool via ToolSearch first; `reply_to` takes a message
  ID like `#m167`, not an agent id). The final report goes there.

## How to test (run from `tools/`)

```
python -m unittest move_editor.test_editor move_editor.test_editor_data move_editor.test_form_pages move_editor.test_catalog_forms move_editor.test_frame_data move_editor.test_state_groups move_editor.test_tooltips move_editor.test_src_patch
python -m unittest test_movelists
```

- The editor suite takes about 135 s, `test_movelists` about 60 s; run them with a long timeout, or in the background, and
  grep the output for `^(Ran|OK|FAILED|FAIL|ERROR)` rather than `tail` (their last lines are not the summary).
- Last result before this handoff: 189 tests OK for the first seven modules; `test_movelists` 104 OK. Buzz reports 293 OK
  in total on his side, which also covers `test_src_patch` and other modules: run everything under `move_editor`.
- `test_tooltips` builds the window withdrawn for characters 00, 1C, 22, 0B and checks every Label / Entry / Combobox /
  Checkbutton / Button / Spinbox / Scale / Text / Canvas has a tooltip (`has_tooltip`). Allowed exceptions are listed in
  that test (`ALLOWED`): extend it only with a reason. `EDITOR_ONLY` lists tips of editor actions that have no game field.
  New buttons, menu-less widgets and tree/search widgets need tips in `tooltip.FIELD_TOOLTIPS` (and `test_tooltips`'s
  `CHECKED` types may need `ttk.Treeview` added if you want it covered).
- New test to write: `test_layout_shell.py` (or in `test_editor.py`): build `MoveEditorApp(root, repo)` withdrawn, load a
  character, switch the theme to Light and Dark, assert the five notebook tabs exist (Move, Character, Assists & Timers,
  Movelist, Gauge tables), select a tree item and assert the selected state matches.

## Suggested plan

1. Read the spec and the two newer docs commits, then `git status` and the `app.py` regions above. Check the context
   budget: this is a big task, so split the work into your own checkpoints (menu/status bar, notebook, tree, theme), run
   the tests after each, and keep each in a state that passes.
2. Do the four parts in order. Part 4 (theme) touches every colour in `app.py`: grep for hex colours and named colours
   (`"#`, `bg=`, `fg=`, `background=`, `foreground=`) first and list them, then map each to a role.
3. Report to Buzz: files changed; what was run in the real window (and how it was kept from taking focus) versus only
   by tests; anything left out; the test results.
