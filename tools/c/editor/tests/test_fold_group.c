#include "fold_group.h"
#include "test.h"

#include <stdlib.h>
#include <string.h>

void suite_fold_group(void);

typedef struct {
    int changes;
    FoldGroup *last;
    FoldGroup *other;
    Tkc *tk;
    bool destroy;
} Change;

static void changed(void *ctx, FoldGroup *group)
{
    Change *change = ctx;
    change->changes++;
    change->last = group;
    if (change->other)
        fold_group_toggle(change->other);
    if (change->destroy)
        tkc_destroy(change->tk, fold_group_path(group));
}

static bool all_enter(void *ctx, const TkcEvent *event)
{
    (void)event;
    (*(int *)ctx)++;
    return false;
}

static void record_error(void *ctx, const char *message)
{
    (void)ctx;
    CHECK_STR_EQ(message, "");
}

/* A withdrawn Tk root cannot acquire keyboard focus. Invoke its registered bridge command if Tk drops the event. */
static void event_key(Tkc *tk, const char *widget, const char *key)
{
    CHECK(widget);
    if (!widget)
        return;
    TKC(tk, "focus", "-displayof", widget);
    if (strcmp(tkc_result(tk), widget) == 0) {
        TKC(tk, "event", "generate", widget, key);
        return;
    }
    TKC(tk, "bind", widget, key);
    StrList words = tkc_result_list(tk);
    CHECK(words.n > 0);
    if (words.n) {
        TKC(tk, "catch", words.v[0]);
        CHECK_STR_EQ(tkc_result(tk), "3"); /* Tcl's break stops later bindtags. */
    }
    strlist_free(&words);
}

void suite_fold_group(void)
{
    char *error = NULL;
    Tkc *tk = tkc_new(true, &error);
    CHECK_STR_EQ(error, NULL);
    free(error);
    if (!tk)
        return;
    tkc_set_error_handler(tk, record_error, NULL);
    Change change = { .tk = tk };
    FoldGroup *g = fold_group_new(tk, ".", "Look", changed, &change);
    const char *path = fold_group_path(g);
    const char *header = fold_group_header(g);
    const char *body = fold_group_body(g);
    CHECK_STR_EQ(fold_group_title(g), "Look");
    TKC(tk, path, "cget", "-labelwidget");
    CHECK_STR_EQ(tkc_result(tk), header);
    TKC(tk, header, "cget", "-text");
    CHECK_STR_EQ(tkc_result(tk), "\xE2\x96\xBE Look");
    TKC(tk, header, "cget", "-takefocus");
    CHECK_STR_EQ(tkc_result(tk), "1");
    TKC(tk, header, "cget", "-cursor");
    CHECK_STR_EQ(tkc_result(tk), "hand2");
    TKC(tk, header, "cget", "-style");
    CHECK_STR_EQ(tkc_result(tk), "Plain.TLabel");

    TKC(tk, "update", "idletasks");
    TKC(tk, "event", "generate", header, "<Button-1>");
    CHECK(fold_group_folded(g));
    TKC(tk, header, "cget", "-text");
    CHECK_STR_EQ(tkc_result(tk), "\xE2\x96\xB8 Look");
    TKC(tk, "winfo", "manager", body);
    CHECK_STR_EQ(tkc_result(tk), "");
    TKC(tk, "pack", "slaves", path);
    CHECK(*tkc_result(tk));
    CHECK_INT_EQ(change.changes, 1);
    CHECK(change.last == g);

    TKC(tk, "event", "generate", header, "<FocusIn>");
    TKC(tk, header, "cget", "-style");
    CHECK_STR_EQ(tkc_result(tk), "Accent.TLabel");
    TKC(tk, "event", "generate", header, "<FocusOut>");
    TKC(tk, header, "cget", "-style");
    CHECK_STR_EQ(tkc_result(tk), "Plain.TLabel");

    int enter_count = 0;
    tkc_bind(tk, "all", "<Return>", false, all_enter, &enter_count);
    event_key(tk, header, "<Return>");
    CHECK(!fold_group_folded(g));
    CHECK_INT_EQ(enter_count, 0);
    event_key(tk, header, "<KP_Enter>");
    CHECK(fold_group_folded(g));
    event_key(tk, header, "<space>");
    CHECK(!fold_group_folded(g));

    change.changes = 0;
    fold_group_set_folded(g, true, true);
    fold_group_set_folded(g, true, true);
    fold_group_set_folded(g, false, false);
    CHECK_INT_EQ(change.changes, 1);
    TKC(tk, "winfo", "manager", body);
    CHECK_STR_EQ(tkc_result(tk), "pack");

    change.other = fold_group_new(tk, ".", "Timing", NULL, NULL);
    change.destroy = true;
    fold_group_toggle(g);
    CHECK(fold_group_folded(change.other));
    TKC(tk, "winfo", "exists", path);
    CHECK_STR_EQ(tkc_result(tk), "0");
    tkc_destroy(tk, fold_group_path(change.other));
    tkc_free(tk);
}
