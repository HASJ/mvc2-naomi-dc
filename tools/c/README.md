# tools/c

The C11 port of the Python tools in `tools/move_editor/` (roadmap v0.6.50). Each Python module is ported file for file and is accepted when its C version writes the same output, byte for byte, for all 59 characters. It is a 32-bit MSYS2 MINGW32 build, like the PC port, and it only runs on Windows.

## Build and test

```bash
export PATH=/c/msys64/mingw32/bin:$PATH
cmake -G Ninja -S tools/c -B tools/c/build -DCMAKE_C_COMPILER=C:/msys64/mingw32/bin/gcc.exe
cmake --build tools/c/build
tools/c/build/tools_c_tests.exe            # every suite
tools/c/build/tools_c_tests.exe util       # suites whose name contains "util"
```

The build must stay free of warnings (`-Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes -Wmissing-prototypes`). Build directories named `tools/c/build*` are git-ignored.

## Layout

- `lib/*.c` form the static library `mvc2tools`. A module `foo` declares its functions in `lib/foo.h`, prefixed `foo_`.
- `cmd/*.c` are programs, one per file, named after the file stem and linked with `mvc2tools`.
- `tests/test_<name>.c` each define `void suite_<name>(void)`. `tests/runner.c` runs them as `tools_c_tests`. CMake lists the suites in `test_suites.inc` in the build directory. The tests get the repo root as `MVC2_REPO_ROOT` and write their scratch files under `<build>/test_tmp` (`MVC2_TEST_TMP`, through `test_tmp()`).
- CMake globs all three folders. After adding a file, run the configure step again.

## Modules

