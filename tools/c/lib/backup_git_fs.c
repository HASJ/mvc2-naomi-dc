/* backup_git_fs.c: the errors, the text helpers, pathlib's paths and the file system calls of backup_git. See
 * backup_git_priv.h. */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00 /* CopyFile2 */
#endif
#include "backup_git_priv.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

#include "pyfloat.h"

/* ---- errors ---- */

void backup_git_err_free(BackupGitErr *e)
{
    if (!e) return;
    free(e->msg);
    e->msg = NULL;
    e->type = NULL;
    e->exact = false;
}

void bg_err_set(BackupGitErr *e, const char *type, bool exact, const char *fmt, ...)
{
    StrBuf sb;
    va_list ap;
    if (!e) return;
    free(e->msg);
    sb_init(&sb);
    va_start(ap, fmt);
    sb_vprintf(&sb, fmt, ap);
    va_end(ap);
    e->type = type;
    e->exact = exact;
    e->msg = sb.s;
}

/* CPython's winerror_to_errno (PC/errmap.h), reduced to the errno values that have an OSError subclass. */
const char *bg_oserror_class(unsigned long w)
{
    switch (w) {
    case 2: case 3: case 15: case 18: case 53: case 67: case 161: case 206:
        return "FileNotFoundError"; /* ENOENT */
    case 5: case 16: case 19: case 20: case 21: case 22: case 23: case 24: case 25: case 26: case 27: case 28: case 29:
    case 30: case 31: case 32: case 33: case 34: case 35: case 36: case 65: case 82: case 83: case 108: case 132:
    case 158: case 167:
        return "PermissionError"; /* EACCES */
    case 80: case 183:
        return "FileExistsError"; /* EEXIST */
    case 267:
        return "NotADirectoryError"; /* ENOTDIR */
    case 128: case 129:
        return "ChildProcessError"; /* ECHILD */
    case 89: case 164: case 215:
        return "BlockingIOError"; /* EAGAIN */
    case 109: case 232:
        return "BrokenPipeError"; /* EPIPE */
    default:
        return "OSError";
    }
}

void bg_err_os(BackupGitErr *e, unsigned long winerr, const char *what, const char *path)
{
    bg_err_set(e, bg_oserror_class(winerr), false, "[WinError %lu] %s: '%s'", winerr, what, path);
}

/* ---- text ---- */

wchar_t *bg_wide(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w;
    if (n <= 0) return util_xcalloc(1, sizeof(wchar_t));
    w = util_xmalloc((size_t)n * sizeof *w);
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

char *bg_narrow(const wchar_t *w, size_t len)
{
    int n = len ? WideCharToMultiByte(CP_UTF8, 0, w, (int)len, NULL, 0, NULL, NULL) : 0;
    char *s = util_xmalloc((size_t)(n > 0 ? n : 0) + 1);
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w, (int)len, s, n, NULL, NULL);
    s[n > 0 ? n : 0] = '\0';
    return s;
}

/* The code point at s (UTF-8, assumed well formed) and its length. */
static unsigned long cp_at(const char *str, size_t *n)
{
    const unsigned char *s = (const unsigned char *)str;
    if (s[0] < 0x80) {
        *n = 1;
        return s[0];
    }
    if ((s[0] & 0xe0) == 0xc0 && s[1]) {
        *n = 2;
        return (unsigned long)(s[0] & 0x1f) << 6 | (s[1] & 0x3f);
    }
    if ((s[0] & 0xf0) == 0xe0 && s[1] && s[2]) {
        *n = 3;
        return (unsigned long)(s[0] & 0x0f) << 12 | (unsigned long)(s[1] & 0x3f) << 6 | (s[2] & 0x3f);
    }
    if ((s[0] & 0xf8) == 0xf0 && s[1] && s[2] && s[3]) {
        *n = 4;
        return (unsigned long)(s[0] & 0x07) << 18 | (unsigned long)(s[1] & 0x3f) << 12 | (unsigned long)(s[2] & 0x3f) << 6 |
               (s[3] & 0x3f);
    }
    *n = 1;
    return s[0];
}

/* str.isspace() of Python 3.15. */
static bool u_isspace(unsigned long c)
{
    if (c < 0x80) return util_py_isspace((int)c);
    return c == 0x85 || c == 0xa0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200a) || c == 0x2028 || c == 0x2029 ||
           c == 0x202f || c == 0x205f || c == 0x3000;
}

