/* The fields of app_nav.c (stage 3, Task 3.5), inside struct App (app.h): what load_char sets that __init__ does not
 * (app.py:2287-2345). The rest of the model and the selection are app_vars_fields.inc. */

    McActions acts_meta; /* _acts_meta: (group, anim_idx, seq_name, comment) per action, for the catalog; owned */
    int load_count;      /* the loads app_load_char has finished since app_new (app_load_count) */
    CharKeep *keep;      /* the characters opened lately, kept for a switch back (char_keep.h); owned */
    InputLog *char_log;  /* what the read of the shown character saw: owned; goes with the character into keep */
    int keep_hits;       /* the switches served from keep (app_keep_hits) */
    unsigned long long char_idx_gen; /* NavLoad.idx_gen of the shown character */
