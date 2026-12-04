/* code_timing: the C port of tools/move_editor/code_timing.py.
 *
 * CT1 holds the reader (the Python's lines 1-720, 1433-1462 and 1557-1617): the error slot and unknown_log, the routine's
 * preprocessor, the statement parser (CtNode), the constant evaluator and the text helpers the interpreter uses. CT2 adds
 * the interpreter and the answers. Names follow SDD/design-calc-values.md Part 8; the helpers that CT2 reads are in
 * code_timing_priv.h.
 *
 * Errors (Part 2): a function the Python lets raise returns a CtStatus, its value goes through an out parameter, and the
 * reason travels in code_timing_err. Python's ints are int64 here: a value past it stops the program (util_die), so a
 * difference from the Python is never silent. Recursion deeper than CT_MAX_RECURSION frames also stops the program, where
 * the Python would raise RecursionError (Part 10, question 8). */
#ifndef MVC2TOOLS_CODE_TIMING_H
#define MVC2TOOLS_CODE_TIMING_H

#include <stdbool.h>
#include <stdint.h>

#include "csrc.h"
#include "util.h"

/* ---- errors (Part 2) ---- */

typedef enum CtStatus {
    CT_OK = 0,
    CT_UNSUPPORTED, /* code_timing.Unsupported: code_timing_err.text */
    CT_NOEVAL,      /* code_timing._NoEval: never leaves code_timing_eval.c */
    CT_INTERNAL     /* a built-in exception: code_timing_err.cls ("ValueError") and .repr ("ValueError('...')") */
} CtStatus;

typedef struct CtErr {
    char *text;      /* the Unsupported's str() */
    const char *cls; /* a string literal, or NULL */
    char *repr;      /* the built-in exception's repr() */
} CtErr;
extern CtErr code_timing_err; /* set by the raise, cleared by the catch; malloc'ed strings */
void code_timing_err_clear(void);

/* Python's repr() of a str: single quotes unless the text holds a single quote and no double quote. Malloc'ed. */
char *code_timing_py_repr_str(const char *s);

/* ---- unknown_log (Part 4) ---- */

typedef struct CtLogLine {
    char *name; /* both malloc'ed, owned by the log */
    char *text;
} CtLogLine;
typedef VEC(CtLogLine) CtLog;
extern CtLog code_timing_unknown_log;
void code_timing_log(const char *name, const char *text); /* append copies */
void code_timing_log_clear(void);                        /* the tests' unknown_log.clear() */

/* ---- the build the reader keeps (BUILD_DEFINES, UNDEFINED) ---- */

typedef struct CtDefine {
    const char *name;
    int64_t value;
} CtDefine;
#define CODE_TIMING_N_BUILD_DEFINES 3
#define CODE_TIMING_N_UNDEFINED 1
extern const CtDefine CODE_TIMING_BUILD_DEFINES[CODE_TIMING_N_BUILD_DEFINES]; /* TARGET_DC 1, HOST_PORT 1, BUILD_DATE 20000529 */
extern const char *const CODE_TIMING_UNDEFINED[CODE_TIMING_N_UNDEFINED];      /* ROM_BOARD */

/* ---- statements (Node) ---- */

typedef enum CtKind {
    CTK_BLOCK,
    CTK_IF,
    CTK_WHILE,
    CTK_FOR,
    CTK_DO,
    CTK_SWITCH,
    CTK_CASE,
    CTK_DEFAULT,
    CTK_BREAK,
    CTK_CONTINUE,
    CTK_RETURN,
    CTK_GOTO,
    CTK_LABEL,
    CTK_EXPR,
    CTK_EMPTY
} CtKind;
/* The Python's kind string ("block", "if", ...). */
const char *code_timing_kind_name(CtKind k);

typedef struct CtNode CtNode;
typedef VEC(CtNode *) CtNodeVec;
struct CtNode {
    CtKind kind;
    int64_t line;
    char *text;  /* a condition, the expression, a case label; "" by default */
    CtNode *a;   /* the then-branch, a loop body, a switch body; NULL for None */
    CtNode *b;   /* the else-branch */
    CtNodeVec items;
};
void code_timing_node_free(CtNode *n); /* the node and everything below it; NULL is accepted */

/* parse_body: the routine's statements, a block node whose items are the statements. CT_UNSUPPORTED (with
 * code_timing_err.text) where the Python raises Unsupported; *out then is NULL. The caller owns the tree. */
CtStatus code_timing_parse_body(const CFunc *fn, CtNode **out);
/* _tree: parse_body cached by the CFunc's address, the refusal too. The same fn gives the same tree (an identity the
 * interpreter relies on); the cache owns it. A cached refusal sets code_timing_err.text to a copy again. */
