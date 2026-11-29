#ifndef MVC2_APP_TEST_JOURNAL_H
#define MVC2_APP_TEST_JOURNAL_H

#include "app.h"

/* An immutable original for every temporary write, with an atomically published manifest.
 * All paths recorded by the manifest are relative to the repository. A missing original
 * is recorded explicitly; a missing payload for an existing original is a recovery error. */
typedef struct AppTestBackup TestJournal;
char *test_journal_path(const App *app);
bool test_journal_pending(const App *app);
TestJournal *test_journal_open(const App *app, bool create);
const char *test_journal_dir(const TestJournal *j);
void test_journal_record(TestJournal *j, const char *path);
void test_journal_replace(TestJournal *j, const char *from, const char *to);
bool test_journal_restore(TestJournal *j, bool sources_only, char **error);
void test_journal_free(TestJournal *j);

#endif
