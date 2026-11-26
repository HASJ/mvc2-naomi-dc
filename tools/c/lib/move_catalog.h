/* move_catalog: the first half of tools/move_editor/move_catalog.py, everything above `_derive_move` (lines 47 to 1171): the data
 * model, the forms block, the naming helpers, the command readers, the walk collector, the version set, the level map and the
 * `routine_2` and assist readers. `_Defs`, `_Src`, `_load_src` and `_src_from_text` are in move_catalog_src.h. `_derive_move`,
 * `build_catalog` and the override files are the second half, declared at the end of this header (move_catalog_derive.c,
 * move_catalog_build.c and move_catalog_ovr.c), which calls what is declared above it.
 *
 * The code is split by topic over four files: move_catalog.c (model, forms, naming), move_catalog_cmd.c (command readers),
 * move_catalog_walk.c (collector, spawn, versions, level map) and move_catalog_r2.c (`routine_2` and assist).
 *
 * Conventions, as in csrc.h:
 *   - Strings are malloc'ed and owned by the structure that holds them, and each structure has a free function. A Python
 *     `Optional[str]` is a NULL pointer, an `Optional[int]` is a flag beside the value, an `Optional[bool]` is an int that is
 *     MC_NONE, 0 or 1.
 *   - A Python dict is a vector of pairs in insertion order (or a StrMap where the values are plain ints), a list is a vector, and
 *     a set that holds strings is a StrList kept sorted and without repeats (move_catalog_strset_add). No set order reaches an output
 *     of this half (see the report of Task 10), so the sorted order is only a convenience.
 *   - `pks` of a command is a bit mask: bit k is the button type k (0 punch, 1 kick). The Python holds a `Set[int]`, but only 0 and 1
 *     occur (`_BUTTON_NAMES`).
 *   - The Python callables become a function pointer with a context pointer.
 *   - An exception that the Python lets escape stops the program with util_die, except where the walker raises (a c_eval error other
 *     than Unknown, or an `int(x, 0)` that fails): those functions return false with `*err` set to the exception's name (a string
 *     literal), so a caller can report it as the Python's caller would see it.
 *   - Integers are int64_t and die on overflow, as util.h says. Text is ASCII: `upper()` and `len()` act on bytes. */
#ifndef MVC2TOOLS_MOVE_CATALOG_H
#define MVC2TOOLS_MOVE_CATALOG_H

#include <stdbool.h>
#include <stdint.h>

#include "csrc.h"
#include "move_catalog_src.h"
#include "pyjson.h"
#include "util.h"

#define MC_NONE (-1) /* the None of an Optional[bool] */

typedef VEC(int64_t) McIntVec;
typedef struct {
    char *key;
    int64_t val;
} McKeyInt;
typedef VEC(McKeyInt) McKeyIntVec; /* Dict[str, int] in insertion order */
typedef struct {
    char *key;
    bool has; /* false: None */
    int64_t val;
} McKeyOpt;
typedef VEC(McKeyOpt) McOptMap; /* Dict[str, Optional[int]] in insertion order */
typedef struct {
    char *key;
    McIntVec ids;
} McKeyInts;
typedef VEC(McKeyInts) McHitMap; /* Dict[str, List[int]] in insertion order */
typedef struct {
    int64_t key;
    char *val;
} McIntStr;
typedef VEC(McIntStr) McIntStrMap; /* Dict[int, str] in insertion order */

/* A set of strings: sorted, without repeats. */
void move_catalog_strset_add(StrList *set, const char *s);
bool move_catalog_strset_has(const StrList *set, const char *s);
/* d[key] = value, in place or at the end. */
void move_catalog_keyint_set(McKeyIntVec *d, const char *key, int64_t val);
bool move_catalog_keyint_get(const McKeyIntVec *d, const char *key, int64_t *out);
void move_catalog_keyint_free(McKeyIntVec *d);
void move_catalog_optmap_set(McOptMap *d, const char *key, bool has, int64_t val);
/* d.get(key): false for a missing key and for a None value. */
bool move_catalog_optmap_get(const McOptMap *d, const char *key, int64_t *out);
void move_catalog_optmap_free(McOptMap *d);
McIntVec *move_catalog_hitmap_setdefault(McHitMap *d, const char *key); /* d.setdefault(key, []) */
const McIntVec *move_catalog_hitmap_get(const McHitMap *d, const char *key);
void move_catalog_hitmap_free(McHitMap *d);

