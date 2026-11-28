/* app_gauge: the Gauge tables workspace, the on-whiff meter of the normals (tools/move_editor/app.py:1931-1948). Its
 * "Apply Normals" button runs app_apply_normal_whiff_table, which app_cancel.c holds (app.py:4377-4384).
 *
 * Where it differs from app.py, and why: nothing but the button's command, a C callback. */
#include "app.h"

#include "tooltip.h"

static void tip(App *app, const char *widget, const char *key)
{
    const char *text = tooltip_field(key);
    if (text) tooltip_attach(app->tips, widget, text);
}

static void on_apply_normals(void *ctx)
{
    app_apply_normal_whiff_table(ctx);
}

static void on_gauge_destroy(void *ctx)
{
    App *app = ctx;
    app->gauge_frame = NULL;
    for (size_t i = 0; i < 4; i++) app->gauge_spins[i] = NULL;
    app->btn_apply_normals = NULL;
}

/* _build_gauge_workspace (1931-1948) */
void app_build_gauge_workspace(App *app, const char *page)
{
    Tkc *tk = app->tk;
    app->gauge_frame = TKW(tk, "ttk::labelframe", page, "labelframe", "-text",
                           "On-whiff gauge of normals (atck_gauge_tbl in src/pl_act.c) [144 = 1 Bar]", "-padding", "8");
    TKC(tk, "pack", app->gauge_frame, "-anchor", "nw", "-fill", "x");
    const char *lbl_note = TKW(tk, "ttk::label", app->gauge_frame, "label", "-text",
                               "One table for every character: the meter a normal grants when it misses, by button "
                               "strength.",
                               "-style", "Muted.TLabel", "-wraplength", "700", "-justify", "left");
    TKC(tk, "pack", lbl_note, "-anchor", "w", "-pady", "0 4");
    tip(app, lbl_note, "gauge_note");
    const char *rm2 = tkc_widget(tk, "ttk::frame", app->gauge_frame, "frame", (const char *)NULL);
    TKC(tk, "pack", rm2, "-fill", "x");
    const char *lbl_wn = TKW(tk, "ttk::label", rm2, "label", "-text", "On Whiff (Normals - src/pl_act.c):");
    TKC(tk, "pack", lbl_wn, "-side", "left");
    tip(app, lbl_wn, "whiff_normal");
    static const char *const labels[4] = {"L:", "M:", "H:", "Ex:"};
    for (size_t i = 0; i < app->n_whiff_normal && i < 4; i++) { /* zip(labels, var_whiff_normal) */
        const char *lbl = TKW(tk, "ttk::label", rm2, "label", "-text", labels[i]);
        TKC(tk, "pack", lbl, "-side", "left", "-padx", "4 1");
        app->gauge_spins[i] = TKW(tk, "ttk::spinbox", rm2, "spinbox", "-from", "0", "-to", "144", "-textvariable",
                                  app->var_whiff_normal[i], "-width", "4");
        TKC(tk, "pack", app->gauge_spins[i], "-side", "left");
        tip(app, app->gauge_spins[i], "whiff_normal");
    }
    app->btn_apply_normals = TKW(tk, "ttk::button", rm2, "button", "-text", "Apply Normals", "-command",
                                 tkc_command(tk, rm2, on_apply_normals, app));
    TKC(tk, "pack", app->btn_apply_normals, "-side", "left", "-padx", "6");
    tkc_on_destroy(tk, app->gauge_frame, on_gauge_destroy, app);
}

void app_gauge_free(App *app)
{
    (void)app; /* the widgets belong to the Tkc */
}
