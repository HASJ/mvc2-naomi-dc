/*
 * training_archive.h  The character data a training session ran on, kept by content
 *
 * The move editor changes PLxx_DAT.BIN in the disc folder, and the patch id does not cover them (it hashes the
 * game's .c and .h files). A session records the id of a snapshot of those files, taken when it starts; the files are
 * kept once each by SHA-256, and the snapshot is mounted in front of the disc for the session and for its
 * re-simulation, so the session plays back on the data it was recorded on.
 *
 *   <root>/blobs/<sha256>            one file's bytes
 *   <root>/sets/<id>.txt             "name sha256 size" per file; the id is 16 hex of the SHA-256 of that text
 *   <root>/mount/<id>/<name>         the set laid out as a folder (hard links to the blobs) for the disc overlay
 */

#ifndef TRAINING_ARCHIVE_H
#define TRAINING_ARCHIVE_H

#define TRA_ID_LEN 16

void tra_set_root(const char* root);    /* default "archive", next to the replays */
int  tra_enabled(void);                 /* MVC2_ARCHIVE=0 turns the archive off */

/* The ids are TRA_ID_LEN characters and a NUL. An id of "" means nothing was archived (off, or no such files). */
int  tra_snapshot(char* id);                            /* from the disc the game reads */
int  tra_snapshot_dir(const char* dir, char* id);       /* from a folder (the checks) */
int  tra_mount(const char* id);                         /* lays the set out and puts it in front of the disc */
void tra_unmount(void);
int  tra_count_blobs(void);                             /* for the checks */

#endif
