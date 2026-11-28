/* Suite app_fields: editor/app_fields.c (app.py _parse_int, _parse_float, _ChoiceModel, ScrollableFrame,
 * _wire_field) on withdrawn roots with no main loop. A withdrawn window has no focus, so a key or wheel binding is
 * run the way Tk runs it (run_binding, turn_wheel) rather than with event generate; focus, crossing and configure
 * events are generated. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <windows.h>

#include "app_fields.h"
#include "test.h"
#include "tkc.h"
#include "util.h"

void suite_app_fields(void);

static int errors;
static void on_error(void *ctx, const char *msg)
{
    (void)ctx;
    errors++;
    fprintf(stderr, "app_fields: callback died: %s\n", msg);
}

static Tkc *open_tk(void)
{
    char *err = NULL;
    Tkc *tk = tkc_new(true, &err);
    CHECK_STR_EQ(err, NULL);
    free(err);
    errors = 0;
    if (tk) tkc_set_error_handler(tk, on_error, NULL);
    return tk;
}

static char *result_copy(Tkc *tk)
{
    return util_xstrdup(tkc_result(tk));
}

/* ---- _parse_int, _parse_float ---- */

static int64_t parsed_int(const char *text)
{
    int64_t v = -999;
    return app_parse_int(text, &v) ? v : -999;
}

static double parsed_float(const char *text)
{
    double v = -999.0;
    return app_parse_float(text, &v) ? v : -999.0;
}

static void test_parse_int_and_float(void)
{
    CHECK_INT_EQ(parsed_int("007"), 7); /* base 10 first: base 0 refuses the leading zero */
    CHECK_INT_EQ(parsed_int(" 0x10 "), 16);
    CHECK_INT_EQ(parsed_int("-5"), -5);
    CHECK_INT_EQ(parsed_int("0b101"), 5);
    CHECK_INT_EQ(parsed_int("0o17"), 15);
    CHECK_INT_EQ(parsed_int("1_000"), 1000);
    CHECK_INT_EQ(parsed_int("\xC2\xA0" "12" "\xE3\x80\x80"), 12); /* U+00A0, U+3000: str.strip() strips them */
    CHECK(!app_parse_int("banana", NULL));
    CHECK(!app_parse_int("", NULL));
    CHECK(!app_parse_int("1.5", NULL));
    CHECK(!app_parse_int("0x", NULL));
    CHECK(!app_parse_int("99999999999999999999", NULL)); /* past int64: false, and the program goes on */

    CHECK(parsed_float("1,25") == 1.25); /* a comma works as the point */
    CHECK(parsed_float(" -3.5 ") == -3.5);
    CHECK(parsed_float("1e3") == 1000.0);
    CHECK(!app_parse_float("nan", NULL));
    CHECK(!app_parse_float("inf", NULL));
    CHECK(!app_parse_float("-Infinity", NULL));
    CHECK(!app_parse_float("1e999", NULL)); /* float() gives inf: not finite */
    CHECK(!app_parse_float("1,2,3", NULL));
    CHECK(!app_parse_float("banana", NULL));
    CHECK(!app_parse_float("", NULL));
}

static void test_intvar_get_reads_as_tkinter(void)
{
    Tkc *tk = open_tk();
    if (!tk) return;
    const char *var = tkc_var(tk, "intvar");
    static const struct {
        const char *text;
        int64_t value;
    } valid[] = {
        {"12", 12}, {"-3", -3}, {" 7 ", 7}, {"0x10", 16}, {"010", 10}, {"1.5", 1}, {"-1.5", -1}, {"12.0", 12},
        {"-9223372036854775808.0", INT64_MIN}, {"9223372036854775807", INT64_MAX},
    };
    for (size_t i = 0; i < sizeof valid / sizeof valid[0]; i++) {
        int64_t value = 0;
        tkc_var_set(tk, var, valid[i].text);
        CHECK(app_intvar_get(tk, var, &value));
        CHECK_INT_EQ(value, valid[i].value);
    }
    static const char *const invalid[] = {
        "abc", "", "inf", "nan", "9223372036854775808", "9223372036854775808.0", "-1e19",
    };
    for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; i++) {
        int64_t value = 123;
        tkc_var_set(tk, var, invalid[i]);
        CHECK(!app_intvar_get(tk, var, &value));
        CHECK_INT_EQ(value, 123);
    }
    tkc_free(tk);
    CHECK_INT_EQ(errors, 0);
}

