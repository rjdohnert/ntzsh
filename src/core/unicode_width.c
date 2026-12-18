/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#include "unicode_width.h"
#include <ctype.h>
#include <stdbool.h>

int utf8_decode_cp(const char *s, int max_bytes, uint32_t *cp_out) {
    if (!s || max_bytes <= 0) {
        if (cp_out) *cp_out = 0;
        return 0;
    }
    unsigned char b0 = (unsigned char)s[0];
    if (b0 < 0x80) {
        if (cp_out) *cp_out = b0;
        return 1;
    }
    if ((b0 & 0xE0) == 0xC0 && max_bytes >= 2 &&
        ((unsigned char)s[1] & 0xC0) == 0x80) {
        uint32_t cp = ((uint32_t)(b0 & 0x1F) << 6) | ((unsigned char)s[1] & 0x3F);
        if (cp >= 0x80) {
            if (cp_out) *cp_out = cp;
            return 2;
        }
    }
    if ((b0 & 0xF0) == 0xE0 && max_bytes >= 3 &&
        ((unsigned char)s[1] & 0xC0) == 0x80 &&
        ((unsigned char)s[2] & 0xC0) == 0x80) {
        uint32_t cp = ((uint32_t)(b0 & 0x0F) << 12) |
                      ((uint32_t)((unsigned char)s[1] & 0x3F) << 6) |
                      ((unsigned char)s[2] & 0x3F);
        if (cp >= 0x800 && !(cp >= 0xD800 && cp <= 0xDFFF)) {
            if (cp_out) *cp_out = cp;
            return 3;
        }
    }
    if ((b0 & 0xF8) == 0xF0 && max_bytes >= 4 &&
        ((unsigned char)s[1] & 0xC0) == 0x80 &&
        ((unsigned char)s[2] & 0xC0) == 0x80 &&
        ((unsigned char)s[3] & 0xC0) == 0x80) {
        uint32_t cp = ((uint32_t)(b0 & 0x07) << 18) |
                      ((uint32_t)((unsigned char)s[1] & 0x3F) << 12) |
                      ((uint32_t)((unsigned char)s[2] & 0x3F) << 6) |
                      ((unsigned char)s[3] & 0x3F);
        if (cp >= 0x10000 && cp <= 0x10FFFF) {
            if (cp_out) *cp_out = cp;
            return 4;
        }
    }
    if (cp_out) *cp_out = b0;
    return 1;
}

static bool is_extended_pictographic(uint32_t cp) {
    return (cp >= 0x231A && cp <= 0x231B) ||
           (cp >= 0x23E9 && cp <= 0x23FA) ||
           (cp >= 0x25FD && cp <= 0x25FE) ||
           (cp >= 0x2600 && cp <= 0x27BF) ||
           (cp >= 0x2B50 && cp <= 0x2B55) ||
           (cp >= 0x1F000 && cp <= 0x1FAFF);
}

