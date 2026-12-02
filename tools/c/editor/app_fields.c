/* Field parsing, ChoiceModel, ScrollableFrame and _wire_field: see app_fields.h (app.py:193-303, 822-905). */
#include "app_fields.h"

#include <math.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pyfloat.h"

/* ---- _parse_int, _parse_float ---- */

/* str.isspace for one code point (Python's whitespace table). */
static bool py_space(uint32_t c)
{
    return (c >= 0x09 && c <= 0x0D) || (c >= 0x1C && c <= 0x20) || c == 0x85 || c == 0xA0 || c == 0x1680 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F ||
           c == 0x3000;
}

/* The code point of the UTF-8 sequence at s (n bytes left) and its length; a byte that starts no valid sequence is
 * a sequence of one that is no space. */
static uint32_t utf8_at(const unsigned char *s, size_t n, size_t *len)
{
    static const uint32_t least[5] = {0, 0, 0x80, 0x800, 0x10000};
    unsigned char b = s[0];
    size_t k = b < 0x80 ? 1 : (b & 0xE0) == 0xC0 ? 2 : (b & 0xF0) == 0xE0 ? 3 : (b & 0xF8) == 0xF0 ? 4 : 0;
    *len = 1;
    if (k == 1) return b;
    if (k == 0 || k > n) return 0xFFFFFFFFu;
    uint32_t c = b & (0x7Fu >> k);
    for (size_t i = 1; i < k; i++) {
        if ((s[i] & 0xC0) != 0x80) return 0xFFFFFFFFu;
        c = (c << 6) | (s[i] & 0x3Fu);
    }
    if (c < least[k]) return 0xFFFFFFFFu;
    *len = k;
    return c;
}

/* text.strip() on UTF-8 text, Unicode spaces included (util_py_strip strips ASCII only). Malloc'ed. */
static char *py_strip(const char *text)
{
    const unsigned char *s = (const unsigned char *)text;
    size_t n = strlen(text), first = n, last = 0;
    for (size_t i = 0, len; i < n; i += len) {
        if (!py_space(utf8_at(s + i, n - i, &len))) {
            if (first == n) first = i;
            last = i + len;
        }
    }
    return first < last ? util_xstrndup(text + first, last - first) : util_xstrdup("");
}

typedef enum { INT_BAD, INT_OK, INT_BIG } IntKind;

static _Thread_local jmp_buf *int_jump;

static void int_too_big(const char *msg)
{
    (void)msg;
    longjmp(*int_jump, 1);
}

static int digit_of(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'z') return c - 'a' + 10;
    if (c >= 'A' && c <= 'Z') return c - 'A' + 10;
    return 99;
}

/* Whether the stripped s has the shape int(s, base) reads, whatever its size (util_py_int's rules: a sign, for
 * base 0 or the prefix's own base a 0x / 0o / 0b prefix and one "_" after it, digits below the base with single "_"
 * between them, and in base 0 no leading zero before a nonzero digit). */
static bool int_shape(const char *s, int base)
{
    bool prev_digit = false, leading_zero = false;
    if (*s == '+' || *s == '-') s++;
    if (s[0] == '0' && s[1]) {
        int c = s[1] | 0x20, pb = c == 'x' ? 16 : c == 'o' ? 8 : c == 'b' ? 2 : 0;
        if (pb && (base == 0 || base == pb)) {
            base = pb;
            s += 2;
            if (*s == '_') s++;
        }
    }
    if (base == 0) {
        base = 10;
        leading_zero = *s == '0';
    }
    for (; *s; s++) {
        if (*s == '_') {
            if (!prev_digit) return false;
            prev_digit = false;
            continue;
        }
        int d = digit_of((unsigned char)*s);
        if (d >= base || (leading_zero && d != 0)) return false;
        prev_digit = true;
    }
    return prev_digit;
}

/* util_py_int on a stripped s, with a number past int64 as INT_BIG. util_py_int dies at the first digit that
 * overflows, before it has read the rest (and having allocated nothing), so the whole text's shape is checked
 * first: "99999999999999999999x" is INT_BAD, as int() refuses it. */
