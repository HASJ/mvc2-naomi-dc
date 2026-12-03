/* routine_run_float: the C port of tools/move_editor/routine_run_float.py, the float stage of the routine run.
 *
 * Part A (this header's first half, routine_run_float.c): the parts that call no method of the machine: the float32
 * rounding (f32, Dbl as CV_DBL), the literals, the float members of the work header, the FMAC list, the float tables of a
 * character's file (float_structs, tables_in, _file_tables) and their references (FArr, FPtr, FStruct on RR1's RrfRef),
 * which expressions touch a float (touches_float), and the arithmetic (arith, compare, to_int). Part B (the evaluator,
 * routine_run_float_eval.c) runs on the machine of RR2.
 *
 * Every function that can raise in the Python returns an RrStatus: RS_UNKNOWN for rrf._unknown (routine_run_err.why), and
 * RS_INTERNAL for a built-in exception the stage does not catch (routine_run_err.cls). A caller sets calc_root_set first. */
#ifndef MVC2TOOLS_ROUTINE_RUN_FLOAT_H
#define MVC2TOOLS_ROUTINE_RUN_FLOAT_H

#include <stdbool.h>
#include <stdint.h>

#include "calc_core.h"
#include "routine_run.h"
#include "util.h"

#define RRF_MAX_DIMS 4 /* RrfRef.dims holds four; a table with more stops the program (no table of the source has more) */

typedef enum {
    RRF_MT_FLOAT = 0,
    RRF_MT_S8,
    RRF_MT_U8,
    RRF_MT_S16,
    RRF_MT_U16,
    RRF_MT_S32,
    RRF_MT_U32
} RrfMemberType;

typedef struct RrfStructDef {
    StrList members;
    uint8_t *types; /* RrfMemberType per member, length members.n */
} RrfStructDef;

/* FTable: a float or typed-struct table of the file. items are the item texts in C's row order; members is the struct's
 * member names (has_members false for a plain float table); member_types holds RrfMemberType per member when non-NULL
 * (else all float unless integer_bits is set); values is index -> CV_F32/CV_INT, made on first read (Part B). */
typedef struct RrfTable {
    CalcSym name;
    StrList items;
    int ndims;
    int32_t dims[RRF_MAX_DIMS];
    bool has_members;
    bool automatic_readonly; /* preview-local constant initializer, no escaping pointer */
    unsigned integer_bits; /* reviewed homogeneous signed integer struct table */
    StrList members;
    uint8_t *member_types;
    CalcIntMap *values;
} RrfTable;
typedef VEC(RrfTable *) RrfTableList;

/* FTable.stride: the member count of a struct table, else 1. */
int64_t rrf_stride(const RrfTable *t);

/* ---- numbers ---- */

/* f32(x): x rounded to float32. RS_UNKNOWN for a NaN or an infinity, and for a value past float32's range. */
RrStatus rrf_f32(double x, float *out);
/* literal(text): CV_F32 for a literal with f or F (after the l and L are stripped), else CV_DBL. RS_INTERNAL ValueError for a
 * text float() refuses. */
RrStatus rrf_literal(const char *text, CalcVal *out);
/* _num(v): RS_OK for None, an int or a float, else RS_UNKNOWN. */
RrStatus rrf_num(CalcVal v);
/* arith(op, a, b): a op b with C's types; *out is CV_NONE when a side is None. */
RrStatus rrf_arith(const char *op, CalcVal a, CalcVal b, CalcVal *out);
/* compare(op, a, b): an int 0 or 1, or None; RS_INTERNAL KeyError for an operator outside the six. */
RrStatus rrf_compare(const char *op, CalcVal a, CalcVal b, CalcVal *out);
/* to_int(v): a float truncated toward zero (RS_UNKNOWN outside [-2^31, 2^31)); any other value as it is. */
RrStatus rrf_to_int(CalcVal v, CalcVal *out);
/* float(a) of an int: exact up to 2^53; a larger int stops the program (the stage's ints are far below it). */
double rrf_int_to_double(int64_t a);
/* The double a CV_F32 or CV_DBL holds (float(v)). */
double rrf_as_double(CalcVal v);

/* ---- names ---- */

/* float_members(): the Float and VEC3 members of include/pl_work.h, with "<vec>.x" .y .z for a VEC3. Cached; never free. */
const CalcSet *rrf_float_members(void);
/* fmac_routines(stem): the routines of ports/port/data/fmac_dc.tsv whose stem is stem; {"*"} when the file is missing.
 * Cached per stem; never free. */
const CalcSet *rrf_fmac_routines(const char *stem);
/* _is_float_name(name). */
bool rrf_is_float_name(const char *name);

/* ---- tables ---- */

/* _dim(text): 1 with *out for a number, 0 for an empty text (None), -1 for a text outside [\d\s*+()-]+ (the Python's
 * ValueError). A text that passes the pattern and is not an integer expression stops the program (Python's SyntaxError). */
int rrf_dim(const char *text, int64_t *out);
/* float_structs(text): struct name -> StrList * of its member names (malloc'ed), in the dict's order. Free with
 * rrf_structs_free. */
StrMap rrf_float_structs(const char *text);
void rrf_structs_free(StrMap *structs);
/* General scalar struct definitions (Float and sized integer fields) and tables using them, plus anonymous struct
 * tables (`static struct { ... } name[] = { ... };`). */
