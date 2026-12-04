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
    int8_t atck; /* RrShotTick.atck: the work's atck_flag is nonzero (1), zero (0), not known (-1) */
} MovePreviewShotTick;
typedef struct {
    const char *stem, *set_func, *why;  /* interned; set_func and why may be NULL */
    int32_t first_tick, last_tick;      /* 0-based preview ticks, inclusive */
    RrShotEnd end;
    VEC(MovePreviewShotTick) ticks;
} MovePreviewShot;
/* The fighter on one preview tick; dir: its disp_dir, -1 when not known. */
typedef struct { int32_t tick; bool x_known, y_known; float x, y; int dir; } MovePreviewPos;

/* The dummy of a preview (stage 2 of the projectiles view): a standing Ryu in front of the attacker, against which the
 * shots' attack boxes are tested. Mark only: it never moves or reacts. Asked for with move_preview_dummy_request or
 * move_preview_build_editor_status_dummy; a preview built without it has no dummy and no contacts. The dummy and the
 * contacts come from the same run as the shots (MovePreview.shots_anchor says which); the fighter's spans, total and
 * countdowns are always the ordinary run's. */
typedef struct {
    bool requested;  /* the build was asked for a dummy */
    bool from_run;   /* the shots, contacts and dummy are those of a run that had it (false: the ordinary run's, why says why) */
    bool placed;     /* x, y and dir are meaningful: the attacker's start x and facing were held */
    bool tested;     /* some shot pass was tested against its boxes, so a contact could have been found */
    float distance;  /* D as asked, game units in front of the attacker's start x (negative: behind) */
    float x, y;      /* where it stands (y 0, the ground) */
    int dir;         /* its disp_dir, facing the attacker; -1 when not placed */
    int32_t row, box_no; /* Ryu's standing animation: its first row, and the one frame box all its rows share; -1 when not loaded */
    const char *why; /* interned; why there is no dummy run or it could not be placed or tested; NULL when all went well */
} MovePreviewDummy;
/* One contact (RrShotContact on the preview's clock): tick is a preview tick (0-based, as MovePreviewShotTick.tick), shot
 * the index in MovePreview.shots. attack_slot 1 is the frame box's atck_box and 2 its atck_box2, attack_box the number in
 * the attacker's hit box table; body_slot 1..4 is the dummy's body_box0..3 and body_box the number in Ryu's table. owner:
 * the game also tells the fighter of the hit (HIT_OWNER); the run does not. */
typedef struct { int32_t tick, shot, attack_slot, attack_box, body_slot, body_box; bool owner; } MovePreviewContact;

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
    /* With a dummy asked for: the dummy, and its contacts in tick order. A shot that vanishes on its hit has its track end
     * there (end RR_SHOT_FREED at the tick its own code frees it, after the contact tick); a shot the run cannot follow after
     * the hit ends RR_SHOT_LOST with the reason. Shot tracks are byte-equal to a preview without the dummy up to each
     * shot's first contact. */
    MovePreviewDummy dummy;
    VEC(MovePreviewContact) contacts;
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
/* A shot that can hit: on one of its ticks the work's atck_flag is nonzero (the game's own test, src/hit.c:64), or, on a
 * tick where atck_flag is not known, its frame box has an attack box (atck_box, or atck_box2 when it is set: the boxes
 * routine_run_contact.c tests against the dummy). A spark, trail, picture or web line (every pls work the runner meets)
 * leaves atck_flag 0. The flag goes first because the run does not always step a shot's animation: Beat Plane's arms
 * (shl1c_08) stay on a row with frame box 0 although they hit. data: the attacker's, whose frame boxes the shot's box_no
 * index; NULL skips the box test. */
bool move_preview_shot_attacks(const MovePreviewShot *s, const FdPlDatCharData *data);
/* The preview has a projectile: one of its shots can hit (move_preview_shot_attacks). Only such a move gets the shots'
 * stage in the editor's preview window (the user's ruling of 2026-12-04: only real projectiles count). */
bool move_preview_has_projectile(const MovePreview *p, const FdPlDatCharData *data);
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
/* The dummy request (read by the ordinary preview build in move_preview_build_status; the throw, combo and coil paths do not
 * take it and report why in dummy.why): when non-NULL the build runs the shots against
 * a dummy distance game units in front of the attacker's start x (negative: behind; not finite: the default). Per thread,
 * as move_preview_coil_request. */
typedef struct { float distance; } MovePreviewDummyRequest;
extern _Thread_local const MovePreviewDummyRequest *move_preview_dummy_request;
/* The default distance between the dummy and the attacker: the distance between the two fighters at the start of a round,
 * -DOT_X( 128 ) and DOT_X( 128 ) in pl_start_pos_tbl (src/pl_data_tbl.c:150-152), 2 * 128 * 1.6666666 = 426.66666. */
float move_preview_dummy_default_distance(void);
/* move_preview_build_editor_status with a dummy at distance (move_preview_dummy_request set for the call). */
MovePreviewStatus move_preview_build_editor_status_dummy(const char *repo_root, const char *source_root,
                                                        const FdPlDatCharData *data, const EdMove *move, float distance,
                                                        MovePreview *out, char **reason);
/* 0-based tick. NULL outside the modeled timeline. */
const MovePreviewSpan *move_preview_at(const MovePreview *p, int64_t tick);

#endif