/* ---- _ChoiceModel ---- */

static void test_choice_model_tracks_var_and_index(void)
{
    Tkc *tk = open_tk();
    if (!tk) return;
    const char *v = tkc_var(tk, "cm_var");
    ChoiceModel m;
    choice_model_init(&m, tk, v);
    CHECK_INT_EQ(choice_model_current(&m), -1);
    static const char *const vals[3] = {"Alpha", "Beta", "Gamma"};
    choice_model_set_values(&m, vals, 3);
    CHECK_INT_EQ(choice_model_count(&m), 3);
    CHECK_STR_EQ(choice_model_at(&m, 2), "Gamma");

    CHECK_INT_EQ(choice_model_set_current(&m, 1), 1); /* picking a row sets the variable */
    CHECK_STR_EQ(tkc_var_get(tk, v), "Beta");
    CHECK_INT_EQ(choice_model_current(&m), 1);
    CHECK_INT_EQ(choice_model_set_current(&m, 9), 1); /* out of range keeps the index and the variable */
    CHECK_INT_EQ(choice_model_set_current(&m, -1), 1);
    CHECK_STR_EQ(tkc_var_get(tk, v), "Beta");

    tkc_var_set(tk, v, "Gamma"); /* the variable set elsewhere to a listed value */
    CHECK_INT_EQ(choice_model_current(&m), 2);
    tkc_var_set(tk, v, "Other");
    CHECK_INT_EQ(choice_model_current(&m), -1);

    static const char *const dup[3] = {"A", "B", "A"};
    choice_model_set_values(&m, dup, 3);
    tkc_var_set(tk, v, "B");
    CHECK_INT_EQ(choice_model_current(&m), 1); /* new values reset the index; the variable still finds its row */
    CHECK_INT_EQ(choice_model_set_current(&m, 2), 2);
    CHECK_INT_EQ(choice_model_current(&m), 2); /* the picked row wins over the first equal one */

    choice_model_set_values(&m, NULL, 0); /* empty reset */
    CHECK_INT_EQ(choice_model_count(&m), 0);
    CHECK_INT_EQ(choice_model_current(&m), -1);
    CHECK_INT_EQ(choice_model_set_current(&m, 0), -1);
    choice_model_free(&m);

    ChoiceModel bare; /* no variable */
    choice_model_init(&bare, tk, NULL);
    choice_model_set_values(&bare, vals, 3);
    CHECK_INT_EQ(choice_model_set_current(&bare, 2), 2);
    CHECK_INT_EQ(choice_model_current(&bare), 2);
    choice_model_free(&bare);

    tkc_free(tk);
    CHECK_INT_EQ(errors, 0);
}

/* ---- ScrollableFrame ---- */

/* The width the canvas gives the inner frame's window item (its only item). */
static char *window_width(Tkc *tk, const char *canvas)
{
    TKC(tk, canvas, "find", "all");
    char *id = result_copy(tk);
    TKC(tk, canvas, "itemcget", id, "-width");
    free(id);
    return result_copy(tk);
}

static void check_window_width(Tkc *tk, const char *canvas, const char *want)
{
    char *w = window_width(tk, canvas);
    CHECK_STR_EQ(w, want);
    free(w);
}

static void resize(Tkc *tk, const char *widget, const char *width)
{
    TKC(tk, "event", "generate", widget, "<Configure>", "-width", width, "-height", "200");
}

/* The first number of "<canvas> yview". */
static double yview_top(Tkc *tk, const char *canvas)
{
    TKC(tk, canvas, "yview");
    StrList w = tkc_result_list(tk);
    double top = w.n ? strtod(w.v[0], NULL) : -1.0;
    strlist_free(&w);
    return top;
}

static bool close_to(double a, double b)
{
    return a - b < 1e-9 && b - a < 1e-9;
}

/* A wheel turn as Tk runs the "all" binding (a generated <MouseWheel> goes to the focus, which a withdrawn window
 * does not have): tkc_bind's command gets %W %x %y %X %Y %s %k %K %A %D %w %h. False when nothing is bound. */
static bool turn_wheel(Tkc *tk, const char *over, const char *delta)
{
    TKC(tk, "bind", "all", "<MouseWheel>");
    StrList w = tkc_result_list(tk);
    bool bound = w.n > 0;
    if (bound) {
        const char *argv[13] = {w.v[0], over, "0", "0", "0", "0", "0", "0", "", "", delta, "0", "0"};
        CHECK(tkc_try_v(tk, argv, 13));
    }
    strlist_free(&w);
    return bound;
}

