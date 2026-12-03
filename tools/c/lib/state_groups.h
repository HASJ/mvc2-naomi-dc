/* state_groups: tools/move_editor/state_groups.py, which arranges every animation and hit row of a character into the rows of the
 * editor's Action / State dropdown (`group_actions`) and into the folders of its move tree (`build_move_tree`).
 *
 * The code is in four files: state_groups.c (the dropdown rows, the name table, the tree's data model and the helpers above
 * `_Builder`), state_groups_build.c (`_Builder` and `build_move_tree`), state_groups_branch.c (the Ground and Air branches)
 * and state_groups_shots.c (the groups only a move's shots play).
 *
 * Conventions, as in move_catalog.h:
 *   - Strings are malloc'ed and owned by the structure that holds them, and each structure has a free function. A Python
 *     `Optional[...]` return is a NULL pointer. Text is ASCII or UTF-8 bytes; the words the Python writes with a non-ASCII character
 *     (the middle dot, the black triangle, the single angle quote) are written as their UTF-8 bytes.
 *   - A Python dict is a vector in insertion order, searched linearly; a set of refs or rows is a sorted vector without repeats.
 *   - `(group, anim)` is an SgRef.
 *   - Python sorts are stable, and so are the sorts here.
 *   - An exception the Python lets escape (a walker error in `ternary_links`) stops the program with util_die. */
#ifndef MVC2TOOLS_STATE_GROUPS_H
#define MVC2TOOLS_STATE_GROUPS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "c_data.h"
#include "move_catalog.h"
#include "throw_states.h"
#include "util.h"

#define STATE_GROUPS_UNASSIGNED_KEY "__unassigned__"
#define STATE_GROUPS_SHARED_BELOW 21 /* groups under this number are the common states every character has */
#define STATE_GROUPS_ANIM_GROUPS 29  /* frame_data.ANIM_GROUPS: groups from here on are other tables */
#define STATE_GROUPS_ALIAS_FROM 27   /* frame_data.FIRST_EXTRA_GROUP */
#define STATE_GROUPS_N_FOLDERS 12
#define STATE_GROUPS_UNUSED_THROWS_NAME "Unused throw animations"

typedef struct {
    int64_t group, anim;
} SgRef;
typedef VEC(SgRef) SgRefVec;

/* A set of refs: sorted, without repeats. */
void state_groups_refset_add(SgRefVec *set, int64_t group, int64_t anim);
bool state_groups_refset_has(const SgRefVec *set, int64_t group, int64_t anim);
/* A set of ints: sorted, without repeats. */
void state_groups_intset_add(McIntVec *set, int64_t v);
bool state_groups_intset_has(const McIntVec *set, int64_t v);

/* A stable sort of an array of pointers, as Python's list.sort is stable. */
typedef int (*SgCmp)(const void *a, const void *b, void *ctx);
void state_groups_stable_sort(void **v, size_t n, SgCmp cmp, void *ctx);

/* The lookup of a dict `{(a.group, a.anim_idx): a for a in acts}`: (group, anim) -> the index of the last action with that ref,
 * sorted by ref. */
typedef struct {
    int64_t group, anim;
    size_t idx;
} SgRefIdx;
typedef VEC(SgRefIdx) SgRefIndex;
void state_groups_refindex_build(SgRefIndex *ix, const ActionEntry *const *acts, size_t n);
/* The index, or -1 when no action has the ref. */
int64_t state_groups_refindex_find(const SgRefIndex *ix, int64_t group, int64_t anim);

/* ---- the module's tables ---- */

extern const char *const state_groups_folder_names[STATE_GROUPS_N_FOLDERS]; /* FOLDER_NAMES */

