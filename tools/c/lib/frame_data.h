/* frame_data: the frame-data engine of tools/move_editor/frame_data.py. This header holds the loader half (Task FD0): a
 * character's animation rows, frame boxes and hit data, read from the disc's PLXX_DAT.BIN or from the data source files,
 * and the two row tests frame_duration and frame_is_active. The timing half follows in a later task.
 *
 * Python ints are int64_t. A Python dict keyed by int is an FdI64Map (insertion order kept, hashed); a dict keyed by
 * (group, anim) is an FdI64Map keyed by frame_data_ga_key(group, anim). Where the Python raises on a file (a missing or
 * unreadable file, a file that is too small, a source array that is not found), the loader returns an FdStatus and a
 * malloc'ed error text; frame_data_status_exc names the Python exception. Where the Python would raise on data it has
 * read (KeyError, IndexError, struct.error), the program stops with util_die, so a difference is never silent.
 *
 * Two places differ from the Python's object model, neither of which the Python's output shows:
 * - The Python's anims share one list between the (group, anim) keys that point at one sequence, and from_char_data's
 *   view shares the source's CGFrame, FrameBox and HitData objects with the CharSourceData. The C copies them, so an
 *   edit of the CharSourceData after from_char_data does not show in the view.
 * - The Python's group_tables share one list between the groups whose char_tbl entries are equal (`_is_alias_group`
 *   tests that identity with `is`). The C keeps the lists once in FdGroupTables.lists and gives each group the index of
 *   its list, so the identity is an equal index. */
#ifndef MVC2TOOLS_FRAME_DATA_H
#define MVC2TOOLS_FRAME_DATA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "c_data.h"
#include "util.h"

/* ---- the constants of frame_data.py lines 63 to 76 ---- */

#define FRAME_DATA_SPR_PRM_ROWS_SENTINEL 32
#define FRAME_DATA_SPR_PRM_ROWS 16
#define FRAME_DATA_SPR_PRM_ROW_BYTES 16
#define FRAME_DATA_CG_FRAME_SIZE 20
#define FRAME_DATA_EF_FRAME_SIZE 8
#define FRAME_DATA_ANIM_GROUPS 29
#define FRAME_DATA_GROUP_EFFECT 23
#define FRAME_DATA_FIRST_EXTRA_GROUP 27
#define FRAME_DATA_GROUP_DAMAGE 13
#define FRAME_DATA_MAX_FRAMES 256
#define FRAME_DATA_HOLD_DUR 30
#define FRAME_DATA_CHAR_SENTINEL 0x34
enum { FRAME_DATA_N_EF_GROUPS = 3 };
extern const int64_t frame_data_ef_groups[FRAME_DATA_N_EF_GROUPS]; /* EF_GROUPS = (23, 27, 28) */
bool frame_data_is_spr_char_id(int64_t char_id);                   /* char_id in SPR_CHAR_IDS ({CHAR_SENTINEL}) */

/* ---- an int -> int dict in insertion order ---- */

typedef struct {
    int64_t key, val;
} FdI64Pair;

/* A zeroed struct is an empty map. Keys are never deleted. */
typedef struct {
    FdI64Pair *ent; /* the entries in insertion order */
    size_t n, cap;
    uint32_t *slots; /* open addressing: entry index + 1, 0 for empty */
    size_t nslots;
} FdI64Map;

bool frame_data_map_get(const FdI64Map *m, int64_t key, int64_t *out); /* false when absent; out may be NULL */
bool frame_data_map_has(const FdI64Map *m, int64_t key);
void frame_data_map_set(FdI64Map *m, int64_t key, int64_t val); /* an existing key keeps its place */
void frame_data_map_free(FdI64Map *m);
void frame_data_map_copy(FdI64Map *dst, const FdI64Map *src); /* dst must be uninitialised; keeps the order */

/* The key of a (group, anim) tuple: group << 32 | anim. Both must be in 0 .. 2^31 - 1 (the program stops otherwise). */
int64_t frame_data_ga_key(int64_t group, int64_t anim);
int64_t frame_data_ga_group(int64_t key);
int64_t frame_data_ga_anim(int64_t key);

/* ---- the data ---- */

typedef VEC(CGFrame) FdFrames;
typedef VEC(SprPrm) FdSprPrmVec;

/* group_tables: Dict[int, List[int]] (group -> animation offsets). */
typedef struct {
    int64_t group;
    size_t list; /* index into FdGroupTables.lists; two groups with one index share the Python's list object */
} FdGroup;

typedef struct {
    VEC(IntVec) lists;
    VEC(FdGroup) groups; /* in the dict's order */
    FdI64Map index;      /* group -> position in groups */
} FdGroupTables;

/* group_tables[g], NULL when g is not a key */
const IntVec *frame_data_group_table(const FdGroupTables *gt, int64_t group);
void frame_data_group_tables_free(FdGroupTables *gt);

/* anims: Dict[Tuple[int, int], List[CGFrame]] */
typedef struct {
    int64_t group, anim;
    FdFrames frames;
} FdAnim;

typedef struct {
    VEC(FdAnim) v;  /* in the dict's order */
    FdI64Map index; /* frame_data_ga_key -> position in v */
} FdAnims;

const FdAnim *frame_data_anims_get(const FdAnims *a, int64_t group, int64_t anim); /* NULL when absent */
void frame_data_anims_free(FdAnims *a);

/* The (rows, start, loop) triple that read_flat_rows_binary and read_flat_rows_source return. */
typedef struct {
    FdFrames rows;
    FdI64Map start; /* frame_data_ga_key(group, anim) -> flat index of the animation's row 0 */
    FdI64Map loop;  /* flat index of an END row -> flat index it goes on from, -1 for none */
} FdFlatRows;

