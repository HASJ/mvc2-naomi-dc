# MVC2 Move Editor — remaining inventory and findings

**Paused 2026-11-30; acceptance open.**

## Verified checkpoint
- Integration: /xmvsf2/wt/inventory-final, feat/movelist-inventory-final, d0e603929fcf640f29a9a04e154ca0883b58c38f, VERSION/tag v0.6.25.29.0. Pharaoh Illusion was the accepted addition after bc819de/v0.6.25.28.0 (Lunch Rush).
- Accepted 1,933/1,942 (99.54%), excluding Abyss 18/19/1a. Pharaoh full audit 1,963/2,024 raw, 1,938 representative non-Abyss, minus five Coil capture-incomplete entries. Raw successes ≠ expanded acceptance.
- 1,955 unique protected signatures; last validated strict parity 59/59; Pharaoh focused 3,437/0. Main remains 7d171a447dacea3fba5a66dec0b9f920f5cb4dbd.
- Six dirty Grav files in integration, not committed. Preserve commits/tags/trees. No active tests.

## Nine outstanding entries
| Slot | Category | Entry |
|---|---|---|
| 24 | Hypers | Killer Bee Assault |
| 0c | Hypers | Maximum Spider |
| 2c | Specials | Hyper Grav |
| 2c | Assists | Hyper Grav (H) |
| 30 | Specials | Carbonadium Coil (LP) |
| 30 | Specials | Carbonadium Coil (HP) |
| 30 | Specials | Kuuchuu Carbonadium Coil (LK) |
| 30 | Specials | Kuuchuu Carbonadium Coil (HK) |
| 30 | Assists | Carbonadium Coil |

## Killer Bee
Use inventory-bee-success (detached d0e6039), staged guarded route merged from bee-gate, plus uncommitted routine_run_damage.{c,h}, test_preview_damage_accounting.c and shared Naomi sine export. Latest .audit/damage-test2.log: 65/0; .audit/bee-merged-focused.log: 3,447/0; both exits 0. See .audit/bee-damage-component.md. Guard route 165 ticks/44 spans is alternate only.
s_pl24.c:2126–2589: hit_cnt=5; four ordinary strikes, final hit-grab/slam counts as fifth. Rows 0x4a–0x5c count normally; 0x5d has nominal damage 4 and NO_COMBO. pl_sp_catch_set calls combo_hit without damage; caught_slam_init/catch_hit_set applies row 0x26 (nominal 34) without another combo increment. Component test: five combo counts, six damage operations, HP 144→95, red HP 108 in its explicit context. Do not erase source damage to obtain five HP transactions. Not live route evidence.
Remaining: real registered collision, target reaction, moving rival and actual wall/homing path, camera mode 8, reciprocal catch_no c6, grip movement, slam and recovery, spark/effect lifecycle. Read hit.c, pl_dmg.c, pl_dm.c, pl_act.c, pl_main.c and s_pl24.c:3521+. Use bounded source frame boxes and read-only DAT grips; ordinary throw runner poisons positions, so cannot be reused blindly. Damage helper currently only handles reviewed human point context/fixed vector NO_WEIGHT; audit and extend deliberately. Model alternating player order, hitstop, wall pushback and registration. Validate multiple geometries and guard/miss alternatives.

## Maximum Spider
inventory-camera-prime (detached bc819de): cam13 neutral-input connecting attempt rejected; explicit UP-steered miss 185 ticks/36 spans, targeted 72/72, raw 1964/2024, 59 strict parity, old signatures preserved. cam13 patch encoding flawed; recover files selectively, excluding committed Pharaoh.
s_pl0c.c:2010–2495: maximum_dash_start/dir_get/dash_hit/dash_move/fall/land; maximum_em_w actual target pointer; hit rows 45–47,49–4b,4d–5b; SCR_WORK/FMAC and W_DM dm00_05 camera-dependent lifecycle. Need actual hits, motion, homing, release and cleanup; miss insufficient.

## Hyper Grav
Integration dirty c30 candidate: .audit/c30-target.log 31/31, c30-focused.log 3429/0; strict 59 parity in earlier c30 evidence, both Grav variants report a 70-tick, 36-span no-contact path. Capture remains open. Preserve dirty patch and inventory-w5; Death Bite already integrated.
shl2c_03.c:58–275: four staggered magnets register for collision checks every four ticks. A registered hit on the living target sets hold_flag=-1, catch_no 193, pl_ef_catch_set, catch_type 6/air, timer 64, hold_renda_set 16. Hold follows team point at ±64/+80 with refresh every five ticks; release catch_type 1, attack 0x25, dm_hit_w owner. Fighter grav_end can end before magnet release; finish linked effect tail separately from busy time. Need actual eligible collision/damage, reciprocal identity, hold/grip and release, all four magnet flags and cleanup.

## Carbonadium Coil
inventory-coil-prime at b516e28, isolated .audit/contact-test.log 236/0. Components: bounded collision and reciprocal capture guards; source-parsed shl30_01_dm drains, caps, double gauge and repeated/default/edited/no-KO/red recovery tests. Whiff ticks/spans LP 97/20, HP 98/20, aerial LK 74/17, HK 49/11, assist 97/20; capture unproven.
shl30_01.c:725–832,1323–1462,1547+; s_pl30.c:1177–1556. Register live head, real contact/damage, head→hold transition, captured target movement, hold flag, repeated punch HP/kick meter events, directional punch throw, release, retraction and full chain free. team_type==8 automatic assist throw; no manual input. Keep bounded offset/static record and Float overlay semantics.
Controls in 32d1967/1885ae6: victim HP loss 2, Omega restoration 1 (0–144); victim meter loss 2, Omega gain 1 (0–72 before doubled gauge). Per-event independent controls; established editor validation/Undo/Redo/persistence/Save/Rebuild. Live captured events still need proof.

## Resume and final gate
Shared rr_contact_boxes in d0e6039 is geometry only. Build actual victim-state engine atop it; do not infer damage from overlap alone. Workers 1/2/4 returned no new patches; worker3 ownership/branch guard blocked. Reconcile evidence; avoid duplicate work.
Beads parent mvc2-naomi-dc-5hr.10.10.9 and .1–.8 remain open; contributor DB read-only. COORDINATION.md and BEADS-PENDING.md record unsynced updates. Use authorized tracker access only.
Final: 1942/1942 expanded audit, full native THEN editor, dynamic successful paths/edited drains, 59 strict parity, all old signatures preserved and unique, memory/ownership review and docs. Isolated fixtures only; no live DAT/game, reset, force tags, push or main merge. Versioned local commits after gates.
