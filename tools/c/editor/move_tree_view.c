/* Move tree widget and search/filter matching, ported from tools/move_editor/move_tree_view.py. */
#include "move_tree_view.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *iid;
    const char *kind; /* "entry" or "item" */
    const SgEntry *entry;
    const SgItem *item;
} MtvRowEntry;

struct MoveTreeView {
    Tkc *tk;
    MtvPickFn on_pick;
    void *ctx;
    const SgTree *tree;
    const char *path;
    const char *ent_search;
    const char *view;
    const char *ys;
    const char *status;
    const char *var_search;
    PointerTip *row_tip;
    VEC(MtvRowEntry) rows;
    StrMap row_index; /* iid -> index into rows */
    char *last;
    TkcTimer *render_timer;
    uint64_t render_gen;
    int busy;
    bool dead;
};

/* ---- pure matching (move_tree_view.py:19-71) ---- */

static char *lower_ascii(const char *s)
{
    if (!s) return util_xstrdup("");
    size_t len = strlen(s);
    char *out = util_xmalloc(len + 1);
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        out[i] = (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : (char)c;
    }
    out[len] = '\0';
    return out;
}

static void push_lower(StrList *l, const char *s)
{
    char *low = lower_ascii(s);
    VEC_PUSH(l, low);
}

static void push_fmt_lower(StrList *l, const char *fmt, ...) UTIL_PRINTF(2, 3);
static void push_fmt_lower(StrList *l, const char *fmt, ...)
{
    StrBuf sb;
    sb_init(&sb);
    va_list ap;
    va_start(ap, fmt);
    sb_vprintf(&sb, fmt, ap);
    va_end(ap);
    char *raw = sb_take(&sb);
    push_lower(l, raw);
    free(raw);
}

StrList mtv_item_terms(const SgItem *item)
{
    StrList terms = {0};
    int64_t g = item->ref[0], a = item->ref[1];
    push_lower(&terms, item->name);
    push_lower(&terms, item->raw);
    if (!strcmp(item->kind, "anim")) {
        push_fmt_lower(&terms, "grp%lld", (long long)g);
        push_fmt_lower(&terms, "grp%02lld", (long long)g);
        push_fmt_lower(&terms, "%lld:%lld", (long long)g, (long long)a);
        push_fmt_lower(&terms, "%02lld:%02lld", (long long)g, (long long)a);
        push_fmt_lower(&terms, "%lld/%lld", (long long)g, (long long)a);
        push_fmt_lower(&terms, "anim %lld", (long long)a);
    } else if (!strcmp(item->kind, "ver")) {
        strlist_push(&terms, "version");
        push_fmt_lower(&terms, "version %s", item->name ? item->name : "");
        push_lower(&terms, item->key);
    } else if (!strcmp(item->kind, "branch")) {
        strlist_push(&terms, "branch");
        push_lower(&terms, item->key);
    } else {
        push_fmt_lower(&terms, "hit row %lld", (long long)g);
        push_fmt_lower(&terms, "row %lld", (long long)g);
        push_fmt_lower(&terms, "%lld", (long long)g);
        push_fmt_lower(&terms, "0x%02llx", (unsigned long long)g);
        push_fmt_lower(&terms, "%llx", (unsigned long long)g);
    }
    return terms;
}

StrList mtv_entry_terms(const SgEntry *entry)
{
    StrList terms = {0};
    const char *fields[3] = {entry->name, entry->input, entry->raw};
    for (size_t i = 0; i < 3; i++) {
        if (fields[i] && fields[i][0]) push_lower(&terms, fields[i]);
    }
    return terms;
}

static bool any_contains(const StrList *terms, const char *q)
{
    for (size_t i = 0; i < terms->n; i++) {
        if (strstr(terms->v[i], q)) return true;
    }
    return false;
}

static char *stripped_lower(const char *query)
{
    char *stripped = util_py_strip(query ? query : "");
    char *low = lower_ascii(stripped);
    free(stripped);
    return low;
}