void frame_data_flat_rows_free(FdFlatRows *f);

/* PlDatCharData: every field of the Python dataclass, in its order. */
typedef struct {
    int64_t char_id;
    const char *source; /* "binary" or "source" (static strings) */
    FdSprPrmVec spr_prm;
    IntVec char_tbl; /* empty for the source */
    FdGroupTables group_tables;
    FdAnims anims;
    FrameBoxVec frame_boxes;
    HitDataVec hit_data; /* every comment malloc'ed */
    char *path;          /* NULL is None */
    FdFrames rows;
    FdI64Map start;
    FdI64Map loop;
    bool has_image; /* false is None */
    uint8_t *image; /* Part 5 (malloc'ed, image_len bytes, NULL when empty) */
    size_t image_len;
} FdPlDatCharData;

void frame_data_free(FdPlDatCharData *d);

/* The methods of PlDatCharData. */
const FdFrames *frame_data_frames(const FdPlDatCharData *d, int64_t group, int64_t anim); /* an empty list when absent */
bool frame_data_has_anim(const FdPlDatCharData *d, int64_t group, int64_t anim);
FrameBox frame_data_frame_box(const FdPlDatCharData *d, int64_t idx); /* a zero FrameBox when out of range */
const HitData *frame_data_hit(const FdPlDatCharData *d, int64_t atck_no); /* NULL is None */
int64_t frame_data_anim_count(const FdPlDatCharData *d, int64_t group);

/* ---- the binary reader ---- */

/* _parse_cg_frame and _parse_ef_frame: the row at buf[pos]; the program stops where struct.unpack_from would raise. */
CGFrame frame_data_parse_cg_frame(const uint8_t *buf, size_t len, int64_t pos);
CGFrame frame_data_parse_ef_frame(const uint8_t *buf, size_t len, int64_t pos);
/* _read_frames: false is the Python's None. limit < 0 is limit=None. On true, frames holds the rows (it is cleared
 * first), *end the end position and *ended whether an END_OF_DATA row ended them. size is 20 or 8. */
bool frame_data_read_frames(const uint8_t *buf, size_t len, int64_t off, int64_t size, int64_t limit, FdFrames *frames,
                            int64_t *end, bool *ended);
/* _read_char_tbl: out is cleared first. */
void frame_data_read_char_tbl(const uint8_t *buf, size_t len, int64_t spr_end, IntVec *out);
/* _read_group_tables: out must be zeroed. */
void frame_data_read_group_tables(const uint8_t *buf, size_t len, const int64_t *char_tbl, size_t n_char_tbl,
                                  FdGroupTables *out);
/* _is_alias_group: the program stops when g is not a key (the Python's KeyError). */
bool frame_data_is_alias_group(const FdGroupTables *gt, int64_t g);

/* read_char_part: the (spr_prm, char_tbl, group_tables, anims) tuple. */
typedef struct {
    FdSprPrmVec spr_prm;
    IntVec char_tbl;
    FdGroupTables group_tables;
    FdAnims anims;
} FdCharPart;

void frame_data_read_char_part(const uint8_t *buf, size_t len, int64_t char_id, FdCharPart *out); /* out is overwritten */
void frame_data_char_part_free(FdCharPart *p);

void frame_data_read_flat_rows_binary(const uint8_t *buf, size_t len, const FdGroupTables *gt, const FdAnims *anims,
                                      FdFlatRows *out);
void frame_data_read_flat_rows_source(const CharSourceData *cd, const FdAnims *anims, FdFlatRows *out);
void frame_data_read_frame_boxes(const uint8_t *buf, size_t len, FrameBoxVec *out); /* out is cleared first */
void frame_data_read_hit_data(const uint8_t *buf, size_t len, HitDataVec *out);     /* out is cleared first; comments "" */
void frame_data_hit_data_free(HitDataVec *v);                                        /* frees the comments and the array */

/* ---- loading ---- */

typedef enum {
    FD_OK = 0,
    FD_ERR_NOT_FOUND, /* FileNotFoundError: a data file of the source fallback is missing */
    FD_ERR_VALUE,     /* ValueError: a PLXX_DAT.BIN under 64 bytes, or an array the source reader does not find */
    FD_ERR_OS         /* OSError (another subclass than FileNotFoundError): a PLXX_DAT.BIN that exists but cannot be read */
} FdStatus;

const char *frame_data_status_exc(FdStatus st); /* "ok", "FileNotFoundError", "ValueError" or "OSError" */

char *frame_data_default_disc_dir(const char *repo_root);           /* <root>/ports/build-dist/disc, malloc'ed */
char *frame_data_pl_dat_path(int64_t char_id, const char *disc_dir); /* <disc>/PLXX_DAT.BIN (upper-case hex), malloc'ed */

/* load_char_binary: disc_dir NULL or "" is the default disc folder. On FD_OK *out is filled; otherwise *err holds a
 * malloc'ed text and *out is zeroed. */
FdStatus frame_data_load_char_binary(const char *repo_root, int64_t char_id, const char *disc_dir, FdPlDatCharData *out,
                                     char **err);
/* from_char_data: *out is filled from copies of cd's rows, boxes and hit data. */
void frame_data_from_char_data(int64_t char_id, const CharSourceData *cd, FdPlDatCharData *out);

/* ---- the row tests ---- */

/* frame_duration: the ticks of one row; *is_hold (may be NULL) is the hold sentinel flag. */
int64_t frame_data_frame_duration(const CGFrame *fr, int64_t hold_dur, bool *is_hold);
bool frame_data_frame_is_active(const CGFrame *fr, const FrameBox *frame_boxes, size_t n_frame_boxes, bool count_atk_flag);

#endif
