# Gas Town team for v0.6 and v0.6.50: walkthrough

Written 2026-11-27 against the town installed that day (gt 1.2.1, its pinned bd 1.0.4, psmux, Dolt). Steps marked **(untested)** are read from Gas Town's docs and help but were never run on this machine.

## The team

| Gas Town slot | Name | Model | Job |
|---|---|---|---|
| Mayor | (the Mayor) | Fable 5.2, `claude-fable-5-2` | Orchestrator and supervisor. It files and slings beads, briefs the crew, applies their work, and alone commits, bumps `VERSION` and tags. |
| crew | Axle | Opus 5.5, `claude-opus-5-5` | Complex coding |
| crew | Plug | Opus 5.5 | Complex coding |
| crew | Nozzle | Sonnet 5.5, `claude-sonnet-5-5` | Simpler coding, docs, roadmap ticks |
| crew | Scout | Haiku 5.5, `claude-haiku-5-5` | Searching and reading. It never edits. |
| crew | Neon | agy, `Orchestrator (Neon)` | Reviewer: one bounded pass per delivery |

Why crew and not polecats: polecats are throwaway workers that commit on their own branches, and the Refinery merges their work. Crew are persistent named clones the Mayor keeps reusing. That fits this repo's rule that workers never commit, and the fixed roster above.

Gas Town also runs agents of its own: the Deacon, Boot, and a Witness and a Refinery per rig. They patrol on a timer and use your Claude quota too. Step 2 puts them on Haiku.

## 0. Before you start

- **Usage.** Every Claude slot above runs on your account. On 2026-11-27 the Mayor's pane showed "98% of your weekly limit, resets Dec 2". Start after the reset, and start the team in stages (step 5).
- **Use the town's bd only.** Inside `~\gt`, use only the bd 1.0.4 that the gt launcher puts first on PATH. Your own `bd` (1.3.4, the `~\.local\bin\bd.cmd` shim) migrates the schema, and gt 1.2.1 then fails with `table "d" does not have column "depends_on_id"`. In your own shell, use this function:
  ```powershell
  function gtbd { & "$env:LOCALAPPDATAProgramsgtdd.exe" @args }
  ```
- **What is already set up:**
  - `~\.psmux.conf` makes psmux panes run pwsh. Gas Town's startup scripts are PowerShell, and your `SHELL` is Git bash.
  - `J:/Users/Dudu/gt`, `gt/mayor` and `gt/deacon` are trusted in `~\.claude.json`.
  - Defender excludes the two launcher files.
- **Known faults:**
  - The Deacon did not start (cause not found).
  - `gt up` reports the daemon as failed even when it comes up a few seconds later. Check with `gt status` before you believe `gt up`.
  - The daemon log shows `KRC prune error ... Access is denied` on Windows (harmless so far).

## 1. Agent aliases
The provider is inferred from the binary name, so a `claude ...` command keeps the Claude preset's hooks, resume and process detection.

```powershell
cd ~gt
gt config agent set claude-fable  "claude --dangerously-skip-permissions --model claude-fable-5-2"
gt config agent set claude-opus   "claude --dangerously-skip-permissions --model claude-opus-5-5"
gt config agent set claude-sonnet "claude --dangerously-skip-permissions --model claude-sonnet-5-5"
gt config agent set claude-haiku  "claude --dangerously-skip-permissions --model claude-haiku-5-5"
gt config agent set claude-scout  "claude --dangerously-skip-permissions --model claude-haiku-5-5 --disallowedTools Edit,Write,NotebookEdit"
gt config agent list
```

`claude-scout` cannot use the edit tools. It can still write through the shell, so its brief must also say "read only".

**Neon (agy)** is not a built-in preset, so it gets a preset file, `~\gt\settings\agents.json` **(untested)**:

```json
{
  "version": 1,
  "agents": {
    "agy-neon": {
      "name": "agy-neon",
      "command": "J:\Users\Dudu\AppData\Local\agy\bin\agy.exe",
      "args": ["--model", "Orchestrator (Neon)", "--dangerously-skip-permissions", "-i"],
      "process_names": ["agy.exe", "agy"],
      "prompt_mode": "arg",
      "ready_delay_ms": 10000,
      "instructions_file": "AGENTS.md"
    }
  }
}
```