/* HOME_GROUPS and LEFTOVER_GROUPS: group -> (folder, entry), in the Python's order. */
typedef struct {
    int group;
    const char *folder, *entry;
} SgGroupHome;
enum { STATE_GROUPS_N_HOME_GROUPS = 15, STATE_GROUPS_N_LEFTOVER_GROUPS = 5 };
extern const SgGroupHome state_groups_home_groups[STATE_GROUPS_N_HOME_GROUPS];
extern const SgGroupHome state_groups_leftover_groups[STATE_GROUPS_N_LEFTOVER_GROUPS];
/* HOME_GROUPS.get(group) and LEFTOVER_GROUPS.get(group): NULL when absent. */
const SgGroupHome *state_groups_home_group(int64_t group);
const SgGroupHome *state_groups_leftover_group(int64_t group);
/* NO_THROW_CODE_CHARS. */
bool state_groups_no_throw_code(int64_t char_id);
/* _CATEGORY_FOLDER.get(category): NULL when absent. */
const char *state_groups_category_folder(const char *category);

/* ---- rule 2: the ternary links ---- */

/* One item of the dict `(group, no) -> (move key, routine)`. */
typedef struct {
    int64_t group, anim;
    char *key;
    char *func;
} SgLink;
typedef VEC(SgLink) SgLinks;
/* ternary_links(root, char_id, cat), in insertion order. */
SgLinks state_groups_ternary_links(const char *root, int char_id, const McCatalog *cat);
/* links.get(ref): NULL when absent. `links` may be NULL (an empty dict). */
const SgLink *state_groups_links_get(const SgLinks *links, int64_t group, int64_t anim);
void state_groups_link_push(SgLinks *links, int64_t group, int64_t anim, const char *key, const char *func);
void state_groups_links_free(SgLinks *links);

/* ---- the dropdown rows ---- */

/* ActionRow. `action` points at one of the actions given to group_actions, NULL for a header. */
typedef struct {
    char *text;
    const ActionEntry *action;
    char *move_key;
    char *via;
} SgActionRow;
typedef VEC(SgActionRow) SgActionRows;
void state_groups_rows_free(SgActionRows *rows);

char *state_groups_raw_label(const ActionEntry *act);
/* _group_sym(group). Malloc'ed. */
char *state_groups_group_sym(int64_t group);
/* _state_text(act, move_name, phase, via). The Python does not read `move_name`; it is kept for the shape of the call. */
char *state_groups_state_text(const ActionEntry *act, const char *move_name, const char *phase, const char *via);
/* group_actions(actions, cat, links): `cat` NULL is None, `links` NULL is None. */
SgActionRows state_groups_group_actions(const ActionEntry *const *actions, size_t n, const McCatalog *cat, const SgLinks *links);
/* _shared_label(cat, ref): a pointer into the catalog, "" for none. */
const char *state_groups_shared_label(const McCatalog *cat, int64_t group, int64_t anim);
/* _phase_of(fn, move). Malloc'ed. */
char *state_groups_phase_of(const char *fn, const McMove *move);
/* _funcs_of(move, ref, links): a new list. */
StrList state_groups_funcs_of(const McMove *move, int64_t group, int64_t anim, const SgLinks *links);
/* _state_order(move, ref): the tuple as two ints. */
void state_groups_state_order(const McMove *move, int64_t group, int64_t anim, int64_t out[2]);
/* _header_text(move, refs). Malloc'ed. */
char *state_groups_header_text(const McMove *move, const SgRef *refs, size_t n);

/* ---- the name table ---- */

/* StateName with its ref, in the order STATE_NAMES holds them. `snippets` are the normalised texts. */
typedef struct {
    int64_t group, anim;
    const char *name, *src, *func;
    StrList snippets;
} SgStateName;
/* STATE_NAMES, filled by the `_name` calls of the module on the first use. */
const SgStateName *state_groups_state_names(size_t *n);
/* _norm(text). Malloc'ed. */
char *state_groups_norm(const char *text);
/* common_name(ref): a pointer into the table, "" for none. */
const char *state_groups_common_name(int64_t group, int64_t anim);
/* anim_raw_name(group, anim, seq_name) and hit_raw_name(row, atck_name): `seq_name` and `atck_name` may be NULL for "". Malloc'ed. */
char *state_groups_anim_raw_name(int64_t group, int64_t anim, const char *seq_name);
char *state_groups_hit_raw_name(int64_t row, const char *atck_name);

/* ---- the move tree ---- */

