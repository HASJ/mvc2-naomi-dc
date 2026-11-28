# The move editor in C: design

Date: 2026-11-26. Branch `feat/v0.6-training-mode`, roadmap v0.6.50. Written by the supervisor (Spindle) for the user's approval; nothing in the window part is built before that.

## Intent

The user decided on 2026-11-26 that the move editor is completely rewritten in C, with the rest of the Python tools. Why: the tools of this mod are C since v0.6.50, and the editor is what keeps Python in the tree. While it stays, the frame-data calculator exists twice (about 19,400 lines of Python beside their C port), and a change to one must be repeated in the other. The editor in C removes the second copy and the need for Python to tune moves.

## Goals

- One C program, `move_editor.exe`, that does everything the Python editor does, in the same window: the same panels, widgets, theme, keys, texts and messages.
- For the same edit it writes the same bytes as the Python editor: `PL??_DAT.BIN`, the files under `src/`, the override JSON files, the `.ml` pages, the backups.
- Every behaviour of the editor has a check in the C tests, or a written reason why not (the user's ruling of 2026-11-26; see "Which tests are ported").
- After the user's own check of the C editor, the Python editor, the Python calculator, `tools/gen_movelists.py`, `tools/sel_move_names.py` and their Python tests are deleted.

## Non-goals

- No redesign of the window, no new feature.
- No speed work: that is v0.6.70.
- The tools that came with the decompilation and the ports stay as they are (roadmap, rules of the port).
- Windows only, 32-bit, like the rest of `tools/c`.

## Anti-goals

- An editor that writes other data than the Python's for the same edit.
- A test that shows a window or takes the focus.
- A calculator error that closes the window with unsaved edits. (In `tools/c`, `util_die` ends the process.)
- Python left behind "for now" after the C editor is accepted.

## Constraints

- C11 with `C:/msys64/mingw32/bin/gcc.exe`, 0 warnings, no C++, no new Python.
- Tcl/Tk 8.6.18, the MSYS2 packages `mingw-w64-i686-tcl` and `mingw-w64-i686-tk`, already installed. The Python editor runs on Tk 9.0.
- The repo's working rules: equal on the real data means accepted, a test runs once, no Python test run without asking, only the supervisor commits, one logical change per commit.

## Approaches

1. **Tk through its C interface (picked by the user, 2026-11-26).** The C program starts Tcl and Tk itself and issues the Tk commands that tkinter issues today; C functions are the callbacks. Same widgets, same `clam` theme, same layout rules, so the window stays as it is and the Python UI tests have a direct C form. Cost: Tk stays underneath (two DLLs and its script folders ship with the editor), and the C code speaks to it in Tk commands.
2. **IUP**, a C library of native Windows controls. Every panel would be designed again against another API, the look would change, and it is a new dependency. Not picked.
3. **Plain Win32 controls.** No dependency, but layout, tooltips, theming and scaling would all be written by hand. The most code, and against the rule of looking for a library first. Not picked.

## Design

### The parts

1. **The modules without a window**, in `tools/c/lib` (part of the library `mvc2tools`): `field_bits` (done, `d38999b`), `src_patch`, `char_props`, `nml_cancels`, `src_stage`, `editor_data`, `override_edit` (being ported now), then `keymap` and `session`. Each is ported file for file, with its Python test cases and a comparison on all 59 characters.
2. **The Tk bridge**, `tools/c/editor/tkc.c`, the only file that includes `tcl.h` and `tk.h`. It offers what the editor uses of tkinter and no more:
   - start: find the script folders beside the program, create the interpreter, load Tk;
   - call a Tk command from C with a list of arguments (`Tcl_EvalObjv`, so no text is ever quoted by hand) and read the result as text, integer, number or list;
   - variables (text, integer, boolean, number) with get, set and a write trace: 160 of them in the editor;
   - callbacks: a C function and its context registered as a Tcl command, removed when its widget is destroyed;
   - `bind` with the event's fields in a C struct, `after` and its cancel, photo images from PNG bytes, the message boxes, the event loop.
3. **The window modules**, in `tools/c/editor/`, one C module per Python module: `theme`, `tooltip`, `fold_group`, `col_flow`, `movelist_table`, `move_tree_view`, `key_actions`, `char_panel`, and `app` split into one file per section of `app.py` (it has about 16). The class `MoveEditorApp` (215 methods, with its two mixins) becomes one struct `App` that every function takes.
4. **The program** `move_editor.exe`, a target of `tools/c/CMakeLists.txt` that links `mvc2tools`, the editor's modules, `tcl86` and `tk86`. `mvc2tools` itself does not link Tk, so the other tools do not need it. The build copies `tcl86.dll`, `tk86.dll`, `zlib1.dll`, `libgcc_s_dw2-1.dll`, `libwinpthread-1.dll` and the script folders `tcl8.6`, `tk8.6` and `tcl8` (6.5 MB) beside the program, so it runs without MSYS2 on the PATH.
5. **The tests**, `move_editor_tests.exe`, with the runner of `tools_c_tests`, on a root window that is withdrawn before anything is drawn, as the Python tests do. The nine Python test files that need Tk hold 225 cases; they are not ported one for one. Each behaviour of the window (what the user can do and what they then see or get written) has one check, with the Python's literals where a Python case has them; a behaviour without a check has a line that says why.

### Behaviour that is kept

- **Long jobs.** Measuring and rebuilding run in a second thread; their lines reach the window through a queue the window polls with `after`, as today.
- **Errors.** Every callback runs under a recovery point. `util_die_hook` (it exists, the tests use it) jumps back to it, the editor shows the message and stays open, as the Python editor shows an exception's text. The memory of the interrupted call is not freed.
- **Files of the editor.** The session file, the key map, the theme choice and the DPI handling keep their formats, so the C editor opens with the Python editor's session.

### Order of the work

1. The modules without a window (running now, two workers).
2. The bridge, `theme`, `session`, `keymap` and the empty main window. **Look check:** this shell is shown once beside the Python editor and the user looks at it. This is where a difference between Tk 8.6 and 9.0 would show first.
3. The small widgets (`tooltip`, `fold_group`, `col_flow`, `movelist_table`, `move_tree_view`, `key_actions`), each with its tests.
4. `char_panel`, then the sections of `app.py` in the order the window is built, each with its tests.
5. A second launcher, `move_editor_c.bat`, starts the C editor while both exist. The user checks it on real work.
6. On the user's go: `move_editor.bat` starts the C editor; the Python editor, the calculator, `gen_movelists.py`, `sel_move_names.py` and the Python tests are deleted; then the three Python tools written for this fork (`gen_unifont.py`, `gen_patch_api.py`, `make_filter_sheet.py`) are ported.

### Acceptance

- A module: its results equal the Python's on the real data of every character, and its C suite has 0 failures. The suite holds the Python cases that the rules under "Which tests are ported" keep.
- Writes: one scripted list of edits, applied through the Python and the C data layer on copies of real characters, gives equal files.
- The window: the user's own check (step 5). Nothing is deleted before it.

### Which tests are ported

The user's ruling of 2026-11-26, for the modules and the window alike:

- Ported: a case on made-up input, and a case where a reader fails or finds nothing ("nothing" and "error" are one case where the C cannot tell them apart).
- Not ported: a case that only shows which reader a value comes from (the reader is replaced and the value changes), and a case that writes down rows of a real character's page. One suite stands in for the second kind: it generates every character's page and compares it with the tracked file byte for byte. The pages are built once per run of the tests.
- A check that fails because the data it wrote down has changed is removed, not updated. When the C and the Python disagree on the same data it is a bug and the check stays.
- The comparison programs (`cmd/*_dump.c`) are deleted together with the Python they compare against.

## Risks

- **Tk 8.6 against 9.0.** 9.0 scales the theme's elements on displays above 96 dpi and 8.6 does not (this machine is at 96 dpi); an option that only 9.0 has would fail in 8.6. Found by the look check and by the test twins. If it cannot be lived with, Tk 9.0 is built for the 32-bit compiler; that is not planned.
- **What the first stage found about 8.6 and 9.0 (2026-11-27, before the user's look).** A menubar made without options has a tear-off entry in Tk 8.6 and none under the Python editor's Tk 9.0.4, so the C makes it with `-tearoff 0`. The clam theme's own defaults differ (9.0 gives paddings and arrow sizes in points and has options 8.6 lacks: `stripedbackground`, `indent`, `gripsize`, the scrollbar's `width`, `sliderlength`), while every option `theme.py` sets is equal in both (a dump of the 24 styles, the option database and the recoloured widgets: 198 lines, 18 differ, all in such defaults). Tk 8.6 refused no option of the bridge, the theme or the shell. In the C shell's dark theme the menu bar stays white with black text (Windows draws the bar); whether the Python editor's bar does the same is for the look check. The dark title bar works. Decided before the author review: `-tearoff 0`. The author completed the visual check and accepted the Stage 1 shell on 2026-11-27. No additional differences were reported.
- **What the second stage found about 8.6 and 9.0 (2026-11-27, after the user's look).** `ttk::treeview identify` requires 5 Tcl words in Tk 8.6 (`identify row 0 y` and `identify column x 0`, matching CPython `tkinter/ttk.py`), whereas the 4-word form (`identify row y` / `identify column x`) invokes the legacy 2-argument form and fails with `bad screen distance "row"` / `"column"` (hit and fixed in both `move_tree_view.c` and `movelist_table.c`); `ttk::treeview delete` likewise expects a single Tcl list word (`tkc_list`). On a withdrawn Windows Tk 8.6 root (used by headless tests so no window opens or steals focus): `ttk::treeview bbox`, `<Motion>`, `<Leave>`, `<MouseWheel>`, and `ToolTip`/`PointerTip` popups work; a withdrawn root cannot hold OS keyboard focus, so synthetic `event generate` key events (`<Escape>`, `<Return>`, `<Up>`, `<Down>`, `<Prior>`, `<Next>`, `<F1>`) are dropped and `focus -lastfor .` stays `"."`; `event generate` forbids `Double`/`Triple`/`Quadruple` modifiers and two synthetic clicks do not synthesize `<Double-Button-1>`; and transient dialogs (`goto_win`, `help_win`) are kept `wm withdraw`n when `.` is withdrawn (zero window flashes) and report `wm geometry` `"1x1+0+0"` until `.` is mapped. Headless tests therefore verify `focus -displayof` and invoke bound bridge commands via `catch` where focus or double-click synthesis is needed. Both data comparisons matched the Python byte for byte: tooltip tables (48,096 bytes) and move-tree matching across all 56 playable characters (`00`–`3A` excluding `18`–`1A`, 6 queries, 336 cases/function, 3,761,191 bytes/side, 0 case-changing non-ASCII characters in 30,148 non-ASCII occurrences, confirming ASCII-only lowercasing in `move_tree_view.c`). Bridge create/bind/destroy memory growth measured 441.55 bytes/round over 10,000 rounds (within the 1 KB target). Light and dark `PrintWindow` captures showed all six widgets with a CBT hook preventing foreground activation; the native menu bar stays light in dark mode as in Stage 1. The author completed the visual check and accepted Stage 2 (`mv-8mk.1.12`) on 2026-11-27 with no additional visual differences.
- **What the third stage found (2026-11-28, `10ff410`, before the user's look).** Tk 8.6 refused nothing the Move workspace's shell, the move tree, the toolbar or the keyboard table asked of it. Four captures of the real window (Ryu `00` and Sakura `22`, light and dark, 1596x999) show the paned Move workspace, the filled move tree with bold folders and the shared marker, the tree's foot (Version, Hit row, Sync, Discard Action, + New Attack), the toolbar with the Form box for Sakura only, a remembered search (`sho`: "9 entries, 95 items match") and the status bar's character, dirty, version and message fields; the native menu bar stays light in the dark theme as before. A remembered sash position survives a restart in the mapped window (`tree` 250, `inspector` 900, `dock` 560 came back unchanged), although on a withdrawn root Tk moved a 250 sash once the Hit row label had text, so the tests use 450. **The remembered window position is not applied, in either editor:** when a menu bar is attached to a toplevel that is already mapped, the next `wm geometry . WxH+X+Y` changes the size and drops the position. Reproduced in a bare `wish` 8.6.18 and under Python's Tk 9.0.4 with the same four commands (`update idletasks`, `. configure -menu`, `wm geometry`, wait); `theme.py:137` and `theme.c:139` both map the window before the menu exists, so the Python editor loses the position the same way and the C editor copies it. Either of two changes restores the position in the bare shell: an `update idletasks` between the menu and the geometry, or asking for `+X+Y` again after the next idle. Not changed: it is on the follow-up list as a fix for after the switch. A window restored off screen still became the foreground window despite `WS_EX_NOACTIVATE`, `SW_SHOWNOACTIVATE` and `SWP_NOACTIVATE`, so the captures now run the editor on a desktop of its own (`CreateDesktop`, `STARTUPINFO.lpDesktop`), where `PrintWindow` works and the user's foreground window is never touched. The whole tree builds with 0 warnings; one run each: `tools_c_tests` 58 suites, 81,100 checks, 0 failures; `move_editor_tests` 16 suites, 4,048 checks, 0 failures.
- **What the fourth stage found about Tk 8.6 (Stage 4, the Move workspace).** `event generate` delivers no mouse button event to a canvas on a withdrawn root, so the one test that sends a real press, drag and release maps the window for its own duration; key events to a withdrawn root are likewise not delivered, and those tests call the handler. On a withdrawn root a `ttk::panedwindow` moves a sash that a timer placed before the start-up's pending idle relayout ran; a mapped window runs the idle work first and holds the sashes (measured on 2026-11-28 in the Python and in the C: withdrawn, the Python's saved 450/800/400 ends at 436/796/553; mapped, both hold). `_place_sashes` in C therefore pushes out a pending live readout and runs `update idletasks` before it places, so the tests on a withdrawn root see what the real window does. Stage 4 closed on 2026-11-28 with `a4a02a4` (`v0.6.24.79.0`). A photo image's name stays allocated in the bridge until `tkc_free` even after `image delete`; the sprite cache deletes its Tk images when it is cleared.
- **What the fifth stage found about Tk 8.6 (Stage 5, the Character, Assists & Timers, Movelist and Gauge tables workspaces).** Tk refused nothing the four pages asked of it. Eight captures of the real window on a desktop of its own (each page, light on Ryu `00` and dark on Wolverine `07`, 1596x999, started on the page through the remembered `workspace`) show the Character page in two columns with its live "= ..." readouts and its scrollbar, the three assist slots with Wolverine's one timer under them, the Movelist page with the Measure bar, the Traits box (Tk's fixed font, as the Python), the table and the disabled Selected move fields, and the Gauge tables page with its four spinboxes; every colour follows the theme, the table's headings included. A widget's `<Destroy>` callback runs only while the App is alive: the program destroys the root when its main loop ends, then frees the App, then the bridge, and since `684730e` the tests' `app_test_close` does the same, where before it freed the App first and left what the widgets own (fields, panes, tables, dialog records) to the end of the process. The bridge gives a variable name in use a number (`as_offset`, `as_offset.2`, `as_offset.3`): the three assist slots share their stems on purpose, so the check that `app_new` makes each variable once runs without a character. Five scrolling panes are registered for a theme change (the inspector's three tabs, Assists & Timers, Character); the Character page's pane leaves the list when it is destroyed. Not Tk, but found by the integration: the Assists page reads every character's move names under the source stage's mirror, so a scratch copy of the sources needs all the `include/plXX_def.h` headers. Stage 5 closed on 2026-11-28 with `684730e` (`v0.6.24.85.1`); one run each on the integrated head: `tools_c_tests` 58 suites, 81,094 checks, 0 failures; `move_editor_tests` 28 suites, 14,425 checks, 0 failures.
- **What the sixth stage found about Tk 8.6 (Stage 6, 2026-11-28).** Saved through both editors, the same list of edits on Ryu, Sakura and Strider gave equal files, byte for byte (`move_editor_save_dump` against its Python twin). A toplevel has no `wm frame` of its own until Tk maps it, so a title-bar attribute is set after an `update idletasks`. ttk sends `<<ThemeChanged>>` to every window once a theme's styles are in place, which is where a plain `toplevel` takes its new background. A canvas reports `winfo width` 1, not 0, before its first `<Configure>`, so a fallback written as "0 means no size" never fires: both the sprite view and the frame strip were drawn for a 1x1 canvas at start-up, as in the Python. Tk sends no `<Configure>` to a window never mapped; a test on a withdrawn root gets one by asking `winfo id` first. On the user's rulings of 2026-11-28 the C differs from the Python in five places, each named in its file's head comment: the sprite is centred in the drawing area (`896d442`), the frame strip is drawn at its real width (`b1d83ea`), a second Test in Game press ends the earlier test first (`a4d3fa9`, `4663d81`), the status bar shows the first edit at once (`c52fb66`), and the dialogs, the key sheet and Go to follow the dark theme, title bars included (`6394ad2`, `c3e770c`). Captures of six scenes in light and dark were read by the supervisor; the two dialogs were captured again in dark after their fix. On the head `c3e770c` (`v0.6.24.87.12`): `move_editor_tests` 31 suites, 20834 checks, 0 failures; `tools_c_tests` 58 suites, 81094 checks, 0 failures; build with 0 warnings.
- **Size.** 8,200 lines of window code, and `app.py` is one class.
- **Memory.** The page suites passed 2 GB in a 32-bit process until the buffer `sb_take` lost on every call was corrected (`349b4e6`); one full run of every suite now peaks near 100 MiB. The editor holds one character at a time, and the program is linked large-address-aware anyway.

## Left to the builder

The names inside the bridge, the file each section of `app.py` goes to, the stub programs of the tests, the order inside step 4.

## Whose decision each point is

The user's: C; Tk through its C interface; the speed research moves to v0.6.70.

The supervisor's calls, open to correction:
- one C module per Python module, not a new structure;
- the modules without a window started before this design was approved (they follow the roadmap's rules of the port);
- "the rest of the Python tools" means the three written for this fork;
- the editor's window code lives in `tools/c/editor/` with its own test program, apart from `mvc2tools`;
- the Tcl and Tk files are copied beside the program;
- a calculator error is shown and the editor stays open, at the price of memory not freed;
- the user checks the C editor before any Python is deleted, with both launchers side by side until then;
- no reviewer agent read this document (the user's rule of 2026-11-26); the supervisor read it once as a builder would.
