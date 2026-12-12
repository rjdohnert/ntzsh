/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#ifndef NTZSH_BSD_COMPRESS_H
#define NTZSH_BSD_COMPRESS_H

#include <stddef.h>
#include <stdbool.h>

typedef struct Shell Shell;

/* RFC 1951 Deflate / RFC 1952 Gzip decompression & compression */
int deflate_decompress(const unsigned char *src, size_t src_len, unsigned char *dst, size_t *dst_len);
int gzip_decompress(const unsigned char *src, size_t src_len, unsigned char **out_buf, size_t *out_len);
int deflate_compress(const unsigned char *src, size_t src_len, unsigned char **out_buf, size_t *out_len);
int gzip_compress(const unsigned char *src, size_t src_len, unsigned char **out_buf, size_t *out_len);

/* Gzip command line built-ins */
int cmd_gzip(Shell *self, int argc, char **argv);
int cmd_gunzip(Shell *self, int argc, char **argv);
int cmd_zcat(Shell *self, int argc, char **argv);

#endif /* NTZSH_BSD_COMPRESS_H */
