/*
 * Amalgame Standard Library — Amalgame.String
 * Copyright (c) 2026 Bastien MOUGET
 * https://github.com/amalgame-lang/Amalgame
 *
 * Provides: String manipulation functions
 */

#ifndef AMALGAME_STRING_H
#define AMALGAME_STRING_H

#include "_runtime.h"
#include <ctype.h>

/* ─────────────────────────────────────────────
   Length & info
   ───────────────────────────────────────────── */

static inline i64 String_Length(code_string s) {
    return s ? (i64) strlen(s) : 0;
}

static inline code_bool String_IsEmpty(code_string s) {
    return !s || s[0] == '\0';
}

static inline code_bool String_IsWhitespace(code_string s) {
    if (!s) return true;
    for (const char* p = s; *p; p++)
        if (!isspace((unsigned char)*p)) return false;
    return true;
}

/* ─────────────────────────────────────────────
   Search
   ───────────────────────────────────────────── */

static inline code_bool String_Contains(code_string s,
                                         code_string sub) {
    return s && sub && strstr(s, sub) != NULL;
}

static inline code_bool String_StartsWith(code_string s,
                                           code_string prefix) {
    if (!s || !prefix) return false;
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

static inline code_bool String_EndsWith(code_string s,
                                         code_string suffix) {
    if (!s || !suffix) return false;
    size_t ls = strlen(s), lp = strlen(suffix);
    if (lp > ls) return false;
    return strcmp(s + ls - lp, suffix) == 0;
}

static inline i64 String_IndexOf(code_string s, code_string sub) {
    if (!s || !sub) return -1;
    const char* p = strstr(s, sub);
    return p ? (i64)(p - s) : -1;
}

static inline i64 String_LastIndexOf(code_string s,
                                      code_string sub) {
    if (!s || !sub) return -1;
    size_t ls = strlen(s), lsub = strlen(sub);
    if (lsub > ls) return -1;
    for (i64 i = (i64)(ls - lsub); i >= 0; i--)
        if (strncmp(s + i, sub, lsub) == 0) return i;
    return -1;
}

/* ─────────────────────────────────────────────
   Substrings
   ───────────────────────────────────────────── */

static inline code_string String_Substring(code_string s,
                                            i64 start,
                                            i64 len) {
    if (!s) return "";
    i64 slen = (i64) strlen(s);
    if (start < 0) start = 0;
    if (start >= slen) return "";
    if (len < 0 || start + len > slen) len = slen - start;
    /* Fast path: single-char substring — use pre-allocated table, zero GC */
    if (len == 1) {
        extern char* __amc_char_table[256];
        extern void __amc_init_char_table();
        __amc_init_char_table();
        return __amc_char_table[(unsigned char)s[start]];
    }
    char* r = (char*) GC_MALLOC(len + 1);
    memcpy(r, s + start, len);
    r[len] = '\0';
    return r;
}

static inline code_string String_From(code_string s, i64 start) {
    return String_Substring(s, start, -1);
}

static inline code_string String_Until(code_string s, i64 end) {
    return String_Substring(s, 0, end);
}

/* ─────────────────────────────────────────────
   Case conversion
   ───────────────────────────────────────────── */

/* UTF-8 aware: ASCII letters, plus the two-byte letters of Latin-1,
 * Latin Extended-A, Greek and Cyrillic. Characters whose other case has
 * a different length (ß, İ, ı, ſ…) are left as they are, so the result
 * always has the same byte length as the input. Invalid bytes are copied
 * unchanged. */
static inline i64 amalgame_cp_upper(i64 c) {
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return c - 0x20;
    if (c == 0xFF) return 0x178;
    if (c >= 0x100 && c <= 0x137 && c != 0x130 && c != 0x131) return (c & 1) ? c - 1 : c;
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return (c & 1) ? c : c - 1;
    if (c >= 0x14A && c <= 0x177) return (c & 1) ? c - 1 : c;
    if (c == 0x3C2) return 0x3A3;
    if (c >= 0x3B1 && c <= 0x3C9) return c - 0x20;
    if (c >= 0x430 && c <= 0x44F) return c - 0x20;
    if (c >= 0x450 && c <= 0x45F) return c - 0x50;
    return c;
}

static inline i64 amalgame_cp_lower(i64 c) {
    if (c >= 0xC0 && c <= 0xDE && c != 0xD7) return c + 0x20;
    if (c == 0x178) return 0xFF;
    if (c >= 0x100 && c <= 0x137 && c != 0x130 && c != 0x131) return (c & 1) ? c : c + 1;
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return (c & 1) ? c + 1 : c;
    if (c >= 0x14A && c <= 0x177) return (c & 1) ? c : c + 1;
    if (c >= 0x391 && c <= 0x3A9 && c != 0x3A2) return c + 0x20;
    if (c >= 0x410 && c <= 0x42F) return c + 0x20;
    if (c >= 0x400 && c <= 0x40F) return c + 0x50;
    return c;
}

static inline code_string amalgame_utf8_case(code_string s, int up) {
    if (!s) return "";
    size_t len = strlen(s);
    unsigned char* r = (unsigned char*) GC_MALLOC(len + 1);
    const unsigned char* u = (const unsigned char*) s;
    size_t i = 0;
    while (i < len) {
        unsigned char b = u[i];
        if (b < 0x80) {
            r[i] = (unsigned char)(up ? toupper(b) : tolower(b));
            i++;
            continue;
        }
        if ((b & 0xE0) == 0xC0 && i + 1 < len && (u[i + 1] & 0xC0) == 0x80) {
            i64 c = ((i64)(b & 0x1F) << 6) | (u[i + 1] & 0x3F);
            i64 m = up ? amalgame_cp_upper(c) : amalgame_cp_lower(c);
            if (c >= 0x80 && m != c && m >= 0x80 && m < 0x800) {
                r[i]     = (unsigned char)(0xC0 | (m >> 6));
                r[i + 1] = (unsigned char)(0x80 | (m & 0x3F));
            } else {
                r[i] = b;
                r[i + 1] = u[i + 1];
            }
            i += 2;
            continue;
        }
        r[i] = b;
        i++;
    }
    r[len] = '\0';
    return (code_string) r;
}

static inline code_string String_ToUpper(code_string s) {
    return amalgame_utf8_case(s, 1);
}

static inline code_string String_ToLower(code_string s) {
    return amalgame_utf8_case(s, 0);
}

/* ─────────────────────────────────────────────
   Trim
   ───────────────────────────────────────────── */

static inline code_string String_TrimStart(code_string s) {
    if (!s) return "";
    while (*s && isspace((unsigned char)*s)) s++;
    return code_strdup(s);
}

static inline code_string String_TrimEnd(code_string s) {
    if (!s) return "";
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char) s[len-1])) len--;
    char* r = (char*) GC_MALLOC(len + 1);
    memcpy(r, s, len);
    r[len] = '\0';
    return r;
}