char *bg_ustrip(const char *s)
{
    size_t b = 0, e = 0, i = 0, n;
    bool any = false;
    /* b: the first code point that is not a space; e: the end of the last one */
    while (s[i]) {
        unsigned long c = cp_at(s + i, &n);
        if (!u_isspace(c)) {
            if (!any) b = i;
            any = true;
            e = i + n;
        }
        i += n;
    }
    if (!any) return util_xstrdup("");
    return util_xstrndup(s + b, e - b);
}

size_t bg_ulen(const char *s)
{
    size_t k = 0, n;
    for (size_t i = 0; s[i]; i += n, k++) cp_at(s + i, &n);
    return k;
}

size_t bg_uoffset(const char *s, size_t count)
{
    size_t i = 0, n;
    for (size_t k = 0; k < count && s[i]; k++) {
        cp_at(s + i, &n);
        i += n;
    }
    return i;
}

char *bg_lower(const char *s)
{
    bool ascii = true;
    for (const char *p = s; *p; p++) {
        if ((unsigned char)*p >= 0x80) ascii = false;
    }
    if (ascii) {
        char *r = util_xstrdup(s);
        for (char *p = r; *p; p++) {
            if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + 32);
        }
        return r;
    }
    {
        wchar_t *w = bg_wide(s);
        size_t len = wcslen(w);
        char *r;
        CharLowerBuffW(w, (DWORD)len);
        r = bg_narrow(w, len);
        free(w);
        return r;
    }
}

/* Whether str.isprintable() rejects the non-ASCII code point c (see the limits in backup_git.h). */
static bool u_unprintable(unsigned long c)
{
    return (c >= 0x80 && c <= 0xa0) || c == 0xad || (c >= 0x600 && c <= 0x605) || c == 0x61c || c == 0x6dd ||
           c == 0x70f || c == 0x8e2 || c == 0x1680 || c == 0x180e || (c >= 0x2000 && c <= 0x200f) ||
           (c >= 0x2028 && c <= 0x202f) || (c >= 0x205f && c <= 0x2064) || (c >= 0x2066 && c <= 0x206f) ||
           c == 0x3000 || (c >= 0xd800 && c <= 0xf8ff) || c == 0xfeff || (c >= 0xfff9 && c <= 0xfffb) ||
           c == 0xfffe || c == 0xffff || c == 0x110bd || c == 0x110cd || (c >= 0x1bca0 && c <= 0x1bca3) ||
           (c >= 0x1d173 && c <= 0x1d17a) || (c >= 0xe0000 && c <= 0xe0fff) || c >= 0xf0000;
}

void bg_repr_str(StrBuf *sb, const char *s, size_t len)
{
    bool has_single = memchr(s, '\'', len) != NULL, has_double = memchr(s, '"', len) != NULL;
    char quote = (has_single && !has_double) ? '"' : '\'';
    size_t i = 0, n;
    sb_putc(sb, quote);
    while (i < len) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x80) {
            if (c == (unsigned char)quote || c == '\\') {
                sb_putc(sb, '\\');
                sb_putc(sb, (char)c);
            } else if (c == '\t') {
                sb_puts(sb, "\\t");
            } else if (c == '\n') {
                sb_puts(sb, "\\n");
            } else if (c == '\r') {
                sb_puts(sb, "\\r");
            } else if (c < 0x20 || c == 0x7f) {
                sb_printf(sb, "\\x%02x", c);
            } else {
                sb_putc(sb, (char)c);
            }
            i++;
            continue;
        }
        {
            unsigned long cp = cp_at(s + i, &n);
            if (!u_unprintable(cp)) {
                sb_putn(sb, s + i, n);
            } else if (cp <= 0xff) {
                sb_printf(sb, "\\x%02lx", cp);
            } else if (cp <= 0xffff) {
                sb_printf(sb, "\\u%04lx", cp);
            } else {
                sb_printf(sb, "\\U%08lx", cp);
            }
            i += n;
        }
    }
    sb_putc(sb, quote);
}

const char *bg_py_type(const PyJson *v)
{
    switch (pyjson_type(v)) {
    case PYJSON_NULL: return "NoneType";
    case PYJSON_BOOL: return "bool";
    case PYJSON_INT: return "int";
    case PYJSON_FLOAT: return "float";
    case PYJSON_STRING: return "str";
    case PYJSON_ARRAY: return "list";
    default: return "dict";
    }
}