/* ---- the data model ---- */

/* Version: key "LP" "HP" "LK" "HK" "L" "H" "*", its label and the (level, pk) combos it covers. */
typedef struct {
    char *key;
    char *label;
    VEC(CVer) combos;
} McVersion;
typedef VEC(McVersion) McVersionVec;
void move_catalog_version_free(McVersion *v); /* frees what it owns, not v */
void move_catalog_versions_free(McVersionVec *v);

/* StateInfo. `stance` is "" for no stance. `versions` is a sorted set. */
typedef struct {
    int64_t group, anim;
    char *label;
    StrList funcs;
    StrList versions;
    McHitMap hits;
    bool effect;
    VEC(CTag) tags;
    bool custom_label;
    char *stance;
    bool vc_only;
} McState;
McState *move_catalog_state_new(int64_t group, int64_t anim); /* StateInfo(group, anim) with the defaults */
void move_catalog_state_free(McState *s);

/* HitInfo. `versions` is a sorted set. */
typedef struct {
    int64_t atck_no;
    StrList versions;
    char *label, *sym, *note;
    bool variable_counter, effect;
    char *stance;
    bool vc_only;
} McHit;
McHit *move_catalog_hit_new(int64_t atck_no);
void move_catalog_hit_free(McHit *h);

/* CodeTimer. */
typedef struct {
    char *func;
    int64_t line;
    char *field_name;
    McKeyIntVec values; /* version key -> value */
    char *text;
} McTimer;
McTimer *move_catalog_timer_new(const char *func, int64_t line, const char *field_name, const char *text);
void move_catalog_timer_free(McTimer *t);

typedef VEC(McState *) McStatePtrs;
typedef VEC(McHit *) McHitPtrs;
typedef VEC(McTimer *) McTimerPtrs;

/* MoveEntry. `form` and `form_label`: form is NULL for None. */
typedef struct {
    char *key, *name, *command, *kind;
    McIntVec sp_types;
    McVersionVec versions;
    McStatePtrs states; /* owned */
    McHitPtrs hits;     /* owned */
    McTimerPtrs timers; /* owned */
    StrList notes;
    StrList alt_commands;
    char *form;
    char *form_label;
    StrList funcs_seen;
    bool hit_from_mark;
    McOptMap start_routine_2;
    McKeyIntVec version_levels;
    bool super_freeze;
} McMove;
McMove *move_catalog_move_new(const char *key, const char *name); /* MoveEntry(key, name) with the defaults */
void move_catalog_move_free(McMove *m);
typedef VEC(McMove *) McMovePtrs;

/* MoveEntry.version(key): NULL for None. */
const McVersion *move_catalog_move_version(const McMove *m, const char *key);
/* MoveEntry.states_for(vkey, air, vc) and hits_for: pointers into `m`, in order. `air` is MC_NONE, 0 or 1. Free the vector
 * with VEC_FREE. */
McStatePtrs move_catalog_move_states_for(const McMove *m, const char *vkey, int air, bool vc);
McHitPtrs move_catalog_move_hits_for(const McMove *m, const char *vkey, int air, bool vc);
/* MoveEntry.primary_hit(vkey, air): false for None. */
bool move_catalog_move_primary_hit(const McMove *m, const char *vkey, int air, int64_t *out);
/* MoveEntry.dropdown_label(). */
char *move_catalog_move_dropdown_label(const McMove *m);

