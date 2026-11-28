/* The fields of app_inspector.c (stage 4), inside struct App (app.h): the inspector notebook, app.py:1454-1750 (and
 * key_actions.py:59-74). */

    const char *insp; /* the inspector notebook (app.py:1459); NULL until stage 4 builds it. Declared by Task 3.4
                       * because stage 3's key dispatcher reads it (the inspector pane) */
    const char *cb_kd_preset;
    VEC(ColumnFlow *) insp_flows;
