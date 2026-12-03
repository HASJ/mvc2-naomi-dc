/* Whole-move animation playback. Durations are runtime ticks, not CG_FRAME
 * ctr values. Copies of the displayed rows deliberately cannot edit the DAT. */
#ifndef MVC2TOOLS_MOVE_PREVIEW_H
#define MVC2TOOLS_MOVE_PREVIEW_H

#include "gen_build_timing.h"
#include "editor_data.h"

typedef struct {
    CGFrame frame;
    int32_t group, anim, row;
    int32_t first_tick, duration;
} MovePreviewSpan;

typedef struct {
    const char *field, *file, *set_func, *end_func;
    int64_t value;
    int32_t set_line, end_line;
    int32_t first_tick, last_tick; /* inclusive, 0-based preview ticks */
    int32_t group, anim;
} MovePreviewCountdown;

/* A shot's place on one preview tick; x and y are meaningless when not known. dir is -1 when not known. scale_x,
 * scale_y, rot (rot[2]) and rot_ofs_x, rot_ofs_y are RrShotTick's: meaningless when not known. */
typedef struct {
    int32_t tick, row, box_no;
    bool x_known, y_known;
    float x, y;
    int dir;
    bool scale_x_known, scale_y_known, rot_known, rot_ofs_known;
    float scale_x, scale_y;
    int32_t rot;
    int16_t rot_ofs_x, rot_ofs_y;
} MovePreviewShotTick;
typedef struct {
    const char *stem, *set_func, *why;  /* interned; set_func and why may be NULL */
    int32_t first_tick, last_tick;      /* 0-based preview ticks, inclusive */
    RrShotEnd end;
    VEC(MovePreviewShotTick) ticks;
} MovePreviewShot;
/* The fighter on one preview tick; dir: its disp_dir, -1 when not known. */
typedef struct { int32_t tick; bool x_known, y_known; float x, y; int dir; } MovePreviewPos;

/* Where the positions of a preview's shots come from (MovePreview.shots_anchor). */
enum {
    MOVE_PREVIEW_SHOTS_PLAIN = 0,    /* the ordinary run: no shots, the fighter's x already known, or the anchored run did
                                      * not anchor (shots_anchor_why says why) */
    MOVE_PREVIEW_SHOTS_ANCHORED = 1, /* a second run with the fighter at its round-start x (preview_anchor_start) */
    MOVE_PREVIEW_SHOTS_DIFFERS = 2   /* the anchored run failed or played another move: the ordinary run; why in shots_anchor_why */
};

typedef struct {
    VEC(MovePreviewSpan) spans;
    int32_t total;
    int64_t separate_flash; /* flash ticks not explicitly stepped by the model */
    bool forward; /* representative forward-held path rather than released input */
    bool neutral_jump; /* first airborne tick of a normal-speed neutral jump */
    bool peak_jump; /* an air special: a neutral normal jump, the command on its top frame (RR_PREVIEW_JUMP_PEAK) */
    bool high_jump; /* first ascending neutral-jump tick meeting the command height */
    unsigned directional_jump; /* 1 forward, 2 back, first airborne tick */
    unsigned entry_range; /* 0 unspecified, 1 within range, 2 beyond range */
    bool wall_punch; /* fresh wall cling, after punch command, through return to cling */
    unsigned wall_action; /* sp_stick dispatch index for explicit wall scenario */
    bool corner_whiff; /* explicit stage-end camera and ordinary wall scenario */
    bool lunch_hover; /* Lunch Rush against an already hovering Magneto */
    RrMaximumFacts maximum; /* Maximum Spider's connecting route against a standing Ryu (routine_run_maximum.h) */
    bool assist_attack; /* attack portion only, after entry landing */
    bool fresh_entry; /* normal-speed fresh-round nonflight context */
    bool strike_lk; /* Commando Strike's human LK variant */
    bool immediate_release; /* release buttons after the activation tick */
    unsigned sakura_form; /* 0 unspecified, 1 normal, 2 dark */
    bool zangief_mecha; /* Iron Body form for reviewed corner entries */
    bool combo_guarded; /* prerequisite attacks connect on guard; final attack whiffs */
    unsigned air_throw_button; /* 0 unspecified, 1 HP, 2 HK; paired jumps */
    bool crouch_throw; /* down-forward HK against standing Ryu */
    RrGravFacts grav; /* Magneto's Hyper Grav: the strength shown (level), assist form, capture/release ticks */
    RrBeeFacts bee;   /* Cammy's Killer Bee Assault: the hits, the capture and the slam against a living Ryu */
    bool coil_capture; /* Carbonadium Coil capture scenario (move_preview_coil.c) */
    VEC(MovePreviewCountdown) countdowns;
    VEC(MovePreviewShot) shots;       /* one per shot the move spawns; ticks past total are the tail */
    VEC(MovePreviewPos) fighter_pos;  /* the fighter after each pass of the move, on the first preview tick of its call */
    int32_t tail;  /* preview ticks after total on which a shot is still alive; 0 without one */
    /* shots, fighter_pos and tail come from the anchored run when shots_anchor is MOVE_PREVIEW_SHOTS_ANCHORED; every
     * other field always comes from the ordinary run. why: interned, NULL when not tried. */
    int shots_anchor;
    const char *shots_anchor_why;
} MovePreview;

