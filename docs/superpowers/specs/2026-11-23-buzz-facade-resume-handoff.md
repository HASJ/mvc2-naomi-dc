# Handoff: resume Buzz's supervision in Facade

Written 2026-11-23 for a fresh Claude supervisor started inside Facade (VS Code). This file is untracked; don't commit it
unless the user asks.

## Who is who

- **You are the supervisor (Buzz's role).** You plan, review, integrate and **commit**. Workers never commit, tag or move a
  branch. Put "do not commit, tag or move a branch" in every brief.
- **Workers:** two Claude coders started with Facade's `start_agent` (`cli` claude, model sonnet, effort high). Load the
  `facade` skill first (`.agents/skills/facade/SKILL.md` has the same text). Get `window_id`/`location_id` from
  `list_agents({})`. If a prompt in `start_agent` does not land, check `read_screen` and resend it as a `send_message`.
- One writer per file. Split work so the two workers never edit the same file: in the past, **UI** (`tools/move_editor/app.py`,
  `char_panel.py`, the other UI modules) went to one worker, and **game code + editor backend** (`src/*.c`, `include/*.h`,
  `char_props.py`, `nml_cancels.py`, `src_stage.py`) went to the other. Only one of them builds the game at a time, because
  builds share `ports/build` and `ports/build-dist`.
- Old agents, all ended: Buzz `#a49` (supervisor), Visor `#a51` (UI, Claude), Meter `#a56` (backend, Claude), Magneto `#a59`
  (UI, Codex), `#a57`/`#a58` (Codex), `#a60` (Claude). The Facade window detached at 2026-11-23 15:13 UTC. After that, a
  Codex supervisor in T3 Code finished the Super Hop steering task with T3 workers, then hit its usage limit.

## Repo state (verify with `git status` and `git log`)

- Branch `feat/v0.6-training-mode`, HEAD `876885f` (`v0.6.22.7.1`). Every commit bumps `VERSION` through
  `python tools/version.py bump roadmap|major|minor|fix`; the subject starts with the new version; then run
  `python tools/version.py tag`. No `Co-Authored-By` trailers.
- Done and committed today: V14 move editor layout polish (`76aac2b`, `bfd9a23`), per-move normal cancel rules (`123ac31`,
  `961afaf`, `eb3e387`), per-character Super Hop tables, steering and their Character tab controls (`1be6356` through
  `876885f`). The game was rebuilt and installed at `876885f`: both `ports/build-dist` executables report `v0.6.22.7.1`.
- Not yours, leave alone: the edit to `docs/Ultimate Marvel vs Super Capcom 2 - Character balance.md` (the user's),
  `.agents/` and the untracked handoffs in `docs/superpowers/specs/`.
- Move Editor suite: not run from the T3 session (the run was cut off twice). The Facade supervisor (Widget `#a81`) took
  over this handoff and ran the suite itself. By 21:22 UTC the branch was at `3b1d74a` (`v0.6.22.16.16`), so this file is
  superseded: go by the current `git log` and that supervisor's reports.

## What is open

No worker task was in progress when Facade closed: every worker's output is in the commits above. The next work comes from:

- `docs/superpowers/specs/2026-11-22-move-editor-layout.md`: layout C as built (V11-V14), the Character workspace, the
  keyboard parts, and the Movelist page. The full Movelist table was a "later task". Check the spec against `app.py`
  for parts not yet built.
- `docs/Ultimate Marvel vs Super Capcom 2.md`: the v0.6 roadmap checklist (`[]` open, `[/]` needs refinement).
- Agent Mail threads in `%LOCALAPPDATA%/mcp-agent-mail/data/projects/j-users-dudu-documents-programas-xmvsf2-mvc2-naomi-dc/`
  (`task-super-hop-steering` is the last one; mark it `completed` once the suite passes).

Ask the user which item comes next before you brief the workers.

## How to verify

- Move Editor, from `tools/`: `python -m unittest discover -s move_editor -t . -p "test_*.py"` (several minutes), and
  `python -m unittest test_movelists`. Grep the output for `^(Ran|OK|FAILED|FAIL|ERROR)`.
- Game: `cmake --build ports/build` then `cmake --install ports/build --prefix ports/build-dist`, with
  `C:\msys64\mingw32\bin` on `PATH`. Headless runs stay minimised and unfocused (`.agent/rules/headless-test.md`).
- Never steal window focus: Tk tests build windows withdrawn; a real look at the editor runs minimised without activation.