static void py_repr(StrBuf *sb, const PyJson *v)
{
    switch (pyjson_type(v)) {
    case PYJSON_NULL:
        sb_puts(sb, "None");
        break;
    case PYJSON_BOOL:
        sb_puts(sb, pyjson_get_bool(v) ? "True" : "False");
        break;
    case PYJSON_INT:
        sb_printf(sb, "%lld", (long long)pyjson_get_int(v));
        break;
    case PYJSON_FLOAT:
        pyfloat_repr_sb(sb, pyjson_get_float(v));
        break;
    case PYJSON_STRING:
        bg_repr_str(sb, pyjson_get_str(v), pyjson_get_strlen(v));
        break;
    case PYJSON_ARRAY:
        sb_putc(sb, '[');
        for (size_t i = 0; i < pyjson_arr_len(v); i++) {
            if (i) sb_puts(sb, ", ");
            py_repr(sb, pyjson_arr_get(v, i));
        }
        sb_putc(sb, ']');
        break;
    default:
        sb_putc(sb, '{');
        for (size_t i = 0; i < pyjson_obj_len(v); i++) {
            if (i) sb_puts(sb, ", ");
            bg_repr_str(sb, pyjson_obj_key(v, i), pyjson_obj_keylen(v, i));
            sb_puts(sb, ": ");
            py_repr(sb, pyjson_obj_val(v, i));
        }
        sb_putc(sb, '}');
        break;
    }
}

char *bg_py_str(const PyJson *v)
{
    StrBuf sb;
    if (pyjson_type(v) == PYJSON_STRING) return util_xstrndup(pyjson_get_str(v), pyjson_get_strlen(v));
    sb_init(&sb);
    py_repr(&sb, v);
    return sb.s;
}

/* ---- paths ---- */

/* ntpath.splitroot of s, whose separators are all "\": the lengths of the drive and of the root. */
static void split_root(const char *s, size_t *drv, size_t *root)
{
    size_t n0;
    *drv = *root = 0;
    if (s[0] == '\\') {
        if (s[1] == '\\') {
            size_t start = 2, i;
            const char *idx, *idx2;
            if (strlen(s) >= 8 && _strnicmp(s, "\\\\?\\UNC\\", 8) == 0) start = 8;
            if (strlen(s) < start) {
                *drv = strlen(s);
                return;
            }
            idx = strchr(s + start, '\\');
            if (!idx) {
                *drv = strlen(s);
                return;
            }
            idx2 = strchr(idx + 1, '\\');
            if (!idx2) {
                *drv = strlen(s);
                return;
            }
            i = (size_t)(idx2 - s);
            *drv = i;
            *root = 1;
            return;
        }
        *root = 1;
        return;
    }
    if (!s[0]) return;
    cp_at(s, &n0); /* normp[1:2] is the second code point */
    if (s[n0] == ':') {
        *drv = n0 + 1;
        if (s[n0 + 1] == '\\') *root = 1;
    }
}

void bg_path_parse(const char *in, BgPath *p)
{
    char *s = util_xstrdup(in);
    size_t drv, root, i;
    for (char *q = s; *q; q++) {
        if (*q == '/') *q = '\\';
    }
    memset(p, 0, sizeof *p);
    split_root(s, &drv, &root);
    p->drv = util_xstrndup(s, drv);
    p->root = util_xstrndup(s + drv, root);
    if (!root && p->drv[0] == '\\' && drv > 0 && p->drv[drv - 1] != '\\') {
        StrList parts = util_py_split(p->drv, "\\");
        if (parts.n == 4 && (parts.v[2][0] == '\0' || strcmp(parts.v[2], "?") == 0 || strcmp(parts.v[2], ".") == 0 ||
                             strcmp(parts.v[2], "?.") == 0)) {
            /* drv_parts[2] in '?.': no root */
        } else if (parts.n == 4 || parts.n == 6) {
            free(p->root);
            p->root = util_xstrdup("\\");
        }
        strlist_free(&parts);
    }
    i = drv + root;
    while (s[i]) {
        const char *e = strchr(s + i, '\\');
        size_t len = e ? (size_t)(e - (s + i)) : strlen(s + i);
        if (len && !(len == 1 && s[i] == '.')) strlist_push_n(&p->tail, s + i, len);
        i += len;
        if (s[i] == '\\') i++;
    }
    free(s);
}

