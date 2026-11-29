/* app_assists: the Assists & Timers workspace (tools/move_editor/app.py:1900-1919, 4471-4763).
 *
 * Where it differs from app.py, and why:
 * - a rebuild, the workspace's <Destroy> and app_assists_free cancel the pending spinbox timers (_src_after); the
 *   Python's fire later against the new widgets, which hold the staged value, so they stage nothing either.
 * - a fired timer leaves src_after; the Python keeps its stale id until the next click of the same key.
 * - the widgets' callbacks take (slot, field, entry) or (macro, level) from context blocks the section owns and frees
 *   at the next rebuild, in place of the Python's lambdas; the strings they need are copied before the call.
 * - the offset and timer texts read ASCII digits only: other Unicode decimal digits (which Python's int() reads) are
 *   malformed text, the silent refresh; a sign and more than 18 significant digits is INT64_MAX or INT64_MIN, so the
 *   writer refuses it by its bounds as it refuses the Python's big number.
 * - _stage_op: an error of another type than SrcPatchError (OSError: the mirror) stops through util_die, the Tk
 *   callback error path, after the op's lists are freed; the undo step stays, as when the Python's exception escapes.
 * - _stage_op pops its own snapshot and forgets it as the box burst's, so nothing points at the freed snapshot.
 * - _sp_choices sorts by the ASCII lower case of the label (str.lower also folds other letters), then by bytes. */
#include "app.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mismatch_triage.h"
#include "move_catalog_src.h"

typedef VEC(AppAssistThcRow) AppAssistThcRows;

/* one pending spinbox apply of _src_after */
typedef struct AppSrcTimer {
    TkcTimer *timer;
    struct App *app;
    char *key; /* "<slot>:offset" or "timer:<macro>" */
    char *arg; /* the slot or the macro */
    bool is_timer;
} AppSrcTimer;

/* a callback context of one widget */
typedef struct {
    App *app;
    const char *slot;  /* static: frame_data_assist_names */
    const char *field; /* a literal */
    bool has_entry;
    int64_t entry;
    char *macro; /* owned: the THC jump's or the timer's macro */
    bool has_level;
    int64_t level;
} AsCtx;

static const char *const LEVEL_NAMES[2] = {"L", "H"}; /* ASSIST_LEVELS */

/* ---- helpers ---- */

static char *strip_text(const char *text)
{
    size_t n = strlen(text), first = n, last = 0;
    for (size_t i = 0, len; i < n; i += len) {
        uint32_t cp = mismatch_triage_utf8_decode(text + i, n - i, &len);
        if (!mismatch_triage_uni_isspace(cp)) {
            if (first == n) first = i;
            last = i + len;
        }
    }
    return first < last ? util_xstrndup(text + first, last - first) : util_xstrdup("");
}

/* int(text.strip()) in base 10, ASCII digits; false where the Python raises ValueError */
static bool parse_int10(const char *text, int64_t *out)
{
    char *s = strip_text(text);
    const char *p = s;
    bool neg = *p == '-';
    if (*p == '+' || *p == '-') p++;
    size_t sig = 0;
    bool digits_only = *p != '\0', seen_nonzero = false, prev_us = true;
    for (const char *q = p; *q && digits_only; q++) {
        if (*q == '_') {
            if (prev_us) digits_only = false; /* a leading or doubled underscore: int() refuses it */
            prev_us = true;
            continue;
        }
        if (*q < '0' || *q > '9') {
            digits_only = false;
            break;
        }
        prev_us = false;
        if (*q != '0') seen_nonzero = true;
        if (seen_nonzero) sig++;
    }
    bool ok = digits_only && !prev_us; /* malformed is decided first, on the characters: int() raises ValueError */
    if (ok && sig > 18) *out = neg ? INT64_MIN : INT64_MAX;
    else if (ok) ok = util_py_int(s, 10, out); /* at most 18 significant digits: no overflow */
    free(s);
    return ok;
}

static StrMap *slot_map(const App *app, const char *slot)
{
    SmapVal v;
    return smap_get(&app->assist_widgets, slot, &v) ? v.p : NULL;
}

static const char *wvar(const StrMap *w, const char *name)
{
    SmapVal v;
    return w && smap_get(w, name, &v) ? v.p : NULL;
}

/* _sp_label: "Name (macro)"; names: frame_data_move_names of the character */
static char *sp_label(const StrMap *names, const char *macro)
{
    SmapVal v;
    const char *name = smap_get(names, macro, &v) ? v.p : NULL;
    char *human = name && *name ? NULL : move_catalog_humanize(macro);
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%s (%s)", human ? human : name, macro);
    free(human);
    return sb_take(&sb);
}

/* _sp_macro: the plXX_sp_ name in the last "(...)", else the stripped text; malloc'ed */
static char *sp_macro(const char *text)
{
    char *s = strip_text(text);
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || (s[n - 1] >= '\t' && s[n - 1] <= '\r'))) n--;
    if (n && s[n - 1] == ')') {
        size_t close = n - 1, open = close;
        while (open > 0 && s[open - 1] != '(') open--;
        if (open > 0) {
            const char *m = s + open;
            size_t len = close - open;
            bool ok = len > 7 && m[0] == 'p' && m[1] == 'l' && strchr("0123456789abcdef", m[2]) && m[2] &&
                      strchr("0123456789abcdef", m[3]) && m[3] && !strncmp(m + 4, "_sp_", 4) && len > 8;
            for (size_t i = 8; ok && i < len; i++) {
                unsigned char c = (unsigned char)m[i];
                ok = c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                     c >= 0x80;
            }
            if (ok) {
                char *r = util_xstrndup(m, len);
                free(s);
                return r;
            }
        }
    }
    return s;
}

/* ASSIST_LEVELS.get(text): -1 for None */
static int level_of(const char *text)
{
    for (int i = 0; i < 2; i++)
        if (!strcmp(text, LEVEL_NAMES[i])) return i;
    return -1;
}

