/*
 * utf8.c  UTF-8 text for the port's names, notes and fields (see utf8.h)
 */

#include <string.h>

#include "utf8.h"
#include "naomi_host.h"

int utf8_char_len(const char* str, size_t n) {
    const unsigned char* s = (const unsigned char*)str;
    unsigned char lo = 0x80, hi = 0xBF;
    int len, i;
    if (n == 0) {
        return -1;
    }
    if (s[0] < 0x80) {
        return 1;
    } else if (s[0] >= 0xC2 && s[0] <= 0xDF) {
        len = 2;
    } else if (s[0] >= 0xE0 && s[0] <= 0xEF) {
        len = 3;
        if (s[0] == 0xE0) lo = 0xA0;        /* not overlong */
        if (s[0] == 0xED) hi = 0x9F;        /* not a surrogate */
    } else if (s[0] >= 0xF0 && s[0] <= 0xF4) {
        len = 4;
        if (s[0] == 0xF0) lo = 0x90;        /* not overlong */
        if (s[0] == 0xF4) hi = 0x8F;        /* not above U+10FFFF */
    } else {
        return 0;
    }
    for (i = 1; i < len; i++) {
        if ((size_t)i >= n) {
            return -1;
        }
        if (s[i] < (i == 1 ? lo : 0x80) || s[i] > (i == 1 ? hi : 0xBF)) {
            return 0;
        }
    }
    return len;
}

uint32_t utf8_decode(const char* str, size_t n, int* len) {
    const unsigned char* s = (const unsigned char*)str;
    int l = utf8_char_len(str, n), i;
    uint32_t cp;
    if (l <= 0) {
        *len = n > 0 ? 1 : 0;
        return UTF8_BAD;
    }
    *len = l;
    if (l == 1) {
        return s[0];
    }
    cp = s[0] & (0x7Fu >> l);
    for (i = 1; i < l; i++) {
        cp = (cp << 6) | (s[i] & 0x3Fu);
    }
    return cp;
}

int utf8_encode(uint32_t cp, char out[4]) {
    if ((cp >= 0xD800 && cp <= 0xDFFF) || cp > 0x10FFFF) {
        cp = UTF8_BAD;
    }
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

size_t utf8_back(const char* s, size_t n) {
    size_t i;
    /* the character that ends at n is at most 4 bytes back and has to be whole */
    for (i = n > 4 ? n - 4 : 0; i < n; i++) {
        if (utf8_char_len(s + i, n - i) == (int)(n - i)) {
            return i;
        }
    }
    return n > 0 ? n - 1 : 0;
}

size_t utf8_prefix(const char* s, size_t max_chars) {
    size_t i = 0, n = strlen(s), c;
    for (c = 0; c < max_chars && i < n; c++) {
        int len;
        utf8_decode(s + i, n - i, &len);
        i += (size_t)len;
    }
    return i;
}

void utf8_drop_partial(char* s) {
    size_t i = 0, n = strlen(s);
    while (i < n) {
        int len = utf8_char_len(s + i, n - i);
        if (len < 0) {
            s[i] = 0;
            return;
        }
        i += len > 0 ? (size_t)len : 1u;
    }
}

void utf8_copy(char* dst, size_t cap, const char* src) {
    size_t n;
    if (cap == 0) {
        return;
    }
    n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
    }
    memcpy(dst, src, n);
    dst[n] = 0;
    utf8_drop_partial(dst);
}

size_t utf8_append_typed(char* dst, size_t cap, const char* src, int ascii_only) {
    size_t n = strlen(dst), start = n, i = 0, m = strlen(src);
    while (i < m) {
        int len;
        uint32_t cp = utf8_decode(src + i, m - i, &len);
        int keep = cp >= 0x20 && cp != 0x7F && !(cp >= 0x80 && cp <= 0x9F) && cp != UTF8_BAD;
        if (ascii_only && cp > 0x7E) {
            keep = 0;
        }
        if (keep) {
            if (n + (size_t)len >= cap) {
                break;
            }
            memcpy(dst + n, src + i, (size_t)len);
            n += (size_t)len;
        }
        i += (size_t)len;
    }
    if (cap > 0) {
        dst[n < cap ? n : cap - 1] = 0;
    }
    return n - start;
}