Notes on this preset:
- `-i` comes last on purpose. Gas Town appends the start prompt as the last argument, and agy only takes an interactive first prompt through `-i` / `--prompt-interactive`.
- Orchestrator models reject `--effort`, so it is left out.
- agy has no Gas Town hooks, so Neon never gets `gt prime` on its own. Its brief (step 6) tells it to run `gt prime` first.

## 2. Which role runs which agent

After step 1, open `~\gt\settings\config.json`. `gt config agent set` writes there, so add these keys next to what is there; do not replace the file:

```json
"default_agent": "claude-opus",
"role_agents": {
  "mayor": "claude-fable",
  "deacon": "claude-haiku",
  "witness": "claude-haiku",
  "refinery": "claude-haiku",
  "crew": "claude-opus",
  "polecat": "claude-opus"
}
```

Resolution order: the rig's `role_agents`, then the town's `role_agents`, then the rig's `agent`, then `default_agent`. `crew` defaults to Opus. Nozzle, Scout and Neon get their agent with `--agent` when started (step 5).

## 3. The rig

The repo is not ready for `gt rig add <github url>` as it is:
- `feat/v0.6-training-mode` is not on origin (origin has only `main` and three older branches).
- `AGENTS.md` is not tracked, so no clone would have the repo's rules.
- The game data is gitignored.

Recommended: a local bare mirror. Nothing gets published, and you pull the Mayor's commits from it.

```powershell
$repo = 'J:UsersDuduDocumentsProgramasXMvSF2mvc2-naomi-dc'
git clone --bare $repo J:UsersDudugt-mirrormvc2-naomi-dc.git
git -C $repo remote add gtmirror J:/Users/Dudu/gt-mirror/mvc2-naomi-dc.git

cd ~gt
gt rig add mvc2 J:/Users/Dudu/gt-mirror/mvc2-naomi-dc.git --branch feat/v0.6-training-mode --prefix mv --local-repo $repo
gt doctor
```

The `gt rig add` line is **(untested)**: it is unverified that it accepts a local path as the URL. If it refuses, push the branch to GitHub first (your call) and use `https://github.com/HASJ/mvc2-naomi-dc.git`. Uncommitted edits in your working repo (today, the two roadmap docs) do not reach the rig. Commit them first, or let the Mayor redo them.

**Rules for every agent in the rig.**
- Claude Code reads `CLAUDE.md` from every parent folder.
- Gas Town owns the `CLAUDE.md` files it writes, but not the rig root.
- Create `~\gt\mvc2\CLAUDE.md`:

```markdown
@J:/Users/Dudu/Documents/Programas/XMvSF2/mvc2-naomi-dc/AGENTS.md

- Project rules: the bullets of J:/Users/Dudu/Documents/Programas/XMvSF2/CLAUDE.md apply here, with this clone in place of mvc2-naomi-dc/.
- Workers (every crew member) never commit, stage, tag, push or move branches. They leave their changes in the working tree and report to the Mayor.
- Only the Mayor commits, in mvc2/mayor/rig: tools/c/build/mod_version bump <level>, the version at the start of the subject, then mod_version tag. If the tag exists, stop and tell the human; never git tag -f.
- New tests and tools are C (gcc in C:msys64mingw32), not Python.
- Inside ~/gt use the bd that is first on PATH; never call %LOCALAPPDATA%Programsdd.exe.
```

What this file does and doesn't cover:
- The import reads your live `AGENTS.md`, so it stays current.
- The Mayor's own folder `~\gt\mayor` is outside the rig. Put the same lines in `~\gt\mayor\CLAUDE.local.md`.
- Neon (agy) does not read `CLAUDE.md`. Its brief names the file.

**Game data, per clone.** Copy, never link, `ports/build-dist/disc/PL??_DAT.BIN` (59 files, 55 MB) into each clone that builds or tests. Copy only after the crew exist (step 4). A link or junction would let a clone's cleanup delete the real disc folder.

