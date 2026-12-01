# MVC2 Move Editor — remaining inventory and findings

**Completed 2026-12-01; acceptance closed at 1,942/1,942 non-Abyss entries.**

## Verified final checkpoint
- Integration tree: `wt/inventory-final`, branch `feat/movelist-inventory-final`, code commit `4fe557a` (`VERSION`/tag `v0.6.50.5.0`, followed by this docs commit `v0.6.50.5.1`). Nothing pushed; no merge to `main` or `feat/v0.6-training-mode`.
- Accepted **1,942/1,942 (100.0%)** non-Abyss entries (excluding Abyss character ids `18`, `19`, `1a`, which are out of scope). Full audit: `TOTAL 1967/2024 0 without row 0 errors` (`.audit/final-full.log`, 0 diff lines against `-Ref coil`).
- Frozen roster baseline: `1,967` signatures (`0` changed or lost, `0` duplicated; `.audit/final-signatures.inc`).
- Strict movelist page parity: `59/59` characters byte-identical (`0` hash differences, `CHECK PASS 59 characters`; `.audit/final-strict/`, `.audit/final-check.log`).
- Native test suite (`tools_c_tests.exe`): `71 suites, 98,950 checks, 0 failures` (`.audit/final-all.log`), including `preview_coil: 1,700 checks, 0 failures`, `preview_fresh_main: 3,480 checks, 0 failures`, `preview_maximum: 598 checks, 0 failures`, `preview_grav: 469 checks, 0 failures`, `preview_bee: 125 checks, 0 failures`.
- Editor test suite (`move_editor_tests.exe`): all `33/33` suites passed with `0` failures (`22,868` unique checks across `.audit/final-editor.log` suites 1–21 `18,385/0` and `.audit/final-editor-part2.log` remaining 12 suites `4,483/0`, including `char_panel: 1,314/0` and `shell: 1,032/0`). Note: running all 33 suites inside one 32-bit process hit `out of memory (524288 bytes)` after `app_vars`; tracked separately as a P3 follow-up bead outside the epic.

## Resolution of the nine previously outstanding entries

| Slot | Category | Entry | Resolution (commit / version) |
|---|---|---|---|
| 24 | Hypers | Killer Bee Assault | `c07aa99` (`v0.6.50.2.0`) — modeled through contact, hits, capture, grip motion and slam (`routine_run_bee.{c,h}`, `preview_bee: 125/0`) |
| 0c | Hypers | Maximum Spider | `291f4e8` (`v0.6.50.3.0`) — modeled through connecting dashes (`routine_run_maximum.{c,h}`, `preview_maximum: 598/0`) |
| 2c | Specials | Hyper Grav | `f61a8a5` (`v0.6.50.1.0`) — modeled through staggered magnet capture, hold, release and effect tail (`routine_run_grav.{c,h}`, `preview_grav: 469/0`) |
| 2c | Assists | Hyper Grav (H) | `f61a8a5` (`v0.6.50.1.0`) — modeled through staggered magnet capture, hold, release and effect tail (`routine_run_grav.{c,h}`) |
| 30 | Specials | Carbonadium Coil (LP) | `c5dc773` (`v0.6.50.4.0`), `d6a1556` (`v0.6.50.4.1`) — capture, hold, default/edited punch & kick drains, throws, slam, release; LP timeout matched real game (`ct=30, hs=12, rel=76, tot=106`) |
| 30 | Specials | Carbonadium Coil (HP) | `4fe557a` (`v0.6.50.5.0`) — capture, drains, throws and slam against vertically jumping Ryu (`routine_run_coil_jump.{c,h}`, window `victim_jump_at` `0..37`, misses `38+`) |
| 30 | Specials | Kuuchuu Carbonadium Coil (LK) | `4fe557a` (`v0.6.50.5.0`) — capture, drains and throws against vertically jumping Ryu (`routine_run_coil_jump.{c,h}`, window `victim_jump_at` `0..40`, misses `41+`) |
| 30 | Specials | Kuuchuu Carbonadium Coil (HK) | `c5dc773` (`v0.6.50.4.0`) — capture, drains, throws, short-chain wind (`dx=100, 200`), release |
| 30 | Assists | Carbonadium Coil | `c5dc773` (`v0.6.50.4.0`) — `team_type == 8` automatic throw and `catch_type 16` partner release |

Supporting fixes landed on the same branch:
- `89590de` (`v0.6.50.3.1`): documented roster baseline coverage in `test_preview_roster.c`.
- `884c315` (`v0.6.50.3.2`): fixed `routine_run_machine.c` so `do` loop conditions are evaluated once per pass.
- `d6a1556` (`v0.6.50.4.1`): fixed `CHAR_DATA` positional initializers in `src/shl30_01.c:109` and `src/shl30_03.c:47` (plus matching patterns in `tools/c/lib/routine_run_machine.c`) so the Coil head receives `frame_box_no = 0x2e` in the PC port.

## Carbonadium Coil details and scope notes
- The five Coil whiff audit rows remain unchanged (`LP` 97/20, `HP` 98/20, `LK` 74/17, `HK` 49/11, `Assist` 97/20).
- `move_preview_build_coil` (`tools/c/lib/move_preview_coil.c`, `routine_run_coil.{c,h}`, `routine_run_coil_jump.{c,h}`) runs the capture scenario on Omega Red's five Coil rows against Ryu (standing when `victim_jump == 0`, vertical jump from round-opening X when `victim_jump == 1` and `victim_jump_at` in `0..600`).
- Staged `coil:*` drain edits (`coil:health_gain`, `coil:health_loss`, `coil:meter_gain`, `coil:meter_loss`) are read from the previewed source root during capture runs (`test_coil_edited_drain`, `test_coil_drain_limits`).
- **Not compared in the real game**: Carbonadium Coil HP and air LK captures/drains/throws/slam against jumping Ryu; LP/air HK throws, slam, kick throws, air HK, and the Assist capture. Drain mashing (repeated presses during hold) has no scenario field or test.

## Follow-ups outside epic `mvc2-naomi-dc-5hr.10.10.9`
- `mvc2-naomi-dc-c1t` (P3): factor a shared victim-state layer out of `routine_run_grav.c`, `routine_run_bee.c`, `routine_run_maximum.c`, and `routine_run_coil.c`.
- `mvc2-naomi-dc-kjj` (P3): 32-bit `move_editor_tests.exe` cumulative OOM (`524288 bytes`) after suite 21 (`app_vars`) when running all 33 suites in one process.
