/* The suite tkc_events: the callbacks of the Tk bridge (tools/c/editor/tkc.c): commands, bindings, traces, timers and
 * the recovery from a die inside one. Every root is withdrawn and every case sets its error handler before anything
 * can die, so the default handler (tk_messageBox) is never reached; no case shows a window or takes the focus. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <windows.h>

#include "test.h"
#include "tkc.h"
#include "util.h"

void suite_tkc_events(void);

static char msg[512];
static int handled; /* how many messages record got */

static void bump(void *ctx)
{
    *(int *)ctx += 1;
}

static void record(void *ctx, const char *m)
{
    snprintf(ctx, sizeof msg, "%s", m);
    handled++;
}

static void start(Tkc *tk)
{
    msg[0] = '\0';
    handled = 0;
    tkc_set_error_handler(tk, record, msg);
}

/* tkc_update and Sleep(5) until *n changes or 2 s pass. */
static void pump(Tkc *tk, const int *n)
{
    int was = *n;
    for (int i = 0; i < 400 && *n == was; i++) {
        tkc_update(tk);
        if (*n == was) Sleep(5);
    }
}

static size_t count_commands(Tkc *tk)
{
    TKC(tk, "info", "commands", "::mv::*");
    StrList l = tkc_result_list(tk);
    size_t n = l.n;
    strlist_free(&l);
    return n;
}

static void test_a_command_runs_its_function(Tkc *tk)
{
    int n = 0;
    start(tk);
    const char *c = tkc_command(tk, NULL, bump, &n);
    TKC(tk, c);
    TKC(tk, c);
    CHECK_INT_EQ(n, 2);
    const char *b = TKW(tk, "ttk::button", ".", "b", "-command", c);
    TKC(tk, b, "invoke");
    CHECK_INT_EQ(n, 3);
}

typedef struct {
    int seen;
    bool stop;
    TkcEvent ev;
    char widget[64];
} Seen;

static bool on_ev(void *ctx, const TkcEvent *ev)
{
    Seen *s = ctx;
    s->seen++;
    s->ev = *ev;
    snprintf(s->widget, sizeof s->widget, "%s", ev->widget);
    return s->stop;
}

static void test_a_binding_gets_the_event_and_can_break(Tkc *tk)
{
    Seen first = {0}, second = {0}, wheel = {0}, conf = {0};
    start(tk);
    first.stop = true;
    tkc_bind(tk, ".", "<<Ping>>", false, on_ev, &first);
    tkc_bind(tk, "all", "<<Ping>>", false, on_ev, &second);
    TKC(tk, "event", "generate", ".", "<<Ping>>", "-x", "7", "-y", "9", "-rootx", "70", "-rooty", "90");
    CHECK(first.seen == 1 && first.ev.x == 7 && first.ev.y == 9 && first.ev.x_root == 70 && first.ev.y_root == 90);
    CHECK_STR_EQ(first.widget, "."); /* a copy: ev's strings end with the call */
    CHECK_INT_EQ(second.seen, 0);
    first.stop = false;
    TKC(tk, "event", "generate", ".", "<<Ping>>");
    CHECK_INT_EQ(second.seen, 1);
    tkc_bind(tk, ".", "<MouseWheel>", false, on_ev, &wheel);
    TKC(tk, "event", "generate", ".", "<MouseWheel>", "-delta", "-120", "-state", "4");
    CHECK(wheel.seen == 1 && wheel.ev.delta == -120 && wheel.ev.state == 4);
    tkc_bind(tk, ".", "<Configure>", false, on_ev, &conf);
    TKC(tk, "event", "generate", ".", "<Configure>", "-width", "300", "-height", "200");
    CHECK(conf.seen == 1 && conf.ev.width == 300 && conf.ev.height == 200);
    CHECK_INT_EQ(handled, 0);
}

