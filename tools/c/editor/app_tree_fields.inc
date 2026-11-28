/* The fields of app_tree.c (stage 3, Task 3.7), inside struct App (app.h): the panes of _build_move_workspace
 * (app.py:1236-1259), the timer of _place_sashes (1261-1276), the widgets of _build_tree_foot (1278-1306) that other
 * sections reach, and the tree _populate_move_tree hands to move_tree (2024-2104). The widget paths are the Tkc's and
 * NULL until app_build_move_workspace. */

    const char *move_vp;        /* _move_vp: the vertical panedwindow (the top panes over the dock) */
    const char *move_top;       /* _move_top: the horizontal panedwindow (tree, centre, inspector) */
    const char *pane_dock;      /* _pane_dock */
    const char *pane_tree;      /* _pane_tree */
    const char *pane_centre;    /* _pane_centre */
    const char *pane_inspector; /* _pane_inspector */
    const char *sp_hit_row;         /* the Hit row spinbox */
    const char *btn_discard_action; /* the Discard Action button */
    SgTree *sg_tree;     /* the tree move_tree shows: owned (move_tree_view_set_tree NULL first, then
                          * state_groups_tree_free); NULL: none */
    TkcTimer *sash_after; /* the pending _place_sashes; NULL: none */
    int sash_tries;       /* _sash_tries */
