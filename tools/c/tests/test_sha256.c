/* Tests of lib/sha256: the digests are hashlib.sha256(...).hexdigest() of Python 3.15 (handoff/py/sha_proc_expect.py). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sha256.h"
#include "test.h"
#include "util.h"

void suite_sha256(void);

static void check_hex(const void *data, size_t len, const char *want)
{
    char hex[65];
    sha256_hex_of(data, len, hex);
    CHECK_STR_EQ(hex, want);
}

/* (i * 7 + 3) & 0xff, the bytes of the length cases */
static unsigned char *pattern(size_t n)
{
    unsigned char *b = util_xmalloc(n ? n : 1);
    for (size_t i = 0; i < n; i++) b[i] = (unsigned char)((i * 7 + 3) & 0xFF);
    return b;
}

void suite_sha256(void)
{
    static const struct {
        size_t len;
        const char *hex;
    } lens[] = {
        {55, "e7313d333c272e639f790978283f9eb392e843d0f29b7016828bb1daa4aac70b"},
        {56, "4324d65f3c103567f5589c710bc08f8523f929a9272e3af36fc968e52abc6c27"},
        {63, "81c80242132f230c3bd41b3e63bbcff16107339549214a99614ff26664625055"},
        {64, "39e3d7b6b5d075d37d053ad89b24b41bef4f3c29760c84447cab3f3be1882241"},
        {65, "aacca6ff74fdbb296d165a45cecfa04e5127bc008770fbbdd48006f2d2fae95e"},
        {1u << 20, "172c15dc2e12b50e523d8e657cbe7fbb11c1053252bbf1e1431077d57d8128fd"},
    };
    char *million = util_xmalloc(1000000);
    memset(million, 'a', 1000000);

    /* the standard vectors (FIPS 180-4 examples) and the empty input */
    check_hex("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    check_hex("", 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    check_hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56,
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    check_hex("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopqklmnopqrlmnopqrsmnopqrstnopqrstu",
              112, "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1");
    check_hex(million, 1000000, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    free(million);

    /* the lengths around the padding's edge, and one megabyte */
    for (size_t k = 0; k < sizeof lens / sizeof lens[0]; k++) {
        unsigned char *b = pattern(lens[k].len);
        check_hex(b, lens[k].len, lens[k].hex);
        /* the same bytes fed in uneven pieces give the same digest */
        {
            Sha256 c;
            unsigned char d[32];
            char hex[65];
            size_t at = 0, step = 1;
            sha256_init(&c);
            while (at < lens[k].len) {
                size_t n = lens[k].len - at < step ? lens[k].len - at : step;
                sha256_update(&c, b + at, n);
                at += n;
                step = step * 3 + 1;
            }
            sha256_final(&c, d);
            sha256_hex(d, hex);
            CHECK_STR_EQ(hex, lens[k].hex);
        }
        free(b);
    }

    /* a file: the megabyte written out and read back in 65536-byte chunks; a missing file fails with its error */
    {
        char *path = util_path_join(test_tmp(), "sha256_mb.bin");
        char *missing = util_path_join(test_tmp(), "sha256_no_such_file.bin");
        unsigned char *b = pattern(1u << 20);
        char hex[65];
        unsigned long werr = 0;
        CHECK(util_write_bytes(path, b, 1u << 20));
        CHECK(sha256_file(path, hex, &werr));
        CHECK_STR_EQ(hex, "172c15dc2e12b50e523d8e657cbe7fbb11c1053252bbf1e1431077d57d8128fd");
        CHECK(!sha256_file(missing, hex, &werr));
        CHECK_INT_EQ(werr, 2);
        remove(path);
        free(b);
        free(path);
        free(missing);
    }
}
