#define _CRT_SECURE_NO_WARNINGS
/* ntzsh Copyright (C) 2026, PC/OpenSystems LLC */

#include "bsd_compress.h"
#include "bsd_builtins.h"
#include "core/shell.h"
#include "path/path_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <setjmp.h>
#include <io.h>
#include <fcntl.h>
#include <windows.h>

/* ========================================================================= */
/*             1. RFC 1951 INFLATE IMPLEMENTATION (PUFF ALGORITHM)           */
/* ========================================================================= */

typedef struct PuffState {
    unsigned char *out;
    unsigned long outlen;
    unsigned long outcnt;

    const unsigned char *in;
    unsigned long inlen;
    unsigned long incnt;
    int bitbuf;
    int bitcnt;

    jmp_buf env;
} PuffState;

static int puff_bits(PuffState *s, int need) {
    unsigned long val = (unsigned long)s->bitbuf;
    while (s->bitcnt < need) {
        if (s->incnt >= s->inlen) longjmp(s->env, 1);
        val |= ((unsigned long)s->in[s->incnt++]) << s->bitcnt;
        s->bitcnt += 8;
    }
    s->bitbuf = (int)(val >> need);
    s->bitcnt -= need;
    return (int)(val & ((1UL << need) - 1));
}

typedef struct HuffmanTable {
    short *count;
    short *symbol;
} HuffmanTable;

static int puff_decode(PuffState *s, const HuffmanTable *h) {
    int len = 1;
    int code = 0;
    int first = 0;
    int index = 0;
    short *count = h->count;
    short *symbol = h->symbol;

    while (1) {
        code |= puff_bits(s, 1);
        int count_at_len = count[len];
        if (code - count_at_len < first) {
            return symbol[index + (code - first)];
        }
        index += count_at_len;
        first += count_at_len;
        first <<= 1;
        code <<= 1;
        len++;
        if (len > 15) return -1;
    }
}

static int puff_construct(HuffmanTable *h, const short *length, int n) {
    short offs[16];
    for (int len = 0; len <= 15; len++) h->count[len] = 0;
    for (int symbol = 0; symbol < n; symbol++) (h->count[length[symbol]])++;
    if (h->count[0] == n) return 0;

    int left = 1;
    for (int len = 1; len <= 15; len++) {
        left <<= 1;
        left -= h->count[len];
        if (left < 0) return left;
    }

    offs[1] = 0;
    for (int len = 1; len < 15; len++) offs[len + 1] = offs[len] + h->count[len];
    for (int symbol = 0; symbol < n; symbol++) {
        if (length[symbol] != 0) {
            h->symbol[offs[length[symbol]]++] = (short)symbol;
        }
    }
    return left;
}

static int puff_stored(PuffState *s) {
    s->bitbuf = 0;
    s->bitcnt = 0;
    if (s->incnt + 4 > s->inlen) return 2;
    unsigned int len = s->in[s->incnt++];
    len |= ((unsigned int)s->in[s->incnt++]) << 8;
    unsigned int nlen = s->in[s->incnt++];
    nlen |= ((unsigned int)s->in[s->incnt++]) << 8;
    if (nlen != (~len & 0xffff)) return -2;
    if (len > s->inlen - s->incnt) return 2;
    if (s->out != NULL) {
        if (len > s->outlen - s->outcnt) return 1;
        memcpy(s->out + s->outcnt, s->in + s->incnt, len);
    }
    s->incnt += len;
    s->outcnt += len;
    return 0;
}

static const short lbase[29] = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
};
static const short lext[29] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
    3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
};
static const short dbase[30] = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
    257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
    8193, 12289, 16385, 24577
};
static const short dext[30] = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
    7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
};

