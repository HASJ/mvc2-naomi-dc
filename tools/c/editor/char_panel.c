/* char_panel: the Character workspace (tools/move_editor/char_panel.py, app.py:1884-1899), a character's movement and
 * body properties as fields. An edit is staged as SrcOp("prop", id, value) through app_stage_op. The panel is built
 * once for a loaded character; a refresh only puts the values back into the same widgets, so a field keeps the focus
 * while it applies.
 *
 * Where it differs from app.py and char_panel.py, and why:
 * - app_char_field_op is the two commit methods up to their _stage_op call, apart so that a test can see the op built;
 * - when the staged source cannot be read, the panel stays and util_die reports "SrcPatchError: ..." (in a callback
 *   that reaches Tk's error handler, as the Python's exception does);
 * - app_parse_int refuses a whole number outside int64, so the "= ..." text beside such a value is empty;
 * - an integer field takes ASCII digits only, the Python's int() also takes other Unicode decimal digits;
 * - the "is not a usable number" text strips ASCII white space only (str.strip() also strips other Unicode spaces);
 * - the traces, variables and C data of the fields go when the panel is cleared or destroyed (Python's are collected);
 * - the workspace's ScrollableFrame leaves app->scrollers when it is destroyed, so a theme change cannot reach it. */
#include "app.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "char_props.h"
#include "pyfloat.h"
#include "src_stage.h"

typedef struct {
    const char *id, *name;
} Named;

static const Named dirs[3] = {{"neutral", "Neutral"}, {"fwd", "Forward"}, {"back", "Back"}};
static const Named jump_cols[4] = {
    {"rise", "Rise speed"}, {"grav", "Gravity"}, {"dx", "Sideways speed"}, {"ddx", "Sideways accel."}};
static const Named jump_kinds[3] = {{"jump", "Jump"}, {"sjump", "Super jump"}, {"airjump", "Air jump"}};

typedef struct {
    const char *name, *a, *b;
} Pair;

static const Pair limits[4] = {
    {"Jump", "jlim_min", "jlim_max"},
    {"Jump, sped up", "jlim_up_min", "jlim_up_max"},
    {"Super jump", "sjlim_min", "sjlim_max"},
    {"Super jump, sped up", "sjlim_up_min", "sjlim_up_max"},
};
static const Pair walk[3] = {
    {"Walk", "walk_fwd", "walk_back"},
    {"Walk, sped up", "walk_up_fwd", "walk_up_back"},
    {"Walk, heavy armour", "walk_armor_fwd", "walk_armor_back"},
};
static const char *const body[9] = {"weight",    "size_top", "size_bottom", "size_front", "size_back", "gauge",
                                    "def_rate",  "armor_time", "armor_max"};

/* COLS_2_FROM and COLS_3_FROM: below the first one column, below the second two, else three */
enum { COLS_2_FROM = 1100, COLS_3_FROM = 2000 };

int app_char_columns(int width)
{
    return width >= COLS_3_FROM ? 3 : width >= COLS_2_FROM ? 2 : 1;
}

/* char_props._FAMILY_TEXT.get(family, "") */
static const char *family_text(const char *family)
{
    static const Named texts[6] = {
        {"default", "the hop back that most characters air dash with (fly_start in pl_fly.c)"},
        {"rogue", "Rogue's hop back (fly_start2 in pl_fly.c, the default hop with a short lock-out)"},
        {"doom", "the flight dash of Doom, War Machine and Iron Man (fly_start3 in pl_fly.c)"},
        {"storm", "the flight dash of Storm, Magneto and Dhalsim (fly_start4 in pl_fly.c)"},
        {"blackheart", "Blackheart's jump to the side (fly_start5 in pl_fly.c)"},
        {"own", "a routine of the character's own (TBL_AIR_DASH): this row is not read"},
    };
    for (size_t i = 0; i < 6; i++)
        if (!strcmp(family, texts[i].id)) return texts[i].name;
    return "";
}

/* by[ident]: a missing property is the Python's KeyError */
static const CharProp *by(const CharProps *cp, const char *ident)
{
    const CharProp *p = char_props_get(cp, ident);
    if (!p) util_die("KeyError: '%s'", ident);
    return p;
}

/* by[f"..."] */
static const CharProp *byf(const CharProps *cp, const char *fmt, ...) UTIL_PRINTF(2, 3);
static const CharProp *byf(const CharProps *cp, const char *fmt, ...)
{
    char ident[64];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(ident, sizeof ident, fmt, ap);
    va_end(ap);
    return by(cp, ident);
}

/* ---- tooltips ---- */

/* prop_tip, malloc'ed */
static char *prop_tip(const CharProp *p)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb, "%s\n\nUnit: %s", p->description, p->unit);
    if (p->has_scale && p->dots_unit && *p->dots_unit) {
        char *scale = pyfloat_format(p->scale, "g");
        sb_printf(&sb, " (= value x %s %s)", scale, p->dots_unit);
        free(scale);
    }
    sb_printf(&sb, ". Range %lld to %lld (%s).\nTable: %s%s in %s.", (long long)p->lo, (long long)p->hi, p->ctype,
              p->table, p->subscripts, p->file);
    if (!p->used && p->note && *p->note) sb_printf(&sb, "\nNot read: %s", p->note);
    sb_puts(&sb, "\nRead by: ");
    if (p->read_at.n) {
        char *sites = strlist_join(&p->read_at, ", ");
        sb_puts(&sb, sites);
        free(sites);
    } else {
        sb_puts(&sb, p->file);
    }
    sb_puts(&sb, "\nEnter applies, Esc puts the old value back, Shift+Up / Shift+Down change it by 10. "
                 "Save writes src/ (backup first), then Rebuild EXE.");
    return sb_take(&sb);
}

