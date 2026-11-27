#include "fold_group.h"

#include <stdlib.h>

const char FOLD_OPEN_MARK[] = "\xE2\x96\xBE";   /* U+25BE */
const char FOLD_FOLDED_MARK[] = "\xE2\x96\xB8"; /* U+25B8 */

struct FoldGroup {
    Tkc *tk;
    const char *path, *header, *body, *stub;
    char *title;
    FoldGroupFn on_change;
    void *ctx;
    bool folded;
};

static void destroy_group(void *ctx)
{
    FoldGroup *g = ctx;
    free(g->title);
    free(g);
}

static char *header_text(const FoldGroup *g)
{
    StrBuf text = {0};
    sb_printf(&text, "%s %s", g->folded ? FOLD_FOLDED_MARK : FOLD_OPEN_MARK, g->title);
    return sb_take(&text);
}

static bool click(void *ctx, const TkcEvent *event)
{
    (void)event;
    FoldGroup *g = ctx;
    TKC(g->tk, "focus", g->header);
    fold_group_toggle(g);
    return true;
}

static bool key(void *ctx, const TkcEvent *event)
{
    (void)event;
    fold_group_toggle(ctx);
    return true;
}

static bool focus_in(void *ctx, const TkcEvent *event)
{
    (void)event;
    FoldGroup *g = ctx;
    TKC(g->tk, g->header, "configure", "-style", "Accent.TLabel");
    return false;
}

static bool focus_out(void *ctx, const TkcEvent *event)
{
    (void)event;
    FoldGroup *g = ctx;
    TKC(g->tk, g->header, "configure", "-style", "Plain.TLabel");
    return false;
}

FoldGroup *fold_group_new(Tkc *tk, const char *parent, const char *title, FoldGroupFn on_change, void *ctx)
{
    FoldGroup *g = util_xcalloc(1, sizeof *g);
    g->tk = tk;
    g->title = util_xstrdup(title);
    g->on_change = on_change;
    g->ctx = ctx;
    g->path = TKW(tk, "ttk::labelframe", parent, "fold", "-padding", "4 1");
    char *text = header_text(g);
    g->header = TKW(tk, "ttk::label", g->path, "header", "-text", text, "-style", "Plain.TLabel",
                    "-takefocus", "1", "-cursor", "hand2");
    free(text);
    TKC(tk, g->path, "configure", "-labelwidget", g->header);
    g->body = tkc_widget(tk, "ttk::frame", g->path, "body", NULL);
    TKC(tk, "pack", g->body, "-fill", "both", "-expand", "1");
    /* Pack a minimal child when folded so Tk recomputes the requested size. */
    g->stub = TKW(tk, "ttk::frame", g->path, "stub", "-width", "1", "-height", "1");
    tkc_bind(tk, g->header, "<Button-1>", false, click, g);
    tkc_bind(tk, g->header, "<Return>", false, key, g);
    tkc_bind(tk, g->header, "<KP_Enter>", false, key, g);
    tkc_bind(tk, g->header, "<space>", false, key, g);
    tkc_bind(tk, g->header, "<FocusIn>", false, focus_in, g);
    tkc_bind(tk, g->header, "<FocusOut>", false, focus_out, g);
    tkc_on_destroy(tk, g->path, destroy_group, g);
    return g;
}

const char *fold_group_path(const FoldGroup *g)
{
    return g->path;
}

const char *fold_group_header(const FoldGroup *g)
{
    return g->header;
}

const char *fold_group_body(const FoldGroup *g)
{
    return g->body;
}

const char *fold_group_title(const FoldGroup *g)
{
    return g->title;
}

bool fold_group_folded(const FoldGroup *g)
{
    return g->folded;
}

void fold_group_toggle(FoldGroup *g)
{
    fold_group_set_folded(g, !g->folded, true);
}

void fold_group_set_folded(FoldGroup *g, bool folded, bool notify)
{
    if (folded == g->folded)
        return;

    g->folded = folded;
    if (folded) {
        TKC(g->tk, "pack", "forget", g->body);
        TKC(g->tk, "pack", g->stub);
    } else {
        TKC(g->tk, "pack", "forget", g->stub);
        TKC(g->tk, "pack", g->body, "-fill", "both", "-expand", "1");
    }
    char *text = header_text(g);
    TKC(g->tk, g->header, "configure", "-text", text);
    free(text);
    if (notify && g->on_change)
        g->on_change(g->ctx, g);
}
