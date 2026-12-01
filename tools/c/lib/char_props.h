/* char_props: tools/move_editor/char_props.py, a character's movement and body properties in the game's C source: read,
 * explain and patch.
 *
 * Every property is one number of a per-character table in src/chrmove.c (walking, jumping, super jumping, air jumping,
 * braking, air dash) or src/chrdef.c (weight, body size, gauge rate, armour). char_props_read_character returns them as
 * CharProp entries, each with a name in words, its group, the table and the subscripts of its number, the unit, the
 * scale to dots, the file:line where the game reads it (found in the source when it reads) and a description. Jumps
 * also get a CharJump (peak height and air time), stepped frame by frame in float32 as pl_jump_move does. The constants
 * of a character's routines (the ground dash plXX_dash, an own air dash plXX_air_dash, Morrigan's and Ken's air dash
 * tables, Sentinel's flight in src/pl_fly.c) are CharConstant entries when they are one clean literal, and CharReadOnly
 * entries (with their file:line and why) when they are not.
 *
 * char_props_set_property and char_props_set_constant write one value into the source through src_patch's file
 * helpers (bytes in, only the number replaced, line endings kept); char_props_apply_change picks between them by id.
 * Every text (names, units, descriptions, the SrcPatchError messages) is the Python's, byte for byte; the texts are
 * UTF-8 (the units hold "²"). Differences from the Python:
 *  - the Python caches a file's masked text by (path, mtime_ns, size); the C reads the file each time and keeps the
 *    masked text while the bytes are the same, so a change that keeps the time and the size is seen here;
 *  - a missing file reads "cannot read PATH: [WinError 2] The system cannot find the file specified: 'PATH'", or
 *    WinError 3 "The system cannot find the path specified" when its folder is missing: the texts of Python's stat on
 *    Windows; a file that cannot be read gives src_patch's texts;
 *  - the regular expressions are pyre's (ASCII \w, \d and \s plus \x1c-\x1f), where the Python's take the latin-1
 *    letters and spaces of the decoded text (\x85, \xa0) too;
 *  - a table too short for the character's row (a Python IndexError) and a NUL byte in a source stop the program;
 *  - the description, names and expressions taken from a latin-1 source are its bytes, where the Python's str would
 *    encode a byte above 0x7f as two UTF-8 bytes.
 * A value is the Python's Number: CHAR_PROPS_INT(n) or CHAR_PROPS_FLOAT(x), so the messages print it as Python does
 * (5 and 5.0). */
#ifndef MVC2TOOLS_CHAR_PROPS_H
#define MVC2TOOLS_CHAR_PROPS_H

#include <stdbool.h>
#include <stdint.h>

#include "src_patch.h"
#include "util.h"

#define CHAR_PROPS_DOT_X 1.6666666 /* screen units in one dot sideways */
#define CHAR_PROPS_DOT_Y 2.142857  /* and up */

/* SRC_FILES and READ_SITE_FILES (the second only read, for read_at) */
extern const char *const char_props_src_files[3];
extern const char *const char_props_read_site_files[6];

/* AIR_DASH_OWN: the characters with their own TBL_AIR_DASH routine */
#define CHAR_PROPS_N_AIR_DASH_OWN 7
extern const int char_props_air_dash_own[CHAR_PROPS_N_AIR_DASH_OWN];

/* Number = Union[int, float] */
typedef struct {
    bool is_float;
    int64_t i;
    double f;
} CharPropsNum;
#define CHAR_PROPS_INT(x) ((CharPropsNum){false, (x), 0.0})
#define CHAR_PROPS_FLOAT(x) ((CharPropsNum){true, 0, (x)})

/* Prop: one number of a per-character table. Every string is malloc'ed. */
typedef struct {
    char *id, *group, *name, *table;
    char *subscripts; /* e.g. "[0x05][1]" */
    char *file;       /* repo-relative file the table is in */
    int64_t index;    /* position among the table's numbers */
    int64_t value;
    char *unit;
    bool has_scale; /* value * scale is the number in dots_unit; no scale when it is not a length */
    double scale;
    char *dots_unit, *ctype;
    int64_t lo, hi;
    StrList read_at;
    char *description;
    bool used; /* false: the game never reads this number for this character */
    char *note;
} CharProp;