static IntKind py_int(const char *s, int base, int64_t *out)
{
    if (!int_shape(s, base)) return INT_BAD;
    jmp_buf here;
    jmp_buf *outer = int_jump;
    void (*before)(const char *) = util_die_hook;
    volatile IntKind kind = INT_BAD;
    int_jump = &here;
    util_die_hook = int_too_big;
    if (setjmp(here) == 0) kind = util_py_int(s, base, out) ? INT_OK : INT_BAD;
    else kind = INT_BIG;
    util_die_hook = before;
    int_jump = outer;
    return kind;
}

/* str(int(s, base)) for a stripped s of int_shape that util_py_int found too big; base 0 has a 0x / 0o / 0b prefix
 * here (an unprefixed one was read in base 10 first). Malloc'ed. */
static char *big_decimal(const char *s, int base)
{
    VEC(uint32_t) limbs = {0}; /* base 10^9, the least significant first */
    bool neg = false;
    if (*s == '+' || *s == '-') neg = *s++ == '-';
    if (base == 0) {
        int c = s[0] == '0' ? s[1] | 0x20 : 0;
        base = c == 'x' ? 16 : c == 'o' ? 8 : c == 'b' ? 2 : 10;
        if (base != 10) s += 2;
    }
    for (; *s; s++) {
        if (*s == '_') continue;
        int c = (unsigned char)*s;
        uint64_t carry = (uint64_t)(c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10);
        for (size_t i = 0; i < limbs.n; i++) {
            uint64_t x = (uint64_t)limbs.v[i] * (uint64_t)base + carry;
            limbs.v[i] = (uint32_t)(x % 1000000000u);
            carry = x / 1000000000u;
        }
        if (carry) VEC_PUSH(&limbs, (uint32_t)carry);
    }
    StrBuf sb;
    sb_init(&sb);
    if (neg) sb_putc(&sb, '-');
    sb_printf(&sb, "%u", limbs.n ? (unsigned)limbs.v[limbs.n - 1] : 0u);
    for (size_t i = limbs.n > 1 ? limbs.n - 1 : 0; i-- > 0;) sb_printf(&sb, "%09u", (unsigned)limbs.v[i]);
    VEC_FREE(&limbs);
    return sb_take(&sb);
}

/* _parse_int; for INT_BIG and big not NULL, *big gets the number's decimal digits (malloc'ed). */
static IntKind int_text(const char *text, int64_t *out, char **big)
{
    char *s = py_strip(text);
    int base = 10;
    IntKind kind = py_int(s, 10, out);
    if (kind == INT_BAD) {
        base = 0;
        kind = py_int(s, 0, out);
    }
    if (kind == INT_BIG && big) *big = big_decimal(s, base);
    free(s);
    return kind;
}

bool app_parse_int(const char *text, int64_t *out)
{
    int64_t v = 0;
    if (!text || int_text(text, &v, NULL) != INT_OK) return false;
    if (out) *out = v;
    return true;
}

bool app_parse_float(const char *text, double *out)
{
    if (!text) return false;
    char *stripped = py_strip(text);
    char *s = util_replace(stripped, ",", ".");
    double v = 0.0;
    bool ok = pyfloat_from_str(s, &v, NULL) && isfinite(v);
    free(s);
    free(stripped);
    if (ok && out) *out = v;
    return ok;
}

bool app_intvar_get(Tkc *tk, const char *var, int64_t *out)
{
    if (app_parse_int(tkc_var_get(tk, var), out)) return true;
    double value;
    /* 2^63 is the first double outside int64_t at the upper end. INT64_MAX would round up to it. */
    if (!tkc_var_get_double(tk, var, &value) || !isfinite(value) || value < -0x1p63 || value >= 0x1p63)
        return false;
    if (out) *out = (int64_t)value;
    return true;
}

/* ---- _ChoiceModel ---- */

void choice_model_init(ChoiceModel *m, Tkc *tk, const char *var)
{
    memset(m, 0, sizeof *m);
    m->tk = tk;
    m->var = var;
    m->idx = -1;
}

void choice_model_free(ChoiceModel *m)
{
    if (!m) return;
    strlist_free(&m->values);
    m->idx = -1;
}

void choice_model_set_values(ChoiceModel *m, const char *const *vals, size_t n)
{
    strlist_free(&m->values);
    for (size_t i = 0; i < n; i++) strlist_push(&m->values, vals[i] ? vals[i] : "");
    m->idx = -1;
}

size_t choice_model_count(const ChoiceModel *m)
{
    return m->values.n;
}

