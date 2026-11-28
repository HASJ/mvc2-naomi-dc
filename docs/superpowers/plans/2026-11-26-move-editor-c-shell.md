# The move editor in C, stage 1 (the Tk bridge and the shell): implementation plan

> **For the workers:** each task below is one brief from the supervisor (Spindle). A worker never commits, stages or tags: the supervisor commits each task after its report, one commit per task (`tools/c/build/mod_version bump minor`, subject starting with the new version, then `mod_version tag`). Markers: `[]` to do, `[/]` in progress, `[-]` deferred, `[x]` done; the supervisor keeps them current in this file.

**Status (2026-11-27, 00:50 UTC):** Tasks 1 to 6 are committed (keymap `a50f118`, session `9c863e8`, the bridge `a35019e` and `0e0e8b8`, theme `65f4c09`, the shell and the program `e4a6101`); Task 7 is complete. The author accepted the visual check on 2026-11-27, the findings are in the design's "Risks", and the Stage 2 plan is drafted in `docs/superpowers/plans/2026-11-27-move-editor-c-widgets.md` (not approved, not started). Earlier status (22:31 UTC): approved by the user ("go"), and started: the work that was in flight is committed (the seven modules without a window, the last as `466790d`). Task 1 then Task 2: Nozzle. Task 3: Axle (Abacus, who was briefed for it first, is on the test cuts). The user's ruling of 2026-11-26 on the tests applies (the design's "Which tests are ported"): Task 6's window tests are written by behaviour, not one Python case each.

**Goal:** `move_editor.exe` opens the editor's main window from C on Tk 8.6 (menus, toolbar, status bar, five empty workspaces, light and dark theme, remembered window), so its look can be compared with the Python editor before the panels are ported.

**Architecture:** one bridge file (`tkc.c`) is the only code that includes `tcl.h` and `tk.h`; it gives C what the editor uses of tkinter. Every other editor module issues Tk commands through it, one C module per Python module. The modules with no window (`keymap`, `session`) go in the library `mvc2tools`; the window modules go in `tools/c/editor/` with their own test program.

**Tech stack:** C11, gcc of `C:/msys64/mingw32`, the Tcl/Tk 8.6.18 C interface (`tcl86`, `tk86`), CMake with Ninja, the runner and helpers of `tools/c` (`tests/runner.c`, `test.h`, `util.h`, `pyjson.h`).

**Spec:** `docs/superpowers/specs/2026-11-26-move-editor-c-design.md` (approved by the user on 2026-11-26). This plan is step 2 of its order of work. Steps 3 to 6 (the small widgets, `char_panel` and the sections of `app.py`, the switch and the removal of the Python) get their own plans after the look check of Task 7, because their tasks depend on what the bridge ends up offering and on what the check finds.

## Global constraints

- C11, 0 warnings, no C++, no new Python. Lines stay within 120 columns.
- Tcl/Tk 8.6.18 from the installed MSYS2 packages; no other new dependency. `mvc2tools` does not link Tk.
- Only `tools/c/editor/tkc.c` includes `tcl.h` or `tk.h`. No Tcl call is made from a second thread.
- Labels, colours, key names and messages are the Python's: copy each literal from the Python source the task names. Do not run the Python tests and do not edit a Python file.
- No test shows a window or takes the focus: every test root is made withdrawn (`tkc_new(true, ...)`), and no test opens a message box.
- Tests write only under `test_tmp()`. No test reads or writes `tools/move_editor/editor_state.json`.
- A worker builds only in its own directory outside the repo, writes only the files of its task, and does not edit `tools/c/README.md` or `.agent/knowledge.json` (the README text goes in the report).
- A ported test case keeps the name of its Python method and names its Python class in a comment. A Python case that is not ported in this stage is listed in the report with the reason.

## Review focus

The conditions the spec implies that the ported Python cases do not exercise, most likely first. Each has its test in the task named.

1. The program is started where MSYS2 is not on the PATH: it must find its DLLs and its script folders beside itself (Task 3, steps 2 and 6).
2. A module calls `util_die` inside a callback (a calculator error): the window stays open and the message is shown, also when callbacks are nested (Task 4).
3. A text with spaces, braces, `$`, `[`, quotes or non-ASCII letters reaches Tk as one word and comes back unchanged (Task 3).
4. The state file is damaged, foreign, in a folder that cannot be written, or written by the Python editor with old tab names or with keys the shell cannot apply yet: the editor opens with its defaults, always closes, and writes back what it could not apply (Tasks 2 and 6).
5. Windows switches between light and dark while the editor runs, or has no dark title bar: the colours follow and nothing fails (Task 5).

## Not in this stage

Photo images, message boxes, key bindings, tooltips, the worker thread of the long jobs, every panel inside a workspace. The bridge gets each of these in the stage whose module first needs it.

---

### Task 1: `keymap` in the library

**Files:**
- Create: `tools/c/lib/keymap.h`, `tools/c/lib/keymap.c`
- Test: `tools/c/tests/test_keymap.c` (suite `keymap`)

**Interfaces:**
- Consumes: `StrList` of `util.h`.
- Produces:

```c
typedef enum { KEYMAP_GLOBAL, KEYMAP_TEXT, KEYMAP_NOFIELD, KEYMAP_TREE, KEYMAP_CANVAS } KeymapScope; /* SCOPE_ORDER */
typedef struct {
    const char *id;
    const char *const *seqs; size_t n_seqs;   /* Tk sequences */
    const char *accel, *what;
    KeymapScope scope;
    const char *const *skip; size_t n_skip;    /* widget classes that use the key themselves */
} KeymapKey;
extern const KeymapKey KEYMAP_KEYS[];          /* KEYS, in the Python's order */
extern const size_t KEYMAP_N_KEYS;             /* 41 */
extern const char *const KEYMAP_NOFIELD_CLASSES[]; extern const size_t KEYMAP_N_NOFIELD_CLASSES;
const KeymapKey *keymap_by_id(const char *id);                        /* BY_ID.get: NULL when unknown */
const char *keymap_accel(const char *id);                             /* "" when unknown */
bool keymap_applies(const KeymapKey *key, const char *widget_class);  /* NULL class: no focus */
StrList keymap_clashes(const KeymapKey *keys, size_t n);              /* one "scope seq: id id" line per clash */
char *keymap_seq_text(const char *seq);                               /* malloc'ed */
char *keymap_seq_for(const char *id, const char *keysym);             /* malloc'ed; "" when none */
const char *keymap_scope_name(KeymapScope scope);                     /* "global", "text", ... */
const char *keymap_scope_title(KeymapScope scope);                    /* SCOPE_TITLES */
typedef struct { const char *heading; const KeymapKey **rows; size_t n; } KeymapSheetGroup;
size_t keymap_sheet(const KeymapKey *keys, size_t n, KeymapSheetGroup out[5]); /* groups with rows only; returns their count */
void keymap_sheet_free(KeymapSheetGroup *groups, size_t n);
```

- [x] **Step 1: write the suite.** Port `KeyTableTests.test_seq_text_reads_like_a_person_writes_it` (`tools/move_editor/test_keyboard2.py:103-108`), the `clashes() == {}` line of `test_every_key_has_a_handler_a_binding_and_a_menu_entry` (`:70`) and `HelpSheetTests.test_the_sheet_is_generated_from_the_key_table` (`:543-553`; the patched table of its last lines is a copy of `KEYMAP_KEYS` plus the key `zzz`, passed as `keys`). Add:

```c
CHECK_INT_EQ(KEYMAP_N_KEYS, 41);
CHECK_STR_EQ(KEYMAP_KEYS[0].id, "undo");
CHECK_STR_EQ(KEYMAP_KEYS[40].id, "zoom_out");
CHECK_INT_EQ(keymap_by_id("layer_toggle")->n_seqs, 8);
CHECK_STR_EQ(keymap_accel("box_resize"), "Alt+Arrows");
CHECK_STR_EQ(keymap_accel("nope"), "");
CHECK(!keymap_applies(keymap_by_id("undo"), "Text") && keymap_applies(keymap_by_id("undo"), "TEntry"));
CHECK(!keymap_applies(keymap_by_id("play"), "TEntry") && !keymap_applies(keymap_by_id("play"), "TButton"));
CHECK(keymap_applies(keymap_by_id("play"), "Canvas") && keymap_applies(keymap_by_id("play"), NULL));
CHECK(keymap_applies(keymap_by_id("save"), "Text"));
```

- [x] **Step 2: build; the suite fails to link** (`keymap_*` undefined).
- [x] **Step 3: write `keymap.c`** from `tools/move_editor/keymap.py`: the table row for row, `_KEY_WORDS`, and the functions above.
- [x] **Step 4: run** `<build>\tools_c_tests.exe keymap` from the repository root. Expected: `0 failures`.
- [x] **Step 5: report** (the supervisor commits).

### Task 2: `session` in the library

**Files:**
- Create: `tools/c/lib/session.h`, `tools/c/lib/session.c`
- Test: `tools/c/tests/test_session.c` (suite `session`)

**Interfaces:**
- Consumes: `PyJson` of `pyjson.h` (`pyjson_loads`, `pyjson_dumps(v, 2, true, true)` for `json.dumps(data, indent=2, sort_keys=True)`).
- Produces:

```c
#define SESSION_STATE_NAME "editor_state.json"
#define SESSION_STATE_VERSION 1
#define SESSION_SCALING_MIN 1.0
#define SESSION_SCALING_MAX 4.0
#define SESSION_SCALING_DEFAULT (96.0 / 72.0)
#define SESSION_MIN_W 1200
#define SESSION_MIN_H 740
const char *session_inspector_tab_name(const char *name);       /* the tab an old name went into; else name */
char *session_default_path(const char *repo_root);              /* <repo>/tools/move_editor/editor_state.json, malloc'ed */
PyJson *session_clean_state(const PyJson *raw);                 /* a new object; empty when raw is not an object */
PyJson *session_load_state(const char *path);                   /* empty object: NULL path, missing, damaged, foreign */
bool session_save_state(const char *path, const PyJson *state); /* a temp file, then a rename; false: NULL path, write error */
typedef struct {
    bool (*set_process_dpi_awareness)(int value, long *hresult); /* false: the call is missing or raised */
    bool (*set_process_dpi_aware)(int *result);
} SessionDpiApi;
const char *session_enable_dpi_awareness(const SessionDpiApi *api); /* "system" or "none"; NULL: Windows' own calls */
double session_sane_scaling(const char *value);                 /* Tk's text; NULL or no number: the default */
double session_sane_scaling_d(double value);
double session_dpi_factor(double scaling);
char *session_fit_geometry(const PyJson *win, int screen_w, int screen_h); /* malloc'ed "WxH" or "WxH+X+Y" */
```

The state file stays `tools/move_editor/editor_state.json` while both editors exist, so both open with the same remembered window (the supervisor's call). It moves when the Python folder is deleted, in the last stage.

- [x] **Step 1: write the suite.** Port the eight cases of `SessionTests` (`tools/move_editor/test_keyboard2.py:592-662`), `Polish14Tests.test_clean_state_drops_bad_folded_values` (`tools/move_editor/test_polish14.py:120-123`) and the `clean_state` lines of `test_old_inspector_tab_names_map_to_the_merged_tabs` (`:348-354`). The two fakes of the DPI case are `SessionDpiApi` values that count their calls and record the argument (1). Its last line (`"linux"`) has no C form: the program is Windows only. A temporary folder is a fresh folder under `test_tmp()`.
- [x] **Step 2: build; the suite fails to link.**
- [x] **Step 3: write `session.c`** from `tools/move_editor/session.py`. The real DPI calls are loaded with `LoadLibraryW` and `GetProcAddress` (`shcore.dll` `SetProcessDpiAwareness`, `user32.dll` `SetProcessDPIAware`), so a Windows without them gives `"none"`.
- [x] **Step 4: run** `<build>\tools_c_tests.exe session`. Expected: `0 failures`.
- [x] **Step 5: report.**

### Task 3: the editor's build and the bridge's core

**Files:**
- Create: `tools/c/editor/tkc.h`, `tools/c/editor/tkc.c`
- Test: `tools/c/editor/tests/test_tkc.c` (suite `tkc`)
- Modify: `tools/c/CMakeLists.txt` (after the block of `tools_c_tests`)

**Interfaces:**
- Consumes: `util_die`, `StrList` (`util.h`); the runner `tests/runner.c` with `test.h`.
- Produces (build): the option `MVC2_EDITOR` (default `ON`; `OFF` leaves the editor out, and `ON` without `tcl.h` stops the configure with the line `pacman -S mingw-w64-i686-tcl mingw-w64-i686-tk`); the static library `mvc2editor` (every `editor/*.c` except `main.c`; links `mvc2tools`, `tcl86`, `tk86`, `dwmapi`); the program `move_editor_tests` (`tests/runner.c` plus every `editor/tests/test_*.c`, with its own `test_suites.inc` in `<build>/editor_tests/` and the same `MVC2_REPO_ROOT` and `MVC2_TEST_TMP` definitions as `tools_c_tests`). After the build, beside the programs: `tcl86.dll`, `tk86.dll`, `zlib1.dll`, `libgcc_s_dw2-1.dll`, `libwinpthread-1.dll`, and the folders `tcl/tcl8.6`, `tcl/tk8.6` and `tcl/tcl8` (copies of `lib/tcl8.6`, `lib/tk8.6`, `lib/tcl8` of the compiler's root; Tk loads `msgcat` from `tcl8`).
- Produces (code):

```c
typedef struct Tkc Tkc;                            /* one interpreter with Tk loaded */
Tkc *tkc_new(bool withdrawn, char **err);          /* NULL and *err (malloc'ed) when Tcl or Tk cannot start */
void tkc_free(Tkc *tk);                            /* destroys the root window and the interpreter; NULL allowed */

/* One Tk command. Every argument is one word and is never parsed again. */
bool tkc_try_v(Tkc *tk, const char *const *argv, size_t argc); /* false on a Tcl error: see tkc_error */
bool tkc_try(Tkc *tk, const char *first, ...);     /* the arguments end with NULL */
void tkc_cmd(Tkc *tk, const char *first, ...);     /* as tkc_try, but a Tcl error is util_die("tk: <message>") */
#define TKC(tk, ...) tkc_cmd((tk), __VA_ARGS__, (const char *)NULL)
#define TKC_TRY(tk, ...) tkc_try((tk), __VA_ARGS__, (const char *)NULL)
const char *tkc_error(Tkc *tk);
const char *tkc_result(Tkc *tk);                   /* of the last command; valid until the next one */
bool tkc_result_int(Tkc *tk, int64_t *out);
bool tkc_result_double(Tkc *tk, double *out);
StrList tkc_result_list(Tkc *tk);                  /* the result read as a Tcl list */
char *tkc_list(const char *const *items, size_t n); /* one Tcl list word (Tcl_Merge), malloc'ed */

/* Names. The strings live until tkc_free. */
const char *tkc_path(Tkc *tk, const char *parent, const char *stem); /* "<parent>.<stem><n>", n counts up from 1 per Tkc */
const char *tkc_widget(Tkc *tk, const char *widget_cmd, const char *parent, const char *stem, ...); /* path + create */
#define TKW(tk, cmd, parent, stem, ...) tkc_widget((tk), (cmd), (parent), (stem), __VA_ARGS__, (const char *)NULL)
void tkc_destroy(Tkc *tk, const char *path);       /* destroy the widget (Task 4 adds: and drop its callbacks) */
const char *tkc_var(Tkc *tk, const char *name);    /* "::mv::<name>", set to ""; a name in use gets ".2", ".3", ... */
void tkc_var_set(Tkc *tk, const char *var, const char *value);
void tkc_var_set_int(Tkc *tk, const char *var, int64_t value);
const char *tkc_var_get(Tkc *tk, const char *var); /* valid until the next command */
bool tkc_var_get_int(Tkc *tk, const char *var, int64_t *out);
bool tkc_var_get_bool(Tkc *tk, const char *var);
bool tkc_var_get_double(Tkc *tk, const char *var, double *out);

void tkc_update(Tkc *tk);                          /* "update" */
void tkc_mainloop(Tkc *tk);                        /* until the root window is destroyed */
```

`tkc_new` sets the global Tcl variables `tcl_library` and `tk_library` to `<folder of the program>/tcl/tcl8.6` and `/tcl/tk8.6` before `Tcl_Init` and `Tk_Init`, and with `withdrawn` runs `wm withdraw .` before it returns. A variable of the Python attribute `self.var_x` is made with `tkc_var(tk, "var_x")`.

- [x] **Step 1: the CMake block and an empty `tkc.c`**; configure and build. Expected: `move_editor_tests.exe` exists with the DLLs and the three folders beside it.
- [x] **Step 2: write the suite.**

```c
static void test_starts_from_its_own_folder(void)
{
    char *err = NULL;
    Tkc *tk = tkc_new(true, &err);
    CHECK(tk != NULL);
    TKC(tk, "info", "library");
    CHECK(strstr(tkc_result(tk), "/tcl/tcl8.6") != NULL && strstr(tkc_result(tk), "msys64") == NULL);
    TKC(tk, "set", "::tk_library");
    CHECK(strstr(tkc_result(tk), "/tcl/tk8.6") != NULL && strstr(tkc_result(tk), "msys64") == NULL);
    TKC(tk, "info", "patchlevel");
    CHECK(!strncmp(tkc_result(tk), "8.6.", 4));
    TKC(tk, "package", "require", "msgcat");
    TKC(tk, "wm", "state", ".");
    CHECK_STR_EQ(tkc_result(tk), "withdrawn");
    TKC(tk, "ttk::style", "theme", "use", "clam");
    tkc_free(tk);
}

static void test_words_are_never_parsed_again(Tkc *tk)
{
    static const char *const texts[] = {"a b", "{", "}", "$x [exit] \\", "\"q\"", "",
                                        "caf\xc3\xa9 \xe6\x97\xa5\xe6\x9c\xac", "-text"};
    for (size_t i = 0; i < 8; i++) {
        const char *v = tkc_var(tk, "t");
        tkc_var_set(tk, v, texts[i]);
        CHECK_STR_EQ(tkc_var_get(tk, v), texts[i]);
        const char *l = TKW(tk, "ttk::label", ".", "l", "-text", texts[i]);
        TKC(tk, l, "cget", "-text");
        CHECK_STR_EQ(tkc_result(tk), texts[i]);
    }
    char *list = tkc_list(texts, 8);
    TKC(tk, "llength", list);
    CHECK_STR_EQ(tkc_result(tk), "8");
    TKC(tk, "lindex", list, "3");
    CHECK_STR_EQ(tkc_result(tk), texts[3]);
    free(list);
    TKC(tk, "list", "a b", "{");
    StrList got = tkc_result_list(tk);
    CHECK(got.n == 2 && !strcmp(got.v[0], "a b") && !strcmp(got.v[1], "{"));
    strlist_free(&got);
}

static void test_paths_results_and_variables(Tkc *tk) /* a fresh Tkc */
{
    int64_t n = 0;
    double d = 0;
    const char *f = tkc_path(tk, ".", "frame");
    CHECK_STR_EQ(f, ".frame1");
    CHECK_STR_EQ(tkc_path(tk, f, "label"), ".frame1.label2");
    TKC(tk, "expr", "6*7");
    CHECK(tkc_result_int(tk, &n) && n == 42);
    TKC(tk, "expr", "1.0/4");
    CHECK(tkc_result_double(tk, &d) && d == 0.25);
    TKC(tk, "set", "::x", "abc");
    CHECK(!tkc_result_int(tk, &n));
    CHECK(!TKC_TRY(tk, "no_such_command") && strstr(tkc_error(tk), "no_such_command") != NULL);
    const char *v = tkc_var(tk, "var_status");
    CHECK_STR_EQ(v, "::mv::var_status");
    CHECK_STR_EQ(tkc_var_get(tk, v), "");
    CHECK_STR_EQ(tkc_var(tk, "var_status"), "::mv::var_status.2");
    tkc_var_set_int(tk, v, -5);
    CHECK(tkc_var_get_int(tk, v, &n) && n == -5);
    tkc_var_set(tk, v, "1");
    CHECK(tkc_var_get_bool(tk, v));
    tkc_var_set(tk, v, "1.5");
    CHECK(tkc_var_get_double(tk, v, &d) && d == 1.5 && !tkc_var_get_int(tk, v, &n));
}
```

One more case: `TKC(tk, "no_such_command")` ends in `util_die` with a message that starts with `tk: ` (caught with `util_die_hook` and `setjmp`, as the suites of `tools/c/tests` catch a die).

- [x] **Step 3: build; the suite fails to link.**
- [x] **Step 4: write `tkc.c`** for the signatures above (`Tcl_FindExecutable`, `Tcl_CreateInterp`, `Tcl_Init`, `Tk_Init`, `Tcl_EvalObjv` with one `Tcl_NewStringObj` per argument, `Tk_MainLoop`).
- [x] **Step 5: run** `<build>\move_editor_tests.exe tkc` from the repository root. Expected: `0 failures`, and no window appears.
- [x] **Step 6: run it once more with the PATH cut down:** `pwsh -NoProfile -NonInteractive -Command "$env:PATH = $env:SystemRoot + '\System32'; & '<build>\move_editor_tests.exe' tkc"`. Expected: `0 failures`. A missing DLL here is a file the CMake block must copy.
- [x] **Step 7: report**, with the README text for a new section "The move editor".

### Task 4: the bridge's callbacks

**Files:**
- Modify: `tools/c/editor/tkc.h`, `tools/c/editor/tkc.c`
- Test: `tools/c/editor/tests/test_tkc_events.c` (suite `tkc_events`)

**Interfaces:**
- Consumes: Task 3; `util_die_hook` of `util.h`.
- Produces:

```c
typedef void (*TkcFn)(void *ctx);
typedef struct {
    const char *widget;          /* %W */
    int x, y, x_root, y_root;    /* %x %y %X %Y */
    unsigned state;              /* %s */
    int keycode;                 /* %k */
    const char *keysym, *text;   /* %K %A */
    int delta, width, height;    /* %D %w %h */
} TkcEvent;                      /* a field Tk reports as "??" is 0 or "" */
typedef bool (*TkcEventFn)(void *ctx, const TkcEvent *ev); /* true is tkinter's return "break" */
typedef struct TkcTimer TkcTimer;

const char *tkc_command(Tkc *tk, const char *owner, TkcFn fn, void *ctx); /* a new Tcl command for -command; owner: a
    widget path or NULL. tkc_destroy of the owner, or of a widget above it, deletes the command. */
void tkc_bind(Tkc *tk, const char *tag, const char *sequence, bool add, TkcEventFn fn, void *ctx); /* tag: a path, a
    class or "all"; a path owns the binding's command */
void tkc_var_trace(Tkc *tk, const char *var, TkcFn fn, void *ctx); /* fn after every write */
void tkc_after(Tkc *tk, TkcTimer **slot, int ms, TkcFn fn, void *ctx); /* *slot holds the timer and is set to NULL just
    before fn runs; slot NULL: fire and forget (Tcl_CreateTimerHandler) */
void tkc_after_cancel(Tkc *tk, TkcTimer **slot);                   /* nothing when *slot is NULL */
void tkc_set_error_handler(Tkc *tk, void (*fn)(void *ctx, const char *msg), void *ctx);
```

Every entry from Tk into C (a command, a binding, a trace, a timer) runs under its own recovery point: the bridge puts its hook in `util_die_hook`, the hook jumps back, the error handler gets the message, the entry returns to Tk as a success, and the hook that was there before is restored. The default handler shows `tk_messageBox -icon error -title "Move Editor" -message <msg>`. Outside a callback `util_die` ends the program as before.

The Python tests do not generate key events on their withdrawn root either (they call the editor's `press_key`), so `keysym`, `text` and `keycode` get their test in the stage of `key_actions`. If Tk 8.6 refuses one of the options above for the event named, the report says which, and the case uses `<ButtonPress-1>` for the coordinates.

- [x] **Step 1: write the suite.** `bump` adds 1 to the `int` its context points to; `record` is an error handler that copies the message; each case starts with `tkc_set_error_handler(tk, record, &msg)`.

```c
/* test_a_command_runs_its_function */
const char *c = tkc_command(tk, NULL, bump, &n);
TKC(tk, c); TKC(tk, c);
CHECK_INT_EQ(n, 2);
const char *b = TKW(tk, "ttk::button", ".", "b", "-command", c);
TKC(tk, b, "invoke");
CHECK_INT_EQ(n, 3);

/* test_a_binding_gets_the_event_and_can_break: on_ev copies *ev into its context and returns that context's "stop" */
tkc_bind(tk, ".", "<<Ping>>", false, on_ev, &first);   /* first.stop = true */
tkc_bind(tk, "all", "<<Ping>>", false, on_ev, &second);
TKC(tk, "event", "generate", ".", "<<Ping>>", "-x", "7", "-y", "9", "-rootx", "70", "-rooty", "90");
CHECK(first.seen == 1 && first.ev.x == 7 && first.ev.y == 9 && first.ev.x_root == 70 && first.ev.y_root == 90);
CHECK_STR_EQ(first.widget, ".");                       /* a copy: ev's strings end with the call */
CHECK_INT_EQ(second.seen, 0);
first.stop = false;
TKC(tk, "event", "generate", ".", "<<Ping>>");
CHECK_INT_EQ(second.seen, 1);
tkc_bind(tk, ".", "<MouseWheel>", false, on_ev, &wheel);
TKC(tk, "event", "generate", ".", "<MouseWheel>", "-delta", "-120", "-state", "4");
CHECK(wheel.seen == 1 && wheel.ev.delta == -120 && wheel.ev.state == 4);
tkc_bind(tk, ".", "<Configure>", false, on_ev, &conf);
TKC(tk, "event", "generate", ".", "<Configure>", "-width", "300", "-height", "200");
CHECK(conf.seen == 1 && conf.ev.width == 300 && conf.ev.height == 200);

/* test_a_trace_runs_after_every_write */
tkc_var_trace(tk, v, bump, &n);
tkc_var_set(tk, v, "a"); TKC(tk, "set", v, "b");
CHECK_INT_EQ(n, 2);

/* test_a_timer_fires_once_and_can_be_cancelled: pump() is tkc_update and Sleep(5) until *n changes or 2 s pass */
tkc_after(tk, &slot, 1, bump, &n);
CHECK(slot != NULL);
pump(tk, &n);
CHECK(n == 1 && slot == NULL);
tkc_after_cancel(tk, &slot);                           /* after it fired: nothing happens */
tkc_after(tk, &slot, 1, bump, &n);
tkc_after_cancel(tk, &slot);
CHECK(slot == NULL);
Sleep(50); tkc_update(tk);
CHECK_INT_EQ(n, 1);

/* test_a_die_inside_a_callback_keeps_the_window: dies() is util_die("boom %d", 7) */
void (*before)(const char *) = util_die_hook;
const char *d = tkc_command(tk, NULL, dies, NULL);
TKC(tk, d);
CHECK_STR_EQ(msg, "boom 7");
CHECK(util_die_hook == before);
TKC(tk, "winfo", "exists", ".");
CHECK_STR_EQ(tkc_result(tk), "1");

/* test_a_die_in_a_nested_callback_returns_to_the_outer_one: outer() runs TKC(tk, d), then adds 1 to n */
TKC(tk, tkc_command(tk, NULL, outer, &ctx));
CHECK(n == 1 && !strcmp(msg, "boom 7"));

/* test_destroying_the_owner_drops_its_commands */
const char *f = TKW(tk, "ttk::frame", ".", "f", "-width", "10");
const char *inner = TKW(tk, "ttk::frame", f, "g", "-width", "5");
const char *c1 = tkc_command(tk, inner, bump, &n);
tkc_destroy(tk, f);
TKC(tk, "info", "commands", c1);
CHECK_STR_EQ(tkc_result(tk), "");
```

- [x] **Step 2: build; the suite fails to link.**
- [x] **Step 3: write the callbacks in `tkc.c`** (`Tcl_CreateObjCommand` with its context, a binding script that passes the `%` fields as arguments and returns `TCL_BREAK` for `true`, `Tcl_TraceVar2`, `Tcl_CreateTimerHandler`; up to 16 nested recovery points, a deeper die ends the program).
- [x] **Step 4: run** `<build>\move_editor_tests.exe tkc tkc_events`. Expected: `0 failures`, no window, no message box.
- [x] **Step 5: report.**

### Task 5: `theme`

**Files:**
- Create: `tools/c/editor/theme.h`, `tools/c/editor/theme.c`
- Test: `tools/c/editor/tests/test_theme.c` (suite `theme`)

**Interfaces:**
- Consumes: Tasks 3 and 4.
- Produces:

```c
typedef struct Theme Theme;
typedef void (*ThemeListenFn)(void *ctx, Theme *th);
extern const char *const THEME_ROLES[];  /* ROLES, in the Python's order */
extern const size_t THEME_N_ROLES;       /* 43 */
const char *theme_light(const char *role);   /* LIGHT[role]; an unknown role dies */
const char *theme_dark(const char *role);    /* DARK[role] */
bool theme_windows_uses_dark(void);          /* AppsUseLightTheme == 0; a missing value is light */
bool theme_set_dark_title_bar(Tkc *tk, bool dark); /* DwmSetWindowAttribute 20 on the HWND of "wm frame ." */
Theme *theme_new(Tkc *tk, const char *mode, bool (*uses_dark)(void)); /* mode NULL or unknown: "follow"; uses_dark
    NULL: theme_windows_uses_dark. Applies at once, as Theme.__init__ does. */
void theme_free(Theme *th);
const char *theme_mode(const Theme *th);     /* "follow", "light" or "dark" */
bool theme_is_dark(const Theme *th);         /* Theme.dark */
bool theme_title_bar_ok(const Theme *th);
const char *theme_c(const Theme *th, const char *role); /* Theme.c[role] */
bool theme_wants_dark(const Theme *th);
void theme_listen(Theme *th, ThemeListenFn fn, void *ctx);
void theme_set_mode(Theme *th, const char *mode); /* an unknown mode changes nothing */
bool theme_refresh(Theme *th);
void theme_apply(Theme *th);
void theme_recolor(Theme *th, const char *widget); /* the widget and its children */
```

- [x] **Step 1: write the suite** (there is no Python test of `Theme` alone; the values are those of `tools/move_editor/theme.py`). `fake_dark` returns a static `bool`.

```c
/* test_the_two_palettes_are_complete */
CHECK_INT_EQ(THEME_N_ROLES, 43);
CHECK_STR_EQ(THEME_ROLES[0], "bg");
CHECK_STR_EQ(THEME_ROLES[42], "tl_marker_edge");
CHECK_STR_EQ(theme_light("bg"), "#f0f0f0");
CHECK_STR_EQ(theme_dark("bg"), "#202124");
CHECK_STR_EQ(theme_light("canvas_bg"), "#f3f4f8");
CHECK_STR_EQ(theme_dark("tl_bg"), "#22252c");
/* and for every role: both values are '#' and six of 0-9a-f */

/* test_a_forced_mode_sets_the_styles_and_the_option_database */
Theme *th = theme_new(tk, "light", fake_dark);          /* fake_dark says true: a forced mode does not ask */
CHECK(!theme_is_dark(th));
TKC(tk, "ttk::style", "theme", "use");                  CHECK_STR_EQ(tkc_result(tk), "clam");
TKC(tk, ".", "cget", "-background");                    CHECK_STR_EQ(tkc_result(tk), "#f0f0f0");
TKC(tk, "ttk::style", "lookup", ".", "-background");    CHECK_STR_EQ(tkc_result(tk), "#f0f0f0");
TKC(tk, "ttk::style", "lookup", "TButton", "-padding"); CHECK_STR_EQ(tkc_result(tk), "6 2");
TKC(tk, "ttk::style", "lookup", "Treeview", "-rowheight"); CHECK_STR_EQ(tkc_result(tk), "20");
TKC(tk, "ttk::style", "lookup", "Status.TLabel", "-background"); CHECK_STR_EQ(tkc_result(tk), "#e1e1e1");
TKC(tk, "ttk::style", "lookup", "Muted.TLabel", "-foreground");  CHECK_STR_EQ(tkc_result(tk), "#555555");
TKC(tk, "ttk::style", "lookup", "TEntry", "-fieldbackground", "invalid"); CHECK_STR_EQ(tkc_result(tk), "#ffd0d0");
const char *t = TKW(tk, "text", ".", "t", "-height", "1");
TKC(tk, t, "cget", "-background");                      CHECK_STR_EQ(tkc_result(tk), "#ffffff");

/* test_a_change_of_mode_recolours */
theme_set_mode(th, "dark");
CHECK(theme_is_dark(th));
CHECK_STR_EQ(theme_c(th, "field_bg"), "#2b2d31");
TKC(tk, "ttk::style", "lookup", ".", "-background");    CHECK_STR_EQ(tkc_result(tk), "#202124");
TKC(tk, t, "cget", "-background");                      CHECK_STR_EQ(tkc_result(tk), "#ffffff"); /* made before */
theme_recolor(th, ".");
TKC(tk, t, "cget", "-background");                      CHECK_STR_EQ(tkc_result(tk), "#2b2d31");
theme_set_mode(th, "pink");
CHECK_STR_EQ(theme_mode(th), "dark");

/* test_follow_reads_windows_again_on_refresh */
dark_now = false;
Theme *f = theme_new(tk, NULL, fake_dark);
CHECK(!strcmp(theme_mode(f), "follow") && !theme_is_dark(f));
CHECK(!theme_refresh(f));
dark_now = true;
CHECK(theme_refresh(f) && theme_is_dark(f));
theme_set_mode(f, "light");
CHECK(!theme_refresh(f) && !theme_is_dark(f));

/* test_listeners_run_after_every_apply_in_order: two listeners append "1" and "2" and the bg they read */
theme_listen(th, note1, &log); theme_listen(th, note2, &log);
theme_set_mode(th, "light");
CHECK_STR_EQ(log, "1#f0f0f0 2#f0f0f0 ");
```

`theme_title_bar_ok` is not checked: it depends on the Windows build. The cases only require that applying does not fail.

- [x] **Step 2: build; the suite fails to link.**
- [x] **Step 3: write `theme.c`** from `tools/move_editor/theme.py`: the two tables, `_configure_ttk` and `_configure_option_db` call for call (a Python tuple or list is one `tkc_list` word; a `map` value is a list of state and value pairs), the registry read with `RegGetValueW`.
- [x] **Step 4: run** `<build>\move_editor_tests.exe theme`. Expected: `0 failures`. A style option that Tk 8.6 refuses is reported, not worked around.
- [x] **Step 5: report.**

### Task 6: the shell and the program

**Files:**
- Create: `tools/c/editor/app.h`, `tools/c/editor/app_shell.c`, `tools/c/editor/main.c`
- Test: `tools/c/editor/tests/test_shell.c` (suite `shell`)
- Modify: `tools/c/CMakeLists.txt` (the program `move_editor`: `editor/main.c`, linked with `mvc2editor` and `-Wl,--large-address-aware`, built for the Windows GUI subsystem so that no console window opens)

**Interfaces:**
- Consumes: Tasks 1 to 5; `constants_characters` and `constants_char_by_id` (`constants.h`); `PyJson` (`pyjson.h`).
- Produces:

```c
typedef struct App {                 /* MoveEditorApp; later stages add their fields */
    Tkc *tk;
    Theme *theme;
    char *repo_root;
    char *state_path;                /* NULL: nothing is remembered (the tests) */
    int char_id;
    const char *menubar, *workspaces, *ws_move, *ws_char, *ws_assist, *ws_movelist, *ws_gauge;
    const char *workspace_pages[5];  /* the five pages in the notebook's order */
    PyJson *state_kept;              /* the remembered keys this stage cannot apply: see below */
    const char *cb_char, *cb_pal, *frm_form, *cb_form, *btn_undo, *btn_redo, *btn_save, *btn_test_game;
    const char *status_lbl, *progress_bar;
    const char *var_status, *var_theme, *var_char, *var_palette, *var_form, *var_update_ml;
    const char *var_sb_char, *var_sb_dirty, *var_sb_version;
    /* _menu_items and _menu_keys: private to app_shell.c behind the three functions below */
} App;
extern const char *const APP_WORKSPACE_TITLES[5];    /* "Move", "Character", "Assists & Timers", "Movelist", "Gauge tables" */
char *app_find_repo_root(const char *start);         /* find_repo_root; NULL when none is found */
App *app_new(Tkc *tk, const char *repo_root);         /* MoveEditorApp(root, repo): builds the window, reads no state */
void app_free(App *app);
void app_set_status(App *app, const char *text);
void app_set_theme(App *app, const char *mode);
bool app_menu_entry(const App *app, const char *name, const char **menu, int *index); /* _menu_items[name] */
bool app_menu_has_key(const App *app, const char *key_id);                           /* key_id in _menu_keys */
void app_menu_state(App *app, const char *name, bool enabled);
bool app_parse_geometry(const char *geometry, int *w, int *h, int *x, int *y); /* the pattern of state_snapshot */
PyJson *app_state_snapshot(App *app);
bool app_save_state(App *app);
PyJson *app_restore_state(App *app, const PyJson *state); /* NULL: read state_path; returns what was applied */
void app_on_close(App *app);                          /* saves the state, then destroys the root */
int app_run_gui(const char *repo_root, int char_id);  /* run_gui */
```

What is ported, from `tools/move_editor/app.py`: the window lines of `__init__` (`:341-343`: the title `UMvSC2 Move Property & Hitbox Editor (mvc2-naomi-dc)`, `1580x940`, minsize 1200 by 740), the variables of `_init_vars` that the struct lists (`:472-481`, `:620-621`), `_mcmd`, `_menu_state` and `_build_menus` (`:947-1062`), `_build_ui` with five empty pages (`:1127-1160`), `_build_toolbar` without tooltips (`:1162-1204`), `_build_statusbar` without tooltips and `_mod_version` (`:1206-1227`), `_refresh_statusbar` for the character field (`:1116-1125`), `set_status`, `_on_theme` (`:911-932`), `set_theme` and `_on_root_focus_in` (`:934-941`), the window, theme, character and workspace parts of `state_snapshot`, `save_state` and `restore_state` (`:5600-5676`), the last three lines of `_on_close` (`:5562-5594`), `run_gui` (`:5703-5718`) and the arguments of `__main__.py` (`--repo DIR`, `--char ID` read as Python's `int(s, 0)`; a bad argument prints the usage and exits with 2).

A menu entry or button whose command belongs to a later stage calls one function that sets the status line to `Not built yet: <label>.` These work now: File > Quit, the five entries of View > Workspace, the three of View > Theme. `app_new` sets the character box and the status bar to character `00` without loading its data, and a remembered character sets the same three things.

Two points differ from a line-for-line port, both because the shell has no panels yet:
- `_on_theme` returns early in the Python while there is no canvas. In the shell it runs the two lines that reach the shell: `theme_recolor(th, ".")` (the menus are plain Tk widgets) and the write of `var_theme`.
- The Python editor also remembers `tree_search`, `inspector`, `folded` and `sashes`, and both editors share the state file. `app_restore_state` keeps those four keys as read (`state_kept`) and `app_state_snapshot` writes them back unchanged, so closing the shell does not drop what the Python editor remembered. Each later stage takes its key out of `state_kept` when it can apply it.

- [x] **Step 1: write the suite**, one withdrawn `Tkc` and `App` per case unless said. Port:
  - `LayoutShellTests.test_five_workspaces` and `test_menus_hold_the_toolbar_commands` (`tools/move_editor/test_layout_shell.py:50-59`);
  - `KeyTableTests.test_menus_show_every_accelerator` (`tools/move_editor/test_keyboard2.py:79-93`, with its walk `_menu_entries`, `:35-42`), the "a key without a menu entry" line (`:72`, with `app_menu_has_key`) and `test_menu_entries_run_their_commands` (`:95-101`);
  - `RememberedStateTests.test_a_fresh_editor_remembers_nothing_and_writes_nothing`, `test_a_damaged_state_file_leaves_the_editor_as_it_is`, `test_a_remembered_window_larger_than_the_screen_is_fitted`, `test_the_window_geometry_parser_reads_negative_positions` (`:680-747`; the patched `geometry` becomes a call of `app_parse_geometry("1500x900+-8+-8", ...)`), and of `test_state_round_trips_through_the_editor` (`:685-726`) the lines about the workspace, the theme, the character and the window. A withdrawn window does not report a requested size, and C has no `assert_any_call`: the case checks the `window` of the state `app_restore_state` returns (1500, 900, 55, 66) and that `wm geometry .` ends with `+55+66` after `tkc_update`.

  Add:

```c
/* test_the_window_and_the_status_bar */
TKC(tk, "wm", "title", ".");   CHECK_STR_EQ(tkc_result(tk), "UMvSC2 Move Property & Hitbox Editor (mvc2-naomi-dc)");
TKC(tk, "wm", "minsize", "."); CHECK_STR_EQ(tkc_result(tk), "1200 740");
CHECK_STR_EQ(tkc_var_get(tk, app->var_status), "Ready.");
CHECK_STR_EQ(tkc_var_get(tk, app->var_sb_dirty), "No unsaved changes");
CHECK_STR_EQ(tkc_var_get(tk, app->var_sb_char), "00: Ryu");
/* var_sb_version equals the text of <repo>/VERSION without its line end */

/* test_the_theme_menu_sets_the_theme */
app_set_theme(app, "dark");
CHECK(theme_is_dark(app->theme));
CHECK_STR_EQ(tkc_var_get(tk, app->var_theme), "dark");
CHECK_STR_EQ(tkc_var_get(tk, app->var_status), "Theme: dark.");
TKC(tk, app->menubar, "cget", "-background"); CHECK_STR_EQ(tkc_result(tk), "#202124");
app_set_theme(app, "light");
CHECK_STR_EQ(tkc_var_get(tk, app->var_status), "Theme: light.");

/* test_an_unported_command_says_so */
const char *menu; int index;
CHECK(app_menu_entry(app, "save", &menu, &index));
char idx[16]; snprintf(idx, sizeof idx, "%d", index);
TKC(tk, menu, "invoke", idx);
CHECK_STR_EQ(tkc_var_get(tk, app->var_status), "Not built yet: Save (C + BIN + backup).");

/* test_what_the_shell_cannot_apply_is_kept: all is the cleaned form of
   {"char": 1, "theme": "dark", "workspace": "Movelist", "tree_search": "jump", "inspector": "Knockback & Bounce",
    "folded": ["Look", "Sound"], "sashes": {"tree": 300, "inspector": 900, "dock": 500}} */
PyJson *got = app_restore_state(app, all);
CHECK(pyjson_equal(got, all));
CHECK_INT_EQ(app->char_id, 1);
CHECK_STR_EQ(tkc_var_get(tk, app->var_sb_char), "01: Zangief");
PyJson *snap = app_state_snapshot(app);
/* for each of "char", "theme", "workspace", "tree_search", "inspector", "folded", "sashes":
   pyjson_equal(the value in snap, the value in all) */

/* test_closing_never_fails_on_the_state_file */
app->state_path = util_path_join(test_tmp(), "no/such/folder/state.json");
CHECK(!app_save_state(app));
app_on_close(app);
CHECK(!TKC_TRY(tk, "winfo", "exists", "."));           /* the root is gone */
```

- [x] **Step 2: build; the suite fails to link.**
- [x] **Step 3: write `app_shell.c` and `main.c`.**
- [x] **Step 4: run** `<build>\move_editor_tests.exe` (all its suites). Expected: `0 failures`, no window. Then start the program once, hidden, to see that it runs and stays up: `Start-Process <build>\move_editor.exe -ArgumentList '--repo','<repo>' -WindowStyle Hidden -PassThru`, wait 3 s, check that the process is alive, stop it, and check that `tools/move_editor/editor_state.json` has the same hash as before the start.
- [x] **Step 5: report**, with the Python cases of the three test classes that wait for a later stage.
  Done: `e4a6101` (v0.6.24.58.0). The waiting cases are named in that commit's message: eleven of LayoutShellTests, the handlers and bindings of KeyTableTests with its two canvas-key cases, and the inspector and tree-search lines of the round trip.

### Task 7: the look check (the supervisor and the user)

- [x] **Step 1:** when the other lanes are quiet, the supervisor builds `tools/c/build` once and runs `tools/c/build/move_editor_tests.exe` once. Expected: `0 failures`. Done 2026-11-27 00:18 UTC on `e4a6101`: the build ended with exit 0 and no warning line; 4 suites, 899 checks, 0 failures (shell 688, theme 71, tkc 46, tkc_events 94).
- [x] **Step 2:** the supervisor starts `tools/c/build/move_editor.exe --repo .` without taking the focus, captures its window in light and in dark to PNG files in the scratchpad, and reads them. Done 00:20 UTC, with a made-up repository folder in the scratchpad instead of `--repo .`, so that the theme could be chosen through a state file and the user's `editor_state.json` was never the program's (its SHA-256 is unchanged). Each start was minimised, then shown without activation at the bottom of the window order and captured with PrintWindow; the foreground window was the same before and after all four starts. Light and dark are right (the title bar too), a start with a remembered zoomed window came up maximised when first shown, with the remembered character and workspace. One thing to look at in Step 3: in dark the menu bar stays white with black text.
- [x] **Step 3:** the user starts both editors (`tools/c/build/move_editor.exe --repo .` and `move_editor.bat`) and compares the fonts and sizes, the menus with their keys, the toolbar, the tabs, the status bar, light and dark, and the title bar in dark. The author confirmed the visual check and accepted the shell on 2026-11-27.
- [x] **Step 4:** the supervisor writes what differed and what was decided into the spec's "Risks" section, and writes the plan of the next stage (the small widgets). The findings before the user's look are in the spec's "Risks" (2026-11-27); the plan of the next stage is drafted from Nozzle's inventory of the six modules: `docs/superpowers/plans/2026-11-27-move-editor-c-widgets.md`. It is a draft and starts only on the user's word. The design records the author's acceptance.

## Who does what

Tasks 1 and 2: Nozzle, one after the other. Tasks 3 to 6: one worker at a time in `tools/c/editor/` (the first of Axle and Plug to finish its lane), in order. The other lanes configure their builds with `-DMVC2_EDITOR=OFF` from the commit of Task 3 on, so a half-written editor file cannot break them.