/* The branches of a move entry whose catalog move has a ground and an air version (state_groups_split_branches). */
#define SG_BRANCH_GROUND 1u
#define SG_BRANCH_AIR 2u

/* Item. `kind` is a string literal: "anim", "hit", "ver" or "branch".
 * `branch`: on an "anim" or "hit" item of a split move entry, the branches it belongs to (SG_BRANCH_GROUND, SG_BRANCH_AIR or
 * both); 0 is the whole move. A "branch" item (ref[0] its SG_BRANCH_ bit, key "ground" or "air") is one branch of the entry:
 * `members` are the "anim" items of its strip in play order (pointers into the entry, not owned). */
typedef struct SgItem {
    const char *kind;
    int64_t ref[2];
    char *name;
    char *raw;
    char *via;
    StrList funcs;
    bool effect;
    char *note;
    bool shared;
    StrList shared_with;
    char *key;
    unsigned branch;
    struct SgItem **members;
    size_t n_members;
} SgItem;
typedef VEC(SgItem *) SgItemPtrs;
/* Item(kind, ref, name, raw, via, funcs, effect, note) with shared False, shared_with () and key "". `funcs` may be NULL. */
SgItem *state_groups_item_new(const char *kind, int64_t ref0, int64_t ref1, const char *name, const char *raw, const char *via,
                              const StrList *funcs, bool effect, const char *note);
void state_groups_item_free(SgItem *it);

/* Entry. */
typedef struct {
    char *key, *name, *kind, *input, *raw;
    SgItemPtrs items; /* owned */
} SgEntry;
typedef VEC(SgEntry *) SgEntryPtrs;
SgEntry *state_groups_entry_new(const char *key, const char *name, const char *kind, const char *input, const char *raw);
void state_groups_entry_free(SgEntry *e);
/* Entry.anims and Entry.hits: pointers into the entry (free the vector with VEC_FREE). */
SgItemPtrs state_groups_entry_anims(const SgEntry *e);
SgItemPtrs state_groups_entry_hits(const SgEntry *e);
/* True when `it` belongs to the animation strip of the move entry `e`: e is a "move" entry, it is an "anim" item and no effect
 * object plays it. The editor strip and the tree view share this rule: the tree lists these items as rows under the entry, or
 * under the row of each branch that plays them. */
bool state_groups_item_in_strip(const SgEntry *e, const SgItem *it);
/* The "branch" item of `e` for SG_BRANCH_GROUND or SG_BRANCH_AIR, or NULL (an entry that is not split has none). */
const SgItem *state_groups_entry_branch(const SgEntry *e, unsigned branch);
/* True when `e` is split into a Ground and an Air branch. */
bool state_groups_entry_split(const SgEntry *e);
/* The items one strip of `e` plays, in order (pointers into the entry; free the vector with VEC_FREE): on a split entry the
 * members of the branch `branch` (0 is the Ground branch), else every item state_groups_item_in_strip holds. */
SgItemPtrs state_groups_strip_items(const SgEntry *e, unsigned branch);

typedef struct {
    char *name;
    SgEntryPtrs entries; /* owned */
} SgFolder;
typedef VEC(SgFolder *) SgFolderPtrs;
SgFolder *state_groups_folder_new(const char *name);
void state_groups_folder_free(SgFolder *f);

/* MoveTree. */
typedef struct {
    int char_id;
    SgFolderPtrs folders; /* owned */
} SgTree;
void state_groups_tree_free(SgTree *t);
/* MoveTree.items(kind): `kind` NULL is None. Pointers into the tree. */
SgItemPtrs state_groups_tree_items(const SgTree *t, const char *kind);
/* MoveTree.anims() and hit_rows(): the Python returns a set; these are sorted (no caller reads the set's order). */
SgRefVec state_groups_tree_anims(const SgTree *t);
McIntVec state_groups_tree_hit_rows(const SgTree *t);
/* MoveTree.folder(name) and entry(folder, name_part): NULL for None. */
SgFolder *state_groups_tree_folder(const SgTree *t, const char *name);
SgEntry *state_groups_tree_entry(const SgTree *t, const char *folder, const char *name_part);