MtvFiltered mtv_filter_tree(const SgTree *tree, const char *query)
{
    MtvFiltered out = {0};
    if (!tree) return out;
    char *q = stripped_lower(query);
    VEC(MtvFolder) folders = {0};

    for (size_t fi = 0; fi < tree->folders.n; fi++) {
        const SgFolder *folder = tree->folders.v[fi];
        char *folder_low = lower_ascii(folder->name);
        bool folder_match = !q[0] || strstr(folder_low, q) != NULL;
        free(folder_low);

        VEC(MtvRow) rows = {0};
        for (size_t ei = 0; ei < folder->entries.n; ei++) {
            const SgEntry *entry = folder->entries.v[ei];
            bool entry_match = folder_match;
            if (!entry_match) {
                StrList et = mtv_entry_terms(entry);
                entry_match = any_contains(&et, q);
                strlist_free(&et);
            }
            if (entry_match) {
                MtvRow r = {entry, NULL, entry->items.n};
                if (r.n_items) {
                    r.items = util_xmalloc(r.n_items * sizeof *r.items);
                    for (size_t ii = 0; ii < r.n_items; ii++) r.items[ii] = entry->items.v[ii];
                }
                VEC_PUSH(&rows, r);
                continue;
            }
            VEC(const SgItem *) hits = {0};
            for (size_t ii = 0; ii < entry->items.n; ii++) {
                const SgItem *it = entry->items.v[ii];
                StrList it_terms = mtv_item_terms(it);
                bool ok = any_contains(&it_terms, q);
                strlist_free(&it_terms);
                if (ok) VEC_PUSH(&hits, it);
            }
            if (hits.n) {
                MtvRow r = {entry, hits.v, hits.n};
                VEC_PUSH(&rows, r);
            }
        }
        if (rows.n) {
            MtvFolder mf = {folder, rows.v, rows.n};
            VEC_PUSH(&folders, mf);
        }
    }
    free(q);
    out.v = folders.v;
    out.n = folders.n;
    return out;
}

void mtv_filtered_free(MtvFiltered *f)
{
    if (!f) return;
    for (size_t i = 0; i < f->n; i++) {
        for (size_t j = 0; j < f->v[i].n_rows; j++) free(f->v[i].rows[j].items);
        free(f->v[i].rows);
    }
    free(f->v);
    f->v = NULL;
    f->n = 0;
}

static char *entry_label(const SgEntry *entry)
{
    StrBuf sb;
    sb_init(&sb);
    sb_puts(&sb, entry->name ? entry->name : "");
    if (entry->input && entry->input[0]) sb_printf(&sb, "   [%s]", entry->input);
    return sb_take(&sb);
}

/* The items of a move entry that its one animation strip holds are drawn by no row; the entry row stands for them (on an
 * entry split into a Ground and an Air branch, the row of the branch whose strip holds the item). */
static bool item_hidden(const SgEntry *entry, const SgItem *item)
{
    return state_groups_item_in_strip(entry, item);
}

/* The branch item of a split entry that stands for `item`: an item of one branch only (an animation state of its strip, a
 * hit of its version). NULL for an item of both branches, of none, or of an entry that is not split. */
static const SgItem *item_branch(const SgEntry *entry, const SgItem *item)
{
    if (!item || (item->branch != SG_BRANCH_GROUND && item->branch != SG_BRANCH_AIR) || !state_groups_entry_split(entry))
        return NULL;
    return state_groups_entry_branch(entry, item->branch);
}

/* An entry row is "shared" when a hidden item of it is. `names` (may be NULL) gets the other entries those items are listed in,
 * once each, as a comma list. */
static bool entry_shared(const SgEntry *entry, StrBuf *names)
{
    bool shared = false;
    StrList seen = {0};
    for (size_t i = 0; i < entry->items.n; i++) {
        const SgItem *it = entry->items.v[i];
        if (!item_hidden(entry, it) || !it->shared) continue;
        shared = true;
        for (size_t k = 0; k < it->shared_with.n; k++) {
            const char *n = it->shared_with.v[k];
            bool dup = false;
            for (size_t s = 0; s < seen.n && !dup; s++) dup = !strcmp(seen.v[s], n);
            if (dup) continue;
            strlist_push(&seen, n);
            if (names) sb_printf(names, "%s%s", seen.n > 1 ? ", " : "", n);
        }
    }
    strlist_free(&seen);
    return shared;
}