/* _level_text */
static char *level_text(bool has, int64_t level)
{
    if (!has) return util_xstrdup("");
    if (level == 0 || level == 1) return util_xstrdup(LEVEL_NAMES[level]);
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%" PRId64, level);
    return sb_take(&sb);
}

static int ci_cmp(const void *a, const void *b)
{
    const char *x = *(const char *const *)a, *y = *(const char *const *)b;
    for (size_t i = 0;; i++) {
        int cx = (unsigned char)x[i], cy = (unsigned char)y[i];
        if (cx >= 'A' && cx <= 'Z') cx += 32;
        if (cy >= 'A' && cy <= 'Z') cy += 32;
        if (cx != cy) return cx - cy;
        if (!cx) break;
    }
    return strcmp(x, y);
}

/* _sp_choices: the labels of the character's plXX_sp_ moves and of every current macro, sorted */
static StrList sp_choices(const App *app, const StrMap *names, const StrList *current)
{
    char prefix[16];
    snprintf(prefix, sizeof prefix, "pl%02x_sp_", (unsigned)app->char_id);
    StrMap set;
    smap_init(&set);
    size_t it = 0;
    const char *k;
    SmapVal v;
    while (smap_next(names, &it, &k, &v))
        if (util_startswith(k, prefix)) smap_set(&set, k, smap_val_i(0));
    for (size_t i = 0; i < current->n; i++)
        if (current->v[i] && *current->v[i]) smap_set(&set, current->v[i], smap_val_i(0));
    StrList labels = {0};
    it = 0;
    while (smap_next(&set, &it, &k, &v)) {
        char *l = sp_label(names, k);
        strlist_push(&labels, l);
        free(l);
    }
    smap_free(&set);
    if (labels.n > 1) qsort(labels.v, labels.n, sizeof *labels.v, ci_cmp);
    return labels;
}

static AsCtx *new_ctx(App *app, const char *slot, const char *field)
{
    AsCtx *c = util_xmalloc(sizeof *c);
    *c = (AsCtx){app, slot, field, false, 0, NULL, false, 0};
    VEC_PUSH(&app->assist_ctxs, c);
    return c;
}

/* ---- the section's state ---- */

static void cancel_src_after(App *app)
{
    size_t it = 0;
    const char *k;
    SmapVal v;
    while (smap_next(&app->src_after, &it, &k, &v)) {
        AppSrcTimer *t = v.p;
        tkc_after_cancel(app->tk, &t->timer);
        free(t->key);
        free(t->arg);
        free(t);
    }
    smap_free(&app->src_after);
    smap_init(&app->src_after);
}

/* drop (with Tk alive) the variables and free what the rows own; the outer maps are left empty */
static void release_rows(App *app, bool tk_alive)
{
    Tkc *tk = app->tk;
    size_t it = 0;
    const char *k;
    SmapVal v;
    while (smap_next(&app->assist_widgets, &it, &k, &v)) {
        StrMap *w = v.p;
        size_t j = 0;
        const char *n;
        SmapVal var;
        while (tk_alive && smap_next(w, &j, &n, &var)) tkc_var_drop(tk, var.p);
        smap_free(w);
        free(w);
    }
    smap_free(&app->assist_widgets);
    smap_init(&app->assist_widgets);
    it = 0;
    while (smap_next(&app->timer_vars, &it, &k, &v))
        if (tk_alive) tkc_var_drop(tk, v.p);
    smap_free(&app->timer_vars);
    smap_init(&app->timer_vars);
    if (app->assists_init) {
        it = 0;
        while (smap_next(&app->assist_thc, &it, &k, &v)) {
            AppAssistThcRows *rows = v.p;
            for (size_t i = 0; tk_alive && i < rows->n; i++) {
                tkc_var_drop(tk, rows->v[i].mvar);
                tkc_var_drop(tk, rows->v[i].lvar);
            }
            VEC_FREE(rows);
            free(rows);
        }
        smap_free(&app->assist_thc);
        smap_init(&app->assist_thc);
    }
    for (size_t i = 0; i < app->assist_ctxs.n; i++) {
        AsCtx *c = app->assist_ctxs.v[i];
        free(c->macro);
        free(c);
    }
    app->assist_ctxs.n = 0;
}

static void destroy_children(Tkc *tk, const char *box)
{
    if (!box) return;
    TKC(tk, "winfo", "children", box);
    StrList kids = tkc_result_list(tk);
    for (size_t i = 0; i < kids.n; i++) tkc_destroy(tk, kids.v[i]);
    strlist_free(&kids);
}

static void on_assist_destroy(void *ctx)
{
    App *app = ctx;
    cancel_src_after(app);
    release_rows(app, true);
    app->assist_box = NULL;
    app->timer_box = NULL;
}

/* ---- callbacks ---- */

static bool on_combo(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    const AsCtx *c = ctx;
    App *app = c->app;
    const char *slot = c->slot, *field = c->field;
    bool has_entry = c->has_entry;
    int64_t entry = c->entry;
    app_assist_changed(app, slot, field, has_entry, entry);
    return false;
}

static void on_offset_event_cmd(void *ctx)
{
    const AsCtx *c = ctx;
    app_assist_changed(c->app, c->slot, "offset", false, 0);
}

static bool on_offset_event(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    on_offset_event_cmd(ctx);
    return false;
}

static void on_src_after(void *ctx)
{
    AppSrcTimer *t = ctx;
    App *app = t->app;
    SmapVal v;
    if (smap_get(&app->src_after, t->key, &v) && v.p == t) smap_del(&app->src_after, t->key);
    char *arg = t->arg;
    bool is_timer = t->is_timer;
    free(t->key);
    free(t);
    if (is_timer) app_timer_changed(app, arg);
    else app_assist_changed(app, arg, "offset", false, 0);
    free(arg);
}