static int puff_codes(PuffState *s, const HuffmanTable *lencode, const HuffmanTable *distcode) {
    while (1) {
        int symbol = puff_decode(s, lencode);
        if (symbol < 0) return symbol;
        if (symbol < 256) {
            if (s->out != NULL) {
                if (s->outcnt >= s->outlen) return 1;
                s->out[s->outcnt] = (unsigned char)symbol;
            }
            s->outcnt++;
        } else if (symbol > 256) {
            symbol -= 257;
            if (symbol >= 29) return -10;
            unsigned int len = (unsigned int)(lbase[symbol] + puff_bits(s, lext[symbol]));
            symbol = puff_decode(s, distcode);
            if (symbol < 0 || symbol >= 30) return -10;
            unsigned int dist = (unsigned int)(dbase[symbol] + puff_bits(s, dext[symbol]));
            if (dist > s->outcnt) return -11;
            if (s->out != NULL) {
                if (len > s->outlen - s->outcnt) return 1;
                while (len--) {
                    s->out[s->outcnt] = s->out[s->outcnt - dist];
                    s->outcnt++;
                }
            } else {
                s->outcnt += len;
            }
        } else {
            break; /* End of block (symbol == 256) */
        }
    }
    return 0;
}

static int puff_fixed(PuffState *s) {
    static short lencnt[16], lensym[288], distcnt[16], distsym[32];
    static HuffmanTable lencode = {lencnt, lensym};
    static HuffmanTable distcode = {distcnt, distsym};
    static bool fixed_built = false;

    if (!fixed_built) {
        short lengths[288];
        for (int symbol = 0; symbol < 144; symbol++) lengths[symbol] = 8;
        for (int symbol = 144; symbol < 256; symbol++) lengths[symbol] = 9;
        for (int symbol = 256; symbol < 280; symbol++) lengths[symbol] = 7;
        for (int symbol = 280; symbol < 288; symbol++) lengths[symbol] = 8;
        puff_construct(&lencode, lengths, 288);
        for (int symbol = 0; symbol < 32; symbol++) lengths[symbol] = 5;
        puff_construct(&distcode, lengths, 32);
        fixed_built = true;
    }
    return puff_codes(s, &lencode, &distcode);
}

static const short order[19] = {
    16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
};

static int puff_dynamic(PuffState *s) {
    short lengths[286 + 30];
    short lencnt[16], lensym[286];
    short distcnt[16], distsym[30];
    HuffmanTable lencode = {lencnt, lensym};
    HuffmanTable distcode = {distcnt, distsym};

    int nlen = puff_bits(s, 5) + 257;
    int ndist = puff_bits(s, 5) + 1;
    int ncode = puff_bits(s, 4) + 4;
    if (nlen > 286 || ndist > 30) return -3;

    for (int index = 0; index < ncode; index++) lengths[order[index]] = (short)puff_bits(s, 3);
    for (int index = ncode; index < 19; index++) lengths[order[index]] = 0;

    short linecnt[16], linesym[19];
    HuffmanTable codetab = {linecnt, linesym};
    int err = puff_construct(&codetab, lengths, 19);
    if (err != 0) return -4;

    int index = 0;
    while (index < nlen + ndist) {
        int symbol = puff_decode(s, &codetab);
        if (symbol < 0) return symbol;
        if (symbol < 16) {
            lengths[index++] = (short)symbol;
        } else {
            int len = 0;
            if (symbol == 16) {
                if (index == 0) return -5;
                len = lengths[index - 1];
                symbol = 3 + puff_bits(s, 2);
            } else if (symbol == 17) {
                symbol = 3 + puff_bits(s, 3);
            } else {
                symbol = 11 + puff_bits(s, 7);
            }
            if (index + symbol > nlen + ndist) return -6;
            while (symbol--) lengths[index++] = (short)len;
        }
    }

    if (lengths[256] == 0) return -9;
    err = puff_construct(&lencode, lengths, nlen);
    if (err && (err < 0 || nlen - lencode.count[0] != 1)) return -7;
    err = puff_construct(&distcode, lengths + nlen, ndist);
    if (err && (err < 0 || ndist - distcode.count[0] != 1)) return -8;

    return puff_codes(s, &lencode, &distcode);
}