int utf8_pop(char* s) {
    size_t n = strlen(s);
    if (n == 0) {
        return 0;
    }
    s[utf8_back(s, n)] = 0;
    return 1;
}

/* ---- check ---- */

static int bad(const char* what) {
    host_log("UTF8 FAIL: %s", what);
    return 1;
}

int utf8_run_check(void) {
    static const struct {
        const char* s;
        int len;
    } lens[] = {
        { "A", 1 }, { "\xC3\xA9", 2 }, { "\xE8\xAA\x9E", 3 }, { "\xF0\x9F\x98\x80", 4 },
        { "\xC0\x80", 0 }, { "\xC1\xBF", 0 }, { "\xE0\x80\xAF", 0 }, { "\xED\xA0\x80", 0 },
        { "\xF0\x80\x80\x80", 0 }, { "\xF4\x90\x80\x80", 0 }, { "\xF5\x80\x80\x80", 0 }, { "\xFF", 0 },
        { "\x80", 0 }, { "\xC3", -1 }, { "\xE8\xAA", -1 }, { "\xC3" "A", 0 },
    };
    char buf[16], enc[4];
    size_t i;
    int len;

    for (i = 0; i < sizeof lens / sizeof lens[0]; i++) {
        if (utf8_char_len(lens[i].s, strlen(lens[i].s)) != lens[i].len) {
            host_log("UTF8 FAIL: length of vector %u", (unsigned)i);
            return 1;
        }
    }
    if (utf8_decode("\xE8\xAA\x9E", 3, &len) != 0x8A9E || len != 3 || utf8_decode("\xFF", 1, &len) != UTF8_BAD ||
        len != 1 || utf8_decode("\xF0\x9F\x98\x80", 4, &len) != 0x1F600) {
        return bad("decode");
    }
    if (utf8_encode(0xE9, enc) != 2 || memcmp(enc, "\xC3\xA9", 2) != 0 || utf8_encode(0xD800, enc) != 3 ||
        memcmp(enc, "\xEF\xBF\xBD", 3) != 0) {
        return bad("encode");
    }
    utf8_copy(buf, 6, "ab\xE8\xAA\x9E\xE8\xAA\x9E");       /* 5 bytes: "ab" and the first character */
    if (strcmp(buf, "ab\xE8\xAA\x9E") != 0) {
        return bad("copy cut between characters");
    }
    utf8_copy(buf, 5, "ab\xE8\xAA\x9E");                   /* 4 bytes: the character does not fit */
    if (strcmp(buf, "ab") != 0) {
        return bad("copy dropped a cut character");
    }
    if (utf8_prefix("J\xC3\x93" "AO", 2) != 3 || utf8_back("a\xC3\xA9", 3) != 1 || utf8_back("a\xFF", 2) != 1) {
        return bad("prefix or back");
    }
    strcpy(buf, "x");
    if (utf8_append_typed(buf, sizeof buf, "\xC3\xA9\x01\xFF\xE8\xAA\x9E", 0) != 5 ||
        strcmp(buf, "x\xC3\xA9\xE8\xAA\x9E") != 0) {
        return bad("typed text keeps whole characters, not control or stray bytes");
    }
    strcpy(buf, "x");
    if (utf8_append_typed(buf, sizeof buf, "a\xC3\xA9" "b", 1) != 2 || strcmp(buf, "xab") != 0) {
        return bad("typed ASCII only");
    }
    strcpy(buf, "abcd");
    if (utf8_append_typed(buf, 7, "\xE8\xAA\x9E", 0) != 0 || strcmp(buf, "abcd") != 0) {
        return bad("typed text that does not fit is not cut");
    }
    if (!utf8_pop(buf) || strcmp(buf, "abc") != 0) {
        return bad("pop ASCII");
    }
    strcpy(buf, "a\xE8\xAA\x9E");
    if (!utf8_pop(buf) || strcmp(buf, "a") != 0 || !utf8_pop(buf) || utf8_pop(buf)) {
        return bad("pop a whole character");
    }
    return 0;
}