/* const_tip, malloc'ed */
static char *const_tip(const CharConstant *c)
{
    StrBuf sb;
    sb_init(&sb);
    sb_printf(&sb,
              "%s\n\nUnit: %s. The sign (the direction the character faces) stays as it is.\nWritten in %s: %s\n"
              "Read by: %s:%lld (%s)",
              c->description, c->unit, c->function, c->expr, c->file, (long long)c->line, c->function);
    if (c->shared) sb_puts(&sb, "\nShared: this number changes more than this character.");
    sb_puts(&sb, "\nEnter applies, Esc puts the old value back, Shift+Up / Shift+Down change it by 1. "
                 "Save writes src/ (backup first), then Rebuild EXE.");
    return sb_take(&sb);
}

/* ---- widgets ---- */

/* attach_tooltip(widget, FIELD_TOOLTIPS[key]) */
static void field_tip(App *app, const char *widget, const char *key)
{
    const char *text = tooltip_field(key);
    if (!text) util_die("KeyError: '%s'", key);
    tooltip_attach(app->tips, widget, text);
}

static void grid_at(Tkc *tk, const char *widget, int row, int col, int span)
{
    char r[16], c[16], s[16];
    snprintf(r, sizeof r, "%d", row);
    snprintf(c, sizeof c, "%d", col);
    snprintf(s, sizeof s, "%d", span);
    TKC(tk, "grid", widget, "-row", r, "-column", c, "-columnspan", s);
}

/* _char_label: style may be NULL; the caller attaches the tooltip */
static const char *char_label(App *app, const char *parent, const char *text, int row, int col, const char *style,
                              int span)
{
    Tkc *tk = app->tk;
    const char *label = TKW(tk, "ttk::label", parent, "label", "-text", text);
    if (style) TKC(tk, label, "configure", "-style", style);
    grid_at(tk, label, row, col, span);
    TKC(tk, "grid", "configure", label, "-sticky", "w", "-padx", "3");
    return label;
}

/* a label with a tooltip of its own */
static const char *tipped(App *app, const char *parent, const char *text, const char *tip, int row, int col,
                          const char *style, int span)
{
    const char *label = char_label(app, parent, text, row, col, style, span);
    tooltip_attach(app->tips, label, tip);
    return label;
}

/* a label whose tooltip is prop_tip(p) */
static void prop_label(App *app, const char *parent, const char *text, const CharProp *p, int row, int col,
                       const char *style, int span)
{
    char *tip = prop_tip(p);
    tipped(app, parent, text, tip, row, col, style, span);
    free(tip);
}

/* a muted label whose tooltip is FIELD_TOOLTIPS[key] */
static const char *muted(App *app, const char *parent, const char *text, const char *key, int row, int col, int span)
{
    const char *label = char_label(app, parent, text, row, col, "Muted.TLabel", span);
    field_tip(app, label, key);
    return label;
}

/* ---- values and live readouts ---- */

static AppCharField *field_by_id(const App *app, const char *ident)
{
    SmapVal v;
    return app->char_panel_init && smap_get(&app->char_fields, ident, &v) ? v.p : NULL;
}

/* _char_equiv */
static void char_equiv(App *app, const AppCharField *f)
{
    const CharProp *p = f->prop;
    if (!f->equiv || !p) return;
    int64_t v = 0;
    if (!app_parse_int(tkc_var_get(app->tk, f->var), &v)) {
        TKC(app->tk, f->equiv, "configure", "-text", "");
    } else if (p->has_scale) {
        char *dots = pyfloat_format((double)v * p->scale, "g");
        StrBuf sb;
        sb_init(&sb);
        sb_printf(&sb, "= %s %s", dots, p->dots_unit);
        TKC(app->tk, f->equiv, "configure", "-text", sb.s);
        sb_free(&sb);
        free(dots);
    } else {
        TKC(app->tk, f->equiv, "configure", "-text", p->unit);
    }
}

/* _char_mark: a widget that is gone is nothing */
static void char_mark(App *app, const AppCharField *f, bool bad)
{
    TKC_TRY(app->tk, f->widget, "state", bad ? "invalid" : "!invalid");
}

/* _char_value: the property field's whole number when it is in range */
static bool char_value(App *app, const char *ident, int64_t *out)
{
    const AppCharField *f = field_by_id(app, ident);
    if (!f || !f->prop) return false;
    int64_t v = 0;
    if (!app_parse_int(tkc_var_get(app->tk, f->var), &v) || v < f->prop->lo || v > f->prop->hi) return false;
    *out = v;
    return true;
}

