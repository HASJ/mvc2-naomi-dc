/* sha256: see sha256.h. Use Windows CNG or the host OpenSSL library. */
#include "sha256.h"

#include <string.h>
#include "util.h"
#ifdef _WIN32
#include <windows.h>

#include <bcrypt.h>


static void need(NTSTATUS st, const char *what)
{
    if (st < 0) util_die("sha256: %s failed (0x%08lx)", what, (unsigned long)st);
}

void sha256_init(Sha256 *c)
{
    BCRYPT_ALG_HANDLE alg = NULL;
    BCRYPT_HASH_HANDLE hash = NULL;
    need(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0), "BCryptOpenAlgorithmProvider");
    need(BCryptCreateHash(alg, &hash, NULL, 0, NULL, 0, 0), "BCryptCreateHash");
    c->alg = alg;
    c->hash = hash;
}

void sha256_update(Sha256 *c, const void *data, size_t len)
{
    const unsigned char *p = data;
    while (len > 0) {
        ULONG n = len > 0x40000000u ? 0x40000000u : (ULONG)len;
        need(BCryptHashData(c->hash, (PUCHAR)(uintptr_t)p, n, 0), "BCryptHashData");
        p += n;
        len -= n;
    }
}

void sha256_final(Sha256 *c, unsigned char digest[32])
{
    need(BCryptFinishHash(c->hash, digest, 32, 0), "BCryptFinishHash");
    BCryptDestroyHash(c->hash);
    BCryptCloseAlgorithmProvider(c->alg, 0);
    c->hash = NULL;
    c->alg = NULL;
}
#else
#include <errno.h>
#include <stdio.h>
#include <openssl/evp.h>

void sha256_init(Sha256 *c)
{
    c->alg = NULL;
    c->hash = EVP_MD_CTX_new();
    if (!c->hash || EVP_DigestInit_ex(c->hash, EVP_sha256(), NULL) != 1)
        util_die("sha256: EVP_DigestInit_ex failed");
}

void sha256_update(Sha256 *c, const void *data, size_t len)
{
    if (len && EVP_DigestUpdate(c->hash, data, len) != 1)
        util_die("sha256: EVP_DigestUpdate failed");
}

void sha256_final(Sha256 *c, unsigned char digest[32])
{
    unsigned int n;
    if (EVP_DigestFinal_ex(c->hash, digest, &n) != 1 || n != 32)
        util_die("sha256: EVP_DigestFinal_ex failed");
    EVP_MD_CTX_free(c->hash);
    c->hash = NULL;
}
#endif

void sha256_digest(const void *data, size_t len, unsigned char digest[32])
{
    Sha256 c;
    sha256_init(&c);
    sha256_update(&c, data, len);
    sha256_final(&c, digest);
}

void sha256_hex(const unsigned char digest[32], char hex[65])
{
    static const char DIGITS[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        hex[2 * i] = DIGITS[digest[i] >> 4];
        hex[2 * i + 1] = DIGITS[digest[i] & 15];
    }
    hex[64] = '\0';
}

void sha256_hex_of(const void *data, size_t len, char hex[65])
{
    unsigned char d[32];
    sha256_digest(data, len, d);
    sha256_hex(d, hex);
}

bool sha256_file(const char *path_utf8, char hex[65], unsigned long *winerr)
{
#ifdef _WIN32
    int n = MultiByteToWideChar(CP_UTF8, 0, path_utf8, -1, NULL, 0);
    wchar_t *w;
    HANDLE h;
    Sha256 c;
    unsigned char *buf, d[32];
    bool ok = true;
    if (n <= 0) {
        if (winerr) *winerr = GetLastError();
        return false;
    }
    w = util_xmalloc((size_t)n * sizeof *w);
    MultiByteToWideChar(CP_UTF8, 0, path_utf8, -1, w, n);
    h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    free(w);
    if (h == INVALID_HANDLE_VALUE) {
        if (winerr) *winerr = GetLastError();
        return false;
    }
    buf = util_xmalloc(65536);
    sha256_init(&c);
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(h, buf, 65536, &got, NULL)) {
            if (winerr) *winerr = GetLastError();
            ok = false;
            break;
        }
        if (got == 0) break;
        sha256_update(&c, buf, got);
    }
    free(buf);
    CloseHandle(h);
    if (!ok) return false;
    sha256_final(&c, d);
    sha256_hex(d, hex);
    return true;
#else
    FILE *f = fopen(path_utf8, "rb");
    unsigned char buf[65536], d[32];
    size_t n;
    Sha256 c;
    if (!f) {
        if (winerr) *winerr = (unsigned long)errno;
        return false;
    }
    sha256_init(&c);
    while ((n = fread(buf, 1, sizeof buf, f)) != 0) sha256_update(&c, buf, n);
    if (ferror(f)) {
        if (winerr) *winerr = (unsigned long)errno;
        fclose(f);
        EVP_MD_CTX_free(c.hash);
        return false;
    }
    fclose(f);
    sha256_final(&c, d);
    sha256_hex(d, hex);
    return true;
#endif
}
