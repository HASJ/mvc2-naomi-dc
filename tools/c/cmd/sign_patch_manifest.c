/* sign_patch_manifest: the former tools/sign_patch_manifest.py (deleted after bd9d7e3) in C, with the same arguments:
 *
 *   sign_patch_manifest --keygen OUT_SEED_HEX
 *   sign_patch_manifest [--seed-file PATH | --seed-hex HEX] --pubkey
 *   sign_patch_manifest PATCH_DIR PATCH_ID [--seed-file PATH | --seed-hex HEX]
 *
 * Without a seed it reads the first line that is not empty or a # comment of ports/port/tools/dev_patch_seed.hex. The
 * Python finds that file from its own place (tools/); this program finds it from its own (tools/c/build/, three
 * folders below the root). An option also takes the form --name=value, as argparse allows. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sign_patch.h"
#include "util.h"

static const char USAGE[] =
    "usage: sign_patch_manifest [-h] [--keygen KEYGEN] [--pubkey] [--seed-file SEED_FILE] [--seed-hex SEED_HEX]\n"
    "                           [patch_dir] [patch_id]\n";

static char *exe_root(void)
{
    wchar_t buf[32768];
    DWORD n = GetModuleFileNameW(NULL, buf, (DWORD)(sizeof buf / sizeof buf[0]));
    char *s;
    int len;
    if (n == 0 || n >= sizeof buf / sizeof buf[0]) return NULL;
    for (int up = 0; up < 4; up++) { /* the file, build, c, tools */
        wchar_t *sl = wcsrchr(buf, L'\\');
        if (!sl) return NULL;
        *sl = 0;
    }
    len = WideCharToMultiByte(CP_UTF8, 0, buf, -1, NULL, 0, NULL, NULL);
    s = util_xmalloc((size_t)len);
    WideCharToMultiByte(CP_UTF8, 0, buf, -1, s, len, NULL, NULL);
    return s;
}

static char *win_path(const char *p)
{
    char *s = util_xstrdup(p);
    for (char *c = s; *c; c++)
        if (*c == '/') *c = '\\';
    return s;
}

static int fail(const char *msg)
{
    fprintf(stderr, "%s\n", msg);
    return 1;
}

static bool seed_from_hex(const char *hex, uint8_t seed[32], int *rc)
{
    uint8_t *b;
    size_t n;
    char *err = NULL;
    if (!sign_patch_fromhex(hex, &b, &n, &err)) {
        *rc = fail(err);
        free(err);
        return false;
    }
    if (n != 32) { /* the Python's assert len(seed) == 32 */
        free(b);
        *rc = fail("AssertionError");
        return false;
    }
    memcpy(seed, b, 32);
    free(b);
    return true;
}

/* the option's value from "--name value" or "--name=value"; NULL when argv[*i] is not that option */
static const char *opt_value(int argc, char **argv, int *i, const char *name, bool *missing)
{
    size_t n = strlen(name);
    if (strncmp(argv[*i], name, n)) return NULL;
    if (argv[*i][n] == '=') return argv[*i] + n + 1;
    if (argv[*i][n]) return NULL;
    if (*i + 1 >= argc) {
        *missing = true;
        return NULL;
    }
    return argv[++*i];
}

