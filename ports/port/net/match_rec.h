/*
 * match_rec.h  What a recorder of one match at a time shares, for local versus (versus_rec.c) and netplay (ggpo_glue.c)
 *
 * A replay has to start from the canonical boot to play back exactly. A session boots canonically once and keeps the
 * state from just before a match's start (the kit); each match then loads it, starts versus with its seed and gets the
 * carried state (the options, each side's record, a pending rematch) back. A match is over when a fight has been seen
 * and the game is back at the select (REMATCH, CHARACTER SELECT), or when the game leaves versus (QUIT, another mode).
 * Filing is the replay store's: a set's folder.
 */

#ifndef MATCH_REC_H
#define MATCH_REC_H

#include <stddef.h>
#include <stdint.h>
#include "mvc2_match_api.h"
#include "savestate.h"

#define MATCH_HOME_VERSUS   1u      /* HOME_VERSUS in include/system.h */
#define MATCH_HOME_TRAINING 2u      /* HOME_TRAINING */
#define MATCH_TASK_GAME     2u      /* the game task: its selects and fights */
#define MATCH_CANON_TIME    946684800LL

/* the canonical boot's state before a match starts, kept for the session's later matches: one boot per session */
typedef struct MATCH_KIT {
    SAVESTATE* ready;
    int  restarts;          /* host_restart_count() when it was taken */
    char patch[32];
    int  boots;             /* canonical boots done, for the checks */
} MATCH_KIT;

/* the game's state for the recorder: 1 when the game answers (an older patch fills less of it) */
int  match_rec_info(MVC2_MATCH_INFO* mi);

void match_kit_drop(MATCH_KIT* k);
/* the canonical state before the match's start: a boot the first time in a session, the kept snapshot after. 0: the
   boot failed */
int  match_kit_reach(MATCH_KIT* k, const char* patch_id);
/* the session is over. Left for the menus (to_menu: QUIT, another mode) the caller starts the game again normally
   (this returns 1): the canonical boot read no memory card, forced the unlocks and fixed the clock. Otherwise (a
   quit, a game switch) only the canonical clock and unlocks are turned off */
int  match_kit_end_session(MATCH_KIT* k, int to_menu);

/* a match begins: the kit's state, versus started with the seed at the select, the carried state applied. 0: the
   canonical boot failed, or the carry is one the game cannot have (nothing of it is written) */
int  match_rec_start_state(MATCH_KIT* k, const char* patch_id, uint32_t seed, const uint8_t* carry, uint32_t carry_len);

enum { MATCH_END_NONE = 0, MATCH_END_SELECT = 1, MATCH_END_LEFT = 2 };
/* whether the match is over in this state, given whether a fight has been seen in it */
int  match_rec_end_kind(const MVC2_MATCH_INFO* mi, int seen_fight);

/* the recording ends. A match that was fought gets its players' IDs and names, is saved and, when file_it, filed in
   its set's folder (path: where it was written, then where it is). Not fought: nothing worth keeping, and nothing is
   saved. 1 when a replay was saved */
int  match_rec_save(int fought, const char id[2][16], const char name[2][32], int file_it, char* path, size_t cap);

#endif