/* _char_update_jumps: from what the fields show now, as typed, before Enter */
static void char_update_jumps(App *app)
{
    if (!app->char_panel_init) return;
    size_t it = 0;
    const char *key;
    SmapVal var;
    while (smap_next(&app->char_jump_text, &it, &key, &var)) {
        const char *colon = strchr(key, ':');
        char prefix[16], ident[64];
        snprintf(prefix, sizeof prefix, "%.*s", (int)(colon - key), key);
        const char *d = colon + 1;
        int64_t rise = 0, grav = 0, fall = 0;
        bool sjump = !strcmp(prefix, "sjump");
        snprintf(ident, sizeof ident, "%s_%s_rise", prefix, d);
        bool have = char_value(app, ident, &rise);
        snprintf(ident, sizeof ident, "%s_%s_grav", prefix, d);
        have = char_value(app, ident, &grav) && have;
        if (sjump) have = char_value(app, "sjfall", &fall) && have;
        StrBuf sb;
        sb_init(&sb);
        if (!have) {
            sb_puts(&sb, "-");
        } else if (rise <= 0) {
            sb_puts(&sb, "no rise");
        } else if (grav >= 0) {
            sb_puts(&sb, "never comes down (gravity is not negative)");
        } else {
            double peak = 0.0;
            int64_t frame = 0, air = 0;
            char_props_simulate_jump(rise, grav, sjump, fall, true, 2000, &peak, &frame, &air);
            char *units = pyfloat_format(peak, ".1f");
            char *dots = pyfloat_format(peak / CHAR_PROPS_DOT_Y, ".1f");
            sb_printf(&sb, "peak %s (%s dots)", units, dots);
            if (air >= 2000)
                sb_puts(&sb, "; does not land");
            else
                sb_printf(&sb, " at frame %lld; %lld frames in the air%s", (long long)frame, (long long)air,
                          !strcmp(prefix, "airjump") ? "; from the height it starts at" : "");
            free(units);
            free(dots);
        }
        tkc_var_set(app->tk, var.p, sb.s);
        sb_free(&sb);
    }
}

/* _JUMP_LIVE: the rise and gravity of every jump row, and the super jump's gravity after the top */
static bool jump_live(const char *ident)
{
    if (!strcmp(ident, "sjfall")) return true;
    for (size_t k = 0; k < 3; k++)
        for (size_t d = 0; d < 3; d++)
            for (size_t c = 0; c < 2; c++) {
                char live[64];
                snprintf(live, sizeof live, "%s_%s_%s", jump_kinds[k].id, dirs[d].id, jump_cols[c].id);
                if (!strcmp(ident, live)) return true;
            }
    return false;
}

/* _char_typed: the trace of a property field's variable */
static void on_char_typed(void *ctx)
{
    AppCharField *f = ctx;
    App *app = f->app;
    if (app->char_refreshing) return;
    bool live = jump_live(f->ident);
    char_equiv(app, f);
    if (live) char_update_jumps(app);
}

/* ---- applying ---- */

/* _char_commit and _char_commit_const up to _stage_op. True: *op is to be staged, with op->key = ident. */
bool app_char_field_op(App *app, const char *ident, SrcOp *op)
{
    const AppCharField *f = field_by_id(app, ident);
    if (!f || !app->char_cp) return false;
    if (!f->cnst) { /* _char_commit */
        int64_t v = 0;
        if (!char_value(app, ident, &v)) {
            app_refresh_character_panel(app, false);
            return false;
        }
        const CharProp *cur = char_props_get(app->char_cp, ident);
        if (!cur || v == cur->value) return false;
        *op = SRC_OP("prop", ident);
        op->has_value = true;
        op->value = CHAR_PROPS_INT(v);
        return true;
    }
    const CharConstant *c = f->cnst;
    bool frames = !strcmp(c->kind, "frames") || !strcmp(c->kind, "coil_drain");
    const char *text = tkc_var_get(app->tk, f->var);
    int64_t whole = 0;
    double v = 0.0;
    bool usable = frames ? app_parse_int(text, &whole) : app_parse_float(text, &v);
    if (!usable) {
        char *shown = util_py_strip(text);
        StrBuf sb;
        sb_init(&sb);
        sb_printf(&sb, "%s: '%s' is not a usable number.", c->name, shown);
        free(shown);
        char_mark(app, f, true);
        app_set_status(app, sb.s);
        sb_free(&sb);
        return false;
    }
    if (frames) v = (double)whole;
    if (fabs(v - c->value) < 1e-9) return false;
    *op = SRC_OP("prop", ident);
    op->has_value = true;
    if (frames) op->value = CHAR_PROPS_INT(whole);
    else op->value = CHAR_PROPS_FLOAT(v);
    return true;
}

/* A field applies. Staging refreshes the panel, which may rebuild it and free f, so the op names a copy of the ident
 * and nothing of f is used after app_char_field_op starts. */
static void on_char_commit(void *ctx)
{
    AppCharField *f = ctx;
    App *app = f->app;
    char *ident = util_xstrdup(f->ident);
    SrcOp op;
    if (app_char_field_op(app, ident, &op)) app_stage_op(app, &op);
    free(ident);
}

/* ---- building ---- */

static AppCharField *new_field(App *app, const char *ident, const char *var, const char *widget)
{
    AppCharField *f = util_xcalloc(1, sizeof *f);
    f->app = app;
    f->ident = util_xstrdup(ident);
    f->var = var;
    f->widget = widget;
    smap_set(&app->char_fields, ident, smap_val_p(f));
    return f;
}

