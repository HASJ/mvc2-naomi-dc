/* nml_cancels: tools/move_editor/nml_cancels.py, the per-move normal-into-normal cancel rules (the region between
 * NML_CANCEL_RULES_BEGIN and NML_CANCEL_RULES_END of src/pl_com.c).
 *
 * A rule says: when src (an atck_no) of a character hits or is blocked, the player may cancel it into the normal(s)
 * named by tgt (NML_TGT( stance, button, strength )) pressed with a stick direction in dirs. A source with a rule is a
 * whitelist; one with none keeps its chain_tbl.
 *
 *  - nml_cancels_read_rules / nml_cancels_set_rules read and rewrite the region. set_rules replaces one character's
 *    rows and keeps the other rows byte for byte; it is the src_stage op SrcOp("nml", ...) (nml_cancels_apply_change).
 *  - nml_cancels_normals lists a character's normals (the eighteen plain ones, atck_no 0x00..0x11, then the command
 *    normals of frame_data_extract_command_normals), the candidate sources and targets alike.
 *  - nml_cancels_names_for / nml_cancels_rules_from_names turn a rule into the normals it allows and back.
 *  - nml_cancels_warnings reports what a rule set cannot do.
 *
 * A function that can fail returns false with *err set (free it with src_patch_err_free); err->type is the class the
 * Python raises: "SrcPatchError", or "ValueError", "KeyError", "IndexError" and "OSError" for what the Python lets
 * escape, with str(exception) as the message. The texts are the Python's. A path is str(Path(root) / "src" /
 * "pl_com.c") (backup_git_path_join).
 *
 * The file is read as bytes and decoded as Python's decode("utf-8", errors="replace") does it (every ill-formed
 * sequence becomes U+FFFD, one per maximal subpart), and set_rules writes the decoded text back in UTF-8, as the
 * Python does. Differences from the Python:
 *  - the text is matched as bytes: a non-ASCII space, letter, digit or line break (U+0085, U+00A0, U+2028 ...) that
 *    Python's str.strip, str.splitlines, \s, \w and \d take is not one here (pl_com.c is ASCII);
 *  - a pl_com.c that holds a NUL byte stops the program (the C strings cannot hold it);
 *  - a file that exists and cannot be read gives OSError "[Errno 13] Permission denied: 'PATH'", and a failed write
 *    OSError "[Errno 13] Permission denied: 'PATH'", the texts Python gives for a directory or a locked file but not
 *    for every other OSError;
 *  - a ValueError of int() shows the repr of the text cut to 200 bytes, where Python cuts it to 200 characters;
 *  - nml_cancels_normals (and sources, expand_sources, names_for and rules_from_names through it) reads the move
 *    names of every character from ROOT/include (frame_data_move_names), where the Python reads them from the repo it
 *    runs in: a ROOT without every include/plXX_def.h, such as a staging mirror that holds only one character's
 *    files, stops the program where the Python answers (the suite's temp_repo copies all the headers for that).
 * In the inputs, the srcs of nml_cancels_rules_from_names are distinct (the keys of the Python's dict). */
#ifndef MVC2TOOLS_NML_CANCELS_H
#define MVC2TOOLS_NML_CANCELS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "src_patch.h"
#include "util.h"

/* ---- the encoding shared with src/pl_com.c ---- */

extern const char *const nml_cancels_stances[3];     /* STANCES: stand, crouch, jump */
extern const char *const nml_cancels_stance_syms[3]; /* STANCE_SYMS: NML_STAND, NML_CROUCH, NML_AIR */
extern const char *const nml_cancels_pk_syms[2];     /* PK_SYMS: NML_P, NML_K */
extern const char *const nml_cancels_level_syms[3];  /* LEVEL_SYMS: NML_L, NML_M, NML_H */
#define NML_CANCELS_LEVELS "LMH"

#define NML_CANCELS_DIR_N 0x01 /* a bit per direction class (nml_dir_cls) */
#define NML_CANCELS_DIR_F 0x02
#define NML_CANCELS_DIR_B 0x04
#define NML_CANCELS_DIR_U 0x08
#define NML_CANCELS_DIR_D 0x10
#define NML_CANCELS_DIR_ANY 0x1F
#define NML_CANCELS_GROUND_DIRS (NML_CANCELS_DIR_N | NML_CANCELS_DIR_F | NML_CANCELS_DIR_B)

typedef struct {
    const char *sym;
    int64_t bit;
} NmlDirSym;
extern const NmlDirSym nml_cancels_dir_syms[5]; /* DIR_SYMS, in the Python's order */

/* tgt_value: NML_TGT( stance, pk, level ), the shared atck_no of the plain normal. */
int64_t nml_cancels_tgt_value(int64_t stance, int64_t pk, int64_t level);
/* tgt_parts: (tgt // 6, (tgt % 6) // 3, tgt % 3), with Python's floor division. */
void nml_cancels_tgt_parts(int64_t tgt, int64_t *stance, int64_t *pk, int64_t *level);