static void test_a_trace_runs_after_every_write(Tkc *tk)
{
    int n = 0;
    start(tk);
    const char *v = tkc_var(tk, "traced");
    tkc_var_trace(tk, v, bump, &n);
    tkc_var_set(tk, v, "a");
    TKC(tk, "set", v, "b");
    CHECK_INT_EQ(n, 2);
}

static void test_a_timer_fires_once_and_can_be_cancelled(Tkc *tk)
{
    int n = 0;
    TkcTimer *slot = NULL;
    start(tk);
    tkc_after(tk, &slot, 1, bump, &n);
    CHECK(slot != NULL);
    pump(tk, &n);
    CHECK(n == 1 && slot == NULL);
    tkc_after_cancel(tk, &slot); /* after it fired: nothing happens */
    tkc_after(tk, &slot, 1, bump, &n);
    tkc_after_cancel(tk, &slot);
    CHECK(slot == NULL);
    Sleep(50);
    tkc_update(tk);
    CHECK_INT_EQ(n, 1);
}

static void dies(void *ctx)
{
    (void)ctx;
    util_die("boom %d", 7);
}

static void test_a_die_inside_a_callback_keeps_the_window(Tkc *tk)
{
    start(tk);
    void (*before)(const char *) = util_die_hook;
    const char *d = tkc_command(tk, NULL, dies, NULL);
    TKC(tk, d);
    CHECK_STR_EQ(msg, "boom 7");
    CHECK(util_die_hook == before);
    TKC(tk, "winfo", "exists", ".");
    CHECK_STR_EQ(tkc_result(tk), "1");
}

typedef struct {
    Tkc *tk;
    const char *d;
    int n;
} Outer;

static void outer(void *ctx)
{
    Outer *o = ctx;
    TKC(o->tk, o->d);
    o->n += 1;
}

static void test_a_die_in_a_nested_callback_returns_to_the_outer_one(Tkc *tk)
{
    start(tk);
    Outer ctx = {tk, tkc_command(tk, NULL, dies, NULL), 0};
    TKC(tk, tkc_command(tk, NULL, outer, &ctx));
    CHECK(ctx.n == 1 && !strcmp(msg, "boom 7"));
}

static void test_destroying_the_owner_drops_its_commands(Tkc *tk)
{
    int n = 0;
    start(tk);
    const char *f = TKW(tk, "ttk::frame", ".", "f", "-width", "10");
    const char *inner = TKW(tk, "ttk::frame", f, "g", "-width", "5");
    const char *c1 = tkc_command(tk, inner, bump, &n);
    tkc_destroy(tk, f);
    TKC(tk, "info", "commands", c1);
    CHECK_STR_EQ(tkc_result(tk), "");
}

/* ---- not in the plan ---- */

typedef struct {
    Tkc *tk;
    const char *owner;
    const char *cmd;
    int ran, after, gone_inside;
    char widget[64];
} Closer;

static void close_owner(void *ctx)
{
    Closer *c = ctx;
    c->ran++;
    tkc_destroy(c->tk, c->owner);
    TKC(c->tk, "info", "commands", c->cmd); /* marked dead, still listed: deleted at idle */
    c->gone_inside = !strcmp(tkc_result(c->tk), "");
    c->after++;
}

static bool close_widget(void *ctx, const TkcEvent *ev)
{
    Closer *c = ctx;
    c->ran++;
    tkc_destroy(c->tk, ev->widget);
    snprintf(c->widget, sizeof c->widget, "%s", ev->widget); /* the event's strings outlive the destroy */
    c->after++;
    return true;
}

/* A dialog's button closes the dialog and a binding's function destroys its widget: each function runs to its end
 * and its command is gone after the next update (inside the function it is still listed). */