static inline code_string String_Trim(code_string s) {
    return String_TrimEnd(String_TrimStart(s));
}

/* ─────────────────────────────────────────────
   Replace
   ───────────────────────────────────────────── */

static inline code_string String_Replace(code_string s,
                                          code_string from,
                                          code_string to) {
    if (!s || !from || !to) return s;
    size_t lf = strlen(from), lt = strlen(to);
    if (lf == 0) return code_strdup(s);

    /* Count occurrences */
    int count = 0;
    const char* p = s;
    while ((p = strstr(p, from)) != NULL) { count++; p += lf; }

    size_t ls = strlen(s);
    size_t rlen = ls + (size_t)count * (lt - lf) + 1;
    char* r = (char*) GC_MALLOC(rlen);
    char* w = r;
    p = s;

    const char* q;
    while ((q = strstr(p, from)) != NULL) {
        size_t chunk = (size_t)(q - p);
        memcpy(w, p, chunk); w += chunk;
        memcpy(w, to, lt);   w += lt;
        p = q + lf;
    }
    strcpy(w, p);
    return r;
}

/* ─────────────────────────────────────────────
   Split & Join
   ───────────────────────────────────────────── */

static inline AmalgameList* String_Split(code_string s,
                                      code_string sep) {
    AmalgameList* list = AmalgameList_new();
    if (!s || !sep || sep[0] == '\0') {
        AmalgameList_add(list, (void*) code_strdup(s ? s : ""));
        return list;
    }
    size_t lsep = strlen(sep);
    const char* p = s;
    const char* q;
    while ((q = strstr(p, sep)) != NULL) {
        size_t len = (size_t)(q - p);
        char* part = (char*) GC_MALLOC(len + 1);
        memcpy(part, p, len);
        part[len] = '\0';
        AmalgameList_add(list, (void*) part);
        p = q + lsep;
    }
    AmalgameList_add(list, (void*) code_strdup(p));
    return list;
}