int deflate_decompress(const unsigned char *src, size_t src_len, unsigned char *dst, size_t *dst_len) {
    PuffState s;
    s.out = dst;
    s.outlen = (unsigned long)*dst_len;
    s.outcnt = 0;
    s.in = src;
    s.inlen = (unsigned long)src_len;
    s.incnt = 0;
    s.bitbuf = 0;
    s.bitcnt = 0;

    if (setjmp(s.env) != 0) {
        return 2; /* Available input ran out prematurely */
    }

    int last, type, err;
    do {
        last = puff_bits(&s, 1);
        type = puff_bits(&s, 2);
        err = (type == 0) ? puff_stored(&s) :
              (type == 1) ? puff_fixed(&s) :
              (type == 2) ? puff_dynamic(&s) : -1;
        if (err != 0) break;
    } while (!last);

    *dst_len = (size_t)s.outcnt;
    return err;
}

/* ========================================================================= */
/*             2. RFC 1951 DEFLATE COMPRESSION (LZ77 + STORED/FIXED)         */
/* ========================================================================= */

typedef struct BitWriter {
    unsigned char *buf;
    size_t cap;
    size_t len;
    uint32_t bitbuf;
    int bitcnt;
    bool error;
} BitWriter;

static void bw_init(BitWriter *bw, size_t initial_cap) {
    bw->cap = (initial_cap > 1024) ? initial_cap : 1024;
    bw->buf = (unsigned char *)malloc(bw->cap);
    bw->len = 0;
    bw->bitbuf = 0;
    bw->bitcnt = 0;
    bw->error = (bw->buf == NULL);
}

static void bw_write_bits(BitWriter *bw, uint32_t val, int bits) {
    if (bw->error) return;
    bw->bitbuf |= (val << bw->bitcnt);
    bw->bitcnt += bits;
    while (bw->bitcnt >= 8) {
        if (bw->len >= bw->cap) {
            if (bw->cap > SIZE_MAX / 2) { bw->error = true; return; }
            size_t new_cap = bw->cap * 2;
            unsigned char *new_buf = (unsigned char *)realloc(bw->buf, new_cap);
            if (!new_buf) { bw->error = true; return; }
            bw->buf = new_buf;
            bw->cap = new_cap;
        }
        bw->buf[bw->len++] = (unsigned char)(bw->bitbuf & 0xff);
        bw->bitbuf >>= 8;
        bw->bitcnt -= 8;
    }
}

static void bw_flush_bytes(BitWriter *bw) {
    if (bw->error) return;
    if (bw->bitcnt > 0) {
        if (bw->len >= bw->cap) {
            if (bw->cap > SIZE_MAX / 2) { bw->error = true; return; }
            size_t new_cap = bw->cap * 2;
            unsigned char *new_buf = (unsigned char *)realloc(bw->buf, new_cap);
            if (!new_buf) { bw->error = true; return; }
            bw->buf = new_buf;
            bw->cap = new_cap;
        }
        bw->buf[bw->len++] = (unsigned char)(bw->bitbuf & 0xff);
        bw->bitbuf = 0;
        bw->bitcnt = 0;
    }
}

/* Encode Deflate fixed Huffman literal/length code */
static void emit_fixed_lit(BitWriter *bw, int lit) {
    if (lit <= 143) {
        /* 00110000 through 10111111 (8 bits) */
        uint32_t code = (uint32_t)(lit + 0x30);
        /* Reverse bits for Huffman transmission */
        uint32_t rev = 0;
        for (int b = 0; b < 8; b++) { if (code & (1 << (7 - b))) rev |= (1 << b); }
        bw_write_bits(bw, rev, 8);
    } else if (lit <= 255) {
        /* 110010000 through 111111111 (9 bits) */
        uint32_t code = (uint32_t)(lit - 144 + 0x190);
        uint32_t rev = 0;
        for (int b = 0; b < 9; b++) { if (code & (1 << (8 - b))) rev |= (1 << b); }
        bw_write_bits(bw, rev, 9);
    } else if (lit <= 279) {
        /* 0000000 through 0010111 (7 bits) */
        uint32_t code = (uint32_t)(lit - 256);
        uint32_t rev = 0;
        for (int b = 0; b < 7; b++) { if (code & (1 << (6 - b))) rev |= (1 << b); }
        bw_write_bits(bw, rev, 7);
    } else {
        /* 11000000 through 11000111 (8 bits) */
        uint32_t code = (uint32_t)(lit - 280 + 0xc0);
        uint32_t rev = 0;
        for (int b = 0; b < 8; b++) { if (code & (1 << (7 - b))) rev |= (1 << b); }
        bw_write_bits(bw, rev, 8);
    }
}

