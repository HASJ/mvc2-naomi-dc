# Move editor C port, stage 6 inventory: backup and git dialogs

Read-only inventory. No code was changed, no tests were run, no program was started.

Sources: `tools/move_editor/app.py` (969-970 callers; 5225-5294 backup dialog; 5297-5390 git dialog),
`tools/move_editor/backup_git.py` (208-236 restore, 244-372 GitManager), `tools/move_editor/tooltip.py` (296-297, 470),
`tools/c/editor/app_dialogs.c` (1-20, all lines), `tools/c/editor/app.h` (396-400), `tools/c/editor/app_shell.c` (238-239),
`tools/c/editor/tests/test_app_vars.c` (550, 552), `tools/c/lib/backup_git.h` (93-135), and the Python tests.
Line numbers were checked in this pass unless marked "not read in this pass".

## Status of the C port

- Neither window is built. `tools/c/editor/app_dialogs.c` holds two stubs and one empty free function.
- The C library already has every backup and git operation the two windows use (see each method below).

## Entry points

- Python callers: `tools/move_editor/app.py` 969 `self._mcmd(m_file, "backups", "Backups / Restore...", self._open_backup_dialog)`
  and 970 `self._mcmd(m_file, "git", "Git Commit...", self._open_git_dialog)`. No other caller was found by grep.
- Tooltip and button ids: `tools/move_editor/tooltip.py` 296 (`btn_git`), 297 (`btn_backups`), 470 (menu label to button id).
- C menu: `tools/c/editor/app_shell.c` 238 `mcmd_later(app, m_file, "backups", "Backups / Restore...", "", NULL);` and
  239 `mcmd_later(app, m_file, "git", "Git Commit...", "", NULL);`. How these entries reach the stubs was not read in this pass.
- C declarations: `tools/c/editor/app.h` 396-400 (`app_open_backup_dialog`, `app_open_git_dialog`, `app_dialogs_free`).
  Line 181 includes `app_dialogs_fields.inc` (not read in this pass).
- C stubs in `tools/c/editor/app_dialogs.c`:
  - 7-10 `app_open_backup_dialog` sets the status text `"Not built yet: Backups / Restore...."`.
  - 12-15 `app_open_git_dialog` sets the status text `"Not built yet: Git Commit...."`.
  - 17-20 `app_dialogs_free` does nothing.
  - Lines 1-4 are a header comment that cites `app.py:5225-5391` as the source range (see open questions).
- C tests: `tools/c/editor/tests/test_app_vars.c` 550 and 552 check the stub status text.

## Method: `_open_backup_dialog` (app.py 5225-5294)

Callers: app.py 969 only.

Tk calls:
- Toplevel titled `"Backups & Restore (Originals + Snapshots)"`, geometry `"760x460"`. The lines of the Toplevel call itself were not read in this pass.
- Checkbutton `"Show only backups for pl{:02x}"` at 5235. Its text is formatted with the character id.
- Button `"Create Manual Backup Now"` at 5238.
- `ttk.Treeview` with columns kind, time, char, label, summary at 5249.
- Inner `populate` at 5263 fills the Treeview. Its call into the backup manager was not read in this pass.
- Inner `do_restore` at 5272-5289:
  - Confirm dialog `"Confirm Restore"` (text at 5277-5281). The call type was not read in this pass.
  - `restore_backup` at 5283, `parse_bounce_rules` at 5284, `parse_atck_gauge_tbl` at 5285.
  - `load_char(self.char_id, prompt_dirty=False)` at 5286.
  - Info dialog `"Restore Complete"` at 5288.
- Buttons at 5293-5294. Their labels were not read in this pass.

Event fields: none were read in this pass. How the checkbox and the Treeview selection are bound was not read.

