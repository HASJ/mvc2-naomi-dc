/* Ground throw entry for the Throws tree, whose ordinary throws have no GenRow. */
#include "move_preview.h"
#include <stdlib.h>
#include <string.h>

static MovePreviewStatus build_throw(const char *repo_root, const char *source_root,
                                                 const FdPlDatCharData *data, int64_t catch_no,
                                                 unsigned button, bool air, MovePreview *out, char **reason)
{
    *out = (MovePreview){0};
    if (reason) *reason = NULL;
    if (!data || !(air ? routine_run_air_throw_supported(data->char_id, button) :
                         routine_run_ground_throw_supported(data->char_id, button))) {
        if (reason) *reason = util_xstrdup("No reviewed standing throw scenario for this fighter and button.");
        return MOVE_PREVIEW_CONTEXT_REQUIRED;
    }
    CharSourceData cd = {0};
    char *error = NULL;
    if (!c_data_load_character(repo_root, 0, &cd, &error)) {
        if (reason) *reason = error; else free(error);
        return MOVE_PREVIEW_INTERPRETER_FAILED;
    }
    FdPlDatCharData target = {0};
    frame_data_from_char_data(0, &cd, &target);
    c_data_free(&cd);
    char *old_root = util_xstrdup(gen_build_src_root());
    gen_build_timing_clear_caches();
    gen_build_set_src_root(source_root ? source_root : repo_root);
    size_t log_start = code_timing_unknown_log.n;
    GenRunOpts opts = gen_build_run_opts_default();
    opts.preview = true;
    opts.airborne = air;
    /* The additional routes begin before any install or special history. */
    if (air && (data->char_id == 0x01 || data->char_id == 0x08 ||
                data->char_id == 0x0d || data->char_id == 0x1c ||
                data->char_id == 0x26 || data->char_id == 0x31 ||
                data->char_id == 0x1d || data->char_id == 0x0f ||
                data->char_id == 0x17 || data->char_id == 0x24 ||
                data->char_id == 0x2e || data->char_id == 0x33 ||
                data->char_id == 0x14 || data->char_id == 0x15 ||
                data->char_id == 0x21 || data->char_id == 0x25 ||
                data->char_id == 0x12)) {
        opts.preview_fresh_entry = true;
        opts.act_st.present = true;
        opts.act_st.value = 3;
    }
    if (!air && button==2 && ((data->char_id==1 && catch_no==2) ||
                             (data->char_id==6 && catch_no==1))) {
        opts.preview_fresh_entry=true;
        opts.act_st.present=true;
        opts.act_st.value=6;
    }
    opts.preview_throw_opponent = &target;
    opts.preview_throw_button = button;
    opts.preview_throw_no = catch_no;
    RrRoutineRun run = {0};
    bool ok = gen_build_routine_run_of(data, NULL, 0, NULL, &opts, &run);
    if (ok) ok = move_preview_from_run(data, &run, 0, out);
    if (ok && air) {
        out->air_throw_button=button;
        out->fresh_entry=opts.preview_fresh_entry;
    }
    if (ok && !air && button==2 && ((data->char_id==1 && catch_no==2) ||
                                   (data->char_id==6 && catch_no==1)))
        out->crouch_throw=true;
    if (!ok && reason) {
        const char *msg = "The routine model could not determine the complete throw.";
        for (size_t i = code_timing_unknown_log.n; i > log_start; i--) {
            const char *s = code_timing_unknown_log.v[i-1].text;
            if (util_startswith(s, "run:")) { msg = s; break; }
        }
        *reason = util_xstrdup(msg);
    }
    routine_run_result_free(&run);
    frame_data_free(&target);
    gen_build_timing_clear_caches();
    gen_build_set_src_root(old_root);
    free(old_root);
    while (code_timing_unknown_log.n > log_start) {
        CtLogLine *line = &code_timing_unknown_log.v[--code_timing_unknown_log.n];
        free(line->name);
        free(line->text);
    }
    return ok ? MOVE_PREVIEW_MODELED : MOVE_PREVIEW_INTERPRETER_FAILED;
}

MovePreviewStatus move_preview_build_ground_throw(const char *repo_root, const char *source_root,
                                                 const FdPlDatCharData *data, int64_t catch_no,
                                                 unsigned button, MovePreview *out, char **reason)
{
    return build_throw(repo_root,source_root,data,catch_no,button,false,out,reason);
}

MovePreviewStatus move_preview_build_extra_throw(const char *repo_root, const char *source_root,
                                                 const FdPlDatCharData *data, const GenRow *row,
                                                 MovePreview *out, char **reason)
{
    /* One actual forward-heavy input per generated air-throw row.
     * The combined Guile entry chooses HP, not the unmodeled multi-hit HK. */
    static const struct { int id; const char *input; unsigned button; int no; } paths[]={
        {0x00,"j.4/6+HK",2,2},
        {0x02,"j.2/4/6+HP/HK",1,2},
        {0x13,"j.2/4/6+HP",1,1},
        {0x23,"j.4/6+HP",1,1},
        {0x27,"j.4/6+HP",1,2},
        {0x1b,"j.4/6+HP",1,1},
        {0x1e,"j.4/6+HP",1,3},
        {0x20,"j.4/6+HP",1,2},
        {0x28,"j.4/6+HK",2,2},
        {0x10,"j.2/4/6+HP",1,1},
        {0x01,"j.2/4/6+HP",1,8},
        {0x08,"j.4/6+HK",2,2},
        {0x0d,"j.4/6+HP",1,1},
        {0x1c,"j.2/4/6+HP",1,1},
        {0x26,"j.4/6+HP",1,1},
        {0x31,"j.4/6+HP/HK",2,2},
        {0x1d,"j.2/4/6+HP",1,1},
        {0x0f,"j.4/6+HP/HK",1,2},
        {0x17,"j.2/4/6+HK",2,0},
        {0x24,"j.4/6+HP/HK",1,2},
        {0x2e,"j.4/6+HP",1,1},
        {0x33,"j.4/6+HP",1,1},
        {0x14,"j.4/6+HP",1,2},
        {0x15,"j.4/6+HP",1,0},
        {0x21,"j.4/6+HP",1,2},
        {0x25,"j.2/4/6+HP",1,2},
        {0x12,"j.4/6+HK",2,2},
    };
    *out=(MovePreview){0};
    if (reason) *reason=NULL;
    if (data && row && row->input) {
        if (data->char_id==1 && !strcmp(row->input,"3+HK"))
            return build_throw(repo_root,source_root,data,2,2,false,out,reason);
        if (data->char_id==6 && !strcmp(row->input,"1/3+HK"))
            return build_throw(repo_root,source_root,data,1,2,false,out,reason);
    }
    if (data && row && row->input) for (size_t i=0;i<sizeof paths/sizeof *paths;i++) {
        if (data->char_id==paths[i].id && !strcmp(row->input,paths[i].input))
            return build_throw(repo_root,source_root,data,paths[i].no,paths[i].button,true,out,reason);
    }
    if (reason) *reason=util_xstrdup("Throw preview requires a modeled opponent and throw entry path.");
    return MOVE_PREVIEW_CONTEXT_REQUIRED;
}
