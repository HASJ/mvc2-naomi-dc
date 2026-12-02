/* The fields of char_panel.c (stage 5), inside struct App (app.h): the Character workspace, tools/move_editor/
 * char_panel.py and app.py:1884-1899. The widget paths are borrowed from Tkc. */
    const char *char_box;         /* ttk::frame inside the ScrollableFrame; NULL until built and after its destroy */
    ScrollableFrame *char_scroller; /* only to take it out of scrollers again; owned by its frame */
    const char *char_hint;        /* _char_hint: the muted line on top; NULL when cleared */
    const char *char_grid;        /* _char_grid: the frame holding the group labelframes; NULL when cleared */
    const char *char_note;        /* _char_note: the shared multipliers note; NULL when cleared */
    const char *char_wide;        /* _char_wide: the wide labelframe; NULL when cleared */
    StrList char_groups;          /* _char_groups: the other labelframes in reading order */
    StrList char_gfp;             /* what each group was built from (a fingerprint of its widgets' arguments, without the tooltip texts): char_groups, then char_wide */
    StrList char_gtip;            /* per group, parallel to char_gfp: the paths of the widgets that have a tooltip, one per line, in creation order */
    int char_cols;                /* _char_cols: the columns laid out (0 before the first layout) */
    StrMap char_fields;           /* ident -> AppCharField * (owned by char_panel.c) */
    StrMap char_jump_text;        /* "<prefix>:<dir>" -> Tk variable name (dropped on clear) */
    StrList char_sig;             /* char_sig: prop ids, constant ids, "file:line:name" of the read-only rows */
    CharProps *char_cp;           /* _char_cp: the last src_stage_properties; owned; the fields point into it */
    bool char_refreshing;         /* _char_refreshing: on_char_typed does nothing while a refresh writes */
    bool char_panel_init;         /* the two maps are initialised */
