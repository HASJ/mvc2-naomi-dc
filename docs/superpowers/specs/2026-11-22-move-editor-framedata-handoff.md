# Move Editor Frame-Data, Move Properties & Movelist Integration Handoff

Date: 2026-11-22  
Branch: `feat/v0.6-training-mode` (tag `v0.6.20.9.0`)  
Related specs & plans:
- [2026-11-19-v0.6-training-mode-design.md](2026-11-19-v0.6-training-mode-design.md) (Part 5)
- [2026-11-22-v0.6-movelists.md](../plans/2026-11-22-v0.6-movelists.md)

---

## 1. Purpose & Context

During **v0.6 Part 5 (Character Movelists with Frame Data)**, we built a complete static + in-game measurement pipeline covering all **59 characters** (all **56 playable characters** at `[FULL]` curated quality with **1,621 in-game measured `[M]` move rows**, `0 NO_ATTACK`, `0 TIMEOUT`, plus automatic `[C]` pages for the 3 Abyss boss forms `18..1a`).

While `tools/move_editor/frame_data.py`, `tools/move_editor/move_catalog.py`, `tools/move_editor/move_overrides/char_00..3a.json`, `tools/gen_movelists.py`, `tools/measure_movelists.py`, and `ports/port/training/training_measure.c` now contain deep, source-verified knowledge of the engine's frame data and move properties, **the Tkinter Move Editor GUI (`tools/move_editor/app.py`) only uses a small subset of this pipeline today** (primarily `compute_sequence_timing(..., count_atk_flag=False)` on a single animation state and the base `build_catalog()` special/hyper list).

This handoff documents everything we learned about UMvSC2's frame data, move properties, command system, and runtime quirks, followed by a prioritized blueprint for integrating these capabilities into `tools/move_editor/app.py` ahead of **v0.7 (All characters modified)** and **v0.8 (All assists rebalanced)**.

---

## 2. What Was Built in Part 5 (Existing Modules to Reuse)

| File / Directory | What It Provides |
|------------------|------------------|
| `tools/move_editor/frame_data.py` | Direct binary `PLXX_DAT.BIN` reader (`load_char_binary`, Parts 5/6/8), SF-convention single-state timing (`compute_sequence_timing`), multi-state + projectile move timing (`compute_move_timing`), reference hitstun (`damage_anim_no`, `damage_durations` from `PL00_DAT.BIN`), advantage (`compute_advantage`), auto-derived properties (`derive_properties`), hurtbox-free invulnerability spans (`invuln_spans`, `invuln_label`), code-level armor/invuln scanner (`code_defense`), timed install/buff extractor (`extract_timer_durations`, `TIMER_GAUGE_SOURCES`), rich assist & THC hyper extractor (`parse_assist_details`), directional command-normal extractor (`extract_command_normals`), extra throw extractor (`extract_extra_throws`), and target/Plasma combo graph walker (`extract_target_combos`). |
| `tools/move_editor/move_catalog.py` | Parses all 6 Capcom command checkers from `src/pl_com.c` (`com_nml_ck`, `com_tame_ck`, `com_seq_ck`, `com_rot_ck`, `com_renda_ck`, `com_hold_ck`), `COM_ALL_SW` (`PP`/`KK`), `KEY_START` (`Start`), neutral `0x0000` steps between identical directions (`22+KK`), calling-function `pl_sp_type` fallback when `com_*[2] == 0`, multi-state function walking across `src/s_plXX.c` and `src/shlXX_YY.c` / `src/plsXX_YY.c`, and `CodeTimer` detection. |
| `tools/move_editor/move_overrides/char_00..3a.json` | **56 curated JSON override files** (one for every playable character `00..17`, `1b..3a`): `full_page: true`, 4–5 source-verified character `traits`, `assists` notes, `command_normals`, `command_names`, `throw_names`, `combo_name` (Hayato's `"Plasma Combo"`), per-move display names, `properties` (`Throw`, `Counter`, `Stance`, `Armor`, etc.), nested stance `followups` (e.g. Strider's 7 `Kabe Hari Tsuki` wall-cling follow-ups), `"skip": true` markers for unreachable/dead commands, and headless `measure` setup recipes (`distance`, `air`, `pre:<input>\|<wait>`, `non_attack`, `gauge:N`, `attack`). |
| `tools/gen_movelists.py` | Combines `frame_data.py` + `move_catalog.py` + `char_XX.json` + `tools/movelist_measured.txt` to emit `ports/port/dist/movelists/char_XX.ml`, `docs/movelists/char_XX_<slug>.txt`, `docs/movelists/INDEX.md`, `tools/movelist_measure_jobs.txt`, and `docs/movelists/mismatches.{md,json}`. |
| `ports/port/training/training_measure.c` & `tools/measure_movelists.py` | Headless in-game measurement engine (`mvc2dc.exe --dc --measure-movelist`) using `frame_meter.c`, `training_dummy`, and ABI 6 `set_turbo_bypass(1)` (`src/s_play.c:348`) to measure whiff/hit/block `Startup`, `Active`, `Recovery`, `On Hit`, and `On Block` at true 1x simulation ticks. |

