/* The fields of app_projectiles.c, inside struct App (app.h): the inspector's Projectiles tab. The path belongs to the
 * Tkc; it is NULL while the tab is absent (the selected move has no shot) and after its frame is destroyed. */
    const char *proj_tab;        /* the tab's ScrollableFrame */
    struct AppProjectiles *proj; /* owned by app_projectiles.c; NULL until the tab is first needed */
