/*
 * training_resync.h  Resync points for a .mvc2t session: the game state at a recorded check, kept where the log does
 * not reproduce it, so playback goes on from the recorded state instead of showing a desync
 *
 * The state is an image of what trsess_hash covers: the emulated RAM, then the game program's .data and .bss, in 4096
 * byte pages (the three regions each padded to whole pages), then one page of port state the game's results depend on
 * but the hash leaves out (the nlmath random word). A word of .data or .bss that is a library handle (host_handles.c)
 * is stored as 0 and kept as it is live when an image is applied.
 */

#ifndef TRAINING_RESYNC_H
#define TRAINING_RESYNC_H

#include <stdint.h>

/* On the recording now active (trsess_rec_begin), starts a journal at `path`: the state now, then one record per
   recorded check (same index as the recording's checks). 1 if it started, 0 if not (no recording, or no file) */
int trsess_rec_journal(const char* path);

/* Re-runs the session at `path` through the playback engine. At each check that does not match, loads the recorder's
   state there (from the journal) and keeps it as a resync point; the points are written into the file (version 4).
   Returns the number of points written (0: it matched throughout and the file is unchanged), -1 on failure (no
   journal, the file cannot be read or written, or a mismatch the journal could not put right). It does not delete the
   journal: the caller does (a test seals twice from one journal). */
int trsess_seal(const char* path, const char* journal_path);

/* The `--session-seal <session> --journal <journal>` mode: seals, deletes the journal when it did, and logs
   `SESSION_SEAL PASS points=N` or `SESSION_SEAL FAIL`. 0 if sealed, 1 if not (the journal stays) */
int trsess_seal_cli(const char* path, const char* journal_path);

/* `--session-playcheck <session>`: plays the session through the playback engine as it is (with its resync points, if
   it has any) and logs `SESSION_PLAYCHECK PASS mismatches=0 resyncs=N` or `FAIL`. 0 if it played with no mismatch.
   --session-verify re-simulates the input log instead, which a session that needed points does not survive */
int trsess_playcheck_cli(const char* path);

/* After a session was saved with a journal: starts that mode as a process of its own (hidden, no focus, its own log
   seal.log beside the session), not waited for. Not started in a test run unless MVC2_SEAL_AFTER=1, nor on a system
   without it. 1 if started */
int trsess_seal_spawn(const char* session_path, const char* journal_path);

/* the recorder's side (training_rec.c) */
int  trrs_journal_active(void);
/* the recording pushed check number `check`, at input frame `frame`: keeps the state it hashed */
void trrs_journal_note(uint32_t check, uint32_t frame);
/* closes the journal; the file stays if `keep`, and is deleted if not (or if a write failed) */
void trrs_journal_close(int keep);

/* the playback engine's hook for a training session (PB_SOURCE.resync): loads the state of check `check` from the
   session's resync points, or while sealing from the journal; 1 if the state it loaded hashes to `want` */
int  trrs_resync(uint32_t check, uint32_t frame, uint64_t want);
/* frees what playback keeps for it; called when the session closes */
void trrs_play_free(void);

#endif