MtvMatches mtv_match_list(const SgTree *tree, const char *query, size_t limit)
{
    MtvMatches out = {0};
    if (!tree || limit == 0) return out;
    MtvFiltered filtered = mtv_filter_tree(tree, query);
    char *q = stripped_lower(query);
    VEC(MtvMatch) list = {0};

    for (size_t fi = 0; fi < filtered.n && list.n < limit; fi++) {
        const MtvFolder *mf = &filtered.v[fi];
        for (size_t ei = 0; ei < mf->n_rows && list.n < limit; ei++) {
            const MtvRow *r = &mf->rows[ei];
            char *elabel = entry_label(r->entry);
            StrBuf sb;
            sb_init(&sb);
            sb_printf(&sb, "%s  /  %s", mf->folder->name ? mf->folder->name : "", elabel);
            MtvMatch em = {sb_take(&sb), r->entry, NULL};
            VEC_PUSH(&list, em);

            for (size_t ii = 0; ii < r->n_items && list.n < limit; ii++) {
                const SgItem *it = r->items[ii];
                if (q[0]) {
                    StrList it_terms = mtv_item_terms(it);
                    bool ok = any_contains(&it_terms, q);
                    strlist_free(&it_terms);
                    if (!ok) continue;
                }
                const char *kind = !strcmp(it->kind, "hit")      ? "hit row"
                                   : !strcmp(it->kind, "ver")    ? "version"
                                   : !strcmp(it->kind, "branch") ? "branch"
                                                                 : "animation";
                sb_init(&sb);
                sb_printf(&sb, "%s  /  %s  /  %s: %s  (%s)", mf->folder->name ? mf->folder->name : "", elabel, kind,
                          it->name ? it->name : "", it->raw ? it->raw : "");
                MtvMatch im = {sb_take(&sb), r->entry, it};
                VEC_PUSH(&list, im);
            }
            free(elabel);
        }
    }
    free(q);
    mtv_filtered_free(&filtered);
    out.v = list.v;
    out.n = list.n;
    return out;
}

void mtv_matches_free(MtvMatches *m)
{
    if (!m) return;
    for (size_t i = 0; i < m->n; i++) free(m->v[i].label);
    free(m->v);
    m->v = NULL;
    m->n = 0;
}

/* ---- MoveTreeView widget (move_tree_view.py:74-304) ---- */

static void clear_rows(MoveTreeView *v)
{
    for (size_t i = 0; i < v->rows.n; i++) free(v->rows.v[i].iid);
    VEC_FREE(&v->rows);
    smap_free(&v->row_index);
    smap_init(&v->row_index);
}

static void free_view(MoveTreeView *v)
{
    clear_rows(v);
    smap_free(&v->row_index);
    free(v->last);
    free(v);
}

static const MtvRowEntry *find_row_entry(const MoveTreeView *v, const char *iid)
{
    SmapVal val;
    if (!iid || !smap_get(&v->row_index, iid, &val)) return NULL;
    return &v->rows.v[(size_t)val.i];
}

static void set_last(MoveTreeView *v, const char *iid)
{
    free(v->last);
    v->last = iid ? util_xstrdup(iid) : NULL;
}

static void dispatch_pick(MoveTreeView *v, const char *iid, const SgItem *as_item)
{
    const MtvRowEntry *row = find_row_entry(v, iid);
    if (!row) return;
    const SgEntry *entry = row->entry;
    const SgItem *item = as_item ? as_item : row->item;
    if (!v->on_pick) return;
    v->busy++;
    v->on_pick(v->ctx, entry, item);
    v->busy--;
    if (v->dead && !v->busy) free_view(v);
}

/* The selected row is picked; `as_item` (may be NULL) is the item the callback gets instead of the row's: a goto of an item that
 * has no row names the entry row and the hidden item. */
static void on_select_as(MoveTreeView *v, const SgItem *as_item)
{
    if (v->dead) return;
    TKC(v->tk, v->view, "selection");
    StrList sel = tkc_result_list(v->tk);
    if (!sel.n) {
        strlist_free(&sel);
        return;
    }
    char *iid = util_xstrdup(sel.v[0]);
    strlist_free(&sel);
    if (v->last && !strcmp(iid, v->last)) {
        free(iid);
        return;
    }
    uint64_t gen = v->render_gen;
    v->busy++;
    dispatch_pick(v, iid, as_item);
    v->busy--;
    if (v->dead) {
        free(iid);
        if (!v->busy) free_view(v);
        return;
    }
    if (v->render_gen == gen) {
        TKC(v->tk, v->view, "selection");
        StrList after = tkc_result_list(v->tk);
        if (after.n) set_last(v, after.v[0]);
        else set_last(v, iid);
        strlist_free(&after);
    }
    free(iid);
}

static void on_select(MoveTreeView *v)
{
    on_select_as(v, NULL);
}

static bool on_treeview_select(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    on_select(ctx);
    return false;
}