/* ---- rules ---- */

/* NmlRule: src may cancel into the normal tgt pressed with a stick direction in dirs. The Python's defaults are dirs
 * NML_CANCELS_DIR_ANY and comment "" (NULL here). In a list this module returns, comment is malloc'ed and owned by
 * the list. */
typedef struct {
    int64_t src, tgt, dirs;
    char *comment;
} NmlRule;
typedef VEC(NmlRule) NmlRuleVec;
void nml_cancels_rules_free(NmlRuleVec *v);

/* {pl_type: [rule, ...]}: one entry per character, in the order of their first row. */
typedef struct {
    int64_t pl_type;
    NmlRuleVec rules;
} NmlCharRules;
typedef VEC(NmlCharRules) NmlRuleMap;
void nml_cancels_rule_map_free(NmlRuleMap *m);
/* map.get(pl_type): NULL when the character has no row. */
const NmlRuleVec *nml_cancels_rules_of(const NmlRuleMap *m, int64_t pl_type);

/* read_rules: every row between the markers of src/pl_com.c; *out is initialised here (a caller that reuses one frees
 * it first), and empty when the file does not exist, when the region is empty, and on false. */
bool nml_cancels_read_rules(const char *root, NmlRuleMap *out, SrcPatchErr *err);
/* format_rule: the row set_rules writes, malloc'ed in *out (NULL on false). */
bool nml_cancels_format_rule(int64_t pl_type, const NmlRule *rule, char **out, SrcPatchErr *err);
/* set_rules: character char_id's rows become rules (a rule with dirs 0 is dropped); every other row stays as it is.
 * *written is cleared first and holds the path when the file changed, else nothing. Nothing is written on false. */
bool nml_cancels_set_rules(const char *root, int64_t char_id, const NmlRule *rules, size_t n_rules, StrList *written,
                           SrcPatchErr *err);
/* apply_change: what a staged SrcOp("nml", "rules", rules=...) runs (set_rules). */
bool nml_cancels_apply_change(const char *root, int64_t char_id, const NmlRule *rules, size_t n_rules,
                              StrList *written, SrcPatchErr *err);
/* files_for: ["src/pl_com.c"]. */
StrList nml_cancels_files_for(void);

/* ---- the normals of a character ---- */

typedef VEC(int64_t) NmlI64Vec;

/* Normal: a move a rule can start from or lead to. */
typedef struct {
    char *name;                 /* 5HP, 2LK, j.MK, 6+HP, j.8HK (malloc'ed) */
    int64_t stance, pk, level;  /* 0 stand, 1 crouch, 2 jump; 0 punch, 1 kick; 0 L, 1 M, 2 H */
    int64_t dirs;               /* the direction classes that give this normal */
    NmlI64Vec atck_nos;         /* the records it runs, in order (6+HP is 0x12, then 0x13) */
    bool command;
} NmlNormal;
typedef VEC(NmlNormal) NmlNormalVec;
void nml_cancels_normals_free(NmlNormalVec *v);
/* Normal.tgt */
int64_t nml_cancels_normal_tgt(const NmlNormal *n);
/* Normal.button (LEVELS[level] + "PK"[pk]) in out; false where the Python raises IndexError. */
bool nml_cancels_normal_button(const NmlNormal *n, char out[3]);

/* normals: the eighteen plain normals, then the command normals, with the direction classes each one is reached by.
 * A plain normal takes every class no command normal of the same stance, button and strength takes. */
NmlNormalVec nml_cancels_normals(const char *root, int64_t char_id);
/* sources: the moves a rule can start from (the same list). */
NmlNormalVec nml_cancels_sources(const char *root, int64_t char_id);
/* source_of: the first record of a normal, else its tgt. */
int64_t nml_cancels_source_of(const NmlNormal *n);
/* expand_sources: every atck_no a rule from src is written for (each hit of a multi-hit move), else [src]. */
NmlI64Vec nml_cancels_expand_sources(const char *root, int64_t char_id, int64_t src);

/* ---- rules <-> the names the panel shows ---- */

/* names_for: the names of the normals the rule allows. */
StrList nml_cancels_names_for(const char *root, int64_t char_id, const NmlRule *rule);

/* One entry of rules_from_names' {source: [target names]}. */
typedef struct {
    int64_t src;
    const char *const *names;
    size_t n_names;
} NmlAllowed;
/* rules_from_names: the rows of the sources in src order; *out is initialised here (a caller that reuses one frees it
 * first) and empty on false (a name that is not a normal of the character: SrcPatchError). */
bool nml_cancels_rules_from_names(const char *root, int64_t char_id, const NmlAllowed *allowed, size_t n_allowed,
                                  NmlRuleVec *out, SrcPatchErr *err);
/* warnings: what a rule set cannot do as written; *out is initialised here (a caller that reuses one frees it first)
 * and empty on false. */
bool nml_cancels_warnings(const char *root, int64_t char_id, const NmlRule *rules, size_t n_rules, StrList *out,
                          SrcPatchErr *err);

#endif