/* _defer_src_edit: a run of spinbox clicks stages one edit, APP_SRC_DEBOUNCE_MS after the last */
static void defer_src_edit(App *app, const char *key, const char *arg, bool is_timer)
{
    SmapVal v;
    if (smap_get(&app->src_after, key, &v)) {
        AppSrcTimer *old = v.p;
        tkc_after_cancel(app->tk, &old->timer);
        smap_del(&app->src_after, key);
        free(old->key);
        free(old->arg);
        free(old);
    }
    AppSrcTimer *t = util_xmalloc(sizeof *t);
    *t = (AppSrcTimer){NULL, app, util_xstrdup(key), util_xstrdup(arg), is_timer};
    smap_set(&app->src_after, key, smap_val_p(t));
    tkc_after(app->tk, &t->timer, APP_SRC_DEBOUNCE_MS, on_src_after, t);
}

static void on_offset_spin(void *ctx)
{
    const AsCtx *c = ctx;
    StrBuf key;
    sb_init(&key);
    sb_printf(&key, "%s:offset", c->slot);
    defer_src_edit(c->app, key.s, c->slot, false);
    sb_free(&key);
}

static void on_timer_spin(void *ctx)
{
    const AsCtx *c = ctx;
    StrBuf key;
    sb_init(&key);
    sb_printf(&key, "timer:%s", c->macro);
    defer_src_edit(c->app, key.s, c->macro, true);
    sb_free(&key);
}

static void on_timer_cmd(void *ctx)
{
    const AsCtx *c = ctx;
    App *app = c->app;
    char *macro = util_xstrdup(c->macro);
    app_timer_changed(app, macro);
    free(macro);
}

static bool on_timer_event(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    on_timer_cmd(ctx);
    return false;
}

static void on_jump_assist(void *ctx)
{
    const AsCtx *c = ctx;
    app_jump_to_assist_move(c->app, c->slot);
}

static void on_jump_thc(void *ctx)
{
    const AsCtx *c = ctx;
    App *app = c->app;
    char *macro = util_xstrdup(c->macro);
    bool has_level = c->has_level;
    int64_t level = c->level;
    app_jump_to_macro(app, macro, has_level, level);
    free(macro);
}

/* ---- building ---- */

void app_build_assist_workspace(App *app, const char *page)
{
    Tkc *tk = app->tk;
    ScrollableFrame *sf = scrollable_frame_new(tk, page);
    TKC(tk, "pack", scrollable_frame_path(sf), "-fill", "both", "-expand", "1");
    VEC_PUSH(&app->scrollers, sf);
    const char *f_as = TKW(tk, "ttk::labelframe", scrollable_frame_inner(sf), "labelframe", "-text",
                           "Assists & Timers (src/s_plXX.c, src/chrdef.c, src/sel_light.c)", "-padding", "5");
    TKC(tk, "pack", f_as, "-fill", "x", "-padx", "6", "-pady", "4");
    const char *hint = TKW(tk, "ttk::label", f_as, "label", "-text",
                           "Edits are staged: Save writes them to src/ (with a backup), then rebuild the EXE. "
                           "Undo/Redo cover them.",
                           "-style", "Muted.TLabel", "-wraplength", "900", "-justify", "left");
    TKC(tk, "pack", hint, "-anchor", "w");
    tooltip_attach(app->tips, hint, tooltip_field("assist_panel"));
    /* one frame per slot, side by side */
    app->assist_box = tkc_widget(tk, "ttk::frame", f_as, "frame", (const char *)NULL);
    TKC(tk, "pack", app->assist_box, "-fill", "x", "-pady", "4 0");
    app->timer_box = tkc_widget(tk, "ttk::frame", f_as, "frame", (const char *)NULL); /* one row per timer */
    TKC(tk, "pack", app->timer_box, "-fill", "x", "-pady", "8 0");
    if (!app->assists_init) {
        smap_init(&app->assist_thc);
        app->assists_init = true;
    }
    tkc_on_destroy(tk, f_as, on_assist_destroy, app);
}

static const char *combo(App *app, const char *parent, const char *var, const char *values, const char *width,
                         const char *slot, const char *field, bool has_entry, int64_t entry)
{
    Tkc *tk = app->tk;
    const char *cb = TKW(tk, "ttk::combobox", parent, "combobox", "-textvariable", var, "-values", values, "-width",
                         width, "-state", "readonly");
    AsCtx *c = new_ctx(app, slot, field);
    c->has_entry = has_entry;
    c->entry = entry;
    tkc_bind(tk, cb, "<<ComboboxSelected>>", false, on_combo, c);
    return cb;
}

static const char *new_var(Tkc *tk, const char *stem, const char *value)
{
    const char *var = tkc_var(tk, stem);
    tkc_var_set(tk, var, value);
    return var;
}