static bool on_search_escape(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    MoveTreeView *v = ctx;
    tkc_var_set(v->tk, v->var_search, "");
    return false;
}

static void on_render_timer(void *ctx)
{
    move_tree_view_render(ctx);
}

static void on_search_write(void *ctx)
{
    MoveTreeView *v = ctx;
    if (v->dead) return;
    tkc_after(v->tk, &v->render_timer, 120, on_render_timer, v);
}

static void on_scroll_args(void *ctx, int argc, const char *const *argv)
{
    MoveTreeView *v = ctx;
    if (v->dead) return;
    if (argc >= 2) TKC(v->tk, v->ys, "set", argv[0], argv[1]);
    pointer_tip_hide(v->row_tip);
}

static bool on_motion(void *ctx, const TkcEvent *ev)
{
    MoveTreeView *v = ctx;
    if (v->dead) return false;
    char ybuf[32];
    snprintf(ybuf, sizeof ybuf, "%d", ev->y);
    TKC(v->tk, v->view, "identify", "row", "0", ybuf);
    const char *iid = tkc_result(v->tk);
    const MtvRowEntry *row = find_row_entry(v, iid);
    const SgItem *item = row ? row->item : NULL;
    const char *note = (item && item->note) ? item->note : "";
    char *shared_tip = NULL;
    if (row && !item) {
        StrBuf names;
        sb_init(&names);
        if (entry_shared(row->entry, &names)) {
            StrBuf tip;
            sb_init(&tip);
            sb_printf(&tip, "Also listed by: %s", names.s ? names.s : "");
            shared_tip = sb_take(&tip);
            note = shared_tip;
        }
        sb_free(&names);
    }
    pointer_tip_point(v->row_tip, iid, note, ev->x_root, ev->y_root);
    free(shared_tip);
    return false;
}

static bool on_leave_or_wheel(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    MoveTreeView *v = ctx;
    if (!v->dead) pointer_tip_hide(v->row_tip);
    return false;
}

static void mtv_on_destroy(void *ctx)
{
    MoveTreeView *v = ctx;
    v->dead = true;
    tkc_after_cancel(v->tk, &v->render_timer);
    tkc_var_drop(v->tk, v->var_search);
    v->tree = NULL;
    if (!v->busy) free_view(v);
}

MoveTreeView *move_tree_view_new(Tkc *tk, Tips *tips, const char *parent, MtvPickFn on_pick, void *ctx)
{
    MoveTreeView *v = util_xcalloc(1, sizeof *v);
    v->tk = tk;
    v->on_pick = on_pick;
    v->ctx = ctx;
    smap_init(&v->row_index);

    v->path = tkc_widget(tk, "ttk::frame", parent, "mtv", (const char *)NULL);

    const char *bar = tkc_widget(tk, "ttk::frame", v->path, "bar", (const char *)NULL);
    TKC(tk, "pack", bar, "-fill", "x", "-pady", "0 3");
    const char *lbl = TKW(tk, "ttk::label", bar, "lbl", "-text", "Find:");
    TKC(tk, "pack", lbl, "-side", "left");
    v->var_search = tkc_var(tk, "var_search");
    v->ent_search = TKW(tk, "ttk::entry", bar, "ent", "-textvariable", v->var_search);
    TKC(tk, "pack", v->ent_search, "-side", "left", "-fill", "x", "-expand", "1", "-padx", "3 0");
    tkc_bind(tk, v->ent_search, "<Escape>", false, on_search_escape, v);
    tkc_var_trace(tk, v->var_search, on_search_write, v);

    const char *body = tkc_widget(tk, "ttk::frame", v->path, "body", (const char *)NULL);
    TKC(tk, "pack", body, "-fill", "both", "-expand", "1");
    v->view = TKW(tk, "ttk::treeview", body, "tv", "-columns", "raw", "-show", "tree headings", "-selectmode", "browse");
    TKC(tk, v->view, "heading", "#0", "-text", "Move / animation");
    TKC(tk, v->view, "heading", "raw", "-text", "Raw name");
    TKC(tk, v->view, "column", "#0", "-width", "240", "-minwidth", "140", "-stretch", "1");
    TKC(tk, v->view, "column", "raw", "-width", "170", "-minwidth", "60", "-stretch", "0");

    const char *ycmd_items[] = {v->view, "yview"};
    char *ycmd = tkc_list(ycmd_items, 2);
    v->ys = TKW(tk, "ttk::scrollbar", body, "ys", "-orient", "vertical", "-command", ycmd);
    free(ycmd);

    const char *yscroll = tkc_command_args(tk, v->view, on_scroll_args, v);
    TKC(tk, v->view, "configure", "-yscrollcommand", yscroll);
    TKC(tk, "pack", v->view, "-side", "left", "-fill", "both", "-expand", "1");
    TKC(tk, "pack", v->ys, "-side", "right", "-fill", "y");

    TKC(tk, v->view, "tag", "configure", "folder", "-font", "{Segoe UI} 9 bold");
    move_tree_view_apply_theme(v, NULL);
    tkc_bind(tk, v->view, "<<TreeviewSelect>>", false, on_treeview_select, v);

    v->row_tip = pointer_tip_new(tips, v->view, 400, 340);
    tkc_bind(tk, v->view, "<Motion>", true, on_motion, v);
    tkc_bind(tk, v->view, "<Leave>", true, on_leave_or_wheel, v);
    tkc_bind(tk, v->view, "<MouseWheel>", true, on_leave_or_wheel, v);

    v->status = TKW(tk, "ttk::label", v->path, "st", "-text", "", "-style", "Muted.TLabel");
    TKC(tk, "pack", v->status, "-fill", "x", "-pady", "3 0");
    tkc_on_destroy(tk, v->path, mtv_on_destroy, v);
    return v;
}

