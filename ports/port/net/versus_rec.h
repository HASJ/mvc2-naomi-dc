/*
 * versus_rec.h  Recording of local versus matches started from the game's own menu (Dreamcast)
 *
 * A replay has to start from the canonical boot to play back exactly. At a session's first versus select, when
 * nothing records, the port boots canonically once into the same versus select (a short pause on the select screen)
 * and keeps the state from just before the match's start; each later match of the session loads it and starts from
 * there with no boot. The game's carried state (the options, each side's record, a pending rematch) is read before
 * the start, given back after it and kept in the file. Each match is its own .mvc2r (in the replays folder, named
 * local_<date_time>.mvc2r): the file ends when the game is back at the select or leaves versus. Leaving the game's
 * task (QUIT, another mode) ends the session, and the game starts again normally to the mode menu (the memory card,
 * clock and unlocks back). Training entered from the menu records a session the same way as --training, which ends,
 * with the same normal start, when the game leaves training. Netplay, replays and session playback are left alone.
 * Off in headless test runs unless MVC2_RECORD_LOCAL=1, since the boot would change a scripted run's flow.
 */

#ifndef VERSUS_REC_H
#define VERSUS_REC_H

void versus_rec_before_frame(void);     /* may reboot canonically and begin a recording; takes this frame's input */
void versus_rec_after_frame(void);      /* the frame's chapters, and the match's end */
void versus_rec_stop(void);             /* quit or a game switch: keeps a match that was fought */
int  versus_rec_active(void);
int  versus_rec_run_check_cli(void);    /* --versus-rec-check */

#endif
