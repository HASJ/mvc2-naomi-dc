/* sign_patch: the former tools/sign_patch_manifest.py (deleted after bd9d7e3) in C, the Ed25519 manifest of a dc_game.dll patch (manifest.json and
 * manifest.sig). The Ed25519 (RFC 8032, SHA-512) is Monocypher's (lib/monocypher_core.c, lib/monocypher_ed25519.c); the Python has its own, and the
 * two give the same bytes, since Ed25519 signatures are deterministic. */
#ifndef MVC2TOOLS_SIGN_PATCH_H
#define MVC2TOOLS_SIGN_PATCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ed25519_pubkey(seed) */
void sign_patch_pubkey(const uint8_t seed[32], uint8_t pk[32]);
/* ed25519_sign(seed, msg) */
void sign_patch_sign(const uint8_t seed[32], const uint8_t *msg, size_t len, uint8_t sig[64]);
/* format_c_pubkey(pk): four rows of "    0x.., ..," joined by \n, malloc'ed */
char *sign_patch_format_c_pubkey(const uint8_t pk[32]);
/* bytes.fromhex(s): false (with *err malloc'ed, as the ValueError) on a bad digit or an odd count; *out malloc'ed. */
bool sign_patch_fromhex(const char *s, uint8_t **out, size_t *len, char **err);
/* The manifest's text: json.dumps(manifest, indent=2, sort_keys=True) + "\n". False with *err (malloc'ed, the
 * FileNotFoundError's text) when patch_dir has no dc_game.dll file. */
bool sign_patch_manifest_text(const char *patch_dir, const char *patch_id, char **text, char *dll_sha256_out, char **err);
/* sign_patch_dir: writes manifest.json and manifest.sig and prints the "Signed" line. False with *err as above. */
bool sign_patch_dir(const char *patch_dir, const char *patch_id, const uint8_t seed[32], char **err);
/* The 32 bytes of a new seed from the system's random source (secrets.token_bytes(32)). */
bool sign_patch_random_seed(uint8_t seed[32]);

#endif
