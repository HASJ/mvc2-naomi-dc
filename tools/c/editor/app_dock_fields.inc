/* The fields of app_dock.c (stage 4), inside struct App (app.h): the player, the timelines, the frame fields and the
 * live readout, app.py:1751-1883, 2716-2853, 2927-3383 (2716-2780, the live readout, is in the plan's app_nav range:
 * it fills the cells _build_dock makes). */

    const char *timeline; /* the frame timeline canvas (app.py:1784); NULL until stage 4 builds it. Declared by
                           * Task 3.4 because stage 3's key dispatcher reads it (the timeline pane) */