static const char *wheel_binding(Tkc *tk)
{
    TKC(tk, "bind", "all", "<MouseWheel>");
    return tkc_result(tk);
}

/* Runs the command prefix that the widget's option holds with two more words, as Tk does. */
static void run_prefix(Tkc *tk, const char *widget, const char *option, const char *a, const char *b)
{
    TKC(tk, widget, "cget", option);
    StrList w = tkc_result_list(tk);
    CHECK_INT_EQ(w.n, 2);
    if (w.n == 2) {
        const char *argv[4] = {w.v[0], w.v[1], a, b};
        CHECK(tkc_try_v(tk, argv, 4));
    }
    strlist_free(&w);
}

/* The scrollbar: the frame's child that is not the canvas. Malloc'ed. */
static char *scrollbar_of(Tkc *tk, const ScrollableFrame *sf)
{
    TKC(tk, "winfo", "children", scrollable_frame_path(sf));
    StrList kids = tkc_result_list(tk);
    char *bar = NULL;
    for (size_t i = 0; i < kids.n; i++)
        if (strcmp(kids.v[i], scrollable_frame_canvas(sf))) bar = util_xstrdup(kids.v[i]);
    strlist_free(&kids);
    return bar ? bar : util_xstrdup("");
}

static bool exists(Tkc *tk, const char *path)
{
    TKC(tk, "winfo", "exists", path);
    return !strcmp(tkc_result(tk), "1");
}

