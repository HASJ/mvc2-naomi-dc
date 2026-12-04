#ifndef MVC2TOOLS_ROUTINE_RUN_CONTACT_H
#define MVC2TOOLS_ROUTINE_RUN_CONTACT_H

#include "routine_run.h"

/* Collision-only result: no damage, capture or hitstop is implied. attack_slot is 1 for the frame box's atck_box and 2
 * for its atck_box2 (0 without a contact); body_kind is hit.c's hit_box_no, 1..4 for body_box0..3. */
typedef struct {
    int64_t attack_box, body_box, body_kind;
    float overlap_y;
    int attack_slot;
} RrContact;

/* Evaluate the two explicit live poses using hit.c:105-177,230-262.
 * An unknown pose or invalid index is an error, not a miss. */
RrStatus rr_contact_boxes(RrMachine *m, RrWork *attacker, RrWork *victim,
                          const FdPlDatCharData *ad, int64_t af,
                          const FdPlDatCharData *vd, int64_t vf,
                          RrContact *out);

/* A work's place for the overlap test: pos.x, pos.y, scale.x, scale.y and disp_dir (0 or 1). */
typedef struct { float x, y, sx, sy; int64_t dir; } RrContactPose;

/* The same test on explicit poses (no machine, no error state): hit.c:105-177,230-262 for the attacker's frame box af in
 * ad and the victim's frame box vf in vd. Returns false when a frame box or a box number is out of range (a corrupt
 * table is not a miss); *out is zeroed first and holds no contact (body_kind 0) for a miss. */
bool rr_contact_poses(const RrContactPose *a, const RrContactPose *b, const FdPlDatCharData *ad, int64_t af,
                      const FdPlDatCharData *vd, int64_t vf, RrContact *out);

#endif