static void test_a_callback_can_destroy_its_own_owner(Tkc *tk)
{
    start(tk);
    size_t before = count_commands(tk);
    const char *dlg = TKW(tk, "toplevel", ".", "dlg", "-width", "10");
    TKC(tk, "wm", "withdraw", dlg);
    Closer c = {tk, dlg, NULL, 0, 0, 0, ""};
    c.cmd = tkc_command(tk, dlg, close_owner, &c);
    const char *b = TKW(tk, "ttk::button", dlg, "ok", "-command", c.cmd);
    TKC(tk, b, "invoke");
    CHECK(c.ran == 1 && c.after == 1 && !c.gone_inside);
    TKC(tk, "winfo", "exists", dlg);
    CHECK_STR_EQ(tkc_result(tk), "0");
    tkc_update(tk);
    TKC(tk, "info", "commands", c.cmd);
    CHECK_STR_EQ(tkc_result(tk), "");
    CHECK(count_commands(tk) == before);

    Closer w = {tk, NULL, NULL, 0, 0, 0, ""};
    const char *f = TKW(tk, "ttk::frame", ".", "victim", "-width", "10");
    tkc_bind(tk, f, "<<Kill>>", false, close_widget, &w);
    CHECK(count_commands(tk) == before + 1);
    TKC(tk, "event", "generate", f, "<<Kill>>");
    CHECK(w.ran == 1 && w.after == 1);
    CHECK_STR_EQ(w.widget, f);
    TKC(tk, "winfo", "exists", f);
    CHECK_STR_EQ(tkc_result(tk), "0");
    tkc_update(tk);
    CHECK(count_commands(tk) == before);
    CHECK_INT_EQ(handled, 0);
}

typedef struct {
    Tkc *tk;
    bool rebind; /* true: tkc_bind without add on the same widget and event; false: tkc_destroy of the widget */
    int ran;
    Seen *second, *third;
} Link;

static bool first_link(void *ctx, const TkcEvent *ev)
{
    Link *l = ctx;
    l->ran++;
    if (l->rebind) tkc_bind(l->tk, ev->widget, "<<Chain>>", false, on_ev, l->third);
    else tkc_destroy(l->tk, ev->widget);
    return false; /* no break: Tk goes on to the second line of the "+" chain */
}

/* Two functions bound with add on one widget and one event; the first destroys the widget, or binds the event again
 * without add, and does not break. The second line of the chain finds its command dead: it runs nothing, no message
 * reaches the handler, and after an update the commands are back to where they were. */
static void test_a_chain_link_that_drops_the_next_one(Tkc *tk)
{
    start(tk);
    size_t before = count_commands(tk);
    Seen second = {0}, third = {0};
    Link l = {tk, false, 0, &second, &third};
    const char *f = TKW(tk, "ttk::frame", ".", "chain", "-width", "10");
    tkc_bind(tk, f, "<<Chain>>", true, first_link, &l);
    tkc_bind(tk, f, "<<Chain>>", true, on_ev, &second);
    TKC(tk, "event", "generate", f, "<<Chain>>");
    CHECK(l.ran == 1 && second.seen == 0);
    tkc_update(tk);
    CHECK_INT_EQ(handled, 0);
    CHECK(count_commands(tk) == before);

    l.rebind = true;
    l.ran = 0;
    f = TKW(tk, "ttk::frame", ".", "chain", "-width", "10");
    tkc_bind(tk, f, "<<Chain>>", true, first_link, &l);
    tkc_bind(tk, f, "<<Chain>>", true, on_ev, &second);
    TKC(tk, "event", "generate", f, "<<Chain>>");
    CHECK(l.ran == 1 && second.seen == 0 && third.seen == 0);
    tkc_update(tk);
    CHECK_INT_EQ(handled, 0);
    CHECK(count_commands(tk) == before + 1); /* the binding the first one made */
    TKC(tk, "event", "generate", f, "<<Chain>>");
    CHECK(l.ran == 1 && second.seen == 0 && third.seen == 1);
    tkc_destroy(tk, f);
    CHECK(count_commands(tk) == before);
}