static void build_assist_slot(App *app, size_t idx, const char *slot, const FdAssistInfo *info,
                              const FdPersonalSites *entries, const StrList *type_names, const StrMap *names)
{
    Tkc *tk = app->tk;
    StrMap *w = util_xmalloc(sizeof *w);
    smap_init(w);
    /* U+03B1, U+03B2, U+03B3: the Greek small letters alpha, beta and gamma */
    static const char *const greek[3] = {"\xCE\xB1 Alpha", "\xCE\xB2 Beta", "\xCE\xB3 Gamma"};
    const char *title = idx < 3 ? greek[idx] : slot;
    const char *lf = TKW(tk, "ttk::labelframe", app->assist_box, "labelframe", "-text", title, "-padding", "4");
    TKC(tk, "pack", lf, "-side", "left", "-fill", "y", "-anchor", "n", "-padx", "2", "-pady", "2");
    StrList current = {0};
    strlist_push(&current, info->macro ? info->macro : "");
    strlist_push(&current, info->counter_macro ? info->counter_macro : "");
    for (size_t i = 0; i < entries->n; i++) strlist_push(&current, entries->v[i].macro ? entries->v[i].macro : "");
    StrList choices = sp_choices(app, names, &current);
    strlist_free(&current);
    char *choice_list = tkc_list((const char *const *)choices.v, choices.n);
    strlist_free(&choices);
    char *level_list = tkc_list(LEVEL_NAMES, 2);

    const char *r1 = tkc_widget(tk, "ttk::frame", lf, "frame", (const char *)NULL);
    TKC(tk, "pack", r1, "-fill", "x");
    TKC(tk, "pack", TKW(tk, "ttk::label", r1, "label", "-text", "Assist move:", "-width", "12"), "-side", "left");
    char *s = sp_label(names, info->macro ? info->macro : "");
    const char *mvar = new_var(tk, "as_move", s);
    free(s);
    smap_set(w, "move", smap_val_p((void *)mvar));
    TKC(tk, "pack", combo(app, r1, mvar, choice_list, "26", slot, "move", false, 0), "-side", "left", "-padx", "0 4");
    s = level_text(info->has_level, info->level);
    const char *lvar = new_var(tk, "as_level", s);
    free(s);
    smap_set(w, "level", smap_val_p((void *)lvar));
    const char *lb = combo(app, r1, lvar, level_list, "3", slot, "level", false, 0);
    if (!info->has_level) TKC(tk, lb, "configure", "-state", "disabled");
    TKC(tk, "pack", lb, "-side", "left", "-padx", "0 8");
    const char *bj = TKW(tk, "ttk::button", r1, "button", "-text", "Jump to Assist Move");
    TKC(tk, bj, "configure", "-command", tkc_command(tk, bj, on_jump_assist, new_ctx(app, slot, NULL)));
    TKC(tk, "pack", bj, "-side", "left");

    const char *r2 = tkc_widget(tk, "ttk::frame", lf, "frame", (const char *)NULL);
    TKC(tk, "pack", r2, "-fill", "x", "-pady", "2 0");
    TKC(tk, "pack", TKW(tk, "ttk::label", r2, "label", "-text", "Type:", "-width", "12"), "-side", "left");
    const char *tvar = new_var(tk, "as_type", info->kind ? info->kind : "");
    smap_set(w, "type", smap_val_p((void *)tvar));
    char *type_list = tkc_list((const char *const *)type_names->v, type_names->n);
    TKC(tk, "pack", combo(app, r2, tvar, type_list, "14", slot, "type", false, 0), "-side", "left", "-padx", "0 8");
    free(type_list);
    TKC(tk, "pack", TKW(tk, "ttk::label", r2, "label", "-text", "Entry offset:"), "-side", "left");
    s = level_text(info->has_offset, info->offset);
    if (info->has_offset && (info->offset == 0 || info->offset == 1)) {
        free(s);
        StrBuf sb;
        sb_init(&sb);
        sb_printf(&sb, "%" PRId64, info->offset);
        s = sb_take(&sb);
    }
    const char *ovar = new_var(tk, "as_offset", s);
    free(s);
    smap_set(w, "offset", smap_val_p((void *)ovar));
    const char *sp = TKW(tk, "ttk::spinbox", r2, "spinbox", "-from", "-32768", "-to", "32767", "-textvariable", ovar,
                         "-width", "7");
    AsCtx *oc = new_ctx(app, slot, "offset");
    TKC(tk, sp, "configure", "-command", tkc_command(tk, sp, on_offset_spin, oc));
    tkc_bind(tk, sp, "<Return>", false, on_offset_event, oc);
    tkc_bind(tk, sp, "<FocusOut>", false, on_offset_event, oc);
    TKC(tk, "pack", sp, "-side", "left", "-padx", "2 0");
    tooltip_attach(app->tips, sp, tooltip_field("assist_offset"));

    /* the team hyper combo hyper(s): one entry per slot, or several for a slot that picks by element */
    IntVec keys = {0};
    if (idx == 2 && entries->n > 3) {
        for (size_t i = 0; i < entries->n; i++)
            if (entries->v[i].slot >= 2) VEC_PUSH(&keys, entries->v[i].slot);
        for (size_t i = 1; i < keys.n; i++) /* sorted() */
            for (size_t j = i; j > 0 && keys.v[j - 1] > keys.v[j]; j--) {
                int64_t t = keys.v[j];
                keys.v[j] = keys.v[j - 1];
                keys.v[j - 1] = t;
            }
    } else {
        for (size_t i = 0; i < entries->n; i++)
            if (entries->v[i].slot == (int64_t)idx) {
                VEC_PUSH(&keys, (int64_t)idx);
                break;
            }
    }
    AppAssistThcRows *thc = util_xmalloc(sizeof *thc);
    *thc = (AppAssistThcRows){0};
    for (size_t i = 0; i < keys.n; i++) {
        int64_t k = keys.v[i];
        const FdPersonalSite *e = NULL;
        for (size_t j = 0; j < entries->n && !e; j++)
            if (entries->v[j].slot == k) e = &entries->v[j];
        bool has_arg = keys.n > 1;
        const char *r3 = tkc_widget(tk, "ttk::frame", lf, "frame", (const char *)NULL);
        TKC(tk, "pack", r3, "-fill", "x", "-pady", "2 0");
        StrBuf lt;
        sb_init(&lt);
        if (has_arg) sb_printf(&lt, "THC hyper %" PRId64 ":", k);
        else sb_puts(&lt, "THC hyper:");
        TKC(tk, "pack", TKW(tk, "ttk::label", r3, "label", "-text", lt.s, "-width", "12"), "-side", "left");
        sb_free(&lt);
        s = sp_label(names, e->macro ? e->macro : "");
        const char *tm = new_var(tk, "as_thc_move", s);
        free(s);
        s = level_text(e->has_level, e->level);
        const char *tl = new_var(tk, "as_thc_level", s);
        free(s);
        TKC(tk, "pack", combo(app, r3, tm, choice_list, "26", slot, "thc_move", true, k), "-side", "left", "-padx",
            "0 4");
        const char *lb3 = combo(app, r3, tl, level_list, "3", slot, "thc_level", true, k);
        if (!e->has_level) TKC(tk, lb3, "configure", "-state", "disabled");
        TKC(tk, "pack", lb3, "-side", "left", "-padx", "0 8");
        const char *bt = TKW(tk, "ttk::button", r3, "button", "-text", "Jump to THC Hyper");
        AsCtx *jc = new_ctx(app, slot, NULL);
        jc->macro = util_xstrdup(e->macro ? e->macro : "");
        jc->has_level = e->has_level;
        jc->level = e->level;
        TKC(tk, bt, "configure", "-command", tkc_command(tk, bt, on_jump_thc, jc));
        TKC(tk, "pack", bt, "-side", "left");
        AppAssistThcRow row = {k, has_arg, has_arg ? k : 0, tm, tl};
        VEC_PUSH(thc, row);
    }
    VEC_FREE(&keys);
    smap_set(&app->assist_thc, slot, smap_val_p(thc));

    if (info->counter_macro && *info->counter_macro) {
        const char *r4 = tkc_widget(tk, "ttk::frame", lf, "frame", (const char *)NULL);
        TKC(tk, "pack", r4, "-fill", "x", "-pady", "2 0");
        TKC(tk, "pack", TKW(tk, "ttk::label", r4, "label", "-text", "Counter:", "-width", "12"), "-side", "left");
        if (frame_data_assist_counter_differs(info)) {
            s = sp_label(names, info->counter_macro);
            const char *cm = new_var(tk, "as_cmove", s);
            free(s);
            smap_set(w, "cmove", smap_val_p((void *)cm));
            TKC(tk, "pack", combo(app, r4, cm, choice_list, "26", slot, "counter_move", false, 0), "-side", "left",
                "-padx", "0 4");
            s = level_text(info->has_counter_level, info->counter_level);
            const char *cl = new_var(tk, "as_clevel", s);
            free(s);
            smap_set(w, "clevel", smap_val_p((void *)cl));
            const char *clb = combo(app, r4, cl, level_list, "3", slot, "counter_level", false, 0);
            if (!info->has_counter_level) TKC(tk, clb, "configure", "-state", "disabled");
            TKC(tk, "pack", clb, "-side", "left", "-padx", "0 8");
            TKC(tk, "pack",
                TKW(tk, "ttk::label", r4, "label", "-text", "(not the assist's move: edited on its own)", "-style",
                    "Muted.TLabel"),
                "-side", "left");
        } else {
            TKC(tk, "pack",
                TKW(tk, "ttk::label", r4, "label", "-text", "same move as the assist (changes with it)", "-style",
                    "Muted.TLabel"),
                "-side", "left");
        }
    }
    free(choice_list);
    free(level_list);

    const EdMove *em = NULL;
    for (size_t i = 0; i < app->editor_moves.n && !em; i++) {
        const EdMove *m = &app->editor_moves.v[i];
        if (m->assist && m->assist->slot && !strcmp(m->assist->slot, slot)) em = m;
    }
    char *props = em ? strlist_join(&em->assist->row.props, ", ") : util_xstrdup("");
    bool pending = false;
    for (size_t i = 0; app->src_stage && i < app->src_stage->ops.n && !pending; i++) {
        const char *key = app->src_stage->ops.v[i].op.key;
        pending = key && !strcmp(key, slot);
    }
    StrBuf pt;
    sb_init(&pt);
    sb_printf(&pt, "Props: %s%s", *props ? props : "-", pending ? "  [saved source: Save to refresh]" : "");
    free(props);
    const char *pl = TKW(tk, "ttk::label", lf, "label", "-text", pt.s, "-font", "Consolas 8", "-style",
                         "Muted.TLabel", "-wraplength", "420", "-justify", "left");
    sb_free(&pt);
    TKC(tk, "pack", pl, "-anchor", "w", "-pady", "2 0");
    smap_set(&app->assist_widgets, slot, smap_val_p(w));
}