void bg_path_free(BgPath *p)
{
    free(p->drv);
    free(p->root);
    strlist_free(&p->tail);
    memset(p, 0, sizeof *p);
}

char *bg_path_str(const BgPath *p)
{
    StrBuf sb;
    sb_init(&sb);
    if (p->drv[0] || p->root[0]) {
        sb_puts(&sb, p->drv);
        sb_puts(&sb, p->root);
    } else if (p->tail.n) {
        size_t d, r;
        split_root(p->tail.v[0], &d, &r); /* splitdrive(tail[0])[0] */
        if (d) sb_puts(&sb, ".\\");
    }
    for (size_t i = 0; i < p->tail.n; i++) {
        if (i) sb_putc(&sb, '\\');
        sb_puts(&sb, p->tail.v[i]);
    }
    if (sb.len == 0) sb_putc(&sb, '.');
    return sb.s;
}

char *backup_git_path_norm(const char *s)
{
    BgPath p;
    char *r;
    bg_path_parse(s, &p);
    r = bg_path_str(&p);
    bg_path_free(&p);
    return r;
}

/* ntpath.join(a, b). */
static char *nt_join(const char *a, const char *b)
{
    char *as = util_xstrdup(a), *bs = util_xstrdup(b);
    size_t ad, ar, bd, br;
    StrBuf drive, root, path, out;
    for (char *q = as; *q; q++) {
        if (*q == '/') *q = '\\';
    }
    for (char *q = bs; *q; q++) {
        if (*q == '/') *q = '\\';
    }
    split_root(as, &ad, &ar);
    split_root(bs, &bd, &br);
    sb_init(&drive);
    sb_init(&root);
    sb_init(&path);
    sb_putn(&drive, a, ad);
    sb_putn(&root, a + ad, ar);
    sb_puts(&path, a + ad + ar);
    if (br) {
        if (bd || drive.len == 0) {
            sb_clear(&drive);
            sb_putn(&drive, b, bd);
        }
        sb_clear(&root);
        sb_putn(&root, b + bd, br);
        sb_clear(&path);
        sb_puts(&path, b + bd + br);
    } else {
        bool replaced = false;
        if (bd && (drive.len != bd || memcmp(drive.s, b, bd) != 0)) {
            char *l1 = util_xstrndup(b, bd), *l2 = util_xstrdup(drive.s), *x1 = bg_lower(l1), *x2 = bg_lower(l2);
            if (strcmp(x1, x2) != 0) {
                sb_clear(&drive);
                sb_putn(&drive, b, bd);
                sb_clear(&root);
                sb_clear(&path);
                sb_puts(&path, b + bd);
                replaced = true;
            } else {
                sb_clear(&drive);
                sb_putn(&drive, b, bd);
            }
            free(l1);
            free(l2);
            free(x1);
            free(x2);
        }
        if (!replaced) {
            if (path.len && path.s[path.len - 1] != '\\' && path.s[path.len - 1] != '/') sb_putc(&path, '\\');
            sb_puts(&path, b + bd);
        }
    }
    sb_init(&out);
    if (path.len && root.len == 0 && drive.len && !strchr(":\\/", drive.s[drive.len - 1])) {
        sb_puts(&out, drive.s);
        sb_putc(&out, '\\');
        sb_puts(&out, path.s);
    } else {
        sb_puts(&out, drive.s);
        sb_puts(&out, root.s);
        sb_puts(&out, path.s);
    }
    sb_free(&drive);
    sb_free(&root);
    sb_free(&path);
    free(as);
    free(bs);
    return out.s;
}

char *backup_git_path_join(const char *a, const char *b)
{
    char *j = nt_join(a, b);
    char *r = backup_git_path_norm(j);
    free(j);
    return r;
}

char *bg_parent(const char *path)
{
    BgPath p;
    char *r;
    bg_path_parse(path, &p);
    if (p.tail.n) {
        free(p.tail.v[p.tail.n - 1]);
        p.tail.n--;
    }
    r = bg_path_str(&p);
    bg_path_free(&p);
    return r;
}

char *bg_name(const char *path)
{
    BgPath p;
    char *r;
    bg_path_parse(path, &p);
    r = util_xstrdup(p.tail.n ? p.tail.v[p.tail.n - 1] : "");
    bg_path_free(&p);
    return r;
}