int main(int argc, char **argv)
{
    const char *pos[2] = {NULL, NULL}, *keygen = NULL, *seed_file = NULL, *seed_hex_arg = NULL;
    char *seed_hex = NULL;
    bool pubkey = false;
    int npos = 0, rc = 0;
    uint8_t seed[32], pk[32];
    for (int i = 1; i < argc; i++) {
        bool missing = false;
        const char *v;
        if ((v = opt_value(argc, argv, &i, "--keygen", &missing))) keygen = v;
        else if ((v = opt_value(argc, argv, &i, "--seed-file", &missing))) seed_file = v;
        else if ((v = opt_value(argc, argv, &i, "--seed-hex", &missing))) seed_hex_arg = v;
        else if (!strcmp(argv[i], "--pubkey")) pubkey = true;
        else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help")) {
            fputs(USAGE, stdout);
            return 0;
        } else if (argv[i][0] == '-' && argv[i][1] && !missing) {
            fprintf(stderr, "%ssign_patch_manifest: error: unrecognized arguments: %s\n", USAGE, argv[i]);
            return 2;
        } else if (!missing && npos < 2) pos[npos++] = argv[i];
        else if (!missing) {
            fprintf(stderr, "%ssign_patch_manifest: error: unrecognized arguments: %s\n", USAGE, argv[i]);
            return 2;
        }
        if (missing) {
            fprintf(stderr, "%ssign_patch_manifest: error: argument %s: expected one argument\n", USAGE, argv[i]);
            return 2;
        }
    }

    if (keygen) {
        char *text, *shown, *c_arr;
        char hex[65];
        if (!sign_patch_random_seed(seed)) return fail("sign_patch_manifest: the system's random source failed");
        for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", seed[i]);
        {
            char *dir = util_xstrdup(keygen);
            char *sl = strrchr(dir, '/'), *bs = strrchr(dir, '\\');
            if (bs && (!sl || bs > sl)) sl = bs;
            if (sl) {
                *sl = 0;
                if (*dir) util_mkdirs(dir);
            }
            free(dir);
        }
        text = util_xmalloc(66);
        snprintf(text, 66, "%s\n", hex);
        if (!util_write_bytes(keygen, text, 65)) util_die("cannot write %s", keygen);
        free(text);
        sign_patch_pubkey(seed, pk);
        shown = win_path(keygen);
        c_arr = sign_patch_format_c_pubkey(pk);
        printf("Wrote seed to %s\nPublic key hex: ", shown);
        for (int i = 0; i < 32; i++) printf("%02x", pk[i]);
        printf("\nC array:\n%s\n", c_arr);
        free(c_arr);
        free(shown);
        return 0;
    }

    if (seed_hex_arg && *seed_hex_arg) seed_hex = util_xstrdup(seed_hex_arg);
    if (!seed_hex && seed_file) {
        char *t = util_read_text(seed_file), *st;
        StrList lines;
        if (!t) {
            fprintf(stderr, "FileNotFoundError: %s\n", seed_file);
            return 1;
        }
        st = util_py_strip(t);
        lines = util_py_splitlines(st, false);
        if (lines.n == 0) {
            free(t);
            free(st);
            return fail("IndexError: list index out of range");
        }
        seed_hex = util_py_strip(lines.v[0]);
        strlist_free(&lines);
        free(st);
        free(t);
    }
    if (!seed_hex) {
        char *root = exe_root();
        char *def = root ? util_path_join(root, "ports/port/tools/dev_patch_seed.hex") : NULL;
        char *t = def ? util_read_text(def) : NULL;
        if (t) {
            StrList lines = util_py_splitlines(t, false);
            for (size_t i = 0; i < lines.n && !seed_hex; i++) {
                char *l = util_py_strip(lines.v[i]);
                if (*l && *l != '#') seed_hex = l;
                else free(l);
            }
            strlist_free(&lines);
            free(t);
        }
        free(def);
        free(root);
    }
    if (!seed_hex || !*seed_hex) return fail("No Ed25519 signing seed specified (--seed-file / --seed-hex)");
    if (!seed_from_hex(seed_hex, seed, &rc)) {
        free(seed_hex);
        return rc;
    }
    free(seed_hex);
    if (pubkey) {
        char *c_arr;
        sign_patch_pubkey(seed, pk);
        c_arr = sign_patch_format_c_pubkey(pk);
        printf("Public key hex: ");
        for (int i = 0; i < 32; i++) printf("%02x", pk[i]);
        printf("\nC array:\n%s\n", c_arr);
        free(c_arr);
        return 0;
    }
    if (!pos[0] || !pos[1] || !*pos[0] || !*pos[1]) return fail("patch_dir and patch_id are required unless --keygen or --pubkey");
    {
        char *err = NULL;
        if (!sign_patch_dir(pos[0], pos[1], seed, &err)) {
            rc = fail(err);
            free(err);
        }
    }
    return rc;
}