/* the tips of a move countdown's row (frames false) and spinbox: it is not a Timer_Gauge_Set gauge; malloc'ed */
static char *fmt_countdown_tip(const FdTimerDuration *td, bool frames)
{
    StrBuf sb;
    sb_init(&sb);
    if (frames)
        sb_printf(&sb,
                  "Length in game frames (60 per second) of this countdown: the number %s sets in src/%s:%" PRId64
                  ".\nRead by: the move's own code in src/%s counts %s down each frame; no gauge shows it.",
                  td->func, td->file, td->line, td->file, td->field);
    else
        sb_printf(&sb,
                  "A countdown the move's own code sets with one number: %s sets %s = %" PRId64 " (src/%s:%" PRId64
                  ") and the move counts it down each frame. It has no Timer_Gauge_Set gauge.",
                  td->func, td->field, td->frames, td->file, td->line);
    return sb_take(&sb);
}

static void build_timer_rows(App *app, const SrcStage *stage, const StrMap *names)
{
    Tkc *tk = app->tk;
    FdTimers timers = {0};
    frame_data_editor_timer_durations(stage->mirror, stage->char_id, &timers); /* installs, then move countdowns */
    bool gauge_title = false, countdown_title = false;
    for (size_t i = 0; i < timers.n; i++) {
        const FdTimerDuration *td = &timers.v[i];
        const char *display = frame_data_timer_display_name(td); /* a countdown of the move's own code */
        bool *titled = display ? &countdown_title : &gauge_title;
        if (!*titled) {
            *titled = true;
            TKC(tk, "pack",
                TKW(tk, "ttk::label", app->timer_box, "label", "-text",
                    display ? "Move countdowns (set in the move's code, no gauge)"
                            : "Timers & installs (Timer_Gauge_Set)",
                    "-font", "TkDefaultFont 9 bold"),
                "-anchor", "w");
        }
        const char *row = tkc_widget(tk, "ttk::frame", app->timer_box, "frame", (const char *)NULL);
        TKC(tk, "pack", row, "-fill", "x", "-pady", "1");
        char *label = display ? util_xstrdup(display) : sp_label(names, td->macro);
        char *tl = frame_data_timer_label(td);
        char *row_tip = display ? fmt_countdown_tip(td, false) : NULL;
        char *frames_tip = display ? fmt_countdown_tip(td, true) : NULL;
        StrBuf text;
        sb_init(&text);
        sb_printf(&text, "%s  %s  (%s:%" PRId64 ")", label, tl, td->file, td->line);
        free(label);
        free(tl);
        const char *row_lbl = TKW(tk, "ttk::label", row, "label", "-text", text.s, "-width", "64");
        sb_free(&text);
        TKC(tk, "pack", row_lbl, "-side", "left");
        tooltip_attach(app->tips, row_lbl, row_tip ? row_tip : tooltip_field("timer_row"));
        if (frame_data_timer_patchable(td)) {
            const char *var = tkc_var(tk, "as_timer");
            tkc_var_set_int(tk, var, td->frames);
            const char *sp = TKW(tk, "ttk::spinbox", row, "spinbox", "-from", "1", "-to", "32767", "-textvariable",
                                 var, "-width", "7");
            AsCtx *c = new_ctx(app, NULL, NULL);
            c->macro = util_xstrdup(td->macro);
            TKC(tk, sp, "configure", "-command", tkc_command(tk, sp, on_timer_spin, c));
            tkc_bind(tk, sp, "<Return>", false, on_timer_event, c);
            tkc_bind(tk, sp, "<FocusOut>", false, on_timer_event, c);
            TKC(tk, "pack", sp, "-side", "left");
            TKC(tk, "pack", TKW(tk, "ttk::label", row, "label", "-text", "frames"), "-side", "left", "-padx", "2");
            tooltip_attach(app->tips, sp, frames_tip ? frames_tip : tooltip_field("timer_frames"));
            smap_set(&app->timer_vars, td->macro, smap_val_p((void *)var));
        } else {
            TKC(tk, "pack",
                TKW(tk, "ttk::label", row, "label", "-text", "no single number to edit in the source", "-style",
                    "Muted.TLabel"),
                "-side", "left");
        }
        free(row_tip);
        free(frames_tip);
    }
    frame_data_timers_free(&timers);
}