- `util`: the helpers that copy Python behaviour (integers, strings, files, an insertion-ordered string map, a growable string buffer and array).
- `pyre`: Python's `re` calls (compile with I/M/S, match, search, fullmatch with pos and endpos, finditer, findall, sub and subn with Python templates or a callback, split, escape) over PCRE2, linked statically. `pyre.h` lists the bridged differences and the limits. `tests/test_pyre.c` holds fixed cases taken from Python.
- `constants`: the tables and constants of `constants.py` up to `BACK_STEP_TBL`, in the Python's order, with lookups by key. `constants_compute_move_physics` is `compute_move_physics` (`MovePhysicsSummary`).
- `pl_dat`: the `PLXX_DAT.BIN` archives of `pl_dat.py` (LZ, twiddled cells, palettes and forms, sprites, nearest-neighbour scaling, PNG with stored deflate blocks, `patch_pl_dat`).
- `csrc`: the C source reader of `csrc.py` before the walker (comment stripping, functions, jump and integer tables, `c_eval` with its three outcomes, guards and blocks, the switch skips). `tests/csrc_cases.inc` holds expected values taken from the Python.
- `csrc_walk`: the walker half of `csrc.py`, `FunctionWalker` and `referenced_functions`. A walker is an object with a create, a walk and a free call, and it keeps its state between walks as the Python's does. Version sets hold at most 64 distinct versions, and the walker keeps `defs` by pointer.
- `move_catalog_src`: the first part of `move_catalog.py`: `_Src`, `_src_from_text`, `_load_src` (without its cache), `_Defs` and `_parse_defs`.
- `move_catalog`: with `move_catalog_cmd.c`, `move_catalog_walk.c` and `move_catalog_r2.c`, the first half of `move_catalog.py`, everything above `_derive_move`: the data model, `parse_forms`, the names and labels, the command readers, `_dfs_collect` and `_resolve_spawn`, the version sets and level maps, and the `routine_2` and assist readers. `lib/dump_catalog1.c/.h` and `reader_dump --section catalog1` write its sweep (`catalog1/sweep/<stem>.txt`; `MVC2_DUMP_SAMPLE=K` takes every K-th function). `_title` and `short_comment` handle ASCII text only.
- `throw_states`: `throw_states.py`, the throws a character's code starts (`extract_throw_specs`, `extract_chain_states`, `ThrowSpec`). The `eval` of its integer tables is a reader of ints, lists and the integer operators, and it stops the program on any other value.
- `mismatch_triage`: the triage of `mismatch_triage.py`, the library in `lib/mismatch_triage.c` and the program `mismatch_triage` with its commands `ledger`, `rows` and `gate`, their argparse texts and exit codes, and a `--root <dir>` option the Python lacks. It writes the Python's output byte for byte on every version of `mismatches.json` in the history and on hand-made sets.
- `mod_version`: `tools/version.py`, the mod's version `v0.A.B.C.D` in `VERSION` (read with the Python's check of the form and its `repr` in the message, show, the four bumps, `tag`). `mod_version_tag` runs git only when `ROOT/.git` exists and `git rev-parse --show-toplevel` reports ROOT itself, so git never acts on a parent repository, and git runs without `GIT_DIR`, `GIT_WORK_TREE`, `GIT_COMMON_DIR`, `GIT_INDEX_FILE` and `GIT_OBJECT_DIRECTORY` (stricter than the Python, which passes them on). git is started with `CreateProcessA` and `CREATE_NO_WINDOW`.
- `move_catalog` part 2: `move_catalog_derive.c`, `move_catalog_build.c` and `move_catalog_ovr.c` (declared at the end of `move_catalog.h`) port the second half of `move_catalog.py`, from `_derive_move` to the end: deriving a move, stances and variable counters, naming, forms, `build_catalog`, and the override files (`load_overrides`, `save_overrides`, `dump_overrides`, `apply_overrides`). `dump_catalog2.c` and `reader_dump --section catalog2` write the whole catalog of each character (`catalog2/plain|ovr/charXX.txt`).
- `filter_weights`: `ports/port/tools/gen_filter_weights.py`, which reads the weights of the ArtCNN and NNEDI3 upscalers from the shader files in `ports/port/render/` and writes `rd_gpu_weights.h`. The program is `gen_filter_weights [--verify] [--root ROOT] [--out OUT]`.
- `frame_data`: `frame_data.h` and `frame_data_load.c`, the loader half of `move_editor/frame_data.py` (`PL??_DAT.BIN` Part 5 and the source path, flat rows, `frame_duration`, `frame_is_active`). Public names start with `frame_data_`, private ones with `fd_`. `dump_fd.c` holds its text dumps, and `fd_dump --root <repo> --out <dir> [--section load|fail|fd1] [--chars 00,01,...]` writes `<out>/load/charXX.txt` or `<out>/fail/cases.txt`. `frame_data_timing.c`, `frame_data_adv.c` and `frame_data_assist.c` port the calculator half of `move_editor/frame_data.py` up to `assist_type_names` (the timing of a sequence, the move chain and invulnerability, code defense, the hit stop gain, the advantage, the properties, the assists, the timers and the move names); `compute_move_timing` and the command normals are not ported yet. `--section fd1` writes `<out>/fd1/charXX.txt`, every one of those functions on the character's own data (the format is in the comment above `dump_fd1` in `dump_fd.c`).
- `calc_core`: what every module of the frame-data calculator shares: interned names, an arena, maps and sets that keep insertion order as Python's do, and the tagged value `CalcVal`.
- `code_timing`: `move_editor/code_timing.py`. The reader (`code_timing_parse.c`: the preprocessor on build constants, the statement parser, the tree cache, parameters and local tables; `code_timing_eval.c`: `evaluate`, `_number`, `parse_defines` and the text helpers), the path runner (`code_timing_interp.c`: the states, the interpreter and the repo index behind `_repo_touches`, read under `calc_root()`) and the answers (`code_timing_answers.c`: `init_step`, `handover_by_end`, `bumps_on_end`, `effect_init_step`, `spawn_flag`). `code_timing_priv.h` holds the names the module's files share. `dump_ct.c` holds its text dumps, and `ct_dump --root DIR [--out DIR] [--section reader|answers] [--from I] [--to J] [--headers]` writes them. A caller sets `calc_root_set` before an answer, and clears the caches with `code_timing_reader_caches_clear()` before it frees the `CFunc`s.
- `sha256`: SHA-256 of a buffer, a stream and a file, equal to `hashlib`. The digest comes from the Windows CNG library (`bcrypt`), not from code of ours.
- `proc`: one hidden child process (`CreateProcessW`, `CREATE_NO_WINDOW`, standard input from `NUL`) with both outputs captured, an optional environment, directory and timeout; `list2cmdline` and the text mode of `subprocess`.
- `backup_git`: `backup_git.py`: the move editor's backups (`BackupManager`), its git helper (`GitManager`) and `rebuild_pc_port`. Every git call drops the `GIT_DIR` family from its environment, and `commit_files` commits only at the top level of the root's own repository; `backup_git.h` lists these and the other differences. `tests/backup_git_cases.inc` holds the Python's results of the comparison's 257 steps. Its tests work only on scratch roots under the temp directory. The program is `backup_tool --root DIR [--time "YYYY-mm-dd HH:MM:SS"] original|snapshot|list|restore|isrepo|status|diff|log|groups|commit|rebuild ...`.
- `state_groups`: `state_groups.py`, the rows of the editor's Action / State dropdown (`group_actions`, `ternary_links`, the name table `STATE_NAMES`) and the move tree (`_Builder`, `build_move_tree`, `MoveTree`). `build_move_tree` takes the movelist rows (`SgEditorMove`, the 8 fields `_Builder` reads), the throw specs, the throw kinds and the chains as arguments: the port of `editor_data` and `frame_data` will supply them. The sets `MoveTree.anims()` and `hit_rows()` come back sorted. `dump_groups.c` and `reader_dump --section groups` (not part of `all`) write `groups/sweep/global.txt` and `groups/sweep/charXX.txt`.
- `art_gdip`: the two PowerShell art scripts on Windows GDI+ (`gdiplus`, linked in `CMakeLists.txt`): `tools/dm0c_netplay_art.ps1` (`art_gdip_dm0c_netplay`) and `tools/sel_label_art.ps1` (`art_gdip_sel_label`). Each System.Drawing call goes to the flat GDI+ function .NET calls, with .NET's arguments; GDI+ starts as .NET 11 starts it (`GdiplusStartupInputEx`, version 2). The programs are `dm0c_netplay_art [--disc-dir DIR] [--preview FILE] [--root DIR] [--out FILE]` and `sel_label_art [--preview FILE] [--root DIR] [--out FILE] [--header FILE]`; their files are equal, byte for byte, to what the scripts write with pwsh 7.7 on .NET 11. `tests/test_art.c` compares them with the tracked files and skips without Arial or the disc files.
- `flash_call`: `move_editor/flash_call.py`. This is the routine call that starts a hyper's super freeze (`flash_call_find`, with `flash_call_why_none`). It stands on `code_timing` and `csrc`. The program `fc_dump` (`dump_fc`): `flash_call` on every function of every `src/s_pl*.c`, compared with the reference script of task FC.
- `shot_hit`: `move_editor/shot_hit.py`. `shot_hit.c` holds the shot family, `shot_owner_stop`, `shot_atck_no`, `shot_rearm` and `ShotHit`; `shot_hit_reg.c` holds `_RegInterp` (code_timing's path runner with the overrides of `CtInterpHooks`) and `shot_register_lag`; `shot_hit_priv.h` holds the names the two files share. `dump_sh.c` holds its text dumps, and `sh_dump --root DIR [--out DIR] [--from I] [--to J]` writes the sweep of every `src/shl*.c` and `src/pls*.c` file. A caller sets `calc_root_set` before an answer.
- `c_data`: the character data reader and writer of `c_data.py`. It parses `data/*.c`, `include/plXX_def.h` and `src/s_plXX.c`, compiles the four character binaries, edits boxes, and saves the `.c` files and the tables in `pl_act.c`, `pl_bounce.c` and `pl_com.c`.
- `pyfloat`: Python's float conversions: `float(str)` (underscores, `inf` and `nan`, Unicode spaces and digits), `repr` and `str`, `format(x, spec)` without `,`, `_` or `n`, `round(x, n)`, and `fmt % x` for one `e`, `E`, `f`, `F`, `g` or `G` conversion. All of them are exact, with big integers, so halfway cases and the shortest `repr` match Python. The 32-bit mingw `strtod` is not correctly rounded, so no module uses `strtod` or a `printf` float format. `pyfloat.h` lists the limits.
- `pyjson`: Python's `json` module: `pyjson_loads` (with the same `JSONDecodeError` texts), `pyjson_dumps` (indent, `sort_keys`, `ensure_ascii`, float `repr`) and `pyjson_equal` (`==`), over a value tree whose objects keep insertion order. Integers are int64 only, and a lone surrogate is an error. Its numbers go through `pyfloat`.
- `dump`: the interface of the text dumps. `dump_pldat.c` writes `pldat/PLXX.txt`. `dump_cdata.c` and `dump_cdata_chars.c` write `cdata/constants.txt`, `cdata/charXX.txt`, `cdata/global.txt` and `cdata/savers.txt`. `dump_csrc.c` writes `csrc/<stem>.txt` for every `src/*.c`. `dump_walk.c` writes `walk/sweep/<stem>.txt`: three walkers over every function of every `src/*.c`, then `referenced_functions` with and without the live lines. It also holds the printers of the walker's output, which the scratch replay of the real calls uses. `dump_throw.c` writes `throw/sweep/<stem>.txt`: `extract_throw_specs` with every function as a command throw, and `extract_chain_states` for every function, case 0 to 7 and nine groups. `MVC2_DUMP_SAMPLE` sets the sample step of the sampled lines (default 4 for `pldat`, 1 for `csrc` and `walk`).

## reader_dump

```
reader_dump --root <repo> --out <dir> [--section csrc|cdata|pldat|walk|throw|all] [--chars 00,01,...]
```

`--root` defaults to the first directory upward from the current one that holds `tools/c/CMakeLists.txt`. `all` includes `walk` and `throw`. `--chars` has no effect on `csrc` and `walk`. The dump is compared with the output of a scratch Python script that calls the real Python module. Those scripts, and the replay programs that check calls recorded from the Python, are kept out of the tree.

## mod_version

```
mod_version [--root DIR]               prints the version
mod_version [--root DIR] bump KIND     KIND: roadmap, major, minor or fix; writes VERSION and prints it
mod_version [--root DIR] tag           tags HEAD with the version, after checking its subject starts with it
```

The output, messages and exit codes are those of `tools/version.py`, with `mod_version:` in place of `version.py:`. Without `--root`, the root is the nearest directory upward from the current one that holds a file `VERSION` and an entry `.git`.