/* _char_spin; equiv_span > 0 adds the "= ..." label right of the field, that many columns wide */
static void char_spin(App *app, const char *parent, const CharProp *p, int row, int col, int equiv_span)
{
    Tkc *tk = app->tk;
    char name[80];
    snprintf(name, sizeof name, "cp_prop_%s", p->id);
    const char *var = tkc_var(tk, name);
    tkc_var_set_int(tk, var, p->value);
    char lo[24], hi[24];
    snprintf(lo, sizeof lo, "%lld", (long long)p->lo);
    snprintf(hi, sizeof hi, "%lld", (long long)p->hi);
    const char *spin = TKW(tk, "ttk::spinbox", parent, "spin", "-from", lo, "-to", hi, "-width", "7",
                           "-textvariable", var);
    grid_at(tk, spin, row, col, 1);
    TKC(tk, "grid", "configure", spin, "-padx", "2", "-pady", "1", "-sticky", "w");
    AppCharField *f = new_field(app, p->id, var, spin);
    f->prop = p;
    f->field = app_wire(app, spin, var, on_char_commit, f, true, p->lo, p->hi, p->name, false, true);
    char *tip = prop_tip(p);
    tooltip_attach(app->tips, spin, tip);
    if (equiv_span > 0) f->equiv = tipped(app, parent, "", tip, row, col + 1, "Muted.TLabel", equiv_span);
    free(tip);
    tkc_var_trace(tk, var, on_char_typed, f);
    char_equiv(app, f);
}

/* _char_const_field */
static void char_const_field(App *app, const char *parent, const CharConstant *c, size_t index, int row, int col)
{
    Tkc *tk = app->tk;
    char name[40];
    snprintf(name, sizeof name, "cp_const_%zu", index); /* its place in the list: an id is no variable name */
    const char *var = tkc_var(tk, name);
    char *value = pyfloat_format(c->value, "g");
    tkc_var_set(tk, var, value);
    free(value);
    bool drain = !strcmp(c->kind, "coil_drain");
    bool whole = drain || !strcmp(c->kind, "frames");
    int max = drain ? char_props_coil_drain_max(c->id) : whole ? 32767 : 999;
    char upper[24];
    snprintf(upper, sizeof upper, "%d", max);
    const char *spin = TKW(tk, "ttk::spinbox", parent, "spin", "-from", whole && !drain ? "1" : "0", "-to",
                           upper, "-increment", whole ? "1" : "0.1", "-width", "9",
                           "-textvariable", var);
    grid_at(tk, spin, row, col, 1);
    TKC(tk, "grid", "configure", spin, "-padx", "2", "-pady", "1", "-sticky", "w");
    AppCharField *f = new_field(app, c->id, var, spin);
    f->cnst = c;
    f->field = app_wire(app, spin, var, on_char_commit, f, true, whole && !drain ? 1 : 0, max, c->name,
                        !whole, true);
    char *tip = const_tip(c);
    tooltip_attach(app->tips, spin, tip);
    free(tip);
}

/* _char_group: made in reading order (Tab follows it), placed by app_char_layout; wide spans the bottom */
static const char *char_group(App *app, const char *title, bool wide)
{
    const char *group = TKW(app->tk, "ttk::labelframe", app->char_grid, "group", "-text", title, "-padding", "5");
    if (wide) app->char_wide = group;
    else strlist_push(&app->char_groups, group);
    return group;
}

static bool on_summary_configure(void *ctx, const TkcEvent *ev)
{
    App *app = ctx;
    char wrap[16];
    snprintf(wrap, sizeof wrap, "%d", ev->width - 4 > 120 ? ev->width - 4 : 120);
    TKC(app->tk, ev->widget, "configure", "-wraplength", wrap);
    return false;
}

/* _jump_matrix */
static void jump_matrix(App *app, const char *group, const CharProps *cp, const char *prefix, int row0)
{
    Tkc *tk = app->tk;
    TKC(tk, "grid", "columnconfigure", group, "4", "-weight", "1"); /* the summaries take what the numbers leave */
    for (int k = 0; k < 4; k++)
        tipped(app, group, jump_cols[k].name, byf(cp, "%s_neutral_%s", prefix, jump_cols[k].id)->description, row0,
               1 + k, "Muted.TLabel", 1);
    for (int i = 0; i < 3; i++) {
        int row = row0 + 1 + i;
        prop_label(app, group, dirs[i].name, byf(cp, "%s_%s_rise", prefix, dirs[i].id), row, 0, NULL, 1);
        for (int k = 0; k < 4; k++)
            char_spin(app, group, byf(cp, "%s_%s_%s", prefix, dirs[i].id, jump_cols[k].id), row, 1 + k, 0);
    }
    /* the peak and time in the air of each row, a line each under the numbers (a column beside them is clipped) */
    muted(app, group, "Peak and time in the air", "char_jump_summary", row0 + 4, 0, 5);
    for (int i = 0; i < 3; i++) {
        int row = row0 + 5 + i;
        muted(app, group, dirs[i].name, "char_jump_summary", row, 0, 1);
        char name[40];
        snprintf(name, sizeof name, "cp_jump_%s_%s", prefix, dirs[i].id);
        const char *var = tkc_var(tk, name);
        const char *label = TKW(tk, "ttk::label", group, "summary", "-textvariable", var, "-wraplength", "300",
                                "-justify", "left");
        grid_at(tk, label, row, 1, 4);
        TKC(tk, "grid", "configure", label, "-padx", "3", "-sticky", "ew");
        tkc_bind(tk, label, "<Configure>", false, on_summary_configure, app);
        field_tip(app, label, "char_jump_summary");
        char key[32];
        snprintf(key, sizeof key, "%s:%s", prefix, dirs[i].id);
        smap_set(&app->char_jump_text, key, smap_val_p((void *)var));
    }
    muted(app, group, "Speeds in 1/256 dot per frame; gravity is added to the rise speed every frame.", "char_hint",
          row0 + 8, 0, 5);
}

