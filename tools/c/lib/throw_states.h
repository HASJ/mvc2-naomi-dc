/* throw_states: tools/move_editor/throw_states.py, the throws of a character as the game runs them, read from src/s_plXX.c.
 *
 * `plXX_catch_ck` picks a throw number from the stance and the button, `plXX_catch_set` starts it and `plXX_catch` and
 * `plXX_hold` carry it through its other states. The module is a small statement interpreter over those routines, not a C
 * parser. It is ported with its quirks (see the Python's docstrings); where the C needs a choice the Python does not make, the
 * header says so below.
 *
 * Conventions: strings are malloc'ed and owned by the structure that holds them, each structure has a free function, and
 * `funcs` is the StrMap of csrc_parse_functions (name -> CFunc*), `defs` the StrMap of a character's constants (SmapVal.i).
 *
 * Differences from the Python, none of which the repo's sources reach:
 *   - `_int_tables` runs Python's `eval` on a table body. The C reads the same expression grammar for integers, nested lists and
 *     unary and binary integer operators, and stops the program (util_die) when `eval` would succeed with a value the C does
 *     not model (a float, a string, a tuple, a comparison, True, False or None). A body `eval` rejects (a name, a cast, a C
 *     number suffix) is skipped, as in the Python.
 *   - An integer that does not fit 64 bits stops the program, as util.h says.
 *   - A `case` label with no `:` makes Python raise ValueError out of the call; the C stops the program. */
#ifndef MVC2TOOLS_THROW_STATES_H
#define MVC2TOOLS_THROW_STATES_H

#include <stdbool.h>
#include <stdint.h>

#include "util.h"

#define THROW_CHAR_CATCH 15 /* CHAR_CATCH: the animation group of the throws (`Char_Catch`) */

typedef struct {
    const char *stance; /* "ground", "crouch" or "air" (a string literal) */
    const char *button; /* "HP" or "HK" (a string literal) */
} ThrowInput;

typedef struct {
    int64_t group, anim;
} ThrowState;

/* ThrowSpec. `command` is "" for none. */
typedef struct {
    int64_t catch_no;
    VEC(ThrowInput) inputs; /* (stance kind, button) that start it */
    char *command;          /* a command throw's notation */
    VEC(ThrowState) states; /* the `Char_Catch` states, in numeric order */
    VEC(int64_t) atck_nos;  /* the hit rows it gives the opponent */
    StrList why;
    bool partial;           /* a routine could not be followed: states of another throw may be listed */
    StrList setters;        /* a special or hyper that sets this number itself: its routines */
    StrList hands_to;       /* the specials a setter hands the fighter to */
} ThrowSpec;
typedef VEC(ThrowSpec) ThrowSpecVec;

/* A command throw: `(notation, function)` of the Python's `command_funcs`. */
typedef struct {
    const char *command;
    const char *func;
} ThrowCommand;

/* ThrowSpec.stances: the stances of `inputs` in the order ground, crouch, air. Returns the count (at most 3). */
size_t throw_states_stances(const ThrowSpec *s, const char *out[3]);
/* ThrowSpec.buttons(stance): the buttons of `inputs` for that stance in the order HP, HK. Returns the count (at most 2). */
size_t throw_states_buttons(const ThrowSpec *s, const char *stance, const char *out[2]);

/* extract_throw_specs(funcs, defs, char_id, command_funcs, text). `text` may be NULL for "". The specs come back sorted by
 * catch_no. Free them with throw_states_specs_free. */
ThrowSpecVec throw_states_extract_throw_specs(const StrMap *funcs, const StrMap *defs, int char_id, const ThrowCommand *cmds,
                                              size_t ncmds, const char *text);
void throw_states_specs_free(ThrowSpecVec *v);

typedef VEC(int64_t) ThrowAnimVec;
/* extract_chain_states(funcs, defs, func, case, group, text): sorted without repeats. `text` may be NULL for "". Free the
 * result with VEC_FREE. */
ThrowAnimVec throw_states_extract_chain_states(const StrMap *funcs, const StrMap *defs, const char *func, int64_t case_no, int64_t group,
                                               const char *text);

#endif