/* tkc_destroy of "" or of a path without a leading "." destroys what Tk destroys and deletes no command. */
static void test_a_path_without_a_dot_deletes_no_command(Tkc *tk)
{
    int n = 0;
    start(tk);
    const char *w = TKW(tk, "ttk::frame", ".", "kept", "-width", "10");
    const char *c = tkc_command(tk, w, bump, &n);
    const char *x = tkc_command(tk, "x", bump, &n);
    tkc_destroy(tk, "");
    tkc_destroy(tk, "x");
    TKC(tk, "winfo", "exists", w);
    CHECK_STR_EQ(tkc_result(tk), "1");
    TKC(tk, "info", "commands", c);
    CHECK_STR_EQ(tkc_result(tk), c);
    TKC(tk, "info", "commands", x);
    CHECK_STR_EQ(tkc_result(tk), x);
    tkc_destroy(tk, w);
    TKC(tk, "info", "commands", c);
    CHECK_STR_EQ(tkc_result(tk), "");
    CHECK_INT_EQ(handled, 0);
}

/* tkc_destroy of "." deletes the commands of the owners that start with "." and no other. */
static void test_destroying_the_root_spares_owners_without_a_dot(void)
{
    int n = 0;
    char *err = NULL;
    Tkc *tk = tkc_new(true, &err);
    CHECK(tk != NULL);
    if (!tk) {
        free(err);
        return;
    }
    start(tk);
    const char *w = TKW(tk, "ttk::frame", ".", "w", "-width", "10");
    const char *under = tkc_command(tk, w, bump, &n);
    const char *never = tkc_command(tk, "nowidget", bump, &n);
    const char *none = tkc_command(tk, NULL, bump, &n);
    tkc_destroy(tk, ".");
    TKC(tk, "info", "commands", under);
    CHECK_STR_EQ(tkc_result(tk), "");
    TKC(tk, "info", "commands", never);
    CHECK_STR_EQ(tkc_result(tk), never);
    TKC(tk, "info", "commands", none);
    CHECK_STR_EQ(tkc_result(tk), none);
    CHECK_INT_EQ(handled, 0);
    tkc_free(tk);
}

typedef struct {
    Tkc *tk;
    const char *widget, *owned;
    int listed_inside; /* "info commands" of the owned command after the update inside */
} Progress;

static void destroy_then_update(void *ctx)
{
    Progress *p = ctx;
    tkc_destroy(p->tk, p->widget); /* its commands are marked dead and flush_dead is scheduled */
    tkc_update(p->tk);             /* flush_dead runs at depth 1 and parks the Tkc */
    TKC(p->tk, "info", "commands", p->owned);
    p->listed_inside = !strcmp(tkc_result(p->tk), p->owned);
}

/* A command destroys a widget that owns commands, then calls tkc_update from inside itself (progress during a long
 * job): the dead commands stay listed and run nothing until the outermost entry has ended; one tkc_update after it
 * deletes them, and tkc_free afterwards leaves no Tkc waiting (an entry of another Tkc then runs as usual). */
static void test_an_update_inside_a_callback_defers_the_deletion(Tkc *other)
{
    int n = 0;
    char *err = NULL;
    Tkc *tk = tkc_new(true, &err);
    CHECK(tk != NULL);
    if (!tk) {
        free(err);
        return;
    }
    start(tk);
    size_t before = count_commands(tk);
    const char *w = TKW(tk, "ttk::frame", ".", "job", "-width", "10");
    Progress p = {tk, w, tkc_command(tk, w, bump, &n), 0};
    tkc_bind(tk, w, "<<Tick>>", false, on_ev, &(Seen){0});
    const char *run = tkc_command(tk, NULL, destroy_then_update, &p);
    CHECK(count_commands(tk) == before + 3);
    TKC(tk, run);
    CHECK(p.listed_inside);
    CHECK_INT_EQ(handled, 0);
    TKC(tk, "info", "commands", p.owned);
    CHECK_STR_EQ(tkc_result(tk), p.owned); /* still listed between the end of the entry and the update */
    TKC(tk, p.owned);
    CHECK_INT_EQ(n, 0); /* dead: runs nothing */
    tkc_update(tk);
    CHECK(count_commands(tk) == before + 1); /* run, which has no owner, stays */
    CHECK_INT_EQ(handled, 0);
    tkc_free(tk);

    int m = 0;
    start(other);
    TKC(other, tkc_command(other, NULL, bump, &m));
    tkc_update(other);
    CHECK_INT_EQ(m, 1);
    CHECK_INT_EQ(handled, 0);
}