/* FormInfo and FormsCfg. */
typedef struct {
    char *id;
    int64_t value;
    char *name, *short_name, *enter, *enter_setup;
} McFormInfo;
typedef struct {
    char *var;
    char *default_form;
    VEC(McFormInfo) forms; /* insertion order */
} McForms;
void move_catalog_forms_free(McForms *f);
/* FormsCfg.env(fid): {var: forms[fid].value} into the uninitialised map `out` (name -> SmapVal.i). Dies on an unknown form (KeyError). */
void move_catalog_forms_env(const McForms *f, const char *fid, StrMap *out);
const McFormInfo *move_catalog_forms_get(const McForms *f, const char *fid);

/* parse_forms(data): `data` is a pyjson value (NULL or a JSON null for None). Returns NULL for None. A value the Python's
 * int() or str() would take but the C does not model (a list or object used as a name, a list as a value) stops the program. */
McForms *move_catalog_parse_forms(const PyJson *data);

/* CharCatalog. `forms` is NULL for None. */
typedef struct {
    int char_id;
    McMovePtrs moves; /* owned */
    McIntStrMap hit_names;
    McIntStrMap hit_notes;
    bool overrides_used;
    McForms *forms;
} McCatalog;
McCatalog *move_catalog_catalog_new(int char_id);
void move_catalog_catalog_free(McCatalog *c);
/* CharCatalog.move_for_sp(sp): `has_sp` false is None. Returns NULL for None. */
const McMove *move_catalog_catalog_move_for_sp(const McCatalog *c, bool has_sp, int64_t sp);
McMovePtrs move_catalog_catalog_moves_for_state(const McCatalog *c, int64_t group, int64_t anim);
McMovePtrs move_catalog_catalog_moves_for_hit(const McCatalog *c, int64_t atck_no);
/* state_label and hit_label: a pointer into the catalog, "" for none. */
const char *move_catalog_catalog_state_label(const McCatalog *c, int64_t group, int64_t anim);
const char *move_catalog_catalog_hit_label(const McCatalog *c, int64_t atck_no);
typedef struct {
    const McMove *move;
    const McState *state;
} McMoveState;
typedef VEC(McMoveState) McMoveStates;
McMoveStates move_catalog_catalog_state_info(const McCatalog *c, int64_t group, int64_t anim);
const McMove *move_catalog_catalog_move_by_key(const McCatalog *c, const char *key);

/* OVERRIDE_DIR: `<root>/tools/move_editor/move_overrides`. The Python takes it from the module's own location. Malloc'ed. */
char *move_catalog_override_dir(const char *root);
/* KEY_TO_DIGIT: false when `name` is not one of the four. */
bool move_catalog_key_to_digit(const char *name, int *digit);

/* ---- naming helpers ---- */

char *move_catalog_humanize(const char *name);
char *move_catalog_title(const char *name); /* _title */
char *move_catalog_phase_label(const char *func, const char *move_key, const char *effect_prefix);
char *move_catalog_short_comment(const char *text, int64_t limit);

/* ---- the command readers ---- */

/* _BUTTON_NAMES: false when `name` is not a key. */
bool move_catalog_button_name(const char *name, const char **label, uint32_t *pks);

/* CommandInfo. */
typedef struct {
    char *name;
    char *kind; /* nml / tame / seq / rot / renda / hold */
    bool has_sp_type;
    int64_t sp_type;
    char *sp_sym;
    char *notation;
    uint32_t pks;
    bool is_hyper, is_air;
    char *func;
    int64_t window;
    bool is_ground;
} McCommandInfo;
typedef VEC(McCommandInfo) McCommandInfoVec;
void move_catalog_command_infos_free(McCommandInfoVec *v);

