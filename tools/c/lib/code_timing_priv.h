/* code_timing_priv.h: the private names of code_timing that another file of the module uses (Part 8, rule 3).
 * CT1 fills the reader's part; CT2 adds the interpreter's. */
#ifndef MVC2TOOLS_CODE_TIMING_PRIV_H
#define MVC2TOOLS_CODE_TIMING_PRIV_H

#include <stdbool.h>
#include <stdint.h>

#include "code_timing.h"
#include "pyre.h"
#include "util.h"

/* ---- constants (ct 604-614) ---- */

#define CT_MAX_STATES 4000
#define CT_MAX_STEPS 400000
#define CT_MAX_DEPTH 8
#define CT_MAX_LOOP 64
#define CT_OBJ "O"
#define CT_N_ASSIGN_OPS 10
extern const char *const CT_ASSIGN_OPS[CT_N_ASSIGN_OPS]; /* "<<=" ">>=" "+=" "-=" "*=" "/=" "%=" "&=" "|=" "^=" */
#define CT_N_KEYWORDS 7
extern const char *const CT_KEYWORDS[CT_N_KEYWORDS]; /* if while for switch return sizeof case */
#define CT_N_ENGINE_CALLS 4
extern const char *const CT_ENGINE_CALLS[CT_N_ENGINE_CALLS]; /* pl_char_move pl_char_set pl_char_set2 pl_char_move2 */
bool ct_is_keyword(const char *name);
bool ct_is_engine_call(const char *name);

/* The C recursion this module allows before it stops the program; Python's limit is 1000 frames. */
#define CT_MAX_RECURSION 900

/* ---- the error slot ---- */

/* Raise Unsupported(text): sets code_timing_err.text (formatted) and returns CT_UNSUPPORTED. */
CtStatus ct_unsupported(const char *fmt, ...) UTIL_PRINTF(1, 2);
/* Raise a built-in exception: sets code_timing_err.cls and .repr = cls(repr(msg)), returns CT_INTERNAL. */
CtStatus ct_internal(const char *cls, const char *msg);

/* ---- the regexes ---- */

PyRe *ct_word_re(void);       /* _WORD_RE */
PyRe *ct_tok_re(void);        /* _TOK_RE */
PyRe *ct_lv_re(void);         /* _LV_RE */
PyRe *ct_id_re(void);         /* _ID_RE */
PyRe *ct_call_re(void);       /* _CALL_RE */
PyRe *ct_end_re(void);        /* _END_RE */
PyRe *ct_ptr_cast_re(void);   /* _PTR_CAST_RE */
PyRe *ct_alias_name_re(void); /* _ALIAS_NAME_RE */

/* ---- the reader's helpers ---- */

/* _param_names. */
StrList ct_param_names(const char *text);
/* _tokens: false where the Python raises _NoEval. */
bool ct_tokens(const char *text, StrList *out);
/* _split_top(text, sep). */
StrList ct_split_top(const char *text, char sep);
/* _match_close: CT_UNSUPPORTED "unbalanced brackets" when no bracket closes. */
CtStatus ct_match_close(const char *text, int64_t i, int64_t *out);
/* _unparen and _strip_ptr_cast: malloc'ed text; CT_UNSUPPORTED from _match_close. */
CtStatus ct_unparen(const char *t, char **out);
CtStatus ct_strip_ptr_cast(const char *text, char **out);
/* _paren_segments. */
StrList ct_paren_segments(const char *text);
/* `is_obj(name)` of _refuse_alias. */
typedef bool (*CtIsObj)(void *ctx, const char *name);
/* _refuse_alias: CT_OK, or CT_UNSUPPORTED when the fighter is copied into a name. */
CtStatus ct_refuse_alias(const char *text, CtIsObj is_obj, void *ctx, bool deep);
/* _leaves. */
bool ct_leaves(const CtNode *n);
/* _end_arg: *out malloc'ed, or NULL for None. */
CtStatus ct_end_arg(const char *text, char **out);
/* _top_index and _colon_of: -1 for none. */
int64_t ct_top_index(const char *text, char ch);
int64_t ct_colon_of(const char *text, int64_t q);
/* _split_op. */
StrList ct_split_op(const char *text, const char *op);

/* _split_assign: the (left side, operator) pairs and the last part. */
typedef struct CtAssignPart {
    char *lv;
    char *op; /* "" for a plain `=` */
} CtAssignPart;
typedef struct CtAssign {
    VEC(CtAssignPart) lvs;
    char *rhs;
} CtAssign;
CtAssign ct_split_assign(const char *text);
void ct_assign_free(CtAssign *a);

/* ---- the reader's internals used by the evaluator file ---- */

/* _directive_value: CT_OK with *out, or CT_UNSUPPORTED. */
CtStatus ct_directive_value(const char *expr, bool *out);

/* _preprocess: the lines the build compiles. The texts point into the CFunc's lines (not copied). */
typedef struct CtPLine {
    int64_t line;
    const char *text;
} CtPLine;
typedef VEC(CtPLine) CtPLineVec;
/* CT_OK with *out (free with VEC_FREE), or CT_UNSUPPORTED with *out empty. */
CtStatus ct_preprocess(const CLineVec *lines, CtPLineVec *out);

#endif
