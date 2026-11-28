/* app_dialogs: the backup and git windows (tools/move_editor/app.py:5225-5391). A stub of Task 3.4 until its stage 6
 * task writes it: each window sets "Not built yet: <its menu label>." as the shell's File menu does.
 *
 * Where it differs from app.py, and why: no window opens yet. */
#include "app.h"

void app_open_backup_dialog(App *app)
{
    app_set_status(app, "Not built yet: Backups / Restore....");
}

void app_open_git_dialog(App *app)
{
    app_set_status(app, "Not built yet: Git Commit....");
}

void app_dialogs_free(App *app)
{
    (void)app;
}