State touched:
- `self.char_id`: the checkbox text and `load_char` at 5286.
- The backup manager (attribute name not read in this pass): `restore_backup` at 5283 and the list used by `populate`.
- Editor data reloaded after a restore: `parse_bounce_rules` (5284), `parse_atck_gauge_tbl` (5285), and `load_char` (5286).
- Files: `restore_backup` (`tools/move_editor/backup_git.py` 208-236) makes a `pre_restore` safety snapshot (labels at 219-220)
  and uses a `.restore.tmp` file (231).

Python tests:
- `tools/move_editor/test_editor.py` test_05 (149-181) covers `BackupManager.create_snapshot` (163, 166), `list_backups` (169)
  and `restore_backup` (172). These are the calls the dialog makes, but test_05 does not drive the dialog.
- test_32 (1203) replaces `create_snapshot` at 1264. Its purpose was not read beyond that line.
- No test under `tools/move_editor/test_*.py` references `_open_backup_dialog`, `populate`, `do_restore` or the Treeview (grep this pass).

C library (`tools/c/lib/backup_git.h`, grep this pass):
- 98 `backup_git_create_snapshot`: the manual backup button.
- 101 `backup_git_list_backups`: the list shown by `populate`.
- 104 `backup_git_restore_backup`: `do_restore`.
- 93 `backup_git_default_char_files`: listed as a dialog-side operation in an earlier pass. Its call site in the dialog was not
  re-read in this pass.

Literals to copy byte for byte:
- `Backups & Restore (Originals + Snapshots)`
- `760x460`
- `Show only backups for pl{:02x}`
- `Create Manual Backup Now`
- Treeview column names: `kind`, `time`, `char`, `label`, `summary`
- `Confirm Restore`
- `Restore Complete`
- C stub: `Not built yet: Backups / Restore....`

Open questions:
1. `restore_backup` creates a `pre_restore` safety snapshot (backup_git.py 219-220). The dialog does not keep what it returns at
   5283 (per an earlier read). The user cannot reach that snapshot from the window after a restore. The C port needs a decision.
2. `load_char(self.char_id, prompt_dirty=False)` at 5286 discards unsaved edits without a prompt. The confirm text at 5277-5281 does
   not mention this. Confirm that this is intended.
3. Whether a parse failure in `parse_bounce_rules` (5284) or `parse_atck_gauge_tbl` (5285) is reported to the user was not read
   in this pass.
4. Whether the checkbox filter and the Treeview are refreshed after a restore or a manual backup was not read in this pass.

## Method: `_open_git_dialog` (app.py 5297-5390)

Callers: app.py 970 only.

Guard, 5298-5300: `messagebox.showerror("Git", f"Not a git repository: {self.repo_root}")` at 5299, with no `parent=`. The
other git messages in this method pass `parent=dlg`. The check that precedes the guard was not read in this pass.

Tk calls:
- Toplevel titled `"Git Commit Changes (Single-Responsibility Commits)"` at 5303, geometry `"860x580"` at 5304.
- `self.git_mgr.get_status` at 5308 and `suggest_commit_groups(status_items, active_char_id=self.char_id)` at 5309. Both run on the
  Tk thread when the window opens.
- Label `"Logical Commit Group Preset:"` at 5313, and the preset list with `"All Modified Files"` at 5314 plus the groups from 5309.
- `ttk.PanedWindow` at 5319. Labels `"Files to Include"` at 5322 and `"Diff Preview"` at 5323.
- ScrollableFrame at 5328 holds one checkbutton per changed file, text `f"[{st.strip() or 'M'}] {rel_p}"` at 5335.
- `tk.Text` at 5340, Consolas 9, wrap none. This is the diff view.
- Label `"Commit Message:"` at 5345 and an entry bound to `var_msg`. The widget and the variable type were not read in this pass.
- `apply_group` at 5349-5361 ticks the group's files and sets the message. The default message is set at 5354.
- `update_diff` at 5363-5367. At 5365 it calls `self.git_mgr.get_diff(sel)` when files are ticked, else shows
  `"(Select files on the left to inspect diff)"`. Line 5367 holds `"(New untracked files or binary changes)"`. The condition
  that selects it was not read in this pass.