const char *move_tree_view_path(const MoveTreeView *v) { return v->path; }
const char *move_tree_view_view(const MoveTreeView *v) { return v->view; }
const char *move_tree_view_ent_search(const MoveTreeView *v) { return v->ent_search; }
const char *move_tree_view_status(const MoveTreeView *v) { return v->status; }
const char *move_tree_view_scrollbar(const MoveTreeView *v) { return v->ys; }
const char *move_tree_view_var_search(const MoveTreeView *v) { return v->var_search; }
PointerTip *move_tree_view_row_tip(const MoveTreeView *v) { return v->row_tip; }
const SgTree *move_tree_view_tree(const MoveTreeView *v) { return v->tree; }

void move_tree_view_apply_theme(MoveTreeView *v, const Theme *th)
{
    const char *fg = th ? theme_c(th, "muted") : "#7a8699";
    TKC(v->tk, v->view, "tag", "configure", "shared", "-foreground", fg);
}

void move_tree_view_set_tree(MoveTreeView *v, const SgTree *tree)
{
    v->tree = tree;
    move_tree_view_render(v);
}

static void add_row(MoveTreeView *v, const char *iid, const char *kind, const SgEntry *entry, const SgItem *item)
{
    size_t idx = v->rows.n;
    MtvRowEntry re = {util_xstrdup(iid), kind, entry, item};
    VEC_PUSH(&v->rows, re);
    smap_set(&v->row_index, re.iid, smap_val_i((int64_t)idx));
}

static char *one_value_list(const char *s)
{
    const char *items[1] = {s ? s : ""};
    return tkc_list(items, 1);
}

