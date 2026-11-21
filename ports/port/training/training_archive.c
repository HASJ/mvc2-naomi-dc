/*
 * training_archive.c  The character data a training session ran on, kept by content (see training_archive.h)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
#define MKDIR(p) _mkdir(p)
#else
#include <sys/types.h>
#define MKDIR(p) mkdir(p, 0777)
#endif

#include "training_archive.h"
#include "ed25519_verify.h"
#include "naomi_host.h"
#include "patch_dll.h"

#define TRA_CHARS 0x3Bu                 /* PL00 to PL3A */
#define TRA_MAX_FILE (4L << 20)

static char root[200] = "archive";

void tra_set_root(const char* r) {
    snprintf(root, sizeof root, "%s", r != NULL && r[0] != 0 ? r : "archive");
}

int tra_enabled(void) {
    const char* e = getenv("MVC2_ARCHIVE");
    return e == NULL || strcmp(e, "0") != 0;
}

static void path_of(char* out, size_t cap, const char* sub, const char* name) {
    if (sub != NULL) {
        snprintf(out, cap, "%s/%s/%s", root, sub, name);
    } else {
        snprintf(out, cap, "%s/%s", root, name);
    }
}

static int exists_with_size(const char* path, long size) {
    struct stat st;
    return stat(path, &st) == 0 && (size < 0 || (long)st.st_size == size);
}

static int ensure_dirs(void) {
    char p[300];
    MKDIR(root);
    path_of(p, sizeof p, NULL, "blobs");
    MKDIR(p);
    path_of(p, sizeof p, NULL, "sets");
    MKDIR(p);
    path_of(p, sizeof p, NULL, "mount");
    MKDIR(p);
    return 1;
}

static int write_file(const char* path, const void* data, long n) {
    FILE* f = fopen(path, "wb");
    int ok;
    if (f == NULL) {
        return 0;
    }
    ok = n == 0 || fwrite(data, 1, (size_t)n, f) == (size_t)n;
    return (fclose(f) == 0) && ok;
}

static void file_name(char* out, unsigned ch) {
    snprintf(out, 16, "PL%02X_DAT.BIN", ch);
}

typedef long (*READ_FN)(const char* dir, const char* name, void* buf, long max);

static long read_disc(const char* dir, const char* name, void* buf, long max) {
    (void)dir;
    return dc_gd_read_file(name, buf, max);
}

static long read_dir(const char* dir, const char* name, void* buf, long max) {
    char p[400];
    FILE* f;
    long n;
    snprintf(p, sizeof p, "%s/%s", dir, name);
    f = fopen(p, "rb");
    if (f == NULL) {
        return -1;
    }
    n = (long)fread(buf, 1, (size_t)max, f);
    fclose(f);
    return n;
}

static int snapshot(READ_FN read, const char* dir, char* id) {
    uint8_t* buf;
    char* text;
    size_t tlen = 0;
    unsigned ch;
    uint8_t dig[32];
    char hex[65], name[32], p[400];

    id[0] = 0;
    if (!tra_enabled()) {
        return 1;
    }
    buf = (uint8_t*)malloc((size_t)TRA_MAX_FILE);
    text = (char*)malloc(TRA_CHARS * 128u);
    if (buf == NULL || text == NULL) {
        free(buf);
        free(text);
        return 0;
    }
    ensure_dirs();
    for (ch = 0; ch < TRA_CHARS; ch++) {
        long n;
        file_name(name, ch);
        n = read(dir, name, buf, TRA_MAX_FILE);
        if (n < 0) {
            continue;
        }
        sha256_bytes(buf, (size_t)n, dig);
        sha256_hex(dig, hex);
        path_of(p, sizeof p, "blobs", hex);
        if (!exists_with_size(p, n)) {
            char tmp[420];
            snprintf(tmp, sizeof tmp, "%s.tmp", p);
            if (!write_file(tmp, buf, n) || rename(tmp, p) != 0) {
                remove(tmp);
                if (!exists_with_size(p, n)) {
                    free(buf);
                    free(text);
                    return 0;
                }
            }
        }
        tlen += (size_t)snprintf(text + tlen, 128, "%s %s %ld\n", name, hex, n);
    }
    if (tlen > 0) {
        sha256_bytes(text, tlen, dig);
        sha256_hex(dig, hex);
        memcpy(id, hex, TRA_ID_LEN);
        id[TRA_ID_LEN] = 0;
        snprintf(name, sizeof name, "%s.txt", id);
        path_of(p, sizeof p, "sets", name);
        if (!write_file(p, text, (long)tlen)) {
            id[0] = 0;
            free(buf);
            free(text);
            return 0;
        }
    }
    free(buf);
    free(text);
    return 1;
}

