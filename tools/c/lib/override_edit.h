/* override_edit: tools/move_editor/override_edit.py, the editing of the hand-written fields of a character's movelist
 * page (move_overrides/char_XX.json): where each kind of move keeps its name, properties and measure hints in the
 * override file, what the editor's panel shows for them (describe), and the writes (set_field, set_traits).
 *
 * `over` is the editor's working copy of the file, a loaded value (move_catalog_load_overrides) that the functions
 * read and change in place; the snapshot that tells whether a write changed it is move_catalog_dump_overrides. `em`
 * is the part of an editor_data.EditorMove the module reads (OeMove), filled by the caller.
 *
 * Every exception the Python raises on purpose is a ValueError: a function that can fail returns false with its text
 * in *err (malloc'ed). As in the Python, a write that fails after it found its place leaves the parents it added
 * (set_field "distance" "far" on a special adds moves.KEY.measure.VKEY = {}).
 *
 * Differences from the Python:
 *  - where the Python fails on a malformed file, with an AttributeError or a TypeError (a `command_normals` that is
 *    not a list of objects, a `moves` or a `moves[key]` that is not an object, a `followups` that is not a list of
 *    objects, a `command` that is no string, `traits` that is a number, a properties value that is neither a str
 *    nor a list nor an object), or with the IndexError of a follow-up row without ">" in its id, the
 *    program stops with util_die, so a difference is never silent; the override files raise none of them;
 *  - the text is matched as bytes: strip, splitlines, str.upper (of _normalize_key) and str.lower and \W (of
 *    _cmd_id) know the ASCII letters, digits and spaces only, as gen_build_rows does;
 *  - strings are C strings: a key or a value that holds a NUL byte is cut there. */
#ifndef MVC2TOOLS_OVERRIDE_EDIT_H
#define MVC2TOOLS_OVERRIDE_EDIT_H

#include <stdbool.h>
#include <stddef.h>

#include "pyjson.h"
#include "util.h"

#define OVERRIDE_EDIT_N_FIELDS 8

extern const char *const override_edit_fields[OVERRIDE_EDIT_N_FIELDS]; /* FIELDS: name ... skip */
extern const char *const override_edit_text_fields[5];                 /* TEXT_FIELDS */
extern const char *const override_edit_flag_fields[3];                 /* FLAG_FIELDS: non_attack, attack, skip */
extern const char *const override_edit_distances[2];                   /* DISTANCES: close, mid */

/* What override_edit reads of an editor_data.EditorMove. Every string is non-NULL. */
typedef struct {
    const char *label;
    const char *input;
    const char *move_id;
    const char *catalog_key;
    const char *vkey;
    bool assist;          /* em.assist is not None */
    const PyJson *recipe; /* em.row.recipe; NULL when em.row is None */
} OeMove;

/* FieldState: what the panel shows for one field. A flag field's value is `flag`, a text field's is `text`. */
typedef struct {
    bool enabled;
    bool is_flag;
    bool flag;
    char *text; /* NULL for a flag field */
    char *note;
} OeFieldState;

/* _kind(em): "assist", the row's recipe kind as str(), or "". Malloc'ed. */
char *override_edit_kind(const OeMove *em);

/* _cmd_entry(em, over): the command_normals entry that makes this command normal's row, NULL for None. */
PyJson *override_edit_cmd_entry(const OeMove *em, const PyJson *over);

/* parse_properties(text): comma-separated, blanks dropped. */
StrList override_edit_parse_properties(const char *text);

/* describe(em, over): the fields in the order of override_edit_fields. `over` is not changed. */
void override_edit_describe(const OeMove *em, const PyJson *over, OeFieldState out[OVERRIDE_EDIT_N_FIELDS]);
void override_edit_field_states_free(OeFieldState states[OVERRIDE_EDIT_N_FIELDS]);

/* set_field(em, over, field, value): true with *changed (whether the dump of `over` changed), or false with the
 * ValueError's text in *err. `value` is the Python's: a str, a bool, or for "properties" a list. */
bool override_edit_set_field(const OeMove *em, PyJson *over, const char *field, const PyJson *value, bool *changed,
                             char **err);

/* get_traits, set_traits (true when `over` changed) and traits_text (malloc'ed). */
StrList override_edit_get_traits(const PyJson *over);
bool override_edit_set_traits(PyJson *over, const char *text);
char *override_edit_traits_text(const PyJson *over);

#endif