void move_tree_view_render(MoveTreeView *v)
{
    if (v->dead) return;
    Tkc *tk = v->tk;
    v->render_gen++;
    set_last(v, NULL);
    pointer_tip_hide(v->row_tip);

    TKC(tk, v->view, "children", "");
    StrList top = tkc_result_list(tk);
    if (top.n) {
        char *items = tkc_list((const char *const *)top.v, top.n);
        TKC(tk, v->view, "delete", items);
        free(items);
    }
    strlist_free(&top);
    clear_rows(v);

    if (!v->tree) return;

    char *q = util_py_strip(tkc_var_get(tk, v->var_search));
    MtvFiltered filtered = mtv_filter_tree(v->tree, q);
    size_t n_entries = 0, n_items = 0;
    StrBuf sb;
    sb_init(&sb);

    for (size_t fi = 0; fi < filtered.n; fi++) {
        const MtvFolder *mf = &filtered.v[fi];
        char fid[32];
        snprintf(fid, sizeof fid, "f%zu", fi);
        sb_clear(&sb);
        sb_printf(&sb, "%s  (%zu)", mf->folder->name ? mf->folder->name : "", mf->n_rows);
        TKC(tk, v->view, "insert", "", "end", "-id", fid, "-text", sb.s, "-open", "1", "-tags", "folder");

        for (size_t ei = 0; ei < mf->n_rows; ei++) {
            n_entries++;
            const MtvRow *r = &mf->rows[ei];
            char eid[48];
            snprintf(eid, sizeof eid, "f%zu" "e%zu", fi, ei);
            char *elabel = entry_label(r->entry);
            char *eval = one_value_list(r->entry->raw);
            if (entry_shared(r->entry, NULL)) {
                sb_clear(&sb);
                sb_printf(&sb, "%s %s", MTV_SHARED_MARK, elabel);
                char *stext = sb_take(&sb);
                sb_init(&sb);
                TKC(tk, v->view, "insert", fid, "end", "-id", eid, "-text", stext, "-values", eval, "-open",
                    q[0] ? "1" : "0", "-tags", "shared");
                free(stext);
            } else {
                TKC(tk, v->view, "insert", fid, "end", "-id", eid, "-text", elabel, "-values", eval, "-open",
                    q[0] ? "1" : "0");
            }
            free(eval);
            free(elabel);
            add_row(v, eid, "entry", r->entry, NULL);

            /* the rows of a split entry's Ground and Air branches, which the hits of one version go under */
            char branch_iid[2][64] = {"", ""};
            for (size_t ii = 0; ii < r->n_items; ii++) {
                if (item_hidden(r->entry, r->items[ii])) continue;
                n_items++;
                const SgItem *it = r->items[ii];
                char iid[64];
                snprintf(iid, sizeof iid, "f%zu" "e%zu" "i%zu", fi, ei, ii);
                bool is_branch = !strcmp(it->kind, "branch");
                if (is_branch && (it->ref[0] == SG_BRANCH_GROUND || it->ref[0] == SG_BRANCH_AIR))
                    snprintf(branch_iid[it->ref[0] == SG_BRANCH_AIR], sizeof branch_iid[0], "%s", iid);
                const SgItem *under = is_branch ? NULL : item_branch(r->entry, it);
                const char *parent = under && branch_iid[under->ref[0] == SG_BRANCH_AIR][0]
                                         ? branch_iid[under->ref[0] == SG_BRANCH_AIR]
                                         : eid;
                const char *pfx = !strcmp(it->kind, "hit")  ? "hit  "
                                  : !strcmp(it->kind, "ver") ? "version  "
                                  : it->effect               ? "fx  "
                                                             : "";
                sb_clear(&sb);
                if (it->shared) sb_printf(&sb, "%s %s%s", MTV_SHARED_MARK, pfx, it->name ? it->name : "");
                else sb_printf(&sb, "%s%s", pfx, it->name ? it->name : "");
                char *itext = sb_take(&sb);

                sb_init(&sb);
                sb_puts(&sb, it->raw ? it->raw : "");
                if (it->note && it->note[0]) sb_printf(&sb, "  (%s)", it->note);
                char *ival = one_value_list(sb.s);

                if (it->shared) {
                    TKC(tk, v->view, "insert", parent, "end", "-id", iid, "-text", itext, "-values", ival, "-tags",
                        "shared");
                } else if (is_branch) {
                    TKC(tk, v->view, "insert", parent, "end", "-id", iid, "-text", itext, "-values", ival, "-open",
                        q[0] ? "1" : "0");
                } else {
                    TKC(tk, v->view, "insert", parent, "end", "-id", iid, "-text", itext, "-values", ival);
                }
                free(ival);
                free(itext);
                add_row(v, iid, "item", r->entry, it);
            }
        }
    }

    sb_clear(&sb);
    sb_printf(&sb, "%zu entries, %zu items", n_entries, n_items);
    if (q[0]) sb_printf(&sb, " match \"%s\"", q);
    sb_printf(&sb, "   %s = listed by another entry too", MTV_SHARED_MARK);
    TKC(tk, v->status, "configure", "-text", sb.s);

    sb_free(&sb);
    free(q);
    mtv_filtered_free(&filtered);
}

void move_tree_view_focus_search(MoveTreeView *v)
{
    TKC(v->tk, "focus", v->ent_search);
    TKC(v->tk, v->ent_search, "selection", "range", "0", "end");
    TKC(v->tk, v->ent_search, "icursor", "end");
}

void move_tree_view_set_search(MoveTreeView *v, const char *text)
{
    tkc_var_set(v->tk, v->var_search, text ? text : "");
    tkc_after_cancel(v->tk, &v->render_timer);
    move_tree_view_render(v);
}

