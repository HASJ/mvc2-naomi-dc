/* The fields of app_assists.c (stage 5), inside struct App (app.h): the Assists & Timers workspace, app.py:1900-1919,
 * 4471-4763. assist_widgets, timer_vars and src_after are declared in app_vars_fields.inc: app_assists.c fills them,
 * and a rebuild, the workspace's <Destroy> and app_assists_free free their entries and leave them empty for
 * app_vars_free. */
    const char *assist_box; /* ttk::frame of the slots' labelframes; NULL until built or after its <Destroy> */
    const char *timer_box;  /* ttk::frame of the timer rows; NULL until built or after its <Destroy> */
    StrMap assist_thc;      /* slot -> AppAssistThcRows * (w["thc"] of the Python; owned by app_assists.c) */
    VEC(void *) assist_ctxs; /* the callback contexts of the current slot and timer widgets (owned) */
    bool assists_init;       /* assist_thc is initialised */
    struct AsKeep *assist_keep; /* the slots' widgets kept between refreshes (app_assists.c); NULL: none made */
