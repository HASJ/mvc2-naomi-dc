/* src_patch: tools/move_editor/src_patch.py, the writers that change one gameplay constant in the game's C source.
 *
 * Each writer reads the file as bytes, replaces only the characters of the value (the surrounding text, spacing,
 * comments and line endings stay as they were) and gives the list of files it wrote: the path, or nothing when the
 * value already was the one asked for (nothing is written then). A value that cannot be changed on its own returns
 * false with a SrcPatchError and writes nothing. What the readers of frame_data find, these write back:
 *
 *  - src_patch_set_assist / src_patch_set_unison: the move (pl_sp_type) and strength (atck_level) of one pl_personal
 *    slot in plXX_sp_assist / plXX_sp_unison (src/s_plXX.c), with the same slot of the twin routine (plXX_sp_zero,
 *    plXX_sp_gattai) in the same write when twin is true and the twin is a copy of the main routine;
 *  - src_patch_set_counter: plXX_sp_zero alone;
 *  - src_patch_set_entry_offset: change_in_ofs_tbl[char][slot] (src/chrdef.c);
 *  - src_patch_set_assist_type: sel_glow_step_tbl[char][slot] (src/sel_light.c);
 *  - src_patch_set_timer_frames: the length of a Timer_Gauge_Set timer (FdTimerDuration).
 * Every writer calls frame_data_clear_source_caches after it writes.
 *
 * A path is pathlib's str(Path(root) / "src" / name) (backup_git_path_join). The texts of the SrcPatchError messages
 * are the Python's, byte for byte. Differences from the Python:
 *  - "cannot read PATH: ..." ends with the Python's OSError text for a missing file ("[Errno 2] No such file or
 *    directory: 'PATH'"); any other failure to read reads "[Errno 13] Permission denied: 'PATH'", which is what Python
 *    says for a directory or a locked file but not for every other OSError;
 *  - a failed write returns false with type "OSError" ("cannot write PATH"), where the Python raises OSError;
 *  - the move-name check (pl<id>_sp_\w+) and the #define search are ASCII, where the Python's \w also takes the
 *    letters of latin-1 (a macro such as pl00_sp_\xe9 passes the Python's first check and fails here; both refuse it);
 *  - a source file that holds a NUL byte stops the program (the C strings cannot hold it);
 *  - set_assist_type stops the program when src/sel_light.c or src/sel_label.c is missing or unreadable (frame_data's
 *    reader), where the Python raises FileNotFoundError or another OSError.
 * The slot is the Python's Union[str, int]: a name (alpha, beta, gamma) or an index. */
#ifndef MVC2TOOLS_SRC_PATCH_H
#define MVC2TOOLS_SRC_PATCH_H

#include <stdbool.h>
#include <stdint.h>

#include "frame_data.h"
#include "util.h"

typedef struct {
    const char *type; /* "SrcPatchError" or "OSError"; NULL for none */
    char *msg;        /* malloc'ed: str(exception) */
} SrcPatchErr;

void src_patch_err_free(SrcPatchErr *e);

/* A slot: name non-NULL is the str form, else index is the int form. */
typedef struct {
    const char *name;
    int64_t index;
} SrcPatchSlot;
#define SRC_PATCH_SLOT_NAME(s) ((SrcPatchSlot){(s), 0})
#define SRC_PATCH_SLOT_INDEX(i) ((SrcPatchSlot){NULL, (i)})

/* Optional[int]: set false is None. */
typedef struct {
    bool set;
    int64_t v;
} SrcPatchOpt;
#define SRC_PATCH_NONE ((SrcPatchOpt){false, 0})
#define SRC_PATCH_INT(x) ((SrcPatchOpt){true, (x)})

/* SLOT_NAMES: alpha, beta, gamma */
#define src_patch_slot_names frame_data_assist_names

/* The number of calls of the Python's _write (a test hook: test_assist_change_reaches_the_counter mocks _write to count
 * them). */
extern int src_patch_write_calls;

/* In every writer: *written is cleared first and holds the files written (none or one); on false *err is set (free it
 * with src_patch_err_free). A SrcPatchError writes nothing; a failed write (type "OSError") may leave the file
 * truncated or half written, since it is opened for writing in place, as the Python's _write opens it. macro NULL is
 * None. */
bool src_patch_set_assist(const char *root, int64_t char_id, SrcPatchSlot slot, const char *macro, SrcPatchOpt level,
                          bool twin, StrList *written, SrcPatchErr *err);
bool src_patch_set_unison(const char *root, int64_t char_id, SrcPatchSlot slot, const char *macro, SrcPatchOpt level,
                          SrcPatchOpt entry, bool twin, StrList *written, SrcPatchErr *err);
bool src_patch_set_counter(const char *root, int64_t char_id, SrcPatchSlot slot, const char *macro, SrcPatchOpt level,
                           StrList *written, SrcPatchErr *err);
bool src_patch_set_entry_offset(const char *root, int64_t char_id, SrcPatchSlot slot, int64_t value, StrList *written,
                                SrcPatchErr *err);
bool src_patch_set_assist_type(const char *root, int64_t char_id, SrcPatchSlot slot, int64_t value, StrList *written,
                               SrcPatchErr *err);
/* set_timer_frames: td->frames and td->value_len are updated when it succeeds, as the Python updates the object. */
bool src_patch_set_timer_frames(const char *root, FdTimerDuration *td, int64_t frames, StrList *written,
                                SrcPatchErr *err);

/* ---- the file helpers char_props shares (the Python's _read, _write, _apply, _check_char) ---- */

/* An edit of _apply: text[start:end] becomes text. */
typedef struct {
    size_t start, end;
    char *text; /* malloc'ed */
} SrcPatchEdit;
typedef VEC(SrcPatchEdit) SrcPatchEdits;
void src_patch_edit_push(SrcPatchEdits *v, size_t start, size_t end, const char *text);
void src_patch_edits_free(SrcPatchEdits *v);
/* _apply: the edits made from the last to the first (it sorts *edits). Malloc'ed. */
char *src_patch_apply(const char *text, SrcPatchEdits *edits);
/* _read: the file's bytes, NULL with *err set ("cannot read PATH: ..."). */
char *src_patch_read(const char *path, SrcPatchErr *err);
/* _write: writes new_text when it differs from old and appends path to *written (not cleared here). A failed write
 * (false, "OSError") may leave the file truncated or half written. */
bool src_patch_write(const char *path, const char *old, const char *new_text, StrList *written, SrcPatchErr *err);
/* _check_char: "character id N is outside 0x00-0x3a" */
bool src_patch_check_char(int64_t char_id, SrcPatchErr *err);
/* A SrcPatchError with the printf-formatted text; returns false. */
bool src_patch_fail(SrcPatchErr *err, const char *fmt, ...) UTIL_PRINTF(2, 3);

#endif