static void frees_its_tkc(void *ctx)
{
    tkc_free(ctx);
}

/* tkc_free inside a callback of the same Tkc dies: the handler has the message and the Tkc still works. */
static void test_tkc_free_inside_a_callback_dies(Tkc *tk)
{
    start(tk);
    TKC(tk, tkc_command(tk, NULL, frees_its_tkc, tk));
    CHECK_STR_EQ(msg, "tk: tkc_free inside a callback of the same Tkc");
    TKC(tk, "winfo", "exists", ".");
    CHECK_STR_EQ(tkc_result(tk), "1");
}

typedef struct {
    Tkc *tk;
    TkcTimer *slot;
    int n, limit;
} Poller;

static void poll_again(void *ctx)
{
    Poller *p = ctx;
    p->n++;
    if (p->n < p->limit) tkc_after(p->tk, &p->slot, 1, poll_again, p);
}

static void arm_and_cancel(void *ctx)
{
    Poller *p = ctx;
    p->n++;
    tkc_after_cancel(p->tk, &p->slot); /* NULL already: nothing */
    tkc_after(p->tk, &p->slot, 1, arm_and_cancel, p);
    tkc_after_cancel(p->tk, &p->slot);
}

/* A polling loop arms its own slot from inside its function, and a function arms its slot and cancels it. */
static void test_a_timer_can_arm_and_cancel_its_own_slot(Tkc *tk)
{
    start(tk);
    Poller p = {tk, NULL, 0, 3};
    tkc_after(tk, &p.slot, 1, poll_again, &p);
    for (int i = 0; i < 3 && p.n < 3; i++) pump(tk, &p.n);
    CHECK(p.n == 3 && p.slot == NULL);
    Sleep(50);
    tkc_update(tk);
    CHECK_INT_EQ(p.n, 3);

    Poller q = {tk, NULL, 0, 0};
    tkc_after(tk, &q.slot, 1, arm_and_cancel, &q);
    pump(tk, &q.n);
    CHECK(q.n == 1 && q.slot == NULL);
    Sleep(50);
    tkc_update(tk);
    CHECK_INT_EQ(q.n, 1);
    CHECK_INT_EQ(handled, 0);
}

/* 100 rebinds without add leave one command and only the last function runs; 100 widgets made with a command and a
 * binding and destroyed leave none. */
static void test_rebinding_and_destroying_leave_no_commands(Tkc *tk)
{
    static Seen seen[100];
    int n = 0;
    start(tk);
    memset(seen, 0, sizeof seen);
    size_t before = count_commands(tk);
    for (int i = 0; i < 100; i++) tkc_bind(tk, ".", "<<Re>>", false, on_ev, &seen[i]);
    CHECK(count_commands(tk) == before + 1);
    TKC(tk, "event", "generate", ".", "<<Re>>");
    int earlier = 0;
    for (int i = 0; i < 99; i++) earlier += seen[i].seen;
    CHECK(earlier == 0 && seen[99].seen == 1);
    TKC(tk, "bind", ".", "<<Re>>", "");

    size_t mid = count_commands(tk);
    for (int i = 0; i < 100; i++) {
        const char *path = tkc_path(tk, ".", "w");
        TKC(tk, "ttk::button", path, "-command", tkc_command(tk, path, bump, &n));
        tkc_bind(tk, path, "<<Hit>>", false, on_ev, &seen[0]);
        TKC(tk, path, "invoke");
        tkc_destroy(tk, path);
    }
    CHECK_INT_EQ(n, 100);
    CHECK(count_commands(tk) == mid);
}

