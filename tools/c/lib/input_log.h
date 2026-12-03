/* input_log: the files and folder listings that a build reads, noted as it reads them.
 *
 * A log is pushed on a per-thread stack with input_log_push; until the matching input_log_pop every note goes to
 * every log on the stack, so a page build can sit inside a larger build and both logs see its reads. With no log
 * pushed a note costs one branch and changes nothing. util_read_bytes, util_read_text, util_list_dir and
 * util_file_exists note what they read; a cache of a source file or of something parsed from one notes the path
 * again on a hit (input_log_note_file), because a hit reads nothing yet still depends on the file. A read of a file
 * that is missing is noted too: the file appearing later must make a stamp stale.
 *
 * Paths are kept absolute, with / as the separator and a lower-case drive letter, once each, and are handed out
 * sorted by byte. A folder listing is kept as the folder, the pattern and the SHA-256 of the sorted names. Two more kinds of
 * entry stand for a mass read that the build only used a little of: a tag entry (the files of a folder that hold a
 * character's tag PLxx_L) and a value entry (a number the repo index computed for a name). See gen_stamp.h. */
#ifndef MVC2TOOLS_INPUT_LOG_H
#define MVC2TOOLS_INPUT_LOG_H

#include <stdbool.h>
#include <stddef.h>

#include "util.h"

typedef struct InputLog InputLog;

/* How many logs one thread can have pushed at once. */
#define LOG_STACK_MAX 8

InputLog *input_log_new(void);
void input_log_free(InputLog *log);
/* Push log on this thread's stack (up to LOG_STACK_MAX deep; a deeper push dies) and pop the innermost one. */
void input_log_push(InputLog *log);
void input_log_pop(void);
/* How many logs are pushed on this thread, and a pop of the innermost ones down to depth: for a caller that catches a die, which can
 * leave the logs of the work it interrupted pushed. */
int input_log_depth(void);
void input_log_pop_to(int depth);
/* True when a note would be recorded: a log is pushed on this thread and notes are not suspended. */
bool input_log_active(void);
/* Suspends (true) or resumes (false) the notes of this thread, which the readers of stamps and the listing of a folder
 * for a hash use so that they do not note their own reads; returns the previous state. */
bool input_log_suspend(bool on);
/* A log that collects the reads of one piece of work and nothing else, whatever logs are pushed by the caller: begin puts
 * a new log alone on the stack with notes on, end gives the stack back as it was. The reads of the piece do not reach
 * the caller logs; the owner of the private log (a cache) notes what it wants from it afterwards. */
typedef struct {
    InputLog *stack[LOG_STACK_MAX];
    int depth;
    bool noting;
} InputLogSaved;
InputLog *input_log_private_begin(InputLogSaved *saved);
void input_log_private_end(const InputLogSaved *saved);

/* A hit of a cache of the file at path (or of a parse of it): the file is noted with the state of the first read of it by this thread
 * (input_log_note_read), so that a file edited after the cache was filled shows in the stamp; with no earlier read, its state now.
 * Relative paths are made absolute from the working directory at the time of the note. */
void input_log_note_file(const char *path);
/* A hit of a cache that was filled while the file had this size and time (input_log_file_state): the log takes that state, not
 * the thread's first state, because the content the cache serves is the content of that state. For a cache that is cleared and
 * filled again while the process runs (gen_build_timing's), whose text can be newer than the first read of the file. When the
 * log already holds a different state of the file (from this kind of note or from a read), or input_log_note_file later brings a
 * different first-read state to an entry this note made, the file gets a state no file has (size -3): a stamp or a snapshot of that log is never current.
 * A private log takes the state now, as every note does. */
void input_log_note_file_state(const char *path, long long size, unsigned long long time);
/* A read of the file at path that is about to happen (or a check of its existence). The first read of a path by this thread, with
 * a log pushed or not, keeps the state the file has then; this and every later note of the path under any log (a read, or the
 * note of a cache hit with input_log_note_file) uses that first state, never the state at the time of the note. A file edited
 * after its first read stamps as it was, so the build is repeated next time and no stale page is called current. */
void input_log_note_read(const char *path);
/* Forgets the first states: for a task that drops its caches, so that the next reads take the states of the files as they are
 * then. gen_movelists never calls it. */
