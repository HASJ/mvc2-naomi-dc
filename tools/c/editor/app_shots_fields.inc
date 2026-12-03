/* The fields of app_shots.c, inside struct App (app.h): a move's shots on the canvas. */
    struct AppShots *shots; /* owned by app_shots.c; NULL until first needed */
    const char *var_show_shots; /* "::mv::show_shots", the Shots switch of the canvas */