const char *choice_model_at(const ChoiceModel *m, size_t i)
{
    return i < m->values.n ? m->values.v[i] : "";
}

int choice_model_current(const ChoiceModel *m)
{
    if (m->idx >= 0 && (size_t)m->idx < m->values.n &&
        (!m->var || !strcmp(tkc_var_get(m->tk, m->var), m->values.v[m->idx])))
        return m->idx;
    if (m->var) {
        const char *cur = tkc_var_get(m->tk, m->var);
        for (size_t i = 0; i < m->values.n; i++)
            if (!strcmp(cur, m->values.v[i])) return (int)i;
    }
    return -1;
}

int choice_model_set_current(ChoiceModel *m, int index)
{
    if (index >= 0 && (size_t)index < m->values.n) {
        m->idx = index;
        if (m->var) tkc_var_set(m->tk, m->var, m->values.v[index]);
    }
    return m->idx;
}

/* ---- ScrollableFrame ---- */

struct ScrollableFrame {
    Tkc *tk;
    const char *path, *canvas, *vbar, *inner; /* names the Tkc keeps */
    char *win_id;                             /* the canvas item that holds inner */
    char *wheel_script;                       /* the "all" <MouseWheel> script this frame bound last, or NULL */
    TkcTimer *track_after;
    int tracked_w, want_w;
};

/* canvas.configure(scrollregion=canvas.bbox("all")); an empty bbox (None) configures nothing. */
static bool on_inner_configure(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    ScrollableFrame *sf = ctx;
    TKC(sf->tk, sf->canvas, "bbox", "all");
    if (!*tkc_result(sf->tk)) return false;
    char *box = util_xstrdup(tkc_result(sf->tk));
    TKC(sf->tk, sf->canvas, "configure", "-scrollregion", box);
    free(box);
    return false;
}

static void apply_width(void *ctx)
{
    ScrollableFrame *sf = ctx;
    sf->track_after = NULL;
    if (sf->want_w > 0 && sf->want_w != sf->tracked_w) {
        sf->tracked_w = sf->want_w;
        char w[16];
        snprintf(w, sizeof w, "%d", sf->want_w);
        TKC(sf->tk, sf->canvas, "itemconfigure", sf->win_id, "-width", w);
    }
}

/* The first width at once, later ones 60 ms after the last resize (a resize re-lays-out the whole inner frame). */
static bool on_canvas_configure(void *ctx, const TkcEvent *ev)
{
    ScrollableFrame *sf = ctx;
    sf->want_w = ev->width;
    if (sf->tracked_w == 0) {
        apply_width(sf);
        return false;
    }
    tkc_after(sf->tk, &sf->track_after, 60, apply_width, sf); /* cancels the pending one */
    return false;
}

static bool on_mousewheel(void *ctx, const TkcEvent *ev)
{
    ScrollableFrame *sf = ctx;
    TKC(sf->tk, sf->canvas, "yview", "scroll", ev->delta > 0 ? "-3" : "3", "units");
    return false;
}

static bool wheel_nothing(void *ctx, const TkcEvent *ev)
{
    (void)ctx;
    (void)ev;
    return false;
}

/* canvas.bind_all("<MouseWheel>", ...): replaces every binding of all <MouseWheel>. */
static bool on_inner_enter(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    ScrollableFrame *sf = ctx;
    tkc_bind(sf->tk, "all", "<MouseWheel>", false, on_mousewheel, sf);
    TKC(sf->tk, "bind", "all", "<MouseWheel>");
    free(sf->wheel_script);
    sf->wheel_script = util_xstrdup(tkc_result(sf->tk));
    return false;
}

/* canvas.unbind_all("<MouseWheel>"): whoever bound it. The command stays until the next binding of all
 * <MouseWheel> (or drop_wheel) deletes it. */
static bool on_inner_leave(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    ScrollableFrame *sf = ctx;
    TKC(sf->tk, "bind", "all", "<MouseWheel>", "");
    return false;
}

/* At <Destroy>: when all <MouseWheel> still runs this frame's command, or nothing (its command may linger after a
 * Leave), a binding without add deletes that command (marked dead inside a callback, so a script Tk already holds
 * calls nothing) and the binding goes. Another frame's later binding deleted this frame's command already. */
