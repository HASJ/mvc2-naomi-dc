/* frame_data_cmd: the last third of tools/move_editor/frame_data.py, from `class CommandNormal` to the end of the file
 * (Task FD3): the readers of src/s_plXX.c that find a character's plain normals, its command normals (6+HP, j.2HK ...),
 * its extra throws and its target combos.
 *
 * Every result is malloc'ed and has a free function. An Optional[int] is a bool `has_x` with the value beside it. The
 * functions read <root>/src/s_plXX.c, <root>/include/plXX_def.h and <root>/include/pl_def.h, as the Python does, and keep
 * the Python's cache of the source of a character by (root, id) (`_NML_CACHE`), which frame_data_cmd_caches_clear()
 * empties, and frame_data_clear_source_caches (frame_data.h) with it, as the Python's clear_source_caches does. The
 * names of a character's moves come from frame_data_move_names (frame_data.h), with its own cache by root.
 *
 * Where the Python raises an exception that nothing catches (an IndexError of `_LEVELS[case]` on a case past 2, a
 * KeyError of `_PLAIN_GROUP`, a ValueError of `int(x, 0)` in `_switch_cases` or in sel_move_names), the program stops
 * with util_die, so a difference is never silent. The game's source raises none of them. */
#ifndef MVC2TOOLS_FRAME_DATA_CMD_H
#define MVC2TOOLS_FRAME_DATA_CMD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "util.h"

/* ---- extract_plain_normals ---- */

/* One entry of the dict {(group of the plain normal, level): (group, anim, atck_sym, atck_no)}. */
typedef struct {
    int64_t fgrp, level;   /* the key */
    int64_t group, anim;   /* what pl_char_set gets */
    char *atck_sym;
    bool has_atck_no;
    int64_t atck_no;
} FdPlainNormal;
typedef VEC(FdPlainNormal) FdPlainNormalVec;

/* extract_plain_normals(root, char_id): the entries in the dict's order. */
FdPlainNormalVec frame_data_extract_plain_normals(const char *root, int64_t char_id);
void frame_data_plain_normals_free(FdPlainNormalVec *v);

/* ---- range_normal_variants ---- */

typedef struct {
    const char *name; /* "near" or "far" */
    int64_t anim, hit;
} FdRangeVariant;

/* range_normal_variants(char_id, group, level): the number of variants (0 or 2) written to out. */
size_t frame_data_range_normal_variants(int64_t char_id, int64_t group, int64_t level, FdRangeVariant out[2]);

/* ---- extract_command_normals ---- */

/* CommandNormal: every field of the dataclass, in its order. `button` and `state` are its two properties. */
typedef struct {
    char *command;
    char *name;
    char *func;
    int64_t kase;       /* case: nml_no, 0 L, 1 M, 2 H */
    const char *stance; /* "stand", "crouch" or "jump" */
    int64_t pk;
    const char *keys[4]; /* the KEY_* names, in _KEY_ORDER */
    size_t nkeys;
    int64_t group, anim;
    bool has_atck_no;
    int64_t atck_no;
    char *atck_sym;
    char *chain_tbl;
    char *condition;
} FdCommandNormal;
typedef VEC(FdCommandNormal) FdCommandNormalVec;

FdCommandNormalVec frame_data_extract_command_normals(const char *root, int64_t char_id);
void frame_data_command_normals_free(FdCommandNormalVec *v);
/* CommandNormal.button (`LP` ...) and .state (`12:5`), malloc'ed. */
char *frame_data_command_normal_button(const FdCommandNormal *c);
char *frame_data_command_normal_state(const FdCommandNormal *c);

/* ---- extract_extra_throws ---- */

typedef struct {
    char *command;
    const char *name; /* "Command Throw", "Crouching Throw" or "Air Throw" */
    const char *kind; /* "command", "crouch" or "air" */
    char *func;
} FdExtraThrow;
typedef VEC(FdExtraThrow) FdExtraThrowVec;

FdExtraThrowVec frame_data_extract_extra_throws(const char *root, int64_t char_id);
void frame_data_extra_throws_free(FdExtraThrowVec *v);

/* ---- extract_target_combos ---- */

typedef struct {
    const char *button; /* LP / HP / LK / HK */
    int64_t group, anim;
    bool has_atck_no;
    int64_t atck_no;
    char *atck_sym;
} FdComboStep;

typedef struct {
    char *starter;
    char *notation;
    char *starter_func;
    VEC(FdComboStep) steps;
    int64_t start_group, start_anim;
    bool has_start_atck;
    int64_t start_atck;
} FdTargetCombo;
typedef VEC(FdTargetCombo) FdTargetComboVec;

/* extract_target_combos(root, char_id, commands): commands NULL is the default (extract_command_normals). */
FdTargetComboVec frame_data_extract_target_combos(const char *root, int64_t char_id, const FdCommandNormalVec *commands);
void frame_data_target_combos_free(FdTargetComboVec *v);
/* TargetCombo.last: (group, anim, atck_no); *has_atck false is None. */
void frame_data_target_combo_last(const FdTargetCombo *c, int64_t *group, int64_t *anim, bool *has_atck, int64_t *atck);

/* ---- caches ---- */

/* _NML_CACHE.clear(); frame_data_clear_source_caches calls it too. */
void frame_data_cmd_caches_clear(void);

/* ---- private helpers the tests call ---- */

/* _lever_keys(cond): the KEY_* names a lever condition asks for, in _KEY_ORDER; returns their number. */
size_t fd_lever_keys(const char *cond, const char *keys[4]);

#endif