static GraphemeBreakProperty classify_gb(uint32_t cp) {
    if (cp == 0x0D) return GB_CR;
    if (cp == 0x0A) return GB_LF;
    if (cp == 0x200D) return GB_ZWJ;
    if (cp < 0x20 || (cp >= 0x7F && cp <= 0x9F) ||
        cp == 0x00AD || (cp >= 0x200B && cp <= 0x200F) ||
        (cp >= 0x2028 && cp <= 0x202E) || (cp >= 0x2060 && cp <= 0x206F) ||
        cp == 0xFEFF) {
        return GB_Control;
    }
    if (cp >= 0x1F1E6 && cp <= 0x1F1FF) return GB_Regional_Indicator;

    /* Combining marks, variation selectors, and emoji skin-tone modifiers */
    if ((cp >= 0x0300 && cp <= 0x036F) ||
        (cp >= 0x1AB0 && cp <= 0x1AFF) ||
        (cp >= 0x1DC0 && cp <= 0x1DFF) ||
        (cp >= 0x20D0 && cp <= 0x20FF) ||
        (cp >= 0xFE00 && cp <= 0xFE0F) ||
        (cp >= 0xFE20 && cp <= 0xFE2F) ||
        (cp >= 0x1F3FB && cp <= 0x1F3FF) ||
        (cp >= 0xE0100 && cp <= 0xE01EF)) {
        return GB_Extend;
    }

    /* Hangul Jamo */
    if ((cp >= 0x1100 && cp <= 0x115F) || (cp >= 0xA960 && cp <= 0xA97C)) return GB_L;
    if ((cp >= 0x1160 && cp <= 0x11A7) || (cp >= 0xD7B0 && cp <= 0xD7C6)) return GB_V;
    if ((cp >= 0x11A8 && cp <= 0x11FF) || (cp >= 0xD7CB && cp <= 0xD7FB)) return GB_T;
    if (cp >= 0xAC00 && cp <= 0xD7A3) {
        return ((cp - 0xAC00) % 28 == 0) ? GB_LV : GB_LVT;
    }

    return GB_Other;
}

static bool should_break_between(GraphemeBreakProperty prev, GraphemeBreakProperty next,
                                 bool in_zwj_ep, int ri_run_len) {
    if (prev == GB_CR && next == GB_LF) return false;                    /* GB3 */
    if (prev == GB_Control || prev == GB_CR || prev == GB_LF) return true; /* GB4 */
    if (next == GB_Control || next == GB_CR || next == GB_LF) return true; /* GB5 */

    if (prev == GB_L && (next == GB_L || next == GB_V || next == GB_LV || next == GB_LVT)) return false; /* GB6 */
    if ((prev == GB_LV || prev == GB_V) && (next == GB_V || next == GB_T)) return false;                  /* GB7 */
    if ((prev == GB_LVT || prev == GB_T) && next == GB_T) return false;                                   /* GB8 */

    if (next == GB_Extend || next == GB_ZWJ) return false;                /* GB9 */
    if (next == GB_SpacingMark) return false;                             /* GB9a */
    if (prev == GB_Prepend) return false;                                 /* GB9b */

    if (prev == GB_ZWJ && in_zwj_ep) return false;                        /* GB11 */

    if (prev == GB_Regional_Indicator && next == GB_Regional_Indicator && (ri_run_len % 2 == 1)) {
        return false;                                                     /* GB12/13 */
    }
    return true;
}

int grapheme_next_cluster(const char *str, int len, int pos) {
    if (!str || pos >= len) return len;
    if (pos < 0) pos = 0;

    uint32_t first_cp = 0;
    int step = utf8_decode_cp(str + pos, len - pos, &first_cp);
    if (step <= 0) return pos;

    int cur = pos + step;
    GraphemeBreakProperty prev = classify_gb(first_cp);
    bool seen_ep = is_extended_pictographic(first_cp);
    bool zwj_after_ep = false;
    int ri_run = (prev == GB_Regional_Indicator) ? 1 : 0;

    while (cur < len) {
        uint32_t next_cp = 0;
        int nstep = utf8_decode_cp(str + cur, len - cur, &next_cp);
        if (nstep <= 0) break;

        GraphemeBreakProperty next = classify_gb(next_cp);
        bool next_ep = is_extended_pictographic(next_cp);
        bool join_ep = (prev == GB_ZWJ && zwj_after_ep && next_ep);

        if (should_break_between(prev, next, join_ep, ri_run)) {
            break;
        }

        if (next == GB_Extend && seen_ep) {
            /* Keep seen_ep active across Extend (e.g. skin tone / VS16) */
        } else if (next == GB_ZWJ && seen_ep) {
            zwj_after_ep = true;
        } else {
            seen_ep = next_ep;
            zwj_after_ep = false;
        }

        if (next == GB_Regional_Indicator) {
            ri_run++;
        } else {
            ri_run = 0;
        }

        prev = next;
        cur += nstep;
    }

    return cur;
}