static int late_fires; /* what fired after its Tkc was freed */

static void late(void *ctx)
{
    (void)ctx;
    late_fires++;
}

static bool late_ev(void *ctx, const TkcEvent *ev)
{
    (void)ctx;
    (void)ev;
    late_fires++;
    return false;
}

/* tkc_free with a timer pending, a trace set and commands and bindings alive: nothing fires into the freed Tkc (and
 * no <Destroy> binding runs during tkc_free); a second Tkc made afterwards pumps events. */
static void test_free_with_work_pending(void)
{
    static TkcTimer *slot;
    char *err = NULL;
    Tkc *a = tkc_new(true, &err);
    CHECK(a != NULL);
    if (!a) {
        free(err);
        return;
    }
    start(a);
    late_fires = 0;
    tkc_after(a, &slot, 1, late, NULL);
    tkc_after(a, NULL, 1, late, NULL);
    const char *v = tkc_var(a, "pending");
    tkc_var_trace(a, v, late, NULL);
    const char *f = TKW(a, "ttk::frame", ".", "f", "-width", "10");
    TKC(a, "ttk::button", tkc_path(a, f, "b"), "-command", tkc_command(a, f, late, NULL));
    tkc_command(a, NULL, late, NULL);
    tkc_bind(a, "all", "<Destroy>", false, late_ev, NULL);
    tkc_bind(a, f, "<Destroy>", true, late_ev, NULL);
    tkc_free(a);
    CHECK(slot == NULL);
    CHECK_INT_EQ(late_fires, 0);

    Tkc *b = tkc_new(true, &err);
    CHECK(b != NULL);
    if (!b) {
        free(err);
        return;
    }
    start(b);
    int n = 0;
    tkc_after(b, NULL, 20, bump, &n);
    Sleep(30);
    pump(b, &n);
    CHECK_INT_EQ(n, 1);
    CHECK_INT_EQ(late_fires, 0);
    CHECK_INT_EQ(handled, 0);
    tkc_free(b);
}

static int handler_calls;

static void dying_handler(void *ctx, const char *m)
{
    (void)ctx;
    (void)m;
    handler_calls++;
    util_die("the handler fails too");
}

/* A die inside the error handler: the handler's die is caught as well (a line on stderr), the entry returns to Tk
 * as a success, the hook is put back, and the next die reaches a working handler. */
static void test_a_die_inside_the_error_handler(Tkc *tk)
{
    start(tk);
    void (*before)(const char *) = util_die_hook;
    handler_calls = 0;
    tkc_set_error_handler(tk, dying_handler, NULL);
    const char *d = tkc_command(tk, NULL, dies, NULL);
    printf("(a line \"error: the error handler died: ...\" follows on stderr)\n");
    fflush(stdout);
    CHECK(TKC_TRY(tk, d));
    fflush(stderr);
    CHECK_INT_EQ(handler_calls, 1);
    CHECK(util_die_hook == before);
    tkc_set_error_handler(tk, record, msg);
    TKC(tk, d);
    CHECK_STR_EQ(msg, "boom 7");
    CHECK(util_die_hook == before);
}

static void expr_inside(void *ctx)
{
    TKC(ctx, "expr", "1+1");
}

/* A trace whose function dies: the write stands, tkc_var_set returns, the handler has the message. A trace that runs
 * commands leaves the writer's tkc_result as it was. */
static void test_a_die_in_a_trace(Tkc *tk)
{
    start(tk);
    void (*before)(const char *) = util_die_hook;
    const char *v = tkc_var(tk, "dying");
    tkc_var_trace(tk, v, dies, NULL);
    tkc_var_set(tk, v, "kept");
    CHECK_STR_EQ(msg, "boom 7");
    CHECK(util_die_hook == before);
    CHECK_STR_EQ(tkc_var_get(tk, v), "kept");
    msg[0] = '\0';
    CHECK(TKC_TRY(tk, "set", v, "again") && !strcmp(msg, "boom 7"));

    const char *w = tkc_var(tk, "busy");
    tkc_var_trace(tk, w, expr_inside, tk);
    TKC(tk, "expr", "6*7");
    const char *r = tkc_result(tk);
    tkc_var_set(tk, w, "x");
    CHECK_STR_EQ(tkc_result(tk), "42");
    CHECK(r == tkc_result(tk));
}

