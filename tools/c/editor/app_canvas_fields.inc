/* The fields of app_canvas.c (stage 4), inside struct App (app.h): the sprite and hitbox canvas, app.py:1324-1385,
 * 3388-3769 (and key_actions.py:359-387). */

    const char *canvas; /* the canvas (app.py:1370); NULL until stage 4 builds it. Declared by Task 3.4 because
                         * stage 3's key dispatcher reads it (the canvas pane and its scoped keys) */
    bool view_auto;     /* the view follows the area: set by app_center_canvas, ended by a pan by hand */
    int64_t view_w, view_h;  /* the canvas size the view was last centred on; 0 while it waits for a real one */
    double view_sx, view_sy; /* the dot scales it was last centred on */
    bool view_measured;      /* that centring had a sprite to measure */