void app_refresh_assist_panel(App *app)
{
    if (!app || !app->assist_box || !app->timer_box) return;
    Tkc *tk = app->tk;
    cancel_src_after(app);
    destroy_children(tk, app->assist_box);
    destroy_children(tk, app->timer_box);
    release_rows(app, true);
    SrcStage *stage = app->src_stage;
    if (!stage || !app->char_data) return;
    FdAssists infos = {0};
    FdPersonalSites entries = {0};
    StrList type_names = {0};
    src_stage_assists(stage, &infos);
    src_stage_unison_entries(stage, &entries);
    src_stage_type_names(stage, &type_names);
    StrMap names;
    frame_data_move_names(app->repo_root, app->char_id, &names);
    if (!infos.n) {
        TKC(tk, "pack",
            TKW(tk, "ttk::label", app->assist_box, "label", "-text", "This character has no assist slots.", "-style",
                "Muted.TLabel"),
            "-anchor", "w");
    }
    for (size_t idx = 0; idx < 3; idx++) {
        const char *slot = frame_data_assist_names[idx];
        for (size_t i = 0; i < infos.n; i++)
            if (!strcmp(infos.v[i].slot, slot)) {
                build_assist_slot(app, idx, slot, &infos.v[i], &entries, &type_names, &names);
                break;
            }
    }
    build_timer_rows(app, stage, &names);
    tooltips_apply(app->tips, ".");
    frame_data_move_names_free(&names);
    strlist_free(&type_names);
    frame_data_personal_sites_free(&entries);
    frame_data_assists_free(&infos);
}

/* ---- edits ---- */

static char *var_text(Tkc *tk, const char *var)
{
    return util_xstrdup(var ? tkc_var_get(tk, var) : "");
}

