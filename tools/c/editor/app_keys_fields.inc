/* The fields of app_keys.c (stage 3, Task 3.7b), inside struct App (app.h). key_handlers and the key state of
 * _init_key_state (key_ctx_keysym, key_ctx_state, box_burst; key_actions.py:31-35) are in app_vars_fields.inc;
 * the panes are app_tree_fields.inc's, and canvas, insp and timeline those of stage 4. */

    struct KeyBindCtx *key_binds; /* owned (app_keys_free): one per KEYMAP_KEYS entry, passed to tkc_bind */
    char key_ctx_buf[64];         /* backing store for key_ctx_keysym while a key handler runs */