CtStatus code_timing_tree(const CFunc *fn, const CtNode **out);
/* Drop the caches of _tree and _local_tables. Call it before freeing a CFunc that went through either, so that a later
 * CFunc at the same address cannot hit the old entry (the Python's cache holds the fn, so its ids are never reused). */
void code_timing_reader_caches_clear(void);
/* A number code_timing_reader_caches_clear changes (never 0): another cache keyed by a CFunc's address stores it beside
 * the entry and takes the entry only while it is unchanged, so it keeps the same contract. */
unsigned code_timing_reader_generation(void);

/* _params: the parameter names of fn->head. */
StrList code_timing_params(const CFunc *fn);
/* _local_tables: name -> StrList* (the first row of each table of the routine, [] when it has none), in the order of
 * csrc_parse_tables. Cached by the CFunc's address; the cache owns the map. It cannot fail (the Python raises nothing
 * there, Part 2); the status keeps the shape of the supervisor's ruling. */
CtStatus code_timing_local_tables(const CFunc *fn, const StrMap **out);

/* ---- expressions ---- */

/* _number: a C integer literal without its suffix, hexadecimal, octal (a leading 0) or decimal. False where the Python
 * raises ValueError (`08`); dies past int64. */
bool code_timing_number(const char *t, int64_t *out);

/* The lookup of evaluate: true with *out for a known name (an identifier, or `obj->field` without spaces), false for
 * None. */
typedef bool (*CtLookup)(void *ctx, const char *name, int64_t *out);
/* evaluate: true with *out when the value of the C expression is known, false for None. Never fails. */
bool code_timing_evaluate(const char *text, CtLookup lookup, void *ctx, int64_t *out);

/* parse_defines: `#define NAME number` lines of a source file, name -> SmapVal.i, in the Python dict's order. */
StrMap code_timing_parse_defines(const char *text);

/* ---- the answers (CT2, code_timing_answers.c) ----
 *
 * The maps the answers take: funcs is name -> CFunc* (parse_functions), tables name -> CTable* (parse_tables) or NULL
 * for None, consts name -> SmapVal.i or NULL. A refusal is logged in code_timing_unknown_log as the Python logs it. */

/* A (group, anim) pair; a NULL pointer is the Python's None. */
typedef struct CtAnim {
    int64_t group, anim;
} CtAnim;

/* InitStep. */
typedef struct CtInitStep {
    bool steps;
    int64_t line;
    char *func;
    char *why;
} CtInitStep;
char *code_timing_init_step_cite(const CtInitStep *s); /* "func:line", malloc'ed */
void code_timing_init_step_free(CtInitStep *s);       /* NULL is accepted */

/* init_step: NULL for None. */
CtInitStep *code_timing_init_step(const StrMap *funcs, const char *setter, const CtAnim *state, const StrMap *tables,
                                  const StrMap *consts);
/* handover_by_end: "end", "cond", "set" (static strings), or NULL for None. */
const char *code_timing_handover_by_end(const StrMap *funcs, const char *setter, const CtAnim *state, const StrMap *tables,
                                        const StrMap *consts);
/* bumps_on_end: 1 True, 0 False, -1 None. */
int code_timing_bumps_on_end(const StrMap *funcs, const char *name);
/* effect_init_step: NULL for None. */
CtInitStep *code_timing_effect_init_step(const StrMap *funcs, const CtAnim *state, const StrMap *tables, const StrMap *consts);

/* SpawnFlag. A prior stage is (mask, value or None). */
typedef struct CtSpawnPrior {
    int64_t mask;
    bool has_value;
    int64_t value;
} CtSpawnPrior;
typedef struct CtSpawnFlag {
    const char *kind; /* "rival", "type", "flag1", "prm", "end" */
    int64_t mask;
    bool late;
    int64_t line;
    char *func;
    bool has_value; /* false: value None */
    int64_t value;
    VEC(CtSpawnPrior) prior;
    bool same_anim;
} CtSpawnFlag;
/* spawn_flag: CT_OK with *out (NULL for None), or the status of what the Python lets escape (an Unsupported from
 * _end_arg, _flag_test or _prior_type_stages), with *out NULL. */
CtStatus code_timing_spawn_flag(const StrMap *funcs, const char *setter, const StrMap *tables, const StrMap *consts,
                                CtSpawnFlag **out);
void code_timing_spawn_flag_free(CtSpawnFlag *f); /* NULL is accepted */

/* SOURCE_ROOT: the repository whose src/ and include/ _repo_touches reads; calc_root(). */
const char *code_timing_source_root(void);

#endif
