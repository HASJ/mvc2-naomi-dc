/* test_sign_patch: the functions of the former tools/sign_patch_manifest.py (deleted after bd9d7e3; no Python test covered it). The Ed25519 cases are
 * RFC 8032's tests 1 and 3 (secret, public key and signature as the RFC prints them), which the Python gives too, and a
 * made-up seed whose values the Python gave once (handoff/py/sign_patch_ref.py). The manifest case is a small folder made
 * here, with a dll of "abc" and a disc folder of two files. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sign_patch.h"
#include "test.h"
#include "util.h"

void suite_sign_patch(void);

typedef struct {
    const char *seed, *msg, *pk, *sig;
} EdCase;

static const EdCase ED[] = {
    {"9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", "",
     "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a",
     "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"},
    {"c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7", "af82",
     "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025",
     "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a"},
    {"4ccd089b28ff96da9db6c2abf2b0e4bd0e7a2c5f1d6a0e2b3c4d5e6f708192a3", "72",
     "cb9c0b1728b3e3b5942d5da1e19ba6d456e558bef0a499df1d101e1bac2b252c",
     "37ef5d0ec61585e92364caa1ddf311e8296bf90c798823905b666ee389fc8fb85e073e6ab196b2ae986527064e7dc9a51ad62566bb14ecb8ca31bcdcf13aaa07"},
};

static void hex_of(const uint8_t *b, size_t n, char *out)
{
    for (size_t i = 0; i < n; i++) snprintf(out + 2 * i, 3, "%02x", b[i]);
}

static void test_ed25519(void)
{
    for (size_t i = 0; i < sizeof ED / sizeof ED[0]; i++) {
        uint8_t *seed, *msg, pk[32], sig[64];
        size_t ns, nm;
        char *err = NULL, hex[129];
        CHECK(sign_patch_fromhex(ED[i].seed, &seed, &ns, &err));
        CHECK(sign_patch_fromhex(ED[i].msg, &msg, &nm, &err));
        CHECK_INT_EQ(ns, 32);
        sign_patch_pubkey(seed, pk);
        hex_of(pk, 32, hex);
        CHECK_STR_EQ(hex, ED[i].pk);
        sign_patch_sign(seed, msg, nm, sig);
        hex_of(sig, 64, hex);
        CHECK_STR_EQ(hex, ED[i].sig);
        free(seed);
        free(msg);
    }
}

static void test_format_and_fromhex(void)
{
    uint8_t *pk, *b;
    size_t n;
    char *err = NULL, *c;
    CHECK(sign_patch_fromhex(ED[0].pk, &pk, &n, &err));
    c = sign_patch_format_c_pubkey(pk);
    CHECK_STR_EQ(c, "    0xd7, 0x5a, 0x98, 0x01, 0x82, 0xb1, 0x0a, 0xb7,\n"
                    "    0xd5, 0x4b, 0xfe, 0xd3, 0xc9, 0x64, 0x07, 0x3a,\n"
                    "    0x0e, 0xe1, 0x72, 0xf3, 0xda, 0xa6, 0x23, 0x25,\n"
                    "    0xaf, 0x02, 0x1a, 0x68, 0xf7, 0x07, 0x51, 0x1a,");
    free(c);
    free(pk);
    /* bytes.fromhex: whitespace between pairs, both cases; the two ValueErrors */
    CHECK(sign_patch_fromhex(" 0A ff\n", &b, &n, &err));
    CHECK_INT_EQ(n, 2);
    CHECK_INT_EQ(b[0], 0x0a);
    CHECK_INT_EQ(b[1], 0xff);
    free(b);
    CHECK(!sign_patch_fromhex("zz", &b, &n, &err));
    CHECK_STR_EQ(err, "ValueError: non-hexadecimal number found in fromhex() arg at position 0");
    free(err);
    CHECK(!sign_patch_fromhex("abc", &b, &n, &err));
    CHECK_STR_EQ(err, "ValueError: fromhex() arg must contain an even number of hexadecimal digits");
    free(err);
}

static void test_manifest(void)
{
    char *dir = util_path_join(test_tmp(), "sign_patch"), *p, *text = NULL, *err = NULL, sha[65];
    char *sub = util_path_join(dir, "disc/s");
    util_mkdirs(sub);
    p = util_path_join(dir, "dc_game.dll");
    CHECK(util_write_bytes(p, "abc", 3));
    free(p);
    p = util_path_join(dir, "disc/s/b.bin");
    CHECK(util_write_bytes(p, "", 0));
    free(p);
    p = util_path_join(dir, "disc/a.bin");
    CHECK(util_write_bytes(p, "abc", 3));
    free(p);
    CHECK(sign_patch_manifest_text(dir, "id-1", &text, sha, &err));
    CHECK_STR_EQ(sha, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK_STR_EQ(text, "{\n"
                       "  \"disc_files\": [\n"
                       "    {\n"
                       "      \"name\": \"a.bin\",\n"
                       "      \"sha256\": \"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\",\n"
                       "      \"size\": 3\n"
                       "    },\n"
                       "    {\n"
                       "      \"name\": \"s/b.bin\",\n"
                       "      \"sha256\": \"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\",\n"
                       "      \"size\": 0\n"
                       "    }\n"
                       "  ],\n"
                       "  \"dll_name\": \"dc_game.dll\",\n"
                       "  \"dll_sha256\": \"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\",\n"
                       "  \"dll_size\": 3,\n"
                       "  \"patch_id\": \"id-1\"\n"
                       "}\n");
    free(text);
    p = util_path_join(dir, "disc/s");
    CHECK(!sign_patch_manifest_text(p, "x", &text, sha, &err));
    CHECK(err && !strncmp(err, "FileNotFoundError: Missing ", 27));
    free(err);
    free(p);
    free(sub);
    free(dir);
}

void suite_sign_patch(void)
{
    test_ed25519();
    test_format_and_fromhex();
    test_manifest();
}
