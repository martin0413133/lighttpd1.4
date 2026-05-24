/*
 * burl - buffer URL normalization
 *
 * Copyright(c) 2018 Glenn Strauss gstrauss()gluelogic.com  All rights reserved
 * License: BSD 3-clause (same as lighttpd)
 */
#include "first.h"
#include "burl.h"

#include <string.h>

#include "buffer.h"
#include "base64.h"

static const char hex_chars_uc[] = "0123456789ABCDEF";

/* everything except: ! $ & ' ( ) * + , - . / 0-9 : ; = ? @ A-Z _ a-z ~ */
static const char encoded_chars_http_uri_reqd[] = {
  /*
  0  1  2  3  4  5  6  7  8  9  A  B  C  D  E  F
  */
  1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,  /*  00 -  0F control chars */
  1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,  /*  10 -  1F */
  1, 0, 1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,  /*  20 -  2F space " # % */
  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 0,  /*  30 -  3F < > */
  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,  /*  40 -  4F */
  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0,  /*  50 -  5F [ \ ] ^ */
  1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,  /*  60 -  6F ` */
  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 1,  /*  70 -  7F { | } DEL */
  1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,  /*  80 -  8F */
  1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,  /*  90 -  9F */
  1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,  /*  A0 -  AF */
  1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,  /*  B0 -  BF */
  1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,  /*  C0 -  CF */
  1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,  /*  D0 -  DF */
  1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,  /*  E0 -  EF */
  1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,  /*  F0 -  FF */
};


/* c (char) and n (nibble) MUST be unsigned integer types */
#define li_cton(c,n) \
  (((n) = (c) - '0') <= 9 || (((n) = ((c)&0xdf) - 'A') <= 5 ? ((n) += 10) : 0))

/* b (byte) MUST be unsigned integer type
 * https://en.wikipedia.org/wiki/UTF-8
 * detect invalid UTF-8 byte and byte in overlong encoding of 7-bit ASCII
 * (but does not detect other invalid/overlong multibyte encoding sequences) */
#define li_utf8_invalid_byte(b) light_utf8_invalid_byte(b)


