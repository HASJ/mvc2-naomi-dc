/* The fields of app_nav.c (stage 3, Task 3.5), inside struct App (app.h): what load_char sets that __init__ does not
 * (app.py:2287-2345). The rest of the model and the selection are app_vars_fields.inc. */

    McActions acts_meta; /* _acts_meta: (group, anim_idx, seq_name, comment) per action, for the catalog; owned */
    int load_count;      /* the loads app_load_char has finished since app_new (app_load_count) */
