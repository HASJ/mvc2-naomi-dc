#ifndef MVC2TOOLS_ROUTINE_RUN_CONTACT_H
#define MVC2TOOLS_ROUTINE_RUN_CONTACT_H

#include "routine_run.h"

/* Collision-only result: no damage, capture or hitstop is implied. */
typedef struct {
    int64_t attack_box, body_box, body_kind;
    float overlap_y;
} RrContact;

/* Evaluate the two explicit live poses using hit.c:105-177,230-262.
 * An unknown pose or invalid index is an error, not a miss. */
RrStatus rr_contact_boxes(RrMachine *m, RrWork *attacker, RrWork *victim,
                          const FdPlDatCharData *ad, int64_t af,
                          const FdPlDatCharData *vd, int64_t vf,
                          RrContact *out);

#endif