_Safe static int burl_is_unreserved (const int c)
{
    return (light_isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~');
}


_Safe static int burl_normalize_basic_unreserved_fix (buffer *_Borrow b, buffer *_Borrow t, int i, int qs)
{
    int j = i;
    const int used = (int)buffer_clen(&_Const *b);
    unsigned char *s = _Unsafe((unsigned char *)(char *)&_Mut *b->ptr);
    unsigned char *p =
      _Unsafe((unsigned char *)buffer_string_prepare_copy(&_Mut *t,i+(used-i)*3+1));
    unsigned int n1, n2;
    n1 = 0; n2 = 0;
    _Unsafe { memcpy(p, s, (size_t)i); }
    for (; i < used; ++i, ++j) {
        if (!_Unsafe(encoded_chars_http_uri_reqd[s[i]])) {
            _Unsafe { p[j] = s[i]; }
            if (_Unsafe(__builtin_expect( (s[i] == '?'), 0)) && -1 == qs) qs = j;
        }
        else if (_Unsafe(s[i]=='%' && li_cton(s[i+1], n1) && li_cton(s[i+2], n2))) {
            const unsigned int x = (n1 << 4) | n2;
            if (burl_is_unreserved((int)x)) {
                _Unsafe { p[j] = x; }
            }
            else {
                _Unsafe {
                    p[j]   = '%';
                    p[++j] = hex_chars_uc[n1]; /*(s[i+1] & 0xdf)*/
                    p[++j] = hex_chars_uc[n2]; /*(s[i+2] & 0xdf)*/
                }
                if (_Unsafe(li_utf8_invalid_byte(x))) qs = -2;
            }
            i+=2;
        }
        else if (_Unsafe(s[i]) == '#') break; /* ignore fragment */
        else {
            _Unsafe {
                p[j]   = '%';
                p[++j] = hex_chars_uc[(s[i] >> 4) & 0xF];
                p[++j] = hex_chars_uc[s[i] & 0xF];
            }
            if (_Unsafe(li_utf8_invalid_byte(s[i]))) qs = -2;
        }
    }
    _Unsafe { buffer_copy_string_len(&_Mut *b, &_Const *(char *)p, (size_t)j); }
    return qs;
}


_Safe static int burl_normalize_basic_unreserved (buffer *_Borrow b, buffer *_Borrow t)
{
    unsigned char *s = _Unsafe((unsigned char *)(char *)&_Mut *b->ptr);
    const int used = (int)buffer_clen(&_Const *b);
    unsigned int n1, n2, x;
    int qs = -1;

    n1 = 0; n2 = 0; x = 0;
    for (int i = 0; i < used; ++i) {
        if (!_Unsafe(encoded_chars_http_uri_reqd[s[i]])) {
            if (_Unsafe(__builtin_expect( (s[i] == '?'), 0)) && -1 == qs) qs = i;
        }
        else if (_Unsafe(s[i]=='%' && li_cton(s[i+1], n1) && li_cton(s[i+2], n2)
                 && !burl_is_unreserved((int)(x = (n1 << 4) | n2)))) {
            if (_Unsafe(li_utf8_invalid_byte(x))) qs = -2;
            if (_Unsafe(s[i+1]) >= 'a') _Unsafe { s[i+1] &= 0xdf; } /* uppercase hex */
            if (_Unsafe(s[i+2]) >= 'a') _Unsafe { s[i+2] &= 0xdf; } /* uppercase hex */
            i+=2;
        }
        else if (_Unsafe(s[i]) == '#') { /* ignore fragment */
            buffer_truncate(&_Mut *b, (uint32_t)i);
            break;
        }
        else {
            qs = burl_normalize_basic_unreserved_fix(&_Mut *b, &_Mut *t, i, qs);
            break;
        }
    }

    return qs;
}


_Safe static int burl_normalize_basic_required_fix (buffer *_Borrow b, buffer *_Borrow t, int i, int qs)
{
    int j = i;
    const int used = (int)buffer_clen(&_Const *b);
    unsigned char *s = _Unsafe((unsigned char *)(char *)&_Mut *b->ptr);
    unsigned char *p =
      _Unsafe((unsigned char *)buffer_string_prepare_copy(&_Mut *t,i+(used-i)*3+1));
    unsigned int n1, n2;
    int invalid_utf8 = 0;
    n1 = 0; n2 = 0;
    _Unsafe { memcpy(p, s, (size_t)i); }
    for (; i < used; ++i, ++j) {
        if (!_Unsafe(encoded_chars_http_uri_reqd[s[i]])) {
            _Unsafe { p[j] = s[i]; }
            if (_Unsafe(__builtin_expect( (s[i] == '?'), 0))) qs = j;
        }
        else if (_Unsafe(s[i]=='%' && li_cton(s[i+1], n1) && li_cton(s[i+2], n2))) {
            const unsigned int x = (n1 << 4) | n2;
            if (!_Unsafe(encoded_chars_http_uri_reqd[x])
                && (qs < 0
                    ? (x != '/' && x != '?')
                    : (x != '&' && x != '=' && x != ';' && x != '+'))) {
                _Unsafe { p[j] = x; }
            }
            else {
                _Unsafe {
                    p[j]   = '%';
                    p[++j] = hex_chars_uc[n1]; /*(s[i+1] & 0xdf)*/
                    p[++j] = hex_chars_uc[n2]; /*(s[i+2] & 0xdf)*/
                }
                invalid_utf8 |= _Unsafe(li_utf8_invalid_byte(x));
            }
            i+=2;
        }
        else if (_Unsafe(s[i]) == '#') break; /* ignore fragment */
        else {
            _Unsafe {
                p[j]   = '%';
                p[++j] = hex_chars_uc[(s[i] >> 4) & 0xF];
                p[++j] = hex_chars_uc[s[i] & 0xF];
            }
            invalid_utf8 |= _Unsafe(li_utf8_invalid_byte(s[i]));
        }
    }
    _Unsafe { buffer_copy_string_len(&_Mut *b, &_Const *(char *)p, (size_t)j); }
    return !invalid_utf8 ? qs : -2;
}


_Safe static int burl_normalize_basic_required (buffer *_Borrow b, buffer *_Borrow t)
{
    unsigned char *s = _Unsafe((unsigned char *)(char *)&_Mut *b->ptr);
    const int used = (int)buffer_clen(&_Const *b);
    unsigned int n1, n2, x;
    int qs = -1;
    int invalid_utf8 = 0;

    n1 = 0; n2 = 0; x = 0;
    for (int i = 0; i < used; ++i) {
        if (!_Unsafe(encoded_chars_http_uri_reqd[s[i]])) {
            if (_Unsafe(s[i]) == '?') qs = i;
        }
        else if (_Unsafe(s[i]=='%' && li_cton(s[i+1], n1) && li_cton(s[i+2], n2)
                 && (encoded_chars_http_uri_reqd[(x = (n1 << 4) | n2)]
                     || (qs < 0
                         ? (x == '/' || x == '?')
                         : (x == '&' || x == '=' || x == ';' || x == '+'))))) {
            invalid_utf8 |= _Unsafe(li_utf8_invalid_byte(x));
            if (_Unsafe(s[i+1]) >= 'a') _Unsafe { s[i+1] &= 0xdf; } /* uppercase hex */
            if (_Unsafe(s[i+2]) >= 'a') _Unsafe { s[i+2] &= 0xdf; } /* uppercase hex */
            i+=2;
        }
        else if (_Unsafe(s[i]) == '#') { /* ignore fragment */
            buffer_truncate(&_Mut *b, (uint32_t)i);
            break;
        }
        else {
            qs = burl_normalize_basic_required_fix(&_Mut *b, &_Mut *t, i, qs);
            break;
        }
    }

    return !invalid_utf8 ? qs : -2;
}


_Safe static int burl_contains_ctrls (const buffer *_Borrow b)
{
    const char *s = _Unsafe((const char *)&_Const *b->ptr);
    const int used = (int)buffer_clen(&_Const *b);
    for (int i = 0; i < used; ++i) {
        if (_Unsafe(s[i] == '%' && (s[i+1] < '2' || (s[i+1] == '7' && s[i+2] == 'F'))))
            return 1;
    }
    return 0;
}


_Safe static void burl_normalize_qs20_to_plus_fix (buffer *_Borrow b, int i)
{
    char *s = _Unsafe((char *)&_Mut *b->ptr);
    const int used = (int)buffer_clen(&_Const *b);
    int j = i;
    for (; i < used; ++i, ++j) {
        _Unsafe { s[j] = s[i]; }
        if (_Unsafe(s[i] == '%' && s[i+1] == '2' && s[i+2] == '0')) {
            _Unsafe { s[j] = '+'; }
            i+=2;
        }
    }
    buffer_truncate(&_Mut *b, (uint32_t)j);
}


_Safe static void burl_normalize_qs20_to_plus (buffer *_Borrow b, int qs)
{
    const char *s = _Unsafe((const char *)&_Const *b->ptr);
    const int used = qs < 0 ? 0 : (int)buffer_clen(&_Const *b);
    int i;
    if (qs < 0) return;
    for (i = qs+1; i < used; ++i) {
        if (_Unsafe(s[i] == '%' && s[i+1] == '2' && s[i+2] == '0')) break;
    }
    if (i != used) burl_normalize_qs20_to_plus_fix(&_Mut *b, i);
}


_Safe static int burl_normalize_2F_to_slash_fix (buffer *_Borrow b, int qs, int i)
{
    char *s = _Unsafe((char *)&_Mut *b->ptr);
    const int blen = (int)buffer_clen(&_Const *b);
    const int used = qs < 0 ? blen : qs;
    int j = i;
    for (; i < used; ++i, ++j) {
        _Unsafe { s[j] = s[i]; }
        if (_Unsafe(s[i] == '%' && s[i+1] == '2' && s[i+2] == 'F')) {
            _Unsafe { s[j] = '/'; }
            i+=2;
        }
    }
    if (qs >= 0) {
        const int qslen = blen - qs;
        _Unsafe { memmove(s+j, s+qs, (size_t)qslen); }
        qs = j;
        j += qslen;
    }
    buffer_truncate(&_Mut *b, (uint32_t)j);
    return qs;
}


_Safe static int burl_normalize_2F_to_slash (buffer *_Borrow b, int qs, int flags)
{
    /*("%2F" must already have been uppercased during normalization)*/
    const char *s = _Unsafe((const char *)&_Const *b->ptr);
    const int used = qs < 0 ? (int)buffer_clen(&_Const *b) : qs;
    for (int i = 0; i < used; ++i) {
        if (_Unsafe(s[i] == '%' && s[i+1] == '2' && s[i+2] == 'F')) {
            return (flags & HTTP_PARSEOPT_URL_NORMALIZE_PATH_2F_DECODE)
              ? burl_normalize_2F_to_slash_fix(&_Mut *b, qs, i)
              : -2; /*(flags & HTTP_PARSEOPT_URL_NORMALIZE_PATH_2F_REJECT)*/
        }
    }
    return qs;
}


_Safe static int burl_normalize_path (buffer *_Borrow b, buffer *_Borrow t, int qs, int flags)
{
    unsigned char *s = _Unsafe((unsigned char *)(char *)&_Mut *b->ptr);
    const int used = (int)buffer_clen(&_Const *b);
    int path_simplify = 0;
    for (int i = 0, len = qs < 0 ? used : qs; i < len; ++i) {
        if (_Unsafe(s[i] == '.' && (s[i+1] != '.' || ++i)
            && (s[i+1] == '/' || s[i+1] == '?' || s[i+1] == '\0'))) {
            path_simplify = 1;
            break;
        }
        while (i < len && _Unsafe(s[i]) != '/') ++i;
        if (_Unsafe(s[i] == '/' && s[i+1] == '/')) { /*(s[len] != '/')*/
            path_simplify = 1;
            break;
        }
    }

    if (path_simplify) {
        if (flags & HTTP_PARSEOPT_URL_NORMALIZE_PATH_DOTSEG_REJECT) return -2;
        if (qs >= 0) {
            _Unsafe { buffer_copy_string_len(&_Mut *t, &_Const *((char *)s+qs), (size_t)(used - qs)); }
            buffer_truncate(&_Mut *b, (uint32_t)qs);
        }

        buffer_path_simplify(&_Mut *b);

        if (qs >= 0) {
            qs = (int)buffer_clen(&_Const *b);
            _Unsafe { buffer_append_string_len(&_Mut *b, &_Const *(char *)&_Mut *t->ptr, buffer_clen(&_Const *t)); }
        }
    }

    return qs;
}


__attribute_cold__
__attribute_noinline__
__attribute_pure__
_Safe static int burl_scan_qmark (const buffer * const _Borrow b) {
    const char *bp = _Unsafe((const char *)&_Const *b->ptr);
    const char *qmark = _Unsafe((const char *)strchr(bp, '?'));
    return qmark ? (int)_Unsafe(qmark - bp) : -1;
}


_Safe int burl_normalize (buffer *_Borrow b, buffer *_Borrow t, int flags)
{
    int qs;

  #if defined(_WIN32) || defined(__CYGWIN__)
    /* Windows and Cygwin treat '\\' as '/' if '\\' is present in path;
     * convert to '/' for consistency before percent-encoding
     * normalization which will convert '\\' to "%5C" in the URL.
     * (Clients still should not be sending '\\' unencoded in requests.) */
    if (flags & HTTP_PARSEOPT_URL_NORMALIZE_PATH_BACKSLASH_TRANS) {
        for (char *p = b->ptr; *p != '?' && *p != '\0'; ++p) {
            if (*p == '\\') *p = '/';
        }
    }
  #endif

    qs = (flags & HTTP_PARSEOPT_URL_NORMALIZE_REQUIRED)
      ? burl_normalize_basic_required(&_Mut *b, &_Mut *t)
      : burl_normalize_basic_unreserved(&_Mut *b, &_Mut *t);
    if (-2 == qs) {
        if (flags & HTTP_PARSEOPT_URL_NORMALIZE_INVALID_UTF8_REJECT) return -2;
        qs = burl_scan_qmark(&_Const *b);
    }

    if (flags & HTTP_PARSEOPT_URL_NORMALIZE_CTRLS_REJECT) {
        if (burl_contains_ctrls(&_Const *b)) return -2;
    }

    if (flags & (HTTP_PARSEOPT_URL_NORMALIZE_PATH_2F_DECODE
                |HTTP_PARSEOPT_URL_NORMALIZE_PATH_2F_REJECT)) {
        qs = burl_normalize_2F_to_slash(&_Mut *b, qs, flags);
        if (-2 == qs) return -2;
    }

    if (flags & (HTTP_PARSEOPT_URL_NORMALIZE_PATH_DOTSEG_REMOVE
                |HTTP_PARSEOPT_URL_NORMALIZE_PATH_DOTSEG_REJECT)) {
        qs = burl_normalize_path(&_Mut *b, &_Mut *t, qs, flags);
        if (-2 == qs) return -2;
    }

    if (flags & HTTP_PARSEOPT_URL_NORMALIZE_QUERY_20_PLUS) {
        if (qs >= 0) burl_normalize_qs20_to_plus(&_Mut *b, qs);
    }

    return qs;
}


_Safe static void burl_append_encode_nde (buffer * const _Borrow b, const char * const str, const size_t len)
{
    /* percent-encodes everything except unreserved  - . 0-9 A-Z _ a-z ~
     * unless already percent-encoded (does not double-encode) */
    /* Note: not checking for invalid UTF-8 */
    char *p = buffer_string_prepare_append(&_Mut *b, len*3);
    unsigned int n1, n2;
    int j = 0;
    n1 = 0; n2 = 0;
    for (unsigned int i = 0; i < len; ++i, ++j) {
        if (_Unsafe(str[i]=='%' && li_cton(str[i+1], n1) && li_cton(str[i+2], n2))) {
            const unsigned int x = (n1 << 4) | n2;
            if (burl_is_unreserved((int)x)) {
                _Unsafe { p[j] = (char)x; }
            }
            else { /* leave UTF-8, control chars, and required chars encoded */
                _Unsafe {
                    p[j]   = '%';
                    p[++j] = str[i+1];
                    p[++j] = str[i+2];
                }
            }
            i+=2;
        }
        else if (burl_is_unreserved(_Unsafe(str[i]))) {
            _Unsafe { p[j] = str[i]; }
        }
        else {
            _Unsafe {
                p[j]   = '%';
                p[++j] = hex_chars_uc[(str[i] >> 4) & 0xF];
                p[++j] = hex_chars_uc[str[i] & 0xF];
            }
        }
    }
    buffer_commit(&_Mut *b, (size_t)j);
}


_Safe static void burl_append_encode_psnde (buffer * const _Borrow b, const char * const str, const size_t len)
{
    /* percent-encodes everything except unreserved  - . 0-9 A-Z _ a-z ~ plus /
     * unless already percent-encoded (does not double-encode) */
    /* Note: not checking for invalid UTF-8 */
    char *p = buffer_string_prepare_append(&_Mut *b, len*3);
    unsigned int n1, n2;
    int j = 0;
    n1 = 0; n2 = 0;
    for (unsigned int i = 0; i < len; ++i, ++j) {
        if (_Unsafe(str[i]=='%' && li_cton(str[i+1], n1) && li_cton(str[i+2], n2))) {
            const unsigned int x = (n1 << 4) | n2;
            if (burl_is_unreserved((int)x)) {
                _Unsafe { p[j] = (char)x; }
            }
            else { /* leave UTF-8, control chars, and required chars encoded */
                _Unsafe {
                    p[j]   = '%';
                    p[++j] = str[i+1];
                    p[++j] = str[i+2];
                }
            }
            i+=2;
        }
        else if (burl_is_unreserved(_Unsafe(str[i])) || _Unsafe(str[i]) == '/') {
            _Unsafe { p[j] = str[i]; }
        }
        else {
            _Unsafe {
                p[j]   = '%';
                p[++j] = hex_chars_uc[(str[i] >> 4) & 0xF];
                p[++j] = hex_chars_uc[str[i] & 0xF];
            }
        }
    }
    buffer_commit(&_Mut *b, (size_t)j);
}


_Safe static void burl_append_encode_all (buffer * const _Borrow b, const char * const str, const size_t len)
{
    /* percent-encodes everything except unreserved  - . 0-9 A-Z _ a-z ~
     * Note: double-encodes any existing '%') */
    /* Note: not checking for invalid UTF-8 */
    char *p = buffer_string_prepare_append(&_Mut *b, len*3);
    int j = 0;
    for (unsigned int i = 0; i < len; ++i, ++j) {
        if (burl_is_unreserved(_Unsafe(str[i]))) {
            _Unsafe { p[j] = str[i]; }
        }
        else {
            _Unsafe {
                p[j]   = '%';
                p[++j] = hex_chars_uc[(str[i] >> 4) & 0xF];
                p[++j] = hex_chars_uc[str[i] & 0xF];
            }
        }
    }
    buffer_commit(&_Mut *b, (size_t)j);
}


_Safe static void burl_offset_tolower (buffer * const _Borrow b, const size_t off)
{
    /*(skips over all percent-encodings, including encoding of alpha chars)*/
    char *p = _Unsafe((char *)&_Mut *b->ptr + off);
    _Unsafe {
    for (; p[0]; ++p) {
        if (light_isupper(p[0])) p[0] |= 0x20;
        else if (p[0]=='%' && light_isxdigit(p[1]) && light_isxdigit(p[2]))
            p+=2;
    }
    }
}


_Safe static void burl_offset_toupper (buffer * const _Borrow b, const size_t off)
{
    /*(skips over all percent-encodings, including encoding of alpha chars)*/
    char *p = _Unsafe((char *)&_Mut *b->ptr + off);
    _Unsafe {
    for (; p[0]; ++p) {
        if (light_islower(p[0])) p[0] &= 0xdf;
        else if (p[0]=='%' && light_isxdigit(p[1]) && light_isxdigit(p[2]))
            p+=2;
    }
    }
}


_Safe void burl_append (buffer * const _Borrow b, const char * const str, const size_t len, const int flags)
{
    size_t off = 0;

    if (0 == len) return;

    if (0 == flags) {
        _Unsafe { buffer_append_string_len(&_Mut *b, &_Const *str, len); }
        return;
    }

    if (flags & (BURL_TOUPPER|BURL_TOLOWER)) off = buffer_clen(&_Const *b);

    if (flags & BURL_ENCODE_NONE) {
        _Unsafe { buffer_append_string_len(&_Mut *b, &_Const *str, len); }
    }
    else if (flags & BURL_ENCODE_ALL) {
        burl_append_encode_all(&_Mut *b, _Unsafe((const char *)str), len);
    }
    else if (flags & BURL_ENCODE_NDE) {
        burl_append_encode_nde(&_Mut *b, _Unsafe((const char *)str), len);
    }
    else if (flags & BURL_ENCODE_PSNDE) {
        burl_append_encode_psnde(&_Mut *b, _Unsafe((const char *)str), len);
    }
    else if (flags & BURL_ENCODE_B64U) {
        const unsigned char *s = _Unsafe((const unsigned char *)str);
        _Unsafe { buffer_append_base64_encode_no_padding(&_Mut *b, s, len, BASE64_URL); }
    }
    else if (flags & BURL_DECODE_B64U) {
        _Unsafe { buffer_append_base64_decode(&_Mut *b, str, len, BASE64_URL); }
    }

    /* note: not normalizing str, which could come from arbitrary header,
     * so it is possible that alpha chars are percent-encoded upper/lowercase */
    if (flags & (BURL_TOLOWER|BURL_TOUPPER)) {
        (flags & BURL_TOLOWER)
          ? burl_offset_tolower(&_Mut *b, off)  /*(flags & BURL_TOLOWER)*/
          : burl_offset_toupper(&_Mut *b, off); /*(flags & BURL_TOUPPER)*/
    }
}