/* _key_token(parts): NULL for None. Malloc'ed. */
char *move_catalog_key_token(const StrList *parts);
/* _all_sw_button(parts): NULL for None. Malloc'ed. */
char *move_catalog_all_sw_button(const StrList *parts);
/* _format_command(kind, window, flags, keys): the notation, and the button set in *pks. `keys` is a list of lists of words. */
char *move_catalog_format_command(const char *kind, int64_t window, const char *flags, const StrList *keys, size_t nkeys, uint32_t *pks);
/* parse_command_infos(stripped, defs, funcs): `funcs` is the StrMap of csrc_parse_functions, or NULL (an empty map is the same). */
McCommandInfoVec move_catalog_parse_command_infos(const char *stripped, const McDefs *defs, const StrMap *funcs);

/* A command tuple `(notation, pks, is_hyper, is_air)`. */
typedef struct {
    char *notation;
    uint32_t pks;
    bool is_hyper, is_air;
} McCommand;
void move_catalog_command_free(McCommand *c); /* frees what it owns, not c */
McCommand move_catalog_command_copy(const McCommand *c);
typedef struct {
    int64_t sp_type;
    McCommand cmd;
} McCommandEntry;
typedef VEC(McCommandEntry) McCommandMap; /* Dict[int, tuple] in insertion order */
const McCommand *move_catalog_commands_get(const McCommandMap *m, int64_t sp_type);
void move_catalog_commands_free(McCommandMap *m);
typedef struct {
    int64_t sp_type;
    StrList list;
} McAltEntry;
typedef VEC(McAltEntry) McAlts; /* Dict[int, List[str]] in insertion order */
StrList *move_catalog_alts_get(McAlts *a, int64_t sp_type); /* NULL when absent */
void move_catalog_alts_free(McAlts *a);

/* The `include` callable of _parse_commands: a `com_*` array name -> bool. */
typedef bool (*McIncludeFn)(void *ctx, const char *name);
/* _parse_commands(stripped, defs, funcs, alts, include): `alts` and `include` may be NULL for None. */
McCommandMap move_catalog_parse_commands(const char *stripped, const McDefs *defs, const StrMap *funcs, McAlts *alts, McIncludeFn include,
                                         void *ctx);

/* The `compared` callable of _twin_commands: a pl_sp_type -> bool. */
typedef bool (*McComparedFn)(void *ctx, int64_t sp_type);
/* One `(type, command)` of `others`; a pointer equal to `first` is the Python's `c is first`. */
typedef struct {
    int64_t sp_type;
    const McCommand *cmd;
} McTwinOther;
/* _twin_commands(first, others, alts, compared): the command of the routine, as a new tuple (free it with move_catalog_command_free).
 * `alts` is appended to. */
McCommand move_catalog_twin_commands(const McCommand *first, const McTwinOther *others, size_t nothers, StrList *alts, McComparedFn compared,
                                     void *ctx);
/* _sp_type_compared(stripped, defs, sp_type). */
bool move_catalog_sp_type_compared(const char *stripped, const McDefs *defs, int64_t sp_type);
/* _parse_sp_table(raw, stripped): the rows of routine names and the trailing comments of the first row. */
typedef struct {
    VEC(StrList) rows;
    StrList cmts;
} McSpTable;
McSpTable move_catalog_parse_sp_table(const char *raw, const char *stripped);
void move_catalog_sp_table_free(McSpTable *t);
/* _clean_table_comment(cmt). */
char *move_catalog_clean_table_comment(const char *cmt);

/* ---- the walk collector ---- */

/* The set `visited_effects` of _dfs_collect: (spawn function, args, version) keys. */
typedef struct {
    char *name;
    McIntVec args;
    CVer ver;
} McVisitKey;
typedef VEC(McVisitKey) McVisited;
void move_catalog_visited_free(McVisited *v);

typedef struct {
    CEvent ev;
    char *prefix;
} McEffectEvent;

/* _Collected. `texts` maps a function name to its body text (SmapVal.p, malloc'ed). `unread_chars` is sorted by (function, line)
 * and `missing_idx` sorted, without repeats. */