static void bump_and_die(void *ctx)
{
    bump(ctx);
    util_die("boom %d", 7);
}

/* A timer whose function dies: its slot is NULL, the handler has the message, the hook is put back. */
static void test_a_die_in_a_timer(Tkc *tk)
{
    int n = 0;
    TkcTimer *slot = NULL;
    start(tk);
    void (*before)(const char *) = util_die_hook;
    tkc_after(tk, &slot, 1, bump_and_die, &n);
    pump(tk, &n);
    CHECK(n == 1 && slot == NULL);
    CHECK_STR_EQ(msg, "boom 7");
    CHECK(util_die_hook == before);
}

typedef struct {
    Tkc *tk;
    const char *self;
    int level, deepest, returned;
} Nest;

static void nest(void *ctx)
{
    Nest *s = ctx;
    int mine = ++s->level;
    if (mine > s->deepest) s->deepest = mine;
    if (mine == 16) util_die("deep %d", mine);
    TKC(s->tk, s->self);
    s->returned++;
}

/* 16 nested entries each have a recovery point: a die in the 16th returns to the 15th, and the 15 outer ones end. */
static void test_sixteen_nested_entries_recover(Tkc *tk)
{
    start(tk);
    Nest s = {tk, NULL, 0, 0, 0};
    s.self = tkc_command(tk, NULL, nest, &s);
    TKC(tk, s.self);
    CHECK(s.deepest == 16 && s.returned == 15);
    CHECK_STR_EQ(msg, "deep 16");
}

/* A Tcl background error (an after script that fails) goes to the error handler, not to Tk's dialog. */
static void test_a_background_error_goes_to_the_handler(Tkc *tk)
{
    start(tk);
    TKC(tk, "after", "0", "error {late trouble}");
    for (int i = 0; i < 400 && !handled; i++) {
        tkc_update(tk);
        if (!handled) Sleep(5);
    }
    CHECK_INT_EQ(handled, 1);
    CHECK_STR_EQ(msg, "late trouble");
}

void suite_tkc_events(void)
{
    char *err = NULL;
    Tkc *tk = tkc_new(true, &err);
    CHECK(tk != NULL);
    if (!tk) {
        printf("tkc_new: %s\n", err ? err : "?");
        free(err);
        return;
    }
    test_a_command_runs_its_function(tk);
    test_a_binding_gets_the_event_and_can_break(tk);
    test_a_trace_runs_after_every_write(tk);
    test_a_timer_fires_once_and_can_be_cancelled(tk);
    test_a_die_inside_a_callback_keeps_the_window(tk);
    test_a_die_in_a_nested_callback_returns_to_the_outer_one(tk);
    test_destroying_the_owner_drops_its_commands(tk);
    test_a_callback_can_destroy_its_own_owner(tk);
    test_a_timer_can_arm_and_cancel_its_own_slot(tk);
    test_rebinding_and_destroying_leave_no_commands(tk);
    test_a_die_inside_the_error_handler(tk);
    test_a_die_in_a_trace(tk);
    test_a_die_in_a_timer(tk);
    test_sixteen_nested_entries_recover(tk);
    test_a_background_error_goes_to_the_handler(tk);
    test_a_chain_link_that_drops_the_next_one(tk);
    test_a_path_without_a_dot_deletes_no_command(tk);
    test_tkc_free_inside_a_callback_dies(tk);
    test_an_update_inside_a_callback_defers_the_deletion(tk);
    tkc_free(tk);
    test_free_with_work_pending();
    test_destroying_the_root_spares_owners_without_a_dot();
}