static void drop_wheel(ScrollableFrame *sf)
{
    if (!sf->wheel_script) return;
    TKC(sf->tk, "bind", "all", "<MouseWheel>");
    const char *now = tkc_result(sf->tk);
    if (*now && !strstr(now, sf->wheel_script)) return;
    tkc_bind(sf->tk, "all", "<MouseWheel>", false, wheel_nothing, NULL);
    TKC(sf->tk, "bind", "all", "<MouseWheel>", "");
}

static void on_sf_destroy(void *ctx)
{
    ScrollableFrame *sf = ctx;
    tkc_after_cancel(sf->tk, &sf->track_after);
    drop_wheel(sf);
    free(sf->wheel_script);
    free(sf->win_id);
    free(sf);
}

/* A Tcl list of two words, as a command prefix ("<widget> yview"). Malloc'ed. */
static char *prefix2(const char *a, const char *b)
{
    const char *words[2] = {a, b};
    return tkc_list(words, 2);
}

ScrollableFrame *scrollable_frame_new(Tkc *tk, const char *parent)
{
    ScrollableFrame *sf = util_xcalloc(1, sizeof *sf);
    sf->tk = tk;
    sf->path = tkc_widget(tk, "ttk::frame", parent, "scroll", (const char *)NULL);
    sf->canvas = TKW(tk, "canvas", sf->path, "canvas", "-highlightthickness", "0", "-borderwidth", "0");
    char *cmd = prefix2(sf->canvas, "yview");
    sf->vbar = TKW(tk, "ttk::scrollbar", sf->path, "vbar", "-orient", "vertical", "-command", cmd);
    free(cmd);
    sf->inner = tkc_widget(tk, "ttk::frame", sf->canvas, "inner", (const char *)NULL);
    tkc_bind(tk, sf->inner, "<Configure>", false, on_inner_configure, sf);
    TKC(tk, sf->canvas, "create", "window", "0", "0", "-window", sf->inner, "-anchor", "nw");
    sf->win_id = util_xstrdup(tkc_result(tk));
    cmd = prefix2(sf->vbar, "set");
    TKC(tk, sf->canvas, "configure", "-yscrollcommand", cmd);
    free(cmd);
    tkc_bind(tk, sf->canvas, "<Configure>", false, on_canvas_configure, sf);
    TKC(tk, "pack", sf->canvas, "-side", "left", "-fill", "both", "-expand", "1");
    TKC(tk, "pack", sf->vbar, "-side", "right", "-fill", "y");
    tkc_bind(tk, sf->inner, "<Enter>", false, on_inner_enter, sf);
    tkc_bind(tk, sf->inner, "<Leave>", false, on_inner_leave, sf);
    tkc_on_destroy(tk, sf->path, on_sf_destroy, sf);
    return sf;
}

const char *scrollable_frame_path(const ScrollableFrame *sf)
{
    return sf->path;
}

const char *scrollable_frame_canvas(const ScrollableFrame *sf)
{
    return sf->canvas;
}

const char *scrollable_frame_inner(const ScrollableFrame *sf)
{
    return sf->inner;
}

void scrollable_frame_recolor(ScrollableFrame *sf, const char *bg)
{
    TKC(sf->tk, sf->canvas, "configure", "-background", bg);
}

/* ---- _wire_field ---- */

struct AppField {
    Tkc *tk;
    char *widget, *var, *status_var, *label;
    AppFieldApplyFn apply;
    void *ctx;
    int64_t lo, hi;
    bool numeric, real;
    StrMap *registry; /* borrowed from app_wire; detached by app_vars_free */
    char *orig; /* state["orig"]: NULL is None */
    int busy;   /* calls of this field that may run Tk callbacks, running now */
    bool dead;  /* the widget was destroyed: freed when no call runs */
};

static void field_free(AppField *f)
{
    free(f->widget);
    free(f->var);
    free(f->status_var);
    free(f->label);
    free(f->orig);
    free(f);
}

static void release(AppField *f)
{
    if (--f->busy == 0 && f->dead) field_free(f);
}

/* format(lo, "g") of the not-a-number message; str(lo) of the outside message (a real field's bounds are floats). */
static void put_bound(StrBuf *sb, const AppField *f, int64_t v, bool g)
{
    if (g) pyfloat_format_sb(sb, (double)v, "g");
    else if (f->real) pyfloat_repr_sb(sb, (double)v);
    else sb_printf(sb, "%lld", (long long)v);
}

