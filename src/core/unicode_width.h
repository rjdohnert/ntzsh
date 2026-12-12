/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_UNICODE_WIDTH_H
#define NTZSH_UNICODE_WIDTH_H

#include <stdint.h>

typedef enum {
    GB_Other = 0,
    GB_CR,
    GB_LF,
    GB_Control,
    GB_Extend,
    GB_ZWJ,
    GB_Regional_Indicator,
    GB_Prepend,
    GB_SpacingMark,
    GB_L,
    GB_V,
    GB_T,
    GB_LV,
    GB_LVT
} GraphemeBreakProperty;

/* Decode one UTF-8 codepoint starting at s (up to max_bytes). Returns bytes consumed (>= 1). */
int utf8_decode_cp(const char *s, int max_bytes, uint32_t *cp_out);

/* Return the byte offset of the end of the grapheme cluster starting at pos. */
int grapheme_next_cluster(const char *str, int len, int pos);

/* Return the byte offset of the start of the grapheme cluster ending at pos. */
int grapheme_prev_cluster(const char *str, int pos);

/* Compute monospace terminal column width of a single grapheme cluster [cluster, cluster + cluster_bytes). */
int grapheme_cluster_width(const char *cluster, int cluster_bytes);

/* Compute monospace terminal column width of a UTF-8 string of length byte_len (ignoring ANSI CSI/OSC escapes if strip_ansi is true). */
int utf8_display_width(const char *str, int byte_len, int strip_ansi);

#endif /* NTZSH_UNICODE_WIDTH_H */
