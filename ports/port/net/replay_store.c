/*
 * replay_store.c  the replay folders (replay_store.h): filing a replay on its set, the old loose files, the listing
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <windows.h>
#include <direct.h>

#include "replay_store.h"
#include "replay.h"
#include "ed25519_verify.h"
#include "naomi_host.h"
#include "utf8.h"

#define NAME_MAX_CHARS 24      /* characters, not bytes */
#define FOLDER_NAME_CAP (NAME_MAX_CHARS * 4 + 2)
#define PATH_CAP 700

static char store_root[PATH_CAP];

void replay_store_set_root(const char* dir) {
    snprintf(store_root, sizeof store_root, "%s", dir != NULL ? dir : "");
}

const char* replay_store_root(void) {
    static char def[PATH_CAP];
    if (store_root[0]) {
        return store_root;
    }
    snprintf(def, sizeof def, "%s", host_config_path("replays"));
    return def;
}

static int is_dir(const char* p) {
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static int is_file(const char* p) {
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static const char* base_name(const char* p) {
    const char* b = p;
    for (; *p; p++) {
        if (*p == '/' || *p == '\\') {
            b = p + 1;
        }
    }
    return b;
}

static int is_hex(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

/* a server id in a file's name: R-xxxxxxxx.mvc2r (a download) or ..._R-xxxxxxxx.mvc2r (filed) */
static int server_id_in_name(const char* name, char out[11]) {
    size_t n = strlen(name), i;
    if (n < 16 || _stricmp(name + n - 6, ".mvc2r") != 0) {
        return 0;
    }
    i = n - 6 - 10;
    if ((i != 0 && name[i - 1] != '_') || name[i] != 'R' || name[i + 1] != '-') {
        return 0;
    }
    for (n = 0; n < 8; n++) {
        if (!is_hex(name[i + 2 + n])) {
            return 0;
        }
    }
    memcpy(out, name + i, 10);
    out[10] = 0;
    return 1;
}

static int file_id(const char* path, char out[11]) {
    uint8_t h[32];
    int i;
    if (server_id_in_name(base_name(path), out)) {
        return 1;
    }
    if (!sha256_file(path, h)) {
        return 0;
    }
    for (i = 0; i < 4; i++) {
        snprintf(out + i * 2, 3, "%02x", h[i]);
    }
    return 1;
}

static void stamp_of(const MVC2R_HEADER* h, const char* path, char out[32]) {
    time_t t = (time_t)h->played_at_utc;
    struct tm* tm;
    if (t == 0) {
        struct _stat64 st;
        t = _stat64(path, &st) == 0 ? (time_t)st.st_mtime : time(NULL);    /* older files: when it was written */
    }
    tm = localtime(&t);
    if (tm == NULL || strftime(out, 32, "%Y-%m-%d_%H%M%S", tm) == 0) {
        snprintf(out, 32, "%u", (unsigned)t);
    }
}

/* a name Windows takes as a folder name: UTF-8 (the process's code page), at most NAME_MAX_CHARS characters, cut
   between characters; bytes that are not UTF-8 and the characters Windows refuses become '_' */
static void folder_name(const char* name, size_t name_cap, const char* id, size_t id_cap, int side,
                        char out[FOLDER_NAME_CAP]) {
    static const char* reserved[] = { "CON", "PRN", "AUX", "NUL" };
    const unsigned char* src = (const unsigned char*)name;
    size_t i = 0, n = 0, len, chars = 0;
    int k;

    len = strnlen(name, name_cap);
    if (len == 0) {
        src = (const unsigned char*)id;
        len = strnlen(id, id_cap);
    }
    while (i < len && src[i] == ' ') {
        i++;
    }
    while (i < len && chars < NAME_MAX_CHARS) {
        int cl = utf8_char_len((const char*)src + i, len - i);
        if (cl < 0) {
            break;      /* the header's field cut a character: drop it */
        }
        if (cl <= 1) {
            unsigned char c = src[i];
            out[n++] = (cl == 0 || c < 0x20 || c == 0x7f || strchr("<>:\"/\\|?*", c) != NULL) ? '_' : (char)c;
            i++;
        } else {
            memcpy(out + n, src + i, (size_t)cl);
            n += (size_t)cl;
            i += (size_t)cl;
        }
        chars++;
    }
    while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '.')) {
        n--;
    }
    out[n] = 0;
    if (n == 0) {
        snprintf(out, FOLDER_NAME_CAP, "P%d", side + 1);
        return;
    }
    for (k = 0; k < 4; k++) {
        if (_stricmp(out, reserved[k]) == 0) {
            strcat(out, "_");
            return;
        }
    }
    if (n == 4 && (_strnicmp(out, "COM", 3) == 0 || _strnicmp(out, "LPT", 3) == 0) && out[3] >= '1' && out[3] <= '9') {
        strcat(out, "_");
    }
}

typedef struct MATCH_KEY {
    char p1_id[17], p2_id[17];
    REPLAY_SET_ITEM it;
} MATCH_KEY;

static void key_of(const MVC2R_HEADER* h, MATCH_KEY* k) {
    memcpy(k->p1_id, h->p1_id, 16);
    memcpy(k->p2_id, h->p2_id, 16);
    k->p1_id[16] = k->p2_id[16] = 0;
    k->it.played_at_utc = h->played_at_utc;
    k->it.duration_frames = h->duration_frames;
    k->it.p1_id = k->p1_id;
    k->it.p2_id = k->p2_id;
}

/* a set folder in pair_dir that this match goes on: one of its matches is just before or just after it */
static int find_set(const char* pair_dir, const MATCH_KEY* k, char* out, size_t cap) {
    char pat[PATH_CAP + 4];
    WIN32_FIND_DATAA sd;
    HANDLE hs;
    int found = 0;

    if (k->it.played_at_utc == 0) {
        return 0;       /* undated: a set of its own */
    }
    snprintf(pat, sizeof pat, "%s/*", pair_dir);
    hs = FindFirstFileA(pat, &sd);
    if (hs == INVALID_HANDLE_VALUE) {
        return 0;
    }
    do {
        char set_dir[PATH_CAP], fpat[PATH_CAP + 10];
        WIN32_FIND_DATAA fd;
        HANDLE hf;
        if (!(sd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || sd.cFileName[0] == '.') {
            continue;
        }
        snprintf(set_dir, sizeof set_dir, "%s/%s", pair_dir, sd.cFileName);
        snprintf(fpat, sizeof fpat, "%s/*.mvc2r", set_dir);
        hf = FindFirstFileA(fpat, &fd);
        if (hf == INVALID_HANDLE_VALUE) {
            continue;
        }
        do {
            char fp[PATH_CAP + 270];
            MVC2R_FILE r;
            MATCH_KEY e;
            snprintf(fp, sizeof fp, "%s/%s", set_dir, fd.cFileName);
            mvc2r_init(&r);
            if (mvc2r_load_info(&r, fp)) {
                key_of(&r.hdr, &e);
                found = replay_set_continues(&e.it, &k->it) || replay_set_continues(&k->it, &e.it);
            }
            mvc2r_free(&r);
        } while (!found && FindNextFileA(hf, &fd));
        FindClose(hf);
        if (found) {
            snprintf(out, cap, "%s", set_dir);
        }
    } while (!found && FindNextFileA(hs, &sd));
    FindClose(hs);
    return found;
}

static int same_path(const char* a, const char* b) {
    char fa[MAX_PATH * 2], fb[MAX_PATH * 2];
    if (GetFullPathNameA(a, sizeof fa, fa, NULL) == 0 || GetFullPathNameA(b, sizeof fb, fb, NULL) == 0) {
        return 0;
    }
    return _stricmp(fa, fb) == 0;
}

int replay_store_file(const char* path, char* out, size_t cap) {
    const char* root = replay_store_root();
    char src[PATH_CAP], id[11], stamp[32], n1[FOLDER_NAME_CAP], n2[FOLDER_NAME_CAP];
    char pair_dir[PATH_CAP], set_dir[PATH_CAP], dest[PATH_CAP + 64];
    int made_pair = 0, made_set = 0;
    MVC2R_FILE r;
    MATCH_KEY k;

    snprintf(src, sizeof src, "%s", path);      /* out may be path */
    if (out != NULL) {
        snprintf(out, cap, "%s", src);
    }
    mvc2r_init(&r);
    if (!mvc2r_load_info(&r, src) || !file_id(src, id)) {
        mvc2r_free(&r);
        host_log("replays: %s is not a replay this version reads; left where it is", src);
        return 0;
    }
    key_of(&r.hdr, &k);
    stamp_of(&r.hdr, src, stamp);
    folder_name(r.hdr.p1_name, sizeof r.hdr.p1_name, r.hdr.p1_id, sizeof r.hdr.p1_id, 0, n1);
    folder_name(r.hdr.p2_name, sizeof r.hdr.p2_name, r.hdr.p2_id, sizeof r.hdr.p2_id, 1, n2);
    mvc2r_free(&r);

    _mkdir(root);
    snprintf(pair_dir, sizeof pair_dir, "%s/%s vs %s", root, n1, n2);
    if (!is_dir(pair_dir)) {
        snprintf(pair_dir, sizeof pair_dir, "%s/%s vs %s", root, n2, n1);     /* the same two, the other way round */
        if (!is_dir(pair_dir)) {
            snprintf(pair_dir, sizeof pair_dir, "%s/%s vs %s", root, n1, n2);
            made_pair = _mkdir(pair_dir) == 0;
        }
    }
    if (!find_set(pair_dir, &k, set_dir, sizeof set_dir)) {
        snprintf(set_dir, sizeof set_dir, "%s/%s_%s", pair_dir, stamp, id);
        made_set = _mkdir(set_dir) == 0;
    }
    snprintf(dest, sizeof dest, "%s/%s_%s.mvc2r", set_dir, stamp, id);
    if (same_path(src, dest)) {
        return 1;
    }
    if (is_file(dest)) {
        /* the same id at the same moment: this replay is filed already */
        remove(src);
        host_log("replays: %s is filed already as %s", src, dest);
    } else if (!MoveFileExA(src, dest, MOVEFILE_COPY_ALLOWED)) {
        host_log("replays: could not move %s to %s (error %lu); left where it is", src, dest, GetLastError());
        if (made_set) {
            RemoveDirectoryA(set_dir);
        }
        if (made_pair) {
            RemoveDirectoryA(pair_dir);
        }
        return 0;
    } else {
        host_log("replays: filed %s as %s", src, dest);
    }
    if (out != NULL) {
        snprintf(out, cap, "%s", dest);
    }
    return 1;
}

typedef struct LOOSE {
    char path[PATH_CAP];
    uint32_t played_at;
} LOOSE;

static int by_played(const void* a, const void* b) {
    const LOOSE* x = (const LOOSE*)a;
    const LOOSE* y = (const LOOSE*)b;
    return x->played_at < y->played_at ? -1 : (x->played_at > y->played_at ? 1 : strcmp(x->path, y->path));
}

int replay_store_migrate(void) {
    const char* root = replay_store_root();
    char pat[PATH_CAP + 10];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    LOOSE* list = NULL;
    int n = 0, cap = 0, i, filed = 0;

    snprintf(pat, sizeof pat, "%s/*.mvc2r", root);
    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return 0;
    }
    do {
        MVC2R_FILE r;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            continue;
        }
        if (n == cap) {
            LOOSE* nl = (LOOSE*)realloc(list, (size_t)(cap ? cap * 2 : 32) * sizeof *nl);
            if (nl == NULL) {
                break;
            }
            list = nl;
            cap = cap ? cap * 2 : 32;
        }
        snprintf(list[n].path, sizeof list[n].path, "%s/%s", root, fd.cFileName);
        mvc2r_init(&r);
        list[n].played_at = mvc2r_load_info(&r, list[n].path) ? r.hdr.played_at_utc : 0;
        mvc2r_free(&r);
        n++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    qsort(list, (size_t)n, sizeof *list, by_played);    /* oldest first: each set is named after its first match */
    for (i = 0; i < n; i++) {
        filed += replay_store_file(list[i].path, NULL, 0);
    }
    free(list);
    if (filed) {
        host_log("replays: filed %d of the %d older replays in their sets' folders", filed, n);
    }
    return filed;
}

int replay_store_visit(REPLAY_STORE_VISIT fn, void* ctx) {
    const char* root = replay_store_root();
    char pat[PATH_CAP + 4];
    WIN32_FIND_DATAA pd;
    HANDLE hp;
    int count = 0;

    snprintf(pat, sizeof pat, "%s/*", root);
    hp = FindFirstFileA(pat, &pd);
    if (hp == INVALID_HANDLE_VALUE) {
        return 0;
    }
    do {
        char pair_dir[PATH_CAP], spat[PATH_CAP + 4];
        WIN32_FIND_DATAA sd;
        HANDLE hs;
        if (!(pd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || strstr(pd.cFileName, " vs ") == NULL) {
            continue;       /* not a pair's folder (training sessions, for one) */
        }
        snprintf(pair_dir, sizeof pair_dir, "%s/%s", root, pd.cFileName);
        snprintf(spat, sizeof spat, "%s/*", pair_dir);
        hs = FindFirstFileA(spat, &sd);
        if (hs == INVALID_HANDLE_VALUE) {
            continue;
        }
        do {
            char set_dir[PATH_CAP], fpat[PATH_CAP + 10];
            WIN32_FIND_DATAA fd;
            HANDLE hf;
            if (!(sd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || sd.cFileName[0] == '.') {
                continue;
            }
            snprintf(set_dir, sizeof set_dir, "%s/%s", pair_dir, sd.cFileName);
            snprintf(fpat, sizeof fpat, "%s/*.mvc2r", set_dir);
            hf = FindFirstFileA(fpat, &fd);
            if (hf == INVALID_HANDLE_VALUE) {
                continue;
            }
            do {
                char fp[PATH_CAP + 270];
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                    continue;
                }
                snprintf(fp, sizeof fp, "%s/%s", set_dir, fd.cFileName);
                if (fn != NULL) {
                    fn(fp, set_dir, ctx);
                }
                count++;
            } while (FindNextFileA(hf, &fd));
            FindClose(hf);
        } while (FindNextFileA(hs, &sd));
        FindClose(hs);
    } while (FindNextFileA(hp, &pd));
    FindClose(hp);
    return count;
}

/* the journals in `dir` that have no replay of the same name beside them */
static void clean_journals_in(const char* dir) {
    char pat[PATH_CAP + 12];
    WIN32_FIND_DATAA fd;
    HANDLE h;

    snprintf(pat, sizeof pat, "%s/*.journal", dir);
    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        char journal[PATH_CAP + 270], replay[PATH_CAP + 270];
        size_t len = strlen(fd.cFileName);
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || len < 8) {
            continue;
        }
        snprintf(journal, sizeof journal, "%s/%s", dir, fd.cFileName);
        snprintf(replay, sizeof replay, "%s/%.*s.mvc2r", dir, (int)(len - 8), fd.cFileName);
        if (is_file(replay)) {
            continue;       /* saved: its journal is kept for a seal */
        }
        if (remove(journal) == 0) {
            host_log("replays: removed stale journal %s", journal);
        } else {
            host_log("replays: stale journal %s is in use; left it", journal);
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

void replay_clean_stale_journals(void) {
    const char* root = replay_store_root();
    char pat[PATH_CAP + 4];
    WIN32_FIND_DATAA pd;
    HANDLE hp;

    clean_journals_in(root);
    snprintf(pat, sizeof pat, "%s/*", root);
    hp = FindFirstFileA(pat, &pd);
    if (hp == INVALID_HANDLE_VALUE) {
        return;
    }
    do {
        char pair_dir[PATH_CAP + 270], spat[PATH_CAP + 280];
        WIN32_FIND_DATAA sd;
        HANDLE hs;
        if (!(pd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || strstr(pd.cFileName, " vs ") == NULL) {
            continue;       /* not a pair's folder */
        }
        snprintf(pair_dir, sizeof pair_dir, "%s/%s", root, pd.cFileName);
        snprintf(spat, sizeof spat, "%s/*", pair_dir);
        hs = FindFirstFileA(spat, &sd);
        if (hs == INVALID_HANDLE_VALUE) {
            continue;
        }
        do {
            char set_dir[PATH_CAP + 540];
            if (!(sd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || sd.cFileName[0] == '.') {
                continue;
            }
            snprintf(set_dir, sizeof set_dir, "%s/%s", pair_dir, sd.cFileName);
            clean_journals_in(set_dir);
        } while (FindNextFileA(hs, &sd));
        FindClose(hs);
    } while (FindNextFileA(hp, &pd));
    FindClose(hp);
}

typedef struct FIND_ID {
    const char* id;
    char* out;
    size_t cap;
    int found;
} FIND_ID;

static void find_id_visit(const char* path, const char* set_dir, void* ctx) {
    FIND_ID* f = (FIND_ID*)ctx;
    char id[11];
    (void)set_dir;
    if (!f->found && server_id_in_name(base_name(path), id) && _stricmp(id, f->id) == 0) {
        snprintf(f->out, f->cap, "%s", path);
        f->found = 1;
    }
}

int replay_store_find_id(const char* id, char* out, size_t cap) {
    FIND_ID f;
    f.id = id;
    f.out = out;
    f.cap = cap;
    f.found = 0;
    if (id == NULL || id[0] == 0) {
        return 0;
    }
    replay_store_visit(find_id_visit, &f);
    return f.found;
}

/* ---- check ---- */

static void remove_tree(const char* dir) {
    char pat[PATH_CAP + 4];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    snprintf(pat, sizeof pat, "%s/*", dir);
    h = FindFirstFileA(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            char p[PATH_CAP + 270];
            if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) {
                continue;
            }
            snprintf(p, sizeof p, "%s/%s", dir, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                remove_tree(p);
            } else {
                DeleteFileA(p);
            }
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryA(dir);
}

static int make_replay(const char* path, const char* p1_id, const char* p2_id, const char* p1_name,
                       const char* p2_name, uint32_t played_at, uint32_t frames) {
    MVC2R_FILE r;
    uint32_t f;
    uint64_t sum = 0x1234u;
    int ok = 1;
    mvc2r_init(&r);
    snprintf(r.hdr.patch_id, sizeof r.hdr.patch_id, "umvsc2-20000529-00000000");
    strncpy(r.hdr.p1_id, p1_id, sizeof r.hdr.p1_id);
    strncpy(r.hdr.p2_id, p2_id, sizeof r.hdr.p2_id);
    strncpy(r.hdr.p1_name, p1_name, sizeof r.hdr.p1_name);
    strncpy(r.hdr.p2_name, p2_name, sizeof r.hdr.p2_name);
    r.hdr.played_at_utc = played_at;
    for (f = 0; f < frames && ok; f++) {
        ok = mvc2r_push_frame(&r, (uint16_t)(f & 0x0f), 0, &sum);
    }
    ok = ok && mvc2r_save(&r, path);
    mvc2r_free(&r);
    return ok;
}

static void expect_name(const char* root, const char* pair, uint32_t played_at, const char* set_stamp_of,
                        const char* id, char* out, size_t cap) {
    char s[32], ss[48];
    MVC2R_HEADER h;
    memset(&h, 0, sizeof h);
    h.played_at_utc = played_at;
    stamp_of(&h, "", s);
    if (set_stamp_of != NULL) {
        snprintf(ss, sizeof ss, "%s", set_stamp_of);
    } else {
        snprintf(ss, sizeof ss, "%s_%s", s, id);        /* a set of its own */
    }
    snprintf(out, cap, "%s/%s/%s/%s_%s.mvc2r", root, pair, ss, s, id);
}

static int check_at(const char* what, const char* got, const char* want) {
    if (!same_path(got, want) || !is_file(want)) {
        host_log("REPLAY_STORE FAIL: %s is at %s (want %s%s)", what, got, want, is_file(want) ? "" : ", not there");
        return 0;
    }
    return 1;
}

/* the file is on disk under this UTF-8 name, asked for in UTF-16 (whatever the process's code page) */
static int is_file_utf8(const char* path) {
    wchar_t w[PATH_CAP];
    DWORD a;
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, w, PATH_CAP) == 0) {
        return 0;
    }
    a = GetFileAttributesW(w);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static void count_visit(const char* path, const char* set_dir, void* ctx) {
    (void)path;
    (void)set_dir;
    ++*(int*)ctx;
}

int replay_store_run_check_cli(void) {
    char root[PATH_CAP], p[PATH_CAP + 64], got[PATH_CAP + 64], want[PATH_CAP + 64], set_a[PATH_CAP], id[11];
    char train[PATH_CAP + 32];
    const uint32_t t0 = 1763700000u;       /* a fixed day; the stamps are its local time */
    int ok = 1, n = 0, seen = 0;
    MVC2R_HEADER h;

    snprintf(root, sizeof root, "%s", host_config_path("replay_store_check"));
    remove_tree(root);
    _mkdir(root);
    replay_store_set_root(root);
    memset(&h, 0, sizeof h);

    /* A, then B two minutes after A's minute: one set, named after A */
    snprintf(p, sizeof p, "%s/local_a.mvc2r", root);
    ok = ok && make_replay(p, "L-BOB", "L-ANN", "BOB", "ANN", t0, 3600);
    ok = ok && file_id(p, id) && replay_store_file(p, got, sizeof got);
    if (ok) {
        h.played_at_utc = t0;
        stamp_of(&h, "", set_a);
        snprintf(set_a + strlen(set_a), sizeof set_a - strlen(set_a), "_%s", id);
        expect_name(root, "BOB vs ANN", t0, set_a, id, want, sizeof want);
        ok = check_at("the first match", got, want);
    }
    snprintf(p, sizeof p, "%s/local_b.mvc2r", root);
    ok = ok && make_replay(p, "L-BOB", "L-ANN", "BOB", "ANN", t0 + 180, 3600);
    ok = ok && file_id(p, id) && replay_store_file(p, got, sizeof got);
    if (ok) {
        expect_name(root, "BOB vs ANN", t0 + 180, set_a, id, want, sizeof want);
        ok = check_at("the second match", got, want);
    }
    /* sides swapped, soon after: the same set, in the folder the pair already has */
    snprintf(p, sizeof p, "%s/local_c.mvc2r", root);
    ok = ok && make_replay(p, "L-ANN", "L-BOB", "ANN", "BOB", t0 + 360, 3600);
    ok = ok && file_id(p, id) && replay_store_file(p, got, sizeof got);
    if (ok) {
        expect_name(root, "BOB vs ANN", t0 + 360, set_a, id, want, sizeof want);
        ok = check_at("the match with the sides swapped", got, want);
    }
    /* two hours later: a new set */
    snprintf(p, sizeof p, "%s/local_d.mvc2r", root);
    ok = ok && make_replay(p, "L-BOB", "L-ANN", "BOB", "ANN", t0 + 7200, 3600);
    ok = ok && file_id(p, id) && replay_store_file(p, got, sizeof got);
    if (ok) {
        expect_name(root, "BOB vs ANN", t0 + 7200, NULL, id, want, sizeof want);
        ok = check_at("the match after the gap", got, want);
    }
    /* the first match again (the same bytes): the copy is removed and the filed one given back */
    snprintf(p, sizeof p, "%s/local_a2.mvc2r", root);
    ok = ok && make_replay(p, "L-BOB", "L-ANN", "BOB", "ANN", t0, 3600);
    ok = ok && file_id(p, id) && replay_store_file(p, got, sizeof got);
    if (ok) {
        expect_name(root, "BOB vs ANN", t0, set_a, id, want, sizeof want);
        ok = check_at("the copy of the first match", got, want);
        if (ok && is_file(p)) {
            host_log("REPLAY_STORE FAIL: the copy %s is still there", p);
            ok = 0;
        }
    }
    /* a download keeps its server id; names Windows refuses are made safe */
    snprintf(p, sizeof p, "%s/R-0a1b2c3d.mvc2r", root);
    ok = ok && make_replay(p, "P-11111111", "P-22222222", "A:B\\", "con", t0 + 600, 600);
    ok = ok && replay_store_file(p, got, sizeof got);
    if (ok) {
        expect_name(root, "A_B_ vs con_", t0 + 600, NULL, "R-0a1b2c3d", want, sizeof want);
        ok = check_at("the download", got, want);
        if (ok && (!replay_store_find_id("R-0A1B2C3D", got, sizeof got) || !same_path(got, want))) {
            host_log("REPLAY_STORE FAIL: the download is not found by its id");
            ok = 0;
        }
    }
    /* names in any language: the folders are named in UTF-8, cut between characters (the header's 32 bytes cut the
       eleventh character here), and bytes that are not UTF-8 become '_' */
    if (ok && GetACP() != CP_UTF8) {
        host_log("REPLAY_STORE FAIL: the process's code page is %u, not UTF-8 (65001): the manifest is missing",
                 GetACP());
        ok = 0;
    }
    snprintf(p, sizeof p, "%s/local_u1.mvc2r", root);
    ok = ok && make_replay(p, "L-JOAO", "L-NIHON", "JO\xC3\x83O",
                           "\xE8\xAA\x9E\xE8\xAA\x9E\xE8\xAA\x9E\xE8\xAA\x9E\xE8\xAA\x9E\xE8\xAA\x9E\xE8\xAA\x9E"
                           "\xE8\xAA\x9E\xE8\xAA\x9E\xE8\xAA\x9E\xE8\xAA\x9E", t0 + 900, 600);
    ok = ok && file_id(p, id) && replay_store_file(p, got, sizeof got);
    if (ok) {
        expect_name(root, "JO\xC3\x83O vs \xE8\xAA\x9E\xE8\xAA\x9E\xE8\xAA\x9E\xE8\xAA\x9E\xE8\xAA\x9E\xE8\xAA\x9E"
                    "\xE8\xAA\x9E\xE8\xAA\x9E\xE8\xAA\x9E\xE8\xAA\x9E", t0 + 900, NULL, id, want, sizeof want);
        ok = check_at("the match with Portuguese and Japanese names", got, want);
        if (ok && !is_file_utf8(want)) {
            host_log("REPLAY_STORE FAIL: %s is not on disk under its UTF-8 name", want);
            ok = 0;
        }
    }
    snprintf(p, sizeof p, "%s/local_u2.mvc2r", root);
    ok = ok && make_replay(p, "L-AB", "L-E", "A\xFF" "B", "\xC3\x89", t0 + 1200, 600);
    ok = ok && file_id(p, id) && replay_store_file(p, got, sizeof got);
    if (ok) {
        expect_name(root, "A_B vs \xC3\x89", t0 + 1200, NULL, id, want, sizeof want);
        ok = check_at("the match with a name that is not UTF-8", got, want);
        if (ok && !is_file_utf8(want)) {
            host_log("REPLAY_STORE FAIL: %s is not on disk under its UTF-8 name", want);
            ok = 0;
        }
    }
    /* older versions' loose files are filed, oldest first; a training session is left alone */
    snprintf(train, sizeof train, "%s/training", root);
    _mkdir(train);
    snprintf(train, sizeof train, "%s/training/session.mvc2r", root);
    ok = ok && make_replay(train, "L-BOB", "L-ANN", "BOB", "ANN", t0, 60);
    snprintf(p, sizeof p, "%s/local_f.mvc2r", root);
    ok = ok && make_replay(p, "L-CY", "L-DEE", "", "DEE", t0 + 10000 + 300, 600);
    snprintf(p, sizeof p, "%s/local_e.mvc2r", root);
    ok = ok && make_replay(p, "L-CY", "L-DEE", "", "DEE", t0 + 10000, 600);
    if (ok) {
        char id_e[11];
        file_id(p, id_e);
        n = replay_store_migrate();
        h.played_at_utc = t0 + 10000;
        stamp_of(&h, "", set_a);
        snprintf(set_a + strlen(set_a), sizeof set_a - strlen(set_a), "_%s", id_e);
        snprintf(want, sizeof want, "%s/L-CY vs DEE/%s", root, set_a);
        if (n != 2 || !is_dir(want) || is_file(p) || !is_file(train)) {
            host_log("REPLAY_STORE FAIL: migration filed %d (want 2), set %s %s, loose %d, training kept %d", n, want,
                     is_dir(want) ? "made" : "missing", is_file(p), is_file(train));
            ok = 0;
        }
    }
    if (ok) {
        n = replay_store_visit(count_visit, &seen);
        if (n != 9 || seen != 9) {
            host_log("REPLAY_STORE FAIL: %d filed replays listed (want 9; training sessions are not replays)", n);
            ok = 0;
        }
    }
    replay_store_set_root(NULL);
    remove_tree(root);
    if (is_dir(root)) {
        host_log("REPLAY_STORE FAIL: the check's folder %s is left behind", root);
        ok = 0;
    }
    if (!ok) {
        return 1;
    }
    host_log("REPLAY_STORE PASS (one set for matches minutes apart, either side; a new set after the gap; a copy "
             "removed; a server id kept; unsafe names made safe; names in UTF-8 on disk; loose files filed; training left "
             "alone)");
    return 0;
}