/* check(text): NULL when the text is usable, else the status text (malloc'ed). */
static char *field_check(const AppField *f, const char *text)
{
    if (!f->numeric) return NULL;
    StrBuf sb;
    sb_init(&sb);
    double rv = 0.0;
    int64_t iv = 0;
    char *big = NULL;
    IntKind kind = f->real ? (app_parse_float(text, &rv) ? INT_OK : INT_BAD) : int_text(text, &iv, &big);
    if (kind == INT_BAD) {
        char *shown = py_strip(text);
        sb_printf(&sb, "%s: '%s' is not %s (use ", f->label, shown, f->real ? "a number" : "a whole number");
        free(shown);
        put_bound(&sb, f, f->lo, true);
        sb_puts(&sb, " to ");
        put_bound(&sb, f, f->hi, true);
        sb_puts(&sb, ").");
        return sb_take(&sb);
    }
    if (kind == INT_OK && (f->real ? (double)f->lo <= rv && rv <= (double)f->hi : f->lo <= iv && iv <= f->hi)) {
        sb_free(&sb);
        return NULL;
    }
    sb_printf(&sb, "%s: ", f->label);
    if (big) sb_puts(&sb, big);
    else if (f->real) pyfloat_repr_sb(&sb, rv);
    else sb_printf(&sb, "%lld", (long long)iv);
    free(big);
    sb_puts(&sb, " is outside ");
    put_bound(&sb, f, f->lo, false);
    sb_puts(&sb, " to ");
    put_bound(&sb, f, f->hi, false);
    sb_puts(&sb, ".");
    return sb_take(&sb);
}

static void set_invalid(const AppField *f, bool bad)
{
    TKC_TRY(f->tk, f->widget, "state", bad ? "invalid" : "!invalid"); /* a widget with no state: nothing */
}

/* w.get(), malloc'ed; NULL when the widget cannot say (it is gone). */
static char *widget_text(const AppField *f)
{
    return TKC_TRY(f->tk, f->widget, "get") ? util_xstrdup(tkc_result(f->tk)) : NULL;
}

void app_field_focus_in(AppField *f)
{
    if (!f || f->dead) return;
    char *text = widget_text(f);
    if (!text) return;
    free(f->orig);
    f->orig = text;
}

/* commit(trigger), with f held by the caller. */
static void commit_run(AppField *f, const char *trigger)
{
    char *text = widget_text(f);
    if (!text) return;
    if (trigger && !strcmp(trigger, "focusout") && f->orig && !strcmp(text, f->orig)) {
        free(text); /* nothing was typed */
        return;
    }
    char *reason = field_check(f, text);
    if (reason) {
        set_invalid(f, true);
        free(text);
        if (f->status_var) tkc_var_set(f->tk, f->status_var, reason);
        free(reason);
        return;
    }
    set_invalid(f, false);
    free(f->orig);
    f->orig = text;
    if (f->apply) f->apply(f->ctx);
}

void app_field_commit(AppField *f, const char *trigger)
{
    if (!f || f->dead) return;
    f->busy++;
    commit_run(f, trigger);
    release(f);
}

void app_field_reset_orig(AppField *f)
{
    if (!f || f->dead) return;
    free(f->orig);
    f->orig = NULL;
}

bool app_field_escape(AppField *f)
{
    if (!f || f->dead || !f->orig) return false;
    f->busy++;
    if (f->var) tkc_var_set(f->tk, f->var, f->orig);
    if (!f->dead) set_invalid(f, false);
    release(f);
    return true;
}

static int64_t add_saturated(int64_t a, int64_t b)
{
    if (b > 0 && a > INT64_MAX - b) return INT64_MAX;
    if (b < 0 && a < INT64_MIN - b) return INT64_MIN;
    return a + b;
}

/* max(lo, min(hi, v)) as Python picks: min keeps hi unless v < hi, max keeps lo unless the other is greater (so a
 * -0.0 below lo 0.0 gives 0.0). */
static double clamp_real(double lo, double hi, double v)
{
    double m = v < hi ? v : hi;
    return m > lo ? m : lo;
}

static int64_t clamp_int(int64_t lo, int64_t hi, int64_t v)
{
    int64_t m = v < hi ? v : hi;
    return m > lo ? m : lo;
}