int grapheme_prev_cluster(const char *str, int pos) {
    if (!str || pos <= 0) return 0;

    /* Walk from a safe ASCII/non-continuation anchor before pos to determine exact cluster boundary */
    int scan_start = pos - 1;
    int back_steps = 0;
    while (scan_start > 0 && back_steps < 64) {
        unsigned char b = (unsigned char)str[scan_start];
        if (b < 0x80 && back_steps > 0) break;
        scan_start--;
        back_steps++;
    }

    int cur = scan_start;
    while (cur < pos) {
        int next = grapheme_next_cluster(str, pos, cur);
        if (next >= pos) return cur;
        cur = next;
    }
    return pos > 0 ? pos - 1 : 0;
}

static bool is_wide_cp(uint32_t cp) {
    if (is_extended_pictographic(cp)) return true;
    if (cp >= 0x1F1E6 && cp <= 0x1F1FF) return true;
    return (cp >= 0x1100 && cp <= 0x115F) ||
           (cp >= 0x2E80 && cp <= 0x303E) ||
           (cp >= 0x3040 && cp <= 0xA4CF) ||
           (cp >= 0xAC00 && cp <= 0xD7A3) ||
           (cp >= 0xF900 && cp <= 0xFAFF) ||
           (cp >= 0xFE10 && cp <= 0xFE19) ||
           (cp >= 0xFE30 && cp <= 0xFE6F) ||
           (cp >= 0xFF01 && cp <= 0xFF60) ||
           (cp >= 0xFFE0 && cp <= 0xFFE6) ||
           (cp >= 0x20000 && cp <= 0x2FFFD) ||
           (cp >= 0x30000 && cp <= 0x3FFFD);
}

int grapheme_cluster_width(const char *cluster, int cluster_bytes) {
    if (!cluster || cluster_bytes <= 0) return 0;
    uint32_t cp = 0;
    int step = utf8_decode_cp(cluster, cluster_bytes, &cp);
    if (step <= 0) return 0;

    GraphemeBreakProperty gb = classify_gb(cp);
    if (gb == GB_Control || gb == GB_CR || gb == GB_LF || gb == GB_Extend || gb == GB_ZWJ) {
        return 0;
    }
    if (gb == GB_Regional_Indicator) return 2;
    if (is_wide_cp(cp)) return 2;

    /* Check if a variation selector-16 (U+FE0F) or ZWJ upgrades width to 2 */
    int pos = step;
    while (pos < cluster_bytes) {
        uint32_t sub = 0;
        int n = utf8_decode_cp(cluster + pos, cluster_bytes - pos, &sub);
        if (n <= 0) break;
        if (sub == 0xFE0F || sub == 0x200D) return 2;
        pos += n;
    }
    return 1;
}

int utf8_display_width(const char *str, int byte_len, int strip_ansi) {
    if (!str || byte_len <= 0) return 0;
    int width = 0;
    int i = 0;
    while (i < byte_len && str[i] != '\0') {
        if (strip_ansi && str[i] == '\x1b') {
            i++;
            if (i < byte_len && str[i] == '[') {
                i++;
                while (i < byte_len && str[i] != '\0' && !isalpha((unsigned char)str[i]) && str[i] != 'm') i++;
                if (i < byte_len) i++;
            } else if (i < byte_len && str[i] == ']') {
                i++;
                while (i < byte_len && str[i] != '\0') {
                    if (str[i] == '\x07') { i++; break; }
                    if (str[i] == '\x1b' && i + 1 < byte_len && str[i + 1] == '\\') { i += 2; break; }
                    i++;
                }
            }
            continue;
        }
        int next = grapheme_next_cluster(str, byte_len, i);
        if (next <= i) break;
        width += grapheme_cluster_width(str + i, next - i);
        i = next;
    }
    return width;
}