void input_log_reset_states(void);
/* Forgets the first state of one path (no other): the next read of it takes the state the file has then. For a path no process cache
 * holds (every read of it is a fresh read, so the state taken at the read is never newer than the content, whatever was read before);
 * with a cache that keeps its content for the life of the process the first state is what keeps a stamp honest. */
void input_log_forget_state(const char *path);
/* Forgets the first state of every path in the folder dir or under it, and the tag scans and recent-note entries kept for them
 * (no path outside dir: a sibling such as dir_other stays). For a folder that is gone for good, as a closed stage's mirror (src_stage_close):
 * each stage reads its own new folder, so without it the table would keep the paths of every mirror the process made. On Windows
 * the folder is compared without case. */
void input_log_forget_prefix(const char *dir);
/* The number of paths whose first state the thread keeps (for the tests). */
size_t input_log_state_count(void);
/* The running program's own executable: a build made by another version of it is not the same build. */
void input_log_note_exe(void);
/* The path of the running program (as GetModuleFileName gives it) into out; false when it is not known or does not fit in cap. */
bool input_log_exe_path(char *out, size_t cap);
/* A file this build has just written: noted with the state after the write, replacing the state an earlier note of the same file
 * gave (a stamp must claim the output as the build left it). */
void input_log_note_written(const char *path);
/* The same for root/rel (a repository-relative file), without building the path when no log is pushed. */
void input_log_note_join(const char *root, const char *rel);
/* A listing of dir for pattern that returned names; NULL names lists the folder again to hash it. */
void input_log_note_dir(const char *dir, const char *pattern, const StrList *names);
/* Notes everything in from to every log on the stack: what a cache that read many files in one go (and kept the log of
 * that read) calls on a hit. */
void input_log_note_log(const InputLog *from);
/* The pattern of a cache whose entries are filled by reading files, one table (key -> log) kept beside the cache:
 *   hit:   input_log_capture_replay(&reads, key);
 *   miss:  InputLog *log = input_log_capture_begin();  ...fill...;  input_log_capture_end(&reads, key, log);
 * Everything the fill reads or hits meanwhile (the caches it calls included) goes into the entry's log and is noted again
 * at each hit. A static (zeroed) table is ready; input_log_capture_table_free empties it with the cache. */
InputLog *input_log_capture_begin(void);
void input_log_capture_end(StrMap *table, const char *key, InputLog *log);
void input_log_capture_replay(const StrMap *table, const char *key);
void input_log_capture_table_free(StrMap *table);

/* A note that a build depends on the files of dir (matching pattern) that hold the tag "PLxx_L" (xx the id as two upper-case
 * hex digits, the rest of the tag in any case): the hash is the one input_log_char_tag_scan gives.
 * The files themselves are noted by the caller (they are read, or read again on a hit). */
void input_log_note_char_tag(const char *dir, const char *pattern, int char_id, const char hash[65]);
/* Lists dir for pattern (no note), keeps the names whose text holds the tag of char_id (case-insensitive, one scan of
 * each file kept while its size and time stay), and gives their hash. tagged may be NULL. */
void input_log_char_tag_scan(const char *dir, const char *pattern, int char_id, StrList *tagged, char hash[65]);
/* A value the build took from something derived from many files (the repo index): the domain names who computes it, the
 * key what, the value as text. Recomputing it at check time with the evaluator of the domain and getting another value
 * makes a stamp stale. The first value noted for a domain and key is kept. */
typedef bool (*InputLogValueFn)(const char *key, char *out, size_t cap);
void input_log_value_register(const char *domain, InputLogValueFn fn);
bool input_log_value_compute(const char *domain, const char *key, char *out, size_t cap); /* false: no such domain */
void input_log_note_value(const char *domain, const char *key, const char *value);

/* Add everything in from to into (the entries into already has keep their first state). */
void input_log_merge(InputLog *into, const InputLog *from);