/* ---- the ground and air branches (state_groups_branch.c) ----
 * A special or hyper whose code has a ground and an air version (Darkness Illusion: illusion and jillusion) is one catalog
 * move, so one entry; the split gives each version its own strip under the entry. The version of a state comes from the
 * game's code:
 *   1. the stance the catalog's stance walks gave it (McState.stance "air", "ground" or "crouch"), else
 *   2. the routines that play it (SgItem.funcs): the move's code dispatches its two versions through a jump table of two
 *      routines `{ X, jX }` or `{ X_ground, X_air }` (also `X_gnd` or `X_stand`; sp_illusion_jmp = { illusion, jillusion },
 *      Iron Man's bomb_jmp = { bomb_ground, bomb_air }, indexed by the `type` or `routine_2` its command check or the move
 *      sets from pl_stance); a routine only X reaches is ground, one only jX reaches is air, one both reach is both. */
typedef struct {
    StrList ground, air; /* the move's routines each version reaches, depth-first from X and from jX */
    StrList roots;       /* the pairs found: "X" and "jX" in turn */
} SgArms;
/* The arms of `m` in `funcs` (csrc_parse_functions of the character's source); empty when its code has no such pair. */
SgArms state_groups_move_arms(const McMove *m, const StrMap *funcs);
void state_groups_arms_free(SgArms *a);
/* The branches of the "anim" item `it` of `m`'s entry: SG_BRANCH_GROUND, SG_BRANCH_AIR, both, or 0 when the code does not
 * say. `arms` may be NULL. */
unsigned state_groups_item_stance(const SgItem *it, const McMove *m, const SgArms *arms);
/* The states `pl_char_set( pl_w, Char_X, n )` in the routines `fns` play, with a literal number, in order. */
SgRefVec state_groups_routine_states(const StrList *fns, const StrMap *funcs);
/* Splits every "move" entry of the tree whose catalog move plays ground-only strip states and air-only strip states of
 * its own groups (Char_Special, 21, and up; an air-only common state such as the jump fall 01:09 does not count): the
 * entry gets a Ground and an Air "branch" item (after its "ver" items), its "anim" items their `branch` bits (a state the code does not
 * place is in both), and its "hit" items the stance of the catalog's hit (McHit.stance; 0 without one). A Ground branch
 * holds the ground and both states, an Air branch the air and both states, each in the order its routines play them.
 * `funcs` may be NULL: then only the catalog's stances count. */
void state_groups_split_branches(SgTree *t, const McCatalog *cat, const StrMap *funcs);

/* ---- the movelist rows and the helpers above _Builder ---- */

/* One movelist row of editor_data.build_editor_moves (an `EditorMove`), with the fields _Builder and editor_key read and no other:
 * the port of editor_data fills one of these per EditorMove. `states` are (group, anim, played by an effect object); `form` NULL is
 * None; `has_atck_no` false is an `atck_no` of None. */
typedef struct {
    int64_t group, anim;
    bool effect;
} SgEmState;
typedef struct {
    char *category;
    char *label;
    char *input;
    char *move_id;
    VEC(SgEmState) states;
    bool has_atck_no;
    int64_t atck_no;
    char *catalog_key;
    char *form;
    bool grouped_hyper; /* the editor projected this hyper's strength aliases onto one row */
} SgEditorMove;
void state_groups_editor_move_free(SgEditorMove *em); /* frees what it owns, not em */
/* editor_key(em). Malloc'ed. */
char *state_groups_editor_key(const SgEditorMove *em);

/* model_actions(cd): pointers into cd->actions, in order. Free with VEC_FREE. */
typedef VEC(const ActionEntry *) SgActs;
SgActs state_groups_model_actions(const CharSourceData *cd);
/* last_hit_row(hit_data). */
int64_t state_groups_last_hit_row(const HitData *hit_data, size_t n);
/* _same_table_as_lower(cd, g). */
int64_t state_groups_same_table_as_lower(const CharSourceData *cd, int64_t g);

/* ---- _Builder (state_groups_build.c) ---- */