static void test_scrollable_frame_configure_recolor_wheel_and_destroy(void)
{
    Tkc *tk = open_tk();
    if (!tk) return;
    ScrollableFrame *sf = scrollable_frame_new(tk, ".");
    const char *path = scrollable_frame_path(sf);
    const char *canvas = scrollable_frame_canvas(sf);
    const char *inner = scrollable_frame_inner(sf);
    TKW(tk, "ttk::label", inner, "lbl", "-text", "inside");
    tkc_update(tk);

    /* The frame holds a canvas whose window item is the inner frame, and a vertical scrollbar. */
    TKC(tk, "winfo", "class", path);
    CHECK_STR_EQ(tkc_result(tk), "TFrame");
    TKC(tk, "winfo", "class", canvas);
    CHECK_STR_EQ(tkc_result(tk), "Canvas");
    TKC(tk, "winfo", "class", inner);
    CHECK_STR_EQ(tkc_result(tk), "TFrame");
    TKC(tk, canvas, "find", "all");
    char *id = result_copy(tk);
    TKC(tk, canvas, "itemcget", id, "-window");
    CHECK_STR_EQ(tkc_result(tk), inner);
    free(id);
    char *bar = scrollbar_of(tk, sf);
    TKC(tk, "winfo", "class", bar);
    CHECK_STR_EQ(tkc_result(tk), "TScrollbar");
    TKC(tk, bar, "cget", "-orient");
    CHECK_STR_EQ(tkc_result(tk), "vertical");

    /* A resize gives the inner frame the canvas width: the first at once, later ones 60 ms after the last. */
    resize(tk, canvas, "320");
    check_window_width(tk, canvas, "320");
    resize(tk, canvas, "480");
    resize(tk, canvas, "500");
    check_window_width(tk, canvas, "320");
    Sleep(90);
    tkc_update(tk);
    check_window_width(tk, canvas, "500");

    /* The inner frame's resize sets the scroll region to everything on the canvas. */
    TKC(tk, canvas, "configure", "-scrollregion", "");
    resize(tk, inner, "500");
    TKC(tk, canvas, "bbox", "all");
    char *box = result_copy(tk);
    CHECK(*box != '\0');
    TKC(tk, canvas, "cget", "-scrollregion");
    CHECK_STR_EQ(tkc_result(tk), box);
    free(box);

    /* Dragging the scrollbar moves the canvas, and the canvas moves the scrollbar. */
    TKC(tk, canvas, "configure", "-scrollregion", "0 0 100 1000", "-yscrollincrement", "10");
    run_prefix(tk, bar, "-command", "moveto", "0.5");
    CHECK(close_to(yview_top(tk, canvas), 0.5));
    run_prefix(tk, canvas, "-yscrollcommand", "0.25", "0.75");
    TKC(tk, bar, "get");
    CHECK_STR_EQ(tkc_result(tk), "0.25 0.75");
    TKC(tk, canvas, "yview", "moveto", "0");

    /* The wheel scrolls 3 units while the pointer is over the inner frame, and nothing once it left. */
    CHECK_STR_EQ(wheel_binding(tk), "");
    TKC(tk, "event", "generate", inner, "<Enter>");
    CHECK(*wheel_binding(tk) != '\0');
    CHECK(turn_wheel(tk, inner, "-120")); /* towards the user: down */
    CHECK(close_to(yview_top(tk, canvas), 0.03));
    CHECK(turn_wheel(tk, inner, "120"));
    CHECK(close_to(yview_top(tk, canvas), 0.0));
    TKC(tk, "event", "generate", inner, "<Leave>");
    CHECK_STR_EQ(wheel_binding(tk), "");
    CHECK(!turn_wheel(tk, inner, "-120"));
    CHECK(close_to(yview_top(tk, canvas), 0.0));

    scrollable_frame_recolor(sf, "#112233");
    TKC(tk, canvas, "cget", "-background");
    CHECK_STR_EQ(tkc_result(tk), "#112233");

    /* A second frame entered after the first takes the wheel; destroying the first leaves it working. */
    TKC(tk, "event", "generate", inner, "<Enter>");
    ScrollableFrame *sf2 = scrollable_frame_new(tk, ".");
    const char *path2 = scrollable_frame_path(sf2);
    const char *canvas2 = scrollable_frame_canvas(sf2);
    const char *inner2 = scrollable_frame_inner(sf2);
    TKC(tk, canvas2, "configure", "-scrollregion", "0 0 100 1000", "-yscrollincrement", "10");
    TKC(tk, "event", "generate", inner2, "<Enter>");
    char *second = util_xstrdup(wheel_binding(tk));
    tkc_destroy(tk, path);
    CHECK(!exists(tk, path));
    CHECK_STR_EQ(wheel_binding(tk), second);
    free(second);
    CHECK(turn_wheel(tk, inner2, "-120"));
    CHECK(close_to(yview_top(tk, canvas2), 0.03));

    /* Destroyed with its wheel bound and a 60 ms width timer pending: the binding goes and the timer never runs
     * (it would report the dead canvas to the error handler). */
    resize(tk, canvas2, "300");
    resize(tk, canvas2, "310");
    tkc_destroy(tk, path2);
    CHECK_STR_EQ(wheel_binding(tk), "");
    Sleep(90);
    tkc_update(tk);
    CHECK_INT_EQ(errors, 0);

    /* A frame removed by a plain Tcl destroy (a parent's, say) takes its wheel binding with it too. */
    ScrollableFrame *sf3 = scrollable_frame_new(tk, ".");
    TKC(tk, "event", "generate", scrollable_frame_inner(sf3), "<Enter>");
    CHECK(*wheel_binding(tk) != '\0');
    TKC(tk, "destroy", scrollable_frame_path(sf3));
    CHECK_STR_EQ(wheel_binding(tk), "");
    tkc_update(tk);

    free(bar);
    tkc_free(tk);
    CHECK_INT_EQ(errors, 0);
}

/* ---- _wire_field ---- */

typedef struct {
    Tkc *tk;
    const char *var;
    int n;          /* applies */
    char last[64];  /* the variable at the last apply */
    const char *kill; /* a widget the next apply destroys, or NULL */
} Applied;

static void record_apply(void *ctx)
{
    Applied *a = ctx;
    a->n++;
    snprintf(a->last, sizeof a->last, "%s", tkc_var_get(a->tk, a->var));
    if (a->kill) {
        const char *w = a->kill;
        a->kill = NULL;
        tkc_destroy(a->tk, w);
    }
}

static bool invalid(Tkc *tk, const char *widget)
{
    TKC(tk, widget, "instate", "invalid");
    return !strcmp(tkc_result(tk), "1");
}

/* What typing does to the field: the widget's text changes, and the widget writes its variable. */
static void type_text(Tkc *tk, const char *widget, const char *text)
{
    TKC(tk, widget, "delete", "0", "end");
    TKC(tk, widget, "insert", "0", text);
}

/* Runs the widget's binding for sequence as Tk does on that key; Tcl's return code: 0 ok, 3 break, -1 unbound. */
static int run_binding(Tkc *tk, const char *widget, const char *sequence)
{
    TKC(tk, "bind", widget, sequence);
    StrList w = tkc_result_list(tk);
    int code = -1;
    if (w.n) {
        TKC(tk, "catch", w.v[0]);
        code = atoi(tkc_result(tk));
    }
    strlist_free(&w);
    return code;
}