StrMap rrf_typed_structs(const char *text);
void rrf_typed_structs_free(StrMap *structs);
StrMap rrf_typed_tables_in(const char *text, const StrMap *typed_structs);
StrMap rrf_anon_struct_tables(const char *text);
/* tables_in(text, structs): table name -> RrfTableList * (malloc'ed, with malloc'ed tables), in the dict's order. Free with
 * rrf_tables_free. */
StrMap rrf_tables_in(const char *text, const StrMap *structs);
void rrf_tables_free(StrMap *tables);
/* _file_tables(char_id): the float structs and tables of src/s_pl<id>.c and include/pl<id>_def.h. Cached for the process. */
typedef struct RrfFileTables {
    StrMap structs; /* name -> StrList * */
    StrMap tables;  /* name -> RrfTableList * */
} RrfFileTables;
const RrfFileTables *rrf_file_tables(int char_id);
/* header_inline_table(char_id, fn): the table of an inline function of include/pl<id>_def.h whose whole body is one
 * static const table and `return &TABLE[param] ;` (include/pl03_def.h:70-78 pl03_aim), else NULL. Cached for the
 * process. */
const RrfTable *rrf_header_inline_table(int char_id, const char *fn);

/* ---- references into tables (FArr, FPtr, FStruct) ---- */

/* A new reference in arena a (dims ignored for an FPtr or FStruct). */
RrfRef *rrf_ref_new(CalcArena *a, const RrfTable *t, int64_t off, int ndims, const int32_t *dims);
CalcVal rrf_val_farr(const RrfRef *r);
CalcVal rrf_val_fptr(const RrfRef *r);
CalcVal rrf_val_fstruct(const RrfRef *r);
/* FArr(t, 0, t.dims) in arena a. */
CalcVal rrf_table_arr(CalcArena *a, const RrfTable *t);
/* FArr.decay: an FPtr, RS_UNKNOWN when more than one dimension is left. */
RrStatus rrf_decay(CalcArena *a, const RrfRef *arr, CalcVal *out);
RrStatus rrf_preview_local_table(RrMachine *m, const char *text, CalcMap *vars);
/* FPtr.moved(k). */
CalcVal rrf_moved(CalcArena *a, const RrfRef *p, int64_t k);

/* ---- which expressions are float ones ---- */

/* _float_vars(vars): the set in vars["$float"], NULL when there is none or it is empty. vars may be NULL for {}. */
const CalcSet *rrf_float_vars(const CalcMap *vars);
/* _is_float_value(v). */
bool rrf_is_float_value(CalcVal v);
/* touches_float(n, vars, tables): tables is name -> RrfTable * (NULL for ()), vars may be NULL for {}. */
bool rrf_touches_float(const RrExpr *n, const CalcMap *vars, const StrMap *tables);
/* lw->name of an effect own area whose file declares name as an integer (routine_run_float.c). */
bool rrf_own_int_member(const RrExpr *n, const CalcMap *vars);
/* lw->name of an effect own area whose file declares name a VEC3 (routine_run_float.c). */
bool rrf_own_vec3_member(const RrExpr *n, const CalcMap *vars);
/* _pure(n). */
bool rrf_pure(const RrExpr *n);

/* ---- part B: the floats of a work, the evaluator and the hooks (routine_run_float_eval.c) ---- */

/* floats(m, w): w->floats, made on the first use (the fighter's start: ground_y, and pos.y, spd.y, acc.y on the ground). */
CalcMap *rrf_floats(RrMachine *m, RrWork *w);
/* fget: CV_NONE where the run does not hold the float; fset: v rounded to float32 (CV_NONE for None). */
CalcVal rrf_fget(RrMachine *m, RrWork *w, const char *name);
RrStatus rrf_fset(RrMachine *m, RrWork *w, const char *name, CalcVal v);
/* Preview-only first airborne tick from the actual neutral-jump tables. */
RrStatus rrf_preview_dir_move(RrMachine *m, CalcVal fighter, CalcVal speed);
RrStatus rrf_preview_jump_start(RrMachine *m, const char *source_root, unsigned direction);
RrStatus rrf_preview_jump_to_height(RrMachine *m, float height);
/* An air special's preview (RR_PREVIEW_JUMP_PEAK): after rrf_preview_jump_start(.., 0) and the fight camera's round
 * start, play the neutral jump's rising frames (the fighter and the camera) up to the top frame. */
RrStatus rrf_preview_jump_to_peak(RrMachine *m);
/* float_tables(m, fn): name -> RrfTable *, the routine's own tables over the file's tables named once. fn may be NULL.
 * Cached for the process. */
const StrMap *rrf_float_tables(RrMachine *m, const CFunc *fn);
/* FTable.value(m, i) (cached in t->values), FStruct.member(m, name) and element(m, tab, off). */
RrStatus rrf_table_value(RrMachine *m, RrfTable *t, int64_t i, CalcVal *out);
RrStatus rrf_struct_member(RrMachine *m, const RrfRef *s, const char *name, CalcVal *out);
RrStatus rrf_element(RrMachine *m, RrfTable *t, int64_t off, CalcVal *out);
/* float_expr, the Hooks.expr entry: *taken false where it declines. */
RrStatus rrf_float_expr(RrMachine *m, const char *text, CalcMap *vars, const CFunc *fn, bool *taken, CalcVal *out);
/* is_special(m). */
bool rrf_is_special(RrMachine *m);
/* install(h). */
void routine_run_float_install(RrHooks *h);

/* Original Naomi sine continued fraction, shared with reviewed damage motion. */
float rrf_preview_nlsin(uint16_t angle);

#endif