void app_assist_changed(App *app, const char *slot, const char *field, bool has_entry, int64_t entry)
{
    StrMap *w = slot_map(app, slot);
    SrcStage *stage = app->src_stage;
    if (!w || !smap_len(w) || !stage) return;
    Tkc *tk = app->tk;
    FdAssists infos = {0};
    src_stage_assists(stage, &infos);
    const FdAssistInfo *info = NULL;
    for (size_t i = 0; i < infos.n && !info; i++)
        if (!strcmp(infos.v[i].slot, slot)) info = &infos.v[i];
    if (!info) {
        frame_data_assists_free(&infos);
        return;
    }
    char *key = util_xstrdup(slot); /* the op's key: slot may be a context a rebuild frees */
    SrcOp op = SRC_OP("assist", key);
    bool have = false;
    char *macro = NULL;
    if (!strcmp(field, "move") || !strcmp(field, "level")) {
        bool twin = info->counter_macro && *info->counter_macro && !frame_data_assist_counter_differs(info);
        char *t = var_text(tk, wvar(w, "move"));
        macro = sp_macro(t);
        free(t);
        t = var_text(tk, wvar(w, "level"));
        int level = level_of(t);
        free(t);
        if (!strcmp(field, "move") && strcmp(macro, info->macro ? info->macro : "")) {
            op.macro = macro;
            op.twin = twin;
            have = true;
        } else if (!strcmp(field, "level") && level >= 0 && (!info->has_level || level != info->level)) {
            op.level = SRC_PATCH_INT(level);
            op.twin = twin;
            have = true;
        }
    } else if (!strcmp(field, "type")) {
        StrList names = {0};
        src_stage_type_names(stage, &names);
        char *text = var_text(tk, wvar(w, "type"));
        size_t at = names.n;
        for (size_t i = 0; i < names.n && at == names.n; i++)
            if (!strcmp(names.v[i], text)) at = i;
        if (at < names.n && strcmp(text, info->kind ? info->kind : "")) {
            op = SRC_OP("type", key);
            op.has_value = true;
            op.value = CHAR_PROPS_INT((int64_t)at);
            have = true;
        }
        free(text);
        strlist_free(&names);
    } else if (!strcmp(field, "offset")) {
        char *text = var_text(tk, wvar(w, "offset"));
        int64_t value;
        bool ok = parse_int10(text, &value);
        free(text);
        if (!ok) {
            free(key);
            frame_data_assists_free(&infos);
            app_refresh_assist_panel(app);
            return;
        }
        if (!info->has_offset || value != info->offset) {
            op = SRC_OP("offset", key);
            op.has_value = true;
            op.value = CHAR_PROPS_INT(value);
            have = true;
        }
    } else if (!strcmp(field, "thc_move") || !strcmp(field, "thc_level")) {
        SmapVal v;
        const AppAssistThcRow *row = NULL;
        if (has_entry && app->assists_init && smap_get(&app->assist_thc, slot, &v)) {
            const AppAssistThcRows *rows = v.p;
            for (size_t i = 0; i < rows->n && !row; i++)
                if (rows->v[i].key == entry) row = &rows->v[i];
        }
        FdPersonalSites entries = {0};
        src_stage_unison_entries(stage, &entries);
        const FdPersonalSite *cur = NULL;
        for (size_t i = 0; has_entry && i < entries.n && !cur; i++)
            if (entries.v[i].slot == entry) cur = &entries.v[i];
        if (row && cur) {
            char *t = var_text(tk, row->mvar);
            macro = sp_macro(t);
            free(t);
            t = var_text(tk, row->lvar);
            int level = level_of(t);
            free(t);
            SrcPatchOpt arg = row->has_arg ? SRC_PATCH_INT(row->arg) : SRC_PATCH_NONE;
            if (!strcmp(field, "thc_move") && strcmp(macro, cur->macro ? cur->macro : "")) {
                op = SRC_OP("unison", key);
                op.macro = macro;
                op.entry = arg;
                have = true;
            } else if (!strcmp(field, "thc_level") && level >= 0 && (!cur->has_level || level != cur->level)) {
                op = SRC_OP("unison", key);
                op.level = SRC_PATCH_INT(level);
                op.entry = arg;
                have = true;
            }
        }
        frame_data_personal_sites_free(&entries);
    } else if ((!strcmp(field, "counter_move") || !strcmp(field, "counter_level")) && wvar(w, "cmove")) {
        char *t = var_text(tk, wvar(w, "cmove"));
        macro = sp_macro(t);
        free(t);
        t = var_text(tk, wvar(w, "clevel"));
        int level = level_of(t);
        free(t);
        if (!strcmp(field, "counter_move") && strcmp(macro, info->counter_macro ? info->counter_macro : "")) {
            op = SRC_OP("counter", key);
            op.macro = macro;
            have = true;
        } else if (!strcmp(field, "counter_level") && level >= 0 &&
                   (!info->has_counter_level || level != info->counter_level)) {
            op = SRC_OP("counter", key);
            op.level = SRC_PATCH_INT(level);
            have = true;
        }
    }
    frame_data_assists_free(&infos);
    if (have) app_stage_op(app, &op);
    free(macro);
    free(key);
}

void app_timer_changed(App *app, const char *macro)
{
    SrcStage *stage = app->src_stage;
    SmapVal v;
    const char *var = smap_get(&app->timer_vars, macro, &v) ? v.p : NULL;
    if (!stage || !var) return;
    FdTimers timers = {0};
    frame_data_editor_timer_durations(stage->mirror, stage->char_id, &timers);
    const FdTimerDuration *td = NULL;
    for (size_t i = 0; i < timers.n && !td; i++)
        if (!strcmp(timers.v[i].macro, macro)) td = &timers.v[i];
    if (!td) {
        frame_data_timers_free(&timers);
        return;
    }
    char *text = var_text(app->tk, var);
    int64_t frames;
    bool ok = parse_int10(text, &frames);
    free(text);
    int64_t old = td->frames;
    frame_data_timers_free(&timers);
    if (!ok) {
        app_refresh_assist_panel(app);
        return;
    }
    if (frames != old) {
        char *key = util_xstrdup(macro);
        SrcOp op = SRC_OP("timer", key);
        op.has_value = true;
        op.value = CHAR_PROPS_INT(frames);
        app_stage_op(app, &op);
        free(key);
    }
}

/* one apply: ok is applied && something was written; false *refused with err set on a refusal */
static bool apply_once(SrcStage *st, const SrcOp *op, bool *refused, SrcPatchErr *err)
{
    StrList written = {0};
    bool applied = src_stage_apply(st, op, &written, err);
    bool ok = applied && written.n > 0;
    strlist_free(&written);
    *refused = !applied;
    return ok;
}

static void escape_error(App *app, char *desc, SrcPatchErr *err)
{
    (void)app;
    StrBuf msg;
    sb_init(&msg);
    sb_printf(&msg, "%s: %s", err->type ? err->type : "error", err->msg ? err->msg : "");
    src_patch_err_free(err);
    free(desc);
    char *text = sb_take(&msg);
    util_die("%s", text); /* text leaks: util_die does not return */
}

