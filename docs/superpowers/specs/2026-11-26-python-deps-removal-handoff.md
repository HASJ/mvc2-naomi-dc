# Handoff: removing the dependencies on the Python tools (written 2026-11-26, 18:25)

Repo `mvc2-naomi-dc`, branch `feat/v0.6-training-mode`, head `bd9d7e3 v0.6.24.43.5` (`v0.6.24.43.5`). Nothing is pushed. The working tree holds only the user's own files (the two roadmap docs, `.gitignore`, untracked `docs/superpowers/*`, `.agents/`, `debug.log`): never stage them.

## State

- [x] The C port of v0.6.50 is complete: every tool in scope and every test that needs neither the editor nor `mock.patch` is in C under `tools/c` (46 suites, 52,838 checks, 0 failures at `4bef328`).
- [x] The user's decisions of 18:03: no Python test run; the port's install signs with `tools/c/build/sign_patch_manifest.exe` (`bd9d7e3`; `tools/c` must be built before `cmake --install`); the seven worktrees of the port removed.
- [x] The survey of what still needs the Python tools was reported to the user (below). It is a static search of imports and callers; the editor was not run.
- [] The user's task of 18:06: "remove all dependencies from the Python tools and point to their C version". The user knows the editor needs `gen_movelists.py` and the calculator. I proposed three steps and asked whether to start with 1 and 2; **the user has not answered**. Ask again before deleting anything.

## The three proposed steps

- [] 1. Delete the Python files nothing calls, and point the text that names them to C:
  - `tools/version.py` (C: `mod_version`; nothing names it).
  - `tools/sign_patch_manifest.py` (no caller since `bd9d7e3`).
  - `tools/mismatch_triage.py` and `tools/test_mismatch_triage.py` (C program and suite `mismatch_triage`).
  - `ports/port/tools/gen_filter_weights.py` (named in `docs/graphics-test-results.md:23` and the header line of `rd_gpu_weights.h`).
  - `tools/test_sel_pose.py` (C suite `sel_pose`; comment at `src/sel_pose.c:5`).
  - `tools/test_netplay_e2e.py`, `tools/test_netplay_match.py` (C programs of the same names, which never had a real two-instance run; that run needs the user's yes).
- [] 2. `tools/move_editor/editor_data.py:394-406` runs `gen_movelists.py` and `measure_movelists.py` as scripts: make it run the C programs, then delete `measure_movelists.py` (nothing else needs it; `tools/test_movelists.py` imports it). The C measurer's game launch was never run.
- [] 3. Decide with the user how the editor gets its pages. It imports `gen_movelists` (`app.py:135`, `editor_data.py:39`; 15 names, `build_page`, `refill`, `merge_measured`, `Row` among them). `rearm`, `routine_run`, `routine_run_float` and `routine_run_effects` are reached only through it (7,799 lines with `gen_movelists.py`). `refill` replays a row on data just edited, so the editor would call the C generator per edit (a process or a DLL); otherwise the calculator stays in both languages.

## Facts from the survey

- The editor's own modules import `frame_data`, `move_catalog`, `state_groups`, `throw_states`, `code_timing`, `flash_call`, `shot_hit`, `csrc`, `c_data`, `pl_dat`, `constants`, `backup_git` and `sel_move_names` (`frame_data.py:1777`): these stay while the editor is Python.
- The 32 Python test files keep nothing alive themselves. The `mock.patch` cases exist only in Python.
- Python with no C version, so Python 3 stays a build requirement: `gen_unifont.py`, `fmac.py`, `gen_host.py`, `gen_patch_api.py` (`ports/CMakeLists.txt:301, 399, 435, 523`), `divzero_as.py` (PSP), `mvc2rom.py` and `chrpack.py` (`Makefile`, `build.bat`), and tools run by hand under `ports/port/tools` and `ports/tools`.
- Text that would go stale:
  - lines the C tools write byte for byte (`docs/movelists/INDEX.md:3`, `src/sel_move_name.c:2`, `rd_gpu_weights.h:1`, the triage ledger line, messages at `tools/c/cmd/measure_movelists.c:200` and `tools/c/lib/sel_move_names.c:158`): changing them changes generated files and ends the byte-equality with the Python;
  - 102 lines in `docs/movelists/mismatch_causes/` and 97 in `mismatch_triage/` that cite Python `file:line`;
  - five source entries with hashes in `.agent/knowledge.json`;
  - the user's roadmap file, lines 255-267 and 305-312 (the v0.6.50 items at 305-312 are unticked; the user ticks them).

## Loose ends

- `.github/workflows/release.yml` got a step that builds the signing program before packaging: never run.
- `wt/move` is an empty folder a process held open at 18:18: `rmdir` it when free. The worktrees `abacus`, `filament`, `harbor`, `relay`, `visor` and the older ones belong to other sessions: leave them.
- Loupe (Facade `a14`, the reviewer) was still running, idle. Tenon, Lintel and Truss are stopped.
- `/effort xhigh` became the default for new Claude sessions at 17:37 (a side effect of raising Tenon).
- Outside the repo, on the user's order after `/usage`: `~/.claude/agents/worker.md` narrowed, new `~/.claude/agents/mechanic.md` (`haiku` / `xhigh`), and line 15 of the `delegation` skill now sends implementation to Codex first.

## Rules that still hold

Only the supervisor commits, one logical change each, with `tools/c/build/mod_version bump` and `tag`, no AI trailer, never push. No Python test run, game run, netplay run or port self-check without asking. New tools and tests in C. Accept on real data. Earlier state: `docs/superpowers/specs/2026-11-25-stop-all-handoff.md` and `.superpowers/sdd/2026-11-25-tools-c-port/progress.md`.