static const char *locate_for_goto(const MoveTreeView *v, const SgEntry *entry, const SgItem *item)
{
    const SgItem *b = item && item_hidden(entry, item) ? item_branch(entry, item) : NULL;
    const char *iid = b ? move_tree_view_find(v, NULL, "branch", b->ref, entry) : NULL;
    if (iid) return iid; /* a state of one branch's strip only: that branch's row */
    if (!item || item_hidden(entry, item)) return move_tree_view_find(v, entry->key, NULL, NULL, NULL);
    return move_tree_view_find(v, NULL, item->kind, item->ref, entry);
}

bool move_tree_view_goto(MoveTreeView *v, const SgEntry *entry, const SgItem *item)
{
    if (!entry) return false;
    const char *iid = locate_for_goto(v, entry, item);
    if (!iid) {
        char *q = util_py_strip(tkc_var_get(v->tk, v->var_search));
        bool non_empty = q[0] != '\0';
        free(q);
        if (non_empty) {
            move_tree_view_set_search(v, "");
            iid = locate_for_goto(v, entry, item);
        }
    }
    if (!iid) return false;
    char *copy = util_xstrdup(iid);
    TKC(v->tk, v->view, "see", copy);
    if (item && item_hidden(entry, item)) {
        /* No row of its own: the entry row is selected and picked with the hidden item. */
        set_last(v, NULL);
        TKC(v->tk, v->view, "selection", "set", copy);
        TKC(v->tk, v->view, "focus", copy);
        on_select_as(v, item);
    } else {
        move_tree_view_pick(v, copy);
    }
    free(copy);
    return true;
}

static char *focused_or_selected(Tkc *tk, const char *view)
{
    TKC(tk, view, "focus");
    const char *f = tkc_result(tk);
    if (f && f[0]) return util_xstrdup(f);
    TKC(tk, view, "selection");
    StrList sel = tkc_result_list(tk);
    char *out = sel.n ? util_xstrdup(sel.v[0]) : util_xstrdup("");
    strlist_free(&sel);
    return out;
}

void move_tree_view_pick_focused(MoveTreeView *v)
{
    char *iid = focused_or_selected(v->tk, v->view);
    if (!iid[0]) {
        free(iid);
        return;
    }
    if (!find_row_entry(v, iid)) {
        TKC(v->tk, v->view, "item", iid, "-open");
        int64_t opened = 0;
        tkc_result_int(v->tk, &opened);
        TKC(v->tk, v->view, "item", iid, "-open", opened ? "0" : "1");
        free(iid);
        return;
    }
    set_last(v, NULL);
    TKC(v->tk, v->view, "selection", "set", iid);
    free(iid);
    on_select(v);
}

static void go_row(MoveTreeView *v, const char *iid)
{
    char *copy = util_xstrdup(iid);
    TKC(v->tk, v->view, "focus", copy);
    TKC(v->tk, v->view, "see", copy);
    set_last(v, NULL);
    TKC(v->tk, v->view, "selection", "set", copy);
    free(copy);
    on_select(v);
}

void move_tree_view_fold(MoveTreeView *v, bool opened)
{
    char *iid = focused_or_selected(v->tk, v->view);
    if (!iid[0]) {
        free(iid);
        TKC(v->tk, v->view, "children", "");
        StrList kids = tkc_result_list(v->tk);
        if (kids.n) go_row(v, kids.v[0]);
        strlist_free(&kids);
        return;
    }
    TKC(v->tk, v->view, "children", iid);
    StrList kids = tkc_result_list(v->tk);
    if (opened) {
        if (kids.n) {
            TKC(v->tk, v->view, "item", iid, "-open");
            int64_t is_open = 0;
            tkc_result_int(v->tk, &is_open);
            if (!is_open) TKC(v->tk, v->view, "item", iid, "-open", "1");
            else go_row(v, kids.v[0]);
        }
    } else {
        int64_t is_open = 0;
        if (kids.n) {
            TKC(v->tk, v->view, "item", iid, "-open");
            tkc_result_int(v->tk, &is_open);
        }
        if (kids.n && is_open) {
            TKC(v->tk, v->view, "item", iid, "-open", "0");
        } else {
            TKC(v->tk, v->view, "parent", iid);
            const char *parent = tkc_result(v->tk);
            if (parent && parent[0]) go_row(v, parent);
        }
    }
    strlist_free(&kids);
    free(iid);
}

void move_tree_view_pick(MoveTreeView *v, const char *iid)
{
    if (!iid) return;
    char *copy = util_xstrdup(iid);
    set_last(v, NULL);
    TKC(v->tk, v->view, "selection", "set", copy);
    TKC(v->tk, v->view, "focus", copy);
    free(copy);
    on_select(v);
}

