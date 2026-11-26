/* Tests of art_gdip.c: each art file built in memory equals the tracked file under the root, byte for byte. The tracked
 * files are what the former tools/dm0c_netplay_art.ps1 (deleted after 8441df9) and the former tools/sel_label_art.ps1
 * (deleted after 8441df9) wrote when they were committed, and on 2026-11-26 the former scripts, run on this machine,
 * wrote them again unchanged. A newer Arial or GDI+ can change that; then both the programs and these tests give a new
 * file. The tests skip with a note when GDI+ has no Arial or the disc files are missing. */
#include <stdio.h>
#include <string.h>

#include "art_gdip.h"
#include "test.h"
#include "util.h"

void suite_art(void);

static void check_equal_file(const char *text, const char *rel)
{
    char *path = util_path_join(test_root(), rel);
    size_t len = 0;
    unsigned char *want = util_read_bytes(path, &len);
    CHECK(want != NULL);
    if (want) {
        CHECK_INT_EQ(strlen(text), len);
        if (strlen(text) == len) CHECK_MEM_EQ(text, want, len);
    }
    free(want);
    free(path);
}

static void test_dm0c(void)
{
    char *disc = art_gdip_find_disc(test_root());
    char *text, *err = NULL;
    if (!disc) {
        printf("note: test_art skipped dm0c_netplay_art: no DM0CPOL.BIN under ports/build-dist/disc, ports/dist/disc or disc\n");
        return;
    }
    text = art_gdip_dm0c_netplay(disc, NULL, &err);
    if (!text && err && !strncmp(err, "Could not find", 14)) {
        printf("note: test_art skipped dm0c_netplay_art: %s\n", err);
    } else {
        CHECK(text != NULL);
        if (text) check_equal_file(text, "src/dc/dm0c_netplay_art.h");
    }
    free(text);
    free(err);
    free(disc);

    /* a folder without the disc files gives the former script's message */
    text = art_gdip_dm0c_netplay(test_tmp(), NULL, &err);
    CHECK(text == NULL);
    CHECK(err && !strncmp(err, "Could not find DM0CPOL.BIN and DM0CTEX.BIN (checked '", 52));
    free(err);
}

static void test_sel_label(void)
{
    char *c_text = NULL, *h_text = NULL;
    art_gdip_sel_label(NULL, &c_text, &h_text);
    check_equal_file(c_text, "src/sel_label_art.c");
    check_equal_file(h_text, "include/sel_label.h");
    free(c_text);
    free(h_text);
}

void suite_art(void)
{
    if (!art_gdip_has_family("Arial")) {
        printf("note: test_art skipped: GDI+ finds no Arial\n");
        return;
    }
    test_dm0c();
    test_sel_label();
}