int tra_snapshot(char* id) {
    tra_unmount();      /* the disc the game reads, not an earlier mount */
    return snapshot(read_disc, NULL, id);
}

int tra_snapshot_dir(const char* dir, char* id) {
    return snapshot(read_dir, dir, id);
}

static int link_or_copy(const char* from, const char* to) {
#ifdef _WIN32
    if (CreateHardLinkA(to, from, NULL)) {
        return 1;
    }
#endif
    {
        FILE* a = fopen(from, "rb");
        FILE* b;
        char buf[65536];
        size_t n;
        int ok = 1;
        if (a == NULL) {
            return 0;
        }
        b = fopen(to, "wb");
        if (b == NULL) {
            fclose(a);
            return 0;
        }
        while ((n = fread(buf, 1, sizeof buf, a)) > 0) {
            ok &= fwrite(buf, 1, n, b) == n;
        }
        fclose(a);
        return (fclose(b) == 0) && ok;
    }
}

int tra_mount(const char* id) {
    char setp[300], mdir[300], name[32], hex[80], blob[400], dest[400], full[600];
    char* text;
    FILE* f;
    long size;
    size_t n;
    char* line;

    if (id == NULL || id[0] == 0 || !tra_enabled()) {
        return 1;
    }
    if (strlen(id) != TRA_ID_LEN || strspn(id, "0123456789abcdef") != TRA_ID_LEN) {
        host_log("archive: bad id");
        return 0;
    }
    snprintf(name, sizeof name, "%s.txt", id);
    path_of(setp, sizeof setp, "sets", name);
    f = fopen(setp, "rb");
    if (f == NULL) {
        /* an older build's 16-byte buffer cut the set's name to the id's first 15 characters, with no .txt */
        snprintf(name, sizeof name, "%.*s", TRA_ID_LEN - 1, id);
        path_of(setp, sizeof setp, "sets", name);
        f = fopen(setp, "rb");
    }
    if (f == NULL) {
        host_log("archive: no snapshot %s in %s", id, root);
        return 0;
    }
    text = (char*)malloc(TRA_CHARS * 128u + 1u);
    if (text == NULL) {
        fclose(f);
        return 0;
    }
    n = fread(text, 1, TRA_CHARS * 128u, f);
    fclose(f);
    text[n] = 0;
    ensure_dirs();
    snprintf(name, sizeof name, "%s", id);
    path_of(mdir, sizeof mdir, "mount", name);
    MKDIR(mdir);
    for (line = strtok(text, "\n"); line != NULL; line = strtok(NULL, "\n")) {
        char fname[32];
        if (sscanf(line, "%31s %79s %ld", fname, hex, &size) != 3 || strlen(hex) != 64 ||
            strspn(hex, "0123456789abcdef") != 64 || strchr(fname, '/') != NULL || strchr(fname, '\\') != NULL) {
            host_log("archive: bad line in %s", setp);
            free(text);
            return 0;
        }
        snprintf(dest, sizeof dest, "%s/%s", mdir, fname);
        if (exists_with_size(dest, size)) {
            continue;
        }
        path_of(blob, sizeof blob, "blobs", hex);
        if (!exists_with_size(blob, size)) {
            host_log("archive: blob %s of %s is missing", hex, fname);
            free(text);
            return 0;
        }
        remove(dest);
        if (!link_or_copy(blob, dest)) {
            host_log("archive: could not lay out %s", dest);
            free(text);
            return 0;
        }
    }
    free(text);
#ifdef _WIN32
    if (_fullpath(full, mdir, sizeof full) == NULL) {
        snprintf(full, sizeof full, "%s", mdir);
    }
#else
    snprintf(full, sizeof full, "%s", mdir);
#endif
    patch_dll_set_overlay_override(full);
    return 1;
}

void tra_unmount(void) {
    patch_dll_set_overlay_override(NULL);
}

int tra_count_blobs(void) {
    int n = 0;
#ifdef _WIN32
    WIN32_FIND_DATAA fd;
    char pat[300];
    HANDLE h;
    snprintf(pat, sizeof pat, "%s/blobs/*", root);
    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    do {
        n += (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 0 : 1;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#endif
    return n;
}