static void emit_fixed_dist(BitWriter *bw, int dist_code) {
    uint32_t rev = 0;
    for (int b = 0; b < 5; b++) { if (dist_code & (1 << (4 - b))) rev |= (1 << b); }
    bw_write_bits(bw, rev, 5);
}

int deflate_compress(const unsigned char *src, size_t src_len, unsigned char **out_buf, size_t *out_len) {
    BitWriter bw;
    bw_init(&bw, src_len + 128);

    /* BFINAL = 1, BTYPE = 01 (Fixed Huffman block) */
    bw_write_bits(&bw, 1, 1);  /* BFINAL */
    bw_write_bits(&bw, 1, 2);  /* BTYPE = 01 (Fixed Huffman) */

    /* LZ77 match search with 4K hash table */
    #define HASH_SIZE 4096
    int *head = (int *)malloc(HASH_SIZE * sizeof(int));
    int *prev = (int *)malloc(65536 * sizeof(int));
    if (!head || !prev) {
        free(head);
        free(prev);
        free(bw.buf);
        return -1;
    }
    memset(head, -1, HASH_SIZE * sizeof(int));

    size_t in_pos = 0;
    while (in_pos < src_len) {
        int best_len = 0;
        int best_dist = 0;

        if (in_pos + 3 <= src_len) {
            uint32_t h = ((src[in_pos] << 8) ^ (src[in_pos + 1] << 4) ^ src[in_pos + 2]) % HASH_SIZE;
            int m_pos = head[h];
            head[h] = (int)in_pos;
            prev[in_pos & 0xffff] = m_pos;

            int chain_limit = 32;
            while (m_pos >= 0 && (in_pos - m_pos) <= 32768 && chain_limit--) {
                int dist = (int)(in_pos - m_pos);
                int len = 0;
                while (in_pos + len < src_len && len < 258 && src[m_pos + len] == src[in_pos + len]) {
                    len++;
                }
                if (len > best_len) {
                    best_len = len;
                    best_dist = dist;
                    if (len >= 258) break;
                }
                m_pos = prev[m_pos & 0xffff];
            }
        }

        if (best_len >= 3) {
            /* Find length code */
            int l_sym = 0;
            while (l_sym < 28 && lbase[l_sym + 1] <= best_len) l_sym++;
            emit_fixed_lit(&bw, 257 + l_sym);
            if (lext[l_sym] > 0) {
                bw_write_bits(&bw, best_len - lbase[l_sym], lext[l_sym]);
            }

            /* Find distance code */
            int d_sym = 0;
            while (d_sym < 29 && dbase[d_sym + 1] <= best_dist) d_sym++;
            emit_fixed_dist(&bw, d_sym);
            if (dext[d_sym] > 0) {
                bw_write_bits(&bw, best_dist - dbase[d_sym], dext[d_sym]);
            }

            in_pos += best_len;
        } else {
            emit_fixed_lit(&bw, src[in_pos++]);
        }
    }

    /* Emit end of block (symbol 256) */
    emit_fixed_lit(&bw, 256);
    bw_flush_bytes(&bw);

    free(head);
    free(prev);
    if (bw.error) {
        free(bw.buf);
        return -1;
    }
    *out_buf = bw.buf;
    *out_len = bw.len;
    return 0;
}