typedef struct {
    CEventVec events;
    VEC(McEffectEvent) effect_events;
    StrList funcs_seen;
    StrMap texts;
    VEC(CUnread) unread_chars;
    CLineSet missing_idx;
    bool open_dispatch;
} McCollected;
void move_catalog_collected_init(McCollected *c); /* _Collected() */
void move_catalog_collected_free(McCollected *c);

/* The keyword arguments of _dfs_collect. move_catalog_collect_opts_init gives the Python's defaults (read_tables true, standard
 * true, every other option off); a field is then set for each argument given. */
typedef struct {
    const CNameVals *extra; /* NULL: None */
    size_t nextra;
    const CNameVals *bindings;
    size_t nbindings;
    const char *effect_prefix; /* "" */
    int depth;
    McVisited *visited_effects; /* NULL: a new set */
    const StrMap *form_env;     /* NULL: None; name -> SmapVal.i */
    bool read_tables;
    bool has_sp_type;
    int64_t sp_type;
    const CLevelEntry *level_map; /* NULL: None */
    size_t nlevel_map;
    const char *stance; /* NULL: None */
    const StrMap *start; /* NULL: None */
    const CLineSet *more_idx; /* NULL: None */
    bool standard;
} McCollectOpts;
void move_catalog_collect_opts_init(McCollectOpts *o);

/* _dfs_collect(roots, src, defs, combos, ...). True with *out filled (initialise it with move_catalog_collected_init first). False
 * when the Python raises: *err names the exception, and *out holds a partial result that the caller frees. */
bool move_catalog_dfs_collect(const char *const *roots, size_t nroots, const McSrc *src, const McDefs *defs, const CVer *combos,
                              size_t ncombos, const McCollectOpts *opts, McCollected *out, const char **err);

/* The effect sources that _resolve_spawn loads are cached by path, modification time and size (the Python's `_src_cache`).
 * This drops the cache. */
void move_catalog_src_cache_clear(void);
/* The routines of the file that `name` calls, and theirs, in order of discovery, starting with `name`: the `called` list of
 * `_ck_level_map` and `_check_routine_2`. Dies on a name that is not a function (KeyError). */
StrList move_catalog_called_functions(const McSrc *src, const char *name);

/* _set_params(head): the parameter names after the first, or an empty list. */
StrList move_catalog_set_params(const char *head);

/* _resolve_spawn(ev, src, defs, out, depth, visited, standard, read_tables, level_map): `level_map` may be NULL. True, or false
 * with *err as in move_catalog_dfs_collect. */
bool move_catalog_resolve_spawn(const CEvent *ev, const McSrc *src, const McDefs *defs, McCollected *out, int depth, McVisited *visited,
                                bool standard, bool read_tables, const CLevelEntry *level_map, size_t nlevel_map, const char **err);

/* _version_set(uses_level, uses_pk, pks): the versions and the combos. `pks` is a bit mask. */
typedef struct {
    McVersionVec versions;
    VEC(CVer) combos;
} McVersionSet;
McVersionSet move_catalog_version_set(bool uses_level, bool uses_pk, uint32_t pks);
void move_catalog_version_set_free(McVersionSet *s);
/* _version_key_for_combo(versions, combo): a pointer into `versions`, or "*". */
const char *move_catalog_version_key_for_combo(const McVersion *versions, size_t nversions, CVer combo);

/* The result of _ck_level_map and the second item of _entry_type_and_levels: None, or a dict (Ver -> int, in insertion order). */
typedef struct {
    bool is_none;
    VEC(CLevelEntry) map;
} McLevelMap;
void move_catalog_level_map_free(McLevelMap *m);
/* _ck_level_map(src, defs, ck_name). True with *out, or false with *err when the walker raises. */
bool move_catalog_ck_level_map(const McSrc *src, const McDefs *defs, const char *ck_name, McLevelMap *out, const char **err);
/* A test override (the Python test's mock.patch of mc._ck_level_map): NULL, the default, runs the real reader.
 * A test sets it and restores NULL; no program sets one. */
typedef bool (*McCkLevelMapFn)(const McSrc *src, const McDefs *defs, const char *ck_name, McLevelMap *out,
                               const char **err);