---

## 3. Technical Discoveries & Engine Rules Learned

### 3.1 Binary `PLXX_DAT.BIN` Layout vs `data/*.c`
1. **Runtime source of truth**: The PC port (`mvc2.exe` / `mvc2dc.exe`) never compiles `data/char_XX.c`, `data/frame_boxXX.c`, `data/hit_XX.c`, or `data/hit_dtXX.c`. Those C files exist only as decompiled reference and Move Editor round-trip sources; the game loads `ports/build-dist/disc/PLXX_DAT.BIN` (Parts 5, 6, 7, 8).
2. **Sentinel (`0x34`) `spr_prm` header**: In Part 5 of `PLXX_DAT.BIN`, every character has 16 rows of 16-byte `spr_prm` (`256` bytes) before `char_tbl` **except Sentinel (`0x34`)**, which has 32 rows (`512` bytes, `SPR_PRM_ROWS_SENTINEL = 32`).
3. **Unterminated animation sequences**: In Part 5, sequences are contiguous arrays. Not every sequence ends with a frame having `end & 0x80` (`END_OF_DATA`); some sequences intentionally fall through into the next sequence offset in memory. When reading binary sequences (`_read_frames` in `frame_data.py:124`), reading must stop at either `fr.end & 0x80` **or** the next sequence's byte offset (`limit`).
4. **`Char_Effect` (Group 23) 8-byte `EF_FRAME` vs 20-byte `CG_FRAME`**: Group 23 entries may point to 8-byte `EF_FRAME` arrays or 20-byte `CG_FRAME` arrays. `read_char_part()` disambiguates by checking which stride reaches `END_OF_DATA` within `limit` with the smallest 4-byte-aligned residual (`CG_NEXT` words).

### 3.2 Active Hitbox Detection (`atck_box2` Sign Bit & `ATK` Flag)
1. **`FRAME_BOX.atck_box2` is a signed `Sint16` (`0x8000` = Throw / Proximity / Counter Box)**:
   - In `src/hit.c:88,95`, the engine checks `ab->atck_box2 > 0` before testing a second attack hitbox.
   - When bit 15 (`0x8000`) is set (`fb.atck_box2 >= 0x8000`, negative as `Sint16`), the box is a **throw range, proximity trigger, or counter box** read by `hit_check_catch` / move-specific code — **never an attack hitbox**.
   - Example: Strider's Ame no Murakumo (`Char_Su:0`, frame 0 `box=1`, `atck_box2 = 0x8070 = -32656`), Strider's Ouroboros (`0x8005`), and Akuma's `6+HK` (`0x8037`). Counting `atck_box2 & BOX_MASK` without checking `atck2_signed > 0` falsely reports `Startup: 1F` on wind-up frames.
   - Both `src/dc/training_api.c:476`, `tools/move_editor/frame_data.py:364`, and `tools/move_editor/app.py:1341` (`_has_attack_hitbox`) now enforce `atck2_signed > 0`.
2. **`CGFrame.atck & ATK (0x01)` vs Active Hitboxes**:
   - Capcom frequently sets `ATK` on startup/wind-up frames before any `atck_box` appears (to open special/hyper cancel windows or mark the fighter as attacking).
   - True active frames are frames where `_has_attack_hitbox(fb) and not (fr.atck & ATE)`.
   - `ATE (0x02)` marks attack-end / post-hit recovery frames and suppresses hitboxes even if a `FrameBox` still references an `atck_box`.

