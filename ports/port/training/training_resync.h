/*
 * training_resync.h  Resync points for a .mvc2t session: the game state at a recorded check, kept where the log does
 * not reproduce it, so playback goes on from the recorded state instead of showing a desync
 */

#ifndef TRAINING_RESYNC_H
#define TRAINING_RESYNC_H

/* On the recording now active (trsess_rec_begin), starts a journal at `path`: the state now, then one record per
   recorded check (same index as the recording's checks). 1 if it started, 0 if not (no recording, or no file) */
int trsess_rec_journal(const char* path);

/* Re-runs the session at `path` through the playback engine. At each check that does not match, loads the recorder's
   state there (from the journal) and keeps it as a resync point; the points are written into the file (version 4).
   Returns the number of points written (0: it matched throughout and the file is unchanged), -1 on failure. It does
   not delete the journal: the caller does (a test seals twice from one journal). */
int trsess_seal(const char* path, const char* journal_path);

#endif