```powershell
$src = "$repoportsuild-distdisc"
foreach ($n in 'axle','plug','nozzle') {
  $dst = Join-Path (gt crew at $n --rig mvc2 --no-tmux) 'portsuild-distdisc'
  New-Item -ItemType Directory -Force $dst | Out-Null
  Copy-Item "$srcPL??_DAT.BIN" $dst
}
```

Do the same for `~\gt\mvc2\mayor\rig`. The Mayor builds there before each commit, and it must build `tools/c` once for `mod_version` and the install's signer.

## 4. The crew

```powershell
cd ~gt
gt crew add axle plug nozzle scout neon --rig mvc2
```

Each clone checks out `feat/v0.6-training-mode`. Don't use `--branch`: workers do not commit, so they need no branch of their own.

## 5. Starting, in stages

```powershell
cd ~gt
gt up                      # Dolt, daemon, Deacon, Mayor (role_agents picks Fable for the Mayor)
gt status

gt crew at scout  --rig mvc2 --agent claude-scout  --detached
gt crew at nozzle --rig mvc2 --agent claude-sonnet --detached
gt crew at axle   --rig mvc2 --agent claude-opus   --detached
gt crew at plug   --rig mvc2 --agent claude-opus   --detached
gt crew at neon   --rig mvc2 --agent agy-neon      --detached
```

How these sessions behave:
- psmux runs every session inside its own console host, so no window opens.
- To look at one: `gt mayor attach` or `gt crew at axle`. Leave with Ctrl-B D.
- **Trust prompt:** the first start in a new folder can stop at Claude Code's "trust this folder" prompt. Attach, choose "Yes, I trust this folder", and detach.
- **(untested):** a restart by the daemon may not keep the `--agent` you gave. After any restart, check `gt status` and the pane before trusting the model.
- **Saving quota:** start only the agents the current beads need. Scout and Nozzle are cheap. The two Opus and Neon cost the most, so start them when their beads are ready.

## 6. Briefing the roles

The Mayor reads `CLAUDE.md`, but each role also needs its job in words. Send each brief once with `gt nudge`:

```powershell
gt nudge mayor "You supervise rig mvc2 for the human. Crew: axle, plug (Opus, complex work), nozzle (Sonnet, simple work, docs), scout (Haiku, read-only search and reading), neon (agy, reviewer). File and sling beads, brief workers, send each finished delivery to neon for one bounded review pass, apply the accepted diff in mvc2/mayor/rig, build, commit with the version bump and tag, then push to origin (the local mirror). Ask the human before any run of minutes and before anything the roadmap marks as the user's."
gt nudge mvc2/crew/scout "Read-only. Answer search and reading beads with file:line citations in the bead's notes, then mail the Mayor. Never edit files."
gt nudge mvc2/crew/neon "First run: gt prime. For editor stage 2 work, also read the Review focus section of docs/superpowers/plans/2026-11-27-move-editor-c-widgets.md. Then read J:/Users/Dudu/Documents/Programas/XMvSF2/mvc2-naomi-dc/AGENTS.md. When the Mayor sends a delivery, review only that diff (git -C <crew clone> diff), once, rank findings with a concrete failure for each, and mail them: gt mail send mayor/ -s 'review <bead>' -m '<findings>'. Never edit, commit or run long tests."
```

## 7. The beads for the two roadmaps

File them in the rig's database, from `~\gt\mvc2` with `gtbd`, or ask the Mayor to do it. Labels say who should take each bead.