static void check_status(Tkc *tk, const char *status, const char *want)
{
    CHECK_STR_EQ(tkc_var_get(tk, status), want);
}

/* A trace that destroys a widget at the next write of its variable. */
typedef struct {
    Tkc *tk;
    const char *widget;
} Killer;

static void kill_on_write(void *ctx)
{
    Killer *k = ctx;
    if (!k->widget) return;
    const char *w = k->widget;
    k->widget = NULL;
    tkc_destroy(k->tk, w);
}

/* Nothing of a destroyed field runs: a write of its variable runs no command on the dead widget (tkc_error keeps
 * the marker) and reports nothing. */
static void check_nothing_runs(Tkc *tk, const char *var, const char *value)
{
    CHECK(!TKC_TRY(tk, "error", "marker"));
    tkc_var_set(tk, var, value);
    tkc_update(tk);
    CHECK_STR_EQ(tkc_error(tk), "marker");
    CHECK_INT_EQ(errors, 0);
}

static void test_wire_field_commit_invalid_escape_and_step(void)
{
    Tkc *tk = open_tk();
    if (!tk) return;
    const char *status = tkc_var(tk, "wf_status");
    const char *var = tkc_var(tk, "wf_ctr");
    tkc_var_set(tk, var, "10");
    const char *sp = TKW(tk, "ttk::spinbox", ".", "sp", "-from", "0", "-to", "255", "-increment", "1",
                         "-textvariable", var);
    Applied a = {tk, var, 0, "", NULL};
    AppField *f = app_wire_field(tk, sp, var, status, record_apply, &a, true, 0, 255, "Duration", false, true);

    /* Escape before the field had the focus or applied puts nothing back and lets the key through. */
    CHECK_INT_EQ(run_binding(tk, sp, "<Escape>"), 0);
    CHECK_STR_EQ(tkc_var_get(tk, var), "10");

    /* test_frame_field_applies_on_focus_loss (LayoutShellTests, test_layout_shell.py): a changed value applies
     * when the field loses the focus; leaving it unchanged applies nothing. */
    TKC(tk, "event", "generate", sp, "<FocusIn>");
    tkc_var_set(tk, var, "42");
    TKC(tk, "event", "generate", sp, "<FocusOut>");
    CHECK_INT_EQ(a.n, 1);
    CHECK_STR_EQ(a.last, "42");
    TKC(tk, "event", "generate", sp, "<FocusIn>");
    TKC(tk, "event", "generate", sp, "<FocusOut>");
    CHECK_INT_EQ(a.n, 1);

    /* Enter and keypad Enter apply, and let the key through. */
    type_text(tk, sp, "43");
    CHECK_INT_EQ(run_binding(tk, sp, "<Return>"), 0);
    CHECK_INT_EQ(a.n, 2);
    CHECK_STR_EQ(a.last, "43");
    type_text(tk, sp, "44");
    CHECK_INT_EQ(run_binding(tk, sp, "<KP_Enter>"), 0);
    CHECK_INT_EQ(a.n, 3);

    /* test_unusable_frame_value_turns_the_field_red (LayoutShellTests): unusable text turns the field red with
     * the reason in the status bar and applies nothing; a usable value applied clears the red. */
    TKC(tk, "event", "generate", sp, "<FocusIn>");
    type_text(tk, sp, "banana");
    app_field_commit(f, "return");
    CHECK(invalid(tk, sp));
    check_status(tk, status, "Duration: 'banana' is not a whole number (use 0 to 255).");
    CHECK_INT_EQ(a.n, 3);
    tkc_var_set(tk, var, "44");
    app_field_commit(f, "return");
    CHECK(!invalid(tk, sp));
    CHECK_INT_EQ(a.n, 4);

    /* Out of range, and the same through a focus loss. */
    type_text(tk, sp, "300");
    app_field_commit(f, "enter");
    CHECK(invalid(tk, sp));
    check_status(tk, status, "Duration: 300 is outside 0 to 255.");
    type_text(tk, sp, "-7");
    TKC(tk, "event", "generate", sp, "<FocusOut>");
    check_status(tk, status, "Duration: -7 is outside 0 to 255.");
    CHECK_INT_EQ(a.n, 4);

    /* Typing more unusable text keeps the red; typing usable text clears it before anything applies. */
    type_text(tk, sp, "301");
    CHECK(invalid(tk, sp));
    type_text(tk, sp, "25");
    CHECK(!invalid(tk, sp));
    CHECK_INT_EQ(a.n, 4);

    /* Escape puts back the text of the last apply, clears the red and stops the key. */
    type_text(tk, sp, "banana");
    app_field_commit(f, "enter");
    CHECK(invalid(tk, sp));
    CHECK_INT_EQ(run_binding(tk, sp, "<Escape>"), 3);
    CHECK_STR_EQ(tkc_var_get(tk, var), "44");
    CHECK(!invalid(tk, sp));
    CHECK_INT_EQ(a.n, 4);
    CHECK(app_field_escape(f));

    /* Whole numbers as typed: decimal, 0x / 0b prefixes, Unicode spaces around; huge ones are only out of range. */
    type_text(tk, sp, " 0x10 ");
    app_field_commit(f, "enter");
    CHECK_INT_EQ(a.n, 5);
    type_text(tk, sp, "007");
    app_field_commit(f, "enter");
    CHECK_INT_EQ(a.n, 6);
    type_text(tk, sp, "99999999999999999999");
    app_field_commit(f, "enter");
    check_status(tk, status, "Duration: 99999999999999999999 is outside 0 to 255.");
    type_text(tk, sp, "0x1_0000_0000_0000_0000");
    app_field_commit(f, "enter");
    check_status(tk, status, "Duration: 18446744073709551616 is outside 0 to 255.");
    type_text(tk, sp, "-0x20");
    app_field_commit(f, "enter");
    check_status(tk, status, "Duration: -32 is outside 0 to 255.");
    type_text(tk, sp, "\xC2\xA0" "banana "); /* U+00A0 */
    app_field_commit(f, "enter");
    check_status(tk, status, "Duration: 'banana' is not a whole number (use 0 to 255).");
    CHECK_INT_EQ(a.n, 6);
    CHECK_INT_EQ(errors, 0);

    /* Shift+Up / Shift+Down step by 10 within the bounds, apply, and stop the key; unusable text steps from lo. */
    type_text(tk, sp, "35");
    CHECK_INT_EQ(run_binding(tk, sp, "<Shift-Up>"), 3);
    CHECK_STR_EQ(tkc_var_get(tk, var), "45");
    CHECK_INT_EQ(a.n, 7);
    CHECK_STR_EQ(a.last, "45");
    CHECK_INT_EQ(run_binding(tk, sp, "<Shift-Down>"), 3);
    CHECK_STR_EQ(tkc_var_get(tk, var), "35");
    CHECK_INT_EQ(a.n, 8);
    type_text(tk, sp, "250");
    app_field_step(f, 10);
    CHECK_STR_EQ(tkc_var_get(tk, var), "255");
    type_text(tk, sp, "5");
    app_field_step(f, -10);
    CHECK_STR_EQ(tkc_var_get(tk, var), "0");
    type_text(tk, sp, "banana");
    app_field_step(f, 10);
    CHECK_STR_EQ(tkc_var_get(tk, var), "10");
    CHECK(!invalid(tk, sp));
    type_text(tk, sp, "99999999999999999999");
    app_field_step(f, -10);
    CHECK_STR_EQ(tkc_var_get(tk, var), "255");
    CHECK_INT_EQ(a.n, 12);

    /* A spinbox arrow applies, and counts as the text being applied: the focus loss after it applies nothing. */
    TKC(tk, "event", "generate", sp, "<FocusIn>");
    TKC(tk, "ttk::spinbox::Spin", sp, "1");
    CHECK_STR_EQ(tkc_var_get(tk, var), "255");
    tkc_var_set(tk, var, "20");
    TKC(tk, "ttk::spinbox::Spin", sp, "1");
    CHECK_STR_EQ(tkc_var_get(tk, var), "21");
    CHECK_INT_EQ(a.n, 14);
    CHECK_STR_EQ(a.last, "21");
    TKC(tk, "event", "generate", sp, "<FocusOut>");
    CHECK_INT_EQ(a.n, 14);

    /* The first half of test_escape_puts_the_old_value_back_and_shift_arrows_step_ten (test_char_workspace.py):
     * the focus records the text a value set from outside put in the field, and Escape puts that text back. */
    const char *gvar = tkc_var(tk, "wf_gauge");
    tkc_var_set(tk, gvar, "32");
    const char *ge = TKW(tk, "ttk::spinbox", ".", "ge", "-from", "0", "-to", "255", "-textvariable", gvar);
    Applied ga = {tk, gvar, 0, "", NULL};
    AppField *gf = app_wire_field(tk, ge, gvar, status, record_apply, &ga, true, 0, 255, "Gauge", false, true);
    app_field_focus_in(gf);
    tkc_var_set(tk, gvar, "40");
    CHECK(app_field_escape(gf));
    CHECK_STR_EQ(tkc_var_get(tk, gvar), "32");
    CHECK_INT_EQ(ga.n, 0);
    /* The same through the <FocusIn> binding; a focus in and out with the text left as it was applies nothing. */
    tkc_var_set(tk, gvar, "50");
    TKC(tk, "event", "generate", ge, "<FocusIn>");
    tkc_var_set(tk, gvar, "60");
    CHECK_INT_EQ(run_binding(tk, ge, "<Escape>"), 3);
    CHECK_STR_EQ(tkc_var_get(tk, gvar), "50");
    tkc_var_set(tk, gvar, "70");
    TKC(tk, "event", "generate", ge, "<FocusIn>");
    TKC(tk, "event", "generate", ge, "<FocusOut>");
    tkc_var_set(tk, gvar, "71");
    app_field_focus_in(gf);
    app_field_commit(gf, "focusout");
    CHECK_INT_EQ(ga.n, 0);

    /* A huge number followed by anything else is not a whole number (int() reads the whole text before it is a
     * number), and Shift+Up / Shift+Down on it step from lo, as on any unusable text. */
    static const char *const junk[] = {"99999999999999999999x", "12345678901234567890.5", "99999999999999999999_",
                                       "0x1_0000_0000_0000_0000g"};
    for (size_t i = 0; i < sizeof junk / sizeof junk[0]; i++) {
        char want[160];
        snprintf(want, sizeof want, "Gauge: '%s' is not a whole number (use 0 to 255).", junk[i]);
        type_text(tk, ge, junk[i]);
        app_field_commit(gf, "enter");
        CHECK(invalid(tk, ge));
        check_status(tk, status, want);
        CHECK(!app_parse_int(junk[i], NULL));
        type_text(tk, ge, junk[i]);
        CHECK_INT_EQ(run_binding(tk, ge, "<Shift-Up>"), 3);
        CHECK_STR_EQ(tkc_var_get(tk, gvar), "10");
        CHECK(!invalid(tk, ge));
    }
    type_text(tk, ge, junk[0]);
    CHECK_INT_EQ(run_binding(tk, ge, "<Shift-Down>"), 3);
    CHECK_STR_EQ(tkc_var_get(tk, gvar), "0");
    CHECK_INT_EQ(ga.n, 5);
    tkc_destroy(tk, ge);
    check_nothing_runs(tk, gvar, "1");

    /* A decimal field: Shift steps by 1.0 within the bounds, a comma works as the point, and the reasons name a
     * number and the float bounds. */
    const char *rvar = tkc_var(tk, "wf_real");
    tkc_var_set(tk, rvar, "2.5");
    const char *ent = TKW(tk, "ttk::entry", ".", "ent", "-textvariable", rvar);
    Applied ra = {tk, rvar, 0, "", NULL};
    AppField *rf = app_wire_field(tk, ent, rvar, status, record_apply, &ra, true, 0, 999, "Height", true, false);
    CHECK_INT_EQ(run_binding(tk, ent, "<Shift-Up>"), 3);
    CHECK_STR_EQ(tkc_var_get(tk, rvar), "3.5");
    CHECK_INT_EQ(ra.n, 1);
    app_field_step(rf, -10);
    CHECK_STR_EQ(tkc_var_get(tk, rvar), "2.5");
    type_text(tk, ent, "1,5");
    app_field_step(rf, 10);
    CHECK_STR_EQ(tkc_var_get(tk, rvar), "2.5");
    type_text(tk, ent, "998.5");
    app_field_step(rf, 10);
    CHECK_STR_EQ(tkc_var_get(tk, rvar), "999");
    type_text(tk, ent, "-1.0000001"); /* rounds to -0.0, which max(0.0, ...) turns into 0.0 */
    app_field_step(rf, 10);
    CHECK_STR_EQ(tkc_var_get(tk, rvar), "0");
    CHECK_INT_EQ(ra.n, 5);
    type_text(tk, ent, "1,25");
    app_field_commit(rf, "enter");
    CHECK_INT_EQ(ra.n, 6);
    CHECK(!invalid(tk, ent));
    type_text(tk, ent, "nan");
    app_field_commit(rf, "enter");
    check_status(tk, status, "Height: 'nan' is not a number (use 0 to 999).");
    type_text(tk, ent, "1000.5");
    app_field_commit(rf, "enter");
    check_status(tk, status, "Height: 1000.5 is outside 0.0 to 999.0.");
    CHECK(invalid(tk, ent));
    CHECK_INT_EQ(ra.n, 6);

    /* A text field applies any text, has no step keys, and an unnamed one is "Value". */
    const char *tvar = tkc_var(tk, "wf_text");
    const char *te = TKW(tk, "ttk::entry", ".", "te", "-textvariable", tvar);
    Applied ta = {tk, tvar, 0, "", NULL};
    AppField *tf = app_wire_field(tk, te, tvar, status, record_apply, &ta, false, 0, 0, "", false, false);
    TKC(tk, "event", "generate", te, "<FocusIn>");
    type_text(tk, te, "anything at all");
    TKC(tk, "event", "generate", te, "<FocusOut>");
    CHECK_INT_EQ(ta.n, 1);
    CHECK_STR_EQ(ta.last, "anything at all");
    CHECK_INT_EQ(run_binding(tk, te, "<Shift-Up>"), -1);
    app_field_step(tf, 10);
    CHECK_STR_EQ(tkc_var_get(tk, tvar), "anything at all");
    CHECK_INT_EQ(ta.n, 1);
    const char *nvar = tkc_var(tk, "wf_unnamed");
    const char *ne = TKW(tk, "ttk::entry", ".", "ne", "-textvariable", nvar);
    AppField *nf = app_wire_field(tk, ne, nvar, status, NULL, NULL, true, 1, 32767, NULL, false, false);
    type_text(tk, ne, "x");
    app_field_commit(nf, "enter");
    check_status(tk, status, "Value: 'x' is not a whole number (use 1 to 32767).");

    /* A destroyed field leaves no trace on its variable and nothing of it runs. */
    tkc_destroy(tk, sp);
    CHECK(!exists(tk, sp));
    check_nothing_runs(tk, var, "77");
    tkc_destroy(tk, ne);
    check_nothing_runs(tk, nvar, "5");

    /* A field whose apply destroys its widget (a panel rebuilt), from its Enter binding and from a direct apply. */
    ra.kill = ent;
    type_text(tk, ent, "7");
    CHECK_INT_EQ(run_binding(tk, ent, "<Return>"), 0);
    CHECK_INT_EQ(ra.n, 7);
    CHECK(!exists(tk, ent));
    tkc_update(tk);
    check_nothing_runs(tk, rvar, "8");
    ta.kill = te;
    type_text(tk, te, "gone");
    app_field_commit(tf, "enter");
    CHECK_INT_EQ(ta.n, 2);
    CHECK(!exists(tk, te));
    check_nothing_runs(tk, tvar, "after");

    /* A widget destroyed by another trace during the step's write: the step stops and applies nothing. */
    const char *kvar = tkc_var(tk, "wf_kill");
    tkc_var_set(tk, kvar, "5");
    const char *ke = TKW(tk, "ttk::entry", ".", "ke", "-textvariable", kvar);
    Applied ka = {tk, kvar, 0, "", NULL};
    AppField *kf = app_wire_field(tk, ke, kvar, status, record_apply, &ka, true, 0, 100, "Kill", false, false);
    Killer k = {tk, ke};
    tkc_var_trace(tk, kvar, kill_on_write, &k);
    app_field_step(kf, 10);
    CHECK(!exists(tk, ke));
    CHECK_INT_EQ(ka.n, 0);
    tkc_var_untrace(tk, kvar, kill_on_write, &k);
    check_nothing_runs(tk, kvar, "6");

    tkc_free(tk);
    CHECK_INT_EQ(errors, 0);
}

void suite_app_fields(void)
{
    test_parse_int_and_float();
    test_intvar_get_reads_as_tkinter();
    test_choice_model_tracks_var_and_index();
    test_scrollable_frame_configure_recolor_wheel_and_destroy();
    test_wire_field_commit_invalid_escape_and_step();
}