/* ========================================================================= */
/*                       3. RFC 1952 GZIP DECOMPRESS / COMPRESS              */
/* ========================================================================= */

static uint32_t calc_crc32(const unsigned char *buf, size_t len, uint32_t crc) {
    crc = ~crc;
    while (len--) {
        crc ^= *buf++;
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320 & (-(crc & 1)));
    }
    return ~crc;
}

int gzip_decompress(const unsigned char *src, size_t src_len, unsigned char **out_buf, size_t *out_len) {
    if (src_len < 18) return -1; /* Header (10) + Deflate + Trailer (8) */
    if (src[0] != 0x1f || src[1] != 0x8b) return -2; /* Gzip magic */
    if (src[2] != 8) return -3; /* Method must be 8 (Deflate) */

    unsigned char flg = src[3];
    size_t pos = 10;

    if (flg & 4) { /* FEXTRA */
        if (pos + 2 > src_len) return -1;
        uint16_t xlen = src[pos] | (src[pos + 1] << 8);
        pos += 2 + xlen;
    }
    if (flg & 8) { /* FNAME */
        while (pos < src_len && src[pos] != 0) pos++;
        pos++;
    }
    if (flg & 16) { /* FCOMMENT */
        while (pos < src_len && src[pos] != 0) pos++;
        pos++;
    }
    if (flg & 2) { /* FHCRC */
        pos += 2;
    }

    if (pos + 8 > src_len) return -1;
    size_t def_len = src_len - pos - 8;

    /* Read trailer */
    const unsigned char *trailer = src + src_len - 8;
    uint32_t expected_crc = (uint32_t)trailer[0] | ((uint32_t)trailer[1] << 8) | ((uint32_t)trailer[2] << 16) | ((uint32_t)trailer[3] << 24);
    uint32_t isize = (uint32_t)trailer[4] | ((uint32_t)trailer[5] << 8) | ((uint32_t)trailer[6] << 16) | ((uint32_t)trailer[7] << 24);

    /* Allocate output buffer (cap at 512 MiB to prevent zip-bomb OOM) */
    size_t alloc_sz = (isize > 0) ? isize : (src_len * 4);
    if (alloc_sz < 65536) alloc_sz = 65536;
    if (alloc_sz > 512u * 1024u * 1024u) alloc_sz = 512u * 1024u * 1024u;
    unsigned char *out = (unsigned char *)malloc(alloc_sz);
    if (!out) return -1;
    size_t actual_out = alloc_sz;

    int err = deflate_decompress(src + pos, def_len, out, &actual_out);
    for (int retry = 0; err == 1 && retry < 8; retry++) {
        /* Buffer was too small, double and retry */
        if (alloc_sz >= 512u * 1024u * 1024u) { free(out); return -1; }
        size_t next_sz = (alloc_sz > 256u * 1024u * 1024u) ? (512u * 1024u * 1024u) : (alloc_sz * 2);
        unsigned char *grown = (unsigned char *)realloc(out, next_sz);
        if (!grown) { free(out); return -1; }
        out = grown;
        alloc_sz = next_sz;
        actual_out = alloc_sz;
        err = deflate_decompress(src + pos, def_len, out, &actual_out);
    }

    if (err != 0) {
        free(out);
        return err;
    }

    if ((uint32_t)actual_out != isize) {
        free(out);
        return -4; /* ISIZE mismatch */
    }

    uint32_t computed_crc = calc_crc32(out, actual_out, 0);
    if (computed_crc != expected_crc) {
        free(out);
        return -5; /* CRC mismatch */
    }

    *out_buf = out;
    *out_len = actual_out;
    return 0;
}