void move_catalog_set_ck_level_map_override(McCkLevelMapFn fn);
/* _entry_type_and_levels(src, defs, sp_types): the type (has_type false is None) and the level map. */
bool move_catalog_entry_type_and_levels(const McSrc *src, const McDefs *defs, const int64_t *sp_types, size_t ntypes, bool *has_type,
                                        int64_t *type, McLevelMap *levels, const char **err);

/* ---- the routine_2 and assist readers ---- */

/* _routine_2_value(rhs, defs): false for None. */
bool move_catalog_routine_2_value(const char *rhs, const McDefs *defs, int64_t *out);
/* assist_start(src, defs, char_id, personal): false for None; else the stance ("ground", "crouch" or "air", a literal) and routine_2
 * (has_routine false is None). */
typedef struct {
    const char *stance;
    bool has_routine;
    int64_t routine;
} McAssistStart;
bool move_catalog_assist_start(const McSrc *src, const McDefs *defs, int char_id, int64_t personal, McAssistStart *out);
/* A test override (the Python test's mock.patch of mc.assist_start): NULL, the default, runs the real reader.
 * A test sets it and restores NULL; no program sets one. */
typedef bool (*McAssistStartFn)(const McSrc *src, const McDefs *defs, int char_id, int64_t personal,
                                McAssistStart *out);
void move_catalog_set_assist_start_override(McAssistStartFn fn);
/* assist_air(move, start, checks): MC_NONE, 0 or 1. `start` is NULL for None; `checks` is NULL for None (the move's own). */
int move_catalog_assist_air(const McMove *move, const McAssistStart *start, const McOptMap *checks);
/* _routine_2_fixed(texts, defs). */
bool move_catalog_routine_2_fixed(const char *const *texts, size_t ntexts, const McDefs *defs);
/* _check_routine_2(src, defs, name): false for None. */
bool move_catalog_check_routine_2(const McSrc *src, const McDefs *defs, const char *name, int64_t *out);
/* _start_routine_2(src, defs, sp_types): {"ground": v, "air": v} in that order. Free with move_catalog_optmap_free. */
McOptMap move_catalog_start_routine_2(const McSrc *src, const McDefs *defs, const int64_t *sp_types, size_t ntypes);
/* A test override (the Python test's mock.patch of mc._start_routine_2): NULL, the default, runs the real reader.
 * A test sets it and restores NULL; no program sets one. */
typedef McOptMap (*McStartRoutine2Fn)(const McSrc *src, const McDefs *defs, const int64_t *sp_types, size_t ntypes);
void move_catalog_set_start_routine_2_override(McStartRoutine2Fn fn);

/* ==== the second half (lines 1172 to the end): move_catalog_derive.c, move_catalog_build.c, move_catalog_ovr.c ====
 *
 * Python dicts keyed by a state's (group, anim) or a hit's atck_no are McStatePtrs and McHitPtrs whose keys are unique, in insertion
 * order. An exception that the override readers raise (ValueError) is a false return with *err set to a malloc'ed text
 * "ValueError: <the Python's message>"; any other exception the Python would raise there (a TypeError, KeyError, IndexError or
 * AttributeError of a malformed file) stops the program. Text compares and `lower()` act on ASCII bytes. */

/* copy.deepcopy of the model objects. */
McState *move_catalog_state_copy(const McState *s);
McHit *move_catalog_hit_copy(const McHit *h);
McTimer *move_catalog_timer_copy(const McTimer *t);
McMove *move_catalog_move_copy(const McMove *m);

/* ---- deriving a move (move_catalog_derive.c) ---- */

/* _derive_move(key, roots, src, defs, sp_types, command, form_env): `form_env` is NULL for None (name -> SmapVal.i). True with *out (a
 * new move). False when the Python raises: *err names the exception (a literal) and *out is NULL. */
