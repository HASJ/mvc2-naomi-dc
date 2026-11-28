# Movelist mismatch fixes: implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: use superpowers:subagent-driven-development to carry this plan out task by task. Checklist markers are this repo's: `[]` to do, `[/]` in progress, `[-]` deferred, `[x]` done. Keep them current in this file.

**Goal:** every one of the 482 real disagreements in `docs/movelists/mismatches.json` either agrees, because the calculator (or the harness, where the measurement is the wrong side) follows the rule the game's code shows, or carries a recorded cause with a source line.

**Architecture:** a triage tool sorts the rows into cause buckets and compares two reports, so each fix is judged by "which rows now agree" and "which rows got worse". Read-only investigators find each bucket's rule in the game's code, in parallel. Workers then implement one rule at a time, test first, in three lanes that own different files (timing model, catalog, harness), so up to three writers work at once.

**Tech stack:** Python 3 `unittest` (`tools/`, `tools/move_editor/`), C for the harness (`ports/port/training/training_measure.c`, 32-bit MinGW build), the game's sources in `src/s_plXX.c` as the reference.

**Spec:** there is no separate spec. The basis is `docs/movelists/mismatches.json` at `31678f4` and the sort made in the planning session (section "The 482 rows" below). Background that is still true: sections 3, 4 and 5 of `docs/superpowers/specs/2026-11-23-frame-data-mismatches-handoff.md` (untracked).

## Global constraints

