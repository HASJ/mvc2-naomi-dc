/* gen_stamp: the stamp of a build, a text file that says which inputs it read and how they looked.
 *
 * One line per entry, fields separated by tabs, lines ended by \n, four kinds:
 *   F <path> <size> <last write FILETIME as a 64-bit number>   a file; size -1 and time 0 when it was missing,
 *                                                              size -2 and time 0 when the path is a folder
 *   D <dir> <pattern> <sha256 hex of the sorted names>         a listing of dir for the glob pattern
 *   T <dir> <pattern> <tag> <sha256 hex of the sorted names>   the files of dir matching pattern whose text holds the tag
 *                                                              (PLxx_L, xx two upper-case hex digits, the text itself in
 *                                                              any case): a build that used only those files does not
 *                                                              depend on the others. The files it read are F entries
 *                                                              of their own.
 *   V <domain> <key> <value>                                   a value the build took from something derived from many
 *                                                              files (the repo index): `repo_reach` (key <root>|<name>,
 *                                                              value the parameters the name reaches) and
 *                                                              `repo_hitwork` (the same key, value 0 or 1). Checked by
 *                                                              computing the value again from the current files.
 *   E <count>                                                  the closing line, last in the text: the number of entry
 *                                                              lines before it
 * Entries are in the order F, D, T, V and sorted inside a kind, so one input set always gives one stamp. A stamp is
 * current when it ends with the closing line, has as many entry lines as that line says (and at least one), and every
 * entry still matches the disk; a missing, unreadable, empty or cut-off stamp, a malformed line, and a V entry of a
 * domain nobody can compute, are not current. A stamp is written to a temporary file beside it and renamed over the old
 * one, so a run killed in the middle leaves the old stamp, not a part of a new one. Each kind is computed on its own by input_log_file_state (input_log_file_state_cached for the F check), input_log_hash_dir,
 * input_log_char_tag_scan and input_log_value_compute, so a snapshot can be made in memory (gen_stamp_to_text) with no
 * file. */
#ifndef MVC2TOOLS_GEN_STAMP_H
#define MVC2TOOLS_GEN_STAMP_H

#include <stdbool.h>

#include "input_log.h"

/* The stamp of log as text (malloc'ed), with the state each entry has on disk now; NULL when an entry holds a tab or a
 * newline. */
char *gen_stamp_to_text(const InputLog *log);
/* Writes that text at path (the folder is made when missing), through a temporary file in the same folder and a rename. False
 * when the file cannot be written or the text cannot be made. */
bool gen_stamp_write(const char *path, const InputLog *log);
/* True when the stamp text is well formed and every entry matches the disk. */
bool gen_stamp_text_current(const char *text);
/* True when the stamp at path is readable and every entry matches the disk. */
bool gen_stamp_current(const char *path);
/* Reads the entries of a stamp into out (the states stay in the text). False when it cannot be read or a line is
 * malformed. */
bool gen_stamp_text_read(const char *text, InputLog *out);
bool gen_stamp_read(const char *path, InputLog *out);

/* A stamp kept in memory (a character the editor keeps): the text gen_stamp_to_text gives, in the same entry format as the file.
 * gen_stamp_snapshot takes the states the log recorded (the first read of each file by this thread, see input_log.h), not the
 * states on disk now, so a file edited after the read makes it not current. NULL when the stamp cannot be made (an entry holds a
 * tab or a newline). */
typedef struct GenStamp GenStamp;
GenStamp *gen_stamp_snapshot(const InputLog *log);
/* True when every entry of the snapshot still matches the disk (the rules of gen_stamp_text_current); NULL is not current. */
bool gen_stamp_snapshot_current(const GenStamp *snap);
/* The same check in two parts, for a caller that decides the value entries (V) another way: the file, folder and tag entries
 * (GEN_STAMP_FILES) and the value entries (GEN_STAMP_VALUES). GEN_STAMP_ALL is gen_stamp_snapshot_current.
 * GEN_STAMP_FILE_STATES looks at the file (F) entries only: the cheap check of whether a log's recorded file states are still
 * the disk's. */
typedef enum { GEN_STAMP_ALL, GEN_STAMP_FILES, GEN_STAMP_VALUES, GEN_STAMP_FILE_STATES } GenStampPart;
bool gen_stamp_snapshot_current_part(const GenStamp *snap, GenStampPart part);
void gen_stamp_snapshot_free(GenStamp *snap);

/* Writes the time the checks of this thread spent (gen.changed.files, .dirs, .tags, .values, .validate: sums over every entry
 * checked, in ms) as span notes at the depth of the open spans, and starts the sums again. Nothing when MVC2_TIMING is off. */
void gen_stamp_check_spans_note(void);

#endif