static inline code_string String_Join(AmalgameList* parts,
                                       code_string sep) {
    if (!parts || parts->size == 0) return "";
    size_t lsep = sep ? strlen(sep) : 0;
    size_t total = 0;
    for (int i = 0; i < parts->size; i++) {
        code_string p = (code_string) parts->data[i];
        if (p) total += strlen(p);
    }
    total += lsep * (size_t)(parts->size > 0 ? parts->size - 1 : 0);

    // Use GC_MALLOC (not ATOMIC) so the GC keeps a reference to this block
    // even when the only reference is in a temporary register
    char* r = (char*) GC_MALLOC(total + 2);
    char* w = r;
    for (int i = 0; i < parts->size; i++) {
        if (i > 0 && sep) {
            memcpy(w, sep, lsep); w += lsep;
        }
        code_string part = (code_string) parts->data[i];
        if (part) {
            size_t len = strlen(part);
            memcpy(w, part, len); w += len;
        }
    }
    *w = '\0';
    return r;
}

/* ─────────────────────────────────────────────
   Repeat & Pad
   ───────────────────────────────────────────── */

static inline code_string String_Repeat(code_string s, i64 n) {
    if (!s || n <= 0) return "";
    size_t ls = strlen(s);
    char* r = (char*) GC_MALLOC(ls * (size_t) n + 1);
    for (i64 i = 0; i < n; i++) memcpy(r + i * ls, s, ls);
    r[ls * (size_t) n] = '\0';
    return r;
}

static inline code_string String_PadLeft(code_string s,
                                          i64 width,
                                          char pad) {
    if (!s) s = "";
    i64 ls = (i64) strlen(s);
    if (ls >= width) return code_strdup(s);
    i64 extra = width - ls;
    char* r = (char*) GC_MALLOC((size_t) width + 1);
    memset(r, pad, (size_t) extra);
    memcpy(r + extra, s, (size_t) ls + 1);
    return r;
}

static inline code_string String_PadRight(code_string s,
                                           i64 width,
                                           char pad) {
    if (!s) s = "";
    i64 ls = (i64) strlen(s);
    if (ls >= width) return code_strdup(s);
    char* r = (char*) GC_MALLOC((size_t) width + 1);
    memcpy(r, s, (size_t) ls);
    memset(r + ls, pad, (size_t)(width - ls));
    r[width] = '\0';
    return r;
}

/* ─────────────────────────────────────────────
   Conversion
   ───────────────────────────────────────────── */

static inline i64 String_ToInt(code_string s) {
    return s ? (i64) strtoll(s, NULL, 10) : 0;
}

static inline f64 String_ToFloat(code_string s) {
    return s ? strtod(s, NULL) : 0.0;
}

static inline code_bool String_ToBool(code_string s) {
    return s && (strcmp(s, "true") == 0 || strcmp(s, "1") == 0);
}

static inline code_string String_FromInt(i64 n) {
    return code_int_to_string(n);
}

/* Build a 1-character string from a byte value (0-255).
 * Used by the lexer to decode \xHH escapes into real bytes. */
static inline code_string String_FromByte(i64 b) {
    char* s = (char*) GC_MALLOC(2);
    s[0] = (char)(b & 0xFF);
    s[1] = '\0';
    return s;
}

/* Encode a Unicode codepoint as UTF-8. Used by the lexer to decode
 * \uHHHH escapes (4 hex digits → BMP), and by user code via String.FromCodepoint.
 * Codepoints in the surrogate range [0xD800..0xDFFF] are passed through
 * to keep the encoder symmetric; callers are expected to validate. */
