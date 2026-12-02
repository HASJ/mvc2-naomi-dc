/* The editor's field helpers, ported from tools/move_editor/app.py: _parse_int and _parse_float (193-210),
 * _ChoiceModel (213-246), ScrollableFrame (249-303) and App._wire_field (822-905).
 *
 * Where it differs from app.py, and why:
 * - app_parse_int reads ASCII digits only (Python's int() also reads other Unicode decimal digits), and a whole
 *   number outside int64 is false (Python returns it). A field still reports such a number as Python does:
 *   "<name>: <its decimal digits> is outside <lo> to <hi>.", and Shift+Up / Shift+Down step it to hi or lo (Python
 *   gets the same unless a bound lies within the step of an int64 limit).
 * - app_wire_field takes numeric, lo and hi in place of Python's lo=None / hi=None, and is_spinbox in place of
 *   isinstance(w, ttk.Spinbox). The bounds are int64: the one real field caller passes 0.0 and 999.0
 *   (char_panel.py:164), so a real field's bounds print as Python floats ("is outside 0.0 to 999.0.").
 * - A refused value's reason is written to status_var (NULL: nowhere). Python's set_status also runs
 *   _refresh_statusbar: a caller that needs that traces status_var.
 * - The AppField and its variable trace go when the widget is destroyed (Python's trace stays on the variable for
 *   good and fails quietly): an AppField pointer is not valid after that (Python's _mv_* raise TclError). A
 *   destroy while apply runs, or during a write the field makes, frees it when that call returns; the call stops
 *   there (where Python's next w.get() would raise TclError).
 * - app_field_escape returns true where Python's on_escape returns "break". app_field_step on a field that is not
 *   numeric does nothing (Python raises TypeError).
 * - choice_model_at out of range is "" (Python raises IndexError).
 * - ScrollableFrame: the scrollbar and the canvas call each other through the Tcl words "<canvas> yview" and
 *   "<vbar> set" (tkinter's are Python callbacks that run the same commands). Its <Destroy> cancels the pending
 *   60 ms width timer and, when the global <MouseWheel> binding is its own, removes it (Python leaves both, and
 *   they run on a dead canvas).
 * - As every widget module, a ScrollableFrame or AppField whose widget is never destroyed is not freed at tkc_free
 *   (no <Destroy> runs then). */
#ifndef MVC2EDITOR_APP_FIELDS_H
#define MVC2EDITOR_APP_FIELDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "tkc.h"
#include "util.h"

/* _parse_int: the text stripped (Python's str.strip), then int(s, 10), then int(s, 0): "007" is 7, "0x10" is 16.
 * _parse_float: the text stripped, every "," read as ".", then float(); nan and inf are false. out may be NULL. */
bool app_parse_int(const char *text, int64_t *out);
bool app_parse_float(const char *text, double *out);
/* tkinter's IntVar.get on an existing variable: app_parse_int first, then a finite Tcl double truncated to int64. */
bool app_intvar_get(Tkc *tk, const char *var, int64_t *out);

/* _ChoiceModel: the list behind a choice with no widget. choice_model_set_current also sets the variable, as
 * ttk::combobox current does. */
typedef struct {
    Tkc *tk;
    const char *var; /* non-owning Tkc var name; NULL allowed */
    StrList values;
    int idx;
} ChoiceModel;

void choice_model_init(ChoiceModel *m, Tkc *tk, const char *var);
void choice_model_free(ChoiceModel *m);
void choice_model_set_values(ChoiceModel *m, const char *const *vals, size_t n); /* resets the index to -1 */
size_t choice_model_count(const ChoiceModel *m);
const char *choice_model_at(const ChoiceModel *m, size_t i);
int choice_model_current(const ChoiceModel *m);          /* -1 when none matches */
int choice_model_set_current(ChoiceModel *m, int index); /* sets var when valid; returns the index it keeps */

/* ScrollableFrame: a ttk::frame holding a canvas and a vertical scrollbar, with the inner ttk::frame in the canvas
 * as wide as the canvas (the first width at once, later ones 60 ms after the last resize) and the mouse wheel
 * scrolling it while the pointer is over the inner frame. Freed when its frame is destroyed. */
typedef struct ScrollableFrame ScrollableFrame;
ScrollableFrame *scrollable_frame_new(Tkc *tk, const char *parent); /* the caller packs scrollable_frame_path */
const char *scrollable_frame_path(const ScrollableFrame *sf);
const char *scrollable_frame_canvas(const ScrollableFrame *sf);
const char *scrollable_frame_inner(const ScrollableFrame *sf);
void scrollable_frame_recolor(ScrollableFrame *sf, const char *bg);

/* _wire_field: the field applies on Enter, on keypad Enter, on a spinbox arrow and when it loses the focus with
 * changed text; Escape puts back the text it had at the last focus or apply; Shift+Up / Shift+Down step a number by
 * 10 (a real one by 1.0) and apply; a numeric value that cannot be used turns the field red with the reason in
 * status_var and is not applied, and a write of usable text clears the red. widget, var and status_var are copied;
 * name "" or NULL is "Value". */
typedef void (*AppFieldApplyFn)(void *ctx);
typedef struct AppField AppField; /* owned by its widget: freed on its <Destroy> */

AppField *app_wire_field(Tkc *tk, const char *widget, const char *var, const char *status_var,
                         AppFieldApplyFn apply, void *ctx, bool numeric, int64_t lo, int64_t hi,
                         const char *name, bool real, bool is_spinbox);
/* app_wire's borrowed registry. Detach with NULL before the map is freed. */
void app_field_set_registry(AppField *f, StrMap *registry);

/* What the bindings run, for tests and scripts (Python's _mv_focus_in / _mv_commit / _mv_escape / _mv_step): a
 * withdrawn window has no focus to send key events to. trigger: "enter", "focusout", "spin" or another word. */
void app_field_focus_in(AppField *f);
void app_field_commit(AppField *f, const char *trigger);
bool app_field_escape(AppField *f); /* true: the text was put back ("break") */
void app_field_reset_orig(AppField *f); /* state["orig"] = None, as a field that never had the focus: Escape does nothing */
void app_field_step(AppField *f, int delta);

#endif