- **What a "real disagreement" is:** a row with status `OK`, at least one column where both sides hold a number and the numbers differ, and a character other than Abyss (`18`, `19`, `1a`). 482 rows at `31678f4`. Rows where only a blank differs (137) and rows without a measurement (100) are out of scope.
- **The measurement is the truth**, unless its harness note shows it measured something else (`chain`, `chain_whiffed`, `whiffed`, `unblocked`, a spurious `st_from_hit`). Then the harness is fixed and only the affected jobs are measured again.
- **A fix is a rule the game's code shows.** Every rule and every constant cites `file:line`. No number is fitted to make rows agree. Where the code cannot be read with certainty the reader returns `None` and the model keeps its old answer ("`None` over any guessed answer").
- **A general rule comes before an override.** A hand-written override in `tools/move_editor/move_overrides/char_XX.json` (`busy_timer`, `loops`, `spawn`, `measure`) is allowed only with a `source` line, and only when fewer than three rows share the cause or the reader cannot derive it.
- **No column is blanked to make a row agree.** A computed `-` is allowed only for a value that depends on the situation (height, distance to the opponent); each such row is listed in `docs/movelists/mismatch_causes.json` as `situational` and the supervisor approves it.
- **Abyss is out of scope:** ids `18`, `19`, `1a` get no fix, no test and no cause entry. Rules must still not raise on them (`gen_movelists.py --check` covers 59 characters).
- **The gate** (Task 1) runs on every landing: no row enters the report, no column starts to differ, and no number moves further from the measurement, unless the task lists that row as expected and says why.
- **Workers never commit, tag, stash, reset or move a branch, and never bump `VERSION`.** The supervisor commits: `python tools/version.py bump fix` (a new harness rule: `minor`), subject starts with the version, then `python tools/version.py tag`. One commit for code and tests, a second for the regenerated report. No `Co-Authored-By` trailers. No push.
- **Tests are run once, where they are cheapest** (the user's rule of 2026-11-24): the worker runs its new tests, the test module it touched, the generator and the gate, and pastes the output; the supervisor reads that output and does not run them again. The four quick modules (about 8 minutes) run once after the last landing of each wave. The 22-module run and the 15 port checks run once, at the end, and the supervisor asks the user before starting them.
- **The game runs hidden.** Only the harness lane starts the game, through `tools/measure_movelists.py` (it already starts minimized without focus). Never start `mvc2dc.exe` from a shell.
- **Never stage** `docs/Ultimate Marvel vs Super Capcom 2 - Character balance.md`, the untracked files in `docs/superpowers/specs/`, or `.agents/`.
- Character names in a commit subject, a finding or a cause entry are checked against `include/fighter.h` (`02` is Guile, `21` is Charlie, `37` is Jin, `2d` is Shuma-Gorath).
- Writing in code comments, docs and commit subjects: plain declarative sentences, no em dashes, no "simply" or "just".

## Review focus

1. **A rule fixes its bucket and moves rows that agreed before.** Expected: no such row. Pinned by the gate (Task 1, `test_gate_reports_a_row_that_entered` and `test_gate_reports_a_number_further_away`), run in every Task 4 landing.
2. **The move editor calls the calculator on edited, in-memory data** (`build_page(data=..., cat=...)`), where a routine may be missing or unreadable. Expected: the rule's reader gives `None` and the row computes what it computed before the rule. Pinned in each Task 4 by the test "the reader gives `None` for an unreadable routine and the timing is the old one".
3. **LP and HP of one move share a routine and differ by a table indexed with `atck_level`.** Expected: each version reads its own value. Pinned in each Task 4: the failing test uses both versions of one exemplar move.
4. **A measurement goes stale after a harness change.** Expected: only the re-measured jobs change in `tools/movelist_measured.txt`; every other line is byte for byte the same. Pinned in Task 5, step 4.
5. **A move that starts on the ground or in the air has one page row.** Expected: the ground command's row uses the ground animation. Pinned in Task 2.

## File structure

| File | Responsibility | Lane |
|---|---|---|
| `tools/mismatch_triage.py` (new) | Sort report rows into buckets, write the ledger, compare two reports (the gate) | setup |
| `tools/test_mismatch_triage.py` (new) | Its tests | setup |
| `docs/movelists/mismatch_triage.md` (new, generated) | The ledger: rows per bucket, explained and not | setup |
| `docs/movelists/mismatch_causes.json` (new, hand-kept) | A row's recorded cause when it is explained and not fixed | every lane |
| `tools/gen_movelists.py` | `_entry` gains `kind` and `air`; rule plumbing (`spawn_hint_for`, `fill_timing`) | model |
| `tools/move_editor/frame_data.py` | The timing and advantage model (`compute_move_timing`, `compute_advantage`) | model |
| `tools/move_editor/code_timing.py` | Readers of the C routines | model |
| `tools/test_movelists.py`, `tools/move_editor/test_code_timing.py`, `tools/move_editor/test_frame_data.py` | Their tests | model |
| `tools/move_editor/move_catalog.py`, `tools/move_editor/move_overrides/*.json` | Which animations a move has | catalog |
| `ports/port/training/training_measure.c`, `tools/movelist_measured.txt`, `tools/movelist_measure_jobs.txt` | What the game measures | harness |
| `docs/movelists/mismatches.md`, `.json` | Generated; only the supervisor regenerates and commits them | supervisor |

A rule that needs more than about 150 lines of its own goes in a new module under `tools/move_editor/` named after the rule; `frame_data.py` (2193 lines) and `code_timing.py` (2055 lines) do not grow by more than that per rule.

**Worktrees** (made by the supervisor from the branch head with `git worktree add --detach ../wt/<name> <commit>`): `wt/mm-model`, `wt/mm-catalog`, `wt/mm-harness`. Each gets a copy of `ports/build-dist/disc/PL??_DAT.BIN` (59 files, 55 MB); `wt/mm-harness` gets the whole `ports/build-dist/disc` (632 MB) and its own `ports/build` and `ports/build-dist`, so its measurement runs never touch the shared folder. No links or junctions. Investigators need no worktree: they read the main checkout and write only under `handoff/mm/` (ignored by git).

## The 482 rows

Sorted in the planning session with the predicates of Task 1 (the counts are Task 1's, at `e53f16a`; tags: `st-1` 51, `air` 41, `timers` 298).

| Unit | Bucket (Task 1 name) | Rows | Pattern | Exemplars, computed against measured (st/act/rec/hit/blk) | Lane |
|---|---|---:|---|---|---|
| R1 | `adv-normal` | 38 | Only hit or block advantage differs on a normal or command normal, no `chain` note | Ryu `cmd_6_hp` hit -9 / +1, blk -14 / -6. Zangief `norm_5hk` blk -22 / -18. Morrigan `norm_2lp` +4,+3 / +6,+5. Tron Bonne `norm_5hk` blk -24 / +7 | model |
| R2 | `adv-proj`, `adv-special` | 29 + 8 | Only advantage differs on a projectile or a special | Ryu `sp_hadou:LP` hit -17 / -10, blk -24 / -17. B.B. Hood `sp_missile:HP` blk -10 / +21. Spider-Man `sp_webball:HP` hit -26 / +30 | model |
| R3 | `proj-spawn`, `proj-special` | 10 + 50 | A special's shot leaves at another tick, or the fighter recovers at another | Guile `sp_sonic:LP` 6/-/28 against 12/1/22. Morrigan `sp_soul:LP` rec 90 / 35 | model |
| R4 | `proj-hyper` | 52 | A beam or shot hyper: recovery far off, startup a few ticks off | Ryu `sp_shinkuu` 28/-/34/KD/-17 against 27/1/111/KD/-16. Morrigan `sp_shower` rec 143 / 128, blk -126 / -40 | model |
| R5 | `open-hyper` | 35 | A hyper whose computed side has no recovery: the animation ends while it is still active | Ryu `sp_shinkuu_tatsu` 26/12/- against 29/108/11 | model |
| R6 | `open-special` | 83 | The same on specials, command normals and jump normals; 21 are in the air | Strider `sp_kabe>wall_slide_kick` act 8 / 20, rec - / 14. Zangief `cmd_j_2lp` 15/7/- against 15/9/45. Doom `norm_jhk` act 16 / 5, rec - / 28 | model |
| R7 | `recovery` | 55 | Only recovery (and block advantage with it) differs | Ryu `sp_shouryu:LP` rec 23 / 38. Ryu `sp_jtatsu:LK` rec 9 / 31. Ryu `cmd_6_hk` rec 4 / 14. Marrow `norm_5hp` rec 16 / 32 | model |
| R8 | `mixed` | 48 | Startup and recovery, sometimes active | Ryu `sp_tatsu:LK` 13/3/9 against 12/3/25. Son Son `sp_seiten:HP` 8/24/20 against 5/28/25. Hulk `sp_quake` 18/4/80 against 7/14(5)/80 | model |
| R9 | `startup`, and the tag `st-1` across buckets | 22, tag on 51 | Startup alone differs; in 51 rows of all buckets the measurement is exactly one tick shorter, 39 of them hypers | Guile `sp_jsmr:LK` st 10 / 9. Dan `sp_sign:LK` st 16 / 14. Hayato `cmd_6_hp` st 16 / 17 | model |
| R10 | `chain` | 28 | A normal measured as the second press of a chain | Ryu `norm_5mk` hit -15 / -5, blk -20 / -10. Son Son `norm_5mp` 7/12(4)/23 against 5/12(4)/1. Chun-Li `norm_5mk` st 6 / 9, rec 14 / 21 | harness |
| R11 | `busy` | 24 | A move without a hitbox: the time the fighter is busy | Strider `sp_warp:LP` 60 / 32 | model |

What is already known and must be checked, not assumed:
- R9: an init routine that calls `pl_char_set` and then the move routine in the same frame makes the move one tick shorter (`s_pl2e.c:1838-1839`, `s_pl1c.c:4133-4134`); `code_timing.init_step` reads it and gives `None` when it cannot. The 39 hypers suggest a second cause in how the super freeze starts.
- R4, R5, R7, R8, R11: many are code timers (Thanos's `reality_wait` sets `timer0 = 180`, `s_pl36.c:899-966`) or a follow-on state the routine picks from a table (Sakura's `hadou_init`, `s_pl22.c:1806`). 78 of the `open-*` rows and 97 of the `proj-*` rows list `code_timers` in the report. `busy_timer`, `loops` and `code_timing.bumps_on_end` exist for single moves.
- R6, R7: moves that end on landing (`pl_land_set`, `pl_jump_ret`). The user ruled on 2026-11-23 that jump landings are recorded.
- R3: 17 shots leave at tick 1 because no fighter frame has a `type` code (Chun-Li kikou, Magneto shock, War Machine cannon, Iron Man unibeam and others; the list is in section 5 of the handoff, whose character names need checking against `include/fighter.h`).
- R10: the harness counts a chain's contact in the chained normal's animation since `7374d8c`; why its advantage and recovery still differ is not established.

---

### Task 1: the triage tool, the ledger and the gate

**Who:** one `worker` (Sonnet, high) in `wt/mm-model`. Everything else waits for its landing.

**Files:**
- Create: `tools/mismatch_triage.py`, `tools/test_mismatch_triage.py`, `docs/movelists/mismatch_causes.json` (content `{}`)
- Modify: `tools/gen_movelists.py:1686-1706` (`_entry`), `tools/test_movelists.py` (one test)
- Generated by the supervisor at landing: `docs/movelists/mismatches.json`, `docs/movelists/mismatch_triage.md`

**Interfaces (produced):**
- `gen_movelists._entry` adds two keys to every entry: `"kind"` (the row's `sec`: `"NORM"`, `"CMD"`, `"SPEC"` or `"HYPER"`; throws and target combos are `"CMD"`) and `"air"` (bool: `row.recipe.get("air")` is true, or the row's input starts with `j.` or `air `).
- `mismatch_triage.real_rows(entries: list[dict]) -> list[dict]`
- `mismatch_triage.bucket_of(entry: dict) -> str`, one of `chain`, `busy`, `adv-proj`, `adv-normal`, `adv-special`, `proj-spawn`, `proj-hyper`, `proj-special`, `open-hyper`, `open-special`, `startup`, `recovery`, `mixed`
- `mismatch_triage.tags_of(entry: dict) -> set[str]`: `st-1` when the startup delta is -1, `air`, `timers` when `code_timers` is not empty
- `mismatch_triage.row_key(entry: dict) -> str`: `"0c:sp_webball:LP"`
- `mismatch_triage.gate(base: list[dict], new: list[dict], allow: set[str] = frozenset()) -> list[str]`: one line per problem, empty when clean
- `mismatch_triage.ledger(entries: list[dict], causes: dict) -> str`: Markdown
- Command line, from the repo root: `python tools/mismatch_triage.py ledger` (writes `docs/movelists/mismatch_triage.md`), `python tools/mismatch_triage.py rows BUCKET [--tag TAG]` (prints one line per row: key, computed, measured, note), `python tools/mismatch_triage.py gate --base BASE.json [--allow KEY,KEY]` (exit 1 when `gate` reports a line)

`bucket_of` tests these in order and returns at the first that holds (`cols` is the set of columns whose delta is a number; `proj` is computed `act == "-"`):
1. `"chain"` in the note and kind is `NORM` or `CMD` → `chain`
2. `"non_attack"` in the note → `busy`
3. `cols ⊆ {hit, blk}` → `adv-proj` if `proj`, `adv-normal` if kind is `NORM` or `CMD`, else `adv-special`
4. `proj`: `proj-spawn` when the `st` and `rec` deltas are numbers and `st == -rec`; else `proj-hyper` for kind `HYPER`, else `proj-special`
5. computed `rec == "-"` → `open-hyper` for kind `HYPER`, else `open-special`
6. `cols` is `{st}` or `{st}` with `hit` or `blk` → `startup`
7. `rec ∈ cols` and neither `st` nor `act` → `recovery`
8. otherwise `mixed`

`gate` reports: a key in `new` that is a real row and was not in `base`; a column with a numeric delta in `new` that had none in `base`; a numeric delta whose absolute value grew. Keys in `allow` are skipped. A row that left the report or a delta that shrank is not a problem.

- [x] **Step 1: write the failing tests** in `tools/test_mismatch_triage.py`, on hand-made entries (no disc needed):

```python
def entry(char="00", move_id="sp_x:LP", kind="SPEC", air=False, status="OK", note="", computed=None, measured=None, deltas=None, timers=()):
    return {"char": char, "move_id": move_id, "kind": kind, "air": air, "status": status, "note": note,
            "computed": computed or {"st": "7", "act": "3", "rec": "10", "hit": "+1", "blk": "-2"},
            "measured": measured or {}, "deltas": deltas or {}, "code_timers": list(timers)}

class RealRowsTests(unittest.TestCase):
    def test_only_numeric_ok_rows_outside_abyss_are_real(self):
        rows = [entry(deltas={"rec": 5}), entry(deltas={"act": None}), entry(status="SKIP", deltas={"rec": 5}),
                entry(char="19", deltas={"rec": 5}), entry(deltas={})]
        self.assertEqual(len(mt.real_rows(rows)), 1)

class BucketTests(unittest.TestCase):
    def test_each_bucket(self):
        dash = {"st": "7", "act": "-", "rec": "10", "hit": "-4", "blk": "-9"}
        open_ = {"st": "7", "act": "3", "rec": "-", "hit": "KD", "blk": "-"}
        for want, e in (
            ("chain", entry(kind="NORM", note="st_from_hit,keep_act,chain", deltas={"hit": 10, "blk": 10})),
            ("busy", entry(note="non_attack", deltas={"rec": -28})),
            ("adv-proj", entry(computed=dash, deltas={"hit": 7, "blk": 7})),
            ("adv-normal", entry(kind="CMD", deltas={"blk": 4})),
            ("adv-special", entry(deltas={"blk": 7})),
            ("proj-spawn", entry(computed=dash, deltas={"st": 6, "rec": -6})),
            ("proj-hyper", entry(kind="HYPER", computed=dash, deltas={"st": -1, "rec": 77, "blk": 1})),
            ("proj-special", entry(computed=dash, deltas={"rec": -55, "hit": 66})),
            ("open-hyper", entry(kind="HYPER", computed=open_, deltas={"st": 3, "act": 96})),
            ("open-special", entry(computed=open_, deltas={"act": 12})),
            ("startup", entry(deltas={"st": -1})),
            ("startup", entry(deltas={"st": -2, "blk": 73})),
            ("recovery", entry(deltas={"rec": 15, "blk": -15})),
            ("mixed", entry(deltas={"st": -1, "rec": 16, "blk": -16})),
        ):
            self.assertEqual(mt.bucket_of(e), want)

    def test_tags(self):
        self.assertEqual(mt.tags_of(entry(air=True, deltas={"st": -1}, timers=["f:1 timer0 {}"])), {"st-1", "air", "timers"})

class GateTests(unittest.TestCase):
    def test_gate_is_clean_when_rows_leave_or_shrink(self):
        base = [entry(deltas={"rec": 15}), entry(move_id="sp_y:LP", deltas={"st": 2})]
        self.assertEqual(mt.gate(base, [entry(deltas={"rec": 3})]), [])
    def test_gate_reports_a_row_that_entered(self):
        self.assertEqual(len(mt.gate([], [entry(deltas={"rec": 1})])), 1)
    def test_gate_reports_a_new_column(self):
        self.assertEqual(len(mt.gate([entry(deltas={"rec": 5})], [entry(deltas={"rec": 5, "st": 1})])), 1)
    def test_gate_reports_a_number_further_away(self):
        self.assertEqual(len(mt.gate([entry(deltas={"rec": 5})], [entry(deltas={"rec": -6})])), 1)
    def test_gate_skips_allowed_keys_and_rows_that_are_not_real(self):
        self.assertEqual(mt.gate([], [entry(deltas={"rec": 1})], allow={"00:sp_x:LP"}), [])
        self.assertEqual(mt.gate([], [entry(deltas={"act": None})]), [])

class LedgerTests(unittest.TestCase):
    def test_ledger_counts_explained_rows(self):
        text = mt.ledger([entry(deltas={"rec": 15}), entry(move_id="sp_y:LP", deltas={"rec": 9})],
                         {"00:sp_x:LP": {"cause": "timer", "source": "s_pl00.c:1"}})
        self.assertIn("| recovery | 2 | 1 | 1 |", text)  # bucket, rows, explained, open
```

  And in `tools/test_movelists.py`, in the class that covers `merge_measured`: every entry of a merged page has `kind` in `{"NORM", "CMD", "SPEC", "HYPER"}` and a bool `air`.
- [x] **Step 2: run them and see them fail.** From `tools/`: `python -m unittest test_mismatch_triage` (expected: import error).
- [x] **Step 3: implement** `mismatch_triage.py` to the interfaces above and the two keys in `_entry`. The ledger's table has the columns `Bucket | Rows | Explained | Open`, then per bucket the rows with key, deltas, tags, and the cause when one is recorded. Read `mismatch_causes.json` as `{key: {"cause": str, "source": "file:line", "kind": "situational" | "residual"}}` and refuse an entry without `source`.
- [x] **Step 4: run** `python -m unittest test_mismatch_triage` (expected: OK) and the one new test of `test_movelists`.
- [x] **Step 5: regenerate and report.** `MVC2_SKIP_HOP_TRACE=1 python tools/gen_movelists.py`, then `python tools/mismatch_triage.py ledger`. The report says: the count of real rows (expected 482), the count per bucket, the tag counts, and that `mismatches.md` did not change.
- [x] **Step 6 (supervisor): land.** Commit 1: the tool, tests and `_entry` (`fix`). Commit 2: `mismatches.json`, `mismatch_triage.md`, `mismatch_causes.json` (`fix`). Copy `mismatches.json` of this commit to the scratchpad as `base-0.json`: it is the first gate base. Put the exact bucket counts in the table above.

Landed 2026-11-24: `1e140cf` (tool, tests, `_entry`) and `e53f16a` (report, ledger, causes file). 482 real rows. The gate also reports a column that lost its number (supervisor's addition, `test_gate_reports_a_column_that_went_blank`), so a blanked column cannot pass as a fix.

### Task 2: the catalog gives a ground-or-air move both animations

**Who:** one `worker` (Sonnet, high) in `wt/mm-catalog`, in parallel with Task 3. Starts after Task 1 lands.

**Files:**
- Modify: `tools/move_editor/move_catalog.py` (`StateInfo`, `MoveEntry.states_for` at `:126`, `_dfs_collect` at `:621`, `_derive_move` at `:815`), `tools/gen_movelists.py` (`build_moves.one` at about `:1088`, the two `m.states_for(vkey)` calls)
- Test: `tools/move_editor/test_catalog_forms.py` (a new class `GroundOrAirStatesTests`), `tools/test_movelists.py`

**The defect:** `webball_init` (`src/s_pl0c.c:1493-1521`) sets `no = 7` when `pl_w->pl_stance != STANCE_AIR` and `no = 9` otherwise, then calls `pl_char_set( pl_w, Char_Special, pl_w->atck_level + no )`. The catalog keeps only the last value: the move has `(21,9)` LP and `(21,10)` HP, and `(21,7)`, `(21,8)` are in no move.

**Interfaces (produced):**
- `StateInfo.stance: str = ""`: `"ground"`, `"air"` or `""` (the routine does not choose by stance)
- `MoveEntry.states_for(vkey: str, air: Optional[bool] = None) -> List[StateInfo]`: `None` keeps today's result plus the states of both stances; `False` drops states with `stance == "air"`; `True` drops `stance == "ground"`
- `build_moves` passes `air=air` (the row's command starts with `"air "`)

- [x] **Step 1: write the failing tests.**
  - Catalog: for Spider-Man (`0x0C`) `sp_webball`, `[(s.group, s.anim, s.stance) for s in m.states_for("LP", air=False) if not s.effect] == [(21, 7, "ground")]`; with `air=True` it is `[(21, 9, "air")]`; for `"HP"` the animations are 8 and 10; the effect states are the same three as before in both.
  - Movelist (`need_disc`): the generated row `0c sp_webball:LP` computes `st 14, rec 31, blk -14`; `sp_webball:HP` stays `st 29, rec 37, blk -20`.
  - A synthetic routine through the catalog's own helper for test sources: a variable assigned in the two branches of `if( pl_w->pl_stance != STANCE_AIR )` gives two states with the stances; the same shape on another condition (`if( pl_w->timer0 )`) gives what the catalog gives today (pin today's result, do not change it).
- [x] **Step 2: run them and see them fail** (the first assertion gives `[(21, 9, "")]`).
- [x] **Step 3: implement.** The stance comes only from a branch whose condition is `pl_w->pl_stance == STANCE_AIR` or `!= STANCE_AIR` (either operand order); any other condition keeps today's behaviour.
- [x] **Step 4: run** `python -m unittest move_editor.test_catalog_forms` and the new test of `test_movelists`.
- [x] **Step 5: regenerate and gate.** `MVC2_SKIP_HOP_TRACE=1 python tools/gen_movelists.py`, `python tools/mismatch_triage.py gate --base <base>`. Report: every move whose states changed (all 56 playable characters; a script that prints `states_for` before and after), every report row that changed, and which of them agree now.
- [x] **Step 6 (supervisor): land** code and tests, then the report and the ledger. If a page (`docs/movelists/char_*.txt`, `ports/port/dist/movelists/*.ml`) changes, it goes in the report commit and the worker's report must have said why.

Landed 2026-11-24: `36ca704` (catalog, generator, tests) and `3f59faf` (pages, report, ledger, causes). 44 moves (82 versions) gained a stance; no state was lost with `air=None`. `0c:sp_webball:LP` computes st 14, rec 31, blk -14. The gate had 13 lines on 12 rows: each row had agreed, or come near, because the air start's animation was summed into the ground row. They carry `residual` entries in `mismatch_causes.json` that name the entry which owns the rest. The brief's "same three effect states in both stances" was wrong: each stance spawns its own ball (23:2 on the ground, 23:4 in the air), and the test asserts what the code does. Follow-ups are entry 4.5a.

### Task 3: find each bucket's rule (eleven investigators, in parallel)

**Who:** one read-only `worker` (Sonnet, high) per unit R1 to R11 of the table above, all started together after Task 1 lands. They read the main checkout and write one file each: `handoff/mm/finding-R<n>.md`. They do not edit the repository, do not build, and do not start the game. R10 may read `ports/port/training/training_measure.c` and `tools/movelist_measured.txt`; the others read `src/`, `include/`, `data/`, `tools/`.

**Each brief holds:** this plan's Global constraints, the unit's row of the table and the "already known" lines that name it, `docs/HOW_THE_GAME_WORKS.md` as required reading, and the command that lists the unit's rows (`python tools/mismatch_triage.py rows BUCKET`).

**The finding file has exactly these parts:**
1. **Causes.** The unit's rows split by cause. For each cause: the rule in one paragraph, the lines of the game's code that show it (`file:line`, with the lines quoted), and the keys of the rows it explains.
2. **Proof by hand.** For at least three rows per cause, and both versions (LP and HP, or LK and HK) of one of them: the animation rows and the code values added up to the measured number, shown as arithmetic. A cause that does not reproduce the measurement to the tick is marked "not proven" and is not handed to a worker.
3. **Where the model differs.** The function of `frame_data.py`, `gen_movelists.py` or `code_timing.py` that computes the wrong number, and what it assumes.
4. **Proposed mechanism.** A general rule read from the code, or an override, per the Global constraints; the function to add or change with its signature; what it returns when the code cannot be read.
5. **Rows expected to agree, rows expected to move without agreeing, rows not explained.**
6. **Not verified.**

- [] R1 `adv-normal`
- [] R2 `adv-proj`, `adv-special`
- [] R3 `proj-spawn`, `proj-special`
- [] R4 `proj-hyper`
- [] R5 `open-hyper`
- [] R6 `open-special`
- [] R7 `recovery`
- [] R8 `mixed`
- [] R9 `startup` and every row with the tag `st-1` (`python tools/mismatch_triage.py rows startup`, and `rows <bucket> --tag st-1` for the others)
- [] R10 `chain`
- [] R11 `busy`
- [] **Supervisor, per finding:** read it against the code it cites (open at least the lines of two causes), reject a cause without arithmetic, merge causes that two units both found (timers, landing and the init step are likely to appear in several), and write one Task 4 entry per accepted cause into this file: its rows, its mechanism with the signature, its exemplars. Order the entries by rows explained. A cause shared by fewer than three rows becomes an override entry.

### Task 4: implement one accepted cause (repeated; the list grows from Task 3)

**Who:** one `worker` (Sonnet, high) at a time per lane. The model lane (`wt/mm-model`) takes causes one after the other, largest first; a catalog cause goes to `wt/mm-catalog` and a harness cause to Task 5, in parallel with the model lane. Before each start the supervisor moves the worktree to the branch head.

**Files:** as the cause's entry says, within its lane's files (File structure).

**Interfaces:** the entry's signature, copied from the finding. The R9 cause (`st-1`) is taken first in the model lane, because it moves rows of four other buckets.

- [] **Step 1: write the failing tests.** (a) Real rows (`need_disc`): the entry's three exemplar rows, both versions of one of them, compute the measured numbers in the columns the cause explains. (b) The reader on a synthetic routine: the shape the code shows gives the value; a shape it does not understand gives `None`. (c) With the reader giving `None` (patch it), the exemplar row computes exactly what it computes at the base commit.
- [] **Step 2: run them and see (a) and (b) fail** for the reason the finding names.
- [] **Step 3: implement** the mechanism to the entry's signature.
- [] **Step 4: run** the new tests and the one test module that holds them.
- [] **Step 5: regenerate and gate.** `MVC2_SKIP_HOP_TRACE=1 python tools/gen_movelists.py`, `python tools/gen_movelists.py --check`, `python tools/mismatch_triage.py gate --base <base>`, `python tools/mismatch_triage.py ledger`. Report: rows that agree now, rows that moved nearer, every gate line with its explanation, and the rows the finding expected to agree that did not.
- [] **Step 6 (supervisor): review and land.** Read the diff. Each gate line is either a defect (back to the worker) or an expected row: an expected row needs a cause entry in `mismatch_causes.json` with its `source`. Land code and tests, then the report, the ledger and the causes file. The new `mismatches.json` becomes the next gate base. Mark the entry `[x]` with the commit and the row counts before and after.
- [] **After the last entry of a wave (supervisor):** the four quick modules once, from `tools/` on the branch head: `MVC2_SKIP_HOP_TRACE=1 python -m unittest test_movelists move_editor.test_code_timing move_editor.test_frame_data move_editor.test_editor`.

Entries (filled by Task 3's last step):

The findings are in `handoff/mm/finding-R<n>.md` (ignored by git). An entry names the finding parts that hold its rule, citations, arithmetic and signature; the worker reads those parts and no other cause.

Lanes (supervisor's ruling, 2026-11-24): the model lane is split in two that own different functions, so two writers work at once. The **timing** lane (`wt/mm-model`) owns startup, active and recovery (`compute_move_timing`, the timing half of `fill_timing`, the routine readers). The **advantage** lane (`wt/mm-adv`) owns `compute_advantage`, the hit row and the advantage half of `fill_timing`. The supervisor merges each landing as a patch on the branch head and regenerates the report.

- [/] 4.1 (timing) **The call that starts the super freeze is not counted.** Finding R9, Cause A (parts 1, 2, 4 and "Rows outside this unit"), confirmed by R8 on Dan `sp_rekka`. 39 rows carry it; 12 are expected to agree (`07:sp_charge`, `07:sp_weapon_x`, `0c:sp_crawler`, `10:sp_lunch`, `1b:sp_senretsu`, `20:sp_dancing`, `21:sp_blitz`, `22:sp_haru`, `24:sp_smasher`, `26:sp_crusher`, `31:sp_metamor`, `39:sp_weapon_x`, some only after their other columns are fixed), 27 get the right startup and keep another column. Mechanism: `code_timing.flash_call(funcs, state_funcs) -> Optional[FlashCall]` (`trigger` is `type`, `end_same` or `end_next`); startup and total lose one tick when the flash tick is strictly before the first active tick or the spawn tick and the trigger is `type` or `end_same`. `None` when no routine flashes, the flash branch sets `stop_move_flag`, two flashes differ, the shape is unknown, or a call between the flash and the first hitbox does something the reader does not model (a stage without `pl_char_move`, a write to `cg_ctr`). Exemplars: Ryu `00:sp_shinkuu:*` (st 28 to 27), Morrigan `03:sp_illusion:*`, Jill `11:sp_hstars:*` (st 18 to 17). Must not move: `11:sp_rocket`, `14:sp_pow`, `17:sp_timeflip`, `3a:sp_king`, `03:sp_shower`, `0a:sp_sugah`, `0b:sp_hstars`, `0b:sp_justice`, `0b:sp_hcharge`, `08:sp_maelstrom`, `15:sp_taiyou`, and the five untraced ones (`1f:sp_apple`, `20:sp_help`, `2c:sp_shock`, `36:sp_reality`, `36:sp_soul`): each stays by what the reader reads in its code, never by a list of names. Expected gate lines: the hypers whose measured startup is already longer than computed (about 30, listed in the finding) move one tick further; each gets a `residual` entry in `mismatch_causes.json` with the source of this rule and the unit that owns its other cause.
- [/] 4.2 (advantage) **A normal's routine re-arms the attack on an animation mark.** Findings R10, Cause A (parts 1, 2, 4) and R1, Causes A, B, E and F. 12 chain rows and 13 `adv-normal` rows are expected to agree, plus `0e:norm_5hk` and `34:norm_2hk`. Mechanism: `code_timing.normal_rearm(char_id, nml_group, nml_no) -> Optional[List[Rearm]]` and `compute_advantage(timing, hit, ref_damage, hit_tick=None, hit_row=None)`; fall back to today's computation when the reader gives `None` or `[]`, no row carries the mark, or no active row follows it. Open before it can land: R1's Cause B (the later hits of a multi-hit normal do not connect in the measurement, mostly on block; applied alone the rule moves six numbers away, Felicia `20:norm_5hp` blk among them). The worker proves from the code why they miss (the pushback against the later box's reach at the harness's gap) or reports it as not proven; a proven distance cause makes those numbers `situational` entries.
- [] 4.3 (timing) **The move's routines run on after the attacking animation** (tail stages, code timers, loops cut by a timer, double steps, landings). Findings R5 (A, B), R6 (1, 2), R7 (A to D), R8 (1, 3), R9 (B, C, D), R3 (B, D, E) and R11. One mechanism for all of them: `routine_run(funcs, tables, consts, data, entry, level, limit=600) -> Optional[RoutineRun]` (finding R7, part 4, lines 197 to 237), a pass-by-pass run of one version's routines against its animation rows, in a new module `tools/move_editor/routine_run.py` that builds on `code_timing`'s parse. `RoutineRun` holds `total` (the tick before `pl_stand_ret` or `pl_jump_ret`), `states` (each `pl_char_set` with its tick) and `box_ticks` (the box row shown on each tick). It gives `None` when a pass reads a button, `hit_flag`, `cpu_flag`, `Rnd()`, another work's field, a team setting or a call it does not model, or when it passes `limit` ticks; with `None` the row keeps today's numbers. `compute_move_timing` takes startup, active and recovery from the run when it gives a value. It starts after 4.1 lands, in the same lane, and reads the flash call as 4.1 does (the freeze itself stays with `super_freeze_ticks`). It lands in stages, each behind the gate:
  - [] 4.3a **the run on integers**: stage dispatch (`routine_2`, `routine_3`), a stage that steps the animation in the call that set it (R8 cause 3, R9 C), a code timer that ends or holds a state (R9 B, R7 B, R5 cause 2, R6 cause 1, R3 B, R11), tail stages and follow-on animations set at the end of a state (R5 cause 1, R7 C, R8 cause 1), and a sequence without `END_OF_DATA` that runs on into the next (R7 part 3).
  - [] 4.3b **float32 positions and speeds**: landings and exits on the sign of a speed (R7 A and D, R6 cause 1 ground arcs and cause 2, R9 D, R5's dive, R11), rounded as the port rounds. A number that depends on the height the harness jumps to is a `situational` cause entry, not a rule.
  - [] 4.3c **the effect run** (finding R4, part 4, pieces 6 and 7, lines 358 to 366): a spawned shot's routine runs in the same calls, gives the first tick it shows an attack box (`shot_box_tick`) and sets the flags the fighter waits for (`ready_flag`, `shot_on`). It gives `None` on `Rnd()`, `hit_flag`, `target_w` or a call it does not model. R4 Causes B and D, and the route for `13:sp_paretonnre`, `1b:sp_kikoushou`, `26:sp_explosion`, `2b:sp_hbirdie`.
  - R4 found that every hyper calls `pl_hyper_start`, so the run of 4.3a models the flash from the start (R4 part 4, pieces 1 to 5 and 8, lines 345 to 370): the flash tick and, where `stop_move_flag` is set at the call, the freeze ticks go into `RoutineRun.uncounted`; `cg_ctr += N` and `pl_w->type` used as a counter are integers of the run; a button read is false when the job holds no button after the press; `team_type == 6` is read as false only if the worker shows from the harness's setup what the measured fighter holds, else `None`. Startup is the first box or spawn tick less the uncounted ticks before it, and recovery is `total` less the uncounted ticks less the startup. `RoutineRun` gains `uncounted` and `spawns`.
  - Ruling on R4's piece 9: for a shot hyper `compute_advantage` keeps today's `(total, hit_tick)` basis until the effect run gives the shot's last hit tick. A longer total with the first hit tick would move `blk` away from the measurement in rows that agree today.
  - Open after R4, not to be forced: `1f:sp_hunting` (trace 195, measured 194), `34:sp_plasma` (141 against 143), `09:sp_arctic` startup (the emitter reads `Rnd()`), and R4's 27 unexplained rows.
  - The overrides `loops` and `busy_timer` stay. The worker lists in its report each override the run reproduces and each it contradicts, with the code lines; removing one is a later decision. No new override key (`active_until`, `timer_exit`, `handover_steps` as proposed in R5, R6 and R9 are shapes the run reads from the code).
  - Small defects the findings met on the way go in with 4.3a as their own hunks and tests: `fill_timing`'s clamp (R3), `build_followups` and `build_command_normals` not passing `busy_timer` (R11), the wrong notes in `move_overrides/char_05.json` (R11).
  - Tests: one real exemplar per cause of each finding (`need_disc`); synthetic routines for each `None` condition; with the run patched to `None`, the exemplars compute what they compute at the base.
- [] 4.4 (advantage) **A shot's hit stop and first tick.** Finding R2, Causes A, B and C: `code_timing.shot_owner_stop`, `code_timing.shot_register_lag`, `compute_advantage(..., shot: ShotHit)`. `2e:sp_destroyer` and `2e:sp_ccannon:HK` must be explained from their code before it lands.
- [/] 4.5a (catalog) **What the stance split left open.** (1) Finding R3, Cause A: a row sums the ground, air and level animations where the init plays one; after Task 2, find which of its 11 rows still sum animations the start does not play (level-indexed animations, `28:sp_card`, `14:sp_shienbu`) and fix the rule. (2) The hit row does not follow the stance or the routine's own table: `0c:sp_webball` and Sakura `22:sp_jhadou` (rows 78/80 from `jhadou_atck_tbl`, `s_pl22.c:1858,1869-1870`). (3) Assists take the states of both stances (`gen_movelists.py`, the assist rows; Spider-Man's Web Swing assist went from invulnerable 1-10F to 1-14F): read which stance the assist routine starts the move in and pass it. (4) The move editor's callers of `states_for` (`app.py`, `editor_data.py`) get both stances: its timing total sums both and its primary state can change; give each caller the stance its row has.
- [] 4.5b (catalog) **Rows the catalog builds wrong.** R3 C (a shot's attacking animation missing from the states: Sakura 23:6/23:8, Spiral 23:1 then 23:3), R8 cause 2 (a command input no check routine reads becomes a row: Psylocke `sp_chouhatsu`, Dan `sp_jburaiken`, Bone Wolverine `sp_slash`), R9 E (Gambit `sp_slash:LP` takes the other branch's state), Strider Formation C as LK and HK rows (R3 H), `2f:cmd_214_pp` built as the hyper (R11).
- [] further entries when R4 and R11 are in

### Task 5: the harness lane (R10 and any cause that turns out to be the measurement)

**Who:** one `worker` (Sonnet, high) in `wt/mm-harness`, in parallel with the model lane. Starts when finding R10 is accepted.

**Files:**
- Modify: `ports/port/training/training_measure.c`, `tools/movelist_measured.txt`; `tools/movelist_measure_jobs.txt` only through the generator
- Test: the port's own check where the rule can be checked without a fight (`--training-check`), else the measured rows themselves

- [x] **Step 1: set up the worktree's game.** Copy `ports/build-dist/disc` (632 MB) to `wt/mm-harness/ports/build-dist/disc`. Configure and build `wt/mm-harness/ports/build` as `CLAUDE.md` says (absolute `CMAKE_PREFIX_PATH` to the main checkout's `ports/build-deps/SDL3-3.4.2/i686-w64-mingw32`), install into `wt/mm-harness/ports/build-dist`.
- [x] **Step 2: measure the affected characters on the unchanged build** (`python tools/measure_movelists.py --chars <ids> --no-gen`) and confirm the output is byte for byte the stored rows of those characters. If it is not, stop and report: the stored file and the build disagree before any change.
- [x] **Step 3: change the harness** as the finding says. A new rule writes a note token of its own on the rows it changes, like `keep_act` and `chain` do.
- [x] **Step 4: measure the same characters again, compare.** Only the rows the finding names may change; list every changed line, old and new. Merge them into `tools/movelist_measured.txt` (the tool merges row by row); every other line of the file is byte for byte the same (`git diff --stat` shows the changed line count equal to the listed rows).
- [x] **Step 5: regenerate and gate** as in Task 4, step 5.
- [x] **Step 6 (supervisor): land** the harness code (`minor`), then the measured rows (`fix`), then the report and ledger (`fix`). Then build and install in the main checkout (`cmake --build ports/build`, `cmake --install ports/build --prefix ports/build-dist`), so `build-dist` holds the harness that made the stored rows.

Landed on 2026-11-24 as `992afc0` (v0.6.23.7.0, harness code), `5a20524` (v0.6.23.7.1, measured rows) and `5c5d6f9` (v0.6.23.7.2, report): 711 report rows, 475 real. Reviewed by Gemini 4 Neon (XHigh) before landing (`handoff/mm/report-review-5.md`); its two findings were fixed. `1b:norm_jmk` has no numbers now (the harness's starting gap does not let Chun-Li's j.MK reach) and is open for the harness lane, with `22:sp_shungoku`, `02:sp_crossfire`, `3a:sp_bull:HK`, the contact-cut act rows of R6, and the two new Psy-Blast rows of 4.5a. Gate base after this landing: `base-2.json`.

### Task 6: close

**Who:** the supervisor.

- [x] Every real row left in the report has an entry in `docs/movelists/mismatch_causes.json`, or the ledger lists it as open with the unit that could not explain it. The ledger's `Open` column is the number the user gets.
- [x] The roadmap (`docs/Ultimate Marvel vs Super Capcom 2.md`, the two lines that say "719") says the new count and what the remaining rows are. `docs/HOW_THE_GAME_WORKS.md` gains the rules that were found, each with its source lines, where they describe the game and not the tool.
- [x] Ask the user, then run once: the 22 Python modules in a clean worktree at the last commit, and the 15 port checks on the installed `mvc2dc.exe`.
- [x] Remove `wt/mm-model`, `wt/mm-catalog`, `wt/mm-harness` after comparing their files with the commits (`git worktree remove --force`). Update the handoff and the memory note `v06-work-queue.md`.
- [-] `main` moves only if the user asks. Not asked: `main` is not moved.

Closed on 2026-11-25 at `c2e9394` (`v0.6.23.21.8`): 624 rows, 374 real, 287 with a cause, 87 open. The user was away and had said to finish without asking, so the two long runs were not asked for. The record is the top section of `docs/superpowers/specs/2026-11-24-movelist-mismatch-fixes-handoff.md`.

## Notes for the supervisor

- Before the eleven investigators start, check the usage windows (`get_usage`); at 75% of the 5-hour window or 80% of the week, follow the fallback ladder in `J:/Users/Dudu/.agents/model-tiers.md`.
- Agents run in the background and report when they finish. Do not poll them.
- A worker starts in the main checkout's folder: its brief gives the worktree's absolute path and says that every command starts with `cd` to it.
- A finding that contradicts another one is settled by the code, not by the row count: open the cited lines.
