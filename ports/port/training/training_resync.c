/*
 * training_resync.c  Resync points: the recorder's journal and the seal (see training_resync.h)
 */

#include "training_resync.h"

/* stub: the journal is not written yet */
int trsess_rec_journal(const char* path) {
    (void)path;
    return 0;
}

/* stub: the seal is not built yet */
int trsess_seal(const char* path, const char* journal_path) {
    (void)path;
    (void)journal_path;
    return -1;
}