bool move_catalog_derive_move(const char *key, const char *const *roots, size_t nroots, const McSrc *src, const McDefs *defs, const int64_t *sp_types,
                              size_t ntypes, const McCommand *command, const StrMap *form_env, McMove **out, const char **err);

/* The walks of one stance (`_stance_states`, `_stance_hits`): the states and the hits it read, and whether it is complete. The three
 * dicts of the Python (`walks` of states, `walks` of hits and `complete`) have the same keys in the same order, so one array holds them. */
typedef struct {
    const char *stance; /* "ground", "air" or "crouch" */
    McStatePtrs states; /* owned */
    McHitPtrs hits;     /* owned */
    bool complete;
} McStanceWalk;
typedef VEC(McStanceWalk) McStanceWalks;
void move_catalog_stance_walks_free(McStanceWalks *w);

/* _add_vc_states(states, vc_states): every item of `vc_states` is appended to `states` (which then owns it) or freed, and `vc_states`
 * is left empty. */
void move_catalog_add_vc_states(McStatePtrs *states, McStatePtrs *vc_states);
/* _stance_states(states, walks, complete), in place: `*states` becomes the returned list (the Python's caller drops the list it gave).
 * A state taken from a walk is inserted as a copy. */
void move_catalog_stance_states(McStatePtrs *states, const McStanceWalk *walks, size_t nwalks);
/* _overwritten_atck(fn, local): the line numbers, sorted. `local` is a set of names: the keys of the map (src.funcs). */
CLineSet move_catalog_overwritten_atck(const CFunc *fn, const StrMap *local);
/* A test override (the Python test's mock.patch of mc._overwritten_atck): NULL, the default, runs the real reader.
 * A test sets it and restores NULL; no program sets one. */
typedef CLineSet (*McOverwrittenAtckFn)(const CFunc *fn, const StrMap *local);
void move_catalog_set_overwritten_atck_override(McOverwrittenAtckFn fn);
/* _stance_hits(hits, walks, complete), in place. */
void move_catalog_stance_hits(McHitPtrs *hits, const McStanceWalk *walks, size_t nwalks);
/* A test override (the Python test's mock.patch of mc._stance_hits): NULL, the default, runs the real reader.
 * A test sets it and restores NULL; no program sets one. */
typedef void (*McStanceHitsFn)(McHitPtrs *hits, const McStanceWalk *walks, size_t nwalks);
void move_catalog_set_stance_hits_override(McStanceHitsFn fn);
/* _order_hits(hits, defs). */
McIntVec move_catalog_order_hits(const int64_t *hits, size_t n, const McDefs *defs);

/* ---- naming, forms and the catalog (move_catalog_build.c) ---- */

/* _name_move(move, defs, cmts, sp_rows_first): the last argument is not read by the Python, so the C has none. */
void move_catalog_name_move(McMove *m, const McDefs *defs, const StrList *cmts);
void move_catalog_label_states(McMove *m);
/* _label_hits(move, char_hit_syms): the Python reads no `char_hit_syms`, so the C has none. */
void move_catalog_label_hits(McMove *m);

/* _form_reach(src, defs, cfg, char_id): form id -> a set of `com_*` names (sorted), in the order of cfg->forms. False when the walker
 * raises (*err names the exception; the Python lets it out of build_catalog). */
typedef struct {
    char *fid;
    StrList names;
} McFormReach;
typedef VEC(McFormReach) McFormReachVec;
bool move_catalog_form_reach(const McSrc *src, const McDefs *defs, const McForms *cfg, int char_id, McFormReachVec *out, const char **err);
void move_catalog_form_reach_free(McFormReachVec *r);
/* _entry_signature(m) as the repr() of the Python's tuple. Two signatures are equal exactly when the tuples are. Malloc'ed. */
char *move_catalog_entry_signature(const McMove *m);

/* `actions` of build_catalog: (group, anim_idx, seq_name, comment); comment NULL is None. */
typedef struct {
    int64_t group, anim;
    char *seq_name;
    char *comment;
} McAction;
typedef VEC(McAction) McActions;
void move_catalog_actions_free(McActions *a);