typedef enum {
    MOVE_PREVIEW_MODELED,
    MOVE_PREVIEW_MISSING_RECIPE,
    MOVE_PREVIEW_CONTEXT_REQUIRED,
    MOVE_PREVIEW_INTERPRETER_FAILED
} MovePreviewStatus;

/* The ordinary ground entries in the Throws tree have no GenRow.
 * button=1 HP, 2 HK; catch_no is the actual tree's masked catch number.
 * Representative forward throw, close neutral grounded Ryu, no escape. */
MovePreviewStatus move_preview_build_ground_throw(const char *repo_root, const char *source_root,
                                                 const FdPlDatCharData *data, int64_t catch_no,
                                                 unsigned button, MovePreview *out, char **reason);
MovePreviewStatus move_preview_build_extra_throw(const char *repo_root, const char *source_root,
                                                const FdPlDatCharData *data, const GenRow *row,
                                                MovePreview *out, char **reason);
void move_preview_free(MovePreview *p);
/* Compress consecutive visits to the same runtime row (not merely sprite).
 * A return to a row after another row is a separate span. False on incomplete
 * or invalid trace; never return a plausible-looking partial timeline. */
bool move_preview_from_run(const FdPlDatCharData *data, const RrRoutineRun *run,
                           int64_t freeze, MovePreview *out);
/* One complete modeled path for the row's input/stance/version. source_root
 * may be the editor's staged source mirror. On refusal *reason is owned. */
MovePreviewStatus move_preview_build_status(const char *repo_root, const char *source_root,
                                           const FdPlDatCharData *data, const GenRow *row,
                                           MovePreview *out, char **reason);
bool move_preview_build(const char *repo_root, const char *source_root,
                        const FdPlDatCharData *data, const GenRow *row,
                        MovePreview *out, char **reason);
MovePreviewStatus move_preview_build_editor_status(const char *repo_root, const char *source_root,
                                                  const FdPlDatCharData *data, const EdMove *move,
                                                  MovePreview *out, char **reason);
/* move_preview_coil.c: Omega Red's Carbonadium Coil rows (Specials LP/HP,
 * air LK/HK, the assist) through the capture scenario sc (routine_run_coil.h)
 * instead of the whiff. The ordinary build is unchanged. */
struct RrCoilScenario;
extern _Thread_local const struct RrCoilScenario *move_preview_coil_request;
MovePreviewStatus move_preview_build_coil(const char *repo_root, const char *source_root,
                                         const FdPlDatCharData *data, const EdMove *move,
                                         const struct RrCoilScenario *sc, MovePreview *out, char **reason);
/* 0-based tick. NULL outside the modeled timeline. */
const MovePreviewSpan *move_preview_at(const MovePreview *p, int64_t tick);

#endif