bool app_stage_op(App *app, const SrcOp *op)
{
    SrcStage *stage = app->src_stage;
    if (!stage) return false;
    Tkc *tk = app->tk;
    char *desc = src_stage_op_describe(op); /* the status names the op as it was asked */
    app_push_undo(app);
    bool refused = false;
    SrcPatchErr err = {0};
    bool ok = apply_once(stage, op, &refused, &err);
    if (refused) {
        bool patch_err = err.type && !strcmp(err.type, "SrcPatchError");
        if (!patch_err) escape_error(app, desc, &err);
        bool twin_kind = !strcmp(op->kind, "assist") || !strcmp(op->kind, "unison");
        if (twin_kind && op->twin && err.msg && strstr(err.msg, "twin=False")) {
            StrBuf msg;
            sb_init(&msg);
            sb_printf(&msg, "%s\n\nChange %s alone and leave the twin routine as it is?", err.msg,
                      !strcmp(op->kind, "assist") ? "plXX_sp_assist" : "plXX_sp_unison");
            src_patch_err_free(&err);
            err = (SrcPatchErr){0};
            bool yes = tkc_msg_yesno(tk, NULL, "Change one routine only?", msg.s);
            sb_free(&msg);
            if (yes) {
                SrcOp alone = *op;
                alone.twin = false;
                ok = apply_once(stage, &alone, &refused, &err);
                if (refused) {
                    if (!err.type || strcmp(err.type, "SrcPatchError")) escape_error(app, desc, &err);
                    tkc_msg_error(tk, NULL, "Cannot change the source", err.msg ? err.msg : "");
                }
            }
        } else {
            tkc_msg_error(tk, NULL, "Cannot change the source", err.msg ? err.msg : "");
        }
    }
    src_patch_err_free(&err);
    if (!ok && app->undo_stack.n) { /* nothing changed: no undo step */
        EditorSnapshot *snap = app->undo_stack.v[--app->undo_stack.n];
        if (app->box_burst.active && app->box_burst.snap == snap) {
            app->box_burst.active = false;
            app->box_burst.snap = NULL;
        }
        app_snapshot_free(snap);
        app_update_undo_buttons(app);
    }
    if (ok) {
        app->dirty_src_c = true;
        StrBuf st;
        sb_init(&st);
        sb_printf(&st, "Staged %s (Save writes it to src/ and backs it up; then Rebuild EXE).", desc);
        app_set_status(app, st.s);
        sb_free(&st);
    }
    free(desc);
    app_refresh_src_panels(app, false);
    return ok;
}

/* ---- navigation ---- */

void app_jump_to_assist_move(App *app, const char *slot)
{
    const EdMove *em = NULL;
    for (size_t i = 0; i < app->editor_moves.n && !em; i++) {
        const EdMove *m = &app->editor_moves.v[i];
        if (m->assist && m->assist->slot && !strcmp(m->assist->slot, slot)) em = m;
    }
    if (app->src_stage) {
        FdAssists infos = {0};
        src_stage_assists(app->src_stage, &infos);
        for (size_t i = 0; i < infos.n; i++)
            if (!strcmp(infos.v[i].slot, slot)) {
                char *macro = util_xstrdup(infos.v[i].macro ? infos.v[i].macro : "");
                bool has_level = infos.v[i].has_level;
                int64_t level = infos.v[i].level;
                frame_data_assists_free(&infos);
                app_jump_to_macro(app, macro, has_level, level);
                free(macro);
                return;
            }
        frame_data_assists_free(&infos);
    }
    if (em) app_pick_editor_move(app, em);
}

void app_jump_to_macro(App *app, const char *macro, bool has_level, int64_t level)
{
    if (!app->char_catalog) return;
    McDefs *defs = move_catalog_src_parse_defs(app->repo_root, app->char_id);
    SmapVal v;
    bool has_sp = smap_get(&defs->values, macro, &v);
    const McMove *mv = move_catalog_catalog_move_for_sp(app->char_catalog, has_sp, has_sp ? v.i : 0);
    move_catalog_src_defs_free(defs);
    if (!mv) {
        StrBuf st;
        sb_init(&st);
        sb_printf(&st, "%s: no move of that name in the catalog.", macro);
        app_set_status(app, st.s);
        sb_free(&st);
        return;
    }
    const char *vkey = editor_data_assist_version(mv, has_level, level);
    const EdMove *first = NULL, *em = NULL;
    for (size_t i = 0; i < app->editor_moves.n && !em; i++) {
        const EdMove *m = &app->editor_moves.v[i];
        if (strcmp(m->catalog_key, mv->key) || !strcmp(m->category, "Assists")) continue;
        if (!first) first = m;
        if (!strcmp(m->vkey, vkey)) em = m;
    }
    if (!em) em = first;
    if (em) {
        app_pick_editor_move(app, em);
        app_refresh_move_dropdown(app);
        return;
    }
    McStatePtrs states = move_catalog_move_states_for(mv, vkey, editor_data_move_air(mv, NULL, NULL), false);
    const McStatePtrs *use = states.n ? &states : &mv->states; /* no page row: its command's stance */
    if (use->n) {
        const McState *prim = app_pick_primary_mc_state(app, use);
        if (prim) app_jump_to_state(app, prim->group, prim->anim, tkc_var_get_bool(app->tk, app->var_sync_action_hit));
    } else {
        StrBuf st;
        sb_init(&st);
        sb_printf(&st, "%s: no animation state of its own.", macro);
        app_set_status(app, st.s);
        sb_free(&st);
    }
    VEC_FREE(&states);
}

void app_assists_free(App *app)
{
    if (!app) return;
    cancel_src_after(app);
    release_rows(app, false); /* no Tk call: the variables go with the interpreter */
    if (app->assists_init) {
        smap_free(&app->assist_thc);
        app->assists_init = false;
    }
    VEC_FREE(&app->assist_ctxs);
    app->assist_box = NULL;
    app->timer_box = NULL;
}