/* build_catalog(root, char_id, actions, use_overrides, overrides). `actions` NULL is None; `overrides` NULL is None (read the file in
 * `override_dir`, which OVERRIDE_DIR is in the Python). Returns NULL with *err (malloc'ed) when the Python raises: an exception of
 * apply_overrides, or of the walker in _form_reach ("<Name>"). An exception of _derive_move, which the Python turns into a note
 * ("Could not analyse routine ..."), stops the C program: the note holds the exception's message, which the C does not model. No
 * real character raises there. */
McCatalog *move_catalog_build_catalog(const char *root, int char_id, const McActions *actions, bool use_overrides, const PyJson *overrides,
                                      const char *override_dir, char **err);
/* The `make` callable of _form_moves: one entry for a command, its alternative commands and the form's env. */
typedef McMove *(*McMakeFn)(void *ctx, const McCommand *cmd, const StrList *alts, const StrMap *form_env);
/* One form's commands and alternative commands (`form_cmds[fid]`, `form_alts[fid]`), in the order of cfg->forms. */
typedef struct {
    const char *fid;
    McCommandMap cmds;
    McAlts alts;
} McFormCmds;
/* _form_moves(cfg, sp_types, form_cmds, form_alts, make): the new entries are appended to `out`. `forms` has one item per form of cfg. */
void move_catalog_form_moves(const McForms *cfg, const int64_t *sp_types, size_t ntypes, const McFormCmds *forms, McMakeFn make, void *ctx,
                             McMovePtrs *out);
/* _add_unassigned(cat, actions). */
void move_catalog_add_unassigned(McCatalog *cat, const McAction *actions, size_t nactions);

/* ---- the override files (move_catalog_ovr.c) ---- */

/* override_path(char_id): `<override_dir>/char_XX.json`. Malloc'ed. */
char *move_catalog_override_path(const char *override_dir, int char_id);
/* load_overrides(char_id): the loaded value, or an empty object when the file is missing, unreadable or not JSON. Never NULL. A
 * lone surrogate escape, which pyjson refuses and the Python keeps, also gives the empty object. */
PyJson *move_catalog_load_overrides(const char *override_dir, int char_id);
/* dump_overrides(data). Malloc'ed. */
char *move_catalog_dump_overrides(const PyJson *data);
/* save_overrides(char_id, data): true with the paths it wrote appended to `written` (none or one). False with *err (malloc'ed) when
 * the Python raises: "TypeError: overrides must be a dict", or "OSError: ..." when a file cannot be written. */
bool move_catalog_save_overrides(const char *override_dir, int char_id, const PyJson *data, StrList *written, char **err);
/* _ref(v): (group, anim). False with *err for a ValueError. */
bool move_catalog_ref(const PyJson *v, int64_t *group, int64_t *anim, char **err);
/* _override_versions(move, entry, field_name): the set (sorted, empty for every version) into the empty list *out. */
bool move_catalog_override_versions(const McMove *m, const PyJson *entry, const char *field_name, StrList *out, char **err);
bool move_catalog_add_state(McMove *m, const PyJson *add, char **err);
bool move_catalog_add_hit_row(McMove *m, const PyJson *h, char **err);
/* apply_overrides(cat, char_id, overrides): `overrides` NULL is None (read the file in `override_dir`). It is not changed. */
bool move_catalog_apply_overrides(McCatalog *cat, const char *override_dir, int char_id, const PyJson *overrides, char **err);

/* repr() of a str (UTF-8 bytes; the printable test knows the C1 controls, U+00A0, U+00AD, U+2028 and U+2029 and takes every other
 * character above U+007F as printable) and of a loaded JSON value (str, int, float, True, False, None, list, dict), appended to sb. */
void move_catalog_repr_str(StrBuf *sb, const char *s, size_t len);
void move_catalog_repr_json(StrBuf *sb, const PyJson *v);

#endif