/* prefer_entry may be a stub that carries only a key: the entry of the tree with that key is the one looked at. */
static bool entry_hides_ref(const MoveTreeView *v, const SgEntry *prefer, const char *kind, const int64_t *ref)
{
    const SgEntry *e = prefer;
    for (size_t f = 0; v->tree && prefer->key && f < v->tree->folders.n; f++)
        for (size_t i = 0; i < v->tree->folders.v[f]->entries.n; i++)
            if (v->tree->folders.v[f]->entries.v[i]->key && !strcmp(v->tree->folders.v[f]->entries.v[i]->key, prefer->key))
                e = v->tree->folders.v[f]->entries.v[i];
    for (size_t i = 0; i < e->items.n; i++) {
        const SgItem *it = e->items.v[i];
        if (!strcmp(it->kind, kind) && it->ref[0] == ref[0] && it->ref[1] == ref[1] && item_hidden(e, it)) return true;
    }
    return false;
}

const char *move_tree_view_find(const MoveTreeView *v, const char *key, const char *kind, const int64_t *ref,
                                const SgEntry *prefer_entry)
{
    const char *found = NULL;
    for (size_t i = 0; i < v->rows.n; i++) {
        const MtvRowEntry *r = &v->rows.v[i];
        if (!r->item) {
            if (key && !kind && r->entry->key && !strcmp(r->entry->key, key)) return r->iid;
            continue;
        }
        if (kind && ref && !strcmp(r->item->kind, kind) && r->item->ref[0] == ref[0] && r->item->ref[1] == ref[1]) {
            if (!prefer_entry || r->entry == prefer_entry ||
                (r->entry->key && prefer_entry->key && !strcmp(r->entry->key, prefer_entry->key))) {
                return r->iid;
            }
            if (!found) found = r->iid;
        }
    }
    /* The item has no row in the entry asked for (its strip holds it): a row of another entry is not the answer. */
    if (found && kind && ref && prefer_entry && entry_hides_ref(v, prefer_entry, kind, ref)) return NULL;
    return found;
}

const char *move_tree_view_find_version(const MoveTreeView *v, const SgEntry *entry, const char *version_key)
{
    for (size_t i = 0; i < v->rows.n && entry && version_key; i++) {
        const MtvRowEntry *r = &v->rows.v[i];
        if (r->item && !strcmp(r->item->kind, "ver") && r->item->key && !strcmp(r->item->key, version_key) &&
            (r->entry == entry || (r->entry->key && entry->key && !strcmp(r->entry->key, entry->key))))
            return r->iid;
    }
    return NULL;
}

const char *move_tree_view_find_branch(const MoveTreeView *v, const SgEntry *entry, unsigned branch)
{
    for (size_t i = 0; i < v->rows.n && entry && branch; i++) {
        const MtvRowEntry *r = &v->rows.v[i];
        if (r->item && !strcmp(r->item->kind, "branch") && (unsigned)r->item->ref[0] == branch &&
            (r->entry == entry || (r->entry->key && entry->key && !strcmp(r->entry->key, entry->key))))
            return r->iid;
    }
    return NULL;
}

void move_tree_view_highlight(MoveTreeView *v, const char *iid)
{
    if (!iid || !find_row_entry(v, iid)) return;
    TKC(v->tk, v->view, "selection");
    StrList sel = tkc_result_list(v->tk);
    bool same = sel.n == 1 && !strcmp(sel.v[0], iid);
    strlist_free(&sel);
    if (same) return;
    char *copy = util_xstrdup(iid);
    set_last(v, copy);
    TKC(v->tk, v->view, "selection", "set", copy);
    TKC(v->tk, v->view, "see", copy);
    free(copy);
}

StrList move_tree_view_iids(const MoveTreeView *v, const char *kind)
{
    StrList out = {0};
    if (!kind) return out;
    for (size_t i = 0; i < v->rows.n; i++) {
        if (!strcmp(v->rows.v[i].kind, kind)) strlist_push(&out, v->rows.v[i].iid);
    }
    return out;
}

bool move_tree_view_row(const MoveTreeView *v, const char *iid, const SgEntry **entry, const SgItem **item)
{
    const MtvRowEntry *r = find_row_entry(v, iid);
    if (!r) return false;
    if (entry) *entry = r->entry;
    if (item) *item = r->item;
    return true;
}