void app_field_step(AppField *f, int delta)
{
    if (!f || f->dead || !f->numeric) return;
    char *text = widget_text(f);
    if (!text) return;
    f->busy++;
    if (f->real) {
        double cur = 0.0;
        if (!app_parse_float(text, &cur)) cur = (double)f->lo;
        double v = clamp_real((double)f->lo, (double)f->hi, pyfloat_round(cur + delta / 10.0, 6));
        char *s = pyfloat_format(v, "g");
        if (f->var) tkc_var_set(f->tk, f->var, s);
        free(s);
    } else {
        int64_t cur = 0, sum;
        char *big = NULL;
        IntKind kind = int_text(text, &cur, &big);
        if (kind == INT_BIG) sum = big[0] == '-' ? INT64_MIN : INT64_MAX;
        else sum = add_saturated(kind == INT_OK ? cur : f->lo, delta);
        free(big);
        if (f->var) tkc_var_set_int(f->tk, f->var, clamp_int(f->lo, f->hi, sum));
    }
    free(text);
    if (!f->dead) commit_run(f, "enter");
    release(f);
}

static bool on_focus_in(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    app_field_focus_in(ctx);
    return false;
}

static bool on_enter(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    app_field_commit(ctx, "enter");
    return false;
}

static bool on_focus_out(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    app_field_commit(ctx, "focusout");
    return false;
}

static bool on_escape(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    return app_field_escape(ctx);
}

static bool on_step_up(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    app_field_step(ctx, 10);
    return true;
}

static bool on_step_down(void *ctx, const TkcEvent *ev)
{
    (void)ev;
    app_field_step(ctx, -10);
    return true;
}

static void on_spin(void *ctx)
{
    app_field_commit(ctx, "spin");
}

/* on_write: the text Python checks is w.get(). Tcl runs the newest trace first, so for a write that did not come
 * from the widget (var.set) it is still the text from before the write, as in Python; typed text is current. */
static void on_field_write(void *ctx)
{
    AppField *f = ctx;
    if (f->dead) return;
    char *text = widget_text(f);
    if (!text) return;
    char *reason = field_check(f, text);
    if (!reason) set_invalid(f, false);
    free(reason);
    free(text);
}

void app_field_set_registry(AppField *f, StrMap *registry)
{
    f->registry = registry;
}

static void on_field_destroy(void *ctx)
{
    AppField *f = ctx;
    f->dead = true;
    if (f->registry) smap_del(f->registry, f->widget);
    if (f->numeric && f->var) tkc_var_untrace(f->tk, f->var, on_field_write, f);
    if (!f->busy) field_free(f);
}

AppField *app_wire_field(Tkc *tk, const char *widget, const char *var, const char *status_var,
                         AppFieldApplyFn apply, void *ctx, bool numeric, int64_t lo, int64_t hi,
                         const char *name, bool real, bool is_spinbox)
{
    AppField *f = util_xcalloc(1, sizeof *f);
    f->tk = tk;
    f->widget = util_xstrdup(widget);
    f->var = var ? util_xstrdup(var) : NULL;
    f->status_var = status_var ? util_xstrdup(status_var) : NULL;
    f->label = util_xstrdup(name && *name ? name : "Value");
    f->apply = apply;
    f->ctx = ctx;
    f->numeric = numeric;
    f->lo = lo;
    f->hi = hi;
    f->real = real;

    tkc_bind(tk, f->widget, "<FocusIn>", true, on_focus_in, f);
    tkc_bind(tk, f->widget, "<Return>", true, on_enter, f);
    tkc_bind(tk, f->widget, "<KP_Enter>", true, on_enter, f);
    tkc_bind(tk, f->widget, "<FocusOut>", true, on_focus_out, f);
    tkc_bind(tk, f->widget, "<Escape>", true, on_escape, f);
    if (numeric) {
        tkc_bind(tk, f->widget, "<Shift-Up>", true, on_step_up, f);
        tkc_bind(tk, f->widget, "<Shift-Down>", true, on_step_down, f);
        if (f->var) tkc_var_trace(tk, f->var, on_field_write, f);
    }
    if (is_spinbox) TKC(tk, f->widget, "configure", "-command", tkc_command(tk, f->widget, on_spin, f));
    tkc_on_destroy(tk, f->widget, on_field_destroy, f);
    return f;
}