/* `chains`: a command normal's first state -> the states its move routine chains after it, in insertion order. */
typedef struct {
    int64_t group, anim;
    SgRefVec refs;
} SgChain;
typedef VEC(SgChain) SgChains;
void state_groups_chains_free(SgChains *c);
/* `throw_kinds`: a movelist throw row's input -> "command" | "crouch" | "air", in insertion order. */
typedef struct {
    char *input;
    char *kind;
} SgThrowKind;
typedef VEC(SgThrowKind) SgThrowKinds;
void state_groups_throw_kinds_free(SgThrowKinds *k);

typedef struct {
    const SgChains *chains;           /* NULL: {} */
    const ThrowSpec *throws;
    size_t nthrows;
    const SgThrowKinds *throw_kinds;  /* NULL: {} */
    StrList grab_owned;               /* a set */
    McKeyIntVec throw_rank;
    const CharSourceData *cd;
    const McCatalog *cat;
    const SgEditorMove *moves;
    size_t nmoves;
    const SgLinks *links;
    SgActs acts;
    SgRefIndex by_ref;
    int64_t n_rows;
    SgFolder *folders[STATE_GROUPS_N_FOLDERS]; /* in the order of FOLDER_NAMES; owned until build() hands them out */
    SgRefVec claimed_anims;
    McIntVec claimed_rows;            /* sorted, without repeats */
    const StrMap *char_funcs;         /* the fighter's routines (csrc_parse_functions of src/s_plXX.c), NULL: none */
} SgBuilder;

/* _Builder(cd, cat, moves, links, throws, throw_kinds, chains). Every pointer must outlive the builder. */
void state_groups_builder_init(SgBuilder *b, const CharSourceData *cd, const McCatalog *cat, const SgEditorMove *moves, size_t nmoves,
                               const SgLinks *links, const ThrowSpec *throws, size_t nthrows, const SgThrowKinds *throw_kinds,
                               const SgChains *chains);
/* Frees the builder and every folder and entry it still holds. */
void state_groups_builder_free(SgBuilder *b);
/* by_ref.get(ref): NULL when absent. */
const ActionEntry *state_groups_builder_by_ref(const SgBuilder *b, int64_t group, int64_t anim);
/* anim_item(ref, via, label, funcs, effect, note) and hit_item(row, via, label, note): a new item, or NULL for None. `funcs` may be
 * NULL, `label` and `note` NULL for "". */
SgItem *state_groups_builder_anim_item(const SgBuilder *b, int64_t group, int64_t anim, const char *via, const char *label,
                                       const StrList *funcs, bool effect, const char *note);
SgItem *state_groups_builder_hit_item(const SgBuilder *b, int64_t row, const char *via, const char *label, const char *note);
/* add(entry, item): the entry takes the item; an item the entry already has (same kind and ref) is freed. NULL does nothing. */
void state_groups_builder_add(SgBuilder *b, SgEntry *e, SgItem *item);
SgEntry *state_groups_builder_editor_entry(SgBuilder *b, const SgEditorMove *em);
SgEntry *state_groups_builder_catalog_entry(SgBuilder *b, const McMove *m);
/* setter_throw_name(func). Malloc'ed. */
char *state_groups_builder_setter_throw_name(const SgBuilder *b, const char *func);
void state_groups_builder_throw_entries(SgBuilder *b);
/* _throw_row(sp, kind, free): `free` maps an entry key to its SgEntry* (SmapVal.p), in insertion order. Returns one of its entries or
 * NULL. */
SgEntry *state_groups_builder_throw_row(const SgBuilder *b, const ThrowSpec *sp, const char *kind, const StrMap *free_entries);
/* _new_throw(sp, kind). */
SgEntry *state_groups_new_throw(const ThrowSpec *sp, const char *kind);
/* build(): the folders that have entries, in the order of FOLDER_NAMES. The builder hands every folder out (the empty ones are
 * freed), so call it once. */
SgFolderPtrs state_groups_builder_build(SgBuilder *b);
void state_groups_builder_follow_continuations(SgBuilder *b);
/* _move_it_hands_to(sp): an entry of the Specials or Hypers folder, or NULL. */
SgEntry *state_groups_builder_move_it_hands_to(const SgBuilder *b, const ThrowSpec *sp);
void state_groups_builder_note_twins(const SgBuilder *b, SgFolder *const *folders, size_t n);
void state_groups_builder_order_homes(SgBuilder *b);
void state_groups_mark_shared(SgFolder *const *folders, size_t n);

