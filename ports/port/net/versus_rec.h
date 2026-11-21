/*
 * versus_rec.h  Recording of local versus matches started from the game's own menu (Dreamcast)
 *
 * A replay has to start from the canonical boot to play back exactly. When a versus match reaches the character
 * select and nothing is recording, the port boots canonically into the same versus select and records from there;
 * the player sees a short pause on the select screen. Each match is its own .mvc2r (in the replays folder, named
 * local_<date_time>.mvc2r): the file ends when the game is back at the select, or leaves versus, and the next select
 * starts the next file. Netplay, replays, session playback and training are left alone. Off in headless test runs
 * unless MVC2_RECORD_LOCAL=1, since the reboot would change a scripted run's flow.
 */

#ifndef VERSUS_REC_H
#define VERSUS_REC_H

void versus_rec_before_frame(void);     /* may reboot canonically and begin a recording; takes this frame's input */
void versus_rec_after_frame(void);      /* the frame's chapters, and the match's end */
void versus_rec_stop(void);             /* quit or a game switch: keeps a match that was fought */
int  versus_rec_active(void);
int  versus_rec_run_check_cli(void);    /* --versus-rec-check */

#endif