int gzip_compress(const unsigned char *src, size_t src_len, unsigned char **out_buf, size_t *out_len) {
    unsigned char *def_data = NULL;
    size_t def_len = 0;
    if (deflate_compress(src, src_len, &def_data, &def_len) != 0) return -1;

    /* Header (10) + def_len + Trailer (8) */
    size_t total_sz = 10 + def_len + 8;
    unsigned char *gz = (unsigned char *)malloc(total_sz);
    if (!gz) { free(def_data); return -1; }

    /* 10-byte Gzip Header */
    gz[0] = 0x1f;
    gz[1] = 0x8b;
    gz[2] = 8;    /* Deflate */
    gz[3] = 0;    /* Flags */
    gz[4] = 0; gz[5] = 0; gz[6] = 0; gz[7] = 0; /* Mtime */
    gz[8] = 2;    /* XFL (maximum compression) */
    gz[9] = 11;   /* OS (NTFS / Win32) */

    memcpy(gz + 10, def_data, def_len);
    free(def_data);

    /* 8-byte Trailer: CRC32 + ISIZE */
    uint32_t crc = calc_crc32(src, src_len, 0);
    uint32_t isize = (uint32_t)(src_len & 0xffffffff);

    unsigned char *tr = gz + 10 + def_len;
    tr[0] = (unsigned char)(crc & 0xff);
    tr[1] = (unsigned char)((crc >> 8) & 0xff);
    tr[2] = (unsigned char)((crc >> 16) & 0xff);
    tr[3] = (unsigned char)((crc >> 24) & 0xff);

    tr[4] = (unsigned char)(isize & 0xff);
    tr[5] = (unsigned char)((isize >> 8) & 0xff);
    tr[6] = (unsigned char)((isize >> 16) & 0xff);
    tr[7] = (unsigned char)((isize >> 24) & 0xff);

    *out_buf = gz;
    *out_len = total_sz;
    return 0;
}

/* ========================================================================= */
/*                       4. GZIP, GUNZIP, ZCAT BUILTINS                      */
/* ========================================================================= */

