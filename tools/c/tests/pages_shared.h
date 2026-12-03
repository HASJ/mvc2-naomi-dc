/* The pages that the pages suites share: every character's page is made once per process of tools_c_tests, by the first
 * suite that asks for any page, and kept until the run ends. test_pages_generated.c holds the store.
 *
 * The store is filled by one run of the built gen_movelists (`--dump-pages <test_tmp>/store_<pid>_<tick> --no-measured`, its
 * default parallel --jobs, hidden), loaded with the page reader: the pages are what gen_movelists builds with no measured file
 * merged (the repository's default disc, the routine run on). The folder is this process's own (its id and tick), so two runs
 * never share it, and it is removed once the pages are loaded. Nothing is built in the runner's own process. A run that
 * cannot start, times out (10 minutes) or ends with any code but 0 and 1 leaves no character a page; one that ends with 1
 * (jobs failed) has the pages on disk loaded, and a character with no page file or a "generation failed" page has none.
 * The failure is printed and every suite that asks for a page it lacks fails a check. The load-balance times of
 * gen_movelists (char_XX.ms) are kept in <build>/suite_times/gen_ms/, also under --no-times; each is written to a
 * temporary name and moved over the old one, so runs at once never read half a file. Only the page
 * is kept, not the character's data or catalog: the 32-bit runner holds 59 pages. A suite that changes a page (a merge
 * of measurements) takes a copy. */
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
/* A fresh build of the page of cid, made in process as gen_movelists builds a page but not kept, for a case that has set a test
 * override of a reader: checks that the row mid computes hit and blk. The caches are cleared before and after. */
void pages_shared_check_fresh_row(int cid, const char *mid, const char *hit, const char *blk);

#endif