/* ---- the file system ---- */

static DWORD attrs(const char *path)
{
    wchar_t *w = bg_wide(path);
    DWORD a = GetFileAttributesW(w);
    free(w);
    return a;
}

bool bg_exists(const char *path)
{
    if (!path[0]) return false;
    return attrs(path) != INVALID_FILE_ATTRIBUTES;
}

bool bg_is_dir(const char *path)
{
    DWORD a;
    if (!path[0]) return false;
    a = attrs(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

/* os.mkdir(path): false with the Windows error code. */
static bool os_mkdir(const char *path, DWORD *code)
{
    wchar_t *w = bg_wide(path);
    BOOL ok = CreateDirectoryW(w, NULL);
    *code = ok ? 0 : GetLastError();
    free(w);
    return ok != 0;
}

bool bg_mkdirs(const char *path, BackupGitErr *err)
{
    DWORD code;
    if (os_mkdir(path, &code)) return true;
    if (strcmp(bg_oserror_class(code), "FileNotFoundError") == 0) {
        char *parent = bg_parent(path);
        bool same = strcmp(parent, path) == 0, ok;
        if (same) {
            free(parent);
            bg_err_os(err, code, "The system cannot find the path specified", path);
            return false;
        }
        ok = bg_mkdirs(parent, err);
        free(parent);
        if (!ok) return false;
        if (os_mkdir(path, &code)) return true;
        if (bg_is_dir(path)) return true; /* exist_ok */
        bg_err_os(err, code, "mkdir failed", path);
        return false;
    }
    if (bg_is_dir(path)) return true;
    bg_err_os(err, code, "mkdir failed", path);
    return false;
}

static HANDLE open_read(const char *path, DWORD *code)
{
    wchar_t *w = bg_wide(path);
    HANDLE h = CreateFileW(w, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                           NULL);
    *code = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    free(w);
    return h;
}

/* open(path, "wb"): CREATE_ALWAYS, as the C runtime opens O_CREAT | O_TRUNC. */
static HANDLE open_write(const char *path, DWORD *code)
{
    wchar_t *w = bg_wide(path);
    HANDLE h = CreateFileW(w, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                           NULL);
    *code = h == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    free(w);
    return h;
}

/* copyfile(src, dst) and copystat(src, dst) of shutil, on Windows. */
static bool copy_fallback(const char *src, const char *dst, BackupGitErr *err)
{
    DWORD code;
    HANDLE in = open_read(src, &code), out;
    char *buf;
    bool ok = true;
    FILETIME atime, mtime;
    DWORD a;
    if (in == INVALID_HANDLE_VALUE) {
        bg_err_os(err, code, "open failed", src);
        return false;
    }
    out = open_write(dst, &code);
    if (out == INVALID_HANDLE_VALUE) {
        CloseHandle(in);
        bg_err_os(err, code, "open failed", dst);
        return false;
    }
    buf = util_xmalloc(65536);
    for (;;) {
        DWORD got = 0, put = 0;
        if (!ReadFile(in, buf, 65536, &got, NULL)) {
            bg_err_os(err, GetLastError(), "read failed", src);
            ok = false;
            break;
        }
        if (got == 0) break;
        if (!WriteFile(out, buf, got, &put, NULL) || put != got) {
            bg_err_os(err, GetLastError(), "write failed", dst);
            ok = false;
            break;
        }
    }
    free(buf);
    CloseHandle(out);
    if (!ok) {
        CloseHandle(in);
        return false;
    }
    /* copystat: the access and modification times, then the read-only flag */
    if (!GetFileTime(in, NULL, &atime, &mtime)) {
        bg_err_os(err, GetLastError(), "stat failed", src);
        CloseHandle(in);
        return false;
    }
    CloseHandle(in);
    {
        wchar_t *w = bg_wide(dst);
        HANDLE h = CreateFileW(w, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                               OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
        if (h == INVALID_HANDLE_VALUE || !SetFileTime(h, NULL, &atime, &mtime)) {
            code = GetLastError();
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
            free(w);
            bg_err_os(err, code, "utime failed", dst);
            return false;
        }
        CloseHandle(h);
        a = attrs(src);
        if (a != INVALID_FILE_ATTRIBUTES) {
            DWORD d = GetFileAttributesW(w);
            if (d != INVALID_FILE_ATTRIBUTES) {
                DWORD nd = (a & FILE_ATTRIBUTE_READONLY) ? (d | FILE_ATTRIBUTE_READONLY) : (d & ~(DWORD)FILE_ATTRIBUTE_READONLY);
                if (nd != d && !SetFileAttributesW(w, nd)) {
                    code = GetLastError();
                    free(w);
                    bg_err_os(err, code, "chmod failed", dst);
                    return false;
                }
            }
        }
        free(w);
    }
    return true;
}

bool bg_copy2(const char *src, const char *dst_in, BackupGitErr *err)
{
    char *dst;
    wchar_t *ws, *wd;
    HRESULT hr;
    COPYFILE2_EXTENDED_PARAMETERS ext;
    bool ok;
    if (bg_is_dir(dst_in)) {
        /* os.path.join(dst, os.path.basename(src)) */
        const char *base = src;
        for (const char *p = src; *p; p++) {
            if (*p == '\\' || *p == '/' || (*p == ':' && p == src + 1)) base = p + 1;
        }
        dst = nt_join(dst_in, base);
    } else {
        dst = util_xstrdup(dst_in);
    }
    ws = bg_wide(src);
    wd = bg_wide(dst);
    memset(&ext, 0, sizeof ext);
    ext.dwSize = sizeof ext;
    ext.dwCopyFlags = COPY_FILE_ALLOW_DECRYPTED_DESTINATION;
    hr = CopyFile2(ws, wd, &ext);
    free(ws);
    free(wd);
    if (SUCCEEDED(hr)) {
        free(dst);
        return true;
    }
    {
        DWORD code = (HRESULT_FACILITY(hr) == FACILITY_WIN32) ? (DWORD)HRESULT_CODE(hr) : (DWORD)hr;
        if (code != ERROR_ACCESS_DENIED) {
            bg_err_os(err, code, "CopyFile2 failed", src);
            free(dst);
            return false;
        }
    }
    ok = copy_fallback(src, dst, err);
    free(dst);
    return ok;
}

bool bg_replace(const char *src, const char *dst, BackupGitErr *err)
{
    wchar_t *ws = bg_wide(src), *wd = bg_wide(dst);
    BOOL ok = MoveFileExW(ws, wd, MOVEFILE_REPLACE_EXISTING);
    DWORD code = ok ? 0 : GetLastError();
    free(ws);
    free(wd);
    if (!ok) bg_err_os(err, code, "replace failed", src);
    return ok != 0;
}

/* Strict UTF-8 (CPython's decoder without errors): the offset of the first ill-formed byte, or len. */
static size_t utf8_bad(const unsigned char *s, size_t len)
{
    size_t i = 0;
    while (i < len) {
        unsigned c = s[i];
        size_t need;
        unsigned lo = 0x80, hi = 0xbf;
        if (c < 0x80) {
            i++;
            continue;
        }
        if (c >= 0xc2 && c <= 0xdf) {
            need = 1;
        } else if (c >= 0xe0 && c <= 0xef) {
            need = 2;
            if (c == 0xe0) lo = 0xa0;
            if (c == 0xed) hi = 0x9f;
        } else if (c >= 0xf0 && c <= 0xf4) {
            need = 3;
            if (c == 0xf0) lo = 0x90;
            if (c == 0xf4) hi = 0x8f;
        } else {
            return i;
        }
        for (size_t k = 1; k <= need; k++) {
            unsigned b;
            if (i + k >= len) return i;
            b = s[i + k];
            if (k == 1 ? (b < lo || b > hi) : (b < 0x80 || b > 0xbf)) return i;
        }
        i += need + 1;
    }
    return len;
}

char *bg_read_text(const char *path, BackupGitErr *err)
{
    DWORD code;
    HANDLE h = open_read(path, &code);
    StrBuf sb;
    char buf[65536];
    size_t bad, n = 0;
    if (h == INVALID_HANDLE_VALUE) {
        bg_err_os(err, code, "open failed", path);
        return NULL;
    }
    sb_init(&sb);
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(h, buf, sizeof buf, &got, NULL)) {
            code = GetLastError();
            CloseHandle(h);
            sb_free(&sb);
            bg_err_os(err, code, "read failed", path);
            return NULL;
        }
        if (got == 0) break;
        sb_putn(&sb, buf, got);
    }
    CloseHandle(h);
    bad = utf8_bad((const unsigned char *)sb.s, sb.len);
    if (bad < sb.len) {
        bg_err_set(err, "UnicodeDecodeError", false, "'utf-8' codec can't decode byte 0x%02x in position %zu",
                   (unsigned char)sb.s[bad], bad);
        sb_free(&sb);
        return NULL;
    }
    for (size_t i = 0; i < sb.len; i++) {
        if (sb.s[i] == '\r') {
            sb.s[n++] = '\n';
            if (i + 1 < sb.len && sb.s[i + 1] == '\n') i++;
        } else {
            sb.s[n++] = sb.s[i];
        }
    }
    sb.s[n] = '\0';
    sb.len = n;
    return sb.s;
}

bool bg_write_text(const char *path, const char *text, BackupGitErr *err)
{
    DWORD code, put;
    HANDLE h = open_write(path, &code);
    StrBuf sb;
    bool ok;
    if (h == INVALID_HANDLE_VALUE) {
        bg_err_os(err, code, "open failed", path);
        return false;
    }
    sb_init(&sb);
    for (const char *p = text; *p; p++) {
        if (*p == '\n') sb_putc(&sb, '\r');
        sb_putc(&sb, *p);
    }
    ok = WriteFile(h, sb.s, (DWORD)sb.len, &put, NULL) && put == sb.len;
    code = ok ? 0 : GetLastError();
    CloseHandle(h);
    sb_free(&sb);
    if (!ok) bg_err_os(err, code, "write failed", path);
    return ok;
}

bool bg_list_dir(const char *path, StrList *names, BackupGitErr *err)
{
    char *pat = nt_join(path, "*");
    wchar_t *w = bg_wide(pat);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(w, &fd);
    free(w);
    free(pat);
    memset(names, 0, sizeof *names);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD code = GetLastError();
        if (code == ERROR_FILE_NOT_FOUND) return true;
        bg_err_os(err, code, "scandir failed", path);
        return false;
    }
    do {
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        VEC_PUSH(names, bg_narrow(fd.cFileName, wcslen(fd.cFileName)));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return true;
}

/* The final path of an existing file or directory, as a malloc'ed wide string, or NULL. */
static wchar_t *final_path(const wchar_t *w)
{
    HANDLE h = CreateFileW(w, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS, NULL);
    DWORD n;
    wchar_t *out;
    if (h == INVALID_HANDLE_VALUE) return NULL;
    n = GetFinalPathNameByHandleW(h, NULL, 0, VOLUME_NAME_DOS);
    if (n == 0) {
        CloseHandle(h);
        return NULL;
    }
    out = util_xmalloc((n + 1) * sizeof *out);
    if (GetFinalPathNameByHandleW(h, out, n + 1, VOLUME_NAME_DOS) == 0) {
        free(out);
        out = NULL;
    }
    CloseHandle(h);
    return out;
}

char *bg_resolve(const char *path)
{
    wchar_t *w = bg_wide(path), *f, *full;
    char *r, *n;
    DWORD need = GetFullPathNameW(w, 0, NULL, NULL);
    full = util_xmalloc(((size_t)need + 2) * sizeof *full);
    if (need == 0 || GetFullPathNameW(w, need + 1, full, NULL) == 0) wcscpy(full, w);
    free(w);
    f = final_path(full);
    if (!f) {
        r = bg_narrow(full, wcslen(full));
    } else if (wcsncmp(f, L"\\\\?\\UNC\\", 8) == 0) {
        StrBuf sb;
        char *rest = bg_narrow(f + 8, wcslen(f + 8));
        sb_init(&sb);
        sb_puts(&sb, "\\\\");
        sb_puts(&sb, rest);
        free(rest);
        r = sb.s;
    } else if (wcsncmp(f, L"\\\\?\\", 4) == 0) {
        r = bg_narrow(f + 4, wcslen(f + 4));
    } else {
        r = bg_narrow(f, wcslen(f));
    }
    free(f);
    free(full);
    n = backup_git_path_norm(r);
    free(r);
    return n;
}

bool bg_same_dir(const char *a, const char *b)
{
    wchar_t *wa = bg_wide(a), *wb = bg_wide(b);
    wchar_t *fa = final_path(wa), *fb = final_path(wb);
    bool same = fa && fb && CompareStringOrdinal(fa, -1, fb, -1, TRUE) == CSTR_EQUAL;
    free(wa);
    free(wb);
    free(fa);
    free(fb);
    return same;
}
