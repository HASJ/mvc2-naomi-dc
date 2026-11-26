/* The pages that the pages suites share: every character's page is built at most once per run of tools_c_tests, by
 * the first suite that asks for it, and kept until the run ends. test_pages_generated.c holds the store.
 *
 * Each page is built as gen_movelists builds it, with no measured file merged: the repository's default disc, the
 * damage durations of Ryu's binary data as ref_damage, the bounce rules, and the routine run on. The caches of the page
 * build and the readers are cleared before and after each build, so a page built after a suite set a test override
 * cannot keep a result of that override. Only the page is kept, not the character's data or catalog: the 32-bit runner
 * holds 59 pages. A suite that changes a page (a merge of measurements) takes a copy. */
#ifndef MVC2TOOLS_TESTS_PAGES_SHARED_H
#define MVC2TOOLS_TESTS_PAGES_SHARED_H

#include <stdbool.h>

#include "gen_build.h"
#include "gen_page.h"

/* The options the pages are built with (root, ref_damage, bounce); NULL when Ryu's data cannot be loaded. */
const GenBuildOptions *pages_shared_options(void);
/* The page of character cid; NULL, with a failed check, when its build fails. */
const GenCharPage *pages_shared_page(int cid);
/* A deep copy of the page of cid (written and read back as gen_movelists --dump-pages and --pages do), which the
 * caller frees with gen_page_free; false, with a failed check, when there is no page. */
bool pages_shared_copy(int cid, GenCharPage *out);
/* The row of the page with this move_id, or NULL. */
const GenRow *pages_shared_row(const GenCharPage *page, const char *move_id);
/* Clears the caches of the page build and of the readers. */
void pages_shared_clear_caches(void);
/* A fresh build of the page of cid, built as the store builds its pages but not kept, for a case that has set a test
 * override of a reader: checks that the row mid computes hit and blk. The caches are cleared before and after. */
void pages_shared_check_fresh_row(int cid, const char *mid, const char *hit, const char *blk);

#endif
