/* sha256: SHA-256 (FIPS 180-4) of a buffer, of a stream of buffers and of a file, computed by the Windows CNG library (bcrypt) for the C port
 * of the tools (hashlib.sha256 in the Python). The digest is 32 bytes; the hex form is hexdigest(): 64 lowercase hex
 * digits and a NUL. Windows only for the file call, which takes a UTF-8 path and opens it with the wide API. */
#ifndef MVC2TOOLS_SHA256_H
#define MVC2TOOLS_SHA256_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    void *alg;  /* BCRYPT_ALG_HANDLE */
    void *hash; /* BCRYPT_HASH_HANDLE */
} Sha256;

void sha256_init(Sha256 *c);
void sha256_update(Sha256 *c, const void *data, size_t len);
void sha256_final(Sha256 *c, unsigned char digest[32]); /* c must be initialised again before another use */

/* The digest of one buffer. */
void sha256_digest(const void *data, size_t len, unsigned char digest[32]);
/* The 64 hex digits of a digest, lowercase, NUL-terminated. */
void sha256_hex(const unsigned char digest[32], char hex[65]);
/* hashlib.sha256(data).hexdigest(). */
void sha256_hex_of(const void *data, size_t len, char hex[65]);
/* The hexdigest of a file's bytes, read in chunks of 65536 bytes as the Python's _sha256 reads it. False when the file
 * cannot be opened or read; then *winerr (when not NULL) is GetLastError(). */
bool sha256_file(const char *path_utf8, char hex[65], unsigned long *winerr);

#endif