/* _const_rows */
static int const_rows(App *app, const char *group, const CharProps *cp, const char *name, int row)
{
    for (size_t i = 0; i < cp->constants.n; i++) {
        const CharConstant *c = &cp->constants.v[i];
        if (strcmp(c->group, name)) continue;
        char *tip = const_tip(c);
        tipped(app, group, c->name, tip, row, 0, NULL, 1);
        char_const_field(app, group, c, i, row, 1);
        tipped(app, group, c->unit, tip, row, 2, "Muted.TLabel", 1);
        StrBuf where;
        sb_init(&where);
        sb_printf(&where, "%s:%lld%s", c->file, (long long)c->line, c->shared ? "  (shared)" : "");
        tipped(app, group, where.s, tip, row, 3, "Muted.TLabel", 1);
        sb_free(&where);
        free(tip);
        row++;
    }
    for (size_t i = 0; i < cp->readonly.n; i++) {
        const CharReadOnly *ro = &cp->readonly.v[i];
        if (strcmp(ro->group, name)) continue;
        StrBuf tip, where;
        sb_init(&tip);
        sb_init(&where);
        sb_printf(&tip, "%s\n\nRead by: %s:%lld (%s). Not editable here: %s", ro->why, ro->file, (long long)ro->line,
                  ro->function, ro->expr);
        sb_printf(&where, "%s:%lld  (read-only)", ro->file, (long long)ro->line);
        tipped(app, group, ro->name, tip.s, row, 0, NULL, 1);
        tipped(app, group, ro->expr, tip.s, row, 1, "Muted.TLabel", 2);
        tipped(app, group, where.s, tip.s, row, 3, "Muted.TLabel", 1);
        sb_free(&tip);
        sb_free(&where);
        row++;
    }
    return row;
}

static void build_walk(App *app, const CharProps *cp)
{
    const char *f = char_group(app, "Walk", false);
    tipped(app, f, "Forward", by(cp, "walk_fwd")->description, 0, 1, "Muted.TLabel", 1);
    tipped(app, f, "Back", by(cp, "walk_back")->description, 0, 2, "Muted.TLabel", 1);
    for (int i = 0; i < 3; i++) {
        prop_label(app, f, walk[i].name, by(cp, walk[i].a), 1 + i, 0, NULL, 1);
        char_spin(app, f, by(cp, walk[i].a), 1 + i, 1, 0);
        char_spin(app, f, by(cp, walk[i].b), 1 + i, 2, 0);
    }
    prop_label(app, f, "Ground brake", by(cp, "brake"), 4, 0, NULL, 1);
    char_spin(app, f, by(cp, "brake"), 4, 1, 1);
    muted(app, f, "Walk speeds in 1/256 dot per frame (negative is backward). Hover a field for the dots.", "char_hint",
          5, 0, 4);
}

static void build_jumps(App *app, const CharProps *cp)
{
    for (int k = 0; k < 3; k++) {
        const char *prefix = jump_kinds[k].id;
        const char *f = char_group(app, jump_kinds[k].name, false);
        int row0 = 0;
        if (!strcmp(prefix, "airjump")) {
            prop_label(app, f, "Air jumps allowed", by(cp, "airjump_n"), 0, 0, NULL, 1);
            char_spin(app, f, by(cp, "airjump_n"), 0, 1, 4);
            row0 = 1;
        }
        jump_matrix(app, f, cp, prefix, row0);
        if (strcmp(prefix, "sjump")) continue;
        int r = row0 + 9;
        prop_label(app, f, "Gravity after the top", by(cp, "sjfall"), r, 0, NULL, 1);
        char_spin(app, f, by(cp, "sjfall"), r, 1, 4);
        for (int i = 0; i < 3; i++) {
            char title[24];
            snprintf(title, sizeof title, "%s jump", dirs[i].name);
            muted(app, f, title, "char_hint", r + 1, 1 + i, 1);
        }
        prop_label(app, f, "Hold forward", by(cp, "sjctrl_neutral_fwd"), r + 2, 0, NULL, 1);
        prop_label(app, f, "Hold back", by(cp, "sjctrl_neutral_back"), r + 3, 0, NULL, 1);
        for (int i = 0; i < 3; i++) {
            char_spin(app, f, byf(cp, "sjctrl_%s_fwd", dirs[i].id), r + 2, 1 + i, 0);
            char_spin(app, f, byf(cp, "sjctrl_%s_back", dirs[i].id), r + 3, 1 + i, 0);
        }
    }
}

/* Super Hop: a super jump with down held for 5 frames */
static void build_super_hop(App *app, const CharProps *cp)
{
    const char *f = char_group(app, "Super Hop", false);
    prop_label(app, f, "Lowest stop height", by(cp, "hop_min"), 0, 0, NULL, 1);
    char_spin(app, f, by(cp, "hop_min"), 0, 1, 3);
    prop_label(app, f, "Frames to stop the rise", by(cp, "hop_stop"), 1, 0, NULL, 1);
    char_spin(app, f, by(cp, "hop_stop"), 1, 1, 3);
    for (int i = 0; i < 3; i++) {
        char title[24];
        snprintf(title, sizeof title, "%s jump", dirs[i].name);
        muted(app, f, title, "char_hint", 2, 1 + i, 1);
    }
    static const Named sticks[2] = {{"fwd", "Hold forward"}, {"back", "Hold back"}};
    for (int s = 0; s < 2; s++) {
        prop_label(app, f, sticks[s].name, byf(cp, "hopctrl_neutral_%s", sticks[s].id), 3 + s, 0, NULL, 1);
        for (int i = 0; i < 3; i++)
            char_spin(app, f, byf(cp, "hopctrl_%s_%s", dirs[i].id, sticks[s].id), 3 + s, 1 + i, 0);
    }
    muted(app, f, "Sideways speed limits", "char_hint", 5, 0, 1);
    prop_label(app, f, "Toward", by(cp, "hoplim_min"), 5, 1, "Muted.TLabel", 1);
    prop_label(app, f, "Away", by(cp, "hoplim_max"), 5, 2, "Muted.TLabel", 1);
    static const Named speeds[2] = {{"hoplim", "Normal"}, {"hoplim_up", "Sped up"}};
    for (int s = 0; s < 2; s++) {
        prop_label(app, f, speeds[s].name, byf(cp, "%s_min", speeds[s].id), 6 + s, 0, NULL, 1);
        char_spin(app, f, byf(cp, "%s_min", speeds[s].id), 6 + s, 1, 0);
        char_spin(app, f, byf(cp, "%s_max", speeds[s].id), 6 + s, 2, 0);
    }
    const char *note = muted(app, f, "Steering is added each frame; limits are speeds. Hover a field for units and "
                                     "details.", "char_hint", 8, 0, 4);
    TKC(app->tk, note, "configure", "-wraplength", "400");
}