/* JumpInfo: kind "jump", "super jump" or "air jump"; direction neutral, forward or back. */
typedef struct {
    const char *kind, *direction;
    double rise_speed, gravity; /* game units a frame */
    double peak, peak_dots;     /* above the take-off */
    int64_t peak_frame, air_frames;
    const char *note;
} CharJump;

/* Constant: a literal of a character's routine, clean enough to patch. kind is "dots", "raw", "frames", "table" or
 * "flight"; value_is_int is true where the Python's value is an int (the frames). Every string is malloc'ed. */
typedef struct {
    char *id, *group, *name, *file;
    int64_t line;
    char *function, *expr; /* the statement's right-hand side as written */
    double value;
    bool value_is_int;
    char *unit, *description, *kind, *axis;
    bool shared; /* changes more than this character */
} CharConstant;

/* ReadOnly: a speed that is not one clean constant, with where it is. Every string is malloc'ed. */
typedef struct {
    char *group, *name, *file;
    int64_t line;
    char *function, *expr, *why;
} CharReadOnly;

typedef struct {
    int64_t char_id;
    VEC(CharProp) props;
    VEC(CharJump) jumps;
    VEC(CharConstant) constants;
    VEC(CharReadOnly) readonly;
    const char *air_dash_family;
} CharProps;

void char_props_free(CharProps *cp);
/* get / constant: NULL where the Python raises KeyError */
CharProp *char_props_get(const CharProps *cp, const char *ident);
CharConstant *char_props_constant(const CharProps *cp, const char *ident);
/* Maximum safe magnitude of a Coil drain source argument, including
 * the Dreamcast double-gauge rule. Returns -1 for an unknown id. */
int char_props_coil_drain_max(const char *ident);
/* groups(): the groups of the props, then of the constants, each once, in order */
StrList char_props_groups(const CharProps *cp);

/* Prop.dots: false for None */
bool char_props_prop_dots(const CharProp *p, double *dots);
/* describe(), malloc'ed */
char *char_props_prop_describe(const CharProp *p);
char *char_props_constant_describe(const CharConstant *c);
char *char_props_readonly_describe(const CharReadOnly *r);

/* air_dash_family: default, rogue, doom, storm, blackheart or own */
const char *char_props_air_dash_family(int64_t char_id);

/* simulate_jump(rise_raw, grav_raw, fall_raw, ground, max_frames): has_fall false is fall_raw None (the Python's
 * defaults are no fall, ground true and 2000 frames; ground is not used, as in the Python). */
void char_props_simulate_jump(int64_t rise_raw, int64_t grav_raw, bool has_fall, int64_t fall_raw, bool ground,
                              int64_t max_frames, double *peak, int64_t *peak_frame, int64_t *air_frames);

/* read_character: every property of one character (root is the repo, or a mirror holding the source files). False
 * with *err set where the Python raises SrcPatchError. */
bool char_props_read_character(const char *root, int64_t char_id, CharProps *out, SrcPatchErr *err);

/* The writers: *written is cleared first and holds the files written (none when the value already was that one); on
 * false *err is set. err->type is "SrcPatchError", or "OverflowError" / "ValueError" for an infinite or NaN float
 * where the Python's int() or round() raises: those write nothing. A failed write (type "OSError", src_patch_write) may
 * leave the file truncated or half written, as in the Python. */
bool char_props_set_property(const char *root, int64_t char_id, const char *prop_id, CharPropsNum value,
                             StrList *written, SrcPatchErr *err);
bool char_props_set_constant(const char *root, int64_t char_id, const char *const_id, CharPropsNum value,
                             StrList *written, SrcPatchErr *err);
bool char_props_apply_change(const char *root, int64_t char_id, const char *ident, CharPropsNum value,
                             StrList *written, SrcPatchErr *err);

/* files_for: the repo-relative source files that reading and patching one character's properties use */
StrList char_props_files_for(int64_t char_id);

/* _table(root, rel, name).values: the numbers of one C table (test_copied_tables reads chrdef.c's this way). Clears
 * *values first. */
typedef VEC(int64_t) CharPropsInts;
bool char_props_table_values(const char *root, const char *rel, const char *name, CharPropsInts *values,
                             SrcPatchErr *err);

/* Frees the masked texts kept for the files read so far. */
void char_props_clear_cache(void);
/* Frees the cached files under root (a mirror folder that is going away). */
void char_props_forget_root(const char *root);
/* The number of files kept in that cache. */
size_t char_props_cache_count(void);

#endif
