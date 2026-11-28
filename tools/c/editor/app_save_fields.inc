/* The fields of app_save.c (stage 6), inside struct App (app.h): Save, app.py:4465-4470, 4936-5086, and the unsaved
 * prompts of 2287 and 5562. None: each Save owns its scratch state for the length of the call (struct Save in
 * app_save.c) and frees it on every way out; Save reads game_root (app_jobs_fields.inc) as the root it writes to. */
