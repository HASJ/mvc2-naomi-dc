/*
 * replay_store.h  the replay folders: a folder per pair of players, and in it a folder per set
 *
 *   replays/<P1> vs <P2>/<YYYY-MM-DD_HHMMSS>_<id>/<YYYY-MM-DD_HHMMSS>_<id>.mvc2r
 *
 * A set's folder is named after its first match. The stamp is when the match began, in local time; the id is the
 * server's R-xxxxxxxx for a downloaded replay, or else the first 8 hex digits of the file's SHA-256. Which set a
 * match goes on is replay_set_continues(), the rule the replay list groups by. The replays/training folder (training
 * sessions of builds before 2026-12-04) is not replays and is never touched: only folders whose names hold " vs " are pair folders.
 */

#ifndef REPLAY_STORE_H
#define REPLAY_STORE_H

#include <stddef.h>

/* the folder replays are filed under: NULL or "" gives back the default, <config>/replays (the checks use another) */
void        replay_store_set_root(const char* dir);
const char* replay_store_root(void);

/* moves the replay at path into its set's folder. 1: out gets where it is now (an equal file already filed there:
   path is removed and out is that file); 0: it could not be read or moved, and stays at path (out gets path) */
int replay_store_file(const char* path, char* out, size_t cap);

/* files the replays left loose at the root by older versions, oldest first; gives how many were filed */
int replay_store_migrate(void);

/* every filed replay: its path and its set folder */
typedef void (*REPLAY_STORE_VISIT)(const char* path, const char* set_dir, void* ctx);
int replay_store_visit(REPLAY_STORE_VISIT fn, void* ctx);

/* a filed replay whose id is this server id (R-xxxxxxxx): 1 and its path, or 0 */
int replay_store_find_id(const char* id, char* out, size_t cap);

int replay_store_run_check_cli(void);

#endif