static void build_air_limits(App *app, const CharProps *cp)
{
    const char *f = char_group(app, "Air limits", false);
    tipped(app, f, "Toward", by(cp, "jlim_min")->description, 0, 1, "Muted.TLabel", 1);
    tipped(app, f, "Away", by(cp, "jlim_max")->description, 0, 2, "Muted.TLabel", 1);
    for (int i = 0; i < 4; i++) {
        prop_label(app, f, limits[i].name, by(cp, limits[i].a), 1 + i, 0, NULL, 1);
        char_spin(app, f, by(cp, limits[i].a), 1 + i, 1, 0);
        char_spin(app, f, by(cp, limits[i].b), 1 + i, 2, 0);
    }
    muted(app, f, "Sideways speed held between the two numbers, 1/256 dot per frame.", "char_hint", 5, 0, 4);
}

static void build_air_dash(App *app, const CharProps *cp)
{
    const char *f = char_group(app, "Air dash", false);
    int r = 0;
    prop_label(app, f, "Lowest start height", by(cp, "dash_y"), r, 0, NULL, 1);
    char_spin(app, f, by(cp, "dash_y"), r, 1, 1);
    r++;
    StrBuf family;
    sb_init(&family);
    sb_printf(&family, "Family: %s. %s", cp->air_dash_family, family_text(cp->air_dash_family));
    muted(app, f, family.s, "char_family", r, 0, 4);
    sb_free(&family);
    r++;
    bool own = !strcmp(cp->air_dash_family, "own");
    for (int k = 0; k < 5; k++) {
        const CharProp *p = byf(cp, "airdash_%d", k);
        if (own) continue;
        prop_label(app, f, p->name, p, r, 0, NULL, 1);
        if (p->used) {
            char_spin(app, f, p, r, 1, 1);
        } else {
            StrBuf unread;
            sb_init(&unread);
            sb_printf(&unread, "%lld  (not read: %s)", (long long)p->value, p->note);
            prop_label(app, f, unread.s, p, r, 1, "Muted.TLabel", 3);
            sb_free(&unread);
        }
        r++;
    }
    if (own) {
        tipped(app, f, "This character runs its own air dash routine, so the shared table is not read.",
               family_text("own"), r, 0, "Muted.TLabel", 4);
        r++;
    }
    const_rows(app, f, cp, "Air dash", r);
}

static bool in_dash_or_flight(const char *group)
{
    return !strcmp(group, "Dash") || !strcmp(group, "Flight");
}

static void build_dash_flight(App *app, const CharProps *cp)
{
    const char *f = char_group(app, "Dash & flight", false);
    int r = const_rows(app, f, cp, "Dash", 0);
    r = const_rows(app, f, cp, "Flight", r);
    bool any = false;
    for (size_t i = 0; i < cp->constants.n; i++) any = any || in_dash_or_flight(cp->constants.v[i].group);
    for (size_t i = 0; i < cp->readonly.n; i++) any = any || in_dash_or_flight(cp->readonly.v[i].group);
    if (!any) muted(app, f, "Nothing found in this character's dash code.", "char_hint", r, 0, 1);
}

/* _build_character_panel */
static void build_panel(App *app, const CharProps *cp)
{
    Tkc *tk = app->tk;
    app->char_hint = TKW(tk, "ttk::label", app->char_box, "hint", "-text",
                         "Edits are staged like the timers: Save writes them to src/ (with a backup), "
                         "then Rebuild EXE. Undo / Redo cover them.",
                         "-style", "Muted.TLabel", "-wraplength", "900", "-justify", "left");
    TKC(tk, "pack", app->char_hint, "-anchor", "w", "-padx", "6", "-pady", "2 4");
    field_tip(app, app->char_hint, "char_hint");
    app->char_grid = tkc_widget(tk, "ttk::frame", app->char_box, "grid", NULL);
    TKC(tk, "pack", app->char_grid, "-fill", "x");
    app->char_wide = NULL;
    app->char_cols = 0;

    build_walk(app, cp);
    build_jumps(app, cp);
    build_super_hop(app, cp);
    build_air_limits(app, cp);
    build_air_dash(app, cp);
    build_dash_flight(app, cp);
    if (cp->char_id == 0x30) {
        const char *coil = char_group(app, "Carbonadium Coil", false);
        int r = const_rows(app, coil, cp, "Carbonadium Coil", 0);
        muted(app, coil, "Ground and air hold: amounts per drain event, not per frame. The assist auto-throws. "
              "144 units = a health bar or one meter level. Meter max 72 keeps doubled gauge safe.", "char_hint", r, 0, 4);
    }

    const char *f = char_group(app, "Body", false);
    for (int r = 0; r < 9; r++) {
        const CharProp *p = by(cp, body[r]);
        prop_label(app, f, p->name, p, r, 0, NULL, 1);
        char_spin(app, f, p, r, 1, 1);
    }

    f = char_group(app, "Shared by every character (read-only)", true);
    static const char note[] =
        "Speed-up multipliers: a sped-up character's jump rises x1.25, falls x1.5 and moves sideways x1.1 "
        "(jump_spd_from, src/pl_sub.c:787-790), and walks x1.25 (pl_walk_spd_set, src/pl_sub.c:825). "
        "They are the same for every character, so they are not editable here.";
    app->char_note = muted(app, f, note, "char_shared_note", 0, 0, 1);
    TKC(tk, app->char_note, "configure", "-wraplength", "900", "-justify", "left");
    app_char_layout(app, true, 0);
}

