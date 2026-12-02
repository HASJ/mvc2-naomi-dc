# Handoff: frame-data mismatches (2026-11-23, Widget #a81's session)

The supervisor writes this for the next supervisor session. It is untracked, like the other handoffs in this folder.

## Where things stand

- Branch `feat/v0.6-training-mode`. HEAD is `6f417af` (`v0.6.22.16.18`), and every commit is tagged.
- The tree is clean except for files that aren't ours. Never stage them:
  - `docs/Ultimate Marvel vs Super Capcom 2 - Character balance.md` (the user's own edits);
  - the untracked handoffs in `docs/superpowers/specs/`;
  - `.agents/`.
- **Movelists: 59 characters, 1850 rows, 797 mismatches** (`python tools/gen_movelists.py`, run from the repo root).
  - This session took the count from 1514 down to 797, through 1258, 1040, 1027, 807 and 799.
- Tests on `6f417af`: `test_movelists`, `move_editor.test_frame_data` and `move_editor.test_editor` ran 229 tests, OK. Run them from `tools/` with `MVC2_SKIP_HOP_TRACE=1`.
- `ports/build-dist` was last installed from main at `03ae199`. It has the range harness, patch id `umvsc2-20000529-b4483ade`.
  - Since then main has changed only Python, JSON and docs, so the installed build is current for main.
  - Probe later installed its own uncommitted harness build into build-dist; see the Probe section. **Rebuild and reinstall from main before you trust a measurement run.**
- The user's order of work:
  1. finish the move editor;
  2. the frame-data mismatches (current);
  3. netplay, with one replay file per match, designed with the user first.

  v0.7 waits.

## Commits this session (oldest first)

| Commit | Version | What |
|---|---|---|
| `6b4490b` | .15.0 | harness: `range:near/far` tags, walk-back, up-jump delays |
| `03ae199` | .15.1 | 29 Dhalsim range rows measured |
| `e0db7a4` | .16.0 | move editor: hover tooltip for notes (Ion) |
| `d83643f` / `cc2cfd2` | .16.1/.2 | G1, hitstun = anim + 1 (`DM_ZURI_INIT_TICKS`); pages 1258 |
| `d5894f0` / `21c0677` | .16.3/.4 | G3: a dashed `adv` for airborne and skipped columns; pages 1040 |
| `5074a12` | .16.5 | two stale Dhalsim rows re-measured |
| `07d5b44` / `1357edb` | .16.6/.7 | `rec` dashed when recovery is 0; pages 1027 |
| `487eea1` / `60d8b2c` | .16.8/.9 | G2: hit stop moves the attacker's animation on (`hit_stop_gain`, `FRAME_JUMP_PRM`); pages 807 |
| `8e9181c` | .16.10 | G2b: docstring of the exact `pl_frame_jump` behaviour |
| `50e3b5a` / `1e7b8d1` | .16.11/.12 | busy time of non-attacking moves = the whole single animation; pages 799 |
| `b76ecd3` | .16.13 | `test_18b` now uses Ryu 5MK (G2 made 5LP match) |
| `9d2c69d` | .16.14 | `attack: true` overrides for Dan's Danku and jump Danku, Thanos's Titan Crush and Mega Man's uppercut |
| `c8006d7` | .16.15 | G5: projectile spawn = first 0x80 frame, else first frame with any `ftype`, else tick 1 |
| `3b1d74a` | .16.16 | pages, 799 |
| `bf141bc` / `6f417af` | .16.17/.18 | G6 A: a non-attacking move counts one state per routine (`StateInfo.funcs`); pages 797 |

Known slips that I left in place, because the commits are tagged:
- `50e3b5a` calls Royal Judgement Bison's; it is Anakaris's (0x04).
- `9d2c69d`'s body says "The existing  override" because the backticks around `attack: true` were eaten by the shell.

## Workers: all paused and waiting

All four are Claude agents in Facade, window `mvc2-naomi-dc`. Each is told to wait. A new session must re-brief them, or start fresh ones.

| Worker | Worktree | State |
|---|---|---|
| Filament #a82 | `../wt/filament` | reset to main; clean |
| Abacus #a83 | `../wt/abacus` | clean at `3b1d74a` |
| Probe #a86 | `../wt/relay` | **uncommitted harness edits** at `5074a12` (below) |
| Ion #a87 | `../wt/visor` | free since the tooltip |

Worktrees live under `XMvSF2/wt/`. Reset one with `git -C ../wt/X checkout -q -f --detach feat/v0.6-training-mode`. **Don't reset `wt/relay` until Probe's work is integrated.**

## Pending work, in priority order

### 1. Integrate Probe's step 2 harness changes (`training_measure.c`)

The diff is in `wt/relay` (+48/−4). A copy is in `docs/superpowers/specs/2026-11-23-probe-step2-training_measure.diff`.

The code:
- `tm_job_is_chain` at `:746`, used at `:908` and `:1123`. A refactor with the same behaviour.
- **Rule A**, `tm_whiff_stunned_by_shot` at `:773`, used at `:1169`. When a shot spawned after the melee box stuns P2 at far range, the whiff pass is no longer rejected.
- **Rule C** at `:1185`. The hit pass's first box can fall on a hitstop frame, and the meter's startup can differ from that box's frame on the move clock (`first_box_st`, `:94`/`:176`). When both hold, startup is that frame and act/hits are left to the generator (keep_act).
  - Hypers are excluded, because the super freeze makes the two clocks differ for another reason. The first version without the exclusion moved 64 hyper rows.
- A trace-only `PASSEND` line, behind `MVC2_MEASURE_TRACE`.

Results so far:
- Fixed, proven by the anim played:
  - Cable 5HP: 21/1/1/32 → 9/2/2/45.
  - Tron 5HK: 31/1/1/19 → 13/2/2/46.
  - Amingo 2HP: → 9/0/0/16 with keep_act.
- Rows that need no fix:
  - Jin 5HK: the kick travels about 245 units, so 23/20/20/24 is right. Only the `st_from_hit` note is spurious.
  - Doom j.HK: a dive whose box lasts until contact or landing. It belongs to the landing task below.

Not done yet:
- The full manifest **was not re-run on the final build**, which has the hyper exclusion. Before that exclusion, 22 of 1850 rows differed from the pre-change run:
  - the 5 leftovers;
  - Venom 5HP, from all-kept to st 13, which is computed;
  - Cable Crackdown LK, from all-kept to 24/2/2/32;
  - Jill Rocket rec 245 → 246;
  - Ruby Heart Tour de Magie 14/1/1/237 → 10/2/2/262;
  - about 8 rows where only the note changed;
  - 3 hyper rows: Doom Photon Array, Hayato Engetsu, Jin Blodia. These should return to their old values with the exclusion.
- Nothing has been merged into `tools/movelist_measured.txt` yet.

To integrate:
1. Apply the diff on main, build and install.
2. Run the full manifest.
3. Diff it against the stored rows. Only the rows above should change, and the 3 hyper rows should not.
4. Merge row by row and regenerate.
5. Commit the harness code first (minor bump), then the data (fix bump), then the pages (fix bump).

The chain run (17) and the regress run (62) were byte-identical to their baselines.

Raw outputs are in Probe's scratchpad, which may be cleared: `J:/Users/Dudu/AppData/Local/Temp/claude/959ac8373d2a23e5/f4ff8696-3adc-4421-be99-381a1ae05d7c/scratchpad/`. The files are `n3-full.txt`, `cur-full-out.txt` (baseline), `n3-chain.txt`, `n3-regress.txt`, `left-out5.txt`, `lg-out.txt`, `lg2-out.txt`, `rc-out.txt` and the `*-jobs.txt` job lists.

### 2. Re-measure the 8 attack-override jobs

These are Dan `sp_danku` and `sp_jdanku` (0x23), Thanos `sp_titan` (0x36) and Mega Man `sp_upper` (0x1c). `9d2c69d` turned them into attack jobs (`auto close`), so `tools/movelist_measure_jobs.txt` has changed for them. `movelist_measured.txt` still holds their old non-attack measurements, so they stay among the 797 until they are re-measured. Do this on the build from step 1.

### 3. The landing fix (Probe's step 3)

The task is keep_act/keep_rec for moves whose box or recovery lasts until landing. It covers about 26 landing-cap rows, plus dives that stay active until landing (about 30 rows, Doom j.HK among them).

### 4. Supers' recovery (Abacus's next task, not started)

Measured rec is far above `fighter_total - startup` on many hypers and specials. Twelve of them got worse with G5: Strider 236+KK, Wolverine 623+KK, Cable 236+LK/HK, Sakura 236+LP/HP, Dhalsim 63214+LP/HP, Sabretooth 63214+KK, and Thanos 214+PP, 236+KK and 214+KK.

What Abacus found:
- Most are **code timers**, not missing states. For example, Thanos Reality: `reality_wait` sets `timer0 = 180` and `reality_move` counts it down (`s_pl36.c:899-966`). The fighter stays in the move about 176 ticks while its listed state is 21.
- Some are **timer-chosen follow-on states**: Sakura's `hadou_init` (`s_pl22.c:1806`) takes `timer0` from `hadou_time[]`, then `hadou_shot` does `pl_char_set(hadou_end_tbl…)`. These fit the `_follow_continuations` model.
- The generator already records `code_timers` per row in `mismatches.json`.

Next step: sort the roughly 100 rows with |Δrec| ≥ 8 into these groups:
- a follow-on state set by `CG_NEXT` or `pl_char_set`;
- a code timer;
- other.

Before you build anything, **decide whether code timers need their own mechanism**, such as a per-routine timer table or overrides, or whether they should simply keep the measured values. The rows likely to clear the most are here.

The baseline: `MVC2_SKIP_HOP_TRACE=1 python tools/gen_movelists.py --out-root <scratch> --merge-measured tools/movelist_measured.txt` (about 30 s).

### 5. Smaller open items

- **The G5 leftovers:** 17 projectile rows still have spawn tick 1, because their fighter states carry no `ftype` at all. They need a different signal from the routine. The rows:
  - Chun-Li kikou;
  - Felicia help;
  - Charlie sonic and break;
  - M. Bison field;
  - Magneto shock;
  - War Machine cannon ×2 and ccannon ×2;
  - Silver Samurai shuriken and rapid;
  - Omega Red strike;
  - Iron Man unibeam ×2;
  - Sentinel force;
  - Servbot engo.

  Long hypers (Mille Fantomes measures 61 but its first type frame is at 4, Hailstorm, Proton Cannon, Space and Power Gem) spawn on a timer or a second state.
- **G6 C, steps in the init routine** (a code reader is needed). Init calls `pl_char_set` and then the move routine in the same frame, so M = total − 1.
  - Init steps: `s_pl2e.c:1838-1839` and `s_pl33.c:1676-1677` (`fly_init`); `s_pl1c.c:4133-4134` and `s_pl1d.c:4036-4037` (`item_sel_init`, `pl_char_set(Special,12)` then `item_sel_move`).
  - Read but not cited line by line: `s_pl0f.c:2066`, `s_pl2c.c:993`, `s_pl3a.c:1525`, `s_pl09.c:1225`, and the inits in `s_pl25`, `s_pl2a` and `s_pl34`.
  - No step (M = total): `s_pl26.c:2643-2661`, Dhalsim float, Storm fly, Formation, Fantome, Birdie, Judgement, hellcat (0x20, anim 24) and cartwheel.
  - Not verified: the Roll item and Smart Bomb inits.
- **G6 D, code timers:** Sentinel fly +2, the air tatsumaki (8 rows), Dan `sp_densetsu` (rec 143 against M 376; G6 A made it worse, from 108). Also the rows the catalog can't tell from stages (Return Fire 0x11, the Roll item 0x1d, Revenge HP 0x24, M 41-60). They belong with item 4's timer decision.
- **G7:** 7b (17 rows, untraced) and 7c/7d (airtime from physics).
- **The 0x81 hit-stop gap.**
  - `pl_frame_jump` (`pl_sub.c:1606-1627`) can also step back a frame (0x8N). But modelling it exactly gave 824 mismatches against 807. It matched 431 of 492 ground normals; the current rule matches 444.
  - So we keep "only 0x80 steps" (`FRAME_JUMP_PRM`), and this stays open.
- **Mecha Zangief's lariats** (from Probe):
  - They are buttons-only (`sw_now_ck` 0x0300/0x0060, `s_pl01.c` ~196-250), so `build_moves` skips them. The catalog entries `sp_lariat@mecha` and `sp_qlariat@mecha` exist (`move_catalog.py:1213/:1265`).
  - A `command` override (PP/KK) in `char_01.json` would add them as rows. Setup: `close,gauge:3,pre:421+LK|wait_act`.
  - Probe's in-memory try measured 5/51/39/15 (PP) and 5/18/15/15 (KK), with no proof from the anim played. This adds page rows, so it is generator and page scope.
- **Giant Son Son's normals:**
  - They come from `enou_atck_ck` (`s_pl14.c:2584`); only `sp_enou` exists. They need jobs and catalog entries (`extra_moves`).
  - Setup: `pre:214+PP|150`. A fixed wait is required because `wait_act` caps at 90 frames and the giant never reads actionable.
  - LP measured 11/7/7/231 (anim 1620), not proven. HP and the kick are not measured.

## Procedures that worked

- **Version bump:** `python tools/version.py bump fix|minor|major|roadmap`, stage `VERSION`, start the subject with `$(tr -d '\n' < VERSION)`, then commit, then `python tools/version.py tag`.
  - Never `git tag -f`. No Co-Authored-By trailers; the user's CLAUDE.md overrides the harness reminder.
  - Use a **quoted** heredoc (`<<'EOF'`) whenever the body has backticks.
  - Don't chain `bump && commit` after a dry-run check: this session made a placeholder commit that way and fixed it with `--amend` before tagging.
- **Integrating a worker's diff:**
  1. Run `git apply` from the repo root. Some worker diffs have `a/a/` prefixes and need `-p2`. When a test hunk collides with a commit that just landed, `--3way` works.
  2. Regenerate the pages and run the three test modules.
  3. Commit the code and tests, then the pages (`docs/movelists`, `ports/port/dist/movelists`, plus `tools/movelist_measure_jobs.txt` or `movelist_measured.txt` if they changed).
  4. Reset the worktree.
- **Always include `move_editor.test_editor`** in a test run: a change to `frame_data.py` broke `test_18b` and I didn't see it, because I ran only the other two modules.
- **Character names:** check them in `include/fighter.h` before writing a commit message. Workers have mixed up the slots (Amingo/Captain America, Strider).
- **Facade:** when a send returns `submission_unconfirmed`, `press_keys ["Enter"]` to that agent fixes it. Probe's terminal needs this almost every time.
- **Build** (pwsh): `$env:PATH = 'C:\msys64\mingw32\bin;' + $env:PATH; cmake --build ports/build; cmake --install ports/build --prefix ports/build-dist`. Only one writer builds at a time, because build-dist is shared.

## Open user decisions

- Whether jump landings are recorded on the meter. Default: no.
They should be recorded.
- Haiku's compact window. It is 150k in `~/.claude/settings.json`; Opus and Sonnet are at 270k as the user asked.
Keep it at 150k for Haiku.
- Netplay design, after the mismatches.
Need further explanation.