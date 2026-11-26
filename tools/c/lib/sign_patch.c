/* sign_patch: see sign_patch.h. */
#include "sign_patch.h"

#include <windows.h>
#include <bcrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../third_party/monocypher/monocypher-ed25519.h"
#include "pyjson.h"
#include "sha256.h"
#include "util.h"

void sign_patch_pubkey(const uint8_t seed[32], uint8_t pk[32])
{
    uint8_t s[32], sk[64];
    memcpy(s, seed, 32); /* crypto_ed25519_key_pair wipes its seed */
    crypto_ed25519_key_pair(sk, pk, s);
    crypto_wipe(sk, sizeof sk);
}

void sign_patch_sign(const uint8_t seed[32], const uint8_t *msg, size_t len, uint8_t sig[64])
{
    uint8_t s[32], sk[64], pk[32];
    memcpy(s, seed, 32);
    crypto_ed25519_key_pair(sk, pk, s);
    crypto_ed25519_sign(sig, sk, msg, len);
    crypto_wipe(sk, sizeof sk);
}

char *sign_patch_format_c_pubkey(const uint8_t pk[32])
{
    StrBuf sb;
    sb_init(&sb);
    for (int i = 0; i < 32; i += 8) {
        if (i) sb_putc(&sb, '\n');
        sb_puts(&sb, "    ");
        for (int j = 0; j < 8; j++) sb_printf(&sb, j ? ", 0x%02x" : "0x%02x", pk[i + j]);
        sb_putc(&sb, ',');
    }
    return sb_take(&sb);
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* bytes.fromhex skips ASCII whitespace between the pairs */
bool sign_patch_fromhex(const char *s, uint8_t **out, size_t *len, char **err)
{
    size_t n = strlen(s), k = 0;
    uint8_t *b = util_xmalloc(n / 2 + 1);
    for (size_t i = 0; i < n;) {
        int hi, lo;
        if (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r' || s[i] == '\v' || s[i] == '\f') {
            i++;
            continue;
        }
        hi = hexval(s[i]);
        lo = i + 1 < n ? hexval(s[i + 1]) : -2;
        if (hi < 0 || lo < 0) {
            StrBuf sb;
            sb_init(&sb);
            if (hi >= 0 && lo == -2) sb_puts(&sb, "ValueError: fromhex() arg must contain an even number of hexadecimal digits");
            else sb_printf(&sb, "ValueError: non-hexadecimal number found in fromhex() arg at position %zu", hi < 0 ? i : i + 1);
            *err = sb_take(&sb);
            free(b);
            return false;
        }
        b[k++] = (uint8_t)(hi * 16 + lo);
        i += 2;
    }
    *out = b;
    *len = k;
    return true;
}

static wchar_t *to_wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = util_xmalloc((size_t)n * sizeof *w);
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

static char *from_wide(const wchar_t *w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = util_xmalloc((size_t)n);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}

/* 0 none, 1 file, 2 directory */
static int path_kind(const char *path, int64_t *size)
{
    WIN32_FILE_ATTRIBUTE_DATA fa;
    wchar_t *w = to_wide(path);
    BOOL ok = GetFileAttributesExW(w, GetFileExInfoStandard, &fa);
    free(w);
    if (!ok) return 0;
    if (size) *size = ((int64_t)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
    return (fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 2 : 1;
}

/* disc_dir.rglob("*") with p.is_file(): the relative posix names of the files below dir */
static void walk(const char *dir, const char *rel, StrList *out)
{
    WIN32_FIND_DATAW fd;
    char *pat = util_path_join(dir, "*");
    wchar_t *w = to_wide(pat);
    HANDLE h = FindFirstFileW(w, &fd);
    free(w);
    free(pat);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        char *name;
        char *full, *r;
        if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
        name = from_wide(fd.cFileName);
        full = util_path_join(dir, name);
        if (*rel) {
            StrBuf sb;
            sb_init(&sb);
            sb_printf(&sb, "%s/%s", rel, name);
            r = sb_take(&sb);
        } else {
            r = util_xstrdup(name);
        }
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            /* rglob does not follow a directory symlink or junction */
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) walk(full, r, out);
        } else if (path_kind(full, NULL) == 1) {
            strlist_push(out, r);
        }
        free(r);
        free(full);
        free(name);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

/* str(path) of a WindowsPath: the separators as backslashes */
static char *win_str(const char *p)
{
    char *s = util_xstrdup(p);
    for (char *c = s; *c; c++)
        if (*c == '/') *c = '\\';
    return s;
}

static char *file_sha(const char *path)
{
    char hex[65];
    unsigned long werr = 0;
    if (!sha256_file(path, hex, &werr)) util_die("cannot read %s (error %lu)", path, werr);
    return util_xstrdup(hex);
}

bool sign_patch_manifest_text(const char *patch_dir, const char *patch_id, char **text, char *dll_sha256_out, char **err)
{
    char *dll = util_path_join(patch_dir, "dc_game.dll");
    char *disc = util_path_join(patch_dir, "disc");
    PyJson *man, *files = pyjson_new_array();
    int64_t dll_size = 0;
    char *sha, *dumped;
    StrBuf sb;
    if (path_kind(dll, &dll_size) != 1) {
        char *shown = win_str(dll);
        sb_init(&sb);
        sb_printf(&sb, "FileNotFoundError: Missing %s", shown);
        *err = sb_take(&sb);
        free(shown);
        free(dll);
        free(disc);
        pyjson_free(files);
        return false;
    }
    if (path_kind(disc, NULL) == 2) {
        StrList names = {0};
        walk(disc, "", &names);
        if (names.n > 1) qsort(names.v, names.n, sizeof *names.v, cmp_str);
        for (size_t i = 0; i < names.n; i++) {
            char *p = util_path_join(disc, names.v[i]);
            int64_t size = 0;
            PyJson *o = pyjson_new_object();
            char *fsha = file_sha(p);
            path_kind(p, &size);
            pyjson_obj_set(o, "name", pyjson_new_cstr(names.v[i]));
            pyjson_obj_set(o, "sha256", pyjson_new_cstr(fsha));
            pyjson_obj_set(o, "size", pyjson_new_int(size));
            pyjson_arr_append(files, o);
            free(fsha);
            free(p);
        }
        strlist_free(&names);
    }
    sha = file_sha(dll);
    man = pyjson_new_object();
    pyjson_obj_set(man, "patch_id", pyjson_new_cstr(patch_id));
    pyjson_obj_set(man, "dll_name", pyjson_new_cstr("dc_game.dll"));
    pyjson_obj_set(man, "dll_sha256", pyjson_new_cstr(sha));
    pyjson_obj_set(man, "dll_size", pyjson_new_int(dll_size));
    pyjson_obj_set(man, "disc_files", files);
    dumped = pyjson_dumps(man, 2, true, true);
    sb_init(&sb);
    sb_puts(&sb, dumped);
    sb_putc(&sb, '\n');
    *text = sb_take(&sb);
    if (dll_sha256_out) memcpy(dll_sha256_out, sha, 65);
    free(dumped);
    pyjson_free(man);
    free(sha);
    free(dll);
    free(disc);
    return true;
}

bool sign_patch_dir(const char *patch_dir, const char *patch_id, const uint8_t seed[32], char **err)
{
    char *text, sha[65];
    uint8_t sig[64], pk[32];
    char *mj, *ms;
    if (!sign_patch_manifest_text(patch_dir, patch_id, &text, sha, err)) return false;
    sign_patch_sign(seed, (const uint8_t *)text, strlen(text), sig);
    mj = util_path_join(patch_dir, "manifest.json");
    ms = util_path_join(patch_dir, "manifest.sig");
    if (!util_write_bytes(mj, text, strlen(text))) util_die("cannot write %s", mj);
    if (!util_write_bytes(ms, sig, sizeof sig)) util_die("cannot write %s", ms);
    sign_patch_pubkey(seed, pk);
    printf("Signed %s (pubkey=", patch_id);
    for (int i = 0; i < 32; i++) printf("%02x", pk[i]);
    printf(", dll_sha256=%s)\n", sha);
    free(mj);
    free(ms);
    free(text);
    return true;
}

bool sign_patch_random_seed(uint8_t seed[32])
{
    return BCryptGenRandom(NULL, seed, 32, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}