### 3.3 SF-Convention Frame Timing & Multi-State Move Assembly
1. **SF Convention (matching `ports/port/training/frame_meter.c`)**:
   - Tick `1` is the first frame of the move. Each `CGFrame` lasts `ctr` ticks (`ctr == 0` -> `1` tick; `ctr == 255` / `-1` -> code-controlled hold sentinel, previewed as `30` ticks).
   - `Startup`: 1-based tick of the first active frame (so 3 ticks of wind-up + hitbox on tick 4 = `Startup 4`).
   - `Active`: total span from first active tick to last active tick inclusive (`active_hits` = active ticks only; `active_gaps = active - active_hits`, formatted as `Act(Hits)` e.g. `37(22)` when multi-hit with gaps).
   - `Recovery`: ticks after the last active tick until the fighter becomes actionable.
2. **Multi-State Specials & Hypers (`compute_move_timing` in `frame_data.py:413`)**:
   - Capcom splits most specials and hypers across multiple `(group, anim)` states in `s_plXX.c` (e.g., `Char_Sp:0` wind-up -> `Char_Sp:1` active slash -> `Char_Sp:2` landing/recovery).
   - **Fighter attack rule**: Find the primary state (first non-effect state with an active hitbox). Prepend all contiguous non-active, non-hold fighter states immediately preceding it (`shift = sum(pre.total)`), shifting `startup`, `last_active_end`, `hit_tick`, and `total`. Do **not** blindly sum trailing states after the primary state statically, because trailing states are often conditional (on-hit cinematic, air fall, branch loop) — in-game measurement (`[M]`) captures the true recovery to first actionable frame.
   - **Projectile rule**: When no fighter state has an active hitbox, the move is a projectile/summon. The projectile spawns on the first fighter frame with `fr.ftype & 0x80` (defaulting to tick `1` if unset). Static projectile startup is `spawn_tick + (eff.startup or 1) - 1`, and fighter recovery is `max(0, fighter_total - startup)`. Note that many projectile animations in `Char_Effect` have no `FrameBox.atck_box` of their own because their collision box comes from `HitData.range_box`!
   - **Non-attack moves (teleports, warps, flights, installs, helper summons)**: Have no attack hitbox (`Startup: -`, `Active: -`). Their only frame-data number is total busy/commitment time (`Recovery: <N>F` until `tr_fighter_actionable()` returns `1`, or until `stick_wait` for stances like Strider's wall cling).

### 3.4 Why Static `[C]` Differs from In-Game Measured `[M]` (`docs/movelists/mismatches.md`)
Across the 1,621 measured rows on the 56 playable characters, 1,528 rows show at least a small difference (most often 1–4 frames on `Hit`/`Blk` advantage, or code-driven recovery/active spans). Key causes:
1. **Ground Hitstun & Blockstun Engine Transitions**:
   - Static `compute_advantage()` computes `remaining = total - hit_tick + 1` and subtracts it from `blockstun` (`HitData.guard_time`, or default `11 / 14 / 18` by strength from `pl_dmg.c:guard_char_set`) or reference `hitstun` (duration of Ryu's `PL00_DAT.BIN` `Char_Damage` animation `0..8` picked by `pl_dmg.c:dm_char_set` from `K_LV_MASK`, `K_LOW`, and `power >= 5 / 12`).
   - In game, transition frames on hitstop exit and landing/idle return (`pl_stand_init`) shift measured advantage by `+1` to `+4` frames compared to pure table subtraction.
2. **2-Stage `MP` / `MK` Auto-Chain Normals**:
   - MvC2 uses a 4-button layout (`LP`, `HP`, `LK`, `HK`) where pressing `MP` or `MK` in the port (or chained `LP -> LP` / `LK -> LK` in the engine) starts the light normal (`nml_no = 0`) and chains into the medium normal (`nml_no = 1`), swapping `pl_w->atck_no` mid-sequence without returning to neutral.
   - In `training_measure.c`, `fm_step` resets its move clock whenever `atck_no` changes after an active frame (`st_from_hit`, `chain`), whereas static single-state timing only inspects `Char_Atck:1` (`5MP`) in isolation.
3. **Multi-Hit Moves with `Act <= 0` on Whiff vs Hit (`keep_act`)**:
   - Moves that transition to a cinematic or secondary state on contact (or multi-hit rapids where only the final hit's `atck_no` clock is left at the end of the pass) can report a shorter active span on the hit pass than on the whiff pass; `training_measure.c` preserves the whiff/static active span (`keep_act`) when needed.
4. **Code-Timed Loops, Physics Landings & Hold Sentinels (`ctr == 255`)**:
   - Moves with `ctr == 255` hold frames, air arcs (shotos' Shoryuken/Tatsumaki landing recovery), mash extensions (SonSon Fuusetsu Zan, Cable Psimitar), or `CodeTimer` loops cannot have their recovery or startup determined from `PLXX_DAT.BIN` alone — only in-game `[M]` measurement gives the real frame counts.
5. **Turbo 1 Speed (4/5x Frame Compression)**:
   - Dreamcast MvC2 defaults to Turbo 1 (`game_speed = 1`). In `src/s_play.c:348`, `if (game_speed != 0 && (gametimer % 4) == 0) goto again;` runs **two game ticks per visual frame** every 4th tick (5 game ticks per 4 rendered frames).
   - Measuring at outer `host_present()` frames without bypassing that loop compressed all frame data to 80% (`4/5`). We added Patch ABI 6 `set_turbo_bypass(1)` (`src/dc/training_api.c`) so `--measure-movelist` steps at exact 1:1 game ticks while keeping Turbo 1 movement/attack speeds.
6. **Training Mode PRNG Fixed-Point Bug (`rnd_set` in `src/o_sub1.c`)**:
   - `Rnd()` (`n = ((rnd_hi << 8) + rnd_lo) * 3 / 256`) has **86 length-1 fixed points** (`0x0000..0x0055`), not just `0x0000`.
   - Previously, `dc_match_start_training()` called `rnd_set(1u)`, which locked `Rnd()` at `1` forever and broke moves that rely on `Rnd()` for projectile spread/angles (such as Magneto's Magnetic Tempest spawning rocks only on one hand aimed straight off screen). `rnd_set()` now starts from `rnd_init()` (`0x01c3`, on the 43,534-state main cycle) and steps deterministically by `(seed ^ (seed >> 11) ^ (seed >> 22)) & 0x3ffu`.

### 3.5 All 6 Capcom Command Checkers (`src/pl_com.c`) & Dead Commands
`tools/move_editor/move_catalog.py` (`parse_command_infos`) now parses all 6 checkers in `src/pl_com.c`:
1. **`com_nml_ck`** (standard directional + button motions):
   - If the flags word includes `COM_ALL_SW`, the button word requires **both punches (`PP`) or both kicks (`KK`) simultaneously** even on non-hyper specials (e.g., Hayato's Byakkou Hou `4,6+PP`, Zangief's Siberian Blizzard `623+KK`).
   - If a `com_*[]` array contains `0x0000` between two identical directions (e.g., B.B. Hood's `com_tellme` `KEY_DOWN, 0, KEY_DOWN`), the player/harness must return the stick to neutral `5` between the two taps (`22+KK`).
   - `KEY_START` (`0x0008`) is the button terminator for taunt-motion specials (Dan's Zenten/Kouten/Densetsu Chouhatsu, Servbot's Paper Planes `236+Start`). *(In the PC port's training mode, bare `Start` is intercepted by `training_filter_input()` for reset/placement, so the port's taunt chord `Start+LK` / `JVS_START | JVS_B4` is used in training).*
   - When `com_*[2]` (the move ID slot) is `0`, the caller function in `src/s_plXX.c` assigns `pl_w->pl_sp_type = ...` (or `delay_sp_type = ...`) after `com_*_ck` returns true — or calls `pl_catch_ck` directly for command throws (`sp_type = None`).
2. **`com_tame_ck`** (charge motions `[4]6+P`, `[2]8+K`):
   - Requires holding the charge direction for the table's charge window, then pressing the release direction **without** still holding the back/down charge bit.
3. **`com_seq_ck`** (sequential button+direction supers):
   - Preserves every button and direction step in order (e.g., Akuma's Shun Goku Satsu `LP, LP, 6, LK, HP`, Sakura's Shun Goku Satsu `LP, LP, 6, LK`, Hayato's Black Hayato `LP, HP, 4, LK, HK`).
4. **`com_rot_ck`** (360° / 720° rotation motions, `window * 90`).
5. **`com_renda_ck`** (rapid button mash, e.g. `<button> mash`).
6. **`com_hold_ck`** (button hold and release, `[{button}] release`, e.g. Mega Man's charged Mega Buster `[HP] release`, Rogue's Goodnight Sugah).
7. **Dead / Unreachable Commands & CPU-Only Branches**:
   - Several `com_*[]` arrays and `pl_sp_tbl` entries exist in `src/s_plXX.c` that are **never called** by the character's command check routine:
     - Wolverine Bone Claw (`39`): `com_fatal` (`sp_fatal`, Fatal Claw) and `com_charge` (`sp_charge`, Berserker Charge) are defined in `s_pl39.c` but omitted from `pl39_sp_check`.
     - Silver Samurai (`2f`): `sp_bushin` (`com_bushin`, Bushin) is never checked.
     - Spiral (`31`): `sp_hmetamor` (Hyper Metamorphose) is never checked.
     - Juggernaut (`29`): `pl_stand_ret` (`214+KK`) is a dead command slot that immediately returns to stand.
     - B.B. Hood (`1f`): `sp02` (`63214+P`) is a no-op stub.
     - Sakura (`22`): Air Shououken and certain air Hadouken branches in `shouou_ck` / `hadou_ck` are gated by `if (pl_w->cpu_flag)` and cannot be performed by a human player.
   - In `char_XX.json`, unreachable commands are marked with `"skip": true` (supported by `gen_movelists.py`) and labeled `(not used)`.

### 3.6 Command Normals, Throws, Target/Plasma Combos & Stance Follow-ups
1. **Directional Command Normals (`extract_command_normals` in `frame_data.py:1243`)**:
   - Extracted automatically from `stand_punch`, `stand_kick`, `crouch_punch`, `crouch_kick`, `jump_punch`, and `jump_kick` in `src/s_plXX.c` by inspecting `case 0..2:` for `if (... atck_lever ... KEY_*)` branches that select a different `(group, anim)` than `(fgrp, case)`.
2. **Target Combos & Hayato's 5 Plasma Combos (`extract_target_combos` in `frame_data.py:1448`)**:
   - Each normal or command normal sets `pl_w->chain_tbl = <table_name>` (`Sint8 tbl[4] = { LP, HP, LK, HK }`).
   - Entries `0..2` are standard magic-series L/M/H chains; entries `>= 3` dispatch to `case N:` (`N >= 3`) of `stand_punch` (columns 0, 1) or `stand_kick` (columns 2, 3), forming multi-step target combos (including all 5 of Hayato's Plasma Combos starting from `4+LP` or `4+HP`).
3. **Extra Throws (`extract_extra_throws` in `frame_data.py:1326`)**:
   - Extracted from `com_catch*` arrays that call `pl_catch_ck` without setting `pl_sp_type` (ground command throws) and from `plXX_catch_ck` (`STANCE_CROUCH`, `STANCE_AIR`, or `catch_ck_jmp[]` air/crouch throws).
4. **Stance Follow-ups (`followups` in `char_XX.json`)**:
   - Moves that enter an actionable sub-state outside `pl_sp_tbl` (such as Strider's `Kabe Hari Tsuki` `214+P` entering `stick_wait` in `src/s_pl05.c:1996-2590` with 7 wall follow-ups: Wall Punch `P`, Wall Kick `LK`/`HK`, Wall Slide Kick `2+K`, Wall Dash `4,6`, Wall Release `6`, Climb Up/Down `8`/`2`) are modeled as nested `followups` under the parent move in `char_XX.json` and measured using `left,pre:214+LP|wait_act` setups.

### 3.7 Invincibility, Armor, Timed Installs (`Timer_Gauge_Set`) & Rich Assists
1. **Hurtbox-Free Invincibility (`invuln_spans` in `frame_data.py:538`)**:
   - Any tick in a move's fighter state chain (`move_chain`) whose `FrameBox` has `body_box0..3 & BOX_MASK == 0` has no hurtbox (`src/hit.c:108-126`).
   - Computed automatically across all 59 characters for normals, command normals, specials, hypers, non-attack teleports/warps (e.g., Ryu Shoryuken LP `1-13F` / HP `1-14F`, Strider Warp `18-32F`, Akuma Ashura Senkuu `1-56F`, Dhalsim Yoga Teleport `1-50F`, M. Bison Warp `6-34F`), and assists.
   - Guard rule: placeholder normals that have no attack hitbox and are completely empty (`not is_attack` on a plain normal, e.g. Abyss Form 3's unimplemented normals) must **not** be tagged with bogus `Invuln`.
2. **Code-Level Defense (`code_defense` in `frame_data.py:582`)**:
   - Scans `pl_sp_tbl` call trees (up to depth 3) in `src/s_plXX.c` for `armor_flag = ARMOR_*` (`Armor`) and `dm_flag = 0` (`NoHurt`).
3. **Install / Timer-Bar Durations (`extract_timer_durations` in `frame_data.py:1011`)**:
   - Extracts frame counts passed to `Timer_Gauge_Set(pl, &<timer>, bar)` across `src/s_plXX.c` and `src/shlXX_YY.c` (`TIMER_GAUGE_SOURCES` in `frame_data.py:964`), producing `Dur:<N>F` (or `Dur:<min>-<max>F` for multi-tier buffs like Rogue's stolen powers and Ruby Heart's γ power-up assist).
4. **Rich Assists (`α`/`β`/`γ`) & Mandatory Per-Assist THC Hyper (`parse_assist_details` in `frame_data.py:887`)**:
   - Reads `plXX_sp_assist` for `(macro, atck_level)` (`L`/`H`), `src/sel_light.c` (`sel_glow_step_tbl`) + `src/sel_label.c` (`sel_type_name`) for select-screen assist type, `src/chrdef.c` (`change_in_ofs_tbl[59][3]`) for entry offset (`Pos:+80`, `Pos:-48`, etc.), `plXX_sp_unison` for the **mandatory per-assist Team Hyper Combo (THC) hyper**, plus `HitData`, bounce rules, timer durations, and `invuln_spans`/`code_defense` for the assist move itself.

---

## 4. Concrete Improvements to Implement in `tools/move_editor/`

### Improvement 1: Full Multi-State Frame Data, Advantage & Measured `[M]` vs Computed `[C]` Comparison in the Editor
- **Current limitation**:
  - `_compute_timing_summary()` (`tools/move_editor/app.py:1606`) only computes `Startup / Active / Recovery / Total` for the **single** currently selected `(group, anim)` sequence and does not display `On Hit` or `On Block` frame advantage.
  - `_refresh_move_timeline()` (`tools/move_editor/app.py:1443`) merely sums total animation ticks across non-effect states (`"{main_count} main states, {total_f}F anim total"`).
- **What to implement**:
  1. In `MoveEditorApp`, load `tools/movelist_measured.txt` (cached per character/move) and Ryu's reference `damage_durations` (`load_char_binary(repo_root, 0x00)`).
  2. When a Move + Version is selected, call `compute_move_timing()` and `compute_advantage()` from `frame_data.py` on the in-memory `char_data` so edits to `ctr`, `atck_box`, `guard_time`, `damage_kind`, or `damage_type` **live-update** the move's computed `[C]` `Startup / Active / Recovery / On Hit / On Block` in the Move Timeline panel.
  3. Display the **In-Game Measured `[M]`** values from `tools/movelist_measured.txt` right next to the live **Computed `[C]`** values (highlighting any mismatch delta and showing the measurement setup recipe from `char_XX.json`).

### Improvement 2: Visual Timeline & Canvas Enhancements (Invulnerability, Armor, Projectile Spawns, Multi-Hit `flag1`)
- **Current limitation**:
  - `self.timeline` (`tools/move_editor/app.py:1750`) colors frames only by `has_attack_hitbox`, `ATE`, `CG_ATCK_NG`, or `ATK`.
  - It does not visualize hurtbox-free invulnerability frames (`body_box0..3 == 0`), projectile spawn ticks (`fr.ftype & 0x80`), or per-frame multi-hit `atck_no` overrides (`fr.flag1`).
- **What to implement**:
  1. **Invulnerability & Armor badges on `self.timeline`**: Draw a distinct top/bottom bar or cyan border on frames where `_body_free(fb)` is true (`body_box0..3 & BOX_MASK == 0`), and include `Invuln:<start>-<end>F` (and `Armor` / `Dur:<N>F` when applicable) in `var_timing_summary` / `var_move_timing`.
  2. **Projectile Spawn marker (`ftype & 0x80`)**: Badge frames in `self.timeline` where `fr.ftype & 0x80` is set (the tick where a projectile or effect spawns), and expose a checkbox for bit `0x80` next to the `type:` spinbox in the `CG_FRAME` inspector (`app.py:723`).
  3. **`atck_box2` Throw/Proximity indicator**: When `fb.atck_box2` has bit `0x8000` set, label the canvas box and slot selector clearly as `atck_box2 (THROW/PROX 0x8000 — non-hitbox)` so editors never mistake it for an active attack hitbox.
  4. **Multi-hit `flag1` -> `atck_no` jump button**: When a frame has a non-zero `fr.flag1` that maps to a valid `atck_no` on a multi-hit move, show a quick button or indicator to select that `atck_no` in the Hit Data panel.

### Improvement 3: Unify the `Move:` Dropdown with All Curated Move Categories & `char_XX.json` Overrides
- **Current limitation**:
  - `cb_move` (`tools/move_editor/app.py:1295`) only lists `char_catalog.moves` (Specials and Hypers from `pl_sp_tbl`), using raw catalog names unless overridden by the old schema.
  - Plain normals (`5LP..j.HK`), directional command normals (`6+HP`, `j.8HK`, etc. from `extract_command_normals`), extra throws (`extract_extra_throws`), target/Plasma combos (`extract_target_combos`), and stance follow-ups (`followups` in `char_XX.json`) do not appear in the `Move:` dropdown.
- **What to implement**:
  1. Load `tools/move_editor/move_overrides/char_XX.json` in `MoveEditorApp.load_char()`.
  2. Populate `cb_move` with all move categories in a clean, searchable order:
     - **Normals** (`5LP..j.HK`)
     - **Command Normals** (`extract_command_normals` + `command_normals` / `command_names` from `char_XX.json`)
     - **Target / Plasma Combos** (`extract_target_combos`, allowing step-by-step navigation through `case 3+` chain states)
     - **Throws** (`extract_extra_throws` + `throw_names`)
     - **Specials** & **Stance Follow-ups** (including `followups` from `char_XX.json`)
     - **Hypers**
     - **Assists (`α` / `β` / `γ` & THC Hypers)**
  3. Tag unreachable/dead commands (`"skip": true` in `char_XX.json`, such as Bone Wolverine `sp_fatal`/`sp_charge`, Silver Samurai `sp_bushin`, Spiral `sp_hmetamor`, Juggernaut `pl_stand_ret`) as `[UNUSED IN ENGINE]` in the dropdown and Move Notes so balance designers know why editing their `HitData` or animations has no effect unless wired into `plXX_sp_check`.
  4. Allow editing `char_XX.json` metadata (move display name, properties, character traits, and measurement setup hints) directly from the Move Editor and saving them back to `tools/move_editor/move_overrides/char_XX.json`.

### Improvement 4: Assists (`α`/`β`/`γ`), THC Hyper & Install Timer Editor Panel (For v0.7 & v0.8)
- **Current limitation**:
  - The Move Editor has panels for Hit Data, Ground/Wall Bounces (`src/pl_bounce.c`), Cancel Rules (`src/pl_com.c`), and Whiff Meter (`src/pl_act.c` / `pl_gauge_add`), but **no UI for inspecting or editing Assists, THC Hypers, or Install/Buff Timers**.
- **What to implement**:
  1. Add an **"Assists & Timers (src/s_plXX.c & src/chrdef.c)"** section (or tab) in the right properties pane using `parse_assist_details(repo_root, char_id)` and `extract_timer_durations(repo_root, char_id)` from `frame_data.py`:
     - Display each slot (`Alpha`, `Beta`, `Gamma`): Assist Move (`pl_sp_type`), Strength (`atck_level`: `0=Light`, `1=Heavy`), Select-Screen Category (`sel_glow_step_tbl`), Entry Offset (`change_in_ofs_tbl[char_id][slot]` in `src/chrdef.c`), **THC Hyper** (`plXX_sp_unison`), and derived combat properties (`Dmg`, `Guard`, `Reaction`, `Bounce`, `Invuln`, `Armor`, `Dur`).
     - Provide a **"Jump to Assist Move"** and **"Jump to THC Hyper"** button for each slot.
     - For **v0.8 assist rebalancing**, support editing `change_in_ofs_tbl[char_id][slot]`, `sel_glow_step_tbl[char_id][slot]`, and `plXX_sp_assist` / `plXX_sp_unison` `(pl_sp_type, atck_level)` assignments (tracking `dirty_src_c = True` and backing up `src/s_plXX.c`, `src/chrdef.c`, `src/sel_light.c` in `save_all()`).
  2. Display detected `CodeTimer`s (`mv.timers` from `move_catalog.py`) and `Timer_Gauge_Set` durations (`TIMER_GAUGE_SOURCES` from `frame_data.py`) with file/line references and an optional spinbox to patch the frame duration in `src/s_plXX.c` / `src/shlXX_YY.c` (analogous to how `save_whiff_gauge_entry` patches `pl_gauge_add`).

### Improvement 5: One-Click Headless In-Game Measurement & Movelist Sync From the Move Editor
- **Current limitation**:
  - Clicking **Save (C + BIN + Backup)** patches `PLXX_DAT.BIN` (and `data/*.c` / `src/*.c`), but does not update `tools/movelist_measured.txt`, `ports/port/dist/movelists/char_XX.ml`, `ports/build-dist/movelists/char_XX.ml`, or `docs/movelists/char_XX_<slug>.txt`.
- **What to implement**:
  1. Add a **"Measure & Update Movelist"** button in the top toolbar of `MoveEditorApp` (and an optional checkbox *"Update movelist (.ml) on Save"*):
     - Runs `python tools/measure_movelists.py --chars <XX>` (which launches `mvc2dc.exe --dc --measure-movelist` hidden/minimized with `SDL_WINDOW_ACTIVATE_WHEN_SHOWN=0` and `MVC2_DEV_PATCHES=1`, never stealing window focus).
     - Runs `python tools/gen_movelists.py --merge-measured tools/movelist_measured.txt` and copies `ports/port/dist/movelists/char_XX.ml` to `ports/build-dist/movelists/char_XX.ml`.
     - Refreshes the editor's `[M]` vs `[C]` readout immediately so the designer sees the exact in-game measured Startup, Active, Recovery, On Hit, and On Block of their edited move within seconds.
  2. In `test_in_game()` (`tools/move_editor/app.py:3325`), also temporarily regenerate and copy `char_XX.ml` into `ports/build-dist/movelists/` (restoring it on exit alongside `PLXX_DAT.BIN`) so pressing `Ctrl+5` / `Ctrl+M` inside the test game shows the updated frame data in the in-training movelist overlay.

---

## 5. Verification Checklist for Move Editor Updates

When implementing the improvements above in `tools/move_editor/`:
1. Run the existing Move Editor test suite from `tools/`:
   ```powershell
   pwsh.exe -NoProfile -NonInteractive -Command "Push-Location tools; python -m unittest move_editor.test_editor; Pop-Location"
   ```
2. Run the movelist generator & unit test suite from repo root:
   ```powershell
   pwsh.exe -NoProfile -NonInteractive -Command "python tools/gen_movelists.py --check; python -m unittest tools/test_movelists.py"
   ```
3. Add new unit tests in `tools/move_editor/test_editor.py` covering:
   - Multi-state `[C]` vs `[M]` timing and advantage display for a normal, a multi-state special, a projectile, and a non-attack move.
   - Unified `Move:` catalog entries (normals, command normals, throws, target combos, specials, hypers, assists, and `[UNUSED IN ENGINE]` skipped moves).
   - Invulnerability span detection and `atck_box2` (`0x8000`) throw-box disambiguation on timeline frames.
   - Assist & timer metadata loading via `parse_assist_details()` and `extract_timer_durations()`.
