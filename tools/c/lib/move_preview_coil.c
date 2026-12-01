/* move_preview_coil: the Carbonadium Coil capture scenario entry point. */
#include "move_preview.h"
#include "pl_dat.h"
#include "routine_run_coil.h"
#include "util.h"

#include <stdlib.h>
#include <string.h>

_Thread_local const struct RrCoilScenario *move_preview_coil_request;

MovePreviewStatus move_preview_build_coil(const char *repo_root, const char *source_root,
                                         const FdPlDatCharData *data, const EdMove *move,
                                         const RrCoilScenario *sc, MovePreview *out, char **reason)
{
    if (!data || data->char_id != 0x30 || !move || !sc) {
        if (reason) *reason = util_xstrdup("coil capture scenario outside Omega Red's coil rows");
        return MOVE_PREVIEW_MISSING_RECIPE;
    }
    /* catch_pos_tbl is Omega's DAT part 3 (the head copies its pointer,
       shl30_01.c:403-416), as in the throw preview (move_preview_throw.c). */
    PlDatArchive grips = {0};
    char *disc = frame_data_default_disc_dir(repo_root);
    char *path = frame_data_pl_dat_path(data->char_id, disc);
    char message[256];
    bool have = pl_dat_open(&grips, path, message, sizeof message);
    free(path);
    free(disc);
    if (!have || grips.parts[3].len < 128 * 8) {
        if (have) pl_dat_close(&grips);
        if (reason) *reason = util_xstrdup("Omega Red's DAT grip table is unavailable");
        return MOVE_PREVIEW_INTERPRETER_FAILED;
    }
    /* rr_coil_finish fills the trace only after a complete capture, so a
       modeled run that never consumed the scenario (a row move_preview.c
       does not route here) keeps capture_tick at -1 and is refused. */
    RrCoilTrace trace;
    memset(&trace, 0, sizeof trace);
    trace.capture_tick = -1;
    RrCoilScenario run = *sc;
    run.grips = grips.parts[3].ptr;
    run.trace = &trace;
    move_preview_coil_request = &run;
    MovePreviewStatus st = move_preview_build_editor_status(repo_root, source_root, data, move, out, reason);
    move_preview_coil_request = NULL;
    pl_dat_close(&grips);
    if (st == MOVE_PREVIEW_MODELED && trace.capture_tick < 0) {
        move_preview_free(out);
        if (reason) { free(*reason); *reason = util_xstrdup("coil capture scenario outside Omega Red's coil rows"); }
        return MOVE_PREVIEW_MISSING_RECIPE;
    }
    if (st == MOVE_PREVIEW_MODELED) {
        out->coil_capture = true;
        if (sc->trace) *sc->trace = trace;
    }
    return st;
}
