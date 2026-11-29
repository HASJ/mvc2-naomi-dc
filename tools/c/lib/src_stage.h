/* src_stage: tools/move_editor/src_stage.py, the editor's changes to the game's C source (assist moves, entry offsets,
 * assist types, timer lengths, character properties, normal cancel rules) staged until Save.
 *
 * The writers of src_patch, char_props and nml_cancels change a file on disk at once and make no backup. A SrcStage
 * keeps the edits as a list of SrcOps and applies each one to a private mirror of the few source files the writers and
 * readers use (src_stage_stage_files). The mirror checks an edit at once (a refusal returns false and stages nothing),
 * gives the panel the values as they will be after Save (src_stage_assists, _timers, _unison_entries, _properties,
 * _type_names), and is rebuilt from the real files plus a list of ops, which is how Undo and Redo work. Save calls
 * src_stage_preflight (the ops must still apply to a fresh copy of the real files), backs up src_stage_backup_files,
 * then src_stage_commit replays the ops on the real source with the same writers.
 *
 * The mirror is a new folder named "mvc2_src_plXX_" plus eight characters (tempfile.mkdtemp's prefix and alphabet) in
 * the system's temporary folder, or in the folder src_stage_set_temp_dir names (the tests use test_tmp()). The mirrors
 * not closed are removed when the program exits (atexit), as the Python's _remove_mirrors does. Every error text is the
 * Python's. Differences from the Python:
 *  - the value of an "offset", "type" or "timer" op is an int (CHAR_PROPS_INT): a float there stops the program,
 *    where the Python hands it to the writer;
 *  - a mirror that cannot be made or a file that cannot be copied gives err->type "OSError" with "cannot create PATH"
 *    or "cannot copy PATH", where the Python raises the OSError of mkdtemp or copyfile;
 *  - commit returns false at the first op that fails, with the files written before it in *written; the Python raises
 *    and its list is lost;
 *  - the readers of the mirror stop the program where frame_data's do (a missing src/sel_light.c, for one);
 *  - the mirror also holds a copy of every include/plXX_def.h of the root (ids 0x00 to 0x3a), which stage_files does
 *    not list: frame_data's C move names read the headers of all 59 characters under the root they are given, where
 *    the Python reads those of its own tree, so the C readers stop on a mirror without them. */
#ifndef MVC2TOOLS_SRC_STAGE_H
#define MVC2TOOLS_SRC_STAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "char_props.h"
#include "frame_data.h"
#include "nml_cancels.h"
#include "src_patch.h"
#include "util.h"

/* KINDS: assist, unison, counter, offset, type, timer, prop, nml */
#define SRC_STAGE_N_KINDS 8
extern const char *const src_stage_kinds[SRC_STAGE_N_KINDS];

/* SrcOp: one staged change. key is the assist slot (alpha, beta, gamma), the move macro of a timer, the id of a
 * character property or constant (char_props), or "rules" for an nml op. NULL macro, an unset level or entry, no value
 * and no rules are the Python's None. The strings and rules are the caller's; a stage keeps copies of its own. */
typedef struct {
    const char *kind;
    const char *key;
    const char *macro;     /* assist / unison / counter: the move (a plXX_sp_* name) */
    SrcPatchOpt level;     /* assist / unison / counter: atck_level */
    SrcPatchOpt entry;     /* unison: the entry of a slot that picks among several hypers (Silver Samurai) */
    bool has_value;        /* offset, type (sel_type_name index), timer frames or a property */
    CharPropsNum value;
    bool twin;             /* assist / unison: change the twin routine in the same write (default true) */
    bool has_rules;        /* nml: the character's whole rule list */
    const NmlRule *rules;
    size_t n_rules;
} SrcOp;

/* SrcOp(kind, key) with the Python's defaults */
#define SRC_OP(kind_, key_)                                                                                          \
    ((SrcOp){(kind_), (key_), NULL, SRC_PATCH_NONE, SRC_PATCH_NONE, false, CHAR_PROPS_INT(0), true, false, NULL, 0})

/* describe(), malloc'ed: "offset beta value=77", "unison gamma macro=pl2f_sp_homura entry=3", "nml rules 4 rule(s)" */
char *src_stage_op_describe(const SrcOp *op);

/* run_op: apply op to the source under root with the matching writer. *written is cleared first and holds the files
 * written; false with *err set where the Python raises. */
bool src_stage_run_op(const char *root, int64_t char_id, const SrcOp *op, StrList *written, SrcPatchErr *err);

/* stage_files: the repo-relative files the writers change and the readers need for one character, each once */
StrList src_stage_stage_files(int64_t char_id);

/* The folder new mirrors are made in; NULL (the default) is the system's temporary folder. The string is copied. */
void src_stage_set_temp_dir(const char *dir);

/* A staged op, owning its strings and rules. */
typedef struct {
    SrcOp op;
    char *kind, *key, *macro;
    NmlRule *rules;
} SrcStageOp;
typedef VEC(SrcStageOp) SrcStageOpVec;

typedef struct {
    char *repo_root;
    int64_t char_id;
    char *mirror;            /* the mirror folder; NULL once closed */
    SrcStageOpVec ops;       /* the staged ops, in order: ops.v[i].op is the SrcOp */
    StrList touched;         /* the set of repo-relative files ("src/chrdef.c") the ops changed */
} SrcStage;

SrcStageOpVec src_stage_ops_copy(const SrcStageOp *ops, size_t n);
void src_stage_ops_free(SrcStageOpVec *ops);
bool src_stage_ops_equal(const SrcStageOp *a, size_t na, const SrcStageOp *b, size_t nb);

/* SrcStage(repo_root, char_id): a new mirror with copies of the stage files that exist. False with *err on failure. */
bool src_stage_open(SrcStage *st, const char *repo_root, int64_t char_id, SrcPatchErr *err);
/* reset: copy the real files into a new mirror and replay ops (n 0: drop every staged edit). ops may be st's own.
 * On failure the old mirror and staged ops are preserved; on success the new stage replaces the old one. */
bool src_stage_reset(SrcStage *st, const SrcOp *ops, size_t n, SrcPatchErr *err);
/* close: remove the mirror and free the stage. */
void src_stage_close(SrcStage *st);

/* apply: stage op on the mirror. A refusal returns false and stages nothing; an op that changes nothing leaves
 * *written empty and is not kept. */
bool src_stage_apply(SrcStage *st, const SrcOp *op, StrList *written, SrcPatchErr *err);

/* What the panel shows, read from the mirror (out cleared first where the reader clears it). */
void src_stage_assists(const SrcStage *st, FdAssists *out);
void src_stage_timers(const SrcStage *st, FdTimers *out);
void src_stage_unison_entries(const SrcStage *st, FdPersonalSites *out);
bool src_stage_properties(const SrcStage *st, CharProps *out, SrcPatchErr *err);
void src_stage_type_names(const SrcStage *st, StrList *out);

/* backup_files: the real files commit will write (repo_root joined with each touched file, sorted). */
StrList src_stage_backup_files(const SrcStage *st);
/* preflight: replay the ops on a fresh copy of the real files; false when one no longer applies. Nothing real is
 * written. */
bool src_stage_preflight(const SrcStage *st, SrcPatchErr *err);
/* commit: write every staged op to the real source; *written (cleared first) holds the files written, each once. */
bool src_stage_commit(const SrcStage *st, StrList *written, SrcPatchErr *err);

#endif
