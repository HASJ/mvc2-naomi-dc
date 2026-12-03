#include "fold_group.h"
#include "key_event_fixture.h"
#include "test.h"

#include <stdlib.h>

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

static void test_fold_group(void)
{
    char *error = NULL;
    Tkc *tk = key_event_open_tk(&error);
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
    TKC(tk, "pack", path);
    TKC(tk, "wm", "deiconify", ".");
    tkc_update(tk);
    key_event_send(tk, header, "<Return>");
    CHECK(!fold_group_folded(g));
    CHECK_INT_EQ(enter_count, 0);
    key_event_check_keypad_enter(tk, header);
    CHECK(fold_group_folded(g));
    key_event_send(tk, header, "<space>");
    CHECK(!fold_group_folded(g));
    key_event_send(tk, ".", "<Return>");
    CHECK_INT_EQ(enter_count, 1);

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

void suite_fold_group(void)
{
    key_event_suite(test_fold_group);
}
