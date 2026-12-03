/* A small test harness: CHECK macros that count checks and failures and print file:line on failure. */
#ifndef MVC2TOOLS_TEST_H
#define MVC2TOOLS_TEST_H

#include <stddef.h>
#include <stdint.h>

extern int test_checks;   /* checks run so far */
extern int test_failures; /* checks that failed so far */

void test_check(const char *file, int line, int ok, const char *expr);
void test_check_int(const char *file, int line, int64_t a, int64_t b, const char *ea, const char *eb);
void test_check_str(const char *file, int line, const char *a, const char *b, const char *ea, const char *eb);
void test_check_mem(const char *file, int line, const void *a, const void *b, size_t n, const char *ea, const char *eb);
const char *test_root(void); /* the repo root, from the MVC2_REPO_ROOT definition */
const char *test_tmp(void);  /* the scratch folder of the tests (MVC2_TEST_TMP; a top-level run's own <build>/test_tmp/r_*); it exists on return */
const char *test_build_dir(void); /* the build directory (MVC2_TEST_TMP is <build>/test_tmp); the same in every parallel child */

#define CHECK(cond) test_check(__FILE__, __LINE__, (cond) ? 1 : 0, #cond)
#define CHECK_INT_EQ(a, b) test_check_int(__FILE__, __LINE__, (int64_t)(a), (int64_t)(b), #a, #b)
#define CHECK_STR_EQ(a, b) test_check_str(__FILE__, __LINE__, (a), (b), #a, #b)
#define CHECK_MEM_EQ(a, b, n) test_check_mem(__FILE__, __LINE__, (a), (b), (n), #a, #b)

#endif