/* ---- clearing and refreshing ---- */

static void forget_handles(App *app)
{
    app->char_hint = app->char_grid = app->char_note = app->char_wide = NULL;
    app->char_cols = 0;
    strlist_free(&app->char_groups);
    strlist_free(&app->char_sig);
}

static void untrace_fields(App *app)
{
    size_t it = 0;
    const char *key;
    SmapVal v;
    while (smap_next(&app->char_fields, &it, &key, &v)) {
        AppCharField *f = v.p;
        if (f->prop) tkc_var_untrace(app->tk, f->var, on_char_typed, f);
    }
}

/* Frees the fields and empties the two maps; drop_vars also unsets their Tk variables. */
static void release_fields(App *app, bool drop_vars)
{
    size_t it = 0;
    const char *key;
    SmapVal v;
    while (smap_next(&app->char_fields, &it, &key, &v)) {
        AppCharField *f = v.p;
        if (drop_vars) tkc_var_drop(app->tk, f->var);
        free(f->ident);
        free(f);
    }
    it = 0;
    while (drop_vars && smap_next(&app->char_jump_text, &it, &key, &v)) tkc_var_drop(app->tk, v.p);
    smap_free(&app->char_fields);
    smap_free(&app->char_jump_text);
    smap_init(&app->char_fields);
    smap_init(&app->char_jump_text);
}

/* _clear_character_panel. The typed traces go first, then the widgets (each field's own hook runs while its variable
 * still exists), then the variables. */
static void clear_panel(App *app)
{
    Tkc *tk = app->tk;
    untrace_fields(app);
    TKC(tk, "winfo", "children", app->char_box);
    StrList children = tkc_result_list(tk);
    for (size_t i = 0; i < children.n; i++) tkc_destroy(tk, children.v[i]);
    strlist_free(&children);
    release_fields(app, true);
    forget_handles(app);
}

static void free_snapshot(CharProps **cp)
{
    if (!*cp) return;
    char_props_free(*cp);
    free(*cp);
    *cp = NULL;
}

/* tuple(prop ids) + tuple(constant ids) + tuple(f"{file}:{line}:{name}" of the read-only rows) */
static StrList signature(const CharProps *cp)
{
    StrList sig = {0};
    for (size_t i = 0; i < cp->props.n; i++) strlist_push(&sig, cp->props.v[i].id);
    for (size_t i = 0; i < cp->constants.n; i++) strlist_push(&sig, cp->constants.v[i].id);
    for (size_t i = 0; i < cp->readonly.n; i++) {
        const CharReadOnly *ro = &cp->readonly.v[i];
        StrBuf sb;
        sb_init(&sb);
        sb_printf(&sb, "%s:%lld:%s", ro->file, (long long)ro->line, ro->name);
        strlist_push(&sig, sb.s);
        sb_free(&sb);
    }
    return sig;
}

static bool same_list(const StrList *a, const StrList *b)
{
    if (a->n != b->n) return false;
    for (size_t i = 0; i < a->n; i++)
        if (strcmp(a->v[i], b->v[i])) return false;
    return true;
}

/* The values of the new snapshot into the fields, which from here point into it */
static void put_values(App *app)
{
    Tkc *tk = app->tk;
    const CharProps *cp = app->char_cp;
    for (size_t i = 0; i < cp->props.n; i++) {
        const CharProp *p = &cp->props.v[i];
        AppCharField *f = field_by_id(app, p->id);
        if (!f) continue;
        f->prop = p;
        tkc_var_set_int(tk, f->var, p->value);
        char_equiv(app, f);
        char_mark(app, f, false);
    }
    for (size_t i = 0; i < cp->constants.n; i++) {
        const CharConstant *c = &cp->constants.v[i];
        AppCharField *f = field_by_id(app, c->id);
        if (!f) continue;
        f->cnst = c;
        char *value = pyfloat_format(c->value, "g");
        tkc_var_set(tk, f->var, value);
        free(value);
    }
}