static inline code_string String_FromCodepoint(i64 cp) {
    char* s;
    if (cp < 0x80) {
        s = (char*) GC_MALLOC(2);
        s[0] = (char)cp;
        s[1] = '\0';
    } else if (cp < 0x800) {
        s = (char*) GC_MALLOC(3);
        s[0] = (char)(0xC0 | (cp >> 6));
        s[1] = (char)(0x80 | (cp & 0x3F));
        s[2] = '\0';
    } else if (cp < 0x10000) {
        s = (char*) GC_MALLOC(4);
        s[0] = (char)(0xE0 | (cp >> 12));
        s[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        s[2] = (char)(0x80 | (cp & 0x3F));
        s[3] = '\0';
    } else {
        s = (char*) GC_MALLOC(5);
        s[0] = (char)(0xF0 | (cp >> 18));
        s[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        s[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        s[3] = (char)(0x80 | (cp & 0x3F));
        s[4] = '\0';
    }
    return s;
}

static inline code_string String_FromFloat(f64 n) {
    return code_float_to_string(n);
}

static inline code_string String_FromBool(code_bool b) {
    return b ? "true" : "false";
}

/* ─────────────────────────────────────────────
   Char access
   ───────────────────────────────────────────── */

static inline char String_CharAt(code_string s, i64 i) {
    if (!s) return '\0';
    i64 len = (i64) strlen(s);
    if (i < 0 || i >= len) return '\0';
    return s[i];
}

/* What `String.CharAt(s, i)` / `String_CharAt(s, i)` lower to in
   Amalgame code: the byte at i as a one-byte string, "" when i is out
   of range (the type the typechecker and docs give CharAt). The C
   `String_CharAt` above keeps returning a `char` for C code that calls
   it directly (#763). */
static inline code_string String_CharAtString(code_string s, i64 i) {
    if (!s || i < 0) return "";
    if (i >= (i64) strlen(s)) return "";
    return String_Substring(s, i, 1);
}

/* ─────────────────────────────────────────────
   Runes (Unicode code points, UTF-8)
   Length / Substring / CharAt count bytes; these count code points.
   An invalid or truncated byte counts as one rune.
   ───────────────────────────────────────────── */

static inline i64 amalgame_utf8_size(const char* p) {
    unsigned char b = (unsigned char) p[0];
    i64 n = b < 0x80 ? 1 : (b & 0xE0) == 0xC0 ? 2 : (b & 0xF0) == 0xE0 ? 3 : (b & 0xF8) == 0xF0 ? 4 : 1;
    for (i64 k = 1; k < n; k++)
        if ((((unsigned char) p[k]) & 0xC0) != 0x80) return 1;
    return n;
}

static inline i64 String_RuneCount(code_string s) {
    if (!s) return 0;
    i64 n = 0;
    for (const char* p = s; *p; p += amalgame_utf8_size(p)) n++;
    return n;
}

static inline code_string String_RuneAt(code_string s, i64 i) {
    if (!s || i < 0) return "";
    const char* p = s;
    while (*p && i > 0) { p += amalgame_utf8_size(p); i--; }
    if (!*p) return "";
    i64 n = amalgame_utf8_size(p);
    char* r = (char*) GC_MALLOC((size_t) n + 1);
    memcpy(r, p, (size_t) n);
    r[n] = '\0';
    return r;
}

static inline AmalgameList* String_Runes(code_string s) {
    AmalgameList* list = AmalgameList_new();
    if (!s) return list;
    for (const char* p = s; *p; ) {
        i64 n = amalgame_utf8_size(p);
        char* r = (char*) GC_MALLOC((size_t) n + 1);
        memcpy(r, p, (size_t) n);
        r[n] = '\0';
        AmalgameList_add(list, (void*) r);
        p += n;
    }
    return list;
}

/* Rune at *p as a string, then advance *p past it. Used by `for c in s`
   (one linear pass). ASCII comes from the one-character table (no
   allocation); a multi-byte rune is one small allocation. */
static inline code_string String_NextRune(const char** p) {
    const char* q = *p;
    if (!q || !*q) return "";
    unsigned char b = (unsigned char) q[0];
    if (b < 0x80) {
        extern char* __amc_char_table[256];
        extern void __amc_init_char_table();
        __amc_init_char_table();
        *p = q + 1;
        return __amc_char_table[b];
    }
    i64 n = amalgame_utf8_size(q);
    char* r = (char*) GC_MALLOC((size_t) n + 1);
    memcpy(r, q, (size_t) n);
    r[n] = '\0';
    *p = q + n;
    return r;
}

static inline code_bool String_IsDigit(char c) {
    return isdigit((unsigned char) c);
}

static inline code_bool String_IsAlpha(char c) {
    return isalpha((unsigned char) c);
}

static inline code_bool String_IsAlnum(char c) {
    return isalnum((unsigned char) c);
}

#endif /* AMALGAME_STRING_H */