/* ---- the groups only shots play (state_groups_shots.c) ----
 * A shot's code may pick its state with a computed number (Shinkuu Hadouken's beam, shl00_01.c:175
 * `pl_char_set( ew, 25, no )`), which the catalog cannot tie to a state. The tree then gives the move every state of that
 * group that nothing else lists. The shot files are read through routine_run_shot_src, so a tree of a catalog whose moves
 * reach a shot file needs calc_root_set. */

/* One `pl_char_set( w, G, A )` call of a shot file. */
typedef struct {
    const char *func; /* the routine that holds the call (owned by routine_run_shot_src's cache) */
    int64_t line;
    int64_t group;    /* G: a number, or an animation group's name (constants_anim_groups); -1 otherwise */
    bool group_lit;   /* G is written as a number */
    bool anim_lit;    /* A is written as a number, `anim` */
    int64_t anim;
} SgShotSet;
typedef VEC(SgShotSet) SgShotSets;
/* The pl_char_set calls of the routines of the shot file `stem` ("shl00_01"), in file order; empty without the file. */
SgShotSets state_groups_shot_sets(const char *stem);
/* The shot file ("shl00_01", "pls1c_02") a routine name starts with; false when it starts with none. */
bool state_groups_shot_stem(const char *func, char out[9]);
/* A group G that a routine `m` reaches in a shot file sets with a number that is not a literal, with those routines (a
 * sorted set). The routines `m` reaches in shot files are those of its walk (McMove.funcs_seen) and, for a shot file the
 * walk did not enter (it does not follow a set call in a condition: s_pl00.c:1563 `if( shl00_01_set( ... ) == 0 )`),
 * the routines the work of a set routine called from a reached routine goes through: its `work_func` and what that
 * reaches by calls and jump tables (routine_run_reach_of). `walked`: one of the routines is in funcs_seen. */
typedef struct {
    int64_t group;
    StrList funcs;
    bool walked;
} SgShotGroup;
typedef VEC(SgShotGroup) SgShotGroups;
/* By group, ascending. `char_funcs` are the fighter's routines (name -> CFunc *, csrc_parse_functions of src/s_plXX.c),
 * whose set calls are followed; NULL follows only the set calls of the shot files the walk entered. */
SgShotGroups state_groups_move_shot_groups(const McMove *m, const StrMap *char_funcs);
void state_groups_shot_groups_free(SgShotGroups *g);
/* True when a "move" entry of the folders lists a state of `group` as an item no effect plays. */
bool state_groups_group_moves_play(SgFolder *const *folders, size_t n, int64_t group);
/* The pass of build() before the Unlinked folder: for each catalog move and each group G of
 * state_groups_move_shot_groups that has no home group and that no move entry plays as a non-effect item, the move's entry
 * gets every state of G the character has and nothing lists yet: "anim" items, effect true, via "shot", funcs the
 * routines with the call, note "its shot computes the number: any state of group G", in ascending order. The
 * fighter's routines are b->char_funcs. */
void state_groups_builder_shot_groups(SgBuilder *b);

/* build_move_tree(root, char_id, cd, cat, moves, links) with every argument given, and the throws, the throw kinds and the chains the
 * Python computes from editor_data and frame_data. `throw_kinds` and `chains` may be NULL. `char_funcs`: the fighter's
 * routines (csrc_parse_functions of src/s_plXX.c), for the groups only a move's shots play; NULL for none. A tree whose
 * catalog moves reach a shot file reads it (routine_run_shot_src), which needs calc_root_set. A new tree. */
SgTree *state_groups_build_move_tree(int char_id, const CharSourceData *cd, const McCatalog *cat, const SgEditorMove *moves, size_t nmoves,
                                     const SgLinks *links, const ThrowSpec *specs, size_t nspecs, const SgThrowKinds *throw_kinds,
                                     const SgChains *chains, const StrMap *char_funcs);

#endif