void app_refresh_character_panel(App *app, bool rebuild)
{
    if (!app->char_box) return;
    if (!app->src_stage || !app->char_data) {
        clear_panel(app);
        free_snapshot(&app->char_cp);
        return;
    }
    CharProps *cp = util_xcalloc(1, sizeof *cp);
    SrcPatchErr err = {0};
    if (!src_stage_properties(app->src_stage, cp, &err)) {
        char msg[512];
        snprintf(msg, sizeof msg, "%s: %s", err.type ? err.type : "SrcPatchError", err.msg ? err.msg : "");
        src_patch_err_free(&err);
        free_snapshot(&cp);
        util_die("%s", msg);
    }
    src_patch_err_free(&err);

    /* the old snapshot stays until no field points into it */
    CharProps *old = app->char_cp;
    app->char_cp = cp;
    StrList sig = signature(cp);
    if (rebuild || !same_list(&sig, &app->char_sig)) {
        clear_panel(app);
        build_panel(app, cp);
        app->char_sig = sig;
    } else {
        strlist_free(&sig);
    }
    app->char_refreshing = true;
    put_values(app);
    app->char_refreshing = false;
    free_snapshot(&old);
    char_update_jumps(app);
}

void app_refresh_src_panels(App *app, bool rebuild)
{
    app_refresh_assist_panel(app);
    app_refresh_character_panel(app, rebuild);
    app_refresh_statusbar(app);
}

/* ---- the workspace ---- */

/* _char_layout: the groups row by row in 1, 2 or 3 columns, then the wide group across the bottom */
void app_char_layout(App *app, bool force, int width_override)
{
    Tkc *tk = app->tk;
    if (!app->char_grid || !app->char_groups.n) return;
    if (!TKC_TRY(tk, "winfo", "exists", app->char_grid) || strcmp(tkc_result(tk), "1")) return;
    int64_t width = width_override;
    if (width <= 0) {
        TKC(tk, "winfo", "width", app->char_box);
        if (!tkc_result_int(tk, &width)) return;
        if (width <= 1) {
            TKC(tk, "winfo", "reqwidth", app->char_box);
            if (!tkc_result_int(tk, &width)) return;
        }
    }
    int cols = app_char_columns((int)width);
    if (cols != app->char_cols || force) {
        for (size_t i = 0; i < app->char_groups.n; i++) TKC(tk, "grid", "forget", app->char_groups.v[i]);
        if (app->char_wide) TKC(tk, "grid", "forget", app->char_wide);
        for (int c = 0; c < 3; c++) {
            char index[8];
            snprintf(index, sizeof index, "%d", c);
            TKC(tk, "grid", "columnconfigure", app->char_grid, index, "-weight", c < cols ? "1" : "0", "-uniform",
                c < cols ? "chargroup" : "");
        }
        int n = (int)app->char_groups.n;
        for (int i = 0; i < n; i++) {
            grid_at(tk, app->char_groups.v[i], i / cols, i % cols, 1);
            TKC(tk, "grid", "configure", app->char_groups.v[i], "-sticky", "nsew", "-padx", "6", "-pady", "3");
        }
        if (app->char_wide) {
            grid_at(tk, app->char_wide, (n + cols - 1) / cols, 0, cols);
            TKC(tk, "grid", "configure", app->char_wide, "-sticky", "ew", "-padx", "6", "-pady", "3");
        }
        app->char_cols = cols;
    }
    int64_t wrap = width - 60 > 300 ? width - 60 : 300;
    char text[24];
    snprintf(text, sizeof text, "%lld", (long long)wrap);
    TKC(tk, app->char_hint, "configure", "-wraplength", text);
    if (app->char_note) {
        snprintf(text, sizeof text, "%lld", (long long)(wrap - 30));
        TKC(tk, app->char_note, "configure", "-wraplength", text);
    }
}

static bool on_char_configure(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    app_char_layout(ctx, false, 0);
    return false;
}

/* Tk destroys the children first, so every field's own hook has run: the traces, variables and C data go here. */
static void on_char_box_destroy(void *ctx)
{
    App *app = ctx;
    app->char_box = NULL;
    untrace_fields(app);
    release_fields(app, true);
    forget_handles(app);
    free_snapshot(&app->char_cp);
}

static void on_scroller_destroy(void *ctx)
{
    App *app = ctx;
    size_t kept = 0;
    for (size_t i = 0; i < app->scrollers.n; i++)
        if (app->scrollers.v[i] != app->char_scroller) app->scrollers.v[kept++] = app->scrollers.v[i];
    app->scrollers.n = kept;
    app->char_scroller = NULL;
}

void app_build_character_workspace(App *app, const char *page)
{
    Tkc *tk = app->tk;
    smap_init(&app->char_fields);
    smap_init(&app->char_jump_text);
    app->char_panel_init = true;
    app->char_refreshing = false;
    ScrollableFrame *sf = scrollable_frame_new(tk, page);
    TKC(tk, "pack", scrollable_frame_path(sf), "-fill", "both", "-expand", "1");
    VEC_PUSH(&app->scrollers, sf);
    app->char_scroller = sf;
    tkc_on_destroy(tk, scrollable_frame_path(sf), on_scroller_destroy, app);
    app->char_box = tkc_widget(tk, "ttk::frame", scrollable_frame_inner(sf), "frame", NULL);
    TKC(tk, "pack", app->char_box, "-fill", "x", "-anchor", "nw");
    tkc_bind(tk, app->char_box, "<Configure>", false, on_char_configure, app); /* 1, 2 or 3 columns by width */
    tkc_on_destroy(tk, app->char_box, on_char_box_destroy, app);
}

/* No Tk call: the widgets, their traces and variables are the <Destroy> hook's, and tkc_free ends the rest. */
void app_char_panel_free(App *app)
{
    if (!app->char_panel_init) return;
    release_fields(app, false);
    smap_free(&app->char_fields);
    smap_free(&app->char_jump_text);
    app->char_panel_init = false;
    forget_handles(app);
    free_snapshot(&app->char_cp);
}