/* What is in a log, in sorted order. */
size_t input_log_file_count(const InputLog *log);
const char *input_log_file_at(const InputLog *log, size_t i);
size_t input_log_dir_count(const InputLog *log);
/* The i-th folder entry: its folder, pattern and 64 hex digits of the hash of its names. */
void input_log_dir_at(const InputLog *log, size_t i, const char **dir, const char **pattern, const char **hash);
/* Adds an entry to log itself, with no stack: a file path (its state taken now), a file with the state a stamp gave, or a folder with a hash
 * already known (a stamp read back). */
void input_log_add_file(InputLog *log, const char *path);
void input_log_add_file_state(InputLog *log, const char *path, long long size, unsigned long long time);
/* The state the log recorded for the file (norm_path as input_log_file_at gives it): the thread's first-read state of the path (or, for
 * a private log or a path no read touched, the state at the note), taken before the read that follows it. False when the log has no such file. */
bool input_log_file_recorded(const InputLog *log, const char *norm_path, long long *size, unsigned long long *time);
void input_log_add_dir_hash(InputLog *log, const char *dir, const char *pattern, const char *hash);
size_t input_log_tag_count(const InputLog *log);
/* The i-th tag entry: its folder, pattern, tag text (PLxx_L) and the 64 hex digits of the hash. */
void input_log_tag_at(const InputLog *log, size_t i, const char **dir, const char **pattern, const char **tag, const char **hash);
/* True for the tag text of a T entry: PL, two UPPER-case hex digits, _L. */
bool input_log_tag_well_formed(const char *tag);
bool input_log_add_tag(InputLog *log, const char *dir, const char *pattern, const char *tag, const char *hash); /* false: bad tag */
size_t input_log_value_count(const InputLog *log);
void input_log_value_at(const InputLog *log, size_t i, const char **domain, const char **key, const char **value);
void input_log_add_value(InputLog *log, const char *domain, const char *key, const char *value);
/* The state of a path on disk, as a stamp keeps it: a file's size and last write time (FILETIME as a 64-bit number), or
 * size -1 and time 0 when it is missing, size -2 and time 0 when it is a folder. Always one real stat: the states that are stored
 * (the first-read table, the logs, the tag scan's memo) come from it, also inside a check run. */
void input_log_file_state(const char *path, long long *size, unsigned long long *time);
/* The same, for a comparison only: inside a check run (below) the answer of the first ask of the path is given again. */
void input_log_file_state_cached(const char *path, long long *size, unsigned long long *time);
/* The hash of the names util_list_dir gives for dir and pattern, listed without a note. */
void input_log_hash_dir(const char *dir, const char *pattern, char hex[65]);
/* A check run: a caller that checks many stamps against a disk nothing changes meanwhile (gen_movelists --changed) opens a run on this
 * thread. Until input_log_check_run_end, input_log_file_state_cached, input_log_hash_dir, input_log_char_tag_scan (its folder listing
 * and the tag masks of its files) and input_log_value_compute compute each answer once and give it again for every later ask of the same
 * path, folder or value, so a file that 59 stamps hold is stat'ed once. These answers are only for comparing with a stamp: nothing is
 * stored from them (input_log_file_state, the first-read table and every log take a real stat). The answers are dropped at the end, so none
 * outlives the run. NOTHING MAY BE WRITTEN during a run (no output, no stamp, no file a stamp lists), and a change made during the run is
 * not seen by it; the other readers (util_read_bytes, util_list_dir, the notes) are not cached. Runs do not nest (a second begin is ignored, and the first end closes the run). input_log_check_run_serial is 0 outside
 * a run and a number that differs for every run inside one (for a cache of the caller that is valid for one run). input_log_stat_count
 * is how many real stats this thread has made through input_log_file_state or input_log_file_state_cached on this thread (for the tests). */
void input_log_check_run_begin(void);
void input_log_check_run_end(void);
unsigned input_log_check_run_serial(void);
unsigned long input_log_stat_count(void);
/* How many folder listings the hash and tag-scan functions have made on this thread (for the tests). */
unsigned long input_log_listing_count(void);

/* The absolute / normalised spelling of path, malloc'ed. */
char *input_log_normalize(const char *path);
/* The hash of a sorted list of names as a stamp keeps it: SHA-256 of each name followed by \n; 64 hex digits. */
void input_log_names_hash(const StrList *names, char hex[65]);

#endif
