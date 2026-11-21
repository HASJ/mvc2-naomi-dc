/*
 * utf8.h  UTF-8 text for the port's names, notes and fields (utf8.c)
 *
 * The port keeps text as UTF-8 (the Windows build's code page, from its manifest). These cut text between
 * characters, so a fixed-size field never ends in part of one, and read it strictly: an overlong form, a surrogate,
 * a code point above U+10FFFF or a stray byte is malformed.
 */

#ifndef UTF8_H
#define UTF8_H

#include <stddef.h>
#include <stdint.h>

#define UTF8_BAD 0xFFFDu        /* what a malformed byte reads as */

/* the bytes of the character at s, of the n there: 1-4, 0 when malformed, -1 when cut short by n */
int utf8_char_len(const char* s, size_t n);
/* the character at s (n bytes at most) and, in *len, its bytes; a malformed or cut byte is UTF8_BAD, 1 byte */
uint32_t utf8_decode(const char* s, size_t n, int* len);
/* cp in out, 1-4 bytes (UTF8_BAD for a surrogate or above U+10FFFF); its bytes */
int utf8_encode(uint32_t cp, char out[4]);
/* where the character before s[n] starts (a malformed byte is one character) */
size_t utf8_back(const char* s, size_t n);
/* the bytes of s's first max_chars characters */
size_t utf8_prefix(const char* s, size_t max_chars);
/* s without a character cut short at its end */
void utf8_drop_partial(char* s);
/* src into dst (cap bytes), cut between characters */
void utf8_copy(char* dst, size_t cap, const char* src);
/* typed text onto the end of dst (cap bytes): its whole, well-formed characters while they fit, without control
   characters; with ascii_only, only U+0020 to U+007E. The bytes added */
size_t utf8_append_typed(char* dst, size_t cap, const char* src, int ascii_only);
/* the last character of s removed; 1 when there was one */
int utf8_pop(char* s);

int utf8_run_check(void);       /* 0 when the vectors pass; logs the first that does not */

#endif