Mostly done already:
- **v0.6:** the open items are session recording (the author's own check), the air-chain and jump-startup rows, and the 80 mismatch rows that have no cause yet. The `[-]` items are deferred; don't file them.
- **v0.6.50:** the C port of the tools finished on 2026-11-26. What is left is the move editor in C and its data layer.
- Rows 302 to 313 of the roadmap still show `[]`, which is stale. That is Nozzle's first bead.

```powershell
cd ~gtmvc2
$e6  = gtbd create "v0.6: Training mode modernization and movelists" -t epic -p 1 --silent
$e65 = gtbd create "v0.6.50: The tools ported to C" -t epic -p 1 --silent

# v0.6
gtbd create "Session recording: author's check with the real renderer and audio" --parent $e6 -a human -l human -p 1
gtbd create "Air chains: probe the 47 air and 12 ground rows the harness skips" --parent $e6 -l opus -p 2
gtbd create "Jump attack startup: computed versus game (Ryu j.LK 8 vs 4, chained j.MK 10 vs 7)" --parent $e6 -l opus -p 2
# the 80 open mismatch rows: one bead per character (docs/movelists/mismatch_triage.md), first a Scout pass, then a coder
gtbd create "Mismatch rows, <character>: gather the code paths behind each open row" --parent $e6 -l scout -p 3
gtbd create "Mismatch rows, <character>: find the cause and fix or document it" --parent $e6 -l opus -p 3

# v0.6.50
$t7 = gtbd create "Move editor stage 1, Task 7 Step 3: the user's look at the shell" --parent $e65 -a human -l human -p 1 --silent
$ok = gtbd create "Approve stage 2 plan (docs/superpowers/plans/2026-11-27-move-editor-c-widgets.md)" --parent $e65 -t decision -a human -p 1 --silent
gtbd dep add $ok $t7

# Stage 2, the plan's seven tasks; writers and order from its "Order and writers"
$plan = 'docs/superpowers/plans/2026-11-27-move-editor-c-widgets.md'
function task($title, $who, [string[]]$after) {
  $id = gtbd create "Editor stage 2, $title" --parent $e65 -l $who -p 2 -d "Brief: $plan, $title. One commit per task by the Mayor: mod_version bump minor." --silent
  foreach ($a in $after) { gtbd dep add $id $a }
  $id
}
$s1  = task 'Task 1: what the bridge lacks for the widgets' 'axle' @($ok)
$s2  = task 'Task 2: tooltip' 'plug' @($s1)
$s2p = task 'Task 2 Step 4: Python side of the tooltip text comparison' 'nozzle' @($s1)
$s3  = task 'Task 3: fold_group and col_flow' 'nozzle' @($s1)
$s4  = task 'Task 4: movelist_table' 'axle' @($s1)
$s5  = task 'Task 5: move_tree_view' 'plug' @($s2)
$s5p = task 'Task 5 Step 4: Python side of the matching comparison' 'nozzle' @($s2)
$s6  = task "Task 6: key_actions and the shell's tooltips" 'axle' @($s2, $s5)
$s7a = task 'Task 7 Steps 1-2: build, run the suites once, capture the widgets' 'mayor' @($s2, $s2p, $s3, $s4, $s5, $s5p, $s6)
$s7b = gtbd create "Editor stage 2, Task 7 Step 3: the user's look at the widgets" --parent $e65 -a human -l human -p 1 --silent
gtbd dep add $s7b $s7a
$s7c = task "Task 7 Step 4: write the look's results into the spec and the plan of stage 3" 'mayor' @($s7b)

$dl = gtbd create "Editor data layer in C: editor_data, override_edit, src_patch, nml_cancels, char_props" --parent $e65 -l opus -p 3 --silent
gtbd dep add $dl $s7c
$py = gtbd create "Remove gen_movelists.py, sel_move_names.py and the Python calculator once the C editor replaces them" --parent $e65 -l sonnet -p 3 --silent
gtbd dep add $py $dl
gtbd create "Roadmap: tick the v0.6.50 rows the C port finished on 2026-11-26" --parent $e65 -l sonnet -p 2
gtbd ready
```

Check `gtbd create --help` if a flag is refused (`--silent` prints only the id). File stage 3 and the later stages once Task 7 Step 4 has written stage 3's plan. The whole sequence is in `docs/superpowers/specs/2026-11-27-move-editor-c-port-plan.md`.

Group work for the dashboard with convoys. Check `gt convoy create --help` for the exact form:

```powershell
gt convoy create "Editor stage 2" $s1 $s2 $s2p $s3 $s4 $s5 $s5p $s6 $s7a $s7b $s7c
gt convoy list
```

### Stage 2 of the editor in this team

`docs/superpowers/plans/2026-11-27-move-editor-c-widgets.md` is a **draft, not approved**. None of its beads become ready until you close the stage 1 look and the approval bead. Its names map onto this team like this:

| The plan says | Here |
|---|---|
| Spindle, the supervisor | The Mayor (Fable) |
| Axle: Tasks 1, 4, 6 | crew Axle (Opus) |
| Plug: Tasks 2, 5 | crew Plug (Opus) |
| Abacus: Task 3 | crew Nozzle (Sonnet). The roster has no fourth coder, and Task 3, `fold_group` and `col_flow` ported call for call, is the plan's simplest code task. Give it to Axle if you would rather keep Opus on it. |
| Nozzle: the Python side of the comparisons in Tasks 2 and 5 | crew Nozzle |
| Ohm, the reviewer: one read per delivery | crew Neon |
| Task 7 Step 3, the look | you (the `human` bead) |

The plan's own rules come on top of step 3's:
- A worker builds only in its own directory outside the repo. A crew clone under `~\gt` already is outside your repo; the build directory is the worker's own.
- A worker writes only its task's files.
- No worker edits `tools/c/README.md` or `.agent/knowledge.json`: README text goes in the report, and the Mayor applies it.
- Tests never show a window.
- One commit per task, with `mod_version bump minor`.

Nozzle's comparison scripts are throwaway Python that imports the Python modules and prints. They are not tests and are not kept, as in stage 1.

Neon's brief for this stage adds the plan's "Review focus" list, most likely first:
1. a widget destroyed while something is pending;
2. a handler that destroys its own widget;
3. the caller's callback changing the widget;
4. text that must reach Tk as one word;
5. empty and oversized input.

## 8. The loop

1. **Dispatch.** The Mayor runs `gtbd ready`, picks by label, and slings:
   `gt sling mv-xxx mvc2 --crew axle`, and `--crew scout` for reading beads.
2. **Work.** The worker edits its clone, builds and tests once (no repeated runs), writes its report in the bead's notes, and mails the Mayor. It never commits.
3. **Review.** The Mayor nudges Neon with the bead and the clone (`gt crew at axle --rig mvc2 --no-tmux` prints the path). Neon makes one pass and mails its findings. The Mayor sends real findings back to the worker once; equal results on the real data means accepted.
4. **Land.** In `~\gt\mvc2\mayor\rig`:
   - Apply the work: `git -C <clone> diff --binary HEAD | git apply --index`.
   - Build and install as the project rules say.
   - Bump and commit: `tools/c/build/mod_version bump <level>`, then `git commit` with `vX.Y.Z.W.V <type>: ...`.
   - Tag: `mod_version tag`. If the tag exists, stop.
   - Push: `git push origin feat/v0.6-training-mode --tags` (to the mirror).
   - Close the bead: `bd close mv-xxx`.
   - Have the worker discard its applied changes and `git pull`.
5. **You take it.** In your repo:
   `git fetch gtmirror --tags; git merge --ff-only gtmirror/feat/v0.6-training-mode`.

Beads marked `human` wait for you. `gtbd list -a human` shows them, and closing one lets its dependants become ready.

## 9. Day to day

| Want | Command |
|---|---|
| Everything at a glance | `gt status`, `gt convoy list`, `gtbd ready` |
| Talk to the Mayor | `gt mayor attach` (Ctrl-B D to leave) or `gt nudge mayor "..."` |
| Look at a worker | `gt crew at axle --rig mvc2` |
| Stop one worker | `gt crew stop axle --rig mvc2` |
| Stop everything | `gt down` |
| Health | `gt doctor`. It reports "priming" as a failure because it looks for the literal `gt prime` text in hook commands; that report is wrong (false positive). |

## 10. Open questions before the first run

- Why the Deacon does not start (`~\gt\daemon\daemon.log`). Patrol settings are in `~\gt\mayor\daemon.json` if you would rather run without it.
- Whether `gt rig add` takes the local mirror, and whether the per-crew `--agent` survives a restart.
- Whether agy starts and takes its prompt through the `agy-neon` preset.
- Whether one trust entry for `J:/Users/Dudu/gt` covers the new folders, or each folder needs its own.