static int gzip_process_file(const char *path, bool decompress_mode, bool to_stdout, bool keep_orig, bool force) {
    (void)force;
    char win_path[MAX_PATH];
    path_to_win32(path, win_path, sizeof(win_path));
    FILE *fp = fopen(win_path, "rb");
    if (!fp) {
        fprintf(stderr, "gzip: %s: No such file or directory\n", path);
        return 1;
    }
    if (_fseeki64(fp, 0, SEEK_END) != 0) { fclose(fp); return 1; }
    long long sz = _ftelli64(fp);
    if (sz < 0 || (unsigned long long)sz > 512ULL * 1024ULL * 1024ULL || _fseeki64(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return 1;
    }

    unsigned char *in_buf = (unsigned char *)malloc(sz ? (size_t)sz : 1);
    if (!in_buf) { fclose(fp); return 1; }
    size_t nread = fread(in_buf, 1, (size_t)sz, fp);
    fclose(fp);
    if (nread != (size_t)sz) { free(in_buf); return 1; }

    unsigned char *out_buf = NULL;
    size_t out_sz = 0;

    if (decompress_mode) {
        int err = gzip_decompress(in_buf, (size_t)sz, &out_buf, &out_sz);
        free(in_buf);
        if (err != 0) {
            fprintf(stderr, "gzip: %s: not in gzip format or corrupted\n", path);
            return 1;
        }

        if (to_stdout) {
            fflush(stdout);
            int old_mode = _setmode(_fileno(stdout), _O_BINARY);
            fwrite(out_buf, 1, out_sz, stdout);
            fflush(stdout);
            if (old_mode != -1) _setmode(_fileno(stdout), old_mode);
        } else {
            char out_name[MAX_PATH];
            strncpy(out_name, win_path, sizeof(out_name) - 1);
            out_name[sizeof(out_name) - 1] = '\0';
            char *dot = strrchr(out_name, '.');
            if (dot && _stricmp(dot, ".gz") == 0) *dot = '\0';
            else strncat(out_name, ".out", sizeof(out_name) - strlen(out_name) - 1);

            FILE *wfp = fopen(out_name, "wb");
            if (!wfp) {
                fprintf(stderr, "gzip: %s: cannot open for writing\n", out_name);
                free(out_buf);
                return 1;
            }
            bool ok = (fwrite(out_buf, 1, out_sz, wfp) == out_sz);
            if (fclose(wfp) != 0) ok = false;
            if (ok && !keep_orig) DeleteFileA(win_path);
            if (!ok) { free(out_buf); return 1; }
        }
        free(out_buf);
    } else {
        int cerr = gzip_compress(in_buf, (size_t)sz, &out_buf, &out_sz);
        free(in_buf);
        if (cerr != 0 || !out_buf) {
            fprintf(stderr, "gzip: compression failed for %s\n", path);
            return 1;
        }

        if (to_stdout) {
            fflush(stdout);
            int old_mode = _setmode(_fileno(stdout), _O_BINARY);
            fwrite(out_buf, 1, out_sz, stdout);
            fflush(stdout);
            if (old_mode != -1) _setmode(_fileno(stdout), old_mode);
        } else {
            char out_name[MAX_PATH];
            if (snprintf(out_name, sizeof(out_name), "%s.gz", win_path) >= (int)sizeof(out_name)) {
                free(out_buf);
                fprintf(stderr, "gzip: output filename too long\n");
                return 1;
            }

            FILE *wfp = fopen(out_name, "wb");
            if (!wfp) {
                fprintf(stderr, "gzip: %s: cannot open for writing\n", out_name);
                free(out_buf);
                return 1;
            }
            bool ok = (fwrite(out_buf, 1, out_sz, wfp) == out_sz);
            if (fclose(wfp) != 0) ok = false;
            if (ok && !keep_orig) DeleteFileA(win_path);
            if (!ok) { free(out_buf); return 1; }
        }
        free(out_buf);
    }
    return 0;
}

int cmd_gzip(Shell *self, int argc, char **argv) {
    (void)self;
    bool decompress = false;
    bool to_stdout = false;
    bool keep = false;
    bool force = false;
    const char *files[64];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-d") == 0 || strcmp(arg, "--decompress") == 0) decompress = true;
        else if (strcmp(arg, "-c") == 0 || strcmp(arg, "--stdout") == 0) to_stdout = true;
        else if (strcmp(arg, "-k") == 0 || strcmp(arg, "--keep") == 0) keep = true;
        else if (strcmp(arg, "-f") == 0 || strcmp(arg, "--force") == 0) force = true;
        else if (arg[0] != '-') {
            if (file_count < 64) files[file_count++] = arg;
        }
    }

    if (file_count == 0) {
        fprintf(stderr, "usage: gzip [-d] [-c] [-k] [-f] [file ...]\n");
        return 1;
    }

    int ret = 0;
    for (int i = 0; i < file_count; i++) {
        ret |= gzip_process_file(files[i], decompress, to_stdout, keep, force);
    }
    return ret;
}

int cmd_gunzip(Shell *self, int argc, char **argv) {
    (void)self;
    bool to_stdout = false;
    bool keep = false;
    bool force = false;
    const char *files[64];
    int file_count = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-c") == 0 || strcmp(arg, "--stdout") == 0) to_stdout = true;
        else if (strcmp(arg, "-k") == 0 || strcmp(arg, "--keep") == 0) keep = true;
        else if (strcmp(arg, "-f") == 0 || strcmp(arg, "--force") == 0) force = true;
        else if (arg[0] != '-') {
            if (file_count < 64) files[file_count++] = arg;
        }
    }

    if (file_count == 0) {
        fprintf(stderr, "usage: gunzip [-c] [-k] [-f] [file ...]\n");
        return 1;
    }

    int ret = 0;
    for (int i = 0; i < file_count; i++) {
        ret |= gzip_process_file(files[i], true, to_stdout, keep, force);
    }
    return ret;
}

int cmd_zcat(Shell *self, int argc, char **argv) {
    (void)self;
    if (argc < 2) {
        fprintf(stderr, "usage: zcat [file ...]\n");
        return 1;
    }
    int ret = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] != '-') ret |= gzip_process_file(argv[i], true, true, true, true);
    }
    return ret;
}