- `do_commit` at 5369-5377. At 5371 it calls `self.git_mgr.commit_files(sel, var_msg.get())`. The success text
  `f"Git commit created: {var_msg.get()}"` is at 5374 under the title `"Git Commit"`. The failure title `"Git Commit Failed"` is at 5377.
- 5381: `"(Working tree clean - no changes to commit)"`.
- 5387-5388: `recent = "Recent: " + " | ".join(self.git_mgr.get_recent_commits(3))`, shown truncated to 95 characters.
- Buttons `"Cancel"` at 5389 and `"Commit Selected Files"` at 5390.

Event fields: none were read in this pass. The earlier pass found that a checkbox toggle reruns `update_diff`, so `get_diff`
runs on every toggle. The binding itself was not re-read.

State touched:
- `self.git_mgr` (5308 onward; used at 5365, 5371 and 5387).
- `self.char_id` (5309, 5354), `self.repo_root` (5299), `CHAR_BY_ID` (5354).
- `var_msg` and the selection `sel`. Their structure was not read in this pass.
- The git index and history: `commit_files` (`tools/move_editor/backup_git.py` 358-372) commits the selected paths.

Python tests:
- test_05 (149-181) covers `GitManager.is_repo` (177), `get_status` (178) and `suggest_commit_groups` (179).
- No test under `tools/move_editor/test_*.py` covers `get_diff` (backup_git.py 280), `get_recent_commits` (295),
  `commit_files` (358) or the dialog (grep this pass).
- test_25 (872) exercises a staged-operation commit. It does not call `GitManager.commit_files` (earlier pass).

C library (`tools/c/lib/backup_git.h`, grep this pass):
- 124 `backup_git_is_repo`, 126 `backup_git_get_status`, 128 `backup_git_get_diff`, 130 `backup_git_get_recent_commits`,
  132 `backup_git_suggest_commit_groups`, 135 `backup_git_commit_files` (the declaration continues on the next line).

Literals to copy byte for byte:
- `Git Commit Changes (Single-Responsibility Commits)`
- `860x580`
- `Git` (showerror title), `Not a git repository: {self.repo_root}`
- `Logical Commit Group Preset:`, `All Modified Files`, `Files to Include`, `Diff Preview`, `Commit Message:`
- `[{st.strip() or 'M'}] {rel_p}`
- `pl{self.char_id:02x} ({CHAR_BY_ID[self.char_id][0]}): update move properties and hitboxes`
- `(Select files on the left to inspect diff)`
- `(New untracked files or binary changes)`
- `Git Commit`, `Git commit created: {var_msg.get()}`, `Git Commit Failed`
- `(Working tree clean - no changes to commit)`
- `Recent: `, ` | `
- `Cancel`, `Commit Selected Files`
- C stub: `Not built yet: Git Commit....`

Open questions:
1. Line 5299 calls `messagebox.showerror` with no `parent=`, while the other git messages pass `parent=dlg`. Decide whether the C
   port should carry this over or fix it.
2. Git calls run on the Tk thread: `get_status` and `suggest_commit_groups` at open (5308-5309), `get_diff` on each toggle (5365),
   `commit_files` (5371) and `get_recent_commits` (5387). Each has a 30 s timeout in `GitManager._run` (backup_git.py 244), so a
   slow repository freezes the window. The jobs doc's worker model could be reused.
3. `get_diff` defaults to `max_chars` 40000 (backup_git.py 280). Whether the user is told when the diff is cut was not read.
4. Whether `do_commit` (5369-5377) refuses an empty message or an empty selection before calling `commit_files` was not read in
   this pass.
5. `commit_files`, `get_diff` and `get_recent_commits` have no Python test (see Python tests above). The C port should have
   tests for these before the window is built.
6. The header comment of `tools/c/editor/app_dialogs.c` (lines 1-4) cites `app.py:5225-5391`. The git dialog ends at 5390 in
   this pass. Decide the correct range when the window is built.
7. Whether the windows are modal (`transient`, `grab_set`) was not read in this pass.
