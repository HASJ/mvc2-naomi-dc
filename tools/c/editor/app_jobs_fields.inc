/* The fields of app_jobs.c (stage 6), inside struct App (app.h): Measure & Update Movelist and Rebuild EXE,
 * app.py:5091-5224 (and its part of 1064-1094). The jobs' state of __init__ (measure_thread, measure_queue,
 * measure_pending, measure_char, rebuild_thread, rebuild_queue, rebuild_pending, bg_t0) is in app_vars_fields.inc. */
    TkcTimer *measure_after_id; /* the 200 ms poll of the measurement; NULL: none */
    TkcTimer *rebuild_after_id; /* the 250 ms poll of the rebuild; NULL: none */
    char *measure_last;         /* _measure_last: the newest progress line, stripped, cut to 140; owned; NULL: none */
    const char *rebuild_cmake;  /* borrowed test override of the cmake program (NULL: "cmake"); copied at each start */
    /* borrowed test path: the root whose ports/build-dist, ports/build and src the jobs and Test in Game use (the
     * installed EXE, the measured page, the build, the patched data, the staged sources); NULL: repo_root */
    const char *game_root;
